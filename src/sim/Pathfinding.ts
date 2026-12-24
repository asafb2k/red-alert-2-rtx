// ============================================================================
// Red Alert 2: RTX — Grid A* Pathfinding, Smoothing & Steering
// Fast deterministic navigation for ground vehicles, infantry, and aircraft.
// ============================================================================

import type {
  BuildingState,
  MapData,
  TerrainCell,
  UnitState,
  Vec2,
  Vec3,
} from '../shared/types';
import { UNITS } from '../shared/catalog';

export function clamp(v: number, min: number, max: number): number {
  return v < min ? min : v > max ? max : v;
}

export function normalizeAngle(angle: number): number {
  let a = angle;
  while (a > Math.PI) a -= Math.PI * 2;
  while (a < -Math.PI) a += Math.PI * 2;
  return a;
}

export function rotateTowards(current: number, target: number, maxDelta: number): number {
  const diff = normalizeAngle(target - current);
  if (Math.abs(diff) <= maxDelta) return target;
  return normalizeAngle(current + Math.sign(diff) * maxDelta);
}

export function dist2DSq(ax: number, az: number, bx: number, bz: number): number {
  const dx = bx - ax;
  const dz = bz - az;
  return dx * dx + dz * dz;
}

export function dist2D(ax: number, az: number, bx: number, bz: number): number {
  return Math.hypot(bx - ax, bz - az);
}

export function getCell(map: MapData, tx: number, tz: number): TerrainCell | null {
  if (tx < 0 || tz < 0 || tx >= map.width || tz >= map.height) return null;
  return map.cells[tz * map.width + tx] ?? null;
}

export function tileToWorld(map: MapData, tx: number, tz: number): Vec2 {
  return {
    x: (tx + 0.5) * map.tileSize,
    z: (tz + 0.5) * map.tileSize,
  };
}

export function worldToTile(map: MapData, x: number, z: number): { tx: number; tz: number } {
  const tx = clamp(Math.floor(x / map.tileSize), 0, map.width - 1);
  const tz = clamp(Math.floor(z / map.tileSize), 0, map.height - 1);
  return { tx, tz };
}

export function buildingCenterWorld(
  map: MapData,
  tileX: number,
  tileZ: number,
  footprint: [number, number]
): Vec3 {
  const x = (tileX + footprint[0] * 0.5) * map.tileSize;
  const z = (tileZ + footprint[1] * 0.5) * map.tileSize;
  const y = getTerrainHeight(map, x, z);
  return { x, y, z };
}

/**
 * Smooth bilinear terrain height sampling.
 */
export function getTerrainHeight(map: MapData, x: number, z: number): number {
  const fx = clamp(x / map.tileSize - 0.5, 0, map.width - 1);
  const fz = clamp(z / map.tileSize - 0.5, 0, map.height - 1);
  const x0 = Math.floor(fx);
  const z0 = Math.floor(fz);
  const x1 = Math.min(x0 + 1, map.width - 1);
  const z1 = Math.min(z0 + 1, map.height - 1);
  const tx = fx - x0;
  const tz = fz - z0;

  const h00 = map.cells[z0 * map.width + x0]?.height ?? 0;
  const h10 = map.cells[z0 * map.width + x1]?.height ?? h00;
  const h01 = map.cells[z1 * map.width + x0]?.height ?? h00;
  const h11 = map.cells[z1 * map.width + x1]?.height ?? h00;

  const h0 = h00 * (1 - tx) + h10 * tx;
  const h1 = h01 * (1 - tx) + h11 * tx;
  return h0 * (1 - tz) + h1 * tz;
}

/**
 * Builds a flat occupancy grid where 1 indicates a tile occupied by a building.
 */
export function buildOccupancyGrid(map: MapData, buildings: BuildingState[]): Uint8Array {
  const grid = new Uint8Array(map.width * map.height);
  for (let i = 0; i < buildings.length; i++) {
    const b = buildings[i];
    const [fw, fh] = b.footprint;
    for (let dz = 0; dz < fh; dz++) {
      const tz = b.tileZ + dz;
      if (tz < 0 || tz >= map.height) continue;
      const rowOffset = tz * map.width;
      for (let dx = 0; dx < fw; dx++) {
        const tx = b.tileX + dx;
        if (tx < 0 || tx >= map.width) continue;
        grid[rowOffset + tx] = 1;
      }
    }
  }
  return grid;
}

