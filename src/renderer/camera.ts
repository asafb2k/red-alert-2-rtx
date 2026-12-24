// ============================================================================
// Red Alert 2: RTX — 3D Isometric / Orbit RTS Camera & Ray Picking
// ============================================================================

import { BUILDINGS, UNITS } from '../shared/catalog';
import type {
  CameraState,
  EntityId,
  Faction,
  MapData,
  SelectionBox,
  SimulationSnapshot,
  Vec2,
  Vec3,
} from '../shared/types';

export interface Ray3 {
  origin: Vec3;
  dir: Vec3;
}

export interface ProjectedPoint {
  x: number;
  y: number;
  ndcZ: number;
  visible: boolean;
}

export interface CameraBasis {
  eye: Vec3;
  forward: Vec3;
  right: Vec3;
  up: Vec3;
  tanHalfFov: number;
  aspect: number;
  fovRad: number;
}

const MIN_DISTANCE = 14;
const MAX_DISTANCE = 125;
const MIN_PITCH = 0.28;
const MAX_PITCH = 1.38;
const ISO_YAW = Math.PI * 0.25;
const ISO_PITCH = 0.80;

export class RTSCamera {
  private state: CameraState;
  private targetGoal: Vec3;
  private distanceGoal: number;
  private yawGoal: number;
  private pitchGoal: number;

  private mapMinX = 2;
  private mapMaxX = 126;
  private mapMinZ = 2;
  private mapMaxZ = 126;

  private viewProj = new Float32Array(16);
  private invViewProj = new Float32Array(16);
  private lastAspect = 16 / 9;

  constructor(initial?: Partial<CameraState>) {
    this.state = {
      target: { x: 64, y: 0, z: 64 },
      distance: 46,
      yaw: ISO_YAW,
      pitch: ISO_PITCH,
      fovDeg: 38,
      mode: 'isometric',
      ...initial,
    };
    this.targetGoal = { ...this.state.target };
    this.distanceGoal = this.state.distance;
    this.yawGoal = this.state.yaw;
    this.pitchGoal = this.state.pitch;
    this.updateMatrices(this.lastAspect);
  }

  public setMapBounds(map: MapData): void {
    const worldW = map.width * map.tileSize;
    const worldH = map.height * map.tileSize;
    const margin = map.tileSize * 1.5;
    this.mapMinX = margin;
    this.mapMaxX = Math.max(margin + 1, worldW - margin);
    this.mapMinZ = margin;
    this.mapMaxZ = Math.max(margin + 1, worldH - margin);
    this.clampGoals();
  }

  public getState(): CameraState {
    return {
      target: { ...this.state.target },
      distance: this.state.distance,
      yaw: this.state.yaw,
      pitch: this.state.pitch,
      fovDeg: this.state.fovDeg,
      mode: this.state.mode,
    };
  }

  public setState(partial: Partial<CameraState>): void {
    if (partial.target) {
      this.targetGoal.x = partial.target.x;
      this.targetGoal.y = partial.target.y;
      this.targetGoal.z = partial.target.z;
      this.state.target = { ...this.targetGoal };
    }
    if (typeof partial.distance === 'number') {
      this.distanceGoal = partial.distance;
      this.state.distance = clamp(partial.distance, MIN_DISTANCE, MAX_DISTANCE);
    }
    if (typeof partial.yaw === 'number') {
      this.yawGoal = partial.yaw;
      this.state.yaw = partial.yaw;
    }
    if (typeof partial.pitch === 'number') {
      this.pitchGoal = clamp(partial.pitch, MIN_PITCH, MAX_PITCH);
      this.state.pitch = this.pitchGoal;
    }
    if (typeof partial.fovDeg === 'number') {
      this.state.fovDeg = clamp(partial.fovDeg, 22, 70);
    }
    if (partial.mode) {
      this.state.mode = partial.mode;
      if (partial.mode === 'isometric') {
        this.yawGoal = ISO_YAW;
        this.pitchGoal = ISO_PITCH;
        this.state.fovDeg = 36;
      } else {
        this.pitchGoal = Math.min(this.pitchGoal, 0.58);
        this.state.fovDeg = 44;
      }
    }
    this.clampGoals();
    this.updateMatrices(this.lastAspect);
  }

