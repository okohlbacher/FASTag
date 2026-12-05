// #159: the parameter search moves to another step and focuses the control
// there. The step change made in a timer renders in a task of React's own
// (its scheduler posts a message); a focus queued as a 0 ms timer beside it
// ran first whenever the browser took the timer before that message (a busy
// runner), on a control of a step still hidden, so focus fell to the body.
// Here every message React posts after the list opened is held 5 ms, which
// puts the render behind the timer: before the fix both tests failed 12 of 12.
import type { Locator, Page } from '@playwright/test'
import { test, expect, openApp, toStep, chooseTask } from './fixtures'

async function search(page: Page, q: string): Promise<Locator> {
  await page.locator('body').press('ControlOrMeta+k')
  const dialog = page.getByRole('dialog', { name: 'Search parameters' })
  await expect(dialog.getByRole('combobox')).toBeFocused()
  await dialog.getByRole('combobox').fill(q)
  return dialog
}
const focusedId = (page: Page): Promise<string> => page.evaluate(() => document.activeElement?.id ?? '')

/// Every MessagePort message (React's scheduler) delivered @p ms late.
const lateRenders = (page: Page, ms: number): Promise<void> =>
  page.evaluate((d) => {
    const post = MessagePort.prototype.postMessage
    MessagePort.prototype.postMessage = function (this: MessagePort, ...a: Parameters<typeof post>) {
      setTimeout(() => post.apply(this, a), d)
    } as typeof post
  }, ms)

for (const [q, id, shown] of [
  // The count of 1.20 is a value of Spectra to read (-subsample), found by its old name.
  ['subsample_spectra', 'p-subsample', 'subsample'],
  ['acquisition_check', 'p-acquisition_check', 'acquisition_check']
] as const) {
  test(`from Outputs & run, the search for ${q} focuses its control in Settings when React renders late`, async ({ page }) => {
    await openApp(page, 'workflows')
    await chooseTask(page, 'Mass-shift survey')
    await page.getByRole('button', { name: 'Choose file…' }).click()
    await toStep(page, 'Outputs & run')
    await page.mouse.move(2, 400)
    const dialog = await search(page, q)
    await expect(dialog.getByRole('option', { selected: true }).locator('code.cli')).toHaveText(shown)
    await lateRenders(page, 5)
    await page.keyboard.press('Enter')
    await expect(dialog).toHaveCount(0)
    await expect(page.locator('#step-3')).toBeVisible()
    await expect.poll(() => focusedId(page)).toBe(id)
  })
}
