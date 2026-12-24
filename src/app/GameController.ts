// ============================================================================
// Red Alert 2: RTX — Top-Level Application & Input Controller
// Wires Simulation, 4K RayTracingRenderer, TacticalHUD, and ProceduralAudioEngine
// with responsive RTS mouse/keyboard controls, build placement, and live RTX UX.
// ============================================================================

import { ProceduralAudioEngine } from '../audio/ProceduralAudioEngine';
import { RayTracingRenderer } from '../renderer/RayTracingRenderer';
import { BUILDINGS, isUnitType } from '../shared/catalog';
import {
  DEFAULT_RT_SETTINGS,
  type BuildingTypeId,
  type BuildPlacementPreview,
  type CameraState,
  type CursorMode,
  type EntityId,
  type GameCommand,
  type HUDCallbacks,
  type IAudioEngine,
  type IHUD,
  type IRenderer,
  type ISimulation,
  type RTSettings,
  type RendererTelemetry,
  type SelectionBox,
  type SimulationSnapshot,
  type SuperweaponId,
} from '../shared/types';
import { Simulation } from '../sim/Simulation';
import { TacticalHUD } from '../ui/TacticalHUD';

export interface DebugBridge {
  getSnapshot: () => SimulationSnapshot;
  getTelemetry: () => RendererTelemetry;
  getSettings: () => RTSettings;
  setSettings: (partial: Partial<RTSettings>) => void;
  getCamera: () => CameraState;
  setCamera: (partial: Partial<CameraState>) => void;
  focusWorld: (x: number, z: number) => void;
  issueCommand: (cmd: GameCommand) => boolean;
}

declare global {
  interface Window {
    __RA2_RTX__?: DebugBridge;
  }
}

export class GameController {
  private readonly sim: ISimulation;
  private readonly renderer: IRenderer;
  private readonly hud: IHUD;
  private readonly audio: IAudioEngine;

  private rtCanvas: HTMLCanvasElement | null = null;
  private vfxCanvas: HTMLCanvasElement | null = null;
  private hudRoot: HTMLElement | null = null;

  private rafId: number | null = null;
  private lastTimestamp = 0;
  private disposed = false;

  // Input & command state
  private keysDown = new Set<string>();
  private cursorMode: CursorMode = 'default';
  private pendingPlacement: BuildingTypeId | null = null;
  private armedSuperweapon: SuperweaponId | null = null;

  private leftDragging = false;
  private leftDownX = 0;
  private leftDownY = 0;
  private rightDragging = false;
  private rightDownX = 0;
  private rightDownY = 0;
  private rightLastX = 0;
  private rightLastY = 0;
  private middleDragging = false;
  private middleLastX = 0;
  private middleLastY = 0;
  private lastClickTime = 0;
  private lastClickedEntityId: EntityId | null = null;

  // Bound event handlers for clean disposal
  private readonly onResizeBound = () => this.handleResize();
  private readonly onKeyDownBound = (e: KeyboardEvent) => this.handleKeyDown(e);
  private readonly onKeyUpBound = (e: KeyboardEvent) => this.handleKeyUp(e);
  private readonly onPointerDownBound = (e: PointerEvent) => this.handlePointerDown(e);
  private readonly onPointerMoveBound = (e: PointerEvent) => this.handlePointerMove(e);
  private readonly onPointerUpBound = (e: PointerEvent) => this.handlePointerUp(e);
  private readonly onWheelBound = (e: WheelEvent) => this.handleWheel(e);
  private readonly onContextMenuBound = (e: MouseEvent) => e.preventDefault();
  private readonly onUnlockAudioBound = () => this.audio.unlock();

  constructor() {
    this.sim = new Simulation();
    this.renderer = new RayTracingRenderer();
    this.hud = new TacticalHUD();
    this.audio = new ProceduralAudioEngine();
  }

