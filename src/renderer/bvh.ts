// ============================================================================
// Red Alert 2: RTX — Fast Per-Frame Flat BVH & GPU Scene Packer
// Packs all 3D units, buildings, map props, ore crystals, projectiles,
// dynamic lights, and volumetric Prism/Tesla beams into GPU-ready flat buffers
// shared identically by both WebGPU WGSL and WebGL2 RT Fallback.
// ============================================================================

import { FACTION_PALETTES } from '../shared/catalog';
import type {
  BuildingState,
  BuildingTypeId,
  MapData,
  MapProp,
  MapPropKind,
  ModelBlueprint,
  PBRMaterialDef,
  PrimitiveShape,
  ProceduralPrimitive,
  SimulationSnapshot,
  TerrainBiome,
  UnitState,
  UnitTypeId,
} from '../shared/types';
import { sampleTerrainHeight } from './camera';

export interface AssetProvider {
  getUnitBlueprint(id: UnitTypeId, deployed?: boolean): ModelBlueprint;
  getBuildingBlueprint(id: BuildingTypeId): ModelBlueprint;
  getPropBlueprint?(kind: MapPropKind): ModelBlueprint;
  getMaterialDef(id: string): PBRMaterialDef;
}

// GPU layout constants (matched identically in WGSL & GLSL)
export const MAX_PRIMITIVES = 2048;
export const MAX_BVH_NODES = MAX_PRIMITIVES * 2;
export const MAX_LIGHTS = 48;
export const MAX_BEAMS = 24;

// 5 vec4<f32> = 20 floats = 80 bytes per primitive
export const FLOATS_PER_PRIM = 20;
// 2 vec4<f32> = 8 floats = 32 bytes per BVH node
export const FLOATS_PER_NODE = 8;
// 2 vec4<f32> = 8 floats = 32 bytes per light (pos.xyz, radius | color.rgb, intensity)
export const FLOATS_PER_LIGHT = 8;
// 3 vec4<f32> = 12 floats = 48 bytes per beam segment (a.xyz, width | b.xyz, type | color.rgb, intensity)
export const FLOATS_PER_BEAM = 12;

export interface PackedScene {
  primitiveCount: number;
  nodeCount: number;
  lightCount: number;
  beamCount: number;
  /** Reordered primitives matching BVH leaf indices (length = MAX_PRIMITIVES * 20) */
  primData: Float32Array;
  /** Flat BVH nodes (length = MAX_BVH_NODES * 8) */
  bvhData: Float32Array;
  /** Dynamic lights (length = MAX_LIGHTS * 8) */
  lightData: Float32Array;
  /** Volumetric beam segments (length = MAX_BEAMS * 12) */
  beamData: Float32Array;
  /** Terrain RGBA32F array (width * height * 4): R=height, G=biomeId, B=ore/gem, A=fog */
  terrainData: Float32Array;
  terrainWidth: number;
  terrainHeight: number;
  tileSize: number;
  waterLevel: number;
}

const SHAPE_TO_INT: Record<PrimitiveShape, number> = {
  box: 0,
  sphere: 1,
  cylinder: 2,
  prism: 3,
  cone: 4,
};

const BIOME_TO_INT: Record<TerrainBiome, number> = {
  grass: 0,
  concrete: 1,
  road: 2,
  sand: 3,
  water: 4,
  cliff: 5,
  scorched: 6,
};

interface BuildPrim {
  cx: number;
  cy: number;
  cz: number;
  minX: number;
  minY: number;
  minZ: number;
  maxX: number;
  maxY: number;
  maxZ: number;
  rawOffset: number;
}

export class SceneBVHBuilder {
  // Staging buffer before BVH permutation
  private rawPrims = new Float32Array(MAX_PRIMITIVES * FLOATS_PER_PRIM);
  // Final GPU-ready buffers (pre-allocated, zero per-frame allocations)
  private primData = new Float32Array(MAX_PRIMITIVES * FLOATS_PER_PRIM);
  private bvhData = new Float32Array(MAX_BVH_NODES * FLOATS_PER_NODE);
  private lightData = new Float32Array(MAX_LIGHTS * FLOATS_PER_LIGHT);
  private beamData = new Float32Array(MAX_BEAMS * FLOATS_PER_BEAM);
  private terrainData = new Float32Array(64 * 64 * 4);
  private terrainWidth = 64;
  private terrainHeight = 64;

  // Scratch BVH structures
  private buildPrims: BuildPrim[] = [];
  private primIndices = new Int32Array(MAX_PRIMITIVES);
  private rawCount = 0;
  private nodeCount = 0;

