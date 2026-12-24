"""
hs_kit.py — Blender 5.2.2 Hard-Surface Military & Sci-Fi Geometry Toolkit
=========================================================================
Conventions: +X forward, +Y left, +Z up, meters (1.0 = 1 meter).
Builds crisp, bevelled, non-boxy AAA hard-surface components in scratch bmeshes
and merges them into a `Geo` accumulator with UV/stamp metadata and weighted normals.

Key exported helpers:
  - Math / transforms: V, T, R, S, frame, align_z, fillet2d, fillet_path, chamfer_profile
  - Core containers:   Geo, Stamp, finalize_geo_to_object, apply_weighted_normals, add_subd_cast_steel
  - Armor & chassis:   beveled_armor_slab, cast_turret_shell, weld_bead_curve,
                       hex_bolt_stamp, scatter_bolts_along_loop, engine_deck_grille
  - Military fittings: lifting_eye, tow_hook, braided_tow_cable, kontakt5_era_brick,
                       era_array, fuel_drum, smoke_discharger_bank, commander_cupola,
                       tank_gun_barrel
  - RA2 Sci-Fi spires: copper_induction_coil, ceramic_insulator_stack
"""

from __future__ import annotations

import math
from math import cos, pi, radians, sin
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

import bmesh
import bpy
from mathutils import Euler, Matrix, Vector

# Standard material slot palette shared across hs_kit, tracks_kit, and materials_kit
MAT_NAMES: List[str] = [
    "soviet_steel",
    "soviet_era",
    "team_paint",
    "allied_steel",
    "allied_cobalt",
    "gunmetal",
    "bare_steel",
    "weld_steel",
    "rubber",
    "optic_glass",
    "weathered_concrete",
    "aged_copper",
    "ceramic_insulator",
    "tesla_plasma",
    "prism_crystal",
    "lens_red",
    "lens_amber",
    "lens_clear",
    "void",
]
MAT_INDEX: Dict[str, int] = {name: i for i, name in enumerate(MAT_NAMES)}

_STAMP_NEXT_ID = [1]
_BOLT_CACHE: Dict[Tuple[float, float, str], "Stamp"] = {}


def V(*args: float) -> Vector:
    return Vector(args)


def R(rx: float = 0.0, ry: float = 0.0, rz: float = 0.0) -> Matrix:
    """Rotation matrix from Euler XYZ degrees."""
    return Euler((radians(rx), radians(ry), radians(rz)), "XYZ").to_matrix().to_4x4()


def T(x: Any, y: Optional[float] = None, z: Optional[float] = None) -> Matrix:
    if y is None:
        return Matrix.Translation(Vector(x))
    return Matrix.Translation((x, y, z))


def S(x: float, y: Optional[float] = None, z: Optional[float] = None) -> Matrix:
    if y is None:
        y = z = x
    return Matrix.Diagonal((x, y, z, 1.0))


def align_z(direction: Sequence[float]) -> Matrix:
    """Rotation matrix mapping +Z onto `direction`."""
    d = Vector(direction)
    if d.length < 1e-8:
        return Matrix.Identity(4)
    return d.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()


def frame(origin: Sequence[float], zdir: Sequence[float], xhint: Sequence[float] = (1.0, 0.0, 0.0)) -> Matrix:
    """Local frame with +Z along `zdir`, +X as close as possible to `xhint`, placed at `origin`."""
    z = Vector(zdir).normalized()
    x = Vector(xhint)
    x = x - z * x.dot(z)
    if x.length < 1e-6:
        x = Vector((0.0, 1.0, 0.0)) - z * z.y
    if x.length < 1e-6:
        x = Vector((1.0, 0.0, 0.0)) - z * z.x
    x.normalize()
    y = z.cross(x)
    m = Matrix((x, y, z)).transposed().to_4x4()
    m.translation = Vector(origin)
    return m


def _new_bm() -> bmesh.types.BMesh:
    bm = bmesh.new()
    bm.loops.layers.uv.new("UVMap")
    for layer in ("sid", "copy", "sface", "uvdone"):
        bm.faces.layers.int.new(layer)
    bm.verts.layers.int.new("svid")
    return bm


def _mat_idx(mat: str | int) -> int:
    if isinstance(mat, int):
        return mat
    if mat not in MAT_INDEX:
        MAT_INDEX[mat] = len(MAT_NAMES)
        MAT_NAMES.append(mat)
    return MAT_INDEX[mat]


def _assign_mat(bm: bmesh.types.BMesh, mat: str | int, smooth: bool = True) -> None:
    mi = _mat_idx(mat)
    for f in bm.faces:
        f.material_index = mi
        f.smooth = smooth


def _bevel_sharp(
    bm: bmesh.types.BMesh,
    width: float,
    segments: int = 2,
    min_angle_deg: float = 24.0,
    edges: Optional[List[bmesh.types.BMEdge]] = None,
) -> None:
    if width <= 1e-6:
        return
    if edges is None:
        edges = []
        thresh = radians(min_angle_deg)
        for e in bm.edges:
            if len(e.link_faces) == 2:
                try:
                    if e.calc_face_angle() > thresh:
                        edges.append(e)
                except ValueError:
                    pass
    if not edges:
        return
    bmesh.ops.bevel(
        bm,
        geom=edges,
        offset=width,
        offset_type="OFFSET",
        segments=max(1, int(segments)),
        profile=0.5,
        affect="EDGES",
        clamp_overlap=True,
    )


def fillet2d(pts: Sequence[Tuple[float, float]], radius: float, steps: int = 3, skip: Sequence[int] = ()) -> List[Tuple[float, float]]:
    """Round corners of a closed 2D polygon using quadratic Bezier fillets."""
    out: List[Tuple[float, float]] = []
    m = len(pts)
    for i in range(m):
        p0 = Vector(pts[i - 1])
        p1 = Vector(pts[i])
        p2 = Vector(pts[(i + 1) % m])
        if i in skip or radius <= 0.0:
            out.append((p1.x, p1.y))
            continue
        a = p0 - p1
        b = p2 - p1
        la, lb = a.length, b.length
        if la < 1e-6 or lb < 1e-6:
            out.append((p1.x, p1.y))
            continue
        a.normalize()
        b.normalize()
        ang = a.angle(b)
        if ang > radians(172.0):
            out.append((p1.x, p1.y))
            continue
        d = min(radius / max(math.tan(ang * 0.5), 1e-4), la * 0.45, lb * 0.45)
        s = p1 + a * d
        e = p1 + b * d
        for k in range(steps + 1):
            t = k / steps
            q = s * (1.0 - t) ** 2 + p1 * 2.0 * t * (1.0 - t) + e * t ** 2
            out.append((q.x, q.y))
    return out