  public async start(): Promise<void> {
    const rtCanvas = document.getElementById('rt-canvas') as HTMLCanvasElement | null;
    const vfxCanvas = document.getElementById('vfx-canvas') as HTMLCanvasElement | null;
    const hudRoot = document.getElementById('hud-root') as HTMLElement | null;

    if (!rtCanvas || !vfxCanvas || !hudRoot) {
      throw new Error('Missing required root DOM nodes (#rt-canvas, #vfx-canvas, #hud-root).');
    }

    this.rtCanvas = rtCanvas;
    this.vfxCanvas = vfxCanvas;
    this.hudRoot = hudRoot;

    // Start the live 4K RTX Battle Showcase behind the Main Menu immediately
    this.sim.startShowcase(42);
    this.sim.setMode('menu');
    // Pre-step 0.5s so frame 1 already shows active movement, beams & reflections
    this.sim.step(0.25);
    this.sim.step(0.25);
    this.sim.drainAudioEvents();

    // Initialize 4K WebGPU Ray Tracer (with automatic WebGL2 RT fallback)
    await this.renderer.init(rtCanvas, vfxCanvas, { ...DEFAULT_RT_SETTINGS });
    this.frameShowcaseCamera();

    // Mount HUD
    const callbacks: HUDCallbacks = {
      onCommand: (cmd) => this.dispatchCommand(cmd),
      onRTSettingsChange: (partial) => {
        this.renderer.setSettings(partial);
      },
      onCameraFocus: (x, z) => {
        this.renderer.focusWorld(x, z);
      },
      onCameraModeToggle: () => {
        const cam = this.renderer.getCamera();
        const nextMode = cam.mode === 'isometric' ? 'orbit' : 'isometric';
        this.renderer.setCamera({
          mode: nextMode,
          pitch: nextMode === 'orbit' ? 0.52 : 0.78,
          distance: nextMode === 'orbit' ? 38 : 48,
        });
        this.audio.playEvent({ type: 'ui_click' });
      },
      onToggleMusic: () => {
        this.audio.unlock();
        const next = !this.audio.isMusicEnabled();
        this.audio.setMusicEnabled(next);
        this.hud.setAudioState(this.audio.isMusicEnabled(), this.audio.isSfxEnabled());
        return next;
      },
      onToggleSfx: () => {
        this.audio.unlock();
        const next = !this.audio.isSfxEnabled();
        this.audio.setSfxEnabled(next);
        this.hud.setAudioState(this.audio.isMusicEnabled(), this.audio.isSfxEnabled());
        return next;
      },
      onBeginPlacement: (buildingType) => {
        this.audio.unlock();
        this.pendingPlacement = buildingType;
        this.armedSuperweapon = null;
        if (buildingType) {
          this.setCursorMode('place');
        } else {
          this.renderer.setBuildPlacement(null);
          this.setCursorMode('default');
        }
      },
      onCursorModeChange: (mode) => {
        this.audio.unlock();
        this.pendingPlacement = null;
        this.renderer.setBuildPlacement(null);
        if (mode !== 'superweapon') {
          this.armedSuperweapon = null;
        }
        this.setCursorMode(mode);
      },
      onSuperweaponArm: (swId) => {
        this.audio.unlock();
        this.pendingPlacement = null;
        this.renderer.setBuildPlacement(null);
        this.armedSuperweapon = swId;
        this.setCursorMode(swId ? 'superweapon' : 'default');
      },
    };

    this.hud.mount(hudRoot, callbacks);
    this.hud.setAudioState(this.audio.isMusicEnabled(), this.audio.isSfxEnabled());

    // Bind input & resize listeners
    window.addEventListener('resize', this.onResizeBound);
    window.addEventListener('keydown', this.onKeyDownBound);
    window.addEventListener('keyup', this.onKeyUpBound);
    window.addEventListener('pointerdown', this.onUnlockAudioBound, { passive: true });
    rtCanvas.addEventListener('pointerdown', this.onPointerDownBound);
    window.addEventListener('pointermove', this.onPointerMoveBound);
    window.addEventListener('pointerup', this.onPointerUpBound);
    rtCanvas.addEventListener('wheel', this.onWheelBound, { passive: false });
    rtCanvas.addEventListener('contextmenu', this.onContextMenuBound);

    // Expose read/control bridge for QA verification & media capture
    window.__RA2_RTX__ = {
      getSnapshot: () => this.sim.getSnapshot(),
      getTelemetry: () => this.renderer.getTelemetry(),
      getSettings: () => this.renderer.getSettings(),
      setSettings: (partial) => this.renderer.setSettings(partial),
      getCamera: () => this.renderer.getCamera(),
      setCamera: (partial) => this.renderer.setCamera(partial),
      focusWorld: (x, z) => this.renderer.focusWorld(x, z),
      issueCommand: (cmd) => this.dispatchCommand(cmd),
    };

    // Start main render/sim loop
    this.lastTimestamp = performance.now();
    this.loop(this.lastTimestamp);
  }