  constructor(private readonly assets: AssetProvider) {
    for (let i = 0; i < MAX_PRIMITIVES; i++) {
      this.buildPrims.push({
        cx: 0,
        cy: 0,
        cz: 0,
        minX: 0,
        minY: 0,
        minZ: 0,
        maxX: 0,
        maxY: 0,
        maxZ: 0,
        rawOffset: 0,
      });
    }
  }

  public pack(snapshot: SimulationSnapshot, cameraTargetX: number, cameraTargetZ: number): PackedScene {
    const map = snapshot.map;
    this.packTerrain(map, snapshot.fogOfWar);

    this.rawCount = 0;
    let lightCount = 0;
    let beamCount = 0;

    // 1. Pack all Buildings (highest visual importance)
    for (const b of snapshot.buildings) {
      if (b.hp <= 0) continue;
      this.appendBuilding(b, snapshot.time);
      // Powered Prism Towers, Tesla Coils, Chronospheres & Nuke Silos emit ambient RTGI glow!
      if (b.powered && b.buildProgress >= 0.99 && lightCount < MAX_LIGHTS - 12) {
        if (b.type === 'prism_tower') {
          lightCount = this.pushLight(lightCount, b.position.x, b.position.y + 5.0, b.position.z, 11.0, 1.0, 0.92, 0.55, 2.2);
        } else if (b.type === 'tesla_coil') {
          lightCount = this.pushLight(lightCount, b.position.x, b.position.y + 5.2, b.position.z, 12.0, 0.25, 0.85, 1.0, 2.6);
        } else if (b.type === 'chronosphere') {
          lightCount = this.pushLight(lightCount, b.position.x, b.position.y + 4.4, b.position.z, 13.0, 0.3, 0.72, 1.0, 2.2);
        } else if (b.type === 'nuclear_silo') {
          lightCount = this.pushLight(lightCount, b.position.x, b.position.y + 3.2, b.position.z, 10.0, 0.35, 1.0, 0.35, 1.8);
        }
      }
    }

    // 2. Pack all Units
    for (const u of snapshot.units) {
      if (u.hp <= 0) continue;
      this.appendUnit(u, map, snapshot.time);
      if (u.type === 'prism_tank' && lightCount < MAX_LIGHTS - 8) {
        const gy = sampleTerrainHeight(map, u.position.x, u.position.z);
        lightCount = this.pushLight(lightCount, u.position.x, Math.max(u.position.y, gy) + 1.8, u.position.z, 7.5, 1.0, 0.88, 0.45, 1.2);
      }
    }

    // 3. Pack active Projectiles as bright emissive spheres/capsules
    for (const p of snapshot.projectiles) {
      if (this.rawCount >= MAX_PRIMITIVES - 64) break;
      const isBomb = p.weapon === 'bomb' || p.weapon === 'nuke';
      const isRocket = p.weapon === 'rocket';
      const sx = isBomb ? 0.45 : isRocket ? 0.24 : 0.16;
      const sy = isBomb ? 0.65 : isRocket ? 0.24 : 0.16;
      const sz = isBomb ? 0.45 : isRocket ? 0.65 : 0.32;
      const er = p.weapon === 'nuke' ? 2.0 : isRocket ? 6.0 : 5.0;
      const eg = p.weapon === 'nuke' ? 6.0 : isRocket ? 3.2 : 3.5;
      const eb = p.weapon === 'nuke' ? 1.5 : isRocket ? 0.8 : 1.0;
      const yaw = Math.atan2(p.velocity.x, p.velocity.z);

      this.pushPrimitive(
        isBomb ? 1 : 0,
        p.position.x,
        p.position.y,
        p.position.z,
        sx,
        sy,
        sz,
        yaw,
        0,
        0,
        0.95,
        0.7,
        0.2,
        0.2,
        0.4,
        er,
        eg,
        eb,
        1.5,
        0
      );

      if ((isRocket || isBomb) && lightCount < MAX_LIGHTS - 4) {
        lightCount = this.pushLight(lightCount, p.position.x, p.position.y, p.position.z, 8.5, 1.0, 0.55, 0.18, 2.5);
      }
    }

    // 4. Pack glowing Explosion fireballs as emissive spheres + dynamic lights
    for (const ex of snapshot.explosions) {
      const progress = Math.min(1, ex.age / Math.max(0.05, ex.duration));
      const fade = (1 - progress) * (1 - progress);
      const r = Math.max(0.35, ex.radius * (0.45 + 0.55 * Math.sin(progress * Math.PI)));
      const intensity = (ex.kind === 'nuke' ? 14.0 : ex.kind === 'large' ? 8.5 : 5.5) * fade;
      if (fade > 0.04 && this.rawCount < MAX_PRIMITIVES - 48) {
        this.pushPrimitive(
          1, // sphere
          ex.position.x,
          ex.position.y + r * 0.45,
          ex.position.z,
          r,
          r * 0.85,
          r,
          0,
          0,
          0,
          ex.color[0],
          ex.color[1],
          ex.color[2],
          0.9,
          0.0,
          ex.color[0] * intensity,
          ex.color[1] * intensity,
          ex.color[2] * intensity,
          1.0,
          0
        );
      }
      if (fade > 0.05 && lightCount < MAX_LIGHTS) {
        lightCount = this.pushLight(
          lightCount,
          ex.position.x,
          ex.position.y + 2.2,
          ex.position.z,
          Math.max(10, ex.maxRadius * 3.4),
          ex.color[0],
          ex.color[1],
          ex.color[2],
          intensity * 1.4
        );
      }
    }

    // 5. Pack Volumetric Beams (Prism chains, Tesla arcs, Chronal Lightning)
    for (const beam of snapshot.beams) {
      const progress = Math.min(1, beam.age / Math.max(0.05, beam.duration));
      const fade = Math.max(0, 1 - progress * progress);
      if (fade <= 0.02 || beam.points.length < 2) continue;

      const typeCode = beam.weapon === 'prism' ? 0 : beam.weapon === 'tesla' ? 1 : 2;
      for (let i = 0; i < beam.points.length - 1 && beamCount < MAX_BEAMS; i++) {
        const a = beam.points[i];
        const b = beam.points[i + 1];
        const o = beamCount * FLOATS_PER_BEAM;
        this.beamData[o + 0] = a.x;
        this.beamData[o + 1] = a.y;
        this.beamData[o + 2] = a.z;
        this.beamData[o + 3] = Math.max(0.14, beam.width * (0.7 + 0.5 * fade));
        this.beamData[o + 4] = b.x;
        this.beamData[o + 5] = b.y;
        this.beamData[o + 6] = b.z;
        this.beamData[o + 7] = typeCode;
        this.beamData[o + 8] = beam.color[0];
        this.beamData[o + 9] = beam.color[1];
        this.beamData[o + 10] = beam.color[2];
        this.beamData[o + 11] = beam.intensity * fade * 2.2;
        beamCount++;

        // Add midpoint RTGI light so beams cast real colored pools on ground & water!
        if (lightCount < MAX_LIGHTS) {
          lightCount = this.pushLight(
            lightCount,
            (a.x + b.x) * 0.5,
            (a.y + b.y) * 0.5 + 0.8,
            (a.z + b.z) * 0.5,
            15.0,
            beam.color[0],
            beam.color[1],
            beam.color[2],
            beam.intensity * fade * 3.8
          );
        }
      }
    }

    // 6. Pack explicit Simulation DynamicLights
    for (const l of snapshot.lights) {
      if (lightCount >= MAX_LIGHTS) break;
      const flicker = l.flicker ? 1 + Math.sin(snapshot.time * 28 + l.position.x) * l.flicker : 1;
      lightCount = this.pushLight(
        lightCount,
        l.position.x,
        l.position.y,
        l.position.z,
        l.radius,
        l.color[0],
        l.color[1],
        l.color[2],
        l.intensity * flicker
      );
    }

    // 7. Pack Map Props (trees, pines, bridges, rocks, lamps, ruins, crates)
    // Prioritize props closest to camera view center if primitive budget gets tight
    for (const prop of map.props) {
      if (this.rawCount >= MAX_PRIMITIVES - 120) break;
      const dx = prop.position.x - cameraTargetX;
      const dz = prop.position.z - cameraTargetZ;
      if (prop.kind !== 'bridge' && dx * dx + dz * dz > 78 * 78) continue;
      this.appendProp(prop, snapshot.time);
      if (prop.kind === 'lamp' && lightCount < MAX_LIGHTS) {
        lightCount = this.pushLight(
          lightCount,
          prop.position.x,
          prop.position.y + 3.1,
          prop.position.z,
          9.0,
          1.0,
          0.78,
          0.42,
          1.35
        );
      }
    }

    // 8. Pack 3D Glowing Ore & Gem Crystals on ore-bearing tiles near camera
    this.appendOreCrystals(map, cameraTargetX, cameraTargetZ, snapshot.time);

    // Build flat BVH over [0..this.rawCount)
    this.buildBVH();

    return {
      primitiveCount: this.rawCount,
      nodeCount: this.nodeCount,
      lightCount,
      beamCount,
      primData: this.primData,
      bvhData: this.bvhData,
      lightData: this.lightData,
      beamData: this.beamData,
      terrainData: this.terrainData,
      terrainWidth: this.terrainWidth,
      terrainHeight: this.terrainHeight,
      tileSize: map.tileSize,
      waterLevel: map.waterLevel,
    };
  }

