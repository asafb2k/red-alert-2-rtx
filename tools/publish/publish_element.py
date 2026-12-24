#!/usr/bin/env python3
"""
Automated Social-Media Packager & Index Builder (publish_element.py)
====================================================================
Packages a verified element's 4K stills and turntable frames/video into:
  D:\\RA2-Graphics\\social-media\\elements\\<faction>\\<id>\\

Deliverables written per element:
  - 01_design_sheet.png
  - 02_wireframe_4k.png
  - 03_clay_4k.png
  - 04_beauty_studio_4k.png
  - 05_compare_2000_vs_2026_4k.png
  - 06_texture_breakdown_4k.png
  - turntable_4k60.mp4   (NVENC h264_nvenc or hevc_nvenc, yuv420p, +faststart)
  - turntable_1080p.mp4  (NVENC h264_nvenc, yuv420p, +faststart)
  - turntable_loop.webp  (smooth animated WebP loop via FFmpeg or Pillow fallback)
  - post.md              (honest capture-mode labeling, polycount, PBR specs, GPU time)
  - stats.json           (machine-readable element telemetry)

Also rebuilds D:\\RA2-Graphics\\social-media\\index.md across all published elements.
"""

from __future__ import annotations

import argparse
import glob
import json
import os
import shutil
import sqlite3
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

from PIL import Image

DEFAULT_SOCIAL_ROOT = os.path.join(
    os.environ.get("RA2R_DATA", r"D:\RA2-Graphics"),
    "social-media",
)
DEFAULT_FFMPEG = os.environ.get(
    "FFMPEG_EXE",
    r"C:\Users\USER\Downloads\ffmpeg-2024-05-02-git-71669f2ad5-essentials_build\bin\ffmpeg.exe",
)
DEFAULT_GPUQ_DB = os.environ.get("RA2R_GPUQ_DB", r"D:\RA2-Graphics\cache\gpuq.db")

STILL_NAMES = [
    "01_design_sheet.png",
    "02_wireframe_4k.png",
    "03_clay_4k.png",
    "04_beauty_studio_4k.png",
    "05_compare_2000_vs_2026_4k.png",
    "06_texture_breakdown_4k.png",
]

CAPTURE_MODE_LABELS = {
    "cycles": "Offline Cycles OptiX render of 2026 3D game asset",
    "vulkan": "In-engine real-time Vulkan 1.3 Hardware Ray-Traced 4K capture",
    "hybrid": "Offline Cycles OptiX studio renders + In-engine real-time Vulkan 1.3 4K RT capture",
}


def query_gpu_minutes(db_path: str, element_id: str) -> Optional[float]:
    p = Path(db_path)
    if not p.is_file():
        return None
    try:
        conn = sqlite3.connect(str(p), timeout=5.0)
        row = conn.execute(
            "SELECT COALESCE(SUM(duration_sec), 0.0) / 60.0 FROM history WHERE element = ?",
            (element_id,),
        ).fetchone()
        conn.close()
        if row and row[0] and row[0] > 0:
            return round(float(row[0]), 3)
    except Exception:
        pass
    return None


def ffmpeg_has_encoder(ffmpeg_exe: str, encoder: str) -> bool:
    try:
        res = subprocess.run([ffmpeg_exe, "-hide_banner", "-encoders"], capture_output=True, text=True, timeout=10)
        return encoder in res.stdout
    except Exception:
        return False


