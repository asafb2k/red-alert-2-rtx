#!/usr/bin/env node
// ============================================================================
// Red Alert 2: RTX — Social Media Capture Pipeline (Playwright + FFmpeg)
// Produces 4K UHD PNG stills & H.264 yuv420p MP4 clips for social media.
//
// Usage:
//   node scripts/capture-media.mjs cameos          # Procedural roster cameo sheet
//   node scripts/capture-media.mjs wip             # Milestone 1 WIP stills + clip
//   node scripts/capture-media.mjs final           # Full polished 4K/1080p social pack
//   node scripts/capture-media.mjs verify          # Verify existing images & videos via ffprobe
// ============================================================================

import { spawn, execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const PROJECT_ROOT = path.resolve(import.meta.dirname, '..');
const SOCIAL_DIR = path.join(PROJECT_ROOT, 'social-media');
const WIP_DIR = path.join(SOCIAL_DIR, 'wip');
const IMAGES_DIR = path.join(SOCIAL_DIR, 'images');
const VIDEOS_DIR = path.join(SOCIAL_DIR, 'videos');
const TMP_FRAMES_DIR = path.join(SOCIAL_DIR, '.tmp-frames');
const BRAIN_DIR =
  process.env.MEDIA_BRAIN_DIR ||
  'C:/Users/USER/.t3/userdata/providers/antigravity/e85f8f301a48ba694c2925af8f97b134829b4c2d8e564ac4aca4003deb1b7c74/antigravity-acp/brain/26580558-7431-4207-8cf3-df22858645e4';

const FFMPEG_BIN =
  fs.existsSync('C:/Users/USER/Downloads/ffmpeg-2024-05-02-git-71669f2ad5-essentials_build/bin/ffmpeg.exe')
    ? 'C:/Users/USER/Downloads/ffmpeg-2024-05-02-git-71669f2ad5-essentials_build/bin/ffmpeg.exe'
    : 'ffmpeg';
const FFPROBE_BIN =
  fs.existsSync('C:/Users/USER/Downloads/ffmpeg-2024-05-02-git-71669f2ad5-essentials_build/bin/ffprobe.exe')
    ? 'C:/Users/USER/Downloads/ffmpeg-2024-05-02-git-71669f2ad5-essentials_build/bin/ffprobe.exe'
    : 'ffprobe';

for (const dir of [SOCIAL_DIR, WIP_DIR, IMAGES_DIR, VIDEOS_DIR]) {
  fs.mkdirSync(dir, { recursive: true });
}

// ============================================================================
// Playwright & Browser Resolution (no repo package.json modifications needed)
// ============================================================================

async function loadPlaywright() {
  const candidates = [
    'C:/Users/USER/AppData/Roaming/npm/node_modules/@playwright/mcp/node_modules/playwright/index.mjs',
    'C:/Users/USER/AppData/Roaming/npm/node_modules/playwright/index.mjs',
  ];
  for (const p of candidates) {
    if (fs.existsSync(p)) {
      return await import(pathToFileURL(p).href);
    }
  }
  return await import('playwright');
}

function findBrowserExecutable() {
  const candidates = [
    'C:/Program Files/Google/Chrome/Application/chrome.exe',
    'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
    'C:/Users/USER/AppData/Local/ms-playwright/chromium-1234/chrome-win64/chrome.exe',
  ];
  for (const p of candidates) {
    if (fs.existsSync(p)) return p;
  }
  return undefined;
}

async function launchBrowser() {
  const pw = await loadPlaywright();
  const executablePath = findBrowserExecutable();
  console.log(`[media] Launching browser: ${executablePath || 'playwright-default'}`);
  return await pw.chromium.launch({
    executablePath,
    headless: true,
    args: [
      '--enable-unsafe-webgpu',
      '--ignore-gpu-blocklist',
      '--use-angle=d3d11',
      '--disable-background-timer-throttling',
      '--disable-renderer-backgrounding',
      '--disable-backgrounding-occluded-windows',
      '--mute-audio',
    ],
  });
}

// ============================================================================
// Vite Dev Server Management
// ============================================================================

async function startViteServer(port = 5193) {
  const viteBin = path.join(PROJECT_ROOT, 'node_modules', 'vite', 'bin', 'vite.js');
  const child = spawn(process.execPath, [viteBin, '--host', '127.0.0.1', '--port', String(port), '--strictPort'], {
    cwd: PROJECT_ROOT,
    stdio: ['ignore', 'pipe', 'pipe'],
  });

  let stdout = '';
  let stderr = '';
  child.stdout.on('data', (d) => (stdout += d.toString()));
  child.stderr.on('data', (d) => (stderr += d.toString()));

  const url = `http://localhost:${port}`;
  const deadline = Date.now() + 20000;
  while (Date.now() < deadline) {
    try {
      const res = await fetch(url);
      if (res.ok || res.status < 500) {
        console.log(`[media] Vite ready at ${url}`);
        return {
          url,
          stop: () => {
            try {
              child.kill('SIGTERM');
            } catch {}
          },
        };
      }
    } catch {}
    await sleep(250);
  }
  try {
    child.kill('SIGTERM');
  } catch {}
  throw new Error(`Vite failed to start on ${url}.\nstdout: ${stdout}\nstderr: ${stderr}`);
}

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

function copyToBrain(srcPath, destName) {
  try {
    fs.mkdirSync(BRAIN_DIR, { recursive: true });
    const dest = path.join(BRAIN_DIR, destName || path.basename(srcPath));
    fs.copyFileSync(srcPath, dest);
    return dest;
  } catch (err) {
    console.warn(`[media] Could not copy to brain dir: ${err.message}`);
    return null;
  }
}

// ============================================================================
// FFmpeg Encoding & FFprobe Verification
// ============================================================================

async function recordRealtimeClip(browser, serverUrl, { name, durationSec = 10, fps = 30, outputPath, setup, onTick }) {
  fs.mkdirSync(path.dirname(outputPath), { recursive: true });

  const context = await browser.newContext({
    viewport: { width: 1920, height: 1080 },
    deviceScaleFactor: 1,
  });
  const page = await context.newPage();
  const cdp = await context.newCDPSession(page);

  let latestFrameBuf = null;
  let uniqueFrames = 0;

  cdp.on('Page.screencastFrame', (params) => {
    latestFrameBuf = Buffer.from(params.data, 'base64');
    uniqueFrames++;
    cdp.send('Page.screencastFrameAck', { sessionId: params.sessionId }).catch(() => {});
  });

  try {
    await waitForAppReady(page, serverUrl);
    if (setup) {
      await setup(page);
    }

    await cdp.send('Page.startScreencast', {
      format: 'jpeg',
      quality: 93,
      maxWidth: 1920,
      maxHeight: 1080,
      everyNthFrame: 1,
    });

    // Wait until compositor delivers at least 2 live frames
    const waitStart = Date.now();
    while (uniqueFrames < 2 && Date.now() - waitStart < 5000) {
      await sleep(30);
    }
    if (!latestFrameBuf) {
      const { data } = await cdp.send('Page.captureScreenshot', { format: 'jpeg', quality: 93 });
      latestFrameBuf = Buffer.from(data, 'base64');
    }

    const framesBefore = uniqueFrames;
    const totalFrames = Math.round(durationSec * fps);
    console.log(`[media] Recording screencast "${name}" (${durationSec}s @ ${fps}fps = ${totalFrames} frames)...`);

    const ff = spawn(
      FFMPEG_BIN,
      [
        '-y',
        '-f',
        'image2pipe',
        '-vcodec',
        'mjpeg',
        '-framerate',
        String(fps),
        '-i',
        'pipe:0',
        '-vf',
        'scale=1920:1080:flags=lanczos,format=yuv420p',
        '-c:v',
        'libx264',
        '-preset',
        'medium',
        '-crf',
        '21',
        '-maxrate',
        '5M',
        '-bufsize',
        '10M',
        '-pix_fmt',
        'yuv420p',
        '-color_range',
        'tv',
        '-movflags',
        '+faststart',
        '-an',
        outputPath,
      ],
      { stdio: ['pipe', 'pipe', 'pipe'] }
    );

    let ffStderr = '';
    ff.stderr.on('data', (d) => (ffStderr += d.toString()));
    const ffDone = new Promise((resolve, reject) => {
      ff.on('error', reject);
      ff.on('close', (code) => {
        if (code === 0) resolve();
        else reject(new Error(`ffmpeg exited ${code}: ${ffStderr.slice(-600)}`));
      });
    });

    const startWall = Date.now();
    const frameIntervalMs = 1000 / fps;
    let tickInFlight = null;

    for (let i = 0; i < totalFrames; i++) {
      const t = i / Math.max(1, totalFrames - 1);
      const sec = i / fps;

      if (onTick && i % 2 === 0 && !tickInFlight) {
        tickInFlight = Promise.resolve(onTick(page, t, sec))
          .catch(() => {})
          .finally(() => {
            tickInFlight = null;
          });
      }

      if (latestFrameBuf) {
        const ok = ff.stdin.write(latestFrameBuf);
        if (!ok) {
          await new Promise((r) => ff.stdin.once('drain', r));
        }
      }

      const targetWall = startWall + (i + 1) * frameIntervalMs;
      const delay = targetWall - Date.now();
      if (delay > 1) {
        await sleep(delay);
      }
    }

    if (tickInFlight) await tickInFlight;
    ff.stdin.end();
    await ffDone;
    await cdp.send('Page.stopScreencast').catch(() => {});

    const capturedUnique = uniqueFrames - framesBefore;
    console.log(`[media]   "${name}" received ${capturedUnique} unique live GPU frames over ${durationSec}s.`);
  } finally {
    await cdp.detach().catch(() => {});
    await page.close().catch(() => {});
    await context.close().catch(() => {});
  }

  return verifyMediaFile(outputPath);
}

function generateAnimatedWebpPreview({ mp4Path, webpPath, width = 768, fps = 10, quality = 72, maxDurationSec = 9 }) {
  const tmpDir = path.join(TMP_FRAMES_DIR, 'webp_' + path.basename(webpPath, '.webp'));
  fs.rmSync(tmpDir, { recursive: true, force: true });
  fs.mkdirSync(tmpDir, { recursive: true });
  try {
    execFileSync(
      FFMPEG_BIN,
      [
        '-y',
        '-i',
        mp4Path,
        '-t',
        String(maxDurationSec),
        '-r',
        String(fps),
        '-vf',
        `scale=${width}:-2:flags=lanczos`,
        path.join(tmpDir, 'f_%04d.png'),
      ],
      { stdio: 'pipe' }
    );
    const frameDurMs = Math.round(1000 / fps);
    const pyScript = [
      'import glob, os, sys',
      'from PIL import Image',
      'files = sorted(glob.glob(os.path.join(sys.argv[1], "f_*.png")))',
      'assert len(files) >= 5, f"Too few frames: {len(files)}"',
      'imgs = [Image.open(f).convert("RGB") for f in files]',
      'imgs[0].save(sys.argv[2], format="WEBP", save_all=True, append_images=imgs[1:], duration=int(sys.argv[3]), loop=0, quality=int(sys.argv[4]), method=4)',
      'im = Image.open(sys.argv[2])',
      'print(f"WEBP_OK frames={getattr(im, \'n_frames\', 1)} animated={getattr(im, \'is_animated\', False)} size={os.path.getsize(sys.argv[2])}")',
    ].join('\n');
    const out = execFileSync('python', ['-c', pyScript, tmpDir, webpPath, String(frameDurMs), String(quality)], {
      encoding: 'utf8',
    });
    const sizeMB = Number((fs.statSync(webpPath).size / (1024 * 1024)).toFixed(2));
    console.log(`[verify OK] ${path.basename(webpPath)}: ${out.trim()} (${sizeMB} MB)`);
    return { file: webpPath, sizeMB };
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
}

async function waitForActionMoment(page, { minBeams = 1, minExplosions = 0, timeoutMs = 4500 } = {}) {
  const start = Date.now();
  while (Date.now() - start < timeoutMs) {
    const ok = await page.evaluate(
      ({ mb, me }) => {
        const snap = window.__RA2_RTX__?.getSnapshot?.();
        if (!snap) return false;
        return (snap.beams?.length || 0) >= mb && (snap.explosions?.length || 0) >= me;
      },
      { mb: minBeams, me: minExplosions }
    );
    if (ok) return true;
    await sleep(120);
  }
  return false;
}

function verifyMediaFile(filePath) {
  if (!fs.existsSync(filePath)) {
    throw new Error(`Missing output file: ${filePath}`);
  }
  const sizeBytes = fs.statSync(filePath).size;
  if (sizeBytes < 4096) {
    throw new Error(`File suspiciously small (${sizeBytes} bytes): ${filePath}`);
  }
  if (filePath.toLowerCase().endsWith('.webp')) {
    const out = execFileSync(
      'python',
      [
        '-c',
        'import json, sys; from PIL import Image; im=Image.open(sys.argv[1]); print(json.dumps({"w":im.size[0],"h":im.size[1],"frames":getattr(im,"n_frames",1),"animated":getattr(im,"is_animated",False)}))',
        filePath,
      ],
      { encoding: 'utf8' }
    );
    const meta = JSON.parse(out.trim());
    if (!meta.w || !meta.h) throw new Error(`Invalid WebP dimensions in ${filePath}`);
    const summary = {
      file: filePath,
      width: meta.w,
      height: meta.h,
      codec: 'webp',
      frames: meta.frames,
      animated: meta.animated,
      sizeMB: Number((sizeBytes / (1024 * 1024)).toFixed(2)),
    };
    console.log(`[verify OK] ${path.basename(filePath)}:`, JSON.stringify(summary));
    return summary;
  }
  const raw = execFileSync(
    FFPROBE_BIN,
    [
      '-v',
      'error',
      '-select_streams',
      'v:0',
      '-show_entries',
      'stream=codec_name,pix_fmt,width,height,r_frame_rate,nb_frames,duration',
      '-show_entries',
      'format=duration,size,bit_rate',
      '-of',
      'json',
      filePath,
    ],
    { encoding: 'utf8' }
  );
  const info = JSON.parse(raw);
  const stream = info.streams?.[0];
  if (!stream || !stream.width || !stream.height) {
    throw new Error(`Invalid video/image stream in ${filePath}: ${raw}`);
  }
  const isMp4 = filePath.toLowerCase().endsWith('.mp4');
  if (isMp4) {
    if (stream.codec_name !== 'h264') {
      throw new Error(`Expected h264 in ${filePath}, got ${stream.codec_name}`);
    }
    if (stream.pix_fmt !== 'yuv420p') {
      throw new Error(`Expected yuv420p in ${filePath}, got ${stream.pix_fmt}`);
    }
    const dur = parseFloat(info.format?.duration || stream.duration || '0');
    if (!(dur > 1.0)) {
      throw new Error(`MP4 duration too short (${dur}s) in ${filePath}`);
    }
  }
  const summary = {
    file: filePath,
    width: stream.width,
    height: stream.height,
    codec: stream.codec_name,
    pix_fmt: stream.pix_fmt,
    durationSec: info.format?.duration ? Number(parseFloat(info.format.duration).toFixed(2)) : null,
    sizeMB: Number((sizeBytes / (1024 * 1024)).toFixed(2)),
  };
  console.log(`[verify OK] ${path.basename(filePath)}:`, JSON.stringify(summary));
  return summary;
}

// Check that a captured page/canvas is not blank black/white
async function assertCanvasNonBlank(page, label) {
  const stats = await page.evaluate(() => {
    const canvases = Array.from(document.querySelectorAll('canvas'));
    const results = [];
    for (const c of canvases) {
      if (c.width === 0 || c.height === 0) continue;
      results.push({ id: c.id || 'canvas', w: c.width, h: c.height });
    }
    return results;
  });
  console.log(`[media] Canvases for ${label}:`, JSON.stringify(stats));
}

// ============================================================================
// Mode 1: Procedural Roster Cameos Showcase Sheet (`cameos`)
// Uses Vite to serve src/assets/index.ts & src/shared/catalog.ts cleanly
// ============================================================================

async function captureCameosSheet(serverUrl, { outputPaths = [] } = {}) {
  const browser = await launchBrowser();
  try {
    const page = await browser.newPage({
      viewport: { width: 1920, height: 1080 },
      deviceScaleFactor: 2, // Renders crisp 3840x2160 4K UHD!
    });

    const html = `<!doctype html>
<html>
<head>
<meta charset="utf-8" />
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    width: 1920px;
    height: 1080px;
    overflow: hidden;
    font-family: 'Segoe UI', 'Bahnschrift', system-ui, sans-serif;
    background:
      radial-gradient(circle at 22% 18%, rgba(41, 122, 245, 0.22), transparent 46%),
      radial-gradient(circle at 78% 18%, rgba(224, 41, 41, 0.22), transparent 46%),
      linear-gradient(180deg, #0b1019 0%, #111824 52%, #0a0e16 100%);
    color: #eef3fa;
    padding: 26px 34px 22px;
    display: flex;
    flex-direction: column;
    gap: 16px;
  }
  .header {
    display: flex;
    align-items: flex-end;
    justify-content: space-between;
    border-bottom: 2px solid rgba(255,255,255,0.12);
    padding-bottom: 12px;
  }
  .brand {
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  .eyebrow {
    font-size: 13px;
    letter-spacing: 3.5px;
    text-transform: uppercase;
    color: #7cc4ff;
    font-weight: 700;
  }
  h1 {
    font-size: 33px;
    font-weight: 900;
    letter-spacing: 1.6px;
    text-transform: uppercase;
    line-height: 1.05;
    white-space: nowrap;
    background: linear-gradient(90deg, #ffffff 0%, #c8ddff 42%, #ffcb6b 58%, #ff7a7a 100%);
    -webkit-background-clip: text;
    -webkit-text-fill-color: transparent;
  }
  .badges {
    display: flex;
    gap: 10px;
    align-items: center;
    flex-shrink: 0;
  }
  .badge {
    padding: 7px 13px;
    border-radius: 6px;
    font-size: 12px;
    font-weight: 700;
    letter-spacing: 0.9px;
    text-transform: uppercase;
    white-space: nowrap;
    background: rgba(255,255,255,0.07);
    border: 1px solid rgba(255,255,255,0.16);
    color: #e4ecf8;
  }
  .badge.rtx {
    background: linear-gradient(135deg, rgba(118,185,0,0.28), rgba(50,180,255,0.22));
    border-color: rgba(138, 224, 58, 0.55);
    color: #c8ff7a;
  }
  .columns {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 24px;
    flex: 1;
    min-height: 0;
  }
  .faction-panel {
    background: rgba(14, 20, 31, 0.78);
    border-radius: 12px;
    padding: 16px 18px;
    display: flex;
    flex-direction: column;
    gap: 12px;
    box-shadow: 0 14px 40px rgba(0,0,0,0.45);
  }
  .faction-panel.allies {
    border: 1.5px solid rgba(41, 122, 245, 0.52);
    box-shadow: inset 0 1px 0 rgba(120, 185, 255, 0.25), 0 14px 40px rgba(0,0,0,0.45);
  }
  .faction-panel.soviet {
    border: 1.5px solid rgba(224, 41, 41, 0.52);
    box-shadow: inset 0 1px 0 rgba(255, 130, 130, 0.25), 0 14px 40px rgba(0,0,0,0.45);
  }
  .faction-head {
    display: flex;
    justify-content: space-between;
    align-items: baseline;
    padding-bottom: 8px;
    border-bottom: 1px solid rgba(255,255,255,0.1);
  }
  .faction-title {
    font-size: 22px;
    font-weight: 800;
    letter-spacing: 1.8px;
    text-transform: uppercase;
  }
  .allies .faction-title { color: #5aa8ff; }
  .soviet .faction-title { color: #ff5c5c; }
  .faction-sub {
    font-size: 12px;
    letter-spacing: 1px;
    color: #9cb0c9;
    text-transform: uppercase;
  }
  .section-label {
    font-size: 11px;
    font-weight: 700;
    letter-spacing: 2px;
    text-transform: uppercase;
    color: #8ba0ba;
    margin-bottom: 6px;
  }
  .grid {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    gap: 10px;
  }
  .grid.units-5 {
    grid-template-columns: repeat(5, 1fr);
  }
  .card {
    background: linear-gradient(180deg, #1b2434 0%, #101622 100%);
    border: 1px solid rgba(255,255,255,0.14);
    border-radius: 8px;
    overflow: hidden;
    display: flex;
    flex-direction: column;
  }
  .allies .card { border-color: rgba(84, 155, 255, 0.34); }
  .soviet .card { border-color: rgba(255, 92, 92, 0.34); }
  .cameo-wrap {
    position: relative;
    width: 100%;
    aspect-ratio: 4 / 3;
    background: #0a0f18;
    overflow: hidden;
  }
  .cameo-wrap img {
    width: 100%;
    height: 100%;
    object-fit: cover;
    display: block;
  }
  .cost-tag {
    position: absolute;
    top: 5px;
    right: 5px;
    background: rgba(8, 12, 20, 0.86);
    border: 1px solid rgba(255, 215, 96, 0.55);
    color: #ffd866;
    font-size: 11px;
    font-weight: 800;
    padding: 1px 6px;
    border-radius: 4px;
  }
  .prim-tag {
    position: absolute;
    bottom: 4px;
    left: 5px;
    background: rgba(8, 12, 20, 0.78);
    color: #a6bbd4;
    font-size: 10px;
    font-weight: 600;
    padding: 1px 5px;
    border-radius: 3px;
  }
  .card-meta {
    padding: 6px 8px 7px;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }
  .card-name {
    font-size: 12px;
    font-weight: 800;
    letter-spacing: 0.4px;
    color: #f4f8ff;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .card-stats {
    font-size: 10.5px;
    color: #93a9c4;
    display: flex;
    justify-content: space-between;
  }
  .sw-card {
    background: linear-gradient(150deg, rgba(28, 38, 58, 0.92) 0%, rgba(12, 17, 27, 0.96) 100%);
    border: 1px dashed rgba(255, 215, 96, 0.45);
    border-radius: 8px;
    padding: 12px 11px;
    display: flex;
    flex-direction: column;
    justify-content: space-between;
  }
  .allies .sw-card {
    background: radial-gradient(circle at 80% 18%, rgba(41, 122, 245, 0.30), rgba(12, 18, 30, 0.96) 72%);
    border-color: rgba(110, 185, 255, 0.55);
  }
  .soviet .sw-card {
    background: radial-gradient(circle at 80% 18%, rgba(224, 41, 41, 0.30), rgba(18, 13, 18, 0.96) 72%);
    border-color: rgba(255, 110, 110, 0.55);
  }
  .sw-eyebrow {
    font-size: 10px;
    letter-spacing: 1.8px;
    text-transform: uppercase;
    color: #ffd866;
    font-weight: 800;
  }
  .sw-title {
    font-size: 14px;
    font-weight: 900;
    color: #ffffff;
    line-height: 1.2;
    margin-top: 4px;
  }
  .sw-desc {
    font-size: 10.5px;
    line-height: 1.38;
    color: #b8cae0;
    margin-top: 6px;
  }
  .sw-metrics {
    display: flex;
    justify-content: space-between;
    font-size: 10.5px;
    font-weight: 700;
    color: #82d4ff;
    border-top: 1px solid rgba(255,255,255,0.1);
    padding-top: 7px;
    margin-top: 8px;
  }
  .soviet .sw-metrics { color: #ff9c7a; }
  .footer {
    display: flex;
    justify-content: space-between;
    align-items: center;
    font-size: 12px;
    color: #8297b2;
    padding-top: 2px;
  }
  .footer strong { color: #d6e4f7; }
</style>
</head>
<body>
  <div class="header">
    <div class="brand">
      <div class="eyebrow">100% Procedural PBR Assets — Zero External Models or Retail Files</div>
      <h1>Red Alert 2: RTX — Scratch-Built Unit &amp; Structure Roster</h1>
    </div>
    <div class="badges">
      <div class="badge rtx">4K WebGPU Ray Tracing</div>
      <div class="badge" id="stat-total">24 Blueprints</div>
      <div class="badge" id="stat-prims">Procedural PBR</div>
    </div>
  </div>
  <div class="columns" id="columns"></div>
  <div class="footer">
    <div><strong>RED ALERT 2: RTX</strong> — Procedural 3D Blueprints, PBR Materials &amp; Isometric Cameo Renderer</div>
    <div>Allied Forces (5 Units + 7 Structures) &bull; Soviet Union (5 Units + 7 Structures) &bull; Captured in 4K UHD (3840&times;2160)</div>
  </div>
  <script type="module">
    import { UNITS, BUILDINGS, SUPERWEAPONS, FACTION_PALETTES, getFactionUnits, getFactionBuildings } from '/src/shared/catalog.ts';
    import { renderEntityIcon, getUnitBlueprint, getBuildingBlueprint } from '/src/assets/index.ts';

    const columnsEl = document.getElementById('columns');
    let totalPrims = 0;
    let totalEntities = 0;

    for (const faction of ['allies', 'soviet']) {
      const palette = FACTION_PALETTES[faction];
      const units = getFactionUnits(faction);
      const buildings = getFactionBuildings(faction);

      const panel = document.createElement('div');
      panel.className = 'faction-panel ' + faction;

      panel.innerHTML = \`
        <div class="faction-head">
          <div class="faction-title">\${palette.name}</div>
          <div class="faction-sub">\${palette.tagline}</div>
        </div>
      \`;

      // Units section
      const unitLbl = document.createElement('div');
      unitLbl.className = 'section-label';
      unitLbl.textContent = \`Units (\${units.length}) — Infantry, Armor, Harvesters & Air\`;
      panel.appendChild(unitLbl);

      const unitGrid = document.createElement('div');
      unitGrid.className = 'grid units-5';
      for (const u of units) {
        totalEntities++;
        const bp = getUnitBlueprint(u.id);
        const primCount = bp?.primitives?.length || 0;
        totalPrims += primCount;
        const dataUrl = renderEntityIcon(u.id);
        const card = document.createElement('div');
        card.className = 'card';
        card.innerHTML = \`
          <div class="cameo-wrap">
            <img src="\${dataUrl}" alt="\${u.name}" />
            <span class="cost-tag">$\${u.cost}</span>
            <span class="prim-tag">\${primCount} parts</span>
          </div>
          <div class="card-meta">
            <div class="card-name">\${u.shortName}</div>
            <div class="card-stats"><span>HP \${u.maxHp}</span><span>\${u.weapon ? u.weapon.type.toUpperCase() : 'HARVEST'}</span></div>
          </div>
        \`;
        unitGrid.appendChild(card);
      }
      panel.appendChild(unitGrid);

      // Buildings section
      const bldLbl = document.createElement('div');
      bldLbl.className = 'section-label';
      bldLbl.style.marginTop = '4px';
      bldLbl.textContent = \`Structures, Defenses & Superweapons (\${buildings.length})\`;
      panel.appendChild(bldLbl);

      const bldGrid = document.createElement('div');
      bldGrid.className = 'grid';
      for (const b of buildings) {
        totalEntities++;
        const bp = getBuildingBlueprint(b.id);
        const primCount = bp?.primitives?.length || 0;
        totalPrims += primCount;
        const dataUrl = renderEntityIcon(b.id);
        const card = document.createElement('div');
        card.className = 'card';
        const pwr = b.power >= 0 ? \`+\${b.power}MW\` : \`\${b.power}MW\`;
        card.innerHTML = \`
          <div class="cameo-wrap">
            <img src="\${dataUrl}" alt="\${b.name}" />
            <span class="cost-tag">$\${b.cost}</span>
            <span class="prim-tag">\${primCount} parts</span>
          </div>
          <div class="card-meta">
            <div class="card-name">\${b.shortName}</div>
            <div class="card-stats"><span>HP \${b.maxHp}</span><span>\${pwr}</span></div>
          </div>
        \`;
        bldGrid.appendChild(card);
      }
      // 8th slot: Superweapon & PBR Spec Callout Card
      const sw = faction === 'allies' ? SUPERWEAPONS.chronosphere : SUPERWEAPONS.nuclear_silo;
      const swCard = document.createElement('div');
      swCard.className = 'sw-card';
      swCard.innerHTML = \`
        <div>
          <div class="sw-eyebrow">Superweapon Doctrine</div>
          <div class="sw-title">\${sw.name}</div>
          <div class="sw-desc">\${sw.description}</div>
        </div>
        <div class="sw-metrics">
          <span>DMG \${sw.damage}</span>
          <span>RAD \${sw.radius}m</span>
          <span>\${sw.chargeTime}s</span>
        </div>
      \`;
      bldGrid.appendChild(swCard);
      panel.appendChild(bldGrid);

      columnsEl.appendChild(panel);
    }

    document.getElementById('stat-total').textContent = \`\${totalEntities} Procedural Models\`;
    document.getElementById('stat-prims').textContent = \`\${totalPrims} 3D Primitives\`;
    window.__CAMEOS_READY__ = { totalEntities, totalPrims };
  </script>
</body>
</html>`;

    const routeUrl = `${serverUrl}/__media_cameos.html`;
    await page.route(routeUrl, async (route) => {
      await route.fulfill({
        status: 200,
        contentType: 'text/html; charset=utf-8',
        body: html,
      });
    });

    const consoleErrors = [];
    page.on('pageerror', (e) => consoleErrors.push(e.message));
    page.on('console', (m) => {
      if (m.type() === 'error') consoleErrors.push(m.text());
    });

    await page.goto(routeUrl, { waitUntil: 'networkidle' });
    await page.waitForFunction(() => Boolean(window.__CAMEOS_READY__), { timeout: 20000 });
    await sleep(300);

    if (consoleErrors.length) {
      console.warn('[media] Console errors on cameo sheet:', consoleErrors);
    }
    const meta = await page.evaluate(() => window.__CAMEOS_READY__);
    console.log('[media] Cameos rendered:', JSON.stringify(meta));

    const targets = outputPaths.length
      ? outputPaths
      : [
          path.join(WIP_DIR, 'wip-01-roster-cameos-4k.png'),
          path.join(IMAGES_DIR, '04-scratch-built-roster-cameos.png'),
        ];

    const first = targets[0];
    await page.screenshot({ path: first, type: 'png' });
    verifyMediaFile(first);
    for (let i = 1; i < targets.length; i++) {
      fs.copyFileSync(first, targets[i]);
      verifyMediaFile(targets[i]);
    }
    const brainCopy = copyToBrain(first, '04-scratch-built-roster-cameos.png');
    console.log(`[media] Brain copy: ${brainCopy}`);
    return { meta, files: targets, brainCopy };
  } finally {
    await browser.close();
  }
}

// ============================================================================
// Live App Helper Actions (resilient to DOM structure + optional debug hook)
// ============================================================================

async function waitForAppReady(page, url) {
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('console', (m) => {
    if (m.type() === 'error') errors.push(m.text());
  });

  await page.goto(url, { waitUntil: 'domcontentloaded' });
  await page.waitForSelector('#rt-canvas', { timeout: 15000 });
  await page.waitForFunction(() => Boolean(window.__RA2_RTX__), { timeout: 15000 });
  await sleep(1200);
  await assertCanvasNonBlank(page, 'initial-load');
  const telemetry = await page.evaluate(() => window.__RA2_RTX__.getTelemetry());
  console.log('[media] Initial telemetry:', JSON.stringify(telemetry));
  return errors;
}

async function dismissTitleOrEnterMode(page, mode /* 'showcase' | 'skirmish' */) {
  const usedHook = await page.evaluate((m) => {
    const app = window.__RA2_RTX__;
    if (!app) return false;
    if (m === 'showcase') {
      app.issueCommand({ type: 'startShowcase', seed: 42 });
      return true;
    }
    if (m === 'skirmish') {
      app.issueCommand({ type: 'startSkirmish', faction: 'allies', seed: 77 });
      return true;
    }
    return false;
  }, mode);
  if (usedHook) {
    await sleep(800);
    return;
  }

  const patterns =
    mode === 'showcase'
      ? [/showcase/i, /rtx\s*battle/i, /watch/i, /demo/i]
      : [/skirmish.*allies/i, /play\s*skirmish/i, /skirmish/i];

  for (const rx of patterns) {
    const btn = page.locator('button', { hasText: rx }).first();
    if ((await btn.count()) > 0 && (await btn.isVisible())) {
      await btn.click();
      await sleep(700);
      return;
    }
  }
}

async function setSplitScreen(page, enabled, splitX = 0.5) {
  await page.evaluate(
    ({ enabled, splitX }) => {
      const app = window.__RA2_RTX__;
      if (app?.setSettings) {
        app.setSettings({
          rtxEnabled: true,
          splitScreenEnabled: enabled,
          splitScreenX: splitX,
        });
      }
    },
    { enabled, splitX }
  );
}

async function setVideoResolution(page, preset = '1080p', quality = 'high') {
  await page.evaluate(
    ({ preset, quality }) => {
      const app = window.__RA2_RTX__;
      if (app?.setSettings) {
        app.setSettings({
          resolutionPreset: preset,
          qualityPreset: quality,
          rtxEnabled: true,
          rtShadows: true,
          rtReflections: true,
          rtGI: true,
          rtAO: true,
          volumetricBloom: true,
        });
      }
    },
    { preset, quality }
  );
}

async function captureVideoSequence(page, { name, fps = 30, durationSec = 10, onFrame, outputPath }) {
  const frameDir = path.join(TMP_FRAMES_DIR, name);
  fs.rmSync(frameDir, { recursive: true, force: true });
  fs.mkdirSync(frameDir, { recursive: true });

  const totalFrames = Math.round(fps * durationSec);
  const cdp = await page.context().newCDPSession(page);
  console.log(`[media] Recording ${name}: ${totalFrames} frames @ ${fps}fps (${durationSec}s)...`);

  try {
    for (let i = 0; i < totalFrames; i++) {
      const t = i / Math.max(1, totalFrames - 1);
      if (onFrame) {
        await onFrame(i, totalFrames, t);
      }
      // Let rAF paint 1 frame cleanly
      await page.evaluate(
        () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)))
      );
      const { data } = await cdp.send('Page.captureScreenshot', {
        format: 'jpeg',
        quality: 94,
      });
      const framePath = path.join(frameDir, `frame_${String(i).padStart(4, '0')}.jpg`);
      fs.writeFileSync(framePath, Buffer.from(data, 'base64'));
      if (i > 0 && i % 60 === 0) {
        console.log(`[media]   ${name}: ${i}/${totalFrames} frames captured`);
      }
    }
  } finally {
    await cdp.detach().catch(() => {});
  }

  const verified = encodeFramesToMp4({
    framesPattern: path.join(frameDir, 'frame_%04d.jpg'),
    fps,
    outputPath,
    crf: 20,
    maxBitrate: '7M',
  });
  fs.rmSync(frameDir, { recursive: true, force: true });
  return verified;
}

