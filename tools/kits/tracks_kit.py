"""
tracks_kit.py — Articulated Armored Track & Running Gear Generator (Blender 5.2.2)
==================================================================================
Generates high-detail tank running gear in meters (+X forward, +Y left, +Z up):
  - Individually detailed track links (dual guide horns, grouser bars, rubber pads, pin bosses)
    instanced cleanly around a closed convex/catenary track spline!
  - Toothed drive sprockets (dual tooth rings + mud-clearing ports + bolted carrier)
  - Idler wheels (spoked rims + track tensioner crank)
  - Dual rubber-tyred dished road wheels with 12-bolt hubs & lightening recesses
  - Trailing torsion-bar suspension arms + rubber bump stops
  - Return rollers
  - Armored mudguards & segmented rubber side skirts with team-color panel accents
"""

from __future__ import annotations

import math
from math import atan2, cos, degrees, pi, sin
from typing import Dict, List, Optional, Sequence, Tuple

from mathutils import Matrix, Vector

from . import hs_kit as hs
from .hs_kit import Geo, Stamp, T, R, S, frame, hex_bolt_stamp


def track_link_stamp(
    width: float = 0.58,
    pitch: float = 0.175,
    thick: float = 0.055,
    grouser_h: float = 0.022,
    guide_horn_h: float = 0.082,
    mat_steel: str = "gunmetal",
    mat_pad: str = "rubber",
    detail: int = 0,
) -> Stamp:
    """
    Single articulated double-pin tank track link centered at origin:
      +X = travel direction along spline
      +Y = across track width (-width/2 .. +width/2)
      +Z = outward (ground-contact face at +Z, wheel-contact & guide horn at -Z)
    """
    g = Geo()
    hw = width * 0.5
    hp = pitch * 0.5
    ht = thick * 0.5

    # Main cast steel link body
    g.box((0.0, 0.0, 0.0), (pitch * 0.78, width * 0.88, thick), bevel=0.008, seg=1, mat=mat_steel)

    # Front & rear raised grouser cleats on ground side (+Z)
    for sx in (-1.0, 1.0):
        g.box(
            (sx * pitch * 0.28, 0.0, ht + grouser_h * 0.45),
            (pitch * 0.18, width * 0.86, grouser_h),
            bevel=0.004,
            seg=1,
            mat="bare_steel",
        )

    # Twin bolted rubber road pads on ground side (+Z)
    if detail == 0:
        for sy in (-1.0, 1.0):
            g.box(
                (0.0, sy * width * 0.22, ht + grouser_h * 0.55),
                (pitch * 0.44, width * 0.34, grouser_h * 1.15),
                bevel=0.007,
                seg=1,
                taper=(0.88, 0.88),
                mat=mat_pad,
            )

    # End connectors & steel track pin bosses on both outboard/inboard edges
    for sy in (-1.0, 1.0):
        g.box(
            (hp * 0.85, sy * (hw - 0.025), 0.0),
            (pitch * 0.42, 0.055, thick * 1.12),
            bevel=0.006,
            seg=1,
            mat="bare_steel",
        )
    # Hinge pin cylinder spanning full width
    g.cyl((-hp * 0.92, -hw, 0.0), (-hp * 0.92, hw, 0.0), thick * 0.34, segs=8, mat="bare_steel")

    # Center guide horn protruding inward (-Z) toward the dual road wheels
    g.box(
        (0.0, 0.0, -(ht + guide_horn_h * 0.45)),
        (pitch * 0.42, 0.055, guide_horn_h),
        bevel=0.006,
        seg=1,
        taper=(0.55, 0.48),
        mat="bare_steel",
    )
    return Stamp(g)


