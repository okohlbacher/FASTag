// m15 in the app: a misspelt fixed modification is marked under the field,
// one click writes it as Unimod does, and Run is never held by it.
import { act, fireEvent, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click, pickSingle, renderApp, runButton } from '../testing/render'

describe('fixed modifications in Inputs', () => {
  it('marks a misspelt name, offers the right one, and holds nothing', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    const box = document.getElementById('p-fixed_modifications') as HTMLTextAreaElement
    await act(async () => void fireEvent.change(box, { target: { value: 'carbamidomethyl c\nIodoacetamide' } }))
    expect(screen.getByText(/“Iodoacetamide” is not a common modification name: write it as Unimod names it/)).toBeDefined()
    expect((runButton() as HTMLButtonElement).disabled).toBe(false)
    await click(screen.getByRole('button', { name: 'Use Carbamidomethyl (C)' }))
    expect(box.value).toBe('Carbamidomethyl (C)\nIodoacetamide')
  })
})
