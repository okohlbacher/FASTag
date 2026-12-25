// The Run QC row on the Overview (PLAN-qc-clarity step 4), after
// tile-links.spec.ts: the QC report's values are tiles of one row, each says
// what the QC page says, a click or Enter opens the QC tab at its section, a
// missing value says why, and nothing is coloured as good or poor (owner
// decision 2). Both themes at 1024 x 700.
import type { Page } from '@playwright/test'
import { test, expect, openApp, chooseTask, toStep } from './fixtures'

const row = (page: Page) => page.getByRole('list', { name: 'Run QC' })
const tile = (page: Page, name: string) => row(page).getByRole('region', { name, exact: true })
/// The value of a tile of the QC page's summary strip.
const qcValue = (page: Page, label: string) => page.locator('.qc-tiles .stat', { has: page.locator('dt', { hasText: new RegExp(`^${label}$`) }) }).locator('dd').first()

/// The run-level rows of qc_version 5, as the CLI writes them.
const RUN_ROWS =
  'qc\trun_duration\t4716.000000000007\t132\tThe run duration.\n' +
  'qc\tms2_rate\t1.5267175572519072\t120\tMS2 per second.\n' +
  'qc\tempty_ms2\t0\t120\tEmpty MS2.\n' +
  'qc\tpeak_density_median_ms2\t25\t120\tMedian peaks.\n' +
  'qc\tinjection_time_median_ms1\tn/a\t0\tThe median ion injection time is not given: no MS1 states an injection time.\n' +
  'qc\tinjection_time_median_ms2\t54\t120\tMS2 injection.\n' +
  'qc\tcycle_time_median_ms1\t6.6\t11\tMS1 cycle.\n'
/// The SILAC rows of qc_version 7.
const SILAC_ROWS =
  'qc\tsilac\tLys8+Arg10\t5000\tThe SILAC labels of the run. Lys8: 321 pairs, 4.5 expected by chance.\n' +
  'qc\tsilac_unconfirmed\tLys4\t5000\tLabels whose pairs nothing confirms. Lys4: 40 pairs, 5.1 expected by chance.\n'
/// The rows of the opt-in PSM estimate (FASTag RunQC.cpp), as the CLI writes them.
const PSM_ROWS =
  'qc\tpsm_estimate_class\tFTMS\t139\tThe calibration class.\n' +
  'qc\tpsm_estimate\t52\t139\tEstimated identified MS2. Development calibration, not validated: a planning figure, not a count of identifications.\n' +
  'qc\tpsm_estimate_low\t6\t139\tThe lower end of the 90 % interval.\n' +
  'qc\tpsm_estimate_high\t424\t139\tThe upper end of the 90 % interval.\n' +
  'qc\tpsm_estimate_calibration\tqcval-g3-00c7eeaf\t-\tThe calibration version.\n' +
  'qc\tpsm_estimate_validated\t0\t-\tThe class has not passed the preregistered validation (yet).\n'

async function runQc(page: Page, psm = false, run = false, silac = false): Promise<void> {
  await openApp(page, 'gate')
  if (psm || run || silac)
    await page.evaluate((rows) => {
      const m = (window as unknown as { __fastagE2E: { mock: { reportFiles: Record<string, string> } } }).__fastagE2E.mock
      m.reportFiles['/data/run01.qc.tsv'] = m.reportFiles['/data/run01.qc.tsv'].replace(/\nqc\tqc_version\t\d+/, '\nqc\tqc_version\t5') + (m.reportFiles['/data/run01.qc.tsv'].endsWith('\n') ? '' : '\n') + rows
    }, (run ? RUN_ROWS : '') + (silac ? SILAC_ROWS : '') + (psm ? PSM_ROWS : ''))
  await chooseTask(page, 'Run QC')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  // Run QC lands on its QC tab; the Overview is one tab away.
  await expect(page.getByRole('tab', { name: 'QC' })).toHaveAttribute('aria-selected', 'true')
  await page.getByRole('tab', { name: 'Overview' }).click()
}

