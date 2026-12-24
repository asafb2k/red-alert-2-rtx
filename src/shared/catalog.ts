// ============================================================================
// Red Alert 2: RTX — Complete Unit, Building, Weapon & Faction Catalog
// ============================================================================

import type {
  BuildCategory,
  BuildingTypeId,
  EntityTypeId,
  Faction,
  RGBA,
  SuperweaponId,
  UnitTypeId,
  WeaponType,
} from './types';

export interface WeaponDef {
  type: WeaponType;
  damage: number;
  range: number;
  /** Seconds between shots */
  fireRate: number;
  projectileSpeed: number;
  splashRadius: number;
  /** Number of additional targets for Prism chaining */
  chainCount?: number;
  chainRange?: number;
  canTargetAir: boolean;
  canTargetGround: boolean;
  burstCount?: number;
}

export interface UnitDef {
  id: UnitTypeId;
  name: string;
  shortName: string;
  faction: Faction;
  category: 'infantry' | 'vehicles';
  cost: number;
  buildTime: number;
  maxHp: number;
  speed: number;
  turnRate: number;
  sightRange: number;
  radius: number;
  isAir: boolean;
  altitude: number;
  canDeploy?: boolean;
  isHarvester?: boolean;
  harvestCapacity?: number;
  harvestRate?: number;
  weapon: WeaponDef | null;
  /** Secondary or deployed weapon (e.g. deployed GI heavy MG, Apocalypse AA) */
  secondaryWeapon?: WeaponDef;
  prerequisites: BuildingTypeId[];
  description: string;
}

export interface BuildingDef {
  id: BuildingTypeId;
  name: string;
  shortName: string;
  faction: Faction;
  category: 'structures' | 'defenses';
  cost: number;
  buildTime: number;
  maxHp: number;
  /** [tilesX, tilesZ] */
  footprint: [number, number];
  /** Positive = generates MW, Negative = consumes MW */
  power: number;
  sightRange: number;
  requiresPower: boolean;
  buildRadius: number;
  weapon?: WeaponDef;
  superweaponId?: SuperweaponId;
  /** Spawns a free harvester upon completion */
  spawnsHarvester?: UnitTypeId;
  prerequisites: BuildingTypeId[];
  description: string;
}

export interface SuperweaponDef {
  id: SuperweaponId;
  name: string;
  faction: Faction;
  buildingType: BuildingTypeId;
  chargeTime: number;
  radius: number;
  damage: number;
  weaponType: 'nuke' | 'lightning';
  description: string;
}

export interface FactionPalette {
  name: string;
  tagline: string;
  primary: RGBA;
  secondary: RGBA;
  accent: RGBA;
  hexPrimary: string;
  hexAccent: string;
}

export const FACTION_PALETTES: Record<Faction, FactionPalette> = {
  allies: {
    name: 'Allied Forces',
    tagline: 'Precision Prism & Chronal Superiority',
    primary: [0.16, 0.48, 0.96, 1],
    secondary: [0.76, 0.82, 0.9, 1],
    accent: [1.0, 0.88, 0.42, 1],
    hexPrimary: '#297af5',
    hexAccent: '#ffe06b',
  },
  soviet: {
    name: 'Soviet Union',
    tagline: 'Heavy Armor, Tesla Coils & Atomic Might',
    primary: [0.88, 0.16, 0.16, 1],
    secondary: [0.36, 0.39, 0.44, 1],
    accent: [0.2, 0.86, 1.0, 1],
    hexPrimary: '#e02929',
    hexAccent: '#33dbff',
  },
};

// ============================================================================
// Units Catalog (Allied & Soviet)
// ============================================================================

