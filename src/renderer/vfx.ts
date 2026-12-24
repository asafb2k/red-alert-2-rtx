// ============================================================================
// Red Alert 2: RTX — Tactical 2D/3D Projected VFX & RTS Command Overlay
// Renders razor-sharp selection rings, health bars, veterancy chevrons,
// construction scaffolding, Prism refraction flares, crackling Tesla filaments,
// projectile smoke trails, shockwave rings, build-placement grid, drag marquee,
// and RTX OFF/ON split-screen comparator callout badges.
// ============================================================================

import { BUILDINGS, FACTION_PALETTES, UNITS } from '../shared/catalog';
import type {
  BuildPlacementPreview,
  CursorMode,
  RTSettings,
  SelectionBox,
  SimulationSnapshot,
  Vec3,
} from '../shared/types';
import { RTSCamera, sampleTerrainHeight } from './camera';

interface SmokeParticle {
  x: number;
  y: number;
  z: number;
  vx: number;
  vy: number;
  vz: number;
  age: number;
  maxAge: number;
  size: number;
  color: string;
}

export class VFXOverlay {
  private ctx: CanvasRenderingContext2D | null = null;
  private width = 1;
  private height = 1;
  private dpr = 1;
  private particles: SmokeParticle[] = [];

  public init(overlayCanvas: HTMLCanvasElement): void {
    this.ctx = overlayCanvas.getContext('2d');
    this.resize(overlayCanvas);
  }

  public resize(overlayCanvas: HTMLCanvasElement): void {
    const rect = overlayCanvas.getBoundingClientRect();
    this.dpr = Math.min(window.devicePixelRatio || 1, 2);
    this.width = Math.max(1, Math.round(rect.width || window.innerWidth));
    this.height = Math.max(1, Math.round(rect.height || window.innerHeight));
    overlayCanvas.width = Math.round(this.width * this.dpr);
    overlayCanvas.height = Math.round(this.height * this.dpr);
  }