test('the QC values are one row of tiles, with the values of the QC page', async ({ page }) => {
  await runQc(page)
  for (const name of ['Strong tag (E ≤ 0.01)', 'Precursor charge', 'Instrument', 'Spectrum type', 'Ion current', 'Isobaric kit', 'Redundancy']) await expect(tile(page, name), name).toBeVisible()
  const want: Record<string, string> = {}
  for (const name of ['Isobaric kit', 'Redundancy']) want[name] = ((await tile(page, name).locator('.tile-value').textContent()) ?? '').trim()
  const tagged = ((await tile(page, 'Strong tag (E ≤ 0.01)').locator('.tile-value').textContent()) ?? '').trim()
  await page.getByRole('tab', { name: 'QC' }).click()
  for (const [name, v] of Object.entries(want)) await expect(qcValue(page, name), name).toHaveText(v)
  // The row says the share; the page adds the count in brackets.
  await expect(qcValue(page, 'Strong tag \\(E ≤ 0.01\\)')).toHaveText(new RegExp(`^${tagged.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}`))
})

test('the SILAC call (qc_version 7) is a tile on the Overview and on the QC page', async ({ page }) => {
  await runQc(page, false, false, true)
  const t = tile(page, 'SILAC')
  await expect(t.locator('.tile-value')).toHaveText('Lys8, Arg10')
  await expect(t).toContainText('experimental')
  await expect(t).toContainText('not confirmed: Lys4')
  await t.locator('.tile-value').click()
  await expect(page.locator('#qc-sec-summary')).toBeFocused()
  await expect(qcValue(page, 'SILAC \\(experimental\\)')).toHaveText('Lys8, Arg10')
  await page.getByText(/^All values/).click()
  await expect(page.getByText('SILAC labels (experimental)')).toBeVisible()
})

test('a click on a tile opens the QC tab at its section, with focus on the heading', async ({ page }) => {
  await runQc(page)
  for (const [name, id] of [['Precursor charge', 'qc-sec-charge'], ['Isobaric kit', 'qc-sec-reporters'], ['Strong tag (E ≤ 0.01)', 'qc-sec-spectra'], ['Instrument', 'qc-sec-summary']] as const) {
    await expect(tile(page, name).locator('.chev-icon')).toHaveCount(1)
    await tile(page, name).locator('.tile-value').click()
    await expect(page.getByRole('tab', { name: 'QC' })).toHaveAttribute('aria-selected', 'true')
    await expect(page.locator(`#${id}`), name).toBeFocused()
    await page.getByRole('tab', { name: 'Overview' }).click()
  }
})

test('the keyboard: Tab goes from the link of one tile to the next, Enter opens QC', async ({ page, browserName }) => {
  // WebKit on macOS moves Tab focus between buttons only with Option (as in Safari).
  const nextControl = browserName === 'webkit' && process.platform === 'darwin' ? 'Alt+Tab' : 'Tab'
  await runQc(page)
  await tile(page, 'Strong tag (E ≤ 0.01)').getByRole('button').focus()
  await page.keyboard.press(nextControl)
  await expect(tile(page, 'Precursor charge').getByRole('button')).toBeFocused()
  await page.keyboard.press(nextControl)
  await expect(tile(page, 'Instrument').getByRole('button')).toBeFocused()
  const link = tile(page, 'Isobaric kit').getByRole('button', { name: 'Isobaric kit: open the QC tab' })
  await link.focus()
  await expect(link).toBeFocused()
  await page.keyboard.press('Enter')
  await expect(page.getByRole('tab', { name: 'QC' })).toHaveAttribute('aria-selected', 'true')
  await expect(page.locator('#qc-sec-reporters')).toBeFocused()
})

test('a value the report does not give says why, in the tile and its tooltip', async ({ page }) => {
  await runQc(page)
  const t = tile(page, 'Ion current')
  await expect(t.locator('.tile-value')).toHaveText('n/a')
  await expect(t.locator('.tile-note')).toHaveText('not in this report')
  await expect(t.locator('.tile-value')).toHaveAttribute('title', /no ion current rows/)
  // Not on the whole tile: a screen reader would read it as the tile's description.
  await expect(t).not.toHaveAttribute('title', /.*/)
})

