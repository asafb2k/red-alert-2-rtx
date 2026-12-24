// ============================================================================
// Red Alert 2: RTX — Frozen Shared Domain & Module Contracts
// 100% from-scratch TypeScript architecture shared across Renderer, Assets,
// Simulation, HUD/Audio, and App Controller.
// ============================================================================

export type Faction = 'allies' | 'soviet';

export type GameMode = 'menu' | 'skirmish' | 'showcase';

export type UnitTypeId =
  | 'gi'
  | 'grizzly'
  | 'prism_tank'
  | 'chrono_miner'
  | 'harrier'
  | 'conscript'
  | 'rhino'
  | 'apocalypse'
  | 'war_miner'
  | 'kirov';

export type BuildingTypeId =
  | 'allied_conyard'
  | 'allied_power'
  | 'allied_refinery'
  | 'allied_barracks'
  | 'allied_warfactory'
  | 'prism_tower'
  | 'chronosphere'
  | 'soviet_conyard'
  | 'tesla_reactor'
  | 'soviet_refinery'
  | 'soviet_barracks'
  | 'soviet_warfactory'
  | 'tesla_coil'
  | 'nuclear_silo';

export type EntityTypeId = UnitTypeId | BuildingTypeId;

export type SuperweaponId = 'chronosphere' | 'nuclear_silo';

export type BuildCategory = 'structures' | 'defenses' | 'infantry' | 'vehicles';

export type WeaponType =
  | 'bullet'
  | 'shell'
  | 'rocket'
  | 'prism'
  | 'tesla'
  | 'bomb'
  | 'nuke'
  | 'lightning';

export type TerrainBiome =
  | 'grass'
  | 'concrete'
  | 'road'
  | 'sand'
  | 'water'
  | 'cliff'
  | 'scorched';

export type EntityId = number;

export interface Vec2 {
  x: number;
  z: number;
}

export interface Vec3 {
  x: number;
  y: number;
  z: number;
}

/** Normalized [0..1] RGBA color tuple */
export type RGBA = [number, number, number, number];

// ============================================================================
// Terrain & Map Data
// ============================================================================

export interface TerrainCell {
  x: number;
  z: number;
  height: number;
  biome: TerrainBiome;
  oreAmount: number;
  gemAmount: number;
  passable: boolean;
  buildable: boolean;
}

export type MapPropKind = 'tree' | 'pine' | 'ruin' | 'bridge' | 'rock' | 'lamp' | 'crate';

export interface MapProp {
  id: string;
  kind: MapPropKind;
  position: Vec3;
  rotationY: number;
  scale: number;
  /** Optional world-space width/length for bridges or structures */
  size?: Vec3;
}

export interface MapData {
  id: string;
  name: string;
  width: number;
  height: number;
  tileSize: number;
  cells: TerrainCell[];
  waterLevel: number;
  props: MapProp[];
  spawnPoints: Record<Faction, Vec2>;
}

// ============================================================================
// Simulation Entities & Visual Effects
// ============================================================================

export type UnitOrderKind =
  | 'idle'
  | 'move'
  | 'attack'
  | 'attack_move'
  | 'harvest'
  | 'return_ore'
  | 'guard'
  | 'deploy';

export interface UnitState {
  id: EntityId;
  type: UnitTypeId;
  faction: Faction;
  position: Vec3;
  velocity: Vec3;
  rotationY: number;
  turretRotationY: number;
  hp: number;
  maxHp: number;
  veterancy: 0 | 1 | 2;
  kills: number;
  order: UnitOrderKind;
  targetId: EntityId | null;
  targetPos: Vec2 | null;
  path: Vec2[];
  cooldown: number;
  deployed: boolean;
  cargo: number;
  maxCargo: number;
  altitude: number;
  isAir: boolean;
  flashTimer: number;
}

