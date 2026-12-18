// The mass-shift chart's zoom in a real browser (D. Tabb's report on 1.23.2,
// 2026-12-16: "zoom in on small mass shifts"), on his run as the 1.23.2 CLI
// wrote it with the Mass-shift survey settings (PXD045734 S4_93,
// src/fixtures/cli-1.23/README.md), opened from disk as he saw it (no
// mass-gap report: the window is assumed): a drag across the plot zooms (to
// where the button came up, though the last moves are not drawn yet), the
// Bins table lists the gaps of the zoom and keeps it, the keyboard zooms and
// pans without a mouse, Reset and 0 return to ±650 Da; the pointer picks the
// tallest row within 3 px, a shift before the zero bin; the marks are drawn
// over the sticks and the cut labels no longer overprint; a range typed in
// Bins is taken as typed and the range bar keeps its window inside (review
// of PR 383). Counts are checked against the file, read here with no GUI
// code.
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Locator, Page } from '@playwright/test'
import { test, expect, goTo, openApp } from './fixtures'

const TEXT = readFileSync(fileURLToPath(new URL('../../src/fixtures/cli-1.23/pxd045734-s4_93-survey/S4_93.delta.tsv', import.meta.url)), 'utf8')
const PATH = '/data/PXD045734/S4_93.delta.tsv'
const ROWS = TEXT.trim()
  .split('\n')
  .slice(1)
  .map((l) => l.split('\t'))
  .map((f) => ({ gap: Number(f[0]), spectra: Number(f[1]) }))
/// The rows the Bins table lists from @p lo to @p hi Da: a gap of 0.5 Da or more.
const listedIn = (lo: number, hi: number): number => ROWS.filter((r) => Math.abs(r.gap) >= 0.5 && r.gap >= lo && r.gap <= hi).length
const drawnIn = (lo: number, hi: number): number => ROWS.filter((r) => r.gap >= lo && r.gap <= hi).length

async function openDave(page: Page): Promise<Locator> {
  await openApp(page)
  await page.evaluate(
    ({ path, text }) => {
      const m = (window as unknown as { __fastagE2E: { mock: { reportFiles: Record<string, string>; nextPickReport: string } } }).__fastagE2E.mock
      m.reportFiles[path] = text
      m.nextPickReport = path
    },
    { path: PATH, text: TEXT }
  )
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open report…' }).click()
  const chart = page.locator('.recon-view .mg-chart')
  await expect(chart).toBeVisible()
  return chart
}

/// The page x of gap @p v while the chart shows −650 to +650 Da (the SVG is
/// 800 units wide, the plot from 52 to 784).
async function pageX(chart: Locator): Promise<{ at(v: number): number; y: number }> {
  const box = (await chart.locator('.mg-plot svg').boundingBox())!
  return { at: (v) => box.x + ((52 + ((v + 650) / 1300) * 732) / 800) * box.width, y: box.y + box.height * 0.55 }
}

test('drag across the plot zooms; Bins follows the zoom and keeps it; Reset returns to ±650 Da', async ({ page }) => {
  const chart = await openDave(page)
  await expect(chart.getByRole('button', { name: '±650 Da' })).toHaveAttribute('aria-pressed', 'true')
  await expect(chart.locator('figcaption')).toContainText('window assumed 0.5 Da (no mass-gap report)')
  await expect(chart.getByRole('button', { name: 'Reset zoom' })).toBeDisabled()
  const p = await pageX(chart)
  await page.mouse.move(p.at(-30), p.y)
  await page.mouse.down()
  await page.mouse.move(p.at(5), p.y, { steps: 4 })
  await expect(chart.locator('.mg-brush')).toBeVisible()
  await page.mouse.move(p.at(40), p.y, { steps: 4 })
  await page.mouse.up()
  await expect(chart.locator('.mg-brush')).toHaveCount(0)
  await expect(chart.locator('.footnote')).toContainText('(zoomed)')
  await expect(chart.getByRole('button', { name: '±650 Da' })).toHaveAttribute('aria-pressed', 'false')
  await expect(chart.getByRole('button', { name: 'Reset zoom' })).toBeEnabled()
  // The zoom as Bins shows it (4 decimals): within a pixel or two of the drag.
  await chart.getByRole('button', { name: 'Bins' }).click()
  const from = Number(await chart.getByRole('spinbutton', { name: 'Gap from (Da)' }).inputValue())
  const to = Number(await chart.getByRole('spinbutton', { name: 'to (Da)' }).inputValue())
  expect(Math.abs(from + 30)).toBeLessThan(3)
  expect(Math.abs(to - 40)).toBeLessThan(3)
  await expect(chart.getByRole('grid', { name: 'Gap peaks' })).toHaveAttribute('aria-rowcount', String(listedIn(from, to) + 1))
  // Back on the chart the zoom is kept: the sticks are the rows of the zoom.
  await chart.getByRole('button', { name: 'Chart' }).click()
  await expect(chart.locator('.footnote')).toContainText('(zoomed)')
  await expect(chart.locator('.mg-stick')).toHaveCount(drawnIn(from, to))
  await chart.getByRole('button', { name: 'Reset zoom' }).click()
  await expect(chart.getByRole('button', { name: '±650 Da' })).toHaveAttribute('aria-pressed', 'true')
  await expect(chart.locator('.mg-stick')).toHaveCount(drawnIn(-650, 650))
  await chart.getByRole('button', { name: 'Bins' }).click()
  await expect(chart.getByRole('grid', { name: 'Gap peaks' })).toHaveAttribute('aria-rowcount', String(listedIn(-Infinity, Infinity) + 1))
})