  public render(
    snapshot: SimulationSnapshot,
    camera: RTSCamera,
    settings: RTSettings,
    selectionBox: SelectionBox | null,
    buildPlacement: BuildPlacementPreview | null,
    cursorMode: CursorMode,
    dt: number
  ): void {
    const ctx = this.ctx;
    if (!ctx) return;

    ctx.save();
    ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    ctx.clearRect(0, 0, this.width, this.height);

    const selectedSet = new Set(snapshot.selectedIds);
    const map = snapshot.map;

    // 1. Update & draw rocket/explosion smoke puffs
    this.spawnAndUpdateParticles(snapshot, dt);
    this.drawParticles(ctx, camera);

    // 2. Build Placement Footprint Grid (perspective-projected emerald/crimson tiles)
    const activePlacement = buildPlacement ?? snapshot.buildPlacement;
    if (activePlacement) {
      this.drawBuildPlacementGrid(ctx, camera, snapshot, activePlacement);
    }

    // 3. Building Construction Scaffolding, Selection Brackets, Rally Points & Health Bars
    for (const b of snapshot.buildings) {
      if (b.hp <= 0) continue;
      const isSelected = selectedSet.has(b.id);
      const def = BUILDINGS[b.type];
      const pal = FACTION_PALETTES[b.faction];
      const footX = (b.footprint[0] || def.footprint[0]) * map.tileSize * 0.5;
      const footZ = (b.footprint[1] || def.footprint[1]) * map.tileSize * 0.5;

      // Construction scaffolding & glowing horizontal clip-plane cut-band!
      if (b.buildProgress < 0.995) {
        this.drawConstructionScaffold(ctx, camera, b.position, footX, footZ, b.buildProgress, pal.hexAccent);
      }

      if (isSelected) {
        this.drawBuildingSelection(ctx, camera, b.position, footX, footZ, pal.hexPrimary);
        if (b.rallyPoint) {
          this.drawRallyLine(ctx, camera, map, b.position, b.rallyPoint.x, b.rallyPoint.z, pal.hexAccent);
        }
      }

      const topH = b.type === 'prism_tower' || b.type === 'tesla_coil' ? 5.9 : 4.0;
      const topScreen = camera.projectToCanvas(
        { x: b.position.x, y: b.position.y + topH, z: b.position.z },
        this.width,
        this.height
      );
      if (topScreen.visible) {
        if (isSelected || b.hp < b.maxHp * 0.99 || b.buildProgress < 0.99) {
          const barW = Math.max(38, Math.min(72, (footX * 2 * 440) / Math.max(12, topScreen.ndcZ)));
          this.drawHealthBar(ctx, topScreen.x, topScreen.y - 8, barW, 5, b.hp / b.maxHp, pal.hexPrimary);
        }
        // Low-power lightning warning icon
        if (!b.powered && def.requiresPower) {
          const pulse = 0.55 + 0.45 * Math.sin(snapshot.time * 8);
          ctx.save();
          ctx.globalAlpha = pulse;
          ctx.fillStyle = '#ffbf24';
          ctx.strokeStyle = '#141414';
          ctx.lineWidth = 1.5;
          ctx.beginPath();
          const cx = topScreen.x;
          const cy = topScreen.y - 22;
          ctx.moveTo(cx + 2, cy - 8);
          ctx.lineTo(cx - 5, cy + 1);
          ctx.lineTo(cx, cy + 1);
          ctx.lineTo(cx - 3, cy + 9);
          ctx.lineTo(cx + 5, cy - 1);
          ctx.lineTo(cx, cy - 1);
          ctx.closePath();
          ctx.fill();
          ctx.stroke();
          ctx.restore();
        }
      }
    }

    // 4. Units: Selection Rings, Air Ground Reticles, Health Bars & Veterancy Chevrons
    for (const u of snapshot.units) {
      if (u.hp <= 0) continue;
      const isSelected = selectedSet.has(u.id);
      const def = UNITS[u.type];
      const pal = FACTION_PALETTES[u.faction];
      const gy = sampleTerrainHeight(map, u.position.x, u.position.z);
      const y = u.isAir ? Math.max(u.position.y, gy + u.altitude) : Math.max(u.position.y, gy);

      if (isSelected) {
        const ringR = Math.max(0.75, (def?.radius ?? 1.0) * 1.15);
        this.drawSelectionRing(ctx, camera, { x: u.position.x, y: gy + 0.08, z: u.position.z }, ringR, pal.hexPrimary, snapshot.time);
        if (u.isAir) {
          // Dotted vertical altitude tether from airship/jet to ground shadow ring
          const pAir = camera.projectToCanvas({ x: u.position.x, y, z: u.position.z }, this.width, this.height);
          const pGnd = camera.projectToCanvas({ x: u.position.x, y: gy + 0.1, z: u.position.z }, this.width, this.height);
          if (pAir.visible && pGnd.visible) {
            ctx.save();
            ctx.setLineDash([4, 4]);
            ctx.strokeStyle = 'rgba(140, 225, 255, 0.45)';
            ctx.lineWidth = 1.2;
            ctx.beginPath();
            ctx.moveTo(pAir.x, pAir.y);
            ctx.lineTo(pGnd.x, pGnd.y);
            ctx.stroke();
            ctx.restore();
          }
        }
      }

      const headY = y + (u.isAir ? 1.8 : (def?.radius ?? 1.0) * 1.45 + 0.55);
      const top = camera.projectToCanvas({ x: u.position.x, y: headY, z: u.position.z }, this.width, this.height);
      if (top.visible) {
        if (isSelected || u.hp < u.maxHp * 0.98) {
          const barW = Math.max(24, Math.min(48, ((def?.radius ?? 1.0) * 620) / Math.max(14, top.ndcZ)));
          this.drawHealthBar(ctx, top.x, top.y - 6, barW, 4, u.hp / u.maxHp, pal.hexPrimary);
        }
        if (u.veterancy === 1 || u.veterancy === 2) {
          this.drawVeterancy(ctx, top.x + 18, top.y - 8, u.veterancy);
        }
      }
    }

    // 5. Crisp 3D-Projected Combat VFX (Prism Flares, Tesla Arcs, Projectiles, Shockwaves)
    this.drawBeamAccents(ctx, camera, snapshot);
    this.drawProjectiles(ctx, camera, snapshot);
    this.drawExplosionShockwaves(ctx, camera, snapshot);

    // 6. Drag-Selection Marquee Box
    if (selectionBox && selectionBox.active) {
      this.drawSelectionMarquee(ctx, selectionBox);
    }

    // 7. Cursor Mode Tactical Indicator (subtle top-center badge when Sell/Repair/Superweapon armed)
    if (cursorMode === 'sell' || cursorMode === 'repair' || cursorMode === 'superweapon') {
      this.drawCursorModeBanner(ctx, cursorMode);
    }

    ctx.restore();
  }