def fillet_path(pts: Sequence[Sequence[float]], radius: float, steps: int = 4) -> List[Vector]:
    """Round corners of an open 3D polyline."""
    vpts = [Vector(p) for p in pts]
    if len(vpts) < 3 or radius <= 0.0:
        return vpts
    out = [vpts[0]]
    for i in range(1, len(vpts) - 1):
        p0, p1, p2 = vpts[i - 1], vpts[i], vpts[i + 1]
        a = p0 - p1
        b = p2 - p1
        la, lb = a.length, b.length
        if la < 1e-6 or lb < 1e-6:
            out.append(p1)
            continue
        a.normalize()
        b.normalize()
        d = min(radius, la * 0.46, lb * 0.46)
        s = p1 + a * d
        e = p1 + b * d
        for k in range(steps + 1):
            t = k / steps
            out.append(s * (1.0 - t) ** 2 + p1 * 2.0 * t * (1.0 - t) + e * t ** 2)
    out.append(vpts[-1])
    return out


def chamfer_profile(profile: Sequence[Tuple[float, float]], width: float) -> List[Tuple[float, float]]:
    """Insert crisp chamfers at sharp corners of a lathe profile [(z_along_axis, radius), ...]."""
    if width <= 0.0 or len(profile) < 3:
        return list(profile)
    out: List[Tuple[float, float]] = [profile[0]]
    for i in range(1, len(profile) - 1):
        p0 = Vector(profile[i - 1])
        p1 = Vector(profile[i])
        p2 = Vector(profile[i + 1])
        a = p0 - p1
        b = p2 - p1
        la, lb = a.length, b.length
        if la < 1e-6 or lb < 1e-6:
            out.append(profile[i])
            continue
        a.normalize()
        b.normalize()
        if a.angle(b) > radians(155.0):
            out.append(profile[i])
            continue
        d = min(width, la * 0.38, lb * 0.38)
        pa = p1 + a * d
        pb = p1 + b * d
        out.append((pa.x, pa.y))
        out.append((pb.x, pb.y))
    out.append(profile[-1])
    return out


class Stamp:
    """Reusable bmesh sub-part (bolts, ERA bricks, track links, wheels) with shared UV stamp IDs."""

    def __init__(self, geo: "Geo") -> None:
        self.sid = _STAMP_NEXT_ID[0]
        _STAMP_NEXT_ID[0] += 1
        self.copy_counter = 0
        self.me = bpy.data.meshes.new(f"_stamp_{self.sid}")
        bm = geo.bm.copy()
        sid_l = bm.faces.layers.int["sid"]
        sf_l = bm.faces.layers.int["sface"]
        sv_l = bm.verts.layers.int["svid"]
        for i, v in enumerate(bm.verts):
            v[sv_l] = i
        for i, f in enumerate(bm.faces):
            f[sid_l] = self.sid
            f[sf_l] = i
        bm.to_mesh(self.me)
        bm.free()