def compute_track_spline(
    road_wheels_xzr: Sequence[Tuple[float, float, float]],
    sprocket_xzr: Tuple[float, float, float],
    idler_xzr: Tuple[float, float, float],
    return_rollers_xzr: Optional[Sequence[Tuple[float, float, float]]] = None,
    top_sag: float = 0.022,
    samples_per_circle: int = 48,
) -> List[Tuple[float, float]]:
    """
    Compute closed counter-clockwise 2D convex envelope (x, z) wrapping around
    road wheels, drive sprocket, and front idler, with subtle catenary sag along top run.
    """
    circles = list(road_wheels_xzr) + [sprocket_xzr, idler_xzr]
    pts: List[Tuple[float, float]] = []
    for cx, cz, r in circles:
        for k in range(samples_per_circle):
            a = 2.0 * pi * k / samples_per_circle
            pts.append((round(cx + r * cos(a), 5), round(cz + r * sin(a), 5)))
    pts = sorted(set(pts))

    def cross(o: Tuple[float, float], a: Tuple[float, float], b: Tuple[float, float]) -> float:
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower: List[Tuple[float, float]] = []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0.0:
            lower.pop()
        lower.append(p)
    upper: List[Tuple[float, float]] = []
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0.0:
            upper.pop()
        upper.append(p)
    hull = lower[:-1] + upper[:-1]

    # Add realistic catenary sag on top run between sprocket and idler (and between return rollers if present)
    if top_sag > 0.0 and len(hull) > 4:
        x_lo = min(sprocket_xzr[0], idler_xzr[0]) + 0.15
        x_hi = max(sprocket_xzr[0], idler_xzr[0]) - 0.15
        z_mid = 0.5 * (min(p[1] for p in hull) + max(p[1] for p in hull))
        roller_xs = sorted([r[0] for r in return_rollers_xzr]) if return_rollers_xzr else []
        anchors = [x_lo] + [rx for rx in roller_xs if x_lo < rx < x_hi] + [x_hi]

        # Subdivide long top spans so sag is curved smoothly
        dense: List[Tuple[float, float]] = []
        n = len(hull)
        for i in range(n):
            a = hull[i]
            b = hull[(i + 1) % n]
            dist = math.hypot(b[0] - a[0], b[1] - a[1])
            is_top = (a[1] > z_mid and b[1] > z_mid)
            subs = max(1, int(round(dist / 0.14))) if is_top else 1
            for k in range(subs):
                t = k / subs
                px = a[0] + (b[0] - a[0]) * t
                pz = a[1] + (b[1] - a[1]) * t
                if is_top and x_lo < px < x_hi:
                    for a0, a1 in zip(anchors[:-1], anchors[1:]):
                        if a0 <= px <= a1 and (a1 - a0) > 1e-4:
                            u = (px - a0) / (a1 - a0)
                            pz -= top_sag * 4.0 * u * (1.0 - u)
                            break
                dense.append((px, pz))
        return dense
    return hull


def build_instanced_track_links(
    geo: Geo,
    path_xz: Sequence[Tuple[float, float]],
    y_center: float,
    width: float = 0.58,
    pitch: float = 0.175,
    thick: float = 0.055,
    link_stamp: Optional[Stamp] = None,
) -> int:
    """
    Instance individual 3D track links uniformly around the closed spline `path_xz`
    at lateral position `y_center`. Returns total number of links placed.
    """
    n = len(path_xz)
    if n < 3:
        return 0
    vpts = [Vector((p[0], p[1])) for p in path_xz]
    # Compute outward normals along CCW path and offset to neutral line (half link thickness outside wheels)
    neutral: List[Vector] = []
    for i in range(n):
        t = (vpts[(i + 1) % n] - vpts[i - 1]).normalized()
        out_n = Vector((t.y, -t.x))
        neutral.append(vpts[i] + out_n * (thick * 0.5))

    cum = [0.0]
    for i in range(n):
        cum.append(cum[-1] + (neutral[(i + 1) % n] - neutral[i]).length)
    total_len = cum[-1]
    link_count = max(12, int(round(total_len / max(pitch, 0.04))))
    eff_pitch = total_len / link_count

    st = link_stamp if link_stamp is not None else track_link_stamp(width=width, pitch=eff_pitch * 0.96, thick=thick)

    def sample_at(s_dist: float) -> Tuple[Vector, Vector]:
        s_dist = s_dist % total_len
        for i in range(n):
            if s_dist <= cum[i + 1] or i == n - 1:
                seg_l = max(cum[i + 1] - cum[i], 1e-6)
                t = min(1.0, max(0.0, (s_dist - cum[i]) / seg_l))
                a = neutral[i]
                b = neutral[(i + 1) % n]
                pos = a.lerp(b, t)
                tang = (b - a).normalized()
                return pos, tang
        return neutral[0], Vector((1.0, 0.0))

    for k in range(link_count):
        s0 = k * eff_pitch
        pos, tang = sample_at(s0)
        # CCW tangent = (tx, tz), outward normal = (tz, -tx)
        out_n = Vector((tang.y, 0.0, -tang.x)).normalized()
        x_dir = Vector((tang.x, 0.0, tang.y)).normalized()
        # frame(origin, zdir=outward, xhint=tangent) -> +Z outward (ground), +X along belt, +Y across
        m = frame((pos.x, y_center, pos.y), out_n, x_dir)
        geo.stamp(st, m)

    return link_count


