// ============================================================================
// Red Alert 2: RTX — Procedural 3D Architectural Building & Prop Blueprints
// 100% from-scratch multi-part geometry for every Allied & Soviet building
// plus scenic map props (bridges, pines, trees, cliffs, ruins, lamps, crates).
// Scale: 1 tile = 2.0 world units (2x2 => 4x4, 3x3 => 6x6, 4x4 => 8x8).
// ============================================================================

import type {
  BuildingTypeId,
  MapPropKind,
  ModelBlueprint,
  ProceduralPrimitive,
} from '../shared/types';

function prim(
  shape: ProceduralPrimitive['shape'],
  x: number,
  y: number,
  z: number,
  sx: number,
  sy: number,
  sz: number,
  materialId: string,
  partRole: ProceduralPrimitive['partRole'],
  opts?: {
    rotation?: [number, number, number];
    emissive?: number;
    useFactionColor?: boolean;
    colorOverride?: [number, number, number, number];
  }
): ProceduralPrimitive {
  return {
    shape,
    position: { x, y, z },
    size: { x: sx, y: sy, z: sz },
    rotation: opts?.rotation
      ? { x: opts.rotation[0], y: opts.rotation[1], z: opts.rotation[2] }
      : undefined,
    materialId,
    partRole,
    emissive: opts?.emissive,
    useFactionColor: opts?.useFactionColor,
    colorOverride: opts?.colorOverride,
  };
}

// ============================================================================
// ALLIED BUILDINGS
// ============================================================================

const ALLIED_CONYARD_BLUEPRINT: ModelBlueprint = {
  id: 'allied_conyard',
  radius: 4.0,
  height: 5.4,
  primitives: [
    // Reinforced concrete foundation (4x4 tiles = 8x8 world units)
    prim('box', 0.0, 0.25, 0.0, 7.6, 0.5, 7.6, 'concrete_pad', 'hull'),
    // Main Allied command hall
    prim('box', -0.9, 1.45, -0.5, 4.6, 2.0, 5.2, 'allied_silver', 'hull'),
    // Iconic cobalt blue sloped armored roof & faction trim
    prim('box', -0.9, 2.65, -0.5, 4.8, 0.45, 5.4, 'allied_armor', 'hull', { useFactionColor: true }),
    // Front assembly bay opening & glowing holographic deck
    prim('box', 1.8, 1.15, 1.3, 2.8, 1.5, 3.4, 'reinforced_concrete', 'hull'),
    prim('box', 1.8, 0.62, 1.5, 2.2, 0.24, 2.6, 'chrono_core', 'glow', { emissive: 2.2 }),
    // Yellow safety hazard stripes along front apron
    prim('box', 1.8, 0.52, 3.45, 2.8, 0.08, 0.42, 'hazard_yellow', 'hull'),
    // Control tower & spinning communications radar dish
    prim('box', -2.4, 3.25, -2.0, 1.4, 1.2, 1.4, 'allied_silver', 'hull'),
    prim('box', -2.4, 3.4, -1.28, 1.1, 0.42, 0.14, 'glass_cockpit', 'hull'),
    prim('cylinder', -2.4, 4.2, -2.0, 0.24, 0.85, 0.24, 'dark_gunmetal', 'rotor'),
    prim('box', -2.4, 4.72, -2.0, 1.35, 0.65, 0.16, 'allied_chrome', 'rotor', {
      rotation: [-0.25, 0, 0],
    }),
    // Articulated construction crane tower & swinging boom arm!
    prim('cylinder', 2.2, 2.1, -1.8, 0.9, 3.4, 0.9, 'dark_gunmetal', 'turret'),
    prim('box', 2.2, 3.85, -1.8, 1.15, 0.72, 1.15, 'allied_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', 1.4, 4.55, -0.2, 0.42, 0.42, 4.2, 'hazard_yellow', 'turret', {
      rotation: [-0.24, 0.22, 0],
    }),
    prim('box', 0.95, 3.65, 1.45, 0.12, 1.6, 0.12, 'dark_gunmetal', 'turret'),
    prim('box', 0.95, 2.8, 1.45, 0.54, 0.28, 0.54, 'hazard_yellow', 'turret'),
    // Roof tactical beacon
    prim('sphere', -2.4, 5.15, -2.0, 0.24, 0.24, 0.24, 'chrono_core', 'glow', { emissive: 3.6 }),
  ],
};

const ALLIED_POWER_BLUEPRINT: ModelBlueprint = {
  id: 'allied_power',
  radius: 2.0,
  height: 3.6,
  primitives: [
    // 2x2 foundation
    prim('box', 0.0, 0.22, 0.0, 3.7, 0.44, 3.7, 'concrete_pad', 'hull'),
    // Main silver turbine building
    prim('box', 0.0, 1.05, 0.15, 3.1, 1.3, 2.8, 'allied_silver', 'hull'),
    prim('box', 0.0, 1.78, 0.15, 3.2, 0.24, 2.9, 'allied_armor', 'hull', { useFactionColor: true }),
    // Twin sleek cooling turbine domes
    prim('cylinder', -0.82, 2.25, -0.35, 1.15, 0.95, 1.15, 'allied_chrome', 'hull'),
    prim('cylinder', 0.82, 2.25, -0.35, 1.15, 0.95, 1.15, 'allied_chrome', 'hull'),
    // Glowing blue-cyan energy capacitor core in front
    prim('cylinder', 0.0, 1.48, 1.15, 0.96, 1.45, 0.96, 'chrono_core', 'glow', { emissive: 3.8 }),
    prim('cylinder', 0.0, 1.1, 1.15, 1.14, 0.16, 1.14, 'dark_gunmetal', 'coil'),
    prim('cylinder', 0.0, 1.72, 1.15, 1.14, 0.16, 1.14, 'dark_gunmetal', 'coil'),
    // Exhaust chimney stack
    prim('cylinder', 1.12, 2.7, -1.05, 0.48, 1.7, 0.48, 'dark_gunmetal', 'hull'),
  ],
};

