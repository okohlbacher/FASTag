// Regressions found while integrating the 1.16.5 GUI fixes (#163-#169).
import { test, expect, openApp, chooseTask, toStep, goTo } from './fixtures'

test('the batch run pill never runs under its Stop… button at 1024x700', async ({ page }) => {
  await page.setViewportSize({ width: 1024, height: 700 })
  await openApp(page, 'gate-batch')
  await chooseTask(page, 'Run QC')
  await toStep(page, 'Inputs')
  await page.getByRole('radio', { name: 'Batch' }).check()
  await goTo(page, 'Batch')
  await page.getByRole('button', { name: 'Add folder…' }).click()
  await page.getByRole('button', { name: /^Run \d+ files$/ }).click()
  const pill = page.locator('.pill')
  // Long once a few files have run: "File 3 of 8 · under a minute left".
  await expect(pill.locator('.pill-batch')).toContainText(/File [3-9] of \d+ · .* left/, { timeout: 15_000 })
  const stop = pill.getByRole('button', { name: 'Stop…' })
  // Every part of the run's text fits left of Stop… (lane C re-run: in
  // WebKit the file name ran under it), neither overflowing nor clipped.
  const at = await page.evaluate(() => {
    const show = document.querySelector('.pill .pill-show') as HTMLElement
    const stopBtn = [...document.querySelectorAll('.pill button')].find((b) => b.textContent === 'Stop…') as HTMLElement
    return { text: Math.max(...[...show.children].map((c) => c.getBoundingClientRect().right)), show: show.getBoundingClientRect().right, stop: stopBtn.getBoundingClientRect().left }
  })
  await expect(stop).toBeVisible()
  expect(at.text).toBeLessThanOrEqual(at.show + 0.5)
  expect(at.show).toBeLessThanOrEqual(at.stop)
})