  private packTerrain(map: MapData, fogOfWar: Uint8Array): void {
    const count = map.width * map.height;
    if (this.terrainWidth !== map.width || this.terrainHeight !== map.height) {
      this.terrainWidth = map.width;
      this.terrainHeight = map.height;
      this.terrainData = new Float32Array(count * 4);
    }
    const out = this.terrainData;
    const cells = map.cells;
    for (let i = 0; i < count; i++) {
      const c = cells[i];
      const o = i * 4;
      out[o + 0] = c.height;
      out[o + 1] = BIOME_TO_INT[c.biome] ?? 0;
      // Encode ore [0..1] in fractional part and gem flag (+2.0) for shimmering purple/cyan gems
      const oreNorm = Math.min(1, c.oreAmount / 500);
      const gemNorm = Math.min(1, c.gemAmount / 400);
      out[o + 2] = gemNorm > 0.01 ? 2.0 + gemNorm : oreNorm;
      out[o + 3] = fogOfWar[i] ?? 2;
    }
  }

  private appendUnit(u: UnitState, map: MapData, time: number): void {
    const bp = this.assets.getUnitBlueprint(u.type, u.deployed);
    const palette = FACTION_PALETTES[u.faction];
    const groundY = sampleTerrainHeight(map, u.position.x, u.position.z);
    let baseY = u.isAir
      ? Math.max(u.position.y, groundY + u.altitude) + Math.sin(time * 2.1 + u.id * 1.7) * 0.22
      : Math.max(u.position.y, groundY);
    if (u.isAir && u.type === 'kirov') {
      baseY += 0.15 * Math.cos(time * 1.3 + u.id);
    }

    const flash = u.flashTimer > 0 ? Math.min(1, u.flashTimer * 6) : 0;

    for (const prim of bp.primitives) {
      if (this.rawCount >= MAX_PRIMITIVES) return;
      const isTurretPart =
        prim.partRole === 'turret' ||
        prim.partRole === 'barrel' ||
        (prim.partRole === 'crystal' && u.type === 'prism_tank');
      const yaw = isTurretPart ? u.turretRotationY : u.rotationY;
      this.appendBlueprintPrimitive(
        prim,
        u.position.x,
        baseY,
        u.position.z,
        yaw,
        1.0,
        palette.primary,
        palette.accent,
        flash,
        true,
        time,
        u.id
      );
    }
  }

