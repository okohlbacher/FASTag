// Gaps at a Da tolerance (1.16.6, PREREG-gaps-da held-out PASS): off since
// 1.16.6, and in 1.21 no longer an option (-gaps_da was removed): the form
// has no field for it, no run sends it, the Ion trap CID preset does not set
// it, and Help says what no gaps in Da do to ion-trap tags and E-values
// (test spec GUI-W-TAGS-GAPS-DA).
import { act, render } from '@testing-library/react'
import { afterEach, describe, expect, it } from 'vitest'
import { ALWAYS_SENT, PARAM_BY_NAME, RENDERED, sentValues } from '../paramLayout'
import { PARAM_UI } from '../paramUi'
import HelpView, { PAGE_OF } from '../help/HelpView'
import { resetHelp, showHelpPage } from '../help/link'
import { INSTRUMENTS, applyInstrument, matchesInstrument } from './presets'
import { preStartChecks } from '../inspector/checks'

afterEach(() => resetHelp())

/// The text of the Help page that holds section @p id.
function helpText(id: string): string {
  const page = PAGE_OF.get(id)
  expect(page, `Help section ${id}`).toBeTruthy()
  act(() => showHelpPage(page!))
  const { container, unmount } = render(<HelpView />)
  const el = container.querySelector(`[id="${id}"]`)
  expect(el, `Help section ${id} on page ${page}`).toBeTruthy()
  const text = (el!.textContent ?? '').replace(/\s+/g, ' ')
  const links = [...el!.querySelectorAll('[data-help]')].map((e) => e.getAttribute('data-help'))
  unmount()
  return `${text}\n${links.join(' ')}`
}

describe('gaps_da: Gaps at a Da tolerance, removed in 1.21', () => {
  it('is not in the manifest, the form or a run', () => {
    expect(PARAM_BY_NAME.has('gaps_da')).toBe(false)
    expect(RENDERED).not.toContain('gaps_da')
    expect(ALWAYS_SENT.has('gaps_da')).toBe(false)
    expect('gaps_da' in PARAM_UI).toBe(false)
    expect(sentValues({ gaps_da: 'on', gaps: '1' })).not.toHaveProperty('gaps_da')
  })

  it('the gaps help says spectra tagged in Da get no gapped tags, without the old switch', () => {
    expect(PARAM_UI['gaps'].help?.tip).toMatch(/Spectra tagged in Da get no gapped tags/)
    expect(PARAM_UI['gaps'].help?.tip).not.toMatch(/Gaps at a Da tolerance/)
  })

  it('the Ion trap CID preset sets 0.5 Da and nothing about gaps', () => {
    const trap = INSTRUMENTS.find((p) => p.id === 'iontrap-cid')!
    expect(trap.unit).toBe('Da')
    const v = applyInstrument({}, trap)
    expect('gaps_da' in v).toBe(false)
    expect(matchesInstrument(v, trap)).toBe(true)
  })

  it('Help explains it where gapped tags, presets and E-values are explained', () => {
    const gapped = helpText('tags-gapped')
    expect(gapped).toMatch(/Spectra tagged with a tolerance in Da have no gapped tags/)
    expect(gapped).toMatch(/Ion trap CID/)
    expect(gapped).toMatch(/setting that brought them back was removed in 1\.21/)
    expect(gapped).not.toMatch(/param-gaps_da/)
    const presets = helpText('tags-instrument')
    expect(presets).toMatch(/A preset in Da changes which spectra get gapped tags/)
    expect(presets).not.toMatch(/param-gaps_da/)
    expect(helpText('results-evalue')).toMatch(/Spectra tagged in Da \(ion trap\) have no gapped tags/)
  })

  it('no check speaks of a FASTag program without the setting', () => {
    const cases: Record<string, string>[] = [{}, { fragment_tolerance_unit: 'Da', tolerance_by_analyzer: 'off' }]
    for (const values of cases) {
      const ids = preStartChecks({ input: '', values, supported: false, probe: null }).checks.map((c) => c.id)
      expect(ids).not.toContain('no-gaps-da-option')
    }
  })
})
