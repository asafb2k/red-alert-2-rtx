# Red Alert 2 Remake — Style Bible (Phase 0, binding)

**Owner of this file:** A02 Art Director / A03 Technical Art Director. **Date:** 2026-12-24. **Status:** binding for every element agent.
Read with: `bible/FACTION_SOVIET.md`, `bible/FACTION_ALLIED.md`, `bible/ASSET_CONTRACT.md`, `WORKER_BRIEF.md`.

This bible carries over **every** art-direction lesson Asaf already paid for in the Zero Hour remake (`D:\ZH-Graphics`, read-only):
`assets\remake\SPEC.md`, `shots\artdir\AUDIT_VERDICT.md`, `WORKER_BRIEF.md` and the ChinaTankDragon kit. Where a rule says *(ZH)*, it
was learned there, usually the hard way. Do not relitigate those rules; build on them.

---

## 1. The direction in one line

> **RA2 silhouettes, real-world craft.**
> Westwood's iconic, slightly exaggerated shapes and faction colour language, built as believable present-day military
> hardware and architecture with physically based materials, at 4K and under hardware ray tracing.

**The only test that counts.** Put the element next to the 2000 original at the RA2 camera on the same ground under the same sun.
The remake must **win at first glance**, before anyone zooms in. Then it must **hold up in a 4K close-up** as well as the best ZH
assets do (ChinaTankDragon close-ups are the floor, not the ceiling).

The two failure modes we have already seen, and must never repeat:

| Failure | Where it happened | What it looks like |
|---|---|---|
| **Toy** | Old `red-alert-2-rtx` WebGPU build | Unbevelled boxes, cylinders and cones; flat colours; bloom hiding missing detail. |
| **Realistic but losing** | ZH remake, before the 2026-12-07 audit | Lots of detail, but dark, noisy and camouflaged into the ground. Saturated accents tried to compensate. The 2003 original won at first glance. |

## 2. Lessons inherited from Zero Hour (binding)

| # | ZH lesson (date, source) | RA2 rule |
|---|---|---|
| L1 | Remake looked "shady / matte" next to 2003 (2026-11-30, SPEC "Look and team colour") | Crisp sheen. Clean painted metal roughness 0.40–0.55, worn edges lower, real metal, glass, optics and water glossy. Not everything 0.8–0.95. |
| L2 | The colour push went wrong: blue, green and red panels and candy-striped pipes (2026-12-04, SPEC "Colour in the right places") | **Team colour is the only loud hue.** Base palette is 2–3 related, clean faction hues. Accents are rare, small, functional and muted (≤ 3 % of the surface). |
| L3 | Bodies dissolved into the ground by value (2026-12-07 audit, finding 1) | **Light body, +40 luma above the local ground** (§3). Value first, hue second. |
| L4 | Camo, mottling and grime broke up the primary planes (audit finding 2) | Clean planes: the top / side / underside lighting step must beat any camo or grime variation. |
| L5 | Team colour fragmented into strips, or glowed like a highlighter (audit findings 3 and 6.3) | 1–3 **solid, integrated** team blocks on signature parts. ≥ 75 % of team pixels in the top 3 blocks. Team paint stays at or below body p98 brightness. |
| L6 | Signature silhouettes got shrunk into "realistic" generic shapes (audit finding 5) | Keep and slightly **exaggerate** the 3–5 primary masses that identify the unit at the RTS camera. |
| L7 | Faction material families drifted together (audit finding 4) | Each faction has one distinct family (§4, faction files). No cross-faction drift. |
| L8 | Large plain panels made of repeated primitives (SPEC "Where the pilots fell short") | Big surfaces get secondary forms placed *for a reason*: stiffeners, access panels, weld seams, bolted joints, stowage, cabling. |
| L9 | Wear driven only by noise (same) | Wear is **placed at its cause** (§9). One dust colour per biome. |
| L10 | Soft textures in close-ups (same) | 4096² masters for every class. |
| L11 | Perfect mirrors render as white patches under the game sky (SPEC "Mirrors") | Polished metal roughness ≥ 0.25. Otherwise use dark glass with metallic 0. |
| L12 | Lamp light pools baked into emissive maps (SPEC "Emissive") | Emissive only on the light source itself. The engine makes the light. |
| L13 | Things thinner than about 0.5 game units alias away at the RTS camera (SPEC "Game conversion") | Parts thinner than 0.12 m get real thickness, or live in LOD0 only. |
| L14 | Local AI mesh generation was rejected for hard surfaces: melted edges, one fused surface (SPEC "Method", 2026-11-28 pilots) | Hard surfaces are **scripted Blender models built from kits**. Generative tools only for concepts and organic forms (ASSET_CONTRACT §11). |
| L15 | Engine "vivid" look made everything worse; ground micro-contrast competed with units (audit finding 6) | Calm terrain. Ground detail is quieter than unit detail at the RTS camera. Assets are authored for a neutral tonemap with saturation ≈ 1.0. |