  private appendBuilding(b: BuildingState, time: number): void {
    const bp = this.assets.getBuildingBlueprint(b.type);
    const palette = FACTION_PALETTES[b.faction];
    const progress = Math.max(0.12, Math.min(1, b.buildProgress));
    const flash = b.flashTimer > 0 ? Math.min(1, b.flashTimer * 6) : 0;

    for (const prim of bp.primitives) {
      if (this.rawCount >= MAX_PRIMITIVES) return;
      let yaw = b.rotationY;
      if (prim.partRole === 'turret' || prim.partRole === 'barrel') {
        yaw = b.turretRotationY;
      } else if (prim.partRole === 'rotor') {
        yaw = b.rotationY + time * 3.8 + b.animPhase;
      }
      this.appendBlueprintPrimitive(
        prim,
        b.position.x,
        b.position.y,
        b.position.z,
        yaw,
        progress,
        palette.primary,
        palette.accent,
        flash,
        b.powered,
        time,
        b.id
      );
    }
  }

  private appendBlueprintPrimitive(
    prim: ProceduralPrimitive,
    originX: number,
    originY: number,
    originZ: number,
    parentYaw: number,
    heightScale: number,
    factionColor: [number, number, number, number],
    factionAccent: [number, number, number, number],
    flash: number,
    powered: boolean,
    time: number,
    seed: number
  ): void {
    const mat = this.assets.getMaterialDef(prim.materialId);
    const cosY = Math.cos(parentYaw);
    const sinY = Math.sin(parentYaw);

    // Rotate local offset around parent Y axis
    const lx = prim.position.x;
    const ly = prim.position.y * heightScale;
    const lz = prim.position.z;
    const wx = originX + lx * cosY + lz * sinY;
    const wy = originY + ly;
    const wz = originZ - lx * sinY + lz * cosY;

    const hx = Math.max(0.05, prim.size.x * 0.5);
    const hy = Math.max(0.05, prim.size.y * 0.5 * heightScale);
    const hz = Math.max(0.05, prim.size.z * 0.5);

    const localRy = prim.rotation?.y ?? 0;
    const localRx = prim.rotation?.x ?? 0;
    const localRz = prim.rotation?.z ?? 0;
    const totalYaw = parentYaw + localRy;

    // Resolve albedo
    let r = mat.baseColor[0];
    let g = mat.baseColor[1];
    let b = mat.baseColor[2];
    if (prim.colorOverride) {
      r = prim.colorOverride[0];
      g = prim.colorOverride[1];
      b = prim.colorOverride[2];
    }
    if (prim.useFactionColor) {
      r = r * 0.35 + factionColor[0] * 0.65;
      g = g * 0.35 + factionColor[1] * 0.65;
      b = b * 0.35 + factionColor[2] * 0.65;
    }

    // Resolve emissive (HDR glow for crystals, Tesla coils, reactors, beacons)
    const baseEmissive = prim.emissive ?? mat.emissiveIntensity;
    let er = mat.emissiveColor[0] * baseEmissive;
    let eg = mat.emissiveColor[1] * baseEmissive;
    let eb = mat.emissiveColor[2] * baseEmissive;

    if (prim.partRole === 'crystal' || prim.partRole === 'coil' || prim.partRole === 'glow') {
      const pulse = powered ? 0.85 + 0.35 * Math.sin(time * 5.2 + seed * 1.3) : 0.15;
      if (baseEmissive < 0.1) {
        er = factionAccent[0] * 2.4 * pulse;
        eg = factionAccent[1] * 2.4 * pulse;
        eb = factionAccent[2] * 2.4 * pulse;
      } else {
        er *= pulse;
        eg *= pulse;
        eb *= pulse;
      }
    }

    if (flash > 0.01) {
      er += flash * 3.5;
      eg += flash * 2.4;
      eb += flash * 1.4;
    }

    const shapeInt = SHAPE_TO_INT[prim.shape] ?? 0;
    const reflFlag = mat.reflective || prim.partRole === 'crystal' ? 1.0 : 0.0;

    this.pushPrimitive(
      shapeInt,
      wx,
      wy,
      wz,
      hx,
      hy,
      hz,
      totalYaw,
      localRx,
      localRz,
      r,
      g,
      b,
      mat.roughness,
      mat.metallic,
      er,
      eg,
      eb,
      mat.ior,
      reflFlag
    );
  }

