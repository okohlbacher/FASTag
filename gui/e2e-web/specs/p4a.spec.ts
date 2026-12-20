// P4 PR a (GUI-DESIGN 3 S5, 9 layer 3, 10 P4): the Spectrum tab. The
// `spectrum` fixture serves the real E. coli tags through browser.rs's view
// semantics and, for each spectrum, the real -dump_spectrum output of the
// G1 CLI for those tags (src/fixtures/cli/v112-ecoli-dump); the run record
// of the file names its input. `spectrum-1.11` is the same with a CLI that
// cannot dump spectra (it cannot run, or is of another version).
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Page } from '@playwright/test'
import { test, expect, goTo, openApp, mockState } from './fixtures'

const TSV = readFileSync(fileURLToPath(new URL('../fixtures/ecoli.tags.tsv', import.meta.url)), 'utf8')
const ROWS = TSV.split('\n').filter(Boolean).slice(1).map((l) => l.split('\t'))
const TOTAL = ROWS.length.toLocaleString('en-US')
// The tags of each spectrum.
const count = (s: string): number => ROWS.filter((r) => r[0] === s).length

async function openTags(page: Page, fixture: 'spectrum' | 'spectrum-1.11'): Promise<void> {
  await openApp(page, fixture)
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open tags…' }).click()
  await expect(page.getByText(`Showing ${TOTAL} of ${TOTAL}`)).toBeVisible()
}

const firstRow = (page: Page) => page.locator('.rt-rows .rt-row').first()
/// The spectra in the order ◀ ▶ walk from the Tags table (feedback
/// 20261124T073446Z_08bc8de4): its rows as sorted and filtered, each run
/// of rows of one spectrum once (▶ goes to the next row of another
/// spectrum). Read through the bridge with the view the table last asked for.
async function tableOrder(page: Page): Promise<string[]> {
  const calls = await mockState<{ path: string; view: Record<string, unknown> }[]>(page, 'resultsQueryCalls')
  const last = [...calls].reverse().find((c) => !c.view.spectrumExact)!
  const rows = await page.evaluate(
    async ({ path, view }) => {
      const out: string[] = []
      for (;;) {
        const pg = await window.fastag.resultsQuery(path, view, out.length, 1000)
        pg.rows.forEach((r) => out.push(r[pg.columns.indexOf('spectrum')]))
        if (pg.rows.length === 0 || out.length >= pg.matchedRows) return out
      }
    },
    { path: last.path, view: last.view }
  )
  return rows.filter((sp, i) => i === 0 || rows[i - 1] !== sp)
}
// The heading shows the scan (scan=…), its title the full native ID.
const heading = (page: Page) => page.locator('.sp-head h2')