export interface BuildingState {
  id: EntityId;
  type: BuildingTypeId;
  faction: Faction;
  tileX: number;
  tileZ: number;
  footprint: [number, number];
  position: Vec3;
  rotationY: number;
  turretRotationY: number;
  hp: number;
  maxHp: number;
  /** 0..1 construction progress (1 = complete) */
  buildProgress: number;
  powered: boolean;
  repairing: boolean;
  cooldown: number;
  rallyPoint: Vec2 | null;
  animPhase: number;
  flashTimer: number;
}

export interface ProjectileState {
  id: EntityId;
  weapon: WeaponType;
  faction: Faction;
  sourceId: EntityId;
  targetId: EntityId | null;
  position: Vec3;
  startPos: Vec3;
  targetPos: Vec3;
  velocity: Vec3;
  speed: number;
  damage: number;
  splashRadius: number;
  age: number;
  maxAge: number;
}

export interface BeamEffect {
  id: EntityId;
  weapon: 'prism' | 'tesla' | 'lightning';
  faction: Faction;
  points: Vec3[];
  color: RGBA;
  intensity: number;
  width: number;
  age: number;
  duration: number;
}

export interface ExplosionEffect {
  id: EntityId;
  kind: 'small' | 'medium' | 'large' | 'nuke' | 'chrono' | 'tesla' | 'prism';
  position: Vec3;
  radius: number;
  maxRadius: number;
  color: RGBA;
  age: number;
  duration: number;
}

export interface DynamicLight {
  id: string;
  position: Vec3;
  /** Linear RGB intensity color (0..1+) */
  color: [number, number, number];
  intensity: number;
  radius: number;
  flicker?: number;
}

export interface SuperweaponState {
  id: SuperweaponId;
  faction: Faction;
  buildingId: EntityId | null;
  /** Elapsed charge seconds */
  charge: number;
  /** Required total charge seconds */
  chargeTime: number;
  ready: boolean;
  active: boolean;
}

export interface ProductionItem {
  typeId: EntityTypeId;
  category: BuildCategory;
  /** 0..1 progress */
  progress: number;
  buildTime: number;
  cost: number;
  readyToPlace: boolean;
  paused: boolean;
}

export interface PlayerState {
  faction: Faction;
  isAI: boolean;
  credits: number;
  powerGenerated: number;
  powerConsumed: number;
  lowPower: boolean;
  buildQueues: Record<BuildCategory, ProductionItem[]>;
  superweapons: SuperweaponState[];
  defeated: boolean;
  unitsBuilt: number;
  unitsLost: number;
  buildingsLost: number;
}

export interface BuildPlacementPreview {
  buildingType: BuildingTypeId;
  tileX: number;
  tileZ: number;
  valid: boolean;
}

export interface SimulationSnapshot {
  time: number;
  tick: number;
  mode: GameMode;
  playerFaction: Faction;
  map: MapData;
  players: Record<Faction, PlayerState>;
  units: UnitState[];
  buildings: BuildingState[];
  projectiles: ProjectileState[];
  beams: BeamEffect[];
  explosions: ExplosionEffect[];
  lights: DynamicLight[];
  /** 0 = unexplored, 1 = shrouded, 2 = visible (length = map.width * map.height) */
  fogOfWar: Uint8Array;
  selectedIds: EntityId[];
  buildPlacement: BuildPlacementPreview | null;
  winner: Faction | null;
}

// ============================================================================
// Ray Tracing Settings, Telemetry & Camera
// ============================================================================

export type ResolutionPreset = '4k' | '1440p' | '1080p' | 'auto';
export type QualityPreset = 'ultra' | 'high' | 'performance';

export interface RTSettings {
  resolutionPreset: ResolutionPreset;
  renderScale: number;
  rtxEnabled: boolean;
  splitScreenEnabled: boolean;
  /** Normalized 0..1 horizontal split position (left = RTX OFF, right = RTX ON) */
  splitScreenX: number;
  rtShadows: boolean;
  rtReflections: boolean;
  rtGI: boolean;
  rtAO: boolean;
  volumetricBloom: boolean;
  maxBounces: number;
  qualityPreset: QualityPreset;
}