class Geo:
    """Hard-surface geometry accumulator for one logical part (HULL, TURRET, BARREL, etc.)."""

    def __init__(self) -> None:
        self.bm = _new_bm()
        self.M = Matrix.Identity(4)

    def free(self) -> None:
        if self.bm.is_valid:
            self.bm.free()

    def add_mesh(self, me: bpy.types.Mesh, M: Optional[Matrix] = None) -> None:
        m = self.M @ M if M is not None else self.M
        tmp = me.copy()
        tmp.transform(m)
        if m.determinant() < 0.0:
            tmp.flip_normals()
        self.bm.from_mesh(tmp)
        bpy.data.meshes.remove(tmp)

    def add_bm(self, bm: bmesh.types.BMesh, M: Optional[Matrix] = None, free: bool = True) -> None:
        me = bpy.data.meshes.new("_geo_tmp")
        bm.to_mesh(me)
        if free:
            bm.free()
        self.add_mesh(me, M)
        bpy.data.meshes.remove(me)

    def add_geo(self, other: "Geo", M: Optional[Matrix] = None) -> None:
        me = bpy.data.meshes.new("_geo_copy")
        other.bm.to_mesh(me)
        self.add_mesh(me, M)
        bpy.data.meshes.remove(me)

    def stamp(self, st: Stamp, M: Optional[Matrix] = None) -> None:
        copy_idx = st.copy_counter
        st.copy_counter += 1
        bm = _new_bm()
        bm.from_mesh(st.me)
        cp_l = bm.faces.layers.int["copy"]
        for f in bm.faces:
            f[cp_l] = copy_idx
        self.add_bm(bm, M)

    def tris(self) -> int:
        return sum(max(0, len(f.verts) - 2) for f in self.bm.faces)

    # -- Core Bevelled Primitives (never raw un-bevelled boxes!) -----------
    def box(
        self,
        center: Sequence[float],
        size: Sequence[float],
        rot: Optional[Sequence[float] | Matrix] = None,
        bevel: float = 0.015,
        seg: int = 2,
        mat: str = "soviet_steel",
        M: Optional[Matrix] = None,
        taper: Optional[Tuple[float, float]] = None,
    ) -> None:
        bm = _new_bm()
        bmesh.ops.create_cube(bm, size=1.0)
        if taper is not None:
            for v in bm.verts:
                if v.co.z > 0.0:
                    v.co.x *= taper[0]
                    v.co.y *= taper[1]
        bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
        eff_bevel = min(bevel, 0.28 * min(size)) if bevel > 0 else 0.0
        _bevel_sharp(bm, eff_bevel, segments=seg)
        _assign_mat(bm, mat)
        m = T(*center)
        if rot is not None:
            m = m @ (rot if isinstance(rot, Matrix) else R(*rot))
        if M is not None:
            m = M @ m
        self.add_bm(bm, m)

    def prism(
        self,
        pts2d: Sequence[Tuple[float, float]],
        lo: float,
        hi: float,
        axis: str = "z",
        bevel: float = 0.015,
        seg: int = 2,
        mat: str = "soviet_steel",
        cap_mat: Optional[str] = None,
        M: Optional[Matrix] = None,
    ) -> None:
        bm = _new_bm()
        vs = []
        for p in pts2d:
            if axis == "y":
                co = (p[0], lo, p[1])
            elif axis == "x":
                co = (lo, p[0], p[1])
            else:
                co = (p[0], p[1], lo)
            vs.append(bm.verts.new(co))
        f = bm.faces.new(vs)
        res = bmesh.ops.extrude_face_region(bm, geom=[f])
        d = hi - lo
        vec = {"x": (d, 0.0, 0.0), "y": (0.0, d, 0.0), "z": (0.0, 0.0, d)}[axis]
        nv = [g for g in res["geom"] if isinstance(g, bmesh.types.BMVert)]
        bmesh.ops.translate(bm, vec=vec, verts=nv)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        _assign_mat(bm, mat)
        if cap_mat is not None:
            ax = {"x": 0, "y": 1, "z": 2}[axis]
            cmi = _mat_idx(cap_mat)
            for fc in bm.faces:
                if abs(fc.normal[ax]) > 0.9:
                    fc.material_index = cmi
        _bevel_sharp(bm, bevel, segments=seg)
        self.add_bm(bm, M)

    def loft(
        self,
        sections: Sequence[Sequence[Sequence[float]]],
        bevel: float = 0.02,
        seg: int = 2,
        mat: str = "soviet_steel",
        caps: bool = True,
        min_angle_deg: float = 18.0,
        M: Optional[Matrix] = None,
    ) -> None:
        bm = _new_bm()
        rings = [[bm.verts.new(p) for p in sec] for sec in sections]
        n = len(rings[0])
        for a, b in zip(rings[:-1], rings[1:]):
            for i in range(n):
                j = (i + 1) % n
                try:
                    bm.faces.new((a[i], a[j], b[j], b[i]))
                except ValueError:
                    pass
        if caps:
            bm.faces.new(rings[0])
            bm.faces.new(rings[-1])
        bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-5)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        _assign_mat(bm, mat)
        _bevel_sharp(bm, bevel, segments=seg, min_angle_deg=min_angle_deg)
        self.add_bm(bm, M)

    def cyl(
        self,
        p0: Sequence[float],
        p1: Sequence[float],
        r: float,
        r1: Optional[float] = None,
        segs: int = 16,
        bevel: float = 0.0,
        seg: int = 1,
        caps: bool = True,
        mat: str = "soviet_steel",
        M: Optional[Matrix] = None,
    ) -> None:
        v0, v1 = Vector(p0), Vector(p1)
        d = v1 - v0
        if d.length < 1e-6:
            return
        bm = _new_bm()
        bmesh.ops.create_cone(
            bm,
            cap_ends=caps,
            cap_tris=False,
            segments=max(6, int(segs)),
            radius1=r,
            radius2=r if r1 is None else r1,
            depth=d.length,
        )
        _assign_mat(bm, mat)
        if bevel > 0.0:
            _bevel_sharp(bm, bevel, segments=seg, min_angle_deg=45.0)
        m = T((v0 + v1) * 0.5) @ align_z(d)
        if M is not None:
            m = M @ m
        self.add_bm(bm, m)

    def lathe(
        self,
        origin: Sequence[float],
        axis: Sequence[float],
        profile: Sequence[Tuple[float, float]],
        segs: int = 24,
        mat: str = "soviet_steel",
        mats: Optional[Sequence[str]] = None,
        chamfer: float = 0.0,
        M: Optional[Matrix] = None,
    ) -> None:
        """Revolve profile [(z_along_axis, radius), ...] about `axis` through `origin`."""
        prof = chamfer_profile(profile, chamfer) if (chamfer > 0.0 and mats is None) else list(profile)
        bm = _new_bm()
        rings: List[List[bmesh.types.BMVert]] = []
        for (d, rad) in prof:
            if rad < 1e-6:
                rings.append([bm.verts.new((0.0, 0.0, d))])
            else:
                rings.append(
                    [bm.verts.new((rad * cos(2.0 * pi * k / segs), rad * sin(2.0 * pi * k / segs), d)) for k in range(segs)]
                )
        for i in range(len(prof) - 1):
            a, b = rings[i], rings[i + 1]
            mi = _mat_idx(mats[i]) if mats is not None else _mat_idx(mat)
            for k in range(segs):
                k2 = (k + 1) % segs
                if len(a) == 1 and len(b) == 1:
                    continue
                if len(a) == 1:
                    vs = (a[0], b[k2], b[k])
                elif len(b) == 1:
                    vs = (a[k], a[k2], b[0])
                else:
                    vs = (a[k], a[k2], b[k2], b[k])
                try:
                    f = bm.faces.new(vs)
                    f.material_index = mi
                    f.smooth = True
                except ValueError:
                    pass
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        m = T(origin) @ align_z(axis)
        if M is not None:
            m = M @ m
        self.add_bm(bm, m)

    def tube(
        self,
        pts: Sequence[Sequence[float]],
        r: float,
        segs: int = 8,
        mat: str = "bare_steel",
        caps: bool = True,
        closed: bool = False,
        radii: Optional[Sequence[float]] = None,
        M: Optional[Matrix] = None,
    ) -> None:
        """Sweep a circular cross-section along a 3D polyline using parallel-transport frames."""
        vpts = [Vector(p) for p in pts]
        n = len(vpts)
        if n < 2:
            return
        tang: List[Vector] = []
        for i in range(n):
            if closed:
                t = vpts[(i + 1) % n] - vpts[i - 1]
            elif i == 0:
                t = vpts[1] - vpts[0]
            elif i == n - 1:
                t = vpts[-1] - vpts[-2]
            else:
                t = (vpts[i + 1] - vpts[i]).normalized() + (vpts[i] - vpts[i - 1]).normalized()
            tang.append(t.normalized() if t.length > 1e-8 else Vector((0.0, 0.0, 1.0)))

        up = Vector((0.0, 0.0, 1.0))
        if abs(tang[0].dot(up)) > 0.95:
            up = Vector((1.0, 0.0, 0.0))
        normal = (up - tang[0] * up.dot(tang[0])).normalized()
        binorm = tang[0].cross(normal).normalized()

        bm = _new_bm()
        rings: List[List[bmesh.types.BMVert]] = []
        for i, p in enumerate(vpts):
            if i > 0:
                rot_q = tang[i - 1].rotation_difference(tang[i])
                normal = (rot_q @ normal).normalized()
                binorm = tang[i].cross(normal).normalized()
            ri = radii[i] if radii is not None else r
            ring = []
            for k in range(segs):
                a = 2.0 * pi * k / segs
                ring.append(bm.verts.new(p + (normal * cos(a) + binorm * sin(a)) * ri))
            rings.append(ring)

        count = n if closed else n - 1
        for i in range(count):
            r0, r1 = rings[i], rings[(i + 1) % n]
            for k in range(segs):
                k2 = (k + 1) % segs
                bm.faces.new((r0[k], r0[k2], r1[k2], r1[k]))
        if caps and not closed:
            bm.faces.new(rings[0][::-1])
            bm.faces.new(rings[-1])
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
        _assign_mat(bm, mat)
        self.add_bm(bm, M)


