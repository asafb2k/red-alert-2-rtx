// ============================================================================
// Red Alert 2: RTX — Combat Engine, Prism Chaining, Tesla Arcs, Superweapons
// & Real-Time Dynamic Ray-Tracing Light Emitter
// ============================================================================

import type {
  AudioEvent,
  BeamEffect,
  BuildingState,
  DynamicLight,
  EntityId,
  ExplosionEffect,
  Faction,
  MapData,
  PlayerState,
  ProjectileState,
  SuperweaponId,
  UnitState,
  Vec2,
  Vec3,
} from '../shared/types';
import { BUILDINGS, SUPERWEAPONS, UNITS, type WeaponDef } from '../shared/catalog';
import {
  clamp,
  dist2D,
  dist2DSq,
  getCell,
  getTerrainHeight,
  rotateTowards,
  worldToTile,
} from './Pathfinding';

/** Deterministic Mulberry32 PRNG */
export class SeededRNG {
  private state: number;

  constructor(seed = 1337) {
    this.state = seed >>> 0;
  }

  next(): number {
    let t = (this.state += 0x6d2b79f5);
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  }

  range(min: number, max: number): number {
    return min + this.next() * (max - min);
  }
}

export interface CombatContext {
  time: number;
  map: MapData;
  players: Record<Faction, PlayerState>;
  units: UnitState[];
  buildings: BuildingState[];
  projectiles: ProjectileState[];
  beams: BeamEffect[];
  explosions: ExplosionEffect[];
  rng: SeededRNG;
  nextId: () => EntityId;
  emitAudio: (event: AudioEvent) => void;
  onBuildingDestroyed: (building: BuildingState) => void;
}

export interface VeterancyBonuses {
  damage: number;
  fireRate: number;
  maxHp: number;
  regenPerSec: number;
}

export function getVeterancyBonuses(level: 0 | 1 | 2): VeterancyBonuses {
  if (level === 2) {
    return { damage: 1.55, fireRate: 1.3, maxHp: 1.3, regenPerSec: 8.0 };
  }
  if (level === 1) {
    return { damage: 1.25, fireRate: 1.15, maxHp: 1.15, regenPerSec: 2.5 };
  }
  return { damage: 1.0, fireRate: 1.0, maxHp: 1.0, regenPerSec: 0 };
}

/**
 * Selects the active weapon for a unit based on deployment state and target air/ground class.
 */
export function getEffectiveWeapon(unit: UnitState, targetIsAir: boolean): WeaponDef | null {
  const def = UNITS[unit.type];

  // Deployed GI switches to fortified heavy MG
  if (unit.deployed && def.secondaryWeapon && !targetIsAir && def.secondaryWeapon.canTargetGround) {
    return def.secondaryWeapon;
  }

  // Prefer primary if it can engage target class
  if (def.weapon) {
    if ((targetIsAir && def.weapon.canTargetAir) || (!targetIsAir && def.weapon.canTargetGround)) {
      return def.weapon;
    }
  }

  // Fallback to secondary (e.g. Apocalypse Mammoth AA rockets vs Harrier/Kirov)
  if (def.secondaryWeapon) {
    if (
      (targetIsAir && def.secondaryWeapon.canTargetAir) ||
      (!targetIsAir && def.secondaryWeapon.canTargetGround)
    ) {
      return def.secondaryWeapon;
    }
  }

  return null;
}

export function canUnitEngageClass(unit: UnitState, targetIsAir: boolean): boolean {
  return getEffectiveWeapon(unit, targetIsAir) !== null;
}

function getMaxWeaponRange(unit: UnitState): number {
  const def = UNITS[unit.type];
  let r = 0;
  if (def.weapon) r = Math.max(r, def.weapon.range);
  if (def.secondaryWeapon) r = Math.max(r, def.secondaryWeapon.range);
  return r;
}

function getUnitMuzzlePos(unit: UnitState, barrelSideOffset = 0): Vec3 {
  const def = UNITS[unit.type];
  const heightOffset = unit.isAir
    ? -0.35
    : def.category === 'infantry'
      ? 0.95
      : unit.type === 'prism_tank'
        ? 1.8
        : 1.35;
  const forwardDist = def.radius * 0.95;
  const sin = Math.sin(unit.turretRotationY);
  const cos = Math.cos(unit.turretRotationY);
  const rightX = cos;
  const rightZ = -sin;
  return {
    x: unit.position.x + sin * forwardDist + rightX * barrelSideOffset,
    y: unit.position.y + heightOffset,
    z: unit.position.z + cos * forwardDist + rightZ * barrelSideOffset,
  };
}

function getBuildingMuzzlePos(building: BuildingState): Vec3 {
  const height =
    building.type === 'prism_tower'
      ? 4.6
      : building.type === 'tesla_coil'
        ? 4.4
        : 2.5;
  return {
    x: building.position.x,
    y: building.position.y + height,
    z: building.position.z,
  };
}

function getTargetCenter(
  kind: 'unit' | 'building',
  id: EntityId,
  ctx: CombatContext
): { pos: Vec3; isAir: boolean; faction: Faction; radius: number } | null {
  if (kind === 'unit') {
    const u = ctx.units.find((x) => x.id === id && x.hp > 0);
    if (!u) return null;
    const def = UNITS[u.type];
    return {
      pos: { x: u.position.x, y: u.position.y + (u.isAir ? 0 : 0.8), z: u.position.z },
      isAir: u.isAir,
      faction: u.faction,
      radius: def.radius,
    };
  }
  const b = ctx.buildings.find((x) => x.id === id && x.hp > 0);
  if (!b) return null;
  const radius = Math.max(b.footprint[0], b.footprint[1]) * ctx.map.tileSize * 0.42;
  return {
    pos: { x: b.position.x, y: b.position.y + 1.5, z: b.position.z },
    isAir: false,
    faction: b.faction,
    radius,
  };
}