# ==============================================================================
# Wheel, Sprocket, Idler, Roller & Torsion-Bar Arm Stamps (axis along local +Y)
# ==============================================================================

def drive_sprocket_stamp(
    radius: float = 0.34,
    width: float = 0.54,
    teeth: int = 12,
    mat_steel: str = "bare_steel",
    mat_hub: str = "soviet_steel",
) -> Stamp:
    """Toothed dual-ring drive sprocket with mud-clearing ports, bolted hub, and final-drive housing."""
    g = Geo()
    ax = (0.0, 1.0, 0.0)
    hw = width * 0.5
    pts: List[Tuple[float, float]] = []
    for k in range(teeth):
        a0 = 2.0 * pi * k / teeth
        for da, rr in ((-0.16, radius * 0.90), (-0.07, radius * 1.14), (0.07, radius * 1.14), (0.16, radius * 0.90)):
            pts.append((rr * cos(a0 + da), rr * sin(a0 + da)))
    for yo in (hw * 0.72, -hw * 0.72):
        g.prism(pts, yo - 0.028, yo + 0.028, axis="y", bevel=0.006, seg=1, mat=mat_steel)

    prof = [
        (-hw * 0.80, radius * 0.36),
        (-hw * 0.80, radius * 0.74),
        (hw * 0.76, radius * 0.74),
        (hw * 0.84, radius * 0.62),
        (hw * 0.78, radius * 0.44),
        (hw * 0.96, radius * 0.36),
        (hw * 1.02, radius * 0.22),
        (hw * 1.02, 0.0),
    ]
    g.lathe((0.0, 0.0, 0.0), ax, prof, segs=24, mat=mat_hub)

    # Ring of 12 bolts around hub
    bst = hex_bolt_stamp(r=0.015, h=0.012, mat=mat_steel)
    for k in range(teeth):
        a = 2.0 * pi * k / teeth
        g.stamp(bst, frame((radius * 0.66 * cos(a), hw * 0.80, radius * 0.66 * sin(a)), ax))
    # Final-drive gearbox flange toward hull (-Y)
    g.lathe((0.0, 0.0, 0.0), ax, [(-hw * 1.35, radius * 0.56), (-hw * 1.18, radius * 0.70), (-hw * 0.82, radius * 0.70)], segs=16, mat=mat_hub)
    return Stamp(g)


