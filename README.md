# Red Alert 2: RTX — 4K Hardware Ray-Traced Remake (Work in Progress)

> **Status: Active Work in Progress (Early Alpha) — Contributors Welcome!**
>
> This repository is being shared openly while under active development so engine programmers, Vulkan/RT graphics engineers, RTS gameplay devs, 3D artists, and Red Alert 2 fans can follow progress, test builds, and contribute.
>
> **Pull Request Governance:** All pull requests are welcomed, reviewed, and **approved/merged exclusively by the project maintainer ([@asafb2k](https://github.com/asafb2k))**. See [CONTRIBUTING.md](CONTRIBUTING.md) before opening a PR.

---

## Vision

Rebuild the timeless silhouette, readability, and feel of **Command & Conquer: Red Alert 2 (2000)** from scratch for **2026 native 4K (`3840×2160`) real-time Hardware Ray Tracing**:

- **100% Original Clean-Room IP:** Every line of C++20/GLSL engine code, every 3D mesh, every 4K PBR texture set, and every sound effect is authored from scratch or sourced from verified CC0 / MIT / Apache-2.0 / SIL OFL works. **Zero EA / Westwood binaries, sprites, voxels, palettes, audio, or config files are shipped or accepted in this repository.**
- **Faithful to 2000 Red Alert 2:** Same iconic silhouettes, unit footprints, faction color discipline (Allied Cobalt Blue vs. Soviet Blood Crimson), and instant RTS readability — elevated to modern high-poly hard-surface craft, physically based materials, and real hardware ray tracing.
- **Native C++20 + Vulkan 1.3 Hardware Ray Tracing (`ra2r.exe`):** Compacted hardware BLAS + per-frame dynamic TLAS, `VK_KHR_ray_query` soft shadows, RTAO, rough-aware GGX specular reflections, 1-bounce RTGI, Fresnel RT water reflections/refraction, temporal + À-Trous denoising, AgX filmic tonemapping, and real-time `RTX OFF | RTX ON` split-screen comparison.

---

## Visual Progress Showcase

### Live In-Engine 4K Vulkan 1.3 Hardware Ray Tracing (`ra2r.exe`)

*In-engine real-time 4K (`3840×2160`) Vulkan 1.3 Hardware RT capture — `9.28M` TLAS triangles, `688` live instances, `1,108` compacted BLASes, `0` Vulkan validation errors, `99.2 FPS` peak / `47.2 FPS` avg on RTX 4090:*

![In-Engine Real-Time 4K Vulkan 1.3 Hardware RT Battle Showcase](docs/media/engine_rt_clash.jpg)

### Gold-Stamped 4K PBR + RT Hero Assets *(Offline Cycles OptiX Asset Renders)*

Every hero asset passes a strict automated + visual Gold Standard pipeline (`>= 8.5 / 10` across all 6 AAA rubric axes, `11/11` first-glance RTS readability, `0/0` schema-v3 QA, 4 LODs + `_D` damaged + `_HULK` wreck states, 16-bit tangent normals & height maps, strict binary metallicity, and verified RT glass/metal separation).

| Allied Patriot Missile System (`9.30 / 10`) | Soviet Iron Curtain Device (`9.23 / 10`) | Soviet Rhino Heavy Tank (`9.22 / 10`) |
| :---: | :---: | :---: |
| ![Allied Patriot Missile System — Offline Cycles OptiX 4K render](docs/media/asset_all_patriot.jpg) | ![Soviet Iron Curtain Device — Offline Cycles OptiX 4K render](docs/media/asset_sov_iron_curtain.jpg) | ![Soviet Rhino Heavy Tank — Offline Cycles OptiX 4K render](docs/media/asset_sov_rhino.jpg) |

---

## Current Project Status

| Area | Status | Notes |
| --- | --- | --- |
| **Native Vulkan 1.3 RT Engine (`engine/`)** | **Working Alpha (`148/148` Self-Tests)** | 4K deferred + `VK_KHR_ray_query` RT shadows/RTAO/reflections/RTGI/water, temporal + À-Trous denoiser, 5-mip bloom, AgX, interactive RTS camera, live `[F5]` Hardware RT & Graphics Settings panel (`ULTRA RT` / `BALANCED RT` / `RASTER ONLY`), `F4` live RT profiler, `49/49` Canonical Scale Audit (`5.0 m/cell`), `0` Vulkan validation errors (`72–105 FPS` native 4K on RTX 4090). |
| **RTS Simulation & AI (`engine/src/sim/`)** | **Playable Skirmish Alpha (4 Classic Biomes)** | All 4 classic RA2 biomes playable (`Temperate Valley`, `Coastal Harbor Basin`, `Arctic Snow Fjord`, `Desert Canyon Oasis`), Skirmish Setup menu (Map/Faction/Credits/AI Difficulty/Crates ON-OFF), Post-Match Victory/Defeat Debrief screen, All-4 Clickable Superweapons (`Weather Control [F7]`, `Nuclear Silo [F8]`, `Chronosphere [F9]`, `Iron Curtain [F10]`), Soviet Cloning Vats (free bonus infantry clone + 50% Infantry Grinder), Allied Prism Tower `+100%` Chain-Beam Amplification (up to `5x`), Allied Mirage Tank Tree-Camouflage Ambush (`+25%` bonus), Allied Spy Disguise & Building Infiltration (`+$2000` steal / `30s` blackout / instant Veteran), 5-Reward Classic Battlefield Crates, `[A]` Attack-Move & `[X]` Tactical Scatter, Urban Building Garrisoning (`[D]` eject), Engineer instant-capture & repair, Tesla Trooper low-power Tesla Coil supercharge, Allied & Soviet Service Depots (slewing crane + welding + Terror Drone purge), `1x..5x` queues + refunds, 3D rally flags, `[Z]` waypoints, `[G]` guard, `[K]` repair, `[L]` reverse-unfold sell, `Ctrl+RMB` force-fire, `Alt+RMB` patrol, Base-Under-Attack radar ping + `[Space]` jump, Quick-Save/Load, `[F11]` tactical scoreboard, destructible/repairable bridges, Veterancy (`^`/`***`), Low-Power shutdown, MCV deploy/pack-up, Gap Shroud, subs + sonar, Gold #45 Harrier VTOL nozzle pitch & contrails, Chrono Miner warp, `Ctrl+1..9` squad tabs, `40/40` procedural SFX + original 126 BPM industrial soundtrack (`[M]`), and combined-arms Skirmish AI. Multiplayer netcode welcome! |
| **Gold-Stamped 4K Hero Assets (`production/manifest.csv`)** | **47 / 149 Gold-Stamped (`8.53–9.37 / 10`)** | All 4 Superweapons, both Construction Yards, MCVs, Power Plants, Soviet Nuclear Reactor, Barracks, War Factories, Ore Refineries, both Service Depots (Allied & Soviet), Soviet Cloning Vats, Allied Harrier VTOL Jet, core MBTs (Grizzly, Rhino, Prism, Mirage, Apocalypse, Tesla Tank), Miners, Kirov, Dreadnought, Typhoon Sub, Air Force Command HQ, Gap Generator, Demo Truck, Terror Drone, Tesla Coil, Prism Tower, Patriot, Pillbox, Grand Cannon, Sentry Gun, Flak Cannon, G.I. (+ Deployed Bunker), Conscript, Tesla Trooper, and Temperate River Pack locked. |
| **Wave 2–7 Extended Roster (`production/manifest.csv`)** | **In Active Production** | 15+ additional units/structures/naval/aircraft currently in parallel build & review (`all_amphib_transport`, `all_destroyer`, `all_carrier`, `all_aegis`, `all_shipyard`, `sov_shipyard`, `all_black_eagle`, `all_nighthawk`, `all_hornet`, `sov_cargo_plane`, `sov_hover_transport`, `all_battle_lab`, `all_ore_purifier`, `all_rocketeer`, `sov_yuri`, `all_tanya`, `tech_oil_derrick`, `sov_sea_scorpion`, and more). |
| **Cross-Platform (Linux / macOS Vulkan)** | **Help Wanted** | Currently builds on Windows MSVC x64; Linux/Vulkan port is a high-value contribution target. |

See [production/manifest.csv](production/manifest.csv) for the full 149-element production roster and Gold Stamp scores.

---

## Repository Structure

```text
red-alert-2-rtx/
├── bible/                     # Art direction, faction bibles & strict PBR/RT asset contracts
│   ├── STYLE_BIBLE.md         # Master visual rules, RTS readability, biomes & anti-patterns
│   ├── ASSET_CONTRACT.md      # Technical GLB/PBR/LOD/socket/QA & 6-axis Gold Standard rubric
│   ├── FACTION_ALLIED.md      # Allied Cobalt palette, NATO hardware language & markings
│   └── FACTION_SOVIET.md      # Soviet Crimson/olive-grey palette, heavy industrial & K07 rules
├── engine/                    # Native C++20 / Vulkan 1.3 Hardware Ray-Tracing engine (ra2r)
│   ├── CMakeLists.txt         # CMake + FetchContent (GLFW, Volk, VMA, GLM, tinygltf, ImGui, etc.)
│   ├── shaders/               # GLSL 4.60 + VK_KHR_ray_query SPIR-V 1.6 shaders
│   ├── scenes/                # JSON showcase & self-test scenes
│   └── src/                   # render/, scene/, sim/, ui/, audio/, core/
├── production/
│   └── manifest.csv           # Master 149-asset production tracker (Waves 0–7)
├── tools/                     # Asset QA, first-glance RTS readability, Blender kits & publishing
│   ├── qa/asset_qa.py         # Schema-v3 automated GLB/PBR/socket/LOD validator
│   ├── qa/first_glance_check.py # Automated RTS readability & team-color dominance gate
│   ├── kits/                  # Reusable procedural hard-surface, track & PBR baking kits
│   └── gpuq/gpuq.py           # Local GPU Cycles queue coordinator
├── docs/media/                # Lightweight README preview stills (100% original renders)
├── CONTRIBUTING.md            # Contributor workflow, PR policy & clean-room IP rules
└── NOTICE.md                  # Legal notice & third-party open-source attributions
```

> **Note on Heavy Binary Assets:** Full 4K `.glb` models, 16-bit PBR texture packs, and 4K60 video renders are intentionally excluded from Git (see [.gitignore](.gitignore)) to keep clones fast. The engine includes a built-in procedural fallback generator (`ProceduralAssets.cpp`) and `engine/scenes/self_test_showcase.json` so you can build and run the live Vulkan 1.3 RT renderer immediately after cloning!

---

## Building & Running Locally

### Prerequisites (Windows x64)

- **GPU:** Hardware Ray Tracing capable GPU (Vulkan 1.3 + `VK_KHR_ray_query` + `VK_KHR_acceleration_structure` — e.g. NVIDIA RTX 20/30/40/50 series, AMD RX 6000/7000/9000 series, or Intel Arc)
- **Compiler:** Visual Studio 2022 (MSVC x64) + **CMake >= 3.24** + **Ninja**
- **SDK:** **Vulkan SDK >= 1.3** (with `glslc` in `VULKAN_SDK/Bin`)
- **Optional (for 3D Asset QA/Pipeline):** Python 3.10+ (`pillow`, `numpy`, `scipy`) and Blender 5.2+

### Build (`ra2r.exe`)

```powershell
# From a Visual Studio 2022 x64 Native Tools Command Prompt / PowerShell:
cmake -S engine -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine
```

All C++ dependencies (`glfw`, `volk`, `VulkanMemoryAllocator`, `glm`, `tinygltf`, `meshoptimizer`, `nlohmann_json`, `miniaudio`, `imgui`) are fetched automatically via CMake `FetchContent`.

### Run & Validate

```powershell
# Launch interactive 4K Vulkan 1.3 RT showcase:
.\build\engine\ra2r.exe --scene engine/scenes/self_test_showcase.json

# Headless 4K validation + GPU benchmark pass (0 Vulkan validation errors required):
.\build\engine\ra2r.exe --scene engine/scenes/self_test_showcase.json --width 3840 --height 2160 --frames 32 --out build/captures --benchmark --validate
```

### Interactive Controls

- `WASD` — Pan RTS camera | `Right / Middle Drag` — Orbit | `Scroll` — Zoom | `Q / E` — Yaw
- `R` — Toggle Hardware RTX ON/OFF | `V` — Toggle `RTX OFF | RTX ON` Split-Screen Wipe (`[` / `]` to slide)
- `1–4` — Time-of-day presets (Midday, Golden Dusk, Overcast Storm, Moonlit Night)
- `Space` — Pause simulation | `F12` — Save 4K PNG screenshot

---

## How You Can Help Right Now

We'd love help across any of these tracks — open an Issue to claim an item or discuss your approach before diving in:

1. **Vulkan 1.3 / Hardware RT Rendering (`engine/src/render/`, `engine/shaders/`):**
   - Multi-bounce RTGI / ReSTIR DI & GI, DLSS / FSR / XeSS upscaling integration, GPU-driven culling, improved denoiser stability, shadow/reflection quality, and volumetric superweapon VFX (Lightning Storm, Nuke, Chrono Warp).
2. **Cross-Platform Engine Support (`engine/CMakeLists.txt`, `VulkanContext.cpp`):**
   - Linux (X11/Wayland) and macOS/MoltenVK build targets + GitHub Actions CI build checks.
3. **Faithful Red Alert 2 Gameplay & Simulation (`engine/src/sim/`, `engine/src/ui/`):**
   - Unit production queues, Ore/Gem harvesting economy, power grid states, tech tree, garrisonable buildings, superweapon timers, authentic RA2 sidebar HUD, skirmish AI, and deterministic lockstep multiplayer.
4. **3D Assets & Procedural Art Kits (`tools/`, `bible/`):**
   - Blender procedural modeling/PBR scripts for Wave 3–7 units, buildings, naval vessels, civilian structures, and landmarks following [bible/STYLE_BIBLE.md](bible/STYLE_BIBLE.md) and [bible/ASSET_CONTRACT.md](bible/ASSET_CONTRACT.md).
5. **Original Audio & Maps:**
   - Original CC0/MIT sound effects, original RTS skirmish map layouts, and testing/bug reports across diverse GPUs (NVIDIA, AMD, Intel).

Please read [CONTRIBUTING.md](CONTRIBUTING.md) for our clean-room IP rules, QA checklist, and maintainer-approval PR workflow.

---

## Legal & Clean-Room Notice

This is an **unofficial, non-commercial, fan-made open-source technical remake project** built entirely from scratch. *Command & Conquer* and *Red Alert 2* are trademarks of Electronic Arts Inc. This project is not affiliated with, endorsed by, or sponsored by Electronic Arts Inc., and contains **no copyrighted game assets, binaries, or proprietary files** from the original game. See [NOTICE.md](NOTICE.md) for full details and third-party attributions.