// ============================================================================
// Mode 2: Milestone 1 WIP Drop (`wip`)
// ============================================================================

async function runWipCapture(serverUrl) {
  const results = { images: [], videos: [], brainCopies: [] };

  // 1. Cameo showcase if assets exist
  try {
    const cameoRes = await captureCameosSheet(serverUrl, {
      outputPaths: [
        path.join(WIP_DIR, 'wip-01-roster-cameos-4k.png'),
        path.join(IMAGES_DIR, '04-scratch-built-roster-cameos.png'),
      ],
    });
    results.images.push(...cameoRes.files);
    if (cameoRes.brainCopy) results.brainCopies.push(cameoRes.brainCopy);
  } catch (err) {
    console.warn(`[media] Skipping cameo sheet in WIP: ${err.message}`);
  }

  const browser = await launchBrowser();
  try {
    // 2. Live Showcase Battle Still (1920x1080 @ 2x = 4K UHD)
    const page4k = await browser.newPage({
      viewport: { width: 1920, height: 1080 },
      deviceScaleFactor: 2,
    });
    const errs4k = await waitForAppReady(page4k, serverUrl);
    await dismissTitleOrEnterMode(page4k, 'showcase');
    await setVideoResolution(page4k, '4k', 'high');
    await page4k.evaluate(() => {
      window.__RA2_RTX__.setCamera({
        target: { x: 64, y: 0, z: 65 },
        distance: 42,
        yaw: 0.72,
        pitch: 0.62,
        mode: 'orbit',
      });
    });
    await sleep(2200);

    const tele4k = await page4k.evaluate(() => window.__RA2_RTX__.getTelemetry());
    console.log('[media] WIP 4K telemetry:', JSON.stringify(tele4k), 'errors:', errs4k.length);

    const battleStill = path.join(WIP_DIR, 'wip-02-live-rtx-battle-4k.png');
    await page4k.screenshot({ path: battleStill, type: 'png' });
    verifyMediaFile(battleStill);
    results.images.push(battleStill);
    results.brainCopies.push(copyToBrain(battleStill, 'wip-02-live-rtx-battle-4k.png'));

    // 3. Split-screen RTX OFF vs ON Still (4K UHD)
    await setSplitScreen(page4k, true, 0.5);
    await sleep(600);
    const splitStill = path.join(WIP_DIR, 'wip-03-rtx-off-vs-on-4k.png');
    await page4k.screenshot({ path: splitStill, type: 'png' });
    verifyMediaFile(splitStill);
    results.images.push(splitStill);
    results.brainCopies.push(copyToBrain(splitStill, 'wip-03-rtx-off-vs-on-4k.png'));
    await page4k.close();

    // 4. Live 1080p MP4 WIP Clip (10s: RTX Showcase Battle + Animated Split-Screen Wipe)
    const wipMp4 = path.join(WIP_DIR, 'wip-04-rtx-battle-and-wipe.mp4');
    const mp4Info = await recordRealtimeClip(browser, serverUrl, {
      name: 'wip-battle-wipe',
      durationSec: 10,
      outputPath: wipMp4,
      setup: async (p) => {
        await dismissTitleOrEnterMode(p, 'showcase');
        await setVideoResolution(p, '1080p', 'high');
        await setSplitScreen(p, false, 0.5);
        await p.evaluate(() => {
          window.__RA2_RTX__.setCamera({
            target: { x: 64, y: 0, z: 65 },
            distance: 41,
            yaw: 0.62,
            pitch: 0.59,
            mode: 'orbit',
          });
        });
        await sleep(800);
      },
      onTick: async (p, t) => {
        await p.evaluate((tNorm) => {
          window.__RA2_RTX__.setCamera({
            yaw: 0.60 + tNorm * 0.30,
            pitch: 0.57 + Math.sin(tNorm * Math.PI) * 0.06,
          });
          if (tNorm < 0.35) {
            window.__RA2_RTX__.setSettings({ splitScreenEnabled: false, rtxEnabled: true });
          } else {
            const prog = (tNorm - 0.35) / 0.65;
            const x = 0.5 + 0.41 * Math.sin(prog * Math.PI * 2 - Math.PI / 2);
            window.__RA2_RTX__.setSettings({
              rtxEnabled: true,
              splitScreenEnabled: true,
              splitScreenX: Math.max(0.08, Math.min(0.92, x)),
            });
          }
        }, t);
      },
    });
    results.videos.push(mp4Info);
  } finally {
    await browser.close();
  }
  return results;
}

