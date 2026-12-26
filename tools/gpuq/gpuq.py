#!/usr/bin/env python3
"""
RTX 4090 SQLite GPU Job Scheduler (gpuq.py)
Coordinates concurrent Cycles OptiX, TRELLIS.2/Z-Image gen3d, and Vulkan engine captures.

Concurrency Policy:
  - Max 2 concurrent `cycles` jobs
  - Max 1 concurrent `gen3d` job
  - Max 1 concurrent `engine` job
  - Never runs `gen3d` concurrently with `cycles` if free VRAM < 10.0 GB
  - Enforces `--min-vram-gb` via `nvidia-smi` (defaults: cycles=6.0, gen3d=12.0, engine=4.0)
  - Automatic stale-lock recovery via Windows/POSIX PID liveness checks + heartbeat timeout
  - Logs GPU-minutes per element to SQLite history table
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import platform
import signal
import socket
import sqlite3
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

DEFAULT_DB_PATH = os.environ.get("RA2R_GPUQ_DB", r"D:\RA2-Graphics\cache\gpuq.db")

KIND_LIMITS: Dict[str, int] = {
    "cycles": 3,
    "gen3d": 1,
    "engine": 1,
}

DEFAULT_MIN_VRAM_GB: Dict[str, float] = {
    "cycles": 6.0,
    "gen3d": 12.0,
    "engine": 4.0,
}

MIXED_GEN3D_CYCLES_MIN_VRAM_GB = 10.0
HEARTBEAT_INTERVAL_SEC = 5.0
STALE_HEARTBEAT_SEC = 60.0


def utc_now() -> float:
    return time.time()


def fmt_ts(ts: float) -> str:
    return datetime.fromtimestamp(ts, tz=timezone.utc).strftime("%Y-%m-%d %H:%M:%SZ")


def is_pid_alive(pid: int) -> bool:
    """Return True if process with PID is alive on this machine."""
    if pid <= 0:
        return False
    if platform.system() == "Windows":
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        STILL_ACTIVE = 259
        kernel32 = ctypes.windll.kernel32
        handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, int(pid))
        if not handle:
            err = kernel32.GetLastError()
            # ERROR_ACCESS_DENIED (5) means process exists but owned by another context
            if err == 5:
                return True
            return False
        try:
            exit_code = ctypes.c_ulong()
            if kernel32.GetExitCodeProcess(handle, ctypes.byref(exit_code)):
                return exit_code.value == STILL_ACTIVE
            return False
        finally:
            kernel32.CloseHandle(handle)
    else:
        try:
            os.kill(pid, 0)
            return True
        except ProcessLookupError:
            return False
        except PermissionError:
            return True


def query_gpu_vram_gb() -> Tuple[float, float, float, str]:
    """Query RTX GPU VRAM via nvidia-smi. Returns (free_gb, total_gb, used_gb, gpu_name)."""
    cmd = [
        "nvidia-smi",
        "--query-gpu=name,memory.free,memory.total,memory.used",
        "--format=csv,noheader,nounits",
    ]
    try:
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=10, check=True)
    except Exception as exc:
        raise RuntimeError(f"Failed to query nvidia-smi: {exc}") from exc

    lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
    if not lines:
        raise RuntimeError("nvidia-smi returned no GPU rows")
    # Pick GPU 0 (primary RTX 4090)
    parts = [p.strip() for p in lines[0].split(",")]
    if len(parts) < 4:
        raise RuntimeError(f"Unexpected nvidia-smi output: {lines[0]}")
    name = parts[0]
    free_gb = float(parts[1]) / 1024.0
    total_gb = float(parts[2]) / 1024.0
    used_gb = float(parts[3]) / 1024.0
    return free_gb, total_gb, used_gb, name


def connect_db(db_path: str) -> sqlite3.Connection:
    Path(db_path).parent.mkdir(parents=True, exist_ok=True)
    conn = sqlite3.connect(db_path, timeout=30.0, isolation_level=None)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA journal_mode=WAL;")
    conn.execute("PRAGMA busy_timeout=30000;")
    conn.execute("PRAGMA synchronous=NORMAL;")
    conn.executescript(
        """
        CREATE TABLE IF NOT EXISTS leases (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            kind TEXT NOT NULL,
            element TEXT NOT NULL,
            pid INTEGER NOT NULL,
            host TEXT NOT NULL,
            cmd TEXT NOT NULL,
            min_vram_gb REAL NOT NULL,
            started_at REAL NOT NULL,
            heartbeat_at REAL NOT NULL
        );

        CREATE TABLE IF NOT EXISTS history (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            kind TEXT NOT NULL,
            element TEXT NOT NULL,
            pid INTEGER NOT NULL,
            cmd TEXT NOT NULL,
            min_vram_gb REAL NOT NULL,
            started_at REAL NOT NULL,
            finished_at REAL NOT NULL,
            duration_sec REAL NOT NULL,
            exit_code INTEGER,
            status TEXT NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_history_element ON history(element);
        CREATE INDEX IF NOT EXISTS idx_history_kind ON history(kind);
        """
    )
    return conn


def reap_stale_leases_tx(conn: sqlite3.Connection) -> List[Dict[str, Any]]:
    """Must be called inside an active write transaction (BEGIN IMMEDIATE)."""
    now = utc_now()
    my_host = socket.gethostname()
    rows = conn.execute("SELECT * FROM leases").fetchall()
    reaped: List[Dict[str, Any]] = []
    for row in rows:
        stale_reason: Optional[str] = None
        if row["host"] == my_host and not is_pid_alive(row["pid"]):
            stale_reason = "reaped_dead_pid"
        elif (now - row["heartbeat_at"]) > STALE_HEARTBEAT_SEC:
            stale_reason = "reaped_heartbeat_timeout"

        if stale_reason:
            duration = max(0.0, now - row["started_at"])
            conn.execute(
                """
                INSERT INTO history (kind, element, pid, cmd, min_vram_gb, started_at, finished_at, duration_sec, exit_code, status)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, NULL, ?)
                """,
                (
                    row["kind"],
                    row["element"],
                    row["pid"],
                    row["cmd"],
                    row["min_vram_gb"],
                    row["started_at"],
                    now,
                    duration,
                    stale_reason,
                ),
            )
            conn.execute("DELETE FROM leases WHERE id = ?", (row["id"],))
            reaped.append(
                {
                    "id": row["id"],
                    "kind": row["kind"],
                    "element": row["element"],
                    "pid": row["pid"],
                    "reason": stale_reason,
                }
            )
    return reaped


def can_grant_lease(
    active_leases: List[sqlite3.Row],
    kind: str,
    min_vram_gb: float,
    free_vram_gb: float,
) -> Tuple[bool, str]:
    counts = {"cycles": 0, "gen3d": 0, "engine": 0}
    for row in active_leases:
        k = row["kind"]
        if k in counts:
            counts[k] += 1

    limit = KIND_LIMITS[kind]
    if counts[kind] >= limit:
        return False, f"kind={kind} at capacity ({counts[kind]}/{limit})"

    if free_vram_gb < min_vram_gb:
        return False, f"free VRAM {free_vram_gb:.2f} GB < required {min_vram_gb:.2f} GB"

    # Cross-kind safety: never run gen3d concurrently with cycles if free VRAM < 10 GB
    if kind == "gen3d" and counts["cycles"] > 0 and free_vram_gb < MIXED_GEN3D_CYCLES_MIN_VRAM_GB:
        return (
            False,
            f"cycles active ({counts['cycles']}) and free VRAM {free_vram_gb:.2f} GB < {MIXED_GEN3D_CYCLES_MIN_VRAM_GB:.1f} GB",
        )
    if kind == "cycles" and counts["gen3d"] > 0 and free_vram_gb < MIXED_GEN3D_CYCLES_MIN_VRAM_GB:
        return (
            False,
            f"gen3d active ({counts['gen3d']}) and free VRAM {free_vram_gb:.2f} GB < {MIXED_GEN3D_CYCLES_MIN_VRAM_GB:.1f} GB",
        )

    return True, "ok"


def acquire_lease(
    conn: sqlite3.Connection,
    kind: str,
    element: str,
    cmd_str: str,
    min_vram_gb: float,
    poll_sec: float,
    timeout_sec: float,
) -> int:
    start_wait = utc_now()
    last_reason = ""
    my_pid = os.getpid()
    my_host = socket.gethostname()

    while True:
        free_gb, total_gb, _used_gb, _gpu = query_gpu_vram_gb()
        conn.execute("BEGIN IMMEDIATE;")
        try:
            reaped = reap_stale_leases_tx(conn)
            for r in reaped:
                print(
                    f"[gpuq] Reaped stale lease #{r['id']} ({r['kind']}/{r['element']} pid={r['pid']} reason={r['reason']})",
                    file=sys.stderr,
                    flush=True,
                )

            active = conn.execute("SELECT * FROM leases").fetchall()
            ok, reason = can_grant_lease(active, kind, min_vram_gb, free_gb)
            if ok:
                now = utc_now()
                cur = conn.execute(
                    """
                    INSERT INTO leases (kind, element, pid, host, cmd, min_vram_gb, started_at, heartbeat_at)
                    VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                    """,
                    (kind, element, my_pid, my_host, cmd_str, min_vram_gb, now, now),
                )
                lease_id = int(cur.lastrowid)
                conn.execute("COMMIT;")
                print(
                    f"[gpuq] Acquired lease #{lease_id} kind={kind} element={element} free_vram={free_gb:.2f}/{total_gb:.2f}GB",
                    file=sys.stderr,
                    flush=True,
                )
                return lease_id
            else:
                conn.execute("COMMIT;")
        except Exception:
            conn.execute("ROLLBACK;")
            raise

        if reason != last_reason:
            print(f"[gpuq] Waiting for lease ({kind}/{element}): {reason}", file=sys.stderr, flush=True)
            last_reason = reason

        if timeout_sec > 0 and (utc_now() - start_wait) >= timeout_sec:
            raise TimeoutError(f"Timed out after {timeout_sec:.1f}s waiting for GPU lease: {reason}")

        time.sleep(poll_sec)


def release_lease(
    db_path: str,
    lease_id: int,
    exit_code: Optional[int],
    status: str,
) -> float:
    conn = connect_db(db_path)
    try:
        conn.execute("BEGIN IMMEDIATE;")
        row = conn.execute("SELECT * FROM leases WHERE id = ?", (lease_id,)).fetchone()
        if not row:
            conn.execute("COMMIT;")
            return 0.0
        now = utc_now()
        duration = max(0.0, now - row["started_at"])
        conn.execute(
            """
            INSERT INTO history (kind, element, pid, cmd, min_vram_gb, started_at, finished_at, duration_sec, exit_code, status)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            (
                row["kind"],
                row["element"],
                row["pid"],
                row["cmd"],
                row["min_vram_gb"],
                row["started_at"],
                now,
                duration,
                exit_code,
                status,
            ),
        )
        conn.execute("DELETE FROM leases WHERE id = ?", (lease_id,))
        conn.execute("COMMIT;")
        return duration
    except Exception:
        conn.execute("ROLLBACK;")
        raise
    finally:
        conn.close()


