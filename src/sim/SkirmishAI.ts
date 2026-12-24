// ============================================================================
// Red Alert 2: RTX — Responsive Skirmish AI Commander
// Constructs a complete base, expands power & economy, builds defenses,
// produces balanced armies, defends its base, and launches coordinated waves.
// ============================================================================

import type {
  BuildingState,
  BuildingTypeId,
  Faction,
  GameCommand,
  MapData,
  PlayerState,
  UnitState,
  UnitTypeId,
  Vec2,
} from '../shared/types';
import { BUILDINGS, UNITS, hasPrerequisites } from '../shared/catalog';
import { dist2D, dist2DSq, tileToWorld, worldToTile } from './Pathfinding';

export interface SkirmishAIHost {
  readonly time: number;
  readonly map: MapData;
  getPlayer(faction: Faction): PlayerState;
  getUnits(): readonly UnitState[];
  getBuildings(): readonly BuildingState[];
  getOwnedBuildingTypes(faction: Faction): Set<BuildingTypeId>;
  canPlaceBuilding(
    faction: Faction,
    buildingType: BuildingTypeId,
    tileX: number,
    tileZ: number
  ): boolean;
  issueCommand(cmd: GameCommand): boolean;
}

interface FactionAIMemory {
  lastDecisionTime: number;
  waveCount: number;
  lastAttackTime: number;
}

export class SkirmishAI {
  private memory: Record<Faction, FactionAIMemory> = {
    allies: { lastDecisionTime: -1, waveCount: 0, lastAttackTime: 0 },
    soviet: { lastDecisionTime: -1, waveCount: 0, lastAttackTime: 0 },
  };

  reset(): void {
    this.memory.allies = { lastDecisionTime: -1, waveCount: 0, lastAttackTime: 0 };
    this.memory.soviet = { lastDecisionTime: -1, waveCount: 0, lastAttackTime: 0 };
  }

  update(faction: Faction, host: SkirmishAIHost): void {
    const player = host.getPlayer(faction);
    if (!player.isAI || player.defeated) return;

    const mem = this.memory[faction];
    if (host.time - mem.lastDecisionTime < 0.55) return;
    mem.lastDecisionTime = host.time;

    const enemyFaction: Faction = faction === 'allies' ? 'soviet' : 'allies';
    const myBuildings = host.getBuildings().filter((b) => b.faction === faction);
    const myUnits = host.getUnits().filter((u) => u.faction === faction);
    const enemyBuildings = host.getBuildings().filter((b) => b.faction === enemyFaction);
    const enemyUnits = host.getUnits().filter((u) => u.faction === enemyFaction);

    if (myBuildings.length === 0) return;

    const ownedTypes = host.getOwnedBuildingTypes(faction);

    // 1. Place any completed structures or defenses right away
    this.placeReadyBuildings(faction, enemyFaction, host);

    // 2. Base construction queue (Power -> Refinery -> Barracks -> War Factory -> Expansion)
    this.manageStructures(faction, player, myBuildings, ownedTypes, host);

    // 3. Defenses & Superweapons
    this.manageDefenses(faction, player, myBuildings, ownedTypes, host);

    // 4. Unit production (Harvesters + balanced Infantry/Vehicle/Air mix)
    this.manageUnitProduction(faction, player, myUnits, ownedTypes, host);

    // 5. Repair damaged key structures
    this.manageRepairs(faction, player, myBuildings, host);

    // 6. Tactical base defense & offensive attack waves
    this.manageArmy(faction, mem, myBuildings, myUnits, enemyBuildings, enemyUnits, host);

    // 7. Fire charged superweapons
    this.manageSuperweapons(faction, player, enemyBuildings, enemyUnits, host);
  }

  private placeReadyBuildings(
    faction: Faction,
    enemyFaction: Faction,
    host: SkirmishAIHost
  ): void {
    const player = host.getPlayer(faction);
    const categories: Array<'structures' | 'defenses'> = ['structures', 'defenses'];

    for (const cat of categories) {
      const head = player.buildQueues[cat][0];
      if (!head || !head.readyToPlace) continue;
      const bType = head.typeId as BuildingTypeId;
      const spot = this.findBestPlacement(faction, enemyFaction, bType, host);
      if (spot) {
        host.issueCommand({
          type: 'placeBuilding',
          faction,
          buildingType: bType,
          tileX: spot.tx,
          tileZ: spot.tz,
        });
      }
    }
  }

