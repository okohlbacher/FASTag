// GUI fixes for 1.16.7 (#170, #175), in the browsers.
import type { Page } from '@playwright/test'
import { test, expect, openApp, toStep, chooseTask } from './fixtures'

const focusedId = (page: Page): Promise<string> => page.evaluate(() => document.activeElement?.id ?? '')
const tile = (page: Page, label: string) =>
  page.locator('button.task-tile', { has: page.locator('.task-tile-label', { hasText: new RegExp(`^${label}$`) }) })

for (const [q, what] of [
  ['census_ids', 'Identifications'],
  ['census_ids_fdr', 'ID q-value, which waits for Identifications']
] as const) {
  test(`#170: on a cold launch, the search for ${what} of a selected Identifiability triage opens Identifications`, async ({ page }) => {
    await openApp(page)
    // Selected, not confirmed: no Continue.
    await tile(page, 'Identifiability triage').click()
    await page.locator('body').press('ControlOrMeta+k')
    const dialog = page.getByRole('dialog', { name: 'Search parameters' })
    await dialog.getByRole('combobox').fill(q)
    await expect(dialog.getByRole('option', { selected: true }).locator('code.cli')).toHaveText(q)
    await page.keyboard.press('Enter')
    await expect(dialog).toHaveCount(0)
    await expect(page.locator('#step-2')).toBeVisible()
    await expect.poll(() => focusedId(page)).toBe('p-census_ids')
  })
}

test('#175 B-5 D4: the Identifiability triage Settings card says what its fields wait for', async ({ page }) => {
  await openApp(page)
  await chooseTask(page, 'Identifiability triage')
  await toStep(page, 'Settings')
  const note = page.locator('#step-3 .settings .settings-wait')
  await expect(note).toContainText('ID q-value and Triage E-value wait for Identifications in Inputs')
  await note.getByRole('button', { name: 'Add Identifications' }).click()
  await expect(page.locator('#step-2')).toBeVisible()
  await expect.poll(() => focusedId(page)).toBe('p-census_ids')
})

test('#175 C-m14: the ProForma and USI columns say what they hold on Outputs & run', async ({ page }) => {
  await openApp(page)
  await chooseTask(page, 'Generate tags')
  // 1.21: ProForma is one of the Extra columns of Settings (-columns).
  await toStep(page, 'Settings')
  await expect(page.locator('#p-columns-proforma')).toBeVisible()
  await toStep(page, 'Outputs & run')
  await expect(page.locator('#out-proforma')).toHaveCount(0)
  await expect(page.locator('#out-usi_collection-d')).toHaveText("Each spectrum as a Universal Spectrum Identifier, with the data set's accession (a placeholder until it has one).")
})