## 3. Value structure (first rule, measured)

2003 and 2000 art read because of **value**, not colour. Squint test at the RTS camera: bright sunlit tops, mid sides, dark openings and
undersides. The object separates from the ground by value.

**Measured gate.** Run `tools/qa/first_glance_check.py`, a verbatim copy of Asaf's
`D:\ZH-Graphics\shots\artdir\director\first_glance_check.py`. Run it on `review/gamecam_vs_original.png`. Thresholds:

- Sunlit body top decile: `p90_luma_minus_ground >= +40` and `p90_L >= original - 0.03`.
- `>= 25 %` of body pixels brighter than ground + 15 luma.
- Body pixels that sit on the ground's colour (`dE < 0.05`) `<= original + 5 %`.
- Near-white bevel and top highlights; near-black tracks, openings and seams. The silhouette must pop in greyscale and at 25 % downscale.

**Biome adaptation.** The gate runs on the **temperate** review ground. The other grounds are checked by eye in `review/biomes.png`:

| Biome | Ground (CC0) | Rule |
|---|---|---|
| Temperate (gate) | `acg_Grass004` / `ph_leafy_grass` | The full +40 gate. |
| Desert | `ph_gravelly_sand` / `ph_dry_ground_rocks` | +40 gate. Bodies one step off the sand hue (ZH audit rule). |
| Urban | `ph_rock_tile_floor` + asphalt | +30 is enough. Asphalt is dark; concrete pads are not. |
| Snow | `ph_snow_02` / `acg_Snow010A` | +40 is impossible here. Bodies must sit **≥ 40 below** snow luma in their mid tones, and keep near-white top highlights so they don't turn into dark holes. Team colour carries the read. |

## 4. Colour discipline

- **One loud colour per object: the team colour.** Every high-chroma hue is a player colour in RA2: Gold, Red, Blue, Green, Orange,
  Sky Blue, Purple, Pink. So **no non-team surface may carry a saturated hue, ever**. That rules out red crates, blue tarps, yellow rails,
  green jerry cans and hazard stripes at body scale.
- **Base palette:** two or three related faction hues, moderate-to-low chroma, *clean*. Not grey-brown mush, not dark, not matte. Variety
  comes from **value and material** (paint vs bare metal vs rubber vs canvas vs glass vs concrete), not from new hues.
- **Accents:** lamp lenses, one functional warning band where a real machine has one, stencils in off-white or black. Total non-team
  accent area ≤ 3 % of the visible surface, and muted.
- **Confetti gate (measured):**
  - non-team pixels with `C > 0.08` ≤ original + 1.5 %
  - off-hue pixels with `C > 0.05` ≤ original + 2 %
  - body mean chroma ≤ 1.2 × original
- **Emissive faction signatures are the one exception** (Tesla ion cyan-white, Prism white-gold, Chrono blue, Iron Curtain red, Desolator
  and nuclear green). They are *light*, not paint. In the **idle** state they cover ≤ 1.5 % of object pixels, a small bright core and
  never a large glowing area. In charging or firing states they may bloom, and those states are not gated. They are defined per faction.

## 5. Team colour (bold, consolidated, integrated)

RA2 paints team colour **big**. Soviet vehicles in particular carry large remap areas on turret and hull sides, and the remake must
match that boldness (ZH 2026-11-30: "team colour BOLD like 2003").

- **Where:** large painted panels that face the RTS camera, on the signature parts the 2000 original remapped. Measure those from the
  extracted voxel or SHP: palette indices 16–31 are the remap ramp.
- **How much:** team pixels at the RTS camera are **1.0–1.5 ×** the original's, with a gate floor of 0.9 ×.
- **Consolidated:** ≥ 75 % of team pixels in the 3 largest connected blocks. No polka dots, no thin pinstripes, no stickers.
- **Integrated:** team paint shares the body's shading, bevel highlights and wear, and its median luma stays **≤ body p98**. No flat
  glowing highlighter. No chalky wear that turns red into pink.