# ==============================================================================
# High-Level Hard-Surface Builders
# ==============================================================================

def hex_bolt_stamp(r: float = 0.014, h: float = 0.010, mat: str = "gunmetal") -> Stamp:
    key = (round(r, 4), round(h, 4), mat)
    if key not in _BOLT_CACHE:
        g = Geo()
        # Washer + hex head + top chamfer
        g.lathe(
            (0.0, 0.0, 0.0),
            (0.0, 0.0, 1.0),
            [(0.0, r * 1.25), (h * 0.25, r * 1.25), (h * 0.25, r * 0.95)],
            segs=10,
            mat=mat,
        )
        g.cyl((0.0, 0.0, h * 0.2), (0.0, 0.0, h), r, r1=r * 0.92, segs=6, bevel=h * 0.15, mat=mat)
        _BOLT_CACHE[key] = Stamp(g)
    return _BOLT_CACHE[key]


def scatter_bolts_along_loop(
    geo: Geo,
    pts2d: Sequence[Tuple[float, float]],
    z: float = 0.0,
    spacing: float = 0.16,
    r: float = 0.014,
    h: float = 0.010,
    mat: str = "gunmetal",
    M: Optional[Matrix] = None,
) -> None:
    """Scatter hex bolts evenly around a closed 2D edge loop in local XY plane at height `z`."""
    n = len(pts2d)
    segs = [(Vector(pts2d[(i + 1) % n]) - Vector(pts2d[i])).length for i in range(n)]
    total = sum(segs)
    if total < 1e-4:
        return
    count = max(4, round(total / max(spacing, 0.02)))
    st = hex_bolt_stamp(r, h, mat)
    base_m = M if M is not None else Matrix.Identity(4)
    for k in range(count):
        s = (k + 0.5) * total / count
        for i in range(n):
            if s <= segs[i] or i == n - 1:
                t = s / max(segs[i], 1e-6)
                p = Vector(pts2d[i]).lerp(Vector(pts2d[(i + 1) % n]), min(1.0, max(0.0, t)))
                geo.stamp(st, base_m @ T(p.x, p.y, z))
                break
            s -= segs[i]


def weld_bead_curve(
    geo: Geo,
    pts3d: Sequence[Sequence[float]],
    radius: float = 0.012,
    segs: int = 6,
    ripple_amp: float = 0.0028,
    step: float = 0.028,
    mat: str = "weld_steel",
    closed: bool = False,
    M: Optional[Matrix] = None,
) -> None:
    """Organic rippled weld bead swept along a 3D seam polyline."""
    vpts = [Vector(p) for p in pts3d]
    if len(vpts) < 2:
        return
    sampled: List[Vector] = []
    radii: List[float] = []
    seg_count = len(vpts) if closed else len(vpts) - 1
    phase = 0.0
    for i in range(seg_count):
        a = vpts[i]
        b = vpts[(i + 1) % len(vpts)]
        dist = (b - a).length
        subs = max(1, int(round(dist / max(step, 0.01))))
        for k in range(subs):
            t = k / subs
            sampled.append(a.lerp(b, t))
            radii.append(radius + ripple_amp * sin(phase))
            phase += 2.6
    if not closed:
        sampled.append(vpts[-1])
        radii.append(radius)
    geo.tube(sampled, radius, segs=segs, mat=mat, caps=not closed, closed=closed, radii=radii, M=M)


def beveled_armor_slab(
    geo: Geo,
    pts2d: Sequence[Tuple[float, float]],
    thickness: float,
    bevel: float = 0.016,
    seg: int = 2,
    mat: str = "soviet_steel",
    weld_bead: bool = False,
    bolt_spacing: float = 0.0,
    bolt_inset: float = 0.04,
    M: Optional[Matrix] = None,
) -> None:
    """Extruded bevelled armor plate lying in local XY from z=0..thickness with optional welds & bolts."""
    geo.prism(pts2d, 0.0, thickness, axis="z", bevel=bevel, seg=seg, mat=mat, M=M)
    if weld_bead:
        seam = [(p[0], p[1], 0.004) for p in pts2d]
        weld_bead_curve(geo, seam, radius=min(0.012, thickness * 0.28), closed=True, M=M)
    if bolt_spacing > 0.0:
        # Shrink polygon toward centroid for bolt inset
        cx = sum(p[0] for p in pts2d) / len(pts2d)
        cy = sum(p[1] for p in pts2d) / len(pts2d)
        inset_pts = []
        for p in pts2d:
            v = Vector((p[0] - cx, p[1] - cy))
            l = v.length
            if l > bolt_inset * 1.5:
                v *= (l - bolt_inset) / l
            inset_pts.append((cx + v.x, cy + v.y))
        scatter_bolts_along_loop(geo, inset_pts, z=thickness, spacing=bolt_spacing, M=M)


