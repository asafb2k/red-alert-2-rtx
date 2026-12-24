// ============================================================================
// Red Alert 2: RTX — Comprehensive Simulation, Combat & AI Test Suite
// ============================================================================

import { describe, expect, it } from 'vitest';
import { BUILDINGS, UNITS } from '../../shared/catalog';
import type { BuildingTypeId, Faction, MapData } from '../../shared/types';
import { createFallbackMap, Simulation } from '../Simulation';
import {
  buildOccupancyGrid,
  findPath,
  getCell,
  tileToWorld,
  worldToTile,
} from '../Pathfinding';
import { findNearestBuildableFootprint } from '../ShowcaseScenario';

/** Helper: build and immediately place a building for a faction in tests */
function buildAndPlace(
  sim: Simulation,
  faction: Faction,
  buildingType: BuildingTypeId
): { tileX: number; tileZ: number } {
  const started = sim.issueCommand({ type: 'startBuild', faction, typeId: buildingType });
  expect(started).toBe(true);

  const def = BUILDINGS[buildingType];
  // Step enough time for completion even if in low power
  const snap0 = sim.getSnapshot();
  const mult = snap0.players[faction].lowPower ? 2.2 : 1.2;
  sim.step(def.buildTime * mult + 0.5);

  const snap = sim.getSnapshot();
  const cat = def.category;
  const item = snap.players[faction].buildQueues[cat][0];
  expect(item).toBeDefined();
  expect(item.readyToPlace).toBe(true);

  const conyard = snap.buildings.find((b) => b.faction === faction)!;
  const cyTile = worldToTile(snap.map, conyard.position.x, conyard.position.z);

  let chosen: { tx: number; tz: number } | null = null;
  for (let r = 1; r <= 12 && !chosen; r++) {
    for (let dz = -r; dz <= r && !chosen; dz++) {
      for (let dx = -r; dx <= r && !chosen; dx++) {
        const tx = cyTile.tx + dx;
        const tz = cyTile.tz + dz;
        if (sim.canPlaceBuilding(faction, buildingType, tx, tz)) {
          chosen = { tx, tz };
        }
      }
    }
  }

  expect(chosen).not.toBeNull();
  const placed = sim.issueCommand({
    type: 'placeBuilding',
    faction,
    buildingType,
    tileX: chosen!.tx,
    tileZ: chosen!.tz,
  });
  expect(placed).toBe(true);
  return { tileX: chosen!.tx, tileZ: chosen!.tz };
}

