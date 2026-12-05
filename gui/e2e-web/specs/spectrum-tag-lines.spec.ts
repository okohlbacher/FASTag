// #127 (feedback report 856491d9): in the Spectrum tab each residue step of a
// tag ends over the two peaks whose mass difference it is, the b and y
// ladders are drawn on separate lines, and a dashed drop line runs from the
// tag line down to every peak the tag lies on. On the real E. coli tags and
// their -dump_spectrum output (the `spectrum` fixture, as p4a), in both
// themes. With SCREENS_DIR set it also writes the screenshots of the PR.
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Locator, Page } from '@playwright/test'
import { test, expect, goTo, openApp } from './fixtures'

const TSV = readFileSync(fileURLToPath(new URL('../fixtures/ecoli.tags.tsv', import.meta.url)), 'utf8')
const ROWS = TSV.split('\n').filter(Boolean).slice(1).map((l) => l.split('\t'))
const TOTAL = ROWS.length.toLocaleString('en-US')
const count = (s: string): number => ROWS.filter((r) => r[0] === s).length
const DIR = process.env.SCREENS_DIR

const svg = (page: Page): Locator => page.locator('.sp-svg')
const heading = (page: Page): Locator => page.locator('.sp-head h2')

/// Open the first tagged spectrum, then walk ▶ until one shows both a b and a
/// y line (the fixture's first such spectrum is a few steps in).
async function spectrumWithBothLines(page: Page): Promise<void> {
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open tags…' }).click()
  await expect(page.getByText(`Showing ${TOTAL} of ${TOTAL}`)).toBeVisible()
  await page.locator('.rt-rows .rt-row').first().click()
  await page.getByRole('button', { name: 'Open in Spectrum' }).click()
  const tags = page.getByRole('region', { name: 'Tags of this spectrum' })
  for (let k = 0; k < 40; k++) {
    await expect(page.getByTestId('ladder-verdict')).toHaveText(/^on \d+ of/)
    // Any tag of this spectrum with both lines.
    // The rows by the table's own keys (ArrowDown chooses and focuses the next
    // row): one click per spectrum, not one per row. Each click waits for the
    // row to be stable over animation frames, and in the studio runner's
    // session Chromium draws frames 3-4x slower than over ssh, so a click per
    // row ran this walk past the 30 s budget (1.20.0 candidate, gui-replay).
    const n = await tags.locator('tbody tr').count()
    for (let r = 0; r < Math.min(n, 8); r++) {
      const row = tags.locator('tbody tr').nth(r)
      // focus(): WebKit does not always focus what it clicks, and the keys go to the focused row.
      if (r === 1) {
        await row.click()
        await row.focus()
      }
      else if (r > 1) await page.keyboard.press('ArrowDown')
      if (r > 0) await expect(row).toHaveAttribute('aria-selected', 'true')
      if ((await svg(page).locator('[data-series]').count()) === 2) return
    }
    const shown = await heading(page).getAttribute('title')
    await page.getByRole('button', { name: 'Next tagged spectrum' }).click()
    await expect(heading(page)).not.toHaveAttribute('title', shown!)
    // The new spectrum's own tags, not the last one's: its count from the file.
    const next = (await heading(page).getAttribute('title'))!
    await expect(tags.getByRole('heading')).toContainText(`Tags of this spectrum (n=${count(next)})`)
  }
  throw new Error('no spectrum of the fixture shows both a b and a y line')
}

const stroke = (l: Locator): Promise<string> => l.evaluate((e) => getComputedStyle(e).stroke)

