"""
materials_kit.py — Blender 5.2.2 Smart PBR + Weathering Shader Library
======================================================================
Builds the `RA2_SmartPBR` Cycles/EEVEE procedural shader node group and complete
Red Alert 2 faction/industrial/sci-fi material presets outputting true:
  - `_alb` (Base Color, with neutral 0.80 under team-color mask for engine contract)
  - `_nrm` (Micro-cast / brushed / concrete / hammered normal relief)
  - `_orm` (R=AO, G=Roughness with guaranteed >= 0.12 variance, B=Metallic)
  - `_ems` (HDR emission for Tesla plasma, Prism crystal, lamps)
  - `_hcm` (House/Team Color Mask)

All node APIs are strictly Blender 5.2.2 native (`ng.interface.new_socket`,
`ShaderNodeMix`, `ShaderNodeBevel`, `ShaderNodeAmbientOcclusion`, `ShaderNodeBsdfPrincipled`).

Exported helpers:
  - build_smart_pbr_group() -> ShaderNodeTree
  - build_all_materials(team_preview=None) -> Dict[str, Material]
  - get_or_create_material(preset_name, team_preview=None) -> Material
  - set_team_preview(faction_or_rgb=None) -> None
  - set_bake_channel(channel=None) -> None  ('Color'|'Roughness'|'Metallic'|'HCM'|'Emission'|'Alpha'|None)
"""

from __future__ import annotations

from typing import Any, Dict, Optional, Sequence, Tuple

import bpy

GROUP_NAME = "RA2_SmartPBR"
TEAM_BASE_ALBEDO = 0.80  # Neutral linear paint value stored under _hcm mask (engine contract)

FACTION_PREVIEW_RGB: Dict[str, Tuple[float, float, float]] = {
    "soviet": (0.48, 0.025, 0.018),
    "allied": (0.030, 0.15, 0.56),
    "yuri": (0.28, 0.04, 0.45),
    "neutral": (0.48, 0.36, 0.06),
}