export function findEntityById(
  id: EntityId,
  ctx: CombatContext
): { kind: 'unit' | 'building'; faction: Faction; pos: Vec3; isAir: boolean; radius: number } | null {
  const u = getTargetCenter('unit', id, ctx);
  if (u) return { kind: 'unit', ...u };
  const b = getTargetCenter('building', id, ctx);
  if (b) return { kind: 'building', ...b };
  return null;
}

/**
 * Promotes unit veterancy 0 -> 1 -> 2 based on kills.
 */
export function awardKill(attackerId: EntityId | null, ctx: CombatContext): void {
  if (attackerId === null) return;
  const attacker = ctx.units.find((u) => u.id === attackerId && u.hp > 0);
  if (!attacker) return;

  attacker.kills += 1;
  const prevVet = attacker.veterancy;
  const newVet: 0 | 1 | 2 = attacker.kills >= 5 ? 2 : attacker.kills >= 2 ? 1 : 0;

  if (newVet > prevVet) {
    attacker.veterancy = newVet;
    const def = UNITS[attacker.type];
    const bonus = getVeterancyBonuses(newVet);
    const oldMax = attacker.maxHp;
    attacker.maxHp = Math.round(def.maxHp * bonus.maxHp);
    attacker.hp = Math.min(attacker.maxHp, attacker.hp + (attacker.maxHp - oldMax) + Math.round(def.maxHp * 0.15));
  }
}

/**
 * Marks terrain tiles as scorched craters around heavy impacts (leaving water/bridges intact).
 */
export function scorchTerrain(map: MapData, x: number, z: number, radius: number): void {
  const tileRadius = Math.max(1, Math.ceil(radius / map.tileSize));
  const center = worldToTile(map, x, z);
  const rSq = radius * radius;

  for (let dz = -tileRadius; dz <= tileRadius; dz++) {
    for (let dx = -tileRadius; dx <= tileRadius; dx++) {
      const tx = center.tx + dx;
      const tz = center.tz + dz;
      const cell = getCell(map, tx, tz);
      if (!cell) continue;
      if (cell.biome === 'water' || cell.biome === 'cliff') continue;
      const wx = (tx + 0.5) * map.tileSize;
      const wz = (tz + 0.5) * map.tileSize;
      if (dist2DSq(wx, wz, x, z) <= rSq) {
        cell.biome = 'scorched';
      }
    }
  }
}

export function applyDamageToUnit(
  unit: UnitState,
  damage: number,
  attackerId: EntityId | null,
  ctx: CombatContext
): void {
  if (unit.hp <= 0 || damage <= 0) return;
  unit.hp -= damage;
  unit.flashTimer = 0.18;

  if (unit.hp <= 0) {
    unit.hp = 0;
    const def = UNITS[unit.type];
    ctx.players[unit.faction].unitsLost += 1;
    awardKill(attackerId, ctx);

    const expKind =
      unit.type === 'kirov' || unit.type === 'apocalypse'
        ? 'large'
        : def.category === 'infantry'
          ? 'small'
          : 'medium';
    const maxRadius = expKind === 'large' ? 4.4 : expKind === 'medium' ? 2.8 : 1.3;

    ctx.explosions.push({
      id: ctx.nextId(),
      kind: expKind,
      position: { x: unit.position.x, y: unit.position.y + 0.7, z: unit.position.z },
      radius: 0.4,
      maxRadius,
      color: [1.0, 0.58, 0.16, 1.0],
      age: 0,
      duration: expKind === 'large' ? 1.15 : expKind === 'medium' ? 0.75 : 0.45,
    });

    if (expKind !== 'small') {
      scorchTerrain(ctx.map, unit.position.x, unit.position.z, maxRadius * 0.55);
    }

    ctx.emitAudio({
      type: 'explosion',
      position: { ...unit.position },
      faction: unit.faction,
      intensity: expKind === 'large' ? 1.0 : 0.65,
    });
    ctx.emitAudio({
      type: 'unit_lost',
      faction: unit.faction,
      voiceLine: 'Unit lost',
    });
  }
}

export function applyDamageToBuilding(
  building: BuildingState,
  damage: number,
  attackerId: EntityId | null,
  ctx: CombatContext
): void {
  if (building.hp <= 0 || damage <= 0) return;
  building.hp -= damage;
  building.flashTimer = 0.18;

  if (building.hp <= 0) {
    building.hp = 0;
    ctx.players[building.faction].buildingsLost += 1;
    awardKill(attackerId, ctx);

    ctx.explosions.push({
      id: ctx.nextId(),
      kind: 'large',
      position: { x: building.position.x, y: building.position.y + 1.4, z: building.position.z },
      radius: 0.8,
      maxRadius: 5.2,
      color: [1.0, 0.52, 0.12, 1.0],
      age: 0,
      duration: 1.35,
    });
    scorchTerrain(ctx.map, building.position.x, building.position.z, 3.2);

    ctx.emitAudio({
      type: 'explosion',
      position: { ...building.position },
      faction: building.faction,
      intensity: 1.0,
    });
    ctx.onBuildingDestroyed(building);
  }
}

/**
 * Generates a jagged electric lightning bolt path between start and end.
 */
function buildLightningPoints(
  start: Vec3,
  end: Vec3,
  segments: number,
  jitter: number,
  rng: SeededRNG
): Vec3[] {
  const pts: Vec3[] = [start];
  for (let i = 1; i < segments; i++) {
    const t = i / segments;
    const envelope = Math.sin(t * Math.PI);
    pts.push({
      x: start.x + (end.x - start.x) * t + rng.range(-jitter, jitter) * envelope,
      y: start.y + (end.y - start.y) * t + rng.range(-jitter * 0.65, jitter * 0.9) * envelope,
      z: start.z + (end.z - start.z) * t + rng.range(-jitter, jitter) * envelope,
    });
  }
  pts.push(end);
  return pts;
}

/**
 * Fires a weapon from a unit or defensive building.
 * Supports Prism beam refraction chaining, Tesla high-voltage arcs, and ballistic projectiles.
 */
