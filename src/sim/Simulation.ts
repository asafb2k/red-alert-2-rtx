// ============================================================================
// Red Alert 2: RTX — Deterministic 60Hz Fixed-Timestep RTS Simulation Engine
// Implements ISimulation from src/shared/types.ts.
// ============================================================================

import type {
  AudioEvent,
  BeamEffect,
  BuildCategory,
  BuildingState,
  BuildingTypeId,
  BuildPlacementPreview,
  EntityId,
  EntityTypeId,
  ExplosionEffect,
  Faction,
  GameCommand,
  GameMode,
  ISimulation,
  MapData,
  MapProp,
  PlayerState,
  ProductionItem,
  ProjectileState,
  SimulationSnapshot,
  SuperweaponId,
  SuperweaponState,
  TerrainBiome,
  TerrainCell,
  UnitState,
  UnitTypeId,
  Vec2,
} from '../shared/types';
import {
  BUILDINGS,
  SUPERWEAPONS,
  UNITS,
  getEntityDef,
  hasPrerequisites,
  isBuildingType,
  isUnitType,
} from '../shared/catalog';
import {
  buildOccupancyGrid,
  buildingCenterWorld,
  clamp,
  dist2D,
  dist2DSq,
  findNearestPassableTile,
  findPath,
  getCell,
  getTerrainHeight,
  isTilePassable,
  stepUnitMovement,
  tileToWorld,
  worldToTile,
} from './Pathfinding';
import {
  SeededRNG,
  collectDynamicLights,
  executeSuperweaponStrike,
  findBestTargetForUnit,
  findEntityById,
  updateCombat,
  type CombatContext,
} from './Combat';
import { SkirmishAI, type SkirmishAIHost } from './SkirmishAI';
import { generateShowcaseMap, generateSkirmishMap } from '../assets/MapGenerator';
import {
  ShowcaseDirector,
  findNearestBuildableFootprint,
  type ShowcaseHost,
} from './ShowcaseScenario';

export const FIXED_DT = 1 / 60;

export interface SimulationOptions {
  generateSkirmishMap?: (seed?: number) => MapData;
  generateShowcaseMap?: (seed?: number) => MapData;
}

/**
 * Built-in deterministic river-valley RTS map generator (used as fallback when
 * external MapGenerator functions are not supplied, or in standalone unit tests).
 */
export function createFallbackMap(variant: 'skirmish' | 'showcase', seed = 42): MapData {
  const rng = new SeededRNG(seed);
  const width = 64;
  const height = 64;
  const tileSize = 2.0;
  const waterLevel = 0.0;
  const cells: TerrainCell[] = new Array(width * height);

  const bridge1Z = 22;
  const bridge2Z = 42;

  for (let z = 0; z < height; z++) {
    const riverCenter = 32 + Math.sin((z / height) * Math.PI * 2) * 3.0;
    const riverHalfWidth = variant === 'showcase' ? 3.5 : 3.0;

    for (let x = 0; x < width; x++) {
      let biome: TerrainBiome = 'grass';
      let heightVal = 0.4 + Math.sin(x * 0.14) * Math.cos(z * 0.14) * 0.12;
      let passable = true;
      let buildable = true;
      let oreAmount = 0;
      let gemAmount = 0;

      const distToRiver = Math.abs(x - riverCenter);
      const onBridge1 = Math.abs(z - bridge1Z) <= 2;
      const onBridge2 = Math.abs(z - bridge2Z) <= 2;

      if (distToRiver <= riverHalfWidth) {
        if (onBridge1 || onBridge2) {
          biome = 'road';
          heightVal = 0.55;
          passable = true;
          buildable = false;
        } else {
          biome = 'water';
          heightVal = -0.7;
          passable = false;
          buildable = false;
        }
      } else if (distToRiver <= riverHalfWidth + 1.4 && !(onBridge1 || onBridge2)) {
        biome = 'sand';
        heightVal = 0.18;
      }

      // Main east-west road connecting both bases across bridges
      if ((Math.abs(z - bridge1Z) <= 1 || Math.abs(z - bridge2Z) <= 1) && biome !== 'water') {
        biome = 'road';
        if (distToRiver <= riverHalfWidth + 1.5) buildable = false;
      }

      // Flank cliffs at extreme north/south edges
      if ((z <= 2 || z >= height - 3) && (x > 20 && x < width - 21)) {
        biome = 'cliff';
        heightVal = 2.4;
        passable = false;
        buildable = false;
      }

      // Flatten base pads
      const inAlliedBase = dist2D(x, z, 12, 32) < 11;
      const inSovietBase = dist2D(x, z, 52, 32) < 11;
      if (inAlliedBase || inSovietBase) {
        if (biome === 'grass') biome = 'concrete';
        heightVal = 0.45;
        passable = true;
        buildable = true;
      }

      // Rich Ore & Gem fields near bases and central banks
      const nearAlliedOre = dist2D(x, z, 14, 15) <= 4.2 || dist2D(x, z, 14, 49) <= 3.8;
      const nearSovietOre = dist2D(x, z, 50, 49) <= 4.2 || dist2D(x, z, 50, 15) <= 3.8;
      const midGems = dist2D(x, z, 24, 32) <= 2.4 || dist2D(x, z, 40, 32) <= 2.4;

      if (passable && biome !== 'road' && biome !== 'water') {
        if (midGems) {
          gemAmount = 220;
          oreAmount = 120;
        } else if (nearAlliedOre || nearSovietOre) {
          oreAmount = 280;
          if (rng.next() < 0.2) gemAmount = 80;
        }
      }

      cells[z * width + x] = {
        x,
        z,
        height: heightVal,
        biome,
        oreAmount,
        gemAmount,
        passable,
        buildable,
      };
    }
  }

  const props: MapProp[] = [
    {
      id: 'bridge_north',
      kind: 'bridge',
      position: { x: 32 * tileSize, y: 0.55, z: (bridge1Z + 0.5) * tileSize },
      rotationY: 0,
      scale: 1,
      size: { x: 16, y: 0.6, z: 10 },
    },
    {
      id: 'bridge_south',
      kind: 'bridge',
      position: { x: 32 * tileSize, y: 0.55, z: (bridge2Z + 0.5) * tileSize },
      rotationY: 0,
      scale: 1,
      size: { x: 16, y: 0.6, z: 10 },
    },
  ];

  // Scatter scenic pines on non-base grass tiles
  let propIdx = 0;
  for (let i = 0; i < 42; i++) {
    const tx = Math.floor(rng.range(4, width - 4));
    const tz = Math.floor(rng.range(4, height - 4));
    const cell = cells[tz * width + tx];
    if (cell.biome === 'grass' && cell.oreAmount === 0 && cell.gemAmount === 0) {
      props.push({
        id: `pine_${propIdx++}`,
        kind: i % 3 === 0 ? 'tree' : 'pine',
        position: { x: (tx + 0.5) * tileSize, y: cell.height, z: (tz + 0.5) * tileSize },
        rotationY: rng.range(0, Math.PI * 2),
        scale: rng.range(0.85, 1.35),
      });
    }
  }

  return {
    id: variant === 'showcase' ? 'rtx_showcase_valley' : 'twin_bridges_skirmish',
    name: variant === 'showcase' ? '4K RTX River Frontline' : 'Twin Bridges Valley',
    width,
    height,
    tileSize,
    cells,
    waterLevel,
    props,
    spawnPoints: {
      allies: { x: 12.5 * tileSize, z: 32.5 * tileSize },
      soviet: { x: 51.5 * tileSize, z: 32.5 * tileSize },
    },
  };
}