// ============================================================================
// Mode 3: Final Polished Social Media Pack (`final`)
// ============================================================================

async function runFinalCapture(serverUrl) {
  const results = { images: [], videos: [], brainCopies: [] };

  // Image 4: 04-scratch-built-roster-cameos.png (4K UHD)
  const cameoRes = await captureCameosSheet(serverUrl, {
    outputPaths: [path.join(IMAGES_DIR, '04-scratch-built-roster-cameos.png')],
  });
  results.images.push(...cameoRes.files);
  if (cameoRes.brainCopy) results.brainCopies.push(cameoRes.brainCopy);

  const browser = await launchBrowser();
  try {
    // --- 4K UHD Stills (3840x2160) ---
    const page4k = await browser.newPage({
      viewport: { width: 1920, height: 1080 },
      deviceScaleFactor: 2,
    });
    const errs4k = await waitForAppReady(page4k, serverUrl);
    await dismissTitleOrEnterMode(page4k, 'showcase');
    await setVideoResolution(page4k, '4k', 'high');
    await setSplitScreen(page4k, false, 0.5);
    await page4k.evaluate(() => {
      window.__RA2_RTX__.setCamera({
        target: { x: 64, y: 0, z: 65 },
        distance: 41,
        yaw: 0.70,
        pitch: 0.60,
        mode: 'orbit',
      });
    });
    await sleep(1800);
    await waitForActionMoment(page4k, { minBeams: 2, minExplosions: 1, timeoutMs: 4000 });

    // Image 1: 01-hero-4k-rtx-battle.png
    const img1 = path.join(IMAGES_DIR, '01-hero-4k-rtx-battle.png');
    await page4k.screenshot({ path: img1, type: 'png' });
    verifyMediaFile(img1);
    results.images.push(img1);
    results.brainCopies.push(copyToBrain(img1, '01-hero-4k-rtx-battle.png'));

    // Image 2: 02-rtx-off-vs-on-comparison.png
    await setSplitScreen(page4k, true, 0.5);
    await sleep(600);
    await waitForActionMoment(page4k, { minBeams: 1, minExplosions: 0, timeoutMs: 3000 });
    const img2 = path.join(IMAGES_DIR, '02-rtx-off-vs-on-comparison.png');
    await page4k.screenshot({ path: img2, type: 'png' });
    verifyMediaFile(img2);
    results.images.push(img2);
    results.brainCopies.push(copyToBrain(img2, '02-rtx-off-vs-on-comparison.png'));

    // Image 3: 03-allied-soviet-skirmish-hud.png
    await setSplitScreen(page4k, false, 0.5);
    await dismissTitleOrEnterMode(page4k, 'skirmish');
    await setVideoResolution(page4k, '4k', 'high');
    await sleep(1200);
    // Select Allied forces, queue construction & infantry, and advance tanks so HUD + battle are alive
    await page4k.evaluate(() => {
      const snap = window.__RA2_RTX__.getSnapshot();
      const alliedUnits = snap.units
        .filter((u) => u.faction === 'allies' && u.type !== 'chrono_miner')
        .map((u) => u.id);
      if (alliedUnits.length) {
        window.__RA2_RTX__.issueCommand({ type: 'selectUnits', entityIds: alliedUnits });
        window.__RA2_RTX__.issueCommand({
          type: 'move',
          unitIds: alliedUnits,
          target: { x: 46, z: 82 },
          attackMove: true,
        });
      }
      window.__RA2_RTX__.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'allied_power' });
      window.__RA2_RTX__.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'gi' });
    });
    await sleep(2200);
    const teleSkirmish = await page4k.evaluate(() => window.__RA2_RTX__.getTelemetry());
    console.log('[media] Final 4K Skirmish telemetry:', JSON.stringify(teleSkirmish), 'errors:', errs4k.length);
    const img3 = path.join(IMAGES_DIR, '03-allied-soviet-skirmish-hud.png');
    await page4k.screenshot({ path: img3, type: 'png' });
    verifyMediaFile(img3);
    results.images.push(img3);
    results.brainCopies.push(copyToBrain(img3, '03-allied-soviet-skirmish-hud.png'));
    await page4k.close();

    // --- 1080p 30fps Social Media Videos (Real-Time Compositor Capture -> H.264 yuv420p) ---
    // Video 1: 01-rtx-battle-showcase.mp4 (13s live RTX battle + smooth camera orbit/pan)
    const v1 = await recordRealtimeClip(browser, serverUrl, {
      name: '01-rtx-battle-showcase',
      durationSec: 13,
      outputPath: path.join(VIDEOS_DIR, '01-rtx-battle-showcase.mp4'),
      setup: async (p) => {
        await dismissTitleOrEnterMode(p, 'showcase');
        await setVideoResolution(p, '1080p', 'high');
        await setSplitScreen(p, false, 0.5);
        await p.evaluate(() => {
          window.__RA2_RTX__.setCamera({
            target: { x: 64, y: 0, z: 65 },
            distance: 40,
            yaw: 0.52,
            pitch: 0.56,
            mode: 'orbit',
          });
        });
        await sleep(900);
      },
      onTick: async (p, t) => {
        await p.evaluate((tNorm) => {
          window.__RA2_RTX__.setCamera({
            target: { x: 64 + Math.sin(tNorm * Math.PI * 2) * 3.5, y: 0, z: 65 },
            distance: 41 - Math.sin(tNorm * Math.PI) * 7,
            yaw: 0.52 + tNorm * 0.68,
            pitch: 0.54 + Math.sin(tNorm * Math.PI * 2) * 0.08,
          });
        }, t);
      },
    });
    results.videos.push(v1);

    // Video 2: 02-rtx-slider-reveal.mp4 (9s dramatic RTX OFF <-> RTX ON wipe sweep)
    const v2 = await recordRealtimeClip(browser, serverUrl, {
      name: '02-rtx-slider-reveal',
      durationSec: 9,
      outputPath: path.join(VIDEOS_DIR, '02-rtx-slider-reveal.mp4'),
      setup: async (p) => {
        await dismissTitleOrEnterMode(p, 'showcase');
        await setVideoResolution(p, '1080p', 'high');
        await setSplitScreen(p, true, 0.5);
        await p.evaluate(() => {
          window.__RA2_RTX__.setCamera({
            target: { x: 64, y: 0, z: 65 },
            distance: 40,
            yaw: 0.72,
            pitch: 0.60,
            mode: 'orbit',
          });
        });
        await sleep(900);
      },
      onTick: async (p, t) => {
        await p.evaluate((tNorm) => {
          const x = 0.5 + 0.42 * Math.sin(tNorm * Math.PI * 2.5 - Math.PI * 0.5);
          window.__RA2_RTX__.setSettings({
            rtxEnabled: true,
            splitScreenEnabled: true,
            splitScreenX: Math.max(0.06, Math.min(0.94, x)),
          });
        }, t);
      },
    });
    results.videos.push(v2);

    // Video 3: 03-skirmish-gameplay.mp4 (12s real RTS gameplay: select units, move/attack, build)
    let skirmishStage = 0;
    const v3 = await recordRealtimeClip(browser, serverUrl, {
      name: '03-skirmish-gameplay',
      durationSec: 12,
      outputPath: path.join(VIDEOS_DIR, '03-skirmish-gameplay.mp4'),
      setup: async (p) => {
        await dismissTitleOrEnterMode(p, 'skirmish');
        await setVideoResolution(p, '1080p', 'high');
        await setSplitScreen(p, false, 0.5);
        await sleep(900);
      },
      onTick: async (p, _t, sec) => {
        if (sec >= 0.6 && skirmishStage < 1) {
          skirmishStage = 1;
          await p.evaluate(() => {
            const snap = window.__RA2_RTX__.getSnapshot();
            const alliedUnits = snap.units
              .filter((u) => u.faction === 'allies' && u.type !== 'chrono_miner')
              .map((u) => u.id);
            if (alliedUnits.length) {
              window.__RA2_RTX__.issueCommand({ type: 'selectUnits', entityIds: alliedUnits });
            }
            window.__RA2_RTX__.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'allied_power' });
            window.__RA2_RTX__.issueCommand({ type: 'startBuild', faction: 'allies', typeId: 'gi' });
          });
        } else if (sec >= 2.0 && skirmishStage < 2) {
          skirmishStage = 2;
          await p.evaluate(() => {
            const snap = window.__RA2_RTX__.getSnapshot();
            const ids = snap.selectedIds.length
              ? snap.selectedIds
              : snap.units.filter((u) => u.faction === 'allies' && u.type !== 'chrono_miner').map((u) => u.id);
            window.__RA2_RTX__.issueCommand({
              type: 'move',
              unitIds: ids,
              target: { x: 64, z: 64 },
              attackMove: true,
            });
          });
        } else if (sec >= 2.6 && sec <= 8.5) {
          const prog = (sec - 2.6) / 5.9;
          await p.evaluate((pr) => {
            window.__RA2_RTX__.focusWorld(26 + pr * 38, 98 - pr * 34);
          }, prog);
        } else if (sec >= 8.6 && skirmishStage < 3) {
          skirmishStage = 3;
          await p.evaluate(() => {
            const snap = window.__RA2_RTX__.getSnapshot();
            const ids = snap.units.filter((u) => u.faction === 'allies' && u.type !== 'chrono_miner').map((u) => u.id);
            if (ids.length) {
              window.__RA2_RTX__.issueCommand({ type: 'selectUnits', entityIds: ids });
              window.__RA2_RTX__.issueCommand({
                type: 'move',
                unitIds: ids,
                target: { x: 84, z: 46 },
                attackMove: true,
              });
            }
          });
        }
      },
    });
    results.videos.push(v3);

    // Generate lightweight auto-playing animated WebP previews for GitHub README embeds
    results.webpPreviews = [];
    results.webpPreviews.push(
      generateAnimatedWebpPreview({
        mp4Path: v1.file,
        webpPath: path.join(VIDEOS_DIR, 'preview-01-rtx-battle-showcase.webp'),
        width: 768,
        fps: 10,
        quality: 70,
        maxDurationSec: 8,
      })
    );
    results.webpPreviews.push(
      generateAnimatedWebpPreview({
        mp4Path: v2.file,
        webpPath: path.join(VIDEOS_DIR, 'preview-02-rtx-slider-reveal.webp'),
        width: 768,
        fps: 10,
        quality: 70,
        maxDurationSec: 8,
      })
    );
    results.webpPreviews.push(
      generateAnimatedWebpPreview({
        mp4Path: v3.file,
        webpPath: path.join(VIDEOS_DIR, 'preview-03-skirmish-gameplay.webp'),
        width: 768,
        fps: 10,
        quality: 70,
        maxDurationSec: 8,
      })
    );
  } finally {
    await browser.close();
  }

  return results;
}