  private spawnAndUpdateParticles(snapshot: SimulationSnapshot, dt: number): void {
    const clampedDt = Math.min(dt, 0.05);

    // Spawn rocket/shell smoke trails
    for (const p of snapshot.projectiles) {
      if ((p.weapon === 'rocket' || p.weapon === 'bomb' || p.weapon === 'nuke') && this.particles.length < 180) {
        this.particles.push({
          x: p.position.x + (Math.random() - 0.5) * 0.15,
          y: p.position.y + (Math.random() - 0.5) * 0.15,
          z: p.position.z + (Math.random() - 0.5) * 0.15,
          vx: (Math.random() - 0.5) * 0.5,
          vy: 0.7 + Math.random() * 0.6,
          vz: (Math.random() - 0.5) * 0.5,
          age: 0,
          maxAge: p.weapon === 'nuke' ? 0.9 : 0.45,
          size: p.weapon === 'nuke' ? 14 : 6,
          color: p.weapon === 'nuke' ? 'rgba(255, 220, 140, 0.65)' : 'rgba(215, 218, 224, 0.42)',
        });
      }
    }

    // Spawn rising smoke above active explosions
    for (const ex of snapshot.explosions) {
      if (ex.age < ex.duration * 0.5 && this.particles.length < 200 && Math.random() < 0.45) {
        this.particles.push({
          x: ex.position.x + (Math.random() - 0.5) * ex.radius,
          y: ex.position.y + 0.6,
          z: ex.position.z + (Math.random() - 0.5) * ex.radius,
          vx: (Math.random() - 0.5) * 1.4,
          vy: 2.2 + Math.random() * 2.0,
          vz: (Math.random() - 0.5) * 1.4,
          age: 0,
          maxAge: 0.85,
          size: ex.kind === 'nuke' ? 24 : 11,
          color: ex.kind === 'tesla' || ex.kind === 'chrono'
            ? 'rgba(110, 225, 255, 0.45)'
            : 'rgba(65, 60, 56, 0.48)',
        });
      }
    }

    // Update particles
    for (let i = this.particles.length - 1; i >= 0; i--) {
      const pt = this.particles[i];
      pt.age += clampedDt;
      if (pt.age >= pt.maxAge) {
        this.particles.splice(i, 1);
        continue;
      }
      pt.x += pt.vx * clampedDt;
      pt.y += pt.vy * clampedDt;
      pt.z += pt.vz * clampedDt;
    }
  }

  private drawParticles(ctx: CanvasRenderingContext2D, camera: RTSCamera): void {
    for (const pt of this.particles) {
      const p = camera.projectToCanvas({ x: pt.x, y: pt.y, z: pt.z }, this.width, this.height);
      if (!p.visible) continue;
      const life = 1 - pt.age / pt.maxAge;
      const r = (pt.size * (1.2 - life * 0.5) * 32) / Math.max(14, p.ndcZ);
      ctx.save();
      ctx.globalAlpha = life * 0.7;
      ctx.fillStyle = pt.color;
      ctx.beginPath();
      ctx.arc(p.x, p.y, Math.max(1.5, r), 0, Math.PI * 2);
      ctx.fill();
      ctx.restore();
    }
  }