def idler_wheel_stamp(
    radius: float = 0.32,
    width: float = 0.52,
    spokes: int = 6,
    mat: str = "soviet_steel",
    rim_mat: str = "bare_steel",
) -> Stamp:
    """Dual-disc track tensioner idler wheel with reinforcing ribs and bolted hub."""
    g = Geo()
    ax = (0.0, 1.0, 0.0)
    hw = width * 0.5
    prof_out = [
        (0.055, radius * 0.32),
        (0.055, radius * 0.96),
        (0.08, radius),
        (hw * 0.86, radius),
        (hw * 0.92, radius * 0.94),
        (hw * 0.92, radius * 0.80),
        (hw * 0.74, radius * 0.72),
        (hw * 0.72, radius * 0.42),
        (hw * 0.95, radius * 0.30),
        (hw * 0.98, 0.0),
    ]
    g.lathe((0.0, 0.0, 0.0), ax, prof_out, segs=24, mat=mat)
    # Inboard disc
    prof_in = [
        (-hw * 0.92, radius * 0.32),
        (-hw * 0.92, radius * 0.96),
        (-hw * 0.86, radius),
        (-0.08, radius),
        (-0.055, radius * 0.96),
        (-0.055, radius * 0.32),
    ]
    g.lathe((0.0, 0.0, 0.0), ax, prof_in, segs=20, mat=mat)
    # Reinforcing dish spokes & hub bolts
    for k in range(spokes):
        a = 2.0 * pi * k / spokes
        g.box((radius * 0.52 * cos(a), hw * 0.76, radius * 0.52 * sin(a)), (radius * 0.42, 0.04, 0.036), rot=(0.0, -degrees(a), 0.0), bevel=0.005, seg=1, mat=mat)
    bst = hex_bolt_stamp(r=0.013, h=0.011, mat=rim_mat)
    for k in range(8):
        a = 2.0 * pi * k / 8
        g.stamp(bst, frame((radius * 0.22 * cos(a), hw * 0.96, radius * 0.22 * sin(a)), ax))
    g.cyl((0.0, -hw * 1.35, 0.0), (0.0, -0.05, 0.0), radius * 0.28, segs=12, mat=mat)
    return Stamp(g)


def road_wheel_stamp(
    radius: float = 0.36,
    width: float = 0.54,
    bolts: int = 12,
    mat_hub: str = "soviet_steel",
    mat_tyre: str = "rubber",
    mat_bolt: str = "bare_steel",
) -> Stamp:
    """Dual rubber-tyred dished pressed-steel road wheel with 12-bolt hub & 6 lightening recesses."""
    g = Geo()
    ax = (0.0, 1.0, 0.0)
    hw = width * 0.5
    # Outboard wheel half with thick black rubber tyre rim
    prof_out = [
        (0.055, radius * 0.30),
        (0.055, radius * 0.95),
        (0.075, radius),
        (hw * 0.88, radius),
        (hw * 0.94, radius * 0.95),
        (hw * 0.94, radius * 0.82),
        (hw * 0.88, radius * 0.78),
        (hw * 0.74, radius * 0.70),
        (hw * 0.70, radius * 0.44),
        (hw * 0.82, radius * 0.36),
        (hw * 0.96, radius * 0.28),
        (hw * 1.00, radius * 0.18),
        (hw * 1.00, 0.0),
    ]
    mats_out = [
        mat_hub, mat_tyre, mat_tyre, mat_tyre, mat_tyre,
        mat_hub, mat_hub, mat_hub, mat_hub, mat_hub, mat_bolt, mat_bolt,
    ]
    g.lathe((0.0, 0.0, 0.0), ax, prof_out, segs=28, mats=mats_out)

    # 6 stamped lightening dish rings
    for k in range(6):
        a = 2.0 * pi * (k + 0.5) / 6
        c = (radius * 0.55 * cos(a), hw * 0.74, radius * 0.55 * sin(a))
        g.lathe(c, ax, [(0.0, radius * 0.16), (0.015, radius * 0.16), (0.022, radius * 0.13), (0.0, radius * 0.10), (-0.008, 0.0)], segs=12, mat=mat_hub)

    # 12-bolt outer hub ring
    bst = hex_bolt_stamp(r=0.012, h=0.010, mat=mat_bolt)
    for k in range(bolts):
        a = 2.0 * pi * k / bolts
        g.stamp(bst, frame((radius * 0.22 * cos(a), hw * 0.97, radius * 0.22 * sin(a)), ax))

    # Inboard wheel half
    prof_in = [
        (-hw * 0.94, radius * 0.30),
        (-hw * 0.94, radius * 0.95),
        (-hw * 0.88, radius),
        (-0.075, radius),
        (-0.055, radius * 0.95),
        (-0.055, radius * 0.30),
    ]
    g.lathe((0.0, 0.0, 0.0), ax, prof_in, segs=24, mats=[mat_hub, mat_tyre, mat_tyre, mat_tyre, mat_hub])
    g.cyl((0.0, -hw * 1.38, 0.0), (0.0, -0.05, 0.0), radius * 0.26, segs=12, mat=mat_hub)
    return Stamp(g)


