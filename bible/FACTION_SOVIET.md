# Faction bible — Soviet Union (binding)

Read `bible/STYLE_BIBLE.md` first. This file sets the Soviet material family, architecture, markings and tech signatures.
All colour values are **linear RGB albedo** (K06 `materials.py` constants), followed by approximate sRGB. They are **starting points**:
the first-glance gate on the review ground has the last word, and any retune goes back into K06 for the whole faction, never one
asset alone (ZH lesson: the China camo was fixed once, army-wide).

## 1. Identity

> **Heavy, cast, brutal, electric.** Mass and thickness over sleekness. Cast and forged steel, board-formed concrete, riveted plate,
> copper windings, porcelain insulators. Big team-red blocks on simple strong forms.

In RA2 the Soviet side reads as *chunky and red*. The remake keeps that weight and boldness. It makes the **body light** enough to separate
from the ground (STYLE_BIBLE §3) and puts the drama in **form, team colour and Tesla light**. Dark paint is not how this faction gets its
drama. The ZH audit proved that dark bodies lose.

## 2. Material palette — vehicles and naval

| Constant | Linear RGB | ≈ sRGB | Role | Rough / Metal |
|---|---|---|---|---|
| `SOV_PAINT_A` | 0.342, 0.332, 0.254 | 158, 156, 138 | Main body: sun-faded pale olive-grey steel. About 65 % of the non-team surface. | 0.44–0.52 / 0 |
| `SOV_PAINT_B` | 0.162, 0.162, 0.122 | 112, 112, 98 | Lower hull, skirts' inner faces, secondary plates. A deliberate value step, not camouflage. | 0.48–0.56 / 0 |
| `SOV_GUNMETAL` | 0.061, 0.065, 0.065 | 70, 72, 72 | Running gear, barrel thermal sleeves, MG bodies, coil housings. | 0.40–0.50 / 0 (painted) |
| `SOV_STEEL_BARE` | 0.55, 0.55, 0.55 | — | Worn edges, track pins, sprocket teeth, polished wear. | 0.28–0.40 / 1 |
| `SOV_PRIMER` | 0.089, 0.062, 0.048 | 84, 70, 62 | Low-chroma umber primer under chips. Close-ups only, ≤ 1 % area. | 0.60 / 0 |
| `SOV_RUBBER` | 0.030, 0.030, 0.032 | 48, 48, 50 | Road-wheel tyres, skirt flaps, hoses. | 0.80–0.90 / 0 |
| `SOV_CANVAS` | 0.200, 0.190, 0.150 | 124, 121, 108 | Tarps and covers, one per vehicle at most. Same hue family as the body. | 0.80 / 0 |

- **No camouflage pattern on Soviet vehicles.** RA2 Soviets are solid painted. A gentle *large-scale* tonal variation of ±4 % value
  (sun fade on top faces, a darker lower band) is allowed. Pixel or blotch camo is banned.
- **Team red blocks**, on the 2000 remap areas:
  - turret flanks and turret roof edge
  - hull side plates and skirts
  - the gun's mantlet cover or barrel tip band where the original had it
- **Naval:** hulls in `SOV_PAINT_B` below the boot-top and `SOV_PAINT_A` above. The boot-top is dark anti-fouling,
  low-chroma (0.05, 0.045, 0.042), never red.

## 3. Material palette — structures

| Constant | Linear RGB | ≈ sRGB | Role | Rough / Metal |
|---|---|---|---|---|
| `SOV_CONCRETE` | 0.402, 0.376, 0.314 | 170, 165, 152 | Board-formed concrete: walls, plinths, blast walls. Board marks in normal and height. | 0.75–0.90 / 0 |
| `SOV_CONCRETE_DK` | 0.180, 0.170, 0.150 | 118, 115, 108 | Footings, stained lower bands, joints. | 0.85 / 0 |
| `SOV_STRUCT_STEEL` | 0.130, 0.130, 0.120 | 101, 101, 97 | Portal frames, girders, sawtooth roof steel, gantries. Painted. | 0.45–0.55 / 0 |
| `SOV_ROOF` | 0.110, 0.108, 0.100 | 94, 93, 90 | Standing-seam steel and bitumen roofs. Mid-dark, **not black**. Rougher. | 0.60–0.70 / 0 |
| `SOV_BRICK` | 0.170, 0.120, 0.095 | 115, 97, 87 | Dull umber brick, sparingly (barracks, older halls). Low chroma: it must never read as team red. | 0.85 / 0 |
| `SOV_COPPER` | 0.955, 0.638, 0.538 (F0) | — | Tesla windings, bus bars, lightning rods. Polished, oxidising to darker and rougher low down. | 0.25–0.40 / 1 |
| `SOV_PORCELAIN` | 0.62, 0.60, 0.56 | 205, 203, 197 | Glazed insulator stacks. Glossy hero RT reflectors. A dark-brown glaze variant (0.10, 0.06, 0.04) is allowed on Tesla Coil insulators. | 0.08–0.15 / 0 |

- **Architecture language:** brutalist and constructivist industry. Monolithic concrete masses with deep reveals, sawtooth factory roofs,
  riveted steel portal frames, massive blast doors and roller shutters, external pipe runs on brackets, lattice masts, chimney stacks
  with banded ladders. Openings are deep and dark; that is where the value contrast lives.
