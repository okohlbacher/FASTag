// @ts-nocheck -- test-only file; reads index.css with node APIs
// Four display bugs the manual's CI screenshots showed (gui-matrix
// screenshots, 2026-12-07): the Tags table at 1200 px cut the Database hit,
// the Species card read "q = < 10⁻³⁰⁰", the Digest sentences broke inside
// "Lys-C", and on Linux the Extra columns checkbox read "ProFor / ma".
import { readFileSync } from 'node:fs'
import { render } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { autoWidths, fitMiddle, headChars } from '../ResultsTable'
import { eqText, fmtQ, splitNames } from '../digestReport'
import KeepNames from './KeepNames'
import ParamField from '../ParamField'
import { PARAM_BY_NAME } from '../paramLayout'

// The tags table of the manual's example run (Generate tags, Ion trap CID
// 0.5 Da, the example FASTA): its longest values.
const COLS = ['spectrum', 'tag', 'length', 'charge', 'nterm_mass', 'cterm_mass', 'extended', 'gapped', 'evalue', 'min_conf', 'mean_conf', 'fasta_hit', 'res_conf', 'db_proteins', 'db_genes', 'db_protein_count']
const ROWS = [
  ['controllerType=0 controllerNumber=1 scan=11539', 'ADGWAQAGT', '9', '1', '335.0987', '227.1566', '1', '0', '9.7e-16', '0.640', '0.859', 'fwd', '64 91 88 95 90 82 87 93 84', 'VIMSS17368@59-67', '-', '1'],
  ['controllerType=0 controllerNumber=1 scan=11482', 'TGAQAWGW', '8', '1', '245.1262', '317.1132', '1', '0', '9.24792e-11', '0.606', '0.713', 'rev', '61 81 82 70 83 61 62 71', 'VIMSS17368@59-67', '-', '1'],
  ['controllerType=0 controllerNumber=1 scan=11500', 'LVDTYGGMA', '9', '1', '113.0599', '156.1315', '1', '0', '4.7e-08', '0.339', '0.669', 'fwd', '51 93 55 32 70 81 66 60 59', 'VIMSS17021@27-35', '-', '1']
]
// A 1200 px window: the pane between the 24 px margins, its border, and a
// classic 15 px scroll bar (Linux).
const PANE = 1200 - 2 * 24 - 2 - 15
const sum = (w: Record<string, number>, cols: string[]): number => cols.reduce((a, c) => a + w[c], 0)

describe('1: the Tags table keeps Tag, E-value and Database hit in a 1200 px window', () => {
  it('a heading wraps at a space onto two lines: its longer line sizes the column', () => {
    expect(headChars('Fragment charge')).toBe('Fragment'.length)
    expect(headChars('Min. conf. (%)')).toBe('conf. (%)'.length)
    expect(headChars('Database hit')).toBe('Database'.length)
    expect(headChars('E-value')).toBe('E-value'.length)
  })

  it('the default columns fit whole; with Residue conf. (%) ticked, the hit\'s protein still shows', () => {
    const w = autoWidths(COLS, ROWS)
    const shown = ['spectrum', 'tag', 'charge', 'nterm_mass', 'cterm_mass', 'evalue', 'min_conf', 'mean_conf', 'fasta_hit']
    expect(sum(w, shown)).toBeLessThanOrEqual(PANE)
    // res_conf sits after the tag (displayOrder): the hit column starts in
    // view with at least the 120 px of a protein name (VIMSS17368).
    expect(sum(w, [...shown, 'res_conf']) - w.fasta_hit + 120).toBeLessThanOrEqual(PANE)
  })

  it('no column is narrower than what it draws', () => {
    const w = autoWidths(COLS, ROWS)
    // The scan beside the spectrum button, not the 45-character native ID.
    expect(w.spectrum).toBeGreaterThanOrEqual('scan=11539'.length * 9 + 20 + 22)
    expect(w.spectrum).toBeLessThan(200)
    // The hit's protein whole, at the upper-case width.
    expect(w.fasta_hit).toBeGreaterThanOrEqual('VIMSS17368'.length * 9 + 20)
    // Nine two-digit scores: 18 digits of 8.3 px (DejaVu Sans), 8 spaces.
    expect(w.res_conf).toBeGreaterThanOrEqual(Math.ceil(18 * 8.3 + 8 * 4 + 20))
    // 9.7 × 10⁻¹⁶ as drawn (the exponent at 12 px).
    expect(w.evalue).toBeGreaterThanOrEqual(Math.ceil(6 * 8.3 + 2 * 9 + 3 * 4 + 20))
  })
})

