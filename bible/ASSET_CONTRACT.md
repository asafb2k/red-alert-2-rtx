# Red Alert 2 Remake — Per-Element Asset Contract (Phase 0, binding)

**Owner:** A03 Technical Art Director. **Date:** 2026-12-24. Read with `bible/STYLE_BIBLE.md` and your faction file.
This contract is modelled on the proven Zero Hour contract (`D:\ZH-Graphics\assets\remake\SPEC.md`, read-only). It is extended for
RA2's voxel and SHP originals, a new native Vulkan RT engine, and higher budgets.

---

## 1. Scope

- **One agent owns exactly one element** (one row of `production/manifest.csv`). It takes the element from design sheet to approved,
  cookable glTF plus texture sets, review renders and a social drop.
- **Original work only.** No reuse of Westwood or EA geometry, voxels, sprites, textures or audio, and no third-party mods or models.
  The 2000 original is a **dimensional and identity blueprint**: footprint, height, silhouette, remap areas and turret position. It is
  nothing more.
- **Allowed raw inputs:** CC0 scans (Poly Haven, ambientCG) with provenance recorded, SIL OFL fonts, and locally generated concept images
  (§11). Reuse ZH's CC0 copies first (`D:\ZH-Graphics\assets\terrain-pbr\materials\*`, each with `source.json`): copy them read-only into
  the RA2 library, never edit them in place.

## 2. IDs and names

- **Element ID:** `<faction>_<name>` in lowercase snake case. Factions are `sov`, `all`, `tech`, `lmk`, `civ`, `env`, `prop` and `vfx`
  (for example `sov_rhino`). The ID never changes.
- **Texture set name:** `<id>_<SET>`, where `<SET>` is uppercase from the manifest's `texture_sets` (for example `sov_rhino_HULL`).
- **Map file:** `<id>_<SET>_<map>.png`, for example `sov_rhino_TURRET_nrm.png`.
- **Node names:** UPPER_SNAKE, ASCII, ≤ 24 characters, unique within a file.

## 3. Folder contract

### Heavy source (outside git): `D:\RA2-Graphics\assets_src\<id>\`

```
<id>\
  STATES.md            written BEFORE modelling (§5)
  NOTES.md             design rationale, numbers, honest weaknesses, helpers worth folding back (§16)
  asset.json           machine-readable record (§6)
  design\              ortho_sheet.png, concept_*.png (+ .meta.json), dimensions.json, parts.md, palette.json
  ref\                 local copies of the 2000 original renders / remap masks (from ra2_extracted; never published raw)
  source\              build scripts (+ copied kit modules), .blend files; the element is reproducible from scripts alone
    make_all.ps1       one entry point: build -> LODs -> bake -> export -> check -> renders
  export\              <id>.glb, <id>_D.glb, <id>_HULK.glb (all LODs inside), PNG masters (4096) + 2k\ copies
  review\              all review renders (§13), first_glance_strip.png, qa_report.json, critic_*.md
  _tmp\                logs, bake progress files, scratch (may be deleted)
```

### Cooked output (in git, Integrator A06 commits): `game/assets/<id>/`

This holds `.ra2m` and `.ktx2` from `tools/cook.py <id>`. Element agents do not write it directly unless A06 tells them to.

### Social drop: `D:\RA2-Graphics\social-media\elements\<faction>\<id>\`

The layout is in master spec §6. Captions always say *"Offline Cycles render of game asset"* or *"In-engine real-time capture"*.

**Never** write into another element's folder, `D:\ZH-Graphics\`, or the Steam RA2 folder. Shared kits are improved by sending
a note to the kit owner (K01–K08), not by editing the kit in place.

## 4. Units, axes, scale, envelope

