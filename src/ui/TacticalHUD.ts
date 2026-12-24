// ============================================================================
// Red Alert 2: RTX — 4K Tactical HUD, Iconic RA2 Sidebar & RTX Control Suite
// Implements IHUD from src/shared/types.ts with incremental zero-flicker DOM
// updates, interactive radar minimap, procedural cameos, and split-screen RTX.
// ============================================================================

import './hud.css';
import {
  BUILDINGS,
  FACTION_PALETTES,
  SUPERWEAPONS,
  UNITS,
  getBuildCategoryItems,
  getEntityDef,
  hasPrerequisites,
  isBuildingType,
  isUnitType,
  type BuildingDef,
  type UnitDef,
} from '../shared/catalog';
import type {
  BuildCategory,
  BuildingState,
  BuildingTypeId,
  CameraState,
  CursorMode,
  EntityTypeId,
  Faction,
  GameMode,
  HUDCallbacks,
  IHUD,
  MapData,
  PlayerState,
  ProductionItem,
  QualityPreset,
  RTSettings,
  RendererTelemetry,
  ResolutionPreset,
  SimulationSnapshot,
  SuperweaponId,
  TerrainBiome,
  UnitState,
} from '../shared/types';
import { renderEntityIcon } from '../assets';

const BUILD_CATEGORIES: Array<{ id: BuildCategory; label: string; icon: string }> = [
  { id: 'structures', label: 'Base', icon: '▣' },
  { id: 'defenses', label: 'Def', icon: '◈' },
  { id: 'infantry', label: 'Inf', icon: '▲' },
  { id: 'vehicles', label: 'Veh', icon: '⬡' },
];

const BIOME_MINIMAP_COLORS: Record<TerrainBiome, [number, number, number]> = {
  grass: [54, 92, 52],
  concrete: [96, 104, 114],
  road: [72, 76, 84],
  sand: [148, 132, 92],
  water: [26, 76, 134],
  cliff: [84, 74, 66],
  scorched: [46, 40, 38],
};

function formatTimeMMSS(seconds: number): string {
  const s = Math.max(0, Math.ceil(seconds));
  const mins = Math.floor(s / 60);
  const rem = s % 60;
  return `${String(mins).padStart(2, '0')}:${String(rem).padStart(2, '0')}`;
}

function formatRaysPerSec(raysPerFrame: number, fps: number): string {
  const rps = Math.max(0, raysPerFrame * Math.max(1, fps));
  if (rps >= 1e9) return `${(rps / 1e9).toFixed(2)} GR/s`;
  if (rps >= 1e6) return `${(rps / 1e6).toFixed(1)} MR/s`;
  if (rps >= 1e3) return `${(rps / 1e3).toFixed(0)} KR/s`;
  return `${Math.round(rps)} R/s`;
}

function crestSvg(faction: Faction): string {
  if (faction === 'allies') {
    return `<svg width="20" height="20" viewBox="0 0 24 24" fill="none" aria-hidden="true">
      <polygon points="12,2 15,8.5 22,9.5 17,14.2 18.2,21 12,17.6 5.8,21 7,14.2 2,9.5 9,8.5"
        fill="#66adff" stroke="#ffe06b" stroke-width="1.4"/>
    </svg>`;
  }
  return `<svg width="20" height="20" viewBox="0 0 24 24" fill="none" aria-hidden="true">
    <polygon points="12,2 14.9,8.6 22,9.3 16.6,14 18.2,21 12,17.3 5.8,21 7.4,14 2,9.3 9.1,8.6"
      fill="#ff4242" stroke="#ffd447" stroke-width="1.4"/>
    <circle cx="12" cy="12" r="2.6" fill="#ffd447"/>
  </svg>`;
}

export class TacticalHUD implements IHUD {
  private root: HTMLElement | null = null;
  private container: HTMLDivElement | null = null;
  private callbacks: HUDCallbacks | null = null;

  // Cached DOM references
  private topbarEl!: HTMLElement;
  private backendPillEl!: HTMLElement;
  private resSelectEl!: HTMLSelectElement;
  private qualitySelectEl!: HTMLSelectElement;
  private rtxMasterBtn!: HTMLButtonElement;
  private splitToggleBtn!: HTMLButtonElement;
  private chipShadows!: HTMLButtonElement;
  private chipReflections!: HTMLButtonElement;
  private chipGI!: HTMLButtonElement;
  private chipAO!: HTMLButtonElement;
  private chipBloom!: HTMLButtonElement;
  private fpsValEl!: HTMLElement;
  private msValEl!: HTMLElement;
  private raysValEl!: HTMLElement;
  private lightsValEl!: HTMLElement;
  private camModeBtn!: HTMLButtonElement;
  private musicBtn!: HTMLButtonElement;
  private sfxBtn!: HTMLButtonElement;
  private sidebarToggleBtn!: HTMLButtonElement;

  // Split screen comparator
  private splitOverlayEl!: HTMLElement;
  private splitDividerEl!: HTMLElement;
  private splitHandleEl!: HTMLElement;
  private isDraggingSplit = false;

  // Menu & End-of-match overlays
  private menuOverlayEl!: HTMLElement;
  private endgameOverlayEl!: HTMLElement;
  private endgameCardEl!: HTMLElement;
  private endgameTitleEl!: HTMLElement;
  private endgameSubEl!: HTMLElement;
  private endgameBuiltEl!: HTMLElement;
  private endgameLostEl!: HTMLElement;
  private endgameTimeEl!: HTMLElement;

  // Showcase dock & EVA ticker
  private showcaseDockEl!: HTMLElement;
  private tallyAlliesEl!: HTMLElement;
  private tallySovietEl!: HTMLElement;
  private evaTickerEl!: HTMLElement;
  private evaTickerTimeout: number | null = null;

  // Classic right-hand sidebar
  private sidebarEl!: HTMLElement;
  private factionCrestEl!: HTMLElement;
  private factionNameEl!: HTMLElement;
  private factionSubEl!: HTMLElement;
  private creditsValEl!: HTMLElement;
  private minimapCanvas!: HTMLCanvasElement;
  private minimapCtx: CanvasRenderingContext2D | null = null;
  private repairBtn!: HTMLButtonElement;
  private sellBtn!: HTMLButtonElement;
  private deployBtn!: HTMLButtonElement;
  private swAreaEl!: HTMLElement;
  private powerColEl!: HTMLElement;
  private powerFillEl!: HTMLElement;
  private powerMarkerEl!: HTMLElement;
  private powerTextEl!: HTMLElement;
  private tabButtons = new Map<BuildCategory, HTMLButtonElement>();
  private cameoGridEl!: HTMLElement;
  private inspectorEl!: HTMLElement;
  private tooltipEl!: HTMLElement;

  // UI local state
  private activeCategory: BuildCategory = 'structures';
  private activeCursorMode: CursorMode = 'default';
  private armedSuperweapon: SuperweaponId | null = null;
  private showcaseSidebarVisible = false;
  private musicEnabled = true;
  private sfxEnabled = true;

  // Rendered state tracking for incremental updates
  private lastMode: GameMode | null = null;
  private lastFaction: Faction | null = null;
  private lastBuiltCategory: BuildCategory | null = null;
  private lastBuiltFaction: Faction | null = null;
  private displayedCredits = 0;
  private prevLowPower = false;
  private prevReadyPlacementKey = '';
  private prevWinner: Faction | null = null;
  private hoveredEntityId: EntityTypeId | null = null;
  private lastSnapshot: SimulationSnapshot | null = null;
  private lastInspectorKey = '';

  // Cached procedural icons & minimap terrain bitmap
  private iconCache = new Map<EntityTypeId, string>();
  private cameoEls = new Map<
    EntityTypeId,
    {
      btn: HTMLButtonElement;
      progress: HTMLElement;
      count: HTMLElement;
      ready: HTMLElement;
    }
  >();
  private swBtnEls = new Map<
    SuperweaponId,
    { btn: HTMLButtonElement; timer: HTMLElement; fill: HTMLElement }
  >();
  private minimapTerrainCanvas: HTMLCanvasElement | null = null;
  private minimapTerrainMapId = '';
  private isDraggingMinimap = false;
  private mapWorldOriginX = 0;
  private mapWorldOriginZ = 0;

  // Global window event handlers for cleanup
  private boundPointerMove: (e: PointerEvent) => void;
  private boundPointerUp: () => void;

  constructor() {
    this.boundPointerMove = (e) => this.handleGlobalPointerMove(e);
    this.boundPointerUp = () => this.handleGlobalPointerUp();
  }

