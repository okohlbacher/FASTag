// The P2a shell in a real browser (GUI-DESIGN 9 layer 3): the four views from
// the top bar, the keyboard and the native menu; Help as a side panel with
// search; the themes on the D9 tokens; drops as drop.rs routes them; and
// screenshots of every view in both themes at both window sizes, kept as
// test artifacts (e2e-web/test-results) for review.
import type { Page } from '@playwright/test'
import { test, expect, goTo, openApp, toStep } from './fixtures'

const e2e = (page: Page, f: 'menu' | 'drop', arg: unknown): Promise<void> =>
  page.evaluate(
    ([name, a]) => {
      const c = (window as unknown as { __fastagE2E: Record<string, (x: unknown) => void> }).__fastagE2E
      c[name as string](a)
    },
    [f, arg] as const
  )
const nav = (page: Page) => page.getByRole('navigation', { name: 'Views' })
const shownViews = (page: Page): Promise<string[]> =>
  page.$$eval('.view', (vs) => vs.filter((v) => (v as HTMLElement).offsetParent !== null).map((v) => (v as HTMLElement).dataset.view ?? ''))

test('the top bar, the keyboard and the View menu switch between the four views', async ({ page }) => {
  await openApp(page)
  await expect(nav(page).getByRole('button')).toHaveText(['Setup', 'Results', 'Batch', 'History'])
  expect(await shownViews(page)).toEqual(['setup'])
  await goTo(page, 'Results')
  expect(await shownViews(page)).toEqual(['results'])
  await expect(page.getByRole('heading', { name: 'No results yet' })).toBeVisible()
  await page.keyboard.press('ControlOrMeta+4')
  await expect(page.getByText('Runs you start appear here.')).toBeVisible()
  expect(await shownViews(page)).toEqual(['history'])
  await e2e(page, 'menu', 'view-batch')
  await expect(page.getByRole('heading', { name: 'No batch yet' })).toBeVisible()
  await page.keyboard.press('ControlOrMeta+1')
  expect(await shownViews(page)).toEqual(['setup'])
  await expect(nav(page).getByRole('button', { name: 'Setup' })).toHaveAttribute('aria-current', 'page')
})

test('a run moves to Results with the pill; it finishes into History', async ({ page }) => {
  await openApp(page, 'default', 'defaults')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByText('Showing 2,028 of 2,028')).toBeVisible()
  expect(await shownViews(page)).toEqual(['results'])
  await expect(page.getByRole('group', { name: 'Run status' })).toHaveText('Idle')
  await goTo(page, 'History')
  // The e2e bridge records its runs as fastag.rs does (P2a PR h): the list,
  // read again after the run, holds it.
  const rows = page.getByRole('table', { name: 'Run history' }).getByRole('row')
  await expect(rows).toHaveCount(2)
  await expect(rows.nth(1)).toContainText('run01.mzML')
  await expect(rows.nth(1)).toContainText('Finished')
  await expect(page.getByText('Runs you start appear here.')).toHaveCount(0)
})

test('while a run goes, the run status pill shows the whole file name and its Cancel on every view, at 1280 and 1024', async ({ page }) => {
  // The pill gains its own bar off Results and Setup (History, Batch): the
  // file name must not be cut for it, nor Cancel pushed out of the pill.
  await openApp(page, 'slow')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  const pill = page.getByRole('group', { name: 'Run status' })
  await expect(pill.getByRole('button', { name: 'Cancel' })).toBeVisible()
  for (const size of [{ width: 1280, height: 800 }, { width: 1024, height: 700 }]) {
    await page.setViewportSize(size)
    for (const v of ['Results', 'Setup', 'Batch', 'History'] as const) {
      await goTo(page, v)
      await expect(pill.locator('.pill-file')).toHaveText('run01.mzML')
      const fit = await pill.evaluate((el) => {
        const f = el.querySelector('.pill-file') as HTMLElement
        const c = [...el.querySelectorAll('button')].find((b) => b.textContent === 'Cancel') as HTMLElement
        const p = el.getBoundingClientRect()
        const r = c.getBoundingClientRect()
        return { cut: f.scrollWidth > f.clientWidth, inside: r.left >= p.left && r.right <= p.right + 0.5 }
      })
      expect(fit, `${v} at ${size.width}`).toEqual({ cut: false, inside: true })
    }
  }
  await pill.getByRole('button', { name: 'Cancel' }).click()
})