  private drawBeamAccents(ctx: CanvasRenderingContext2D, camera: RTSCamera, snapshot: SimulationSnapshot): void {
    ctx.save();
    ctx.globalCompositeOperation = 'lighter';

    for (const beam of snapshot.beams) {
      const progress = Math.min(1, beam.age / Math.max(0.05, beam.duration));
      const fade = Math.max(0, 1 - progress * progress);
      if (fade <= 0.02 || beam.points.length < 2) continue;

      const r = Math.round(beam.color[0] * 255);
      const g = Math.round(beam.color[1] * 255);
      const b = Math.round(beam.color[2] * 255);

      for (let i = 0; i < beam.points.length - 1; i++) {
        const p0 = camera.projectToCanvas(beam.points[i], this.width, this.height);
        const p1 = camera.projectToCanvas(beam.points[i + 1], this.width, this.height);
        if (!p0.visible && !p1.visible) continue;

        if (beam.weapon === 'tesla' || beam.weapon === 'lightning') {
          // Multi-segment jagged electric Tesla plasma filaments
          const segs = 9;
          ctx.beginPath();
          ctx.moveTo(p0.x, p0.y);
          for (let s = 1; s < segs; s++) {
            const t = s / segs;
            const env = Math.sin(t * Math.PI);
            const jitter = (Math.sin(snapshot.time * 58 + s * 7.3 + beam.id) * 14 + (Math.random() - 0.5) * 10) * env;
            const dx = p1.x - p0.x;
            const dy = p1.y - p0.y;
            const len = Math.hypot(dx, dy) || 1;
            const nx = -dy / len;
            const ny = dx / len;
            ctx.lineTo(p0.x + dx * t + nx * jitter, p0.y + dy * t + ny * jitter);
          }
          ctx.lineTo(p1.x, p1.y);
          ctx.strokeStyle = `rgba(${r}, ${g}, ${b}, ${(0.75 * fade).toFixed(3)})`;
          ctx.lineWidth = Math.max(2.5, beam.width * 7.5);
          ctx.stroke();

          ctx.strokeStyle = `rgba(235, 252, 255, ${(0.95 * fade).toFixed(3)})`;
          ctx.lineWidth = Math.max(1.2, beam.width * 2.8);
          ctx.stroke();
        } else {
          // Prismatic laser beam + starburst refraction nodes!
          ctx.strokeStyle = `rgba(${r}, ${g}, ${b}, ${(0.55 * fade).toFixed(3)})`;
          ctx.lineWidth = Math.max(5.0, beam.width * 12);
          ctx.beginPath();
          ctx.moveTo(p0.x, p0.y);
          ctx.lineTo(p1.x, p1.y);
          ctx.stroke();

          ctx.strokeStyle = `rgba(255, 254, 240, ${(0.98 * fade).toFixed(3)})`;
          ctx.lineWidth = Math.max(1.8, beam.width * 3.8);
          ctx.beginPath();
          ctx.moveTo(p0.x, p0.y);
          ctx.lineTo(p1.x, p1.y);
          ctx.stroke();

          // Lens flare burst at refraction endpoint
          const grad = ctx.createRadialGradient(p1.x, p1.y, 1, p1.x, p1.y, 24 * fade + 6);
          grad.addColorStop(0, `rgba(255, 255, 245, ${(0.95 * fade).toFixed(3)})`);
          grad.addColorStop(0.35, `rgba(${r}, ${g}, ${b}, ${(0.55 * fade).toFixed(3)})`);
          grad.addColorStop(1, 'rgba(0,0,0,0)');
          ctx.fillStyle = grad;
          ctx.beginPath();
          ctx.arc(p1.x, p1.y, 24 * fade + 6, 0, Math.PI * 2);
          ctx.fill();
        }
      }
    }
    ctx.restore();
  }