  private dispatchCommand(cmd: GameCommand): boolean {
    this.audio.unlock();

    if (cmd.type === 'startShowcase') {
      this.clearInteractiveModes();
      const ok = this.sim.issueCommand(cmd);
      this.frameShowcaseCamera();
      this.audio.playEvent({ type: 'voice', voiceLine: 'Battle control online' });
      return ok;
    }

    if (cmd.type === 'startSkirmish') {
      this.clearInteractiveModes();
      const ok = this.sim.issueCommand(cmd);
      const snap = this.sim.getSnapshot();
      const spawn = snap.map.spawnPoints[cmd.faction];
      this.renderer.setCamera({
        target: { x: spawn.x, y: 0, z: spawn.z },
        distance: 46,
        yaw: Math.PI * 0.25,
        pitch: 0.78,
        fovDeg: 38,
        mode: 'isometric',
      });
      this.audio.playEvent({ type: 'voice', voiceLine: 'Battle control online' });
      return ok;
    }

    if (cmd.type === 'setMode' && cmd.mode === 'menu') {
      this.clearInteractiveModes();
      const ok = this.sim.issueCommand(cmd);
      this.frameShowcaseCamera();
      return ok;
    }

    const ok = this.sim.issueCommand(cmd);
    if (ok && (cmd.type === 'startBuild' || cmd.type === 'cancelBuild' || cmd.type === 'deploy')) {
      this.audio.playEvent({ type: 'ui_click' });
    }
    return ok;
  }

  private frameShowcaseCamera(): void {
    this.renderer.setCamera({
      target: { x: 64, y: 0.5, z: 64 },
      distance: 45,
      yaw: Math.PI * 0.25,
      pitch: 0.66,
      fovDeg: 38,
      mode: 'orbit',
    });
  }

  private clearInteractiveModes(): void {
    this.pendingPlacement = null;
    this.armedSuperweapon = null;
    this.renderer.setBuildPlacement(null);
    this.renderer.setSelectionBox(null);
    this.setCursorMode('default');
  }

  private setCursorMode(mode: CursorMode): void {
    this.cursorMode = mode;
    this.renderer.setCursorMode(mode);
    this.hud.setActiveCursorMode(mode);
    if (this.rtCanvas) {
      const cssMap: Record<CursorMode, string> = {
        default: 'default',
        move: 'crosshair',
        attack: 'crosshair',
        sell: 'pointer',
        repair: 'cell',
        superweapon: 'crosshair',
        place: 'copy',
      };
      this.rtCanvas.style.cursor = cssMap[mode];
    }
  }

  private loop = (now: number): void => {
    if (this.disposed) return;

    const rawDt = (now - this.lastTimestamp) / 1000;
    this.lastTimestamp = now;
    const dt = Math.min(0.05, Math.max(0.001, rawDt));

    // Update camera movement from keyboard or menu cinematic sweep
    const preSnap = this.sim.getSnapshot();
    if (preSnap.mode === 'menu') {
      this.renderer.orbitCamera(dt * 0.055, 0);
    } else {
      this.updateCameraKeyboard(dt);
    }

    // Advance deterministic simulation
    this.sim.step(dt);

    // Flush simulation audio events to Web Audio engine
    const audioEvents = this.sim.drainAudioEvents();
    if (preSnap.mode !== 'menu') {
      for (let i = 0; i < audioEvents.length; i++) {
        this.audio.playEvent(audioEvents[i]);
      }
    }

    // Render 4K Ray-Traced frame + crisp VFX overlay
    const snapshot = this.sim.getSnapshot();
    this.renderer.render(snapshot, dt);

    // Refresh HUD telemetry, minimap & sidebar
    this.hud.update(
      snapshot,
      this.renderer.getTelemetry(),
      this.renderer.getSettings(),
      this.renderer.getCamera()
    );

    this.rafId = requestAnimationFrame(this.loop);
  };