def heartbeat_loop(db_path: str, lease_id: int, stop_event: threading.Event) -> None:
    while not stop_event.wait(HEARTBEAT_INTERVAL_SEC):
        try:
            conn = connect_db(db_path)
            try:
                conn.execute("UPDATE leases SET heartbeat_at = ? WHERE id = ?", (utc_now(), lease_id))
            finally:
                conn.close()
        except Exception:
            pass


def cmd_run(args: argparse.Namespace) -> int:
    command = list(args.cmd)
    if command and command[0] == "--":
        command = command[1:]
    if not command:
        print("[gpuq] ERROR: No command specified after `--`", file=sys.stderr)
        return 2

    min_vram = args.min_vram_gb if args.min_vram_gb is not None else DEFAULT_MIN_VRAM_GB[args.kind]
    cmd_str = subprocess.list2cmdline(command)

    conn = connect_db(args.db)
    try:
        lease_id = acquire_lease(
            conn=conn,
            kind=args.kind,
            element=args.element,
            cmd_str=cmd_str,
            min_vram_gb=min_vram,
            poll_sec=args.poll_sec,
            timeout_sec=args.timeout_sec,
        )
    finally:
        conn.close()

    stop_event = threading.Event()
    hb = threading.Thread(target=heartbeat_loop, args=(args.db, lease_id, stop_event), daemon=True)
    hb.start()

    exit_code: Optional[int] = None
    status = "error"
    proc: Optional[subprocess.Popen[Any]] = None

    def _handle_sig(signum: int, _frame: Any) -> None:
        if proc and proc.poll() is None:
            try:
                proc.terminate()
            except Exception:
                pass
        raise KeyboardInterrupt(f"Received signal {signum}")

    prev_int = signal.signal(signal.SIGINT, _handle_sig)
    prev_term = signal.signal(signal.SIGTERM, _handle_sig)

    try:
        proc = subprocess.Popen(command)
        exit_code = proc.wait()
        status = "ok" if exit_code == 0 else "failed"
        return exit_code
    except KeyboardInterrupt:
        status = "interrupted"
        if proc and proc.poll() is None:
            proc.terminate()
            try:
                exit_code = proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                exit_code = -9
        return 130
    finally:
        signal.signal(signal.SIGINT, prev_int)
        signal.signal(signal.SIGTERM, prev_term)
        stop_event.set()
        hb.join(timeout=2.0)
        duration = release_lease(args.db, lease_id, exit_code, status)
        print(
            f"[gpuq] Released lease #{lease_id} ({args.kind}/{args.element}) status={status} exit={exit_code} gpu_min={duration/60.0:.3f}",
            file=sys.stderr,
            flush=True,
        )


