// Owner decision 20: a History Re-run repeats the checks of Setup's Run on
// the files and the install as they are now, and asks again what Setup
// would ask (red flags, D-03, outputs to replace); a check that blocks
// starts nothing and History says why, with the run's settings to open in
// Setup. On the e2e build, through the e2e bridge (src/testing/e2eBridge.ts).
import { readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import type { Locator, Page } from '@playwright/test'
import { test, expect, openApp, goTo, mockState, toStep } from './fixtures'
import type { RunRecord } from '../../src/types'

const iontrapProbe = readFileSync(fileURLToPath(new URL('../../src/fixtures/probe/iontrap.probe.jsonl', import.meta.url)), 'utf8')

const historyRow = (page: Page, input: string): Locator =>
  page.getByRole('table', { name: 'Run history' }).getByRole('row').filter({ hasText: input })
async function rerun(row: Locator): Promise<void> {
  const more = row.getByRole('button', { name: /^More actions for / })
  if ((await more.getAttribute('aria-expanded')) !== 'true') await more.click()
  await row.getByRole('menuitem', { name: 'Re-run' }).click()
}
const view = (page: Page): Locator => page.locator('nav[aria-label="Views"] [aria-current="page"]')

/// Put @p records into the e2e mock's run record.
async function setHistory(page: Page, records: Partial<RunRecord>[]): Promise<void> {
  await page.evaluate((rs) => {
    const m = (window as unknown as { __fastagE2E: { mock: { history: unknown[] } } }).__fastagE2E.mock
    m.history = rs
  }, records)
}
const record = (id: string, input: string, params: Record<string, unknown>): Partial<RunRecord> => {
  const out = input.replace(/\.mzML$/, '.tags.tsv')
  return {
    id,
    input,
    outputs: [out],
    cwd: '/data',
    argv: ['/e2e/FASTag', '-in', input, '-out', out, '-progress_events'],
    status: 'ok',
    exitCode: 0,
    message: null,
    start: 1762419600000,
    end: 1762419641000,
    cleanup: { removed: [], renamed: [], failed: [] },
    params
  }
}

test('a Re-run of an input that now reads as ion trap asks the red flag again', async ({ page }) => {
  await openApp(page, 'orbitrap-probe')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.locator('#run-status')).toContainText('Finished run01.mzML')
  // The file on disk changes: its input check now reads ion-trap MS2.
  await page.evaluate((probe) => {
    const m = (window as unknown as { __fastagE2E: { mock: { probeOutputs: Record<string, string> } } }).__fastagE2E.mock
    m.probeOutputs['/data/run01.mzML'] = probe
  }, iontrapProbe)
  await goTo(page, 'History')
  await rerun(historyRow(page, 'run01.mzML'))
  const ask = page.getByRole('alertdialog')
  await expect(ask.getByRole('heading')).toHaveText('Checks before this run')
  await expect(ask).toContainText('Red flag: Ion-trap MS2 with a 20 ppm tolerance')
  await ask.getByRole('button', { name: "Don't run" }).click()
  await expect(ask).toHaveCount(0)
  expect(await mockState<unknown[]>(page, 'runCalls')).toHaveLength(1)
  // Asked again, not answered from before: Run anyway starts it.
  await rerun(historyRow(page, 'run01.mzML'))
  await page.getByRole('alertdialog').getByRole('button', { name: 'Run anyway' }).click()
  await expect(view(page)).toHaveAttribute('data-view', 'results')
  await expect(page.locator('#run-status')).toContainText('Finished run01.mzML')
  const recs = await mockState<RunRecord[]>(page, 'history')
  expect(recs).toHaveLength(2)
  expect(recs[0].argv).toEqual(recs[1].argv)
})

test('a Re-run whose input is gone is not started; History says why and opens its settings in Setup', async ({ page }) => {
  await openApp(page)
  await setHistory(page, [record('1', '/data/missing-run.mzML', { tag_length: '6' })])
  await goTo(page, 'History')
  await rerun(historyRow(page, 'missing-run.mzML'))
  const note = page.getByRole('status', { name: 'History' })
  await expect(note).toContainText('Not started: /data/missing-run.mzML is not there (moved or deleted?)')
  expect(await mockState<unknown[]>(page, 'runCalls')).toHaveLength(0)
  await note.getByRole('button', { name: 'Open its settings in Setup' }).click()
  await expect(view(page)).toHaveAttribute('data-view', 'setup')
  await expect(page.locator('.input-card .fname')).toHaveText('missing-run.mzML')
})

test('a Re-run with no E-value cutoff and no tag limit (D-03) asks before it starts', async ({ page }) => {
  await openApp(page)
  await setHistory(page, [record('1', '/data/run01.mzML', { max_evalue: '0', max_tags: '0' })])
  await goTo(page, 'History')
  await rerun(historyRow(page, 'run01.mzML'))
  const ask = page.getByRole('alertdialog')
  await expect(ask.getByRole('heading')).toHaveText('Checks before this run')
  await expect(ask).toContainText('Warning: No E-value cutoff and no tag limit.')
  expect(await mockState<unknown[]>(page, 'runCalls')).toHaveLength(0)
  await ask.getByRole('button', { name: 'Run anyway' }).click()
  await expect(page.locator('#run-status')).toContainText('Finished run01.mzML')
  const calls = await mockState<{ params: Record<string, unknown> }[]>(page, 'runCalls')
  expect(calls.map((c) => c.params)).toEqual([{ max_evalue: '0', max_tags: '0' }])
})