- **Mask contract:** `_hcm` ≥ 0.85 on team panels, wear over team ≤ 30 %. The albedo under the mask is neutral light paint (linear 0.80);
  the engine multiplies the player colour in.
- **Preview colour in reviews:** RA2 Red for Soviet elements, RA2 Blue for Allied elements, Gold for neutral and tech elements. Gate
  hue ranges in Oklab degrees: red 15–45, blue 240–290, yellow/gold 85–110.

## 6. Silhouette, proportion, scale

- **Keep the 2000 read.** At the RTS camera, the player must name the element in under a second from its silhouette.
- Find the **3–5 primary masses** in the original (for example, Rhino: wide hull, oversized turret, long barrel, track runs). Keep them,
  and exaggerate them slightly where realism would shrink them:
  - turrets +10–20 % over the real-world reference
  - barrels and emitters ×1.2–1.4 in diameter
  - signature ends (muzzles, coil tips, crystals) distinct and readable
- **Detail is grouped and secondary.** No scatter of small props that turns the top view into clutter.
- **World scale (A03 decision):**
  - 1 RA2 cell = **5.0 m**
  - 1 height level = 104/256 cell = **2.03 m**
  - Vehicles and infantry are built at real-world dimensions within the RA2 exaggeration allowance above.
  - Buildings **fit their `rules.ini` foundation** (W × H cells) within ±5 %.
  - Human-scale details on buildings (doors, stairs, rails) are built at 1.25× life size so they read; this is the ZH compromise, scaled down for RA2.
- **Hard-surface edges are all bevelled** with weighted normals. A sharp unbevelled edge on a hero surface is a defect.

## 7. Materials, sheen and ray tracing

Assets are authored for a neutral PBR pipeline with hardware RT (sun shadows, ReSTIR DI, reflections, ReSTIR GI). Give RT something
to show.

| Surface | Roughness | Metallic | Notes |
|---|---|---|---|
| Clean painted steel (body) | 0.40–0.55 | 0 | Worn edges 0.30–0.38 and slightly lighter (paint polished thin) *(ZH Dragon)*. |
| Team paint | 0.38–0.48 | 0 | A little glossier than the body, never brighter than body p98. |
| Big flat roofs and decks | 0.55–0.70 | 0 | A little rougher so they don't glare at the RTS camera. |
| Bare and worn steel | 0.28–0.45 | 1 | Never below 0.25 (L11). |
| Polished copper (Tesla), brass, gold | 0.25–0.38 | 1 | Oxidation raises roughness locally. |
| Glass, optics, periscopes, lamps | 0.02–0.08 | 0 | Dark, neutral, separate `GLASS` node, BLEND. Tint chroma ≤ 0.04. |
| Glazed ceramic insulators | 0.08–0.15 | 0 | Hero RT reflectors on Soviet Tesla tech. |
| Crystal (Prism) | 0.0–0.05 | 0 | Transmission, IOR 1.55, dispersion on. |
| Water | 0.02–0.10 | 0 | Flow-mapped normals; the engine does the reflection and refraction. |
| Rubber, canvas, concrete | 0.70–0.95 | 0 | Concrete has real variation (board marks, patching), roughness std ≥ 0.08. |

- **Roughness standard deviation ≥ 0.08** on every texture set (no plastic).
- Clearcoat only where real: Kirov envelope dope, civilian car paint.

## 8. Detail hierarchy

1. **Primary forms** (silhouette, 3–5 masses): read at 250 px.
2. **Secondary forms** (panels, hatches, ERA blocks, louvres, stowage, pipe runs, stairs): read at 600 px. Each one placed for a reason a
   real engineer would accept.
3. **Tertiary detail** (bolts, welds, rivets, cast texture, stencils): close-up only. It lives mostly in geometry for LOD0 and in the
   normal map. Fasteners smaller than 2 texels stay **out** of the normal map, because they alias into beaded lines *(ZH)*.

- **Top surfaces carry the most visible detail**, because the RTS camera looks down: decks, hatches, grilles, roofs.
- Bigger than ZH. The Dragon was 58k triangles in one 4K set. RA2 MBTs target 120–180k in 3 × 4K sets, with instanced track links
  (ASSET_CONTRACT §7). Spend the extra on **cast and forged surfaces** and the running gear: the Dragon's admitted weakness was
  "detail is bevelled primitives, no cast surfaces".