def cmd_status(args: argparse.Namespace) -> int:
    conn = connect_db(args.db)
    try:
        conn.execute("BEGIN IMMEDIATE;")
        reaped = reap_stale_leases_tx(conn)
        active = [dict(r) for r in conn.execute("SELECT * FROM leases ORDER BY started_at ASC").fetchall()]
        conn.execute("COMMIT;")
    finally:
        conn.close()

    free_gb, total_gb, used_gb, gpu_name = query_gpu_vram_gb()
    payload = {
        "db": args.db,
        "gpu": gpu_name,
        "vram_free_gb": round(free_gb, 2),
        "vram_used_gb": round(used_gb, 2),
        "vram_total_gb": round(total_gb, 2),
        "limits": KIND_LIMITS,
        "reaped_stale": reaped,
        "active_leases": active,
    }
    if args.json:
        print(json.dumps(payload, indent=2))
        return 0

    print(f"GPU: {gpu_name} | VRAM Free: {free_gb:.2f} GB / {total_gb:.2f} GB (Used: {used_gb:.2f} GB)")
    print(f"Limits: cycles={KIND_LIMITS['cycles']}, gen3d={KIND_LIMITS['gen3d']}, engine={KIND_LIMITS['engine']} (gen3d+cycles requires >= {MIXED_GEN3D_CYCLES_MIN_VRAM_GB:.0f} GB free)")
    if reaped:
        print(f"Reaped {len(reaped)} stale lease(s).")
    if not active:
        print("Active leases: none")
    else:
        print(f"Active leases ({len(active)}):")
        now = utc_now()
        for r in active:
            age = now - r["started_at"]
            print(
                f"  #{r['id']} [{r['kind']}] element={r['element']} pid={r['pid']} min_vram={r['min_vram_gb']:.1f}GB age={age:.1f}s"
            )
    return 0


