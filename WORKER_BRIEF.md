# Red Alert 2 Remake — shared brief for every element agent (2026-12-24)

Read this whole file before you start. Your task text says *which* element you build; this file says *how the project works*. It
mirrors Asaf's proven Zero Hour brief (`D:\ZH-Graphics\WORKER_BRIEF.md`, read-only). Treat the lessons in it as already learned.

## Goal and the owner's bar

Red Alert 2 rebuilt as a present-day, ray-traced, 4K game.
- Every unit, building, tree and effect is **original work**, recognisable as RA2.
- It is built as believable real-world hardware and architecture with physically based materials.
- It runs on a native C++/Vulkan RT engine.

**The test for every element:** next to the 2000 original, at the RA2 camera, on the same ground, the remake **wins at first glance**,
and it still holds up in a 4K close-up.

Decisions inherited from Zero Hour that bind us:

- **Not shady or matte** (ZH 2026-11-30): crisp sheen, glossy glass, optics, polished metal and water, so ray tracing shows.
- **Colour in the right places** (ZH 2026-12-04): team colour is the *only* loud hue. Every saturated hue is a player colour in RA2.
- **Value first** (ZH audit 2026-12-07): light bodies **+40 luma above the ground**, clean planes, bold integrated team blocks, zero colour
  confetti. Measured by `tools/qa/first_glance_check.py`.
- **Hard surfaces are scripted Blender models built from kits.** Local AI mesh generation melted the edges in the ZH pilots and was rejected.

## Where things are