export function isTilePassable(
  map: MapData,
  tx: number,
  tz: number,
  occupancy?: Uint8Array
): boolean {
  if (tx < 0 || tz < 0 || tx >= map.width || tz >= map.height) return false;
  const idx = tz * map.width + tx;
  const cell = map.cells[idx];
  if (!cell || !cell.passable) return false;
  if (occupancy && occupancy[idx] !== 0) return false;
  return true;
}

/**
 * Spiral search for the closest passable tile around (tx, tz).
 */
export function findNearestPassableTile(
  map: MapData,
  tx: number,
  tz: number,
  occupancy?: Uint8Array,
  maxRadius = 10
): { tx: number; tz: number } | null {
  const cx = clamp(tx, 0, map.width - 1);
  const cz = clamp(tz, 0, map.height - 1);
  if (isTilePassable(map, cx, cz, occupancy)) return { tx: cx, tz: cz };

  let best: { tx: number; tz: number } | null = null;
  let bestDistSq = Infinity;

  for (let r = 1; r <= maxRadius; r++) {
    for (let dz = -r; dz <= r; dz++) {
      for (let dx = -r; dx <= r; dx++) {
        if (Math.abs(dx) !== r && Math.abs(dz) !== r) continue;
        const nx = cx + dx;
        const nz = cz + dz;
        if (!isTilePassable(map, nx, nz, occupancy)) continue;
        const dSq = dx * dx + dz * dz;
        if (dSq < bestDistSq) {
          bestDistSq = dSq;
          best = { tx: nx, tz: nz };
        }
      }
    }
    if (best) return best;
  }
  return null;
}

// ============================================================================
// Binary Min-Heap for Fast A* Search
// ============================================================================

class MinHeap {
  private nodes: number[] = [];
  private scores: number[] = [];

  get size(): number {
    return this.nodes.length;
  }

  push(node: number, score: number): void {
    this.nodes.push(node);
    this.scores.push(score);
    this.bubbleUp(this.nodes.length - 1);
  }

  pop(): number {
    const top = this.nodes[0];
    const lastNode = this.nodes.pop()!;
    const lastScore = this.scores.pop()!;
    if (this.nodes.length > 0) {
      this.nodes[0] = lastNode;
      this.scores[0] = lastScore;
      this.sinkDown(0);
    }
    return top;
  }

  private bubbleUp(idx: number): void {
    while (idx > 0) {
      const parent = (idx - 1) >> 1;
      if (this.scores[idx] >= this.scores[parent]) break;
      this.swap(idx, parent);
      idx = parent;
    }
  }

  private sinkDown(idx: number): void {
    const len = this.nodes.length;
    while (true) {
      const left = idx * 2 + 1;
      const right = left + 1;
      let smallest = idx;
      if (left < len && this.scores[left] < this.scores[smallest]) smallest = left;
      if (right < len && this.scores[right] < this.scores[smallest]) smallest = right;
      if (smallest === idx) break;
      this.swap(idx, smallest);
      idx = smallest;
    }
  }

  private swap(a: number, b: number): void {
    const tn = this.nodes[a];
    this.nodes[a] = this.nodes[b];
    this.nodes[b] = tn;
    const ts = this.scores[a];
    this.scores[a] = this.scores[b];
    this.scores[b] = ts;
  }
}

const NEIGHBORS: ReadonlyArray<[number, number, number]> = [
  [1, 0, 1.0],
  [-1, 0, 1.0],
  [0, 1, 1.0],
  [0, -1, 1.0],
  [1, 1, Math.SQRT2],
  [1, -1, Math.SQRT2],
  [-1, 1, Math.SQRT2],
  [-1, -1, Math.SQRT2],
];

/**
 * Supercover grid line-of-sight check used to smooth A* waypoints.
 */