export const DEFAULT_RT_SETTINGS: RTSettings = {
  resolutionPreset: '4k',
  renderScale: 1.0,
  rtxEnabled: true,
  splitScreenEnabled: false,
  splitScreenX: 0.5,
  rtShadows: true,
  rtReflections: true,
  rtGI: true,
  rtAO: true,
  volumetricBloom: true,
  maxBounces: 2,
  qualityPreset: 'high',
};

export interface RendererTelemetry {
  backend: 'webgpu' | 'webgl2';
  width: number;
  height: number;
  fps: number;
  frameTimeMs: number;
  rayCountEstimate: number;
  bvhPrimitives: number;
  activeLights: number;
}

export interface CameraState {
  target: Vec3;
  distance: number;
  /** Radians around Y axis */
  yaw: number;
  /** Radians elevation above ground plane */
  pitch: number;
  fovDeg: number;
  mode: 'isometric' | 'orbit';
}

export interface SelectionBox {
  startX: number;
  startY: number;
  endX: number;
  endY: number;
  active: boolean;
}

export type CursorMode =
  | 'default'
  | 'attack'
  | 'move'
  | 'sell'
  | 'repair'
  | 'superweapon'
  | 'place';

// ============================================================================
// Procedural 3D Blueprints & PBR Materials
// ============================================================================

export type PrimitiveShape = 'box' | 'cylinder' | 'sphere' | 'prism' | 'cone';

export type PartRole =
  | 'hull'
  | 'turret'
  | 'barrel'
  | 'rotor'
  | 'crystal'
  | 'coil'
  | 'tread'
  | 'wing'
  | 'glow';

export interface ProceduralPrimitive {
  shape: PrimitiveShape;
  /** Local-space center offset */
  position: Vec3;
  /** Full extents (width, height, depth) or (diameter, height, diameter) */
  size: Vec3;
  /** Local Euler angles in radians (rx, ry, rz) */
  rotation?: Vec3;
  materialId: string;
  colorOverride?: RGBA;
  emissive?: number;
  partRole: PartRole;
  /** When true, renderer/iconizer blends material color with entity faction accent */
  useFactionColor?: boolean;
}

export interface ModelBlueprint {
  id: string;
  radius: number;
  height: number;
  primitives: ProceduralPrimitive[];
}

export interface PBRMaterialDef {
  id: string;
  baseColor: [number, number, number];
  roughness: number;
  metallic: number;
  emissiveColor: [number, number, number];
  emissiveIntensity: number;
  ior: number;
  reflective: boolean;
}

// ============================================================================
// Commands & Audio Events
// ============================================================================

export type GameCommand =
  | { type: 'move'; unitIds: EntityId[]; target: Vec2; attackMove?: boolean }
  | { type: 'attack'; unitIds: EntityId[]; targetId: EntityId }
  | { type: 'stop'; unitIds: EntityId[] }
  | { type: 'deploy'; unitIds: EntityId[] }
  | { type: 'startBuild'; faction: Faction; typeId: EntityTypeId }
  | { type: 'cancelBuild'; faction: Faction; category: BuildCategory; typeId?: EntityTypeId }
  | { type: 'placeBuilding'; faction: Faction; buildingType: BuildingTypeId; tileX: number; tileZ: number }
  | { type: 'sellBuilding'; faction: Faction; buildingId: EntityId }
  | { type: 'repairBuilding'; faction: Faction; buildingId: EntityId }
  | { type: 'fireSuperweapon'; faction: Faction; superweaponId: SuperweaponId; target: Vec2 }
  | { type: 'selectUnits'; entityIds: EntityId[] }
  | { type: 'setRallyPoint'; buildingId: EntityId; target: Vec2 }
  | { type: 'startSkirmish'; faction: Faction; seed?: number }
  | { type: 'startShowcase'; seed?: number }
  | { type: 'setMode'; mode: GameMode };