  /** Pan camera in screen-aligned ground plane coordinates */
  public pan(dx: number, dz: number): void {
    // Camera ground-plane forward and right vectors
    const cosY = Math.cos(this.state.yaw);
    const sinY = Math.sin(this.state.yaw);
    // Right is perpendicular to viewing direction on XZ plane
    const rightX = cosY;
    const rightZ = -sinY;
    const fwdX = -sinY;
    const fwdZ = -cosY;

    const scale = this.state.distance * 0.025;
    this.targetGoal.x += (rightX * dx + fwdX * dz) * scale;
    this.targetGoal.z += (rightZ * dx + fwdZ * dz) * scale;
    this.clampGoals();
  }

  public zoom(delta: number): void {
    const factor = 1 + delta * 0.08;
    this.distanceGoal = clamp(this.distanceGoal * factor, MIN_DISTANCE, MAX_DISTANCE);
  }

  public orbit(dYaw: number, dPitch: number): void {
    if (Math.abs(dYaw) > 1e-4 || Math.abs(dPitch) > 1e-4) {
      this.state.mode = 'orbit';
    }
    this.yawGoal += dYaw;
    this.pitchGoal = clamp(this.pitchGoal + dPitch, MIN_PITCH, MAX_PITCH);
  }

  public focusWorld(x: number, z: number): void {
    this.targetGoal.x = x;
    this.targetGoal.z = z;
    this.clampGoals();
    // Snap partway immediately so minimap clicks feel crisp
    this.state.target.x = lerp(this.state.target.x, this.targetGoal.x, 0.65);
    this.state.target.z = lerp(this.state.target.z, this.targetGoal.z, 0.65);
  }

  /** Smoothly damp camera toward goals; returns true if camera moved significantly */
  public update(dt: number, aspect: number): boolean {
    const clampedDt = Math.min(Math.max(dt, 0.001), 0.1);
    const smooth = 1 - Math.exp(-12 * clampedDt);

    const prevX = this.state.target.x;
    const prevZ = this.state.target.z;
    const prevD = this.state.distance;
    const prevYaw = this.state.yaw;
    const prevPitch = this.state.pitch;

    this.state.target.x = lerp(this.state.target.x, this.targetGoal.x, smooth);
    this.state.target.y = lerp(this.state.target.y, this.targetGoal.y, smooth);
    this.state.target.z = lerp(this.state.target.z, this.targetGoal.z, smooth);
    this.state.distance = lerp(this.state.distance, this.distanceGoal, smooth);
    this.state.yaw = lerp(this.state.yaw, this.yawGoal, smooth);
    this.state.pitch = lerp(this.state.pitch, this.pitchGoal, smooth);

    this.lastAspect = aspect > 0.01 ? aspect : 16 / 9;
    this.updateMatrices(this.lastAspect);

    const moved =
      Math.abs(this.state.target.x - prevX) +
      Math.abs(this.state.target.z - prevZ) +
      Math.abs(this.state.distance - prevD) +
      Math.abs(this.state.yaw - prevYaw) * 10 +
      Math.abs(this.state.pitch - prevPitch) * 10;

    return moved > 0.0015;
  }

  public getBasis(aspect = this.lastAspect): CameraBasis {
    const cosP = Math.cos(this.state.pitch);
    const sinP = Math.sin(this.state.pitch);
    const sinY = Math.sin(this.state.yaw);
    const cosY = Math.cos(this.state.yaw);

    const eye: Vec3 = {
      x: this.state.target.x + this.state.distance * cosP * sinY,
      y: this.state.target.y + this.state.distance * sinP,
      z: this.state.target.z + this.state.distance * cosP * cosY,
    };

    const forward = normalize3({
      x: this.state.target.x - eye.x,
      y: this.state.target.y - eye.y,
      z: this.state.target.z - eye.z,
    });

    const worldUp: Vec3 = { x: 0, y: 1, z: 0 };
    const right = normalize3(cross3(forward, worldUp));
    const up = normalize3(cross3(right, forward));

    const fovRad = (this.state.fovDeg * Math.PI) / 180;
    const tanHalfFov = Math.tan(fovRad * 0.5);

    return {
      eye,
      forward,
      right,
      up,
      tanHalfFov,
      aspect,
      fovRad,
    };
  }

  public getViewProjMatrix(): Float32Array {
    return this.viewProj;
  }

  public getInvViewProjMatrix(): Float32Array {
    return this.invViewProj;
  }