export function fireWeapon(
  attackerId: EntityId,
  faction: Faction,
  muzzlePos: Vec3,
  targetKind: 'unit' | 'building',
  targetId: EntityId,
  targetPos: Vec3,
  weapon: WeaponDef,
  damageScale: number,
  ctx: CombatContext,
  muzzleRightDir?: { x: number; z: number }
): void {
  const scaledDamage = weapon.damage * damageScale;

  // ---- ICONIC PRISM BEAM + REFRACTION CHAINING ----
  if (weapon.type === 'prism') {
    // Primary beam from crystal spire/turret to primary target
    ctx.beams.push({
      id: ctx.nextId(),
      weapon: 'prism',
      faction,
      points: [muzzlePos, targetPos],
      color: [1.0, 0.96, 0.76, 1.0],
      intensity: 4.4,
      width: 0.34,
      age: 0,
      duration: 0.42,
    });

    // Impact prism flash
    ctx.explosions.push({
      id: ctx.nextId(),
      kind: 'prism',
      position: { ...targetPos },
      radius: 0.4,
      maxRadius: 2.4,
      color: [1.0, 0.93, 0.56, 1.0],
      age: 0,
      duration: 0.48,
    });

    // Apply primary hit
    if (targetKind === 'unit') {
      const targetUnit = ctx.units.find((u) => u.id === targetId && u.hp > 0);
      if (targetUnit) applyDamageToUnit(targetUnit, scaledDamage, attackerId, ctx);
    } else {
      const targetBld = ctx.buildings.find((b) => b.id === targetId && b.hp > 0);
      if (targetBld) applyDamageToBuilding(targetBld, scaledDamage, attackerId, ctx);
    }

    // Refracted secondary beams to up to chainCount nearby enemy entities
    const maxChains = weapon.chainCount ?? 3;
    const chainRange = weapon.chainRange ?? 5.5;
    const chainRangeSq = chainRange * chainRange;

    interface ChainCandidate {
      kind: 'unit' | 'building';
      id: EntityId;
      pos: Vec3;
      distSq: number;
    }
    const candidates: ChainCandidate[] = [];

    for (let i = 0; i < ctx.units.length; i++) {
      const u = ctx.units[i];
      if (u.hp <= 0 || u.faction === faction || u.id === targetId || u.isAir) continue;
      const dSq = dist2DSq(targetPos.x, targetPos.z, u.position.x, u.position.z);
      if (dSq <= chainRangeSq) {
        candidates.push({
          kind: 'unit',
          id: u.id,
          pos: { x: u.position.x, y: u.position.y + 0.85, z: u.position.z },
          distSq: dSq,
        });
      }
    }
    for (let i = 0; i < ctx.buildings.length; i++) {
      const b = ctx.buildings[i];
      if (b.hp <= 0 || b.faction === faction || b.id === targetId) continue;
      const dSq = dist2DSq(targetPos.x, targetPos.z, b.position.x, b.position.z);
      if (dSq <= chainRangeSq * 1.25) {
        candidates.push({
          kind: 'building',
          id: b.id,
          pos: { x: b.position.x, y: b.position.y + 1.4, z: b.position.z },
          distSq: dSq,
        });
      }
    }

    candidates.sort((a, b) => a.distSq - b.distSq);
    const chainDamage = scaledDamage * 0.55;
    const chainTotal = Math.min(maxChains, candidates.length);

    for (let i = 0; i < chainTotal; i++) {
      const c = candidates[i];
      ctx.beams.push({
        id: ctx.nextId(),
        weapon: 'prism',
        faction,
        points: [targetPos, c.pos],
        color: [1.0, 0.9, 0.48, 0.95],
        intensity: 3.1,
        width: 0.21,
        age: 0,
        duration: 0.36,
      });
      ctx.explosions.push({
        id: ctx.nextId(),
        kind: 'prism',
        position: { ...c.pos },
        radius: 0.25,
        maxRadius: 1.5,
        color: [1.0, 0.88, 0.45, 1.0],
        age: 0,
        duration: 0.36,
      });

      if (c.kind === 'unit') {
        const u = ctx.units.find((x) => x.id === c.id && x.hp > 0);
        if (u) applyDamageToUnit(u, chainDamage, attackerId, ctx);
      } else {
        const b = ctx.buildings.find((x) => x.id === c.id && x.hp > 0);
        if (b) applyDamageToBuilding(b, chainDamage, attackerId, ctx);
      }
    }

    ctx.emitAudio({ type: 'prism', position: muzzlePos, faction, intensity: 1.0 });
    return;
  }

  // ---- ICONIC TESLA COIL HIGH-VOLTAGE ARC ----
  if (weapon.type === 'tesla') {
    const mainArc = buildLightningPoints(muzzlePos, targetPos, 7, 1.15, ctx.rng);
    ctx.beams.push({
      id: ctx.nextId(),
      weapon: 'tesla',
      faction,
      points: mainArc,
      color: [0.24, 0.9, 1.0, 1.0],
      intensity: 4.5,
      width: 0.3,
      age: 0,
      duration: 0.38,
    });

    // Secondary crackling electric fork
    const forkStart = mainArc[2];
    const forkEnd: Vec3 = {
      x: targetPos.x + ctx.rng.range(-1.4, 1.4),
      y: Math.max(0.2, targetPos.y + ctx.rng.range(-0.5, 0.8)),
      z: targetPos.z + ctx.rng.range(-1.4, 1.4),
    };
    ctx.beams.push({
      id: ctx.nextId(),
      weapon: 'tesla',
      faction,
      points: buildLightningPoints(forkStart, forkEnd, 4, 0.75, ctx.rng),
      color: [0.58, 0.95, 1.0, 0.9],
      intensity: 3.0,
      width: 0.16,
      age: 0,
      duration: 0.3,
    });

    ctx.explosions.push({
      id: ctx.nextId(),
      kind: 'tesla',
      position: { ...targetPos },
      radius: 0.4,
      maxRadius: 2.6,
      color: [0.22, 0.86, 1.0, 1.0],
      age: 0,
      duration: 0.46,
    });

    // Direct hit + small electric splash
    applySplashDamage(targetPos, scaledDamage, weapon.splashRadius, faction, attackerId, targetId, ctx);
    ctx.emitAudio({ type: 'tesla', position: muzzlePos, faction, intensity: 1.0 });
    return;
  }

  // ---- BALLISTIC SHELLS / ROCKETS / BULLETS / KIROV BOMBS ----
  const burst = weapon.burstCount ?? 1;
  const rx = muzzleRightDir?.x ?? 1;
  const rz = muzzleRightDir?.z ?? 0;

  for (let b = 0; b < burst; b++) {
    const lateral = burst > 1 ? (b === 0 ? -0.45 : 0.45) : 0;
    const startPos: Vec3 = {
      x: muzzlePos.x + rx * lateral,
      y: muzzlePos.y,
      z: muzzlePos.z + rz * lateral,
    };
    const endPos: Vec3 = {
      x: targetPos.x + (burst > 1 ? rx * lateral * 0.4 : 0),
      y: targetPos.y,
      z: targetPos.z + (burst > 1 ? rz * lateral * 0.4 : 0),
    };

    const dx = endPos.x - startPos.x;
    const dy = endPos.y - startPos.y;
    const dz = endPos.z - startPos.z;
    const dist3D = Math.max(0.1, Math.hypot(dx, dy, dz));
    const travelTime = clamp(dist3D / weapon.projectileSpeed, 0.08, 3.0);

    const vyInitial =
      weapon.type === 'bomb'
        ? -1.5
        : weapon.type === 'shell'
          ? dy / travelTime + 0.5 * 9.5 * travelTime
          : dy / travelTime;

    ctx.projectiles.push({
      id: ctx.nextId(),
      weapon: weapon.type,
      faction,
      sourceId: attackerId,
      targetId,
      position: { ...startPos },
      startPos,
      targetPos: endPos,
      velocity: {
        x: dx / travelTime,
        y: vyInitial,
        z: dz / travelTime,
      },
      speed: weapon.projectileSpeed,
      damage: scaledDamage / (burst > 1 ? 1.35 : 1.0),
      splashRadius: weapon.splashRadius,
      age: 0,
      maxAge: travelTime + 0.35,
    });
  }

  // Weapon audio cue
  if (weapon.type === 'bullet') {
    ctx.emitAudio({ type: 'rifle', position: muzzlePos, faction, intensity: 0.45 });
  } else if (weapon.type === 'shell') {
    ctx.emitAudio({
      type: weapon.damage >= 100 ? 'heavy_cannon' : 'cannon',
      position: muzzlePos,
      faction,
      intensity: weapon.damage >= 100 ? 0.95 : 0.72,
    });
  } else if (weapon.type === 'rocket') {
    ctx.emitAudio({ type: 'rocket', position: muzzlePos, faction, intensity: 0.75 });
  } else if (weapon.type === 'bomb') {
    ctx.emitAudio({ type: 'bomb', position: muzzlePos, faction, intensity: 0.85 });
  }
}

