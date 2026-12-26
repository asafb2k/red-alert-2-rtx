# Contributing to Red Alert 2: RTX

Thank you for your interest in helping build **Red Alert 2: RTX**! This project is an open-source, work-in-progress 4K Hardware Ray-Traced RTS remake built 100% from scratch. Whether you're a Vulkan graphics engineer, C++20 gameplay developer, Blender technical artist, sound designer, or QA tester, your help is welcome.

---

## 1. Pull Request Approval Policy (Important)

- **Exclusive Maintainer Approval:** Only the repository owner, **[@asafb2k](https://github.com/asafb2k)**, approves and merges Pull Requests (enforced via [.github/CODEOWNERS](.github/CODEOWNERS)).
- **Automated Maintainer Notification:** New PRs are monitored and automatically surfaced to `@asafb2k` via his personal assistant (**Deus**) so incoming contributions get reviewed promptly.
- **No Unsolicited Mass Refactors:** For large architectural changes, new dependencies, or claiming a Wave 3–7 asset/system, please **open an Issue first** so we avoid duplicated effort with active work.
- **Draft PRs Are Encouraged:** Feel free to open a Draft PR early for feedback on shaders, simulation systems, or procedural asset scripts.

---

## 2. Strict Clean-Room IP & Licensing Rules (Zero Exceptions)

To keep this project 100% legal and safe for everyone:

1. **NEVER commit EA / Westwood / Steam original game files:**
   - No `.mix`, `.mmx`, `.yro`, `.vxl`, `.hva`, `.shp`, `.pal`, `.csf`, `.bik`, `.aud`, `.bag`, `.idx`, `.tem`, `.sno`, `.urb`, `.des`, `.exe`, or original `rules.ini` / `art.ini` / `sound.ini` / `ai.ini` files.
   - Do **not** commit screenshots or renders containing original 2000 game sprites or ripped assets into the repository.
2. **Original or Permissively Licensed Assets Only:**
   - All submitted code, shaders, scripts, audio, and textures must be **your original work** or verified **CC0 / MIT / Apache-2.0 / BSD / SIL OFL**.
   - **Zero proprietary OS fonts:** Never reference `C:\Windows\Fonts\arial.ttf` or other proprietary system fonts in scripts — use open-licensed fonts (e.g., Apache-2.0 `Roboto`, SIL OFL `Karla` / `Barlow` / `JetBrains Mono`) and record provenance.
3. **Keep Heavy Binaries Out of Git:**
   - Do not commit `.blend`, `.glb`, `.gltf`, `.fbx`, `.obj`, `.ktx2`, `.dds`, `.exr`, `.mp4`, `.wav`, or multi-megabyte 4K PNG masters into Git (see [.gitignore](.gitignore)).
   - For 3D asset contributions, submit the **procedural Blender Python scripts**, QA/metadata specs, and attach compressed preview screenshots directly inside your PR description!

---

## 3. Contribution Tracks & Quality Bars

### Track A — Native C++20 / Vulkan 1.3 RT Engine (`engine/`)

Before opening a PR touching `engine/`:
1. **Clean Release Build:** Must compile cleanly with zero new errors on C++20 (`cmake -S engine -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/engine`).
2. **Shader Compilation:** All modified `.vert`, `.frag`, `.comp`, or `.glsl` shaders must compile cleanly with `glslc --target-env=vulkan1.3 --target-spv=spv1.6`.
3. **Zero Vulkan Validation Errors:** Run the built-in validation pass and paste the summary in your PR:
   ```powershell
   .\build\engine\ra2r.exe --scene engine/scenes/self_test_showcase.json --width 1920 --height 1080 --frames 16 --out build/captures --benchmark --validate
   ```
4. **Honest Performance Reporting:** Report your GPU model, resolution, and before/after GPU frame time (`ms` / `FPS`) for rendering changes.

### Track B — RTS Gameplay, Simulation, AI & UI (`engine/src/sim/`, `engine/src/ui/`, `engine/src/audio/`)

- Keep simulation logic decoupled from frame rate and rendering (fixed-timestep deterministic design so multiplayer lockstep stays viable).
- Stay faithful to Red Alert 2's core tactical feel (instant unit responsiveness, clear faction asymmetry, readable silhouettes and audio cues).
- Include reproduction steps or a minimal test scene JSON when adding mechanics or fixing simulation bugs.

### Track C — 3D Assets, Procedural Kits & QA Tools (`tools/`, `bible/`, `production/`)

Read the studio bibles before authoring or modifying asset pipelines:
- [bible/STYLE_BIBLE.md](bible/STYLE_BIBLE.md) — Visual identity, RTS readability, biome contrast, and §12 anti-patterns.
- [bible/ASSET_CONTRACT.md](bible/ASSET_CONTRACT.md) — Technical spec (GLB hierarchy, sockets, 4 LODs + `_D` + `_HULK`, 16-bit tangent normals & height maps, strict binary metallicity, `>= 256 px/m` texel density, `world minY = 0.0000 m`, zero floating geometry, and the 6-axis `>= 8.5 / 10` Gold Standard rubric).
- [bible/FACTION_ALLIED.md](bible/FACTION_ALLIED.md) & [bible/FACTION_SOVIET.md](bible/FACTION_SOVIET.md) — Faction color discipline and markings.

Validate asset exports locally with both automated gates before submitting:
```powershell
python tools/qa/asset_qa.py --dir <path_to_asset_dir> --element <element_id>
python tools/qa/first_glance_check.py <gamecam_vs_original.png> <stock_box> <remake_box> <hue_min> <hue_max>
```
- `asset_qa.py` must report **PASS (`0` errors, `0` warnings)**.
- Label all attached preview images honestly as either **Offline Cycles OptiX Render** or **In-Engine Real-Time 4K Vulkan 1.3 RT Capture**.

---

## 4. Step-by-Step PR Workflow

1. **Fork** `https://github.com/asafb2k/red-alert-2-rtx` and clone your fork.
2. **Create a focused feature branch** from `main` (e.g. `feat/linux-vulkan-build`, `fix/rt-water-refraction`, `art/all-carrier-script`).
3. **Keep commits clean and scoped** — one logical change per PR makes review much faster.
4. **Verify locally** (build, `--validate`, QA scripts, or visual screenshots).
5. **Open a Pull Request** against `asafb2k/red-alert-2-rtx:main` and fill out every section of the PR template, including the **Clean-Room IP Attestation**.
6. **Wait for Maintainer Review:** `@asafb2k` is automatically requested via `CODEOWNERS` and notified via Deus. Only `@asafb2k` approves and merges PRs.

---

## 5. Community Standards

- Be constructive, specific, and respectful in Issues and PR reviews.
- Direct, honest visual and engineering critique (like real gameplay readability feedback) is always welcomed — our goal is to build an unforgettable, faithful 4K RT Red Alert 2 experience together!