  /** Cast a 3D world ray from client screen coordinates relative to canvas bounding rect */
  public screenToRay(clientX: number, clientY: number, rect: DOMRect): Ray3 {
    const w = Math.max(1, rect.width);
    const h = Math.max(1, rect.height);
    const ndcX = ((clientX - rect.left) / w) * 2 - 1;
    const ndcY = 1 - ((clientY - rect.top) / h) * 2;
    const basis = this.getBasis(w / h);

    const dir = normalize3({
      x:
        basis.forward.x +
        basis.right.x * (ndcX * basis.aspect * basis.tanHalfFov) +
        basis.up.x * (ndcY * basis.tanHalfFov),
      y:
        basis.forward.y +
        basis.right.y * (ndcX * basis.aspect * basis.tanHalfFov) +
        basis.up.y * (ndcY * basis.tanHalfFov),
      z:
        basis.forward.z +
        basis.right.z * (ndcX * basis.aspect * basis.tanHalfFov) +
        basis.up.z * (ndcY * basis.tanHalfFov),
    });

    return { origin: basis.eye, dir };
  }

  /** Intersect screen ray with terrain heightfield (or ground plane fallback) */
  public screenToWorld(
    clientX: number,
    clientY: number,
    rect: DOMRect,
    map?: MapData | null
  ): Vec3 | null {
    const ray = this.screenToRay(clientX, clientY, rect);
    if (Math.abs(ray.dir.y) < 1e-4 && !map) return null;

    if (map) {
      // Coarse ray-march against terrain heightfield
      const maxT = 320;
      const step = 0.75;
      let prevT = 0;
      let prevDiff = ray.origin.y - sampleTerrainHeight(map, ray.origin.x, ray.origin.z);

      for (let t = step; t <= maxT; t += step) {
        const px = ray.origin.x + ray.dir.x * t;
        const py = ray.origin.y + ray.dir.y * t;
        const pz = ray.origin.z + ray.dir.z * t;
        const h = Math.max(map.waterLevel, sampleTerrainHeight(map, px, pz));
        const diff = py - h;
        if (diff <= 0 && prevDiff >= 0) {
          // Binary refine for exact click precision
          let lo = prevT;
          let hi = t;
          for (let i = 0; i < 6; i++) {
            const mid = (lo + hi) * 0.5;
            const mx = ray.origin.x + ray.dir.x * mid;
            const my = ray.origin.y + ray.dir.y * mid;
            const mz = ray.origin.z + ray.dir.z * mid;
            const mh = Math.max(map.waterLevel, sampleTerrainHeight(map, mx, mz));
            if (my - mh > 0) lo = mid;
            else hi = mid;
          }
          const finalT = (lo + hi) * 0.5;
          const fx = ray.origin.x + ray.dir.x * finalT;
          const fz = ray.origin.z + ray.dir.z * finalT;
          return {
            x: fx,
            y: sampleTerrainHeight(map, fx, fz),
            z: fz,
          };
        }
        prevT = t;
        prevDiff = diff;
      }
    }

    // Fallback plane y = 0
    if (ray.dir.y >= -1e-4) return null;
    const t = -ray.origin.y / ray.dir.y;
    if (t < 0 || t > 500) return null;
    return {
      x: ray.origin.x + ray.dir.x * t,
      y: 0,
      z: ray.origin.z + ray.dir.z * t,
    };
  }

  /** Project a 3D world point to 2D canvas pixel coordinates */
  public projectToCanvas(worldPos: Vec3, width: number, height: number): ProjectedPoint {
    const aspect = width / Math.max(1, height);
    const basis = this.getBasis(aspect);

    const relX = worldPos.x - basis.eye.x;
    const relY = worldPos.y - basis.eye.y;
    const relZ = worldPos.z - basis.eye.z;

    const camZ = relX * basis.forward.x + relY * basis.forward.y + relZ * basis.forward.z;
    if (camZ <= 0.2) {
      return { x: -9999, y: -9999, ndcZ: -1, visible: false };
    }

    const camX = relX * basis.right.x + relY * basis.right.y + relZ * basis.right.z;
    const camY = relX * basis.up.x + relY * basis.up.y + relZ * basis.up.z;

    const ndcX = camX / (camZ * basis.tanHalfFov * basis.aspect);
    const ndcY = camY / (camZ * basis.tanHalfFov);

    const sx = (ndcX * 0.5 + 0.5) * width;
    const sy = (0.5 - ndcY * 0.5) * height;
    const visible = ndcX >= -1.25 && ndcX <= 1.25 && ndcY >= -1.25 && ndcY <= 1.25;

    return { x: sx, y: sy, ndcZ: camZ, visible };
  }

  /** Implements IRenderer.worldToScreen returning Vec2 { x: screenX, z: screenY } */
  public worldToScreen(worldPos: Vec3, rect: DOMRect): Vec2 | null {
    const p = this.projectToCanvas(worldPos, rect.width, rect.height);
    if (p.ndcZ <= 0) return null;
    return { x: p.x, z: p.y };
  }

