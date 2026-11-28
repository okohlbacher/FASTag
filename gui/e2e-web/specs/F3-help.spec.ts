// Fix track F3 (1.16.5 UI test): the help pop-ups (M11), the glossary (M5)
// and the FAQ on the packed taxonomy index (B-4), tried the hard way:
// keyboard only, both themes, 1024x700, Chromium and WebKit.
import type { Page } from '@playwright/test'
import { test, expect, openApp, toStep } from './fixtures'

const helpPanel = (page: Page) => page.getByRole('complementary', { name: 'Help' })

/// Sentences of a pop-up text, as HelpPopover counts them.
const sentenceCount = (t: string): number =>
  t
    .trim()
    .split(/(?<=[.!?])\s+/)
    .reduce<string[]>((acc, s) => (acc.length && /(?:^|[\s(])(?:e\.g|i\.e|vs|cf|approx|etc)\.$/i.test(acc[acc.length - 1]) ? [...acc.slice(0, -1), `${acc[acc.length - 1]} ${s}`] : [...acc, s]), [])
    .filter((s) => s !== '').length

for (const theme of ['light', 'dark'] as const) {
  test(`1024x700 ${theme}: every (?) of Settings opens by keyboard, says one thing in at most three sentences, stays in the pane and closes with Escape`, async ({ page }) => {
    await page.setViewportSize({ width: 1024, height: 700 })
    await page.emulateMedia({ colorScheme: theme, reducedMotion: 'reduce' })
    await openApp(page)
    await toStep(page, 'Settings')
    const buttons = page.locator('.view-setup button.help-q:visible')
    const n = await buttons.count()
    expect(n).toBeGreaterThanOrEqual(5)
    for (let i = 0; i < n; i++) {
      const b = buttons.nth(i)
      const label = (await b.getAttribute('aria-label'))!
      await test.step(label, async () => {
        await b.focus()
        await page.keyboard.press('Enter')
        const pop = page.getByRole('dialog', { name: label })
        await expect(pop).toBeVisible()
        const text = (await pop.locator('.help-pop-text').textContent()) ?? ''
        const tip = (await pop.locator('.help-pop-tip').count()) ? ((await pop.locator('.help-pop-tip').textContent()) ?? '') : ''
        expect(sentenceCount(text) + (tip ? sentenceCount(tip) : 0), `${label}: ${text} ${tip}`).toBeLessThanOrEqual(3)
        await expect(pop.locator('.help-pop-cli')).toHaveCount(0)
        // The text and the tip never say the same sentence twice.
        expect(tip === '' || !text.includes(tip.trim())).toBe(true)
        const box = (await pop.boundingBox())!
        expect(box.x + box.width).toBeLessThanOrEqual(1024 + 1)
        expect(box.x).toBeGreaterThanOrEqual(-1)
        await page.keyboard.press('Escape')
        await expect(pop).toBeHidden()
        await expect(b).toBeFocused()
      })
    }
  })
}

test('keyboard only: More in Help in a pop-up opens the setting in Help, whose command-line description is still there', async ({ page }) => {
  await openApp(page)
  await toStep(page, 'Settings')
  const q = page.locator('[data-param-help="max_tags"]')
  await q.focus()
  await page.keyboard.press('Enter')
  const pop = page.getByRole('dialog', { name: 'About Tags per spectrum' })
  await expect(pop).toBeVisible()
  const more = pop.getByRole('button', { name: 'More in Help' })
  await more.focus()
  await page.keyboard.press('Enter')
  const panel = helpPanel(page)
  await expect(panel).toBeVisible()
  const entry = panel.locator('#param-max_tags')
  await expect(entry).toHaveAttribute('open', '')
  await expect(entry.locator('details.cli-desc > summary')).toHaveText('Command-line description')
})

test('the glossary is in alphabetical order, has the new terms, and each term links back to Help', async ({ page }) => {
  await page.setViewportSize({ width: 1024, height: 700 })
  await openApp(page)
  await page.keyboard.press('F1')
  const panel = helpPanel(page)
  await panel.getByRole('navigation', { name: 'Help pages' }).getByRole('button', { name: 'Glossary', exact: true }).click()
  const terms = (await panel.locator('dl.glossary dt').allTextContents()).map((t) => t.trim())
  expect(terms).toEqual([...terms].sort((a, b) => a.localeCompare(b, 'en')))
  for (const t of ['Tagged spectrum', 'Strong tag', 'Identifiability table (census)', 'Complementary ions (complement pairs)', 'TIC (total ion current)', 'Xrea', 'E-value']) expect(terms).toContain(t)
  // Keyboard: the E-value entry's link to the strong tag moves focus there.
  const link = panel.locator('#gloss-e-value + dd [data-help="gloss-strong-tag"]')
  await link.focus()
  await page.keyboard.press('Enter')
  await expect(panel.locator('#gloss-strong-tag')).toBeFocused()
})

test('Search Help finds the new glossary terms and the taxonomy cache entry', async ({ page }) => {
  await openApp(page)
  await page.keyboard.press('F1')
  const panel = helpPanel(page)
  const search = panel.getByRole('searchbox')
  for (const [q, hit] of [
    ['xrea', 'Xrea'],
    ['FASTAG_TAXDB_CACHE', 'The first species run takes longer, and 1.14 GB appeared in a cache folder'],
    ['strong tag', 'Strong tag']
  ] as const) {
    await search.fill(q)
    await expect(panel.getByText(hit, { exact: true }).first()).toBeVisible()
  }
  await search.fill('separate download')
  await expect(panel.getByText('The run fails because the species reference is missing', { exact: true })).toHaveCount(0)
})

test('Tab from an opened (?) reaches More in Help; the Instrument (?) opens the Help section on the presets', async ({ page, browserName }) => {
  // Safari moves between buttons with Option+Tab.
  const nextControl = browserName === 'webkit' && process.platform === 'darwin' ? 'Alt+Tab' : 'Tab'
  await page.setViewportSize({ width: 1024, height: 700 })
  await openApp(page)
  await toStep(page, 'Settings')
  const q = page.locator('[data-param-help="max_evalue"]')
  await q.focus()
  await page.keyboard.press('Enter')
  const pop = page.getByRole('dialog', { name: 'About E-value cutoff' })
  await expect(pop).toBeVisible()
  // The pop-up follows its button in the tab order; at most a few stops in.
  let reached = false
  for (let i = 0; i < 4 && !reached; i++) {
    await page.keyboard.press(nextControl)
    reached = await pop.getByRole('button', { name: 'More in Help' }).evaluate((el) => el === document.activeElement)
  }
  expect(reached).toBe(true)
  await page.keyboard.press('Escape')
  await toStep(page, 'Inputs')
  const inst = page.getByRole('button', { name: 'About Instrument' })
  await inst.focus()
  await page.keyboard.press('Enter')
  const ipop = page.getByRole('dialog', { name: 'About Instrument' })
  await expect(ipop.locator('.help-pop-facts')).toContainText('Command line:')
  await ipop.getByRole('button', { name: 'More in Help' }).click()
  const panel = helpPanel(page)
  await expect(panel.locator('#tags-instrument-h')).toBeFocused()
  const rows = await panel.locator('#tags-instrument table tbody tr td:first-child').allTextContents()
  const options = (await page.locator('#instrument option').allTextContents()).map((t) => t.replace(/\s+\d.*$/, '').trim())
  for (const o of options) expect(rows.map((r) => r.replace(/ \(unvalidated\)$/, ''))).toContain(o)
})
