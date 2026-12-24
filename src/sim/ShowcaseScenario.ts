// ============================================================================
// Red Alert 2: RTX — 4K RTX Battle Showcase Scenario & Living Battle Director
// Sets up an immediately thrilling Allied vs Soviet clash across a reflective
// river with Prism Towers, Tesla Coils, Apocalypse & Prism Tanks, Harriers,
// Kirov Airships, active ore mining, and frame-1 RT beams/lights.
// ============================================================================

import type {
  BeamEffect,
  BuildingState,
  BuildingTypeId,
  EntityId,
  ExplosionEffect,
  Faction,
  MapData,
  SuperweaponId,
  UnitState,
  UnitTypeId,
  Vec2,
} from '../shared/types';
import { BUILDINGS, UNITS } from '../shared/catalog';
import {
  buildOccupancyGrid,
  clamp,
  dist2D,
  findNearestPassableTile,
  tileToWorld,
  worldToTile,
} from './Pathfinding';

export interface ShowcaseHost {
  readonly time: number;
  readonly map: MapData;
  getUnits(): readonly UnitState[];
  getBuildings(): readonly BuildingState[];
  nextId(): EntityId;
  spawnBuildingDirect(
    faction: Faction,
    type: BuildingTypeId,
    tileX: number,
    tileZ: number,
    buildProgress?: number
  ): BuildingState | null;
  spawnUnitDirect(
    faction: Faction,
    type: UnitTypeId,
    worldPos: Vec2,
    rotationY?: number
  ): UnitState;
  orderAttackMove(unitIds: EntityId[], target: Vec2): void;
  addBeamEffect(beam: BeamEffect): void;
  addExplosionEffect(exp: ExplosionEffect): void;
  triggerSuperweaponDirect(swId: SuperweaponId, faction: Faction, target: Vec2): void;
  setSuperweaponCharge(faction: Faction, swId: SuperweaponId, charge: number): void;
  setPlayerCredits(faction: Faction, credits: number): void;
}

/**
 * Finds the closest valid buildable tile origin for a building footprint near (prefTx, prefTz).
 */
export function findNearestBuildableFootprint(
  map: MapData,
  buildings: readonly BuildingState[],
  buildingType: BuildingTypeId,
  prefTx: number,
  prefTz: number,
  maxRadius = 16
): { tx: number; tz: number } | null {
  const [fw, fh] = BUILDINGS[buildingType].footprint;
  const occ = buildOccupancyGrid(map, buildings as BuildingState[]);

  const fits = (tx: number, tz: number): boolean => {
    if (tx < 1 || tz < 1 || tx + fw >= map.width - 1 || tz + fh >= map.height - 1) return false;
    for (let dz = 0; dz < fh; dz++) {
      for (let dx = 0; dx < fw; dx++) {
        const idx = (tz + dz) * map.width + (tx + dx);
        const cell = map.cells[idx];
        if (!cell || !cell.buildable || !cell.passable || occ[idx] !== 0) return false;
      }
    }
    return true;
  };

  const cx = clamp(Math.round(prefTx), 1, map.width - fw - 1);
  const cz = clamp(Math.round(prefTz), 1, map.height - fh - 1);
  if (fits(cx, cz)) return { tx: cx, tz: cz };

  for (let r = 1; r <= maxRadius; r++) {
    let best: { tx: number; tz: number; dSq: number } | null = null;
    for (let dz = -r; dz <= r; dz++) {
      for (let dx = -r; dx <= r; dx++) {
        if (Math.abs(dx) !== r && Math.abs(dz) !== r) continue;
        const nx = cx + dx;
        const nz = cz + dz;
        if (!fits(nx, nz)) continue;
        const dSq = dx * dx + dz * dz;
        if (!best || dSq < best.dSq) {
          best = { tx: nx, tz: nz, dSq };
        }
      }
    }
    if (best) return { tx: best.tx, tz: best.tz };
  }
  return null;
}

