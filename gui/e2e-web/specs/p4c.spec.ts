// The P4c viewers in a real browser (GUI-DESIGN S7, S8, 9 layer 3, 10 P4):
// Mass shifts and Glyco on the real CLI output of the PXD014764 recon
// run and the E. coli recon run (src/fixtures/cli), checked against oracles
// recomputed here from the files with no GUI code; the keyboard in the
// chart and the tables; the table view; dark mode; the empty state's run.
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Page } from '@playwright/test'
import { test, expect, goTo, mockState, openApp, chooseTask, toStep } from './fixtures'

const CLI = fileURLToPath(new URL('../../src/fixtures/cli/', import.meta.url))
const read = (c: string, f: string): string => readFileSync(`${CLI}${c}/${f}`, 'utf8')
const body = (t: string): string[][] => t.trim().split('\n').slice(1).map((l) => l.split('\t'))
const en = (n: number): string => n.toLocaleString('en-US')

function oracle(c: string) {
  const recon = body(read(c, 'run.recon.tsv'))
  const delta = body(read(c, 'run.delta.tsv'))
  const glyco = body(read(c, 'run.tags.glyco.tsv'))
  const log = /^Glyco: (\d+) of (\d+) processed/m.exec(read(c, 'run.log'))!
  const placed = Number(body(read(c, 'run.massgap.tsv')).find((r) => r[0] === 'cys' && r[1] === 'spectra')![2])
  return {
    placements: recon.length,
    // The placements the table lists: a gap of 0.5 Da or more (exact ones are 0).
    listed: recon.filter((r) => Math.abs(Number(r[8])) >= 0.5).length,
    listedGapped: recon.filter((r) => Math.abs(Number(r[8])) >= 0.5 && r[6] !== r[7]).length,
    // The fullest bin with a shift, first in the Bins table (ties in file order).
    topShift: delta.filter((r) => Math.abs(Number(r[0])) >= 0.5).reduce((b, r) => (Number(r[1]) > Number(b[1]) ? r : b))[0],
    unshiftedSpectra: delta.filter((r) => Math.abs(Number(r[0])) < 0.5).reduce((n, r) => n + Number(r[1]), 0),
    spectra: new Set(recon.map((r) => r[0])).size,
    gapped: recon.filter((r) => r[6] !== r[7]).length,
    deltaRows: delta.length,
    // The gap peaks the Mass shifts view counts: 0.5 Da or more from 0.
    shiftRows: delta.filter((r) => Math.abs(Number(r[0])) >= 0.5).length,
    deltaSum: delta.reduce((n, r) => n + Number(r[1]), 0),
    placed,
    glycoRows: glyco.length,
    flagged: glyco.filter((r) => r[3] === '1').length,
    logFlagged: Number(log[1]),
    logOf: Number(log[2])
  }
}

// A Mass-shift survey of the recon gate run: its FASTA, the mass-gap report,
// the placements as identifications and, under Advanced > Other analyses,
// the glyco report, all of which the recorded run wrote.
async function runOn(page: Page, fixture: string): Promise<void> {
  await openApp(page, fixture)
  await chooseTask(page, 'Mass-shift survey')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.locator('#p-recon_fasta').fill('/data/human.fasta')
  await toStep(page, 'Outputs & run')
  await page.locator('#out-massgap_out').check()
  await page.locator('#out-recon_id_out').check()
  await toStep(page, 'Settings')
  await page.locator('details.advanced > summary').click()
  await page.locator('summary', { hasText: 'Other analyses' }).click()
  await page.locator('summary', { has: page.locator('.sec-title', { hasText: /^Glycopeptides$/ }) }).click()
  await page.locator('details.advanced input[data-param="glyco_out"]').check() // the glyco report (-glyco until 1.20)
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByRole('tab', { name: 'Mass shifts' })).toHaveAttribute('aria-selected', 'true')
}

const stat = (page: Page, label: string) =>
  page.locator('.recon-view .stat', { has: page.locator('dt', { hasText: new RegExp(`^${label.replace(/[()]/g, '\\$&')}$`) }) }).locator('dd')