  private updateCameraKeyboard(dt: number): void {
    const cam = this.renderer.getCamera();
    const panSpeed = Math.max(18, cam.distance * 0.85) * dt;
    let right = 0;
    let forward = 0;

    if (this.keysDown.has('KeyA') || this.keysDown.has('ArrowLeft')) right -= 1;
    if (this.keysDown.has('KeyD') || this.keysDown.has('ArrowRight')) right += 1;
    if (this.keysDown.has('KeyW') || this.keysDown.has('ArrowUp')) forward += 1;
    if (this.keysDown.has('KeyS') || this.keysDown.has('ArrowDown')) forward -= 1;

    if (right !== 0 || forward !== 0) {
      const len = Math.hypot(right, forward);
      this.renderer.panCamera((right / len) * panSpeed, (forward / len) * panSpeed);
    }

    if (this.keysDown.has('KeyQ')) {
      this.renderer.orbitCamera(-1.35 * dt, 0);
    }
    if (this.keysDown.has('KeyE')) {
      this.renderer.orbitCamera(1.35 * dt, 0);
    }
  }

  private handleResize(): void {
    this.renderer.resize();
  }

  private handleKeyDown(e: KeyboardEvent): void {
    // Ignore typing inside form controls
    const tag = (e.target as HTMLElement | null)?.tagName;
    if (tag === 'INPUT' || tag === 'SELECT' || tag === 'TEXTAREA') return;

    this.audio.unlock();
    this.keysDown.add(e.code);

    const snapshot = this.sim.getSnapshot();
    if (snapshot.mode === 'menu') return;

    if (e.code === 'Escape') {
      if (this.pendingPlacement || this.armedSuperweapon || this.cursorMode !== 'default') {
        this.clearInteractiveModes();
      } else if (snapshot.selectedIds.length > 0) {
        this.sim.issueCommand({ type: 'selectUnits', entityIds: [] });
      }
      return;
    }

    if (e.code === 'KeyH' || e.code === 'Space') {
      e.preventDefault();
      if (snapshot.mode === 'showcase') {
        this.frameShowcaseCamera();
      } else {
        const spawn = snapshot.map.spawnPoints[snapshot.playerFaction];
        this.renderer.focusWorld(spawn.x, spawn.z);
      }
      return;
    }

    if (e.code === 'KeyG' && snapshot.selectedIds.length > 0) {
      this.dispatchCommand({ type: 'deploy', unitIds: snapshot.selectedIds });
      return;
    }

    if (e.code === 'KeyX' && snapshot.selectedIds.length > 0) {
      this.dispatchCommand({ type: 'stop', unitIds: snapshot.selectedIds });
      return;
    }

    if (e.code === 'KeyR') {
      const cur = this.renderer.getSettings();
      this.renderer.setSettings({ rtxEnabled: !cur.rtxEnabled });
      this.audio.playEvent({ type: 'ui_click' });
      return;
    }

    if (e.code === 'KeyV') {
      const cur = this.renderer.getSettings();
      this.renderer.setSettings({ splitScreenEnabled: !cur.splitScreenEnabled });
      this.audio.playEvent({ type: 'ui_click' });
      return;
    }

    if (e.code === 'KeyO') {
      const cam = this.renderer.getCamera();
      const nextMode = cam.mode === 'isometric' ? 'orbit' : 'isometric';
      this.renderer.setCamera({
        mode: nextMode,
        pitch: nextMode === 'orbit' ? 0.52 : 0.78,
      });
      this.audio.playEvent({ type: 'ui_click' });
    }
  }

  private handleKeyUp(e: KeyboardEvent): void {
    this.keysDown.delete(e.code);
  }