function applySplashDamage(
  impactPos: Vec3,
  baseDamage: number,
  splashRadius: number,
  attackerFaction: Faction,
  attackerId: EntityId | null,
  directTargetId: EntityId | null,
  ctx: CombatContext,
  friendlyFire = false
): void {
  const effectiveRadius = Math.max(0.5, splashRadius);

  for (let i = 0; i < ctx.units.length; i++) {
    const u = ctx.units[i];
    if (u.hp <= 0) continue;
    if (!friendlyFire && u.faction === attackerFaction) continue;

    if (directTargetId !== null && u.id === directTargetId) {
      applyDamageToUnit(u, baseDamage, attackerId, ctx);
      continue;
    }

    if (splashRadius <= 0) continue;
    const d = dist2D(impactPos.x, impactPos.z, u.position.x, u.position.z);
    if (d <= effectiveRadius + UNITS[u.type].radius * 0.5) {
      const falloff = clamp(1 - (d / (effectiveRadius + 0.5)) * 0.72, 0.25, 1.0);
      applyDamageToUnit(u, baseDamage * falloff, attackerId, ctx);
    }
  }

  for (let i = 0; i < ctx.buildings.length; i++) {
    const b = ctx.buildings[i];
    if (b.hp <= 0) continue;
    if (!friendlyFire && b.faction === attackerFaction) continue;

    if (directTargetId !== null && b.id === directTargetId) {
      applyDamageToBuilding(b, baseDamage, attackerId, ctx);
      continue;
    }

    if (splashRadius <= 0) continue;
    const bRadius = Math.max(b.footprint[0], b.footprint[1]) * ctx.map.tileSize * 0.45;
    const d = dist2D(impactPos.x, impactPos.z, b.position.x, b.position.z);
    if (d <= effectiveRadius + bRadius) {
      const falloff = clamp(1 - (Math.max(0, d - bRadius * 0.5) / (effectiveRadius + 0.8)) * 0.7, 0.25, 1.0);
      applyDamageToBuilding(b, baseDamage * falloff, attackerId, ctx);
    }
  }
}

/**
 * Finds the highest-priority enemy target within acquisition range of a unit.
 */