  public mount(root: HTMLElement, callbacks: HUDCallbacks): void {
    this.root = root;
    this.callbacks = callbacks;

    const hud = document.createElement('div');
    hud.className = 'ra2-hud';
    hud.dataset.faction = 'allies';
    this.container = hud;

    hud.innerHTML = `
      <!-- Top 4K & Ray-Tracing Telemetry Bar -->
      <header class="rtx-topbar" data-testid="rtx-topbar">
        <div class="rtx-topbar-group">
          <button type="button" class="rtx-brand-btn" data-action="open-menu" title="Return to Main Menu">
            <span class="rtx-brand-dot"></span>
            <span>RA2: RTX</span>
          </button>
          <span class="rtx-backend-pill" data-testid="backend-pill" data-backend="webgpu">WebGPU Ray Tracing</span>
          <select class="rtx-select" data-testid="resolution-select" aria-label="Render Resolution">
            <option value="4k">4K UHD 3840×2160</option>
            <option value="1440p">1440p QHD 2560×1440</option>
            <option value="1080p">1080p FHD 1920×1080</option>
            <option value="auto">Auto HiDPI</option>
          </select>
          <select class="rtx-select" data-testid="quality-select" aria-label="Ray Tracing Quality">
            <option value="ultra">Ultra 4K</option>
            <option value="high">High RT</option>
            <option value="performance">Performance</option>
          </select>
        </div>

        <div class="rtx-topbar-group">
          <button type="button" class="rtx-pill-btn rtx-master active" data-testid="rtx-toggle">RTX ON</button>
          <button type="button" class="rtx-pill-btn rtx-split" data-testid="split-toggle">SPLIT RTX</button>
          <div class="rtx-feature-group">
            <button type="button" class="rtx-chip active" data-rt-flag="rtShadows" title="Ray-Traced Shadows">Shadows</button>
            <button type="button" class="rtx-chip active" data-rt-flag="rtReflections" title="Ray-Traced Reflections">Refl</button>
            <button type="button" class="rtx-chip active" data-rt-flag="rtGI" title="Ray-Traced Global Illumination">RTGI</button>
            <button type="button" class="rtx-chip active" data-rt-flag="rtAO" title="Ray-Traced Ambient Occlusion">RTAO</button>
            <button type="button" class="rtx-chip active" data-rt-flag="volumetricBloom" title="Volumetric Bloom">Bloom</button>
          </div>
        </div>

        <div class="rtx-topbar-group">
          <div class="rtx-telemetry" data-testid="rtx-telemetry">
            <span class="rtx-stat"><span class="rtx-stat-val fps-good" data-tel="fps">60</span><span class="rtx-stat-label">FPS</span></span>
            <span class="rtx-stat"><span class="rtx-stat-val" data-tel="ms">16.6</span><span class="rtx-stat-label">ms</span></span>
            <span class="rtx-stat"><span class="rtx-stat-val" data-tel="rays">0 MR/s</span></span>
            <span class="rtx-stat"><span class="rtx-stat-val" data-tel="lights">0</span><span class="rtx-stat-label">RT Lights</span></span>
          </div>
          <button type="button" class="rtx-pill-btn" data-testid="cam-mode-btn" title="Toggle Isometric / 3D Orbit Camera">ISO</button>
          <button type="button" class="rtx-pill-btn active" data-testid="music-btn" title="Toggle Industrial March Soundtrack">♪ Music</button>
          <button type="button" class="rtx-pill-btn active" data-testid="sfx-btn" title="Toggle Combat SFX & EVA">SFX</button>
          <button type="button" class="rtx-pill-btn hidden" data-testid="sidebar-toggle-btn" title="Toggle Command Sidebar">Sidebar</button>
        </div>
      </header>

      <!-- Split-Screen RTX Comparator -->
      <div class="rtx-split-overlay hidden" data-testid="split-overlay">
        <div class="rtx-split-divider" style="left: 50%">
          <div class="rtx-split-badge left">◀ RTX OFF • CLASSIC 2000</div>
          <div class="rtx-split-badge right">4K RAY TRACING • RTX ON ▶</div>
          <div class="rtx-split-handle" data-testid="split-handle" title="Drag to compare RTX OFF vs RTX ON">◀|▶</div>
        </div>
      </div>

      <!-- EVA Tactical Notification Strip -->
      <div class="ra2-eva-ticker hidden" data-testid="eva-ticker"></div>

      <!-- Title / Main Menu Overlay (over live 4K RTX battlefield) -->
      <section class="ra2-menu-overlay" data-testid="menu-overlay">
        <div class="ra2-menu-card">
          <div class="ra2-menu-kicker">● LIVE 4K RAY-TRACED BATTLEFIELD ●</div>
          <h1 class="ra2-menu-title">RED ALERT 2: <span class="rtx-accent">RTX</span></h1>
          <p class="ra2-menu-subtitle">4K Real-Time Ray-Traced Remake • 100% Designed From Scratch</p>

          <div class="ra2-menu-actions">
            <button type="button" class="ra2-btn-hero" data-testid="btn-launch-showcase">
              <span>LAUNCH 4K RTX SHOWCASE</span>
              <span class="ra2-btn-sub">Instant Live Cinematic Battle • Prism Beams • Tesla Arcs • Water Reflections</span>
            </button>

            <div class="ra2-menu-factions">
              <button type="button" class="ra2-btn-faction allies" data-testid="btn-skirmish-allies">
                ${crestSvg('allies')}
                <div>
                  <div class="ra2-btn-faction-title">SKIRMISH — ALLIES</div>
                  <div class="ra2-btn-faction-desc">Blue / Prism Tech • Grizzly, Prism Tank, Harrier &amp; Chronosphere</div>
                </div>
              </button>
              <button type="button" class="ra2-btn-faction soviet" data-testid="btn-skirmish-soviet">
                ${crestSvg('soviet')}
                <div>
                  <div class="ra2-btn-faction-title">SKIRMISH — SOVIETS</div>
                  <div class="ra2-btn-faction-desc">Crimson / Tesla &amp; Apocalypse • Rhino, Kirov Airship &amp; Nuke Silo</div>
                </div>
              </button>
            </div>
          </div>

          <div class="ra2-menu-controls">
            <span><span class="ra2-kbd">LMB</span> Select / Box Drag</span>
            <span><span class="ra2-kbd">RMB</span> Move / Attack</span>
            <span><span class="ra2-kbd">WASD</span> Pan Camera</span>
            <span><span class="ra2-kbd">Wheel</span> Zoom</span>
            <span><span class="ra2-kbd">Q / E</span> Rotate</span>
            <span><span class="ra2-kbd">R</span> Toggle RTX</span>
            <span><span class="ra2-kbd">V</span> Split RTX</span>
          </div>
        </div>
      </section>

      <!-- Showcase Floating Control Dock -->
      <div class="ra2-showcase-dock hidden" data-testid="showcase-dock">
        <div class="ra2-showcase-tally">
          <span class="tally-allies">ALLIES: <strong data-tally="allies">0</strong></span>
          <span class="tally-soviet">SOVIETS: <strong data-tally="soviet">0</strong></span>
        </div>
        <button type="button" class="rtx-pill-btn" data-action="showcase-sidebar">Command HUD</button>
        <button type="button" class="rtx-pill-btn" data-action="quick-allies">Play Allies</button>
        <button type="button" class="rtx-pill-btn" data-action="quick-soviet">Play Soviets</button>
      </div>

      <!-- Classic Right-Hand RA2 Command Sidebar -->
      <aside class="ra2-sidebar hidden" data-testid="command-sidebar">
        <div class="sb-header">
          <div class="sb-faction-badge">
            <div class="sb-faction-crest" data-el="faction-crest"></div>
            <div>
              <div class="sb-faction-name" data-el="faction-name">ALLIED FORCES</div>
              <div class="sb-faction-sub" data-el="faction-sub">BATTLE CONTROL</div>
            </div>
          </div>
          <div class="sb-credits-box" data-testid="credits-display" title="War Credits">
            <span class="sb-credits-symbol">$</span>
            <span class="sb-credits-val" data-el="credits-val">0</span>
          </div>
        </div>

        <div class="sb-radar-wrap">
          <div class="sb-radar-frame" data-testid="minimap-frame" title="Click or drag to pan tactical camera">
            <canvas class="sb-radar-canvas" data-testid="minimap-canvas" width="320" height="200"></canvas>
            <div class="sb-radar-label">TACTICAL RADAR</div>
          </div>
        </div>

        <div class="sb-cmd-strip">
          <button type="button" class="sb-cmd-btn repair" data-testid="btn-repair" title="Toggle Structure Repair Mode">🔧 Repair</button>
          <button type="button" class="sb-cmd-btn sell" data-testid="btn-sell" title="Toggle Structure Sell Mode">$ Sell</button>
          <button type="button" class="sb-cmd-btn deploy" data-testid="btn-deploy" title="Deploy Selected Units (e.g. GI)">⛨ Deploy</button>
        </div>

        <div class="sb-superweapon-area" data-el="sw-area"></div>

        <div class="sb-build-body">
          <div class="sb-power-col" data-testid="power-bar" title="Base Power Grid (Generated / Consumed MW)">
            <div class="sb-power-icon">⚡</div>
            <div class="sb-power-track">
              <div class="sb-power-fill" data-el="power-fill"></div>
              <div class="sb-power-marker" data-el="power-marker" style="bottom: 50%"></div>
            </div>
            <div class="sb-power-text" data-el="power-text">0/0<br/>MW</div>
          </div>

          <div class="sb-build-panel">
            <div class="sb-tabs" role="tablist">
              ${BUILD_CATEGORIES.map(
                (c) => `
                <button type="button" class="sb-tab${c.id === 'structures' ? ' active' : ''}" data-cat="${c.id}" data-testid="tab-${c.id}">
                  <span>${c.icon}</span>
                  <span>${c.label}</span>
                  <span class="sb-tab-dot"></span>
                </button>`
              ).join('')}
            </div>
            <div class="sb-cameo-grid" data-testid="cameo-grid"></div>
          </div>
        </div>

        <div class="sb-inspector" data-testid="unit-inspector">
          <div class="sb-insp-empty">NO UNIT SELECTED<br/>Click or drag on battlefield</div>
        </div>
      </aside>

      <!-- Rich Cameo Hover Tooltip -->
      <div class="ra2-tooltip hidden" data-el="tooltip"></div>

      <!-- Victory / Defeat Overlay -->
      <div class="ra2-endgame-overlay hidden" data-testid="endgame-overlay">
        <div class="ra2-endgame-card" data-el="endgame-card">
          <h2 class="ra2-endgame-title" data-el="endgame-title">MISSION ACCOMPLISHED</h2>
          <p class="ra2-endgame-sub" data-el="endgame-sub">All hostile command structures neutralized.</p>
          <div class="ra2-endgame-stats">
            <div class="ra2-end-stat">
              <div class="ra2-end-stat-val" data-el="end-built">0</div>
              <div class="ra2-end-stat-lbl">Units Built</div>
            </div>
            <div class="ra2-end-stat">
              <div class="ra2-end-stat-val" data-el="end-lost">0</div>
              <div class="ra2-end-stat-lbl">Units Lost</div>
            </div>
            <div class="ra2-end-stat">
              <div class="ra2-end-stat-val" data-el="end-time">00:00</div>
              <div class="ra2-end-stat-lbl">Duration</div>
            </div>
          </div>
          <div class="ra2-endgame-actions">
            <button type="button" class="ra2-end-btn" data-testid="btn-play-again">Play Again</button>
            <button type="button" class="ra2-end-btn secondary" data-testid="btn-switch-showcase">Switch to RTX Showcase</button>
          </div>
        </div>
      </div>
    `;

    root.innerHTML = '';
    root.appendChild(hud);

    this.cacheElements(hud);
    this.bindEvents(hud);

    window.addEventListener('pointermove', this.boundPointerMove);
    window.addEventListener('pointerup', this.boundPointerUp);
  }

