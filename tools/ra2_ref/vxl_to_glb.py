#!/usr/bin/env python3
"""
vxl_to_glb.py — Convert Local Extracted RA2 .VXL + .HVA Voxels into .GLB Meshes
===============================================================================
Reads locally extracted Westwood Red Alert 2 `.vxl` + `.hva` voxel models and
`unittem.pal` from `D:\\RA2-Graphics\\ra2_extracted\\` (NEVER touches Steam install
or commits EA files to git) and builds exposed-face culled voxel `.glb` meshes in:
  `D:\\RA2-Graphics\\ra2_extracted\\ref_glb\\<id>_2000.glb`

Purpose (per bible/ASSET_CONTRACT.md §12.5):
  Enables authentic like-for-like 2000-Original vs 2026-4K renders lit by the
  exact same Blender Cycles / Vulkan RT studio & RTS camera rig!

Features:
  - Composites hull (`<img_id>.vxl`) + turret (`<img_id>tur.vxl`) + barrel
    (`<img_id>barl.vxl`) using their HVA frame-0 transform matrices!
  - Emits ONLY exposed exterior voxel faces (culling all buried interior faces),
    producing crisp, flat-shaded voxel cubes with exact per-face vertex colors
    from `unittem.pal` + faction house-color remapping (indices 16..31).
  - Centers XY footprint at origin, grounds min Z at z=0, converts Blender/RA2
    Z-up (+X forward, +Y left, +Z up) cleanly into glTF Y-up meters!
"""

from __future__ import annotations

import argparse
import json
import os
import struct
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np
import trimesh

# Reuse proven VXL/HVA/PAL decoders from sibling extract_ra2_ref.py
sys.path.insert(0, str(Path(__file__).resolve().parent))
import extract_ra2_ref as ex

DEFAULT_EXTRACTED_DIR = Path(os.environ.get("RA2R_DATA", r"D:\RA2-Graphics")) / "ra2_extracted"

# Default voxel units to convert when --ids is omitted (matches HERO_DEFAULT_IDS + all extracted VXLs)
DEFAULT_HERO_VXL_IDS = [
    "HTNK",   # Rhino Heavy Tank
    "APOC",   # Apocalypse Tank (mtnk.vxl)
    "MTNK",   # Grizzly Battle Tank (gtnk.vxl)
    "SREF",   # Prism Tank
    "ZEP",    # Kirov Airship
    "TTNK",   # Tesla Tank
    "V3",     # V3 Rocket Launcher
    "FV",     # IFV
    "MGTK",   # Mirage Tank
    "HARV",   # War Miner
    "CMIN",   # Chrono Miner
    "DRON",   # Terror Drone
    "DRED",   # Dreadnought
    "CARRIER",# Aircraft Carrier
    "AEGIS",  # Aegis Cruiser
    "ORCA",   # Harrier
    "BEAG",   # Black Eagle
]