function createEmptyPlayer(faction: Faction, isAI: boolean, startingCredits: number): PlayerState {
  return {
    faction,
    isAI,
    credits: startingCredits,
    powerGenerated: 0,
    powerConsumed: 0,
    lowPower: false,
    buildQueues: {
      structures: [],
      defenses: [],
      infantry: [],
      vehicles: [],
    },
    superweapons: [],
    defeated: false,
    unitsBuilt: 0,
    unitsLost: 0,
    buildingsLost: 0,
  };
}

export class Simulation implements ISimulation {
  private mapGenSkirmish: (seed?: number) => MapData;
  private mapGenShowcase: (seed?: number) => MapData;

  private mode: GameMode = 'menu';
  private playerFaction: Faction = 'allies';
  private time = 0;
  private tick = 0;
  private accumulator = 0;
  private nextEntityId = 1;
  private rng = new SeededRNG(1999);

  private map: MapData;
  private players: Record<Faction, PlayerState>;
  private units: UnitState[] = [];
  private buildings: BuildingState[] = [];
  private projectiles: ProjectileState[] = [];
  private beams: BeamEffect[] = [];
  private explosions: ExplosionEffect[] = [];
  private fogOfWar: Uint8Array;
  private selectedIds: EntityId[] = [];
  private buildPlacement: BuildPlacementPreview | null = null;
  private winner: Faction | null = null;
  private audioQueue: AudioEvent[] = [];

  private occupancy: Uint8Array;
  private occupancyDirty = true;

  private ai = new SkirmishAI();
  private showcaseDirector = new ShowcaseDirector();

  constructor(options: SimulationOptions = {}) {
    this.mapGenSkirmish = options.generateSkirmishMap ?? generateSkirmishMap;
    this.mapGenShowcase = options.generateShowcaseMap ?? generateShowcaseMap;

    this.map = this.mapGenShowcase(42);
    this.fogOfWar = new Uint8Array(this.map.width * this.map.height);
    this.occupancy = new Uint8Array(this.map.width * this.map.height);
    this.players = {
      allies: createEmptyPlayer('allies', true, 25000),
      soviet: createEmptyPlayer('soviet', true, 25000),
    };

    // Start immediately with the live 4K RTX Battle Showcase behind the title menu
    this.startShowcase(42);
    this.mode = 'menu';
  }

  // ==========================================================================
  // Public ISimulation API
  // ==========================================================================

  startShowcase(seed = 42): void {
    this.resetWorld(this.mapGenShowcase(seed), 'showcase', 'allies', seed);
    this.players.allies.isAI = false;
    this.players.soviet.isAI = true;
    this.fogOfWar.fill(2);

    this.showcaseDirector.setup(this.createShowcaseHost());
    this.recalculatePowerGrid('allies', false);
    this.recalculatePowerGrid('soviet', false);
    this.occupancyDirty = true;
    this.syncOccupancy();
  }

  startSkirmish(playerFaction: Faction, seed = 101): void {
    this.resetWorld(this.mapGenSkirmish(seed), 'skirmish', playerFaction, seed);
    this.players.allies.isAI = playerFaction !== 'allies';
    this.players.soviet.isAI = playerFaction !== 'soviet';
    this.players.allies.credits = 10000;
    this.players.soviet.credits = 10000;

    // Place Construction Yards & starter squads for both factions
    this.setupSkirmishStart('allies');
    this.setupSkirmishStart('soviet');

    this.recalculatePowerGrid('allies', false);
    this.recalculatePowerGrid('soviet', false);
    this.syncOccupancy();
    this.updateFogOfWar();

    this.emitAudio({
      type: 'voice',
      faction: playerFaction,
      voiceLine: 'Battle control online',
    });
  }

  setMode(mode: GameMode): void {
    this.mode = mode;
    if (mode === 'showcase' || mode === 'menu') {
      this.fogOfWar.fill(2);
    } else if (mode === 'skirmish') {
      this.updateFogOfWar();
    }
  }

  step(dtSeconds: number): void {
    if (!Number.isFinite(dtSeconds) || dtSeconds <= 0) return;
    // Allow generous batch stepping in unit tests while capping runaway values
    const safeDt = Math.min(dtSeconds, 60.0);
    this.accumulator += safeDt;

    let steps = 0;
    const maxSteps = 3600;
    while (this.accumulator >= FIXED_DT - 1e-9 && steps < maxSteps) {
      this.stepFixed(FIXED_DT);
      this.accumulator -= FIXED_DT;
      steps++;
    }
    if (this.accumulator < 0) this.accumulator = 0;
  }

  issueCommand(cmd: GameCommand): boolean {
    switch (cmd.type) {
      case 'startShowcase':
        this.startShowcase(cmd.seed);
        return true;

      case 'startSkirmish':
        this.startSkirmish(cmd.faction, cmd.seed);
        return true;

      case 'setMode':
        this.setMode(cmd.mode);
        return true;

      case 'selectUnits': {
        const validIds = new Set<EntityId>();
        for (const u of this.units) validIds.add(u.id);
        for (const b of this.buildings) validIds.add(b.id);
        this.selectedIds = cmd.entityIds.filter((id) => validIds.has(id));
        return true;
      }

      case 'move':
        return this.handleMoveCommand(cmd.unitIds, cmd.target, Boolean(cmd.attackMove));

      case 'attack':
        return this.handleAttackCommand(cmd.unitIds, cmd.targetId);

      case 'stop': {
        let affected = false;
        const idSet = new Set(cmd.unitIds);
        for (const u of this.units) {
          if (!idSet.has(u.id)) continue;
          u.order = 'idle';
          u.targetId = null;
          u.targetPos = null;
          u.path = [];
          affected = true;
        }
        return affected;
      }

      case 'deploy': {
        let affected = false;
        const idSet = new Set(cmd.unitIds);
        for (const u of this.units) {
          if (!idSet.has(u.id)) continue;
          if (!UNITS[u.type].canDeploy) continue;
          u.deployed = !u.deployed;
          if (u.deployed) {
            u.path = [];
            u.order = 'deploy';
          } else {
            u.order = 'idle';
          }
          affected = true;
        }
        return affected;
      }

      case 'startBuild':
        return this.handleStartBuild(cmd.faction, cmd.typeId);

      case 'cancelBuild':
        return this.handleCancelBuild(cmd.faction, cmd.category, cmd.typeId);

      case 'placeBuilding':
        return this.handlePlaceBuilding(cmd.faction, cmd.buildingType, cmd.tileX, cmd.tileZ);

      case 'sellBuilding':
        return this.handleSellBuilding(cmd.faction, cmd.buildingId);

      case 'repairBuilding':
        return this.handleRepairBuilding(cmd.faction, cmd.buildingId);

      case 'fireSuperweapon':
        return this.handleFireSuperweapon(cmd.faction, cmd.superweaponId, cmd.target);

      case 'setRallyPoint': {
        const b = this.buildings.find((x) => x.id === cmd.buildingId);
        if (!b) return false;
        b.rallyPoint = { x: cmd.target.x, z: cmd.target.z };
        return true;
      }
    }
  }

