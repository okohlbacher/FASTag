// GUI fixes for 1.16.7 (#170, #172, #175): the Setup side.

import { act, fireEvent, screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click, renderColdApp } from '../testing/render'

const tile = (label: string): HTMLElement =>
  [...document.querySelectorAll<HTMLElement>('button.task-tile')].find((b) => b.querySelector('.task-tile-label')?.textContent === label)!
const search = async (q: string): Promise<void> => {
  await click(screen.getByRole('button', { name: /Search settings…/ }))
  const box = await screen.findByRole('combobox', { name: /Search parameters/ })
  await act(async () => {
    fireEvent.change(box, { target: { value: q } })
  })
  await act(async () => {
    fireEvent.keyDown(box, { key: 'Enter' })
  })
}
const shownStep = (): string | undefined => document.querySelector<HTMLElement>('nav[aria-label="Setup steps"] button[aria-current="step"]')?.dataset.stepBtn

describe('#170: the parameter search on a cold launch works on the tile it confirms', () => {
  it('Identifications of a selected, unconfirmed Identifiability triage: opened on Inputs and focused', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    // Selected, not confirmed (no Continue): the form is still Generate tags.
    await click(tile('Identifiability triage'))
    expect(document.getElementById('p-census_ids')).toBeNull()
    await search('census_ids')
    await waitFor(() => expect(document.activeElement?.id).toBe('p-census_ids'))
    expect(shownStep()).toBe('2')
    expect(tile('Identifiability triage').getAttribute('aria-current')).toBe('true')
  })

  it('ID q-value of a selected, unconfirmed Identifiability triage: the Identifications it waits for', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await click(tile('Identifiability triage'))
    await search('census_ids_fdr')
    await waitFor(() => expect(document.activeElement?.id).toBe('p-census_ids'))
    expect(shownStep()).toBe('2')
  })

  it('a confirmed task with another tile selected on step 1: the hit confirms that tile (kimi, round 2)', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await click(screen.getByRole('button', { name: 'Continue with Generate tags ›' }))
    await click(document.querySelector<HTMLElement>('nav[aria-label="Setup steps"] button[data-step-btn="1"]')!)
    await click(tile('Identifiability triage'))
    await search('census_ids')
    await waitFor(() => expect(document.activeElement?.id).toBe('p-census_ids'))
    expect(tile('Identifiability triage').getAttribute('aria-current')).toBe('true')
  })
})