def encode_turntable_nvenc(
    ffmpeg_exe: str,
    frames_pattern: Optional[str],
    input_video: Optional[Path],
    fps: int,
    out_4k: Path,
    out_1080p: Path,
    codec_4k: str = "h264_nvenc",
) -> Dict[str, Any]:
    """Encode 4K60 master MP4 and 1080p social MP4 with NVENC, yuv420p, and +faststart."""
    if not Path(ffmpeg_exe).is_file():
        raise FileNotFoundError(f"FFmpeg not found: {ffmpeg_exe}")

    in_args: List[str] = []
    if frames_pattern:
        in_args = ["-framerate", str(fps), "-i", frames_pattern]
    elif input_video and input_video.is_file():
        in_args = ["-i", str(input_video)]
    else:
        return {}

    enc_4k = codec_4k if ffmpeg_has_encoder(ffmpeg_exe, codec_4k) else "h264_nvenc"
    if not ffmpeg_has_encoder(ffmpeg_exe, enc_4k):
        enc_4k = "libx264"

    # 4K60 master MP4 (use universal scale filter + -r 60 so minimal/essentials FFmpeg builds work cleanly)
    vf_4k = "scale=3840:2160:flags=lanczos"
    cmd_4k = [
        ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
        *in_args,
        "-vf", vf_4k,
        "-r", "60",
        "-c:v", enc_4k,
        "-pix_fmt", "yuv420p",
        "-movflags", "+faststart",
    ]
    if "nvenc" in enc_4k:
        cmd_4k += ["-preset", "p5", "-cq", "20", "-b:v", "0"]
    else:
        cmd_4k += ["-crf", "18"]
    cmd_4k.append(str(out_4k))
    subprocess.run(cmd_4k, check=True)

    # 1080p social MP4 (always H.264 for universal X/YouTube/Discord/web playback)
    enc_1080 = "h264_nvenc" if ffmpeg_has_encoder(ffmpeg_exe, "h264_nvenc") else "libx264"
    vf_1080 = "scale=1920:1080:flags=lanczos"
    cmd_1080 = [
        ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
        *in_args,
        "-vf", vf_1080,
        "-c:v", enc_1080,
        "-pix_fmt", "yuv420p",
        "-movflags", "+faststart",
    ]
    if "nvenc" in enc_1080:
        cmd_1080 += ["-preset", "p5", "-cq", "22", "-b:v", "0"]
    else:
        cmd_1080 += ["-crf", "20"]
    cmd_1080.append(str(out_1080p))
    subprocess.run(cmd_1080, check=True)

    return {
        "turntable_4k60": {"file": out_4k.name, "codec": enc_4k, "bytes": out_4k.stat().st_size},
        "turntable_1080p": {"file": out_1080p.name, "codec": enc_1080, "bytes": out_1080p.stat().st_size},
    }


def encode_animated_webp(
    ffmpeg_exe: str,
    frame_files: Sequence[Path],
    input_video: Optional[Path],
    out_webp: Path,
    fps: int = 24,
    width: int = 960,
) -> Optional[Dict[str, Any]]:
    """Build smooth animated WebP loop using FFmpeg libwebp or Pillow fallback."""
    if ffmpeg_has_encoder(ffmpeg_exe, "libwebp") and (input_video or frame_files):
        in_args = ["-i", str(input_video)] if input_video else ["-framerate", str(fps), "-i", str(frame_files[0].parent / (frame_files[0].name))]
        if not input_video:
            # Safer to use Pillow directly for arbitrary frame filenames
            pass
        else:
            cmd = [
                ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
                *in_args,
                "-vf", f"fps={fps},scale={width}:-1:flags=lanczos",
                "-c:v", "libwebp", "-lossless", "0", "-q:v", "80", "-loop", "0",
                str(out_webp),
            ]
            subprocess.run(cmd, check=True)
            return {"file": out_webp.name, "encoder": "ffmpeg-libwebp", "bytes": out_webp.stat().st_size}

    # Pillow native animated WebP (works reliably even when ffmpeg essentials build omits libwebp)
    imgs: List[Image.Image] = []
    if frame_files:
        # Subsample to <= 72 frames for reasonable social WebP file size
        step = max(1, len(frame_files) // 72)
        for fp in frame_files[::step]:
            im = Image.open(fp).convert("RGB")
            if im.width > width:
                new_h = max(2, int(round(im.height * (width / im.width))))
                im = im.resize((width, new_h), Image.Resampling.LANCZOS)
            imgs.append(im)
    elif input_video and input_video.is_file():
        # Extract temp frames with ffmpeg into sibling scratch dir
        tmp_dir = out_webp.parent / "_webp_tmp"
        tmp_dir.mkdir(parents=True, exist_ok=True)
        try:
            subprocess.run(
                [
                    ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
                    "-i", str(input_video),
                    "-r", str(min(fps, 15)),
                    "-vf", f"scale={width}:-2:flags=lanczos",
                    str(tmp_dir / "f_%04d.png"),
                ],
                check=True,
            )
            extracted = sorted(tmp_dir.glob("f_*.png"))
            for fp in extracted[:72]:
                imgs.append(Image.open(fp).convert("RGB"))
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)

    if not imgs:
        return None

    duration_ms = max(20, int(round(1000.0 / min(fps, 24))))
    imgs[0].save(
        out_webp,
        format="WEBP",
        save_all=True,
        append_images=imgs[1:],
        duration=duration_ms,
        loop=0,
        quality=82,
        method=4,
    )
    return {
        "file": out_webp.name,
        "encoder": "pillow-webp",
        "frames": len(imgs),
        "bytes": out_webp.stat().st_size,
    }