  canPlaceBuilding(
    faction: Faction,
    buildingType: BuildingTypeId,
    tileX: number,
    tileZ: number
  ): boolean {
    const def = BUILDINGS[buildingType];
    if (!def || def.faction !== faction) return false;
    const [fw, fh] = def.footprint;

    if (tileX < 0 || tileZ < 0 || tileX + fw > this.map.width || tileZ + fh > this.map.height) {
      return false;
    }

    this.syncOccupancy();

    // Every footprint tile must be buildable, passable, and unoccupied
    for (let dz = 0; dz < fh; dz++) {
      for (let dx = 0; dx < fw; dx++) {
        const tx = tileX + dx;
        const tz = tileZ + dz;
        const idx = tz * this.map.width + tx;
        const cell = this.map.cells[idx];
        if (!cell || !cell.buildable || !cell.passable || this.occupancy[idx] !== 0) {
          return false;
        }
      }
    }

    const center = buildingCenterWorld(this.map, tileX, tileZ, def.footprint);
    const halfW = fw * this.map.tileSize * 0.5;
    const halfH = fh * this.map.tileSize * 0.5;

    // Ensure no ground unit is blocked inside the footprint
    for (let i = 0; i < this.units.length; i++) {
      const u = this.units[i];
      if (u.isAir) continue;
      if (
        Math.abs(u.position.x - center.x) < halfW + UNITS[u.type].radius * 0.45 &&
        Math.abs(u.position.z - center.z) < halfH + UNITS[u.type].radius * 0.45
      ) {
        return false;
      }
    }

    // Must be within build radius of at least one friendly structure
    const friendlyBuildings = this.buildings.filter((b) => b.faction === faction);
    if (friendlyBuildings.length === 0) return false;

    for (let i = 0; i < friendlyBuildings.length; i++) {
      const fb = friendlyBuildings[i];
      const fbDef = BUILDINGS[fb.type];
      const d = dist2D(center.x, center.z, fb.position.x, fb.position.z);
      if (d <= fbDef.buildRadius) {
        return true;
      }
    }

    return false;
  }

  getSnapshot(): SimulationSnapshot {
    const lights = collectDynamicLights(
      this.map,
      this.units,
      this.buildings,
      this.projectiles,
      this.beams,
      this.explosions,
      this.time
    );

    return {
      time: this.time,
      tick: this.tick,
      mode: this.mode,
      playerFaction: this.playerFaction,
      map: this.map,
      players: {
        allies: this.clonePlayer(this.players.allies),
        soviet: this.clonePlayer(this.players.soviet),
      },
      units: this.units.map((u) => ({
        ...u,
        position: { ...u.position },
        velocity: { ...u.velocity },
        targetPos: u.targetPos ? { ...u.targetPos } : null,
        path: u.path.map((p) => ({ ...p })),
      })),
      buildings: this.buildings.map((b) => ({
        ...b,
        footprint: [b.footprint[0], b.footprint[1]],
        position: { ...b.position },
        rallyPoint: b.rallyPoint ? { ...b.rallyPoint } : null,
      })),
      projectiles: this.projectiles.map((p) => ({
        ...p,
        position: { ...p.position },
        startPos: { ...p.startPos },
        targetPos: { ...p.targetPos },
        velocity: { ...p.velocity },
      })),
      beams: this.beams.map((b) => ({
        ...b,
        points: b.points.map((pt) => ({ ...pt })),
        color: [...b.color],
      })),
      explosions: this.explosions.map((e) => ({
        ...e,
        position: { ...e.position },
        color: [...e.color],
      })),
      lights,
      fogOfWar: this.fogOfWar,
      selectedIds: [...this.selectedIds],
      buildPlacement: this.buildPlacement ? { ...this.buildPlacement } : null,
      winner: this.winner,
    };
  }

  drainAudioEvents(): AudioEvent[] {
    if (this.audioQueue.length === 0) return [];
    const out = this.audioQueue;
    this.audioQueue = [];
    return out;
  }

  // ==========================================================================
  // Fixed-Timestep Core Tick
  // ==========================================================================

  private stepFixed(dt: number): void {
    this.time += dt;
    this.tick += 1;

    this.syncOccupancy();

    // 1. Update buildings (unfolding construction animation & active repairs)
    this.updateBuildings(dt);

    // 2. Update production queues & superweapon timers for both factions
    this.updateProduction('allies', dt);
    this.updateProduction('soviet', dt);
    this.updateSuperweapons('allies', dt);
    this.updateSuperweapons('soviet', dt);

    // 3. Update unit orders, autonomous harvesters, and movement/steering
    this.updateUnits(dt);

    // 4. Update combat, Prism chaining, Tesla arcs, projectiles, explosions & cleanup
    const combatCtx = this.createCombatContext();
    updateCombat(dt, combatCtx);
    this.units = combatCtx.units;
    this.buildings = combatCtx.buildings;
    this.projectiles = combatCtx.projectiles;
    this.beams = combatCtx.beams;
    this.explosions = combatCtx.explosions;

    // Prune dead IDs from current selection
    if (this.selectedIds.length > 0) {
      const alive = new Set<EntityId>();
      for (const u of this.units) alive.add(u.id);
      for (const b of this.buildings) alive.add(b.id);
      this.selectedIds = this.selectedIds.filter((id) => alive.has(id));
    }

    // 5. Mode-specific AI / Showcase director
    if (this.mode === 'skirmish') {
      const aiHost = this.createAIHost();
      if (this.players.allies.isAI) this.ai.update('allies', aiHost);
      if (this.players.soviet.isAI) this.ai.update('soviet', aiHost);
      if (this.tick % 6 === 0) {
        this.updateFogOfWar();
      }
      this.checkVictoryCondition();
    } else {
      this.showcaseDirector.update(this.createShowcaseHost());
    }
  }

  // ==========================================================================
  // Initialization & Helpers
  // ==========================================================================

  private resetWorld(map: MapData, mode: GameMode, playerFaction: Faction, seed: number): void {
    this.map = map;
    this.mode = mode;
    this.playerFaction = playerFaction;
    this.time = 0;
    this.tick = 0;
    this.accumulator = 0;
    this.nextEntityId = 1;
    this.rng = new SeededRNG(seed * 7919 + 17);

    this.units = [];
    this.buildings = [];
    this.projectiles = [];
    this.beams = [];
    this.explosions = [];
    this.selectedIds = [];
    this.buildPlacement = null;
    this.winner = null;
    this.audioQueue = [];

    this.fogOfWar = new Uint8Array(map.width * map.height);
    this.occupancy = new Uint8Array(map.width * map.height);
    this.occupancyDirty = true;

    this.players = {
      allies: createEmptyPlayer('allies', false, 5000),
      soviet: createEmptyPlayer('soviet', true, 5000),
    };
    this.ai.reset();
  }

