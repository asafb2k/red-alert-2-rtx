// ============================================================================
// Red Alert 2: RTX — Main 4K Real-Time Ray Tracing Renderer (IRenderer)
// Orchestrates WebGPU WGSL Compute Ray Tracing (primary) with automatic
// zero-error WebGL2 RT Fallback, per-frame Flat BVH scene packing, isometric /
// 3D orbit RTS camera, and crisp 2D/3D projected VFX & command overlay.
// ============================================================================

import {
  getBuildingBlueprint,
  getMaterialDef,
  getPropBlueprint,
  getUnitBlueprint,
} from '../assets';
import {
  DEFAULT_RT_SETTINGS,
  type BuildPlacementPreview,
  type CameraState,
  type CursorMode,
  type EntityId,
  type Faction,
  type IRenderer,
  type MapData,
  type RTSettings,
  type RendererTelemetry,
  type ResolutionPreset,
  type SelectionBox,
  type SimulationSnapshot,
  type Vec2,
  type Vec3,
} from '../shared/types';
import { SceneBVHBuilder, type AssetProvider } from './bvh';
import { RTSCamera } from './camera';
import { VFXOverlay } from './vfx';
import { WebGL2RTFallback } from './WebGL2RTFallback';
import { WebGPURayTracer } from './WebGPURayTracer';

export class RayTracingRenderer implements IRenderer {
  private canvas: HTMLCanvasElement | null = null;
  private overlayCanvas: HTMLCanvasElement | null = null;

  private settings: RTSettings = { ...DEFAULT_RT_SETTINGS };
  private camera: RTSCamera;
  private bvhBuilder: SceneBVHBuilder;
  private vfxOverlay: VFXOverlay;

  private webgpuBackend: WebGPURayTracer | null = null;
  private webgl2Backend: WebGL2RTFallback | null = null;
  private activeBackend: 'webgpu' | 'webgl2' = 'webgl2';

  private selectionBox: SelectionBox | null = null;
  private buildPlacement: BuildPlacementPreview | null = null;
  private cursorMode: CursorMode = 'default';
  private lastMap: MapData | null = null;
  private lastMapId = '';

  private width = 1920;
  private height = 1080;
  private smoothFrameMs = 16.67;
  private lastFrameTimestamp = 0;

  private telemetry: RendererTelemetry = {
    backend: 'webgl2',
    width: 1920,
    height: 1080,
    fps: 60,
    frameTimeMs: 16.67,
    rayCountEstimate: 0,
    bvhPrimitives: 0,
    activeLights: 0,
  };

  constructor(assets?: AssetProvider) {
    const provider: AssetProvider = assets ?? {
      getUnitBlueprint,
      getBuildingBlueprint,
      getPropBlueprint,
      getMaterialDef,
    };
    this.camera = new RTSCamera({
      target: { x: 64, y: 0, z: 64 },
      distance: 46,
      yaw: Math.PI * 0.25,
      pitch: 0.78,
      fovDeg: 38,
      mode: 'isometric',
    });
    this.bvhBuilder = new SceneBVHBuilder(provider);
    this.vfxOverlay = new VFXOverlay();
  }

  public async init(
    canvas: HTMLCanvasElement,
    overlayCanvas: HTMLCanvasElement,
    settings: RTSettings
  ): Promise<void> {
    this.canvas = canvas;
    this.overlayCanvas = overlayCanvas;
    this.settings = { ...DEFAULT_RT_SETTINGS, ...settings };

    const dims = this.computeBackingResolution(this.settings.resolutionPreset, this.settings.renderScale);
    this.width = dims.width;
    this.height = dims.height;

    this.vfxOverlay.init(overlayCanvas);

    // 1. Try primary 4K WebGPU WGSL Compute Ray Tracer
    const webgpu = new WebGPURayTracer();
    const okWebGPU = await webgpu.init(canvas, this.width, this.height);
    if (okWebGPU) {
      this.webgpuBackend = webgpu;
      this.activeBackend = 'webgpu';
    } else {
      webgpu.dispose();
      // 2. Seamless GPU WebGL2 Ray-Traced Fallback
      const webgl2 = new WebGL2RTFallback();
      const okWebGL2 = webgl2.init(canvas, this.width, this.height);
      if (okWebGL2) {
        this.webgl2Backend = webgl2;
        this.activeBackend = 'webgl2';
      } else {
        webgl2.dispose();
        console.warn('[RayTracingRenderer] Neither WebGPU nor WebGL2 context could be initialized.');
      }
    }

    this.telemetry.backend = this.activeBackend;
    this.telemetry.width = this.width;
    this.telemetry.height = this.height;
    this.lastFrameTimestamp = performance.now();
  }

