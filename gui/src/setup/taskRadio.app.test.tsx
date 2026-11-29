// Step 1's task tiles as one radio group (1.16.5 UI test M2, M7): one Tab
// stop, the arrow keys move the selection, Tab moves past the tiles without
// changing the task, and the "Start here" chip sits on the task step 1
// selects (the first run of Help and the manual).

import { act, fireEvent, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { renderColdApp } from '../testing/render'

const tiles = (): HTMLButtonElement[] => [...document.querySelectorAll<HTMLButtonElement>('button.task-tile')]
const tile = (id: string): HTMLButtonElement => document.querySelector<HTMLButtonElement>(`button.task-tile[data-task="${id}"]`)!
const press = (el: Element, key: string): Promise<void> =>
  act(async () => {
    fireEvent.keyDown(el, { key })
  })

describe('Setup step 1: the task tiles are a radio group', () => {
  it('has one Tab stop, the selected tile, and focus alone never selects', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    const group = screen.getByRole('radiogroup', { name: 'Task' })
    expect(group.contains(tile('export-tags'))).toBe(true)
    expect(screen.getAllByRole('radio')).toHaveLength(7)
    // Only the selected tile is in the Tab order.
    expect(tiles().filter((t) => t.tabIndex === 0).map((t) => t.dataset.task)).toEqual(['export-tags'])
    // Focusing another tile (Tab cannot, a script or a screen reader can) selects nothing.
    await act(async () => {
      tile('species').focus()
      fireEvent.focus(tile('species'))
    })
    expect(tile('export-tags').getAttribute('aria-checked')).toBe('true')
    expect(tile('species').getAttribute('aria-checked')).toBe('false')
    expect(screen.getByRole('button', { name: /^Continue with Generate tags/ })).toBeDefined()
  })

  it('arrow keys move the selection and the Tab stop; Home and End reach the ends; Enter continues', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    tile('export-tags').focus()
    await press(tile('export-tags'), 'ArrowRight')
    expect(document.activeElement).toBe(tile('characterize'))
    expect(tile('characterize').getAttribute('aria-checked')).toBe('true')
    expect(tiles().filter((t) => t.tabIndex === 0).map((t) => t.dataset.task)).toEqual(['characterize'])
    await press(tile('characterize'), 'ArrowDown')
    expect(tile('species').getAttribute('aria-checked')).toBe('true')
    await press(tile('species'), 'End')
    expect(tile('triage').getAttribute('aria-checked')).toBe('true')
    await press(tile('triage'), 'ArrowRight')
    expect(tile('export-tags').getAttribute('aria-checked')).toBe('true')
    await press(tile('export-tags'), 'ArrowLeft')
    expect(tile('triage').getAttribute('aria-checked')).toBe('true')
    await press(tile('triage'), 'Home')
    expect(tile('export-tags').getAttribute('aria-checked')).toBe('true')
    await press(tile('export-tags'), 'ArrowRight')
    await press(tile('characterize'), 'ArrowRight')
    // The selection is what Continue confirms; arrows replaced nothing yet.
    expect(screen.getByRole('button', { name: 'Continue with Species ›' })).toBeDefined()
    expect(tile('export-tags').getAttribute('aria-current')).toBe(null)
    await press(tile('species'), 'Enter')
    expect(screen.getByRole('heading', { name: 'Inputs for Species' })).toBeDefined()
  })

  it('"Start here" is on the task step 1 selects, with the reason in the detail panel', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    const chips = [...document.querySelectorAll('button.task-tile .chip.accent')]
    expect(chips.map((c) => c.closest<HTMLElement>('button.task-tile')!.dataset.task)).toEqual(['export-tags'])
    expect(tile('export-tags').getAttribute('aria-checked')).toBe('true')
    expect(document.getElementById('task-detail')!.textContent).toContain('Start here: a short first run')
  })
})
