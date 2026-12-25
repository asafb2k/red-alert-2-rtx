"""
studio_bake_render.py — Cycles OptiX (RTX 4090) 4K Baker, Studio Renderer & GLB Exporter
========================================================================================
Provides end-to-end Cycles OptiX baking, review/social-media rendering, 2000-vs-2026
comparison compositing, texture breakdown sheet generation, and LOD0-LOD3 GLB export
for every Red Alert 2 2026 4K Remake element.

Exported helpers:
  - configure_cycles_optix(scene, samples=64, res=(3840, 2160), denoise=True)
  - auto_unwrap_pack(objs, margin=0.002)
  - bake_pbr_textures(objs, out_dir, asset_name, size=4096, samples=16, ao_samples=32, margin=12)
  - build_baked_pbr_material(name, tex_paths, team_preview_rgb=None)
  - setup_studio_lighting(scene, center, radius)
  - render_beauty_studio(scene, objs, out_png, res=(3840, 2160), samples=96, az_deg=-38, el_deg=24, team_rgb=None)
  - render_clay(scene, objs, out_png, res=(3840, 2160), samples=48, az_deg=-38, el_deg=24)
  - render_wireframe_on_shaded(scene, objs, out_png, res=(3840, 2160), samples=32, az_deg=-38, el_deg=24)
  - render_rts_gameplay(scene, objs, out_png, res=(3840, 2160), samples=64, pitch_deg=48.0, fov_deg=30.0)
  - render_cameo(scene, objs, out_png, res=(256, 192), samples=48)
  - render_turntable(scene, objs, out_dir, frames=72, res=(1920, 1080), samples=32, el_deg=22)
  - compose_texture_breakdown(tex_paths, out_png, res=(3840, 2160))
  - compose_2000_vs_2026(ra2_id, render_2026_png, out_png, title="", res=(3840, 2160))
  - export_lods_glb(root_objs, out_dir, asset_name, lod_ratios=(1.0, 0.5, 0.25, 0.12))
"""

from __future__ import annotations

import json
import math
import os
import subprocess
import sys
from math import cos, radians, sin
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

try:
    import bpy
    from mathutils import Vector
    from . import materials_kit as mk
except ImportError:
    bpy = None  # Allows 2D Pillow compositors to run cleanly from RA2R_PYTHON venv
    Vector = None
    mk = None

import numpy as np

RA2R_DATA = Path(os.environ.get("RA2R_DATA", r"D:\RA2-Graphics"))
RA2R_PYTHON = Path(os.environ.get("RA2R_PYTHON", r"D:\RA2-Graphics\venv\Scripts\python.exe"))
BLENDER_CACHE_DIR = RA2R_DATA / "cache" / "blender_tmp"
REF_RENDERS_DIR = RA2R_DATA / "ra2_extracted" / "ref_renders"


# ==============================================================================
# 1. Cycles OptiX RTX 4090 Configuration
# ==============================================================================

def configure_cycles_optix(
    scene: bpy.types.Scene,
    samples: int = 64,
    res: Tuple[int, int] = (3840, 2160),
    denoise: bool = True,
    transparent_bg: bool = False,
) -> str:
    """Configure Blender 5.2.2 Cycles on RTX 4090 OptiX with AgX color management."""
    BLENDER_CACHE_DIR.mkdir(parents=True, exist_ok=True)
    os.environ.setdefault("BLENDER_USER_CACHE", str(BLENDER_CACHE_DIR))

    scene.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    use_cpu = bool(os.environ.get("RA2R_CPU"))
    device_used = "CPU"

    if not use_cpu:
        try:
            prefs.compute_device_type = "OPTIX"
            prefs.get_devices()
            optix_devs = [d for d in prefs.devices if d.type == "OPTIX"]
            if optix_devs:
                for d in prefs.devices:
                    d.use = (d.type == "OPTIX")
                scene.cycles.device = "GPU"
                device_used = f"OPTIX ({optix_devs[0].name})"
            else:
                prefs.compute_device_type = "CUDA"
                prefs.get_devices()
                cuda_devs = [d for d in prefs.devices if d.type == "CUDA"]
                if cuda_devs:
                    for d in prefs.devices:
                        d.use = (d.type == "CUDA")
                    scene.cycles.device = "GPU"
                    device_used = f"CUDA ({cuda_devs[0].name})"
                else:
                    scene.cycles.device = "CPU"
        except Exception:
            scene.cycles.device = "CPU"
    else:
        prefs.compute_device_type = "NONE"
        scene.cycles.device = "CPU"

    c = scene.cycles
    c.samples = int(samples)
    c.use_adaptive_sampling = True
    c.adaptive_threshold = 0.02
    c.use_denoising = bool(denoise)
    if denoise:
        try:
            c.denoiser = "OPENIMAGEDENOISE"
        except Exception:
            pass
    c.max_bounces = 6
    c.diffuse_bounces = 3
    c.glossy_bounces = 3
    c.transmission_bounces = 6
    c.transparent_max_bounces = 4
    c.sample_clamp_indirect = 8.0

    scene.render.resolution_x = int(res[0])
    scene.render.resolution_y = int(res[1])
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = bool(transparent_bg)
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA" if transparent_bg else "RGB"
    scene.render.image_settings.color_depth = "8"

    scene.view_settings.view_transform = "AgX"
    try:
        scene.view_settings.look = "AgX - Medium High Contrast"
    except TypeError:
        pass
    scene.view_settings.exposure = -0.25

    return device_used