def torsion_bar_arm_stamp(
    arm_len: float = 0.38,
    rise_z: float = 0.18,
    y_inboard: float = -0.36,
    mat: str = "soviet_steel",
    bump_mat: str = "rubber",
) -> Stamp:
    """Trailing torsion-bar swingarm + hull bearing boss + rubber bump stop."""
    g = Geo()
    g.cyl((0.0, y_inboard - 0.04, 0.0), (0.0, y_inboard + 0.10, 0.0), 0.075, segs=10, mat=mat)
    g.cyl((arm_len, y_inboard - 0.08, rise_z), (arm_len, y_inboard + 0.08, rise_z), 0.09, segs=10, mat=mat)
    # Forged swingarm beam connecting wheel hub to torsion-bar pivot
    mid = (arm_len * 0.5, y_inboard + 0.02, rise_z * 0.5)
    ang = degrees(atan2(rise_z, arm_len))
    g.box(mid, (math.hypot(arm_len, rise_z), 0.08, 0.11), rot=(0.0, -ang, 0.0), bevel=0.014, seg=1, mat=mat)
    # Rubber bump stop above arm
    g.box((arm_len * 0.72, y_inboard + 0.02, rise_z + 0.20), (0.12, 0.09, 0.08), bevel=0.012, seg=1, mat=bump_mat)
    return Stamp(g)


def return_roller_stamp(radius: float = 0.115, width: float = 0.44, mat: str = "soviet_steel", mat_tyre: str = "rubber") -> Stamp:
    g = Geo()
    hw = width * 0.5
    prof = [
        (-hw * 0.4, radius * 0.40),
        (-hw * 0.4, radius * 0.90),
        (-hw * 0.3, radius),
        (hw * 0.85, radius),
        (hw * 0.95, radius * 0.90),
        (hw * 0.95, radius * 0.45),
        (hw * 1.05, radius * 0.30),
        (hw * 1.05, 0.0),
    ]
    g.lathe((0.0, 0.0, 0.0), (0.0, 1.0, 0.0), prof, segs=16, mats=[mat, mat_tyre, mat_tyre, mat_tyre, mat, mat, mat])
    g.box((0.0, -hw * 1.15, 0.0), (0.11, width * 0.95, 0.09), bevel=0.012, seg=1, mat=mat)
    return Stamp(g)


def build_fender_and_skirt(
    geo: Geo,
    x_min: float,
    x_max: float,
    y_center: float,
    width: float,
    z_top: float,
    side_sign: int = 1,
    skirt_height: float = 0.36,
    panels: int = 6,
    mat_fender: str = "soviet_steel",
    mat_skirt: str = "rubber",
    mat_team: str = "team_paint",
) -> None:
    """Armored track mudguard top plate + curved front/rear mudflaps + segmented ballistic skirts."""
    length = x_max - x_min
    xc = 0.5 * (x_min + x_max)
    # Main top fender shelf
    geo.box((xc, y_center, z_top), (length, width * 1.12, 0.045), bevel=0.010, seg=1, mat=mat_fender)
    # Sloped front & rear armored mudguards
    geo.box((x_max + 0.14, y_center, z_top - 0.11), (0.34, width * 1.10, 0.038), rot=(0.0, 36.0, 0.0), bevel=0.008, seg=1, mat=mat_fender)
    geo.box((x_min - 0.12, y_center, z_top - 0.10), (0.30, width * 1.10, 0.038), rot=(0.0, -34.0, 0.0), bevel=0.008, seg=1, mat=mat_fender)

    # Segmented ballistic side skirts hanging outboard along the track
    y_out = y_center + side_sign * (width * 0.55)
    p_len = (length * 0.92) / max(1, panels)
    for i in range(panels):
        px = (x_min + length * 0.04) + (i + 0.5) * p_len
        # Bold team-color stripe on middle-front panels for instant RTS faction readability
        p_mat = mat_team if i in (panels - 2, panels - 3) else mat_skirt
        geo.box(
            (px, y_out, z_top - skirt_height * 0.52),
            (p_len - 0.025, 0.032, skirt_height),
            bevel=0.008,
            seg=1,
            mat=p_mat,
        )
        # Upper hinge bracket per skirt panel
        geo.box((px, y_out + side_sign * 0.015, z_top - 0.02), (p_len * 0.45, 0.045, 0.055), bevel=0.006, seg=1, mat="gunmetal")


