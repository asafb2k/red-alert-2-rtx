// ============================================================================
// Red Alert 2: RTX — 100% Procedural Web Audio API Engine & EVA Voice Synth
// Zero external audio files: synthesizes industrial march soundtrack, all
// weapon/explosion/UI SFX, and tactical EVA alerts from scratch.
// ============================================================================

import type { AudioEvent, AudioEventType, IAudioEngine } from '../shared/types';

const NOTE_FREQ: Record<string, number> = {
  D1: 36.71,
  F1: 43.65,
  G1: 49.0,
  Ab1: 51.91,
  A1: 55.0,
  Bb1: 58.27,
  C2: 65.41,
  D2: 73.42,
  Eb2: 77.78,
  F2: 87.31,
  G2: 98.0,
  Ab2: 103.83,
  A2: 110.0,
  Bb2: 116.54,
  C3: 130.81,
  D3: 146.83,
  F3: 174.61,
  G3: 196.0,
  A3: 220.0,
  Bb3: 233.08,
  D4: 293.66,
  F4: 349.23,
  A4: 440.0,
};

// Original RA2-inspired 64-step (4-bar, 16th-note) industrial march riff in D minor
const RIFF_PATTERN: Array<string | null> = [
  // Bar 1: relentless chugging D2 march with ominous tritones & minor thirds
  'D2', null, 'D2', 'D2', 'F2', null, 'D2', null,
  'G2', null, 'F2', null, 'D2', null, 'C2', null,
  // Bar 2: driving syncopated turn
  'D2', null, 'D2', 'D2', 'Ab2', null, 'G2', null,
  'F2', null, 'D2', null, 'C2', 'D2', null, null,
  // Bar 3: higher tension variation
  'D2', null, 'D2', 'D2', 'A2', null, 'G2', null,
  'F2', null, 'G2', null, 'F2', null, 'D2', null,
  // Bar 4: heavy cadence back to D
  'Bb1', null, 'Bb1', 'Bb1', 'A1', null, 'A1', null,
  'C2', null, 'D2', 'C2', 'A1', null, 'D2', null,
];

const LEAD_STAB_PATTERN: Array<string | null> = [
  'D3', null, null, null, null, null, null, null,
  null, null, null, null, 'F3', null, null, null,
  'D3', null, null, null, null, null, 'Ab2', null,
  'G2', null, null, null, null, null, null, null,
  'D3', null, null, null, null, null, 'A3', null,
  'G3', null, 'F3', null, null, null, null, null,
  'Bb3', null, null, null, 'A3', null, null, null,
  'G3', null, 'F3', null, 'D3', null, null, null,
];

const PAD_CHORDS: Array<[number, string[]]> = [
  [0, ['D3', 'F3', 'A3']],
  [16, ['D3', 'F3', 'A3']],
  [32, ['D3', 'G3', 'A3']],
  [48, ['Bb3', 'D4', 'F4']],
  [56, ['A3', 'D4', 'F4']],
];

const DEFAULT_EVA_LINES: Partial<Record<AudioEventType, string>> = {
  low_power: 'Low power',
  construction_complete: 'Construction complete',
  unit_ready: 'Unit ready',
  unit_lost: 'Unit lost',
  kirov_reporting: 'Kirov reporting',
  superweapon_ready: 'Superweapon ready',
  superweapon_launched: 'Warning: Nuclear missile launched',
  victory: 'Mission accomplished',
  defeat: 'Mission failed',
};

export class ProceduralAudioEngine implements IAudioEngine {
  private ctx: AudioContext | null = null;
  private masterGain: GainNode | null = null;
  private musicGain: GainNode | null = null;
  private sfxGain: GainNode | null = null;
  private distortionCurve: Float32Array<ArrayBuffer> | null = null;
  private noiseBuffer: AudioBuffer | null = null;

  private musicEnabled = true;
  private sfxEnabled = true;
  private masterVolume = 0.72;
  private unlocked = false;
  private disposed = false;

  // Sequencer state
  private schedulerTimer: number | null = null;
  private nextStepTime = 0;
  private currentStep = 0;
  private readonly tempoBpm = 118;

  // Throttling / deduplication
  private lastEventTimes = new Map<AudioEventType, number>();
  private lastVoiceText = '';
  private lastVoiceTime = 0;
  private activeSfxCount = 0;
  private readonly maxConcurrentSfx = 18;