def cast_turret_shell(
    geo: Geo,
    base_pts2d: Sequence[Tuple[float, float]],
    top_pts2d: Sequence[Tuple[float, float]],
    height: float,
    bevel: float = 0.045,
    seg: int = 3,
    mat: str = "soviet_steel",
    M: Optional[Matrix] = None,
) -> None:
    """Sloped cast-steel turret body lofted from base ring -> mid bulge -> roof ring with heavy cast bevels."""
    n = len(base_pts2d)
    if len(top_pts2d) != n:
        raise ValueError("base_pts2d and top_pts2d must have identical point counts")
    sec0 = [(p[0], p[1], 0.0) for p in base_pts2d]
    sec1 = [
        (0.58 * a[0] + 0.42 * b[0], 0.58 * a[1] + 0.42 * b[1], height * 0.48)
        for a, b in zip(base_pts2d, top_pts2d)
    ]
    sec2 = [(p[0], p[1], height) for p in top_pts2d]
    geo.loft([sec0, sec1, sec2], bevel=bevel, seg=seg, mat=mat, caps=True, M=M)


def engine_deck_grille(
    geo: Geo,
    center: Sequence[float],
    size: Tuple[float, float],
    slats: int = 10,
    slat_angle: float = 38.0,
    frame_w: float = 0.04,
    depth: float = 0.06,
    mat: str = "soviet_steel",
    inner_mat: str = "void",
    M: Optional[Matrix] = None,
) -> None:
    """Recessed armored engine deck grille with angled louvres and dark intake backing."""
    lx, ly = size
    base = (M if M is not None else Matrix.Identity(4)) @ T(center)
    # Dark recessed backing plate
    geo.box((0.0, 0.0, -depth * 0.5), (lx - frame_w, ly - frame_w, 0.015), bevel=0.002, seg=1, mat=inner_mat, M=base)
    # Perimeter armor frame (4 bevelled rails)
    geo.box((0.0, (ly - frame_w) * 0.5, 0.0), (lx, frame_w, depth), bevel=0.008, seg=1, mat=mat, M=base)
    geo.box((0.0, -(ly - frame_w) * 0.5, 0.0), (lx, frame_w, depth), bevel=0.008, seg=1, mat=mat, M=base)
    geo.box(((lx - frame_w) * 0.5, 0.0, 0.0), (frame_w, ly - 2 * frame_w, depth), bevel=0.008, seg=1, mat=mat, M=base)
    geo.box((-(lx - frame_w) * 0.5, 0.0, 0.0), (frame_w, ly - 2 * frame_w, depth), bevel=0.008, seg=1, mat=mat, M=base)
    # Angled armored louvre slats
    inner_x = lx - 2.0 * frame_w
    inner_y = ly - 2.0 * frame_w
    pitch = inner_x / max(1, slats)
    for i in range(slats):
        sx = -inner_x * 0.5 + (i + 0.5) * pitch
        geo.box((sx, 0.0, 0.005), (pitch * 0.72, inner_y, 0.012), rot=(0.0, slat_angle, 0.0), bevel=0.003, seg=1, mat="gunmetal", M=base)


def lifting_eye(
    geo: Geo,
    origin: Sequence[float],
    normal: Sequence[float] = (0.0, 0.0, 1.0),
    up: Sequence[float] = (1.0, 0.0, 0.0),
    radius: float = 0.055,
    thick: float = 0.016,
    mat: str = "bare_steel",
    M: Optional[Matrix] = None,
) -> None:
    """Forged tank lifting lug welded onto an armor plate."""
    fm = frame(origin, normal, up)
    if M is not None:
        fm = M @ fm
    geo.box((0.0, 0.0, thick * 0.4), (radius * 2.4, thick * 1.8, thick * 0.8), bevel=0.004, seg=1, mat=mat, M=fm)
    pts = [(radius * cos(pi * k / 10), 0.0, thick * 0.6 + radius * sin(pi * k / 10)) for k in range(11)]
    geo.tube(pts, thick * 0.55, segs=6, mat=mat, caps=True, M=fm)


def tow_hook(
    geo: Geo,
    origin: Sequence[float],
    normal: Sequence[float] = (1.0, 0.0, 0.0),
    up: Sequence[float] = (0.0, 0.0, 1.0),
    scale: float = 1.0,
    mat: str = "bare_steel",
) -> None:
    """Heavy forged hull tow hook + clevis pin."""
    m = frame(origin, normal, up) @ S(scale)
    geo.box((0.0, 0.0, 0.04), (0.14, 0.10, 0.08), bevel=0.01, seg=1, mat="soviet_steel", M=m)
    pts = [
        (0.0, 0.0, 0.06),
        (0.0, 0.0, 0.16),
        (-0.07, 0.0, 0.21),
        (-0.13, 0.0, 0.15),
        (-0.09, 0.0, 0.09),
    ]
    geo.tube(fillet_path(pts, 0.03, 3), 0.026, segs=8, mat=mat, caps=True, M=m)
    geo.cyl((0.0, -0.07, 0.11), (0.0, 0.07, 0.11), 0.018, segs=8, mat="gunmetal", M=m)


