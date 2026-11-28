// 1.16.5 UI test, M11: a (?) pop-up shows one description, short, and
// leaves the rest to Help.
import { fireEvent, render, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import HelpPopover, { POPOVER_SENTENCES, popoverTexts, sentences } from './HelpPopover'
import ParamField from '../ParamField'
import { PARAMS, PARAM_BY_NAME, uiOf } from '../paramLayout'

const open = (label: string): HTMLElement => {
  fireEvent.click(screen.getByRole('button', { name: `About ${label}` }))
  return screen.getByRole('dialog', { name: `About ${label}` })
}

describe('help pop-ups say one thing once (M11)', () => {
  it('splits sentences, not abbreviations or numbers', () => {
    expect(sentences("Names, e.g. 'Carbamidomethyl (C)'. At 0.5 Da. Done!")).toEqual(["Names, e.g. 'Carbamidomethyl (C)'.", 'At 0.5 Da.', 'Done!'])
  })

  it.each(['fixed_modifications', 'max_tags', 'res_conf'])('%s: the plain text only, never the CLI description beside it', (name) => {
    const spec = PARAM_BY_NAME.get(name)!
    render(<ParamField spec={spec} value={spec.default as string} onChange={() => {}} />)
    const pop = open(document.querySelector(`[data-param-help="${name}"]`)!.getAttribute('aria-label')!.replace(/^About /, ''))
    expect(pop.querySelector('.help-pop-cli')).toBeNull()
    expect(pop.textContent).not.toContain(spec.description.slice(0, 30))
    expect(pop.textContent).toContain('More in Help')
  })

  it('every setting: text and tip together keep at most three sentences', () => {
    expect(POPOVER_SENTENCES).toBe(3)
    for (const p of PARAMS) {
      const h = uiOf(p.name).help
      const t = popoverTexts(p.description, h?.text, h?.tip, h?.cliCovered)
      const n = sentences(t.text).length + (t.tip ? sentences(t.tip).length : 0)
      expect(n, p.name).toBeLessThanOrEqual(POPOVER_SENTENCES)
      expect(t.text.length, p.name).toBeGreaterThan(0)
    }
  })

  it('a long text is cut at a sentence, and the rest is in Help', () => {
    const more = 'One. Two. Three. Four. Five.'
    render(<HelpPopover name="fragment_tolerance" label="Instrument" description="A preset sets four options at once. Orbitrap 20 ppm." deflt="" more={more} />)
    const pop = open('Instrument')
    expect(pop.querySelector('.help-pop-text')!.textContent).toBe('One. Two. Three.')
    expect(pop.textContent).not.toContain('A preset sets')
    expect(pop.querySelector('[data-help="param-fragment_tolerance"]')!.textContent).toBe('More in Help')
  })
})