for (const scheme of ['light', 'dark'] as const) {
  test(`#127 (${scheme}): b and y on separate lines, a drop line from each tag line to its peaks, a step lights its two peaks`, async ({ page }) => {
    await page.emulateMedia({ colorScheme: scheme })
    await openApp(page, 'spectrum')
    await spectrumWithBothLines(page)
    const plot = svg(page)
    const lines = plot.locator('g.sp-line[data-series]')
    await expect(lines).toHaveCount(2)
    const series = await lines.evaluateAll((gs) => gs.map((g) => g.getAttribute('data-series')))
    // One N-terminal and one C-terminal line, each labelled.
    expect(series.sort()).toEqual(['b', 'y'])
    // The chosen tag's ladder in the first colour, the other in the second (.alt).
    await expect(plot.locator('g.sp-line.alt[data-series]')).toHaveCount(1)
    for (const s of series) {
      const line = plot.locator(`g.sp-line[data-series=${s}]`)
      // Its label names the series it draws (b, b?, "as b?"), in its colour.
      const label = line.locator('.sp-series')
      await expect(label).toBeVisible()
      expect(await label.evaluate((e) => e.firstChild?.textContent)).toMatch(new RegExp(`^(${s}|${s}\\?|as ${s}\\?)$`))
      expect(await label.evaluate((e) => getComputedStyle(e).fill)).toBe(await stroke(line.locator(`[data-drop=${s}]`).first()))
      // A drop line per matched position, from this line's level down to the
      // peak at its m/z: same x as a drawn peak, top at the tag line.
      const drops = line.locator(`[data-drop=${s}]`)
      const n = await drops.count()
      expect(n).toBeGreaterThanOrEqual(2)
      const level = Number(await line.locator('.sp-step').first().getAttribute('y1'))
      const peakX = new Set(await plot.locator('.sp-peak').evaluateAll((ps) => ps.map((p) => Number(p.getAttribute('x1')).toFixed(3))))
      for (let k = 0; k < n; k++) {
        const d = drops.nth(k)
        expect(Math.min(Number(await d.getAttribute('y1')), Number(await d.getAttribute('y2')))).toBeCloseTo(level, 3)
        expect(peakX.has(Number(await d.getAttribute('x1')).toFixed(3))).toBe(true)
      }
    }
    // The two series in two colours, on the plot's own (light) background in both themes.
    const bDrop = plot.locator('[data-drop=b]').first()
    const yDrop = plot.locator('[data-drop=y]').first()
    expect(await stroke(bDrop)).not.toBe(await stroke(yDrop))
    expect(await plot.evaluate((e) => getComputedStyle(e).backgroundColor)).toBe('rgb(255, 255, 255)')
    expect(await page.evaluate(() => getComputedStyle(document.body).backgroundColor)).toBe(scheme === 'dark' ? 'rgb(22, 24, 29)' : 'rgb(255, 255, 255)')

    if (DIR) await page.locator('.sp-plot').screenshot({ path: `${DIR}/127-tag-lines-${scheme}.png` })

    // Hovering a residue step picks out the two peaks it spans and their drop lines.
    const step = plot.locator('g.sp-line[data-series=b] [data-step]').first()
    const words = (await step.getAttribute('aria-label'))!
    expect(words).toMatch(/^[A-Z](\[[^\]]*\])?: m\/z \d+\.\d{4} → \d+\.\d{4}/)
    await step.hover()
    await expect(plot.locator('.sp-peak.hl')).toHaveCount(2)
    await expect(plot.locator('[data-series=b] .sp-drop.hl')).toHaveCount(2)
    await expect(plot.locator('[data-series=y] .sp-drop.hl')).toHaveCount(0)
    const [from, to] = /m\/z (\d+\.\d{4}) → (\d+\.\d{4})/.exec(words)!.slice(1).map(Number)
    expect(to).toBeGreaterThan(from)
    if (DIR) {
      await page.locator('.sp-plot').screenshot({ path: `${DIR}/127-tag-lines-${scheme}-hover.png` })
      await page.screenshot({ path: `${DIR}/127-spectrum-tab-${scheme}.png` })
    }
    // Keyboard: the step takes focus and lights the same two peaks.
    await page.mouse.move(0, 0)
    await expect(plot.locator('.sp-peak.hl')).toHaveCount(0)
    await step.focus()
    await expect(plot.locator('.sp-peak.hl')).toHaveCount(2)
  })
}