function findNearestPassableWorld(
  map: MapData,
  buildings: readonly BuildingState[],
  worldPos: Vec2,
  isAir: boolean
): Vec2 {
  const worldMaxX = map.width * map.tileSize - map.tileSize;
  const worldMaxZ = map.height * map.tileSize - map.tileSize;
  const clamped: Vec2 = {
    x: clamp(worldPos.x, map.tileSize, worldMaxX),
    z: clamp(worldPos.z, map.tileSize, worldMaxZ),
  };
  if (isAir) return clamped;

  const occ = buildOccupancyGrid(map, buildings as BuildingState[]);
  const t = worldToTile(map, clamped.x, clamped.z);
  const pass = findNearestPassableTile(map, t.tx, t.tz, occ, 12);
  return pass ? tileToWorld(map, pass.tx, pass.tz) : clamped;
}

export class ShowcaseDirector {
  private lastReinforceTime = 0;
  private lastSuperweaponTime = 0;
  private nextSuperweaponFaction: Faction = 'allies';
  private frontlineCenter: Vec2 = { x: 64, z: 64 };
  private alliedFrontAnchor: Vec2 = { x: 50, z: 64 };
  private sovietFrontAnchor: Vec2 = { x: 78, z: 64 };

  /**
   * Populates the full Allied vs Soviet 4K RTX Battle Showcase on frame 1.
   */
  setup(host: ShowcaseHost): void {
    this.lastReinforceTime = 0;
    this.lastSuperweaponTime = 0;
    this.nextSuperweaponFaction = 'allies';

    const map = host.map;
    const worldW = map.width * map.tileSize;
    const worldH = map.height * map.tileSize;
    const aSpawn = map.spawnPoints.allies;
    const sSpawn = map.spawnPoints.soviet;

    this.frontlineCenter = {
      x: (aSpawn.x + sSpawn.x) * 0.5,
      z: (aSpawn.z + sSpawn.z) * 0.5,
    };

    const dirX = sSpawn.x - aSpawn.x;
    const dirZ = sSpawn.z - aSpawn.z;
    const span = Math.max(1, Math.hypot(dirX, dirZ));
    const ux = dirX / span;
    const uz = dirZ / span;
    // Perpendicular vector along the riverbanks
    const px = -uz;
    const pz = ux;

    const alliedBaseWorld: Vec2 = {
      x: clamp(aSpawn.x + ux * (span * 0.1), map.tileSize * 6, worldW - map.tileSize * 6),
      z: clamp(aSpawn.z + uz * (span * 0.1), map.tileSize * 6, worldH - map.tileSize * 6),
    };
    const sovietBaseWorld: Vec2 = {
      x: clamp(sSpawn.x - ux * (span * 0.1), map.tileSize * 6, worldW - map.tileSize * 6),
      z: clamp(sSpawn.z - uz * (span * 0.1), map.tileSize * 6, worldH - map.tileSize * 6),
    };

    this.alliedFrontAnchor = {
      x: this.frontlineCenter.x - ux * (span * 0.14),
      z: this.frontlineCenter.z - uz * (span * 0.14),
    };
    this.sovietFrontAnchor = {
      x: this.frontlineCenter.x + ux * (span * 0.14),
      z: this.frontlineCenter.z + uz * (span * 0.14),
    };

    host.setPlayerCredits('allies', 25000);
    host.setPlayerCredits('soviet', 25000);

    const placeAtOffset = (
      faction: Faction,
      base: Vec2,
      type: BuildingTypeId,
      forwardWorld: number,
      sideWorld: number,
      dirSign: number
    ): BuildingState | null => {
      const targetX = base.x + ux * forwardWorld * dirSign + px * sideWorld;
      const targetZ = base.z + uz * forwardWorld * dirSign + pz * sideWorld;
      const t = worldToTile(map, targetX, targetZ);
      const [fw, fh] = BUILDINGS[type].footprint;
      const spot = findNearestBuildableFootprint(
        map,
        host.getBuildings(),
        type,
        t.tx - Math.floor(fw / 2),
        t.tz - Math.floor(fh / 2),
        18
      );
      if (!spot) return null;
      return host.spawnBuildingDirect(faction, type, spot.tx, spot.tz, 1.0);
    };

    // ---- ALLIED BASE (West / Southwest Bank) ----
    placeAtOffset('allies', alliedBaseWorld, 'allied_conyard', -4, 0, 1);
    placeAtOffset('allies', alliedBaseWorld, 'allied_power', -8, -8, 1);
    placeAtOffset('allies', alliedBaseWorld, 'allied_power', -8, 8, 1);
    placeAtOffset('allies', alliedBaseWorld, 'allied_power', -2, -11, 1);
    placeAtOffset('allies', alliedBaseWorld, 'allied_refinery', 2, -10, 1);
    placeAtOffset('allies', alliedBaseWorld, 'allied_barracks', 3, 6, 1);
    const alliedWF = placeAtOffset('allies', alliedBaseWorld, 'allied_warfactory', 5, -1, 1);
    placeAtOffset('allies', alliedBaseWorld, 'chronosphere', -4, 11, 1);

    // 3 Iconic Prism Towers flanking the Allied bridgeheads right along the reflective water!
    const prismForward = Math.max(12, span * 0.29);
    const prism1 = placeAtOffset('allies', alliedBaseWorld, 'prism_tower', prismForward, -14, 1);
    const prism2 = placeAtOffset('allies', alliedBaseWorld, 'prism_tower', prismForward + 2, -6, 1);
    const prism3 = placeAtOffset('allies', alliedBaseWorld, 'prism_tower', prismForward + 2, 6, 1);

    // ---- SOVIET BASE (East / Northeast Bank) ----
    placeAtOffset('soviet', sovietBaseWorld, 'soviet_conyard', -4, 0, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'tesla_reactor', -8, -8, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'tesla_reactor', -8, 8, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'tesla_reactor', -2, 11, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'tesla_reactor', -9, 0, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'soviet_refinery', 2, 10, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'soviet_barracks', 3, -6, -1);
    const sovietWF = placeAtOffset('soviet', sovietBaseWorld, 'soviet_warfactory', 5, 1, -1);
    placeAtOffset('soviet', sovietBaseWorld, 'nuclear_silo', -4, -11, -1);

    // 3 Iconic Tesla Coils flanking the Soviet bridgeheads right along the reflective water!
    const tesla1 = placeAtOffset('soviet', sovietBaseWorld, 'tesla_coil', prismForward, -14, -1);
    const tesla2 = placeAtOffset('soviet', sovietBaseWorld, 'tesla_coil', prismForward + 2, -6, -1);
    const tesla3 = placeAtOffset('soviet', sovietBaseWorld, 'tesla_coil', prismForward + 2, 6, -1);

    // Pre-charge superweapons so they glow & fire during showcase
    host.setSuperweaponCharge('allies', 'chronosphere', 72);
    host.setSuperweaponCharge('soviet', 'nuclear_silo', 58);

    const alliedFacing = Math.atan2(ux, uz);
    const sovietFacing = Math.atan2(-ux, -uz);

    // ---- HARVESTERS ACTIVELY MINING ----
    const aMinerPos = findNearestPassableWorld(
      map,
      host.getBuildings(),
      { x: alliedBaseWorld.x + px * -12, z: alliedBaseWorld.z + pz * -12 },
      false
    );
    const aMiner = host.spawnUnitDirect('allies', 'chrono_miner', aMinerPos, alliedFacing);
    aMiner.order = 'harvest';

    const sMinerPos = findNearestPassableWorld(
      map,
      host.getBuildings(),
      { x: sovietBaseWorld.x + px * 12, z: sovietBaseWorld.z + pz * 12 },
      false
    );
    const sMiner = host.spawnUnitDirect('soviet', 'war_miner', sMinerPos, sovietFacing);
    sMiner.order = 'harvest';

    // ---- ACTIVE FRONTLINE FORCES CLASHING ACROSS THE RIVER ----
    const spawnSquadUnit = (
      faction: Faction,
      type: UnitTypeId,
      anchor: Vec2,
      fwd: number,
      side: number,
      facing: number
    ): UnitState => {
      const def = UNITS[type];
      const raw: Vec2 = {
        x: anchor.x + ux * fwd + px * side,
        z: anchor.z + uz * fwd + pz * side,
      };
      const pos = findNearestPassableWorld(map, host.getBuildings(), raw, def.isAir);
      return host.spawnUnitDirect(faction, type, pos, facing);
    };

    // Allied Task Force — vanguard charging onto the Hero Bridge directly into Tesla Coil range!
    const alliedUnits: UnitState[] = [
      spawnSquadUnit('allies', 'grizzly', this.frontlineCenter, 2.0, -1.5, alliedFacing),
      spawnSquadUnit('allies', 'grizzly', this.frontlineCenter, 0.5, 1.5, alliedFacing),
      spawnSquadUnit('allies', 'grizzly', this.frontlineCenter, -2.0, 0.0, alliedFacing),
      spawnSquadUnit('allies', 'grizzly', this.alliedFrontAnchor, 1.5, -5.5, alliedFacing),
      spawnSquadUnit('allies', 'prism_tank', this.alliedFrontAnchor, -2.5, -4.0, alliedFacing),
      spawnSquadUnit('allies', 'prism_tank', this.alliedFrontAnchor, -2.0, 4.0, alliedFacing),
      spawnSquadUnit('allies', 'prism_tank', this.alliedFrontAnchor, -3.5, 0.0, alliedFacing),
      spawnSquadUnit('allies', 'gi', this.alliedFrontAnchor, 3.0, -3.5, alliedFacing),
      spawnSquadUnit('allies', 'gi', this.alliedFrontAnchor, 3.0, 3.5, alliedFacing),
      spawnSquadUnit('allies', 'gi', this.alliedFrontAnchor, 0.5, -7.5, alliedFacing),
      spawnSquadUnit('allies', 'gi', this.alliedFrontAnchor, 0.5, 7.5, alliedFacing),
      spawnSquadUnit('allies', 'harrier', this.frontlineCenter, -4.0, -6.5, alliedFacing),
      spawnSquadUnit('allies', 'harrier', this.frontlineCenter, -2.0, 7.5, alliedFacing),
    ];
    // Deploy two frontline GIs into fortified MG nests
    alliedUnits[7].deployed = true;
    alliedUnits[8].deployed = true;
    // Give one Prism Tank veteran star for visual richness
    alliedUnits[4].veterancy = 1;
    alliedUnits[4].kills = 2;

    // Soviet Armored Assault + Iconic Kirov Airships pushing onto the Hero Bridge into Prism Tower range!
    const sovietUnits: UnitState[] = [
      spawnSquadUnit('soviet', 'apocalypse', this.frontlineCenter, 3.5, -2.0, sovietFacing),
      spawnSquadUnit('soviet', 'apocalypse', this.frontlineCenter, 4.0, 2.5, sovietFacing),
      spawnSquadUnit('soviet', 'rhino', this.frontlineCenter, -1.5, -1.5, sovietFacing),
      spawnSquadUnit('soviet', 'rhino', this.sovietFrontAnchor, 0.5, -6.5, sovietFacing),
      spawnSquadUnit('soviet', 'rhino', this.sovietFrontAnchor, 0.5, 6.5, sovietFacing),
      spawnSquadUnit('soviet', 'conscript', this.sovietFrontAnchor, -2.5, -5.0, sovietFacing),
      spawnSquadUnit('soviet', 'conscript', this.sovietFrontAnchor, -2.5, -1.5, sovietFacing),
      spawnSquadUnit('soviet', 'conscript', this.sovietFrontAnchor, -2.5, 1.5, sovietFacing),
      spawnSquadUnit('soviet', 'conscript', this.sovietFrontAnchor, -2.5, 5.0, sovietFacing),
      spawnSquadUnit('soviet', 'kirov', this.frontlineCenter, 4.0, -5.5, sovietFacing),
      spawnSquadUnit('soviet', 'kirov', this.frontlineCenter, 6.0, 5.5, sovietFacing),
    ];
    sovietUnits[0].veterancy = 2;
    sovietUnits[0].kills = 5;

    // Issue immediate attack-move orders so units push across the bridges & clash
    host.orderAttackMove(
      alliedUnits.filter((u) => !u.deployed).map((u) => u.id),
      this.sovietFrontAnchor
    );
    host.orderAttackMove(
      sovietUnits.map((u) => u.id),
      this.alliedFrontAnchor
    );

    // ---- FRAME-1 LIVE RTX SPECTACLE (Active Prism Beams, Tesla Arcs & Blasts!) ----
    const apocTarget = sovietUnits[0];
    const rhinoTarget = sovietUnits[3];
    const grizzlyTarget = alliedUnits[1];
    const prismShooter = prism2 ?? prism1 ?? prism3;
    const teslaShooter = tesla2 ?? tesla1 ?? tesla3;

    if (prismShooter && apocTarget) {
      const start = { x: prismShooter.position.x, y: prismShooter.position.y + 4.6, z: prismShooter.position.z };
      const hit1 = { x: apocTarget.position.x, y: apocTarget.position.y + 1.0, z: apocTarget.position.z };
      host.addBeamEffect({
        id: host.nextId(),
        weapon: 'prism',
        faction: 'allies',
        points: [start, hit1],
        color: [1.0, 0.96, 0.76, 1.0],
        intensity: 4.5,
        width: 0.36,
        age: 0.02,
        duration: 0.65,
      });
      if (rhinoTarget) {
        const hit2 = { x: rhinoTarget.position.x, y: rhinoTarget.position.y + 0.9, z: rhinoTarget.position.z };
        host.addBeamEffect({
          id: host.nextId(),
          weapon: 'prism',
          faction: 'allies',
          points: [hit1, hit2],
          color: [1.0, 0.9, 0.48, 0.95],
          intensity: 3.2,
          width: 0.22,
          age: 0.02,
          duration: 0.58,
        });
      }
      host.addExplosionEffect({
        id: host.nextId(),
        kind: 'prism',
        position: hit1,
        radius: 1.1,
        maxRadius: 2.6,
        color: [1.0, 0.94, 0.58, 1.0],
        age: 0.05,
        duration: 0.65,
      });
    }

    if (teslaShooter && grizzlyTarget) {
      const tStart = { x: teslaShooter.position.x, y: teslaShooter.position.y + 4.4, z: teslaShooter.position.z };
      const tEnd = { x: grizzlyTarget.position.x, y: grizzlyTarget.position.y + 0.9, z: grizzlyTarget.position.z };
      const mid1 = {
        x: tStart.x + (tEnd.x - tStart.x) * 0.33 + 0.9,
        y: tStart.y + (tEnd.y - tStart.y) * 0.33 + 0.7,
        z: tStart.z + (tEnd.z - tStart.z) * 0.33 - 0.8,
      };
      const mid2 = {
        x: tStart.x + (tEnd.x - tStart.x) * 0.66 - 0.8,
        y: tStart.y + (tEnd.y - tStart.y) * 0.66 + 0.5,
        z: tStart.z + (tEnd.z - tStart.z) * 0.66 + 0.9,
      };
      host.addBeamEffect({
        id: host.nextId(),
        weapon: 'tesla',
        faction: 'soviet',
        points: [tStart, mid1, mid2, tEnd],
        color: [0.24, 0.9, 1.0, 1.0],
        intensity: 4.6,
        width: 0.32,
        age: 0.02,
        duration: 0.62,
      });
      host.addExplosionEffect({
        id: host.nextId(),
        kind: 'tesla',
        position: tEnd,
        radius: 1.0,
        maxRadius: 2.5,
        color: [0.22, 0.88, 1.0, 1.0],
        age: 0.05,
        duration: 0.6,
      });
    }

    // Center clash explosion reflected directly in the water!
    host.addExplosionEffect({
      id: host.nextId(),
      kind: 'large',
      position: { x: this.frontlineCenter.x, y: map.waterLevel + 1.1, z: this.frontlineCenter.z },
      radius: 1.6,
      maxRadius: 3.8,
      color: [1.0, 0.58, 0.16, 1.0],
      age: 0.08,
      duration: 0.95,
    });

    // Set rally points for War Factories toward the opposing frontline
    if (alliedWF) alliedWF.rallyPoint = { ...this.sovietFrontAnchor };
    if (sovietWF) sovietWF.rallyPoint = { ...this.alliedFrontAnchor };
  }