# ==============================================================================
# 2. Automatic Smart UV Unwrap & Atlas Pack + 4K Cycles OptiX Baking
# ==============================================================================

def auto_unwrap_pack(objs: Sequence[bpy.types.Object], margin: float = 0.002) -> None:
    """Ensure every mesh object has UVMap, runs Smart UV Project + multi-object Island Pack."""
    mesh_objs = [o for o in objs if o.type == "MESH" and len(o.data.polygons) > 0]
    if not mesh_objs:
        return

    bpy.ops.object.select_all(action="DESELECT")
    for o in mesh_objs:
        if "UVMap" not in o.data.uv_layers:
            o.data.uv_layers.new(name="UVMap")
        o.data.uv_layers.active = o.data.uv_layers["UVMap"]
        o.data.uv_layers["UVMap"].active_render = True
        o.hide_set(False)
        o.hide_viewport = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = mesh_objs[0]

    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(
        angle_limit=radians(66.0),
        island_margin=margin,
        area_weight=0.0,
        correct_aspect=True,
        scale_to_bounds=False,
    )
    bpy.ops.uv.select_all(action="SELECT")
    bpy.ops.uv.average_islands_scale()
    bpy.ops.uv.pack_islands(rotate=True, margin_method="FRACTION", margin=margin)
    bpy.ops.object.mode_set(mode="OBJECT")


