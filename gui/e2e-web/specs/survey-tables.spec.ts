// D. Tabb's notes on the 1.23.2 app (items 10, 11, 12) in a real browser, on
// his run's survey (src/fixtures/cli-1.23/README.md, counts read off the
// files with awk) opened through Open report… with its -delta_counts_out
// beside it: the Mass-shift table's columns, the By residue share, the
// survey's funnel and pooling by family.
import { readFileSync } from 'node:fs'
import type { Page } from '@playwright/test'
import { test, expect, goTo, openApp } from './fixtures'

const DIR = new URL('../../src/fixtures/cli-1.23/pxd045734-s4_93-survey/', import.meta.url)
const DELTA = readFileSync(new URL('S4_93.delta.tsv', DIR), 'utf8')
const COUNTS = readFileSync(new URL('S4_93.delta_counts.tsv', DIR), 'utf8')
const PATH = '/data/S4_93.delta.tsv'

async function openSurvey(page: Page): Promise<void> {
  await openApp(page, 'gate-recon')
  await page.evaluate(
    ([p, d, c]) => {
      const m = (window as unknown as { __fastagE2E: { mock: { reportFiles: Record<string, string>; nextPickReport: string } } }).__fastagE2E.mock
      m.reportFiles[p] = d
      m.reportFiles[p.replace(/delta\.tsv$/, 'delta_counts.tsv')] = c
      m.nextPickReport = p
    },
    [PATH, DELTA, COUNTS]
  )
  await goTo(page, 'Results')
  await page.getByRole('button', { name: 'Open report…' }).click()
  await expect(page.getByRole('grid', { name: 'Mass-shift table' })).toHaveAttribute('aria-rowcount', '1382')
}

const heads = async (page: Page, grid: string): Promise<string[]> =>
  (await page.getByRole('grid', { name: grid }).getByRole('columnheader').allInnerTexts()).map((h) => h.replace(/[↑↓]/g, '').trim())

test('Mass-shift table: Sites and Localized beside Best name, the bundled list named as such', async ({ page }) => {
  await openSurvey(page)
  expect((await heads(page, 'Mass-shift table')).slice(0, 7)).toEqual([
    'Gap (Da)',
    'Best name',
    'Sites',
    'Localized',
    'Spectra',
    'Top interpretations',
    'Nearest known mass (usual site, not observed)'
  ])
})

test('By residue: the share of all shifted spectra, the funnel, and pooling by family', async ({ page }) => {
  await openSurvey(page)
  await page.getByRole('button', { name: 'By residue' }).click()
  const grid = page.getByRole('grid', { name: 'Mass shifts by residue' })
  await expect(grid).toBeVisible()
  // awk: 1,381 shifted rows hold 3,042 spectra, 419 localized; 215 rows with
  // a localized spectrum hold 1,343 (876 unlocalized); 7 more under 0.5 Da.
  await expect(page.locator('.recon-tables .report-sum')).toHaveText(
    '419 of 3,042 shifted spectra (14 %) are localized. Shown (Localized at least 1): 215 mass shifts with 1,343 spectra: 419 localized (31 %), 876 unlocalized. 7 more localized spectra with a gap under 0.5 Da are left out (unshifted placements), so the survey counts 426 localized.'
  )
  const funnel = page.getByRole('region', { name: 'Survey accounting' })
  await expect(funnel).toContainText('S4_93.delta_counts.tsv')
  expect((await funnel.getByRole('definition').allInnerTexts()).map((s) => s.trim())).toEqual(['4,166', '4,027', '2,924', '426', '943', '1,555'])
  // 108 shifted rows carry one of 21 families.
  await page.getByRole('spinbutton', { name: 'Localized at least' }).fill('0')
  await expect(grid).toHaveAttribute('aria-rowcount', '1382')
  await page.getByRole('checkbox', { name: 'Pool rows by family' }).check()
  await expect(grid).toHaveAttribute('aria-rowcount', String(1381 - 108 + 21 + 1))
  await expect(page.getByText(/The rows of one family are one row/)).toBeVisible()
})