  /**
   * Keeps the 4K RTX Showcase constantly alive with fresh waves, intact showcase spires,
   * and periodic cinematic superweapon strikes.
   */
  update(host: ShowcaseHost): void {
    const units = host.getUnits();
    const buildings = host.getBuildings();

    // Keep core base buildings healthy so showcase never dies out
    for (let i = 0; i < buildings.length; i++) {
      const b = buildings[i];
      if (b.hp < b.maxHp * 0.38) {
        b.hp = Math.min(b.maxHp, b.hp + b.maxHp * 0.02);
      }
    }

    // Periodic squad reinforcements every 2.8s so the battlefield stays dense and balanced!
    if (host.time - this.lastReinforceTime >= 2.8) {
      this.lastReinforceTime = host.time;

      const alliedCombat = units.filter((u) => u.faction === 'allies' && !UNITS[u.type].isHarvester);
      const sovietCombat = units.filter((u) => u.faction === 'soviet' && !UNITS[u.type].isHarvester);

      if (alliedCombat.length < 10) {
        const wf = buildings.find((b) => b.type === 'allied_warfactory') ?? buildings.find((b) => b.faction === 'allies');
        if (wf) {
          const squad: UnitTypeId[] = ['grizzly', 'prism_tank', Math.floor(host.time) % 2 === 0 ? 'harrier' : 'gi'];
          const spawnedIds: EntityId[] = [];
          for (let i = 0; i < squad.length; i++) {
            const pick = squad[i];
            const spawnPos = findNearestPassableWorld(
              host.map,
              buildings,
              { x: wf.position.x + 4.5, z: wf.position.z + (i - 1) * 3.5 },
              UNITS[pick].isAir
            );
            const u = host.spawnUnitDirect('allies', pick, spawnPos);
            spawnedIds.push(u.id);
          }
          host.orderAttackMove(spawnedIds, this.sovietFrontAnchor);
        }
      }

      if (sovietCombat.length < 10) {
        const wf = buildings.find((b) => b.type === 'soviet_warfactory') ?? buildings.find((b) => b.faction === 'soviet');
        if (wf) {
          const squad: UnitTypeId[] = ['rhino', Math.floor(host.time) % 2 === 0 ? 'apocalypse' : 'kirov', 'conscript'];
          const spawnedIds: EntityId[] = [];
          for (let i = 0; i < squad.length; i++) {
            const pick = squad[i];
            const spawnPos = findNearestPassableWorld(
              host.map,
              buildings,
              { x: wf.position.x - 4.5, z: wf.position.z + (i - 1) * 3.5 },
              UNITS[pick].isAir
            );
            const u = host.spawnUnitDirect('soviet', pick, spawnPos);
            spawnedIds.push(u.id);
          }
          host.orderAttackMove(spawnedIds, this.alliedFrontAnchor);
        }
      }

      // Nudge any idle frontline units back into the fray
      const idleAllies = alliedCombat.filter((u) => u.order === 'idle' && !u.deployed).map((u) => u.id);
      if (idleAllies.length > 0) host.orderAttackMove(idleAllies, this.sovietFrontAnchor);
      const idleSoviets = sovietCombat.filter((u) => u.order === 'idle').map((u) => u.id);
      if (idleSoviets.length > 0) host.orderAttackMove(idleSoviets, this.alliedFrontAnchor);
    }

    // Periodic dramatic superweapon light show (first at 11s, then every 18s) on the central clash
    const swInterval = this.lastSuperweaponTime === 0 ? 11 : 18;
    if (host.time - this.lastSuperweaponTime >= swInterval) {
      this.lastSuperweaponTime = host.time;
      const faction = this.nextSuperweaponFaction;
      this.nextSuperweaponFaction = faction === 'allies' ? 'soviet' : 'allies';
      const swId: SuperweaponId = faction === 'allies' ? 'chronosphere' : 'nuclear_silo';
      const strikePos: Vec2 = {
        x: this.frontlineCenter.x + (faction === 'allies' ? 5 : -5),
        z: this.frontlineCenter.z + Math.sin(host.time) * 6,
      };
      host.triggerSuperweaponDirect(swId, faction, strikePos);
    }
  }
}