  private handlePointerDown(e: PointerEvent): void {
    this.audio.unlock();
    const snapshot = this.sim.getSnapshot();
    if (snapshot.mode === 'menu') return;

    // Middle mouse: smooth camera pan
    if (e.button === 1) {
      e.preventDefault();
      this.middleDragging = true;
      this.middleLastX = e.clientX;
      this.middleLastY = e.clientY;
      return;
    }

    // Right mouse: begin potential orbit drag OR command click
    if (e.button === 2) {
      e.preventDefault();
      this.rightDragging = true;
      this.rightDownX = e.clientX;
      this.rightDownY = e.clientY;
      this.rightLastX = e.clientX;
      this.rightLastY = e.clientY;
      return;
    }

    if (e.button !== 0) return;

    // Left click in Building Placement mode
    if (this.pendingPlacement) {
      const preview = this.computePlacementPreview(e.clientX, e.clientY, snapshot);
      if (preview && preview.valid) {
        const placed = this.sim.issueCommand({
          type: 'placeBuilding',
          faction: snapshot.playerFaction,
          buildingType: preview.buildingType,
          tileX: preview.tileX,
          tileZ: preview.tileZ,
        });
        if (placed) {
          this.pendingPlacement = null;
          this.renderer.setBuildPlacement(null);
          this.setCursorMode('default');
        }
      } else {
        this.audio.playEvent({ type: 'ui_click' });
      }
      return;
    }

    // Left click in Superweapon targeting mode
    if (this.cursorMode === 'superweapon' && this.armedSuperweapon) {
      const world = this.renderer.screenToWorld(e.clientX, e.clientY);
      if (world) {
        this.sim.issueCommand({
          type: 'fireSuperweapon',
          faction: snapshot.playerFaction,
          superweaponId: this.armedSuperweapon,
          target: { x: world.x, z: world.z },
        });
      }
      this.armedSuperweapon = null;
      this.setCursorMode('default');
      return;
    }

    // Left click in Sell or Repair mode
    if (this.cursorMode === 'sell' || this.cursorMode === 'repair') {
      const picked = this.renderer.pickEntity(e.clientX, e.clientY, snapshot);
      if (picked !== null) {
        const bld = snapshot.buildings.find(
          (b) => b.id === picked && b.faction === snapshot.playerFaction
        );
        if (bld) {
          this.sim.issueCommand({
            type: this.cursorMode === 'sell' ? 'sellBuilding' : 'repairBuilding',
            faction: snapshot.playerFaction,
            buildingId: bld.id,
          });
        }
      }
      if (!e.shiftKey) {
        this.setCursorMode('default');
      }
      return;
    }

    // Standard Left Click / Marquee Drag selection
    this.leftDragging = true;
    this.leftDownX = e.clientX;
    this.leftDownY = e.clientY;
  }

  private handlePointerMove(e: PointerEvent): void {
    const snapshot = this.sim.getSnapshot();
    if (snapshot.mode === 'menu') return;

    // Middle-button pan
    if (this.middleDragging) {
      const dx = e.clientX - this.middleLastX;
      const dy = e.clientY - this.middleLastY;
      this.middleLastX = e.clientX;
      this.middleLastY = e.clientY;
      const scale = Math.max(0.03, this.renderer.getCamera().distance * 0.0018);
      this.renderer.panCamera(-dx * scale, dy * scale);
      return;
    }

    // Right-button orbit drag
    if (this.rightDragging) {
      const totalDist = Math.hypot(e.clientX - this.rightDownX, e.clientY - this.rightDownY);
      const dx = e.clientX - this.rightLastX;
      const dy = e.clientY - this.rightLastY;
      this.rightLastX = e.clientX;
      this.rightLastY = e.clientY;
      if (totalDist > 8) {
        this.renderer.orbitCamera(-dx * 0.006, dy * 0.005);
      }
      return;
    }

    // Left-button marquee selection box
    if (this.leftDragging) {
      const dist = Math.hypot(e.clientX - this.leftDownX, e.clientY - this.leftDownY);
      if (dist > 6) {
        const box: SelectionBox = {
          startX: this.leftDownX,
          startY: this.leftDownY,
          endX: e.clientX,
          endY: e.clientY,
          active: true,
        };
        this.renderer.setSelectionBox(box);
      }
      return;
    }

    // Live building placement footprint preview
    if (this.pendingPlacement) {
      const preview = this.computePlacementPreview(e.clientX, e.clientY, snapshot);
      this.renderer.setBuildPlacement(preview);
    }
  }