test('Mass shifts: figures equal the oracles of the PXD014764 recon run', async ({ page }) => {
  const o = oracle('v112-pxd014764-delta-ext3')
  expect(o.deltaSum).toBe(o.placed) // the histogram counts each placed spectrum once
  await runOn(page, 'gate-recon')
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  await expect(stat(page, 'Placed spectra (best placement)')).toHaveText(en(o.placed))
  await expect(stat(page, 'Placements')).toHaveText(en(o.placements))
  await expect(stat(page, 'Spectra with any placement')).toHaveText(en(o.spectra))
  await expect(stat(page, 'Mass shifts (≥ 0.5 Da)')).toHaveText(en(o.shiftRows))
  // Enough placed spectra: no warning.
  await expect(page.locator('.recon-view .banner.warn')).toHaveCount(0)
  // The mass-shift table leads; the placements are one click away.
  // Rows with a gap under 0.5 Da are not listed.
  await expect(page.getByRole('grid', { name: 'Mass-shift table' })).toHaveAttribute('aria-rowcount', String(o.shiftRows + 1))
  await page.getByRole('button', { name: 'Placements', exact: true }).click()
  const grid = page.getByRole('grid', { name: 'Placements' })
  // Placements with a gap under 0.5 Da (exact ones too) are not listed, and counted under the table.
  await expect(grid).toHaveAttribute('aria-rowcount', String(o.listed + 1))
  await expect(page.locator('.recon-tables .unshifted-note')).toHaveText(`${en(o.placements - o.listed)} placements with a gap under 0.5 Da (no shift) not listed.`)
  await page.getByRole('checkbox', { name: /One flank off/ }).check()
  await expect(page.locator('.dt-count').first()).toHaveText(
    o.listedGapped === o.listed ? `${en(o.listed)} rows · showing 1–100` : `${en(o.listedGapped)} of ${en(o.listed)} rows · showing 1–100`
  )
  // The shared table: the gap peaks.
  await page.getByRole('button', { name: 'Mass-shift table', exact: true }).click()
  // Rows with a gap under 0.5 Da are not listed.
  await expect(page.getByRole('grid', { name: 'Mass-shift table' })).toHaveAttribute('aria-rowcount', String(o.shiftRows + 1))
})