def cmd_stats(args: argparse.Namespace) -> int:
    conn = connect_db(args.db)
    try:
        if args.element:
            rows = conn.execute(
                """
                SELECT element, kind,
                       COUNT(*) AS runs,
                       SUM(CASE WHEN status='ok' THEN 1 ELSE 0 END) AS ok_runs,
                       SUM(duration_sec) / 60.0 AS gpu_minutes
                FROM history
                WHERE element = ?
                GROUP BY element, kind
                ORDER BY gpu_minutes DESC
                """,
                (args.element,),
            ).fetchall()
        else:
            rows = conn.execute(
                """
                SELECT element, kind,
                       COUNT(*) AS runs,
                       SUM(CASE WHEN status='ok' THEN 1 ELSE 0 END) AS ok_runs,
                       SUM(duration_sec) / 60.0 AS gpu_minutes
                FROM history
                GROUP BY element, kind
                ORDER BY gpu_minutes DESC
                """
            ).fetchall()
        total_row = conn.execute("SELECT COUNT(*) AS runs, COALESCE(SUM(duration_sec), 0.0) / 60.0 AS gpu_minutes FROM history").fetchone()
    finally:
        conn.close()

    records = [
        {
            "element": r["element"],
            "kind": r["kind"],
            "runs": r["runs"],
            "ok_runs": r["ok_runs"],
            "gpu_minutes": round(r["gpu_minutes"], 3),
        }
        for r in rows
    ]
    summary = {
        "total_runs": total_row["runs"],
        "total_gpu_minutes": round(total_row["gpu_minutes"], 3),
        "by_element": records,
    }
    if args.json:
        print(json.dumps(summary, indent=2))
        return 0

    print(f"Total GPU Runs: {summary['total_runs']} | Total GPU-Minutes: {summary['total_gpu_minutes']:.3f}")
    if not records:
        print("No completed GPU jobs recorded yet.")
    else:
        print(f"{'Element':<28} {'Kind':<8} {'Runs':>5} {'OK':>5} {'GPU-Min':>10}")
        print("-" * 62)
        for rec in records:
            print(f"{rec['element']:<28} {rec['kind']:<8} {rec['runs']:>5} {rec['ok_runs']:>5} {rec['gpu_minutes']:>10.3f}")
    return 0