  /** Accurate 3D ray picking against units (ground & air) and buildings */
  public pickEntity(
    clientX: number,
    clientY: number,
    rect: DOMRect,
    snapshot: SimulationSnapshot
  ): EntityId | null {
    const ray = this.screenToRay(clientX, clientY, rect);
    let bestId: EntityId | null = null;
    let bestT = Infinity;

    // 1. Units (with slightly generous hit sphere for easy RTS selection)
    for (const u of snapshot.units) {
      if (u.hp <= 0) continue;
      const def = UNITS[u.type];
      const radius = Math.max(0.95, (def?.radius ?? 1.0) * 1.15);
      const groundY = sampleTerrainHeight(snapshot.map, u.position.x, u.position.z);
      const centerY = u.isAir
        ? Math.max(u.position.y, groundY + u.altitude)
        : Math.max(u.position.y, groundY) + radius * 0.65;
      const hitT = intersectRaySphere(ray, { x: u.position.x, y: centerY, z: u.position.z }, radius);
      if (hitT !== null && hitT < bestT) {
        bestT = hitT;
        bestId = u.id;
      }
    }

    // 2. Buildings (oriented AABB approximation)
    const tileSize = snapshot.map.tileSize;
    for (const b of snapshot.buildings) {
      if (b.hp <= 0) continue;
      const def = BUILDINGS[b.type];
      const halfX = ((b.footprint[0] || def.footprint[0]) * tileSize) * 0.5;
      const halfZ = ((b.footprint[1] || def.footprint[1]) * tileSize) * 0.5;
      const height = b.type === 'prism_tower' || b.type === 'tesla_coil' ? 5.6 : 3.6;
      const baseY = b.position.y;
      const hitT = intersectRayAABB(
        ray,
        { x: b.position.x - halfX, y: baseY, z: b.position.z - halfZ },
        { x: b.position.x + halfX, y: baseY + height, z: b.position.z + halfZ }
      );
      if (hitT !== null && hitT < bestT) {
        bestT = hitT;
        bestId = b.id;
      }
    }

    return bestId;
  }

  /** Project all faction units into screen space and return those inside the drag selection box */
  public selectInScreenRect(
    box: SelectionBox,
    rect: DOMRect,
    snapshot: SimulationSnapshot,
    faction: Faction
  ): EntityId[] {
    const minX = Math.min(box.startX, box.endX);
    const maxX = Math.max(box.startX, box.endX);
    const minY = Math.min(box.startY, box.endY);
    const maxY = Math.max(box.startY, box.endY);

    const selected: EntityId[] = [];
    for (const u of snapshot.units) {
      if (u.hp <= 0 || u.faction !== faction) continue;
      const groundY = sampleTerrainHeight(snapshot.map, u.position.x, u.position.z);
      const y = u.isAir
        ? Math.max(u.position.y, groundY + u.altitude)
        : Math.max(u.position.y, groundY) + 0.6;
      const p = this.projectToCanvas({ x: u.position.x, y, z: u.position.z }, rect.width, rect.height);
      if (p.visible && p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY) {
        selected.push(u.id);
      }
    }
    return selected;
  }

  private clampGoals(): void {
    this.targetGoal.x = clamp(this.targetGoal.x, this.mapMinX, this.mapMaxX);
    this.targetGoal.z = clamp(this.targetGoal.z, this.mapMinZ, this.mapMaxZ);
    this.distanceGoal = clamp(this.distanceGoal, MIN_DISTANCE, MAX_DISTANCE);
    this.pitchGoal = clamp(this.pitchGoal, MIN_PITCH, MAX_PITCH);
  }

  private updateMatrices(aspect: number): void {
    const b = this.getBasis(aspect);
    const near = 0.5;
    const far = 400.0;
    const f = 1 / b.tanHalfFov;

    // Column-major view matrix
    const rx = b.right.x, ry = b.right.y, rz = b.right.z;
    const ux = b.up.x, uy = b.up.y, uz = b.up.z;
    const fx = -b.forward.x, fy = -b.forward.y, fz = -b.forward.z;
    const ex = b.eye.x, ey = b.eye.y, ez = b.eye.z;

    const tx = -(rx * ex + ry * ey + rz * ez);
    const ty = -(ux * ex + uy * ey + uz * ez);
    const tz = -(fx * ex + fy * ey + fz * ez);

    // Multiply P * V into viewProj
    const p00 = f / aspect;
    const p11 = f;
    const p22 = far / (near - far);
    const p32 = (far * near) / (near - far);

    const vp = this.viewProj;
    vp[0] = p00 * rx; vp[1] = p11 * ux; vp[2] = p22 * fx; vp[3] = -fx;
    vp[4] = p00 * ry; vp[5] = p11 * uy; vp[6] = p22 * fy; vp[7] = -fy;
    vp[8] = p00 * rz; vp[9] = p11 * uz; vp[10] = p22 * fz; vp[11] = -fz;
    vp[12] = p00 * tx; vp[13] = p11 * ty; vp[14] = p22 * tz + p32; vp[15] = -tz;
  }
}