test('a release that comes before the last moves are drawn still ends the zoom where the button came up', async ({ page }) => {
  // React draws a pointermove's update in a task of its own, and WebKit on
  // Linux delivered the release first (ui.yml 50156650309: a drag to +40 Da
  // zoomed to +4.9 Da, where the brush stood four moves before). The last
  // moves and the release, dispatched in one task, come before any drawing
  // in every browser.
  const chart = await openDave(page)
  const svg = chart.locator('.mg-plot svg')
  const p = await pageX(chart)
  await svg.evaluate((el) =>
    el.addEventListener('pointerdown', (e) => ((window as unknown as { e2ePointerId: number }).e2ePointerId = (e as PointerEvent).pointerId), { once: true })
  )
  await page.mouse.move(p.at(-30), p.y)
  await page.mouse.down()
  await page.mouse.move(p.at(5), p.y, { steps: 4 })
  await expect(chart.locator('.mg-brush')).toBeVisible()
  await svg.evaluate(
    (el, { xs, y }) => {
      const pointerId = (window as unknown as { e2ePointerId: number }).e2ePointerId
      const ev = (type: string, x: number, buttons: number): PointerEvent =>
        new PointerEvent(type, { bubbles: true, cancelable: true, composed: true, pointerId, pointerType: 'mouse', isPrimary: true, button: type === 'pointerup' ? 0 : -1, buttons, clientX: x, clientY: y })
      el.dispatchEvent(ev('pointermove', xs[0], 1))
      el.dispatchEvent(ev('pointermove', xs[1], 1))
      el.dispatchEvent(ev('pointerup', xs[1], 0))
    },
    { xs: [p.at(20), p.at(40)], y: p.y }
  )
  await page.mouse.up()
  await expect(chart.locator('.mg-brush')).toHaveCount(0)
  await expect(chart.locator('.footnote')).toContainText('(zoomed)')
  await chart.getByRole('button', { name: 'Bins' }).click()
  const from = Number(await chart.getByRole('spinbutton', { name: 'Gap from (Da)' }).inputValue())
  const to = Number(await chart.getByRole('spinbutton', { name: 'to (Da)' }).inputValue())
  expect(Math.abs(from + 30)).toBeLessThan(3)
  expect(Math.abs(to - 40)).toBeLessThan(3)
})

test('without a mouse: + and − on the plot zoom, the range bar pans with the arrow keys, 0 resets', async ({ page }) => {
  const chart = await openDave(page)
  const plot = chart.getByRole('group', { name: /^Mass-gap chart:/ })
  const bar = chart.getByRole('slider', { name: 'Gap range shown' })
  await plot.focus()
  await page.keyboard.press('+')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−325 to \+325 Da, of /)
  await page.keyboard.press('+')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−163 to \+163 Da, of /)
  await page.keyboard.press('Shift+ArrowRight')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−130 to \+195 Da, of /)
  await bar.focus()
  await page.keyboard.press('ArrowLeft')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−163 to \+163 Da, of /)
  await page.keyboard.press('-')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−325 to \+325 Da, of /)
  await page.keyboard.press('0')
  await expect(bar).toHaveAttribute('aria-valuetext', /^−650 to \+650 Da, of /)
  await expect(chart.getByRole('button', { name: '±650 Da' })).toHaveAttribute('aria-pressed', 'true')
  // The zoom is said to screen readers.
  await expect(chart.locator('.mg-zoom-said')).toHaveText('Zoom reset: ±650 Da, −650 to +650 Da')
  // Small shifts in one press: the axis in 10 Da steps.
  await chart.getByRole('button', { name: '±25 Da' }).click()
  await expect(chart.locator('.mg-axis')).toHaveText(['−20', '−10', '0', '+10', '+20'])
  // Drag the range bar's window to pan. The bar sits below the fold at
  // 1200 x 800 (under the Log panel): hover scrolls it into view first.
  const nav = chart.locator('.mg-nav-win')
  await nav.hover()
  const win = (await nav.boundingBox())!
  await page.mouse.down()
  await page.mouse.move(win.x + win.width / 2 + 40, win.y + win.height / 2, { steps: 4 })
  await page.mouse.up()
  await expect(bar).not.toHaveAttribute('aria-valuetext', /^−25 to \+25 Da/)
})