export function findBestTargetForUnit(
  unit: UnitState,
  ctx: CombatContext,
  overrideRange?: number
): { kind: 'unit' | 'building'; id: EntityId; pos: Vec3; isAir: boolean } | null {
  const def = UNITS[unit.type];
  const weaponRange = getMaxWeaponRange(unit);
  if (weaponRange <= 0) return null;

  const searchRange = overrideRange ?? Math.max(weaponRange, def.sightRange * 0.85);
  const searchRangeSq = searchRange * searchRange;

  let best: { kind: 'unit' | 'building'; id: EntityId; pos: Vec3; isAir: boolean; score: number } | null = null;

  for (let i = 0; i < ctx.units.length; i++) {
    const other = ctx.units[i];
    if (other.hp <= 0 || other.faction === unit.faction) continue;
    if (!canUnitEngageClass(unit, other.isAir)) continue;

    const dSq = dist2DSq(unit.position.x, unit.position.z, other.position.x, other.position.z);
    if (dSq > searchRangeSq) continue;

    // Prefer threats within immediate firing range and combat units over harvesters
    const inWeaponRange = dSq <= weaponRange * weaponRange;
    const score = Math.sqrt(dSq) - (inWeaponRange ? 4.0 : 0) + (UNITS[other.type].isHarvester ? 2.5 : 0);
    if (!best || score < best.score) {
      best = {
        kind: 'unit',
        id: other.id,
        pos: { x: other.position.x, y: other.position.y + (other.isAir ? 0 : 0.8), z: other.position.z },
        isAir: other.isAir,
        score,
      };
    }
  }

  for (let i = 0; i < ctx.buildings.length; i++) {
    const b = ctx.buildings[i];
    if (b.hp <= 0 || b.faction === unit.faction) continue;
    if (!canUnitEngageClass(unit, false)) continue;

    const bRadius = Math.max(b.footprint[0], b.footprint[1]) * ctx.map.tileSize * 0.4;
    const d = Math.max(0, dist2D(unit.position.x, unit.position.z, b.position.x, b.position.z) - bRadius);
    if (d > searchRange) continue;

    // Prioritize enemy defensive towers
    const bDef = BUILDINGS[b.type];
    const score = d + (bDef.weapon ? -1.5 : 3.0);
    if (!best || score < best.score) {
      best = {
        kind: 'building',
        id: b.id,
        pos: { x: b.position.x, y: b.position.y + 1.4, z: b.position.z },
        isAir: false,
        score,
      };
    }
  }

  return best ? { kind: best.kind, id: best.id, pos: best.pos, isAir: best.isAir } : null;
}

/**
 * Finds the best enemy target inside a defensive building's weapon range.
 */
export function findBestTargetForBuilding(
  building: BuildingState,
  ctx: CombatContext
): { kind: 'unit' | 'building'; id: EntityId; pos: Vec3; isAir: boolean } | null {
  const def = BUILDINGS[building.type];
  const weapon = def.weapon;
  if (!weapon) return null;

  const rangeSq = weapon.range * weapon.range;
  let best: { kind: 'unit' | 'building'; id: EntityId; pos: Vec3; isAir: boolean; distSq: number } | null = null;

  for (let i = 0; i < ctx.units.length; i++) {
    const u = ctx.units[i];
    if (u.hp <= 0 || u.faction === building.faction) continue;
    if (u.isAir && !weapon.canTargetAir) continue;
    if (!u.isAir && !weapon.canTargetGround) continue;

    const dSq = dist2DSq(building.position.x, building.position.z, u.position.x, u.position.z);
    if (dSq <= rangeSq && (!best || dSq < best.distSq)) {
      best = {
        kind: 'unit',
        id: u.id,
        pos: { x: u.position.x, y: u.position.y + (u.isAir ? 0 : 0.8), z: u.position.z },
        isAir: u.isAir,
        distSq: dSq,
      };
    }
  }

  // Also engage enemy buildings within weapon range (e.g. Prism Tower vs Tesla Coil across a river)
  if (!best && weapon.canTargetGround) {
    for (let i = 0; i < ctx.buildings.length; i++) {
      const b = ctx.buildings[i];
      if (b.hp <= 0 || b.faction === building.faction) continue;
      const bRadius = Math.max(b.footprint[0], b.footprint[1]) * ctx.map.tileSize * 0.4;
      const d = Math.max(0, dist2D(building.position.x, building.position.z, b.position.x, b.position.z) - bRadius);
      if (d <= weapon.range) {
        const dSq = d * d;
        if (!best || dSq < best.distSq) {
          best = {
            kind: 'building',
            id: b.id,
            pos: { x: b.position.x, y: b.position.y + 1.6, z: b.position.z },
            isAir: false,
            distSq: dSq,
          };
        }
      }
    }
  }

  return best ? { kind: best.kind, id: best.id, pos: best.pos, isAir: best.isAir } : null;
}

/**
 * Executes a Chronal Lightning Storm or Nuclear Missile superweapon strike.
 */
export function executeSuperweaponStrike(
  swId: SuperweaponId,
  faction: Faction,
  target: Vec2,
  ctx: CombatContext
): void {
  const swDef = SUPERWEAPONS[swId];
  const groundY = Math.max(ctx.map.waterLevel, getTerrainHeight(ctx.map, target.x, target.z));
  const impactPos: Vec3 = { x: target.x, y: groundY + 0.5, z: target.z };

  if (swId === 'nuclear_silo') {
    // Massive thermonuclear detonation + shockwave
    ctx.explosions.push({
      id: ctx.nextId(),
      kind: 'nuke',
      position: impactPos,
      radius: 1.4,
      maxRadius: swDef.radius * 1.25,
      color: [1.0, 0.72, 0.24, 1.0],
      age: 0,
      duration: 3.4,
    });
    // Rising mushroom glow core
    ctx.explosions.push({
      id: ctx.nextId(),
      kind: 'nuke',
      position: { x: target.x, y: groundY + 4.8, z: target.z },
      radius: 0.9,
      maxRadius: swDef.radius * 0.75,
      color: [1.0, 0.46, 0.12, 0.95],
      age: 0,
      duration: 3.0,
    });

    scorchTerrain(ctx.map, target.x, target.z, swDef.radius * 0.85);
    applySplashDamage(impactPos, swDef.damage, swDef.radius, faction, null, null, ctx, false);

    ctx.emitAudio({ type: 'nuke', position: impactPos, faction, intensity: 1.0 });
    ctx.emitAudio({
      type: 'superweapon_launched',
      position: impactPos,
      faction,
      voiceLine: 'Warning: Nuclear missile launched',
    });
  } else {
    // Allied Chronal Lightning Storm — multiple sky-to-ground ionized bolts
    const boltCount = 7;
    for (let i = 0; i < boltCount; i++) {
      const angle = (i / boltCount) * Math.PI * 2 + ctx.rng.range(-0.25, 0.25);
      const radius = i === 0 ? 0 : ctx.rng.range(2.0, swDef.radius * 0.82);
      const bx = clamp(target.x + Math.cos(angle) * radius, 1, ctx.map.width * ctx.map.tileSize - 1);
      const bz = clamp(target.z + Math.sin(angle) * radius, 1, ctx.map.height * ctx.map.tileSize - 1);
      const by = Math.max(ctx.map.waterLevel, getTerrainHeight(ctx.map, bx, bz));

      const skyStart: Vec3 = {
        x: bx + ctx.rng.range(-2.5, 2.5),
        y: by + 22.0,
        z: bz + ctx.rng.range(-2.5, 2.5),
      };
      const strikeEnd: Vec3 = { x: bx, y: by + 0.3, z: bz };

      ctx.beams.push({
        id: ctx.nextId(),
        weapon: 'lightning',
        faction,
        points: buildLightningPoints(skyStart, strikeEnd, 9, 1.85, ctx.rng),
        color: [0.46, 0.82, 1.0, 1.0],
        intensity: 5.2,
        width: 0.42,
        age: 0,
        duration: 0.95 + ctx.rng.range(0, 0.55),
      });

      ctx.explosions.push({
        id: ctx.nextId(),
        kind: 'chrono',
        position: strikeEnd,
        radius: 0.6,
        maxRadius: 4.0,
        color: [0.36, 0.78, 1.0, 1.0],
        age: 0,
        duration: 1.15,
      });
    }

    scorchTerrain(ctx.map, target.x, target.z, swDef.radius * 0.65);
    applySplashDamage(impactPos, swDef.damage, swDef.radius, faction, null, null, ctx, false);

    ctx.emitAudio({ type: 'chrono', position: impactPos, faction, intensity: 1.0 });
    ctx.emitAudio({
      type: 'superweapon_launched',
      position: impactPos,
      faction,
      voiceLine: 'Warning: Lightning storm created',
    });
  }
}