def build_running_gear(
    geo: Geo,
    y_offset: float = 1.32,
    road_wheel_xs: Sequence[float] = (-1.92, -1.15, -0.38, 0.38, 1.15, 1.92),
    wheel_z: float = 0.38,
    wheel_r: float = 0.36,
    sprocket: Tuple[float, float, float] = (-2.48, 0.68, 0.34),
    idler: Tuple[float, float, float] = (2.52, 0.72, 0.32),
    roller_xs: Sequence[float] = (-1.45, 0.0, 1.45),
    roller_r: float = 0.115,
    track_w: float = 0.58,
    link_pitch: float = 0.175,
    add_skirts: bool = True,
    mat_primary: str = "soviet_steel",
    mat_team: str = "team_paint",
) -> Dict[str, int]:
    """
    One-call complete left + right articulated tank running gear assembly.
    Returns summary dict with track link counts and wheel counts.
    """
    rw_tuples = [(x, wheel_z, wheel_r) for x in road_wheel_xs]
    # Compute return roller heights touching underside of top track run
    sx, sz, sr = sprocket
    ix, iz, ir = idler
    rr_tuples: List[Tuple[float, float, float]] = []
    for rx in roller_xs:
        t = (rx - sx) / max(ix - sx, 1e-4)
        top_z = (sz + sr) + t * ((iz + ir) - (sz + sr))
        rr_tuples.append((rx, top_z - roller_r, roller_r))

    spline = compute_track_spline(rw_tuples, sprocket, idler, rr_tuples)
    link_st = track_link_stamp(width=track_w, pitch=link_pitch * 0.96, thick=0.055)
    wheel_st = road_wheel_stamp(radius=wheel_r, width=track_w * 0.92, mat_hub=mat_primary)
    spr_st = drive_sprocket_stamp(radius=sr, width=track_w * 0.92, mat_hub=mat_primary)
    idl_st = idler_wheel_stamp(radius=ir, width=track_w * 0.90, mat=mat_primary)
    arm_st = torsion_bar_arm_stamp(mat=mat_primary)
    rol_st = return_roller_stamp(radius=roller_r, width=track_w * 0.76, mat=mat_primary)

    total_links = 0
    for sgn in (1, -1):
        yc = sgn * y_offset
        mir = S(1.0, float(sgn), 1.0)
        total_links += build_instanced_track_links(geo, spline, y_center=yc, width=track_w, pitch=link_pitch, link_stamp=link_st)

        for idx, (wx, wz, _wr) in enumerate(rw_tuples):
            geo.stamp(wheel_st, T(wx, yc, wz) @ mir @ R(0.0, 23.0 * idx, 0.0))
            geo.stamp(arm_st, T(wx, yc, wz) @ mir)

        geo.stamp(spr_st, T(sx, yc, sz) @ mir @ R(0.0, 11.0, 0.0))
        geo.stamp(idl_st, T(ix, yc, iz) @ mir @ R(0.0, 7.0, 0.0))

        for rx, rz, _rr in rr_tuples:
            geo.stamp(rol_st, T(rx, yc - sgn * 0.06, rz) @ mir)

        if add_skirts:
            z_fender = max(sz + sr, iz + ir) + 0.14
            build_fender_and_skirt(
                geo,
                x_min=min(sx, ix) - 0.35,
                x_max=max(sx, ix) + 0.35,
                y_center=yc,
                width=track_w,
                z_top=z_fender,
                side_sign=sgn,
                mat_fender=mat_primary,
                mat_team=mat_team,
            )

    return {
        "track_links_total": total_links,
        "road_wheels_total": len(rw_tuples) * 2,
        "return_rollers_total": len(rr_tuples) * 2,
    }