export const UNITS: Record<UnitTypeId, UnitDef> = {
  // ---- ALLIES ----
  gi: {
    id: 'gi',
    name: 'GI Infantry',
    shortName: 'GI',
    faction: 'allies',
    category: 'infantry',
    cost: 200,
    buildTime: 3.0,
    maxHp: 140,
    speed: 3.1,
    turnRate: 9.0,
    sightRange: 11,
    radius: 0.45,
    isAir: false,
    altitude: 0,
    canDeploy: true,
    weapon: {
      type: 'bullet',
      damage: 14,
      range: 6.5,
      fireRate: 0.55,
      projectileSpeed: 28,
      splashRadius: 0,
      canTargetAir: false,
      canTargetGround: true,
    },
    secondaryWeapon: {
      type: 'bullet',
      damage: 24,
      range: 8.5,
      fireRate: 0.38,
      projectileSpeed: 32,
      splashRadius: 0,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['allied_barracks'],
    description: 'Versatile Allied trooper. Can deploy into a fortified heavy machine-gun nest.',
  },
  grizzly: {
    id: 'grizzly',
    name: 'Grizzly Battle Tank',
    shortName: 'GRIZZLY',
    faction: 'allies',
    category: 'vehicles',
    cost: 700,
    buildTime: 6.5,
    maxHp: 380,
    speed: 4.5,
    turnRate: 4.2,
    sightRange: 13,
    radius: 1.05,
    isAir: false,
    altitude: 0,
    weapon: {
      type: 'shell',
      damage: 58,
      range: 9.5,
      fireRate: 1.45,
      projectileSpeed: 24,
      splashRadius: 0.9,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['allied_warfactory'],
    description: 'Fast, agile Allied main battle tank armed with a 105mm rifled cannon.',
  },
  prism_tank: {
    id: 'prism_tank',
    name: 'Prism Tank',
    shortName: 'PRISM',
    faction: 'allies',
    category: 'vehicles',
    cost: 1200,
    buildTime: 9.5,
    maxHp: 260,
    speed: 3.7,
    turnRate: 3.8,
    sightRange: 16,
    radius: 1.1,
    isAir: false,
    altitude: 0,
    weapon: {
      type: 'prism',
      damage: 95,
      range: 13.5,
      fireRate: 2.35,
      projectileSpeed: 999,
      splashRadius: 1.4,
      chainCount: 3,
      chainRange: 5.5,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['allied_warfactory', 'prism_tower'],
    description: 'Long-range optical artillery. Fires refracting Prism beams that chain to nearby foes.',
  },
  chrono_miner: {
    id: 'chrono_miner',
    name: 'Chrono Miner',
    shortName: 'MINER',
    faction: 'allies',
    category: 'vehicles',
    cost: 1400,
    buildTime: 9.0,
    maxHp: 720,
    speed: 3.6,
    turnRate: 3.2,
    sightRange: 10,
    radius: 1.25,
    isAir: false,
    altitude: 0,
    isHarvester: true,
    harvestCapacity: 600,
    harvestRate: 110,
    weapon: null,
    prerequisites: ['allied_warfactory', 'allied_refinery'],
    description: 'Armored Allied ore harvester equipped with a high-efficiency chrono-core.',
  },
  harrier: {
    id: 'harrier',
    name: 'Harrier Strike Jet',
    shortName: 'HARRIER',
    faction: 'allies',
    category: 'vehicles',
    cost: 1200,
    buildTime: 8.5,
    maxHp: 240,
    speed: 8.6,
    turnRate: 5.2,
    sightRange: 17,
    radius: 1.1,
    isAir: true,
    altitude: 6.5,
    weapon: {
      type: 'rocket',
      damage: 88,
      range: 10.5,
      fireRate: 2.0,
      projectileSpeed: 26,
      splashRadius: 2.0,
      canTargetAir: true,
      canTargetGround: true,
      burstCount: 2,
    },
    prerequisites: ['allied_warfactory'],
    description: 'High-speed swept-wing strike aircraft launching twin air-to-surface missiles.',
  },

  // ---- SOVIETS ----
  conscript: {
    id: 'conscript',
    name: 'Conscript',
    shortName: 'CONSCRIPT',
    faction: 'soviet',
    category: 'infantry',
    cost: 100,
    buildTime: 2.2,
    maxHp: 125,
    speed: 3.2,
    turnRate: 9.0,
    sightRange: 10,
    radius: 0.45,
    isAir: false,
    altitude: 0,
    weapon: {
      type: 'bullet',
      damage: 11,
      range: 6.0,
      fireRate: 0.58,
      projectileSpeed: 28,
      splashRadius: 0,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['soviet_barracks'],
    description: 'Inexpensive Soviet frontline rifleman effective in overwhelming numbers.',
  },
  rhino: {
    id: 'rhino',
    name: 'Rhino Heavy Tank',
    shortName: 'RHINO',
    faction: 'soviet',
    category: 'vehicles',
    cost: 900,
    buildTime: 7.5,
    maxHp: 520,
    speed: 3.9,
    turnRate: 3.6,
    sightRange: 13,
    radius: 1.15,
    isAir: false,
    altitude: 0,
    weapon: {
      type: 'shell',
      damage: 78,
      range: 10.0,
      fireRate: 1.65,
      projectileSpeed: 23,
      splashRadius: 1.1,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['soviet_warfactory'],
    description: 'Heavily armored Soviet workhorse tank wielding a high-caliber 120mm cannon.',
  },
  apocalypse: {
    id: 'apocalypse',
    name: 'Apocalypse Tank',
    shortName: 'APOCALYPSE',
    faction: 'soviet',
    category: 'vehicles',
    cost: 1750,
    buildTime: 12.5,
    maxHp: 980,
    speed: 2.9,
    turnRate: 2.5,
    sightRange: 14,
    radius: 1.45,
    isAir: false,
    altitude: 0,
    weapon: {
      type: 'shell',
      damage: 115,
      range: 11.2,
      fireRate: 1.85,
      projectileSpeed: 24,
      splashRadius: 1.8,
      canTargetAir: false,
      canTargetGround: true,
      burstCount: 2,
    },
    secondaryWeapon: {
      type: 'rocket',
      damage: 42,
      range: 12.5,
      fireRate: 1.4,
      projectileSpeed: 26,
      splashRadius: 1.0,
      canTargetAir: true,
      canTargetGround: false,
      burstCount: 2,
    },
    prerequisites: ['soviet_warfactory', 'tesla_coil'],
    description: 'Quad-tread armored juggernaut with twin heavy cannons and Mammoth AA rockets.',
  },
  war_miner: {
    id: 'war_miner',
    name: 'War Miner',
    shortName: 'WAR MINER',
    faction: 'soviet',
    category: 'vehicles',
    cost: 1400,
    buildTime: 9.0,
    maxHp: 880,
    speed: 3.3,
    turnRate: 2.9,
    sightRange: 11,
    radius: 1.3,
    isAir: false,
    altitude: 0,
    isHarvester: true,
    harvestCapacity: 650,
    harvestRate: 105,
    weapon: {
      type: 'bullet',
      damage: 18,
      range: 6.5,
      fireRate: 0.45,
      projectileSpeed: 30,
      splashRadius: 0.4,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['soviet_warfactory', 'soviet_refinery'],
    description: 'Heavily plated Soviet ore harvester armed with a defensive 20mm top cannon.',
  },
  kirov: {
    id: 'kirov',
    name: 'Kirov Airship',
    shortName: 'KIROV',
    faction: 'soviet',
    category: 'vehicles',
    cost: 2000,
    buildTime: 14.0,
    maxHp: 1450,
    speed: 2.4,
    turnRate: 1.6,
    sightRange: 15,
    radius: 1.8,
    isAir: true,
    altitude: 7.5,
    weapon: {
      type: 'bomb',
      damage: 210,
      range: 5.5,
      fireRate: 2.2,
      projectileSpeed: 10,
      splashRadius: 3.6,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['soviet_warfactory', 'tesla_coil'],
    description: 'Armored Soviet Zeppelin bomber. Slow, resilient, and devastating against ground bases.',
  },
};

// ============================================================================
// Buildings Catalog (Allied & Soviet)
// ============================================================================

export const BUILDINGS: Record<BuildingTypeId, BuildingDef> = {
  // ---- ALLIES ----
  allied_conyard: {
    id: 'allied_conyard',
    name: 'Allied Construction Yard',
    shortName: 'CONYARD',
    faction: 'allies',
    category: 'structures',
    cost: 3000,
    buildTime: 18,
    maxHp: 1800,
    footprint: [4, 4],
    power: 20,
    sightRange: 16,
    requiresPower: false,
    buildRadius: 16,
    prerequisites: [],
    description: 'Heart of Allied base construction. Unlocks core structures and expands build radius.',
  },
  allied_power: {
    id: 'allied_power',
    name: 'Allied Power Plant',
    shortName: 'POWER',
    faction: 'allies',
    category: 'structures',
    cost: 800,
    buildTime: 5.5,
    maxHp: 800,
    footprint: [2, 2],
    power: 200,
    sightRange: 10,
    requiresPower: false,
    buildRadius: 10,
    prerequisites: ['allied_conyard'],
    description: 'Supplies 200 MW of clean turbine power to keep base defenses and production online.',
  },
  allied_refinery: {
    id: 'allied_refinery',
    name: 'Allied Ore Refinery',
    shortName: 'REFINERY',
    faction: 'allies',
    category: 'structures',
    cost: 2000,
    buildTime: 9.5,
    maxHp: 1200,
    footprint: [3, 3],
    power: -50,
    sightRange: 12,
    requiresPower: false,
    buildRadius: 11,
    spawnsHarvester: 'chrono_miner',
    prerequisites: ['allied_power'],
    description: 'Processes harvested ore and gems into war credits. Includes a free Chrono Miner.',
  },
  allied_barracks: {
    id: 'allied_barracks',
    name: 'Allied Barracks',
    shortName: 'BARRACKS',
    faction: 'allies',
    category: 'structures',
    cost: 500,
    buildTime: 4.5,
    maxHp: 750,
    footprint: [2, 2],
    power: -20,
    sightRange: 11,
    requiresPower: false,
    buildRadius: 9,
    prerequisites: ['allied_power'],
    description: 'Trains Allied GI infantry squads for garrison and frontline defense.',
  },
  allied_warfactory: {
    id: 'allied_warfactory',
    name: 'Allied War Factory',
    shortName: 'WAR FACTORY',
    faction: 'allies',
    category: 'structures',
    cost: 2000,
    buildTime: 10.0,
    maxHp: 1350,
    footprint: [3, 3],
    power: -50,
    sightRange: 12,
    requiresPower: false,
    buildRadius: 11,
    prerequisites: ['allied_refinery'],
    description: 'Produces Grizzly Tanks, Prism Tanks, Chrono Miners, and Harrier Strike Jets.',
  },
  prism_tower: {
    id: 'prism_tower',
    name: 'Prism Tower',
    shortName: 'PRISM TOWER',
    faction: 'allies',
    category: 'defenses',
    cost: 1500,
    buildTime: 8.0,
    maxHp: 850,
    footprint: [2, 2],
    power: -75,
    sightRange: 16,
    requiresPower: true,
    buildRadius: 8,
    weapon: {
      type: 'prism',
      damage: 135,
      range: 14.5,
      fireRate: 2.1,
      projectileSpeed: 999,
      splashRadius: 1.5,
      chainCount: 3,
      chainRange: 6.0,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['allied_warfactory'],
    description: 'Iconic Allied optical defense spire. Chains blinding Prism beams across enemy armor.',
  },
  chronosphere: {
    id: 'chronosphere',
    name: 'Weather / Chronosphere',
    shortName: 'CHRONO',
    faction: 'allies',
    category: 'defenses',
    cost: 2500,
    buildTime: 14.0,
    maxHp: 1100,
    footprint: [3, 3],
    power: -150,
    sightRange: 14,
    requiresPower: true,
    buildRadius: 9,
    superweaponId: 'chronosphere',
    prerequisites: ['allied_warfactory', 'prism_tower'],
    description: 'Allied superweapon facility. Unlocks the devastating Chronal Lightning Storm strike.',
  },

  // ---- SOVIETS ----
  soviet_conyard: {
    id: 'soviet_conyard',
    name: 'Soviet Construction Yard',
    shortName: 'CONYARD',
    faction: 'soviet',
    category: 'structures',
    cost: 3000,
    buildTime: 18,
    maxHp: 1950,
    footprint: [4, 4],
    power: 20,
    sightRange: 16,
    requiresPower: false,
    buildRadius: 16,
    prerequisites: [],
    description: 'Core Soviet industrial command hub. Enables rapid base expansion.',
  },
  tesla_reactor: {
    id: 'tesla_reactor',
    name: 'Tesla Reactor',
    shortName: 'REACTOR',
    faction: 'soviet',
    category: 'structures',
    cost: 600,
    buildTime: 5.0,
    maxHp: 850,
    footprint: [2, 2],
    power: 175,
    sightRange: 10,
    requiresPower: false,
    buildRadius: 10,
    prerequisites: ['soviet_conyard'],
    description: 'Compact electromagnetic generator supplying 175 MW to the Soviet grid.',
  },
  soviet_refinery: {
    id: 'soviet_refinery',
    name: 'Soviet Ore Refinery',
    shortName: 'REFINERY',
    faction: 'soviet',
    category: 'structures',
    cost: 2000,
    buildTime: 9.5,
    maxHp: 1300,
    footprint: [3, 3],
    power: -50,
    sightRange: 12,
    requiresPower: false,
    buildRadius: 11,
    spawnsHarvester: 'war_miner',
    prerequisites: ['tesla_reactor'],
    description: 'Heavy smelter converting ore fields into Soviet war funds. Includes a War Miner.',
  },
  soviet_barracks: {
    id: 'soviet_barracks',
    name: 'Soviet Barracks',
    shortName: 'BARRACKS',
    faction: 'soviet',
    category: 'structures',
    cost: 500,
    buildTime: 4.5,
    maxHp: 800,
    footprint: [2, 2],
    power: -20,
    sightRange: 11,
    requiresPower: false,
    buildRadius: 9,
    prerequisites: ['tesla_reactor'],
    description: 'Mobilizes Soviet Conscript infantry divisions.',
  },
  soviet_warfactory: {
    id: 'soviet_warfactory',
    name: 'Soviet War Factory',
    shortName: 'WAR FACTORY',
    faction: 'soviet',
    category: 'structures',
    cost: 2000,
    buildTime: 10.0,
    maxHp: 1450,
    footprint: [3, 3],
    power: -50,
    sightRange: 12,
    requiresPower: false,
    buildRadius: 11,
    prerequisites: ['soviet_refinery'],
    description: 'Assembles Rhino Tanks, Apocalypse Tanks, War Miners, and Kirov Airships.',
  },
  tesla_coil: {
    id: 'tesla_coil',
    name: 'Tesla Coil',
    shortName: 'TESLA COIL',
    faction: 'soviet',
    category: 'defenses',
    cost: 1500,
    buildTime: 8.0,
    maxHp: 900,
    footprint: [2, 2],
    power: -75,
    sightRange: 15,
    requiresPower: true,
    buildRadius: 8,
    weapon: {
      type: 'tesla',
      damage: 165,
      range: 13.5,
      fireRate: 2.25,
      projectileSpeed: 999,
      splashRadius: 1.6,
      canTargetAir: false,
      canTargetGround: true,
    },
    prerequisites: ['soviet_warfactory'],
    description: 'High-voltage Soviet defense spire unleashing lethal crackling cyan lightning arcs.',
  },
  nuclear_silo: {
    id: 'nuclear_silo',
    name: 'Nuclear Missile Silo',
    shortName: 'NUKE SILO',
    faction: 'soviet',
    category: 'defenses',
    cost: 2500,
    buildTime: 14.0,
    maxHp: 1200,
    footprint: [3, 3],
    power: -150,
    sightRange: 14,
    requiresPower: true,
    buildRadius: 9,
    superweaponId: 'nuclear_silo',
    prerequisites: ['soviet_warfactory', 'tesla_coil'],
    description: 'Soviet strategic superweapon silo. Launches a tactical thermonuclear warhead.',
  },
};

export const SUPERWEAPONS: Record<SuperweaponId, SuperweaponDef> = {
  chronosphere: {
    id: 'chronosphere',
    name: 'Chronal Lightning Storm',
    faction: 'allies',
    buildingType: 'chronosphere',
    chargeTime: 90,
    radius: 9.5,
    damage: 650,
    weaponType: 'lightning',
    description: 'Calls down an ionized chronal lightning storm shredding enemy armor and power grids.',
  },
  nuclear_silo: {
    id: 'nuclear_silo',
    name: 'Nuclear Missile',
    faction: 'soviet',
    buildingType: 'nuclear_silo',
    chargeTime: 90,
    radius: 10.5,
    damage: 780,
    weaponType: 'nuke',
    description: 'Launches a tactical nuclear warhead obliterating everything at ground zero.',
  },
};

// ============================================================================
// Catalog Helpers
// ============================================================================

export const ALL_UNIT_IDS = Object.keys(UNITS) as UnitTypeId[];
export const ALL_BUILDING_IDS = Object.keys(BUILDINGS) as BuildingTypeId[];

export function isUnitType(id: EntityTypeId): id is UnitTypeId {
  return id in UNITS;
}

export function isBuildingType(id: EntityTypeId): id is BuildingTypeId {
  return id in BUILDINGS;
}

export function getEntityDef(id: EntityTypeId): UnitDef | BuildingDef {
  return isUnitType(id) ? UNITS[id] : BUILDINGS[id];
}

export function getFactionUnits(faction: Faction): UnitDef[] {
  return ALL_UNIT_IDS.map((id) => UNITS[id]).filter((u) => u.faction === faction);
}

export function getFactionBuildings(faction: Faction): BuildingDef[] {
  return ALL_BUILDING_IDS.map((id) => BUILDINGS[id]).filter((b) => b.faction === faction);
}

export function getBuildCategoryItems(
  faction: Faction,
  category: BuildCategory
): Array<UnitDef | BuildingDef> {
  if (category === 'structures' || category === 'defenses') {
    return getFactionBuildings(faction).filter(
      (b) => b.category === category && b.id !== 'allied_conyard' && b.id !== 'soviet_conyard'
    );
  }
  return getFactionUnits(faction).filter((u) => u.category === category);
}

export function hasPrerequisites(
  typeId: EntityTypeId,
  ownedBuildingTypes: ReadonlySet<BuildingTypeId>
): boolean {
  const def = getEntityDef(typeId);
  return def.prerequisites.every((req) => ownedBuildingTypes.has(req));
}