/**
 * Steps all unit & building combat, projectiles, beams, explosions, and veterancy regen.
 */
export function updateCombat(dt: number, ctx: CombatContext): void {
  // 1. Unit combat & veterancy passive regeneration
  for (let i = 0; i < ctx.units.length; i++) {
    const unit = ctx.units[i];
    if (unit.hp <= 0) continue;

    unit.cooldown = Math.max(0, unit.cooldown - dt);
    unit.flashTimer = Math.max(0, unit.flashTimer - dt);

    const vet = getVeterancyBonuses(unit.veterancy);
    if (vet.regenPerSec > 0 && unit.hp < unit.maxHp) {
      unit.hp = Math.min(unit.maxHp, unit.hp + vet.regenPerSec * dt);
    }

    const def = UNITS[unit.type];
    if (!def.weapon && !def.secondaryWeapon) continue;

    // Validate explicit target or auto-acquire enemy in range
    let targetInfo: { kind: 'unit' | 'building'; id: EntityId; pos: Vec3; isAir: boolean; radius: number } | null = null;
    if (unit.targetId !== null) {
      const found = findEntityById(unit.targetId, ctx);
      if (found && found.faction !== unit.faction && canUnitEngageClass(unit, found.isAir)) {
        targetInfo = { ...found, id: unit.targetId };
      } else {
        unit.targetId = null;
        if (unit.order === 'attack') unit.order = 'idle';
      }
    }

    // Opportunistic firing while idle, guard, attack_move, or moving (tanks fire on the move!)
    if (!targetInfo && unit.order !== 'return_ore') {
      const auto = findBestTargetForUnit(unit, ctx, getMaxWeaponRange(unit));
      if (auto) {
        const entityRadius =
          auto.kind === 'unit'
            ? UNITS[ctx.units.find((u) => u.id === auto.id)!.type].radius
            : 1.8;
        targetInfo = { ...auto, radius: entityRadius };
      }
    }

    if (!targetInfo) continue;

    const weapon = getEffectiveWeapon(unit, targetInfo.isAir);
    if (!weapon) continue;

    const dist = Math.max(
      0,
      dist2D(unit.position.x, unit.position.z, targetInfo.pos.x, targetInfo.pos.z) - targetInfo.radius
    );

    // Rotate turret smoothly toward target
    const aimAngle = Math.atan2(targetInfo.pos.x - unit.position.x, targetInfo.pos.z - unit.position.z);
    unit.turretRotationY = rotateTowards(unit.turretRotationY, aimAngle, def.turnRate * 1.8 * dt);

    if (dist <= weapon.range && unit.cooldown <= 0) {
      const rightX = Math.cos(unit.turretRotationY);
      const rightZ = -Math.sin(unit.turretRotationY);
      const muzzlePos = getUnitMuzzlePos(unit, 0);

      fireWeapon(
        unit.id,
        unit.faction,
        muzzlePos,
        targetInfo.kind,
        targetInfo.id,
        targetInfo.pos,
        weapon,
        vet.damage,
        ctx,
        { x: rightX, z: rightZ }
      );
      unit.cooldown = weapon.fireRate / vet.fireRate;
    }
  }

  // 2. Defensive buildings (Prism Towers & Tesla Coils)
  for (let i = 0; i < ctx.buildings.length; i++) {
    const b = ctx.buildings[i];
    if (b.hp <= 0) continue;

    b.cooldown = Math.max(0, b.cooldown - dt);
    b.flashTimer = Math.max(0, b.flashTimer - dt);

    const def = BUILDINGS[b.type];
    if (!def.weapon) continue;
    // Offline during Low Power or while still unfolding!
    if (!b.powered || b.buildProgress < 1) continue;

    const target = findBestTargetForBuilding(b, ctx);
    if (!target) continue;

    const aimAngle = Math.atan2(target.pos.x - b.position.x, target.pos.z - b.position.z);
    b.turretRotationY = rotateTowards(b.turretRotationY, aimAngle, 6.0 * dt);

    if (b.cooldown <= 0) {
      const muzzlePos = getBuildingMuzzlePos(b);
      fireWeapon(b.id, b.faction, muzzlePos, target.kind, target.id, target.pos, def.weapon, 1.0, ctx);
      b.cooldown = def.weapon.fireRate;
    }
  }

  // 3. Advance active projectiles
  const survivingProjectiles: ProjectileState[] = [];
  for (let i = 0; i < ctx.projectiles.length; i++) {
    const p = ctx.projectiles[i];
    p.age += dt;

    // Gentle homing for rockets toward moving targets
    if (p.weapon === 'rocket' && p.targetId !== null) {
      const tracked = findEntityById(p.targetId, ctx);
      if (tracked) {
        p.targetPos = tracked.pos;
        const dx = p.targetPos.x - p.position.x;
        const dy = p.targetPos.y - p.position.y;
        const dz = p.targetPos.z - p.position.z;
        const d = Math.max(0.01, Math.hypot(dx, dy, dz));
        p.velocity.x = (dx / d) * p.speed;
        p.velocity.y = (dy / d) * p.speed;
        p.velocity.z = (dz / d) * p.speed;
      }
    } else if (p.weapon === 'shell') {
      p.velocity.y -= 9.5 * dt;
    } else if (p.weapon === 'bomb') {
      p.velocity.y -= 13.0 * dt;
    }

    p.position.x += p.velocity.x * dt;
    p.position.y += p.velocity.y * dt;
    p.position.z += p.velocity.z * dt;

    const groundY = Math.max(ctx.map.waterLevel, getTerrainHeight(ctx.map, p.position.x, p.position.z));
    const distToTarget = Math.hypot(
      p.targetPos.x - p.position.x,
      p.targetPos.y - p.position.y,
      p.targetPos.z - p.position.z
    );

    const hit =
      distToTarget <= Math.max(0.7, p.speed * dt * 1.15) ||
      p.position.y <= groundY + 0.1 ||
      p.age >= p.maxAge;

    if (hit) {
      const impactPos: Vec3 = {
        x: p.position.x,
        y: Math.max(groundY + 0.15, p.position.y),
        z: p.position.z,
      };
      applySplashDamage(impactPos, p.damage, p.splashRadius, p.faction, p.sourceId, p.targetId, ctx);

      if (p.weapon !== 'bullet') {
        const expKind =
          p.weapon === 'bomb' ? 'large' : p.splashRadius >= 1.5 ? 'medium' : 'small';
        const maxR = p.weapon === 'bomb' ? 3.8 : Math.max(1.2, p.splashRadius * 1.35);
        ctx.explosions.push({
          id: ctx.nextId(),
          kind: expKind,
          position: impactPos,
          radius: 0.3,
          maxRadius: maxR,
          color: p.weapon === 'rocket' ? [1.0, 0.65, 0.25, 1.0] : [1.0, 0.56, 0.16, 1.0],
          age: 0,
          duration: p.weapon === 'bomb' ? 0.95 : 0.55,
        });
        if (p.weapon === 'bomb' || p.splashRadius >= 1.4) {
          scorchTerrain(ctx.map, impactPos.x, impactPos.z, Math.max(1.2, p.splashRadius * 0.75));
        }
        ctx.emitAudio({
          type: 'explosion',
          position: impactPos,
          faction: p.faction,
          intensity: p.weapon === 'bomb' ? 0.95 : 0.55,
        });
      }
    } else {
      survivingProjectiles.push(p);
    }
  }
  ctx.projectiles = survivingProjectiles;

  // 4. Advance beams
  const activeBeams: BeamEffect[] = [];
  for (let i = 0; i < ctx.beams.length; i++) {
    const beam = ctx.beams[i];
    beam.age += dt;
    if (beam.age < beam.duration) {
      activeBeams.push(beam);
    }
  }
  ctx.beams = activeBeams;

  // 5. Advance explosions
  const activeExplosions: ExplosionEffect[] = [];
  for (let i = 0; i < ctx.explosions.length; i++) {
    const exp = ctx.explosions[i];
    exp.age += dt;
    if (exp.age < exp.duration) {
      const t = clamp(exp.age / exp.duration, 0, 1);
      exp.radius = exp.maxRadius * Math.sin(Math.min(1, t * 1.35) * (Math.PI * 0.5));
      activeExplosions.push(exp);
    }
  }
  ctx.explosions = activeExplosions;

  // 6. Prune destroyed units & buildings
  ctx.units = ctx.units.filter((u) => u.hp > 0);
  ctx.buildings = ctx.buildings.filter((b) => b.hp > 0);
}

