# RED ALERT 2: RTX

![Red Alert 2: RTX — 4K Real-Time WebGPU Ray-Traced Battle](social-media/images/01-hero-4k-rtx-battle.png)

**A 4K, Real-Time Ray-Traced Red Alert 2 Remake — 100% Designed From Scratch.**

Zero external 3D engines. Zero external textures, models, icons, or audio files. Every shader, BVH primitive, PBR material, articulated Allied & Soviet unit, building, battlefield map, tactical cameo icon, RTS simulation system, industrial march soundtrack, and tactical HUD is authored 100% from scratch in pure **TypeScript + WebGPU WGSL + WebGL2 GLSL + Web Audio API**.

---

## Video Showcases (1080p H.264 MP4 + Live Auto-Playing Previews)

Click any preview below to open the full **1080p H.264 MP4** clip in [`social-media/videos/`](social-media/videos/):

| Showcase | Auto-Playing Preview *(click for full 1080p H.264 MP4)* |
|---|---|
| **4K RTX Battle Showcase**<br>Prism Towers, Tesla Coils, Kirov Airship, Apocalypse & Grizzly clash with mirrored river reflections<br>[▶ Open 1080p MP4 (6.36 MB)](social-media/videos/01-rtx-battle-showcase.mp4) | [![4K RTX Battle Showcase](social-media/videos/preview-01-rtx-battle-showcase.webp)](social-media/videos/01-rtx-battle-showcase.mp4) |
| **Live `RTX OFF ◀ \| ▶ RTX ON` Wipe**<br>Classic flat-lit 2000 diffuse vs. real-time WebGPU ray-traced water mirror, RTAO, metallic reflections & RTGI<br>[▶ Open 1080p MP4 (3.63 MB)](social-media/videos/02-rtx-slider-reveal.mp4) | [![RTX OFF vs ON Wipe](social-media/videos/preview-02-rtx-slider-reveal.webp)](social-media/videos/02-rtx-slider-reveal.mp4) |
| **Skirmish Gameplay**<br>Unit selection, movement orders, base construction, tactical radar minimap & combat<br>[▶ Open 1080p MP4 (2.39 MB)](social-media/videos/03-skirmish-gameplay.mp4) | [![Skirmish Gameplay](social-media/videos/preview-03-skirmish-gameplay.webp)](social-media/videos/03-skirmish-gameplay.mp4) |

---

## 4K UHD Stills Gallery

| Scene | 4K UHD Capture (`3840×2160`) |
|---|---|
| **RTX OFF vs. RTX ON Split-Screen**<br>Same frame, live draggable wipe comparing classic 2000 look (left) vs. 4K WebGPU Ray Tracing (right) | ![RTX OFF vs RTX ON Split-Screen](social-media/images/02-rtx-off-vs-on-comparison.png) |
| **Classic RA2 Tactical Sidebar & Skirmish**<br>Rolling credits, interactive radar minimap, vertical power column, cameos & active combat | ![Allied & Soviet Skirmish HUD](social-media/images/03-allied-soviet-skirmish-hud.png) |
| **100% Scratch-Built Arsenal (24 Entities)**<br>Allied & Soviet procedural 3D PBR blueprints (347 primitives) & bespoke SVG cameos | ![Scratch-Built Procedural Roster](social-media/images/04-scratch-built-roster-cameos.png) |

---

## Key Highlights

- **True 4K UHD Real-Time Ray Tracing (`3840×2160`):**
  - Primary **WebGPU WGSL Compute Ray Tracer** (`src/renderer/wgsl/sceneTrace.ts`, `src/renderer/WebGPURayTracer.ts`) with per-frame flat BVH spatial acceleration (`src/renderer/bvh.ts`) and automatic zero-error **WebGL2 GLSL ES 3.00 Ray-Traced Fallback** (`src/renderer/WebGL2RTFallback.ts`).
  - **Ray-Traced Soft Sun Shadows**, **Contact RTAO**, **Multi-Bounce Mirror Water & Metallic Specular Reflections**, **Clamped Colored RTGI** (emissive bounce from Prism beams, Tesla arcs, golden ore, violet gems, and explosions), **Edge-Aware Denoise**, **Volumetric Bloom / God-Rays**, and **ACES Filmic Tonemapping**.
  - **Live `RTX OFF ◀ | ▶ RTX ON` Split-Screen Comparator:** Drag the real-time wipe divider across the battlefield to compare classic flat-lit 2000 diffuse visuals against full 4K real-time ray tracing on the exact same frame.
- **100% Scratch-Built Allied & Soviet Arsenal (`src/assets/`):**
  - **Allies:** GI Infantry (with deployable sandbag nest), Grizzly Battle Tank, Prism Tank, Chrono Miner, Harrier Strike Jet, Construction Yard, Power Plant, Ore Refinery, Barracks, War Factory, **Prism Tower**, and **Chronosphere / Weather Superweapon**.
  - **Soviets:** Conscript, Rhino Heavy Tank, **Quad-Tread Twin-Cannon Apocalypse Tank**, War Miner, **Kirov Airship**, Construction Yard, Tesla Reactor, Ore Refinery, Barracks, War Factory, **Tesla Coil**, and **Nuclear Missile Silo**.
  - 41 procedural PBR materials, 4K-capable terrain/water/metal generators, procedural battlefield maps (*Twin Rivers Divide* & *Prism & Tesla Strait*), and 24 bespoke procedural SVG cameos.