test('the mass-gap chart: thin sticks, Unimod marks, legend, hover and keyboard tooltips, and a table view', async ({ page }) => {
  await runOn(page, 'gate-recon')
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  const chart = page.locator('.mg-chart')
  await expect(chart.locator('.mg-stick')).not.toHaveCount(0)
  // Owner feedback 2026-12-08 (was C-M9: every gap): the chart opens on
  // ±650 Da though this run has shifts beyond it; the caption counts them
  // and All gaps is one click away.
  await expect(chart.getByRole('button', { name: '±650 Da' })).toHaveAttribute('aria-pressed', 'true')
  await expect(chart.locator('.footnote')).toContainText('61 gap peaks (61 spectra) lie outside this range: choose All gaps to see them.')
  // Thin marks: 2 px sticks; hairline marks.
  expect(await chart.locator('.mg-stick').first().evaluate((e) => getComputedStyle(e).strokeWidth)).toBe('2px')
  expect(await chart.locator('.mg-mark').first().evaluate((e) => getComputedStyle(e).strokeWidth)).toBe('1px')
  await expect(chart.getByRole('list', { name: 'Legend' })).toContainText('Spectra per gap peak')
  await expect(chart.getByRole('list', { name: 'Legend' })).toContainText(/Known mass \(bundled list\) within ±0\.02 Da of a row with ≥ 2 spectra \(\d+\)/)
  await expect(chart.locator('.mg-label')).toContainText(['+10.009 Label:13C(6)15N(4)'])
  // Hover a stick: a tooltip with its count. The cut zero bin carries its
  // count as a label; within 3 px of it the pointer shows the tallest shift
  // and says how many spectra there are unshifted (review of PR 383: at
  // ±650 Da the zero bin hid deamidation on D. Tabb's run).
  await expect(chart.locator('.mg-cut')).toContainText(['⫽ 139'])
  const box = (await chart.locator('svg').boundingBox())!
  const stick = chart.locator('.mg-stick.cut').first()
  const x = Number(await stick.getAttribute('x1'))
  await page.mouse.move(box.x + (x / 800) * box.width, box.y + box.height * 0.6)
  await expect(chart.getByRole('tooltip')).toContainText(/^[\d,]+ spectraat [+−][\d.]+ Da/)
  await expect(chart.getByRole('tooltip')).toContainText(/the tallest shifted row of \d+ rows here \([\d,]+ spectra, 141 of them unshifted\)/)
  await page.mouse.move(box.x + 2, box.y + 2)
  await expect(chart.getByRole('tooltip')).toHaveCount(0)
  // Keyboard: focus the plot, Home, then step right.
  const plot = chart.getByRole('group', { name: /^Mass-gap chart:/ })
  await plot.focus()
  await page.keyboard.press('Home')
  await expect(chart.getByRole('tooltip')).toBeVisible()
  const first = await chart.getByRole('tooltip').textContent()
  await page.keyboard.press('ArrowRight')
  await expect(chart.getByRole('tooltip')).not.toHaveText(first!)
  await expect(chart.locator('.mg-stick.on')).toHaveCount(1)
  await page.keyboard.press('Escape')
  await expect(chart.getByRole('tooltip')).toHaveCount(0)
  // Only the marks near a gap peak by default (round 6, 27); every one on request.
  const near = await chart.locator('.mg-mark').count()
  await expect(chart.locator('.mg-mark:not(.hit)')).toHaveCount(0)
  await page.getByRole('checkbox', { name: 'All Unimod marks' }).check()
  expect(await chart.locator('.mg-mark').count()).toBeGreaterThan(near)
  await page.getByRole('checkbox', { name: 'All Unimod marks' }).uncheck()
  // The table view has every value.
  await chart.getByRole('button', { name: 'Bins' }).click()
  const t = chart.getByRole('grid', { name: 'Gap peaks' })
  // The bins with a shift: the zero bin is drawn in the chart, not listed here.
  const o = oracle('v112-pxd014764-delta-ext3')
  await expect(t).toHaveAttribute('aria-rowcount', String(o.shiftRows + 1))
  await expect(t.getByRole('row').nth(1)).toContainText(o.topShift)
  await expect(chart.locator('.unshifted-note')).toHaveText(`${en(o.unshiftedSpectra)} spectra with a gap under 0.5 Da (no shift) not listed.`)
  await expect(t.getByRole('row', { name: /^10\.0090/ })).toContainText('Label:13C(6)15N(4) (R)')
})

test('the shared table by keyboard: arrows, Page Down, End and Home move the active row across pages', async ({ page }) => {
  const o = oracle('v112-pxd014764-delta-ext3')
  await runOn(page, 'gate-recon')
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  await page.getByRole('button', { name: 'Placements', exact: true }).click()
  const grid = page.getByRole('grid', { name: 'Placements' })
  await grid.focus()
  const active = grid.locator('tr[aria-selected="true"]')
  await expect(active).toHaveAttribute('aria-rowindex', '2')
  await page.keyboard.press('ArrowDown')
  await expect(active).toHaveAttribute('aria-rowindex', '3')
  await page.keyboard.press('PageDown')
  await expect(active).toHaveAttribute('aria-rowindex', '23')
  await page.keyboard.press('End')
  await expect(active).toHaveAttribute('aria-rowindex', String(o.listed + 1))
  // Never more than one page of rows in the DOM.
  expect(await grid.locator('tbody tr').count()).toBeLessThanOrEqual(100)
  await expect(grid).toHaveAttribute('aria-activedescendant', (await active.getAttribute('id'))!)
  await page.keyboard.press('Home')
  await expect(active).toHaveAttribute('aria-rowindex', '2')
  // Sort by the gap from its header, by keyboard.
  await page.getByRole('button', { name: /^Δ mass \(Da\)/ }).first().focus()
  await page.keyboard.press('Enter')
  await expect(grid.getByRole('columnheader', { name: /Δ mass/ })).toHaveAttribute('aria-sort', 'ascending')
})