  public render(snapshot: SimulationSnapshot, dt: number): void {
    if (!this.canvas) return;

    const frameStart = performance.now();
    const realDt =
      this.lastFrameTimestamp > 0
        ? Math.min(0.1, Math.max(0.001, (frameStart - this.lastFrameTimestamp) / 1000))
        : Math.max(0.001, dt);
    this.lastFrameTimestamp = frameStart;

    // Sync map bounds when switching between Showcase / Skirmish maps
    if (snapshot.map.id !== this.lastMapId) {
      this.lastMapId = snapshot.map.id;
      this.lastMap = snapshot.map;
      this.camera.setMapBounds(snapshot.map);
    } else {
      this.lastMap = snapshot.map;
    }

    // Update smooth RTS camera & basis vectors
    const rect = this.canvas.getBoundingClientRect();
    const aspect =
      rect.width > 10 && rect.height > 10
        ? rect.width / rect.height
        : this.width / Math.max(1, this.height);
    const cameraMoved = this.camera.update(dt > 0 ? dt : realDt, aspect);
    const basis = this.camera.getBasis(aspect);
    const camState = this.camera.getState();

    // Pack dynamic 3D scene & build flat BVH
    const packed = this.bvhBuilder.pack(snapshot, camState.target.x, camState.target.z);

    // Dispatch GPU Ray Tracing pass (WebGPU primary, automatic runtime fallback to WebGL2)
    if (this.activeBackend === 'webgpu' && this.webgpuBackend) {
      const ok = this.webgpuBackend.render(packed, basis, this.settings, snapshot.time, cameraMoved);
      if (!ok || !this.webgpuBackend.isHealthy()) {
        this.fallbackToWebGL2();
        this.webgl2Backend?.render(packed, basis, this.settings, snapshot.time);
      }
    } else if (this.webgl2Backend) {
      this.webgl2Backend.render(packed, basis, this.settings, snapshot.time);
    }

    // Render crisp 2D/3D tactical overlay (selection rings, HP bars, beams, build grid, marquee)
    this.vfxOverlay.render(
      snapshot,
      this.camera,
      this.settings,
      this.selectionBox,
      this.buildPlacement,
      this.cursorMode,
      dt > 0 ? dt : realDt
    );

    // Update real-time telemetry (smoothed FPS, frame ms, rays/frame estimate)
    const frameMs = Math.max(0.5, realDt * 1000);
    this.smoothFrameMs = this.smoothFrameMs * 0.88 + frameMs * 0.12;
    const fps = Math.min(240, 1000 / Math.max(1, this.smoothFrameMs));

    let raysPerPixel = 1.0;
    if (this.settings.rtxEnabled || this.settings.splitScreenEnabled) {
      const rtxFraction = this.settings.splitScreenEnabled ? 1 - this.settings.splitScreenX : 1.0;
      const extraRays =
        (this.settings.rtShadows ? 1.0 : 0) +
        (this.settings.rtReflections ? 0.55 * Math.min(2, this.settings.maxBounces) : 0) +
        (this.settings.rtGI ? 0.75 : 0) +
        (this.settings.rtAO ? (this.settings.qualityPreset === 'performance' ? 1.0 : 2.0) : 0);
      raysPerPixel = 1.0 + extraRays * rtxFraction;
    }

    this.telemetry = {
      backend: this.activeBackend,
      width: this.width,
      height: this.height,
      fps: Math.round(fps * 10) / 10,
      frameTimeMs: Math.round(this.smoothFrameMs * 10) / 10,
      rayCountEstimate: Math.round(this.width * this.height * raysPerPixel),
      bvhPrimitives: packed.primitiveCount,
      activeLights: packed.lightCount,
    };
  }

  public setSettings(partial: Partial<RTSettings>): void {
    const prevPreset = this.settings.resolutionPreset;
    const prevScale = this.settings.renderScale;

    this.settings = {
      ...this.settings,
      ...partial,
      splitScreenX: clamp(partial.splitScreenX ?? this.settings.splitScreenX, 0.04, 0.96),
      renderScale: clamp(partial.renderScale ?? this.settings.renderScale, 0.5, 1.5),
      maxBounces: clamp(partial.maxBounces ?? this.settings.maxBounces, 1, 3),
    };

    if (
      this.settings.resolutionPreset !== prevPreset ||
      Math.abs(this.settings.renderScale - prevScale) > 0.001
    ) {
      this.resize();
    }
  }