function hasGridLineOfSight(
  map: MapData,
  x0: number,
  z0: number,
  x1: number,
  z1: number,
  occupancy?: Uint8Array
): boolean {
  const dx = x1 - x0;
  const dz = z1 - z0;
  const steps = Math.max(Math.abs(dx), Math.abs(dz)) * 2;
  if (steps === 0) return true;

  for (let i = 1; i < steps; i++) {
    const t = i / steps;
    const fx = x0 + dx * t;
    const fz = z0 + dz * t;
    const tx = Math.round(fx);
    const tz = Math.round(fz);
    if (!isTilePassable(map, tx, tz, occupancy)) return false;
  }
  return true;
}

function smoothTilePath(
  map: MapData,
  tiles: Array<{ tx: number; tz: number }>,
  occupancy?: Uint8Array
): Array<{ tx: number; tz: number }> {
  if (tiles.length <= 2) return tiles;
  const smoothed: Array<{ tx: number; tz: number }> = [tiles[0]];
  let anchor = 0;

  while (anchor < tiles.length - 1) {
    let farthest = anchor + 1;
    for (let test = tiles.length - 1; test > anchor + 1; test--) {
      if (
        hasGridLineOfSight(
          map,
          tiles[anchor].tx,
          tiles[anchor].tz,
          tiles[test].tx,
          tiles[test].tz,
          occupancy
        )
      ) {
        farthest = test;
        break;
      }
    }
    smoothed.push(tiles[farthest]);
    anchor = farthest;
  }

  return smoothed;
}

/**
 * Computes a smooth world-space path from start to goal.
 * Air units fly directly; ground units run 8-directional A* with corner-cut protection.
 */
export function findPath(
  map: MapData,
  start: Vec2,
  goal: Vec2,
  occupancy?: Uint8Array,
  isAir = false,
  maxExpanded = 4096
): Vec2[] {
  const worldMaxX = map.width * map.tileSize - map.tileSize * 0.5;
  const worldMaxZ = map.height * map.tileSize - map.tileSize * 0.5;
  const clampedGoal: Vec2 = {
    x: clamp(goal.x, map.tileSize * 0.5, worldMaxX),
    z: clamp(goal.z, map.tileSize * 0.5, worldMaxZ),
  };

  if (isAir) {
    return [clampedGoal];
  }

  const rawStart = worldToTile(map, start.x, start.z);
  const rawGoal = worldToTile(map, clampedGoal.x, clampedGoal.z);

  const startTile = isTilePassable(map, rawStart.tx, rawStart.tz, occupancy)
    ? rawStart
    : findNearestPassableTile(map, rawStart.tx, rawStart.tz, occupancy, 8);
  const goalTile = isTilePassable(map, rawGoal.tx, rawGoal.tz, occupancy)
    ? rawGoal
    : findNearestPassableTile(map, rawGoal.tx, rawGoal.tz, occupancy, 12);

  if (!startTile || !goalTile) {
    return [];
  }

  if (startTile.tx === goalTile.tx && startTile.tz === goalTile.tz) {
    return [tileToWorld(map, goalTile.tx, goalTile.tz)];
  }

  const w = map.width;
  const h = map.height;
  const total = w * h;
  const startIdx = startTile.tz * w + startTile.tx;
  const goalIdx = goalTile.tz * w + goalTile.tx;

  const gScore = new Float32Array(total);
  gScore.fill(Infinity);
  const cameFrom = new Int32Array(total);
  cameFrom.fill(-1);
  const closed = new Uint8Array(total);

  const heuristic = (tx: number, tz: number): number => {
    const adx = Math.abs(goalTile.tx - tx);
    const adz = Math.abs(goalTile.tz - tz);
    // Octile distance
    return Math.max(adx, adz) + (Math.SQRT2 - 1) * Math.min(adx, adz);
  };

  const open = new MinHeap();
  gScore[startIdx] = 0;
  open.push(startIdx, heuristic(startTile.tx, startTile.tz));

  let bestNode = startIdx;
  let bestH = heuristic(startTile.tx, startTile.tz);
  let expanded = 0;

  while (open.size > 0 && expanded < maxExpanded) {
    const current = open.pop();
    if (closed[current]) continue;
    closed[current] = 1;
    expanded++;

    if (current === goalIdx) {
      bestNode = goalIdx;
      break;
    }

    const cx = current % w;
    const cz = (current - cx) / w;
    const curH = heuristic(cx, cz);
    if (curH < bestH) {
      bestH = curH;
      bestNode = current;
    }

    const curG = gScore[current];

    for (let i = 0; i < NEIGHBORS.length; i++) {
      const [dx, dz, stepCost] = NEIGHBORS[i];
      const nx = cx + dx;
      const nz = cz + dz;
      if (nx < 0 || nz < 0 || nx >= w || nz >= h) continue;
      if (!isTilePassable(map, nx, nz, occupancy)) continue;

      // Prevent diagonal corner-cutting through impassable corners
      if (dx !== 0 && dz !== 0) {
        if (
          !isTilePassable(map, cx + dx, cz, occupancy) ||
          !isTilePassable(map, cx, cz + dz, occupancy)
        ) {
          continue;
        }
      }

      const nIdx = nz * w + nx;
      if (closed[nIdx]) continue;

      // Slight terrain cost preference for roads & concrete
      const cell = map.cells[nIdx];
      const terrainMul = cell.biome === 'road' || cell.biome === 'concrete' ? 0.92 : 1.0;
      const tentativeG = curG + stepCost * terrainMul;

      if (tentativeG < gScore[nIdx]) {
        cameFrom[nIdx] = current;
        gScore[nIdx] = tentativeG;
        open.push(nIdx, tentativeG + heuristic(nx, nz) * 1.001);
      }
    }
  }

  // Reconstruct tile path to goal (or closest reachable node)
  const rawPath: Array<{ tx: number; tz: number }> = [];
  let cursor = bestNode;
  while (cursor !== -1 && cursor !== startIdx) {
    const tx = cursor % w;
    const tz = (cursor - tx) / w;
    rawPath.push({ tx, tz });
    cursor = cameFrom[cursor];
  }
  rawPath.push(startTile);
  rawPath.reverse();

  if (rawPath.length <= 1) {
    return [];
  }

  const smoothed = smoothTilePath(map, rawPath, occupancy);
  const worldPath: Vec2[] = [];
  for (let i = 1; i < smoothed.length; i++) {
    worldPath.push(tileToWorld(map, smoothed[i].tx, smoothed[i].tz));
  }

  // Snap exact final destination if goal tile was passable & reached
  if (bestNode === goalIdx && isTilePassable(map, rawGoal.tx, rawGoal.tz, occupancy)) {
    worldPath[worldPath.length - 1] = clampedGoal;
  }

  return worldPath;
}