  private handlePointerUp(e: PointerEvent): void {
    const snapshot = this.sim.getSnapshot();

    if (e.button === 1 && this.middleDragging) {
      this.middleDragging = false;
      return;
    }

    if (e.button === 2 && this.rightDragging) {
      this.rightDragging = false;
      const dragDist = Math.hypot(e.clientX - this.rightDownX, e.clientY - this.rightDownY);
      if (dragDist <= 8 && snapshot.mode !== 'menu') {
        this.handleRightClickCommand(e, snapshot);
      }
      return;
    }

    if (e.button === 0 && this.leftDragging) {
      this.leftDragging = false;
      const dragDist = Math.hypot(e.clientX - this.leftDownX, e.clientY - this.leftDownY);
      this.renderer.setSelectionBox(null);

      if (snapshot.mode === 'menu') return;

      if (dragDist > 6) {
        const box: SelectionBox = {
          startX: this.leftDownX,
          startY: this.leftDownY,
          endX: e.clientX,
          endY: e.clientY,
          active: false,
        };
        const ids = this.renderer.selectInScreenRect(box, snapshot, snapshot.playerFaction);
        const merged = e.shiftKey
          ? Array.from(new Set([...snapshot.selectedIds, ...ids]))
          : ids;
        this.sim.issueCommand({ type: 'selectUnits', entityIds: merged });
        if (merged.length > 0) this.audio.playEvent({ type: 'ui_click' });
      } else {
        this.handleSingleLeftSelect(e, snapshot);
      }
    }
  }

  private handleSingleLeftSelect(e: PointerEvent, snapshot: SimulationSnapshot): void {
    const picked = this.renderer.pickEntity(e.clientX, e.clientY, snapshot);
    const now = performance.now();

    if (picked === null) {
      if (!e.shiftKey) {
        this.sim.issueCommand({ type: 'selectUnits', entityIds: [] });
      }
      this.lastClickedEntityId = null;
      return;
    }

    const pickedUnit = snapshot.units.find((u) => u.id === picked);
    const pickedBld = snapshot.buildings.find((b) => b.id === picked);

    // Double-click friendly unit selects all friendly units of that type
    if (
      pickedUnit &&
      pickedUnit.faction === snapshot.playerFaction &&
      picked === this.lastClickedEntityId &&
      now - this.lastClickTime < 350
    ) {
      const sameTypeIds = snapshot.units
        .filter((u) => u.faction === snapshot.playerFaction && u.type === pickedUnit.type)
        .map((u) => u.id);
      this.sim.issueCommand({ type: 'selectUnits', entityIds: sameTypeIds });
      this.audio.playEvent({ type: 'ui_click' });
      this.lastClickTime = 0;
      return;
    }

    this.lastClickedEntityId = picked;
    this.lastClickTime = now;

    // Allow selecting friendly units/buildings (or inspecting any unit in Showcase)
    const isFriendly =
      (pickedUnit && pickedUnit.faction === snapshot.playerFaction) ||
      (pickedBld && pickedBld.faction === snapshot.playerFaction);

    if (isFriendly || snapshot.mode === 'showcase') {
      const nextIds = e.shiftKey
        ? Array.from(new Set([...snapshot.selectedIds, picked]))
        : [picked];
      this.sim.issueCommand({ type: 'selectUnits', entityIds: nextIds });
      this.audio.playEvent({ type: 'ui_click' });
    }
  }