  private setupSkirmishStart(faction: Faction): void {
    const spawn = this.resolveSpawnWorld(faction);
    const conyardType: BuildingTypeId = faction === 'allies' ? 'allied_conyard' : 'soviet_conyard';
    const spawnTile = worldToTile(this.map, spawn.x, spawn.z);
    const [fw, fh] = BUILDINGS[conyardType].footprint;

    const spot = findNearestBuildableFootprint(
      this.map,
      this.buildings,
      conyardType,
      spawnTile.tx - Math.floor(fw / 2),
      spawnTile.tz - Math.floor(fh / 2),
      16
    );
    const cy = spot
      ? this.spawnBuildingInternal(faction, conyardType, spot.tx, spot.tz, 1.0)
      : this.spawnBuildingInternal(faction, conyardType, clamp(spawnTile.tx, 1, this.map.width - fw - 1), clamp(spawnTile.tz, 1, this.map.height - fh - 1), 1.0);

    const enemySpawn = this.resolveSpawnWorld(faction === 'allies' ? 'soviet' : 'allies');
    const dirX = enemySpawn.x - cy.position.x;
    const dirZ = enemySpawn.z - cy.position.z;
    const facing = Math.atan2(dirX, dirZ);
    const len = Math.max(1, Math.hypot(dirX, dirZ));
    const ux = dirX / len;
    const uz = dirZ / len;
    const px = -uz;
    const pz = ux;

    // Starter tactical force in front of Construction Yard
    const starterSpecs: Array<{ type: UnitTypeId; fwd: number; side: number }> =
      faction === 'allies'
        ? [
            { type: 'grizzly', fwd: 7.5, side: -2.5 },
            { type: 'grizzly', fwd: 7.5, side: 2.5 },
            { type: 'gi', fwd: 9.2, side: -2.0 },
            { type: 'gi', fwd: 9.5, side: 0.0 },
            { type: 'gi', fwd: 9.2, side: 2.0 },
          ]
        : [
            { type: 'rhino', fwd: 7.5, side: -2.5 },
            { type: 'rhino', fwd: 7.5, side: 2.5 },
            { type: 'conscript', fwd: 9.2, side: -3.0 },
            { type: 'conscript', fwd: 9.5, side: -1.0 },
            { type: 'conscript', fwd: 9.5, side: 1.0 },
            { type: 'conscript', fwd: 9.2, side: 3.0 },
          ];

    this.syncOccupancy();
    for (const spec of starterSpecs) {
      const rawX = cy.position.x + ux * spec.fwd + px * spec.side;
      const rawZ = cy.position.z + uz * spec.fwd + pz * spec.side;
      const t = worldToTile(this.map, rawX, rawZ);
      const pass = findNearestPassableTile(this.map, t.tx, t.tz, this.occupancy, 8);
      const pos = pass ? tileToWorld(this.map, pass.tx, pass.tz) : { x: rawX, z: rawZ };
      this.spawnUnitInternal(faction, spec.type, pos, facing);
    }
  }

  /**
   * Resolves a faction spawn point safely into world coordinates.
   */
  private resolveSpawnWorld(faction: Faction): Vec2 {
    const raw = this.map.spawnPoints[faction];
    const worldW = this.map.width * this.map.tileSize;
    const worldH = this.map.height * this.map.tileSize;
    return {
      x: clamp(raw.x, this.map.tileSize * 2, worldW - this.map.tileSize * 2),
      z: clamp(raw.z, this.map.tileSize * 2, worldH - this.map.tileSize * 2),
    };
  }

  private syncOccupancy(): void {
    if (!this.occupancyDirty) return;
    this.occupancy = buildOccupancyGrid(this.map, this.buildings);
    this.occupancyDirty = false;
  }

  private getOwnedBuildingTypes(faction: Faction): Set<BuildingTypeId> {
    const set = new Set<BuildingTypeId>();
    for (let i = 0; i < this.buildings.length; i++) {
      const b = this.buildings[i];
      if (b.faction === faction && b.hp > 0) {
        set.add(b.type);
      }
    }
    return set;
  }

  private emitAudio(event: AudioEvent): void {
    this.audioQueue.push(event);
  }

  private spawnBuildingInternal(
    faction: Faction,
    type: BuildingTypeId,
    tileX: number,
    tileZ: number,
    buildProgress = 0.05
  ): BuildingState {
    const def = BUILDINGS[type];
    const pos = buildingCenterWorld(this.map, tileX, tileZ, def.footprint);
    const enemySpawn = this.resolveSpawnWorld(faction === 'allies' ? 'soviet' : 'allies');
    const facing = Math.atan2(enemySpawn.x - pos.x, enemySpawn.z - pos.z);

    // Default rally point slightly toward enemy front
    const rLen = Math.max(1, Math.hypot(enemySpawn.x - pos.x, enemySpawn.z - pos.z));
    const rallyDist = Math.max(def.footprint[0], def.footprint[1]) * this.map.tileSize * 0.75 + 4.0;
    const rallyPoint: Vec2 | null =
      type.includes('barracks') || type.includes('warfactory')
        ? {
            x: clamp(pos.x + ((enemySpawn.x - pos.x) / rLen) * rallyDist, 2, this.map.width * this.map.tileSize - 2),
            z: clamp(pos.z + ((enemySpawn.z - pos.z) / rLen) * rallyDist, 2, this.map.height * this.map.tileSize - 2),
          }
        : null;

    const building: BuildingState = {
      id: this.nextEntityId++,
      type,
      faction,
      tileX,
      tileZ,
      footprint: [def.footprint[0], def.footprint[1]],
      position: pos,
      rotationY: 0,
      turretRotationY: facing,
      hp: def.maxHp,
      maxHp: def.maxHp,
      buildProgress,
      powered: !def.requiresPower || !this.players[faction].lowPower,
      repairing: false,
      cooldown: 0,
      rallyPoint,
      animPhase: this.rng.range(0, Math.PI * 2),
      flashTimer: 0,
    };

    this.buildings.push(building);
    this.occupancyDirty = true;

    // Register superweapon facility if applicable
    if (def.superweaponId) {
      const swDef = SUPERWEAPONS[def.superweaponId];
      const existing = this.players[faction].superweapons.find((s) => s.id === def.superweaponId);
      if (existing) {
        existing.buildingId = building.id;
      } else {
        this.players[faction].superweapons.push({
          id: def.superweaponId,
          faction,
          buildingId: building.id,
          charge: 0,
          chargeTime: swDef.chargeTime,
          ready: false,
          active: false,
        });
      }
    }

    return building;
  }

