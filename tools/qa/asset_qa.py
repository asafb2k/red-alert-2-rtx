#!/usr/bin/env python3
"""
Automated 3D Asset Geometry, PBR Texture & Readability QA Gate (asset_qa.py)
============================================================================
Inspects exported .glb + PBR textures (_alb, _nrm, _orm, _ems, _hcm) + renders
using D:\\RA2-Graphics\\venv\\Scripts\\python.exe (numpy, pillow, trimesh, pygltflib).

Checks:
  1. Triangle count vs class budget (reads manifest.csv or CLI args)
  2. Non-manifold edges (edges shared by > 2 faces) & degenerate triangles
  3. Primitive detector: flags if > 15% of faces belong to raw axis-aligned
     un-subdivided 6-face boxes!
  4. Required PBR maps at expected resolution (>= 2048, >= 4096 for hero assets):
       - Roughness (_orm G-channel) stddev >= 0.08 (no flat plastic!)
       - Normal map (_nrm XY) non-flat stddev >= 0.03 & valid tangent Z (+B > 0.5)
       - Team-color mask (_hcm) coverage >= 8% for faction assets
  5. Required rig/socket node names present in GLB node hierarchy
  6. Optional 4K render presence & non-blank readability check

Outputs JSON report (default: review/qa_report.json) and exits 0 (PASS) or 1 (FAIL).
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import os
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np
import trimesh
from PIL import Image
from pygltflib import GLTF2

DEFAULT_MANIFEST_PATH = Path(__file__).resolve().parents[2] / "production" / "manifest.csv"

# Binding LOD0 triangle & texture budgets per bible/ASSET_CONTRACT.md §7 & production/manifest.csv
DEFAULT_CLASS_BUDGETS: Dict[str, Dict[str, Any]] = {
    # Canonical ASSET_CONTRACT.md §7 classes
    "infantry":       {"min_tris": 20000,  "max_tris": 45000,   "tex_res": 2048, "faction": True},
    "vehicle_light":  {"min_tris": 50000,  "max_tris": 115000,  "tex_res": 4096, "faction": True},
    "projectile":     {"min_tris": 15000,  "max_tris": 100000,  "tex_res": 4096, "faction": True},
    "vehicle_mbt":    {"min_tris": 100000, "max_tris": 210000,  "tex_res": 4096, "faction": True},
    "vehicle_heavy":  {"min_tris": 160000, "max_tris": 340000,  "tex_res": 4096, "faction": True},
    "naval":          {"min_tris": 160000, "max_tris": 340000,  "tex_res": 4096, "faction": True},
    "aircraft":       {"min_tris": 55000,  "max_tris": 140000,  "tex_res": 4096, "faction": True},
    "capital_air":    {"min_tris": 260000, "max_tris": 650000,  "tex_res": 4096, "faction": True},
    "capital_naval":  {"min_tris": 260000, "max_tris": 650000,  "tex_res": 4096, "faction": True},
    "building":       {"min_tris": 130000, "max_tris": 550000,  "tex_res": 4096, "faction": True},
    "defense":        {"min_tris": 130000, "max_tris": 550000,  "tex_res": 4096, "faction": True},
    "tech":           {"min_tris": 130000, "max_tris": 550000,  "tex_res": 4096, "faction": False},
    "infrastructure": {"min_tris": 100000, "max_tris": 550000,  "tex_res": 4096, "faction": False},
    "superweapon":    {"min_tris": 450000, "max_tris": 2200000, "tex_res": 4096, "faction": True},
    "landmark":       {"min_tris": 450000, "max_tris": 2200000, "tex_res": 4096, "faction": False},
    "civ_vehicle":    {"min_tris": 35000,  "max_tris": 90000,   "tex_res": 4096, "faction": False},
    "civ_building":   {"min_tris": 70000,  "max_tris": 275000,  "tex_res": 4096, "faction": False},
    "nature":         {"min_tris": 2000,   "max_tris": 160000,  "tex_res": 2048, "faction": False},
    "prop":           {"min_tris": 1500,   "max_tris": 160000,  "tex_res": 2048, "faction": False},
    "terrain":        {"min_tris": 0,      "max_tris": 600000,  "tex_res": 4096, "faction": False},
    "vfx":            {"min_tris": 0,      "max_tris": 120000,  "tex_res": 1024, "faction": False},
    # Legacy aliases (mapped cleanly to ASSET_CONTRACT.md bands)
    "hero_vehicle":   {"min_tris": 100000, "max_tris": 340000,  "tex_res": 4096, "faction": True},
    "vehicle":        {"min_tris": 50000,  "max_tris": 210000,  "tex_res": 4096, "faction": True},
    "hero_building":  {"min_tris": 130000, "max_tris": 550000,  "tex_res": 4096, "faction": True},
}


def load_manifest_row(manifest_path: Optional[Path], element_id: Optional[str]) -> Dict[str, str]:
    if not manifest_path or not element_id or not manifest_path.is_file():
        return {}
    eid_low = element_id.strip().lower()
    with manifest_path.open("r", encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        for row in reader:
            for col in ("id", "element_id", "asset_id", "code", "slug"):
                if col in row and row[col] and row[col].strip().lower() == eid_low:
                    return {k.strip().lower(): (v.strip() if v else "") for k, v in row.items() if k}
    return {}


def inspect_glb_geometry(glb_path: Path, max_raw_box_ratio: float = 0.15) -> Dict[str, Any]:
    """Analyze GLB meshes for triangle count, non-manifold edges, raw 6-face boxes, and GLTF nodes."""
    gltf = GLTF2().load(str(glb_path))
    node_names = [n.name for n in (gltf.nodes or []) if n.name]

    loaded = trimesh.load(str(glb_path), force="scene")
    if isinstance(loaded, trimesh.Trimesh):
        meshes = [loaded]
    elif isinstance(loaded, trimesh.Scene):
        meshes = []
        for node_name in loaded.graph.nodes_geometry:
            tf, geom_name = loaded.graph[node_name]
            geom = loaded.geometry[geom_name]
            if isinstance(geom, trimesh.Trimesh):
                m = geom.copy()
                m.apply_transform(tf)
                meshes.append(m)
    else:
        meshes = []

    if not meshes:
        return {
            "error": "No triangle meshes found in GLB",
            "node_names": node_names,
            "triangle_count": 0,
        }

    total_tris = 0
    total_verts = 0
    non_manifold_edges = 0
    boundary_edges = 0
    degenerate_tris = 0
    raw_box_faces = 0
    raw_box_components = 0
    total_components = 0
    bbox_min = np.array([np.inf, np.inf, np.inf], dtype=np.float64)
    bbox_max = np.array([-np.inf, -np.inf, -np.inf], dtype=np.float64)

    for mesh in meshes:
        if len(mesh.faces) == 0:
            continue
        total_tris += int(len(mesh.faces))
        total_verts += int(len(mesh.vertices))

        b = mesh.bounds
        bbox_min = np.minimum(bbox_min, b[0])
        bbox_max = np.maximum(bbox_max, b[1])

        # Non-manifold edges: edges shared by > 2 faces
        edges_sorted = np.sort(mesh.edges, axis=1)
        if len(edges_sorted) > 0:
            _, counts = np.unique(edges_sorted, axis=0, return_counts=True)
            non_manifold_edges += int(np.sum(counts > 2))
            boundary_edges += int(np.sum(counts == 1))

        # Degenerate zero-area faces
        areas = mesh.area_faces
        degenerate_tris += int(np.sum(areas < 1e-10))

        # Primitive detector: split into connected components and detect raw axis-aligned 6-face boxes
        try:
            comps = mesh.split(only_watertight=False)
        except Exception:
            comps = [mesh]

        for comp in comps:
            total_components += 1
            n_faces = len(comp.faces)
            if n_faces != 12:
                continue
            # Check unique vertex positions (accounting for split UV/hard-normal vertices)
            rounded_verts = np.unique(np.round(comp.vertices, decimals=4), axis=0)
            if len(rounded_verts) != 8:
                continue
            # Check if all face normals are axis-aligned (|dot(n, X/Y/Z)| > 0.995)
            normals = comp.face_normals
            max_axis_align = np.max(np.abs(normals), axis=1)
            if np.all(max_axis_align > 0.995):
                # Also verify vertices lie strictly on bounding box corners (raw un-beveled box)
                cb = comp.bounds
                ext = cb[1] - cb[0]
                if np.all(ext > 1e-6):
                    on_min = np.isclose(rounded_verts, cb[0], atol=1e-3)
                    on_max = np.isclose(rounded_verts, cb[1], atol=1e-3)
                    if np.all(on_min | on_max):
                        raw_box_components += 1
                        raw_box_faces += n_faces

    raw_box_ratio = (raw_box_faces / total_tris) if total_tris > 0 else 0.0
    dims = (bbox_max - bbox_min).tolist() if np.all(np.isfinite(bbox_min)) else [0.0, 0.0, 0.0]

    return {
        "node_names": node_names,
        "mesh_count": len(meshes),
        "component_count": total_components,
        "triangle_count": total_tris,
        "vertex_count": total_verts,
        "non_manifold_edges": non_manifold_edges,
        "boundary_edges": boundary_edges,
        "degenerate_tris": degenerate_tris,
        "raw_box_components": raw_box_components,
        "raw_box_faces": raw_box_faces,
        "raw_box_face_ratio": round(raw_box_ratio, 4),
        "raw_box_limit": max_raw_box_ratio,
        "bbox_meters": [round(float(d), 3) for d in dims],
    }


def discover_textures(tex_dir: Optional[Path], explicit: Dict[str, Optional[str]]) -> Dict[str, Optional[Path]]:
    """Locate PBR texture maps (_alb, _nrm, _orm, _ems, _hcm)."""
    slots = ("alb", "nrm", "orm", "ems", "hcm")
    result: Dict[str, Optional[Path]] = {s: None for s in slots}
    for s in slots:
        if explicit.get(s):
            p = Path(explicit[s])
            if p.is_file():
                result[s] = p

    if tex_dir and tex_dir.is_dir():
        exts = (".png", ".tga", ".webp", ".tif", ".tiff", ".jpg", ".jpeg")
        files = sorted(p for p in tex_dir.iterdir() if p.is_file() and p.suffix.lower() in exts)
        aliases = {
            "alb": ("_alb", "_albedo", "_basecolor", "_diffuse"),
            "nrm": ("_nrm", "_normal", "_norm"),
            "orm": ("_orm", "_rma", "_mrao"),
            "ems": ("_ems", "_emissive", "_emit"),
            "hcm": ("_hcm", "_teamcolor", "_housemask", "_mask"),
        }
        for s in slots:
            if result[s] is not None:
                continue
            for f in files:
                stem = f.stem.lower()
                if any(stem.endswith(a) or f"{a}_" in stem for a in aliases[s]):
                    result[s] = f
                    break
    return result


def inspect_textures(
    tex_map: Dict[str, Optional[Path]],
    expected_res: int,
    is_faction_asset: bool,
    require_emissive: bool,
    min_rough_std: float = 0.08,
    min_nrm_xy_std: float = 0.03,
    min_hcm_cov: float = 0.08,
) -> Tuple[Dict[str, Any], List[str], List[str]]:
    """Inspect PBR maps for resolution, roughness variation, normal richness, and team-color mask."""
    report: Dict[str, Any] = {}
    errors: List[str] = []
    warnings: List[str] = []

    required = ["alb", "nrm", "orm"]
    if is_faction_asset:
        required.append("hcm")
    if require_emissive:
        required.append("ems")

    for slot in ("alb", "nrm", "orm", "ems", "hcm"):
        path = tex_map.get(slot)
        if path is None:
            report[slot] = {"present": False}
            if slot in required:
                errors.append(f"Missing required PBR texture map: _{slot}")
            continue

        img = Image.open(path)
        w, h = img.size
        arr = np.asarray(img.convert("RGB"), dtype=np.float32) / 255.0
        entry: Dict[str, Any] = {
            "present": True,
            "path": str(path),
            "resolution": [w, h],
            "expected_min_res": expected_res,
            "res_ok": (w >= expected_res and h >= expected_res),
        }
        if not entry["res_ok"]:
            errors.append(f"Texture _{slot} ({path.name}) resolution {w}x{h} < required {expected_res}x{expected_res}")

        if slot == "alb":
            luma = 0.2126 * arr[:, :, 0] + 0.7152 * arr[:, :, 1] + 0.0722 * arr[:, :, 2]
            entry["luma_mean"] = round(float(luma.mean()), 4)
            entry["luma_std"] = round(float(luma.std()), 4)
            if entry["luma_std"] < 0.02:
                warnings.append(f"Albedo _{slot} has very low luminance stddev ({entry['luma_std']:.4f})")

        elif slot == "orm":
            ao = arr[:, :, 0]
            rough = arr[:, :, 1]
            metal = arr[:, :, 2]
            r_std = float(rough.std())
            entry["ao_mean"] = round(float(ao.mean()), 4)
            entry["roughness_mean"] = round(float(rough.mean()), 4)
            entry["roughness_std"] = round(r_std, 4)
            entry["metallic_mean"] = round(float(metal.mean()), 4)
            entry["roughness_ok"] = r_std >= min_rough_std
            if not entry["roughness_ok"]:
                errors.append(
                    f"Roughness map (_orm G-channel) stddev {r_std:.4f} < {min_rough_std:.2f} (flat plastic surface!)"
                )

        elif slot == "nrm":
            nx = arr[:, :, 0] * 2.0 - 1.0
            ny = arr[:, :, 1] * 2.0 - 1.0
            nz = arr[:, :, 2]
            xy_std = math.sqrt(float(nx.std()) ** 2 + float(ny.std()) ** 2)
            z_mean = float(nz.mean())
            entry["xy_std"] = round(xy_std, 4)
            entry["z_mean"] = round(z_mean, 4)
            entry["normal_ok"] = (xy_std >= min_nrm_xy_std) and (z_mean > 0.5)
            if xy_std < min_nrm_xy_std:
                errors.append(f"Normal map (_nrm) XY stddev {xy_std:.4f} < {min_nrm_xy_std:.3f} (flat/blank normal map)")
            if z_mean <= 0.5:
                errors.append(f"Normal map (_nrm) blue channel mean {z_mean:.3f} <= 0.5 (invalid tangent-space normal)")

        elif slot == "hcm":
            mask = np.max(arr, axis=2)
            cov = float(np.mean(mask > 0.25))
            entry["coverage"] = round(cov, 4)
            entry["coverage_ok"] = (not is_faction_asset) or (cov >= min_hcm_cov)
            if is_faction_asset and cov < min_hcm_cov:
                errors.append(
                    f"Team-color mask (_hcm) coverage {cov * 100:.2f}% < required {min_hcm_cov * 100:.1f}% for faction asset"
                )
            elif cov > 0.85:
                warnings.append(f"Team-color mask (_hcm) covers {cov * 100:.1f}% of UV space (check for unintended spill)")

        elif slot == "ems":
            peak = float(arr.max())
            active_cov = float(np.mean(np.max(arr, axis=2) > 0.05))
            entry["peak"] = round(peak, 4)
            entry["active_coverage"] = round(active_cov, 4)

        report[slot] = entry

    return report, errors, warnings


def inspect_renders(renders_dir: Optional[Path]) -> Tuple[Dict[str, Any], List[str], List[str]]:
    if not renders_dir or not renders_dir.is_dir():
        return {}, [], []
    report: Dict[str, Any] = {}
    errors: List[str] = []
    warnings: List[str] = []
    pngs = sorted(renders_dir.glob("*.png"))
    for p in pngs:
        img = Image.open(p).convert("RGB")
        w, h = img.size
        arr = np.asarray(img, dtype=np.float32)
        std = float(arr.std())
        report[p.name] = {"resolution": [w, h], "std": round(std, 2), "non_blank": std > 5.0}
        if std <= 5.0:
            errors.append(f"Render {p.name} appears blank/solid (stddev={std:.2f})")
    return report, errors, warnings


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Automated 3D asset geometry, texture & readability QA gate")
    parser.add_argument("--glb", required=True, help="Path to exported .glb mesh")
    parser.add_argument("--element", default="", help="Element ID (e.g. sov_rhino_tank)")
    parser.add_argument("--asset-class", default="vehicle_mbt", choices=sorted(DEFAULT_CLASS_BUDGETS.keys()))
    parser.add_argument("--hero", action="store_true", help="Enforce 4096 hero texture resolution")
    parser.add_argument("--manifest", default="", help="Optional manifest.csv (auto-discovers production/manifest.csv)")
    parser.add_argument("--min-tris", type=int, default=None)
    parser.add_argument("--max-tris", type=int, default=None)
    parser.add_argument("--max-non-manifold", type=int, default=0)
    parser.add_argument("--max-raw-box-ratio", type=float, default=0.15)
    parser.add_argument("--textures-dir", default="", help="Directory containing _alb/_nrm/_orm/_ems/_hcm maps")
    parser.add_argument("--alb", default="")
    parser.add_argument("--nrm", default="")
    parser.add_argument("--orm", default="")
    parser.add_argument("--ems", default="")
    parser.add_argument("--hcm", default="")
    parser.add_argument("--expected-res", type=int, default=None, help="Override minimum texture resolution")
    parser.add_argument("--no-faction", action="store_true", help="Disable >=8% team-color _hcm requirement")
    parser.add_argument("--require-emissive", action="store_true")
    parser.add_argument("--required-nodes", default="", help="Comma-separated required GLB rig/socket node names")
    parser.add_argument("--renders-dir", default="", help="Optional directory of rendered review PNGs")
    parser.add_argument("--out", default="", help="Output JSON report path (default: <glb_dir>/review/qa_report.json)")
    args = parser.parse_args(argv)

    glb_path = Path(args.glb)
    if not glb_path.is_file():
        print(f"[qa] ERROR: GLB not found: {glb_path}", file=sys.stderr)
        return 2

    manifest_path = Path(args.manifest) if args.manifest else (DEFAULT_MANIFEST_PATH if DEFAULT_MANIFEST_PATH.is_file() else None)
    mrow = load_manifest_row(manifest_path, args.element or glb_path.stem)

    asset_class = mrow.get("asset_class") or mrow.get("class") or args.asset_class
    if asset_class not in DEFAULT_CLASS_BUDGETS:
        asset_class = args.asset_class
    budget = dict(DEFAULT_CLASS_BUDGETS[asset_class])

    # Honor manifest target_lod0_tris when explicitly specified (e.g. 30k wall segments or 480k conyards)
    target_tris = 0
    if mrow.get("target_lod0_tris"):
        try:
            target_tris = int(float(mrow["target_lod0_tris"]))
        except ValueError:
            target_tris = 0

    default_min = int(mrow.get("min_tris") or budget["min_tris"])
    default_max = int(mrow.get("max_tris") or budget["max_tris"])
    if target_tris > 0 and not mrow.get("min_tris") and not mrow.get("max_tris"):
        default_min = min(default_min, int(target_tris * 0.60))
        default_max = max(default_max, int(target_tris * 1.35))

    min_tris = args.min_tris if args.min_tris is not None else default_min
    max_tris = args.max_tris if args.max_tris is not None else default_max

    expected_res = args.expected_res
    if expected_res is None:
        tex_sets = mrow.get("texture_sets", "").upper()
        if args.hero or asset_class.startswith("hero_") or mrow.get("tier", "").lower() == "hero":
            expected_res = 4096
        elif mrow.get("tex_res"):
            expected_res = int(mrow["tex_res"])
        elif tex_sets and ("4K" not in tex_sets) and ("2K" in tex_sets):
            expected_res = 2048
        else:
            expected_res = int(budget["tex_res"])

    is_faction = (not args.no_faction) and bool(budget["faction"])
    if mrow.get("faction", "").lower() in ("neutral", "none", "env", "terrain", "prop", "civ"):
        is_faction = False

    req_nodes_str = args.required_nodes or mrow.get("required_nodes", "") or mrow.get("sockets", "")
    required_nodes = [n.strip() for n in req_nodes_str.replace(";", ",").split(",") if n.strip()]

    errors: List[str] = []
    warnings: List[str] = []

    # 1. Geometry inspection
    geom = inspect_glb_geometry(glb_path, max_raw_box_ratio=args.max_raw_box_ratio)
    if "error" in geom:
        errors.append(geom["error"])
    else:
        tris = geom["triangle_count"]
        if tris < min_tris:
            errors.append(f"Triangle count {tris:,} < class minimum {min_tris:,} ({asset_class})")
        if tris > max_tris:
            errors.append(f"Triangle count {tris:,} > class maximum {max_tris:,} ({asset_class})")
        if geom["non_manifold_edges"] > args.max_non_manifold:
            errors.append(
                f"Non-manifold edges {geom['non_manifold_edges']} > allowed {args.max_non_manifold}"
            )
        if geom["raw_box_face_ratio"] > args.max_raw_box_ratio:
            errors.append(
                f"Primitive box detector failed: {geom['raw_box_face_ratio']*100:.1f}% of faces "
                f"({geom['raw_box_components']} components) are raw un-subdivided 6-face boxes "
                f"(limit {args.max_raw_box_ratio*100:.0f}%)"
            )
        if geom["degenerate_tris"] > 0:
            warnings.append(f"Mesh contains {geom['degenerate_tris']} zero-area degenerate triangles")

    # 2. Required GLB rig/socket nodes
    present_nodes = set(geom.get("node_names", []))
    missing_nodes = [n for n in required_nodes if n not in present_nodes]
    if missing_nodes:
        errors.append(f"Missing required GLB rig/socket nodes: {', '.join(missing_nodes)}")

    # 3. Textures inspection
    tex_dir = Path(args.textures_dir) if args.textures_dir else None
    tex_map = discover_textures(
        tex_dir,
        {"alb": args.alb, "nrm": args.nrm, "orm": args.orm, "ems": args.ems, "hcm": args.hcm},
    )
    tex_report, tex_errs, tex_warns = inspect_textures(
        tex_map=tex_map,
        expected_res=expected_res,
        is_faction_asset=is_faction,
        require_emissive=args.require_emissive,
    )
    errors.extend(tex_errs)
    warnings.extend(tex_warns)

    # 4. Renders inspection (if provided)
    renders_dir = Path(args.renders_dir) if args.renders_dir else None
    renders_report, ren_errs, ren_warns = inspect_renders(renders_dir)
    errors.extend(ren_errs)
    warnings.extend(ren_warns)

    passed = len(errors) == 0
    report = {
        "schema_version": 1,
        "timestamp_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "element": args.element or glb_path.stem,
        "asset_class": asset_class,
        "glb": str(glb_path),
        "status": "PASS" if passed else "FAIL",
        "budget": {
            "min_tris": min_tris,
            "max_tris": max_tris,
            "expected_tex_res": expected_res,
            "is_faction_asset": is_faction,
            "max_raw_box_ratio": args.max_raw_box_ratio,
        },
        "geometry": geom,
        "sockets": {
            "required": required_nodes,
            "missing": missing_nodes,
            "present_count": len(present_nodes),
        },
        "textures": tex_report,
        "renders": renders_report,
        "errors": errors,
        "warnings": warnings,
    }

    out_path = Path(args.out) if args.out else (glb_path.parent / "review" / "qa_report.json")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=2), encoding="utf-8")

    print(f"[qa] {report['status']} | element={report['element']} | tris={geom.get('triangle_count', 0):,} | report={out_path}")
    for w in warnings:
        print(f"  [WARN] {w}")
    for e in errors:
        print(f"  [FAIL] {e}")

    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
