// ============================================================================
// Red Alert 2: RTX — Procedural 3D Articulated Unit Blueprints
// 100% from-scratch multi-part geometry for every Allied & Soviet unit.
// Coordinate convention: +Y up, +Z forward, +X right, ground contact at y = 0.
// ============================================================================

import type { ModelBlueprint, ProceduralPrimitive, UnitTypeId } from '../shared/types';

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
// ALLIED UNITS
// ============================================================================

const GI_BASE_PRIMITIVES: ProceduralPrimitive[] = [
  // Armored boots & legs
  prim('box', -0.11, 0.22, 0.0, 0.14, 0.44, 0.16, 'dark_gunmetal', 'hull'),
  prim('box', 0.11, 0.22, 0.0, 0.14, 0.44, 0.16, 'dark_gunmetal', 'hull'),
  // Armored cobalt torso & chest rig
  prim('box', 0.0, 0.66, 0.0, 0.36, 0.46, 0.24, 'allied_armor', 'hull', { useFactionColor: true }),
  // Shoulder pauldrons
  prim('box', -0.24, 0.8, 0.0, 0.14, 0.16, 0.2, 'allied_silver', 'hull'),
  prim('box', 0.24, 0.8, 0.0, 0.14, 0.16, 0.2, 'allied_silver', 'hull'),
  // Tactical backpack
  prim('box', 0.0, 0.68, -0.18, 0.26, 0.34, 0.14, 'uniform_allied', 'hull'),
  // Head & steel Allied combat helmet
  prim('sphere', 0.0, 1.0, 0.0, 0.2, 0.2, 0.2, 'skin_tone', 'hull'),
  prim('sphere', 0.0, 1.06, -0.01, 0.26, 0.18, 0.26, 'allied_armor', 'hull', {
    useFactionColor: true,
  }),
  // Illuminated tactical visor
  prim('box', 0.0, 1.01, 0.1, 0.16, 0.06, 0.06, 'chrono_core', 'glow', { emissive: 2.2 }),
  // Arms & M60/Assault rifle pointing +Z
  prim('box', 0.18, 0.68, 0.16, 0.1, 0.12, 0.28, 'uniform_allied', 'turret'),
  prim('box', 0.12, 0.68, 0.38, 0.08, 0.1, 0.56, 'dark_gunmetal', 'barrel'),
  prim('cylinder', 0.12, 0.7, 0.68, 0.05, 0.28, 0.05, 'allied_silver', 'barrel', {
    rotation: [Math.PI * 0.5, 0, 0],
  }),
];