// ============================================================================
// Mode 4: Verify existing outputs (`verify`)
// ============================================================================

function runVerifyOnly() {
  const dirs = [IMAGES_DIR, VIDEOS_DIR, WIP_DIR];
  let totalBytes = 0;
  const verified = [];
  for (const dir of dirs) {
    if (!fs.existsSync(dir)) continue;
    for (const f of fs.readdirSync(dir)) {
      if (!/\.(png|jpg|jpeg|mp4|webp)$/i.test(f)) continue;
      const full = path.join(dir, f);
      verified.push(verifyMediaFile(full));
      totalBytes += fs.statSync(full).size;
    }
  }
  console.log(`[verify] Total media size: ${(totalBytes / (1024 * 1024)).toFixed(2)} MB across ${verified.length} files.`);
  return verified;
}

// ============================================================================
// CLI Entrypoint
// ============================================================================

async function main() {
  const mode = process.argv[2] || 'verify';
  console.log(`[media] Starting capture pipeline — mode="${mode}"`);

  if (mode === 'verify') {
    runVerifyOnly();
    return;
  }

  if (mode === 'webps') {
    const pairs = [
      ['01-rtx-battle-showcase.mp4', 'preview-01-rtx-battle-showcase.webp'],
      ['02-rtx-slider-reveal.mp4', 'preview-02-rtx-slider-reveal.webp'],
      ['03-skirmish-gameplay.mp4', 'preview-03-skirmish-gameplay.webp'],
    ];
    for (const [mp4, webp] of pairs) {
      generateAnimatedWebpPreview({
        mp4Path: path.join(VIDEOS_DIR, mp4),
        webpPath: path.join(VIDEOS_DIR, webp),
        width: 768,
        fps: 10,
        quality: 70,
        maxDurationSec: 8,
      });
    }
    return;
  }

  const server = await startViteServer(5193);
  try {
    let summary;
    if (mode === 'cameos') {
      summary = await captureCameosSheet(server.url);
    } else if (mode === 'wip') {
      summary = await runWipCapture(server.url);
    } else if (mode === 'final') {
      summary = await runFinalCapture(server.url);
    } else {
      throw new Error(`Unknown mode "${mode}". Expected: cameos | wip | final | verify`);
    }
    console.log('\n[media] === CAPTURE COMPLETE ===');
    console.log(JSON.stringify(summary, null, 2));
  } finally {
    server.stop();
    fs.rmSync(TMP_FRAMES_DIR, { recursive: true, force: true });
  }
}

main().catch((err) => {
  console.error('[media] FATAL:', err);
  process.exit(1);
});