def rebuild_social_index(social_root: Path) -> Path:
    """Scan all elements/<faction>/<id>/stats.json and regenerate social-media/index.md."""
    elements_root = social_root / "elements"
    rows: List[Dict[str, Any]] = []
    if elements_root.is_dir():
        for stats_file in sorted(elements_root.glob("*/*/stats.json")):
            try:
                rows.append(json.loads(stats_file.read_text(encoding="utf-8")))
            except Exception:
                continue

    lines = [
        "# Red Alert 2: 2026 4K Hardware Ray-Traced Remake — Social Media Asset Index",
        "",
        f"_Last updated: {datetime.now(timezone.utc).strftime('%Y-%m-%d %H:%M UTC')} | Published elements: **{len(rows)}**_",
        "",
        "| Faction | Element ID | Display Name | Triangles | Textures | Capture Source | GPU-Min | QA | Package |",
        "|---|---|---|---:|---|---|---:|---|---|",
    ]
    for r in rows:
        faction = r.get("faction", "neutral")
        eid = r.get("id", "")
        name = r.get("display_name", eid)
        tris = f"{r['triangles']:,}" if isinstance(r.get("triangles"), int) else "n/a"
        tex = r.get("texture_spec", "4K PBR")
        cap = r.get("capture_mode", "cycles")
        gmin = f"{r['gpu_minutes']:.2f}" if isinstance(r.get("gpu_minutes"), (int, float)) else "n/a"
        qa = r.get("qa_status", "N/A")
        rel = f"elements/{faction}/{eid}/post.md"
        lines.append(f"| {faction} | `{eid}` | {name} | {tris} | {tex} | `{cap}` | {gmin} | {qa} | [post.md]({rel}) |")

    lines.append("")
    index_path = social_root / "index.md"
    index_path.parent.mkdir(parents=True, exist_ok=True)
    index_path.write_text("\n".join(lines), encoding="utf-8")
    return index_path


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Social-media packager & NVENC turntable encoder")
    parser.add_argument("--id", required=True, help="Element ID (e.g. sov_rhino_tank)")
    parser.add_argument("--faction", required=True, help="Faction folder (soviet, allied, yuri, neutral, terrain)")
    parser.add_argument("--display-name", default="", help="Human-readable asset title")
    parser.add_argument("--stills-dir", required=True, help="Directory containing the element's 4K PNG stills")
    parser.add_argument("--turntable-frames", default="", help="Printf pattern (e.g. frames/frame_%04d.png) or directory of PNGs")
    parser.add_argument("--turntable-video", default="", help="Optional pre-rendered turntable video to encode")
    parser.add_argument("--fps", type=int, default=30, help="Input turntable frame rate")
    parser.add_argument("--codec-4k", default="h264_nvenc", choices=["h264_nvenc", "hevc_nvenc"])
    parser.add_argument("--capture-mode", default="cycles", choices=["cycles", "vulkan", "hybrid"])
    parser.add_argument("--qa-report", default="", help="Path to review/qa_report.json")
    parser.add_argument("--triangles", type=int, default=None, help="Override triangle count")
    parser.add_argument("--texture-spec", default="", help="e.g. '4096x4096 PBR (ALB/NRM/ORM/EMS/HCM)'")
    parser.add_argument("--gpu-minutes", type=float, default=None, help="Override GPU-minutes (auto-queried from gpuq.db)")
    parser.add_argument("--notes", default="", help="Extra artistic/technical notes for post.md")
    parser.add_argument("--social-root", default=DEFAULT_SOCIAL_ROOT)
    parser.add_argument("--ffmpeg", default=DEFAULT_FFMPEG)
    parser.add_argument("--gpuq-db", default=DEFAULT_GPUQ_DB)
    args = parser.parse_args(argv)

    social_root = Path(args.social_root)
    stills_dir = Path(args.stills_dir)
    out_dir = social_root / "elements" / args.faction.lower() / args.id.lower()
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Copy verified 4K stills
    copied_stills: List[Dict[str, Any]] = []
    missing_stills: List[str] = []
    for sname in STILL_NAMES:
        src = stills_dir / sname
        if src.is_file():
            dst = out_dir / sname
            shutil.copy2(src, dst)
            with Image.open(dst) as im:
                w, h = im.size
            copied_stills.append({"file": sname, "resolution": [w, h], "bytes": dst.stat().st_size})
        else:
            missing_stills.append(sname)

    # 2. Resolve turntable frames / video & encode NVENC 4K60 + 1080p + WebP
    frames_pattern: Optional[str] = None
    frame_files: List[Path] = []
    if args.turntable_frames:
        tf_path = Path(args.turntable_frames)
        if tf_path.is_dir():
            frame_files = sorted(tf_path.glob("*.png"))
            if frame_files:
                # Infer printf pattern from first filename if numbered
                first = frame_files[0].name
                import re
                m = re.search(r"(\d+)\.png$", first, re.IGNORECASE)
                if m:
                    prefix = first[: m.start(1)]
                    digits = len(m.group(1))
                    frames_pattern = str(tf_path / f"{prefix}%0{digits}d.png")
        else:
            frames_pattern = args.turntable_frames
            glob_pat = args.turntable_frames
            import re
            glob_pat = re.sub(r"%0?\d*d", "*", glob_pat)
            frame_files = sorted(Path(p) for p in glob.glob(glob_pat))

    input_video = Path(args.turntable_video) if args.turntable_video else None
    video_info: Dict[str, Any] = {}
    if frames_pattern or (input_video and input_video.is_file()):
        video_info = encode_turntable_nvenc(
            ffmpeg_exe=args.ffmpeg,
            frames_pattern=frames_pattern,
            input_video=input_video,
            fps=args.fps,
            out_4k=out_dir / "turntable_4k60.mp4",
            out_1080p=out_dir / "turntable_1080p.mp4",
            codec_4k=args.codec_4k,
        )
        webp_info = encode_animated_webp(
            ffmpeg_exe=args.ffmpeg,
            frame_files=frame_files,
            input_video=(out_dir / "turntable_1080p.mp4") if (out_dir / "turntable_1080p.mp4").is_file() else input_video,
            out_webp=out_dir / "turntable_loop.webp",
            fps=min(args.fps, 24),
            width=960,
        )
        if webp_info:
            video_info["turntable_loop_webp"] = webp_info

    # 3. Load QA report & GPU-minutes
    qa_data: Dict[str, Any] = {}
    if args.qa_report and Path(args.qa_report).is_file():
        qa_data = json.loads(Path(args.qa_report).read_text(encoding="utf-8"))

    triangles = args.triangles
    if triangles is None and qa_data:
        triangles = qa_data.get("geometry", {}).get("triangle_count")

    texture_spec = args.texture_spec
    if not texture_spec and qa_data:
        tex_dict = qa_data.get("textures", {})
        present = [k.upper() for k, v in tex_dict.items() if v.get("present")]
        res_list = [v["resolution"] for v in tex_dict.values() if v.get("present") and "resolution" in v]
        res_str = f"{res_list[0][0]}x{res_list[0][1]}" if res_list else "4096x4096"
        texture_spec = f"{res_str} PBR ({'/'.join(present)})" if present else "4096x4096 PBR"
    if not texture_spec:
        texture_spec = "4096x4096 PBR (ALB/NRM/ORM/EMS/HCM)"

    gpu_minutes = args.gpu_minutes
    if gpu_minutes is None:
        gpu_minutes = query_gpu_minutes(args.gpuq_db, args.id)

    qa_status = qa_data.get("status", "UNVERIFIED")
    display_name = args.display_name or args.id.replace("_", " ").title()
    capture_label = CAPTURE_MODE_LABELS[args.capture_mode]
    now_utc = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

    # 4. Write stats.json
    stats = {
        "id": args.id.lower(),
        "faction": args.faction.lower(),
        "display_name": display_name,
        "published_utc": now_utc,
        "capture_mode": args.capture_mode,
        "capture_label": capture_label,
        "triangles": triangles,
        "texture_spec": texture_spec,
        "gpu_minutes": gpu_minutes,
        "qa_status": qa_status,
        "stills": copied_stills,
        "missing_stills": missing_stills,
        "videos": video_info,
    }
    stats_path = out_dir / "stats.json"
    stats_path.write_text(json.dumps(stats, indent=2), encoding="utf-8")

    # 5. Write honest post.md
    tri_str = f"{triangles:,}" if isinstance(triangles, int) else "N/A"
    gmin_str = f"{gpu_minutes:.2f} min" if isinstance(gpu_minutes, (int, float)) else "N/A"
    md_lines = [
        f"# {display_name} — Red Alert 2 (2026 4K Hardware Ray-Traced Remake)",
        "",
        f"> **Capture Disclosure:** {capture_label}.",
        "",
        "## Technical Specs",
        f"- **Element ID:** `{args.id.lower()}` (`{args.faction.lower()}`)",
        f"- **Triangle Count:** {tri_str} tris (game-ready asset mesh)",
        f"- **Texture Spec:** {texture_spec}",
        f"- **QA Gate:** `{qa_status}`",
        f"- **RTX 4090 GPU Time:** {gmin_str}",
        f"- **Published:** {now_utc}",
        "",
    ]
    if args.notes:
        md_lines += ["## Production Notes", args.notes, ""]

    md_lines.append("## Media Pack")
    for s in copied_stills:
        md_lines.append(f"- `{s['file']}` ({s['resolution'][0]}x{s['resolution'][1]})")
    for k, v in video_info.items():
        md_lines.append(f"- `{v['file']}` ({k}, {v.get('codec', v.get('encoder', ''))}, {v['bytes'] // 1024:,} KB)")
    if missing_stills:
        md_lines += ["", f"_Note: stills not present in this package: {', '.join(missing_stills)}_"]

    md_lines += [
        "",
        "## Suggested Social Copy",
        f"Rebuilding **{display_name}** from *Command & Conquer: Red Alert 2* (2000) for 2026 in 4K — "
        f"{tri_str} triangles, {texture_spec}. ({capture_label}.)",
        "",
    ]
    post_path = out_dir / "post.md"
    post_path.write_text("\n".join(md_lines), encoding="utf-8")

    # 6. Rebuild index.md
    index_path = rebuild_social_index(social_root)

    print(
        f"[publish] OK | {args.faction}/{args.id} -> {out_dir} | "
        f"stills={len(copied_stills)}/6 | videos={len(video_info)} | index={index_path}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