  private findBestPlacement(
    faction: Faction,
    enemyFaction: Faction,
    buildingType: BuildingTypeId,
    host: SkirmishAIHost
  ): { tx: number; tz: number } | null {
    const map = host.map;
    const def = BUILDINGS[buildingType];
    const myBuildings = host.getBuildings().filter((b) => b.faction === faction);
    if (myBuildings.length === 0) return null;

    const conyard =
      myBuildings.find((b) => b.type === 'allied_conyard' || b.type === 'soviet_conyard') ??
      myBuildings[0];
    const anchorTile = worldToTile(map, conyard.position.x, conyard.position.z);

    // Determine enemy direction for defensive placement
    const enemyBuildings = host.getBuildings().filter((b) => b.faction === enemyFaction);
    const enemyFocus: Vec2 =
      enemyBuildings.length > 0
        ? { x: enemyBuildings[0].position.x, z: enemyBuildings[0].position.z }
        : map.spawnPoints[enemyFaction];

    // Nearest ore tile for refinery placement
    const nearestOre =
      buildingType === 'allied_refinery' || buildingType === 'soviet_refinery'
        ? this.findNearestOreWorld(map, conyard.position.x, conyard.position.z)
        : null;

    let best: { tx: number; tz: number; score: number } | null = null;
    const maxTileR = Math.ceil(18 / map.tileSize) + 4;

    for (let dz = -maxTileR; dz <= maxTileR; dz++) {
      for (let dx = -maxTileR; dx <= maxTileR; dx++) {
        const tx = anchorTile.tx + dx;
        const tz = anchorTile.tz + dz;
        if (!host.canPlaceBuilding(faction, buildingType, tx, tz)) continue;

        const wx = (tx + def.footprint[0] * 0.5) * map.tileSize;
        const wz = (tz + def.footprint[1] * 0.5) * map.tileSize;

        let score = 0;
        const distFromAnchor = dist2D(wx, wz, conyard.position.x, conyard.position.z);

        if (def.weapon) {
          // Push Prism Towers & Tesla Coils forward toward enemy direction
          const distToEnemy = dist2D(wx, wz, enemyFocus.x, enemyFocus.z);
          score = distToEnemy * 1.4 + Math.abs(distFromAnchor - 10) * 0.4;
        } else if (nearestOre) {
          // Place Refinery close to ore field
          score = dist2D(wx, wz, nearestOre.x, nearestOre.z) * 1.5 + distFromAnchor * 0.25;
        } else {
          // Keep Power/Barracks/WarFactory neatly spaced around ConYard
          score = Math.abs(distFromAnchor - 8.5) * 1.2;
        }

        // Mild penalty for crowding directly adjacent to existing buildings
        for (let i = 0; i < myBuildings.length; i++) {
          const d = dist2D(wx, wz, myBuildings[i].position.x, myBuildings[i].position.z);
          if (d < 5.5) score += (5.5 - d) * 2.5;
        }

        if (!best || score < best.score) {
          best = { tx, tz, score };
        }
      }
    }

    return best ? { tx: best.tx, tz: best.tz } : null;
  }

  private findNearestOreWorld(map: MapData, x: number, z: number): Vec2 | null {
    let best: Vec2 | null = null;
    let bestDistSq = Infinity;

    for (let tz = 0; tz < map.height; tz += 2) {
      for (let tx = 0; tx < map.width; tx += 2) {
        const cell = map.cells[tz * map.width + tx];
        if (!cell || (cell.oreAmount <= 0 && cell.gemAmount <= 0)) continue;
        const w = tileToWorld(map, tx, tz);
        const dSq = dist2DSq(x, z, w.x, w.z);
        if (dSq < bestDistSq) {
          bestDistSq = dSq;
          best = w;
        }
      }
    }
    return best;
  }

  private manageStructures(
    faction: Faction,
    player: PlayerState,
    myBuildings: BuildingState[],
    ownedTypes: Set<BuildingTypeId>,
    host: SkirmishAIHost
  ): void {
    if (player.buildQueues.structures.length > 0) return;

    const powerType: BuildingTypeId = faction === 'allies' ? 'allied_power' : 'tesla_reactor';
    const refType: BuildingTypeId = faction === 'allies' ? 'allied_refinery' : 'soviet_refinery';
    const barType: BuildingTypeId = faction === 'allies' ? 'allied_barracks' : 'soviet_barracks';
    const wfType: BuildingTypeId = faction === 'allies' ? 'allied_warfactory' : 'soviet_warfactory';

    const powerCount = myBuildings.filter((b) => b.type === powerType).length;
    const refCount = myBuildings.filter((b) => b.type === refType).length;
    const barCount = myBuildings.filter((b) => b.type === barType).length;
    const wfCount = myBuildings.filter((b) => b.type === wfType).length;
    const powerSurplus = player.powerGenerated - player.powerConsumed;

    let nextBuild: BuildingTypeId | null = null;

    if (powerCount === 0 || player.lowPower || powerSurplus < 50) {
      nextBuild = powerType;
    } else if (refCount === 0) {
      nextBuild = refType;
    } else if (barCount === 0) {
      nextBuild = barType;
    } else if (wfCount === 0) {
      nextBuild = wfType;
    } else if (powerSurplus < 110 && powerCount < 5) {
      nextBuild = powerType;
    } else if (refCount < 2 && player.credits >= 2200) {
      nextBuild = refType;
    }

    if (nextBuild && hasPrerequisites(nextBuild, ownedTypes) && player.credits >= 200) {
      host.issueCommand({ type: 'startBuild', faction, typeId: nextBuild });
    }
  }

