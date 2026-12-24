// ============================================================================
// Red Alert 2: RTX — Procedural Battlefield & 4K RTX Showcase Map Generator
// Generates both symmetrical Skirmish maps and the dramatic RTX Battle Showcase
// arena featuring a reflective river, steel bridges, cliffs, golden ore &
// violet gem crystal fields, urban roads, pine forests, and concrete base pads.
// ============================================================================

import type {
  MapData,
  MapProp,
  TerrainBiome,
  TerrainCell,
} from '../shared/types';
import { createSeededRandom, fbm2D, ridgedNoise2D } from './ProceduralTextures';

export const DEFAULT_MAP_WIDTH = 64;
export const DEFAULT_MAP_HEIGHT = 64;
export const DEFAULT_TILE_SIZE = 2.0;
export const DEFAULT_WATER_LEVEL = -0.35;

/** Safe cell lookup by tile coordinates (x, z) */
export function getTerrainCell(map: MapData, tileX: number, tileZ: number): TerrainCell | null {
  if (tileX < 0 || tileZ < 0 || tileX >= map.width || tileZ >= map.height) {
    return null;
  }
  return map.cells[tileZ * map.width + tileX];
}

/** Bilinear terrain height sampling in world coordinates (worldX, worldZ) */
export function sampleTerrainHeight(map: MapData, worldX: number, worldZ: number): number {
  const gx = worldX / map.tileSize - 0.5;
  const gz = worldZ / map.tileSize - 0.5;
  const x0 = Math.max(0, Math.min(map.width - 1, Math.floor(gx)));
  const z0 = Math.max(0, Math.min(map.height - 1, Math.floor(gz)));
  const x1 = Math.min(map.width - 1, x0 + 1);
  const z1 = Math.min(map.height - 1, z0 + 1);
  const tx = Math.max(0, Math.min(1, gx - x0));
  const tz = Math.max(0, Math.min(1, gz - z0));

  const h00 = map.cells[z0 * map.width + x0].height;
  const h10 = map.cells[z0 * map.width + x1].height;
  const h01 = map.cells[z1 * map.width + x0].height;
  const h11 = map.cells[z1 * map.width + x1].height;

  const h0 = h00 + (h10 - h00) * tx;
  const h1 = h01 + (h11 - h01) * tx;
  return h0 + (h1 - h0) * tz;
}

function setCell(
  cells: TerrainCell[],
  width: number,
  x: number,
  z: number,
  patch: Partial<TerrainCell>
): void {
  if (x < 0 || z < 0 || x >= width || z * width + x >= cells.length) return;
  Object.assign(cells[z * width + x], patch);
}

function paintRect(
  cells: TerrainCell[],
  width: number,
  height: number,
  x0: number,
  z0: number,
  x1: number,
  z1: number,
  patch: Partial<TerrainCell>
): void {
  const minX = Math.max(0, Math.floor(Math.min(x0, x1)));
  const maxX = Math.min(width - 1, Math.floor(Math.max(x0, x1)));
  const minZ = Math.max(0, Math.floor(Math.min(z0, z1)));
  const maxZ = Math.min(height - 1, Math.floor(Math.max(z0, z1)));
  for (let z = minZ; z <= maxZ; z++) {
    for (let x = minX; x <= maxX; x++) {
      setCell(cells, width, x, z, patch);
    }
  }
}

function paintOrePatch(
  cells: TerrainCell[],
  width: number,
  height: number,
  cx: number,
  cz: number,
  radius: number,
  isGem: boolean,
  rng: () => number
): void {
  const rCeil = Math.ceil(radius);
  for (let dz = -rCeil; dz <= rCeil; dz++) {
    for (let dx = -rCeil; dx <= rCeil; dx++) {
      const tx = Math.floor(cx + dx);
      const tz = Math.floor(cz + dz);
      if (tx < 1 || tz < 1 || tx >= width - 1 || tz >= height - 1) continue;
      const dist = Math.hypot(dx, dz);
      if (dist > radius + (rng() - 0.5) * 0.9) continue;

      const cell = cells[tz * width + tx];
      if (!cell.passable || cell.biome === 'water' || cell.biome === 'road' || cell.biome === 'concrete') {
        continue;
      }

      const falloff = Math.max(0.25, 1.0 - dist / (radius + 0.6));
      if (isGem) {
        cell.gemAmount = Math.round((450 + rng() * 350) * falloff);
        cell.oreAmount = Math.round(180 * falloff);
      } else {
        cell.oreAmount = Math.round((500 + rng() * 350) * falloff);
      }
      cell.buildable = false;
      cell.passable = true;
    }
  }
}

