"""First-glance check for SPEC 'Colour in the right places' (art direction 2026-12-04).

Usage:
  python first_glance_check.py <gamecam_vs_stock.png> "<stock box x0,y0,x1,y1>" "<remake box x0,y0,x1,y1>" <team_hue_lo> <team_hue_hi> [out.png]

Boxes: a loose rectangle around each model INCLUDING a few px of plain ground on every border (the ground
colour is taken from the box border). Team hue range in Oklab degrees: red 15-45, orange 45-65, yellow 85-110,
green 125-160, cyan 185-220, blue 240-290, purple 295-335, pink 335-360. Prints the numbers both sides and
PASS/FAIL against the remake rules; writes a colour | greyscale | greyscale-25% strip (stock above remake).

The object mask is automatic (Oklab distance from the border ground, cast shadow removed) and therefore
approximate: compare remake against stock measured by the SAME script on the SAME image, which is what the
rules do. Read-only on its inputs.
"""
import sys
from collections import deque
import numpy as np
from PIL import Image

M1 = np.array([[0.4122214708, 0.5363325363, 0.0514459929], [0.2119034982, 0.6806995451, 0.1073969566],
               [0.0883024619, 0.2817188376, 0.6299787005]])
M2 = np.array([[0.2104542553, 0.7936177850, -0.0040720468], [1.9779984951, -2.4285922050, 0.4505937099],
               [0.0259040371, 0.7827717662, -0.8086757670]])


def oklab(rgb):
    c = rgb / 255.0
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    return np.cbrt(lin @ M1.T) @ M2.T


def blocks(mask):
    """sizes of 8-connected components, largest first"""
    h, w = mask.shape
    seen = np.zeros_like(mask, bool)
    sizes = []
    for y, x in zip(*np.nonzero(mask)):
        if seen[y, x]:
            continue
        n = 0
        q = deque([(y, x)])
        seen[y, x] = True
        while q:
            cy, cx = q.popleft()
            n += 1
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = cy + dy, cx + dx
                    if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not seen[ny, nx]:
                        seen[ny, nx] = True
                        q.append((ny, nx))
        sizes.append(n)
    return sorted(sizes, reverse=True)


def blur(a, r):
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    from PIL import ImageFilter
    return np.asarray(im.filter(ImageFilter.GaussianBlur(r))).astype(float)


def measure(crop, th0, th1):
    h, w, _ = crop.shape
    lab = oklab(crop.reshape(-1, 3)).reshape(h, w, 3)
    luma = crop @ np.array([0.2126, 0.7152, 0.0722])
    border = np.concatenate([lab[:6].reshape(-1, 3), lab[-6:].reshape(-1, 3),
                             lab[:, :6].reshape(-1, 3), lab[:, -6:].reshape(-1, 3)])
    g = np.median(border, axis=0)
    gl = np.median(np.concatenate([luma[:6].ravel(), luma[-6:].ravel(), luma[:, :6].ravel(), luma[:, -6:].ravel()]))
    L, a, b = lab[..., 0], lab[..., 1], lab[..., 2]
    C = np.hypot(a, b)
    hue = np.degrees(np.arctan2(b, a)) % 360
    gh = np.degrees(np.arctan2(g[2], g[1])) % 360
    dh = np.abs((hue - gh + 180) % 360 - 180)
    dE = np.linalg.norm(lab - g, axis=2)
    shadow = (L < g[0] - 0.04) & (C > 0.02) & (dh < 25)
    obj = (dE > 0.06) & ~shadow
    lo, hi = th0, th1
    inhue = ((hue > lo) & (hue < hi)) if lo < hi else ((hue > lo) | (hue < hi))
    team = obj & inhue & (C > 0.10)
    body = obj & ~team
    n = obj.sum()
    r = {}
    r['object_px'] = int(n)
    r['p50_L'] = float(np.percentile(L[body], 50)) if body.any() else 0.0
    r['p50_L_all'] = float(np.percentile(L[obj], 50)) if obj.any() else 0.0
    r['p90_L'] = float(np.percentile(L[body], 90))
    r['p90_luma_minus_ground'] = float(np.percentile(luma[body], 90) - gl)
    r['pct_brighter_ground+15'] = 100 * float((luma[body] > gl + 15).mean())
    r['pct_body_near_ground_dE<0.05'] = 100 * float((dE[body] < 0.05).mean())
    r['pct_nonteam_C>0.08'] = 100 * float((C[body] > 0.08).sum() / n)
    r['pct_nonteam_offhue_C>0.05'] = 100 * float(((C > 0.05) & (dh > 45) & body).sum() / n)
    r['body_mean_C'] = float(C[body].mean())
    r['team_pct'] = 100 * float(team.sum() / n)
    sz = blocks(team) if team.sum() else []
    r['team_top3_share'] = 100 * float(sum(sz[:3]) / max(1, sum(sz)))
    r['team_blocks_>=0.5pct'] = int(sum(1 for s in sz if s >= 0.005 * n))
    if team.sum():
        r['team_luma_minus_body_median'] = float(np.median(luma[team]) - np.median(luma[body]))
        r['team_luma_minus_body_p98'] = float(np.median(luma[team]) - np.percentile(luma[body], 98))
    lb = luma.copy()
    lb[~obj] = gl
    fine = np.abs(lb - blur(lb, 2))[obj].std()
    large = blur(lb, 6)[obj].std()
    r['form_over_detail'] = float(large / max(fine, 1e-6))
    return r


