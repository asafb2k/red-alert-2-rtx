// ============================================================================
// Red Alert 2: RTX — 100% From-Scratch Procedural PBR Materials & Textures
// Zero external image files. Deterministic noise, height, albedo, normal,
// roughness, metallic, and water ripple generators scaled up to 4K resolution.
// ============================================================================

import type { PBRMaterialDef, TerrainBiome } from '../shared/types';

// ============================================================================
// Deterministic PRNG & Noise Primitives
// ============================================================================

export function createSeededRandom(seed: number): () => number {
  let state = (seed >>> 0) || 0x6d2b79f5;
  return () => {
    state = (state + 0x6d2b79f5) >>> 0;
    let t = Math.imul(state ^ (state >>> 15), 1 | state);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

function hash2D(ix: number, iy: number, seed: number): number {
  let n = Math.imul(ix, 374761393) + Math.imul(iy, 668265263) + Math.imul(seed, 1442695041);
  n = (n ^ (n >>> 13)) >>> 0;
  n = Math.imul(n, 1274126177) >>> 0;
  return ((n ^ (n >>> 16)) >>> 0) / 4294967295;
}

function fade(t: number): number {
  return t * t * t * (t * (t * 6 - 15) + 10);
}

function lerp(a: number, b: number, t: number): number {
  return a + (b - a) * t;
}

/** Tileable 2D value noise in [0, 1] */
export function tileableValueNoise(
  x: number,
  y: number,
  periodX: number,
  periodY: number,
  seed = 1337
): number {
  const px = Math.max(1, Math.floor(periodX));
  const py = Math.max(1, Math.floor(periodY));
  const fx = Math.floor(x);
  const fy = Math.floor(y);
  const tx = fade(x - fx);
  const ty = fade(y - fy);

  const x0 = ((fx % px) + px) % px;
  const y0 = ((fy % py) + py) % py;
  const x1 = (x0 + 1) % px;
  const y1 = (y0 + 1) % py;

  const v00 = hash2D(x0, y0, seed);
  const v10 = hash2D(x1, y0, seed);
  const v01 = hash2D(x0, y1, seed);
  const v11 = hash2D(x1, y1, seed);

  return lerp(lerp(v00, v10, tx), lerp(v01, v11, tx), ty);
}

/** Smooth continuous 2D value noise in [0, 1] */
export function valueNoise2D(x: number, y: number, seed = 1337): number {
  const fx = Math.floor(x);
  const fy = Math.floor(y);
  const tx = fade(x - fx);
  const ty = fade(y - fy);

  const v00 = hash2D(fx, fy, seed);
  const v10 = hash2D(fx + 1, fy, seed);
  const v01 = hash2D(fx, fy + 1, seed);
  const v11 = hash2D(fx + 1, fy + 1, seed);

  return lerp(lerp(v00, v10, tx), lerp(v01, v11, tx), ty);
}

/** Fractional Brownian Motion in [0, 1] */
export function fbm2D(
  x: number,
  y: number,
  octaves = 4,
  lacunarity = 2.0,
  gain = 0.5,
  seed = 1337
): number {
  let sum = 0;
  let amp = 0.5;
  let freq = 1.0;
  let norm = 0;
  for (let i = 0; i < octaves; i++) {
    sum += valueNoise2D(x * freq, y * freq, seed + i * 97) * amp;
    norm += amp;
    freq *= lacunarity;
    amp *= gain;
  }
  return norm > 0 ? sum / norm : 0;
}

/** Tileable FBM in [0, 1] for seamless repeating PBR textures */
export function tileableFbm2D(
  u: number,
  v: number,
  baseFreq: number,
  octaves = 4,
  seed = 4096
): number {
  let sum = 0;
  let amp = 0.5;
  let freq = baseFreq;
  let norm = 0;
  for (let i = 0; i < octaves; i++) {
    sum += tileableValueNoise(u * freq, v * freq, freq, freq, seed + i * 131) * amp;
    norm += amp;
    freq *= 2;
    amp *= 0.5;
  }
  return norm > 0 ? sum / norm : 0;
}

/** Ridged multifractal noise for cliffs, craters, and crystal facets */
export function ridgedNoise2D(x: number, y: number, octaves = 4, seed = 9001): number {
  let sum = 0;
  let amp = 0.5;
  let freq = 1.0;
  let norm = 0;
  for (let i = 0; i < octaves; i++) {
    const n = valueNoise2D(x * freq, y * freq, seed + i * 53);
    const ridge = 1.0 - Math.abs(n * 2.0 - 1.0);
    sum += ridge * ridge * amp;
    norm += amp;
    freq *= 2.05;
    amp *= 0.5;
  }
  return norm > 0 ? sum / norm : 0;
}

// ============================================================================
// PBR Material Library — Tuned for Ray-Traced Reflections, RTGI & Metallic Sheen
// ============================================================================

const MATERIAL_LIST: PBRMaterialDef[] = [
  // ---- Allied Metals & Armor ----
  {
    id: 'allied_armor',
    baseColor: [0.18, 0.44, 0.88],
    roughness: 0.28,
    metallic: 0.75,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'allied_silver',
    baseColor: [0.76, 0.81, 0.88],
    roughness: 0.22,
    metallic: 0.85,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'allied_chrome',
    baseColor: [0.9, 0.94, 0.98],
    roughness: 0.08,
    metallic: 0.96,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 2.2,
    reflective: true,
  },
  {
    id: 'prism_mirror',
    baseColor: [0.96, 0.98, 1.0],
    roughness: 0.05,
    metallic: 1.0,
    emissiveColor: [0.18, 0.16, 0.1],
    emissiveIntensity: 0.35,
    ior: 2.4,
    reflective: true,
  },
  {
    id: 'prism_crystal',
    baseColor: [1.0, 0.94, 0.68],
    roughness: 0.04,
    metallic: 0.2,
    emissiveColor: [1.0, 0.88, 0.42],
    emissiveIntensity: 4.5,
    ior: 2.4,
    reflective: true,
  },
  {
    id: 'chrono_core',
    baseColor: [0.25, 0.78, 1.0],
    roughness: 0.08,
    metallic: 0.15,
    emissiveColor: [0.18, 0.76, 1.0],
    emissiveIntensity: 3.8,
    ior: 1.8,
    reflective: true,
  },

  // ---- Soviet Metals, Armor & Tesla ----
  {
    id: 'soviet_armor',
    baseColor: [0.78, 0.15, 0.15],
    roughness: 0.3,
    metallic: 0.75,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'soviet_steel',
    baseColor: [0.32, 0.35, 0.4],
    roughness: 0.32,
    metallic: 0.82,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'tesla_steel',
    baseColor: [0.18, 0.21, 0.26],
    roughness: 0.26,
    metallic: 0.88,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.6,
    reflective: true,
  },
  {
    id: 'tesla_copper',
    baseColor: [0.85, 0.46, 0.24],
    roughness: 0.2,
    metallic: 0.94,
    emissiveColor: [0.15, 0.08, 0.02],
    emissiveIntensity: 0.2,
    ior: 1.7,
    reflective: true,
  },
  {
    id: 'tesla_arc',
    baseColor: [0.45, 0.95, 1.0],
    roughness: 0.05,
    metallic: 0.1,
    emissiveColor: [0.18, 0.88, 1.0],
    emissiveIntensity: 5.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'kirov_envelope',
    baseColor: [0.72, 0.14, 0.14],
    roughness: 0.38,
    metallic: 0.42,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: true,
  },
  {
    id: 'kirov_stripe',
    baseColor: [0.94, 0.74, 0.16],
    roughness: 0.28,
    metallic: 0.65,
    emissiveColor: [0.25, 0.18, 0.02],
    emissiveIntensity: 0.3,
    ior: 1.5,
    reflective: true,
  },

  // ---- Shared Military Hardware ----
  {
    id: 'dark_gunmetal',
    baseColor: [0.16, 0.18, 0.21],
    roughness: 0.3,
    metallic: 0.84,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'tread_rubber',
    baseColor: [0.1, 0.11, 0.12],
    roughness: 0.82,
    metallic: 0.18,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.45,
    reflective: false,
  },
  {
    id: 'hazard_yellow',
    baseColor: [0.92, 0.72, 0.12],
    roughness: 0.36,
    metallic: 0.45,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: false,
  },
  {
    id: 'glass_cockpit',
    baseColor: [0.08, 0.18, 0.28],
    roughness: 0.06,
    metallic: 0.1,
    emissiveColor: [0.04, 0.12, 0.18],
    emissiveIntensity: 0.4,
    ior: 1.52,
    reflective: true,
  },
  {
    id: 'uniform_allied',
    baseColor: [0.2, 0.34, 0.56],
    roughness: 0.72,
    metallic: 0.12,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'uniform_soviet',
    baseColor: [0.36, 0.28, 0.22],
    roughness: 0.78,
    metallic: 0.08,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'skin_tone',
    baseColor: [0.82, 0.65, 0.54],
    roughness: 0.65,
    metallic: 0.0,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'sandbag',
    baseColor: [0.64, 0.56, 0.42],
    roughness: 0.9,
    metallic: 0.0,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },

  // ---- Emissive Lights, Beacons, Afterburners, Visors ----
  {
    id: 'headlight_glow',
    baseColor: [1.0, 0.96, 0.85],
    roughness: 0.1,
    metallic: 0.1,
    emissiveColor: [1.0, 0.95, 0.78],
    emissiveIntensity: 3.2,
    ior: 1.5,
    reflective: false,
  },
  {
    id: 'red_visor_glow',
    baseColor: [1.0, 0.18, 0.12],
    roughness: 0.08,
    metallic: 0.2,
    emissiveColor: [1.0, 0.14, 0.08],
    emissiveIntensity: 4.2,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'jet_afterburner',
    baseColor: [0.95, 0.62, 0.25],
    roughness: 0.1,
    metallic: 0.0,
    emissiveColor: [1.0, 0.52, 0.14],
    emissiveIntensity: 4.6,
    ior: 1.3,
    reflective: false,
  },
  {
    id: 'furnace_glow',
    baseColor: [1.0, 0.42, 0.08],
    roughness: 0.2,
    metallic: 0.1,
    emissiveColor: [1.0, 0.36, 0.05],
    emissiveIntensity: 3.6,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'nuke_warning',
    baseColor: [1.0, 0.55, 0.08],
    roughness: 0.12,
    metallic: 0.2,
    emissiveColor: [1.0, 0.48, 0.05],
    emissiveIntensity: 4.0,
    ior: 1.5,
    reflective: false,
  },
  {
    id: 'nuke_warhead',
    baseColor: [0.92, 0.92, 0.94],
    roughness: 0.22,
    metallic: 0.78,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },

  // ---- Architecture, Concrete & Props ----
  {
    id: 'concrete_pad',
    baseColor: [0.48, 0.5, 0.52],
    roughness: 0.76,
    metallic: 0.08,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.45,
    reflective: false,
  },
  {
    id: 'reinforced_concrete',
    baseColor: [0.38, 0.4, 0.43],
    roughness: 0.72,
    metallic: 0.14,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.45,
    reflective: false,
  },
  {
    id: 'bridge_steel',
    baseColor: [0.34, 0.38, 0.44],
    roughness: 0.34,
    metallic: 0.8,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: true,
  },
  {
    id: 'asphalt_road',
    baseColor: [0.22, 0.23, 0.25],
    roughness: 0.62,
    metallic: 0.06,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.45,
    reflective: true,
  },

  // ---- Resources (High Emissive for Dramatic RTGI & Water Reflections) ----
  {
    id: 'ore_gold',
    baseColor: [0.98, 0.78, 0.22],
    roughness: 0.18,
    metallic: 0.92,
    emissiveColor: [1.0, 0.72, 0.12],
    emissiveIntensity: 2.2,
    ior: 1.8,
    reflective: true,
  },
  {
    id: 'gem_violet',
    baseColor: [0.84, 0.26, 1.0],
    roughness: 0.06,
    metallic: 0.25,
    emissiveColor: [0.82, 0.22, 1.0],
    emissiveIntensity: 3.6,
    ior: 2.1,
    reflective: true,
  },

  // ---- Environment & Terrain ----
  {
    id: 'water_surface',
    baseColor: [0.05, 0.18, 0.28],
    roughness: 0.04,
    metallic: 0.05,
    emissiveColor: [0.01, 0.04, 0.07],
    emissiveIntensity: 0.15,
    ior: 1.333,
    reflective: true,
  },
  {
    id: 'grass_terrain',
    baseColor: [0.18, 0.31, 0.15],
    roughness: 0.88,
    metallic: 0.0,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'sand_bank',
    baseColor: [0.48, 0.44, 0.33],
    roughness: 0.36,
    metallic: 0.02,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.42,
    reflective: true,
  },
  {
    id: 'cliff_rock',
    baseColor: [0.34, 0.33, 0.31],
    roughness: 0.86,
    metallic: 0.08,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.5,
    reflective: false,
  },
  {
    id: 'scorched_earth',
    baseColor: [0.12, 0.11, 0.1],
    roughness: 0.94,
    metallic: 0.02,
    emissiveColor: [0.08, 0.02, 0.0],
    emissiveIntensity: 0.15,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'pine_foliage',
    baseColor: [0.11, 0.28, 0.14],
    roughness: 0.82,
    metallic: 0.0,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'tree_bark',
    baseColor: [0.28, 0.2, 0.14],
    roughness: 0.92,
    metallic: 0.0,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.4,
    reflective: false,
  },
  {
    id: 'crate_wood',
    baseColor: [0.56, 0.4, 0.22],
    roughness: 0.72,
    metallic: 0.1,
    emissiveColor: [0.0, 0.0, 0.0],
    emissiveIntensity: 0.0,
    ior: 1.45,
    reflective: false,
  },
];

export const PBR_MATERIALS: Record<string, PBRMaterialDef> = Object.fromEntries(
  MATERIAL_LIST.map((m) => [m.id, m])
);

const FALLBACK_MATERIAL: PBRMaterialDef = PBR_MATERIALS.dark_gunmetal;

export function getMaterialDef(id: string): PBRMaterialDef {
  return PBR_MATERIALS[id] ?? FALLBACK_MATERIAL;
}

export function getAllMaterials(): PBRMaterialDef[] {
  return MATERIAL_LIST;
}

// ============================================================================
// Procedural 4K-Capable PBR Texture Generators (Albedo, Normal, Roughness, Metal)
// ============================================================================

export interface ProceduralTextureSet {
  width: number;
  height: number;
  /** RGBA8 linear/sRGB albedo */
  albedo: Uint8Array;
  /** RGBA8 tangent-space normal map */
  normal: Uint8Array;
  /** R8 roughness map [0..255] */
  roughness: Uint8Array;
  /** R8 metallic map [0..255] */
  metallic: Uint8Array;
  /** Float32 normalized height map [0..1] */
  heightMap: Float32Array;
}

export interface ProceduralTextureBundle {
  size: number;
  terrain: Record<TerrainBiome, ProceduralTextureSet>;
  waterRipples: Uint8Array;
  brushedArmor: ProceduralTextureSet;
  noiseLUT: Uint8Array;
}

function clampByte(v: number): number {
  return v <= 0 ? 0 : v >= 255 ? 255 : Math.round(v);
}

/** Computes a seamless tangent-space normal map from a tileable float height field */
export function buildNormalMapFromHeight(
  heightMap: Float32Array,
  width: number,
  height: number,
  strength = 2.4
): Uint8Array {
  const normal = new Uint8Array(width * height * 4);
  for (let y = 0; y < height; y++) {
    const ym = (y - 1 + height) % height;
    const yp = (y + 1) % height;
    for (let x = 0; x < width; x++) {
      const xm = (x - 1 + width) % width;
      const xp = (x + 1) % width;

      const hL = heightMap[y * width + xm];
      const hR = heightMap[y * width + xp];
      const hD = heightMap[ym * width + x];
      const hU = heightMap[yp * width + x];

      const dx = (hL - hR) * strength;
      const dy = (hD - hU) * strength;
      const dz = 1.0;
      const invLen = 1.0 / Math.sqrt(dx * dx + dy * dy + dz * dz);

      const idx = (y * width + x) * 4;
      normal[idx] = clampByte((dx * invLen * 0.5 + 0.5) * 255);
      normal[idx + 1] = clampByte((dy * invLen * 0.5 + 0.5) * 255);
      normal[idx + 2] = clampByte((dz * invLen * 0.5 + 0.5) * 255);
      normal[idx + 3] = 255;
    }
  }
  return normal;
}

/** Generates a seamless tileable PBR texture set for a given terrain biome */
export function generateBiomePBRTexture(biome: TerrainBiome, size = 256): ProceduralTextureSet {
  const count = size * size;
  const albedo = new Uint8Array(count * 4);
  const roughness = new Uint8Array(count);
  const metallic = new Uint8Array(count);
  const heightMap = new Float32Array(count);

  let normalStrength = 2.0;

  for (let y = 0; y < size; y++) {
    const v = y / size;
    for (let x = 0; x < size; x++) {
      const u = x / size;
      const idx = y * size + x;
      const idx4 = idx * 4;

      const macro = tileableFbm2D(u, v, 4, 4, 101);
      const detail = tileableFbm2D(u, v, 16, 3, 211);
      const micro = tileableValueNoise(u * 48, v * 48, 48, 48, 307);

      let r = 0.3;
      let g = 0.3;
      let b = 0.3;
      let rough = 0.8;
      let metal = 0.0;
      let h = macro * 0.6 + detail * 0.4;

      switch (biome) {
        case 'grass': {
          // "Quiet Ground + Lifted Units": calm natural turf with gentle tonal drift
          const patch = macro * 0.78 + detail * 0.22;
          r = 0.14 + patch * 0.08 + micro * 0.018;
          g = 0.25 + patch * 0.11 + micro * 0.022;
          b = 0.11 + patch * 0.05;
          rough = 0.86 + detail * 0.08;
          metal = 0.0;
          h = macro * 0.55 + detail * 0.3 + micro * 0.15;
          normalStrength = 1.4;
          break;
        }
        case 'concrete': {
          // Military concrete slabs with crisp subtle expansion joints
          const gx = Math.abs(((u * 4) % 1) - 0.5);
          const gy = Math.abs(((v * 4) % 1) - 0.5);
          const seam = gx > 0.485 || gy > 0.485 ? 1.0 : 0.0;
          const base = 0.36 + (macro - 0.5) * 0.06 + (detail - 0.5) * 0.035 - seam * 0.12;
          r = base;
          g = base + 0.008;
          b = base + 0.018;
          rough = 0.62 + detail * 0.14 + seam * 0.12;
          metal = 0.1;
          h = 0.58 + detail * 0.08 - seam * 0.38;
          normalStrength = 2.4;
          break;
        }
        case 'road': {
          // Dark weathered asphalt with center lane dashed markings
          const distCenter = Math.abs(u - 0.5);
          const dash = v % 0.25 < 0.14 ? 1.0 : 0.0;
          const stripe = distCenter < 0.022 && dash > 0.5 ? 1.0 : 0.0;
          const edgeLine = Math.abs(distCenter - 0.42) < 0.014 ? 1.0 : 0.0;
          const asphalt = 0.14 + detail * 0.05 + micro * 0.025;
          if (stripe > 0.5) {
            r = 0.86;
            g = 0.7;
            b = 0.16;
            rough = 0.52;
          } else if (edgeLine > 0.5) {
            r = 0.74;
            g = 0.76;
            b = 0.78;
            rough = 0.56;
          } else {
            r = asphalt;
            g = asphalt + 0.004;
            b = asphalt + 0.01;
            rough = 0.46 + micro * 0.14;
          }
          metal = 0.06;
          h = 0.5 + detail * 0.1 + micro * 0.06;
          normalStrength = 1.4;
          break;
        }
        case 'sand': {
          // Damp reflective riverbank shoreline sand
          const ripple = Math.sin((u * 10 + macro * 1.6) * Math.PI * 2) * 0.5 + 0.5;
          r = 0.46 + macro * 0.09 + ripple * 0.035;
          g = 0.42 + macro * 0.08 + ripple * 0.03;
          b = 0.31 + macro * 0.06 + ripple * 0.02;
          rough = 0.34 + micro * 0.14;
          metal = 0.02;
          h = macro * 0.45 + ripple * 0.32 + detail * 0.23;
          normalStrength = 1.3;
          break;
        }
        case 'water': {
          const w1 = Math.sin((u * 6 + v * 3 + macro * 1.4) * Math.PI * 2);
          const w2 = Math.cos((u * 4 - v * 8 + detail * 1.1) * Math.PI * 2);
          const wave = (w1 * 0.5 + w2 * 0.5) * 0.5 + 0.5;
          r = 0.04 + wave * 0.03;
          g = 0.16 + wave * 0.06;
          b = 0.26 + wave * 0.08;
          rough = 0.03 + detail * 0.03;
          metal = 0.05;
          h = wave * 0.65 + detail * 0.35;
          normalStrength = 1.6;
          break;
        }
        case 'cliff': {
          const strata = Math.sin((v * 10 + macro * 2.5) * Math.PI * 2) * 0.5 + 0.5;
          const rock = 0.24 + macro * 0.16 + strata * 0.09 + detail * 0.07;
          r = rock * 1.04;
          g = rock;
          b = rock * 0.96;
          rough = 0.84 + detail * 0.12;
          metal = 0.08;
          h = macro * 0.5 + strata * 0.3 + detail * 0.2;
          normalStrength = 4.2;
          break;
        }
        case 'scorched': {
          const soot = 0.08 + macro * 0.09 + detail * 0.06;
          r = soot * 1.15;
          g = soot * 0.98;
          b = soot * 0.92;
          rough = 0.92 + micro * 0.06;
          metal = 0.02;
          h = macro * 0.45 + detail * 0.35 + micro * 0.2;
          normalStrength = 2.8;
          break;
        }
      }

      albedo[idx4] = clampByte(r * 255);
      albedo[idx4 + 1] = clampByte(g * 255);
      albedo[idx4 + 2] = clampByte(b * 255);
      albedo[idx4 + 3] = 255;
      roughness[idx] = clampByte(rough * 255);
      metallic[idx] = clampByte(metal * 255);
      heightMap[idx] = h;
    }
  }

  const normal = buildNormalMapFromHeight(heightMap, size, size, normalStrength);
  return { width: size, height: size, albedo, normal, roughness, metallic, heightMap };
}

/** Generates a seamless water ripple tangent-space normal map (RGBA8) */
export function generateWaterRippleNormalMap(size = 256): Uint8Array {
  const heightMap = new Float32Array(size * size);
  for (let y = 0; y < size; y++) {
    const v = y / size;
    for (let x = 0; x < size; x++) {
      const u = x / size;
      const n1 = tileableFbm2D(u, v, 6, 3, 701);
      const n2 = tileableFbm2D(u + 0.37, v + 0.19, 12, 3, 809);
      const w1 = Math.sin((u * 8 + v * 4 + n1 * 1.5) * Math.PI * 2);
      const w2 = Math.cos((u * 5 - v * 9 + n2 * 1.2) * Math.PI * 2);
      const w3 = Math.sin((u * 14 + v * 11) * Math.PI * 2) * 0.35;
      heightMap[y * size + x] = (w1 * 0.4 + w2 * 0.4 + w3 * 0.2) * 0.5 + 0.5;
    }
  }
  return buildNormalMapFromHeight(heightMap, size, size, 1.4);
}

/** Generates brushed steel / tank armor PBR texture with rivet seams */
export function generateBrushedMetalTexture(
  size = 256,
  baseRgb: [number, number, number] = [0.55, 0.58, 0.64]
): ProceduralTextureSet {
  const count = size * size;
  const albedo = new Uint8Array(count * 4);
  const roughness = new Uint8Array(count);
  const metallic = new Uint8Array(count);
  const heightMap = new Float32Array(count);

  for (let y = 0; y < size; y++) {
    const v = y / size;
    const brushStreak = tileableValueNoise(v * 64, 0.5, 64, 4, 919);
    for (let x = 0; x < size; x++) {
      const u = x / size;
      const idx = y * size + x;
      const idx4 = idx * 4;

      const grime = tileableFbm2D(u, v, 6, 3, 977);
      const fine = tileableValueNoise(u * 32, v * 128, 32, 128, 991);
      const px = (u * 2) % 1;
      const py = (v * 2) % 1;
      const seam = px < 0.015 || py < 0.015 ? 1.0 : 0.0;

      // Corner rivets along panel borders
      const rx = Math.min(Math.abs(px - 0.06), Math.abs(px - 0.94));
      const ry = Math.min(Math.abs(py - 0.06), Math.abs(py - 0.94));
      const rivet = rx * rx + ry * ry < 0.0005 ? 1.0 : 0.0;

      const shade = 0.88 + brushStreak * 0.1 + fine * 0.06 - grime * 0.14 - seam * 0.3 + rivet * 0.12;
      albedo[idx4] = clampByte(baseRgb[0] * shade * 255);
      albedo[idx4 + 1] = clampByte(baseRgb[1] * shade * 255);
      albedo[idx4 + 2] = clampByte(baseRgb[2] * shade * 255);
      albedo[idx4 + 3] = 255;

      roughness[idx] = clampByte((0.24 + grime * 0.18 + seam * 0.25 - rivet * 0.08) * 255);
      metallic[idx] = clampByte((0.82 - grime * 0.15 - seam * 0.35) * 255);
      heightMap[idx] = 0.5 + fine * 0.06 - seam * 0.35 + rivet * 0.28;
    }
  }

  const normal = buildNormalMapFromHeight(heightMap, size, size, 2.5);
  return { width: size, height: size, albedo, normal, roughness, metallic, heightMap };
}

/** Generates a 256x256 RGBA8 noise LUT (R=fbm, G=detail, B=ridged, A=white noise) for GPU shaders */
export function generateNoiseLUT(size = 256): Uint8Array {
  const lut = new Uint8Array(size * size * 4);
  for (let y = 0; y < size; y++) {
    const v = y / size;
    for (let x = 0; x < size; x++) {
      const u = x / size;
      const idx = (y * size + x) * 4;
      lut[idx] = clampByte(tileableFbm2D(u, v, 4, 4, 1234) * 255);
      lut[idx + 1] = clampByte(tileableFbm2D(u, v, 16, 3, 5678) * 255);
      lut[idx + 2] = clampByte(ridgedNoise2D(u * 8, v * 8, 3, 9101) * 255);
      lut[idx + 3] = clampByte(hash2D(x, y, 4242) * 255);
    }
  }
  return lut;
}

export function generateTerrainPBRTextures(
  size = 256
): Record<TerrainBiome, ProceduralTextureSet> {
  return {
    grass: generateBiomePBRTexture('grass', size),
    concrete: generateBiomePBRTexture('concrete', size),
    road: generateBiomePBRTexture('road', size),
    sand: generateBiomePBRTexture('sand', size),
    water: generateBiomePBRTexture('water', size),
    cliff: generateBiomePBRTexture('cliff', size),
    scorched: generateBiomePBRTexture('scorched', size),
  };
}

const textureCache = new Map<number, ProceduralTextureBundle>();

/**
 * Returns a cached procedural PBR texture bundle (terrain biomes, water ripple
 * normals, brushed armor, and shader noise LUT). Default size=256 for fast
 * initialization; pass 512/1024/2048/4096 when requesting ultra-hi-res GPU maps.
 */
export function getProceduralTextures(size = 256): ProceduralTextureBundle {
  const clamped = Math.max(64, Math.min(4096, size));
  let cached = textureCache.get(clamped);
  if (!cached) {
    cached = {
      size: clamped,
      terrain: generateTerrainPBRTextures(clamped),
      waterRipples: generateWaterRippleNormalMap(clamped),
      brushedArmor: generateBrushedMetalTexture(clamped),
      noiseLUT: generateNoiseLUT(Math.min(clamped, 512)),
    };
    textureCache.set(clamped, cached);
  }
  return cached;
}