function carveRoadSegment(
  cells: TerrainCell[],
  width: number,
  height: number,
  x0: number,
  z0: number,
  x1: number,
  z1: number,
  halfWidth = 1
): void {
  const steps = Math.max(Math.abs(x1 - x0), Math.abs(z1 - z0)) * 2 + 1;
  for (let i = 0; i <= steps; i++) {
    const t = steps === 0 ? 0 : i / steps;
    const cx = Math.round(x0 + (x1 - x0) * t);
    const cz = Math.round(z0 + (z1 - z0) * t);
    for (let dz = -halfWidth; dz <= halfWidth; dz++) {
      for (let dx = -halfWidth; dx <= halfWidth; dx++) {
        const tx = cx + dx;
        const tz = cz + dz;
        if (tx < 1 || tz < 1 || tx >= width - 1 || tz >= height - 1) continue;
        const cell = cells[tz * width + tx];
        if (cell.biome === 'water') continue;
        cell.biome = 'road';
        cell.height = 0.22;
        cell.passable = true;
        cell.buildable = false;
        cell.oreAmount = 0;
        cell.gemAmount = 0;
      }
    }
  }
}

function buildBridge(
  cells: TerrainCell[],
  props: MapProp[],
  width: number,
  tileSize: number,
  bridgeId: string,
  riverCenterX: number,
  bridgeZ: number,
  spanHalfTiles: number,
  widthHalfTiles = 1
): void {
  const xStart = Math.max(2, Math.floor(riverCenterX - spanHalfTiles));
  const xEnd = Math.min(width - 3, Math.ceil(riverCenterX + spanHalfTiles));
  for (let z = bridgeZ - widthHalfTiles; z <= bridgeZ + widthHalfTiles; z++) {
    for (let x = xStart; x <= xEnd; x++) {
      setCell(cells, width, x, z, {
        biome: 'road',
        height: 0.35,
        passable: true,
        buildable: false,
        oreAmount: 0,
        gemAmount: 0,
      });
    }
  }

  const worldCenterX = ((xStart + xEnd + 1) * 0.5) * tileSize;
  const worldCenterZ = (bridgeZ + 0.5) * tileSize;
  const spanWorld = (xEnd - xStart + 1) * tileSize;
  const widthWorld = (widthHalfTiles * 2 + 1) * tileSize;

  props.push({
    id: bridgeId,
    kind: 'bridge',
    position: { x: worldCenterX, y: 0.35, z: worldCenterZ },
    rotationY: 0,
    scale: 1.0,
    size: { x: spanWorld, y: 1.2, z: widthWorld },
  });

  // Glowing tactical lamps at all 4 bridgeheads for dramatic water reflections
  const lampOffsets: Array<[number, number]> = [
    [xStart - 0.3, bridgeZ - widthHalfTiles - 0.6],
    [xStart - 0.3, bridgeZ + widthHalfTiles + 1.6],
    [xEnd + 1.3, bridgeZ - widthHalfTiles - 0.6],
    [xEnd + 1.3, bridgeZ + widthHalfTiles + 1.6],
  ];
  lampOffsets.forEach(([lx, lz], i) => {
    props.push({
      id: `${bridgeId}_lamp_${i}`,
      kind: 'lamp',
      position: { x: lx * tileSize, y: 0.25, z: lz * tileSize },
      rotationY: i < 2 ? 0 : Math.PI,
      scale: 1.0,
    });
  });
}