  private drawProjectiles(ctx: CanvasRenderingContext2D, camera: RTSCamera, snapshot: SimulationSnapshot): void {
    ctx.save();
    for (const p of snapshot.projectiles) {
      const sp = camera.projectToCanvas(p.position, this.width, this.height);
      if (!sp.visible) continue;

      const tailPos: Vec3 = {
        x: p.position.x - p.velocity.x * 0.06,
        y: p.position.y - p.velocity.y * 0.06,
        z: p.position.z - p.velocity.z * 0.06,
      };
      const st = camera.projectToCanvas(tailPos, this.width, this.height);

      ctx.strokeStyle =
        p.weapon === 'rocket'
          ? 'rgba(255, 165, 60, 0.92)'
          : p.weapon === 'nuke'
            ? 'rgba(130, 255, 110, 0.95)'
            : 'rgba(255, 232, 150, 0.88)';
      ctx.lineWidth = p.weapon === 'bullet' ? 1.5 : p.weapon === 'nuke' ? 5 : 2.6;
      ctx.beginPath();
      ctx.moveTo(st.x, st.y);
      ctx.lineTo(sp.x, sp.y);
      ctx.stroke();

      // Kirov falling bomb ground reticle
      if (p.weapon === 'bomb' || p.weapon === 'nuke') {
        const tgt = camera.projectToCanvas(p.targetPos, this.width, this.height);
        if (tgt.visible) {
          ctx.strokeStyle = p.weapon === 'nuke' ? 'rgba(255, 65, 50, 0.85)' : 'rgba(255, 140, 40, 0.55)';
          ctx.lineWidth = p.weapon === 'nuke' ? 2.4 : 1.4;
          const rad = p.weapon === 'nuke' ? 38 : 14;
          ctx.beginPath();
          ctx.ellipse(tgt.x, tgt.y, rad, rad * 0.58, 0, 0, Math.PI * 2);
          ctx.stroke();
        }
      }
    }
    ctx.restore();
  }

  private drawExplosionShockwaves(ctx: CanvasRenderingContext2D, camera: RTSCamera, snapshot: SimulationSnapshot): void {
    ctx.save();
    ctx.globalCompositeOperation = 'lighter';

    for (const ex of snapshot.explosions) {
      const progress = Math.min(1, ex.age / Math.max(0.05, ex.duration));
      const fade = Math.max(0, 1 - progress);
      const center = camera.projectToCanvas(
        { x: ex.position.x, y: ex.position.y + 0.3, z: ex.position.z },
        this.width,
        this.height
      );
      if (!center.visible) continue;

      const r = Math.round(ex.color[0] * 255);
      const g = Math.round(ex.color[1] * 255);
      const b = Math.round(ex.color[2] * 255);
      const screenRad = ((ex.maxRadius * (0.25 + progress * 1.15)) * 460) / Math.max(12, center.ndcZ);

      // Expanding perspective shockwave ring
      ctx.strokeStyle = `rgba(${r}, ${g}, ${b}, ${(fade * 0.8).toFixed(3)})`;
      ctx.lineWidth = ex.kind === 'nuke' ? 4.5 : 2.2;
      ctx.beginPath();
      ctx.ellipse(center.x, center.y, screenRad, screenRad * 0.56, 0, 0, Math.PI * 2);
      ctx.stroke();

      // White-hot HDR flash core during initial detonation
      if (progress < 0.45) {
        const coreAlpha = (1 - progress / 0.45) * 0.9;
        const coreR = Math.max(6, screenRad * 0.52);
        const grad = ctx.createRadialGradient(center.x, center.y, 1, center.x, center.y, coreR);
        grad.addColorStop(0, `rgba(255, 255, 240, ${coreAlpha.toFixed(3)})`);
        grad.addColorStop(0.45, `rgba(${r}, ${g}, ${b}, ${(coreAlpha * 0.65).toFixed(3)})`);
        grad.addColorStop(1, 'rgba(0,0,0,0)');
        ctx.fillStyle = grad;
        ctx.beginPath();
        ctx.arc(center.x, center.y, coreR, 0, Math.PI * 2);
        ctx.fill();
      }
    }
    ctx.restore();
  }