test('Glyco: flagged of processed equals the log line, flagged rows by fraction, keyboard rows', async ({ page }) => {
  const o = oracle('v112-pxd014764-delta-ext3')
  expect([o.flagged, o.glycoRows]).toEqual([o.logFlagged, o.logOf])
  await runOn(page, 'gate-recon')
  await page.getByRole('tab', { name: 'Glyco' }).click()
  await expect(page.locator('.glyco-view .stat.big dd')).toContainText(`${en(o.flagged)} of ${en(o.glycoRows)} processed MS2 spectra`)
  const grid = page.getByRole('grid', { name: 'Glyco spectra' })
  await expect(grid).toHaveAttribute('aria-rowcount', String(o.flagged + 1))
  await grid.focus()
  await page.keyboard.press('ArrowDown')
  await expect(grid.locator('tr[aria-selected="true"]')).toHaveAttribute('aria-rowindex', '3')
  await page.getByRole('checkbox', { name: 'Flagged only' }).uncheck()
  await expect(grid).toHaveAttribute('aria-rowcount', String(o.glycoRows + 1))
})

test('E. coli recon run: -recon_localize columns, the mzTab identifications, and the too-few warning', async ({ page }) => {
  const o = oracle('v1111-ecoli-recon-loc')
  const psm = read('v1111-ecoli-recon-loc', 'run.recon.mzTab').split('\n').filter((l) => l.startsWith('PSM\t')).length
  await runOn(page, 'gate-recon-loc')
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  await expect(page.locator('.recon-view .banner.warn')).toContainText(`Only ${o.placed} spectra are placed on the database`)
  await page.getByRole('button', { name: 'Placements', exact: true }).click()
  const grid = page.getByRole('grid', { name: 'Placements' })
  await expect(grid).toHaveAttribute('aria-rowcount', String(o.listed + 1))
  await expect(grid.getByRole('columnheader', { name: /Site score/ })).toBeVisible()
  await page.getByRole('button', { name: 'Identifications (mzTab)' }).click()
  await expect(page.getByRole('grid', { name: 'Identifications' })).toHaveAttribute('aria-rowcount', String(psm + 1))
  await expect(page.getByText(/NOT FDR-controlled/)).toBeVisible()
})

test('Characterize: no Mass shifts tab; the one FASTA action is the survey link of the variable modifications', async ({ page }) => {
  await openApp(page, 'gate')
  await chooseTask(page, 'Characterize a run')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByRole('tab', { name: 'Overview' })).toHaveAttribute('aria-selected', 'true')
  await expect(page.getByRole('tab', { name: 'Mass shifts' })).toHaveCount(0)
  // No tile asks for a FASTA; the suggested variable modifications (a
  // default, not measured) offer the Mass shifts tab's own action (D. Tabb,
  // 1.23.2 item 4).
  await expect(page.getByRole('button', { name: /FASTA/ })).toHaveCount(1)
  const row = page.getByRole('table', { name: 'Suggested search settings' }).getByRole('row', { name: /^Variable modifications/ })
  await expect(row.getByRole('button', { name: 'Choose a FASTA and run again' })).toBeVisible()
})

test('Open report… opens a delta table in Mass shifts', async ({ page }) => {
  await openApp(page, 'gate-recon')
  await page.evaluate(() => {
    ;(window as unknown as { __fastagE2E: { mock: { nextPickReport: string } } }).__fastagE2E.mock.nextPickReport = '/data/run01.delta.tsv'
  })
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open report…' }).click()
  await expect(page.getByRole('tab', { name: 'Mass shifts' })).toHaveAttribute('aria-selected', 'true')
  // 273 rows, 3 of them under 0.5 Da (141 spectra): not listed, and said so.
  await expect(page.getByRole('grid', { name: 'Mass-shift table' })).toHaveAttribute('aria-rowcount', '271')
  await expect(page.getByText('141 spectra with a gap under 0.5 Da (no shift) not listed.')).toBeVisible()
  await expect(page.locator('.mg-stick')).not.toHaveCount(0)
})