function scatterScenicProps(
  cells: TerrainCell[],
  props: MapProp[],
  width: number,
  height: number,
  tileSize: number,
  rng: () => number,
  protectedCenters: Array<{ x: number; z: number; radius: number }>
): void {
  let propIdx = 0;

  const isProtected = (tx: number, tz: number): boolean =>
    protectedCenters.some((p) => Math.hypot(tx - p.x, tz - p.z) < p.radius);

  for (let z = 2; z < height - 2; z++) {
    for (let x = 2; x < width - 2; x++) {
      const cell = cells[z * width + x];
      if (cell.biome === 'water' || cell.biome === 'road' || cell.biome === 'concrete') continue;
      if (cell.oreAmount > 0 || cell.gemAmount > 0) continue;
      if (isProtected(x, z)) continue;

      const worldX = (x + 0.3 + rng() * 0.4) * tileSize;
      const worldZ = (z + 0.3 + rng() * 0.4) * tileSize;

      if (cell.biome === 'cliff') {
        if (rng() < 0.085) {
          props.push({
            id: `rock_${propIdx++}`,
            kind: 'rock',
            position: { x: worldX, y: cell.height, z: worldZ },
            rotationY: rng() * Math.PI * 2,
            scale: 0.8 + rng() * 0.85,
          });
        }
        continue;
      }

      if (cell.biome === 'grass') {
        // Clustered pine forests using noise
        const forestDensity = fbm2D(x * 0.14, z * 0.14, 3, 2.0, 0.5, 613);
        if (forestDensity > 0.62 && rng() < 0.32) {
          const kind = rng() < 0.78 ? 'pine' : 'tree';
          props.push({
            id: `${kind}_${propIdx++}`,
            kind,
            position: { x: worldX, y: cell.height, z: worldZ },
            rotationY: rng() * Math.PI * 2,
            scale: 0.85 + rng() * 0.55,
          });
          // Trees mark cell non-buildable to keep bases clean, while infantry/tanks can skirt around
          cell.buildable = false;
        } else if (rng() < 0.0045) {
          props.push({
            id: `ruin_${propIdx++}`,
            kind: 'ruin',
            position: { x: worldX, y: cell.height, z: worldZ },
            rotationY: Math.floor(rng() * 4) * (Math.PI * 0.5),
            scale: 0.9 + rng() * 0.3,
          });
          cell.buildable = false;
        } else if (rng() < 0.003) {
          props.push({
            id: `crate_${propIdx++}`,
            kind: 'crate',
            position: { x: worldX, y: cell.height, z: worldZ },
            rotationY: rng() * Math.PI * 2,
            scale: 1.0,
          });
        }
      }
    }
  }
}

// ============================================================================
// 1. Symmetrical Skirmish Battlefield ("Twin Rivers Divide")
// ============================================================================

