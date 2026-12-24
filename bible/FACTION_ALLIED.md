# Faction bible — Allied Nations (binding)

Read `bible/STYLE_BIBLE.md` first. All colour values are **linear RGB albedo** (K06 constants), followed by approximate sRGB. They are
starting points that the first-glance gate confirms; retune at faction level in K06, never per asset.

## 1. Identity

> **Clean, engineered, high-tech, confident.** Precision-machined aluminium and pale paint, crisp chamfers, glass and optics, modernist
> concrete. Cobalt team bands on simple sleek forms. Light tech (Prism, Chrono, Weather) that looks expensive.

In RA2 the Allied side reads as *silver-grey and blue, sleek*. The remake keeps that and executes it as believable NATO-modern hardware
and late-modernist architecture.

## 2. Material palette — vehicles, aircraft, naval

| Constant | Linear RGB | ≈ sRGB | Role | Rough / Metal |
|---|---|---|---|---|
| `ALL_PAINT_A` | 0.434, 0.456, 0.468 | 176, 180, 182 | Main body: pale cool silver-grey paint. About 65 % of the non-team surface. | 0.40–0.50 / 0 |
| `ALL_PAINT_B` | 0.188, 0.209, 0.231 | 120, 126, 132 | Lower hull and secondary panels. Cool blue-grey, chroma ≤ 0.03 (it must not read as Blue team). | 0.45–0.52 / 0 |
| `ALL_ALU_BARE` | 0.913, 0.922, 0.924 (F0) | — | Machined aluminium: mounts, rails, rotor heads, worn edges. | 0.28–0.42 / 1 |
| `ALL_GUNMETAL` | 0.052, 0.056, 0.060 | 65, 67, 70 | Running gear, barrels, sensors. | 0.38–0.48 / 0 |
| `ALL_PRIMER` | 0.20, 0.205, 0.19 | 124, 125, 121 | Neutral grey primer under chips. Close-ups only. | 0.60 / 0 |
| `ALL_RUBBER` | 0.030, 0.030, 0.032 | 48, 48, 50 | Tyres, seals, track pads. | 0.80–0.90 / 0 |
| `ALL_COMPOSITE` | 0.30, 0.31, 0.31 | 150, 152, 152 | Radomes, composite panels. Satin. | 0.35–0.45 / 0 |

- **No camouflage on Allied vehicles.** Solid pale paint, sun fade ±3 %, darker lower band.
- **Team blue blocks**, on the 2000 remap areas:
  - turret sides
  - hull top side panels
  - the gun shroud or emitter housing
  - aircraft tail fins and wing-root panels
  - ship superstructure bands
- **Aircraft:** low-sheen pale grey, `ALL_PAINT_A` lifted 5 % for the air family. Canopies are dark gold-tinted glass (thin-film or
  low-chroma tint, chroma ≤ 0.04). Panel lines are shallow normal detail, not drawn black lines.

## 3. Material palette — structures

| Constant | Linear RGB | ≈ sRGB | Role | Rough / Metal |
|---|---|---|---|---|
| `ALL_CONCRETE` | 0.552, 0.539, 0.503 | 196, 194, 188 | Pale smooth architectural concrete and render: walls and plinths. | 0.70–0.85 / 0 |
| `ALL_CONCRETE_DK` | 0.250, 0.246, 0.235 | 137, 136, 133 | Footings, joints, stained bands. | 0.85 / 0 |
| `ALL_CLADDING` | 0.640, 0.650, 0.655 | 210, 212, 213 | Aluminium-composite cladding panels, satin. | 0.35–0.45 / 0.0–0.3 |
| `ALL_STRUCT_STEEL` | 0.360, 0.370, 0.380 | 162, 164, 166 | Exposed frames, trusses. Light painted steel. | 0.42–0.52 / 0 |
| `ALL_ROOF` | 0.420, 0.420, 0.410 | 173, 173, 171 | Pale grey roof membrane and gravel ballast. Rougher. | 0.70–0.85 / 0 |
| `ALL_GLASS` | 0.030, 0.035, 0.040 (base) | — | Curtain wall and windows: dark neutral reflective glass, separate `GLASS` node. **Not blue paint.** The RA2 "blue windows" read comes from sky reflection under RT. | 0.02–0.06 / 0 |
| `ALL_BRASS` | 0.910, 0.778, 0.423 (F0) | — | Prism mounts, optics frames, Chrono instrument rings. Small areas. | 0.25–0.35 / 1 |

