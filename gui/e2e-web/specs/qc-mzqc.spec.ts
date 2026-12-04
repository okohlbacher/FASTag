// A Run QC run that writes its QC as mzQC (-qc_out <name>.mzQC): the app reads the report through the CLI
// (report.rs: FASTag -qc_read, which gives back the -qc_out TSV rows of the file's PSI-MS metrics). Here the
// bridge answers report() with what -qc_read printed for the real E. coli run
// (src/fixtures/cli-dev/ecoli-run-qc-mzqc/run01.qc-read.tsv): the Overview tiles and the QC page show the
// values the file holds, and the tiles it cannot fill say that the run wrote mzQC.
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Page } from '@playwright/test'
import { test, expect, openApp, chooseTask, toStep } from './fixtures'

const READ = readFileSync(fileURLToPath(new URL('../../src/fixtures/cli-dev/ecoli-run-qc-mzqc/run01.qc-read.tsv', import.meta.url)), 'utf8')
const row = (page: Page) => page.getByRole('list', { name: 'Run QC' })
const tile = (page: Page, name: string) => row(page).getByRole('region', { name, exact: true })

test('a run that wrote .mzQC: the tiles and the QC page show what the file holds', async ({ page }) => {
  await openApp(page, 'gate')
  await page.evaluate((text) => {
    const m = (window as unknown as { __fastagE2E: { mock: { reportFiles: Record<string, string>; nextPickOutput: string } } }).__fastagE2E.mock
    m.reportFiles['/data/run01.mzQC'] = text
    m.nextPickOutput = '/data/run01.mzQC'
  }, READ)
  await chooseTask(page, 'Run QC')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await toStep(page, 'Outputs & run')
  await page.getByRole('button', { name: 'Change the file of QC report' }).click()
  await expect(page.locator('li.product', { has: page.locator('#out-qc_out') }).locator('.product-file')).toHaveText(/run01\.mzQC$/)
  await page.locator('.view-setup .runbar').getByRole('button', { name: /^Run$/ }).click()
  await expect(page.getByRole('tab', { name: 'QC' })).toHaveAttribute('aria-selected', 'true')
  // The QC page: the file's values, no error.
  await expect(page.getByLabel('QC summary')).toContainText('LTQ Orbitrap XL')
  await expect(page.getByLabel('QC summary')).toContainText('139')
  await page.getByRole('tab', { name: 'Overview' }).click()
  await expect(tile(page, 'Precursor charge').locator('.tile-value')).toHaveText('2+ 69.8 % · 3+ 23.7 %')
  await expect(tile(page, 'Instrument').locator('.tile-value')).toHaveText('LTQ Orbitrap XL')
  const tagged = tile(page, 'Strong tag (E ≤ 0.01)')
  await expect(tagged.locator('.tile-value')).toHaveText('n/a')
  await expect(tagged.locator('.tile-value')).toHaveAttribute('title', /wrote its QC as mzQC/)
  await expect(page.locator('[role="alert"]')).toHaveCount(0)
})
