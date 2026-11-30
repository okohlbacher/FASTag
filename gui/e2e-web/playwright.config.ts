// Playwright baseline (GUI-DESIGN section 9, P0a): the React app in Chromium
// and WebKit, on the e2e build (`npm run build:e2e`, vite --mode e2e) served
// by `vite preview`. The page talks to the e2e bridge, picked per test with
// ?fixture= (src/testing/e2eBridge.ts), not to Tauri. Playwright's WebKit is
// not WebKitGTK and says nothing about the Linux webview.
//
//   npm run build:e2e && npm run e2e
import { defineConfig, devices } from '@playwright/test'
import { fileURLToPath } from 'node:url'

const gui = fileURLToPath(new URL('..', import.meta.url))
// E2E_PORT: another port for the preview, when several worktrees run their
// suites on one machine (a server already on the port is reused locally,
// and it may serve another worktree's build).
const PORT = Number(process.env.E2E_PORT || 4173)
// On a developer Mac (not CI), Playwright's WebKit ("Playwright.app") takes
// its screenshots through WindowServer window captures. Long local suites,
// several in parallel, exhausted the system IOSurface limit and WindowServer
// aborted, ending the login session (2026-11-30). So a local run on macOS is
// Chromium only, at most 2 workers and bounded in time; WebKit runs in CI.
// E2E_WEBKIT=1 opts back in for one deliberate, short run.
const LOCAL_MAC = process.platform === 'darwin' && !process.env.CI
const WITH_WEBKIT = !LOCAL_MAC || process.env.E2E_WEBKIT === '1'

export default defineConfig({
  testDir: './specs',
  outputDir: './test-results',
  fullyParallel: true,
  forbidOnly: !!process.env.CI,
  retries: 0,
  workers: LOCAL_MAC ? 2 : undefined,
  // Fail fast on a hang: a test that runs 30 s, or a suite that runs 10 min
  // (about 4 min on CI for 236 tests, Chromium and WebKit), is stuck (a request
  // the bridge never answers, a locator that never appears), and Playwright
  // reports which test and which step instead of the CI job being cancelled
  // without a word.
  timeout: 30_000,
  globalTimeout: process.env.CI ? 10 * 60_000 : 30 * 60_000,
  expect: { timeout: 5_000 },
  reporter: process.env.CI ? [['list'], ['html', { open: 'never', outputFolder: 'playwright-report' }]] : 'list',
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