  private manageDefenses(
    faction: Faction,
    player: PlayerState,
    myBuildings: BuildingState[],
    ownedTypes: Set<BuildingTypeId>,
    host: SkirmishAIHost
  ): void {
    if (player.buildQueues.defenses.length > 0) return;

    const towerType: BuildingTypeId = faction === 'allies' ? 'prism_tower' : 'tesla_coil';
    const swType: BuildingTypeId = faction === 'allies' ? 'chronosphere' : 'nuclear_silo';
    const towerCount = myBuildings.filter((b) => b.type === towerType).length;
    const swCount = myBuildings.filter((b) => b.type === swType).length;
    const powerSurplus = player.powerGenerated - player.powerConsumed;

    if (towerCount < 3 && powerSurplus >= 80 && player.credits >= 1200 && hasPrerequisites(towerType, ownedTypes)) {
      host.issueCommand({ type: 'startBuild', faction, typeId: towerType });
      return;
    }

    if (swCount === 0 && towerCount >= 2 && powerSurplus >= 160 && player.credits >= 2500 && hasPrerequisites(swType, ownedTypes)) {
      host.issueCommand({ type: 'startBuild', faction, typeId: swType });
    }
  }

  private manageUnitProduction(
    faction: Faction,
    player: PlayerState,
    myUnits: UnitState[],
    ownedTypes: Set<BuildingTypeId>,
    host: SkirmishAIHost
  ): void {
    const infType: UnitTypeId = faction === 'allies' ? 'gi' : 'conscript';
    const harvesterType: UnitTypeId = faction === 'allies' ? 'chrono_miner' : 'war_miner';

    const infCount = myUnits.filter((u) => UNITS[u.type].category === 'infantry').length;
    const harvCount = myUnits.filter((u) => UNITS[u.type].isHarvester).length;
    const combatVehCount = myUnits.filter(
      (u) => UNITS[u.type].category === 'vehicles' && !UNITS[u.type].isHarvester
    ).length;

    // Infantry
    if (
      player.buildQueues.infantry.length < 2 &&
      infCount < 7 &&
      player.credits >= 300 &&
      hasPrerequisites(infType, ownedTypes)
    ) {
      host.issueCommand({ type: 'startBuild', faction, typeId: infType });
    }

    // Vehicles
    if (player.buildQueues.vehicles.length < 2) {
      if (harvCount < 1 && player.credits >= 900 && hasPrerequisites(harvesterType, ownedTypes)) {
        host.issueCommand({ type: 'startBuild', faction, typeId: harvesterType });
        return;
      }

      if (combatVehCount >= 12 || player.credits < 650) return;

      let vehiclePick: UnitTypeId;
      if (faction === 'allies') {
        const prismCount = myUnits.filter((u) => u.type === 'prism_tank').length;
        const harrierCount = myUnits.filter((u) => u.type === 'harrier').length;
        if (hasPrerequisites('prism_tank', ownedTypes) && prismCount < 3 && player.credits >= 1200) {
          vehiclePick = 'prism_tank';
        } else if (harrierCount < 2 && player.credits >= 1300 && combatVehCount >= 3) {
          vehiclePick = 'harrier';
        } else {
          vehiclePick = 'grizzly';
        }
      } else {
        const apocCount = myUnits.filter((u) => u.type === 'apocalypse').length;
        const kirovCount = myUnits.filter((u) => u.type === 'kirov').length;
        if (hasPrerequisites('apocalypse', ownedTypes) && apocCount < 3 && player.credits >= 1750) {
          vehiclePick = 'apocalypse';
        } else if (hasPrerequisites('kirov', ownedTypes) && kirovCount < 1 && player.credits >= 2000 && combatVehCount >= 4) {
          vehiclePick = 'kirov';
        } else {
          vehiclePick = 'rhino';
        }
      }

      if (hasPrerequisites(vehiclePick, ownedTypes)) {
        host.issueCommand({ type: 'startBuild', faction, typeId: vehiclePick });
      }
    }
  }