const ALLIED_REFINERY_BLUEPRINT: ModelBlueprint = {
  id: 'allied_refinery',
  radius: 3.0,
  height: 4.4,
  primitives: [
    // 3x3 foundation
    prim('box', 0.0, 0.22, 0.0, 5.7, 0.44, 5.7, 'concrete_pad', 'hull'),
    // Rear processing plant
    prim('box', 0.0, 1.45, -1.1, 5.1, 2.1, 2.8, 'allied_silver', 'hull'),
    prim('box', 0.0, 2.6, -1.1, 5.2, 0.34, 2.95, 'allied_armor', 'hull', { useFactionColor: true }),
    // Twin industrial smelter smokestacks with glowing exhaust crowns
    prim('cylinder', -1.75, 3.35, -1.65, 0.72, 2.1, 0.72, 'dark_gunmetal', 'hull'),
    prim('cylinder', -0.65, 3.55, -1.65, 0.72, 2.5, 0.72, 'dark_gunmetal', 'hull'),
    prim('cylinder', -1.75, 4.38, -1.65, 0.56, 0.14, 0.56, 'furnace_glow', 'glow', {
      emissive: 3.0,
    }),
    prim('cylinder', -0.65, 4.78, -1.65, 0.56, 0.14, 0.56, 'furnace_glow', 'glow', {
      emissive: 3.0,
    }),
    // Open golden ore storage silo tank
    prim('cylinder', 1.65, 1.65, -1.0, 1.45, 2.3, 1.45, 'allied_chrome', 'hull'),
    prim('cylinder', 1.65, 2.82, -1.0, 1.18, 0.36, 1.18, 'ore_gold', 'crystal', { emissive: 2.6 }),
    // Front harvester unloading dock bay & glowing guide rails
    prim('box', -1.85, 0.88, 1.45, 0.85, 0.96, 2.4, 'reinforced_concrete', 'hull'),
    prim('box', 1.85, 0.88, 1.45, 0.85, 0.96, 2.4, 'reinforced_concrete', 'hull'),
    prim('box', 0.0, 0.5, 1.55, 2.8, 0.16, 2.2, 'asphalt_road', 'hull'),
    prim('box', 0.0, 0.58, 0.65, 2.5, 0.12, 0.45, 'hazard_yellow', 'hull'),
    prim('box', -1.36, 0.68, 1.55, 0.14, 0.14, 2.1, 'chrono_core', 'glow', { emissive: 2.6 }),
    prim('box', 1.36, 0.68, 1.55, 0.14, 0.14, 2.1, 'chrono_core', 'glow', { emissive: 2.6 }),
  ],
};

