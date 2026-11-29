// Review round 15 (doc/GUI-REVIEW-2026-11-20.md): minors only.

import { act, fireEvent, screen, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { topShift } from '../results/overview'
import { installMockBridge } from '../testing/mockBridge'
import { click, openGroup, renderColdApp, chooseTask, showStep } from '../testing/render'

describe('round 15', () => {
  it('an unexplained shift ("?") is named by its mass alone', () => {
    expect(topShift('delta\tspectra\ttop_interps\n15.8000\t30\t?:30\n')?.name).toBeNull()
  })
  it('a Filter database stands in for the Protein database: said, never "not set"', async () => {
    const mock = installMockBridge()
    // The last run's Filter database comes back with Continue last run.
    mock.settings = { schemaVersion: 1, lastUsed: { fasta: '/d/h.fasta' }, presets: {} }
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    const badge = (): Element | null => document.getElementById('p-recon_fasta')?.closest('.field')?.querySelector('.badge') ?? null
    // Feedback 422372a2: optional now (a shipped proteome or none also runs).
    expect(document.getElementById('p-recon_fasta')).not.toBeNull()
    expect(badge()?.textContent).not.toBe('required')
    showStep(1)
    await click(screen.getByRole('button', { name: 'Continue last run (1)' }))
    showStep(2)
    expect(document.getElementById('p-recon_fasta')).toBeNull()
    const standin = document.querySelector('.field.standin')!
    expect(standin.textContent).toMatch(/Protein database.*Using your Filter database: h\.fasta/)
    expect(within(standin as HTMLElement).getByRole('button', { name: 'Choose another' })).toBeDefined()
    // 1.16.5 UI test (F1 review round 3): a Filter database carried over is
    // no choice made here; Your FASTA confirms it stands in.
    expect(document.querySelector('.still-missing')!.textContent).toBe('Still missing: spectra, protein database (or None)')
    await click(document.querySelector<HTMLInputElement>('input[name="db-choice"][value="fasta"]')!)
    expect(document.querySelector('.still-missing')!.textContent).toBe('Still missing: spectra')
  })
})