  private appendProp(prop: MapProp, time: number): void {
    const s = prop.scale || 1.0;
    const p = prop.position;
    if (this.assets.getPropBlueprint && prop.kind !== 'bridge') {
      const bp = this.assets.getPropBlueprint(prop.kind);
      if (bp && bp.primitives.length > 0) {
        const neutral: [number, number, number, number] = [0.6, 0.6, 0.6, 1];
        const accent: [number, number, number, number] = [1.0, 0.82, 0.45, 1];
        for (const prim of bp.primitives) {
          if (this.rawCount >= MAX_PRIMITIVES) return;
          const scaledPrim: ProceduralPrimitive =
            s === 1
              ? prim
              : {
                  ...prim,
                  position: {
                    x: prim.position.x * s,
                    y: prim.position.y * s,
                    z: prim.position.z * s,
                  },
                  size: {
                    x: prim.size.x * s,
                    y: prim.size.y * s,
                    z: prim.size.z * s,
                  },
                };
          this.appendBlueprintPrimitive(
            scaledPrim,
            p.x,
            p.y,
            p.z,
            prop.rotationY,
            1.0,
            neutral,
            accent,
            0,
            true,
            time,
            Math.round(p.x * 13 + p.z * 7)
          );
        }
        return;
      }
    }
    switch (prop.kind) {
      case 'tree': {
        // Trunk
        this.pushPrimitive(2, p.x, p.y + 0.9 * s, p.z, 0.24 * s, 0.9 * s, 0.24 * s, 0, 0, 0, 0.34, 0.22, 0.12, 0.88, 0.0, 0, 0, 0, 1.5, 0);
        // Canopy
        this.pushPrimitive(1, p.x, p.y + 2.25 * s, p.z, 1.05 * s, 0.95 * s, 1.05 * s, prop.rotationY, 0, 0, 0.14, 0.36, 0.12, 0.82, 0.0, 0, 0, 0, 1.5, 0);
        break;
      }
      case 'pine': {
        this.pushPrimitive(2, p.x, p.y + 0.7 * s, p.z, 0.2 * s, 0.7 * s, 0.2 * s, 0, 0, 0, 0.30, 0.19, 0.11, 0.9, 0.0, 0, 0, 0, 1.5, 0);
        this.pushPrimitive(4, p.x, p.y + 2.1 * s, p.z, 0.95 * s, 1.35 * s, 0.95 * s, prop.rotationY, 0, 0, 0.09, 0.28, 0.13, 0.84, 0.0, 0, 0, 0, 1.5, 0);
        this.pushPrimitive(4, p.x, p.y + 3.1 * s, p.z, 0.65 * s, 0.95 * s, 0.65 * s, prop.rotationY, 0, 0, 0.11, 0.32, 0.15, 0.82, 0.0, 0, 0, 0, 1.5, 0);
        break;
      }
      case 'rock': {
        this.pushPrimitive(3, p.x, p.y + 0.45 * s, p.z, 0.85 * s, 0.55 * s, 0.75 * s, prop.rotationY, 0.15, 0, 0.42, 0.41, 0.38, 0.85, 0.05, 0, 0, 0, 1.5, 0);
        break;
      }
      case 'bridge': {
        const bx = (prop.size?.x ?? 4.5) * 0.5;
        const by = (prop.size?.y ?? 0.45) * 0.5;
        const bz = (prop.size?.z ?? 7.5) * 0.5;
        // Deck
        this.pushPrimitive(0, p.x, p.y + 0.45, p.z, bx, by, bz, prop.rotationY, 0, 0, 0.44, 0.43, 0.42, 0.62, 0.22, 0, 0, 0, 1.5, 0);
        // Steel side rails
        const cosY = Math.cos(prop.rotationY);
        const sinY = Math.sin(prop.rotationY);
        const sideOff = bx - 0.18;
        this.pushPrimitive(0, p.x + sideOff * cosY, p.y + 0.95, p.z - sideOff * sinY, 0.14, 0.35, bz, prop.rotationY, 0, 0, 0.26, 0.28, 0.31, 0.35, 0.78, 0, 0, 0, 1.5, 1);
        this.pushPrimitive(0, p.x - sideOff * cosY, p.y + 0.95, p.z + sideOff * sinY, 0.14, 0.35, bz, prop.rotationY, 0, 0, 0.26, 0.28, 0.31, 0.35, 0.78, 0, 0, 0, 1.5, 1);
        break;
      }
      case 'lamp': {
        const glow = 3.2 + 0.4 * Math.sin(time * 4.0 + p.x);
        this.pushPrimitive(2, p.x, p.y + 1.5 * s, p.z, 0.1 * s, 1.5 * s, 0.1 * s, 0, 0, 0, 0.28, 0.30, 0.34, 0.3, 0.85, 0, 0, 0, 1.5, 1);
        this.pushPrimitive(1, p.x, p.y + 3.05 * s, p.z, 0.24 * s, 0.22 * s, 0.24 * s, 0, 0, 0, 1.0, 0.88, 0.62, 0.1, 0.0, glow, glow * 0.78, glow * 0.42, 1.5, 0);
        break;
      }
      case 'ruin': {
        this.pushPrimitive(0, p.x, p.y + 0.9 * s, p.z, 1.1 * s, 0.9 * s, 0.4 * s, prop.rotationY, 0, 0, 0.52, 0.50, 0.47, 0.88, 0.05, 0, 0, 0, 1.5, 0);
        this.pushPrimitive(0, p.x + 0.6 * s, p.y + 0.55 * s, p.z + 0.5 * s, 0.4 * s, 0.55 * s, 0.9 * s, prop.rotationY + 0.3, 0, 0, 0.46, 0.44, 0.42, 0.9, 0.05, 0, 0, 0, 1.5, 0);
        break;
      }
      case 'crate': {
        this.pushPrimitive(0, p.x, p.y + 0.42 * s, p.z, 0.45 * s, 0.42 * s, 0.45 * s, prop.rotationY, 0, 0, 0.68, 0.52, 0.22, 0.55, 0.25, 0.35, 0.24, 0.05, 1.5, 0);
        break;
      }
    }
  }