  private spawnUnitInternal(
    faction: Faction,
    type: UnitTypeId,
    worldPos: Vec2,
    rotationY = 0
  ): UnitState {
    const def = UNITS[type];
    const groundY = Math.max(this.map.waterLevel, getTerrainHeight(this.map, worldPos.x, worldPos.z));
    const unit: UnitState = {
      id: this.nextEntityId++,
      type,
      faction,
      position: {
        x: worldPos.x,
        y: def.isAir ? groundY + def.altitude : getTerrainHeight(this.map, worldPos.x, worldPos.z),
        z: worldPos.z,
      },
      velocity: { x: 0, y: 0, z: 0 },
      rotationY,
      turretRotationY: rotationY,
      hp: def.maxHp,
      maxHp: def.maxHp,
      veterancy: 0,
      kills: 0,
      order: def.isHarvester ? 'harvest' : 'idle',
      targetId: null,
      targetPos: null,
      path: [],
      cooldown: 0,
      deployed: false,
      cargo: 0,
      maxCargo: def.harvestCapacity ?? 0,
      altitude: def.altitude,
      isAir: def.isAir,
      flashTimer: 0,
    };

    this.units.push(unit);
    return unit;
  }

  // ==========================================================================
  // Command Handlers
  // ==========================================================================

  private handleMoveCommand(unitIds: EntityId[], target: Vec2, attackMove: boolean): boolean {
    if (unitIds.length === 0) return false;
    this.syncOccupancy();

    const idSet = new Set(unitIds);
    const matching = this.units.filter((u) => idSet.has(u.id));
    if (matching.length === 0) return false;

    // Slight formation offsets when moving multiple units together
    const cols = Math.ceil(Math.sqrt(matching.length));
    const spacing = 2.4;

    for (let i = 0; i < matching.length; i++) {
      const u = matching[i];
      if (u.deployed) u.deployed = false;

      const row = Math.floor(i / cols);
      const col = i % cols;
      const offsetX = matching.length > 1 ? (col - (cols - 1) * 0.5) * spacing : 0;
      const offsetZ = matching.length > 1 ? (row - (Math.ceil(matching.length / cols) - 1) * 0.5) * spacing : 0;

      const dest: Vec2 = { x: target.x + offsetX, z: target.z + offsetZ };
      const path = findPath(
        this.map,
        { x: u.position.x, z: u.position.z },
        dest,
        this.occupancy,
        u.isAir
      );

      u.order = attackMove ? 'attack_move' : 'move';
      u.targetId = null;
      u.targetPos = dest;
      u.path = path;
    }

    return true;
  }

  private handleAttackCommand(unitIds: EntityId[], targetId: EntityId): boolean {
    if (unitIds.length === 0) return false;
    const ctx = this.createCombatContext();
    const target = findEntityById(targetId, ctx);
    if (!target) return false;

    this.syncOccupancy();
    const idSet = new Set(unitIds);
    let affected = false;

    for (const u of this.units) {
      if (!idSet.has(u.id)) continue;
      if (target.faction === u.faction) continue;
      u.order = 'attack';
      u.targetId = targetId;
      u.targetPos = { x: target.pos.x, z: target.pos.z };
      if (!u.deployed) {
        u.path = findPath(
          this.map,
          { x: u.position.x, z: u.position.z },
          u.targetPos,
          this.occupancy,
          u.isAir
        );
      }
      affected = true;
    }

    return affected;
  }

  private handleStartBuild(faction: Faction, typeId: EntityTypeId): boolean {
    const def = getEntityDef(typeId);
    if (!def || def.faction !== faction) return false;

    const owned = this.getOwnedBuildingTypes(faction);
    if (!hasPrerequisites(typeId, owned)) return false;

    const player = this.players[faction];
    const queue = player.buildQueues[def.category];

    // Classic RA2: 1 active structure or defense build per category at a time
    if (def.category === 'structures' || def.category === 'defenses') {
      if (queue.length > 0) return false;
    } else if (queue.length >= 10) {
      return false;
    }

    const item: ProductionItem = {
      typeId,
      category: def.category,
      progress: 0,
      buildTime: def.buildTime,
      cost: def.cost,
      readyToPlace: false,
      paused: false,
    };
    queue.push(item);
    return true;
  }

  private handleCancelBuild(
    faction: Faction,
    category: BuildCategory,
    typeId?: EntityTypeId
  ): boolean {
    const player = this.players[faction];
    const queue = player.buildQueues[category];
    if (queue.length === 0) return false;

    let idx = queue.length - 1;
    if (typeId) {
      for (let i = queue.length - 1; i >= 0; i--) {
        if (queue[i].typeId === typeId) {
          idx = i;
          break;
        }
      }
    }

    const [removed] = queue.splice(idx, 1);
    if (!removed) return false;

    // Refund spent credits
    const spent = Math.round(removed.cost * removed.progress);
    player.credits += spent;
    return true;
  }

  private handlePlaceBuilding(
    faction: Faction,
    buildingType: BuildingTypeId,
    tileX: number,
    tileZ: number
  ): boolean {
    if (!isBuildingType(buildingType)) return false;
    const def = BUILDINGS[buildingType];
    if (def.faction !== faction) return false;

    const player = this.players[faction];
    const queue = player.buildQueues[def.category];
    const readyItem = queue[0];
    if (!readyItem || !readyItem.readyToPlace || readyItem.typeId !== buildingType) {
      return false;
    }

    if (!this.canPlaceBuilding(faction, buildingType, tileX, tileZ)) {
      return false;
    }

    queue.shift();
    const building = this.spawnBuildingInternal(faction, buildingType, tileX, tileZ, 0.05);
    this.syncOccupancy();
    this.recalculatePowerGrid(faction, true);

    // Free Harvester upon placing an Ore Refinery!
    if (def.spawnsHarvester) {
      const spawnTile = findNearestPassableTile(
        this.map,
        tileX + Math.floor(def.footprint[0] / 2),
        tileZ + def.footprint[1],
        this.occupancy,
        8
      );
      const spawnWorld = spawnTile
        ? tileToWorld(this.map, spawnTile.tx, spawnTile.tz)
        : { x: building.position.x, z: building.position.z + 4.5 };
      const harv = this.spawnUnitInternal(faction, def.spawnsHarvester, spawnWorld);
      harv.order = 'harvest';
      player.unitsBuilt += 1;
    }

    this.emitAudio({
      type: 'place_building',
      position: { ...building.position },
      faction,
      intensity: 0.9,
    });

    if (this.mode === 'skirmish') {
      this.updateFogOfWar();
    }
    return true;
  }

  private handleSellBuilding(faction: Faction, buildingId: EntityId): boolean {
    const idx = this.buildings.findIndex((b) => b.id === buildingId && b.faction === faction);
    if (idx === -1) return false;

    const [removed] = this.buildings.splice(idx, 1);
    const def = BUILDINGS[removed.type];
    const refund = Math.round(def.cost * 0.5);
    this.players[faction].credits += refund;

    this.onBuildingRemovedCleanup(removed);
    this.emitAudio({
      type: 'sell',
      position: { ...removed.position },
      faction,
      intensity: 0.7,
    });
    return true;
  }

  private handleRepairBuilding(faction: Faction, buildingId: EntityId): boolean {
    const b = this.buildings.find((x) => x.id === buildingId && x.faction === faction);
    if (!b) return false;
    if (b.repairing) {
      b.repairing = false;
      return true;
    }
    if (b.hp >= b.maxHp) return false;
    b.repairing = true;
    return true;
  }