export function generateSkirmishMap(seed = 2026): MapData {
  const width = DEFAULT_MAP_WIDTH;
  const height = DEFAULT_MAP_HEIGHT;
  const tileSize = DEFAULT_TILE_SIZE;
  const waterLevel = DEFAULT_WATER_LEVEL;
  const rng = createSeededRandom(seed);

  const cells: TerrainCell[] = new Array(width * height);
  const props: MapProp[] = [];

  // River centerline x(z) with gentle S-curve symmetrical around (32, 32)
  const riverCenterAt = (z: number): number => {
    const zn = (z - height * 0.5) / (height * 0.5); // -1..1
    return width * 0.5 + Math.sin(zn * Math.PI * 1.15) * 4.2;
  };

  for (let z = 0; z < height; z++) {
    const rcx = riverCenterAt(z);
    for (let x = 0; x < width; x++) {
      // Symmetrized noise so both sides have balanced terrain
      const sx = Math.min(x, width - 1 - x);
      const sz = Math.min(z, height - 1 - z);
      const elevation = fbm2D(sx * 0.07, sz * 0.07, 4, 2.0, 0.5, seed + 17);
      const ridge = ridgedNoise2D(sx * 0.09, sz * 0.09, 3, seed + 89);

      const distRiver = Math.abs(x - rcx);
      let biome: TerrainBiome = 'grass';
      let h = 0.1 + elevation * 0.35;
      let passable = true;
      let buildable = true;

      if (distRiver < 2.8) {
        biome = 'water';
        h = -1.25 + (distRiver / 2.8) * 0.35;
        passable = false;
        buildable = false;
      } else if (distRiver < 4.2) {
        biome = 'sand';
        h = 0.02 + ((distRiver - 2.8) / 1.4) * 0.16;
        passable = true;
        buildable = false;
      } else {
        // Perimeter mountain ridges & tactical flank outcrops
        const edgeDist = Math.min(x, z, width - 1 - x, height - 1 - z);
        if (edgeDist < 2 || (edgeDist < 5 && ridge > 0.56)) {
          biome = 'cliff';
          h = 1.9 + ridge * 1.6;
          passable = false;
          buildable = false;
        }
      }

      cells[z * width + x] = {
        x,
        z,
        height: h,
        biome,
        oreAmount: 0,
        gemAmount: 0,
        passable,
        buildable,
      };
    }
  }

  // Symmetrical tactical cliff islands flanking north-center and south-center
  const cliffPatches: Array<[number, number, number]> = [
    [21, 17, 2.6],
    [42, 46, 2.6],
    [20, 40, 2.2],
    [43, 23, 2.2],
  ];
  for (const [cx, cz, rad] of cliffPatches) {
    for (let dz = -3; dz <= 3; dz++) {
      for (let dx = -3; dx <= 3; dx++) {
        const d = Math.hypot(dx, dz);
        if (d <= rad) {
          const tx = cx + dx;
          const tz = cz + dz;
          setCell(cells, width, tx, tz, {
            biome: 'cliff',
            height: 2.1 + (1.0 - d / rad) * 1.3,
            passable: false,
            buildable: false,
          });
        }
      }
    }
  }

  // Allied Base Plateau (South-West) & Soviet Base Plateau (North-East)
  const alliedSpawnTile = { x: 11, z: 50 };
  const sovietSpawnTile = { x: 52, z: 13 };

  // Generous flat buildable zones around both spawns
  paintRect(cells, width, height, 4, 41, 21, 59, {
    biome: 'grass',
    height: 0.25,
    passable: true,
    buildable: true,
  });
  paintRect(cells, width, height, 7, 45, 16, 55, {
    biome: 'concrete',
    height: 0.25,
    passable: true,
    buildable: true,
  });

  paintRect(cells, width, height, 42, 4, 59, 22, {
    biome: 'grass',
    height: 0.25,
    passable: true,
    buildable: true,
  });
  paintRect(cells, width, height, 47, 8, 56, 18, {
    biome: 'concrete',
    height: 0.25,
    passable: true,
    buildable: true,
  });

  // Three iconic steel bridges across the river (North, Center, South)
  const bridgeZs = [14, 32, 49];
  bridgeZs.forEach((bz, idx) => {
    const rcx = riverCenterAt(bz);
    buildBridge(cells, props, width, tileSize, `skirmish_bridge_${idx}`, rcx, bz, 4, 1);
  });

  // Urban asphalt highway connecting both bases to the 3 river crossings
  // Allied base -> South bridge & Central bridge
  carveRoadSegment(cells, width, height, 16, 50, Math.round(riverCenterAt(49)) - 4, 49, 1);
  carveRoadSegment(cells, width, height, 15, 45, 22, 32, 1);
  carveRoadSegment(cells, width, height, 22, 32, Math.round(riverCenterAt(32)) - 4, 32, 1);
  // Soviet base -> North bridge & Central bridge
  carveRoadSegment(cells, width, height, 47, 13, Math.round(riverCenterAt(14)) + 4, 14, 1);
  carveRoadSegment(cells, width, height, 48, 18, 41, 32, 1);
  carveRoadSegment(cells, width, height, 41, 32, Math.round(riverCenterAt(32)) + 4, 32, 1);
  // North-South connecting roads on both banks
  carveRoadSegment(cells, width, height, 22, 32, 20, 14, 1);
  carveRoadSegment(cells, width, height, 20, 14, Math.round(riverCenterAt(14)) - 4, 14, 1);
  carveRoadSegment(cells, width, height, 41, 32, 43, 49, 1);
  carveRoadSegment(cells, width, height, 43, 49, Math.round(riverCenterAt(49)) + 4, 49, 1);

  // Starter Golden Ore fields right near each base (easy harvester access)
  paintOrePatch(cells, width, height, 11, 36, 4.2, false, rng);
  paintOrePatch(cells, width, height, 52, 27, 4.2, false, rng);

  // Expansion Golden Ore fields in opposing corners
  paintOrePatch(cells, width, height, 11, 12, 4.5, false, rng);
  paintOrePatch(cells, width, height, 52, 51, 4.5, false, rng);

  // Contested High-Value Violet Gem Crystal fields overlooking the central riverbanks!
  paintOrePatch(cells, width, height, 25, 26, 2.8, true, rng);
  paintOrePatch(cells, width, height, 38, 37, 2.8, true, rng);

  // Scatter pine forests, rocks, ruins, and supply crates cleanly outside base/road corridors
  scatterScenicProps(cells, props, width, height, tileSize, rng, [
    { x: alliedSpawnTile.x, z: alliedSpawnTile.z, radius: 13 },
    { x: sovietSpawnTile.x, z: sovietSpawnTile.z, radius: 13 },
    { x: 11, z: 36, radius: 6 },
    { x: 52, z: 27, radius: 6 },
    { x: 32, z: 32, radius: 7 },
  ]);

  return {
    id: `skirmish_${seed}`,
    name: 'Twin Rivers Divide',
    width,
    height,
    tileSize,
    cells,
    waterLevel,
    props,
    spawnPoints: {
      allies: {
        x: (alliedSpawnTile.x + 0.5) * tileSize,
        z: (alliedSpawnTile.z + 0.5) * tileSize,
      },
      soviet: {
        x: (sovietSpawnTile.x + 0.5) * tileSize,
        z: (sovietSpawnTile.z + 0.5) * tileSize,
      },
    },
  };
}