  private cacheElements(hud: HTMLElement): void {
    this.topbarEl = hud.querySelector('.rtx-topbar')!;
    this.backendPillEl = hud.querySelector('[data-testid="backend-pill"]')!;
    this.resSelectEl = hud.querySelector('[data-testid="resolution-select"]')!;
    this.qualitySelectEl = hud.querySelector('[data-testid="quality-select"]')!;
    this.rtxMasterBtn = hud.querySelector('[data-testid="rtx-toggle"]')!;
    this.splitToggleBtn = hud.querySelector('[data-testid="split-toggle"]')!;
    this.chipShadows = hud.querySelector('[data-rt-flag="rtShadows"]')!;
    this.chipReflections = hud.querySelector('[data-rt-flag="rtReflections"]')!;
    this.chipGI = hud.querySelector('[data-rt-flag="rtGI"]')!;
    this.chipAO = hud.querySelector('[data-rt-flag="rtAO"]')!;
    this.chipBloom = hud.querySelector('[data-rt-flag="volumetricBloom"]')!;
    this.fpsValEl = hud.querySelector('[data-tel="fps"]')!;
    this.msValEl = hud.querySelector('[data-tel="ms"]')!;
    this.raysValEl = hud.querySelector('[data-tel="rays"]')!;
    this.lightsValEl = hud.querySelector('[data-tel="lights"]')!;
    this.camModeBtn = hud.querySelector('[data-testid="cam-mode-btn"]')!;
    this.musicBtn = hud.querySelector('[data-testid="music-btn"]')!;
    this.sfxBtn = hud.querySelector('[data-testid="sfx-btn"]')!;
    this.sidebarToggleBtn = hud.querySelector('[data-testid="sidebar-toggle-btn"]')!;

    this.splitOverlayEl = hud.querySelector('[data-testid="split-overlay"]')!;
    this.splitDividerEl = hud.querySelector('.rtx-split-divider')!;
    this.splitHandleEl = hud.querySelector('[data-testid="split-handle"]')!;

    this.menuOverlayEl = hud.querySelector('[data-testid="menu-overlay"]')!;
    this.endgameOverlayEl = hud.querySelector('[data-testid="endgame-overlay"]')!;
    this.endgameCardEl = hud.querySelector('[data-el="endgame-card"]')!;
    this.endgameTitleEl = hud.querySelector('[data-el="endgame-title"]')!;
    this.endgameSubEl = hud.querySelector('[data-el="endgame-sub"]')!;
    this.endgameBuiltEl = hud.querySelector('[data-el="end-built"]')!;
    this.endgameLostEl = hud.querySelector('[data-el="end-lost"]')!;
    this.endgameTimeEl = hud.querySelector('[data-el="end-time"]')!;

    this.showcaseDockEl = hud.querySelector('[data-testid="showcase-dock"]')!;
    this.tallyAlliesEl = hud.querySelector('[data-tally="allies"]')!;
    this.tallySovietEl = hud.querySelector('[data-tally="soviet"]')!;
    this.evaTickerEl = hud.querySelector('[data-testid="eva-ticker"]')!;

    this.sidebarEl = hud.querySelector('[data-testid="command-sidebar"]')!;
    this.factionCrestEl = hud.querySelector('[data-el="faction-crest"]')!;
    this.factionNameEl = hud.querySelector('[data-el="faction-name"]')!;
    this.factionSubEl = hud.querySelector('[data-el="faction-sub"]')!;
    this.creditsValEl = hud.querySelector('[data-el="credits-val"]')!;
    this.minimapCanvas = hud.querySelector('[data-testid="minimap-canvas"]')!;
    this.minimapCtx = this.minimapCanvas.getContext('2d');
    this.repairBtn = hud.querySelector('[data-testid="btn-repair"]')!;
    this.sellBtn = hud.querySelector('[data-testid="btn-sell"]')!;
    this.deployBtn = hud.querySelector('[data-testid="btn-deploy"]')!;
    this.swAreaEl = hud.querySelector('[data-el="sw-area"]')!;
    this.powerColEl = hud.querySelector('[data-testid="power-bar"]')!;
    this.powerFillEl = hud.querySelector('[data-el="power-fill"]')!;
    this.powerMarkerEl = hud.querySelector('[data-el="power-marker"]')!;
    this.powerTextEl = hud.querySelector('[data-el="power-text"]')!;
    this.cameoGridEl = hud.querySelector('[data-testid="cameo-grid"]')!;
    this.inspectorEl = hud.querySelector('[data-testid="unit-inspector"]')!;
    this.tooltipEl = hud.querySelector('[data-el="tooltip"]')!;

    for (const c of BUILD_CATEGORIES) {
      const btn = hud.querySelector<HTMLButtonElement>(`[data-cat="${c.id}"]`);
      if (btn) this.tabButtons.set(c.id, btn);
    }
  }

