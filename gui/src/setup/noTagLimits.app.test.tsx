// D-03 (test-spec): no E-value cutoff and no tag limit keep every candidate
// tag; Setup warns at both fields and on Outputs & run, and never blocks.

import { act, fireEvent, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { openGroup, pickSingle, renderApp, runButton, showStep } from '../testing/render'
import { NO_TAG_LIMITS } from './plan'

const field = (name: string): HTMLInputElement => document.getElementById(`p-${name}`) as HTMLInputElement
const change = (el: Element, value: string): Promise<void> =>
  act(async () => {
    fireEvent.change(el, { target: { value } })
  })

describe('no E-value cutoff and no tag limit', () => {
  it('warns at the fields and on Outputs & run once both are 0; Run stays enabled', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await openGroup('Tagging')
    await change(field('max_evalue'), '0')
    expect(screen.queryAllByText(NO_TAG_LIMITS)).toHaveLength(0)
    await change(field('max_tags'), '0')
    expect(screen.getAllByText(NO_TAG_LIMITS).length).toBeGreaterThanOrEqual(2)
    expect(field('max_tags').getAttribute('aria-describedby')).toContain('-w')
    showStep(4)
    expect(document.querySelector('.no-tag-limits')?.textContent).toContain(NO_TAG_LIMITS)
    expect(runButton().hasAttribute('disabled')).toBe(false)
    await openGroup('Tagging')
    await change(field('max_tags'), '50')
    expect(screen.queryAllByText(NO_TAG_LIMITS)).toHaveLength(0)
  })
})