| Item | Rule |
|---|---|
| Units | metres |
| Authoring axes (Blender) | **+X forward, +Y left, +Z up** (the same as the ZH kits, so `hs.py`/`kit.py` port unchanged). The glTF export converts to Y-up. |
| Origin | Centre of the footprint at ground level (z = 0). Vehicles: centre of the hull footprint. Buildings: centre of the `rules.ini` foundation. |
| Facing | Vehicles and aircraft face +X. Buildings face +X toward the bottom-right of the RA2 view (the original's "front"). |
| Grid | 1 cell = **5.0 m**. 1 height level = **2.03 m**. |
| Envelope | Buildings: the foundation footprint ±5 %. Vehicles: the design `dimensions.json` ±5 % (real-world reference within the RA2 exaggeration allowance). Height ±5 % of the design. Thin items (antennas, masts, rods) are exempt. |
| ZH kit sizes | ZH kits author in game units (Dragon: 1 unit ≈ 0.24 m). Convert every size constant on port (bevels, bolt sizes, `MIN_SIZE`), and record the factor in `NOTES.md`. |

## 5. `STATES.md` (before any modelling)

List every model file and state the game needs. Source it from the extracted `rules.ini` / `art.ini` entries (§12) and the master spec:

- **Vehicles:**
  - the intact model plus `_D` (damaged, ConditionYellow/Red look) plus `_HULK` (wreck)
  - articulation: turret yaw, barrel pitch, recoil, wheels, tracks, rotors
  - firing points, upgrade or veteran visuals (if any), deploy states (for example the GI's sandbags, the MCV unfolding)
- **Buildings:**
  - pristine plus `_D` (damaged) plus `_HULK` (rubble). `_D2` (critical) is optional and required for superweapons.
  - active and idle animations (fans, radar spin, crane, doors, launch sequence)
  - powered and unpowered states, construction reveal (engine clip plane: **no** per-asset scaffold), docks, exits and garrison points
- **Infantry:** skeleton, the animation list (idle, walk, run, prone, fire, death ×2+, special), equipment variants.
- **Tech-emissive elements:** idle, charge, fire and unpowered behaviour of each `_ems` region.

## 6. `asset.json` (minimum keys)

```json
{
  "id": "sov_rhino", "name": "Rhino Heavy Tank", "faction": "soviet", "class": "vehicle_mbt",
  "ra2_internal_id": "HTNK", "files": {"intact": "export/sov_rhino.glb", "damaged": "export/sov_rhino_D.glb", "hulk": "export/sov_rhino_HULK.glb"},
  "dimensions_m": [6.9, 3.6, 2.4], "foundation_cells": null,
  "tris": {"LOD0": 0, "LOD1": 0, "LOD2": 0, "LOD3": 0, "instanced_extra": 0},
  "texture_sets": [{"name": "sov_rhino_HULL", "size": 4096, "maps": ["alb","nrm","orm","hcm","hgt"]}],
  "sockets": ["TURRET","MANTLET","BARREL","MUZZLE_0", "..."],
  "states": ["intact","D","HULK"], "animations": [{"name": "fire", "frames": 0, "fps": 30}],
  "team_mask": {"coverage_pct": 0, "median": 0, "pct_ge_085": 0},
  "qa": {"auto": "PASS|FAIL", "first_glance": "11/11", "critic_min": 0.0},
  "provenance": [{"input": "acg_Grass004", "licence": "CC0", "source": "ambientCG", "copied_from": "D:\\ZH-Graphics\\assets\\terrain-pbr\\materials\\acg_Grass004"}],
  "tools": {"blender": "5.2.2", "kits": {"K01": "v1"}, "gen3d": [{"model": "Z-Image-Turbo", "licence": "Apache-2.0", "use": "concept"}]}
}
```

## 7. Geometry

### Budgets (LOD0, game mesh; instanced repeats such as track links, ERA bricks and bolts are counted separately)

| Class (`manifest.class`) | LOD0 triangles | Texture sets | Texel density |
|---|---|---|---|
| `infantry` | 25–40k, skinned | 2K body + 2K gear + 1K head | ≥ 1024 px/m |
| `vehicle_light`, `projectile` | 60–100k | 2 × 4K | ≥ 512 px/m |
| `vehicle_mbt` | 120–180k | 3 × 4K + 2K track | ≥ 640 px/m |
| `vehicle_heavy`, `naval` | 180–300k | 3–4 × 4K | ≥ 512 px/m |
| `aircraft` | 60–120k | 2 × 4K | ≥ 512 px/m |
| `capital_air`, `capital_naval` | 300–600k | 4–6 × 4K | ≥ 256 px/m + trims |
| `building`, `defense`, `tech` | 150–500k per state | 3–4 × 4K + faction trim sheet | ≥ 256 px/m unique, 1024 px/m detail |
| `superweapon`, `landmark` | 0.5–2M | 6+ × 4K | same as `building` |
| `civ_vehicle` | 40–80k | 1–2 × 4K | ≥ 512 px/m |
| `civ_building` | 80–250k | 2 × 4K + trims | ≥ 256 px/m |
| `nature`, `prop` | 2–150k (trees with opacity cards) | 1–2K (+ shared) | ≥ 512 px/m |
| `terrain` | heightfield + kit instances | 4K CC0 layers + virtual-texture decals | 12.5 cm/texel height |
| `vfx` | own contract (flipbooks, VDB, curves), see `vfx` notes | — | — |

### LOD chain

- LOD1 ≈ 35 %, LOD2 ≈ 12 %, LOD3 ≈ 4 % of LOD0.
- **Hard surface: emit LOD1–2 from the same build scripts** at reduced detail: no bevels, fewer segments, small parts dropped
  (`hs.set_detail`). Do not decimate them. Thin plates stay whole *(ZH Overlord / Dragon method)*. LOD3 may be decimated.
- **Organics** (rocks, trees, terrain kit pieces): decimate with normal transfer, using meshoptimizer at cook.
- LODs share the LOD0 atlas (ZH `lods.py` island-affine transfer).

### Variants

| Suffix | Meaning | Who delivers |
|---|---|---|
| (none) | intact / pristine | everyone with a mesh |
| `_D` | damaged (reads damaged **at the RTS camera**) | vehicles, buildings, defences, tech, landmarks |
| `_D2` | critical | superweapons (required), other buildings (optional) |
| `_HULK` | vehicle wreck or building rubble | vehicles, buildings, defences, tech, landmarks |

### Construction rules (hard surface)

- Every hard edge is bevelled (weighted normals). Every repeated part is a **stamp** sharing copy 0's UVs (ZH `hs.Stamp`), or a true
  instance in the GLB (track links, bricks, bolts on hero LOD0).
- **Tracked running gear:**
  - LOD0 has individually modelled, **instanced links** with guide horns and grousers. Wheels, sprockets, idlers and return rollers are
    their own nodes, with the pivot on the axle and the axle along local Y.
  - LOD1+ uses a continuous **belt** with U along travel spanning the full texture width *(ZH Tracks rule)*.
- Parts thinner than **0.12 m** get real thickness or live in LOD0 only.
- Hidden or toggle parts at scale 0 lose rotation in glTF. Use 0.001 instead *(ZH)*.
- Triangulate before baking normals *(ZH)*.
- Backface culling **on** (single-sided), except declared two-sided parts (cloth, thin fins, foliage cards).

## 8. Sockets and articulation (named empties, exported as glTF nodes)

Pattern: `NAME`, `NAME_<n>`, `NAME_<L|R>_<n>`. Indices start at 0, front to back and left to right.

| Category | Names |
|---|---|
| Articulation | `HULL`, `TURRET` (yaw), `MANTLET` (pitch), `BARREL` (recoil axis −X), `WHEEL_L_0..n` / `WHEEL_R_0..n`, `SPROCKET_L/R`, `IDLER_L/R`, `ROLLER_L_0..n`, `TRACK_L/R` (link spline root), `ROTOR_MAIN`, `ROTOR_TAIL`, `PROP_0..n`, `GEAR_0..n` (landing gear), `DOOR_0..n`, `HATCH_CMD`, `HATCH_0..n`, `ANTENNA_0..n` (custom prop `spring=1`), `RADAR_0`, `CRANE_0` |
| Weapons and FX | `MUZZLE_0..n`, `EJECT_0`, `MISSILE_0..n`, `ARC_0..n` (Tesla), `BEAM_0` (Prism), `PRISM_LINK_0`, `EXHAUST_0..n`, `SMOKE_0..n`, `FIRE_0..n` (damage fires), `DEBRIS_0..n`, `WAKE_0..n`, `BOW_SPRAY`, `CONTRAIL_L/R`, `DUST_0..n` |
| Lights | `LIGHT_<KIND>_<n>` (for example `LIGHT_HEAD_L`, `LIGHT_TESLA_0`). Each is paired with an `_ems` region. `BLINK_<n>` for beacons. |
| Buildings | `EXIT_0..n`, `DOCK_0..n` (refinery, depot, helipad, shipyard), `GARRISON_0..n`, `ROOF_FIRE_0..n`, `BIB` (ground pad root), `REPAIR_PAD`, `POWER_FX_0` |
| Infantry | Skeleton per K08 (`ROOT`, `PELVIS`, … `HAND_R`). Follower bones `WEAPON`, `MUZZLE_0`, `HEAD_FX`. Model-specific parts go on follower bones, never as separately named meshes *(ZH)*. |

`STATES.md` lists the required set per element. `asset_qa.py` fails the element if any listed socket is missing.

## 9. Texture sets and maps

All maps in one set are the same resolution. Masters are 4096² PNG (16-bit for `_nrm` and `_hgt`), plus `2k\` copies. Cook converts
them to KTX2: BC7 (`_alb`, `_orm`, `_hcm`), BC5 (`_nrm`), BC6H (`_ems`), BC4 (`_hgt`).

| Map | Content | Encoding |
|---|---|---|
| `_alb` | Base colour. **No baked lighting or AO.** Under team mask: neutral linear 0.80. Non-metal sRGB 30–240; metals use measured F0. | sRGB |
| `_nrm` | Tangent-space normal, **OpenGL (+Y up)**, MikkTSpace. No areas baked from behind (olive / negative-Z regions = bad bake). | linear |
| `_orm` | R = AO, G = roughness, B = metallic | linear |
| `_ems` | Emissive colour × strength. Only light sources: no light pools, no glowing walls. HDR strength recorded in `asset.json`. | linear (HDR in cook) |
| `_hcm` | Team-colour mask: 1 = full player colour. Team panels ≥ 0.85; wear over team ≤ 30 %. | linear |
| `_hgt` | Height for POM/displacement, 0.5 = surface; range in `asset.json` (metres). | linear 16-bit |

- **Shared faction trim sheets** (`TRIM_SOV`, `TRIM_ALL`, from K07): stencils, emblems, grilles, tread plate. They are referenced
  through a second UV set and don't count toward the unique sets.
- **Bake rules** *(ZH)*:
  - Keep fasteners smaller than 2 texels out of the normal map.
  - Cut long islands on panel lines.
  - Bake AO without hideable parts.
  - 16 px padding at 4K.
  - Texel density within ±20 % of the class target, except for intentional stamps.
- **Shader size** *(ZH)*: a Cycles material with about 80–100 parallel mask branches renders black. Build placed-wear masks as
  rasterised mask images (`stainmaps.py` pattern) or Mapping + Gradient pairs.

## 10. glTF material conventions

- One material per texture set; the base-colour image name defines the set.
- `GLASS` parts: a separate node, BLEND, opacity in `_alb` alpha. Engine draws it after opaque geometry and keeps RT reflections.
- See-through parts (nets, grating, chain-link, foliage): MASK material (alpha-tested cards), never sub-pixel wire geometry.
- Extensions allowed: `KHR_materials_transmission`, `_volume`, `_ior`, `_clearcoat`, `_sheen`, `_emissive_strength`, `_dispersion`.
- `doubleSided = false` unless declared. The ZH worker found that every early asset was double-sided by accident, so check the GLB.
- Only one animation per articulated root. Named actions: `fire`, `recoil`, `deploy`, `undeploy`, `open`, `close`, `idle_loop`,
  `active_loop`, `launch`. Mute live NLA tracks before export *(ZH)*.

## 11. Method: how elements are built (proven pipeline, adapted)

**Tool:** Blender **5.2.2** headless, `C:\Users\USER\blender\blender-5.2.2-windows-x64\blender.exe --background --factory-startup`.
Verified on 2026-12-24:

- Python 3.13.13, numpy 2.3.4
- Cycles OptiX on the RTX 4090
- Principled BSDF with 4.x socket names plus `Thin Film` and `Diffuse Roughness`
- Cycles bake types unchanged
- both `blend_method` and `surface_render_method` present

The ZH kits were written for Blender 4.5.17. Every ported module must pass a headless import-and-build smoke test under 5.2.2 before
use, and API fixes go in the kit's `NOTES.md`.

### 11.1 Hard surface (vehicles, aircraft, naval, buildings, defences)

1. **Copy the proven ZH kit** into `source\` (read-only source; never edit in place). These are the starting points:

   | Element type | ZH kit to copy |
   |---|---|
   | Tanks | `ChinaTankDragon\source` (newest: bake watchdog with CPU fallback, from-script LODs, placed-wear materials). `ChinaTankOverlord\source` for tracks (fixed `kit.remove_near`). `AmericaTankPaladin` `team_bold.py` / `team_area.py`. |
   | Wheeled | `GLAVehicleQuadCannon` / `AmericaVehicleHumvee` |
   | Aircraft | `AmericaJetRaptor` (analytic surfaces) / `AmericaVehicleComanche` (rotors) |
   | Buildings | `GLABarracks` / `AmericaPowerPlant` (clean industrial steel). `ChinaNuclearMissileLauncher` for multiple texture sets, `stainmaps.py` and animation export. `ChinaGattlingCannon` for turret defences. |

   Once K01–K07 publish v1 kits in `D:\RA2-Graphics\tools\kits\`, copy from there instead.
2. **Design.**
   - Write `dimensions.json` and `parts.md` (≥ 120 named parts for vehicles, ≥ 200 for buildings).
   - Make an ortho sheet. Concept images are allowed (§11.3).
   - Extract the original's remap areas (§12).
3. **Blockout** against the ortho planes. Gate: silhouette IoU ≥ 0.90 in 3 views, plus an RA2-parity readability render.
4. **Detail.**
   - Build geometry through `hs.py`: bmesh primitives bevelled in scratch, then merged into a `Geo` accumulator, with stamps for
     repeats and face attributes for material IDs.
   - Detail parts come from `kit.py` and the K kits.
   - Cast surfaces (Soviet turrets, cast hulls) are a SubD cage plus a displacement stack (casting pits, parting line, grinder marks),
     baked down to LOD0 normal and height maps. This goes beyond the Dragon's admitted "bevelled primitives" limit.
5. **Materials.**
   - One procedural node group per faction family (the K06 descendant of ZH `materials.py`): world-position plus RT-AO plus
     bevel-normal edge detection, so there are no UV seams.
   - Placed wear comes from the `kit.wear` registry, rasterised by `stainmaps.py`.
   - Faction constants come from the faction files.
6. **Bake** (ZH `bake.py`): 4096² masters per set, baked in groups that don't occlude each other. Turret and gun groups are separate,
   so a turning turret leaves no baked shadow. Run under the **watchdog**: the progress file is appended at each step, and a GPU bake
   with no progress for 10 minutes is restarted on the CPU (`GT_CPU=1`, 40-minute limit).
7. **Team mask.** `hcm_fix.py`, then `team_area.py` against the original at the RA2 parity camera.
8. **LODs** (`lods.py`), **export** (`export.py`), **checks** (`check.py`, `diag_normals.py`, `tools/qa/asset_qa.py`), **renders**
   (`render.py`, one Blender process per view).

### 11.2 Organic and environment (rocks, cliffs, trees, terrain pieces)

Here a generative *shape* model is allowed, because "melted" soft forms are not a defect:
concept, then matte, then **TripoSG** (MIT), then a Blender retopo/decimate pass, then a bake from the TripoSG high-poly onto the game
mesh, then texturing with CC0 scans (triplanar plus curvature/AO-driven blends).

### 11.3 Generative tools available locally (`D:\ZH-Graphics\tools\gen3d`, read-only)

| Model | Licence | Use in RA2 |
|---|---|---|
| **Z-Image-Turbo** (text-to-image, `concept_batch.py`) | Apache-2.0 | ✅ Concept and ortho-sheet images in `design\`, with `.meta.json` kept. Never shipped as texture pixels. |
| **rembg** isnet-general-use (`matte.py`) | MIT / Apache-2.0 | ✅ Matte concepts for the silhouette gate and as TripoSG input. |
| **TripoSG** (image-to-shape, `gen3d.py shape`) | MIT | ✅ Organic and environment high-poly only (§11.2). ❌ Never for hard-surface hero geometry: ZH pilots found melted edges and fused surfaces. |
| **TRELLIS.2-4B** | MIT, but needs **DINOv3** (gated; licence forbids military and warfare use) | ❌ Ruled out by the ZH owner. DINOv3 weights aren't present anyway. |
| **Hunyuan3D 2.1** shape and paint | Tencent community licence (territory-restricted, output restrictions) | ❌ Ruled out by the ZH owner. Comparison only. |
| FLUX.2-klein (img2img, named in `gen3d.py`) | Apache-2.0 | ⚠️ Not in the local cache, so not available offline. If it is ever downloaded, it is the right tool for "remake concept from the 2000 original render" (keeps silhouette). Downloading needs A01 approval. |

**Using ZH's gen3d without modifying `D:\ZH-Graphics`:**
- Copy the wrapper scripts (`concept_batch.py`, `matte.py`, the `shape` path of `gen3d.py`) into `D:\RA2-Graphics\tools\gen3d\` and run
  them with ZH's interpreter `D:\ZH-Graphics\tools\gen3d\env\python.exe -B`, with `PYTHONDONTWRITEBYTECODE=1`.
- Redirect every writable cache before launching: `TORCH_HOME`, `TRITON_CACHE_DIR`, `TORCHINDUCTOR_CACHE_DIR`, `TMP` and `TEMP` go to
  `D:\RA2-Graphics\cache\gen3d\`, and `HF_HUB_OFFLINE=1`.
- The ZH scripts only `setdefault` their paths, so environment variables win.
- For a strict read-only guarantee, a one-time A03 job copies the three needed Hugging Face snapshots into
  `D:\RA2-Graphics\cache\hf\hub\`: `models--Tongyi-MAI--Z-Image-Turbo`, `models--VAST-AI--TripoSG` and `models--ZhengPeng7--BiRefNet`.
  It also copies `weights\u2net` to `D:\RA2-Graphics\cache\u2net\`. Then `HF_HOME` and `U2NET_HOME` point there.
- One GPU job at a time. Check `nvidia-smi` first; Z-Image needs about 12 GB (2.4 GB with `ZIMAGE_OFFLOAD=sequential`), TripoSG about 5.3 GB.

## 12. The 2000 original as reference (local, gitignored, never shipped)

- **Source:** the Steam install `C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Red Alert II\`. It is **read-only**:
  open files with `rb` only, never run anything that writes there, and never launch the game from an agent.
- **Destination:** `D:\RA2-Graphics\ra2_extracted\`. This is outside the repo. The repo's `.gitignore` also blocks every RA2 file type.
- **Tool:** `tools/ra2_ref/extract_ra2_ref.py`. This is our own clean-room, pure-Python, read-only MIX parser. It writes `ra2_catalog.json`
  and quick 2000-original renders to `ra2_extracted\ref_renders\<id>_2000.png`, and defaults to `RA2R_DATA=D:\RA2-Graphics`.
  Its contract:
  1. Record the SHA-256 of every source `.mix` before and after the run. They must be unchanged; the run log proves it.
  2. Parse MIX headers. The RA2 header is RSA-wrapped: Westwood's *public* key decrypts the 80-byte key source into a 56-byte Blowfish key,
     which decrypts the index (`count`, `body_size`, `{id, offset, size}`). The Python `cryptography` package is installed and
     provides Blowfish (in `hazmat.decrepit`); RSA is a plain `pow()`. Recurse into nested MIXes.
  3. Resolve file IDs (the TS/RA2 CRC hash of the upper-cased name) from a names list. Seed the list with `rules.ini`, `art.ini`,
     `ai.ini`, `sound.ini`, the palettes (`unittem.pal`, `isotem.pal`, …), then every `Image=` / voxel / SHP name found in rules and art.
  4. Extract into `ra2_extracted\<mix path>\<name>` with `manifest.json` (source mix, offset, size, sha256). `rules.ini` / `art.ini`
     come from `local.mix` inside `ra2.mix` (YR's `rulesmd.ini` from `ra2md.mix`). Search all nested MIXes for voxels and SHPs rather
     than assuming which MIX holds them.
  5. **Parity renders** (`tools/ra2_ref/vxl_to_glb.py` / `shp_card.py`: Phase 0 follow-up for A03), the RA2 analogue of ZH's `w3d_to_glb.py`.
     `ref_renders\<id>_2000.png` sprites are fine for design reference, but the **gate** needs the original lit by the same rig:
     - **VXL + HVA** become a cube-voxel mesh with palette albedo (`unittem.pal`) and remap indices 16–31 as an `_hcm`. It is then lit by
       the *same* review rig as the remake, so `gamecam_vs_original.png` compares like with like.
     - **SHP** buildings become a camera-facing card at the parity camera (frame 0 intact, the damaged frame, plus the active animation).
     - **TMP** terrain tiles from `isotemp.mix` are used for the river tile reference.
  6. Each element copies what it needs into `assets_src\<id>\ref\` and writes `review\original_verified.txt`, saying how the original
     render was checked: palette correct, remap correct, facing correct. The ZH collector refused to publish comparisons without this
     file, and so do we.
- **Publishing:** BEFORE/AFTER comparison images are made under the owner's fan-project policy and labelled. Raw extracted files,
  sprites or palettes are never committed, cooked, shipped or posted.

## 13. Review renders (Cycles, 1920×1080 unless noted; look at every one yourself)

| File | What |
|---|---|
| `hero_front34.png`, `hero_rear34.png` | ¾ views, sun-and-sky rig, CC0 ground |
| `rts_view.png` | remake RTS camera (perspective 50° / 30° FOV), at gameplay size |
| `gamecam_vs_original.png` | **RA2 parity camera** (ortho 30° / 45°, 1 cell = 120 px): original left, remake right, same ground and sun, no text |
| `first_glance_strip.png` | output of `tools/qa/first_glance_check.py` |
| `compare_original.png` (+ `_<view>`) | best-composed ¾ BEFORE/AFTER, no text |
| `clay.png`, `wire.png`, `parts.png` | clay; wireframe over shaded LOD0; colour-coded parts with pivots |
| `closeup_*.png` (≥ 4), `macro_*.png` (≥ 2) | 4K close-ups of hero areas (cast turret, running gear, coil windings, insulators, …) |
| `damaged\*.png` | hero ¾, rts_view and gamecam for `_D` and `_HULK` |
| `lod_strip.png` | LOD0–3 at RTS and hero distance |
| `texture_breakdown_4k.png` | alb / nrm / orm / hcm / ems tiles |
| `biomes.png` | gamecam on temperate / desert / urban / snow grounds |
| `night.png` | emissive check (tech elements: idle / charge / unpowered) |

After the engine exists: an in-engine RT turntable and a day/dusk/night/snow check (master spec §5.3, step 11).

## 14. Automated QA (`tools/qa/asset_qa.py` writes `review\qa_report.json`; every line must PASS)

| Check | Threshold |
|---|---|
| Triangles | LOD0 inside the class band (§7); LOD1/2/3 within ±25 % of 35 / 12 / 4 % |
| Envelope | §4 ±5 % |
| Non-manifold edges | < 0.1 % |
| Unbevelled sharp edges (hard surface) | < 5 % of edges with dihedral > 30° |
| **Primitive detector** | < 10 % of surface area on untouched axis-aligned cuboids or cylinders |
| Distinct parts | ≥ 120 (vehicles/aircraft/naval), ≥ 200 (buildings+), ≥ 40 (infantry gear) |
| UV | 0 overlap except declared stamps / instances; texel density within ±20 % of the class target |
| Maps | every listed map present, square, 4096² masters + 2k copies |
| `_nrm` | back-baked (z < 0.5) texels < 0.5 %; XY std ≥ 0.04 |
| `_orm` | roughness std ≥ 0.08; painted-steel median 0.40–0.55; no metallic-1 texel with roughness < 0.25 |
| `_alb` | non-metal sRGB 30–240; under-mask neutral 0.80 ± 0.05; AO-correlation with `_orm.R` < 0.35 (no baked lighting) |
| `_hcm` | team texels median ≥ 0.85 and ≥ 70 % of them ≥ 0.85 |
| `_ems` | idle emissive object-pixel share ≤ 1.5 % (at the parity camera) |
| Sockets | every socket in `STATES.md` present; pivots on axes; wheel axles along local Y |
| GLB | `doubleSided` only on declared parts; glass on `GLASS` nodes; no scale-0 nodes |
| **First-glance gate** | `first_glance_check.py` on `gamecam_vs_original.png`: **11/11 PASS** (+40 luma, palette discipline, team area ≥ 0.9× original, top-3 ≥ 75 %, team ≤ body p98, form/detail ≥ 0.9×) |

Copy the metrics table into `NOTES.md`. A failing line is fixed, or escalated to A02/A03 with a written reason. It is never ignored.

> **Tool alignment (2026-12-24).** The first draft of `tools/qa/asset_qa.py` still carries ZH-era budgets (for example `hero_vehicle`
> 15–65k) and a 15 % raw-box threshold. **This table and the §7 class bands win.** `asset_qa.py` must read `class` and
> `target_lod0_tris` from `production/manifest.csv` and apply the thresholds above. Until it does, run both and report both.

## 15. Visual critic rubric (A04 hard surface / A05 architecture, environment, VFX)

The critic receives:

- the review renders
- the ortho sheet
- `gamecam_vs_original.png` and `first_glance_strip.png`
- the Phase 0 gold-standard images
- ZH crops: ChinaTankDragon `review\closeup_*.png` and `compare_original.png`, as the "known good" floor

Each axis is scored 0–10. **PASS = every axis ≥ 8.5.**

| Axis | 5 (fail) | 7 (close) | 8.5 (pass) | 10 |
|---|---|---|---|---|
| 1. RA2 identity & silhouette | generic vehicle; signature masses shrunk | recognisable, one mass weak | named in < 1 s at the RTS camera; 3–5 masses kept and slightly exaggerated | instantly iconic, better proportioned than 2000 |
| 2. Detail density & purpose | primitives, repeated panels | detailed but uniform | secondary forms everywhere a real engineer would put them; top surfaces rich; no clutter | could pass as a AAA hero asset at 4K |
| 3. Material realism & RT readiness | plastic or matte; mirror patches | correct PBR, little variation | believable paint / steel / rubber / glass / concrete; glossy optics, metal, porcelain and crystal show RT reflections | material breakup indistinguishable from a photo-scan |
| 4. Weathering & story | noise grime, uniform film | placed but generic | wear at its causes; one dust colour; damage reads at the RTS camera | every mark tells how the machine is used |
| 5. RTS readability (value / team / first glance) | loses to 2000 | ties 2000 | wins first glance; 11/11 gate; bold integrated team blocks | wins at 25 % downscale and in greyscale |
| 6. Faction identity & palette discipline | wrong family; colour confetti | right family, one stray accent | pure faction family; ≤ 3 % muted accents; emissive signature correct | could be the faction's poster |

- Every failing score comes with a **numbered critique list**: what, where, and the fix.
- After 6 failed loops, the element is escalated to A02.
- Honesty rule *(ZH)*: if it looks like a toy, a blob or a 2000 model made sharper, say so.

## 16. Definition of done and report

**Done** means all of these are true:

- `qa_report.json` passes and first-glance is 11/11
- critic score is ≥ 8.5 on every axis
- `_D` and `_HULK` exist
- `asset.json` is complete
- the provenance is recorded
- `review\original_verified.txt` exists
- the social folder is complete
- the manifest row reads `status=QA_PASS`, plus the `qa_score` (lowest critic axis)

The status moves to `DONE` after cook plus in-engine validation.

**Report** (also the top of `NOTES.md`):

- what was built and what not
- the numbers: triangles per LOD, sets, team pixels vs the original, the first-glance table
- the 3 best image paths
- an honest "does it win at first glance" verdict
- kit improvements worth folding back
- confirmation that none of your processes are still running

## 17. Shared machine rules (hard)

- **One PC:** i9-13900K (32 threads), 128 GB RAM, **one RTX 4090** shared by every agent.
  - ≤ 2 Cycles/OptiX jobs and 1 engine capture at once, through `tools/gpuq`. Until gpuq exists, check `nvidia-smi` and wait if free
    memory is under 8 GB.
  - With less than about 6 GB free, Cycles stalls or silently falls back to the CPU. Use the bake watchdog. Cap CPU Blender jobs at
    8 threads when several run.
- Stop **only processes you started**, by PID, after checking the command line contains your own `assets_src\<id>` path. Never stop
  by name *(ZH: a name filter killed another asset's pipeline)*.
- Long bakes run as detached processes with recorded PIDs. Background shells die after about 2 hours.
- Write scripts to files. PowerShell here-strings and `python -c` eat backslashes in Windows paths *(ZH)*. Always pass absolute paths
  to Blender.
- Redirect Blender temp to `D:\RA2-Graphics\cache\blender_tmp`. The C: drive is nearly full.
- No machine-wide installs, PATH or registry changes. No visible windows.
- Read-only: `D:\ZH-Graphics\` (everything), the Steam RA2 folder, the owner's Documents and OneDrive.