def braided_tow_cable(
    geo: Geo,
    pts3d: Sequence[Sequence[float]],
    radius: float = 0.020,
    strands: int = 3,
    twist_turns: float = 12.0,
    mat: str = "bare_steel",
    loop_ends: bool = True,
    M: Optional[Matrix] = None,
) -> None:
    """Helically twisted multi-strand steel tow cable with crimped steel eye loops."""
    vpts = [Vector(p) for p in pts3d]
    if len(vpts) < 2:
        return
    # Resample smoothly along polyline
    dense: List[Vector] = []
    cum = [0.0]
    for a, b in zip(vpts[:-1], vpts[1:]):
        cum.append(cum[-1] + (b - a).length)
    total_len = max(cum[-1], 1e-4)
    samples = max(24, int(twist_turns * 8))
    for s_idx in range(samples + 1):
        target = total_len * (s_idx / samples)
        for seg_i in range(len(vpts) - 1):
            if target <= cum[seg_i + 1] or seg_i == len(vpts) - 2:
                span = max(cum[seg_i + 1] - cum[seg_i], 1e-6)
                t = min(1.0, max(0.0, (target - cum[seg_i]) / span))
                dense.append(vpts[seg_i].lerp(vpts[seg_i + 1], t))
                break

    # Build twisted strands around centerline
    strand_r = radius * 0.56
    offset_r = radius * 0.44
    up = Vector((0.0, 0.0, 1.0))
    tang0 = (dense[1] - dense[0]).normalized()
    if abs(tang0.dot(up)) > 0.92:
        up = Vector((1.0, 0.0, 0.0))
    n_vec = (up - tang0 * up.dot(tang0)).normalized()
    b_vec = tang0.cross(n_vec).normalized()

    frames_nb: List[Tuple[Vector, Vector]] = [(n_vec, b_vec)]
    prev_t = tang0
    for i in range(1, len(dense)):
        t_cur = (dense[min(i + 1, len(dense) - 1)] - dense[max(i - 1, 0)]).normalized()
        q = prev_t.rotation_difference(t_cur)
        n_vec = (q @ n_vec).normalized()
        b_vec = t_cur.cross(n_vec).normalized()
        frames_nb.append((n_vec, b_vec))
        prev_t = t_cur

    for s in range(strands):
        s_pts = []
        base_ang = 2.0 * pi * s / strands
        for i, p in enumerate(dense):
            ang = base_ang + 2.0 * pi * twist_turns * (i / samples)
            nv, bv = frames_nb[i]
            s_pts.append(p + (nv * cos(ang) + bv * sin(ang)) * offset_r)
        geo.tube(s_pts, strand_r, segs=5, mat=mat, caps=True, M=M)

    if loop_ends:
        for idx, tdir in ((0, (dense[0] - dense[1]).normalized()), (-1, (dense[-1] - dense[-2]).normalized())):
            fm = frame(dense[idx], tdir)
            if M is not None:
                fm = M @ fm
            # Crimped ferrule + eye loop
            geo.cyl((0.0, 0.0, -0.02), (0.0, 0.0, 0.06), radius * 1.45, segs=8, mat="gunmetal", M=fm)
            loop_pts = [
                (0.0, 0.045 * sin(2.0 * pi * k / 12), 0.06 + 0.075 * (1.0 - cos(2.0 * pi * k / 12)))
                for k in range(12)
            ]
            geo.tube(loop_pts, radius * 0.72, segs=6, mat=mat, closed=True, M=fm)


def kontakt5_era_brick(
    geo: Geo,
    center: Sequence[float],
    size: Tuple[float, float, float] = (0.28, 0.16, 0.075),
    rot: Optional[Sequence[float] | Matrix] = None,
    mat: str = "soviet_era",
    M: Optional[Matrix] = None,
) -> None:
    """Detailed Kontakt-5 Explosive Reactive Armor brick with bevelled wedge cap and 4 corner mounting bolts."""
    lx, ly, lz = size
    base = T(center)
    if rot is not None:
        base = base @ (rot if isinstance(rot, Matrix) else R(*rot))
    if M is not None:
        base = M @ base
    # Main tapered ERA cassette
    geo.box((0.0, 0.0, 0.0), (lx, ly, lz), bevel=min(0.012, lz * 0.22), seg=2, mat=mat, taper=(0.90, 0.90), M=base)
    # Recessed mounting flange at base
    geo.box((0.0, 0.0, -lz * 0.42), (lx * 1.04, ly * 1.04, lz * 0.18), bevel=0.004, seg=1, mat="gunmetal", M=base)
    # 4 corner mounting bolts
    st = hex_bolt_stamp(r=0.011, h=0.009, mat="gunmetal")
    for sx in (-1, 1):
        for sy in (-1, 1):
            geo.stamp(st, base @ T(sx * lx * 0.36, sy * ly * 0.34, lz * 0.5))


def era_array(
    geo: Geo,
    origin: Sequence[float],
    count_x: int,
    count_y: int = 1,
    brick_size: Tuple[float, float, float] = (0.28, 0.16, 0.075),
    gap: float = 0.018,
    mat: str = "soviet_era",
    M: Optional[Matrix] = None,
) -> None:
    """Grid array of Kontakt-5 ERA bricks centered around `origin` in local XY."""
    bx, by, _bz = brick_size
    px = bx + gap
    py = by + gap
    base = (M if M is not None else Matrix.Identity(4)) @ T(origin)
    for ix in range(count_x):
        for iy in range(count_y):
            cx = (ix - (count_x - 1) * 0.5) * px
            cy = (iy - (count_y - 1) * 0.5) * py
            kontakt5_era_brick(geo, (cx, cy, 0.0), size=brick_size, mat=mat, M=base)


def fuel_drum(
    geo: Geo,
    center: Sequence[float],
    radius: float = 0.22,
    length: float = 0.78,
    axis: Sequence[float] = (0.0, 1.0, 0.0),
    ribs: int = 3,
    straps: bool = True,
    mat: str = "soviet_steel",
    strap_mat: str = "gunmetal",
    M: Optional[Matrix] = None,
) -> None:
    """External Soviet cylindrical fuel drum with stamped rolling ribs, filler bung, and mounting straps."""
    hl = length * 0.5
    prof: List[Tuple[float, float]] = [
        (-hl, 0.0),
        (-hl, radius * 0.90),
        (-hl + 0.025, radius * 0.90),
        (-hl + 0.025, radius * 1.02),
        (-hl + 0.055, radius * 1.02),
        (-hl + 0.065, radius),
    ]
    for i in range(ribs):
        z_r = -hl * 0.55 + (i / max(1, ribs - 1)) * (length * 0.55) if ribs > 1 else 0.0
        prof.extend([(z_r - 0.022, radius), (z_r - 0.01, radius * 1.045), (z_r + 0.01, radius * 1.045), (z_r + 0.022, radius)])
    prof.extend([
        (hl - 0.065, radius),
        (hl - 0.055, radius * 1.02),
        (hl - 0.025, radius * 1.02),
        (hl - 0.025, radius * 0.90),
        (hl, radius * 0.90),
        (hl, 0.0),
    ])
    geo.lathe(center, axis, prof, segs=24, mat=mat, M=M)
    # Filler cap + twin steel hold-down straps
    fm = T(center) @ align_z(axis)
    if M is not None:
        fm = M @ fm
    geo.cyl((radius * 0.55, 0.0, hl - 0.02), (radius * 0.55, 0.0, hl + 0.035), 0.038, segs=10, mat=strap_mat, M=fm)
    if straps:
        for sz in (-hl * 0.62, hl * 0.62):
            geo.lathe((0.0, 0.0, sz), (0.0, 0.0, 1.0), [(-0.025, radius * 1.01), (-0.025, radius * 1.06), (0.025, radius * 1.06), (0.025, radius * 1.01)], segs=24, mat=strap_mat, M=fm)


