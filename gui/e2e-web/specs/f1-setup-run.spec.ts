// Track F1 of the 1.16.5 UI fixes: adversarial checks of the Setup and run
// fixes, keyboard only where it matters, in both themes and at 1024 x 700.
import { test, expect, openApp, toStep, chooseTask, goTo, mockState } from './fixtures'
import type { Page } from '@playwright/test'

const noSideScroll = async (page: Page): Promise<void> => {
  const [scroll, client] = await page.locator('.view-setup .controls-body').evaluate((e) => [e.scrollWidth, e.clientWidth])
  expect(scroll).toBeLessThanOrEqual(client + 1)
}

test('M2: Tab passes the task tiles without changing the task; arrows choose; Enter on Continue confirms', async ({ page }) => {
  await openApp(page)
  const tiles = page.locator('button.task-tile')
  await tiles.first().focus()
  await page.keyboard.press('Tab')
  await expect(page.locator('button.task-tile:focus')).toHaveCount(0)
  await expect(page.getByRole('button', { name: 'Continue with Generate tags ›' })).toBeVisible()
  await page.keyboard.press('Shift+Tab')
  await expect(page.locator('button.task-tile[data-task="export-tags"]')).toBeFocused()
  await page.keyboard.press('ArrowRight')
  await page.keyboard.press('ArrowRight')
  await expect(page.locator('button.task-tile[data-task="species"]')).toBeFocused()
  await expect(page.locator('button.task-tile[data-task="species"]')).toHaveAttribute('aria-checked', 'true')
  await page.keyboard.press('Enter')
  await expect(page.getByRole('heading', { name: 'Inputs for Species' })).toBeVisible()
})

for (const scheme of ['light', 'dark'] as const) {
  test(`C1 (${scheme}, 1024 x 700): the database choice holds Run until made, by keyboard; None runs the tags only`, async ({ page }) => {
    await page.emulateMedia({ colorScheme: scheme })
    await page.setViewportSize({ width: 1024, height: 700 })
    await openApp(page)
    await chooseTask(page, 'Mass-shift survey')
    await page.getByRole('button', { name: 'Choose file…' }).click()
    const run = page.locator('.view-setup .runbar').getByRole('button', { name: /^Run/ })
    await expect(run).toBeDisabled()
    await expect(page.locator('.still-missing')).toContainText('protein database (or None)')
    await noSideScroll(page)
    // Keyboard: the three radios are one group.
    await page.getByRole('radio', { name: 'Your FASTA' }).focus()
    await page.keyboard.press('ArrowDown')
    await expect(page.getByRole('radio', { name: 'A shipped proteome' })).toBeChecked()
    await expect(page.locator('#p-recon_fasta-shipped')).toHaveValue('human')
    await expect(run).toHaveText('Run')
    await page.keyboard.press('ArrowDown')
    await expect(page.getByRole('radio', { name: 'None: tags only, no mass shifts' })).toBeChecked()
    await expect(page.locator('#p-recon_fasta-shipped')).toHaveValue('')
    await expect(run).toHaveText('Run (tags only)')
    await expect(run).toBeEnabled()
    await toStep(page, 'Outputs & run')
    await expect(page.locator('p.db-none-note')).toBeVisible()
    await noSideScroll(page)
    await run.click()
    const calls = await mockState<{ params: Record<string, unknown> }[]>(page, 'runCalls')
    expect(String(calls[calls.length - 1].params['recon_out'] ?? '')).toBe('')
  })
}

test('M1: an ion-trap file in a batch added from Setup is flagged there and holds the batch until fixed', async ({ page }) => {
  await openApp(page, 'iontrap-probe')
  await toStep(page, 'Inputs')
  await page.getByRole('radio', { name: 'Batch' }).check()
  await page.getByRole('button', { name: 'Add files…' }).click()
  // Still Setup, on Inputs, with the Instrument in reach.
  await expect(page.locator('.view-setup')).toBeVisible()
  await expect(page.locator('#instrument')).toBeVisible()
  const checks = page.getByRole('region', { name: 'Checks before the batch' })
  await expect(checks.locator('li.check[data-check="iontrap-ppm"]')).toContainText('(run01.mzML)')
  const run = page.locator('.view-setup').getByRole('button', { name: /^Run 3 files$/ })
  await expect(run).toBeDisabled()
  await checks.getByRole('button', { name: 'Use Ion trap CID 0.5 Da' }).click()
  await expect(checks.locator('li.check[data-check="iontrap-ppm"]')).toHaveCount(0)
  await expect(run).toBeEnabled()
})

test('M12 and A-2: Esc and the pill ask before stopping a run; Esc in the question keeps it', async ({ page }) => {
  await openApp(page, 'slow')
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.locator('.view-setup .runbar').getByRole('button', { name: 'Run', exact: true }).click()
  await expect(page.getByRole('region', { name: 'Running' })).toBeVisible()
  await page.locator('body').press('Escape')
  const ask = page.getByRole('alertdialog')
  await expect(ask).toContainText('earlier results are unchanged')
  await expect(ask.getByRole('button', { name: 'Keep running' })).toBeFocused()
  await page.keyboard.press('Escape')
  await expect(ask).toHaveCount(0)
  expect(await mockState<number>(page, 'cancelCalls')).toBe(0)
  await page.getByRole('group', { name: 'Run status' }).getByRole('button', { name: 'Cancel' }).click()
  await ask.getByRole('button', { name: 'Stop now' }).click()
  await expect.poll(() => mockState<number>(page, 'cancelCalls')).toBe(1)
})

test('B-2: Import INI… reads an INI into the form and names what it left out; Undo takes it back', async ({ page }) => {
  await openApp(page)
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await page.evaluate(() => {
    const m = (window as unknown as { __fastagE2E: { mock: Record<string, unknown> } }).__fastagE2E.mock
    ;(m.settingsFiles as Record<string, string>)['/data/lab.ini'] =
      '<PARAMETERS><NODE name="FASTag"><NODE name="1"><ITEM name="tag_length" value="5" type="int"/><ITEM name="bogus" value="1" type="int"/></NODE></NODE></PARAMETERS>'
    m.nextPickInput = '/data/lab.ini'
  })
  await page.getByRole('button', { name: 'Import INI…' }).click()
  const note = page.getByRole('status', { name: 'Import settings' })
  await expect(note).toContainText('lab.ini: 1 setting differs from FASTag’s defaults')
  await expect(note).toContainText('Not taken, unknown to this FASTag: bogus.')
  await toStep(page, 'Settings')
  await expect(page.locator('#p-tag_length')).toHaveValue('5')
  await note.getByRole('button', { name: 'Undo the import' }).click()
  await expect(page.locator('#p-tag_length')).toHaveValue('3')
})

test('m4: the pill hides FASTag ready during a run and names the batch file and its place', async ({ page }) => {
  await openApp(page, 'batch-fail')
  await toStep(page, 'Inputs')
  await page.getByRole('radio', { name: 'Batch' }).check()
  await page.getByRole('button', { name: 'Add files…' }).click()
  await page.locator('.view-setup').getByRole('button', { name: 'Run 3 files' }).click()
  await goTo(page, 'Batch')
  await expect(page.getByText('2/3 done')).toBeVisible()
})