def main():
    path = sys.argv[1]
    sb = [int(v) for v in sys.argv[2].split(',')]
    rb = [int(v) for v in sys.argv[3].split(',')]
    th0, th1 = float(sys.argv[4]), float(sys.argv[5])
    im = np.asarray(Image.open(path).convert('RGB')).astype(float)
    S = measure(im[sb[1]:sb[3], sb[0]:sb[2]], th0, th1)
    R = measure(im[rb[1]:rb[3], rb[0]:rb[2]], th0, th1)
    print(f"{'metric':34s} {'stock':>9s} {'remake':>9s}")
    for k in S:
        print(f"{k:34s} {S[k]:9.2f} {R.get(k, float('nan')):9.2f}")
    checks = [
        ('p90 L >= stock - 0.03', R['p90_L'] >= S['p90_L'] - 0.03),
        ('p90 luma >= ground + 40', R['p90_luma_minus_ground'] >= 40),
        ('>=25% body brighter than ground+15', R['pct_brighter_ground+15'] >= 25),
        ('near-ground <= stock + 5', R['pct_body_near_ground_dE<0.05'] <= S['pct_body_near_ground_dE<0.05'] + 5),
        ('non-team C>0.08 <= stock + 1.5', R['pct_nonteam_C>0.08'] <= S['pct_nonteam_C>0.08'] + 1.5),
        ('off-hue C>0.05 <= stock + 2', R['pct_nonteam_offhue_C>0.05'] <= S['pct_nonteam_offhue_C>0.05'] + 2),
        ('body mean C <= 1.2 x stock', R['body_mean_C'] <= 1.2 * S['body_mean_C']),
        ('team area >= 0.9 x stock', R['team_pct'] >= 0.9 * S['team_pct']),
        ('team top-3 blocks >= 75%', R['team_top3_share'] >= 75),
        ('team not above body p98', R.get('team_luma_minus_body_p98', -1) <= 0),
        ('form/detail >= 0.9 x stock', R['form_over_detail'] >= 0.9 * S['form_over_detail']),
    ]
    for name, ok in checks:
        print(('PASS ' if ok else 'FAIL ') + name)
    dp50 = R['p50_L'] - S['p50_L']
    dp50_all = R['p50_L_all'] - S['p50_L_all']
    if dp50 > 0.15 or dp50_all > 0.15:
        print(
            f"WARN p50_L over-brightened vs stock (body {R['p50_L']:.2f} vs {S['p50_L']:.2f}, delta {dp50:+.2f}; "
            f"all {R['p50_L_all']:.2f} vs {S['p50_L_all']:.2f}, delta {dp50_all:+.2f} > +0.15)"
        )
    else:
        print(
            f"INFO p50_L vs stock OK (body {R['p50_L']:.2f} vs {S['p50_L']:.2f}, delta {dp50:+.2f}; "
            f"all {R['p50_L_all']:.2f} vs {S['p50_L_all']:.2f}, delta {dp50_all:+.2f})"
        )
    if len(sys.argv) > 6:
        rows = []
        for bx in (sb, rb):
            c = Image.fromarray(im[bx[1]:bx[3], bx[0]:bx[2]].astype(np.uint8))
            gr = c.convert('L').convert('RGB')
            small = c.convert('L').resize((max(1, c.width // 4), max(1, c.height // 4)), Image.BILINEAR)
            small = small.resize(c.size, Image.NEAREST).convert('RGB')
            row = Image.new('RGB', (c.width * 3, c.height))
            for i, p in enumerate((c, gr, small)):
                row.paste(p, (i * c.width, 0))
            rows.append(row)
        W = max(r.width for r in rows)
        out = Image.new('RGB', (W, sum(r.height for r in rows)), (40, 40, 40))
        y = 0
        for r in rows:
            out.paste(r, (0, y))
            y += r.height
        out.save(sys.argv[6])


if __name__ == '__main__':
    main()