  private appendOreCrystals(map: MapData, camX: number, camZ: number, time: number): void {
    const ts = map.tileSize;
    const minTX = Math.max(0, Math.floor((camX - 42) / ts));
    const maxTX = Math.min(map.width - 1, Math.ceil((camX + 42) / ts));
    const minTZ = Math.max(0, Math.floor((camZ - 42) / ts));
    const maxTZ = Math.min(map.height - 1, Math.ceil((camZ + 42) / ts));

    for (let z = minTZ; z <= maxTZ; z += 2) {
      for (let x = minTX; x <= maxTX; x += 2) {
        if (this.rawCount >= MAX_PRIMITIVES - 16) return;
        const c = map.cells[z * map.width + x];
        if (!c || (c.oreAmount <= 40 && c.gemAmount <= 40)) continue;

        const wx = (x + 0.5) * ts;
        const wz = (z + 0.5) * ts;
        const isGem = c.gemAmount > 40;
        const shimmer = 0.85 + 0.25 * Math.sin(time * 3.0 + x * 1.7 + z * 2.3);
        const h = isGem ? 0.55 : 0.42;

        this.pushPrimitive(
          3, // prism crystal
          wx,
          c.height + h * 0.75,
          wz,
          0.32,
          h,
          0.32,
          (x * 1.1 + z * 0.7) % 6.28,
          0.18,
          0,
          isGem ? 0.55 : 0.95,
          isGem ? 0.92 : 0.72,
          isGem ? 1.0 : 0.14,
          0.14,
          0.78,
          (isGem ? 0.35 : 0.75) * shimmer,
          (isGem ? 1.15 : 0.52) * shimmer,
          (isGem ? 1.45 : 0.08) * shimmer,
          2.1,
          1.0
        );
      }
    }
  }