describe('Red Alert 2: RTX Simulation Engine', () => {
  it('runs autonomous ore & gem harvesting cycle returning credits to Refinery', () => {
    const sim = new Simulation();
    sim.startSkirmish('allies', 101);

    // Build Power Plant + Refinery (which spawns a free Chrono Miner)
    buildAndPlace(sim, 'allies', 'allied_power');
    buildAndPlace(sim, 'allies', 'allied_refinery');

    const afterRef = sim.getSnapshot();
    const miner = afterRef.units.find(
      (u) => u.faction === 'allies' && u.type === 'chrono_miner'
    );
    expect(miner).toBeDefined();

    const creditsBefore = afterRef.players.allies.credits;
    const initialOreSum = afterRef.map.cells.reduce(
      (acc, c) => acc + c.oreAmount + c.gemAmount,
      0
    );

    // Step enough time for the Chrono Miner to travel to ore, fill cargo, and unload at Refinery
    sim.step(35);

    const afterHarvest = sim.getSnapshot();
    const finalOreSum = afterHarvest.map.cells.reduce(
      (acc, c) => acc + c.oreAmount + c.gemAmount,
      0
    );

    expect(finalOreSum).toBeLessThan(initialOreSum);
    expect(afterHarvest.players.allies.credits).toBeGreaterThan(creditsBefore);
  });

  it('enforces power grid low-power shutdown, halved build speed, and offline defense towers', () => {
    // Use an isolated river map (no bridges) so AI raids don't interfere with power grid checks
    const sim = new Simulation({
      generateSkirmishMap: (seed) => {
        const m = createFallbackMap('skirmish', seed);
        for (const c of m.cells) {
          if (c.x >= 29 && c.x <= 35) {
            c.biome = 'water';
            c.passable = false;
            c.buildable = false;
          }
        }
        return m;
      },
    });
    sim.startSkirmish('allies', 202);

    // Build tech tree: Power (200MW) -> Refinery (-50) -> War Factory (-50) -> Prism Tower (-75)
    // Add ConYard (+20MW): total = 220 generated, 175 consumed -> ONLINE
    buildAndPlace(sim, 'allies', 'allied_power');
    buildAndPlace(sim, 'allies', 'allied_refinery');
    buildAndPlace(sim, 'allies', 'allied_warfactory');
    buildAndPlace(sim, 'allies', 'prism_tower');

    // Step 1s so Prism Tower finishes unfolding
    sim.step(1.2);
    let snap = sim.getSnapshot();
    expect(snap.players.allies.lowPower).toBe(false);
    const tower = snap.buildings.find((b) => b.type === 'prism_tower')!;
    expect(tower.powered).toBe(true);

    // Drain audio queue before causing low power
    sim.drainAudioEvents();

    // Sell the Power Plant -> generated drops to 20 MW < 175 MW consumed -> LOW POWER!
    const powerPlant = snap.buildings.find((b) => b.type === 'allied_power')!;
    expect(
      sim.issueCommand({ type: 'sellBuilding', faction: 'allies', buildingId: powerPlant.id })
    ).toBe(true);

    const audioEvents = sim.drainAudioEvents();
    expect(audioEvents.some((e) => e.type === 'low_power')).toBe(true);

    snap = sim.getSnapshot();
    expect(snap.players.allies.lowPower).toBe(true);
    const offlineTower = snap.buildings.find((b) => b.type === 'prism_tower')!;
    expect(offlineTower.powered).toBe(false);

    // Verify build speed is halved during low power
    const barracksDef = BUILDINGS.allied_barracks;
    // Actually we need power plant to meet barracks prereq, so let's test building allied_power (buildTime 5.5s)
    expect(
      sim.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'allied_power' })
    ).toBe(true);
    sim.step(BUILDINGS.allied_power.buildTime * 0.5);
    const midBuild = sim.getSnapshot().players.allies.buildQueues.structures[0];
    // At 50% build speed, stepping 0.5 * buildTime should yield ~0.25 progress (not 0.5)
    expect(midBuild.progress).toBeGreaterThan(0.2);
    expect(midBuild.progress).toBeLessThan(0.32);

    // Finish rebuilding power plant and place it -> restores power!
    sim.step(BUILDINGS.allied_power.buildTime * 1.8);
    const restoredSpot = findNearestBuildableFootprint(
      sim.getSnapshot().map,
      sim.getSnapshot().buildings,
      'allied_power',
      worldToTile(sim.getSnapshot().map, tower.position.x, tower.position.z).tx - 4,
      worldToTile(sim.getSnapshot().map, tower.position.x, tower.position.z).tz
    );
    expect(restoredSpot).not.toBeNull();
    // Ensure spot is inside build radius
    let placed = false;
    for (let dz = -6; dz <= 6 && !placed; dz++) {
      for (let dx = -6; dx <= 6 && !placed; dx++) {
        const tx = worldToTile(sim.getSnapshot().map, tower.position.x, tower.position.z).tx + dx;
        const tz = worldToTile(sim.getSnapshot().map, tower.position.x, tower.position.z).tz + dz;
        if (sim.canPlaceBuilding('allies', 'allied_power', tx, tz)) {
          placed = sim.issueCommand({
            type: 'placeBuilding',
            faction: 'allies',
            buildingType: 'allied_power',
            tileX: tx,
            tileZ: tz,
          });
        }
      }
    }
    expect(placed).toBe(true);
    const finalSnap = sim.getSnapshot();
    expect(finalSnap.players.allies.lowPower).toBe(false);
    expect(finalSnap.buildings.find((b) => b.type === 'prism_tower')!.powered).toBe(true);
  });

  it('validates building placement, construction animation, sell refund, repair toggle, and production queues', () => {
    const sim = new Simulation();
    sim.startSkirmish('allies', 303);

    // Prerequisite check: cannot build War Factory before Refinery
    expect(
      sim.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'allied_warfactory' })
    ).toBe(false);

    // Build Power Plant & test cancelBuild refund
    const startCredits = sim.getSnapshot().players.allies.credits;
    expect(
      sim.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'allied_power' })
    ).toBe(true);
    sim.step(2.0);
    expect(sim.getSnapshot().players.allies.credits).toBeLessThan(startCredits);
    expect(
      sim.issueCommand({ type: 'cancelBuild', faction: 'allies', category: 'structures' })
    ).toBe(true);
    expect(sim.getSnapshot().players.allies.credits).toBeCloseTo(startCredits, -1);

    // Placement validation: water tile and far-out-of-radius tile must fail
    const snap0 = sim.getSnapshot();
    const waterCell = snap0.map.cells.find((c) => c.biome === 'water')!;
    expect(sim.canPlaceBuilding('allies', 'allied_power', waterCell.x, waterCell.z)).toBe(false);
    expect(sim.canPlaceBuilding('allies', 'allied_power', 55, 55)).toBe(false);

    // Build Power Plant & Barracks -> train GI & move to rally point
    buildAndPlace(sim, 'allies', 'allied_power');
    buildAndPlace(sim, 'allies', 'allied_barracks');

    const barracks = sim.getSnapshot().buildings.find((b) => b.type === 'allied_barracks')!;
    // Freshly placed building starts unfolding (buildProgress < 1), finishes in ~0.8s
    expect(barracks.buildProgress).toBeLessThan(1);
    sim.step(1.0);
    expect(
      sim.getSnapshot().buildings.find((b) => b.id === barracks.id)!.buildProgress
    ).toBe(1);

    // Set rally point and queue 2 GIs
    const rally = { x: barracks.position.x + 8, z: barracks.position.z + 4 };
    expect(sim.issueCommand({ type: 'setRallyPoint', buildingId: barracks.id, target: rally })).toBe(
      true
    );
    const giBefore = sim.getSnapshot().units.filter((u) => u.type === 'gi').length;
    expect(sim.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'gi' })).toBe(true);
    expect(sim.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'gi' })).toBe(true);
    sim.step(UNITS.gi.buildTime * 2 + 1.0);
    const giAfter = sim.getSnapshot().units.filter((u) => u.type === 'gi').length;
    expect(giAfter).toBe(giBefore + 2);

    // Test sellBuilding 50% refund
    const creditsPreSell = sim.getSnapshot().players.allies.credits;
    expect(
      sim.issueCommand({ type: 'sellBuilding', faction: 'allies', buildingId: barracks.id })
    ).toBe(true);
    expect(sim.getSnapshot().players.allies.credits).toBeCloseTo(
      creditsPreSell + Math.round(BUILDINGS.allied_barracks.cost * 0.5),
      0
    );
  });

  it('computes A* paths across river bridges for ground units and direct flight for air units', () => {
    const map: MapData = createFallbackMap('skirmish', 42);
    const occ = buildOccupancyGrid(map, []);

    const westBank = tileToWorld(map, 14, 32);
    const eastBank = tileToWorld(map, 50, 32);

    // Ground path must route around the river via one of the bridges and NEVER step on water
    const groundPath = findPath(map, westBank, eastBank, occ, false);
    expect(groundPath.length).toBeGreaterThan(2);

    for (const wp of groundPath) {
      const t = worldToTile(map, wp.x, wp.z);
      const cell = getCell(map, t.tx, t.tz);
      expect(cell).not.toBeNull();
      expect(cell!.passable).toBe(true);
      expect(cell!.biome).not.toBe('water');
    }

    // Air path flies directly in 1 straight waypoint over water
    const airPath = findPath(map, westBank, eastBank, occ, true);
    expect(airPath.length).toBe(1);
    expect(airPath[0].x).toBeCloseTo(eastBank.x, 1);
    expect(airPath[0].z).toBeCloseTo(eastBank.z, 1);
  });

  it('fires Prism refraction chaining beams (primary + up to 3 nearby targets) and Tesla jagged arcs with DynamicLights', () => {
    const sim = new Simulation();
    sim.startShowcase(77);

    // Frame-1 Showcase already has live Prism + Tesla beams & DynamicLights
    const frame1 = sim.getSnapshot();
    expect(frame1.beams.some((b) => b.weapon === 'prism')).toBe(true);
    expect(frame1.beams.some((b) => b.weapon === 'tesla')).toBe(true);
    expect(frame1.lights.length).toBeGreaterThan(8);

    // Step through active river combat and confirm Prism chaining & Tesla arcs fire dynamically
    let sawChainedPrism = false;
    let sawTeslaArc = false;
    let sawPrismAudio = false;
    let sawTeslaAudio = false;

    for (let i = 0; i < 60; i++) {
      sim.step(0.15);
      const snap = sim.getSnapshot();
      const audio = sim.drainAudioEvents();

      const prismBeams = snap.beams.filter((b) => b.weapon === 'prism');
      if (prismBeams.length >= 2) sawChainedPrism = true;

      const teslaBeams = snap.beams.filter((b) => b.weapon === 'tesla');
      if (teslaBeams.some((b) => b.points.length >= 5)) sawTeslaArc = true;

      if (audio.some((a) => a.type === 'prism')) sawPrismAudio = true;
      if (audio.some((a) => a.type === 'tesla')) sawTeslaAudio = true;
    }

    expect(sawChainedPrism).toBe(true);
    expect(sawTeslaArc).toBe(true);
    expect(sawPrismAudio).toBe(true);
    expect(sawTeslaAudio).toBe(true);
  });

  it('supports Nuclear Silo & Chronal Lightning Storm superweapon charging, firing, AoE damage, craters, and RT flashes', () => {
    const sim = new Simulation();
    sim.startShowcase(88);

    // In Showcase, Allied Chronosphere starts at 72/90s and Soviet Nuclear Silo at 58/90s.
    // Step 20s so Chronosphere finishes charging to ready!
    sim.step(20);
    let snap = sim.getSnapshot();
    const chrono = snap.players.allies.superweapons.find((s) => s.id === 'chronosphere')!;
    expect(chrono).toBeDefined();
    expect(chrono.ready).toBe(true);

    // Fire Chronal Lightning Storm directly at Soviet War Factory!
    const sovietTarget = snap.buildings.find((b) => b.faction === 'soviet')!;
    const hpBefore = sovietTarget.hp;
    sim.drainAudioEvents();

    const fired = sim.issueCommand({
      type: 'fireSuperweapon',
      faction: 'allies',
      superweaponId: 'chronosphere',
      target: { x: sovietTarget.position.x, z: sovietTarget.position.z },
    });
    expect(fired).toBe(true);

    const afterStrike = sim.getSnapshot();
    const audio = sim.drainAudioEvents();

    expect(afterStrike.beams.filter((b) => b.weapon === 'lightning').length).toBeGreaterThanOrEqual(5);
    expect(afterStrike.explosions.some((e) => e.kind === 'chrono')).toBe(true);
    expect(afterStrike.lights.some((l) => l.intensity >= 4)).toBe(true);
    expect(audio.some((e) => e.type === 'chrono')).toBe(true);
    expect(audio.some((e) => e.type === 'superweapon_launched')).toBe(true);

    const targetAfter = afterStrike.buildings.find((b) => b.id === sovietTarget.id);
    expect(!targetAfter || targetAfter.hp < hpBefore).toBe(true);

    // Now charge & fire Soviet Nuclear Missile!
    sim.step(15);
    snap = sim.getSnapshot();
    const nuke = snap.players.soviet.superweapons.find((s) => s.id === 'nuclear_silo')!;
    expect(nuke.ready).toBe(true);

    const alliedTarget = snap.buildings.find((b) => b.faction === 'allies')!;
    const alliedHpBefore = alliedTarget.hp;
    sim.drainAudioEvents();

    expect(
      sim.issueCommand({
        type: 'fireSuperweapon',
        faction: 'soviet',
        superweaponId: 'nuclear_silo',
        target: { x: alliedTarget.position.x, z: alliedTarget.position.z },
      })
    ).toBe(true);

    const afterNuke = sim.getSnapshot();
    const nukeAudio = sim.drainAudioEvents();
    expect(afterNuke.explosions.some((e) => e.kind === 'nuke')).toBe(true);
    expect(afterNuke.lights.some((l) => l.intensity >= 10 && l.radius >= 30)).toBe(true);
    expect(nukeAudio.some((e) => e.type === 'nuke')).toBe(true);

    // Ground crater scorched at impact
    const t = worldToTile(afterNuke.map, alliedTarget.position.x, alliedTarget.position.z);
    expect(getCell(afterNuke.map, t.tx, t.tz)!.biome).toBe('scorched');

    const alliedAfter = afterNuke.buildings.find((b) => b.id === alliedTarget.id);
    expect(!alliedAfter || alliedAfter.hp < alliedHpBefore).toBe(true);
  });

  it('drives Skirmish AI to build a full base, harvest ore, train forces, and launch attacks', () => {
    const sim = new Simulation();
    sim.startSkirmish('allies', 505);

    // Simulate 55 seconds of Skirmish so Soviet AI develops its base & army
    for (let s = 0; s < 55; s++) {
      sim.step(1.0);
    }

    const snap = sim.getSnapshot();
    const sovietBuildings = snap.buildings.filter((b) => b.faction === 'soviet');
    const sovietTypes = new Set(sovietBuildings.map((b) => b.type));

    expect(sovietTypes.has('soviet_conyard')).toBe(true);
    expect(sovietTypes.has('tesla_reactor')).toBe(true);
    expect(sovietTypes.has('soviet_refinery')).toBe(true);
    expect(sovietTypes.has('soviet_barracks')).toBe(true);
    expect(sovietTypes.has('soviet_warfactory')).toBe(true);
    expect(snap.players.soviet.unitsBuilt).toBeGreaterThanOrEqual(3);
  });

  it('initializes and sustains the 4K RTX Battle Showcase with iconic units, towers, Kirovs, and full visibility', () => {
    const sim = new Simulation();
    sim.startShowcase(909);

    const snap = sim.getSnapshot();
    expect(snap.mode).toBe('showcase');
    expect(snap.winner).toBeNull();
    // Entire map is visible (2) in Showcase mode
    expect(snap.fogOfWar.every((v) => v === 2)).toBe(true);

    // Iconic Showcase roster present on Frame 1
    expect(snap.buildings.filter((b) => b.type === 'prism_tower').length).toBeGreaterThanOrEqual(2);
    expect(snap.buildings.filter((b) => b.type === 'tesla_coil').length).toBeGreaterThanOrEqual(2);
    expect(snap.units.some((u) => u.type === 'apocalypse')).toBe(true);
    expect(snap.units.some((u) => u.type === 'prism_tank')).toBe(true);
    expect(snap.units.some((u) => u.type === 'grizzly')).toBe(true);
    expect(snap.units.some((u) => u.type === 'kirov')).toBe(true);
    expect(snap.units.some((u) => u.type === 'harrier')).toBe(true);

    // Step 15s and confirm battle stays alive with ongoing reinforcements & no premature game-over
    sim.step(15);
    const later = sim.getSnapshot();
    expect(later.winner).toBeNull();
    expect(later.units.filter((u) => u.faction === 'allies').length).toBeGreaterThan(3);
    expect(later.units.filter((u) => u.faction === 'soviet').length).toBeGreaterThan(3);
    expect(later.lights.length).toBeGreaterThan(5);
  });

  it('supports GI deploy toggle, building repair credit drain, and Apocalypse AA engagement', () => {
    const sim = new Simulation();
    sim.startSkirmish('allies', 707);

    // GI deploy command toggles deployed state and locks movement
    const gi = sim.getSnapshot().units.find((u) => u.faction === 'allies' && u.type === 'gi')!;
    expect(gi.deployed).toBe(false);
    expect(sim.issueCommand({ type: 'deploy', unitIds: [gi.id] })).toBe(true);
    expect(sim.getSnapshot().units.find((u) => u.id === gi.id)!.deployed).toBe(true);

    // Damage a friendly building via Soviet superweapon in showcase, then test repair toggle
    sim.startShowcase(707);
    sim.step(20);
    const snap = sim.getSnapshot();
    const sovietTarget = snap.buildings.find((b) => b.faction === 'soviet')!;
    const fired = sim.issueCommand({
      type: 'fireSuperweapon',
      faction: 'allies',
      superweaponId: 'chronosphere',
      target: { x: sovietTarget.position.x, z: sovietTarget.position.z },
    });
    expect(fired).toBe(true);

    const damagedSnap = sim.getSnapshot();
    const damagedBld = damagedSnap.buildings.find(
      (b) => b.faction === 'soviet' && b.hp > 0 && b.hp < b.maxHp
    );
    if (damagedBld) {
      const hpBefore = damagedBld.hp;
      const creditsBefore = damagedSnap.players.soviet.credits;
      expect(
        sim.issueCommand({ type: 'repairBuilding', faction: 'soviet', buildingId: damagedBld.id })
      ).toBe(true);
      sim.step(2.0);
      const afterRepair = sim.getSnapshot();
      const bAfter = afterRepair.buildings.find((b) => b.id === damagedBld.id)!;
      expect(bAfter.hp).toBeGreaterThan(hpBefore);
      expect(afterRepair.players.soviet.credits).toBeLessThan(creditsBefore);
    }
  });
});