  public unlock(): void {
    if (this.disposed) return;

    try {
      const AudioCtx =
        window.AudioContext ||
        (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext;
      if (!AudioCtx) return;

      if (!this.ctx) {
        this.ctx = new AudioCtx();
        this.setupAudioGraph();
      }

      if (this.ctx.state === 'suspended') {
        void this.ctx.resume().catch(() => {
          // Headless / autoplay restricted environment
        });
      }

      this.unlocked = true;

      if (this.musicEnabled && this.schedulerTimer === null) {
        this.startSequencer();
      }
    } catch {
      // Safely ignore Web Audio errors in unsupported environments
    }
  }

  private setupAudioGraph(): void {
    if (!this.ctx) return;

    const compressor = this.ctx.createDynamicsCompressor();
    compressor.threshold.setValueAtTime(-14, this.ctx.currentTime);
    compressor.knee.setValueAtTime(16, this.ctx.currentTime);
    compressor.ratio.setValueAtTime(4, this.ctx.currentTime);
    compressor.attack.setValueAtTime(0.004, this.ctx.currentTime);
    compressor.release.setValueAtTime(0.18, this.ctx.currentTime);

    this.masterGain = this.ctx.createGain();
    this.masterGain.gain.setValueAtTime(this.masterVolume, this.ctx.currentTime);

    this.musicGain = this.ctx.createGain();
    this.musicGain.gain.setValueAtTime(this.musicEnabled ? 0.34 : 0, this.ctx.currentTime);

    this.sfxGain = this.ctx.createGain();
    this.sfxGain.gain.setValueAtTime(this.sfxEnabled ? 0.85 : 0, this.ctx.currentTime);

    this.musicGain.connect(this.masterGain);
    this.sfxGain.connect(this.masterGain);
    this.masterGain.connect(compressor);
    compressor.connect(this.ctx.destination);

    this.distortionCurve = this.createDistortionCurve(34);
    this.noiseBuffer = this.createNoiseBuffer(2.0);
  }

  private createDistortionCurve(amount: number): Float32Array<ArrayBuffer> {
    const samples = 2048;
    const curve = new Float32Array(new ArrayBuffer(samples * 4));
    const deg = Math.PI / 180;
    for (let i = 0; i < samples; i++) {
      const x = (i * 2) / samples - 1;
      curve[i] = ((3 + amount) * x * 20 * deg) / (Math.PI + amount * Math.abs(x));
    }
    return curve;
  }

  private createNoiseBuffer(durationSec: number): AudioBuffer | null {
    if (!this.ctx) return null;
    const sampleRate = this.ctx.sampleRate;
    const length = Math.floor(sampleRate * durationSec);
    const buffer = this.ctx.createBuffer(1, length, sampleRate);
    const data = buffer.getChannelData(0);
    for (let i = 0; i < length; i++) {
      data[i] = Math.random() * 2 - 1;
    }
    return buffer;
  }

  public setMusicEnabled(enabled: boolean): void {
    this.musicEnabled = enabled;
    if (this.ctx && this.musicGain) {
      const now = this.ctx.currentTime;
      this.musicGain.gain.cancelScheduledValues(now);
      this.musicGain.gain.setTargetAtTime(enabled ? 0.34 : 0, now, 0.06);
    }
    if (enabled && this.unlocked && this.schedulerTimer === null) {
      this.startSequencer();
    } else if (!enabled && this.schedulerTimer !== null) {
      this.stopSequencer();
    }
  }

  public setSfxEnabled(enabled: boolean): void {
    this.sfxEnabled = enabled;
    if (this.ctx && this.sfxGain) {
      const now = this.ctx.currentTime;
      this.sfxGain.gain.cancelScheduledValues(now);
      this.sfxGain.gain.setTargetAtTime(enabled ? 0.85 : 0, now, 0.03);
    }
  }

  public isMusicEnabled(): boolean {
    return this.musicEnabled;
  }

  public isSfxEnabled(): boolean {
    return this.sfxEnabled;
  }

  public setMasterVolume(volume: number): void {
    this.masterVolume = Math.max(0, Math.min(1, volume));
    if (this.ctx && this.masterGain) {
      this.masterGain.gain.setTargetAtTime(this.masterVolume, this.ctx.currentTime, 0.03);
    }
  }

  // ==========================================================================
  // Industrial March Sequencer (Original D-Minor Procedural Composition)
  // ==========================================================================

  private startSequencer(): void {
    if (!this.ctx || this.disposed || this.schedulerTimer !== null) return;
    this.nextStepTime = this.ctx.currentTime + 0.08;
    this.schedulerTimer = window.setInterval(() => {
      this.scheduleMusicSteps();
    }, 35);
  }

  private stopSequencer(): void {
    if (this.schedulerTimer !== null) {
      window.clearInterval(this.schedulerTimer);
      this.schedulerTimer = null;
    }
  }

  private scheduleMusicSteps(): void {
    if (!this.ctx || !this.musicGain || !this.musicEnabled || this.ctx.state !== 'running') {
      return;
    }

    const secondsPer16th = 60 / this.tempoBpm / 4;
    const lookahead = 0.14;

    while (this.nextStepTime < this.ctx.currentTime + lookahead) {
      this.triggerMusicStep(this.currentStep, this.nextStepTime, secondsPer16th);
      this.nextStepTime += secondsPer16th;
      this.currentStep = (this.currentStep + 1) % 64;
    }
  }

  private triggerMusicStep(step: number, time: number, stepDur: number): void {
    if (!this.ctx || !this.musicGain) return;

    const beatStep = step % 16;

    // 1. Heavy industrial boot-stomp kick on beats 1, 3 & driving pickups
    if (beatStep === 0 || beatStep === 6 || beatStep === 8 || beatStep === 14) {
      this.playMarchKick(time, beatStep === 0 || beatStep === 8 ? 0.85 : 0.55);
    }

    // 2. Metallic industrial snare / anvil stomp on beats 2 & 4
    if (beatStep === 4 || beatStep === 12) {
      this.playMarchSnare(time, 0.62);
    }

    // 3. Relentless metallic boot-march hi-hat / gear click
    if (beatStep % 2 === 0) {
      this.playIndustrialHat(time, beatStep % 4 === 2 ? 0.24 : 0.14);
    } else if (beatStep === 15) {
      this.playIndustrialHat(time, 0.18);
    }

    // 4. Driving distorted sawtooth industrial bass/guitar riff
    const riffNote = RIFF_PATTERN[step];
    if (riffNote && NOTE_FREQ[riffNote]) {
      const nextIsNull = RIFF_PATTERN[(step + 1) % 64] === null;
      this.playDistortedRiffNote(
        NOTE_FREQ[riffNote],
        time,
        nextIsNull ? stepDur * 1.75 : stepDur * 0.9,
        beatStep % 4 === 0 ? 0.44 : 0.34
      );
    }

    // 5. Industrial brass/synth stab accents
    const stabNote = LEAD_STAB_PATTERN[step];
    if (stabNote && NOTE_FREQ[stabNote]) {
      this.playBrassStab(NOTE_FREQ[stabNote], time, stepDur * 2.2, 0.2);
    }

    // 6. Dark tension pad swells on bar transitions
    for (const [chordStep, notes] of PAD_CHORDS) {
      if (chordStep === step) {
        this.playTensionPad(notes, time, stepDur * 14, 0.11);
      }
    }
  }

  private playMarchKick(time: number, gainPeak: number): void {
    if (!this.ctx || !this.musicGain) return;
    const osc = this.ctx.createOscillator();
    const gain = this.ctx.createGain();
    osc.type = 'sine';
    osc.frequency.setValueAtTime(145, time);
    osc.frequency.exponentialRampToValueAtTime(42, time + 0.085);
    osc.frequency.exponentialRampToValueAtTime(30, time + 0.22);

    gain.gain.setValueAtTime(0.001, time);
    gain.gain.linearRampToValueAtTime(gainPeak, time + 0.006);
    gain.gain.exponentialRampToValueAtTime(0.001, time + 0.24);

    osc.connect(gain);
    gain.connect(this.musicGain);
    osc.start(time);
    osc.stop(time + 0.25);
  }

  private playMarchSnare(time: number, gainPeak: number): void {
    if (!this.ctx || !this.musicGain || !this.noiseBuffer) return;

    // Noise burst (metallic crunch)
    const src = this.ctx.createBufferSource();
    src.buffer = this.noiseBuffer;

    const filter = this.ctx.createBiquadFilter();
    filter.type = 'bandpass';
    filter.frequency.setValueAtTime(1550, time);
    filter.Q.setValueAtTime(1.1, time);

    const nGain = this.ctx.createGain();
    nGain.gain.setValueAtTime(gainPeak, time);
    nGain.gain.exponentialRampToValueAtTime(0.001, time + 0.17);

    src.connect(filter);
    filter.connect(nGain);
    nGain.connect(this.musicGain);
    src.start(time, Math.random() * 0.5, 0.19);

    // Metallic shell body ring
    const body = this.ctx.createOscillator();
    body.type = 'triangle';
    body.frequency.setValueAtTime(215, time);
    body.frequency.exponentialRampToValueAtTime(118, time + 0.09);

    const bGain = this.ctx.createGain();
    bGain.gain.setValueAtTime(gainPeak * 0.55, time);
    bGain.gain.exponentialRampToValueAtTime(0.001, time + 0.11);

    body.connect(bGain);
    bGain.connect(this.musicGain);
    body.start(time);
    body.stop(time + 0.12);
  }

  private playIndustrialHat(time: number, gainPeak: number): void {
    if (!this.ctx || !this.musicGain || !this.noiseBuffer) return;
    const src = this.ctx.createBufferSource();
    src.buffer = this.noiseBuffer;

    const hp = this.ctx.createBiquadFilter();
    hp.type = 'highpass';
    hp.frequency.setValueAtTime(6200, time);

    const gain = this.ctx.createGain();
    gain.gain.setValueAtTime(gainPeak, time);
    gain.gain.exponentialRampToValueAtTime(0.001, time + 0.045);

    src.connect(hp);
    hp.connect(gain);
    gain.connect(this.musicGain);
    src.start(time, Math.random() * 0.8, 0.055);
  }

  private playDistortedRiffNote(
    freq: number,
    time: number,
    duration: number,
    gainPeak: number
  ): void {
    if (!this.ctx || !this.musicGain || !this.distortionCurve) return;

    // Dual detuned sawtooth + power-fifth overtone for chugging industrial guitar/bass feel
    const osc1 = this.ctx.createOscillator();
    const osc2 = this.ctx.createOscillator();
    const osc5 = this.ctx.createOscillator();

    osc1.type = 'sawtooth';
    osc2.type = 'sawtooth';
    osc5.type = 'sawtooth';

    osc1.frequency.setValueAtTime(freq, time);
    osc2.frequency.setValueAtTime(freq * 1.006, time);
    osc5.frequency.setValueAtTime(freq * 1.498, time); // power-chord fifth

    const mix5 = this.ctx.createGain();
    mix5.gain.setValueAtTime(0.42, time);

    const shaper = this.ctx.createWaveShaper();
    shaper.curve = this.distortionCurve;
    shaper.oversample = '2x';

    const lp = this.ctx.createBiquadFilter();
    lp.type = 'lowpass';
    lp.frequency.setValueAtTime(1450, time);
    lp.frequency.exponentialRampToValueAtTime(540, time + duration);
    lp.Q.setValueAtTime(2.6, time);

    const env = this.ctx.createGain();
    env.gain.setValueAtTime(0.001, time);
    env.gain.linearRampToValueAtTime(gainPeak, time + 0.008);
    env.gain.setValueAtTime(gainPeak * 0.78, time + duration * 0.65);
    env.gain.exponentialRampToValueAtTime(0.001, time + duration);

    osc1.connect(shaper);
    osc2.connect(shaper);
    osc5.connect(mix5);
    mix5.connect(shaper);
    shaper.connect(lp);
    lp.connect(env);
    env.connect(this.musicGain);

    osc1.start(time);
    osc2.start(time);
    osc5.start(time);
    osc1.stop(time + duration + 0.02);
    osc2.stop(time + duration + 0.02);
    osc5.stop(time + duration + 0.02);
  }

  private playBrassStab(freq: number, time: number, duration: number, gainPeak: number): void {
    if (!this.ctx || !this.musicGain) return;
    const osc = this.ctx.createOscillator();
    osc.type = 'sawtooth';
    osc.frequency.setValueAtTime(freq, time);

    const filter = this.ctx.createBiquadFilter();
    filter.type = 'lowpass';
    filter.frequency.setValueAtTime(420, time);
    filter.frequency.linearRampToValueAtTime(1850, time + 0.05);
    filter.frequency.exponentialRampToValueAtTime(520, time + duration);

    const gain = this.ctx.createGain();
    gain.gain.setValueAtTime(0.001, time);
    gain.gain.linearRampToValueAtTime(gainPeak, time + 0.025);
    gain.gain.exponentialRampToValueAtTime(0.001, time + duration);

    osc.connect(filter);
    filter.connect(gain);
    gain.connect(this.musicGain);

    osc.start(time);
    osc.stop(time + duration + 0.02);
  }

  private playTensionPad(notes: string[], time: number, duration: number, gainPeak: number): void {
    if (!this.ctx || !this.musicGain) return;

    const filter = this.ctx.createBiquadFilter();
    filter.type = 'lowpass';
    filter.frequency.setValueAtTime(680, time);
    filter.frequency.linearRampToValueAtTime(1100, time + duration * 0.5);
    filter.frequency.linearRampToValueAtTime(520, time + duration);

    const env = this.ctx.createGain();
    env.gain.setValueAtTime(0.001, time);
    env.gain.linearRampToValueAtTime(gainPeak, time + duration * 0.3);
    env.gain.exponentialRampToValueAtTime(0.001, time + duration);

    filter.connect(env);
    env.connect(this.musicGain);

    for (const n of notes) {
      const freq = NOTE_FREQ[n];
      if (!freq) continue;
      const osc = this.ctx.createOscillator();
      osc.type = 'triangle';
      osc.frequency.setValueAtTime(freq, time);
      osc.connect(filter);
      osc.start(time);
      osc.stop(time + duration + 0.05);
    }
  }

  // ==========================================================================
  // Procedural Combat, UI & EVA Voice SFX
  // ==========================================================================

  public playEvent(event: AudioEvent): void {
    if (this.disposed || !this.sfxEnabled) return;

    // Rate-limit rapid-fire duplicate events
    const nowMs = performance.now();
    const minCooldown = this.getCooldownMs(event.type);
    const prevMs = this.lastEventTimes.get(event.type) ?? 0;
    if (nowMs - prevMs < minCooldown) {
      return;
    }
    this.lastEventTimes.set(event.type, nowMs);

    // Handle EVA voice announcements even if AudioContext isn't unlocked yet
    const voiceLine =
      event.voiceLine ??
      (event.type === 'superweapon_launched' && event.faction === 'allies'
        ? 'Warning: Lightning storm created'
        : DEFAULT_EVA_LINES[event.type]);
    if (voiceLine) {
      this.speakEvaLine(voiceLine, event.type === 'kirov_reporting');
    }

    if (!this.ctx || !this.sfxGain || this.ctx.state !== 'running') {
      return;
    }

    if (this.activeSfxCount >= this.maxConcurrentSfx && event.type !== 'nuke' && event.type !== 'ui_click') {
      return;
    }

    const intensity = Math.max(0.25, Math.min(1.5, event.intensity ?? 1.0));
    const now = this.ctx.currentTime;

    switch (event.type) {
      case 'cannon':
        this.sfxCannon(now, intensity, false);
        break;
      case 'heavy_cannon':
        this.sfxCannon(now, intensity, true);
        break;
      case 'rifle':
        this.sfxRifleBurst(now, intensity);
        break;
      case 'prism':
        this.sfxPrismBeam(now, intensity);
        break;
      case 'tesla':
        this.sfxTeslaArc(now, intensity);
        break;
      case 'rocket':
        this.sfxRocket(now, intensity);
        break;
      case 'bomb':
        this.sfxBomb(now, intensity);
        break;
      case 'explosion':
        this.sfxExplosion(now, intensity);
        break;
      case 'nuke':
        this.sfxNuke(now);
        break;
      case 'chrono':
        this.sfxChronoStorm(now, intensity);
        break;
      case 'harvest':
        this.sfxHarvest(now);
        break;
      case 'ui_click':
        this.sfxUiClick(now);
        break;
      case 'place_building':
        this.sfxPlaceBuilding(now);
        break;
      case 'sell':
        this.sfxSell(now);
        break;
      case 'low_power':
        this.sfxEvaAlert(now, 'warning');
        break;
      case 'superweapon_launched':
        this.sfxEvaAlert(now, 'klaxon');
        break;
      case 'kirov_reporting':
        this.sfxEvaAlert(now, 'kirov');
        break;
      case 'construction_complete':
      case 'unit_ready':
      case 'superweapon_ready':
      case 'voice':
        this.sfxEvaAlert(now, 'confirm');
        break;
      case 'unit_lost':
        this.sfxEvaAlert(now, 'lost');
        break;
      case 'victory':
        this.sfxEvaAlert(now, 'victory');
        break;
      case 'defeat':
        this.sfxEvaAlert(now, 'defeat');
        break;
    }
  }

  private getCooldownMs(type: AudioEventType): number {
    switch (type) {
      case 'rifle':
        return 55;
      case 'cannon':
      case 'heavy_cannon':
        return 75;
      case 'prism':
      case 'tesla':
        return 90;
      case 'explosion':
        return 85;
      case 'harvest':
        return 220;
      case 'ui_click':
        return 25;
      case 'low_power':
      case 'unit_lost':
        return 4000;
      default:
        return 120;
    }
  }

  private trackVoice(durationSec: number): void {
    this.activeSfxCount++;
    window.setTimeout(() => {
      this.activeSfxCount = Math.max(0, this.activeSfxCount - 1);
    }, Math.ceil(durationSec * 1000) + 20);
  }

  private sfxCannon(time: number, intensity: number, dualBarrel: boolean): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    const shots = dualBarrel ? [0, 0.068] : [0];
    this.trackVoice(0.45);

    for (const offset of shots) {
      const t = time + offset;
      // Low sub punch
      const osc = this.ctx.createOscillator();
      osc.type = 'sine';
      osc.frequency.setValueAtTime(dualBarrel ? 132 : 168, t);
      osc.frequency.exponentialRampToValueAtTime(dualBarrel ? 28 : 38, t + 0.19);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.001, t);
      g.gain.linearRampToValueAtTime((dualBarrel ? 0.52 : 0.4) * intensity, t + 0.005);
      g.gain.exponentialRampToValueAtTime(0.001, t + (dualBarrel ? 0.3 : 0.22));

      osc.connect(g);
      g.connect(this.sfxGain);
      osc.start(t);
      osc.stop(t + 0.32);

      // Explosive muzzle crack
      const noise = this.ctx.createBufferSource();
      noise.buffer = this.noiseBuffer;
      const lp = this.ctx.createBiquadFilter();
      lp.type = 'lowpass';
      lp.frequency.setValueAtTime(dualBarrel ? 1900 : 2500, t);
      lp.frequency.exponentialRampToValueAtTime(240, t + 0.22);

      const ng = this.ctx.createGain();
      ng.gain.setValueAtTime((dualBarrel ? 0.38 : 0.28) * intensity, t);
      ng.gain.exponentialRampToValueAtTime(0.001, t + 0.24);

      noise.connect(lp);
      lp.connect(ng);
      ng.connect(this.sfxGain);
      noise.start(t, Math.random() * 0.5, 0.26);
    }
  }

  private sfxRifleBurst(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(0.24);

    for (let i = 0; i < 3; i++) {
      const t = time + i * 0.052;
      const src = this.ctx.createBufferSource();
      src.buffer = this.noiseBuffer;

      const bp = this.ctx.createBiquadFilter();
      bp.type = 'bandpass';
      bp.frequency.setValueAtTime(2600 + i * 180, t);
      bp.Q.setValueAtTime(1.8, t);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.18 * intensity, t);
      g.gain.exponentialRampToValueAtTime(0.001, t + 0.038);

      src.connect(bp);
      bp.connect(g);
      g.connect(this.sfxGain);
      src.start(t, Math.random() * 0.8, 0.045);
    }
  }

  private sfxPrismBeam(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain) return;
    this.trackVoice(0.5);

    // Crystalline optical laser sweep with shimmering harmonic overtones
    const freqs = [1560, 2340, 3120];
    freqs.forEach((baseFreq, idx) => {
      if (!this.ctx || !this.sfxGain) return;
      const osc = this.ctx.createOscillator();
      osc.type = idx === 0 ? 'triangle' : 'sine';
      osc.frequency.setValueAtTime(baseFreq * 0.75, time);
      osc.frequency.exponentialRampToValueAtTime(baseFreq * 1.45, time + 0.06);
      osc.frequency.exponentialRampToValueAtTime(baseFreq * 0.42, time + 0.44);

      const g = this.ctx.createGain();
      const peak = (idx === 0 ? 0.22 : 0.13) * intensity;
      g.gain.setValueAtTime(0.001, time);
      g.gain.linearRampToValueAtTime(peak, time + 0.015);
      g.gain.exponentialRampToValueAtTime(0.001, time + 0.46);

      osc.connect(g);
      g.connect(this.sfxGain);
      osc.start(time);
      osc.stop(time + 0.48);
    });
  }

  private sfxTeslaArc(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(0.48);

    // High-voltage 60Hz/120Hz electric hum + FM crackle
    const carrier = this.ctx.createOscillator();
    const mod = this.ctx.createOscillator();
    const modGain = this.ctx.createGain();

    carrier.type = 'sawtooth';
    carrier.frequency.setValueAtTime(220, time);
    carrier.frequency.linearRampToValueAtTime(110, time + 0.38);

    mod.type = 'square';
    mod.frequency.setValueAtTime(58, time);
    modGain.gain.setValueAtTime(420, time);

    mod.connect(modGain);
    modGain.connect(carrier.frequency);

    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.frequency.setValueAtTime(1900, time);
    bp.Q.setValueAtTime(1.4, time);

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.001, time);
    g.gain.linearRampToValueAtTime(0.3 * intensity, time + 0.012);
    g.gain.setValueAtTime(0.24 * intensity, time + 0.18);
    g.gain.exponentialRampToValueAtTime(0.001, time + 0.42);

    carrier.connect(bp);
    bp.connect(g);
    g.connect(this.sfxGain);

    carrier.start(time);
    mod.start(time);
    carrier.stop(time + 0.44);
    mod.stop(time + 0.44);

    // Sharp plasma snap transient
    const snap = this.ctx.createBufferSource();
    snap.buffer = this.noiseBuffer;
    const hp = this.ctx.createBiquadFilter();
    hp.type = 'highpass';
    hp.frequency.setValueAtTime(3400, time);

    const sg = this.ctx.createGain();
    sg.gain.setValueAtTime(0.28 * intensity, time);
    sg.gain.exponentialRampToValueAtTime(0.001, time + 0.14);

    snap.connect(hp);
    hp.connect(sg);
    sg.connect(this.sfxGain);
    snap.start(time, Math.random() * 0.4, 0.16);
  }

  private sfxRocket(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(0.4);

    const src = this.ctx.createBufferSource();
    src.buffer = this.noiseBuffer;

    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.frequency.setValueAtTime(650, time);
    bp.frequency.exponentialRampToValueAtTime(2400, time + 0.12);
    bp.frequency.exponentialRampToValueAtTime(520, time + 0.36);
    bp.Q.setValueAtTime(2.2, time);

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.001, time);
    g.gain.linearRampToValueAtTime(0.25 * intensity, time + 0.03);
    g.gain.exponentialRampToValueAtTime(0.001, time + 0.38);

    src.connect(bp);
    bp.connect(g);
    g.connect(this.sfxGain);
    src.start(time, Math.random() * 0.6, 0.4);
  }

  private sfxBomb(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain) return;
    this.trackVoice(0.65);

    // Brief descending airship bomb whistle -> explosion
    const whistle = this.ctx.createOscillator();
    whistle.type = 'sine';
    whistle.frequency.setValueAtTime(760, time);
    whistle.frequency.exponentialRampToValueAtTime(240, time + 0.24);

    const wg = this.ctx.createGain();
    wg.gain.setValueAtTime(0.11 * intensity, time);
    wg.gain.exponentialRampToValueAtTime(0.001, time + 0.24);

    whistle.connect(wg);
    wg.connect(this.sfxGain);
    whistle.start(time);
    whistle.stop(time + 0.25);

    this.sfxExplosion(time + 0.16, intensity * 1.15);
  }

  private sfxExplosion(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(0.75);

    // Sub-bass shockwave
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(92, time);
    sub.frequency.exponentialRampToValueAtTime(24, time + 0.48);

    const sg = this.ctx.createGain();
    sg.gain.setValueAtTime(0.52 * intensity, time);
    sg.gain.exponentialRampToValueAtTime(0.001, time + 0.55);

    sub.connect(sg);
    sg.connect(this.sfxGain);
    sub.start(time);
    sub.stop(time + 0.58);

    // Filtered debris roar
    const noise = this.ctx.createBufferSource();
    noise.buffer = this.noiseBuffer;

    const lp = this.ctx.createBiquadFilter();
    lp.type = 'lowpass';
    lp.frequency.setValueAtTime(1400, time);
    lp.frequency.exponentialRampToValueAtTime(140, time + 0.65);

    const ng = this.ctx.createGain();
    ng.gain.setValueAtTime(0.46 * intensity, time);
    ng.gain.exponentialRampToValueAtTime(0.001, time + 0.72);

    noise.connect(lp);
    lp.connect(ng);
    ng.connect(this.sfxGain);
    noise.start(time, Math.random() * 0.4, 0.75);
  }

  private sfxNuke(time: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(2.6);

    // Blinding flash transient + massive sub-bass shockwave + rolling thunder
    const sub = this.ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.setValueAtTime(78, time);
    sub.frequency.exponentialRampToValueAtTime(18, time + 2.2);

    const sg = this.ctx.createGain();
    sg.gain.setValueAtTime(0.85, time);
    sg.gain.exponentialRampToValueAtTime(0.001, time + 2.4);

    sub.connect(sg);
    sg.connect(this.sfxGain);
    sub.start(time);
    sub.stop(time + 2.45);

    const roar = this.ctx.createBufferSource();
    roar.buffer = this.noiseBuffer;
    const lp = this.ctx.createBiquadFilter();
    lp.type = 'lowpass';
    lp.frequency.setValueAtTime(2200, time);
    lp.frequency.exponentialRampToValueAtTime(110, time + 2.3);

    const rg = this.ctx.createGain();
    rg.gain.setValueAtTime(0.75, time);
    rg.gain.exponentialRampToValueAtTime(0.001, time + 2.45);

    roar.connect(lp);
    lp.connect(rg);
    rg.connect(this.sfxGain);
    roar.start(time, 0, 2.0);
  }

  private sfxChronoStorm(time: number, intensity: number): void {
    if (!this.ctx || !this.sfxGain) return;
    this.trackVoice(1.2);

    // Chronal shimmer sweep + lightning crackle
    const osc = this.ctx.createOscillator();
    osc.type = 'sawtooth';
    osc.frequency.setValueAtTime(420, time);
    osc.frequency.exponentialRampToValueAtTime(1960, time + 0.35);
    osc.frequency.exponentialRampToValueAtTime(180, time + 1.05);

    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.frequency.setValueAtTime(1200, time);
    bp.Q.setValueAtTime(4.0, time);

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.001, time);
    g.gain.linearRampToValueAtTime(0.32 * intensity, time + 0.08);
    g.gain.exponentialRampToValueAtTime(0.001, time + 1.1);

    osc.connect(bp);
    bp.connect(g);
    g.connect(this.sfxGain);
    osc.start(time);
    osc.stop(time + 1.15);

    this.sfxTeslaArc(time + 0.12, intensity * 1.2);
  }

  private sfxHarvest(time: number): void {
    if (!this.ctx || !this.sfxGain) return;
    this.trackVoice(0.22);

    const notes = [880, 1318.5];
    notes.forEach((freq, i) => {
      if (!this.ctx || !this.sfxGain) return;
      const t = time + i * 0.045;
      const osc = this.ctx.createOscillator();
      osc.type = 'triangle';
      osc.frequency.setValueAtTime(freq, t);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.12, t);
      g.gain.exponentialRampToValueAtTime(0.001, t + 0.14);

      osc.connect(g);
      g.connect(this.sfxGain);
      osc.start(t);
      osc.stop(t + 0.15);
    });
  }

  private sfxUiClick(time: number): void {
    if (!this.ctx || !this.sfxGain) return;
    const osc = this.ctx.createOscillator();
    osc.type = 'square';
    osc.frequency.setValueAtTime(1380, time);
    osc.frequency.exponentialRampToValueAtTime(640, time + 0.032);

    const g = this.ctx.createGain();
    g.gain.setValueAtTime(0.11, time);
    g.gain.exponentialRampToValueAtTime(0.001, time + 0.038);

    osc.connect(g);
    g.connect(this.sfxGain);
    osc.start(time);
    osc.stop(time + 0.042);
  }

  private sfxPlaceBuilding(time: number): void {
    if (!this.ctx || !this.sfxGain || !this.noiseBuffer) return;
    this.trackVoice(0.45);

    // Hydraulic thud
    const thud = this.ctx.createOscillator();
    thud.type = 'sine';
    thud.frequency.setValueAtTime(128, time);
    thud.frequency.exponentialRampToValueAtTime(36, time + 0.18);

    const tg = this.ctx.createGain();
    tg.gain.setValueAtTime(0.48, time);
    tg.gain.exponentialRampToValueAtTime(0.001, time + 0.24);

    thud.connect(tg);
    tg.connect(this.sfxGain);
    thud.start(time);
    thud.stop(time + 0.26);

    // Pneumatic hiss + steel latch
    const hiss = this.ctx.createBufferSource();
    hiss.buffer = this.noiseBuffer;
    const bp = this.ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.frequency.setValueAtTime(2200, time + 0.05);
    bp.Q.setValueAtTime(2.0, time + 0.05);

    const hg = this.ctx.createGain();
    hg.gain.setValueAtTime(0.001, time);
    hg.gain.linearRampToValueAtTime(0.18, time + 0.07);
    hg.gain.exponentialRampToValueAtTime(0.001, time + 0.34);

    hiss.connect(bp);
    bp.connect(hg);
    hg.connect(this.sfxGain);
    hiss.start(time, 0.2, 0.36);
  }

  private sfxSell(time: number): void {
    if (!this.ctx || !this.sfxGain) return;
    this.trackVoice(0.35);

    [1046.5, 1318.5, 1568].forEach((freq, i) => {
      if (!this.ctx || !this.sfxGain) return;
      const t = time + i * 0.055;
      const osc = this.ctx.createOscillator();
      osc.type = 'triangle';
      osc.frequency.setValueAtTime(freq, t);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.14, t);
      g.gain.exponentialRampToValueAtTime(0.001, t + 0.14);

      osc.connect(g);
      g.connect(this.sfxGain);
      osc.start(t);
      osc.stop(t + 0.16);
    });
  }

  private sfxEvaAlert(
    time: number,
    kind: 'confirm' | 'warning' | 'klaxon' | 'kirov' | 'lost' | 'victory' | 'defeat'
  ): void {
    if (!this.ctx || !this.sfxGain) return;

    const sequences: Record<typeof kind, Array<[number, number, number, OscillatorType]>> = {
      confirm: [
        [660, 0, 0.08, 'triangle'],
        [990, 0.085, 0.12, 'triangle'],
      ],
      warning: [
        [520, 0, 0.12, 'sawtooth'],
        [390, 0.14, 0.16, 'sawtooth'],
      ],
      klaxon: [
        [880, 0, 0.18, 'sawtooth'],
        [660, 0.2, 0.18, 'sawtooth'],
        [880, 0.4, 0.22, 'sawtooth'],
      ],
      kirov: [
        [110, 0, 0.42, 'sawtooth'],
        [130.81, 0.16, 0.45, 'sawtooth'],
      ],
      lost: [
        [440, 0, 0.1, 'triangle'],
        [330, 0.11, 0.16, 'triangle'],
      ],
      victory: [
        [523.25, 0, 0.14, 'triangle'],
        [659.25, 0.14, 0.14, 'triangle'],
        [783.99, 0.28, 0.16, 'triangle'],
        [1046.5, 0.44, 0.4, 'triangle'],
      ],
      defeat: [
        [392, 0, 0.22, 'sawtooth'],
        [349.23, 0.24, 0.22, 'sawtooth'],
        [293.66, 0.48, 0.48, 'sawtooth'],
      ],
    };

    const notes = sequences[kind];
    for (const [freq, offset, dur, type] of notes) {
      const t = time + offset;
      const osc = this.ctx.createOscillator();
      osc.type = type;
      osc.frequency.setValueAtTime(freq, t);

      const lp = this.ctx.createBiquadFilter();
      lp.type = 'lowpass';
      lp.frequency.setValueAtTime(kind === 'kirov' ? 600 : 2200, t);

      const g = this.ctx.createGain();
      g.gain.setValueAtTime(0.001, t);
      g.gain.linearRampToValueAtTime(kind === 'klaxon' ? 0.18 : 0.14, t + 0.015);
      g.gain.exponentialRampToValueAtTime(0.001, t + dur);

      osc.connect(lp);
      lp.connect(g);
      g.connect(this.sfxGain);
      osc.start(t);
      osc.stop(t + dur + 0.02);
    }
  }

  private speakEvaLine(line: string, deepVoice = false): void {
    const now = performance.now();
    if (line === this.lastVoiceText && now - this.lastVoiceTime < 2600) {
      return;
    }
    this.lastVoiceText = line;
    this.lastVoiceTime = now;

    try {
      if (typeof window === 'undefined' || !('speechSynthesis' in window) || !window.speechSynthesis) {
        return;
      }
      if (typeof SpeechSynthesisUtterance === 'undefined') {
        return;
      }
      const utter = new SpeechSynthesisUtterance(line);
      utter.rate = deepVoice ? 0.88 : 1.08;
      utter.pitch = deepVoice ? 0.65 : 0.94;
      utter.volume = Math.min(1, this.masterVolume * 0.9);
      window.speechSynthesis.cancel();
      window.speechSynthesis.speak(utter);
    } catch {
      // Safe no-op when SpeechSynthesis is unavailable in headless/sandboxed browsers
    }
  }

  public dispose(): void {
    this.disposed = true;
    this.stopSequencer();
    try {
      if (typeof window !== 'undefined' && 'speechSynthesis' in window && window.speechSynthesis) {
        window.speechSynthesis.cancel();
      }
    } catch {
      // ignore
    }
    if (this.ctx) {
      void this.ctx.close().catch(() => {});
      this.ctx = null;
    }
    this.masterGain = null;
    this.musicGain = null;
    this.sfxGain = null;
  }
}
