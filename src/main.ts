// ============================================================================
// Red Alert 2: RTX — Application Entry Point
// ============================================================================

import { GameController } from './app/GameController';

async function bootstrap(): Promise<void> {
  const controller = new GameController();
  try {
    await controller.start();
  } catch (err) {
    console.error('[Red Alert 2: RTX] Failed to start:', err);
    const root = document.getElementById('hud-root');
    if (root) {
      root.innerHTML = `
        <div style="position:fixed;inset:0;display:flex;align-items:center;justify-content:center;background:#070a10;color:#eaf1ff;font-family:system-ui,sans-serif;padding:24px;text-align:center;">
          <div style="max-width:520px;border:1px solid rgba(255,80,90,0.45);background:#101724;padding:24px;border-radius:8px;">
            <h2 style="margin:0 0 10px;color:#ff4d5a;letter-spacing:0.08em;">RED ALERT 2: RTX — INITIALIZATION ERROR</h2>
            <p style="margin:0;color:#b8c7e0;font-size:14px;">${String(err instanceof Error ? err.message : err)}</p>
          </div>
        </div>
      `;
    }
  }
}

void bootstrap();