/** Deployed GI fortified sandbag barricade + heavy tripod MG */
export const GI_DEPLOYED_BLUEPRINT: ModelBlueprint = {
  id: 'gi_deployed',
  radius: 0.68,
  height: 1.18,
  primitives: [
    ...GI_BASE_PRIMITIVES,
    // Semi-circular sandbag barricade ring around the front/sides
    prim('box', 0.0, 0.22, 0.52, 0.64, 0.44, 0.22, 'sandbag', 'hull'),
    prim('box', -0.46, 0.22, 0.32, 0.24, 0.44, 0.52, 'sandbag', 'hull', {
      rotation: [0, 0.55, 0],
    }),
    prim('box', 0.46, 0.22, 0.32, 0.24, 0.44, 0.52, 'sandbag', 'hull', {
      rotation: [0, -0.55, 0],
    }),
    prim('box', -0.55, 0.18, -0.1, 0.22, 0.36, 0.42, 'sandbag', 'hull'),
    prim('box', 0.55, 0.18, -0.1, 0.22, 0.36, 0.42, 'sandbag', 'hull'),
    // Heavy mounted Para-MG receiver & extended barrel
    prim('box', 0.0, 0.58, 0.52, 0.14, 0.16, 0.48, 'dark_gunmetal', 'barrel'),
    prim('cylinder', 0.0, 0.6, 0.88, 0.06, 0.45, 0.06, 'allied_chrome', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
  ],
};

const GI_BLUEPRINT: ModelBlueprint = {
  id: 'gi',
  radius: 0.45,
  height: 1.18,
  primitives: GI_BASE_PRIMITIVES,
};

const GRIZZLY_BLUEPRINT: ModelBlueprint = {
  id: 'grizzly',
  radius: 1.05,
  height: 1.38,
  primitives: [
    // Twin heavy armored tracks
    prim('box', -0.78, 0.26, 0.0, 0.36, 0.52, 2.25, 'tread_rubber', 'tread'),
    prim('box', 0.78, 0.26, 0.0, 0.36, 0.52, 2.25, 'tread_rubber', 'tread'),
    // Armored side track skirts with Allied silver finish
    prim('box', -0.84, 0.38, 0.0, 0.28, 0.3, 2.15, 'allied_silver', 'hull'),
    prim('box', 0.84, 0.38, 0.0, 0.28, 0.3, 2.15, 'allied_silver', 'hull'),
    // Sloped main battle tank hull
    prim('box', 0.0, 0.48, 0.0, 1.32, 0.48, 2.08, 'allied_silver', 'hull'),
    // Cobalt Allied glacis & faction armor stripe
    prim('box', 0.0, 0.56, 0.86, 1.24, 0.28, 0.52, 'allied_armor', 'hull', {
      rotation: [0.32, 0, 0],
      useFactionColor: true,
    }),
    prim('box', 0.0, 0.74, -0.05, 1.18, 0.08, 1.7, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    // Rear turbine engine deck louvers
    prim('box', 0.0, 0.74, -0.72, 1.05, 0.14, 0.58, 'dark_gunmetal', 'hull'),
    // Twin front headlights
    prim('box', -0.46, 0.56, 1.06, 0.18, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.8 }),
    prim('box', 0.46, 0.56, 1.06, 0.18, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.8 }),
    // Low-profile angular rotating turret
    prim('box', 0.0, 0.98, -0.04, 1.06, 0.44, 1.18, 'allied_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 1.0, 0.48, 0.88, 0.36, 0.36, 'allied_silver', 'turret', {
      rotation: [0.22, 0, 0],
    }),
    // Commander hatch & whip antenna
    prim('cylinder', -0.24, 1.24, -0.15, 0.34, 0.12, 0.34, 'dark_gunmetal', 'turret'),
    prim('cylinder', -0.4, 1.56, -0.45, 0.03, 0.72, 0.03, 'allied_chrome', 'turret'),
    // 105mm rifled cannon barrel + bore evacuator + muzzle brake
    prim('cylinder', 0.0, 0.98, 1.28, 0.13, 1.56, 0.13, 'dark_gunmetal', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.0, 0.98, 1.12, 0.2, 0.34, 0.2, 'allied_silver', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('box', 0.0, 0.98, 2.04, 0.2, 0.18, 0.18, 'dark_gunmetal', 'barrel'),
  ],
};