export type AudioEventType =
  | 'cannon'
  | 'heavy_cannon'
  | 'rifle'
  | 'prism'
  | 'tesla'
  | 'rocket'
  | 'bomb'
  | 'explosion'
  | 'nuke'
  | 'chrono'
  | 'harvest'
  | 'ui_click'
  | 'place_building'
  | 'sell'
  | 'voice'
  | 'low_power'
  | 'construction_complete'
  | 'unit_ready'
  | 'unit_lost'
  | 'kirov_reporting'
  | 'superweapon_ready'
  | 'superweapon_launched'
  | 'victory'
  | 'defeat';

export interface AudioEvent {
  type: AudioEventType;
  position?: Vec3;
  faction?: Faction;
  voiceLine?: string;
  intensity?: number;
}

// ============================================================================
// Module Interfaces (implemented independently by each subsystem owner)
// ============================================================================

export interface IRenderer {
  init(
    canvas: HTMLCanvasElement,
    overlayCanvas: HTMLCanvasElement,
    settings: RTSettings
  ): Promise<void>;
  render(snapshot: SimulationSnapshot, dt: number): void;
  setSettings(settings: Partial<RTSettings>): void;
  getSettings(): RTSettings;
  getTelemetry(): RendererTelemetry;
  getCamera(): CameraState;
  setCamera(partial: Partial<CameraState>): void;
  panCamera(dx: number, dz: number): void;
  zoomCamera(delta: number): void;
  orbitCamera(dYaw: number, dPitch: number): void;
  focusWorld(x: number, z: number): void;
  screenToWorld(clientX: number, clientY: number): Vec3 | null;
  worldToScreen(worldPos: Vec3): Vec2 | null;
  pickEntity(clientX: number, clientY: number, snapshot: SimulationSnapshot): EntityId | null;
  selectInScreenRect(
    rect: SelectionBox,
    snapshot: SimulationSnapshot,
    faction: Faction
  ): EntityId[];
  setSelectionBox(box: SelectionBox | null): void;
  setBuildPlacement(preview: BuildPlacementPreview | null): void;
  setCursorMode(mode: CursorMode): void;
  resize(): void;
  dispose(): void;
}

export interface ISimulation {
  startShowcase(seed?: number): void;
  startSkirmish(playerFaction: Faction, seed?: number): void;
  setMode(mode: GameMode): void;
  step(dtSeconds: number): void;
  issueCommand(cmd: GameCommand): boolean;
  canPlaceBuilding(
    faction: Faction,
    buildingType: BuildingTypeId,
    tileX: number,
    tileZ: number
  ): boolean;
  getSnapshot(): SimulationSnapshot;
  drainAudioEvents(): AudioEvent[];
}

export interface IAudioEngine {
  unlock(): void;
  playEvent(event: AudioEvent): void;
  setMusicEnabled(enabled: boolean): void;
  setSfxEnabled(enabled: boolean): void;
  isMusicEnabled(): boolean;
  isSfxEnabled(): boolean;
  setMasterVolume(volume: number): void;
  dispose(): void;
}

export interface HUDCallbacks {
  onCommand(cmd: GameCommand): void;
  onRTSettingsChange(partial: Partial<RTSettings>): void;
  onCameraFocus(x: number, z: number): void;
  onCameraModeToggle(): void;
  onToggleMusic(): boolean;
  onToggleSfx(): boolean;
  onBeginPlacement(buildingType: BuildingTypeId | null): void;
  onCursorModeChange(mode: CursorMode): void;
  onSuperweaponArm(swId: SuperweaponId | null): void;
}

export interface IHUD {
  mount(root: HTMLElement, callbacks: HUDCallbacks): void;
  update(
    snapshot: SimulationSnapshot,
    telemetry: RendererTelemetry,
    rtSettings: RTSettings,
    camera: CameraState
  ): void;
  setAudioState(musicEnabled: boolean, sfxEnabled: boolean): void;
  setActiveCursorMode(mode: CursorMode): void;
  dispose(): void;
}