  private bindEvents(hud: HTMLElement): void {
    const cb = () => this.callbacks;

    // Topbar brand -> Main Menu
    hud.querySelector('[data-action="open-menu"]')?.addEventListener('click', () => {
      cb()?.onCommand({ type: 'setMode', mode: 'menu' });
    });

    // Resolution & Quality selects
    this.resSelectEl.addEventListener('change', () => {
      const preset = this.resSelectEl.value as ResolutionPreset;
      cb()?.onRTSettingsChange({ resolutionPreset: preset });
    });

    this.qualitySelectEl.addEventListener('change', () => {
      const qualityPreset = this.qualitySelectEl.value as QualityPreset;
      const presetMap: Record<QualityPreset, Partial<RTSettings>> = {
        ultra: {
          qualityPreset: 'ultra',
          maxBounces: 3,
          renderScale: 1.0,
          rtShadows: true,
          rtReflections: true,
          rtGI: true,
          rtAO: true,
          volumetricBloom: true,
        },
        high: {
          qualityPreset: 'high',
          maxBounces: 2,
          renderScale: 1.0,
          rtShadows: true,
          rtReflections: true,
          rtGI: true,
          rtAO: true,
          volumetricBloom: true,
        },
        performance: {
          qualityPreset: 'performance',
          maxBounces: 1,
          renderScale: 0.75,
          rtShadows: true,
          rtReflections: true,
          rtGI: false,
          rtAO: false,
          volumetricBloom: true,
        },
      };
      cb()?.onRTSettingsChange(presetMap[qualityPreset]);
    });

    // RTX Master toggle
    this.rtxMasterBtn.addEventListener('click', () => {
      const currentlyOn = this.rtxMasterBtn.classList.contains('active');
      cb()?.onRTSettingsChange({ rtxEnabled: !currentlyOn });
    });

    // Split-Screen RTX toggle
    this.splitToggleBtn.addEventListener('click', () => {
      const currentlyOn = this.splitToggleBtn.classList.contains('active');
      cb()?.onRTSettingsChange({ splitScreenEnabled: !currentlyOn });
    });

    // Feature chips
    const flagChips: Array<[HTMLButtonElement, keyof RTSettings]> = [
      [this.chipShadows, 'rtShadows'],
      [this.chipReflections, 'rtReflections'],
      [this.chipGI, 'rtGI'],
      [this.chipAO, 'rtAO'],
      [this.chipBloom, 'volumetricBloom'],
    ];
    for (const [chip, key] of flagChips) {
      chip.addEventListener('click', () => {
        const nextVal = !chip.classList.contains('active');
        cb()?.onRTSettingsChange({ [key]: nextVal } as Partial<RTSettings>);
      });
    }

    // Camera / Audio / Showcase Sidebar toggles
    this.camModeBtn.addEventListener('click', () => cb()?.onCameraModeToggle());

    this.musicBtn.addEventListener('click', () => {
      const enabled = cb()?.onToggleMusic();
      if (typeof enabled === 'boolean') {
        this.setAudioState(enabled, this.sfxEnabled);
      }
    });

    this.sfxBtn.addEventListener('click', () => {
      const enabled = cb()?.onToggleSfx();
      if (typeof enabled === 'boolean') {
        this.setAudioState(this.musicEnabled, enabled);
      }
    });

    this.sidebarToggleBtn.addEventListener('click', () => {
      this.showcaseSidebarVisible = !this.showcaseSidebarVisible;
      this.syncModeVisibility(this.lastMode ?? 'showcase');
    });

    // Split-screen handle drag
    const beginSplitDrag = (e: PointerEvent) => {
      e.preventDefault();
      e.stopPropagation();
      this.isDraggingSplit = true;
      this.updateSplitFromClientX(e.clientX);
    };
    this.splitDividerEl.addEventListener('pointerdown', beginSplitDrag);
    this.splitHandleEl.addEventListener('pointerdown', beginSplitDrag);

    // Main Menu buttons
    hud.querySelector('[data-testid="btn-launch-showcase"]')?.addEventListener('click', () => {
      this.showcaseSidebarVisible = false;
      cb()?.onCommand({ type: 'startShowcase' });
    });

    hud.querySelector('[data-testid="btn-skirmish-allies"]')?.addEventListener('click', () => {
      cb()?.onCommand({ type: 'startSkirmish', faction: 'allies' });
    });

    hud.querySelector('[data-testid="btn-skirmish-soviet"]')?.addEventListener('click', () => {
      cb()?.onCommand({ type: 'startSkirmish', faction: 'soviet' });
    });

    // Showcase dock quick buttons
    hud.querySelector('[data-action="showcase-sidebar"]')?.addEventListener('click', () => {
      this.showcaseSidebarVisible = !this.showcaseSidebarVisible;
      this.syncModeVisibility(this.lastMode ?? 'showcase');
    });
    hud.querySelector('[data-action="quick-allies"]')?.addEventListener('click', () => {
      cb()?.onCommand({ type: 'startSkirmish', faction: 'allies' });
    });
    hud.querySelector('[data-action="quick-soviet"]')?.addEventListener('click', () => {
      cb()?.onCommand({ type: 'startSkirmish', faction: 'soviet' });
    });

    // Sidebar Command Strip
    this.repairBtn.addEventListener('click', () => {
      const next: CursorMode = this.activeCursorMode === 'repair' ? 'default' : 'repair';
      this.setActiveCursorMode(next);
      cb()?.onCursorModeChange(next);
    });

    this.sellBtn.addEventListener('click', () => {
      const next: CursorMode = this.activeCursorMode === 'sell' ? 'default' : 'sell';
      this.setActiveCursorMode(next);
      cb()?.onCursorModeChange(next);
    });

    this.deployBtn.addEventListener('click', () => {
      if (!this.lastSnapshot || this.lastSnapshot.selectedIds.length === 0) return;
      cb()?.onCommand({ type: 'deploy', unitIds: [...this.lastSnapshot.selectedIds] });
    });

    // Sidebar Category Tabs
    for (const [cat, btn] of this.tabButtons.entries()) {
      btn.addEventListener('click', () => {
        if (this.activeCategory === cat) return;
        this.activeCategory = cat;
        for (const [c, b] of this.tabButtons.entries()) {
          b.classList.toggle('active', c === cat);
        }
        if (this.lastSnapshot) {
          this.rebuildCameoGrid(this.lastSnapshot.playerFaction);
          this.updateCameoStates(this.lastSnapshot);
        }
      });
    }

    // Minimap click & drag camera panning
    this.minimapCanvas.addEventListener('pointerdown', (e) => {
      e.preventDefault();
      this.isDraggingMinimap = true;
      this.panFromMinimapEvent(e);
    });

    // Endgame overlay buttons
    hud.querySelector('[data-testid="btn-play-again"]')?.addEventListener('click', () => {
      const faction = this.lastSnapshot?.playerFaction ?? 'allies';
      cb()?.onCommand({ type: 'startSkirmish', faction });
    });

    hud.querySelector('[data-testid="btn-switch-showcase"]')?.addEventListener('click', () => {
      this.showcaseSidebarVisible = false;
      cb()?.onCommand({ type: 'startShowcase' });
    });
  }

  private handleGlobalPointerMove(e: PointerEvent): void {
    if (this.isDraggingSplit) {
      this.updateSplitFromClientX(e.clientX);
    }
    if (this.isDraggingMinimap) {
      this.panFromMinimapEvent(e);
    }
  }

  private handleGlobalPointerUp(): void {
    this.isDraggingSplit = false;
    this.isDraggingMinimap = false;
  }

  private updateSplitFromClientX(clientX: number): void {
    const w = Math.max(1, window.innerWidth);
    const ratio = Math.max(0.05, Math.min(0.95, clientX / w));
    this.splitDividerEl.style.left = `${(ratio * 100).toFixed(2)}%`;
    this.callbacks?.onRTSettingsChange({ splitScreenX: ratio });
  }

  private panFromMinimapEvent(e: PointerEvent): void {
    if (!this.lastSnapshot) return;
    const rect = this.minimapCanvas.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;

    const u = Math.max(0, Math.min(1, (e.clientX - rect.left) / rect.width));
    const v = Math.max(0, Math.min(1, (e.clientY - rect.top) / rect.height));
    const map = this.lastSnapshot.map;
    const worldW = map.width * map.tileSize;
    const worldH = map.height * map.tileSize;

    const worldX = this.mapWorldOriginX + u * worldW;
    const worldZ = this.mapWorldOriginZ + v * worldH;
    this.callbacks?.onCameraFocus(worldX, worldZ);
  }