// ============================================================================
// 2. Dramatic 4K RTX Battle Showcase Arena ("Prism & Tesla Strait")
// ============================================================================

export function generateShowcaseMap(seed = 4090): MapData {
  const width = DEFAULT_MAP_WIDTH;
  const height = DEFAULT_MAP_HEIGHT;
  const tileSize = DEFAULT_TILE_SIZE;
  const waterLevel = DEFAULT_WATER_LEVEL;
  const rng = createSeededRandom(seed);

  const cells: TerrainCell[] = new Array(width * height);
  const props: MapProp[] = [];

  // Mirror-reflective river flowing straight through the center with a graceful bend
  const riverCenterAt = (z: number): number => {
    const zn = (z - height * 0.5) / (height * 0.5);
    return width * 0.5 + Math.sin(zn * Math.PI * 0.85) * 2.1;
  };

  for (let z = 0; z < height; z++) {
    const rcx = riverCenterAt(z);
    for (let x = 0; x < width; x++) {
      const elevation = fbm2D(x * 0.08, z * 0.08, 4, 2.0, 0.5, seed + 31);
      const ridge = ridgedNoise2D(x * 0.1, z * 0.1, 3, seed + 73);
      const distRiver = Math.abs(x - rcx);

      let biome: TerrainBiome = 'grass';
      let h = 0.14 + elevation * 0.28;
      let passable = true;
      let buildable = true;

      if (distRiver < 3.4) {
        biome = 'water';
        h = -1.35 + (distRiver / 3.4) * 0.35;
        passable = false;
        buildable = false;
      } else if (distRiver < 4.7) {
        biome = 'sand';
        h = 0.04 + ((distRiver - 3.4) / 1.3) * 0.18;
        passable = true;
        buildable = false;
      } else {
        const edgeDist = Math.min(x, z, width - 1 - x, height - 1 - z);
        if (edgeDist < 3 || (edgeDist < 6 && ridge > 0.52)) {
          biome = 'cliff';
          h = 2.0 + ridge * 1.7;
          passable = false;
          buildable = false;
        }
      }

      cells[z * width + x] = {
        x,
        z,
        height: h,
        biome,
        oreAmount: 0,
        gemAmount: 0,
        passable,
        buildable,
      };
    }
  }

  // Allied West Bank Command Terrace (facing directly across the river!)
  paintRect(cells, width, height, 10, 18, 26, 46, {
    biome: 'grass',
    height: 0.25,
    passable: true,
    buildable: true,
  });
  paintRect(cells, width, height, 13, 24, 24, 40, {
    biome: 'concrete',
    height: 0.25,
    passable: true,
    buildable: true,
  });

  // Soviet East Bank Command Terrace (mirror facing West!)
  paintRect(cells, width, height, 37, 18, 53, 46, {
    biome: 'grass',
    height: 0.25,
    passable: true,
    buildable: true,
  });
  paintRect(cells, width, height, 39, 24, 50, 40, {
    biome: 'concrete',
    height: 0.25,
    passable: true,
    buildable: true,
  });

  // Scorched artillery craters in the central waterfront duel zone
  const scorchPoints: Array<[number, number]> = [
    [25, 29],
    [26, 35],
    [38, 28],
    [37, 36],
  ];
  for (const [sx, sz] of scorchPoints) {
    setCell(cells, width, sx, sz, { biome: 'scorched', height: 0.18 });
  }

  // Three dramatic steel bridges: Central Hero Bridge + North & South flanking bridges
  const bridgeZs = [18, 32, 46];
  bridgeZs.forEach((bz, idx) => {
    const rcx = riverCenterAt(bz);
    buildBridge(cells, props, width, tileSize, `showcase_bridge_${idx}`, rcx, bz, 5, 1);
  });

  // Main East-West boulevard straight across the hero bridge connecting both bases
  carveRoadSegment(cells, width, height, 14, 32, Math.round(riverCenterAt(32)) - 5, 32, 1);
  carveRoadSegment(cells, width, height, Math.round(riverCenterAt(32)) + 5, 32, 49, 32, 1);
  // North & South flanking approaches
  carveRoadSegment(cells, width, height, 20, 24, 20, 18, 1);
  carveRoadSegment(cells, width, height, 20, 18, Math.round(riverCenterAt(18)) - 5, 18, 1);
  carveRoadSegment(cells, width, height, 43, 24, 43, 18, 1);
  carveRoadSegment(cells, width, height, 43, 18, Math.round(riverCenterAt(18)) + 5, 18, 1);
  carveRoadSegment(cells, width, height, 20, 40, 20, 46, 1);
  carveRoadSegment(cells, width, height, 20, 46, Math.round(riverCenterAt(46)) - 5, 46, 1);
  carveRoadSegment(cells, width, height, 43, 40, 43, 46, 1);
  carveRoadSegment(cells, width, height, 43, 46, Math.round(riverCenterAt(46)) + 5, 46, 1);

  // Glowing Golden Ore fields right behind both bases + waterfront Violet Gem fields for RTGI!
  paintOrePatch(cells, width, height, 15, 13, 3.6, false, rng);
  paintOrePatch(cells, width, height, 48, 13, 3.6, false, rng);
  paintOrePatch(cells, width, height, 15, 51, 3.6, false, rng);
  paintOrePatch(cells, width, height, 48, 51, 3.6, false, rng);

  // Radiant Violet Gem crystal clusters right near the riverbanks for vivid purple water reflections
  paintOrePatch(cells, width, height, 25, 22, 2.4, true, rng);
  paintOrePatch(cells, width, height, 38, 42, 2.4, true, rng);

  // Scatter scenic pine forests, rocks, ruins, and supply crates framing the arena
  scatterScenicProps(cells, props, width, height, tileSize, rng, [
    { x: 18, z: 32, radius: 13 },
    { x: 45, z: 32, radius: 13 },
    { x: 32, z: 32, radius: 9 },
  ]);

  return {
    id: `showcase_${seed}`,
    name: 'Prism & Tesla Strait (4K RTX Showcase)',
    width,
    height,
    tileSize,
    cells,
    waterLevel,
    props,
    spawnPoints: {
      allies: { x: 18.5 * tileSize, z: 32.5 * tileSize },
      soviet: { x: 45.5 * tileSize, z: 32.5 * tileSize },
    },
  };
}