const PRISM_TANK_BLUEPRINT: ModelBlueprint = {
  id: 'prism_tank',
  radius: 1.1,
  height: 1.85,
  primitives: [
    // Sleek armored track pods
    prim('box', -0.82, 0.24, 0.0, 0.32, 0.48, 2.2, 'tread_rubber', 'tread'),
    prim('box', 0.82, 0.24, 0.0, 0.32, 0.48, 2.2, 'tread_rubber', 'tread'),
    prim('box', -0.88, 0.38, 0.0, 0.26, 0.24, 2.14, 'allied_silver', 'hull'),
    prim('box', 0.88, 0.38, 0.0, 0.26, 0.24, 2.14, 'allied_silver', 'hull'),
    // Futuristic wedge chassis
    prim('box', 0.0, 0.48, 0.0, 1.38, 0.44, 2.22, 'allied_silver', 'hull'),
    prim('box', 0.0, 0.56, 0.9, 1.28, 0.24, 0.54, 'allied_armor', 'hull', {
      rotation: [0.35, 0, 0],
      useFactionColor: true,
    }),
    // Rear twin optical capacitor energy rails
    prim('box', -0.45, 0.78, -0.68, 0.26, 0.24, 0.76, 'dark_gunmetal', 'hull'),
    prim('box', 0.45, 0.78, -0.68, 0.26, 0.24, 0.76, 'dark_gunmetal', 'hull'),
    prim('box', -0.45, 0.92, -0.68, 0.14, 0.08, 0.68, 'prism_crystal', 'glow', { emissive: 3.4 }),
    prim('box', 0.45, 0.92, -0.68, 0.14, 0.08, 0.68, 'prism_crystal', 'glow', { emissive: 3.4 }),
    // Headlights
    prim('box', -0.44, 0.54, 1.12, 0.18, 0.08, 0.06, 'headlight_glow', 'glow', { emissive: 2.5 }),
    prim('box', 0.44, 0.54, 1.12, 0.18, 0.08, 0.06, 'headlight_glow', 'glow', { emissive: 2.5 }),
    // Turret swivel base & support yoke
    prim('cylinder', 0.0, 0.84, 0.02, 0.92, 0.28, 0.92, 'allied_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', -0.42, 1.16, -0.08, 0.16, 0.52, 0.36, 'allied_chrome', 'turret'),
    prim('box', 0.42, 1.16, -0.08, 0.16, 0.52, 0.36, 'allied_chrome', 'turret'),
    // Iconic tilted high-polish mirror reflector array (metallic=1.0, roughness=0.05!)
    prim('box', 0.0, 1.38, -0.06, 0.98, 0.86, 0.12, 'prism_mirror', 'crystal', {
      rotation: [-0.42, 0, 0],
    }),
    prim('box', 0.0, 1.4, -0.14, 1.06, 0.94, 0.08, 'allied_chrome', 'turret', {
      rotation: [-0.42, 0, 0],
    }),
    // Radiant floating prism focusing crystal in front of the mirror dish
    prim('prism', 0.0, 1.48, 0.36, 0.44, 0.52, 0.44, 'prism_crystal', 'crystal', {
      rotation: [0.35, Math.PI * 0.25, 0],
      emissive: 4.8,
    }),
    // Optical focusing emitter prongs
    prim('cylinder', 0.0, 1.24, 0.54, 0.12, 0.62, 0.12, 'allied_chrome', 'barrel', {
      rotation: [Math.PI * 0.42, 0, 0],
    }),
  ],
};

const CHRONO_MINER_BLUEPRINT: ModelBlueprint = {
  id: 'chrono_miner',
  radius: 1.25,
  height: 1.65,
  primitives: [
    // Heavy wide harvester tracks
    prim('box', -0.96, 0.28, 0.0, 0.42, 0.56, 2.6, 'tread_rubber', 'tread'),
    prim('box', 0.96, 0.28, 0.0, 0.42, 0.56, 2.6, 'tread_rubber', 'tread'),
    // Main armored lower chassis
    prim('box', 0.0, 0.54, -0.08, 1.66, 0.52, 2.45, 'allied_silver', 'hull'),
    // Forward armored cab with tinted canopy
    prim('box', 0.0, 1.02, 0.52, 1.34, 0.56, 0.96, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 1.08, 0.92, 1.12, 0.28, 0.26, 'glass_cockpit', 'hull'),
    // Heavy serrated front ore scoop / dozer blade
    prim('box', 0.0, 0.32, 1.44, 1.88, 0.48, 0.32, 'hazard_yellow', 'hull', {
      rotation: [-0.36, 0, 0],
    }),
    prim('box', -0.82, 0.36, 1.28, 0.22, 0.42, 0.54, 'dark_gunmetal', 'hull'),
    prim('box', 0.82, 0.36, 1.28, 0.22, 0.42, 0.54, 'dark_gunmetal', 'hull'),
    // Rear open ore hopper filled with glowing golden ore!
    prim('box', 0.0, 0.94, -0.68, 1.56, 0.54, 1.28, 'dark_gunmetal', 'hull'),
    prim('box', 0.0, 1.2, -0.68, 1.26, 0.28, 1.04, 'ore_gold', 'crystal', { emissive: 2.2 }),
    // Iconic glowing cyan Chrono-Core spheres & containment rings on flanks + roof
    prim('sphere', -0.86, 0.96, -0.45, 0.36, 0.36, 0.36, 'chrono_core', 'glow', { emissive: 4.0 }),
    prim('sphere', 0.86, 0.96, -0.45, 0.36, 0.36, 0.36, 'chrono_core', 'glow', { emissive: 4.0 }),
    prim('cylinder', 0.0, 1.44, 0.45, 0.42, 0.28, 0.42, 'allied_chrome', 'coil'),
    prim('sphere', 0.0, 1.62, 0.45, 0.32, 0.32, 0.32, 'chrono_core', 'crystal', { emissive: 4.5 }),
    // Headlights
    prim('box', -0.52, 0.72, 1.12, 0.22, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.8 }),
    prim('box', 0.52, 0.72, 1.12, 0.22, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.8 }),
  ],
};