  // ==========================================================================
  // IHUD Interface Implementation
  // ==========================================================================

  public setAudioState(musicEnabled: boolean, sfxEnabled: boolean): void {
    this.musicEnabled = musicEnabled;
    this.sfxEnabled = sfxEnabled;
    if (this.musicBtn) {
      this.musicBtn.classList.toggle('active', musicEnabled);
      this.musicBtn.textContent = musicEnabled ? '♪ Music' : '♪ Muted';
    }
    if (this.sfxBtn) {
      this.sfxBtn.classList.toggle('active', sfxEnabled);
      this.sfxBtn.textContent = sfxEnabled ? 'SFX On' : 'SFX Off';
    }
  }

  public setActiveCursorMode(mode: CursorMode): void {
    this.activeCursorMode = mode;
    if (this.repairBtn) this.repairBtn.classList.toggle('active', mode === 'repair');
    if (this.sellBtn) this.sellBtn.classList.toggle('active', mode === 'sell');
    if (mode !== 'superweapon') {
      this.armedSuperweapon = null;
    }
  }

  public update(
    snapshot: SimulationSnapshot,
    telemetry: RendererTelemetry,
    rtSettings: RTSettings,
    camera: CameraState
  ): void {
    if (!this.container) return;
    this.lastSnapshot = snapshot;

    // Derive world-space origin once from map & building/spawn coordinates
    this.updateWorldOrigin(snapshot);

    // 1. Mode & Faction transitions
    if (snapshot.mode !== this.lastMode) {
      this.lastMode = snapshot.mode;
      this.displayedCredits = snapshot.players[snapshot.playerFaction].credits;
      this.prevLowPower = false;
      this.prevReadyPlacementKey = '';
      this.syncModeVisibility(snapshot.mode);
      if (snapshot.mode === 'skirmish') {
        this.showEvaTicker('BATTLE CONTROL ONLINE', false);
      } else if (snapshot.mode === 'showcase') {
        this.showEvaTicker('4K REAL-TIME RAY TRACING SHOWCASE ACTIVE', false);
      }
    }

    if (snapshot.tick <= 2) {
      this.displayedCredits = snapshot.players[snapshot.playerFaction].credits;
    }

    if (snapshot.playerFaction !== this.lastFaction) {
      this.lastFaction = snapshot.playerFaction;
      this.container.dataset.faction = snapshot.playerFaction;
      const palette = FACTION_PALETTES[snapshot.playerFaction];
      this.factionCrestEl.innerHTML = crestSvg(snapshot.playerFaction);
      this.factionNameEl.textContent = palette.name;
      this.factionSubEl.textContent =
        snapshot.playerFaction === 'allies' ? 'PRISM COMMAND' : 'TESLA COMMAND';
      this.displayedCredits = snapshot.players[snapshot.playerFaction].credits;
    }

    // 2. Topbar Telemetry & RTX controls
    this.updateTopbar(telemetry, rtSettings, camera);

    // 3. Split-screen comparator position
    this.splitOverlayEl.classList.toggle(
      'hidden',
      !rtSettings.splitScreenEnabled || snapshot.mode === 'menu'
    );
    if (rtSettings.splitScreenEnabled && !this.isDraggingSplit) {
      this.splitDividerEl.style.left = `${(rtSettings.splitScreenX * 100).toFixed(2)}%`;
    }

    // 4. Showcase tally
    if (snapshot.mode === 'showcase') {
      let alliesUnits = 0;
      let sovietUnits = 0;
      for (const u of snapshot.units) {
        if (u.faction === 'allies') alliesUnits++;
        else sovietUnits++;
      }
      this.tallyAlliesEl.textContent = String(alliesUnits);
      this.tallySovietEl.textContent = String(sovietUnits);
    }

    // 5. Classic Command Sidebar (active in skirmish or toggled on in showcase)
    const showSidebar =
      snapshot.mode === 'skirmish' || (snapshot.mode === 'showcase' && this.showcaseSidebarVisible);
    if (showSidebar) {
      this.updateSidebar(snapshot, camera);
    }

    // 6. Victory / Defeat banner
    this.updateEndgameOverlay(snapshot);
  }

  private syncModeVisibility(mode: GameMode): void {
    const isMenu = mode === 'menu';
    const isShowcase = mode === 'showcase';
    const showSidebar = mode === 'skirmish' || (isShowcase && this.showcaseSidebarVisible);

    this.menuOverlayEl.classList.toggle('hidden', !isMenu);
    this.sidebarEl.classList.toggle('hidden', !showSidebar);
    this.showcaseDockEl.classList.toggle('hidden', !isShowcase);
    this.sidebarToggleBtn.classList.toggle('hidden', !isShowcase);
    this.sidebarToggleBtn.classList.toggle('active', showSidebar);

    if (isMenu) {
      this.hideTooltip();
    }
  }

  private updateTopbar(
    telemetry: RendererTelemetry,
    rt: RTSettings,
    camera: CameraState
  ): void {
    const isWebGpu = telemetry.backend === 'webgpu';
    this.backendPillEl.dataset.backend = telemetry.backend;
    this.backendPillEl.textContent = isWebGpu ? 'WebGPU Ray Tracing' : 'WebGL2 RT';

    if (this.resSelectEl.value !== rt.resolutionPreset) {
      this.resSelectEl.value = rt.resolutionPreset;
    }
    if (this.qualitySelectEl.value !== rt.qualityPreset) {
      this.qualitySelectEl.value = rt.qualityPreset;
    }

    this.rtxMasterBtn.classList.toggle('active', rt.rtxEnabled);
    this.rtxMasterBtn.textContent = rt.rtxEnabled ? 'RTX ON' : 'RTX OFF';

    this.splitToggleBtn.classList.toggle('active', rt.splitScreenEnabled);

    this.chipShadows.classList.toggle('active', rt.rtShadows);
    this.chipReflections.classList.toggle('active', rt.rtReflections);
    this.chipGI.classList.toggle('active', rt.rtGI);
    this.chipAO.classList.toggle('active', rt.rtAO);
    this.chipBloom.classList.toggle('active', rt.volumetricBloom);

    const fps = Math.round(telemetry.fps);
    this.fpsValEl.textContent = String(fps);
    this.fpsValEl.className =
      fps >= 45 ? 'rtx-stat-val fps-good' : fps >= 25 ? 'rtx-stat-val fps-mid' : 'rtx-stat-val fps-low';
    this.msValEl.textContent = telemetry.frameTimeMs.toFixed(1);
    this.raysValEl.textContent = formatRaysPerSec(telemetry.rayCountEstimate, telemetry.fps);
    this.lightsValEl.textContent = String(telemetry.activeLights);

    this.camModeBtn.textContent = camera.mode === 'orbit' ? '3D ORBIT' : 'ISO';
    this.camModeBtn.classList.toggle('active', camera.mode === 'orbit');
  }

  private updateSidebar(snapshot: SimulationSnapshot, camera: CameraState): void {
    const player = snapshot.players[snapshot.playerFaction];

    // Animated rolling credits
    const diff = player.credits - this.displayedCredits;
    if (Math.abs(diff) < 4) {
      this.displayedCredits = player.credits;
    } else {
      this.displayedCredits += diff * 0.22;
    }
    this.creditsValEl.textContent = Math.round(this.displayedCredits).toLocaleString('en-US');

    // Power column bar
    this.updatePowerBar(player);

    // Superweapon widget
    this.updateSuperweapons(player);

    // Build grid (only rebuild DOM if faction or tab changed)
    if (
      this.lastBuiltFaction !== snapshot.playerFaction ||
      this.lastBuiltCategory !== this.activeCategory
    ) {
      this.rebuildCameoGrid(snapshot.playerFaction);
    }
    this.updateCameoStates(snapshot);

    // Tab indicator dots & EVA notifications
    this.updateTabIndicatorsAndAlerts(snapshot, player);

    // Minimap render
    this.renderMinimap(snapshot, camera);

    // Selected entity inspector
    this.updateInspector(snapshot);
  }