test('dark mode is its own: the chart and table take the dark tokens, the numbers stay', async ({ page }, info) => {
  const look: Record<string, { stick: string; mark: string; grid: string; text: string }> = {}
  for (const scheme of ['light', 'dark'] as const) {
    await page.emulateMedia({ colorScheme: scheme })
    await runOn(page, 'gate-recon')
    await page.getByRole('tab', { name: 'Mass shifts' }).click()
    const chart = page.locator('.mg-chart')
    await expect(chart.locator('.mg-stick')).not.toHaveCount(0)
    look[scheme] = {
      stick: await chart.locator('.mg-stick').first().evaluate((e) => getComputedStyle(e).stroke),
      mark: await chart.locator('.mg-mark').first().evaluate((e) => getComputedStyle(e).stroke),
      grid: await chart.locator('.mg-grid line').first().evaluate((e) => getComputedStyle(e).stroke),
      text: (await page.locator('.recon-view .headline').textContent()) ?? ''
    }
    await page.screenshot({ path: info.outputPath(`p4c-recon-${scheme}.png`), fullPage: true })
  }
  // The --brand-peaks and --flag pairs of the token table (GUI-DESIGN 4).
  expect(look.light.stick).toBe('rgb(95, 104, 120)')
  expect(look.dark.stick).toBe('rgb(147, 156, 171)')
  expect(look.light.mark).toBe('rgb(181, 109, 0)')
  expect(look.dark.mark).toBe('rgb(247, 178, 59)')
  expect(look.dark.grid).not.toBe(look.light.grid)
  expect(look.dark.text).toBe(look.light.text)
})

test('a dropped recon table and glyco report open in their tabs', async ({ page }) => {
  await openApp(page, 'gate-recon')
  await page.evaluate(() => {
    ;(window as unknown as { __fastagE2E: { drop(r: unknown): void } }).__fastagE2E.drop({
      reports: [
        { kind: 'recon', path: '/data/run01.recon.tsv' },
        { kind: 'glyco', path: '/data/run01.tags.glyco.tsv' }
      ]
    })
  })
  await expect(page.getByRole('tab', { name: 'Glyco' })).toHaveAttribute('aria-selected', 'true')
  await expect(page.getByRole('grid', { name: 'Glyco spectra' })).toBeVisible()
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  // 4,706 placements, 3,889 with a gap of 0.5 Da or more (awk).
  await expect(page.getByRole('grid', { name: 'Placements' })).toHaveAttribute('aria-rowcount', '3890')
  // No "no tab shows" note for them.
  await expect(page.getByText(/No tab shows/)).toHaveCount(0)
})

// Review fix: a dropped mzTab -recon_id_out opens as the picker opens it.
test('a dropped run.recon.mzTab opens in Mass shifts', async ({ page }) => {
  const psm = read('v1111-ecoli-recon-loc', 'run.recon.mzTab').split('\n').filter((l) => l.startsWith('PSM\t')).length
  await openApp(page, 'gate-recon-loc')
  await page.evaluate(() => {
    ;(window as unknown as { __fastagE2E: { drop(r: unknown): void } }).__fastagE2E.drop({
      reports: [{ kind: 'recon_ids', path: '/data/run01.recon.mzTab' }]
    })
  })
  await expect(page.getByRole('tab', { name: 'Mass shifts' })).toHaveAttribute('aria-selected', 'true')
  await expect(page.getByRole('grid', { name: 'Identifications' })).toHaveAttribute('aria-rowcount', String(psm + 1))
  await expect(page.getByText(/No tab shows|Not a file FASTag opens/)).toHaveCount(0)
})