const HARRIER_BLUEPRINT: ModelBlueprint = {
  id: 'harrier',
  radius: 1.1,
  height: 0.95,
  primitives: [
    // Sleek central fuselage
    prim('box', 0.0, 0.44, 0.1, 0.56, 0.42, 2.35, 'allied_silver', 'hull'),
    // Pointed radar nose cone
    prim('cone', 0.0, 0.44, 1.68, 0.52, 0.92, 0.52, 'allied_armor', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
      useFactionColor: true,
    }),
    // Bubble cockpit canopy
    prim('sphere', 0.0, 0.68, 0.62, 0.42, 0.28, 0.88, 'glass_cockpit', 'hull'),
    // Twin side air intakes
    prim('box', -0.42, 0.44, 0.24, 0.28, 0.34, 1.05, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 0.42, 0.44, 0.24, 0.28, 0.34, 1.05, 'allied_armor', 'hull', {
      useFactionColor: true,
    }),
    // Iconic swept-back delta wings
    prim('box', -1.06, 0.46, -0.18, 1.48, 0.09, 0.84, 'allied_silver', 'wing', {
      rotation: [0, 0.34, -0.06],
    }),
    prim('box', 1.06, 0.46, -0.18, 1.48, 0.09, 0.84, 'allied_silver', 'wing', {
      rotation: [0, -0.34, 0.06],
    }),
    // Cobalt wingtip stripes
    prim('box', -1.58, 0.45, -0.42, 0.38, 0.1, 0.58, 'allied_armor', 'wing', {
      rotation: [0, 0.34, -0.06],
      useFactionColor: true,
    }),
    prim('box', 1.58, 0.45, -0.42, 0.38, 0.1, 0.58, 'allied_armor', 'wing', {
      rotation: [0, -0.34, 0.06],
      useFactionColor: true,
    }),
    // Twin canted vertical tail stabilizers
    prim('box', -0.34, 0.78, -0.92, 0.08, 0.64, 0.62, 'allied_armor', 'wing', {
      rotation: [0.18, 0, 0.22],
      useFactionColor: true,
    }),
    prim('box', 0.34, 0.78, -0.92, 0.08, 0.64, 0.62, 'allied_armor', 'wing', {
      rotation: [0.18, 0, -0.22],
      useFactionColor: true,
    }),
    // Underwing Maverick/Sidewinder missiles
    prim('cylinder', -0.96, 0.3, -0.05, 0.11, 0.88, 0.11, 'nuke_warhead', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.96, 0.3, -0.05, 0.11, 0.88, 0.11, 'nuke_warhead', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    // Twin rear exhaust nozzles & glowing afterburner plumes
    prim('cylinder', -0.2, 0.42, -1.16, 0.22, 0.32, 0.22, 'dark_gunmetal', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.2, 0.42, -1.16, 0.22, 0.32, 0.22, 'dark_gunmetal', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cone', -0.2, 0.42, -1.52, 0.2, 0.54, 0.2, 'jet_afterburner', 'glow', {
      rotation: [-Math.PI * 0.5, 0, 0],
      emissive: 4.5,
    }),
    prim('cone', 0.2, 0.42, -1.52, 0.2, 0.54, 0.2, 'jet_afterburner', 'glow', {
      rotation: [-Math.PI * 0.5, 0, 0],
      emissive: 4.5,
    }),
  ],
};