  private updatePowerBar(player: PlayerState): void {
    const gen = Math.round(player.powerGenerated);
    const con = Math.round(player.powerConsumed);
    const maxScale = Math.max(250, gen, con, 1) * 1.15;

    const genPct = Math.max(4, Math.min(100, (gen / maxScale) * 100));
    const conPct = Math.max(0, Math.min(98, (con / maxScale) * 100));

    this.powerFillEl.style.height = `${genPct.toFixed(1)}%`;
    this.powerMarkerEl.style.bottom = `${conPct.toFixed(1)}%`;
    this.powerTextEl.innerHTML = `${gen}<br/>/${con}`;

    const isLow = player.lowPower || con > gen;
    const isTight = !isLow && gen > 0 && gen - con < Math.max(40, gen * 0.2);

    this.powerColEl.classList.toggle('power-low', isLow);
    this.powerColEl.classList.toggle('power-tight', isTight);

    if (isLow && !this.prevLowPower && this.lastSnapshot?.mode === 'skirmish') {
      this.showEvaTicker('LOW POWER — DEFENSES & PRODUCTION REDUCED', true);
    }
    this.prevLowPower = isLow;
  }

  private updateSuperweapons(player: PlayerState): void {
    const activeSws = player.superweapons.filter((sw) => sw.buildingId !== null);

    // Remove buttons for destroyed superweapon buildings
    for (const [id, entry] of this.swBtnEls.entries()) {
      if (!activeSws.some((s) => s.id === id)) {
        entry.btn.remove();
        this.swBtnEls.delete(id);
      }
    }

    for (const sw of activeSws) {
      let entry = this.swBtnEls.get(sw.id);
      const def = SUPERWEAPONS[sw.id];

      if (!entry) {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'sb-sw-btn';
        btn.dataset.testid = `sw-btn-${sw.id}`;
        btn.innerHTML = `
          <div class="sb-sw-top">
            <span>☢ ${def.name}</span>
            <span data-el="sw-timer">00:00</span>
          </div>
          <div class="sb-sw-bar"><div class="sb-sw-fill" style="width: 0%"></div></div>
        `;
        btn.addEventListener('click', () => {
          if (!sw.ready) return;
          const nextArm = this.armedSuperweapon === sw.id ? null : sw.id;
          this.armedSuperweapon = nextArm;
          this.callbacks?.onSuperweaponArm(nextArm);
          this.setActiveCursorMode(nextArm ? 'superweapon' : 'default');
          if (nextArm) {
            this.showEvaTicker(`SELECT TARGET FOR ${def.name.toUpperCase()}`, true);
          }
        });
        this.swAreaEl.appendChild(btn);
        entry = {
          btn,
          timer: btn.querySelector('[data-el="sw-timer"]')!,
          fill: btn.querySelector('.sb-sw-fill')!,
        };
        this.swBtnEls.set(sw.id, entry);
      }

      const pct = sw.chargeTime > 0 ? Math.min(100, (sw.charge / sw.chargeTime) * 100) : 100;
      entry.fill.style.width = `${pct.toFixed(1)}%`;
      entry.btn.classList.toggle('ready', sw.ready);
      entry.btn.classList.toggle('armed', this.armedSuperweapon === sw.id);
      entry.timer.textContent = sw.ready
        ? this.armedSuperweapon === sw.id
          ? 'ARMED'
          : 'READY!'
        : formatTimeMMSS(sw.chargeTime - sw.charge);
    }
  }

  private rebuildCameoGrid(faction: Faction): void {
    this.lastBuiltFaction = faction;
    this.lastBuiltCategory = this.activeCategory;
    this.cameoGridEl.innerHTML = '';
    this.cameoEls.clear();

    const items = getBuildCategoryItems(faction, this.activeCategory);

    for (const def of items) {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'sb-cameo';
      btn.dataset.typeId = def.id;
      btn.dataset.testid = `cameo-${def.id}`;

      const iconUrl = this.getEntityIconUrl(def.id);

      btn.innerHTML = `
        <img class="sb-cameo-img" src="${iconUrl}" alt="${def.name}" draggable="false" />
        <div class="sb-cameo-progress"></div>
        <span class="sb-cameo-count">1</span>
        <span class="sb-cameo-cost">$${def.cost}</span>
        <span class="sb-cameo-ready">READY</span>
        <span class="sb-cameo-name">${def.shortName}</span>
      `;

      // Left-click: place if ready, else start building
      btn.addEventListener('click', () => {
        if (!this.lastSnapshot || btn.classList.contains('locked')) return;
        const player = this.lastSnapshot.players[this.lastSnapshot.playerFaction];
        const queue = player.buildQueues[def.category];
        const readyItem = queue.find((item) => item.typeId === def.id && item.readyToPlace);

        if (readyItem && isBuildingType(def.id)) {
          this.setActiveCursorMode('place');
          this.callbacks?.onBeginPlacement(def.id);
          return;
        }

        this.callbacks?.onCommand({
          type: 'startBuild',
          faction: this.lastSnapshot.playerFaction,
          typeId: def.id,
        });
      });

      // Right-click: cancel build
      btn.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        if (!this.lastSnapshot) return;
        this.callbacks?.onCommand({
          type: 'cancelBuild',
          faction: this.lastSnapshot.playerFaction,
          category: def.category,
          typeId: def.id,
        });
      });

      // Rich hover tooltip
      btn.addEventListener('mouseenter', (e) => {
        this.hoveredEntityId = def.id;
        this.showTooltip(def, e.clientY);
      });
      btn.addEventListener('mousemove', (e) => {
        if (this.hoveredEntityId === def.id) {
          this.positionTooltip(e.clientY);
        }
      });
      btn.addEventListener('mouseleave', () => {
        if (this.hoveredEntityId === def.id) {
          this.hoveredEntityId = null;
          this.hideTooltip();
        }
      });

