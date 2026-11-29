// F2 of the GUI fix round after the 1.16.5 UI test (output/ui-test-1.16.5,
// FIX-F2.md): adversarial checks of the Results fixes in a real browser, by
// keyboard, in both themes and at the minimum window: the species ranking
// held back (C2), the cancelled run (M12, A-5), Export shown rows (B-3) and
// the Mass shifts table in words (M9).
import type { Page } from '@playwright/test'
import { test, expect, openApp, goTo, chooseTask, toStep, mockState } from './fixtures'

async function runSpecies(page: Page): Promise<void> {
  await openApp(page, 'workflows')
  await chooseTask(page, 'Species')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.locator('#instrument').selectOption('iontrap-cid')
  const anyway = page.getByRole('button', { name: 'Run anyway' })
  if ((await anyway.count()) > 0) await anyway.first().click()
  await page.locator('.view-setup .runbar').getByRole('button', { name: /^Run$/ }).click()
  await expect(page.getByRole('region', { name: 'Running' })).toHaveCount(0, { timeout: 30_000 })
  await goTo(page, 'Results')
}

for (const scheme of ['light', 'dark'] as const) {
  test(`C2: 47 spectra with taxon evidence read as too little evidence, by keyboard, ${scheme}, 1024x700`, async ({ page }) => {
    await page.setViewportSize({ width: 1024, height: 700 })
    await page.emulateMedia({ colorScheme: scheme })
    await runSpecies(page)
    await page.getByRole('tab', { name: 'Overview' }).click()
    const tile = page.getByRole('region', { name: 'Species (genus level)', exact: true })
    await expect(tile.locator('.tile-value')).toHaveText('too little evidence (47 spectra)')
    // No database is suggested from the ranking, in any form.
    await expect(page.locator('.overview')).not.toContainText('Cricetulus proteome')
    await page.getByRole('tab', { name: 'Species' }).click()
    await expect(page.getByTestId('species-low-evidence')).toContainText('fewer than the 200 a species call needs')
    // The q-value sort by keyboard: focus its heading button, Enter.
    const qButton = page.getByRole('button', { name: /^q-value/ })
    await qButton.focus()
    await page.keyboard.press('Enter')
    await expect(page.getByRole('columnheader', { name: /q-value/ })).toHaveAttribute('aria-sort', 'ascending')
    await expect(page.locator('table.taxa tbody tr').first().locator('td').first()).toHaveText('Serratia')
    // Nothing spills sideways at the minimum window.
    const overflow = await page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth)
    expect(overflow).toBeLessThanOrEqual(0)
  })
}

test('M12, A-5: a cancelled run says so on Results; the notice dismisses by keyboard', async ({ page }) => {
  await openApp(page, 'slow')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByRole('region', { name: 'Running' })).toContainText(/Tagging spectra/)
  await page.getByRole('group', { name: 'Run status' }).getByRole('button', { name: 'Cancel' }).click()
  // Cancel always asks (owner decision 12, #165).
  await page.getByRole('button', { name: 'Stop now' }).click()
  await goTo(page, 'Results')
  const notice = page.getByTestId('cancelled-notice')
  await expect(notice).toContainText(/Cancelled\. The run of run01\.mzML was stopped after \d+:\d\d \(\d{4}-\d\d-\d\d \d\d:\d\d\)/)
  await expect(page.getByText('No results: the last run was cancelled')).toBeVisible()
  const close = notice.getByRole('button', { name: 'Dismiss the cancelled notice' })
  await close.focus()
  await page.keyboard.press('Enter')
  await expect(notice).toHaveCount(0)
})

test('B-3, M9: the Mass-shift table exports the rows shown, by keyboard, in the order shown', async ({ page }) => {
  await openApp(page, 'gate-recon')
  await page.evaluate(() => {
    const m = (window as unknown as { __fastagE2E: { mock: { nextPickReport: string; nextPickOutput: string } } }).__fastagE2E.mock
    m.nextPickReport = '/data/run01.delta.tsv'
    m.nextPickOutput = '/data/shifts.shown.tsv'
  })
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open report…' }).click()
  const grid = page.getByRole('grid', { name: 'Mass-shift table' })
  // C-M9: every shift listed by default; the filter says what it hides.
  await expect(grid).toHaveAttribute('aria-rowcount', '271')
  await page.getByRole('spinbutton', { name: 'Spectra at least' }).fill('2')
  await expect(grid).toHaveAttribute('aria-rowcount', '25')
  await expect(page.getByTestId('shifts-hidden')).toContainText('246 mass shifts with fewer than 2 spectra not listed')
  await expect(grid).not.toContainText(/\? \d/)
  const button = page.locator('.recon-tables').getByRole('button', { name: 'Export shown rows…' })
  await button.focus()
  await page.keyboard.press('Enter')
  await expect(page.locator('.recon-tables .export-note')).toContainText('24 rows written to')
  const writes = await mockState<{ dest: string; text: string }[]>(page, 'summaryWrites')
  expect(writes).toHaveLength(1)
  const lines = writes[0].text.trim().split('\n')
  expect(lines).toHaveLength(25)
  // Sorted by spectra, most first, as the table shows them.
  const at = lines[0].split('\t').indexOf('Spectra')
  expect(at).toBeGreaterThanOrEqual(0)
  const spectra = lines.slice(1).map((l) => Number(l.split('\t')[at].replace(/,/g, '')))
  expect([...spectra].sort((a, b) => b - a)).toEqual(spectra)
  expect(spectra.every((n) => n >= 2)).toBe(true)
  // The file read is never a destination.
  expect(writes[0].dest).not.toBe('/data/run01.delta.tsv')
})