def _save_np_image(arr: np.ndarray, out_path: Path, colorspace: str = "Non-Color", also_2k: bool = False) -> None:
    """Save HxWx4 float32 linear/sRGB array cleanly via Blender Image API (with optional 2K box downsample)."""
    out_path.parent.mkdir(parents=True, exist_ok=True)
    h, w = arr.shape[:2]
    variants = [(out_path, arr)]
    if also_2k and h >= 4096 and w >= 4096:
        arr_2k = arr.reshape(h // 2, 2, w // 2, 2, 4).mean(axis=(1, 3))
        variants.append((out_path.parent / "2k" / out_path.name, arr_2k))

    for p, data in variants:
        p.parent.mkdir(parents=True, exist_ok=True)
        img = bpy.data.images.new("_ra2_save", data.shape[1], data.shape[0], alpha=False, float_buffer=False)
        img.colorspace_settings.name = colorspace
        img.pixels.foreach_set(np.clip(data, 0.0, 1.0).astype(np.float32).ravel())
        img.filepath_raw = str(p)
        img.file_format = "PNG"
        img.save()
        bpy.data.images.remove(img)


def _set_bake_target_all(img: bpy.types.Image, objs: Sequence[bpy.types.Object]) -> None:
    seen = set()
    for ob in objs:
        for slot in ob.material_slots:
            m = slot.material
            if m is None or not m.use_nodes or m.name in seen:
                continue
            seen.add(m.name)
            nt = m.node_tree
            node = nt.nodes.get("_BAKE_TARGET") or nt.nodes.new("ShaderNodeTexImage")
            node.name = "_BAKE_TARGET"
            node.image = img
            for n in nt.nodes:
                n.select = False
            node.select = True
            nt.nodes.active = node


def _read_img_pixels(img: bpy.types.Image) -> np.ndarray:
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    return buf.reshape(h, w, 4)


def bake_pbr_textures(
    objs: Sequence[bpy.types.Object],
    out_dir: str | Path,
    asset_name: str,
    size: int = 4096,
    samples: int = 16,
    ao_samples: int = 32,
    margin: int = 12,
    also_2k: bool = True,
) -> Dict[str, Path]:
    """
    Bake complete PBR texture set from `RA2_SmartPBR` materials using Cycles OptiX:
      - `<asset_name>_alb.png` (sRGB, neutral paint under _hcm)
      - `<asset_name>_nrm.png` (Non-Color tangent-space normal with bad-Z fold protection)
      - `<asset_name>_orm.png` (Non-Color: R=AO, G=Roughness, B=Metallic)
      - `<asset_name>_hcm.png` (Non-Color: House/Team Color Mask)
      - `<asset_name>_ems.png` (sRGB HDR emission)
    Returns dict mapping `'alb'|'nrm'|'orm'|'hcm'|'ems'` -> Path.
    """
    scene = bpy.context.scene
    mesh_objs = [o for o in objs if o.type == "MESH" and len(o.data.polygons) > 0]
    if not mesh_objs:
        raise ValueError("No mesh objects provided to bake_pbr_textures")

    out_p = Path(out_dir)
    out_p.mkdir(parents=True, exist_ok=True)

    # Ensure clean neutral team albedo before baking
    mk.set_team_preview(None)

    configure_cycles_optix(scene, samples=samples, res=(512, 512), denoise=False)
    scene.cycles.use_adaptive_sampling = False
    scene.render.bake.margin = int(margin)
    scene.render.bake.margin_type = "EXTEND"
    scene.render.bake.use_selected_to_active = False
    scene.render.bake.use_clear = True

    bpy.ops.object.select_all(action="DESELECT")
    for o in mesh_objs:
        o.hide_render = False
        o.hide_viewport = False
        o.select_set(True)
    bpy.context.view_layer.objects.active = mesh_objs[0]

    def _run_bake(bake_type: str, cs: str, smp: int, **kw: Any) -> np.ndarray:
        use_float = bake_type in ("NORMAL", "AO")
        img = bpy.data.images.new(f"_bk_{bake_type}", size, size, alpha=False, float_buffer=use_float)
        img.colorspace_settings.name = cs
        _set_bake_target_all(img, mesh_objs)
        scene.cycles.samples = int(smp)
        bpy.ops.object.bake(type=bake_type, uv_layer="UVMap", **kw)
        arr = _read_img_pixels(img).copy()
        bpy.data.images.remove(img)
        return arr

    # Coverage mask (strict UV island coverage)
    mk.set_bake_channel("Alpha")
    cov = _run_bake("EMIT", "Non-Color", 1)[..., 0] > 0.5

    # Bake custom shader channels via EMIT
    mk.set_bake_channel("Color")
    alb = _run_bake("EMIT", "sRGB", samples)
    alb[..., 3] = 1.0

    mk.set_bake_channel("Roughness")
    rgh = _run_bake("EMIT", "Non-Color", samples)

    mk.set_bake_channel("Metallic")
    met = _run_bake("EMIT", "Non-Color", samples)

    mk.set_bake_channel("HCM")
    hcm = _run_bake("EMIT", "Non-Color", max(4, samples // 2))

    mk.set_bake_channel("Emission")
    ems = _run_bake("EMIT", "sRGB", max(4, samples // 2))
    ems[..., 3] = 1.0

    # Restore Principled BSDF for tangent-space Normal + AO bakes
    mk.set_bake_channel(None)
    nrm = _run_bake("NORMAL", "Non-Color", max(6, samples // 2), normal_space="TANGENT")
    ao = _run_bake("AO", "Non-Color", ao_samples)

    # Fold any invalid Z <= 0.05 bevel-normal texels back toward +Z
    nrm[~cov] = (0.5, 0.5, 1.0, 1.0)
    n3 = nrm[..., :3] * 2.0 - 1.0
    bad_z = n3[..., 2] < 0.05
    if np.any(bad_z):
        xy = n3[..., :2] * 0.35
        fixed = np.concatenate([xy, np.ones_like(xy[..., :1])], axis=-1)
        fixed /= np.linalg.norm(fixed, axis=-1, keepdims=True)
        n3[bad_z] = fixed[bad_z]
        nrm[..., :3] = n3 * 0.5 + 0.5
    nrm[..., 3] = 1.0

    # Pack ORM: R=AO, G=Roughness, B=Metallic
    orm = np.ones((size, size, 4), dtype=np.float32)
    orm[..., 0] = np.where(cov, ao[..., 0], 1.0)
    orm[..., 1] = np.clip(rgh[..., 0], 0.04, 1.0)
    orm[..., 2] = np.clip(met[..., 0], 0.0, 1.0)

    hcm_out = np.ones((size, size, 4), dtype=np.float32)
    hcm_out[..., 0] = hcm[..., 0]
    hcm_out[..., 1] = hcm[..., 0]
    hcm_out[..., 2] = hcm[..., 0]

    paths: Dict[str, Path] = {
        "alb": out_p / f"{asset_name}_alb.png",
        "nrm": out_p / f"{asset_name}_nrm.png",
        "orm": out_p / f"{asset_name}_orm.png",
        "hcm": out_p / f"{asset_name}_hcm.png",
        "ems": out_p / f"{asset_name}_ems.png",
    }
    _save_np_image(alb, paths["alb"], "sRGB", also_2k=also_2k)
    _save_np_image(nrm, paths["nrm"], "Non-Color", also_2k=also_2k)
    _save_np_image(orm, paths["orm"], "Non-Color", also_2k=also_2k)
    _save_np_image(hcm_out, paths["hcm"], "Non-Color", also_2k=also_2k)
    _save_np_image(ems, paths["ems"], "sRGB", also_2k=also_2k)

    # Clean up temporary bake image nodes
    for ob in mesh_objs:
        for slot in ob.material_slots:
            if slot.material and slot.material.use_nodes:
                bn = slot.material.node_tree.nodes.get("_BAKE_TARGET")
                if bn is not None:
                    slot.material.node_tree.nodes.remove(bn)

    return paths


def _get_or_create_gltf_material_output_group() -> bpy.types.ShaderNodeTree:
    """Create or reuse Blender's standard `glTF Material Output` node group with an `Occlusion` socket."""
    ng = bpy.data.node_groups.get("glTF Material Output")
    if ng is None:
        ng = bpy.data.node_groups.new("glTF Material Output", "ShaderNodeTree")
    has_occ = any(
        getattr(item, "in_out", None) == "INPUT" and getattr(item, "name", None) == "Occlusion"
        for item in ng.interface.items_tree
    )
    if not has_occ:
        ng.interface.new_socket(name="Occlusion", in_out="INPUT", socket_type="NodeSocketFloat")
    return ng


def build_baked_pbr_material(
    name: str,
    tex_paths: Dict[str, Path | str],
    team_preview_rgb: Optional[Tuple[float, float, float]] = None,
) -> bpy.types.Material:
    """Create a clean baked PBR material using _alb, _nrm, _orm, _hcm, _ems (ready for GLB export & renders)."""
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.name = "BSDF"
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    def _tex(slot: str, cs: str) -> Optional[bpy.types.Node]:
        p = tex_paths.get(slot)
        if not p or not Path(p).is_file():
            return None
        n = nt.nodes.new("ShaderNodeTexImage")
        n.name = slot.upper()
        n.image = bpy.data.images.load(str(p), check_existing=True)
        n.image.colorspace_settings.name = cs
        return n

    n_alb = _tex("alb", "sRGB")
    n_nrm = _tex("nrm", "Non-Color")
    n_orm = _tex("orm", "Non-Color")
    n_hcm = _tex("hcm", "Non-Color")
    n_ems = _tex("ems", "sRGB")

    if n_alb is not None:
        if team_preview_rgb is not None and n_hcm is not None:
            mix = nt.nodes.new("ShaderNodeMix")
            mix.name = "TEAM_PREVIEW"
            mix.data_type = "RGBA"
            mix.blend_type = "MULTIPLY"
            k = mk.TEAM_BASE_ALBEDO
            mix.inputs[7].default_value = (team_preview_rgb[0] / k, team_preview_rgb[1] / k, team_preview_rgb[2] / k, 1.0)
            nt.links.new(n_hcm.outputs["Color"], mix.inputs[0])
            nt.links.new(n_alb.outputs["Color"], mix.inputs[6])
            nt.links.new(mix.outputs[2], bsdf.inputs["Base Color"])
        else:
            nt.links.new(n_alb.outputs["Color"], bsdf.inputs["Base Color"])

    if n_orm is not None:
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        sep.name = "ORM_SEP"
        nt.links.new(n_orm.outputs["Color"], sep.inputs[0])
        nt.links.new(sep.outputs[1], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs[2], bsdf.inputs["Metallic"])
        # Wire ORM.R -> glTF Material Output.Occlusion so glTF 2.0 export always writes occlusionTexture
        gltf_out = nt.nodes.new("ShaderNodeGroup")
        gltf_out.name = "glTF Material Output"
        gltf_out.node_tree = _get_or_create_gltf_material_output_group()
        nt.links.new(sep.outputs[0], gltf_out.inputs["Occlusion"])

    if n_nrm is not None:
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nm.uv_map = "UVMap"
        nt.links.new(n_nrm.outputs["Color"], nm.inputs["Color"])
        nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])

    if n_ems is not None:
        nt.links.new(n_ems.outputs["Color"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = 1.0

    return mat


# ==============================================================================
# 3. Studio 3-Point Lighting, Camera Helpers & Review Render Suite
# ==============================================================================

def _scene_bounds(objs: Sequence[bpy.types.Object]) -> Tuple[Vector, float]:
    mins = Vector((1e9, 1e9, 1e9))
    maxs = Vector((-1e9, -1e9, -1e9))
    found = False
    for ob in objs:
        if ob.type != "MESH":
            continue
        for corner in ob.bound_box:
            w = ob.matrix_world @ Vector(corner)
            mins.x = min(mins.x, w.x); mins.y = min(mins.y, w.y); mins.z = min(mins.z, w.z)
            maxs.x = max(maxs.x, w.x); maxs.y = max(maxs.y, w.y); maxs.z = max(maxs.z, w.z)
            found = True
    if not found:
        return Vector((0.0, 0.0, 1.0)), 2.5
    center = (mins + maxs) * 0.5
    radius = max(0.5, (maxs - mins).length * 0.5)
    return center, radius


def _clear_studio_rig(scene: bpy.types.Scene) -> None:
    for ob in list(bpy.data.objects):
        if ob.name.startswith("_RA2_STUDIO_"):
            bpy.data.objects.remove(ob, do_unlink=True)


def setup_studio_lighting(scene: bpy.types.Scene, center: Vector, radius: float, ground_pad: bool = True) -> bpy.types.Object:
    """Create crisp 3-point softbox lighting, subtle studio world gradient, shadow floor, and camera."""
    _clear_studio_rig(scene)

    # Subtle studio world
    world = bpy.data.worlds.get("_RA2_STUDIO_WORLD") or bpy.data.worlds.new("_RA2_STUDIO_WORLD")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (0.045, 0.055, 0.072, 1.0)
    bg.inputs["Strength"].default_value = 0.85
    out = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])

    # 3-point area softboxes scaled to asset radius
    lights_spec = [
        ("Key",  (center.x + radius * 2.6, center.y - radius * 2.4, center.z + radius * 2.8), 260.0 * radius * radius, (1.0, 0.96, 0.90), radius * 1.6),
        ("Fill", (center.x - radius * 2.8, center.y - radius * 1.4, center.z + radius * 1.6), 95.0 * radius * radius,  (0.76, 0.86, 1.0), radius * 2.2),
        ("Rim",  (center.x - radius * 2.0, center.y + radius * 2.8, center.z + radius * 2.2), 180.0 * radius * radius, (0.90, 0.95, 1.0), radius * 1.2),
    ]
    for lname, loc, energy, col, lsize in lights_spec:
        ld = bpy.data.lights.new(f"_RA2_STUDIO_{lname}", type="AREA")
        ld.energy = float(energy)
        ld.color = col
        ld.size = float(lsize)
        lo = bpy.data.objects.new(f"_RA2_STUDIO_{lname}", ld)
        scene.collection.objects.link(lo)
        lo.location = Vector(loc)
        lo.rotation_euler = (center - lo.location).to_track_quat("-Z", "Y").to_euler()

    # Ground studio pad
    if ground_pad:
        bpy.ops.mesh.primitive_plane_add(size=radius * 28.0, location=(center.x, center.y, 0.0))
        gnd = bpy.context.active_object
        gnd.name = "_RA2_STUDIO_GROUND"
        gmat = bpy.data.materials.get("_RA2_STUDIO_FLOOR_MAT") or bpy.data.materials.new("_RA2_STUDIO_FLOOR_MAT")
        gmat.use_nodes = True
        bs = gmat.node_tree.nodes.get("Principled BSDF")
        if bs:
            bs.inputs["Base Color"].default_value = (0.075, 0.082, 0.095, 1.0)
            bs.inputs["Roughness"].default_value = 0.72
        gnd.data.materials.clear()
        gnd.data.materials.append(gmat)

    # Studio Camera
    cd = bpy.data.cameras.new("_RA2_STUDIO_CAM")
    cd.sensor_width = 36.0
    cd.lens = 55.0
    cd.clip_start = 0.05
    cd.clip_end = 5000.0
    cam = bpy.data.objects.new("_RA2_STUDIO_CAM", cd)
    scene.collection.objects.link(cam)
    scene.camera = cam
    return cam


def _aim_orbit_camera(cam: bpy.types.Object, center: Vector, radius: float, az_deg: float, el_deg: float, lens: float = 55.0, dist_mult: float = 2.85) -> None:
    dist = radius * dist_mult
    az = radians(az_deg)
    el = radians(el_deg)
    pos = center + Vector((dist * cos(el) * cos(az), dist * cos(el) * sin(az), dist * sin(el)))
    cam.location = pos
    cam.data.lens = lens
    cam.rotation_euler = (center - pos).to_track_quat("-Z", "Y").to_euler()


def _override_materials(
    objs: Sequence[bpy.types.Object],
    mat: bpy.types.Material,
    extra_mats: Sequence[bpy.types.Material] = (),
) -> Dict[str, Tuple[List[Optional[bpy.types.Material]], np.ndarray]]:
    """
    Non-destructively override materials on mesh objects while preserving exact
    per-polygon `material_index` assignments and material slot lists.

    Never calls `ob.data.materials.clear()` on populated meshes (which in Blender 5.2
    permanently zeroes every polygon's `material_index` to 0); instead swaps slot
    entries in place and snapshots the full `material_index` array for guaranteed
    lossless restore in `_restore_materials()`.
    """
    saved: Dict[str, Tuple[List[Optional[bpy.types.Material]], np.ndarray]] = {}
    seen_meshes = set()
    for ob in objs:
        if ob.type != "MESH" or ob.data is None:
            continue
        me = ob.data
        if me.name in seen_meshes:
            continue
        seen_meshes.add(me.name)

        orig_mats = list(me.materials)
        n_polys = len(me.polygons)
        poly_idx = np.empty(n_polys, dtype=np.int32)
        if n_polys > 0:
            me.polygons.foreach_get("material_index", poly_idx)
        saved[ob.name] = (orig_mats, poly_idx)

        if len(me.materials) == 0:
            me.materials.append(mat)
        else:
            for slot_i in range(len(me.materials)):
                me.materials[slot_i] = mat
        for em in extra_mats:
            me.materials.append(em)
    return saved


def _restore_materials(
    objs: Sequence[bpy.types.Object],
    saved: Dict[str, Any],
) -> None:
    """Restore original material slots and exact per-polygon `material_index` arrays."""
    seen_meshes = set()
    for ob in objs:
        if ob.type != "MESH" or ob.data is None or ob.name not in saved:
            continue
        me = ob.data
        if me.name in seen_meshes:
            continue
        seen_meshes.add(me.name)

        entry = saved[ob.name]
        if isinstance(entry, tuple) and len(entry) == 2:
            orig_mats, poly_idx = entry
        else:
            # Backward-compatible with legacy callers passing a plain List[Material]
            orig_mats, poly_idx = list(entry), None

        # Trim any extra slots appended during override (e.g. wireframe line material)
        while len(me.materials) > len(orig_mats):
            me.materials.pop()
        for slot_i, m in enumerate(orig_mats):
            if slot_i < len(me.materials):
                me.materials[slot_i] = m
            else:
                me.materials.append(m)

        if poly_idx is not None and len(poly_idx) == len(me.polygons) and len(poly_idx) > 0:
            me.polygons.foreach_set("material_index", poly_idx)
        me.update()


def render_beauty_studio(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_png: str | Path,
    res: Tuple[int, int] = (3840, 2160),
    samples: int = 96,
    az_deg: float = -38.0,
    el_deg: float = 24.0,
    team_rgb: Optional[str | Tuple[float, float, float]] = None,
) -> Path:
    """Render 4K Cycles OptiX studio beauty shot."""
    if team_rgb is not None:
        mk.set_team_preview(team_rgb)
    center, radius = _scene_bounds(objs)
    cam = setup_studio_lighting(scene, center, radius)
    _aim_orbit_camera(cam, center, radius, az_deg, el_deg, lens=55.0)
    configure_cycles_optix(scene, samples=samples, res=res, denoise=True)
    out_p = Path(out_png)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out_p)
    bpy.ops.render.render(write_still=True)
    return out_p


def render_clay(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_png: str | Path,
    res: Tuple[int, int] = (3840, 2160),
    samples: int = 48,
    az_deg: float = -38.0,
    el_deg: float = 24.0,
) -> Path:
    """Render neutral matte warm-grey sculptural clay pass (validates silhouette & bevel quality)."""
    clay = bpy.data.materials.get("_RA2_CLAY") or bpy.data.materials.new("_RA2_CLAY")
    clay.use_nodes = True
    bs = clay.node_tree.nodes.get("Principled BSDF")
    if bs:
        bs.inputs["Base Color"].default_value = (0.42, 0.41, 0.39, 1.0)
        bs.inputs["Roughness"].default_value = 0.62
        bs.inputs["Metallic"].default_value = 0.0

    saved = _override_materials(objs, clay)
    try:
        return render_beauty_studio(scene, objs, out_png, res=res, samples=samples, az_deg=az_deg, el_deg=el_deg)
    finally:
        _restore_materials(objs, saved)


def render_wireframe_on_shaded(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_png: str | Path,
    res: Tuple[int, int] = (3840, 2160),
    samples: int = 32,
    az_deg: float = -38.0,
    el_deg: float = 24.0,
    wire_thickness: float = 0.004,
) -> Path:
    """Render clean wireframe-on-shaded topology inspection pass using non-destructive Wireframe modifiers."""
    base_m = bpy.data.materials.get("_RA2_WIRE_BASE") or bpy.data.materials.new("_RA2_WIRE_BASE")
    base_m.use_nodes = True
    bs = base_m.node_tree.nodes.get("Principled BSDF")
    if bs:
        bs.inputs["Base Color"].default_value = (0.24, 0.27, 0.31, 1.0)
        bs.inputs["Roughness"].default_value = 0.68

    line_m = bpy.data.materials.get("_RA2_WIRE_LINE") or bpy.data.materials.new("_RA2_WIRE_LINE")
    line_m.use_nodes = True
    nt = line_m.node_tree
    nt.nodes.clear()
    em = nt.nodes.new("ShaderNodeEmission")
    em.inputs["Color"].default_value = (0.04, 0.06, 0.08, 1.0)
    em.inputs["Strength"].default_value = 1.0
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    nt.links.new(em.outputs["Emission"], out.inputs["Surface"])

    saved = _override_materials(objs, base_m, extra_mats=(line_m,))
    added_mods: List[Tuple[bpy.types.Object, str]] = []
    for ob in objs:
        if ob.type != "MESH" or ob.data is None:
            continue
        line_slot = max(1, len(ob.data.materials) - 1)
        mod = ob.modifiers.new(name="_RA2_TMP_WIRE", type="WIREFRAME")
        mod.thickness = wire_thickness
        mod.use_replace = False
        mod.material_offset = line_slot
        added_mods.append((ob, mod.name))

    try:
        return render_beauty_studio(scene, objs, out_png, res=res, samples=samples, az_deg=az_deg, el_deg=el_deg)
    finally:
        for ob, mname in added_mods:
            m = ob.modifiers.get(mname)
            if m is not None:
                ob.modifiers.remove(m)
        _restore_materials(objs, saved)


def render_rts_gameplay(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_png: str | Path,
    res: Tuple[int, int] = (3840, 2160),
    samples: int = 64,
    pitch_deg: float = 48.0,
    fov_deg: float = 30.0,
    az_deg: float = -45.0,
    team_rgb: Optional[str | Tuple[float, float, float]] = None,
) -> Path:
    """Render authentic RA2 RTS camera gameplay read angle (48 deg pitch, 30 deg FOV on grounded pad)."""
    if team_rgb is not None:
        mk.set_team_preview(team_rgb)
    center, radius = _scene_bounds(objs)
    cam = setup_studio_lighting(scene, center, radius)
    cam.data.lens_unit = "FOV"
    cam.data.angle = radians(fov_deg)
    _aim_orbit_camera(cam, center, radius, az_deg=az_deg, el_deg=pitch_deg, lens=cam.data.lens, dist_mult=4.2)
    configure_cycles_optix(scene, samples=samples, res=res, denoise=True)
    out_p = Path(out_png)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out_p)
    bpy.ops.render.render(write_still=True)
    return out_p


def render_cameo(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_png: str | Path,
    res: Tuple[int, int] = (256, 192),
    samples: int = 48,
    team_rgb: Optional[str | Tuple[float, float, float]] = None,
) -> Path:
    """Render RA2 sidebar cameo icon (256x192 dramatic hero 3/4 framing)."""
    return render_beauty_studio(scene, objs, out_png, res=res, samples=samples, az_deg=-32.0, el_deg=20.0, team_rgb=team_rgb)


def render_turntable(
    scene: bpy.types.Scene,
    objs: Sequence[bpy.types.Object],
    out_dir: str | Path,
    frames: int = 72,
    res: Tuple[int, int] = (1920, 1080),
    samples: int = 32,
    el_deg: float = 22.0,
    team_rgb: Optional[str | Tuple[float, float, float]] = None,
) -> List[Path]:
    """Render a smooth 360-degree studio turntable PNG sequence (`frame_0001.png` ..)."""
    if team_rgb is not None:
        mk.set_team_preview(team_rgb)
    out_p = Path(out_dir)
    out_p.mkdir(parents=True, exist_ok=True)
    center, radius = _scene_bounds(objs)
    cam = setup_studio_lighting(scene, center, radius)
    configure_cycles_optix(scene, samples=samples, res=res, denoise=True)

    rendered: List[Path] = []
    for i in range(frames):
        az = -38.0 + (360.0 * i / max(1, frames))
        _aim_orbit_camera(cam, center, radius, az_deg=az, el_deg=el_deg, lens=55.0)
        fp = out_p / f"frame_{i + 1:04d}.png"
        scene.render.filepath = str(fp)
        bpy.ops.render.render(write_still=True)
        rendered.append(fp)
    return rendered


# ==============================================================================
# 4. Pillow 2D Compositors (2x2 Texture Breakdown & 2000 vs 2026 Comparison)
# ==============================================================================

def _draw_label(draw: Any, xy: Tuple[int, int], text: str, pad: int = 12) -> None:
    from PIL import ImageFont
    font = None
    for cand in (
        r"D:\RA2-Graphics\cache\fetchcontent\imgui-src\misc\fonts\Roboto-Medium.ttf",
        r"D:\RA2-Graphics\cache\fetchcontent\imgui-src\misc\fonts\Karla-Regular.ttf",
        r"D:\RA2-Graphics\cache\fetchcontent\imgui-src\misc\fonts\DroidSans.ttf",
    ):
        if Path(cand).exists():
            try:
                font = ImageFont.truetype(cand, 36)
                break
            except Exception:
                pass
    if font is None:
        font = ImageFont.load_default()
    bbox = draw.textbbox((0, 0), text, font=font)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    x, y = xy
    draw.rectangle([x, y, x + tw + 2 * pad, y + th + 2 * pad], fill=(14, 18, 24, 225), outline=(95, 110, 130, 255), width=2)
    draw.text((x + pad, y + pad - 2), text, fill=(240, 244, 250, 255), font=font)


def compose_texture_breakdown(
    tex_paths: Dict[str, Path | str],
    out_png: str | Path,
    res: Tuple[int, int] = (3840, 2160),
) -> Path:
    """Assemble clean 2x2 PBR texture breakdown sheet (ALBEDO | NORMAL | ORM | TEAM/EMISSIVE).
    Works seamlessly both from system venv Python and from Blender's embedded Python."""
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        payload = json.dumps({
            "fn": "breakdown",
            "tex_paths": {k: str(v) for k, v in tex_paths.items()},
            "out_png": str(out_png),
            "res": [int(res[0]), int(res[1])],
        })
        subprocess.run([str(RA2R_PYTHON), str(Path(__file__).resolve()), payload], check=True)
        return Path(out_png)

    W, H = res
    canvas = Image.new("RGB", (W, H), (18, 22, 28))
    draw = ImageDraw.Draw(canvas, "RGBA")
    cw, ch = W // 2, H // 2

    slots = [
        ("alb", "ALBEDO (_alb)", (0, 0)),
        ("nrm", "NORMAL (_nrm)", (cw, 0)),
        ("orm", "ORM: AO / ROUGH / METAL (_orm)", (0, ch)),
        ("hcm", "TEAM COLOR MASK (_hcm)", (cw, ch)),
    ]
    for key, label, (ox, oy) in slots:
        p = tex_paths.get(key)
        if p and Path(p).is_file():
            im = Image.open(p).convert("RGB")
            side = min(cw - 40, ch - 40)
            im = im.resize((side, side), Image.Resampling.LANCZOS)
            canvas.paste(im, (ox + (cw - side) // 2, oy + (ch - side) // 2))
        _draw_label(draw, (ox + 28, oy + 24), label)

    # Crisp divider crosshairs
    draw.line([(cw, 0), (cw, H)], fill=(70, 82, 98, 255), width=4)
    draw.line([(0, ch), (W, ch)], fill=(70, 82, 98, 255), width=4)

    out_p = Path(out_png)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_p, "PNG")
    return out_p


def compose_2000_vs_2026(
    ra2_id: str,
    render_2026_png: str | Path,
    out_png: str | Path,
    title: str = "",
    res: Tuple[int, int] = (3840, 2160),
    ref_2000_override: Optional[str | Path] = None,
) -> Path:
    """
    Side-by-side 2000 Original RA2 vs. 2026 4K Remake comparison plate.
    Auto-loads `D:\\RA2-Graphics\\ra2_extracted\\ref_renders\\<ra2_id>_2000.png` on the left!
    Works seamlessly both from system venv Python and from Blender's embedded Python.
    """
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        payload = json.dumps({
            "fn": "compare",
            "ra2_id": ra2_id,
            "render_2026_png": str(render_2026_png),
            "out_png": str(out_png),
            "title": title,
            "res": [int(res[0]), int(res[1])],
            "ref_2000_override": str(ref_2000_override) if ref_2000_override else None,
        })
        subprocess.run([str(RA2R_PYTHON), str(Path(__file__).resolve()), payload], check=True)
        return Path(out_png)

    W, H = res
    half_w = W // 2
    canvas = Image.new("RGB", (W, H), (22, 26, 32))

    # Left: 2000 Original RA2 (crisp nearest-neighbor pixel art!)
    ref_p = Path(ref_2000_override) if ref_2000_override else (REF_RENDERS_DIR / f"{ra2_id.lower()}_2000.png")
    if ref_p.is_file():
        im_old = Image.open(ref_p).convert("RGB")
        scale = min((half_w - 160) / im_old.width, (H - 240) / im_old.height)
        nw, nh = max(1, int(im_old.width * scale)), max(1, int(im_old.height * scale))
        im_old = im_old.resize((nw, nh), Image.Resampling.NEAREST)
        canvas.paste(im_old, ((half_w - nw) // 2, (H - nh) // 2))

    # Right: 2026 4K Remake Render (center-cropped/fitted cleanly into right half)
    im_new = Image.open(render_2026_png).convert("RGB")
    scale_n = max(half_w / im_new.width, H / im_new.height)
    rw, rh = int(im_new.width * scale_n), int(im_new.height * scale_n)
    im_new = im_new.resize((rw, rh), Image.Resampling.LANCZOS)
    cx0 = (rw - half_w) // 2
    cy0 = (rh - H) // 2
    im_crop = im_new.crop((cx0, cy0, cx0 + half_w, cy0 + H))
    canvas.paste(im_crop, (half_w, 0))

    # Clean side-by-side comparison plate (per STYLE_BIBLE §10: ZERO burned-in text labels; captions live in post.md)
    draw = ImageDraw.Draw(canvas, "RGBA")
    draw.line([(half_w, 0), (half_w, H)], fill=(235, 240, 248, 255), width=4)

    out_p = Path(out_png)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_p, "PNG")
    return out_p


# ==============================================================================
# 5. LOD0-LOD3 Generator & Socket-Preserving GLB Exporter
# ==============================================================================

def _collect_hierarchy(roots: Sequence[bpy.types.Object]) -> List[bpy.types.Object]:
    seen = set()
    ordered: List[bpy.types.Object] = []

    def _visit(ob: bpy.types.Object) -> None:
        if ob.name in seen:
            return
        seen.add(ob.name)
        ordered.append(ob)
        for ch in ob.children:
            _visit(ch)

    for r in roots:
        _visit(r)
    return ordered


def export_lods_glb(
    root_objs: Sequence[bpy.types.Object],
    out_dir: str | Path,
    asset_name: str,
    lod_ratios: Sequence[float] = (1.0, 0.50, 0.25, 0.12),
) -> Dict[str, Path]:
    """
    Export LOD0..LOD3 `.glb` files preserving all named rig/socket Empty & Mesh nodes
    (`HULL`, `TURRET`, `MANTLET`, `BARREL`, `MUZZLE_0`, etc.).
    Uses non-destructive Decimate modifiers on LOD1..LOD3 and removes them cleanly afterward.
    Returns `{'LOD0': Path, 'LOD1': Path, ...}`.
    """
    out_p = Path(out_dir)
    out_p.mkdir(parents=True, exist_ok=True)
    all_objs = _collect_hierarchy(root_objs)
    mesh_objs = [o for o in all_objs if o.type == "MESH"]

    # Ensure engine contract: strip any team-color preview tint before exporting GLB
    mk.set_team_preview(None)

    exported: Dict[str, Path] = {}
    for lvl, ratio in enumerate(lod_ratios):
        added_dec: List[Tuple[bpy.types.Object, str]] = []
        if lvl > 0 and ratio < 0.999:
            for mo in mesh_objs:
                dec = mo.modifiers.new(name=f"_RA2_LOD{lvl}", type="DECIMATE")
                dec.decimate_type = "COLLAPSE"
                dec.ratio = float(ratio)
                dec.use_collapse_triangulate = True
                added_dec.append((mo, dec.name))

        bpy.ops.object.select_all(action="DESELECT")
        for o in all_objs:
            o.hide_set(False)
            o.hide_viewport = False
            o.select_set(True)

        glb_path = out_p / f"{asset_name}_LOD{lvl}.glb"
        bpy.ops.export_scene.gltf(
            filepath=str(glb_path),
            export_format="GLB",
            use_selection=True,
            export_apply=True,
            export_yup=True,
            export_tangents=False,
            export_extras=True,
            export_normals=True,
            export_texcoords=True,
            export_materials="EXPORT",
            export_cameras=False,
            export_lights=False,
        )
        exported[f"LOD{lvl}"] = glb_path

        for mo, mname in added_dec:
            mod = mo.modifiers.get(mname)
            if mod is not None:
                mo.modifiers.remove(mod)

    return exported


if __name__ == "__main__":
    # Subprocess entry point for Pillow 2D compositors when invoked from Blender's embedded Python
    if len(sys.argv) >= 2:
        req = json.loads(sys.argv[1])
        if req["fn"] == "breakdown":
            compose_texture_breakdown(req["tex_paths"], req["out_png"], tuple(req["res"]))
        elif req["fn"] == "compare":
            compose_2000_vs_2026(
                req["ra2_id"],
                req["render_2026_png"],
                req["out_png"],
                title=req.get("title", ""),
                res=tuple(req["res"]),
                ref_2000_override=req.get("ref_2000_override"),
            )