      this.cameoGridEl.appendChild(btn);
      this.cameoEls.set(def.id, {
        btn,
        progress: btn.querySelector('.sb-cameo-progress')!,
        count: btn.querySelector('.sb-cameo-count')!,
        ready: btn.querySelector('.sb-cameo-ready')!,
      });
    }
  }

  private updateCameoStates(snapshot: SimulationSnapshot): void {
    const player = snapshot.players[snapshot.playerFaction];
    const ownedBuildingTypes = this.getOwnedBuildingTypes(snapshot, snapshot.playerFaction);
    const queue = player.buildQueues[this.activeCategory] ?? [];

    for (const [typeId, el] of this.cameoEls.entries()) {
      const unlocked = hasPrerequisites(typeId, ownedBuildingTypes);
      el.btn.classList.toggle('locked', !unlocked);

      const matching = queue.filter((q) => q.typeId === typeId);
      const readyItem = matching.find((q) => q.readyToPlace);
      const activeItem: ProductionItem | undefined =
        queue[0]?.typeId === typeId ? queue[0] : matching[0];

      el.btn.classList.toggle('ready-place', Boolean(readyItem));
      el.btn.classList.toggle('building', Boolean(activeItem && !readyItem));

      if (activeItem && !readyItem) {
        const pct = Math.max(0, Math.min(100, activeItem.progress * 100));
        el.progress.style.setProperty('--prog', `${pct.toFixed(1)}%`);
        el.count.textContent = matching.length > 1 ? `×${matching.length}` : `${Math.round(pct)}%`;
      }
    }
  }

  private updateTabIndicatorsAndAlerts(snapshot: SimulationSnapshot, player: PlayerState): void {
    let readyKey = '';
    for (const c of BUILD_CATEGORIES) {
      const tab = this.tabButtons.get(c.id);
      if (!tab) continue;
      const queue = player.buildQueues[c.id] ?? [];
      const hasReady = queue.some((q) => q.readyToPlace);
      const hasActive = queue.length > 0 && !hasReady;
      tab.classList.toggle('has-ready', hasReady);
      tab.classList.toggle('has-active', hasActive);
      if (hasReady) {
        readyKey += `${c.id}:${queue[0]?.typeId ?? ''};`;
      }
    }

    if (readyKey && readyKey !== this.prevReadyPlacementKey && snapshot.mode === 'skirmish') {
      this.showEvaTicker('CONSTRUCTION COMPLETE — CLICK CAMEO TO PLACE', false);
    }
    this.prevReadyPlacementKey = readyKey;
  }

  private getOwnedBuildingTypes(
    snapshot: SimulationSnapshot,
    faction: Faction
  ): Set<BuildingTypeId> {
    const owned = new Set<BuildingTypeId>();
    for (const b of snapshot.buildings) {
      if (b.faction === faction && b.hp > 0 && b.buildProgress >= 0.99) {
        owned.add(b.type);
      }
    }
    return owned;
  }

  private showTooltip(def: UnitDef | BuildingDef, clientY: number): void {
    if (!this.lastSnapshot) return;
    const owned = this.getOwnedBuildingTypes(this.lastSnapshot, this.lastSnapshot.playerFaction);
    const missing = def.prerequisites.filter((req) => !owned.has(req));

    const isBld = isBuildingType(def.id);
    const powerHtml = isBld
      ? `<div>Power: <strong>${(def as BuildingDef).power >= 0 ? '+' : ''}${(def as BuildingDef).power} MW</strong></div>`
      : `<div>Speed: <strong>${(def as UnitDef).speed.toFixed(1)}</strong></div>`;

    const weapon = def.weapon;
    const weaponHtml = weapon
      ? `<div>Damage: <strong>${weapon.damage}</strong></div><div>Range: <strong>${weapon.range.toFixed(1)}</strong></div>`
      : `<div>Role: <strong>Support / Eco</strong></div><div>HP: <strong>${def.maxHp}</strong></div>`;

    const prereqHtml =
      missing.length > 0
        ? `<div class="ra2-tt-prereq">Requires: ${missing.map((id) => BUILDINGS[id].name).join(', ')}</div>`
        : '';

    this.tooltipEl.innerHTML = `
      <div class="ra2-tt-header">
        <span class="ra2-tt-name">${def.name}</span>
        <span class="ra2-tt-cost">$${def.cost}</span>
      </div>
      <div class="ra2-tt-desc">${def.description}</div>
      <div class="ra2-tt-grid">
        <div>HP: <strong>${def.maxHp}</strong></div>
        <div>Build: <strong>${def.buildTime.toFixed(1)}s</strong></div>
        ${powerHtml}
        ${weaponHtml}
      </div>
      ${prereqHtml}
    `;

    this.tooltipEl.classList.remove('hidden');
    this.positionTooltip(clientY);
  }

  private positionTooltip(clientY: number): void {
    const sbRect = this.sidebarEl.getBoundingClientRect();
    const ttRect = this.tooltipEl.getBoundingClientRect();
    const left = Math.max(12, sbRect.left - ttRect.width - 12);
    const top = Math.max(64, Math.min(window.innerHeight - ttRect.height - 12, clientY - 40));
    this.tooltipEl.style.left = `${left}px`;
    this.tooltipEl.style.top = `${top}px`;
  }

  private hideTooltip(): void {
    this.tooltipEl.classList.add('hidden');
  }

  // ==========================================================================
  // Selected Entity Inspector
  // ==========================================================================

  private updateInspector(snapshot: SimulationSnapshot): void {
    const ids = snapshot.selectedIds;
    if (ids.length === 0) {
      if (this.lastInspectorKey !== 'empty') {
        this.lastInspectorKey = 'empty';
        this.inspectorEl.innerHTML = `
          <div class="sb-insp-empty">NO UNIT SELECTED<br/>LMB Select • Drag Box • RMB Order</div>
        `;
      }
      return;
    }

    const unitsById = new Map<number, UnitState>();
    for (const u of snapshot.units) unitsById.set(u.id, u);
    const bldsById = new Map<number, BuildingState>();
    for (const b of snapshot.buildings) bldsById.set(b.id, b);

    const firstId = ids[0];
    const unit = unitsById.get(firstId);
    const bld = bldsById.get(firstId);

    if (!unit && !bld) {
      if (this.lastInspectorKey !== 'empty') {
        this.lastInspectorKey = 'empty';
        this.inspectorEl.innerHTML = `<div class="sb-insp-empty">SELECTION LOST</div>`;
      }
      return;
    }

    const typeId: EntityTypeId = unit ? unit.type : bld!.type;
    const hp = Math.round(unit ? unit.hp : bld!.hp);
    const maxHp = Math.round(unit ? unit.maxHp : bld!.maxHp);
    const vet = unit ? unit.veterancy : 0;
    const cargo = unit ? Math.round(unit.cargo) : 0;
    const deployed = unit ? unit.deployed : false;
    const key = `${ids.length}:${firstId}:${typeId}:${hp}:${vet}:${cargo}:${deployed}`;
    if (key === this.lastInspectorKey) return;
    this.lastInspectorKey = key;

    const def = getEntityDef(typeId);
    const hpPct = maxHp > 0 ? Math.max(0, Math.min(100, (hp / maxHp) * 100)) : 0;
    const hpColor = hpPct > 55 ? 'var(--hud-green)' : hpPct > 25 ? 'var(--hud-amber)' : 'var(--hud-red)';
    const vetStars = vet === 2 ? '★★' : vet === 1 ? '★' : '';
    const iconUrl = this.getEntityIconUrl(typeId);

    const weapon =
      unit && unit.deployed && isUnitType(typeId) && UNITS[typeId].secondaryWeapon
        ? UNITS[typeId].secondaryWeapon
        : def.weapon;

    const statsParts: string[] = [`<span>HP <strong>${hp}/${maxHp}</strong></span>`];
    if (weapon) {
      statsParts.push(`<span>DMG <strong>${weapon.damage}</strong></span>`);
      statsParts.push(`<span>RNG <strong>${weapon.range.toFixed(0)}</strong></span>`);
    }
    if (unit && unit.maxCargo > 0) {
      statsParts.push(`<span>ORE <strong>${cargo}/${unit.maxCargo}</strong></span>`);
    } else if (bld && isBuildingType(typeId)) {
      const pw = BUILDINGS[typeId].power;
      statsParts.push(`<span>PWR <strong>${pw >= 0 ? '+' : ''}${pw}MW</strong></span>`);
    }
    if (ids.length > 1) {
      statsParts.push(`<span>SQUAD <strong>×${ids.length}</strong></span>`);
    }

    this.inspectorEl.innerHTML = `
      <div class="sb-insp-row">
        <img class="sb-insp-thumb" src="${iconUrl}" alt="${def.name}" />
        <div class="sb-insp-meta">
          <div class="sb-insp-title-row">
            <span class="sb-insp-name">${def.name}</span>
            <span class="sb-insp-vet">${vetStars}</span>
          </div>
          <div class="sb-insp-hp-track">
            <div class="sb-insp-hp-fill" style="width:${hpPct.toFixed(1)}%;background:${hpColor}"></div>
          </div>
          <div class="sb-insp-stats">${statsParts.join('')}</div>
        </div>
      </div>
    `;
  }

  // ==========================================================================
  // Interactive Tactical Radar Minimap
  // ==========================================================================

  private updateWorldOrigin(snapshot: SimulationSnapshot): void {
    const map = snapshot.map;
    const worldW = map.width * map.tileSize;
    const worldH = map.height * map.tileSize;

    // Infer whether world coordinates are centered [-W/2, W/2] or positive [0, W]
    const spA = map.spawnPoints.allies;
    const spS = map.spawnPoints.soviet;
    if (spA.x < 0 || spA.z < 0 || spS.x < 0 || spS.z < 0) {
      this.mapWorldOriginX = -worldW * 0.5;
      this.mapWorldOriginZ = -worldH * 0.5;
    } else if (snapshot.buildings.length > 0) {
      const b = snapshot.buildings[0];
      const expectedPositive = (b.tileX + b.footprint[0] * 0.5) * map.tileSize;
      const diffPos = Math.abs(b.position.x - expectedPositive);
      const diffCentered = Math.abs(b.position.x - (expectedPositive - worldW * 0.5));
      this.mapWorldOriginX = diffCentered < diffPos ? -worldW * 0.5 : 0;
      this.mapWorldOriginZ = diffCentered < diffPos ? -worldH * 0.5 : 0;
    } else {
      this.mapWorldOriginX = 0;
      this.mapWorldOriginZ = 0;
    }
  }

  private ensureMinimapTerrainCache(map: MapData): void {
    if (this.minimapTerrainCanvas && this.minimapTerrainMapId === map.id) return;

    const c = document.createElement('canvas');
    c.width = Math.max(1, map.width);
    c.height = Math.max(1, map.height);
    const ctx = c.getContext('2d');
    if (!ctx) return;

    const img = ctx.createImageData(c.width, c.height);
    const data = img.data;

    for (const cell of map.cells) {
      if (cell.x < 0 || cell.x >= c.width || cell.z < 0 || cell.z >= c.height) continue;
      const idx = (cell.z * c.width + cell.x) * 4;
      let [r, g, b] = BIOME_MINIMAP_COLORS[cell.biome] ?? [54, 92, 52];

      // Subtle elevation shading
      const shade = 0.88 + Math.max(-0.2, Math.min(0.25, cell.height * 0.08));
      r = Math.min(255, Math.round(r * shade));
      g = Math.min(255, Math.round(g * shade));
      b = Math.min(255, Math.round(b * shade));

      // Highlight golden ore and glowing gems
      if (cell.gemAmount > 0) {
        r = 160;
        g = 240;
        b = 255;
      } else if (cell.oreAmount > 0) {
        r = 235;
        g = 190;
        b = 58;
      }

      data[idx] = r;
      data[idx + 1] = g;
      data[idx + 2] = b;
      data[idx + 3] = 255;
    }

    ctx.putImageData(img, 0, 0);
    this.minimapTerrainCanvas = c;
    this.minimapTerrainMapId = map.id;
  }

  private renderMinimap(snapshot: SimulationSnapshot, camera: CameraState): void {
    const ctx = this.minimapCtx;
    if (!ctx) return;

    const map = snapshot.map;
    this.ensureMinimapTerrainCache(map);

    const cw = this.minimapCanvas.width;
    const ch = this.minimapCanvas.height;
    const worldW = Math.max(1, map.width * map.tileSize);
    const worldH = Math.max(1, map.height * map.tileSize);

    ctx.clearRect(0, 0, cw, ch);

    if (this.minimapTerrainCanvas) {
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(this.minimapTerrainCanvas, 0, 0, cw, ch);
    }

    // Subtle radar grid
    ctx.strokeStyle = 'rgba(110, 190, 255, 0.12)';
    ctx.lineWidth = 1;
    for (let i = 1; i < 4; i++) {
      const gx = (cw * i) / 4;
      const gy = (ch * i) / 4;
      ctx.beginPath();
      ctx.moveTo(gx, 0);
      ctx.lineTo(gx, ch);
      ctx.moveTo(0, gy);
      ctx.lineTo(cw, gy);
      ctx.stroke();
    }

    const toMiniX = (wx: number) => ((wx - this.mapWorldOriginX) / worldW) * cw;
    const toMiniY = (wz: number) => ((wz - this.mapWorldOriginZ) / worldH) * ch;

    const isCellVisible = (wx: number, wz: number): boolean => {
      if (snapshot.mode !== 'skirmish') return true;
      if (!snapshot.fogOfWar || snapshot.fogOfWar.length < map.width * map.height) return true;
      const tx = Math.floor((wx - this.mapWorldOriginX) / map.tileSize);
      const tz = Math.floor((wz - this.mapWorldOriginZ) / map.tileSize);
      if (tx < 0 || tx >= map.width || tz < 0 || tz >= map.height) return false;
      return snapshot.fogOfWar[tz * map.width + tx] >= 1;
    };

    // Buildings
    for (const b of snapshot.buildings) {
      if (b.faction !== snapshot.playerFaction && !isCellVisible(b.position.x, b.position.z)) {
        continue;
      }
      const px = toMiniX(b.position.x);
      const py = toMiniY(b.position.z);
      const bw = Math.max(5, (b.footprint[0] / map.width) * cw);
      const bh = Math.max(5, (b.footprint[1] / map.height) * ch);
      ctx.fillStyle = b.faction === 'allies' ? '#3d95ff' : '#ff3c3c';
      ctx.fillRect(px - bw * 0.5, py - bh * 0.5, bw, bh);
      ctx.strokeStyle = 'rgba(255,255,255,0.65)';
      ctx.lineWidth = 0.8;
      ctx.strokeRect(px - bw * 0.5, py - bh * 0.5, bw, bh);
    }

    // Units
    for (const u of snapshot.units) {
      if (u.faction !== snapshot.playerFaction && !isCellVisible(u.position.x, u.position.z)) {
        continue;
      }
      const px = toMiniX(u.position.x);
      const py = toMiniY(u.position.z);
      ctx.fillStyle = u.faction === 'allies' ? '#7ac0ff' : '#ff6b6b';
      const size = u.isAir ? 4.4 : 3.2;
      ctx.fillRect(px - size * 0.5, py - size * 0.5, size, size);
    }

    // Active explosions / beams blips
    for (const ex of snapshot.explosions) {
      const px = toMiniX(ex.position.x);
      const py = toMiniY(ex.position.z);
      ctx.strokeStyle = ex.kind === 'nuke' ? '#ffd447' : 'rgba(255, 224, 107, 0.8)';
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      ctx.arc(px, py, Math.max(3, (ex.radius / worldW) * cw), 0, Math.PI * 2);
      ctx.stroke();
    }

    // Camera frustum viewport rectangle
    const cx = toMiniX(camera.target.x);
    const cy = toMiniY(camera.target.z);
    const viewSpanWorld = Math.max(12, camera.distance * 1.15);
    const aspect = window.innerWidth / Math.max(1, window.innerHeight);
    const rectW = Math.min(cw, ((viewSpanWorld * aspect) / worldW) * cw);
    const rectH = Math.min(ch, (viewSpanWorld / worldH) * ch);

    ctx.strokeStyle = '#ffe06b';
    ctx.lineWidth = 1.5;
    ctx.strokeRect(cx - rectW * 0.5, cy - rectH * 0.5, rectW, rectH);
  }

  // ==========================================================================
  // Victory / Defeat Overlay & EVA Ticker
  // ==========================================================================

  private updateEndgameOverlay(snapshot: SimulationSnapshot): void {
    const show = snapshot.mode === 'skirmish' && snapshot.winner !== null;
    this.endgameOverlayEl.classList.toggle('hidden', !show);

    if (show && snapshot.winner !== this.prevWinner) {
      const isVictory = snapshot.winner === snapshot.playerFaction;
      const player = snapshot.players[snapshot.playerFaction];
      this.endgameCardEl.classList.toggle('defeat', !isVictory);
      this.endgameTitleEl.textContent = isVictory ? 'MISSION ACCOMPLISHED' : 'MISSION FAILED';
      this.endgameSubEl.textContent = isVictory
        ? `${FACTION_PALETTES[snapshot.playerFaction].name} achieved total tactical supremacy.`
        : 'All friendly command structures were destroyed.';
      this.endgameBuiltEl.textContent = String(player.unitsBuilt);
      this.endgameLostEl.textContent = String(player.unitsLost);
      this.endgameTimeEl.textContent = formatTimeMMSS(snapshot.time);
    }
    this.prevWinner = snapshot.winner;
  }

  private showEvaTicker(text: string, isAlert: boolean): void {
    this.evaTickerEl.textContent = text;
    this.evaTickerEl.classList.toggle('alert', isAlert);
    this.evaTickerEl.classList.remove('hidden');

    if (this.evaTickerTimeout !== null) {
      window.clearTimeout(this.evaTickerTimeout);
    }
    this.evaTickerTimeout = window.setTimeout(() => {
      this.evaTickerEl.classList.add('hidden');
      this.evaTickerTimeout = null;
    }, 3600);
  }

  // ==========================================================================
  // Procedural Cameo Icon Helper (uses src/assets renderEntityIcon + fallback)
  // ==========================================================================

  private getEntityIconUrl(id: EntityTypeId): string {
    const cached = this.iconCache.get(id);
    if (cached) return cached;

    let url = '';
    try {
      url = renderEntityIcon(id);
    } catch {
      url = '';
    }

    if (!url) {
      const def = getEntityDef(id);
      const pal = FACTION_PALETTES[def.faction];
      const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="128" height="96" viewBox="0 0 128 96">
        <defs>
          <linearGradient id="g" x1="0" y1="0" x2="1" y2="1">
            <stop offset="0%" stop-color="#1a2436"/>
            <stop offset="100%" stop-color="#090e18"/>
          </linearGradient>
        </defs>
        <rect width="128" height="96" fill="url(#g)"/>
        <polygon points="64,14 98,38 86,74 42,74 30,38" fill="${pal.hexPrimary}" opacity="0.85" stroke="${pal.hexAccent}" stroke-width="2.5"/>
        <text x="64" y="54" text-anchor="middle" fill="#ffffff" font-family="sans-serif" font-size="13" font-weight="800">${def.shortName}</text>
      </svg>`;
      url = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
    }

    this.iconCache.set(id, url);
    return url;
  }

  public dispose(): void {
    window.removeEventListener('pointermove', this.boundPointerMove);
    window.removeEventListener('pointerup', this.boundPointerUp);
    if (this.evaTickerTimeout !== null) {
      window.clearTimeout(this.evaTickerTimeout);
      this.evaTickerTimeout = null;
    }
    if (this.root) {
      this.root.innerHTML = '';
    }
    this.container = null;
    this.callbacks = null;
    this.cameoEls.clear();
    this.swBtnEls.clear();
    this.iconCache.clear();
  }
}