/**
 * Advances a unit along its path with smooth turning, local separation,
 * and terrain height alignment. Returns true when its current path finishes.
 */
export function stepUnitMovement(
  unit: UnitState,
  allUnits: UnitState[],
  map: MapData,
  occupancy: Uint8Array,
  dt: number
): boolean {
  const def = UNITS[unit.type];
  const worldMaxX = map.width * map.tileSize - map.tileSize * 0.5;
  const worldMaxZ = map.height * map.tileSize - map.tileSize * 0.5;

  // Deployed units (e.g. fortified GI) stay stationary
  if (unit.deployed) {
    unit.velocity.x = 0;
    unit.velocity.y = 0;
    unit.velocity.z = 0;
    return false;
  }

  let desiredVx = 0;
  let desiredVz = 0;
  let reachedPath = false;

  if (unit.path.length > 0) {
    const wp = unit.path[0];
    const dx = wp.x - unit.position.x;
    const dz = wp.z - unit.position.z;
    const dist = Math.hypot(dx, dz);
    const arriveRadius = unit.path.length > 1 ? Math.max(0.7, def.radius * 0.9) : Math.max(0.45, def.radius * 0.6);

    if (dist <= arriveRadius) {
      unit.path.shift();
      if (unit.path.length === 0) {
        reachedPath = true;
      }
    } else {
      const targetAngle = Math.atan2(dx, dz);
      unit.rotationY = rotateTowards(unit.rotationY, targetAngle, def.turnRate * dt);
      const angleDiff = Math.abs(normalizeAngle(targetAngle - unit.rotationY));
      // Vehicles slow slightly on sharp turns; infantry & air turn responsively
      const turnFactor = def.category === 'infantry' ? 1.0 : clamp(1.15 - angleDiff * 0.45, 0.35, 1.0);
      const moveSpeed = def.speed * turnFactor;
      desiredVx = (dx / dist) * moveSpeed;
      desiredVz = (dz / dist) * moveSpeed;
    }
  }

  // Local unit separation (soft repulsion within same altitude layer)
  let sepX = 0;
  let sepZ = 0;
  const minPad = unit.isAir ? 1.4 : 0.45;
  for (let i = 0; i < allUnits.length; i++) {
    const other = allUnits[i];
    if (other.id === unit.id || other.isAir !== unit.isAir) continue;
    const otherDef = UNITS[other.type];
    const minDist = def.radius + otherDef.radius + minPad;
    const ox = unit.position.x - other.position.x;
    const oz = unit.position.z - other.position.z;
    const dSq = ox * ox + oz * oz;
    if (dSq > 0.0001 && dSq < minDist * minDist) {
      const d = Math.sqrt(dSq);
      const strength = ((minDist - d) / minDist) * (unit.isAir ? 3.2 : 2.6);
      sepX += (ox / d) * strength;
      sepZ += (oz / d) * strength;
    } else if (dSq <= 0.0001) {
      // Deterministic tie-breaker so identically positioned units split cleanly
      const angle = ((unit.id * 2.399963) % (Math.PI * 2));
      sepX += Math.cos(angle) * 1.2;
      sepZ += Math.sin(angle) * 1.2;
    }
  }

  // Combine desired velocity + separation
  let vx = desiredVx + sepX;
  let vz = desiredVz + sepZ;
  const speedSq = vx * vx + vz * vz;
  const maxSpeed = def.speed * 1.15;
  if (speedSq > maxSpeed * maxSpeed) {
    const scale = maxSpeed / Math.sqrt(speedSq);
    vx *= scale;
    vz *= scale;
  }

  const nextX = clamp(unit.position.x + vx * dt, map.tileSize * 0.5, worldMaxX);
  const nextZ = clamp(unit.position.z + vz * dt, map.tileSize * 0.5, worldMaxZ);

  if (unit.isAir) {
    unit.position.x = nextX;
    unit.position.z = nextZ;
    const groundY = Math.max(map.waterLevel, getTerrainHeight(map, nextX, nextZ));
    unit.position.y = groundY + unit.altitude;
    unit.velocity.x = vx;
    unit.velocity.y = 0;
    unit.velocity.z = vz;
  } else {
    const nextTile = worldToTile(map, nextX, nextZ);
    const curTile = worldToTile(map, unit.position.x, unit.position.z);
    if (
      isTilePassable(map, nextTile.tx, nextTile.tz, occupancy) ||
      !isTilePassable(map, curTile.tx, curTile.tz, occupancy)
    ) {
      unit.position.x = nextX;
      unit.position.z = nextZ;
      unit.velocity.x = vx;
      unit.velocity.z = vz;
    } else {
      // Slide along passable axis
      const tryX = worldToTile(map, nextX, unit.position.z);
      const tryZ = worldToTile(map, unit.position.x, nextZ);
      if (isTilePassable(map, tryX.tx, tryX.tz, occupancy)) {
        unit.position.x = nextX;
        unit.velocity.x = vx;
        unit.velocity.z = 0;
      } else if (isTilePassable(map, tryZ.tx, tryZ.tz, occupancy)) {
        unit.position.z = nextZ;
        unit.velocity.x = 0;
        unit.velocity.z = vz;
      } else {
        unit.velocity.x = 0;
        unit.velocity.z = 0;
      }
    }
    const groundY = getTerrainHeight(map, unit.position.x, unit.position.z);
    unit.position.y = groundY;
    unit.velocity.y = 0;
  }

  // If unit isn't actively targeting an enemy, align turret smoothly toward facing
  if (unit.targetId === null) {
    unit.turretRotationY = rotateTowards(unit.turretRotationY, unit.rotationY, def.turnRate * 0.85 * dt);
  }

  return reachedPath;
}