  private handleRightClickCommand(e: PointerEvent, snapshot: SimulationSnapshot): void {
    // Cancel active special mode first
    if (this.pendingPlacement || this.armedSuperweapon || this.cursorMode !== 'default') {
      this.clearInteractiveModes();
      return;
    }

    const selectedUnits = snapshot.selectedIds.filter((id) =>
      snapshot.units.some((u) => u.id === id && u.faction === snapshot.playerFaction)
    );

    if (selectedUnits.length > 0) {
      const picked = this.renderer.pickEntity(e.clientX, e.clientY, snapshot);
      if (picked !== null) {
        const enemyUnit = snapshot.units.find(
          (u) => u.id === picked && u.faction !== snapshot.playerFaction
        );
        const enemyBld = snapshot.buildings.find(
          (b) => b.id === picked && b.faction !== snapshot.playerFaction
        );
        if (enemyUnit || enemyBld) {
          this.sim.issueCommand({
            type: 'attack',
            unitIds: selectedUnits,
            targetId: picked,
          });
          this.audio.playEvent({ type: 'ui_click' });
          return;
        }
      }

      const world = this.renderer.screenToWorld(e.clientX, e.clientY);
      if (world) {
        this.sim.issueCommand({
          type: 'move',
          unitIds: selectedUnits,
          target: { x: world.x, z: world.z },
          attackMove: e.shiftKey,
        });
        this.audio.playEvent({ type: 'ui_click' });
      }
      return;
    }

    // If a friendly production building is selected, set its rally point
    if (snapshot.selectedIds.length === 1) {
      const bld = snapshot.buildings.find(
        (b) => b.id === snapshot.selectedIds[0] && b.faction === snapshot.playerFaction
      );
      if (
        bld &&
        (bld.type === 'allied_barracks' ||
          bld.type === 'soviet_barracks' ||
          bld.type === 'allied_warfactory' ||
          bld.type === 'soviet_warfactory')
      ) {
        const world = this.renderer.screenToWorld(e.clientX, e.clientY);
        if (world) {
          this.sim.issueCommand({
            type: 'setRallyPoint',
            buildingId: bld.id,
            target: { x: world.x, z: world.z },
          });
          this.audio.playEvent({ type: 'ui_click' });
        }
      }
    }
  }

  private handleWheel(e: WheelEvent): void {
    const snapshot = this.sim.getSnapshot();
    if (snapshot.mode === 'menu') return;
    e.preventDefault();
    this.renderer.zoomCamera(e.deltaY * 0.032);
  }

  private computePlacementPreview(
    clientX: number,
    clientY: number,
    snapshot: SimulationSnapshot
  ): BuildPlacementPreview | null {
    if (!this.pendingPlacement) return null;
    const world = this.renderer.screenToWorld(clientX, clientY);
    if (!world) return null;

    const def = BUILDINGS[this.pendingPlacement];
    const [fw, fh] = def.footprint;
    const tileSize = snapshot.map.tileSize;
    const tileX = Math.floor(world.x / tileSize - fw * 0.5 + 0.5);
    const tileZ = Math.floor(world.z / tileSize - fh * 0.5 + 0.5);
    const valid = this.sim.canPlaceBuilding(
      snapshot.playerFaction,
      this.pendingPlacement,
      tileX,
      tileZ
    );

    return {
      buildingType: this.pendingPlacement,
      tileX,
      tileZ,
      valid,
    };
  }

  public dispose(): void {
    this.disposed = true;
    if (this.rafId !== null) {
      cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
    window.removeEventListener('resize', this.onResizeBound);
    window.removeEventListener('keydown', this.onKeyDownBound);
    window.removeEventListener('keyup', this.onKeyUpBound);
    window.removeEventListener('pointerdown', this.onUnlockAudioBound);
    window.removeEventListener('pointermove', this.onPointerMoveBound);
    window.removeEventListener('pointerup', this.onPointerUpBound);
    if (this.rtCanvas) {
      this.rtCanvas.removeEventListener('pointerdown', this.onPointerDownBound);
      this.rtCanvas.removeEventListener('wheel', this.onWheelBound);
      this.rtCanvas.removeEventListener('contextmenu', this.onContextMenuBound);
    }
    this.hud.dispose();
    this.renderer.dispose();
    this.audio.dispose();
  }
}

// Keep unused catalog import warning-free if tree-shaken
void isUnitType;