def smoke_discharger_bank(
    geo: Geo,
    origin: Sequence[float],
    normal: Sequence[float] = (1.0, 0.0, 0.0),
    up: Sequence[float] = (0.0, 0.0, 1.0),
    count: int = 4,
    fan_deg: float = 34.0,
    pitch_deg: float = 32.0,
    mat: str = "soviet_steel",
    cap_mat: str = "rubber",
    M: Optional[Matrix] = None,
) -> None:
    """Cluster of 81mm Tucha-style turret smoke grenade dischargers with rubber dust caps."""
    fm = frame(origin, normal, up)
    if M is not None:
        fm = M @ fm
    # Mounting bracket plate
    geo.box((0.0, 0.0, 0.015), (0.09, count * 0.095 + 0.04, 0.03), bevel=0.005, seg=1, mat=mat, M=fm)
    for i in range(count):
        t = (i / (count - 1) - 0.5) if count > 1 else 0.0
        y_off = t * (count - 1) * 0.092
        yaw = t * fan_deg
        tm = fm @ T(0.0, y_off, 0.03) @ R(yaw, -pitch_deg, 0.0)
        geo.lathe(
            (0.0, 0.0, 0.0),
            (0.0, 0.0, 1.0),
            [(0.0, 0.0), (0.0, 0.042), (0.24, 0.042), (0.245, 0.048), (0.275, 0.048), (0.28, 0.040), (0.28, 0.0)],
            segs=14,
            mats=[mat, mat, mat, cap_mat, cap_mat, cap_mat],
            M=tm,
        )


def commander_cupola(
    geo: Geo,
    center: Sequence[float],
    radius: float = 0.34,
    height: float = 0.19,
    vision_blocks: int = 6,
    hatch_open_deg: float = 0.0,
    mat: str = "soviet_steel",
    glass_mat: str = "optic_glass",
    M: Optional[Matrix] = None,
) -> None:
    """Armored commander cupola ring with recessed glass periscope vision blocks, hinged hatch, and bolts."""
    base = (M if M is not None else Matrix.Identity(4)) @ T(center)
    # Sloped armored base ring
    geo.lathe(
        (0.0, 0.0, 0.0),
        (0.0, 0.0, 1.0),
        [
            (0.0, radius * 1.12),
            (0.03, radius * 1.12),
            (height * 0.82, radius * 0.98),
            (height, radius * 0.90),
            (height, radius * 0.78),
            (height * 0.65, radius * 0.78),
        ],
        segs=28,
        mat=mat,
        M=base,
    )
    # Recessed periscope housings + glass optics around circumference
    for k in range(vision_blocks):
        ang = 2.0 * pi * k / vision_blocks
        pm = base @ R(0.0, 0.0, math.degrees(ang)) @ T(radius * 0.98, 0.0, height * 0.56)
        geo.box((0.0, 0.0, 0.0), (0.08, 0.13, 0.075), bevel=0.008, seg=1, mat=mat, M=pm)
        geo.box((0.038, 0.0, 0.0), (0.018, 0.095, 0.044), bevel=0.003, seg=1, mat=glass_mat, M=pm)
    # Hinged hatch lid
    hm = base @ T(-radius * 0.78, 0.0, height) @ R(0.0, -hatch_open_deg, 0.0) @ T(radius * 0.78, 0.0, 0.0)
    geo.lathe(
        (0.0, 0.0, 0.0),
        (0.0, 0.0, 1.0),
        [(0.0, radius * 0.84), (0.035, radius * 0.82), (0.055, radius * 0.70), (0.06, 0.0)],
        segs=24,
        mat=mat,
        M=hm,
    )
    # Hatch grab handle + hinge block
    geo.box((-radius * 0.80, 0.0, height + 0.02), (0.09, 0.16, 0.05), bevel=0.008, seg=1, mat="gunmetal", M=base)
    geo.tube(
        fillet_path([(radius * 0.35, -0.09, 0.05), (radius * 0.35, -0.09, 0.11), (radius * 0.35, 0.09, 0.11), (radius * 0.35, 0.09, 0.05)], 0.02, 3),
        0.012,
        segs=6,
        mat="gunmetal",
        M=hm,
    )


def tank_gun_barrel(
    geo: Geo,
    origin: Sequence[float],
    direction: Sequence[float] = (1.0, 0.0, 0.0),
    length: float = 3.4,
    base_r: float = 0.095,
    tip_r: float = 0.062,
    bore_evac_t: float = 0.44,
    muzzle_brake: bool = True,
    thermal_sleeve: bool = True,
    mat: str = "soviet_steel",
    tip_mat: str = "gunmetal",
    M: Optional[Matrix] = None,
) -> Vector:
    """
    Detailed main tank cannon with thermal sleeve bands, asymmetric bore evacuator,
    muzzle reference sensor, optional slotted muzzle brake, and hollow rifled bore.
    Returns world-space muzzle tip position for placing a `MUZZLE_0` socket!
    """
    d = Vector(direction).normalized()
    orig = Vector(origin)
    ev0 = length * (bore_evac_t - 0.09)
    ev1 = length * (bore_evac_t + 0.09)
    r_mid = base_r + (tip_r - base_r) * bore_evac_t
    ev_r = r_mid * 1.52

    prof: List[Tuple[float, float]] = [
        (0.0, base_r * 1.32),
        (length * 0.14, base_r * 1.28),
        (length * 0.16, base_r * 1.06 if thermal_sleeve else base_r),
        (ev0 - 0.04, r_mid * 1.05),
        (ev0, ev_r),
        (ev1, ev_r),
        (ev1 + 0.05, r_mid * 0.96),
        (length - 0.04, tip_r),
        (length, tip_r * 1.08),
        (length, tip_r * 0.62),
        (length - 0.35, tip_r * 0.58),  # deep dark hollow bore
    ]
    geo.lathe(orig, d, prof, segs=24, mat=mat, chamfer=0.008, M=M)

    fm = T(orig) @ align_z(d)
    if M is not None:
        fm = M @ fm

    # Thermal sleeve clamp rings
    if thermal_sleeve:
        for frac in (0.20, 0.31, 0.58, 0.72, 0.85):
            z = length * frac
            rc = base_r + (tip_r - base_r) * frac + 0.008
            geo.lathe((0.0, 0.0, z), (0.0, 0.0, 1.0), [(-0.02, rc), (-0.02, rc + 0.012), (0.02, rc + 0.012), (0.02, rc)], segs=20, mat=tip_mat, M=fm)

    # Slotted heavy Soviet muzzle brake
    if muzzle_brake:
        geo.box((0.0, 0.0, length + 0.14), (tip_r * 2.5, tip_r * 3.1, 0.32), bevel=0.016, seg=2, mat=tip_mat, M=fm)
        for sz in (length + 0.07, length + 0.20):
            geo.box((0.0, 0.0, sz), (tip_r * 2.6, tip_r * 1.5, 0.065), bevel=0.005, seg=1, mat="void", M=fm)
        tip_len = length + 0.30
    else:
        tip_len = length

    # Muzzle reference sensor mast at tip
    geo.cyl((0.0, tip_r * 0.95, length - 0.05), (0.0, tip_r * 1.65, length - 0.05), 0.012, segs=8, mat=tip_mat, M=fm)

    tip_pos = orig + d * tip_len
    return (M @ tip_pos) if M is not None else tip_pos