  private handleFireSuperweapon(
    faction: Faction,
    superweaponId: SuperweaponId,
    target: Vec2
  ): boolean {
    const player = this.players[faction];
    const sw = player.superweapons.find((s) => s.id === superweaponId);
    if (!sw || !sw.ready) return false;

    sw.ready = false;
    sw.charge = 0;
    sw.active = true;

    const ctx = this.createCombatContext();
    executeSuperweaponStrike(superweaponId, faction, target, ctx);
    this.units = ctx.units;
    this.buildings = ctx.buildings;
    this.projectiles = ctx.projectiles;
    this.beams = ctx.beams;
    this.explosions = ctx.explosions;
    sw.active = false;
    return true;
  }

  // ==========================================================================
  // Subsystems: Power Grid, Production, Buildings, Harvesters, Units, Fog
  // ==========================================================================

  private onBuildingRemovedCleanup(removed: BuildingState): void {
    this.occupancyDirty = true;
    this.syncOccupancy();

    // Unlink superweapon if facility was destroyed/sold
    const def = BUILDINGS[removed.type];
    if (def.superweaponId) {
      const player = this.players[removed.faction];
      const replacement = this.buildings.find(
        (b) => b.faction === removed.faction && b.type === removed.type && b.hp > 0
      );
      if (replacement) {
        const sw = player.superweapons.find((s) => s.id === def.superweaponId);
        if (sw) sw.buildingId = replacement.id;
      } else {
        player.superweapons = player.superweapons.filter((s) => s.id !== def.superweaponId);
      }
    }

    this.recalculatePowerGrid(removed.faction, true);
  }

  private recalculatePowerGrid(faction: Faction, emitAlerts: boolean): void {
    const player = this.players[faction];
    const wasLow = player.lowPower;
    let generated = 0;
    let consumed = 0;

    for (let i = 0; i < this.buildings.length; i++) {
      const b = this.buildings[i];
      if (b.faction !== faction || b.hp <= 0) continue;
      const p = BUILDINGS[b.type].power;
      if (p >= 0) generated += p;
      else consumed += Math.abs(p);
    }

    player.powerGenerated = generated;
    player.powerConsumed = consumed;
    player.lowPower = generated < consumed;

    for (let i = 0; i < this.buildings.length; i++) {
      const b = this.buildings[i];
      if (b.faction !== faction) continue;
      const def = BUILDINGS[b.type];
      b.powered = !def.requiresPower || !player.lowPower;
    }

    if (emitAlerts && !wasLow && player.lowPower) {
      this.emitAudio({
        type: 'low_power',
        faction,
        voiceLine: 'Low power',
      });
    }
  }

  private updateBuildings(dt: number): void {
    for (let i = 0; i < this.buildings.length; i++) {
      const b = this.buildings[i];
      b.animPhase += dt;

      // Construction unfolding animation (~0.8s)
      if (b.buildProgress < 1) {
        b.buildProgress = Math.min(1, b.buildProgress + dt * 1.25);
      }

      // Active building repair
      if (b.repairing) {
        const player = this.players[b.faction];
        if (b.hp >= b.maxHp || player.credits <= 0) {
          b.repairing = false;
        } else {
          const def = BUILDINGS[b.type];
          const healAmount = Math.min(b.maxHp - b.hp, 38 * dt);
          const costPerHp = (def.cost * 0.35) / def.maxHp;
          const repairCost = healAmount * costPerHp;
          if (player.credits >= repairCost) {
            player.credits -= repairCost;
            b.hp = Math.min(b.maxHp, b.hp + healAmount);
          } else {
            const affordableHp = player.credits / Math.max(0.001, costPerHp);
            b.hp = Math.min(b.maxHp, b.hp + affordableHp);
            player.credits = 0;
            b.repairing = false;
          }
          if (b.hp >= b.maxHp) b.repairing = false;
        }
      }
    }
  }

  private updateProduction(faction: Faction, dt: number): void {
    const player = this.players[faction];
    if (player.defeated) return;

    const speedMul = player.lowPower ? 0.5 : 1.0;
    const categories: BuildCategory[] = ['structures', 'defenses', 'infantry', 'vehicles'];

    for (let c = 0; c < categories.length; c++) {
      const cat = categories[c];
      const queue = player.buildQueues[cat];
      if (queue.length === 0) continue;

      const head = queue[0];
      if (head.readyToPlace || head.paused) continue;
      if (player.credits <= 0) continue;

      const desiredDp = Math.min(1 - head.progress, (dt * speedMul) / Math.max(0.1, head.buildTime));
      const neededCredits = desiredDp * head.cost;
      let actualDp = desiredDp;

      if (player.credits >= neededCredits) {
        player.credits -= neededCredits;
      } else {
        actualDp = player.credits / Math.max(1, head.cost);
        player.credits = 0;
      }

      head.progress = Math.min(1, head.progress + actualDp);

      if (head.progress >= 0.9999) {
        head.progress = 1;
        if (isBuildingType(head.typeId)) {
          head.readyToPlace = true;
          this.emitAudio({
            type: 'construction_complete',
            faction,
            voiceLine: 'Construction complete',
          });
        } else if (isUnitType(head.typeId)) {
          queue.shift();
          this.spawnProducedUnit(faction, head.typeId);
        }
      }
    }
  }

  private spawnProducedUnit(faction: Faction, typeId: UnitTypeId): void {
    const def = UNITS[typeId];
    const factoryType: BuildingTypeId =
      def.category === 'infantry'
        ? faction === 'allies'
          ? 'allied_barracks'
          : 'soviet_barracks'
        : faction === 'allies'
          ? 'allied_warfactory'
          : 'soviet_warfactory';

    const factory =
      this.buildings.find((b) => b.faction === faction && b.type === factoryType) ??
      this.buildings.find((b) => b.faction === faction);
    if (!factory) return;

    this.syncOccupancy();
    const factoryTile = worldToTile(this.map, factory.position.x, factory.position.z);
    const exitTile = def.isAir
      ? factoryTile
      : findNearestPassableTile(
          this.map,
          factoryTile.tx,
          factoryTile.tz + Math.ceil(factory.footprint[1] / 2) + 1,
          this.occupancy,
          10
        );

    const spawnWorld = exitTile
      ? tileToWorld(this.map, exitTile.tx, exitTile.tz)
      : { x: factory.position.x + 4, z: factory.position.z + 4 };

    const unit = this.spawnUnitInternal(faction, typeId, spawnWorld, factory.turretRotationY);
    this.players[faction].unitsBuilt += 1;

    if (!def.isHarvester && factory.rallyPoint) {
      unit.order = 'move';
      unit.targetPos = { ...factory.rallyPoint };
      unit.path = findPath(this.map, spawnWorld, factory.rallyPoint, this.occupancy, unit.isAir);
    }

    this.emitAudio({
      type: 'unit_ready',
      position: { ...unit.position },
      faction,
      voiceLine: 'Unit ready',
    });

    if (typeId === 'kirov') {
      this.emitAudio({
        type: 'kirov_reporting',
        position: { ...unit.position },
        faction,
        voiceLine: 'Kirov reporting',
      });
    }
  }

