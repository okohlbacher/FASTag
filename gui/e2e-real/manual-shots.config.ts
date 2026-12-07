// The manual's screenshots (manual-shots.spec.ts): the e2e build, its
// Setup driven as a user would, every run, probe and spectrum dump done by
// the real CLI (FASTAG_BIN). Not a check: it writes doc/images/manual-*.png
// into SHOTS_DIR. CI only (gui-matrix.yml, dispatch input screenshots):
// Chromium on Linux, WebKit on macOS (the shipped look).
//
//   npm run build:e2e && FASTAG_BIN=<FASTag> MANUAL_DATA=<dir> MANUAL_WORK=<dir> SHOTS_DIR=<dir> \
//     npx playwright test -c e2e-real/manual-shots.config.ts --project chromium
import { defineConfig, devices } from '@playwright/test'
import { fileURLToPath } from 'node:url'

const gui = fileURLToPath(new URL('..', import.meta.url))
const PORT = Number(process.env.E2E_PORT || 4185)
// The app's default window (tauri.conf.json), at 2x like the Retina captures the manual had.
const size = { viewport: { width: 1200, height: 800 }, deviceScaleFactor: 2 }

export default defineConfig({
  testDir: '.',
  testMatch: 'manual-shots.spec.ts',
  outputDir: './test-results-shots',
  // One worker: the two tests share nothing, but the PXD000001 run is long and
  // a WebKit window capture on the studio goes through WindowServer.
  workers: 1,
  fullyParallel: false,
  forbidOnly: !!process.env.CI,
  retries: 0,
  timeout: 45 * 60_000,
  globalTimeout: 75 * 60_000,
  expect: { timeout: 15_000 },
  reporter: [['list'], ['html', { open: 'never', outputFolder: './playwright-report-shots' }]],
  use: {
    baseURL: `http://127.0.0.1:${PORT}`,
    colorScheme: 'light',
    trace: 'retain-on-failure',
    screenshot: 'only-on-failure',
    video: 'off',
    actionTimeout: 15_000,
    navigationTimeout: 30_000
  },
  projects: [
    { name: 'chromium', use: { ...devices['Desktop Chrome'], ...size } },
    { name: 'webkit', use: { ...devices['Desktop Safari'], ...size } }
  ],
  webServer: {
    command: `npx vite preview --outDir dist-e2e --host 127.0.0.1 --port ${PORT} --strictPort`,
    cwd: gui,
    url: `http://127.0.0.1:${PORT}/`,
    reuseExistingServer: !process.env.CI,
    timeout: 60_000
  }
})