  private drawSelectionRing(
    ctx: CanvasRenderingContext2D,
    camera: RTSCamera,
    center: Vec3,
    radius: number,
    color: string,
    time: number
  ): void {
    const segs = 20;
    const pulse = 1 + 0.04 * Math.sin(time * 6);
    ctx.save();
    ctx.beginPath();
    let started = false;
    for (let i = 0; i <= segs; i++) {
      const a = (i / segs) * Math.PI * 2;
      const p = camera.projectToCanvas(
        {
          x: center.x + Math.cos(a) * radius * pulse,
          y: center.y,
          z: center.z + Math.sin(a) * radius * pulse,
        },
        this.width,
        this.height
      );
      if (!p.visible) continue;
      if (!started) {
        ctx.moveTo(p.x, p.y);
        started = true;
      } else {
        ctx.lineTo(p.x, p.y);
      }
    }
    ctx.strokeStyle = '#38ff7a';
    ctx.lineWidth = 2.0;
    ctx.shadowColor = color;
    ctx.shadowBlur = 6;
    ctx.stroke();
    ctx.restore();
  }

  private drawBuildingSelection(
    ctx: CanvasRenderingContext2D,
    camera: RTSCamera,
    pos: Vec3,
    hx: number,
    hz: number,
    color: string
  ): void {
    const pad = 0.25;
    const corners: Vec3[] = [
      { x: pos.x - hx - pad, y: pos.y + 0.12, z: pos.z - hz - pad },
      { x: pos.x + hx + pad, y: pos.y + 0.12, z: pos.z - hz - pad },
      { x: pos.x + hx + pad, y: pos.y + 0.12, z: pos.z + hz + pad },
      { x: pos.x - hx - pad, y: pos.y + 0.12, z: pos.z + hz + pad },
    ];
    const pts = corners.map((c) => camera.projectToCanvas(c, this.width, this.height));
    if (pts.some((p) => !p.visible)) return;

    ctx.save();
    ctx.strokeStyle = '#38ff7a';
    ctx.lineWidth = 2.2;
    ctx.shadowColor = color;
    ctx.shadowBlur = 8;
    ctx.beginPath();
    ctx.moveTo(pts[0].x, pts[0].y);
    ctx.lineTo(pts[1].x, pts[1].y);
    ctx.lineTo(pts[2].x, pts[2].y);
    ctx.lineTo(pts[3].x, pts[3].y);
    ctx.closePath();
    ctx.stroke();
    ctx.restore();
  }

  private drawConstructionScaffold(
    ctx: CanvasRenderingContext2D,
    camera: RTSCamera,
    pos: Vec3,
    hx: number,
    hz: number,
    progress: number,
    accentHex: string
  ): void {
    const fullH = 3.6;
    const cutY = pos.y + fullH * progress;
    const topY = pos.y + fullH;

    const baseCorners: Vec3[] = [
      { x: pos.x - hx, y: pos.y + 0.05, z: pos.z - hz },
      { x: pos.x + hx, y: pos.y + 0.05, z: pos.z - hz },
      { x: pos.x + hx, y: pos.y + 0.05, z: pos.z + hz },
      { x: pos.x - hx, y: pos.y + 0.05, z: pos.z + hz },
    ];
    const cutCorners = baseCorners.map((c) => ({ x: c.x, y: cutY, z: c.z }));
    const topCorners = baseCorners.map((c) => ({ x: c.x, y: topY, z: c.z }));

    const pBase = baseCorners.map((c) => camera.projectToCanvas(c, this.width, this.height));
    const pCut = cutCorners.map((c) => camera.projectToCanvas(c, this.width, this.height));
    const pTop = topCorners.map((c) => camera.projectToCanvas(c, this.width, this.height));

    ctx.save();
    // Scaffolding steel frame
    ctx.strokeStyle = 'rgba(255, 200, 60, 0.55)';
    ctx.lineWidth = 1.3;
    ctx.setLineDash([4, 3]);
    for (let i = 0; i < 4; i++) {
      ctx.beginPath();
      ctx.moveTo(pBase[i].x, pBase[i].y);
      ctx.lineTo(pTop[i].x, pTop[i].y);
      ctx.stroke();
    }
    ctx.beginPath();
    ctx.moveTo(pTop[0].x, pTop[0].y);
    for (let i = 1; i < 4; i++) ctx.lineTo(pTop[i].x, pTop[i].y);
    ctx.closePath();
    ctx.stroke();

    // Glowing horizontal construction reveal cut-band!
    ctx.setLineDash([]);
    ctx.strokeStyle = accentHex;
    ctx.lineWidth = 2.4;
    ctx.beginPath();
    ctx.moveTo(pCut[0].x, pCut[0].y);
    for (let i = 1; i < 4; i++) ctx.lineTo(pCut[i].x, pCut[i].y);
    ctx.closePath();
    ctx.stroke();
    ctx.restore();
  }