test('Help opens beside the view; its search finds a setting and opens it', async ({ page }) => {
  await openApp(page)
  // By keyboard: WebKit does not focus a clicked button, and focus returns
  // to the control that opened Help.
  await page.getByRole('button', { name: 'Help', exact: true }).focus()
  await page.keyboard.press('Enter')
  const panel = page.getByRole('complementary', { name: 'Help' })
  await expect(panel).toBeVisible()
  // The view stays: Setup and Help side by side.
  const setupBox = await page.locator('aside.controls').boundingBox()
  const helpBox = await panel.boundingBox()
  expect(setupBox!.width).toBeGreaterThan(300)
  expect(helpBox!.x).toBeGreaterThanOrEqual(setupBox!.x + setupBox!.width - 1)
  expect(helpBox!.width).toBeGreaterThanOrEqual(380)
  expect(helpBox!.width).toBeLessThanOrEqual(480)
  await panel.getByRole('searchbox', { name: 'Search Help' }).fill('fragment tolerance')
  const hit = panel
    .getByRole('list', { name: 'Search results' })
    .getByRole('button')
    .filter({ has: page.locator('.hit-title', { hasText: /^Fragment tolerance$/ }) })
    .filter({ hasText: 'Settings reference' })
  await expect(hit).toHaveCount(1)
  await hit.click()
  await expect(page.locator('#param-fragment_tolerance')).toHaveJSProperty('open', true)
  await expect(page.locator('#param-fragment_tolerance > summary')).toBeFocused()
  await e2e(page, 'menu', 'faq')
  await expect(panel.getByRole('navigation', { name: 'Help pages' }).locator('[aria-current="page"]')).toHaveText('Troubleshooting')
  await panel.getByRole('button', { name: 'Close Help' }).click()
  await expect(panel).toBeHidden()
  await expect(page.getByRole('button', { name: 'Help', exact: true })).toBeFocused()
})

test('Help finds whole pages and CLI options, announces results and closes from search', async ({ page }) => {
  await openApp(page)
  const opener = page.getByRole('button', { name: 'Help', exact: true })
  await opener.focus()
  await page.keyboard.press('Enter')
  const panel = page.getByRole('complementary', { name: 'Help' })
  const search = panel.getByRole('searchbox', { name: 'Search Help' })
  await search.fill('getting started')
  await expect(panel.getByRole('status')).toContainText('result')
  await search.press('Enter')
  await expect(panel.getByRole('heading', { name: 'Getting started', exact: true })).toBeFocused()
  await panel.getByRole('navigation', { name: 'On this page' }).getByRole('button', { name: 'Find your way around' }).click()
  await expect(panel.getByRole('heading', { name: 'Find your way around' })).toBeFocused()
  await search.fill('decoy_expected')
  await search.press('Enter')
  await expect(panel.locator('#param-species_call')).toHaveJSProperty('open', true)
  await expect(panel.locator('#param-species_call')).toContainText('Settings group: Species.')
  await search.fill('zzqxv-no-result')
  await expect(panel.getByRole('status')).toContainText('Nothing in Help matches')
  await search.press('Escape')
  await expect(search).toHaveValue('')
  await expect(panel).toBeVisible()
  await search.press('Escape')
  await expect(panel).toBeHidden()
  await expect(opener).toBeFocused()
})

test('the theme button overrides the system theme with the D9 colours, and changes no number', async ({ page }) => {
  await page.emulateMedia({ colorScheme: 'light' })
  await openApp(page, 'default', 'defaults')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByText('Showing 2,028 of 2,028')).toBeVisible()
  const look = async (): Promise<{ bg: string; bar: string; status: string }> => ({
    bg: await page.evaluate(() => getComputedStyle(document.body).backgroundColor),
    bar: await page.evaluate(() => getComputedStyle(document.querySelector('header.topbar')!).backgroundColor),
    status: (await page.locator('.rt-status').textContent()) ?? ''
  })
  const sys = await look()
  expect(sys.bg).toBe('rgb(255, 255, 255)') // --background, light
  expect(sys.bar).toBe('rgb(255, 255, 255)') // the app bar is the page: --background, light
  const theme = page.getByRole('button', { name: /^Theme: / })
  await theme.click() // System -> Light
  await theme.click() // Light -> Dark
  await expect(theme).toHaveAccessibleName('Theme: Dark')
  const dark = await look()
  expect(dark.bg).toBe('rgb(22, 24, 29)') // --background, dark
  expect(dark.bar).toBe('rgb(22, 24, 29)') // --background, dark
  expect(dark.status).toBe(sys.status)
  // Remembered for the next start.
  await page.reload()
  await expect(page.getByText('FASTag ready')).toBeVisible()
  expect(await page.evaluate(() => document.documentElement.dataset.theme)).toBe('dark')
  // The system can still be followed: dark on a dark system, without the attribute.
  await page.getByRole('button', { name: /^Theme: / }).click() // Dark -> System
  await page.emulateMedia({ colorScheme: 'dark' })
  expect(await page.evaluate(() => document.documentElement.hasAttribute('data-theme'))).toBe(false)
  expect(await page.evaluate(() => getComputedStyle(document.body).backgroundColor)).toBe('rgb(22, 24, 29)')
})