# Six unit-cube neighbor offsets and their outward CCW quad corner offsets in [0, 1]^3
_FACE_DEFS: List[Tuple[Tuple[int, int, int], List[Tuple[int, int, int]]]] = [
    ((+1,  0,  0), [(1, 0, 0), (1, 1, 0), (1, 1, 1), (1, 0, 1)]),  # +X
    ((-1,  0,  0), [(0, 1, 0), (0, 0, 0), (0, 0, 1), (0, 1, 1)]),  # -X
    (( 0, +1,  0), [(1, 1, 0), (0, 1, 0), (0, 1, 1), (1, 1, 1)]),  # +Y
    (( 0, -1,  0), [(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)]),  # -Y
    (( 0,  0, +1), [(0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]),  # +Z
    (( 0,  0, -1), [(0, 1, 0), (1, 1, 0), (1, 0, 0), (0, 0, 0)]),  # -Z
]


def _parse_vxl_grids(
    vxl_bytes: bytes,
    hva_mats: Optional[List[np.ndarray]] = None,
) -> List[Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]]:
    """
    Parse VXL into a list of per-limb 3D occupancy/color grids:
      (grid_uint8[sx, sy, sz], min_b[3], scale[3], rot[3,3], trans[3])
    """
    if len(vxl_bytes) < 802 or not vxl_bytes.startswith(b"Voxel Animation"):
        raise ValueError("Invalid VXL header")

    _magic, _pal_cnt, num_limbs, _num_limbs2, body_size = struct.unpack_from("<16s4I", vxl_bytes, 0)
    header_end = 34 + 768
    body_start = header_end + num_limbs * 28
    tailers_start = body_start + body_size

    limbs: List[Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]] = []
    for limb_idx in range(num_limbs):
        toff = tailers_start + limb_idx * 92
        if toff + 92 > len(vxl_bytes):
            break
        span_start_off, span_end_off, span_data_off = struct.unpack_from("<3I", vxl_bytes, toff)
        det = struct.unpack_from("<f", vxl_bytes, toff + 12)[0]
        vxl_mat = np.array(struct.unpack_from("<12f", vxl_bytes, toff + 16), dtype=np.float32).reshape(3, 4)
        min_b = np.array(struct.unpack_from("<3f", vxl_bytes, toff + 64), dtype=np.float32)
        max_b = np.array(struct.unpack_from("<3f", vxl_bytes, toff + 76), dtype=np.float32)
        sx, sy, sz, _ntype = struct.unpack_from("<4B", vxl_bytes, toff + 88)
        if sx == 0 or sy == 0 or sz == 0:
            continue

        grid = np.zeros((sx, sy, sz), dtype=np.uint8)
        num_cols = sx * sy
        starts = np.frombuffer(vxl_bytes, dtype="<i4", count=num_cols, offset=body_start + span_start_off)
        ends = np.frombuffer(vxl_bytes, dtype="<i4", count=num_cols, offset=body_start + span_end_off)
        data_base = body_start + span_data_off

        for col in range(num_cols):
            st = int(starts[col])
            en = int(ends[col])
            if st < 0 or en < 0:
                continue
            cx = col % sx
            cy = col // sx
            p = data_base + st
            p_end = data_base + en
            z = 0
            while z < sz and p <= p_end and p < len(vxl_bytes):
                skip = vxl_bytes[p]
                p += 1
                z += skip
                if z >= sz or p >= len(vxl_bytes):
                    break
                count = vxl_bytes[p]
                p += 1
                for _ in range(count):
                    if p + 1 >= len(vxl_bytes):
                        break
                    color_idx = vxl_bytes[p]
                    p += 2
                    if z < sz and color_idx != 0:
                        grid[cx, cy, z] = color_idx
                    z += 1
                p += 1

        scale = (max_b - min_b) / np.array([sx, sy, sz], dtype=np.float32)
        if hva_mats and limb_idx < len(hva_mats):
            mat = hva_mats[limb_idx]
            rot = mat[:, :3]
            t_scale = scale * (det if abs(det) > 1e-6 else (1.0 / 12.0)) * 12.0
            trans = mat[:, 3] * t_scale
        else:
            rot = vxl_mat[:, :3]
            trans = vxl_mat[:, 3] * scale

        limbs.append((grid, min_b, scale, rot, trans))
    return limbs