  private manageRepairs(
    faction: Faction,
    player: PlayerState,
    myBuildings: BuildingState[],
    host: SkirmishAIHost
  ): void {
    if (player.credits < 450) return;
    for (let i = 0; i < myBuildings.length; i++) {
      const b = myBuildings[i];
      if (!b.repairing && b.hp < b.maxHp * 0.72) {
        host.issueCommand({ type: 'repairBuilding', faction, buildingId: b.id });
      }
    }
  }

  private manageArmy(
    faction: Faction,
    mem: FactionAIMemory,
    myBuildings: BuildingState[],
    myUnits: UnitState[],
    enemyBuildings: BuildingState[],
    enemyUnits: UnitState[],
    host: SkirmishAIHost
  ): void {
    const combatUnits = myUnits.filter((u) => !UNITS[u.type].isHarvester);
    if (combatUnits.length === 0) return;

    // 1. Check for enemies threatening our base
    let intruder: UnitState | null = null;
    for (let i = 0; i < enemyUnits.length && !intruder; i++) {
      const eu = enemyUnits[i];
      for (let j = 0; j < myBuildings.length; j++) {
        if (dist2D(eu.position.x, eu.position.z, myBuildings[j].position.x, myBuildings[j].position.z) <= 20) {
          intruder = eu;
          break;
        }
      }
    }

    if (intruder) {
      const defenders = combatUnits
        .filter((u) => u.order === 'idle' || u.order === 'guard')
        .map((u) => u.id);
      if (defenders.length > 0) {
        host.issueCommand({
          type: 'move',
          unitIds: defenders,
          target: { x: intruder.position.x, z: intruder.position.z },
          attackMove: true,
        });
      }
      return;
    }

    // 2. Launch coordinated assault wave once strike force is ready
    const readyStrikers = combatUnits.filter((u) => u.order === 'idle' || u.order === 'guard');
    const waveSize = Math.min(7, 4 + Math.floor(mem.waveCount / 2));

    if (readyStrikers.length >= waveSize && host.time - mem.lastAttackTime >= 10) {
      let targetPos: Vec2 | null = null;
      if (enemyBuildings.length > 0) {
        // Prioritize defenses, war factories, refineries, then conyard
        const preferred =
          enemyBuildings.find((b) => BUILDINGS[b.type].weapon) ??
          enemyBuildings.find((b) => b.type.includes('warfactory')) ??
          enemyBuildings.find((b) => b.type.includes('refinery')) ??
          enemyBuildings[0];
        targetPos = { x: preferred.position.x, z: preferred.position.z };
      } else if (enemyUnits.length > 0) {
        targetPos = { x: enemyUnits[0].position.x, z: enemyUnits[0].position.z };
      }

      if (targetPos) {
        mem.waveCount += 1;
        mem.lastAttackTime = host.time;
        host.issueCommand({
          type: 'move',
          unitIds: readyStrikers.map((u) => u.id),
          target: targetPos,
          attackMove: true,
        });
      }
    }
  }

  private manageSuperweapons(
    faction: Faction,
    player: PlayerState,
    enemyBuildings: BuildingState[],
    enemyUnits: UnitState[],
    host: SkirmishAIHost
  ): void {
    for (let i = 0; i < player.superweapons.length; i++) {
      const sw = player.superweapons[i];
      if (!sw.ready) continue;

      // Pick densest enemy building or army cluster
      let bestTarget: Vec2 | null = null;
      let bestValue = -1;

      for (let j = 0; j < enemyBuildings.length; j++) {
        const b = enemyBuildings[j];
        let val = 10;
        for (let k = 0; k < enemyBuildings.length; k++) {
          if (dist2D(b.position.x, b.position.z, enemyBuildings[k].position.x, enemyBuildings[k].position.z) <= 10) {
            val += 8;
          }
        }
        for (let k = 0; k < enemyUnits.length; k++) {
          if (dist2D(b.position.x, b.position.z, enemyUnits[k].position.x, enemyUnits[k].position.z) <= 10) {
            val += 4;
          }
        }
        if (val > bestValue) {
          bestValue = val;
          bestTarget = { x: b.position.x, z: b.position.z };
        }
      }

      if (!bestTarget && enemyUnits.length > 0) {
        bestTarget = { x: enemyUnits[0].position.x, z: enemyUnits[0].position.z };
      }

      if (bestTarget) {
        host.issueCommand({
          type: 'fireSuperweapon',
          faction,
          superweaponId: sw.id,
          target: bestTarget,
        });
      }
    }
  }
}