test('drops go where their type belongs', async ({ page }) => {
  await openApp(page, 'default', 'defaults')
  await e2e(page, 'drop', { spectra: ['/data/run01.mzML', '/data/run02.mzML'], batch: true })
  // Set up in Setup, where the instrument and the checks are (M1 of the 1.16.5 UI test).
  await expect(page.getByText(/2 files in the batch/)).toBeVisible()
  expect(await shownViews(page)).toEqual(['setup'])
  await e2e(page, 'drop', { results: '/data/run01.tags.tsv' })
  await expect(page.getByText('Showing 2,028 of 2,028')).toBeVisible()
  expect(await shownViews(page)).toEqual(['results'])
  await e2e(page, 'drop', { ignored: ['/data/notes.txt'] })
  await expect(page.getByRole('alert')).toContainText('notes.txt')
})

test('a view switch that hides the focused control moves focus into the view shown', async ({ page }) => {
  await openApp(page, 'default', 'defaults')
  // Where focus is: the view it sits in, or BODY. The app moves focus in an
  // effect after the commit that switched the view. After Cmd+1/2 (a key
  // event) React runs it in that commit, and after Run the table's later
  // commits come after it; after a drop (an update from outside a React
  // event) it runs in a later task, so the drop's check polls: one read right
  // after the heading showed could still see the body (#159, WebKit).
  const focusIn = (): Promise<string> =>
    page.evaluate(() => {
      const a = document.activeElement as HTMLElement | null
      if (!a || a === document.body) return 'BODY'
      const v = a.closest<HTMLElement>('.view')
      return v && v.offsetParent !== null ? (v.dataset.view ?? '?') : 'hidden or outside'
    })
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  // By keyboard: WebKit does not focus a clicked button.
  await page.getByRole('button', { name: 'Run', exact: true }).focus()
  await page.keyboard.press('Enter')
  await expect(page.getByText('Showing 2,028 of 2,028')).toBeVisible()
  expect(await shownViews(page)).toEqual(['results'])
  expect(await focusIn()).toBe('results')
  await page.keyboard.press('ControlOrMeta+1')
  expect(await focusIn()).toBe('setup')
  await page.locator('.view[data-view="setup"] button:visible').first().focus()
  await page.keyboard.press('ControlOrMeta+2')
  expect(await shownViews(page)).toEqual(['results'])
  expect(await focusIn()).toBe('results')
  await e2e(page, 'drop', { spectra: ['/data/run01.mzML', '/data/run02.mzML'], batch: true })
  await expect(page.getByText(/2 files in the batch/)).toBeVisible()
  await expect.poll(focusIn).toBe('setup')
})

/** Wait until no element of the page scrolls any more (a smooth scrollIntoView has ended). */
async function settleScroll(page: Page): Promise<void> {
  const at = () =>
    page.evaluate(() => {
      let sum = window.scrollY
      for (const e of document.querySelectorAll('*')) sum += e.scrollTop
      return sum
    })
  let last = await at()
  let still = 0
  const end = Date.now() + 5000
  while (still < 3 && Date.now() < end) {
    await page.waitForTimeout(100)
    const now = await at()
    still = now === last ? still + 1 : 0
    last = now
  }
  expect(still, 'the page still scrolls after 5 s').toBeGreaterThanOrEqual(3)
}

// Screenshots for review: every view, both themes, both window sizes.
for (const [w, h] of [
  [960, 600],
  [1440, 900]
] as const) {
  test(`${w}x${h}: every view in light and dark, no page scroll`, async ({ page }, info) => {
    await page.setViewportSize({ width: w, height: h })
    for (const scheme of ['light', 'dark'] as const) {
      await page.emulateMedia({ colorScheme: scheme })
      await openApp(page, 'default', 'defaults')
      await toStep(page, 'Inputs')
      await page.getByRole('button', { name: 'Choose file…' }).click()
      await page.getByRole('button', { name: 'Run', exact: true }).click()
      await expect(page.getByText('Showing 2,028 of 2,028')).toBeVisible()
      for (const v of ['Setup', 'Results', 'Batch', 'History'] as const) {
        await goTo(page, v)
        const size = await page.evaluate(() => ({ w: document.scrollingElement!.scrollWidth, h: document.scrollingElement!.scrollHeight }))
        expect(size.w, `${v} width`).toBeLessThanOrEqual(w)
        expect(size.h, `${v} height`).toBeLessThanOrEqual(h)
        await page.screenshot({ path: info.outputPath(`shell-${v.toLowerCase()}-${w}x${h}-${scheme}.png`) })
      }
      await page.getByRole('button', { name: 'Help', exact: true }).click()
      // Help scrolls to its section smoothly (HelpView.tsx): photograph it once
      // every scroll position has held for three samples (suite-5 of 1.16.1).
      await settleScroll(page)
      await page.screenshot({ path: info.outputPath(`shell-help-${w}x${h}-${scheme}.png`) })
    }
  })
}