/**
 * Generates DynamicLight descriptors for the WebGPU / WebGL2 Ray Tracer
 * (Prism beams, Tesla arcs, explosions, glowing projectiles, iconic powered spires, and ore fields).
 */
export function collectDynamicLights(
  map: MapData,
  units: UnitState[],
  buildings: BuildingState[],
  projectiles: ProjectileState[],
  beams: BeamEffect[],
  explosions: ExplosionEffect[],
  time: number
): DynamicLight[] {
  const lights: DynamicLight[] = [];

  // 1. Active Beams (highest visual impact for RT reflections & GI)
  for (let i = 0; i < beams.length; i++) {
    const b = beams[i];
    const fade = 1 - clamp(b.age / b.duration, 0, 1);
    const pts = b.points;
    if (pts.length < 2) continue;
    const mid = pts[Math.floor(pts.length / 2)];
    const end = pts[pts.length - 1];

    const rgb: [number, number, number] =
      b.weapon === 'prism'
        ? [1.0, 0.92, 0.55]
        : b.weapon === 'tesla'
          ? [0.22, 0.88, 1.0]
          : [0.5, 0.8, 1.0];

    lights.push({
      id: `beam_mid_${b.id}`,
      position: { x: mid.x, y: mid.y + 0.5, z: mid.z },
      color: rgb,
      intensity: b.intensity * (0.45 + 0.55 * fade) * 1.35,
      radius: b.weapon === 'lightning' ? 22 : 14,
      flicker: b.weapon === 'prism' ? 0.08 : 0.25,
    });
    lights.push({
      id: `beam_end_${b.id}`,
      position: { x: end.x, y: end.y + 0.8, z: end.z },
      color: rgb,
      intensity: b.intensity * fade * 1.5,
      radius: b.weapon === 'lightning' ? 20 : 12,
      flicker: 0.2,
    });
  }

  // 2. Explosions & Superweapon Flashes
  for (let i = 0; i < explosions.length; i++) {
    const e = explosions[i];
    const t = clamp(e.age / e.duration, 0, 1);
    const fade = (1 - t) * (1 - t * 0.4);
    const isNuke = e.kind === 'nuke';
    const isChrono = e.kind === 'chrono';
    const isTesla = e.kind === 'tesla';
    const isPrism = e.kind === 'prism';

    const color: [number, number, number] = isNuke
      ? [1.0, 0.68, 0.24]
      : isChrono
        ? [0.35, 0.8, 1.0]
        : isTesla
          ? [0.24, 0.88, 1.0]
          : isPrism
            ? [1.0, 0.94, 0.58]
            : [1.0, 0.55, 0.18];

    lights.push({
      id: `exp_${e.id}`,
      position: { x: e.position.x, y: e.position.y + (isNuke ? 2.8 : 0.9), z: e.position.z },
      color,
      intensity: (isNuke ? 16.0 : isChrono ? 9.0 : e.kind === 'large' ? 6.5 : 3.8) * fade,
      radius: isNuke ? 42 : isChrono ? 24 : Math.max(8, e.maxRadius * 3.8),
      flicker: 0.18,
    });
  }

  // 3. Heavy Projectiles (rockets, shells, bombs)
  for (let i = 0; i < projectiles.length && i < 12; i++) {
    const p = projectiles[i];
    if (p.weapon === 'bullet') continue;
    lights.push({
      id: `proj_${p.id}`,
      position: { ...p.position },
      color: p.weapon === 'rocket' ? [1.0, 0.65, 0.2] : [1.0, 0.78, 0.35],
      intensity: p.weapon === 'bomb' ? 2.8 : 2.1,
      radius: 7.5,
      flicker: 0.15,
    });
  }

  // 4. Powered Iconic Building Beacons (Prism crystal glow, Tesla coil hum, Superweapons, Reactors)
  for (let i = 0; i < buildings.length; i++) {
    const b = buildings[i];
    if (!b.powered && BUILDINGS[b.type].requiresPower) continue;
    const pulse = 0.85 + 0.15 * Math.sin(time * 3.4 + b.id * 1.7);

    if (b.type === 'prism_tower') {
      lights.push({
        id: `bld_${b.id}`,
        position: { x: b.position.x, y: b.position.y + 4.8, z: b.position.z },
        color: [1.0, 0.92, 0.56],
        intensity: 2.6 * pulse,
        radius: 11.5,
      });
    } else if (b.type === 'tesla_coil') {
      lights.push({
        id: `bld_${b.id}`,
        position: { x: b.position.x, y: b.position.y + 4.6, z: b.position.z },
        color: [0.22, 0.86, 1.0],
        intensity: 2.8 * pulse,
        radius: 11.5,
        flicker: 0.14,
      });
    } else if (b.type === 'chronosphere') {
      lights.push({
        id: `bld_${b.id}`,
        position: { x: b.position.x, y: b.position.y + 4.2, z: b.position.z },
        color: [0.28, 0.68, 1.0],
        intensity: 3.0 * pulse,
        radius: 13.0,
      });
    } else if (b.type === 'nuclear_silo') {
      lights.push({
        id: `bld_${b.id}`,
        position: { x: b.position.x, y: b.position.y + 3.6, z: b.position.z },
        color: [1.0, 0.32, 0.14],
        intensity: 2.6 * pulse,
        radius: 12.0,
      });
    } else if (b.type === 'tesla_reactor' || b.type === 'allied_power') {
      lights.push({
        id: `bld_${b.id}`,
        position: { x: b.position.x, y: b.position.y + 2.8, z: b.position.z },
        color: b.faction === 'allies' ? [0.35, 0.72, 1.0] : [0.25, 0.92, 0.85],
        intensity: 1.45 * pulse,
        radius: 8.5,
      });
    }
  }

  // 5. Prism Tank & Kirov accent lights (subtle unit emitter glow)
  for (let i = 0; i < units.length; i++) {
    const u = units[i];
    if (u.type === 'prism_tank') {
      lights.push({
        id: `unit_${u.id}`,
        position: { x: u.position.x, y: u.position.y + 2.0, z: u.position.z },
        color: [1.0, 0.9, 0.52],
        intensity: 1.25,
        radius: 6.5,
      });
    } else if (u.type === 'kirov') {
      lights.push({
        id: `unit_${u.id}`,
        position: { x: u.position.x, y: u.position.y - 0.6, z: u.position.z },
        color: [1.0, 0.35, 0.18],
        intensity: 1.5,
        radius: 9.5,
      });
    }
  }

  // 6. Subtle Ore / Gem field glow clusters (sampled every 6 tiles so light count stays lean)
  let oreLightCount = 0;
  for (let tz = 2; tz < map.height - 2 && oreLightCount < 6; tz += 6) {
    for (let tx = 2; tx < map.width - 2 && oreLightCount < 6; tx += 6) {
      const cell = map.cells[tz * map.width + tx];
      if (!cell || (cell.oreAmount <= 0 && cell.gemAmount <= 0)) continue;
      const isGem = cell.gemAmount > 0;
      const wx = (tx + 0.5) * map.tileSize;
      const wz = (tz + 0.5) * map.tileSize;
      lights.push({
        id: `ore_${tx}_${tz}`,
        position: { x: wx, y: cell.height + 0.8, z: wz },
        color: isGem ? [0.78, 0.34, 1.0] : [1.0, 0.78, 0.22],
        intensity: isGem ? 1.85 : 1.1,
        radius: isGem ? 9.5 : 8.0,
      });
      oreLightCount++;
    }
  }

  // Prioritize brightest combat lights first and cap at 48 for fast GPU uniform upload
  lights.sort((a, b) => b.intensity - a.intensity);
  if (lights.length > 48) {
    lights.length = 48;
  }

  return lights;
}