## 9. Wear and storytelling

- **Placed at its cause** *(ZH `kit.wear` registry, `stainmaps.py`)*: scuffs at hatches, steps and handles; boot dirt on walked plates;
  mud thrown by tracks low on the hull and wheels; soot above exhausts and at muzzles; rust weeping from specific fixings; fuel and oil
  runs under fillers and drains.
- **One dust colour per biome** that matches the ground. Concentrated low and in crevices. Upward-facing dust is light: the Dragon
  halved it (0.55 → 0.24) for good reason.
- **Edge wear is subtle.** Primer shows only in close-ups (≤ 1 % of area). Primer is low-chroma (faction files), never a team-like red.
- **Damage (`_D`, `_HULK`) must read at the RTS camera**: collapsed parts, holes, burn. A damaged asset that only looks "dirtier"
  fails. That was the Dragon's honest weakness #5. Team colour stays readable on `_D`.

## 10. Review lighting and cameras (identical for every element)

- **Sun-and-sky review rig:**
  - CC0 HDRI plus a sun disk, from the repo's review kit (K06).
  - A temperate HDRI for temperate review. The ZH `goegap_4k.hdr` (desert, CC0 Poly Haven) is used only for desert checks.
  - Sun elevation 45°, from the upper left of the RTS view (matches the RA2 sprite light).
- **RA2 parity camera:** orthographic, 30° elevation, 45° azimuth, which gives the 2:1 dimetric projection of RA2's 60 × 30 px cells.
  1 cell = 120 px at 1920 × 1080. Used for `gamecam_vs_original.png` and the first-glance gate.
- **Remake RTS camera:** perspective, 50° pitch, 30° vertical FOV, with the element at its gameplay screen size (an MBT is about 250 px
  long at 1080p). Used for `rts_view.png`.
- **Ground:** CC0 photoreal ground with a soft, feathered contact pad. No pale hard-edged slab *(ZH)*.
- **No text in compare images.** The original is on the left and the remake on the right, each filling its half. Captions are added
  later by the publish tool.

## 11. Night and emissive

- Lamps are small, bright emissive spots. Beacons are `BLINK_*` parts. Never large glowing white areas *(ZH)*.
- Soft emissive (below about a third of full) shows at night only. Bright emissive (lamps, screens, tech cores) shows always.
- Tech emissives are HDR (ASSET_CONTRACT §9). Every emissive part that should cast light also gets a `LIGHT_*` socket, so the engine can
  register it as a ReSTIR light.

## 12. Banned anti-patterns (automatic fail at review)

1. Untextured or flat-colour primitives. Unbevelled boxes. Cone trees. Sphere bushes.
2. Detail made by repeating one primitive across a big plain panel.
3. Noise-only grime films. Uniform blotch decals. Dark noisy camouflage that breaks the planes.
4. Any saturated non-team hue on paint, cloth, crates, cans, pipes or stripes (team-colour confetti).
5. Team colour as stickers, pinstripes, fragments, heavily weathered marks, or brighter than the body (highlighter).
6. Bodies at ground value, or darker than the 2000 original at the RTS camera.
7. Perfect mirrors (metallic 1, roughness < 0.25). Glossy *paint* everywhere. Matte everything (roughness 0.8–0.95 across the board).
8. Baked lighting or AO in `_alb`. Lamp light pools in `_ems`. Large glowing areas at idle.
9. AI-generated meshes used directly for hard-surface hero geometry (melted edges, fused parts).
10. Real-world military unit markings, company logos, copied Westwood or EA textures, sprites or emblem art. Windows system fonts.
11. Bloom, fog or depth of field used to hide missing detail. UI banners or text burned into marketing or review shots.
12. "Realistic" shrinking of the RA2 signature masses (thin barrels, small turrets, hidden tracks).

## 13. Where the numbers live

Every threshold above is enforced in `bible/ASSET_CONTRACT.md` §14 (automated QA) and §15 (the 8.5/10 critic rubric).
Faction palettes are in `bible/FACTION_SOVIET.md` and `bible/FACTION_ALLIED.md`. If two rules ever conflict, this order wins:
the **owner's latest decision**, then this bible, then the faction files, then the asset contract, then your own judgement.