  private updateSuperweapons(faction: Faction, dt: number): void {
    const player = this.players[faction];
    for (let i = 0; i < player.superweapons.length; i++) {
      const sw = player.superweapons[i];
      if (sw.ready) continue;
      const facility = this.buildings.find((b) => b.id === sw.buildingId && b.hp > 0);
      if (!facility || !facility.powered || facility.buildProgress < 1) continue;

      sw.charge = Math.min(sw.chargeTime, sw.charge + dt);
      if (sw.charge >= sw.chargeTime) {
        sw.ready = true;
        this.emitAudio({
          type: 'superweapon_ready',
          position: { ...facility.position },
          faction,
          voiceLine: 'Superweapon ready',
        });
      }
    }
  }

  private updateUnits(dt: number): void {
    const combatCtx = this.createCombatContext();

    for (let i = 0; i < this.units.length; i++) {
      const u = this.units[i];
      if (u.hp <= 0) continue;

      const def = UNITS[u.type];
      if (def.isHarvester) {
        this.updateHarvester(u, dt);
        continue;
      }

      // Handle attack / attack-move target chasing
      if (u.order === 'attack' && u.targetId !== null) {
        const target = findEntityById(u.targetId, combatCtx);
        if (!target) {
          u.targetId = null;
          u.order = 'idle';
          u.path = [];
        } else {
          const weaponRange = def.weapon?.range ?? def.secondaryWeapon?.range ?? 6;
          const dist = Math.max(
            0,
            dist2D(u.position.x, u.position.z, target.pos.x, target.pos.z) - target.radius
          );
          if (dist <= weaponRange * 0.88) {
            // Stop and engage cleanly
            u.path = [];
          } else if (
            u.path.length === 0 ||
            (this.tick % 20 === u.id % 20 &&
              dist2D(
                u.path[u.path.length - 1].x,
                u.path[u.path.length - 1].z,
                target.pos.x,
                target.pos.z
              ) > 2.5)
          ) {
            u.path = findPath(
              this.map,
              { x: u.position.x, z: u.position.z },
              { x: target.pos.x, z: target.pos.z },
              this.occupancy,
              u.isAir
            );
          }
        }
      } else if (u.order === 'attack_move') {
        const threat = findBestTargetForUnit(u, combatCtx);
        if (threat) {
          const weaponRange = def.weapon?.range ?? def.secondaryWeapon?.range ?? 6;
          const d = dist2D(u.position.x, u.position.z, threat.pos.x, threat.pos.z);
          if (d <= weaponRange * 0.92) {
            // Pause briefly to fire at enemy in range
            u.velocity.x = 0;
            u.velocity.z = 0;
            continue;
          }
        }
      }

      const reached = stepUnitMovement(u, this.units, this.map, this.occupancy, dt);
      if (reached) {
        if (u.order === 'move' || u.order === 'attack_move') {
          u.order = 'idle';
          u.targetPos = null;
        }
      }
    }
  }

  private updateHarvester(unit: UnitState, dt: number): void {
    const def = UNITS[unit.type];
    const capacity = def.harvestCapacity ?? 600;
    const rate = def.harvestRate ?? 100;
    const player = this.players[unit.faction];

    if (unit.order === 'idle') {
      unit.order = unit.cargo >= capacity ? 'return_ore' : 'harvest';
    }

    if (unit.order === 'harvest') {
      if (unit.cargo >= capacity) {
        unit.order = 'return_ore';
        unit.path = [];
      } else {
        const curTile = worldToTile(this.map, unit.position.x, unit.position.z);
        const oreCell = this.findAdjacentOreCell(curTile.tx, curTile.tz);
        if (oreCell) {
          // Actively mine ore / gems!
          unit.path = [];
          unit.velocity.x = 0;
          unit.velocity.z = 0;

          const want = Math.min(capacity - unit.cargo, rate * dt);
          if (oreCell.gemAmount > 0) {
            const rawTaken = Math.min(oreCell.gemAmount, want * 0.5);
            oreCell.gemAmount -= rawTaken;
            unit.cargo = Math.min(capacity, unit.cargo + rawTaken * 2.0);
          } else if (oreCell.oreAmount > 0) {
            const rawTaken = Math.min(oreCell.oreAmount, want);
            oreCell.oreAmount -= rawTaken;
            unit.cargo = Math.min(capacity, unit.cargo + rawTaken);
          }

          if (this.tick % 90 === unit.id % 90) {
            this.emitAudio({
              type: 'harvest',
              position: { ...unit.position },
              faction: unit.faction,
              intensity: 0.4,
            });
          }

          if (unit.cargo >= capacity) {
            unit.order = 'return_ore';
            unit.path = [];
          }
          return;
        }

        // Navigate to nearest ore field
        if (unit.path.length === 0) {
          const targetTile = this.findNearestOreTile(unit.position.x, unit.position.z);
          if (targetTile) {
            const dest = tileToWorld(this.map, targetTile.tx, targetTile.tz);
            unit.targetPos = dest;
            unit.path = findPath(
              this.map,
              { x: unit.position.x, z: unit.position.z },
              dest,
              this.occupancy,
              false
            );
          } else if (unit.cargo > 0) {
            unit.order = 'return_ore';
          }
        }
      }
    }

    if (unit.order === 'return_ore') {
      const refType: BuildingTypeId =
        unit.faction === 'allies' ? 'allied_refinery' : 'soviet_refinery';
      let nearestRef: BuildingState | null = null;
      let bestDistSq = Infinity;

      for (let i = 0; i < this.buildings.length; i++) {
        const b = this.buildings[i];
        if (b.faction !== unit.faction || b.type !== refType || b.hp <= 0) continue;
        const dSq = dist2DSq(unit.position.x, unit.position.z, b.position.x, b.position.z);
        if (dSq < bestDistSq) {
          bestDistSq = dSq;
          nearestRef = b;
        }
      }

      if (nearestRef) {
        const dockRadius =
          Math.max(nearestRef.footprint[0], nearestRef.footprint[1]) * this.map.tileSize * 0.55 +
          2.6;
        if (Math.sqrt(bestDistSq) <= dockRadius) {
          // Unload credits into faction treasury!
          const payout = Math.round(unit.cargo);
          if (payout > 0) {
            player.credits += payout;
            this.emitAudio({
              type: 'harvest',
              position: { ...nearestRef.position },
              faction: unit.faction,
              intensity: 0.75,
            });
          }
          unit.cargo = 0;
          unit.order = 'harvest';
          unit.path = [];
          return;
        }

        if (unit.path.length === 0) {
          const refTile = worldToTile(this.map, nearestRef.position.x, nearestRef.position.z);
          const dockTile = findNearestPassableTile(this.map, refTile.tx, refTile.tz, this.occupancy, 8);
          if (dockTile) {
            const dest = tileToWorld(this.map, dockTile.tx, dockTile.tz);
            unit.targetPos = dest;
            unit.path = findPath(
              this.map,
              { x: unit.position.x, z: unit.position.z },
              dest,
              this.occupancy,
              false
            );
          }
        }
      }
    }

    stepUnitMovement(unit, this.units, this.map, this.occupancy, dt);
  }