  public getSettings(): RTSettings {
    return { ...this.settings };
  }

  public getTelemetry(): RendererTelemetry {
    return { ...this.telemetry };
  }

  public getCamera(): CameraState {
    return this.camera.getState();
  }

  public setCamera(partial: Partial<CameraState>): void {
    this.camera.setState(partial);
  }

  public panCamera(dx: number, dz: number): void {
    this.camera.pan(dx, dz);
  }

  public zoomCamera(delta: number): void {
    this.camera.zoom(delta);
  }

  public orbitCamera(dYaw: number, dPitch: number): void {
    this.camera.orbit(dYaw, dPitch);
  }

  public focusWorld(x: number, z: number): void {
    this.camera.focusWorld(x, z);
  }

  public screenToWorld(clientX: number, clientY: number): Vec3 | null {
    if (!this.canvas) return null;
    return this.camera.screenToWorld(clientX, clientY, this.canvas.getBoundingClientRect(), this.lastMap);
  }

  public worldToScreen(worldPos: Vec3): Vec2 | null {
    if (!this.canvas) return null;
    return this.camera.worldToScreen(worldPos, this.canvas.getBoundingClientRect());
  }

  public pickEntity(clientX: number, clientY: number, snapshot: SimulationSnapshot): EntityId | null {
    if (!this.canvas) return null;
    return this.camera.pickEntity(clientX, clientY, this.canvas.getBoundingClientRect(), snapshot);
  }

  public selectInScreenRect(
    rect: SelectionBox,
    snapshot: SimulationSnapshot,
    faction: Faction
  ): EntityId[] {
    if (!this.canvas) return [];
    return this.camera.selectInScreenRect(rect, this.canvas.getBoundingClientRect(), snapshot, faction);
  }

  public setSelectionBox(box: SelectionBox | null): void {
    this.selectionBox = box ? { ...box } : null;
  }

  public setBuildPlacement(preview: BuildPlacementPreview | null): void {
    this.buildPlacement = preview ? { ...preview } : null;
  }

  public setCursorMode(mode: CursorMode): void {
    this.cursorMode = mode;
    if (this.canvas) {
      const cursorMap: Record<CursorMode, string> = {
        default: 'default',
        attack: 'crosshair',
        move: 'pointer',
        sell: 'not-allowed',
        repair: 'cell',
        superweapon: 'crosshair',
        place: 'copy',
      };
      this.canvas.style.cursor = cursorMap[mode] ?? 'default';
    }
  }

  public resize(): void {
    if (!this.canvas) return;
    const dims = this.computeBackingResolution(this.settings.resolutionPreset, this.settings.renderScale);
    this.width = dims.width;
    this.height = dims.height;

    if (this.activeBackend === 'webgpu' && this.webgpuBackend) {
      this.webgpuBackend.resize(this.canvas, this.width, this.height);
    } else if (this.webgl2Backend) {
      this.webgl2Backend.resize(this.canvas, this.width, this.height);
    }

    if (this.overlayCanvas) {
      this.vfxOverlay.resize(this.overlayCanvas);
    }

    this.telemetry.width = this.width;
    this.telemetry.height = this.height;
  }

  public dispose(): void {
    this.webgpuBackend?.dispose();
    this.webgl2Backend?.dispose();
    this.webgpuBackend = null;
    this.webgl2Backend = null;
    this.canvas = null;
    this.overlayCanvas = null;
  }

  private fallbackToWebGL2(): void {
    if (!this.canvas) return;
    this.webgpuBackend?.dispose();
    this.webgpuBackend = null;
    const webgl2 = new WebGL2RTFallback();
    if (webgl2.init(this.canvas, this.width, this.height)) {
      this.webgl2Backend = webgl2;
      this.activeBackend = 'webgl2';
      this.telemetry.backend = 'webgl2';
    }
  }

  private computeBackingResolution(
    preset: ResolutionPreset,
    renderScale: number
  ): { width: number; height: number } {
    if (preset === '4k') return { width: 3840, height: 2160 };
    if (preset === '1440p') return { width: 2560, height: 1440 };
    if (preset === '1080p') return { width: 1920, height: 1080 };

    const rect = this.canvas?.getBoundingClientRect();
    const cssW = Math.max(640, rect?.width || window.innerWidth || 1920);
    const cssH = Math.max(360, rect?.height || window.innerHeight || 1080);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.min(3840, Math.max(640, Math.round(cssW * dpr * renderScale)));
    const h = Math.min(2160, Math.max(360, Math.round(cssH * dpr * renderScale)));
    return { width: w, height: h };
  }
}

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v;
}