| What | Where |
|---|---|
| Master plan | the approved master spec (A01 has the path); `production/manifest.csv` is the roster |
| Art direction | `bible/STYLE_BIBLE.md`; `bible/FACTION_SOVIET.md` / `bible/FACTION_ALLIED.md` |
| The contract | `bible/ASSET_CONTRACT.md` (**read all of it**): folders, budgets, maps, sockets, QA, critic rubric |
| Your workspace | `D:\RA2-Graphics\assets_src\<id>\` (design, ref, source, export, review, STATES.md, NOTES.md, asset.json) |
| Social drop | `D:\RA2-Graphics\social-media\elements\<faction>\<id>\` |
| 2000 originals | `D:\RA2-Graphics\ra2_extracted\` (local only, never committed or shipped): `ra2_catalog.json` and `ref_renders\<id>_2000.png` from `tools/ra2_ref/extract_ra2_ref.py` (read-only on Steam) |
| Blender | `C:\Users\USER\blender\blender-5.2.2-windows-x64\blender.exe --background --factory-startup` (Python 3.13, OptiX OK) |
| Kits | `D:\RA2-Graphics\tools\kits\` (K01–K07 v1). Until they ship, copy the matching ZH kit (ASSET_CONTRACT §11.1) into YOUR `source\` |
| Proven ZH reference kit | `D:\ZH-Graphics\assets\remake\ChinaTankDragon\source\` (read-only). Read its `NOTES.md` first. |
| CC0 materials | Copy from `D:\ZH-Graphics\assets\terrain-pbr\materials\*` (79 sets with `source.json`) into the RA2 library; record provenance |
| Generative tools | `D:\ZH-Graphics\tools\gen3d` (read-only): Z-Image-Turbo concepts, rembg matte, TripoSG (organics only). ASSET_CONTRACT §11.3 says how to run them without writing there. |
| First-glance gate | `tools/qa/first_glance_check.py` (verbatim copy of Asaf's ZH director script) |

## What an element delivers (short form; details in ASSET_CONTRACT)

1. **`STATES.md` before modelling.** List every model, state, socket, animation and emissive behaviour, taken from the extracted `rules.ini` / `art.ini`.
2. **`design\`.** Include:
   - `dimensions.json`
   - `parts.md` (≥ 120 parts for vehicles, ≥ 200 for buildings)
   - an ortho sheet
   - concepts with their `.meta.json`
   - remap areas measured on the original
3. **Geometry:**
   - a blockout gate (silhouette IoU ≥ 0.90 in 3 views)
   - LOD0 in the class band
   - LOD1–3, with hard-surface LODs emitted from your build scripts rather than decimated
   - `_D` and `_HULK` variants (plus `_D2` for superweapons)
4. **Textures:**
   - 4096² masters plus 2k copies
   - maps: `_alb` (no baked light), `_nrm` (OpenGL), `_orm`, `_ems` (light sources only), `_hcm` (≥ 0.85), `_hgt`
5. **Export:** GLBs in `export\` with named sockets, backface culling on, glass on `GLASS` nodes.
6. **Checks:**
   - `tools/qa/asset_qa.py` all PASS
   - `first_glance_check.py` 11/11
   - `review\original_verified.txt`
   - critic ≥ 8.5 on all six axes
7. **Wrap-up:**
   - `NOTES.md` with your numbers and honest weaknesses
   - `asset.json`
   - the social folder
   - the manifest row updated

## Look rules in short

- Light, clean body one value step above the ground. Bright sunlit tops, crisp bevel highlights, near-black openings and tracks.
- **Team colour:**
  - 1–3 big solid blocks on the 2000 remap areas
  - area 1–1.5× the original's
  - integrated with the body shading and never brighter than body p98
  - no stickers or stripes
- Faction family only: Soviet pale olive-grey steel, concrete, copper and porcelain; Allied pale silver-grey, aluminium, glass and
  pale concrete. Non-team accents ≤ 3 %, muted.
- Roughness: painted steel 0.40–0.55; polished metal ≥ 0.25 (never a mirror); glass, optics and porcelain glossy.
- Keep and slightly exaggerate the 3–5 signature masses of the 2000 silhouette. Detail is grouped; top surfaces are richest.
- Wear placed at its cause. One dust colour. `_D` must read as damaged at the RTS camera.
- Tech glow (Tesla, Prism, Chrono, Iron Curtain) is small and bright at idle, ≤ 1.5 % of pixels. The element must look complete unpowered.

## Lessons that cost Zero Hour workers hours

- A scale-0 hidden part loses its rotation in glTF. Use 0.001.
- Triangulate before baking normals. Fasteners under 2 texels stay out of the normal map.
- A Cycles material with about 80–100 parallel mask branches renders black. Rasterise wear masks (`stainmaps.py`).
- A perfect mirror renders as a white patch. Keep metal roughness ≥ 0.25.
- Every early ZH asset shipped `doubleSided = true` by accident. Check your GLB.
- `kit.plane(origin, xd, yd)` has z = xd × yd. Check that it points *out* of the surface, because the Dragon's first team bands were buried.
- Older kit copies of `kit.remove_near` silently skip unbevelled plates. Use the Overlord-fixed copy.
- With less than about 6 GB free on the GPU, Cycles stalls or falls back to the CPU. Use the bake watchdog: no progress in 10 minutes
  means restart with `GT_CPU=1`.
- Background shells die after about 2 hours. Run long bakes detached and record their PIDs.
- PowerShell here-strings and `python -c` eat backslashes. Write scripts to files and pass absolute paths to Blender.
- Blender 5.2.2 is not ZH's 4.5.17. Smoke-test every ported module headless before relying on it, and log API fixes.

## Shared machine rules (hard)

- About 24 agents per wave share one PC (i9-13900K, 128 GB, **one RTX 4090**). ≤ 2 Cycles jobs and 1 capture at a time (`tools/gpuq`).
  One GPU job per agent.
- Stop **only** processes you started, by PID, after checking that the command line contains your `assets_src\<id>` path. Never stop by name.
- Write only inside your own folders, plus the append-only request files A01 names.
- **Read-only:** `D:\ZH-Graphics\` (everything), the Steam RA2 install, the owner's Documents and OneDrive.
- No machine-wide installs, PATH or registry changes, or visible windows.
- Licences:
  - No generative model whose licence forbids military use or restricts outputs. TRELLIS.2 (DINOv3) and Hunyuan3D are **ruled out**.
  - CC0 inputs only, from Poly Haven or ambientCG, with provenance recorded.
  - SIL OFL fonts only.
  - No real unit markings or logos, and no EA/Westwood pixels.
- Never commit EA files. The Integrator (A06) is the only committer to `main`.

## Report when done

Report:

- what you built and what not
- the numbers: triangles per LOD, texture sets, team pixels vs the original, the first-glance table, the lowest critic axis
- the 2–3 best image paths
- an honest "does it win at first glance" verdict
- kit improvements to fold back
- confirmation that none of your processes are still running

Also post one hub log line through A01.