  private findAdjacentOreCell(tx: number, tz: number): TerrainCell | null {
    for (let dz = -1; dz <= 1; dz++) {
      for (let dx = -1; dx <= 1; dx++) {
        const cell = getCell(this.map, tx + dx, tz + dz);
        if (cell && (cell.gemAmount > 0 || cell.oreAmount > 0)) {
          return cell;
        }
      }
    }
    return null;
  }

  private findNearestOreTile(x: number, z: number): { tx: number; tz: number } | null {
    let best: { tx: number; tz: number } | null = null;
    let bestDistSq = Infinity;

    for (let tz = 0; tz < this.map.height; tz++) {
      for (let tx = 0; tx < this.map.width; tx++) {
        const cell = this.map.cells[tz * this.map.width + tx];
        if (!cell || !cell.passable || (cell.oreAmount <= 0 && cell.gemAmount <= 0)) continue;
        if (!isTilePassable(this.map, tx, tz, this.occupancy)) continue;
        const w = tileToWorld(this.map, tx, tz);
        const dSq = dist2DSq(x, z, w.x, w.z) * (cell.gemAmount > 0 ? 0.8 : 1.0);
        if (dSq < bestDistSq) {
          bestDistSq = dSq;
          best = { tx, tz };
        }
      }
    }
    return best;
  }

  private updateFogOfWar(): void {
    const total = this.map.width * this.map.height;
    if (this.fogOfWar.length !== total) {
      this.fogOfWar = new Uint8Array(total);
    }

    // Demote visible -> shrouded
    for (let i = 0; i < total; i++) {
      if (this.fogOfWar[i] === 2) this.fogOfWar[i] = 1;
    }

    const revealCircle = (wx: number, wz: number, sightWorld: number): void => {
      const rTiles = Math.ceil(sightWorld / this.map.tileSize);
      const center = worldToTile(this.map, wx, wz);
      const rSq = sightWorld * sightWorld;

      const minZ = Math.max(0, center.tz - rTiles);
      const maxZ = Math.min(this.map.height - 1, center.tz + rTiles);
      const minX = Math.max(0, center.tx - rTiles);
      const maxX = Math.min(this.map.width - 1, center.tx + rTiles);

      for (let tz = minZ; tz <= maxZ; tz++) {
        const wzTile = (tz + 0.5) * this.map.tileSize;
        const row = tz * this.map.width;
        for (let tx = minX; tx <= maxX; tx++) {
          const wxTile = (tx + 0.5) * this.map.tileSize;
          if (dist2DSq(wx, wz, wxTile, wzTile) <= rSq) {
            this.fogOfWar[row + tx] = 2;
          }
        }
      }
    };

    for (let i = 0; i < this.units.length; i++) {
      const u = this.units[i];
      if (u.faction !== this.playerFaction) continue;
      revealCircle(u.position.x, u.position.z, UNITS[u.type].sightRange);
    }
    for (let i = 0; i < this.buildings.length; i++) {
      const b = this.buildings[i];
      if (b.faction !== this.playerFaction) continue;
      revealCircle(b.position.x, b.position.z, BUILDINGS[b.type].sightRange);
    }
  }

  private checkVictoryCondition(): void {
    if (this.winner !== null) return;
    const factions: Faction[] = ['allies', 'soviet'];
    for (const f of factions) {
      const hasBuildings = this.buildings.some((b) => b.faction === f && b.hp > 0);
      const hasUnits = this.units.some((u) => u.faction === f && u.hp > 0);
      if (!hasBuildings && !hasUnits) {
        this.players[f].defeated = true;
        this.winner = f === 'allies' ? 'soviet' : 'allies';
        const playerWon = this.winner === this.playerFaction;
        this.emitAudio({
          type: playerWon ? 'victory' : 'defeat',
          faction: this.playerFaction,
          voiceLine: playerWon ? 'Mission accomplished' : 'Mission failed',
        });
        break;
      }
    }
  }

  // ==========================================================================
  // Adapter Contexts
  // ==========================================================================

  private createCombatContext(): CombatContext {
    return {
      time: this.time,
      map: this.map,
      players: this.players,
      units: this.units,
      buildings: this.buildings,
      projectiles: this.projectiles,
      beams: this.beams,
      explosions: this.explosions,
      rng: this.rng,
      nextId: () => this.nextEntityId++,
      emitAudio: (ev) => this.emitAudio(ev),
      onBuildingDestroyed: (b) => this.onBuildingRemovedCleanup(b),
    };
  }

  private createAIHost(): SkirmishAIHost {
    return {
      time: this.time,
      map: this.map,
      getPlayer: (f) => this.players[f],
      getUnits: () => this.units,
      getBuildings: () => this.buildings,
      getOwnedBuildingTypes: (f) => this.getOwnedBuildingTypes(f),
      canPlaceBuilding: (f, bt, tx, tz) => this.canPlaceBuilding(f, bt, tx, tz),
      issueCommand: (cmd) => this.issueCommand(cmd),
    };
  }

  private createShowcaseHost(): ShowcaseHost {
    return {
      time: this.time,
      map: this.map,
      getUnits: () => this.units,
      getBuildings: () => this.buildings,
      nextId: () => this.nextEntityId++,
      spawnBuildingDirect: (faction, type, tileX, tileZ, progress = 1.0) =>
        this.spawnBuildingInternal(faction, type, tileX, tileZ, progress),
      spawnUnitDirect: (faction, type, worldPos, rotationY = 0) =>
        this.spawnUnitInternal(faction, type, worldPos, rotationY),
      orderAttackMove: (unitIds, target) => {
        this.handleMoveCommand(unitIds, target, true);
      },
      addBeamEffect: (beam) => {
        this.beams.push(beam);
      },
      addExplosionEffect: (exp) => {
        this.explosions.push(exp);
      },
      triggerSuperweaponDirect: (swId, faction, target) => {
        const ctx = this.createCombatContext();
        executeSuperweaponStrike(swId, faction, target, ctx);
        this.units = ctx.units;
        this.buildings = ctx.buildings;
        this.projectiles = ctx.projectiles;
        this.beams = ctx.beams;
        this.explosions = ctx.explosions;
      },
      setSuperweaponCharge: (faction, swId, charge) => {
        const sw = this.players[faction].superweapons.find((s) => s.id === swId);
        if (sw) {
          sw.charge = clamp(charge, 0, sw.chargeTime);
          sw.ready = sw.charge >= sw.chargeTime;
        }
      },
      setPlayerCredits: (faction, credits) => {
        this.players[faction].credits = credits;
      },
    };
  }

  private clonePlayer(p: PlayerState): PlayerState {
    return {
      ...p,
      buildQueues: {
        structures: p.buildQueues.structures.map((i) => ({ ...i })),
        defenses: p.buildQueues.defenses.map((i) => ({ ...i })),
        infantry: p.buildQueues.infantry.map((i) => ({ ...i })),
        vehicles: p.buildQueues.vehicles.map((i) => ({ ...i })),
      },
      superweapons: p.superweapons.map((s) => ({ ...s })),
    };
  }
}