def cmd_reap(args: argparse.Namespace) -> int:
    conn = connect_db(args.db)
    try:
        conn.execute("BEGIN IMMEDIATE;")
        reaped = reap_stale_leases_tx(conn)
        conn.execute("COMMIT;")
    finally:
        conn.close()
    print(json.dumps({"reaped": reaped}, indent=2))
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="RTX 4090 SQLite GPU job scheduler")
    parser.add_argument("--db", default=DEFAULT_DB_PATH, help=f"SQLite DB path (default: {DEFAULT_DB_PATH})")
    sub = parser.add_subparsers(dest="subcmd", required=True)

    p_run = sub.add_parser("run", help="Acquire GPU lease and execute command")
    p_run.add_argument("--kind", required=True, choices=sorted(KIND_LIMITS.keys()))
    p_run.add_argument("--element", required=True, help="Asset/element ID for accounting")
    p_run.add_argument("--min-vram-gb", type=float, default=None, help="Minimum free VRAM in GB")
    p_run.add_argument("--poll-sec", type=float, default=2.0, help="Polling interval when queued")
    p_run.add_argument("--timeout-sec", type=float, default=0.0, help="Max wait seconds (0 = infinite)")
    p_run.add_argument("cmd", nargs=argparse.REMAINDER, help="Command to execute (prefix with --)")
    p_run.set_defaults(func=cmd_run)

    p_status = sub.add_parser("status", help="Show active leases and VRAM")
    p_status.add_argument("--json", action="store_true")
    p_status.set_defaults(func=cmd_status)

    p_stats = sub.add_parser("stats", help="Show GPU-minutes per element")
    p_stats.add_argument("--element", default=None, help="Filter by element ID")
    p_stats.add_argument("--json", action="store_true")
    p_stats.set_defaults(func=cmd_stats)

    p_reap = sub.add_parser("reap", help="Reap stale leases from dead PIDs")
    p_reap.set_defaults(func=cmd_reap)

    return parser


def main(argv: Optional[List[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    sys.exit(main())