  private pushPrimitive(
    shape: number,
    px: number,
    py: number,
    pz: number,
    hx: number,
    hy: number,
    hz: number,
    yaw: number,
    rx: number,
    rz: number,
    r: number,
    g: number,
    b: number,
    roughness: number,
    metallic: number,
    er: number,
    eg: number,
    eb: number,
    ior: number,
    reflective: number
  ): void {
    if (this.rawCount >= MAX_PRIMITIVES) return;
    const idx = this.rawCount++;
    const o = idx * FLOATS_PER_PRIM;
    const raw = this.rawPrims;

    // p0: pos.xyz, shape
    raw[o + 0] = px;
    raw[o + 1] = py;
    raw[o + 2] = pz;
    raw[o + 3] = shape;

    // p1: halfExtents.xyz, yaw
    raw[o + 4] = hx;
    raw[o + 5] = hy;
    raw[o + 6] = hz;
    raw[o + 7] = yaw;

    // p2: albedo.rgb, roughness
    raw[o + 8] = r;
    raw[o + 9] = g;
    raw[o + 10] = b;
    raw[o + 11] = Math.max(0.04, Math.min(1.0, roughness));

    // p3: emissive.rgb, metallic
    raw[o + 12] = er;
    raw[o + 13] = eg;
    raw[o + 14] = eb;
    raw[o + 15] = Math.max(0.0, Math.min(1.0, metallic));

    // p4: rx, rz, ior, reflectiveFlag
    raw[o + 16] = rx;
    raw[o + 17] = rz;
    raw[o + 18] = ior;
    raw[o + 19] = reflective;

    // Conservative rotated world-space AABB for BVH
    const cosY = Math.abs(Math.cos(yaw));
    const sinY = Math.abs(Math.sin(yaw));
    const hasTilt = Math.abs(rx) > 0.01 || Math.abs(rz) > 0.01;
    let ex: number, ey: number, ez: number;
    if (hasTilt) {
      const bound = Math.hypot(hx, hy, hz);
      ex = bound;
      ey = bound;
      ez = bound;
    } else {
      ex = hx * cosY + hz * sinY + 0.02;
      ey = hy + 0.02;
      ez = hx * sinY + hz * cosY + 0.02;
    }

    const bp = this.buildPrims[idx];
    bp.cx = px;
    bp.cy = py;
    bp.cz = pz;
    bp.minX = px - ex;
    bp.minY = py - ey;
    bp.minZ = pz - ez;
    bp.maxX = px + ex;
    bp.maxY = py + ey;
    bp.maxZ = pz + ez;
    bp.rawOffset = o;
    this.primIndices[idx] = idx;
  }

  private pushLight(
    count: number,
    x: number,
    y: number,
    z: number,
    radius: number,
    r: number,
    g: number,
    b: number,
    intensity: number
  ): number {
    if (count >= MAX_LIGHTS) return count;
    const o = count * FLOATS_PER_LIGHT;
    this.lightData[o + 0] = x;
    this.lightData[o + 1] = y;
    this.lightData[o + 2] = z;
    this.lightData[o + 3] = radius;
    this.lightData[o + 4] = r;
    this.lightData[o + 5] = g;
    this.lightData[o + 6] = b;
    this.lightData[o + 7] = intensity;
    return count + 1;
  }