- **Full Classic RA2 RTS Gameplay & AI (`src/sim/`):**
  - Deterministic 60Hz fixed-timestep simulation with A* pathfinding, ore/gem harvesting, power grid low-power shutdown, 4-tab production queues, construction clip-plane reveal, Sell/Repair modes, rally points, GI deploy, **Prism refraction beam chaining**, **Tesla high-voltage arcs**, **Kirov bombing runs**, unit veterancy (`0 → 1 → 2`), **Chronal Lightning Storm** & **Nuclear Missile** superweapons, Skirmish AI opponent, and instant **4K RTX Battle Showcase** mode.
- **4K Tactical HUD & Procedural Web Audio (`src/ui/`, `src/audio/`):**
  - Iconic right-hand RA2 Command Sidebar with rolling credits, interactive radar minimap, vertical power column, cameo grid with radial build overlays, unit inspector, and top 4K RTX telemetry & settings suite.
  - Original D-minor industrial march soundtrack sequencer, procedural combat/UI SFX, and tactical EVA voice alerts synthesized live in Web Audio API.

---

## Quick Start

```bash
npm install
npm run dev
```

Open the local URL in a WebGPU-capable browser (Chrome / Edge / Firefox Nightly) for native **WebGPU 4K Compute Ray Tracing**, or any modern browser for the **WebGL2 GPU Ray-Traced Fallback**.

### Scripts

| Command | Description |
|---|---|
| `npm run dev` | Start Vite development server |
| `npm run build` | Type-check (`tsc --noEmit`) and build production bundle to `dist/` |
| `npm run preview` | Preview the production build locally |
| `npm run typecheck` | Run strict TypeScript type checks |
| `npm test` | Run Vitest simulation & combat unit test suite |

---

## Controls

| Input | Action |
|---|---|
| **Left Click / Drag** | Select unit / building or drag marquee box (Double-click selects same unit type; `Shift` adds) |
| **Right Click** | Move / Attack target / Set production rally point / Cancel build placement |
| **Right Drag** | Smooth 3D Orbit & Tilt camera |
| **Middle Drag / `W A S D` / Arrows** | Pan battlefield camera |
| **Mouse Wheel** | Smooth camera zoom |
| **`Q` / `E`** | Rotate camera yaw |
| **`H` / `Space`** | Center camera on Construction Yard (or Showcase River) |
| **`G`** | Deploy selected GI infantry into fortified MG nest |
| **`X`** | Stop selected units |
| **`R`** | Toggle RTX ON / OFF |
| **`V`** | Toggle `RTX OFF ◀ \| ▶ RTX ON` Split-Screen Comparator |
| **`O`** | Toggle Isometric / 3D Orbit camera preset |
| **`Esc`** | Cancel placement / special mode / clear selection |

---

## Architecture

```text
src/
├── shared/
│   ├── types.ts                 # Frozen domain & subsystem contracts (IRenderer, ISimulation, IHUD, IAudioEngine)
│   └── catalog.ts               # Complete stats & tech tree for all 24 Allied & Soviet units & buildings
├── assets/
│   ├── ProceduralTextures.ts    # 41 PBR materials & 4K procedural terrain/water/metal generators
│   ├── UnitBlueprints.ts        # Articulated multi-part 3D blueprints for all 10 units
│   ├── BuildingBlueprints.ts    # Multi-part 3D blueprints for all 14 structures + 7 scenic props
│   ├── MapGenerator.ts          # Procedural Skirmish & RTX Showcase maps
│   ├── IconRenderer.ts          # Bespoke 4K-scalable SVG cameo icon renderer
│   └── index.ts                 # Clean asset barrel exports
├── renderer/
│   ├── wgsl/sceneTrace.ts       # WebGPU WGSL Compute Ray Tracer + Denoise/Bloom/ACES Present shader
│   ├── WebGPURayTracer.ts       # WebGPU device/pipeline manager & 4K f16 HDR accumulation
│   ├── WebGL2RTFallback.ts      # Full GPU BVH-accelerated GLSL ES 3.00 Ray-Traced fallback
│   ├── bvh.ts                   # Per-frame flat BVH builder & GPU scene packer
│   ├── camera.ts                # Isometric / 3D Orbit RTS camera & screen-to-world raypicking
│   ├── vfx.ts                   # 2D/3D projected tactical overlay, beams, HP bars, build grid
│   └── RayTracingRenderer.ts    # Main IRenderer orchestrator & live telemetry
├── sim/
│   ├── Simulation.ts            # 60Hz deterministic RTS engine (economy, power, production, FoW)
│   ├── Pathfinding.ts           # Binary min-heap A* pathfinding, smoothing & local steering
│   ├── Combat.ts                # Prism chaining, Tesla arcs, ballistics, superweapons, RT lights
│   ├── SkirmishAI.ts            # Autonomous base-building & combat AI opponent
│   ├── ShowcaseScenario.ts      # Live 4K RTX Battle Showcase choreographer
│   └── __tests__/simulation.test.ts
├── ui/
│   ├── TacticalHUD.ts           # Iconic RA2 Sidebar, radar minimap, title overlay & RTX control bar
│   └── hud.css                  # 4K-scalable industrial military & glassmorphic CSS
├── audio/
│   └── ProceduralAudioEngine.ts # 100% Web Audio API industrial march music, SFX & EVA alerts
├── app/
│   └── GameController.ts        # Top-level game loop, RTS input handling & subsystem orchestration
└── main.ts                      # Application bootstrap
social-media/
├── images/                      # 4× 4K UHD (3840×2160) showcase stills
├── videos/                      # 3× 1080p H.264 MP4 clips + animated WebP README previews
└── SOCIAL_POSTS.md              # Ready-to-share captions & specs for X, LinkedIn, Reddit, Shorts
scripts/
└── capture-media.mjs            # Automated Playwright + FFmpeg 4K capture & verification pipeline
```