test('no tile is coloured as good or poor, and the text is legible in both themes at 1024 x 700', async ({ page }) => {
  await page.setViewportSize({ width: 1024, height: 700 })
  for (const scheme of ['light', 'dark'] as const) {
    await page.emulateMedia({ colorScheme: scheme })
    await runQc(page, true, true)
    const r = row(page)
    await expect(tile(page, 'Run duration')).toBeVisible()
    await expect(r).toBeVisible()
    // The row fits the window: no horizontal scrolling.
    expect(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth)).toBe(true)
    const colours = await r.locator('.tile-value:not(.muted)').evaluateAll((els) => els.map((e) => getComputedStyle(e).color))
    expect(new Set(colours).size, `${scheme}: one value colour for every tile`).toBe(1)
    // WCAG contrast of every tile's value, label and note against its card (the muted n/a values included).
    const worst = await r.locator('.tile').evaluateAll((cards) => {
      const lum = (c: string): number => {
        const m = /rgba?\(([^)]+)\)/.exec(c)![1].split(/[ ,/]+/).map(Number)
        const [rr, gg, bb] = m.slice(0, 3).map((v) => { const s = v / 255; return s <= 0.03928 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4 })
        return 0.2126 * rr + 0.7152 * gg + 0.0722 * bb
      }
      const out: Record<string, number> = {}
      for (const card of cards) {
        const bg = lum(getComputedStyle(card).backgroundColor)
        for (const sel of ['.tile-value', '.tile-label', '.tile-note', '.tile-badge']) {
          const el = card.querySelector(sel)
          if (!el) continue
          const f = lum(getComputedStyle(el).color)
          const ratio = (Math.max(f, bg) + 0.05) / (Math.min(f, bg) + 0.05)
          out[sel] = Math.min(out[sel] ?? Infinity, ratio)
        }
      }
      return out
    })
    expect(Object.keys(worst).length).toBeGreaterThanOrEqual(3)
    for (const [what, v] of Object.entries(worst)) expect(v, `${scheme} ${what}`).toBeGreaterThanOrEqual(4.5)
  }
})

test('the PSM estimate is a tile only when the report has its rows, labelled as an estimate', async ({ page }) => {
  await runQc(page)
  await expect(tile(page, 'PSM estimate')).toHaveCount(0)
  await runQc(page, true)
  const t = tile(page, 'PSM estimate')
  await expect(t.locator('.tile-value')).toHaveText('52')
  await expect(t.locator('.tile-badge')).toHaveText('estimate, opt-in')
  await expect(t.locator('.tile-note')).toHaveText('90 % interval 6 to 424 · development calibration')
  await expect(t.locator('.tile-value')).toHaveAttribute('title', /not an identification/)
  await t.getByRole('button', { name: 'PSM estimate: open the QC tab' }).press('Enter')
  await expect(page.locator('#qc-sec-psm')).toBeFocused()
  // The section holds the value the tile says.
  await expect(page.getByRole('region', { name: 'PSM estimate' })).toContainText('52')
})

test('the run tiles (qc_version 5) show duration, injection time and peaks, and open the Run section', async ({ page }) => {
  await runQc(page)
  await expect(tile(page, 'Run duration')).toHaveCount(0)
  await runQc(page, false, true)
  await expect(tile(page, 'Run duration').locator('.tile-value')).toHaveText('1 h 19 min')
  await expect(tile(page, 'Run duration').locator('.tile-note')).toHaveText('MS2 rate 1.53 per s · MS1 cycle 6.6 s (median)')
  await expect(tile(page, 'Injection time (median)').locator('.tile-note')).toHaveText('MS1: no MS1 states an injection time')
  await expect(tile(page, 'Injection time (median)').locator('.tile-value')).toHaveText('MS1 n/a · MS2 54 ms')
  await expect(tile(page, 'Peaks per MS2').locator('.tile-value')).toHaveText('25 (median)')
  await tile(page, 'Run duration').getByRole('button').press('Enter')
  await expect(page.locator('#qc-sec-run')).toBeFocused()
  await expect(page.getByRole('region', { name: 'Run', exact: true })).toContainText('1 h 19 min')
})