test('the pointer picks the tallest row within 3 px; marks over sticks; one cut label', async ({ page }) => {
  const chart = await openDave(page)
  const p = await pageX(chart)
  // At ±650 Da, +15.981 (1 spectrum), +15.996 (67) and +16.0005 (38) share a pixel.
  await page.mouse.move(p.at(15.996), p.y)
  const tip = chart.getByRole('tooltip')
  await expect(tip).toContainText('67 spectra')
  await expect(tip).toContainText('at +15.996 Da')
  await expect(tip).toContainText(/the tallest of \d+ rows here/)
  await expect(tip).toContainText('Best name: Oxidation@Y/M/E/F/W')
  // The marks come after the sticks, so they are painted over them.
  const order = await chart.locator('.mg-plot svg').evaluate((svg) => {
    const els = [...svg.querySelectorAll('.mg-stick, .mg-mark')]
    return { lastStick: els.map((e) => e.classList.contains('mg-stick')).lastIndexOf(true), firstMark: els.findIndex((e) => e.classList.contains('mg-mark')) }
  })
  expect(order.firstMark).toBeGreaterThan(order.lastStick)
  // 1.23.2 drew "⫽ 973", "⫽ 150" and "⫽ 90" over each other here.
  await expect(chart.locator('.mg-cut')).toHaveText(['⫽ 973'])
  // The legend keys the dotted marks this run draws, and what no line means.
  const legend = chart.getByRole('list', { name: 'Legend' })
  await expect(legend).toContainText('Isotope error or missed-cleavage residue, not a modification')
  await expect(legend).toContainText('No line: mass not in the bundled list; see Best name in the Mass-shift table')
})

test('the pointer reaches deamidation beside the zero bin; a range typed in Bins is kept as typed; the range bar holds its window', async ({ page }) => {
  const chart = await openDave(page)
  const p = await pageX(chart)
  // At ±650 Da the zero bin (973 spectra) lies within 3 px of +0.985 Da (150): the shift is shown.
  await page.mouse.move(p.at(0.985), p.y)
  const tip = chart.getByRole('tooltip')
  await expect(tip).toContainText('150 spectra')
  await expect(tip).toContainText('at +0.985 Da')
  await expect(tip).toContainText(/the tallest shifted row of \d+ rows here \([\d,]+ spectra, [\d,]+ of them unshifted\)/)
  // 100 to 5,000 Da lists the rows from 100 Da on, not a window moved inside every gap.
  await chart.getByRole('button', { name: 'Bins' }).click()
  const from = chart.getByRole('spinbutton', { name: 'Gap from (Da)' })
  const to = chart.getByRole('spinbutton', { name: 'to (Da)' })
  await from.fill('100')
  await to.fill('5000')
  await expect(chart.getByRole('grid', { name: 'Gap peaks' })).toHaveAttribute('aria-rowcount', String(listedIn(100, 5000) + 1))
  await expect(chart.locator('.mg-bins-range')).toContainText("The chart's zoom: +100 to +5,000 Da.")
  // Past every gap: none.
  await from.fill('5000')
  await to.fill('6000')
  await expect(chart.getByText('No gap with a shift from +5,000 to +6,000 Da.')).toBeVisible()
  // The chart shows that range; the range bar's window stays inside the bar.
  await chart.getByRole('button', { name: 'Chart' }).click()
  await expect(chart.locator('.footnote')).toContainText('shown +5,000 to +6,000 Da (zoomed)')
  await expect(chart.locator('.mg-stick')).toHaveCount(0)
  const nav = chart.locator('.mg-nav')
  await nav.scrollIntoViewIfNeeded()
  const bar = (await nav.boundingBox())!
  const win = (await chart.locator('.mg-nav-win').boundingBox())!
  expect(win.x).toBeGreaterThanOrEqual(bar.x - 0.5)
  expect(win.x + win.width).toBeLessThanOrEqual(bar.x + bar.width + 0.5)
})