  private drawRallyLine(
    ctx: CanvasRenderingContext2D,
    camera: RTSCamera,
    map: SimulationSnapshot['map'],
    from: Vec3,
    tx: number,
    tz: number,
    color: string
  ): void {
    const gy = sampleTerrainHeight(map, tx, tz);
    const p0 = camera.projectToCanvas({ x: from.x, y: from.y + 1.2, z: from.z }, this.width, this.height);
    const p1 = camera.projectToCanvas({ x: tx, y: gy + 0.2, z: tz }, this.width, this.height);
    if (!p0.visible && !p1.visible) return;

    ctx.save();
    ctx.strokeStyle = color;
    ctx.lineWidth = 1.6;
    ctx.setLineDash([6, 5]);
    ctx.beginPath();
    ctx.moveTo(p0.x, p0.y);
    ctx.lineTo(p1.x, p1.y);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = color;
    ctx.beginPath();
    ctx.arc(p1.x, p1.y, 4.5, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
  }

  private drawHealthBar(
    ctx: CanvasRenderingContext2D,
    cx: number,
    cy: number,
    w: number,
    h: number,
    ratio: number,
    factionColor: string
  ): void {
    const pct = Math.max(0, Math.min(1, ratio));
    const x = Math.round(cx - w * 0.5);
    const y = Math.round(cy);

    ctx.fillStyle = 'rgba(8, 12, 16, 0.82)';
    ctx.fillRect(x - 1, y - 1, w + 2, h + 2);
    ctx.fillStyle = pct > 0.55 ? '#35e86a' : pct > 0.28 ? '#f5b82e' : '#f03e3e';
    ctx.fillRect(x, y, Math.round(w * pct), h);
    ctx.fillStyle = factionColor;
    ctx.fillRect(x - 4, y - 1, 3, h + 2);
  }

  private drawVeterancy(ctx: CanvasRenderingContext2D, x: number, y: number, vet: 1 | 2): void {
    ctx.save();
    ctx.fillStyle = vet === 2 ? '#ffe066' : '#f2c14e';
    ctx.strokeStyle = '#1a1204';
    ctx.lineWidth = 1;
    for (let i = 0; i < vet; i++) {
      const ox = x + i * 7;
      ctx.beginPath();
      ctx.moveTo(ox, y);
      ctx.lineTo(ox + 3, y - 4);
      ctx.lineTo(ox + 6, y);
      ctx.lineTo(ox + 3, y + 2);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
    }
    ctx.restore();
  }

  private drawBuildPlacementGrid(
    ctx: CanvasRenderingContext2D,
    camera: RTSCamera,
    snapshot: SimulationSnapshot,
    preview: BuildPlacementPreview
  ): void {
    const def = BUILDINGS[preview.buildingType];
    if (!def) return;
    const [fw, fh] = def.footprint;
    const ts = snapshot.map.tileSize;

    ctx.save();
    for (let dz = 0; dz < fh; dz++) {
      for (let dx = 0; dx < fw; dx++) {
        const tx = preview.tileX + dx;
        const tz = preview.tileZ + dz;
        const x0 = tx * ts;
        const z0 = tz * ts;
        const x1 = x0 + ts;
        const z1 = z0 + ts;
        const h00 = sampleTerrainHeight(snapshot.map, x0, z0) + 0.14;
        const h10 = sampleTerrainHeight(snapshot.map, x1, z0) + 0.14;
        const h11 = sampleTerrainHeight(snapshot.map, x1, z1) + 0.14;
        const h01 = sampleTerrainHeight(snapshot.map, x0, z1) + 0.14;

        const pts = [
          camera.projectToCanvas({ x: x0, y: h00, z: z0 }, this.width, this.height),
          camera.projectToCanvas({ x: x1, y: h10, z: z0 }, this.width, this.height),
          camera.projectToCanvas({ x: x1, y: h11, z: z1 }, this.width, this.height),
          camera.projectToCanvas({ x: x0, y: h01, z: z1 }, this.width, this.height),
        ];

        ctx.beginPath();
        ctx.moveTo(pts[0].x, pts[0].y);
        ctx.lineTo(pts[1].x, pts[1].y);
        ctx.lineTo(pts[2].x, pts[2].y);
        ctx.lineTo(pts[3].x, pts[3].y);
        ctx.closePath();

        ctx.fillStyle = preview.valid ? 'rgba(34, 230, 118, 0.34)' : 'rgba(245, 52, 52, 0.40)';
        ctx.strokeStyle = preview.valid ? 'rgba(92, 255, 160, 0.92)' : 'rgba(255, 100, 100, 0.95)';
        ctx.lineWidth = 1.6;
        ctx.fill();
        ctx.stroke();
      }
    }
    ctx.restore();
  }

  private drawSelectionMarquee(ctx: CanvasRenderingContext2D, box: SelectionBox): void {
    const x = Math.min(box.startX, box.endX);
    const y = Math.min(box.startY, box.endY);
    const w = Math.abs(box.endX - box.startX);
    const h = Math.abs(box.endY - box.startY);
    if (w < 3 && h < 3) return;

    ctx.save();
    ctx.fillStyle = 'rgba(46, 232, 128, 0.14)';
    ctx.strokeStyle = 'rgba(84, 255, 158, 0.92)';
    ctx.lineWidth = 1.5;
    ctx.fillRect(x, y, w, h);
    ctx.strokeRect(x, y, w, h);
    ctx.restore();
  }

  private drawCursorModeBanner(ctx: CanvasRenderingContext2D, mode: CursorMode): void {
    const label =
      mode === 'sell'
        ? 'SELL MODE — CLICK OWN BUILDING TO RECLAIM CREDITS'
        : mode === 'repair'
          ? 'REPAIR MODE — CLICK DAMAGED STRUCTURE TO REPAIR'
          : 'SUPERWEAPON ARMED — CLICK TARGET LOCATION ON BATTLEFIELD';
    ctx.save();
    ctx.font = '700 12px "Segoe UI", system-ui, monospace';
    const w = ctx.measureText(label).width + 28;
    const x = Math.round((this.width - w) * 0.5);
    const y = 70;
    ctx.fillStyle = mode === 'superweapon' ? 'rgba(145, 20, 20, 0.86)' : 'rgba(18, 24, 34, 0.85)';
    ctx.strokeStyle = mode === 'superweapon' ? '#ff6b6b' : '#f5b82e';
    ctx.lineWidth = 1.4;
    ctx.beginPath();
    ctx.roundRect(x, y, w, 28, 5);
    ctx.fill();
    ctx.stroke();
    ctx.fillStyle = '#fff8dc';
    ctx.textBaseline = 'middle';
    ctx.fillText(label, x + 14, y + 14);
    ctx.restore();
  }
}
