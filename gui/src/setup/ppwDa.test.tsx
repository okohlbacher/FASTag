// Peaks per 100 Da at a Da tolerance (1.16.7, -peaks_per_window_da): empty
// (-1) by default, which uses Peaks per 100 Da, so a run that leaves it alone
// tags as before; shown under Advanced › Peaks next to Peaks per 100 Da, sent
// only when set, and a FASTag program without it gets a warning (test spec
// GUI-W-PEAKS-PPW-DA).
import { describe, expect, it } from 'vitest'
import { ALWAYS_SENT, PARAM_BY_NAME, RENDERED, SECTIONS, humanName, hintText, sentValues } from '../paramLayout'
import { PARAM_UI } from '../paramUi'
import { INSTRUMENTS, applyInstrument } from './presets'
import { ppwDaCapabilityCheck } from '../inspector/checks'

describe('peaks_per_window_da: Peaks per 100 Da at a Da tolerance', () => {
  it('is -1 (as Peaks per 100 Da) by default, rendered under Peaks and not sent at its default', () => {
    const p = PARAM_BY_NAME.get('peaks_per_window_da')
    expect(p?.default).toBe('-1')
    expect(p?.type).toBe('int')
    expect(RENDERED).toContain('peaks_per_window_da')
    const peaks = SECTIONS.find((s) => s.title === 'Peaks')?.params ?? []
    expect(peaks.indexOf('peaks_per_window_da')).toBe(peaks.indexOf('peaks_per_window') + 1)
    expect(humanName('peaks_per_window_da')).toBe('Peaks per 100 Da at a Da tolerance')
    expect(ALWAYS_SENT.has('peaks_per_window_da')).toBe(false)
    expect(PARAM_UI['peaks_per_window_da'].unset).toEqual({ value: '-1', placeholder: 'as Peaks per 100 Da' })
  })

  it('a run sends it only when a number other than -1 is set', () => {
    for (const v of ['-1', '', ' -1 ', '-1.0']) expect('peaks_per_window_da' in sentValues({ peaks_per_window_da: v })).toBe(false)
    expect('peaks_per_window_da' in sentValues({})).toBe(false)
    expect(sentValues({ peaks_per_window_da: '9' })['peaks_per_window_da']).toBe('9')
    expect(sentValues({ peaks_per_window_da: '0' })['peaks_per_window_da']).toBe('0')
  })

  it('says what empty and a number do, without flags, in plain help', () => {
    const h = PARAM_UI['peaks_per_window_da'].help!
    expect(h.text).toMatch(/Empty, the default, uses Peaks per 100 Da/)
    expect(h.text).toMatch(/spectra tagged in ppm always use Peaks per 100 Da/)
    for (const s of [h.text, h.tip ?? '', hintText('peaks_per_window_da', '')]) expect(s).not.toMatch(/(^|\s)-[a-z]/)
    expect(PARAM_UI['peaks_per_window'].help?.tip).toMatch(/Peaks per 100 Da at a Da tolerance/)
  })

  it('no instrument preset sets it', () => {
    for (const preset of INSTRUMENTS) expect('peaks_per_window_da' in applyInstrument({}, preset)).toBe(false)
  })

  it('warns, without holding the run, when the FASTag program has no peaks_per_window_da and a value is set', () => {
    const opts = ['in', 'peaks_per_window']
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '9' }, null)).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '9' }, [...opts, 'peaks_per_window_da'])).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '9' }, ['peaks_per_window'])).toBeNull()
    // Unset (empty or -1): that program does the same.
    expect(ppwDaCapabilityCheck({}, opts)).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '-1' }, opts)).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '' }, opts)).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '-01' }, opts)).toBeNull()
    // Every spectrum in ppm: nothing is tagged in Da.
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '9', fragment_tolerance_unit: 'ppm', tolerance_by_analyzer: 'off' }, opts)).toBeNull()
    expect(ppwDaCapabilityCheck({ peaks_per_window_da: '9', fragment_tolerance_unit: 'Da', tolerance_by_analyzer: 'off' }, opts)?.id).toBe('no-ppw-da-option')
    const c = ppwDaCapabilityCheck({ peaks_per_window_da: '0' }, opts)
    expect(c?.level).toBe('warn')
    expect(c?.detail).toMatch(/whatever this setting says/)
    expect(c?.detail).not.toMatch(/(^|\s)-[a-z]/)
  })
})