describe('1b: a cell is cut only when it does not fit the width it sized', () => {
  it('fitMiddle measures as autoWidths does', () => {
    const w = autoWidths(COLS, ROWS)
    for (const r of ROWS)
      for (const c of ['nterm_mass', 'cterm_mass', 'res_conf', 'tag', 'length']) {
        const v = r[COLS.indexOf(c)]
        expect(fitMiddle(v, w[c], c), c).toBe(v)
      }
    // Too narrow: the middle goes, the ends stay.
    expect(fitMiddle('64 91 88 95 90 82 87 93 84', 120, 'res_conf')).toMatch(/^64 .*….* 84$/)
    expect(fitMiddle('controllerType=0 controllerNumber=1 scan=11482', 150)).toBe('contr…an=11482')
  })
})

describe('2: a value that states its relation is not preceded by "="', () => {
  it('eqText', () => {
    expect(eqText(fmtQ(0))).toBe('< 10⁻³⁰⁰')
    expect(eqText(fmtQ(0.0123))).toBe('= 0.012')
    expect(eqText(fmtQ(3.16e-119))).toBe('= 3.2 × 10⁻¹¹⁹')
    expect(eqText('> 99 %')).toBe('> 99 %')
    expect(eqText('≤ 0.01')).toBe('≤ 0.01')
  })
})

describe('3: protease names are drawn unbroken', () => {
  it('splitNames sets the hyphenated names apart', () => {
    expect(splitNames('Trypsin fits 0.795 log-likelihood per tag end better than Lys-C.')).toEqual([
      'Trypsin fits 0.795 log-likelihood per tag end better than ',
      'Lys-C',
      '.'
    ])
    expect(splitNames('Asp-N and Glu-C; Lys-C/P')).toEqual(['', 'Asp-N', ' and ', 'Glu-C', '; ', 'Lys-C/P', ''])
    // Not inside a longer word or a hyphenated run.
    expect(splitNames('log-likelihood, C-terminal, Lys-Cys, Abc-D-e')).toHaveLength(1)
  })

  it('KeepNames: the name in a no-wrap span, the text unchanged', () => {
    const { container } = render(<p>
      <KeepNames text="Trypsin fits better than Lys-C." />
    </p>)
    expect(container.textContent).toBe('Trypsin fits better than Lys-C.')
    expect(container.querySelector('span.nobr')?.textContent).toBe('Lys-C')
  })
})

describe('4: Extra columns checkbox labels break between words only', () => {
  it('the checkbox row wraps whole labels; .field label keeps overflow-wrap: anywhere elsewhere', () => {
    render(<ParamField spec={PARAM_BY_NAME.get('columns')!} value={['res_conf']} onChange={() => {}} />)
    const group = document.getElementById('p-columns')!
    expect(group.classList.contains('check-row')).toBe(true)
    expect(group.querySelectorAll('label.check-inline')).toHaveLength(3)
    const css = readFileSync('src/index.css', 'utf8')
    expect(css).toMatch(/\.field \.check-inline \{[^}]*overflow-wrap: normal;/)
    expect(css).toMatch(/\.field \.check-row \{[^}]*flex-wrap: wrap;/)
    expect(css).toMatch(/\.nobr \{ white-space: nowrap; \}/)
  })
})
