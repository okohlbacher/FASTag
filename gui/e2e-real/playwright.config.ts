// The real-output replay (replay.spec.ts) on the e2e build, Chromium and
// WebKit: the views checked against files the real CLI wrote on this
// machine (REPLAY_DIR, from test/spec/specrun.py --replay-out).
//
//   npm run build:e2e && REPLAY_DIR=<dir> npx playwright test -c e2e-real
import { defineConfig, devices } from '@playwright/test'
import { fileURLToPath } from 'node:url'

const gui = fileURLToPath(new URL('..', import.meta.url))
const PORT = Number(process.env.E2E_PORT || 4183)
// A local run on macOS: Chromium only, 2 workers, bounded (see e2e-web/playwright.config.ts).
const LOCAL_MAC = process.platform === 'darwin' && !process.env.CI
const WITH_WEBKIT = !LOCAL_MAC || process.env.E2E_WEBKIT === '1'

export default defineConfig({
  testDir: '.',
  testMatch: 'replay.spec.ts',
  outputDir: './test-results',
  fullyParallel: true,
  forbidOnly: !!process.env.CI,
  // One retry on CI, reported flaky (the JSON report keeps it); none locally.
  retries: process.env.CI ? 1 : 0,
  workers: LOCAL_MAC ? 2 : undefined,
  timeout: 60_000,
  globalTimeout: 30 * 60_000,
  expect: { timeout: 8_000 },
  reporter: [
    ['list'],
    ['json', { outputFile: process.env.REPLAY_JSON || './test-results/replay.json' }],
    ['html', { open: 'never', outputFolder: './playwright-report' }]
  ],
  use: {
    baseURL: `http://127.0.0.1:${PORT}`,
    viewport: { width: 1200, height: 800 },
    trace: 'retain-on-failure',
    screenshot: 'only-on-failure',
    video: 'off',
    actionTimeout: 10_000,
    navigationTimeout: 15_000
  },
  projects: [
    { name: 'chromium', use: { ...devices['Desktop Chrome'], viewport: { width: 1200, height: 800 } } },
    ...(WITH_WEBKIT
      ? [{ name: 'webkit', use: { ...devices['Desktop Safari'], viewport: { width: 1200, height: 800 } } }]
      : [])
  ],
  webServer: {
    command: `npx vite preview --outDir dist-e2e --host 127.0.0.1 --port ${PORT} --strictPort`,
    cwd: gui,
    url: `http://127.0.0.1:${PORT}/`,
    reuseExistingServer: !process.env.CI,
    timeout: 60_000
  }
})