// ============================================================================
// Terrain & Geometry Math Helpers
// ============================================================================

export function sampleTerrainHeight(map: MapData, worldX: number, worldZ: number): number {
  const fx = worldX / map.tileSize - 0.5;
  const fz = worldZ / map.tileSize - 0.5;
  const x0 = clamp(Math.floor(fx), 0, map.width - 1);
  const z0 = clamp(Math.floor(fz), 0, map.height - 1);
  const x1 = clamp(x0 + 1, 0, map.width - 1);
  const z1 = clamp(z0 + 1, 0, map.height - 1);
  const tx = clamp(fx - x0, 0, 1);
  const tz = clamp(fz - z0, 0, 1);

  const h00 = map.cells[z0 * map.width + x0]?.height ?? 0;
  const h10 = map.cells[z0 * map.width + x1]?.height ?? 0;
  const h01 = map.cells[z1 * map.width + x0]?.height ?? 0;
  const h11 = map.cells[z1 * map.width + x1]?.height ?? 0;

  const h0 = h00 + (h10 - h00) * tx;
  const h1 = h01 + (h11 - h01) * tx;
  return h0 + (h1 - h0) * tz;
}

function intersectRaySphere(ray: Ray3, center: Vec3, radius: number): number | null {
  const ox = ray.origin.x - center.x;
  const oy = ray.origin.y - center.y;
  const oz = ray.origin.z - center.z;
  const b = ox * ray.dir.x + oy * ray.dir.y + oz * ray.dir.z;
  const c = ox * ox + oy * oy + oz * oz - radius * radius;
  const disc = b * b - c;
  if (disc < 0) return null;
  const s = Math.sqrt(disc);
  const t0 = -b - s;
  if (t0 > 0) return t0;
  const t1 = -b + s;
  return t1 > 0 ? t1 : null;
}

function intersectRayAABB(ray: Ray3, min: Vec3, max: Vec3): number | null {
  let tmin = -Infinity;
  let tmax = Infinity;

  const invX = Math.abs(ray.dir.x) > 1e-7 ? 1 / ray.dir.x : 1e7;
  const tx1 = (min.x - ray.origin.x) * invX;
  const tx2 = (max.x - ray.origin.x) * invX;
  tmin = Math.max(tmin, Math.min(tx1, tx2));
  tmax = Math.min(tmax, Math.max(tx1, tx2));

  const invY = Math.abs(ray.dir.y) > 1e-7 ? 1 / ray.dir.y : 1e7;
  const ty1 = (min.y - ray.origin.y) * invY;
  const ty2 = (max.y - ray.origin.y) * invY;
  tmin = Math.max(tmin, Math.min(ty1, ty2));
  tmax = Math.min(tmax, Math.max(ty1, ty2));

  const invZ = Math.abs(ray.dir.z) > 1e-7 ? 1 / ray.dir.z : 1e7;
  const tz1 = (min.z - ray.origin.z) * invZ;
  const tz2 = (max.z - ray.origin.z) * invZ;
  tmin = Math.max(tmin, Math.min(tz1, tz2));
  tmax = Math.min(tmax, Math.max(tz1, tz2));

  if (tmax < Math.max(0, tmin)) return null;
  return tmin > 0 ? tmin : tmax;
}

function cross3(a: Vec3, b: Vec3): Vec3 {
  return {
    x: a.y * b.z - a.z * b.y,
    y: a.z * b.x - a.x * b.z,
    z: a.x * b.y - a.y * b.x,
  };
}

function normalize3(v: Vec3): Vec3 {
  const len = Math.hypot(v.x, v.y, v.z) || 1;
  return { x: v.x / len, y: v.y / len, z: v.z / len };
}

function lerp(a: number, b: number, t: number): number {
  return a + (b - a) * t;
}

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v;
}