test('Enter on a row opens its spectrum: FASTag\'s processed peaks with the tag\'s ladder on them', async ({ page }) => {
  await openTags(page, 'spectrum')
  await expect(page.getByRole('tab', { name: 'Spectrum' })).toBeVisible()
  const spectrum = (await firstRow(page).locator('[role=gridcell]').first().getAttribute('title'))!
  const tag = (await firstRow(page).locator('[role=gridcell]').nth(1).getAttribute('title'))!
  await firstRow(page).click()
  await page.keyboard.press('Enter')
  await expect(page.getByRole('tab', { name: 'Spectrum' })).toHaveAttribute('aria-selected', 'true')
  await expect(heading(page)).toHaveAttribute('title', spectrum)
  await expect(page.getByText(/FASTag's processed peaks/)).toBeVisible()
  // The dump of that spectrum on the recorded input, under the run's params.
  const calls = await mockState<{ input: string; nativeId: string; params: unknown }[]>(page, 'spectrumCalls')
  expect(calls[0]).toEqual({ input: '/data/run01.mzML', nativeId: spectrum, params: { threads: '1' } })
  // The opened tag's ladder, on the peaks: every position on a dumped peak
  // is drawn as a ladder peak.
  await expect(page.getByTestId('ladder')).toContainText(tag)
  const verdict = page.getByTestId('ladder-verdict')
  await expect(verdict).toHaveText(/^on \d+ of \d+ positions within the run's tolerance$/)
  const [, on] = /^on (\d+) of/.exec((await verdict.textContent())!)!
  await expect(page.locator('.sp-svg [data-peak=ladder]')).toHaveCount(Number(on))
  // The tags of this spectrum, every one on the peaks.
  const tags = page.getByRole('region', { name: 'Tags of this spectrum' })
  await expect(tags.getByRole('heading')).toContainText(`Tags of this spectrum (n=${count(spectrum)})`)
  await expect(tags.locator('tbody tr')).toHaveCount(count(spectrum))
  await expect(tags.getByText(/^not on the peaks/)).toHaveCount(0)
})

test('another tag redraws the ladder; zoom; ◀ ▶ walk the Tags table order', async ({ page }) => {
  await openTags(page, 'spectrum')
  await firstRow(page).click()
  const order = await tableOrder(page)
  await page.getByRole('button', { name: 'Open in Spectrum' }).click()
  await expect(page.getByTestId('ladder-verdict')).toBeVisible()
  const shown = (await heading(page).getAttribute('title'))!
  const tags = page.getByRole('region', { name: 'Tags of this spectrum' })
  const second = tags.locator('tbody tr').nth(1)
  const tag = (await second.locator('td').first().textContent())!
  await second.click()
  await expect(second).toHaveAttribute('aria-selected', 'true')
  // Either as written, or (judged the other series) reversed with the written tag beside it.
  const esc = (x: string): string => x.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
  const rev = [...tag.matchAll(/[A-Z](?:\[[^\]]*\])?/g)].map((m) => m[0]).reverse().join('')
  await expect(page.getByTestId('ladder')).toContainText(new RegExp(`: ${esc(tag)} N→C on|: ${esc(rev)} N→C \\(written ${esc(tag)}\\)`))
  // Zoom to the ladder narrows the m/z range; the whole spectrum restores it.
  const range = page.locator('.sp-plot-tools .hint')
  const whole = await range.textContent()
  await page.getByRole('button', { name: 'Zoom to ladder' }).click()
  await expect(range).not.toHaveText(whole!)
  await page.getByRole('button', { name: 'Whole spectrum' }).click()
  await expect(range).toHaveText(whole!)
  // ▶ then ◀ (by the Tags table's order: the first row opened it).
  expect(order[0]).toBe(shown)
  await expect(page.getByRole('button', { name: 'Previous tagged spectrum' })).toBeDisabled()
  const i = 0
  if (i + 1 < order.length) {
    await page.getByRole('button', { name: 'Next tagged spectrum' }).click()
    await expect(heading(page)).toHaveAttribute('title', order[i + 1])
    await expect(page.getByTestId('ladder-verdict')).toHaveText(/^on \d+ of/)
    await page.getByRole('button', { name: 'Previous tagged spectrum' }).click()
    await expect(heading(page)).toHaveAttribute('title', shown)
  }
})

test('wheel steps that come before React draws the first zoom as far as each drawn one by one', async ({ page }) => {
  // React renders a wheel event's update in a task of its own, so a fast
  // wheel or trackpad can send more steps first (as with the mass-shift zoom,
  // PR 408, and the mark-up editor, PR 411). Three steps dispatched in one
  // task come before any drawing in every browser; each is 0.8 of the range.
  // The plot's wheel listener is not passive: in a passive one (React's)
  // preventDefault logs a console error in Chromium, and the page scrolls.
  // A step out of the whole spectrum, where the plot opens, cannot zoom: it
  // is not cancelled, and the page scrolls as before.
  await openTags(page, 'spectrum')
  await firstRow(page).click()
  await page.getByRole('button', { name: 'Open in Spectrum' }).click()
  await expect(page.getByTestId('ladder-verdict')).toBeVisible()
  const hint = page.locator('.sp-plot-tools .hint')
  const shown = async (): Promise<[number, number]> => {
    const m = /m\/z ([\d.]+)–([\d.]+)/.exec((await hint.textContent()) ?? '')!
    return [Number(m[1]), Number(m[2])]
  }
  const [lo, hi] = await shown()
  const scrolls = await page.locator('.sp-svg').evaluate((el) => {
    const r = el.getBoundingClientRect()
    const at = { clientX: r.left + r.width / 2, clientY: r.top + r.height / 2 }
    return [100, -100, -100, -100].map((deltaY) => el.dispatchEvent(new WheelEvent('wheel', { bubbles: true, cancelable: true, deltaY, ...at })))
  })
  expect(scrolls).toEqual([true, false, false, false])
  await expect
    .poll(async () => {
      const [a, b] = await shown()
      return (b - a) / (hi - lo)
    })
    .toBeCloseTo(0.8 ** 3, 2)
})

test('five spectra in a row: every tag of each on its peaks, walking ◀ or ▶', async ({ page }) => {
  await openTags(page, 'spectrum')
  await firstRow(page).click()
  const order = await tableOrder(page)
  await page.getByRole('button', { name: 'Open in Spectrum' }).click()
  // From the first row of the table, walk five spectra forward in its order,
  // with ▶ and the keys (Page Down, Alt+→).
  const start = order.indexOf((await heading(page).getAttribute('title'))!)
  expect(start).toBe(0)
  for (let k = 1; k <= 5; k++) {
    if (k === 1) await page.getByRole('button', { name: 'Next tagged spectrum' }).click()
    else if (k === 2) await page.keyboard.press('PageDown')
    else if (k === 3) await page.keyboard.press('Alt+ArrowRight')
    else await page.getByRole('button', { name: 'Next tagged spectrum' }).click()
    const s = order[start + k]
    await expect(heading(page)).toHaveAttribute('title', s)
    const tags = page.getByRole('region', { name: 'Tags of this spectrum' })
    await expect(tags.locator('tbody tr')).toHaveCount(count(s))
    await expect(page.getByTestId('ladder-verdict')).toHaveText(/^on \d+ of/)
    await expect(tags.getByText(/^not on the peaks/)).toHaveCount(0)
  }
})

test('a CLI that cannot dump spectra: no Spectrum tab, and the row action says it needs a working FASTag program', async ({ page }) => {
  await openTags(page, 'spectrum-1.11')
  await expect(page.getByRole('tab', { name: 'Tags' })).toBeVisible()
  await expect(page.getByRole('tab', { name: 'Spectrum' })).toHaveCount(0)
  const action = page.getByRole('button', { name: 'Spectrum view needs a working FASTag program' })
  await expect(action).toBeVisible()
  await expect(action).toBeDisabled()
  await firstRow(page).click()
  await page.keyboard.press('Enter')
  await expect(page.getByText('Spectrum view needs a working FASTag program.')).toBeVisible()
  await expect(page.getByRole('tab', { name: 'Tags' })).toHaveAttribute('aria-selected', 'true')
  expect(await mockState<unknown[]>(page, 'spectrumCalls')).toEqual([])
})

test('a double-click on a row opens its spectrum: one view, the chosen tag drawn, its series called on the plot', async ({ page }) => {
  await openTags(page, 'spectrum')
  const spectrum = (await firstRow(page).locator('[role=gridcell]').first().getAttribute('title'))!
  await firstRow(page).dblclick()
  await expect(page.getByRole('tab', { name: 'Spectrum' })).toHaveAttribute('aria-selected', 'true')
  await expect(heading(page)).toHaveAttribute('title', spectrum)
  await expect(page.getByTestId('ladder-verdict')).toBeVisible()
  // One view: no choice of which tags are drawn.
  await expect(page.getByRole('group', { name: 'Tags drawn' })).toHaveCount(0)
  await expect(page.getByRole('grid', { name: 'Tags of this spectrum' })).toBeVisible()
  // The plot labels each line with the series it draws: b, y (sure), b?, y? (likely), "as b?", "as y?" when not told apart (#127).
  // (The label's own text, without its <title> tooltip.)
  const labels = await page.locator('.sp-line .sp-series').evaluateAll((els) => els.map((e) => e.firstChild?.textContent ?? ''))
  expect(labels.length).toBeGreaterThan(0)
  for (const l of labels) expect(l).toMatch(/^(b|y|c|z)\??$|^as (b|y|c|z)\?$/)
  // No label left of the plot is cut at its edge (report 20261124T073546Z_233cbfac):
  // the browser's own box of each starts inside the SVG.
  const left = await page.locator('.sp-svg [data-left]').evaluateAll((els) => els.map((e) => (e as SVGGraphicsElement).getBBox().x))
  expect(left.length).toBeGreaterThan(0)
  for (const x of left) expect(x).toBeGreaterThanOrEqual(0)
})