def copper_induction_coil(
    geo: Geo,
    center: Sequence[float],
    radius: float = 0.65,
    height: float = 1.25,
    turns: int = 7,
    wire_r: float = 0.042,
    taper_top: float = 0.78,
    mat: str = "aged_copper",
    M: Optional[Matrix] = None,
) -> None:
    """Helical heavy copper Tesla induction coil (for Tesla Coil, Tesla Tank, Tesla Reactor)."""
    per_turn = 18
    total_pts = turns * per_turn
    pts = []
    for k in range(total_pts + 1):
        t = k / total_pts
        ang = 2.0 * pi * turns * t
        r = radius * (1.0 - t + t * taper_top)
        z = (t - 0.5) * height
        pts.append((r * cos(ang), r * sin(ang), z))
    base = (M if M is not None else Matrix.Identity(4)) @ T(center)
    geo.tube(pts, wire_r, segs=10, mat=mat, caps=True, M=base)


def ceramic_insulator_stack(
    geo: Geo,
    p0: Sequence[float],
    p1: Sequence[float],
    base_r: float = 0.14,
    discs: int = 6,
    mat: str = "ceramic_insulator",
    core_mat: str = "bare_steel",
    M: Optional[Matrix] = None,
) -> None:
    """High-voltage ribbed porcelain insulator column with steel end flanges (Tesla / Prism structures)."""
    v0, v1 = Vector(p0), Vector(p1)
    d = v1 - v0
    L = d.length
    if L < 1e-4:
        return
    # Steel end caps
    prof: List[Tuple[float, float]] = [(0.0, 0.0), (0.0, base_r * 0.85), (L * 0.08, base_r * 0.85), (L * 0.08, base_r * 0.55)]
    mats: List[str] = [core_mat, core_mat, core_mat]
    span = L * 0.84
    step = span / max(1, discs)
    for i in range(discs):
        z0 = L * 0.08 + i * step
        prof.extend([
            (z0 + step * 0.22, base_r * 0.52),
            (z0 + step * 0.45, base_r),
            (z0 + step * 0.62, base_r),
            (z0 + step * 0.85, base_r * 0.52),
        ])
        mats.extend([mat, mat, mat, mat])
    prof.extend([(L * 0.92, base_r * 0.55), (L * 0.92, base_r * 0.85), (L, base_r * 0.85), (L, 0.0)])
    mats.extend([mat, core_mat, core_mat, core_mat])
    geo.lathe(v0, d, prof, segs=20, mats=mats, M=M)


# ==============================================================================
# Object Finalization, Weighted Normals & Cast-Steel Micro-Displacement
# ==============================================================================

def apply_weighted_normals(obj: bpy.types.Object, keep_sharp: bool = True, weight: int = 50) -> None:
    """Apply Blender 5.2 WeightedNormal modifier for razor-sharp bevel shading on armor slabs."""
    mod = obj.modifiers.new(name="WeightedNormal", type="WEIGHTED_NORMAL")
    mod.weight = weight
    mod.keep_sharp = keep_sharp
    mod.mode = "FACE_AREA"


def add_subd_cast_steel(
    obj: bpy.types.Object,
    levels: int = 2,
    disp_strength: float = 0.008,
    disp_scale: float = 0.14,
) -> None:
    """Add Catmull-Clark Subdivision + procedural cast-steel pitted micro-displacement."""
    sub = obj.modifiers.new(name="CastSubD", type="SUBSURF")
    sub.levels = levels
    sub.render_levels = levels

    tex = bpy.data.textures.get("RA2_CastSteelNoise") or bpy.data.textures.new("RA2_CastSteelNoise", type="CLOUDS")
    tex.noise_scale = disp_scale
    tex.noise_depth = 3

    disp = obj.modifiers.new(name="CastMicroDisp", type="DISPLACE")
    disp.texture = tex
    disp.texture_coords = "OBJECT"
    disp.strength = disp_strength
    disp.mid_level = 0.5


def finalize_geo_to_object(
    geo: Geo,
    name: str,
    collection: Optional[bpy.types.Collection] = None,
    weighted_normals: bool = True,
    mat_map: Optional[Dict[str, bpy.types.Material]] = None,
    free_geo: bool = True,
) -> bpy.types.Object:
    """Convert a `Geo` accumulator into a clean Blender Object with material slots and weighted normals."""
    me = bpy.data.meshes.new(name)
    geo.bm.to_mesh(me)
    if free_geo:
        geo.free()

    # Attach material slots in canonical MAT_NAMES order
    for mname in MAT_NAMES:
        mat = mat_map.get(mname) if mat_map else bpy.data.materials.get(mname)
        if mat is None:
            mat = bpy.data.materials.new(mname)
            mat.use_nodes = True
        me.materials.append(mat)

    me.update(calc_edges=True)
    obj = bpy.data.objects.new(name, me)
    target_col = collection if collection is not None else bpy.context.scene.collection
    target_col.objects.link(obj)

    if weighted_normals:
        apply_weighted_normals(obj)

    return obj