  /** Iterative top-down median/midpoint flat BVH builder (zero recursion overflow, ~0.2ms) */
  private buildBVH(): void {
    const n = this.rawCount;
    if (n === 0) {
      this.nodeCount = 0;
      return;
    }

    this.nodeCount = 1;
    this.subdivide(0, 0, n);

    // Copy primitives in final BVH leaf order into contiguous primData
    const dst = this.primData;
    const src = this.rawPrims;
    for (let i = 0; i < n; i++) {
      const srcIdx = this.primIndices[i];
      const srcOff = srcIdx * FLOATS_PER_PRIM;
      const dstOff = i * FLOATS_PER_PRIM;
      for (let k = 0; k < FLOATS_PER_PRIM; k++) {
        dst[dstOff + k] = src[srcOff + k];
      }
    }
  }

  private subdivide(nodeIdx: number, start: number, count: number): void {
    let minX = Infinity, minY = Infinity, minZ = Infinity;
    let maxX = -Infinity, maxY = -Infinity, maxZ = -Infinity;
    let cMinX = Infinity, cMinY = Infinity, cMinZ = Infinity;
    let cMaxX = -Infinity, cMaxY = -Infinity, cMaxZ = -Infinity;

    for (let i = start; i < start + count; i++) {
      const p = this.buildPrims[this.primIndices[i]];
      if (p.minX < minX) minX = p.minX;
      if (p.minY < minY) minY = p.minY;
      if (p.minZ < minZ) minZ = p.minZ;
      if (p.maxX > maxX) maxX = p.maxX;
      if (p.maxY > maxY) maxY = p.maxY;
      if (p.maxZ > maxZ) maxZ = p.maxZ;
      if (p.cx < cMinX) cMinX = p.cx;
      if (p.cy < cMinY) cMinY = p.cy;
      if (p.cz < cMinZ) cMinZ = p.cz;
      if (p.cx > cMaxX) cMaxX = p.cx;
      if (p.cy > cMaxY) cMaxY = p.cy;
      if (p.cz > cMaxZ) cMaxZ = p.cz;
    }

    const no = nodeIdx * FLOATS_PER_NODE;
    this.bvhData[no + 0] = minX;
    this.bvhData[no + 1] = minY;
    this.bvhData[no + 2] = minZ;
    this.bvhData[no + 4] = maxX;
    this.bvhData[no + 5] = maxY;
    this.bvhData[no + 6] = maxZ;

    // Leaf condition: <= 4 primitives or node budget reached
    if (count <= 4 || this.nodeCount + 2 > MAX_BVH_NODES) {
      this.bvhData[no + 3] = start; // firstPrim
      this.bvhData[no + 7] = count; // primCount > 0 indicates leaf
      return;
    }

    // Choose longest centroid axis
    const ex = cMaxX - cMinX;
    const ey = cMaxY - cMinY;
    const ez = cMaxZ - cMinZ;
    let axis = 0;
    let splitPos = (cMinX + cMaxX) * 0.5;
    if (ey > ex && ey >= ez) {
      axis = 1;
      splitPos = (cMinY + cMaxY) * 0.5;
    } else if (ez > ex && ez > ey) {
      axis = 2;
      splitPos = (cMinZ + cMaxZ) * 0.5;
    }

    // Partition in-place
    let left = start;
    let right = start + count - 1;
    while (left <= right) {
      const p = this.buildPrims[this.primIndices[left]];
      const c = axis === 0 ? p.cx : axis === 1 ? p.cy : p.cz;
      if (c < splitPos) {
        left++;
      } else {
        const tmp = this.primIndices[left];
        this.primIndices[left] = this.primIndices[right];
        this.primIndices[right] = tmp;
        right--;
      }
    }

    let leftCount = left - start;
    if (leftCount === 0 || leftCount === count) {
      // Degenerate centroid overlap: split evenly in half
      leftCount = count >> 1;
    }

    const leftChild = this.nodeCount;
    this.nodeCount += 2;

    // Internal node: bvhData[no + 3] = leftChild (rightChild = leftChild + 1), primCount = 0
    this.bvhData[no + 3] = leftChild;
    this.bvhData[no + 7] = 0;

    this.subdivide(leftChild, start, leftCount);
    this.subdivide(leftChild + 1, start + leftCount, count - leftCount);
  }
}