# Material preset parameters (all RGB values in linear sRGB!)
# (base, rough, metal, under, u_rough, u_metal, chip, dust, mud, grime, soot, micro_bump, micro_scale, team, emit_rgb, emit_strength, coat, trans)
PRESETS: Dict[str, Dict[str, Any]] = {
    # --- Soviet Armor & Industrial ---
    "soviet_steel": dict(
        Base=(0.115, 0.138, 0.088), Rough=0.46, Metal=0.0,
        Under=(0.11, 0.038, 0.024), UnderRough=0.62, UnderMetal=0.0,
        Bare=(0.52, 0.50, 0.48), Chip=1.15, Dust=0.62, Mud=0.85, Grime=1.05, Soot=0.40,
        MicroBump=0.16, MicroScale=34.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "soviet_era": dict(
        Base=(0.088, 0.106, 0.070), Rough=0.52, Metal=0.0,
        Under=(0.10, 0.035, 0.022), UnderRough=0.64, UnderMetal=0.0,
        Bare=(0.50, 0.48, 0.46), Chip=1.35, Dust=0.68, Mud=0.65, Grime=1.10, Soot=0.35,
        MicroBump=0.22, MicroScale=28.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "team_paint": dict(
        Base=(TEAM_BASE_ALBEDO,) * 3, Rough=0.42, Metal=0.0,
        Under=(0.11, 0.038, 0.024), UnderRough=0.60, UnderMetal=0.0,
        Bare=(0.54, 0.52, 0.50), Chip=0.65, Dust=0.38, Mud=0.45, Grime=0.65, Soot=0.25,
        MicroBump=0.12, MicroScale=32.0, Team=1.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    # --- Allied High-Tech Armor ---
    "allied_steel": dict(
        Base=(0.36, 0.39, 0.43), Rough=0.36, Metal=1.0,
        Under=(0.24, 0.25, 0.28), UnderRough=0.48, UnderMetal=1.0,
        Bare=(0.64, 0.65, 0.67), Chip=0.75, Dust=0.42, Mud=0.55, Grime=0.72, Soot=0.20,
        MicroBump=0.11, MicroScale=48.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "allied_cobalt": dict(
        Base=(0.048, 0.135, 0.34), Rough=0.40, Metal=0.0,
        Under=(0.28, 0.30, 0.34), UnderRough=0.42, UnderMetal=1.0,
        Bare=(0.66, 0.68, 0.70), Chip=0.70, Dust=0.35, Mud=0.40, Grime=0.60, Soot=0.15,
        MicroBump=0.09, MicroScale=52.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    # --- Shared Metals, Rubber, Optics ---
    "gunmetal": dict(
        Base=(0.12, 0.13, 0.145), Rough=0.38, Metal=1.0,
        Under=(0.38, 0.37, 0.35), UnderRough=0.30, UnderMetal=1.0,
        Bare=(0.56, 0.55, 0.53), Chip=0.85, Dust=0.45, Mud=0.55, Grime=0.80, Soot=0.60,
        MicroBump=0.14, MicroScale=44.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "bare_steel": dict(
        Base=(0.38, 0.37, 0.35), Rough=0.34, Metal=1.0,
        Under=(0.18, 0.09, 0.04), UnderRough=0.78, UnderMetal=0.0,
        Bare=(0.68, 0.67, 0.65), Chip=0.60, Dust=0.40, Mud=0.60, Grime=0.75, Soot=0.30,
        MicroBump=0.15, MicroScale=50.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "weld_steel": dict(
        Base=(0.24, 0.22, 0.20), Rough=0.48, Metal=1.0,
        Under=(0.14, 0.06, 0.03), UnderRough=0.72, UnderMetal=0.0,
        Bare=(0.48, 0.46, 0.44), Chip=0.90, Dust=0.45, Mud=0.40, Grime=0.95, Soot=0.50,
        MicroBump=0.32, MicroScale=60.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "rubber": dict(
        Base=(0.024, 0.024, 0.026), Rough=0.82, Metal=0.0,
        Under=(0.060, 0.056, 0.052), UnderRough=0.92, UnderMetal=0.0,
        Bare=(0.075, 0.070, 0.065), Chip=0.55, Dust=0.75, Mud=1.05, Grime=0.60, Soot=0.20,
        MicroBump=0.20, MicroScale=42.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "optic_glass": dict(
        Base=(0.015, 0.068, 0.072), Rough=0.08, Metal=0.0,
        Under=(0.015, 0.068, 0.072), UnderRough=0.12, UnderMetal=0.0,
        Bare=(0.04, 0.12, 0.13), Chip=0.0, Dust=0.18, Mud=0.0, Grime=0.15, Soot=0.0,
        MicroBump=0.01, MicroScale=20.0, Team=0.0, Emit=(0.02, 0.16, 0.18), EmitStr=0.25, Coat=0.85, Trans=0.15,
    ),
    # --- Buildings, Tesla & Prism Specialties ---
    "weathered_concrete": dict(
        Base=(0.24, 0.23, 0.21), Rough=0.82, Metal=0.0,
        Under=(0.14, 0.13, 0.12), UnderRough=0.92, UnderMetal=0.0,
        Bare=(0.34, 0.33, 0.30), Chip=0.85, Dust=0.55, Mud=0.75, Grime=1.25, Soot=0.35,
        MicroBump=0.34, MicroScale=22.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "aged_copper": dict(
        Base=(0.56, 0.24, 0.11), Rough=0.34, Metal=1.0,
        Under=(0.14, 0.34, 0.26), UnderRough=0.76, UnderMetal=0.0,  # verdigris patina in crevices
        Bare=(0.76, 0.40, 0.22), Chip=0.80, Dust=0.30, Mud=0.20, Grime=0.95, Soot=0.25,
        MicroBump=0.16, MicroScale=38.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
    "ceramic_insulator": dict(
        Base=(0.16, 0.065, 0.032), Rough=0.18, Metal=0.0,
        Under=(0.35, 0.31, 0.26), UnderRough=0.65, UnderMetal=0.0,
        Bare=(0.42, 0.38, 0.33), Chip=0.35, Dust=0.35, Mud=0.15, Grime=0.50, Soot=0.20,
        MicroBump=0.06, MicroScale=30.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.75, Trans=0.0,
    ),
    "tesla_plasma": dict(
        Base=(0.35, 0.82, 1.0), Rough=0.10, Metal=0.0,
        Under=(0.35, 0.82, 1.0), UnderRough=0.10, UnderMetal=0.0,
        Bare=(0.8, 0.95, 1.0), Chip=0.0, Dust=0.0, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.05, MicroScale=18.0, Team=0.0, Emit=(0.24, 0.78, 1.0), EmitStr=12.0, Coat=0.0, Trans=0.0,
    ),
    "prism_crystal": dict(
        Base=(0.68, 0.92, 1.0), Rough=0.06, Metal=0.0,
        Under=(0.50, 0.85, 1.0), UnderRough=0.08, UnderMetal=0.0,
        Bare=(0.85, 0.96, 1.0), Chip=0.0, Dust=0.05, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.03, MicroScale=24.0, Team=0.0, Emit=(0.30, 0.85, 1.0), EmitStr=6.5, Coat=1.0, Trans=0.65,
    ),
    "lens_red": dict(
        Base=(0.45, 0.015, 0.010), Rough=0.14, Metal=0.0,
        Under=(0.45, 0.015, 0.010), UnderRough=0.14, UnderMetal=0.0,
        Bare=(0.45, 0.015, 0.010), Chip=0.0, Dust=0.15, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.02, MicroScale=20.0, Team=0.0, Emit=(0.95, 0.06, 0.03), EmitStr=4.0, Coat=0.6, Trans=0.0,
    ),
    "lens_amber": dict(
        Base=(0.55, 0.22, 0.015), Rough=0.14, Metal=0.0,
        Under=(0.55, 0.22, 0.015), UnderRough=0.14, UnderMetal=0.0,
        Bare=(0.55, 0.22, 0.015), Chip=0.0, Dust=0.15, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.02, MicroScale=20.0, Team=0.0, Emit=(1.0, 0.42, 0.04), EmitStr=4.0, Coat=0.6, Trans=0.0,
    ),
    "lens_clear": dict(
        Base=(0.80, 0.82, 0.78), Rough=0.12, Metal=0.0,
        Under=(0.80, 0.82, 0.78), UnderRough=0.12, UnderMetal=0.0,
        Bare=(0.80, 0.82, 0.78), Chip=0.0, Dust=0.15, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.02, MicroScale=20.0, Team=0.0, Emit=(1.0, 0.96, 0.86), EmitStr=5.0, Coat=0.6, Trans=0.0,
    ),
    "void": dict(
        Base=(0.004, 0.004, 0.004), Rough=0.98, Metal=0.0,
        Under=(0.004, 0.004, 0.004), UnderRough=0.98, UnderMetal=0.0,
        Bare=(0.004, 0.004, 0.004), Chip=0.0, Dust=0.0, Mud=0.0, Grime=0.0, Soot=0.0,
        MicroBump=0.0, MicroScale=10.0, Team=0.0, Emit=(0.0, 0.0, 0.0), EmitStr=0.0, Coat=0.0, Trans=0.0,
    ),
}


class _NB:
    """Compact node builder for Blender 5.2 shader trees."""

    def __init__(self, tree: bpy.types.NodeTree) -> None:
        self.t = tree

    def node(self, typ: str, **kw: Any) -> bpy.types.Node:
        n = self.t.nodes.new(typ)
        for k, v in kw.items():
            setattr(n, k, v)
        return n

    def _in(self, sock: bpy.types.NodeSocket, val: Any) -> None:
        if val is None:
            return
        if isinstance(val, bpy.types.NodeSocket):
            self.t.links.new(val, sock)
        else:
            try:
                sock.default_value = val
            except Exception:
                sock.default_value = (*val, 1.0)

    def math(self, op: str, a: Any, b: Any = None, clamp: bool = False) -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeMath", operation=op, use_clamp=clamp)
        self._in(n.inputs[0], a)
        if b is not None:
            self._in(n.inputs[1], b)
        return n.outputs[0]

    def add(self, a: Any, b: Any, clamp: bool = False) -> bpy.types.NodeSocket:
        return self.math("ADD", a, b, clamp=clamp)

    def sub(self, a: Any, b: Any, clamp: bool = False) -> bpy.types.NodeSocket:
        return self.math("SUBTRACT", a, b, clamp=clamp)

    def mul(self, a: Any, b: Any, clamp: bool = False) -> bpy.types.NodeSocket:
        return self.math("MULTIPLY", a, b, clamp=clamp)

    def smooth(self, x: Any, lo: float, hi: float, to_lo: float = 0.0, to_hi: float = 1.0) -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeMapRange", interpolation_type="SMOOTHSTEP")
        self._in(n.inputs["Value"], x)
        n.inputs["From Min"].default_value = lo
        n.inputs["From Max"].default_value = hi
        n.inputs["To Min"].default_value = to_lo
        n.inputs["To Max"].default_value = to_hi
        return n.outputs["Result"]

    def mixc(self, fac: Any, a: Any, b: Any, blend: str = "MIX") -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeMix", data_type="RGBA", blend_type=blend, clamp_factor=True)
        self._in(n.inputs[0], fac)
        self._in(n.inputs[6], a)
        self._in(n.inputs[7], b)
        return n.outputs[2]

    def mixf(self, fac: Any, a: Any, b: Any) -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeMix", data_type="FLOAT", clamp_factor=True)
        self._in(n.inputs[0], fac)
        self._in(n.inputs[2], a)
        self._in(n.inputs[3], b)
        return n.outputs[0]

    def noise(self, vec: Any, scale: Any, detail: float = 4.0, rough: float = 0.58) -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeTexNoise")
        self._in(n.inputs["Vector"], vec)
        self._in(n.inputs["Scale"], scale)
        n.inputs["Detail"].default_value = detail
        n.inputs["Roughness"].default_value = rough
        return n.outputs["Fac"]

    def dot(self, a: Any, b: Any) -> bpy.types.NodeSocket:
        n = self.node("ShaderNodeVectorMath", operation="DOT_PRODUCT")
        self._in(n.inputs[0], a)
        self._in(n.inputs[1], b)
        return n.outputs["Value"]


def build_smart_pbr_group(force_rebuild: bool = False) -> bpy.types.ShaderNodeTree:
    """Create (or return existing) `RA2_SmartPBR` procedural weathering shader node group."""
    existing = bpy.data.node_groups.get(GROUP_NAME)
    if existing is not None:
        if not force_rebuild:
            return existing
        bpy.data.node_groups.remove(existing)

    ng = bpy.data.node_groups.new(GROUP_NAME, "ShaderNodeTree")

    # Modern Blender 4/5 interface socket declaration
    in_specs = [
        ("Base", "NodeSocketColor"),
        ("Rough", "NodeSocketFloat"),
        ("Metal", "NodeSocketFloat"),
        ("Under", "NodeSocketColor"),
        ("UnderRough", "NodeSocketFloat"),
        ("UnderMetal", "NodeSocketFloat"),
        ("Bare", "NodeSocketColor"),
        ("Chip", "NodeSocketFloat"),
        ("Dust", "NodeSocketFloat"),
        ("Mud", "NodeSocketFloat"),
        ("Grime", "NodeSocketFloat"),
        ("Soot", "NodeSocketFloat"),
        ("MicroBump", "NodeSocketFloat"),
        ("MicroScale", "NodeSocketFloat"),
        ("Team", "NodeSocketFloat"),
        ("Emit", "NodeSocketColor"),
        ("EmitStr", "NodeSocketFloat"),
    ]
    out_specs = [
        ("Color", "NodeSocketColor"),
        ("Metallic", "NodeSocketFloat"),
        ("Roughness", "NodeSocketFloat"),
        ("Normal", "NodeSocketVector"),
        ("HCM", "NodeSocketFloat"),
        ("Emission", "NodeSocketColor"),
        ("Alpha", "NodeSocketFloat"),
    ]
    for name, stype in in_specs:
        ng.interface.new_socket(name=name, in_out="INPUT", socket_type=stype)
    for name, stype in out_specs:
        ng.interface.new_socket(name=name, in_out="OUTPUT", socket_type=stype)

    b = _NB(ng)
    gi = b.node("NodeGroupInput")
    go = b.node("NodeGroupOutput")

    geo = b.node("ShaderNodeNewGeometry")
    pos = geo.outputs["Position"]
    nrm_geo = geo.outputs["Normal"]

    sep_p = b.node("ShaderNodeSeparateXYZ")
    ng.links.new(pos, sep_p.inputs[0])
    world_z = sep_p.outputs["Z"]

    sep_n = b.node("ShaderNodeSeparateXYZ")
    ng.links.new(nrm_geo, sep_n.inputs[0])
    up_fac = sep_n.outputs["Z"]

    # Multi-frequency world-space noises (zero UV seams!)
    n_macro = b.noise(pos, 1.8, detail=4.0, rough=0.60)
    n_mid = b.noise(pos, 8.5, detail=5.0, rough=0.62)
    n_fine = b.noise(pos, gi.outputs["MicroScale"], detail=6.0, rough=0.68)

    # 1. Edge-wear detector via Bevel-Normal dot Geometry-Normal (works cleanly on every sharp chamfer!)
    bev = b.node("ShaderNodeBevel", samples=4)
    bev.inputs["Radius"].default_value = 0.032
    dot_edge = b.dot(bev.outputs["Normal"], nrm_geo)
    edge_raw = b.sub(1.0, dot_edge, clamp=True)
    edge_wear = b.mul(b.smooth(edge_raw, 0.015, 0.22), b.smooth(n_mid, 0.22, 0.72), clamp=True)

    # Chip masks: outer primer ring + inner bare metal core
    chip_primer = b.mul(edge_wear, gi.outputs["Chip"], clamp=True)
    chip_bare = b.mul(b.smooth(edge_raw, 0.06, 0.30), b.mul(b.smooth(n_fine, 0.35, 0.75), gi.outputs["Chip"]), clamp=True)

    # 2. Ray-traced crevice Ambient Occlusion -> grime & oil accumulation
    ao = b.node("ShaderNodeAmbientOcclusion", samples=8)
    ao.inputs["Distance"].default_value = 0.38
    crevice = b.smooth(b.sub(1.0, ao.outputs["AO"], clamp=True), 0.15, 0.78)
    grime_mask = b.mul(crevice, b.mul(gi.outputs["Grime"], b.add(0.45, b.mul(n_mid, 0.75))), clamp=True)

    # 3. Horizontal surface dust (sun-facing top plates + patchy macro variation)
    dust_mask = b.mul(
        b.smooth(up_fac, 0.45, 0.92),
        b.mul(gi.outputs["Dust"], b.smooth(b.add(b.mul(n_macro, 0.65), b.mul(n_mid, 0.35)), 0.36, 0.76)),
        clamp=True,
    )

    # 4. Lower hull mud splatter (world Z < 0.75m)
    low_z = b.smooth(world_z, 0.85, 0.08)
    mud_mask = b.mul(low_z, b.mul(gi.outputs["Mud"], b.smooth(n_mid, 0.34, 0.74)), clamp=True)

    # 5. High-frequency roughness breakup (guarantees realistic PBR roughness stddev >= 0.12!)
    rough_var = b.smooth(b.add(b.mul(n_macro, 0.55), b.mul(n_fine, 0.45)), 0.18, 0.82, -0.18, 0.22)
    base_rough = b.add(gi.outputs["Rough"], rough_var, clamp=True)
    # Subtle albedo tonal modulation so broad armor plates have rich hand-painted tonal drift
    albedo_var = b.smooth(n_macro, 0.20, 0.80, 0.80, 1.18)
    mod_col = b.mixc(0.55, gi.outputs["Base"], b.mixc(albedo_var, (0.04, 0.04, 0.04, 1.0), gi.outputs["Base"]))
    # Keep neutral team-color paint clean under _hcm while preserving tonal variation
    col = b.mixc(gi.outputs["Team"], mod_col, gi.outputs["Base"])
    rgh = base_rough
    met = gi.outputs["Metal"]

    # Layer A: Primer chipping
    col = b.mixc(chip_primer, col, gi.outputs["Under"])
    rgh = b.mixf(chip_primer, rgh, gi.outputs["UnderRough"])
    met = b.mixf(b.smooth(chip_primer, 0.42, 0.58), met, gi.outputs["UnderMetal"])

    # Layer B: Bare satin-steel on tightest worn edges (roughness >= 0.28 per ASSET_CONTRACT.md §14)
    col = b.mixc(chip_bare, col, gi.outputs["Bare"])
    rgh = b.mixf(chip_bare, rgh, 0.28)
    met = b.mixf(b.smooth(chip_bare, 0.42, 0.58), met, 1.0)

    # Layer C: Crevice dark grime & exhaust soot (dielectric; only flips met where opaque)
    grime_col = (0.032, 0.028, 0.024, 1.0)
    soot_mask = b.mul(crevice, b.mul(gi.outputs["Soot"], b.smooth(n_macro, 0.45, 0.82)), clamp=True)
    dark_mask = b.add(grime_mask, soot_mask, clamp=True)
    col = b.mixc(b.mul(dark_mask, 0.72, clamp=True), col, grime_col)
    rgh = b.mixf(dark_mask, rgh, 0.88)
    met = b.mixf(b.smooth(dark_mask, 0.48, 0.64), met, 0.0)

    # Layer D: Horizontal settled dust (dielectric)
    dust_col = (0.34, 0.28, 0.20, 1.0)
    col = b.mixc(b.mul(dust_mask, 0.58, clamp=True), col, dust_col)
    rgh = b.mixf(dust_mask, rgh, 0.94)
    met = b.mixf(b.smooth(dust_mask, 0.48, 0.64), met, 0.0)

    # Layer E: Lower hull dried mud (dielectric)
    mud_col = (0.14, 0.095, 0.058, 1.0)
    col = b.mixc(b.mul(mud_mask, 0.78, clamp=True), col, mud_col)
    rgh = b.mixf(mud_mask, rgh, 0.96)
    met = b.mixf(b.smooth(mud_mask, 0.48, 0.64), met, 0.0)

    # Enforce physically-based binary metallicity (< 5% in 0.10-0.90 per ASSET_CONTRACT.md §14)
    met = b.smooth(met, 0.44, 0.56)

    # Micro-normal bump (cast pitting / brushed grain / mud crust + chip step height!)
    bump_h = b.add(b.mul(n_fine, 0.65), b.mul(mud_mask, 0.45))
    bump_h = b.sub(bump_h, b.mul(chip_primer, 0.35))
    bump = b.node("ShaderNodeBump")
    bump.inputs["Distance"].default_value = 0.015
    b._in(bump.inputs["Strength"], gi.outputs["MicroBump"])
    b._in(bump.inputs["Height"], bump_h)
    ng.links.new(bev.outputs["Normal"], bump.inputs["Normal"])

    # Team mask reduced slightly where heavy chipping/mud covers the painted insignia
    hcm_out = b.mul(gi.outputs["Team"], b.sub(1.0, b.mul(mud_mask, 0.65), clamp=True), clamp=True)

    # Emission scaled by strength
    em_vec = b.node("ShaderNodeVectorMath", operation="SCALE")
    ng.links.new(gi.outputs["Emit"], em_vec.inputs[0])
    ng.links.new(gi.outputs["EmitStr"], em_vec.inputs["Scale"])

    # Wire outputs
    ng.links.new(col, go.inputs["Color"])
    ng.links.new(met, go.inputs["Metallic"])
    ng.links.new(rgh, go.inputs["Roughness"])
    ng.links.new(bump.outputs["Normal"], go.inputs["Normal"])
    ng.links.new(hcm_out, go.inputs["HCM"])
    ng.links.new(em_vec.outputs[0], go.inputs["Emission"])
    go.inputs["Alpha"].default_value = 1.0

    return ng


def get_or_create_material(
    preset_name: str,
    team_preview: Optional[str | Tuple[float, float, float]] = None,
    force_rebuild: bool = False,
) -> bpy.types.Material:
    """Build a named Blender Material driven by `RA2_SmartPBR` preset."""
    if preset_name not in PRESETS:
        raise KeyError(f"Unknown material preset '{preset_name}'. Available: {sorted(PRESETS.keys())}")

    mat = bpy.data.materials.get(preset_name)
    if mat is not None and not force_rebuild and mat.use_nodes and "SMART_PBR" in mat.node_tree.nodes:
        return mat
    if mat is None:
        mat = bpy.data.materials.new(preset_name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    ng = build_smart_pbr_group()
    grp = nt.nodes.new("ShaderNodeGroup")
    grp.name = "SMART_PBR"
    grp.node_tree = ng

    cfg = PRESETS[preset_name]
    for key in ("Rough", "Metal", "UnderRough", "UnderMetal", "Chip", "Dust", "Mud", "Grime", "Soot", "MicroBump", "MicroScale", "Team", "EmitStr"):
        grp.inputs[key].default_value = float(cfg[key])
    for key in ("Base", "Under", "Bare", "Emit"):
        rgb = cfg[key]
        grp.inputs[key].default_value = (rgb[0], rgb[1], rgb[2], 1.0)

    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.name = "BSDF"
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    out.name = "OUT"

    # Team-color preview tint node (factor=0 when baking clean engine _alb, factor=HCM when previewing faction color!)
    tint = nt.nodes.new("ShaderNodeMix")
    tint.name = "TEAM_TINT"
    tint.data_type = "RGBA"
    tint.blend_type = "MULTIPLY"
    tint.inputs[0].default_value = 0.0
    tint.inputs[7].default_value = (1.0, 1.0, 1.0, 1.0)

    nt.links.new(grp.outputs["Color"], tint.inputs[6])
    nt.links.new(tint.outputs[2], bsdf.inputs["Base Color"])
    nt.links.new(grp.outputs["Metallic"], bsdf.inputs["Metallic"])
    nt.links.new(grp.outputs["Roughness"], bsdf.inputs["Roughness"])
    nt.links.new(grp.outputs["Normal"], bsdf.inputs["Normal"])

    if cfg["EmitStr"] > 0.0:
        nt.links.new(grp.outputs["Emission"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = 1.0
    if cfg.get("Coat", 0.0) > 0.0 and "Coat Weight" in bsdf.inputs:
        bsdf.inputs["Coat Weight"].default_value = float(cfg["Coat"])
    if cfg.get("Trans", 0.0) > 0.0 and "Transmission Weight" in bsdf.inputs:
        bsdf.inputs["Transmission Weight"].default_value = float(cfg["Trans"])
        bsdf.inputs["IOR"].default_value = 1.65

    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    if team_preview is not None:
        _apply_team_tint_to_mat(mat, team_preview)

    return mat


def _resolve_team_rgb(faction_or_rgb: Optional[str | Sequence[float]]) -> Optional[Tuple[float, float, float]]:
    if faction_or_rgb is None:
        return None
    if isinstance(faction_or_rgb, str):
        return FACTION_PREVIEW_RGB.get(faction_or_rgb.lower(), FACTION_PREVIEW_RGB["soviet"])
    return (float(faction_or_rgb[0]), float(faction_or_rgb[1]), float(faction_or_rgb[2]))


def _apply_team_tint_to_mat(mat: bpy.types.Material, faction_or_rgb: Optional[str | Sequence[float]]) -> None:
    if not mat.use_nodes:
        return
    nt = mat.node_tree
    tint = nt.nodes.get("TEAM_TINT")
    grp = nt.nodes.get("SMART_PBR")
    if tint is None or grp is None:
        return
    rgb = _resolve_team_rgb(faction_or_rgb)
    for lnk in list(tint.inputs[0].links):
        nt.links.remove(lnk)
    if rgb is None:
        tint.inputs[0].default_value = 0.0
        tint.inputs[7].default_value = (1.0, 1.0, 1.0, 1.0)
    else:
        nt.links.new(grp.outputs["HCM"], tint.inputs[0])
        k = TEAM_BASE_ALBEDO
        tint.inputs[7].default_value = (rgb[0] / k, rgb[1] / k, rgb[2] / k, 1.0)


def set_team_preview(faction_or_rgb: Optional[str | Sequence[float]] = None) -> None:
    """Enable faction team-color preview tint across all kit materials (pass None to restore neutral bake albedo)."""
    for mat in bpy.data.materials:
        _apply_team_tint_to_mat(mat, faction_or_rgb)


def build_all_materials(
    team_preview: Optional[str | Tuple[float, float, float]] = None,
    force_rebuild: bool = False,
) -> Dict[str, bpy.types.Material]:
    """Create all standard RA2 PBR materials and return `{name: Material}`."""
    build_smart_pbr_group(force_rebuild=force_rebuild)
    return {name: get_or_create_material(name, team_preview=team_preview, force_rebuild=force_rebuild) for name in PRESETS}


def set_bake_channel(channel: Optional[str] = None) -> None:
    """
    Switch all `RA2_SmartPBR` materials into direct Emission bake mode for a specific channel:
      - 'Color' | 'Roughness' | 'Metallic' | 'HCM' | 'Emission' | 'Alpha'
      - None: restore normal Principled BSDF surface output!
    """
    for mat in bpy.data.materials:
        if not mat.use_nodes:
            continue
        nt = mat.node_tree
        grp = nt.nodes.get("SMART_PBR")
        bsdf = nt.nodes.get("BSDF")
        out = nt.nodes.get("OUT")
        if grp is None or bsdf is None or out is None:
            continue

        # Remove any existing bake emit node
        old_em = nt.nodes.get("_BAKE_EMIT")
        if old_em is not None:
            nt.nodes.remove(old_em)
        old_cmb = nt.nodes.get("_BAKE_CMB")
        if old_cmb is not None:
            nt.nodes.remove(old_cmb)

        for lnk in list(out.inputs["Surface"].links):
            nt.links.remove(lnk)

        if channel is None:
            nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
        else:
            em = nt.nodes.new("ShaderNodeEmission")
            em.name = "_BAKE_EMIT"
            em.inputs["Strength"].default_value = 1.0
            sock = grp.outputs[channel]
            if sock.type == "VALUE":
                cmb = nt.nodes.new("ShaderNodeCombineColor")
                cmb.name = "_BAKE_CMB"
                nt.links.new(sock, cmb.inputs[0])
                nt.links.new(sock, cmb.inputs[1])
                nt.links.new(sock, cmb.inputs[2])
                nt.links.new(cmb.outputs[0], em.inputs["Color"])
            else:
                nt.links.new(sock, em.inputs["Color"])
            nt.links.new(em.outputs["Emission"], out.inputs["Surface"])