// Review fix: the tables scroll only their own box, and only when the
// keyboard moves the active row; opening a tab or filtering leaves the page
// where it is (the heading, the low-placed warning and the chart in view).
test('opening Mass shifts or Glyco, or filtering, does not scroll the page; the keyboard scrolls only the table', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 760 })
  await runOn(page, 'gate-recon')
  const outer = page.locator('.tablewrap')
  const top = (l: ReturnType<Page['locator']>): Promise<number> => l.evaluate((e) => e.scrollTop)
  await page.getByRole('tab', { name: 'Mass shifts' }).click()
  await expect(page.getByRole('grid', { name: 'Mass-shift table' })).toBeVisible()
  expect(await top(outer)).toBe(0)
  // The placements (round 11: one click away), chosen from a script: a
  // Playwright click scrolls its target into view, which is not the view's doing.
  await page.getByRole('button', { name: 'Placements', exact: true }).evaluate((e: HTMLButtonElement) => e.click())
  const grid = page.getByRole('grid', { name: 'Placements' })
  await expect(grid).toBeVisible()
  // The view is taller than the window: a page scroll would be possible.
  expect(await outer.evaluate((e) => e.scrollHeight > e.clientHeight)).toBe(true)
  expect(await top(outer)).toBe(0)
  // A filter change re-renders the table, and the page stays. (Set from a
  // script: Playwright's own actions and the caret of a typed input scroll
  // their element into view, which is not the table's doing.)
  const setFilter = (v: string): Promise<void> =>
    page.getByRole('combobox', { name: 'Interpretation' }).evaluate((e: HTMLSelectElement, to) => {
      e.value = to
      e.dispatchEvent(new Event('change', { bubbles: true }))
    }, v)
  await setFilter('sub:')
  await expect(page.locator('.dt-count').first()).toHaveText(/ of 3,889 rows/)
  expect(await top(outer)).toBe(0)
  await setFilter('*')
  await expect(page.locator('.dt-count').first()).toHaveText(/^3,889 rows/)
  expect(await top(outer)).toBe(0)
  // In the table: Page Down moves the row and its box, not the page around it.
  // #159: focused without the browser's own reveal. focus() scrolls the page
  // to show the whole table (759 px here, to the end of .tablewrap): Chromium
  // within focus(), WebKit some milliseconds later. On a slow WebKit runner
  // that reveal landed after `before` was read and was blamed on Page Down
  // (ui.yml 46380848529: 0, then 759 before the first key reached the table).
  await grid.evaluate((e: HTMLElement) => e.focus({ preventScroll: true }))
  await expect(grid).toBeFocused()
  const before = await top(outer)
  expect(before).toBe(0)
  const wrap = page.locator('.recon-tables .dt-wrap')
  await page.keyboard.press('PageDown')
  await page.keyboard.press('PageDown')
  await expect(grid.locator('tr[aria-selected="true"]')).toHaveAttribute('aria-rowindex', '42')
  expect(await top(wrap)).toBeGreaterThan(0)
  const row = await grid.locator('tr[aria-selected="true"]').boundingBox()
  const box = await wrap.boundingBox()
  expect(row!.y + row!.height).toBeLessThanOrEqual(box!.y + box!.height + 1)
  expect(await top(outer)).toBe(before)
  await page.keyboard.press('Home')
  expect(await top(outer)).toBe(before)
  // The tabs share one scroll box (.tablewrap keeps its offset across a
  // tab switch); start Glyco from the top.
  await outer.evaluate((e) => (e.scrollTop = 0))
  await page.getByRole('tab', { name: 'Glyco' }).click()
  await expect(page.getByRole('grid', { name: 'Glyco spectra' })).toBeVisible()
  expect(await top(page.locator('.tablewrap'))).toBe(0)
  await page.getByRole('checkbox', { name: 'Flagged only' }).evaluate((e: HTMLElement) => e.click())
  await expect(page.getByRole('grid', { name: 'Glyco spectra' })).not.toHaveAttribute('aria-rowcount', '45')
  expect(await top(page.locator('.tablewrap'))).toBe(0)
})
