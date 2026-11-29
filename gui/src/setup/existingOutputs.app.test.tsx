// m10 of the 1.16.5 UI test: an output that already exists is marked on
// Outputs & run, before Run asks.

import { screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { pickSingle, renderApp, showStep } from '../testing/render'

describe('Outputs & run marks the outputs that exist', () => {
  it('names the existing tags table as one the run replaces, and no other', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    showStep(4)
    await waitFor(() => expect(document.querySelectorAll('.products .badge.exists')).toHaveLength(1))
    const row = document.querySelector('.products .badge.exists')!.closest('li')!
    expect(row.textContent).toContain('a.tags.tsv')
    expect(screen.getByText('exists, will be replaced').getAttribute('title')).toMatch(/until then it is kept/)
  })
})
