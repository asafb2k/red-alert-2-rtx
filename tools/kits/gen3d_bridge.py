#!/usr/bin/env python3
"""
gen3d_bridge.py — Safe Bridge to Local Z-Image-Turbo + rembg + TRELLIS.2-4B Stack
==================================================================================
Wraps the read-only local gen3d installation at D:\\ZH-Graphics\\tools\\gen3d\\:
  - concept_batch.py (Z-Image-Turbo, Apache-2.0)
  - matte.py         (rembg isnet-general-use, CPU)
  - trellis2_run.py  (TRELLIS.2-4B, MIT — exports .npz mesh + per-vertex PBR)

All GPU steps are strictly gated through tools/gpuq/gpuq.py (--kind gen3d --min-vram-gb 14)
so concurrent Cycles/Engine jobs never OOM the RTX 4090.

Also provides `import_trellis_npz(...)` for Blender 5.2.2 scripts to load TRELLIS.2 .npz
meshes with per-vertex base_color, metallic, roughness, and alpha attributes.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

RA2R_REPO = Path(os.environ.get("RA2R_REPO", r"D:\Coding_projects\red-alert-2-rtx"))
RA2R_PYTHON = Path(os.environ.get("RA2R_PYTHON", r"D:\RA2-Graphics\venv\Scripts\python.exe"))
GPUQ_PY = RA2R_REPO / "tools" / "gpuq" / "gpuq.py"

GEN3D_DIR = Path(os.environ.get("GEN3D_DIR", r"D:\ZH-Graphics\tools\gen3d"))
GEN3D_PYTHON = GEN3D_DIR / "env" / "python.exe"
CONCEPT_BATCH_PY = GEN3D_DIR / "concept_batch.py"
MATTE_PY = GEN3D_DIR / "matte.py"
TRELLIS2_PY = GEN3D_DIR / "trellis2_run.py"


def _run_via_gpuq(
    element_id: str,
    cmd: Sequence[str],
    min_vram_gb: float = 14.0,
    timeout_sec: float = 0.0,
) -> subprocess.CompletedProcess[str]:
    """Execute a GPU command strictly through tools/gpuq/gpuq.py --kind gen3d."""
    py_exe = str(RA2R_PYTHON) if RA2R_PYTHON.is_file() else sys.executable
    full_cmd = [
        py_exe,
        str(GPUQ_PY),
        "run",
        "--kind", "gen3d",
        "--element", element_id,
        "--min-vram-gb", str(min_vram_gb),
    ]
    if timeout_sec > 0:
        full_cmd += ["--timeout-sec", str(timeout_sec)]
    full_cmd += ["--", *cmd]
    return subprocess.run(full_cmd, check=True, text=True)


def generate_concepts(
    element_id: str,
    out_dir: str | Path,
    items: List[Dict[str, Any]],
    min_vram_gb: float = 14.0,
    timeout_sec: float = 0.0,
) -> List[Path]:
    """
    Run Z-Image-Turbo concept_batch.py through gpuq (--kind gen3d).
    Each item in `items`: {"name": str, "prompt": str, "seeds": [int, ...], "width": 1024, "height": 1024}
    Returns list of generated PNG paths.
    """
    out_p = Path(out_dir)
    out_p.mkdir(parents=True, exist_ok=True)
    spec_path = out_p / f"{element_id}_concept_spec.json"
    spec_path.write_text(json.dumps({"out_dir": str(out_p), "items": items}, indent=2), encoding="utf-8")

    _run_via_gpuq(
        element_id=element_id,
        cmd=[str(GEN3D_PYTHON), str(CONCEPT_BATCH_PY), str(spec_path)],
        min_vram_gb=min_vram_gb,
        timeout_sec=timeout_sec,
    )

    produced: List[Path] = []
    for it in items:
        for seed in it.get("seeds", [1]):
            cand = out_p / f"{it['name']}_s{seed}.png"
            if cand.is_file():
                produced.append(cand)
    return produced


def matte_image(in_png: str | Path, out_rgba_png: str | Path) -> Path:
    """Cut out concept image background via rembg isnet-general-use (CPU, no GPU lease needed)."""
    in_p = Path(in_png)
    out_p = Path(out_rgba_png)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [str(GEN3D_PYTHON), str(MATTE_PY), str(in_p), str(out_p)],
        check=True,
        text=True,
    )
    return out_p


def run_trellis2(
    element_id: str,
    rgba_png: str | Path,
    out_prefix: str | Path,
    pipeline: str = "1024_cascade",
    seed: int = 42,
    faces: int = 2000000,
    max_tokens: int = 49152,
    min_vram_gb: float = 14.0,
    timeout_sec: float = 0.0,
    extra_args: Optional[Sequence[str]] = None,
) -> Tuple[Path, Path]:
    """
    Run TRELLIS.2-4B (MIT .npz export) strictly gated via gpuq (--kind gen3d --min-vram-gb 14).
    pipeline: '512' | '1024' | '1024_cascade' | '1536_cascade'
    Returns (npz_path, json_log_path).
    """
    if pipeline not in ("512", "1024", "1024_cascade", "1536_cascade"):
        raise ValueError(f"Unsupported TRELLIS.2 pipeline: {pipeline}")

    out_p = Path(out_prefix)
    out_p.parent.mkdir(parents=True, exist_ok=True)

    cmd = [
        str(GEN3D_PYTHON),
        str(TRELLIS2_PY),
        "--image", str(Path(rgba_png)),
        "--out", str(out_p),
        "--pipeline", pipeline,
        "--seed", str(seed),
        "--faces", str(faces),
        "--max-tokens", str(max_tokens),
    ]
    if extra_args:
        cmd.extend(extra_args)

    _run_via_gpuq(
        element_id=element_id,
        cmd=cmd,
        min_vram_gb=min_vram_gb,
        timeout_sec=timeout_sec,
    )

    npz_path = Path(str(out_p) + ".npz")
    json_path = Path(str(out_p) + ".json")
    if not npz_path.is_file():
        raise FileNotFoundError(f"TRELLIS.2 did not write expected .npz: {npz_path}")
    return npz_path, json_path


def concept_to_3d(
    element_id: str,
    prompt: str,
    out_dir: str | Path,
    seed: int = 42,
    pipeline: str = "1024_cascade",
    faces: int = 1500000,
    min_vram_gb: float = 14.0,
) -> Dict[str, Path]:
    """Full convenience pipeline: Z-Image-Turbo -> matte.py -> TRELLIS.2 .npz."""
    out_p = Path(out_dir)
    out_p.mkdir(parents=True, exist_ok=True)
    imgs = generate_concepts(
        element_id=element_id,
        out_dir=out_p,
        items=[{"name": element_id, "prompt": prompt, "seeds": [seed], "width": 1024, "height": 1024}],
        min_vram_gb=min_vram_gb,
    )
    if not imgs:
        raise RuntimeError(f"Concept generation produced no image for {element_id}")
    concept_png = imgs[0]
    rgba_png = matte_image(concept_png, out_p / f"{element_id}_s{seed}_rgba.png")
    npz_path, json_path = run_trellis2(
        element_id=element_id,
        rgba_png=rgba_png,
        out_prefix=out_p / f"{element_id}_s{seed}_trellis",
        pipeline=pipeline,
        seed=seed,
        faces=faces,
        min_vram_gb=min_vram_gb,
    )
    return {
        "concept_png": concept_png,
        "rgba_png": rgba_png,
        "npz": npz_path,
        "json": json_path,
    }


def import_trellis_npz(
    npz_path: str | Path,
    name: str = "TrellisMesh",
    scale: float = 1.0,
    align_ground: bool = True,
    z_up_from_yup: bool = True,
    create_material: bool = True,
    collection: Any = None,
) -> Any:
    """
    Blender 5.2.2 importer for TRELLIS.2 .npz files.
    Loads vertices, faces, and per-vertex PBR color/scalar attributes:
      - `base_color` (FLOAT_COLOR on POINT, RGBA linear)
      - `metallic`   (FLOAT on POINT)
      - `roughness`  (FLOAT on POINT)
      - `alpha`      (FLOAT on POINT, if present)
    Optionally wires a Principled BSDF material reading those attributes for immediate preview/bake.
    Returns the created bpy.types.Object.
    """
    import bpy  # Lazy import so module can be used from system Python too

    p = Path(npz_path)
    if not p.is_file():
        raise FileNotFoundError(f"TRELLIS.2 .npz not found: {p}")

    data = np.load(str(p))
    verts = np.asarray(data["vertices"], dtype=np.float32)
    faces = np.asarray(data["faces"], dtype=np.int32)

    if z_up_from_yup:
        # TRELLIS.2 outputs Y-up -> convert to Blender Z-up: (x, -z, y)
        verts = np.stack([verts[:, 0], -verts[:, 2], verts[:, 1]], axis=-1)

    if scale != 1.0:
        verts = verts * float(scale)

    if align_ground and len(verts) > 0:
        # Center XY and rest min Z on ground plane z=0
        cx = 0.5 * (float(verts[:, 0].min()) + float(verts[:, 0].max()))
        cy = 0.5 * (float(verts[:, 1].min()) + float(verts[:, 1].max()))
        zmin = float(verts[:, 2].min())
        verts = verts - np.array([cx, cy, zmin], dtype=np.float32)

    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(verts))
    mesh.vertices.foreach_set("co", verts.ravel())

    num_faces = len(faces)
    mesh.loops.add(num_faces * 3)
    mesh.loops.foreach_set("vertex_index", faces.ravel())
    mesh.polygons.add(num_faces)
    mesh.polygons.foreach_set("loop_start", np.arange(0, num_faces * 3, 3, dtype=np.int32))
    mesh.polygons.foreach_set("loop_total", np.full(num_faces, 3, dtype=np.int32))
    mesh.polygons.foreach_set("use_smooth", np.ones(num_faces, dtype=bool))
    mesh.update(calc_edges=True)

    # Color & scalar attributes
    if "base_color" in data:
        bc = np.asarray(data["base_color"], dtype=np.float32)
        if bc.shape[1] == 3:
            alpha_col = np.asarray(data["alpha"], dtype=np.float32).reshape(-1, 1) if "alpha" in data else np.ones((len(bc), 1), dtype=np.float32)
            bc_rgba = np.concatenate([np.clip(bc, 0.0, 1.0), np.clip(alpha_col, 0.0, 1.0)], axis=-1)
        else:
            bc_rgba = np.clip(bc[:, :4], 0.0, 1.0)
        ca = mesh.color_attributes.new(name="base_color", type="FLOAT_COLOR", domain="POINT")
        ca.data.foreach_set("color", bc_rgba.ravel())

    for attr_name in ("metallic", "roughness", "alpha"):
        if attr_name in data:
            vals = np.clip(np.asarray(data[attr_name], dtype=np.float32).ravel(), 0.0, 1.0)
            att = mesh.attributes.new(name=attr_name, type="FLOAT", domain="POINT")
            att.data.foreach_set("value", vals)

    obj = bpy.data.objects.new(name, mesh)
    target_col = collection if collection is not None else bpy.context.scene.collection
    target_col.objects.link(obj)

    if create_material:
        mat = bpy.data.materials.new(f"{name}_TrellisPBR")
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        out = nt.nodes.new("ShaderNodeOutputMaterial")
        nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

        if "base_color" in data:
            n_bc = nt.nodes.new("ShaderNodeAttribute")
            n_bc.attribute_name = "base_color"
            nt.links.new(n_bc.outputs["Color"], bsdf.inputs["Base Color"])
        if "metallic" in data:
            n_met = nt.nodes.new("ShaderNodeAttribute")
            n_met.attribute_name = "metallic"
            nt.links.new(n_met.outputs["Fac"], bsdf.inputs["Metallic"])
        if "roughness" in data:
            n_rgh = nt.nodes.new("ShaderNodeAttribute")
            n_rgh.attribute_name = "roughness"
            nt.links.new(n_rgh.outputs["Fac"], bsdf.inputs["Roughness"])

        mesh.materials.append(mat)

    return obj