def _mesh_limb_exposed_faces(
    grid: np.ndarray,
    min_b: np.ndarray,
    scale: np.ndarray,
    rot: np.ndarray,
    trans: np.ndarray,
    palette_rgba: np.ndarray,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """
    Build exposed-face culled triangle mesh for a single VXL limb.
    Returns (vertices[V, 3] float32, faces[F, 3] int32, vertex_colors[V, 4] uint8).
    """
    sx, sy, sz = grid.shape
    occ = grid > 0
    padded = np.zeros((sx + 2, sy + 2, sz + 2), dtype=bool)
    padded[1:-1, 1:-1, 1:-1] = occ

    verts_chunks: List[np.ndarray] = []
    faces_chunks: List[np.ndarray] = []
    cols_chunks: List[np.ndarray] = []
    v_offset = 0

    for (dx, dy, dz), corners in _FACE_DEFS:
        # Neighbor occupancy shifted in direction (dx, dy, dz)
        nbr = padded[1 + dx : 1 + dx + sx, 1 + dy : 1 + dy + sy, 1 + dz : 1 + dz + sz]
        exposed = occ & (~nbr)
        xs, ys, zs = np.nonzero(exposed)
        n_quads = len(xs)
        if n_quads == 0:
            continue

        c_idx = grid[xs, ys, zs]
        rgba = palette_rgba[c_idx]  # (n_quads, 4)

        base_xyz = np.stack([xs, ys, zs], axis=-1).astype(np.float32)  # (n_quads, 3)
        quad_corners = np.array(corners, dtype=np.float32)  # (4, 3)
        # (n_quads, 4, 3) -> world coords
        local_v = min_b[None, None, :] + (base_xyz[:, None, :] + quad_corners[None, :, :]) * scale[None, None, :]
        world_v = local_v @ rot.T + trans[None, None, :]
        world_v = world_v.reshape(-1, 3)

        # Two triangles per quad: (0, 1, 2) and (0, 2, 3)
        q_idx = np.arange(n_quads, dtype=np.int32) * 4 + v_offset
        t0 = np.stack([q_idx, q_idx + 1, q_idx + 2], axis=-1)
        t1 = np.stack([q_idx, q_idx + 2, q_idx + 3], axis=-1)
        tris = np.concatenate([t0, t1], axis=0)

        v_cols = np.repeat(rgba, 4, axis=0)

        verts_chunks.append(world_v)
        faces_chunks.append(tris)
        cols_chunks.append(v_cols)
        v_offset += n_quads * 4

    if not verts_chunks:
        return (
            np.zeros((0, 3), dtype=np.float32),
            np.zeros((0, 3), dtype=np.int32),
            np.zeros((0, 4), dtype=np.uint8),
        )
    return (
        np.concatenate(verts_chunks, axis=0),
        np.concatenate(faces_chunks, axis=0),
        np.concatenate(cols_chunks, axis=0),
    )


def build_voxel_glb(
    parts: List[Tuple[str, bytes, Optional[bytes]]],
    palette_rgba: np.ndarray,
    out_glb: Path,
    voxel_to_meters: float = 0.145,
) -> Dict[str, Any]:
    """
    Composite hull/turret/barrel VXL+HVA parts into one clean glTF Y-up .glb
    (preserving separate named nodes `HULL`, `TURRET`, `BARREL`!).
    """
    part_meshes: List[Tuple[str, np.ndarray, np.ndarray, np.ndarray]] = []
    all_min = np.array([np.inf, np.inf, np.inf], dtype=np.float32)
    all_max = np.array([-np.inf, -np.inf, -np.inf], dtype=np.float32)

    for part_name, vxl_b, hva_b in parts:
        hva_mats = ex.parse_hva(hva_b) if hva_b else None
        limbs = _parse_vxl_grids(vxl_b, hva_mats=hva_mats)
        p_verts: List[np.ndarray] = []
        p_faces: List[np.ndarray] = []
        p_cols: List[np.ndarray] = []
        v_off = 0
        for grid, min_b, scale, rot, trans in limbs:
            v, f, c = _mesh_limb_exposed_faces(grid, min_b, scale, rot, trans, palette_rgba)
            if len(v) == 0:
                continue
            p_verts.append(v)
            p_faces.append(f + v_off)
            p_cols.append(c)
            v_off += len(v)
        if not p_verts:
            continue
        vv = np.concatenate(p_verts, axis=0) * float(voxel_to_meters)
        ff = np.concatenate(p_faces, axis=0)
        cc = np.concatenate(p_cols, axis=0)
        all_min = np.minimum(all_min, vv.min(axis=0))
        all_max = np.maximum(all_max, vv.max(axis=0))
        part_meshes.append((part_name, vv, ff, cc))

    if not part_meshes:
        raise ValueError("No voxel faces produced")

    # Center XY at 0 and ground min Z at 0 (RA2 Z-up meters)
    cx = 0.5 * (all_min[0] + all_max[0])
    cy = 0.5 * (all_min[1] + all_max[1])
    z0 = all_min[2]
    shift = np.array([cx, cy, z0], dtype=np.float32)

    # Convert Z-up (+X forward, +Y left, +Z up) -> glTF Y-up (+X, +Z, -Y)
    scene = trimesh.Scene()
    total_tris = 0
    total_verts = 0
    for part_name, vv, ff, cc in part_meshes:
        vv_centered = vv - shift
        vv_yup = np.stack([vv_centered[:, 0], vv_centered[:, 2], -vv_centered[:, 1]], axis=-1)
        mesh = trimesh.Trimesh(vertices=vv_yup, faces=ff, process=False)
        mesh.visual = trimesh.visual.ColorVisuals(mesh=mesh, vertex_colors=cc)
        mesh.visual.material = trimesh.visual.material.PBRMaterial(
            name=f"{part_name}_VoxelMat",
            metallicFactor=0.15,
            roughnessFactor=0.72,
        )
        scene.add_geometry(mesh, node_name=part_name, geom_name=part_name)
        total_tris += int(len(ff))
        total_verts += int(len(vv_yup))

    out_glb.parent.mkdir(parents=True, exist_ok=True)
    scene.export(str(out_glb))

    dims_m = (all_max - all_min).tolist()
    return {
        "glb": str(out_glb),
        "parts": [p[0] for p in part_meshes],
        "triangles": total_tris,
        "vertices": total_verts,
        "dimensions_m": [round(float(d), 3) for d in dims_m],
        "bytes": out_glb.stat().st_size,
    }


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Convert local extracted RA2 VXL+HVA voxels to glTF .glb reference meshes")
    parser.add_argument("--extracted-dir", default=str(DEFAULT_EXTRACTED_DIR), help="Directory containing ra2_catalog.json, pal/, vxl/")
    parser.add_argument("--out-dir", default="", help="Output directory (default: <extracted_dir>/ref_glb)")
    parser.add_argument("--ids", default="", help="Comma-separated RA2 IDs (e.g. HTNK,APOC,MTNK,SREF,ZEP)")
    parser.add_argument("--all", action="store_true", help="Convert all VXL entries in ra2_catalog.json (auto-extracting missing VXLs if needed)")
    parser.add_argument("--voxel-scale", type=float, default=0.145, help="Voxel unit to meters scale (default: 0.145 -> Rhino ~6.5m)")
    args = parser.parse_args(argv)

    ext_dir = Path(args.extracted_dir)
    out_dir = Path(args.out_dir) if args.out_dir else (ext_dir / "ref_glb")
    out_dir.mkdir(parents=True, exist_ok=True)

    catalog_path = ext_dir / "ra2_catalog.json"
    pal_path = ext_dir / "pal" / "unittem.pal"
    vxl_dir = ext_dir / "vxl"

    if not catalog_path.is_file() or not pal_path.is_file():
        print(f"[error] Run extract_ra2_ref.py first; missing {catalog_path} or {pal_path}", file=sys.stderr)
        return 2

    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    entries: Dict[str, Any] = catalog.get("entries", {})
    unittem_bytes = pal_path.read_bytes()

    alias_map = {
        "PTNK": "SREF",
        "4TNK": "APOC",
        "RHINO": "HTNK",
        "GRIZZLY": "MTNK",
        "KIROV": "ZEP",
    }

    if args.all:
        target_ids = [uid for uid, e in entries.items() if e.get("asset", {}).get("kind") == "vxl"]
    elif args.ids.strip():
        target_ids = [alias_map.get(x.strip().upper(), x.strip().upper()) for x in args.ids.split(",") if x.strip()]
    else:
        target_ids = list(DEFAULT_HERO_VXL_IDS)

    vfs: Optional[ex.Ra2MixVirtualFS] = None
    converted: List[Dict[str, Any]] = []
    skipped: List[str] = []

    for uid in dict.fromkeys(target_ids):
        entry = entries.get(uid)
        if not entry or entry.get("asset", {}).get("kind") != "vxl":
            skipped.append(uid)
            continue

        files = entry["asset"]["files"]
        parts: List[Tuple[str, bytes, Optional[bytes]]] = []

        for node_name, vkey, hkey in (
            ("HULL", "hull_vxl", "hull_hva"),
            ("TURRET", "turret_vxl", "turret_hva"),
            ("BARREL", "barrel_vxl", "barrel_hva"),
        ):
            if vkey not in files:
                continue
            vname = files[vkey]["name"]
            vpath = vxl_dir / vname
            if not vpath.is_file():
                # Read-only fallback from MIX if not extracted yet
                if vfs is None:
                    vfs = ex.Ra2MixVirtualFS(Path(ex.DEFAULT_STEAM_DIR), include_yr=True)
                vdata, _ = vfs.read_file(vname)
                if vdata is None:
                    continue
                vxl_dir.mkdir(parents=True, exist_ok=True)
                vpath.write_bytes(vdata)
            else:
                vdata = vpath.read_bytes()

            hdata = None
            if hkey in files:
                hname = files[hkey]["name"]
                hpath = vxl_dir / hname
                if hpath.is_file():
                    hdata = hpath.read_bytes()
                elif vfs is not None:
                    hd, _ = vfs.read_file(hname)
                    if hd is not None:
                        hpath.write_bytes(hd)
                        hdata = hd
            parts.append((node_name, vdata, hdata))

        if not parts:
            skipped.append(uid)
            continue

        faction = entry.get("faction", "neutral")
        house_rgb = ex.HOUSE_COLORS.get(faction, ex.HOUSE_COLORS["neutral"])
        pal_rgba = ex.load_palette(unittem_bytes, house_rgb=house_rgb)

        out_glb = out_dir / f"{uid.lower()}_2000.glb"
        res = build_voxel_glb(parts, pal_rgba, out_glb, voxel_to_meters=args.voxel_scale)
        res["id"] = uid
        res["name"] = entry.get("name", uid)
        res["faction"] = faction
        converted.append(res)
        print(
            f"[vxl_to_glb] {uid:<8} ({res['name']:<20}) -> {out_glb.name:<16} "
            f"tris={res['triangles']:>6,} parts={res['parts']} dims={res['dimensions_m']}m"
        )

    manifest_out = out_dir / "ref_glb_index.json"
    manifest_out.write_text(
        json.dumps({"count": len(converted), "converted": converted, "skipped": skipped}, indent=2),
        encoding="utf-8",
    )
    print(f"[vxl_to_glb] Converted {len(converted)} voxel GLBs -> {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