// ============================================================================
// SOVIET UNITS
// ============================================================================

const CONSCRIPT_BLUEPRINT: ModelBlueprint = {
  id: 'conscript',
  radius: 0.45,
  height: 1.16,
  primitives: [
    // Heavy marching boots
    prim('box', -0.1, 0.16, 0.0, 0.13, 0.32, 0.16, 'tread_rubber', 'hull'),
    prim('box', 0.1, 0.16, 0.0, 0.13, 0.32, 0.16, 'tread_rubber', 'hull'),
    // Iconic flared Soviet greatcoat silhouette
    prim('cone', 0.0, 0.56, 0.0, 0.44, 0.68, 0.34, 'uniform_soviet', 'hull'),
    // Crimson shoulder insignia & chest belt
    prim('box', -0.22, 0.8, 0.0, 0.13, 0.14, 0.2, 'soviet_armor', 'hull', { useFactionColor: true }),
    prim('box', 0.22, 0.8, 0.0, 0.13, 0.14, 0.2, 'soviet_armor', 'hull', { useFactionColor: true }),
    prim('box', 0.0, 0.68, -0.16, 0.24, 0.28, 0.12, 'soviet_steel', 'hull'),
    // Head & iconic ushanka / domed Soviet helmet with crimson badge
    prim('sphere', 0.0, 0.98, 0.0, 0.19, 0.19, 0.19, 'skin_tone', 'hull'),
    prim('box', 0.0, 1.07, 0.0, 0.25, 0.18, 0.24, 'uniform_soviet', 'hull'),
    prim('box', 0.0, 1.08, 0.13, 0.08, 0.07, 0.03, 'soviet_armor', 'glow', {
      useFactionColor: true,
      emissive: 1.2,
    }),
    // PPSh / AK rifle pointing +Z
    prim('box', 0.16, 0.66, 0.24, 0.09, 0.11, 0.46, 'crate_wood', 'barrel'),
    prim('cylinder', 0.16, 0.68, 0.62, 0.05, 0.38, 0.05, 'dark_gunmetal', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
  ],
};

const RHINO_BLUEPRINT: ModelBlueprint = {
  id: 'rhino',
  radius: 1.15,
  height: 1.48,
  primitives: [
    // Wide armored Soviet tracks
    prim('box', -0.88, 0.28, 0.0, 0.44, 0.56, 2.38, 'tread_rubber', 'tread'),
    prim('box', 0.88, 0.28, 0.0, 0.44, 0.56, 2.38, 'tread_rubber', 'tread'),
    // Heavy mudguards
    prim('box', -0.92, 0.52, 0.0, 0.4, 0.14, 2.34, 'soviet_steel', 'hull'),
    prim('box', 0.92, 0.52, 0.0, 0.4, 0.14, 2.34, 'soviet_steel', 'hull'),
    // Bulky sloped gunmetal & crimson hull
    prim('box', 0.0, 0.54, 0.0, 1.46, 0.54, 2.26, 'soviet_steel', 'hull'),
    prim('box', 0.0, 0.62, 0.94, 1.38, 0.34, 0.56, 'soviet_armor', 'hull', {
      rotation: [0.36, 0, 0],
      useFactionColor: true,
    }),
    // Twin rear external cylindrical fuel drums
    prim('cylinder', -0.42, 0.8, -1.04, 0.24, 0.52, 0.24, 'soviet_armor', 'hull', {
      rotation: [0, 0, Math.PI * 0.5],
      useFactionColor: true,
    }),
    prim('cylinder', 0.42, 0.8, -1.04, 0.24, 0.52, 0.24, 'soviet_armor', 'hull', {
      rotation: [0, 0, Math.PI * 0.5],
      useFactionColor: true,
    }),
    // Armored headlights
    prim('box', -0.5, 0.64, 1.14, 0.18, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.6 }),
    prim('box', 0.5, 0.64, 1.14, 0.18, 0.1, 0.08, 'headlight_glow', 'glow', { emissive: 2.6 }),
    // Chunky heavy cast-steel Soviet turret
    prim('box', 0.0, 1.06, -0.02, 1.24, 0.5, 1.32, 'soviet_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 1.08, -0.58, 1.08, 0.44, 0.34, 'soviet_steel', 'turret'),
    prim('cylinder', 0.28, 1.36, -0.12, 0.36, 0.14, 0.36, 'dark_gunmetal', 'turret'),
    // Thick 120mm heavy cannon barrel
    prim('cylinder', 0.0, 1.06, 1.38, 0.17, 1.66, 0.17, 'dark_gunmetal', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.0, 1.06, 1.18, 0.26, 0.38, 0.26, 'soviet_steel', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('box', 0.0, 1.06, 2.2, 0.26, 0.24, 0.22, 'dark_gunmetal', 'barrel'),
  ],
};

const APOCALYPSE_BLUEPRINT: ModelBlueprint = {
  id: 'apocalypse',
  radius: 1.45,
  height: 1.98,
  primitives: [
    // ICONIC QUAD-TREAD JUGGERNAUT — 4 Independent Armored Track Pods!
    prim('box', -1.16, 0.32, 0.92, 0.54, 0.64, 1.18, 'tread_rubber', 'tread'),
    prim('box', 1.16, 0.32, 0.92, 0.54, 0.64, 1.18, 'tread_rubber', 'tread'),
    prim('box', -1.16, 0.32, -0.92, 0.54, 0.64, 1.18, 'tread_rubber', 'tread'),
    prim('box', 1.16, 0.32, -0.92, 0.54, 0.64, 1.18, 'tread_rubber', 'tread'),
    // Heavy armor fenders over all 4 track pods
    prim('box', -1.16, 0.68, 0.92, 0.6, 0.18, 1.24, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 1.16, 0.68, 0.92, 0.6, 0.18, 1.24, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', -1.16, 0.68, -0.92, 0.6, 0.18, 1.24, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 1.16, 0.68, -0.92, 0.6, 0.18, 1.24, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    // Massive brutalist armored main hull
    prim('box', 0.0, 0.68, 0.0, 1.88, 0.68, 2.74, 'soviet_steel', 'hull'),
    // Sloped front bulldozer glacis & crimson armor chevrons
    prim('box', 0.0, 0.72, 1.32, 1.72, 0.48, 0.58, 'soviet_armor', 'hull', {
      rotation: [0.38, 0, 0],
      useFactionColor: true,
    }),
    // Glowing sinister red viewport slits
    prim('box', -0.44, 0.86, 1.46, 0.36, 0.1, 0.08, 'red_visor_glow', 'glow', { emissive: 4.2 }),
    prim('box', 0.44, 0.86, 1.46, 0.36, 0.1, 0.08, 'red_visor_glow', 'glow', { emissive: 4.2 }),
    // Heavy vertical exhaust stacks at rear
    prim('cylinder', -0.68, 1.18, -1.24, 0.2, 0.74, 0.2, 'dark_gunmetal', 'hull'),
    prim('cylinder', 0.68, 1.18, -1.24, 0.2, 0.74, 0.2, 'dark_gunmetal', 'hull'),
    // Colossal armored turret
    prim('box', 0.0, 1.32, -0.06, 1.66, 0.64, 1.68, 'soviet_armor', 'turret', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 1.38, 0.64, 1.44, 0.52, 0.42, 'soviet_steel', 'turret'),
    // TWIN Heavy 125mm Mammoth Cannons!
    prim('cylinder', -0.34, 1.34, 1.66, 0.18, 1.98, 0.18, 'dark_gunmetal', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.34, 1.34, 1.66, 0.18, 1.98, 0.18, 'dark_gunmetal', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('box', -0.34, 1.34, 2.62, 0.28, 0.26, 0.24, 'soviet_steel', 'barrel'),
    prim('box', 0.34, 1.34, 2.62, 0.28, 0.26, 0.24, 'soviet_steel', 'barrel'),
    // Twin Rear Mammoth AA Missile Pods!
    prim('box', -0.82, 1.72, -0.58, 0.46, 0.42, 0.72, 'dark_gunmetal', 'turret', {
      rotation: [-0.28, 0, 0],
    }),
    prim('box', 0.82, 1.72, -0.58, 0.46, 0.42, 0.72, 'dark_gunmetal', 'turret', {
      rotation: [-0.28, 0, 0],
    }),
    prim('box', -0.82, 1.78, -0.24, 0.36, 0.26, 0.08, 'nuke_warning', 'glow', { emissive: 2.2 }),
    prim('box', 0.82, 1.78, -0.24, 0.36, 0.26, 0.08, 'nuke_warning', 'glow', { emissive: 2.2 }),
  ],
};

const WAR_MINER_BLUEPRINT: ModelBlueprint = {
  id: 'war_miner',
  radius: 1.3,
  height: 1.78,
  primitives: [
    // Heavy tracks
    prim('box', -0.98, 0.3, 0.0, 0.46, 0.6, 2.66, 'tread_rubber', 'tread'),
    prim('box', 0.98, 0.3, 0.0, 0.46, 0.6, 2.66, 'tread_rubber', 'tread'),
    // Heavy Soviet gunmetal lower hull
    prim('box', 0.0, 0.58, -0.06, 1.72, 0.56, 2.52, 'soviet_steel', 'hull'),
    // Armored crimson front cab
    prim('box', 0.0, 1.06, 0.56, 1.44, 0.54, 1.02, 'soviet_armor', 'hull', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 1.1, 1.02, 1.1, 0.2, 0.16, 'red_visor_glow', 'glow', { emissive: 2.8 }),
    // Heavy armored front plow scoop with hazard teeth
    prim('box', 0.0, 0.34, 1.5, 1.96, 0.52, 0.34, 'dark_gunmetal', 'hull', {
      rotation: [-0.34, 0, 0],
    }),
    prim('box', 0.0, 0.18, 1.62, 1.88, 0.14, 0.18, 'hazard_yellow', 'hull'),
    // Rear heavy ore bin brimming with glowing ore
    prim('box', 0.0, 0.98, -0.7, 1.62, 0.58, 1.32, 'soviet_steel', 'hull'),
    prim('box', 0.0, 1.24, -0.7, 1.32, 0.3, 1.08, 'ore_gold', 'crystal', { emissive: 2.2 }),
    // Defensive top 20mm autocannon turret!
    prim('cylinder', 0.0, 1.48, 0.46, 0.68, 0.32, 0.68, 'dark_gunmetal', 'turret'),
    prim('cylinder', -0.1, 1.52, 1.06, 0.08, 0.88, 0.08, 'soviet_steel', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.1, 1.52, 1.06, 0.08, 0.88, 0.08, 'soviet_steel', 'barrel', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
  ],
};

const KIROV_BLUEPRINT: ModelBlueprint = {
  id: 'kirov',
  radius: 1.8,
  height: 2.45,
  primitives: [
    // ICONIC MASSIVE CRIMSON & STEEL ZEPPELIN ENVELOPE
    prim('sphere', 0.0, 1.48, 0.0, 2.05, 1.72, 4.95, 'kirov_envelope', 'hull', {
      useFactionColor: true,
    }),
    // Steel reinforcement ribs along the dirigible belly & spine
    prim('box', 0.0, 2.26, 0.0, 0.32, 0.2, 3.4, 'soviet_steel', 'hull'),
    prim('cylinder', 0.0, 1.48, 0.55, 2.06, 0.24, 2.06, 'soviet_steel', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 0.0, 1.48, -0.55, 1.98, 0.24, 1.98, 'soviet_steel', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    // Bold yellow-gold & steel shark-mouth nose markings!
    prim('cone', 0.0, 1.48, 2.48, 1.12, 0.88, 1.12, 'kirov_stripe', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('box', -0.78, 1.52, 1.55, 0.18, 0.26, 0.92, 'kirov_stripe', 'hull'),
    prim('box', 0.78, 1.52, 1.55, 0.18, 0.26, 0.92, 'kirov_stripe', 'hull'),
    prim('sphere', -0.62, 1.68, 1.82, 0.22, 0.22, 0.22, 'red_visor_glow', 'glow', { emissive: 3.5 }),
    prim('sphere', 0.62, 1.68, 1.82, 0.22, 0.22, 0.22, 'red_visor_glow', 'glow', { emissive: 3.5 }),
    // Four massive cruciform tail stabilizing fins
    prim('box', 0.0, 2.28, -2.02, 0.14, 1.05, 1.25, 'soviet_armor', 'wing', {
      useFactionColor: true,
    }),
    prim('box', 0.0, 0.72, -2.02, 0.14, 0.92, 1.15, 'soviet_steel', 'wing'),
    prim('box', -1.26, 1.48, -2.02, 1.15, 0.14, 1.25, 'soviet_armor', 'wing', {
      useFactionColor: true,
    }),
    prim('box', 1.26, 1.48, -2.02, 1.15, 0.14, 1.25, 'soviet_armor', 'wing', {
      useFactionColor: true,
    }),
    // Armored underslung bomb-bay gondola
    prim('box', 0.0, 0.36, 0.2, 0.78, 0.56, 2.1, 'dark_gunmetal', 'hull'),
    prim('box', 0.0, 0.38, 1.18, 0.62, 0.28, 0.26, 'red_visor_glow', 'glow', { emissive: 3.2 }),
    prim('box', 0.0, 0.08, -0.1, 0.52, 0.14, 1.15, 'hazard_yellow', 'barrel'),
    // Twin side outrigger engine pods & spinning propellers!
    prim('box', -0.82, 0.44, -0.32, 0.92, 0.14, 0.22, 'soviet_steel', 'hull'),
    prim('box', 0.82, 0.44, -0.32, 0.92, 0.14, 0.22, 'soviet_steel', 'hull'),
    prim('cylinder', -1.28, 0.44, -0.32, 0.32, 0.86, 0.32, 'dark_gunmetal', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('cylinder', 1.28, 0.44, -0.32, 0.32, 0.86, 0.32, 'dark_gunmetal', 'hull', {
      rotation: [Math.PI * 0.5, 0, 0],
    }),
    prim('box', -1.28, 0.44, -0.78, 0.94, 0.12, 0.06, 'allied_chrome', 'rotor'),
    prim('box', 1.28, 0.44, -0.78, 0.94, 0.12, 0.06, 'allied_chrome', 'rotor'),
  ],
};

// ============================================================================
// Registry & Accessor
// ============================================================================

export const UNIT_BLUEPRINTS: Record<UnitTypeId, ModelBlueprint> = {
  gi: GI_BLUEPRINT,
  grizzly: GRIZZLY_BLUEPRINT,
  prism_tank: PRISM_TANK_BLUEPRINT,
  chrono_miner: CHRONO_MINER_BLUEPRINT,
  harrier: HARRIER_BLUEPRINT,
  conscript: CONSCRIPT_BLUEPRINT,
  rhino: RHINO_BLUEPRINT,
  apocalypse: APOCALYPSE_BLUEPRINT,
  war_miner: WAR_MINER_BLUEPRINT,
  kirov: KIROV_BLUEPRINT,
};

export function getUnitBlueprint(id: UnitTypeId, deployed = false): ModelBlueprint {
  if (id === 'gi' && deployed) {
    return GI_DEPLOYED_BLUEPRINT;
  }
  return UNIT_BLUEPRINTS[id];
}