- **Team colour on structures:** large painted bands on parapets and fascia, roller-door panels, roof-edge trims, and the big emblem
  disc. Use 1–3 blocks only.

## 4. Weathering rules (Soviet)

- More weathering than Allied, still **placed and coherent**:
  - concrete water staining under every sill and parapet drip line
  - rust weeping from bolted steel connections, specific points only
  - soot on stacks and exhaust stacks
  - oil under engine decks
- Mud on vehicles is directional: thrown up from the tracks onto the lower hull, skirts and rear. One biome dust colour.
- Edge wear lighter than on ZH China vehicles. Chipping is small and concentrated on hatches, steps and corners hit by crews.
- `_D`: torn skirts, missing ERA bricks, a holed or dished plate, burned paint bubbling to `SOV_PRIMER` and bare steel, scorched team
  paint that stays readable. `_HULK`: burnt-out shell, heat-blued and rust-orange metal (low chroma), collapsed tracks.

## 5. Insignia, stencils, lettering

- **Faction emblem:** an **original** Soviet-style emblem designed once by K07: a five-point star inside a cog ring with a stylised
  lightning stroke. It must not copy Westwood art or any real state emblem precisely. It is painted in team colour or off-white on the
  turret or hull front, and appears on large buildings as a raised relief disc.
- **Stencils in Cyrillic**, off-white `(0.80, 0.78, 0.72)` or black. Generic, original text only. Examples:
  - ОГНЕОПАСНО (flammable)
  - ВЫСОКОЕ НАПРЯЖЕНИЕ (high voltage)
  - НЕ СТУПАТЬ (no step)
  - three-digit unit numbers like 214
- Fonts: SIL OFL only (for example PT Sans or Fira Sans, which have Cyrillic). No Windows system fonts, no real unit markings.

## 6. Emissive signatures

| Tech | Look | `_ems` colour (linear) | HDR strength (idle / charge / fire) | Sockets |
|---|---|---|---|---|
| **Tesla** (Tesla Coil, Tesla Tank, Tesla Trooper, Tesla Reactor) | Ionised cyan-white core at electrode tips and the top load. Copper windings stay copper: the glow is in the ionised air and tips, never the whole coil. | 0.55, 0.85, 1.00 core → 0.25, 0.55, 1.00 rim | 3 / 12 / 40 | `ARC_0..n` (arc origins), `LIGHT_TESLA_0` |
| **Iron Curtain** | Deep red-orange plasma behind heavy shutters, red-black field shimmer | 1.00, 0.18, 0.06 | 0 (closed) / 6 / 25 | `LIGHT_IC_0`, `FX_IC_FIELD` |
| **Nuclear** (Reactor, Silo, Desolator) | Sickly green Cherenkov-ish core seen through vents and sight glasses. Tiny areas only. | 0.35, 1.00, 0.30 | 2 / — / 15 | `LIGHT_CORE_0` |
| **Psychic** (Yuri, Psychic Sensor) | Violet-magenta pulse ring, emitter tips only | 0.70, 0.25, 1.00 | 2 / 8 / 20 | `FX_PSY_0` |

- Idle emissive ≤ 1.5 % of object pixels (STYLE_BIBLE §4). Charge and fire states are driven by the engine through emissive multipliers;
  the asset delivers one `_ems` map plus state notes in `STATES.md`.
- **Unpowered state** (low power): Tesla and other powered tech goes dark (`_ems` × 0). The asset must still look complete and handsome
  without its glow.

## 7. Signature element notes (Wave 0)

Facts read from the extracted `rules.ini` / `ra2_catalog.json` on 2026-12-24:
- `HTNK` is a voxel (`htnk.vxl` + turret and barrel voxels with HVA, in `ra2.mix/local.mix`, `unittem.pal`), `Turret=yes`, primary weapon `120mm`.
- `TESLA` is an SHP building with image `NATSLA`, **Foundation 1x1** (a 5 × 5 m footprint: tall and slender, not wide), active anim `NATSLA_A`,
  weapons `CoilBolt` and **`OPCoilBolt`** (the overcharged shot when Tesla Troopers charge it, which is a state of its own).

- **`sov_rhino`** (`HTNK`): wide low hull, **oversized cast turret** (+15 %), long 125 mm-class gun with thermal sleeve and fume
  extractor (×1.3 diameter), 6 road wheels a side, rear sprocket, ERA blocks in body colour on glacis and turret front.
  - Team blocks: turret flanks plus hull side plates.
  - Real-world craft: T-72B3 / T-80U / T-90A.
  - Cast turret: cast-steel surface pitting and casting parting lines (displacement baked into normals), welded roof plate.
- **`sov_tesla_coil`** (`TESLA`): heavy cast and concrete base with cooling fins and cable trunks; a stack of porcelain insulators
  (glossy, a hero RT reflector) carrying **real copper windings**, modelled as helix splines with a wire profile, not a texture; a
  polished toroidal top load with an electrode crown.
  - Team blocks: base armour panels plus the emblem disc.
  - The ionised tips glow; the arc VFX comes from `ARC_*` sockets (`vfx_tesla_arc`).
  - `STATES.md` must cover idle, charge, fire, **overcharged** (`OPCoilBolt`: brighter and bigger arcs) and unpowered, plus `_D` and `_HULK`.
  - The 1×1 foundation means the base must fit 5 m. Height comes from the `NATSLA` SHP proportions; the coil reads mostly by height and its top load.
