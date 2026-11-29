// Gaps at a Da tolerance (1.16.6, PREREG-gaps-da held-out PASS): the CLI's
// default is off, the form shows it so under Tagging, advanced and sends it
// only when it is on, the Ion trap CID preset leaves it alone, and Help says
// what the default does to ion-trap tags and E-values (test spec GUI-W-TAGS-GAPS-DA).
import { act, render } from '@testing-library/react'
import { afterEach, describe, expect, it } from 'vitest'
import { ALWAYS_SENT, PARAM_BY_NAME, RENDERED, SECTIONS, humanName, hintText } from '../paramLayout'
import { PARAM_UI } from '../paramUi'
import HelpView, { PAGE_OF } from '../help/HelpView'
import { resetHelp, showHelpPage } from '../help/link'
import { INSTRUMENTS, applyInstrument, matchesInstrument } from './presets'
import { gapsDaCapabilityCheck } from '../inspector/checks'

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

describe('gaps_da: Gaps at a Da tolerance', () => {
  it('is off by default in the manifest, rendered under Tagging, advanced and not sent at its default', () => {
    const p = PARAM_BY_NAME.get('gaps_da')
    expect(p?.default).toBe('off')
    expect(p?.choices).toEqual(['on', 'off'])
    expect(RENDERED).toContain('gaps_da')
    expect(SECTIONS.find((s) => s.title === 'Tagging, advanced')?.params).toContain('gaps_da')
    expect(humanName('gaps_da')).toBe('Gaps at a Da tolerance')
    expect(ALWAYS_SENT.has('gaps_da')).toBe(false)
  })

  it('says the default and what it changes, without flags, in plain help', () => {
    const h = PARAM_UI['gaps_da'].help!
    expect(h.text).toMatch(/Off, the default/)
    expect(h.text).toMatch(/E-values are lower/)
    expect(h.tip).toMatch(/earlier versions/)
    for (const s of [h.text, h.tip ?? '', hintText('gaps_da', '')]) expect(s).not.toMatch(/(^|\s)-[a-z]/)
    expect(PARAM_UI['gaps'].help?.tip).toMatch(/Gaps at a Da tolerance/)
  })

  it('the Ion trap CID preset sets 0.5 Da and leaves gaps_da at its default', () => {
    const trap = INSTRUMENTS.find((p) => p.id === 'iontrap-cid')!
    expect(trap.unit).toBe('Da')
    const v = applyInstrument({}, trap)
    expect('gaps_da' in v).toBe(false)
    // An explicit choice survives a preset, and does not make the preset Custom.
    const on = applyInstrument({ gaps_da: 'on' }, trap)
    expect(on['gaps_da']).toBe('on')
    expect(matchesInstrument(on, trap)).toBe(true)
  })

  it('Help explains it where gapped tags, presets and E-values are explained', () => {
    const gapped = helpText('tags-gapped')
    expect(gapped).toMatch(/Spectra tagged with a tolerance in Da have no gapped tags by default/)
    expect(gapped).toMatch(/Ion trap CID/)
    expect(gapped).toMatch(/param-gaps_da/)
    const presets = helpText('tags-instrument')
    expect(presets).toMatch(/No preset changes Gaps at a Da tolerance/)
    expect(presets).toMatch(/param-gaps_da/)
    expect(helpText('results-evalue')).toMatch(/Spectra tagged in Da \(ion trap\) have no gapped tags by default/)
  })

  it('warns, without holding the run, when the FASTag program has no gaps_da (older than the app)', () => {
    expect(gapsDaCapabilityCheck({}, null)).toBeNull()
    expect(gapsDaCapabilityCheck({}, ['in', 'gaps', 'gaps_da'])).toBeNull()
    // A list without "in" is no option list (the probe failed): no claim.
    expect(gapsDaCapabilityCheck({}, ['gaps'])).toBeNull()
    // What that program does anyway: On, or every spectrum in ppm.
    expect(gapsDaCapabilityCheck({ gaps_da: 'on' }, ['in', 'gaps'])).toBeNull()
    expect(gapsDaCapabilityCheck({ fragment_tolerance_unit: 'ppm', tolerance_by_analyzer: 'off' }, ['in', 'gaps'])).toBeNull()
    expect(gapsDaCapabilityCheck({ fragment_tolerance_unit: 'Da', tolerance_by_analyzer: 'off' }, ['in', 'gaps'])?.id).toBe('no-gaps-da-option')
    const c = gapsDaCapabilityCheck({}, ['in', 'gaps'])
    expect(c?.level).toBe('warn')
    expect(c?.detail).toMatch(/whatever the setting says/)
    expect(c?.detail).not.toMatch(/(^|\s)-[a-z]/)
    // No gaps at all: nothing to say.
    expect(gapsDaCapabilityCheck({ gaps: '0' }, ['in', 'gaps'])).toBeNull()
  })
})