const ALLIED_BARRACKS_BLUEPRINT: ModelBlueprint = {
  id: 'allied_barracks',
  radius: 2.0,
  height: 2.9,
  primitives: [
    // 2x2 foundation
    prim('box', 0.0, 0.2, 0.0, 3.7, 0.4, 3.7, 'concrete_pad', 'hull'),
    // Armored training hall
    prim('box', -0.2, 1.02, -0.2, 2.9, 1.32, 2.6, 'allied_silver', 'hull'),
    // Cobalt striped arched/pitched roof
    prim('box', -0.2, 1.82, -0.2, 3.1, 0.38, 2.8, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    // Front armored bunker entrance & glowing doorway
    prim('box', 0.0, 0.82, 1.25, 1.4, 0.96, 0.72, 'reinforced_concrete', 'hull'),
    prim('box', 0.0, 0.76, 1.62, 0.82, 0.76, 0.08, 'headlight_glow', 'glow', { emissive: 2.4 }),
    // Sandbag perimeter guards at doorway
    prim('box', -1.15, 0.46, 1.35, 0.76, 0.42, 0.28, 'sandbag', 'hull'),
    prim('box', 1.15, 0.46, 1.35, 0.76, 0.42, 0.28, 'sandbag', 'hull'),
    // Guard watchtower & communications mast
    prim('box', 1.25, 1.68, -1.15, 0.92, 2.15, 0.92, 'allied_silver', 'hull'),
    prim('box', 1.25, 2.38, -1.15, 0.96, 0.28, 0.96, 'glass_cockpit', 'hull'),
    prim('cylinder', 1.25, 3.1, -1.15, 0.08, 1.1, 0.08, 'allied_chrome', 'hull'),
  ],
};

const ALLIED_WARFACTORY_BLUEPRINT: ModelBlueprint = {
  id: 'allied_warfactory',
  radius: 3.0,
  height: 3.9,
  primitives: [
    // 3x3 heavy tarmac pad
    prim('box', 0.0, 0.22, 0.0, 5.7, 0.44, 5.7, 'concrete_pad', 'hull'),
    // Massive sloped vehicle assembly cathedral
    prim('box', 0.0, 1.48, -0.45, 4.9, 2.15, 4.1, 'allied_silver', 'hull'),
    prim('box', 0.0, 2.7, -0.45, 5.1, 0.42, 4.3, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    // Sloped side buttresses
    prim('box', -2.52, 1.18, -0.45, 0.48, 1.56, 3.9, 'allied_armor', 'hull', {
      rotation: [0, 0, -0.22],
      useFactionColor: true,
    }),
    prim('box', 2.52, 1.18, -0.45, 0.48, 1.56, 3.9, 'allied_armor', 'hull', {
      rotation: [0, 0, 0.22],
      useFactionColor: true,
    }),
    // Open front armored vehicle bay ramp & interior glow
    prim('box', 0.0, 1.25, 1.62, 3.0, 1.7, 0.3, 'dark_gunmetal', 'hull'),
    prim('box', 0.0, 1.15, 1.72, 2.5, 1.38, 0.16, 'chrono_core', 'glow', { emissive: 2.2 }),
    prim('box', 0.0, 0.48, 2.25, 3.1, 0.12, 1.25, 'asphalt_road', 'hull'),
    prim('box', 0.0, 0.56, 2.78, 3.1, 0.06, 0.28, 'hazard_yellow', 'hull'),
    // Overhead crane gantry & rotating roof radar
    prim('box', 0.0, 3.12, 0.85, 4.4, 0.28, 0.34, 'hazard_yellow', 'hull'),
    prim('cylinder', 1.6, 3.32, -1.4, 0.28, 0.9, 0.28, 'dark_gunmetal', 'rotor'),
    prim('box', 1.6, 3.72, -1.4, 1.2, 0.55, 0.14, 'allied_chrome', 'rotor', {
      rotation: [-0.25, 0, 0],
    }),
    // Exhaust stacks
    prim('cylinder', -1.8, 3.25, -1.9, 0.44, 1.2, 0.44, 'dark_gunmetal', 'hull'),
    prim('cylinder', -1.1, 3.25, -1.9, 0.44, 1.2, 0.44, 'dark_gunmetal', 'hull'),
  ],
};

const PRISM_TOWER_BLUEPRINT: ModelBlueprint = {
  id: 'prism_tower',
  radius: 1.9,
  height: 6.4,
  primitives: [
    // Heavy octagonal armored pedestal (2x2)
    prim('box', 0.0, 0.26, 0.0, 3.5, 0.52, 3.5, 'concrete_pad', 'hull'),
    prim('cylinder', 0.0, 0.92, 0.0, 2.55, 0.88, 2.55, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    // Tall tapering brushed-chrome optical spire
    prim('cylinder', 0.0, 2.55, 0.0, 1.55, 2.6, 1.55, 'allied_silver', 'hull'),
    prim('cylinder', 0.0, 4.15, 0.0, 1.05, 0.95, 1.05, 'allied_chrome', 'hull'),
    // Glowing golden power conduit rings wrapping the spire
    prim('cylinder', 0.0, 1.9, 0.0, 1.72, 0.16, 1.72, 'prism_crystal', 'glow', { emissive: 3.4 }),
    prim('cylinder', 0.0, 2.95, 0.0, 1.48, 0.16, 1.48, 'prism_crystal', 'glow', { emissive: 3.4 }),
    prim('cylinder', 0.0, 3.85, 0.0, 1.24, 0.16, 1.24, 'prism_crystal', 'glow', { emissive: 3.8 }),
    // Triple high-polish mirror reflector vanes angling toward the apex crystal!
    prim('box', 0.0, 4.95, 0.95, 0.72, 1.42, 0.14, 'prism_mirror', 'turret', {
      rotation: [0.32, 0, 0],
    }),
    prim('box', -0.82, 4.95, -0.48, 0.72, 1.42, 0.14, 'prism_mirror', 'turret', {
      rotation: [-0.28, 2.094, 0],
    }),
    prim('box', 0.82, 4.95, -0.48, 0.72, 1.42, 0.14, 'prism_mirror', 'turret', {
      rotation: [-0.28, -2.094, 0],
    }),
    // ICONIC FLOATING RADIANT GOLD/WHITE REFRACTION PRISM CRYSTAL!
    prim('prism', 0.0, 5.65, 0.0, 1.08, 1.48, 1.08, 'prism_crystal', 'crystal', {
      rotation: [0, Math.PI * 0.25, 0],
      emissive: 5.2,
    }),
    prim('sphere', 0.0, 5.65, 0.0, 0.56, 0.56, 0.56, 'headlight_glow', 'glow', { emissive: 6.0 }),
  ],
};

const CHRONOSPHERE_BLUEPRINT: ModelBlueprint = {
  id: 'chronosphere',
  radius: 3.0,
  height: 4.8,
  primitives: [
    // 3x3 heavy Allied superweapon foundation
    prim('box', 0.0, 0.26, 0.0, 5.7, 0.52, 5.7, 'concrete_pad', 'hull'),
    prim('box', 0.0, 0.86, 0.0, 5.1, 0.78, 4.6, 'allied_silver', 'hull'),
    prim('box', 0.0, 1.32, 0.0, 5.2, 0.22, 4.7, 'allied_armor', 'hull', { useFactionColor: true }),
    // ICONIC TWIN GLOWING BLUE CHRONAL ENERGY DOMES!
    prim('sphere', -1.42, 2.48, 0.0, 2.05, 2.15, 2.05, 'chrono_core', 'crystal', { emissive: 4.6 }),
    prim('sphere', 1.42, 2.48, 0.0, 2.05, 2.15, 2.05, 'chrono_core', 'crystal', { emissive: 4.6 }),
    // High-polish chrome containment arches straddling each dome
    prim('cylinder', -1.42, 1.58, 0.0, 2.28, 0.24, 2.28, 'allied_chrome', 'coil'),
    prim('cylinder', 1.42, 1.58, 0.0, 2.28, 0.24, 2.28, 'allied_chrome', 'coil'),
    prim('cylinder', -1.42, 2.55, 0.0, 2.16, 0.16, 2.16, 'allied_chrome', 'coil'),
    prim('cylinder', 1.42, 2.55, 0.0, 2.16, 0.16, 2.16, 'allied_chrome', 'coil'),
    // Central energy synchronization bridge & emitter spire
    prim('box', 0.0, 2.35, 0.0, 1.15, 0.42, 0.62, 'allied_chrome', 'hull'),
    prim('cylinder', 0.0, 3.65, 0.0, 0.42, 2.2, 0.42, 'allied_chrome', 'coil'),
    prim('sphere', 0.0, 4.72, 0.0, 0.56, 0.56, 0.56, 'chrono_core', 'glow', { emissive: 5.5 }),
    // 4 Corner capacitor pylons
    prim('cylinder', -2.25, 1.95, 1.85, 0.42, 1.6, 0.42, 'allied_armor', 'coil', {
      useFactionColor: true,
    }),
    prim('cylinder', 2.25, 1.95, 1.85, 0.42, 1.6, 0.42, 'allied_armor', 'coil', {
      useFactionColor: true,
    }),
    prim('cylinder', -2.25, 1.95, -1.85, 0.42, 1.6, 0.42, 'allied_armor', 'coil', {
      useFactionColor: true,
    }),
    prim('cylinder', 2.25, 1.95, -1.85, 0.42, 1.6, 0.42, 'allied_armor', 'coil', {
      useFactionColor: true,
    }),
  ],
};

// ============================================================================
// SOVIET BUILDINGS
// ============================================================================

const SOVIET_CONYARD_BLUEPRINT: ModelBlueprint = {
  id: 'soviet_conyard',
  radius: 4.0,
  height: 5.5,
  primitives: [
    // Heavy brutalist 4x4 foundation
    prim('box', 0.0, 0.28, 0.0, 7.6, 0.56, 7.6, 'reinforced_concrete', 'hull'),
    // Main grim steel industrial fortress hall
    prim('box', -0.95, 1.55, -0.45, 4.7, 2.1, 5.4, 'soviet_steel', 'hull'),
    // Bold crimson armored roof plating
    prim('box', -0.95, 2.72, -0.45, 4.9, 0.48, 5.6, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    // Armored fabrication pit & glowing molten forge bed
    prim('box', 1.85, 1.12, 1.25, 2.8, 1.4, 3.4, 'dark_gunmetal', 'hull'),
    prim('box', 1.85, 0.65, 1.45, 2.1, 0.24, 2.5, 'furnace_glow', 'glow', { emissive: 2.6 }),
    // Heavy industrial smokestack
    prim('cylinder', -2.4, 3.65, -2.1, 0.92, 2.8, 0.92, 'dark_gunmetal', 'hull'),
    prim('cylinder', -2.4, 5.05, -2.1, 0.72, 0.16, 0.72, 'furnace_glow', 'glow', { emissive: 2.8 }),
    // Massive swinging Soviet gantry crane arm!
    prim('cylinder', 2.2, 2.2, -1.85, 1.05, 3.6, 1.05, 'soviet_steel', 'turret'),
    prim('box', 2.2, 4.0, -1.85, 1.32, 0.76, 1.32, 'soviet_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', 1.4, 4.72, -0.15, 0.52, 0.48, 4.3, 'dark_gunmetal', 'turret', {
      rotation: [-0.24, 0.2, 0],
    }),
    prim('box', 0.98, 3.72, 1.48, 0.16, 1.7, 0.16, 'soviet_steel', 'turret'),
    prim('box', 0.98, 2.82, 1.48, 0.64, 0.34, 0.64, 'hazard_yellow', 'turret'),
    // Corner red warning beacons
    prim('sphere', -3.2, 3.15, 2.2, 0.28, 0.28, 0.28, 'red_visor_glow', 'glow', { emissive: 3.8 }),
    prim('sphere', 3.2, 2.05, 2.8, 0.28, 0.28, 0.28, 'red_visor_glow', 'glow', { emissive: 3.8 }),
  ],
};

const TESLA_REACTOR_BLUEPRINT: ModelBlueprint = {
  id: 'tesla_reactor',
  radius: 2.0,
  height: 3.9,
  primitives: [
    // Heavy 2x2 foundation
    prim('box', 0.0, 0.24, 0.0, 3.7, 0.48, 3.7, 'reinforced_concrete', 'hull'),
    // Armored crimson flanking shields
    prim('box', -1.28, 1.12, 0.0, 0.76, 1.45, 2.7, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 1.28, 1.12, 0.0, 0.76, 1.45, 2.7, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    // Central electromagnetic cylindrical core glowing cyan!
    prim('cylinder', 0.0, 1.92, 0.0, 1.48, 2.8, 1.48, 'tesla_arc', 'glow', { emissive: 4.0 }),
    // Stacked gleaming copper induction coils wrapping the reactor
    prim('cylinder', 0.0, 1.15, 0.0, 1.92, 0.22, 1.92, 'tesla_copper', 'coil'),
    prim('cylinder', 0.0, 1.85, 0.0, 1.86, 0.22, 1.86, 'tesla_copper', 'coil'),
    prim('cylinder', 0.0, 2.55, 0.0, 1.78, 0.22, 1.78, 'tesla_copper', 'coil'),
    // Steel containment cap & top discharge finial
    prim('cylinder', 0.0, 3.38, 0.0, 1.35, 0.36, 1.35, 'tesla_steel', 'hull'),
    prim('sphere', 0.0, 3.78, 0.0, 0.56, 0.56, 0.56, 'tesla_arc', 'crystal', { emissive: 4.5 }),
  ],
};

const SOVIET_REFINERY_BLUEPRINT: ModelBlueprint = {
  id: 'soviet_refinery',
  radius: 3.0,
  height: 4.7,
  primitives: [
    // 3x3 heavy steel-concrete pad
    prim('box', 0.0, 0.24, 0.0, 5.7, 0.48, 5.7, 'reinforced_concrete', 'hull'),
    // Brutalist smelter foundry
    prim('box', 0.0, 1.52, -1.1, 5.2, 2.2, 2.9, 'soviet_steel', 'hull'),
    prim('box', 0.0, 2.7, -1.1, 5.3, 0.38, 3.05, 'soviet_armor', 'hull', { useFactionColor: true }),
    // Massive Soviet blast furnace stacks with fiery vents
    prim('cylinder', -1.65, 3.6, -1.65, 0.88, 2.4, 0.88, 'dark_gunmetal', 'hull'),
    prim('cylinder', -0.35, 3.8, -1.65, 0.88, 2.8, 0.88, 'dark_gunmetal', 'hull'),
    prim('cylinder', -1.65, 4.78, -1.65, 0.68, 0.16, 0.68, 'furnace_glow', 'glow', {
      emissive: 3.6,
    }),
    prim('cylinder', -0.35, 5.18, -1.65, 0.68, 0.16, 0.68, 'furnace_glow', 'glow', {
      emissive: 3.6,
    }),
    // Open golden ore smelter bin
    prim('box', 1.65, 1.52, -0.95, 1.65, 2.1, 1.65, 'dark_gunmetal', 'hull'),
    prim('box', 1.65, 2.62, -0.95, 1.35, 0.34, 1.35, 'ore_gold', 'crystal', { emissive: 2.6 }),
    // Front armored War Miner unloading bay
    prim('box', -1.88, 0.92, 1.48, 0.9, 1.0, 2.4, 'soviet_steel', 'hull'),
    prim('box', 1.88, 0.92, 1.48, 0.9, 1.0, 2.4, 'soviet_steel', 'hull'),
    prim('box', 0.0, 0.52, 1.55, 2.85, 0.16, 2.2, 'asphalt_road', 'hull'),
    prim('box', 0.0, 0.6, 0.65, 2.55, 0.12, 0.48, 'hazard_yellow', 'hull'),
    prim('box', -1.35, 0.72, 1.55, 0.14, 0.14, 2.1, 'red_visor_glow', 'glow', { emissive: 3.0 }),
    prim('box', 1.35, 0.72, 1.55, 0.14, 0.14, 2.1, 'red_visor_glow', 'glow', { emissive: 3.0 }),
  ],
};

const SOVIET_BARRACKS_BLUEPRINT: ModelBlueprint = {
  id: 'soviet_barracks',
  radius: 2.0,
  height: 3.3,
  primitives: [
    // 2x2 foundation
    prim('box', 0.0, 0.22, 0.0, 3.7, 0.44, 3.7, 'reinforced_concrete', 'hull'),
    // Iconic Soviet fortress-helmet arched barracks silhouette!
    prim('box', 0.0, 1.05, 0.0, 3.15, 1.3, 2.95, 'soviet_steel', 'hull'),
    prim('sphere', 0.0, 1.72, 0.0, 3.1, 1.58, 2.85, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    // Armored red-lit bunker doorway
    prim('box', 0.0, 0.85, 1.45, 1.5, 1.05, 0.64, 'dark_gunmetal', 'hull'),
    prim('box', 0.0, 0.78, 1.78, 0.88, 0.78, 0.08, 'furnace_glow', 'glow', { emissive: 2.5 }),
    // Iconic rooftop crimson beacon star crest
    prim('box', 0.0, 2.78, 0.0, 0.68, 0.68, 0.2, 'red_visor_glow', 'glow', {
      rotation: [0, 0, Math.PI * 0.25],
      emissive: 3.6,
    }),
    // Radio antenna
    prim('cylinder', -1.3, 2.5, -1.2, 0.08, 1.6, 0.08, 'dark_gunmetal', 'hull'),
  ],
};

const SOVIET_WARFACTORY_BLUEPRINT: ModelBlueprint = {
  id: 'soviet_warfactory',
  radius: 3.0,
  height: 4.2,
  primitives: [
    // 3x3 heavy armored foundation
    prim('box', 0.0, 0.24, 0.0, 5.7, 0.48, 5.7, 'reinforced_concrete', 'hull'),
    // Grim heavy assembly cathedral
    prim('box', 0.0, 1.58, -0.45, 5.0, 2.28, 4.2, 'soviet_steel', 'hull'),
    prim('box', 0.0, 2.82, -0.45, 5.2, 0.48, 4.4, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    // Sloped armored shoulder ribs
    prim('box', -2.55, 1.22, -0.45, 0.56, 1.64, 4.0, 'dark_gunmetal', 'hull', {
      rotation: [0, 0, -0.2],
    }),
    prim('box', 2.55, 1.22, -0.45, 0.56, 1.64, 4.0, 'dark_gunmetal', 'hull', {
      rotation: [0, 0, 0.2],
    }),
    // Massive open armored vehicle exit & fiery forge glow
    prim('box', 0.0, 1.32, 1.66, 3.15, 1.8, 0.32, 'dark_gunmetal', 'hull'),
    prim('box', 0.0, 1.22, 1.76, 2.6, 1.45, 0.16, 'furnace_glow', 'glow', { emissive: 2.8 }),
    prim('box', 0.0, 0.5, 2.28, 3.2, 0.12, 1.25, 'asphalt_road', 'hull'),
    prim('box', 0.0, 0.58, 2.8, 3.2, 0.06, 0.3, 'hazard_yellow', 'hull'),
    // Twin heavy foundry smokestacks
    prim('cylinder', -1.85, 3.55, -1.85, 0.62, 1.65, 0.62, 'dark_gunmetal', 'hull'),
    prim('cylinder', 1.85, 3.55, -1.85, 0.62, 1.65, 0.62, 'dark_gunmetal', 'hull'),
    prim('cylinder', -1.85, 4.38, -1.85, 0.48, 0.14, 0.48, 'furnace_glow', 'glow', {
      emissive: 3.4,
    }),
    prim('cylinder', 1.85, 4.38, -1.85, 0.48, 0.14, 0.48, 'furnace_glow', 'glow', {
      emissive: 3.4,
    }),
    // Red warning roof beacon
    prim('sphere', 0.0, 3.22, 1.35, 0.32, 0.32, 0.32, 'red_visor_glow', 'glow', { emissive: 3.8 }),
  ],
};

const TESLA_COIL_BLUEPRINT: ModelBlueprint = {
  id: 'tesla_coil',
  radius: 1.9,
  height: 6.5,
  primitives: [
    // Heavy Soviet armored bunker pedestal (2x2)
    prim('box', 0.0, 0.28, 0.0, 3.5, 0.56, 3.5, 'reinforced_concrete', 'hull'),
    prim('box', 0.0, 0.92, 0.0, 2.6, 0.88, 2.6, 'soviet_armor', 'hull', { useFactionColor: true }),
    // Dark tapered high-voltage steel spire
    prim('cylinder', 0.0, 2.85, 0.0, 1.25, 3.3, 1.25, 'tesla_steel', 'hull'),
    // 3 ICONIC GLEAMING COPPER INDUCTION RINGS!
    prim('cylinder', 0.0, 2.15, 0.0, 2.22, 0.28, 2.22, 'tesla_copper', 'coil'),
    prim('cylinder', 0.0, 3.15, 0.0, 1.88, 0.26, 1.88, 'tesla_copper', 'coil'),
    prim('cylinder', 0.0, 4.1, 0.0, 1.56, 0.24, 1.56, 'tesla_copper', 'coil'),
    // Glowing cyan plasma insulator bands between rings
    prim('cylinder', 0.0, 2.65, 0.0, 1.36, 0.2, 1.36, 'tesla_arc', 'glow', { emissive: 3.8 }),
    prim('cylinder', 0.0, 3.62, 0.0, 1.18, 0.2, 1.18, 'tesla_arc', 'glow', { emissive: 4.2 }),
    // 3 Vertical lightning conductor prongs
    prim('cylinder', 0.0, 4.95, 0.65, 0.14, 1.35, 0.14, 'tesla_steel', 'coil'),
    prim('cylinder', -0.56, 4.95, -0.34, 0.14, 1.35, 0.14, 'tesla_steel', 'coil'),
    prim('cylinder', 0.56, 4.95, -0.34, 0.14, 1.35, 0.14, 'tesla_steel', 'coil'),
    // HUGE CRACKLING ELECTRIC CYAN PLASMA ORB AT APEX!
    prim('sphere', 0.0, 5.78, 0.0, 1.28, 1.28, 1.28, 'tesla_arc', 'crystal', { emissive: 5.8 }),
    prim('sphere', 0.0, 5.78, 0.0, 0.68, 0.68, 0.68, 'headlight_glow', 'glow', { emissive: 6.5 }),
  ],
};

const NUCLEAR_SILO_BLUEPRINT: ModelBlueprint = {
  id: 'nuclear_silo',
  radius: 3.0,
  height: 4.6,
  primitives: [
    // Massive hardened 3x3 concrete launch bunker
    prim('box', 0.0, 0.3, 0.0, 5.7, 0.6, 5.7, 'reinforced_concrete', 'hull'),
    prim('box', 0.0, 1.1, 0.0, 5.1, 1.1, 5.1, 'soviet_steel', 'hull'),
    // Heavy circular blast collar
    prim('cylinder', 0.0, 1.78, 0.0, 3.6, 0.42, 3.6, 'dark_gunmetal', 'hull'),
    // Split crimson armored blast hatch doors
    prim('box', -1.55, 1.96, 0.0, 1.25, 0.24, 3.2, 'soviet_armor', 'hull', {
      rotation: [0, 0, 0.24],
      useFactionColor: true,
    }),
    prim('box', 1.55, 1.96, 0.0, 1.25, 0.24, 3.2, 'soviet_armor', 'hull', {
      rotation: [0, 0, -0.24],
      useFactionColor: true,
    }),
    // Deep silo furnace glow around missile base
    prim('cylinder', 0.0, 1.92, 0.0, 2.2, 0.16, 2.2, 'furnace_glow', 'glow', { emissive: 3.4 }),
    // Thermonuclear ICBM Warhead rising from launch tube!
    prim('cylinder', 0.0, 2.85, 0.0, 1.28, 1.85, 1.28, 'nuke_warhead', 'barrel'),
    prim('cone', 0.0, 4.25, 0.0, 1.28, 1.15, 1.28, 'soviet_armor', 'crystal', {
      useFactionColor: true,
    }),
    prim('cylinder', 0.0, 3.35, 0.0, 1.32, 0.24, 1.32, 'hazard_yellow', 'barrel'),
    // 4 Corner amber/red rotating nuclear warning beacons!
    prim('cylinder', -2.2, 1.92, 2.2, 0.44, 0.56, 0.44, 'dark_gunmetal', 'hull'),
    prim('cylinder', 2.2, 1.92, 2.2, 0.44, 0.56, 0.44, 'dark_gunmetal', 'hull'),
    prim('cylinder', -2.2, 1.92, -2.2, 0.44, 0.56, 0.44, 'dark_gunmetal', 'hull'),
    prim('cylinder', 2.2, 1.92, -2.2, 0.44, 0.56, 0.44, 'dark_gunmetal', 'hull'),
    prim('sphere', -2.2, 2.34, 2.2, 0.36, 0.36, 0.36, 'nuke_warning', 'glow', { emissive: 4.5 }),
    prim('sphere', 2.2, 2.34, 2.2, 0.36, 0.36, 0.36, 'nuke_warning', 'glow', { emissive: 4.5 }),
    prim('sphere', -2.2, 2.34, -2.2, 0.36, 0.36, 0.36, 'nuke_warning', 'glow', { emissive: 4.5 }),
    prim('sphere', 2.2, 2.34, -2.2, 0.36, 0.36, 0.36, 'nuke_warning', 'glow', { emissive: 4.5 }),
  ],
};

// ============================================================================
// SCENIC MAP PROPS (Steel Bridges, Pine Forests, Trees, Ruins, Rocks, Lamps)
// ============================================================================

export const PROP_BLUEPRINTS: Record<MapPropKind, ModelBlueprint> = {
  pine: {
    id: 'prop_pine',
    radius: 0.9,
    height: 3.4,
    primitives: [
      prim('cylinder', 0.0, 0.55, 0.0, 0.26, 1.1, 0.26, 'tree_bark', 'hull'),
      prim('cone', 0.0, 1.45, 0.0, 1.65, 1.35, 1.65, 'pine_foliage', 'hull'),
      prim('cone', 0.0, 2.25, 0.0, 1.28, 1.2, 1.28, 'pine_foliage', 'hull'),
      prim('cone', 0.0, 2.95, 0.0, 0.84, 0.95, 0.84, 'pine_foliage', 'hull'),
    ],
  },
  tree: {
    id: 'prop_tree',
    radius: 1.0,
    height: 3.1,
    primitives: [
      prim('cylinder', 0.0, 0.72, 0.0, 0.32, 1.44, 0.32, 'tree_bark', 'hull'),
      prim('sphere', 0.0, 2.05, 0.0, 1.75, 1.45, 1.75, 'pine_foliage', 'hull'),
      prim('sphere', 0.48, 2.35, 0.35, 1.15, 1.0, 1.15, 'grass_terrain', 'hull'),
      prim('sphere', -0.45, 1.85, -0.32, 1.1, 0.95, 1.1, 'pine_foliage', 'hull'),
    ],
  },
  bridge: {
    id: 'prop_bridge',
    radius: 6.0,
    height: 2.2,
    primitives: [
      // Main steel road deck spanning across the river (normalized 1x1x1 scaled by MapProp.size)
      prim('box', 0.0, 0.0, 0.0, 1.0, 0.22, 1.0, 'asphalt_road', 'hull'),
      // Heavy steel girder trusses on North & South bridge edges
      prim('box', 0.0, 0.55, -0.48, 1.0, 0.95, 0.08, 'bridge_steel', 'hull'),
      prim('box', 0.0, 0.55, 0.48, 1.0, 0.95, 0.08, 'bridge_steel', 'hull'),
      // Overhead steel arch crossbeams
      prim('box', -0.25, 1.02, 0.0, 0.05, 0.14, 1.0, 'bridge_steel', 'hull'),
      prim('box', 0.0, 1.02, 0.0, 0.05, 0.14, 1.0, 'bridge_steel', 'hull'),
      prim('box', 0.25, 1.02, 0.0, 0.05, 0.14, 1.0, 'bridge_steel', 'hull'),
      // Concrete support piers descending into river
      prim('box', -0.32, -0.78, 0.0, 0.09, 1.45, 0.92, 'reinforced_concrete', 'hull'),
      prim('box', 0.32, -0.78, 0.0, 0.09, 1.45, 0.92, 'reinforced_concrete', 'hull'),
    ],
  },
  rock: {
    id: 'prop_rock',
    radius: 1.1,
    height: 1.4,
    primitives: [
      prim('box', 0.0, 0.52, 0.0, 1.65, 1.05, 1.4, 'cliff_rock', 'hull', {
        rotation: [0.12, 0.45, 0.08],
      }),
      prim('box', 0.42, 0.34, -0.38, 0.95, 0.68, 0.92, 'cliff_rock', 'hull', {
        rotation: [-0.15, 0.9, 0.18],
      }),
    ],
  },
  ruin: {
    id: 'prop_ruin',
    radius: 1.6,
    height: 2.3,
    primitives: [
      prim('box', 0.0, 0.14, 0.0, 2.8, 0.28, 2.4, 'concrete_pad', 'hull'),
      prim('box', -1.15, 1.1, 0.0, 0.34, 1.9, 2.2, 'reinforced_concrete', 'hull'),
      prim('box', 0.0, 0.85, -1.05, 2.4, 1.4, 0.34, 'reinforced_concrete', 'hull'),
      prim('box', 0.85, 0.45, 0.65, 0.85, 0.55, 0.65, 'cliff_rock', 'hull', {
        rotation: [0.1, 0.4, 0.2],
      }),
    ],
  },
  lamp: {
    id: 'prop_lamp',
    radius: 0.4,
    height: 3.4,
    primitives: [
      prim('cylinder', 0.0, 1.55, 0.0, 0.16, 3.1, 0.16, 'dark_gunmetal', 'hull'),
      prim('box', 0.32, 3.05, 0.0, 0.78, 0.12, 0.16, 'dark_gunmetal', 'hull'),
      prim('box', 0.56, 2.94, 0.0, 0.34, 0.14, 0.24, 'headlight_glow', 'glow', { emissive: 4.0 }),
    ],
  },
  crate: {
    id: 'prop_crate',
    radius: 0.6,
    height: 0.95,
    primitives: [
      prim('box', 0.0, 0.44, 0.0, 0.9, 0.88, 0.9, 'crate_wood', 'hull'),
      prim('box', 0.0, 0.44, 0.0, 0.94, 0.16, 0.94, 'hazard_yellow', 'hull'),
      prim('box', 0.0, 0.9, 0.0, 0.36, 0.08, 0.36, 'ore_gold', 'glow', { emissive: 1.6 }),
    ],
  },
};

// ============================================================================
// Registry & Accessors
// ============================================================================

export const BUILDING_BLUEPRINTS: Record<BuildingTypeId, ModelBlueprint> = {
  allied_conyard: ALLIED_CONYARD_BLUEPRINT,
  allied_power: ALLIED_POWER_BLUEPRINT,
  allied_refinery: ALLIED_REFINERY_BLUEPRINT,
  allied_barracks: ALLIED_BARRACKS_BLUEPRINT,
  allied_warfactory: ALLIED_WARFACTORY_BLUEPRINT,
  prism_tower: PRISM_TOWER_BLUEPRINT,
  chronosphere: CHRONOSPHERE_BLUEPRINT,
  soviet_conyard: SOVIET_CONYARD_BLUEPRINT,
  tesla_reactor: TESLA_REACTOR_BLUEPRINT,
  soviet_refinery: SOVIET_REFINERY_BLUEPRINT,
  soviet_barracks: SOVIET_BARRACKS_BLUEPRINT,
  soviet_warfactory: SOVIET_WARFACTORY_BLUEPRINT,
  tesla_coil: TESLA_COIL_BLUEPRINT,
  nuclear_silo: NUCLEAR_SILO_BLUEPRINT,
};

export function getBuildingBlueprint(id: BuildingTypeId): ModelBlueprint {
  return BUILDING_BLUEPRINTS[id];
}

export function getPropBlueprint(kind: MapPropKind): ModelBlueprint {
  return PROP_BLUEPRINTS[kind];
}
