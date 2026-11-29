// 1.16.5 UI test, M11: a (?) pop-up shows one description, short, and
// leaves the rest to Help.
import { fireEvent, render, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import HelpPopover, { INSTRUMENT_HELP, POPOVER_SENTENCES, popoverTexts, sentences } from './HelpPopover'
import { GLOSSARY, PAGES } from './content'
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
    // The (?), which keeps the focus, is described by the pop-up's texts.
    const q = document.querySelector(`[data-param-help="${name}"]`)!
    const ids = (q.getAttribute('aria-describedby') ?? '').split(' ')
    expect(ids.length).toBeGreaterThanOrEqual(2)
    for (const i of ids) expect(document.getElementById(i), i).not.toBeNull()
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

  it('the (?) of a setting with a tip is described by its text, tip and facts', () => {
    render(<HelpPopover name="extension" label="Extension" description="d" deflt="0" more="Grows a tag." tip="Raise it for longer tags." />)
    const pop = open('Extension')
    const q = screen.getByRole('button', { name: 'About Extension' })
    const described = (q.getAttribute('aria-describedby') ?? '').split(' ').map((i) => document.getElementById(i)?.textContent ?? '').join(' ')
    expect(described).toContain('Grows a tag.')
    expect(described).toContain('Raise it for longer tags.')
    expect(described).toContain('Command line:')
    expect(pop).toBeTruthy()
  })

  it('a long text is cut at a sentence, and the rest is in Help', () => {
    const more = 'One. Two. Three. Four. Five.'
    render(<HelpPopover name="fragment_tolerance" label="Instrument" description="A preset sets four options at once. Orbitrap 20 ppm." deflt="" more={more} />)
    const pop = open('Instrument')
    expect(pop.querySelector('.help-pop-text')!.textContent).toBe('One. Two. Three.')
    expect(pop.textContent).not.toContain('A preset sets')
    expect(pop.querySelector('[data-help="param-fragment_tolerance"]')!.textContent).toBe('More in Help')
  })

  // Review round 1 (codex, kimi, vibe).
  it('splits after a closing quote, and not after Fig., E. or a single capital', () => {
    expect(sentences('"One." "Two." "Three." "Four."')).toHaveLength(4)
    expect(sentences('He said “Done.” Next. Then.')).toEqual(['He said “Done.”', 'Next.', 'Then.'])
    expect(sentences('Use 20 ppm (for example, “Orbitrap.”) Next. Third.')).toHaveLength(3)
    expect(sentences('See Fig. 2. Next. Done.')).toEqual(['See Fig. 2.', 'Next.', 'Done.'])
    expect(sentences('Shipped for yeast, E. coli and human. Done.')).toEqual(['Shipped for yeast, E. coli and human.', 'Done.'])
  })

  it('keeps the case after an abbreviation, and a two-sentence tip whole', () => {
    expect(popoverTexts('d', 'First e.g. set 20 ppm. Done.').text).toBe('First e.g. set 20 ppm. Done.')
    const t = popoverTexts('d', 'One. Two. Three.', 'Do this. Only if it is valid.')
    expect(t.tip).toBe('Do this. Only if it is valid.')
    expect(t.text).toBe('One.')
    expect(t.cut).toBe(true)
  })

  it('an empty plain text falls back to the description', () => {
    expect(popoverTexts('Fallback description.', '').text).toBe('Fallback description.')
  })

  it('a pop-up without a Help entry of its own (a product note) shows its text whole', () => {
    const note = 'One. Two. Three. Four. Five.'
    expect(popoverTexts(note).text).toBe(note)
    render(<HelpPopover name="alkylation_out" label="Alkylation report" description={note} deflt="not written" />)
    expect(open('Alkylation report').querySelector('.help-pop-text')!.textContent).toBe(note)
  })

  it('the Instrument pop-up says "Command line" and opens the Help section on the presets', () => {
    render(<HelpPopover name="fragment_tolerance" label="Instrument" description="d" deflt="" more="m" flags={[{ name: 'fragment_tolerance', deflt: '20' }]} />)
    const pop = open('Instrument')
    expect(pop.querySelector('.help-pop-facts')!.textContent).toMatch(/^Command line:/)
    expect(pop.querySelector('[data-help]')!.getAttribute('data-help')).toBe(INSTRUMENT_HELP)
    const ids = new Set([...PAGES.flatMap((p) => p.sections.map((x) => x.id)), ...GLOSSARY.map((g) => g.id)])
    expect(ids.has(INSTRUMENT_HELP)).toBe(true)
  })
})