- **Architecture language:** late-modernist and high-tech (Foster, Rogers, NASA facilities): clean planar concrete, exposed truss and
  space-frame roofs, curtain-wall glazing, radomes and dishes, helipads with crisp painted markings in off-white. Deep shadow under
  cantilevers keeps the value contrast.
- **Team colour on structures:** cladding bands, roof-edge fascia, door panels, the emblem panel. 1–3 large blocks.

## 4. Weathering rules (Allied)

- **Lighter and cleaner than Soviet.** Well-maintained kit.
  - concrete rain streaks under sills (subtle)
  - tyre and track grime on aprons and ramps
  - soot at exhausts and muzzles
  - exhaust heat staining on aircraft
- Edge wear is mostly to `ALL_PRIMER` grey and bare aluminium. No rust except at `_D` and `_HULK`.
- `_D`: holed cladding showing structure, shattered glazing (alpha-masked), scorched paint, a bent truss. `_HULK`: burnt aluminium
  (dull, light grey, crazed), melted canopies.

## 5. Insignia, stencils, lettering

- **Faction emblem:** an **original** Allied emblem designed once by K07: a stylised winged shield or roundel. It must not copy Westwood
  art or any real air-force roundel. It is painted in team colour or off-white, and appears on large buildings as an inset panel.
- **Stencils in English and NATO style**, off-white or black. Generic, original text only. Examples:
  - NO STEP
  - DANGER HIGH VOLTAGE
  - RESCUE
  - FUEL JP-8
  - hull numbers like A-217
- Fonts: SIL OFL only (for example Barlow, Oswald or Fira Sans). No real unit markings or company logos.

## 6. Emissive signatures

| Tech | Look | `_ems` colour (linear) | HDR strength (idle / charge / fire) | Sockets |
|---|---|---|---|---|
| **Prism** (Prism Tower, Prism Tank) | A clear crystal (transmission, IOR 1.55, dispersion) in **brass and gold** mounts. A white-gold core glows inside it, with faint cyan and gold dispersion fringes. The beam is white-hot with a gold rim. | core 1.00, 0.92, 0.70; fringe 0.70, 0.90, 1.00 | 2 / 10 / 50 | `BEAM_0` (beam origin), `LIGHT_PRISM_0`, `PRISM_LINK_0` (tower-to-tower relay) |
| **Chrono** (Chronosphere, Chrono Legionnaire, Chrono Miner) | **Chrono blue** cores inside polished steel and brass rings. A spiralling blue-white field when active. | 0.20, 0.55, 1.00 | 2 / 12 / 30 | `LIGHT_CHRONO_0`, `FX_CHRONO_FIELD` |
| **Weather Control** | Cool white-violet ionisation on antenna tips. Storm-cell VFX. | 0.75, 0.80, 1.00 | 1 / 8 / 30 | `FX_STORM_0`, `LIGHT_WCD_0` |
| **Gap Generator** | A dim blue-white emitter ring | 0.60, 0.75, 1.00 | 2 / — / 6 | `FX_GAP_0` |
| **Mirage** | Holographic projector lenses, cool white | 0.80, 0.90, 1.00 | 1 / — / 4 | `FX_HOLO_0` |

- Idle emissive ≤ 1.5 % of object pixels. Unpowered (low power): tech emissives drop to zero, and the asset must still read as complete.
- Prism and Chrono crystals and cores rely on **transmission and reflection** under RT for their beauty at idle, not on glow.

## 7. Signature element notes (first Allied heroes, Wave 1)

- **`all_grizzly`** (`MTNK`):
  - welded, faceted turret (+10 %)
  - long gun with thermal sleeve (×1.25)
  - 6 or 7 road wheels with side skirts
  - Team blocks: turret sides plus skirt panels.
  - Real-world craft: M1A2 / Leopard 2A4.
- **`all_prism_tower`** (`ATESLA`):
  - slim aluminium tower (modernist lattice plus solid core)
  - a hero crystal on a brass gimbal at the top
  - mirror-relay link sockets
  - Team blocks: base cladding bands plus the emblem panel.
