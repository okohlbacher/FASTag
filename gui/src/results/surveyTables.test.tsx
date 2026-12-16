// D. Tabb's usability notes on the 1.23.2 Windows app (items 4, 10, 11, 12;
// output/dave-usability-2026-12-16): the suggested variable modification
// reads as a default, not a finding; the Mass-shift table puts the evidence
// beside its name and says where each column comes from; By residue gives the
// run's share of localized spectra, the survey's accounting and pooling by
// family. On his run (src/fixtures/cli-1.23/README.md: counts read off the
// files with awk).

import { act, fireEvent, render, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import { parseReport } from '../digestReport'
import { CLI_CASES, logLines, type CliCase } from '../testing/cliFixtures'
import { speciesFromTsv } from '../testing/speciesTsv'
import { installMockBridge } from '../testing/mockBridge'
import { click, flush } from '../testing/render'
import { buildOverview, settingWords } from './overview'
import OverviewPanel from './OverviewPanel'
import ReconView, { SHIFT_SOURCE, reconRerun } from './ReconView'
import { parseDelta } from './tables'
import { countsBeside, poolTables, sourceOf, surveyFunnel } from './shiftMatrix'
import s493Delta from '../fixtures/cli-1.23/pxd045734-s4_93-survey/S4_93.delta.tsv?raw'
import s493Counts from '../fixtures/cli-1.23/pxd045734-s4_93-survey/S4_93.delta_counts.tsv?raw'
import pxd1Delta from '../fixtures/cli-1.16/pxd000001-survey/run.delta.tsv?raw'
import lensN57 from '../fixtures/cli-1.16/pxd045734-lens/ah_4068_ZW_032115_UIF_N_57yo.delta.tsv?raw'

const model = (c: CliCase) =>
  buildOverview({
    log: logLines(c),
    reports: [parseReport(c.digest, '/d/r.digest.tsv'), parseReport(c.label, '/d/r.label.tsv')],
    species: speciesFromTsv(c.species, '/d/r.species.tsv'),
    census: null,
    params: c.params,
    instrument: null
  })
const varMods = (c: CliCase) => model(c).suggestions.find((s) => s.setting === 'variable M+15.995')!

describe('Suggested search settings: the variable modifications are a default, not measured (item 4)', () => {
  it('Characterize: "Oxidation (M) only", a default, and the way to the shifts the sample carries', () => {
    expect(settingWords('variable M+15.995')).toBe('Variable modifications')
    expect(varMods(CLI_CASES.v112)).toEqual({
      setting: 'variable M+15.995',
      value: 'Oxidation (M) only',
      evidence: 'default',
      note: 'default, not measured; FASTag does not suggest modifications from data; run the Mass-shift survey to see the shifts this sample carries',
      survey: true
    })
    // Copy says the same.
    expect(model(CLI_CASES.v112).copyText.split('\n')).toContain(
      'Variable modifications: Oxidation (M) only (default, not measured; FASTag does not suggest modifications from data; run the Mass-shift survey to see the shifts this sample carries)'
    )
  })

  it('a run that wrote the mass-shift table points to its tab, with no action', () => {
    const s = varMods(CLI_CASES.v112Fasta)
    expect(s).toMatchObject({ value: 'Oxidation (M) only', evidence: 'default', note: 'default, not measured; FASTag does not suggest modifications from data; the Mass shifts tab shows the shifts this sample carries' })
    expect(s.survey).toBeUndefined()
  })

  it('the panel links the note to the Mass shifts tab’s own action, not a new one', async () => {
    const onAction = vi.fn()
    const { rerender } = render(<OverviewPanel overview={model(CLI_CASES.v112)} params={CLI_CASES.v112.params} input="/d/a.mzML" busy={false} onAction={onAction} />)
    const row = within(screen.getByRole('table', { name: 'Suggested search settings' })).getByRole('row', { name: /^Variable modifications/ })
    expect(within(row).getByText('default')).toBeDefined()
    expect(row.textContent).toMatch(/Oxidation \(M\) only/)
    expect(row.textContent).toMatch(/not measured; FASTag does not suggest modifications from data; run the Mass-shift survey to see the shifts this sample carries: Choose a FASTA and run again$/)
    await click(within(row).getByRole('button', { name: 'Choose a FASTA and run again' }))
    // The very action of the Mass shifts tab's empty state (App.tsx adds the FASTA and the mass-gap report).
    expect(onAction).toHaveBeenCalledWith(reconRerun(CLI_CASES.v112.params))
    expect(onAction).toHaveBeenCalledWith({ kind: 'add-fasta', label: 'Choose a FASTA and run again', values: { delta_out: 'delta.tsv', extension: '3' } })
    rerender(<OverviewPanel overview={model(CLI_CASES.v112)} params={CLI_CASES.v112.params} input="/d/a.mzML" busy onAction={onAction} />)
    expect(within(row).getByRole('button', { name: 'Choose a FASTA and run again' }).hasAttribute('disabled')).toBe(true)
    // Not for an older run or another input (the form would not repeat it).
    rerender(<OverviewPanel overview={model(CLI_CASES.v112)} params={CLI_CASES.v112.params} input="/d/a.mzML" busy={false} actionable={false} onAction={onAction} />)
    expect(within(row).queryByRole('button')).toBeNull()
  })

  it('with a FASTA and no mass-shift table, the action writes the reports', async () => {
    const onAction = vi.fn()
    const c = CLI_CASES.v112ReconExt2
    render(<OverviewPanel overview={model(c)} params={c.params} input="/d/a.mzML" busy={false} onAction={onAction} />)
    const row = within(screen.getByRole('table', { name: 'Suggested search settings' })).getByRole('row', { name: /^Variable modifications/ })
    await click(within(row).getByRole('button', { name: 'Write these reports and run again' }))
    expect(onAction).toHaveBeenCalledWith(reconRerun(c.params))
  })
})

const S493 = '/lens/S4_93.delta.tsv'
const heads = (grid: HTMLElement): string[] => within(grid).getAllByRole('columnheader').map((h) => (h.textContent ?? '').replace(/[↑↓]/g, '').trim())
const titles = (grid: HTMLElement): Record<string, string> =>
  Object.fromEntries(within(grid).getAllByRole('columnheader').map((h) => [(h.textContent ?? '').replace(/[↑↓]/g, '').trim(), h.querySelector('[title]')?.getAttribute('title') ?? h.getAttribute('title') ?? '']))

async function openLens(counts: string | null = s493Counts) {
  const mock = installMockBridge()
  mock.reportFiles = { [S493]: s493Delta, ...(counts == null ? {} : { '/lens/S4_93.delta_counts.tsv': counts }) }
  render(<ReconView massgap={null} tables={{ delta: S493 }} onOpen={vi.fn()} />)
  await flush()
  return mock
}

describe('Mass-shift table: the evidence beside the name, and the source of each column (item 10)', () => {
  it('Sites and Localized follow Best name; the bundled list says its site is not observed', async () => {
    await openLens()
    const grid = screen.getByRole('grid', { name: 'Mass-shift table' })
    expect(heads(grid).slice(0, 7)).toEqual(['Gap (Da)', 'Best name', 'Sites', 'Localized', 'Spectra', 'Top interpretations', 'Nearest known mass (usual site, not observed)'])
    // awk: 1381 rows of 0.5 Da or more.
    expect(grid.getAttribute('aria-rowcount')).toBe('1382')
    // The +16.0005 row: Oxidation@W/M on 3 W and 2 M spectra, 7 localized of 38.
    const ox = within(grid).getAllByRole('row').find((r) => within(r).queryAllByRole('gridcell')[0]?.textContent === '16.0005')!
    expect(within(ox).getAllByRole('gridcell').slice(0, 5).map((c) => c.textContent)).toEqual(['16.0005', 'Oxidation@W/M', 'W:3,M:2,N-term|M:1,N-term|W:1', '7', '38'])
  })

  it('a row without localized spectra can have a Best name: from the mass, or its parent’s', async () => {
    // Four rows of the table, as written: the 13C variant 1.9805 of 0.9850,
    // and -18.0020, named from its composition.
    const lines = s493Delta.split('\n')
    const keep = lines.filter((l, k) => k === 0 || /^(0\.9850|1\.9805|-18\.0020|16\.0005)\t/.test(l))
    expect(keep).toHaveLength(5)
    const mock = installMockBridge()
    mock.reportFiles = { '/lens/four.delta.tsv': `${keep.join('\n')}\n` }
    render(<ReconView massgap={null} tables={{ delta: '/lens/four.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    const grid = screen.getByRole('grid', { name: 'Mass-shift table' })
    const row = (gap: string): string[] => {
      const r = within(grid).getAllByRole('row').find((x) => within(x).queryAllByRole('gridcell')[0]?.textContent === gap)!
      return within(r).getAllByRole('gridcell').slice(0, 4).map((c) => c.textContent ?? '')
    }
    expect(row('-18.0020')).toEqual(['-18.0020', 'Glu->pyro-Glu', '', '0'])
    expect(row('0.9850')[1]).toMatch(/^Deamidated@/)
    expect(row('1.9805')).toEqual(['1.9805', `${row('0.9850')[1]} + isotope error +1`, '', '0'])
  })

  it('every header names its source: table counts, survey, placements, bundled list or mass-gap list', async () => {
    await openLens()
    const t = titles(screen.getByRole('grid', { name: 'Mass-shift table' }))
    expect(t['Gap (Da)']).toContain(SHIFT_SOURCE.table)
    expect(t['Spectra']).toContain(SHIFT_SOURCE.table)
    // Only the columns that are empty without localized spectra say so (awk:
    // of 1,166 shifted rows with none, 1,107 have unlocalized and 362
    // ambiguous spectra; Best name: -18.0020 Glu->pyro-Glu from the mass).
    for (const c of ['Sites', 'Unimod match', 'Isobars']) expect(t[c], c).toContain(SHIFT_SOURCE.survey)
    for (const c of ['Localized', 'Fragment-localized', 'Sequence-constrained', 'Unlocalized', 'Ambiguous']) {
      expect(t[c], c).toContain(SHIFT_SOURCE.localization)
      expect(t[c], c).not.toMatch(/has none/)
    }
    expect(t['Best name']).toContain(SHIFT_SOURCE.bestName)
    expect(t['Best name']).not.toMatch(/has none/)
    for (const c of ['Isotope error', 'Observation class', 'Isotope of']) expect(t[c], c).toContain(SHIFT_SOURCE.surveyMass)
    expect(t['Top interpretations']).toContain(SHIFT_SOURCE.recon)
    expect(t['Nearest known mass (usual site, not observed)']).toContain(SHIFT_SOURCE.list)
    for (const c of ['Composition', 'Family']) expect(t[c], c).toContain(SHIFT_SOURCE.massgap)
    for (const [c, v] of Object.entries(t)) expect(v, c).toMatch(/Source: /)
    // The sort button carries it too: the th's title reaches only the mouse.
    for (const h of within(screen.getByRole('grid', { name: 'Mass-shift table' })).getAllByRole('columnheader'))
      expect(within(h).getByRole('button').getAttribute('aria-description')).toBe(h.getAttribute('title'))
  })

  it('a table of FASTag 1.16 keeps its columns, Sites and Localized beside Best name', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run01.delta.tsv': pxd1Delta }
    render(<ReconView massgap={null} tables={{ delta: '/d/run01.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    expect(heads(screen.getByRole('grid', { name: 'Mass-shift table' })).slice(0, 5)).toEqual(['Gap (Da)', 'Best name', 'Sites', 'Localized', 'Spectra'])
  })
})

const sumLine = (): string => document.querySelector('.recon-tables .report-sum')?.textContent ?? ''

describe('By residue: the run’s share, the survey’s accounting, and families (items 11, 12)', () => {
  it('states the share against every shifted spectrum, and why the survey counts more', async () => {
    await openLens(null)
    await click(screen.getByRole('button', { name: 'By residue' }))
    // awk: 3,042 shifted spectra, 419 localized; 215 rows with one hold 1,343
    // (876 unlocalized); 7 localized under 0.5 Da, 426 in all.
    expect(sumLine()).toBe(
      '419 of 3,042 shifted spectra (14 %) are localized. Shown (Localized at least 1): 215 mass shifts with 1,343 spectra: 419 localized (31 %), 876 unlocalized. 7 more localized spectra with a gap under 0.5 Da are left out (unshifted placements), so the survey counts 426 localized.'
    )
    // Without its accounting beside it, no funnel.
    expect(screen.queryByRole('region', { name: 'Survey accounting' })).toBeNull()
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'Localized at least' }), { target: { value: '0' } }))
    expect(sumLine()).toBe('1,381 mass shifts with 3,042 spectra: 419 localized (14 %), 2,492 unlocalized. 7 more localized spectra with a gap under 0.5 Da are left out (unshifted placements), so the survey counts 426 localized.')
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'Localized at least' }), { target: { value: '100' } }))
    expect(sumLine()).toMatch(/^419 of 3,042 shifted spectra \(14 %\) are localized\. No mass shift has that many localized spectra\. 7 more/)
  })

  it('a table with no shift of 0.5 Da or more says so, not that a filter hides its rows', async () => {
    // S4_93's 13 rows under 0.5 Da (985 spectra, 7 localized), alone.
    const lines = s493Delta.split('\n')
    const small = lines.filter((l, k) => k === 0 || (l !== '' && Math.abs(Number(l.split('\t')[0])) < 0.5))
    expect(small).toHaveLength(14)
    const mock = installMockBridge()
    mock.reportFiles = { '/lens/small.delta.tsv': `${small.join('\n')}\n` }
    render(<ReconView massgap={null} tables={{ delta: '/lens/small.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    await click(screen.getByRole('button', { name: 'By residue' }))
    await waitFor(() => expect(sumLine()).not.toBe(''))
    expect(sumLine()).toBe('No mass shift: every row has a gap under 0.5 Da. The survey counts 7 localized spectra, all with a gap under 0.5 Da (unshifted placements, left out).')
    expect(screen.getAllByText('No mass shift: every row has a gap under 0.5 Da.').length).toBeGreaterThan(0)
    expect(screen.queryByText(/has that many localized spectra/)).toBeNull()
  })

  it('shows the funnel from the run’s accounting: placed, sampled, gap inside the peptide, localized, ambiguous, tie', async () => {
    const mock = await openLens()
    await click(screen.getByRole('button', { name: 'By residue' }))
    const funnel = await screen.findByRole('region', { name: 'Survey accounting' })
    expect(mock.reportCalls).toContain('/lens/S4_93.delta_counts.tsv')
    const stats = within(funnel).getAllByRole('term').map((dt) => [dt.textContent, dt.nextElementSibling?.textContent])
    expect(stats).toEqual([
      ['Placed', '4,166'],
      ['Sampled', '4,027'],
      ['Gap inside the peptide', '2,924'],
      ['Localized', '426'],
      ['Ambiguous', '943'],
      ['Unlocalized (tie)', '1,555']
    ])
    expect(funnel.textContent).toMatch(/S4_93\.delta_counts\.tsv/)
    const title = (label: string): string => within(funnel).getByText(label).closest('.stat')!.getAttribute('title') ?? ''
    expect(title('Placed')).toBe('MS2 spectra placed on the database, of 22,233 whose tags reached placement')
    expect(title('Sampled')).toMatch(/139 spectra with a clamped flank left out$/)
    expect(title('Gap inside the peptide')).toMatch(/969 placed exactly and 134 with the gap at the peptide end have no site to choose$/)
    expect(title('Localized')).toMatch(/^259 fragment-localized .* and 167 sequence-constrained/)
    // The same breakdowns in words, for the keyboard (review of #382).
    expect(within(funnel).getByTestId('funnel-detail').textContent?.replace(/\s+/g, ' ').trim()).toBe(
      'Tags of 22,233 spectra reached placement. Not sampled: 139 with a clamped flank. No site to choose: 969 placed exactly, 134 with the gap at the peptide end. Localized: 259 by the fragments, 167 by a one-residue region.'
    )
  })

  it('no funnel from another run’s accounting beside the table', async () => {
    // The 1.15 fixture's accounting: 1 row, 5 spectra; not this table's.
    const other = s493Counts.replace(/^rows\t1394$/m, 'rows\t1393')
    await openLens(other)
    await click(screen.getByRole('button', { name: 'By residue' }))
    await flush()
    expect(screen.queryByRole('region', { name: 'Survey accounting' })).toBeNull()
  })

  it('pools a run’s rows by family on request: oxidation over 15 rows is one', async () => {
    await openLens()
    await click(screen.getByRole('button', { name: 'By residue' }))
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'Localized at least' }), { target: { value: '0' } }))
    const grid = (): HTMLElement => screen.getByRole('grid', { name: 'Mass shifts by residue' })
    expect(grid().getAttribute('aria-rowcount')).toBe('1382')
    await click(screen.getByRole('checkbox', { name: 'Pool rows by family' }))
    // awk: 108 shifted rows in 21 families: 1381 - 108 + 21 rows.
    expect(grid().getAttribute('aria-rowcount')).toBe(String(1381 - 108 + 21 + 1))
    const row = (name: string): string[] => {
      const r = within(grid()).getAllByRole('row').find((x) => within(x).queryAllByRole('gridcell')[1]?.textContent === name)!
      return within(r).getAllByRole('gridcell').slice(0, 4).map((c) => c.textContent ?? '')
    }
    expect(row('Deamidated (family)').slice(1)).toEqual(['Deamidated (family)', '289', '48'])
    expect(row('Oxidation (family)')).toEqual(['15.9960', 'Oxidation (family)', '166', '20'])
    const gap = within(grid()).getAllByRole('row').find((x) => within(x).queryAllByRole('gridcell')[1]?.textContent === 'Oxidation (family)')!
    expect(within(gap).getAllByRole('gridcell')[0].getAttribute('title')).toBe('Pooled from 15 rows of 1 table, gaps 15.9810 to 18.0170 Da')
    expect(screen.getByText(/The rows of one family are one row/)).toBeTruthy()
    // The run's share does not change; the rows are counted as rows.
    expect(sumLine()).toMatch(/^1,294 rows with 3,042 spectra: 419 localized \(14 %\)/)
    await click(screen.getByRole('checkbox', { name: 'Pool rows by family' }))
    expect(grid().getAttribute('aria-rowcount')).toBe('1382')
  })

  it('a table without a family column offers no family pooling', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run01.delta.tsv': pxd1Delta }
    render(<ReconView massgap={null} tables={{ delta: '/d/run01.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    await click(screen.getByRole('button', { name: 'By residue' }))
    await waitFor(() => expect(screen.getByRole('grid', { name: 'Mass shifts by residue' })).toBeTruthy())
    expect(screen.queryByRole('checkbox', { name: 'Pool rows by family' })).toBeNull()
  })

  it('a table without families pooled with one that has them: the shift stays one row', async () => {
    // Review of #382: a 1.16 table's +15.995 row stayed apart from the
    // Oxidation family of a 1.23 table at the same mass.
    const OLD = '/lens/N57.delta.tsv'
    const mock = installMockBridge()
    mock.reportFiles = { [OLD]: lensN57, [S493]: s493Delta }
    render(<ReconView massgap={null} tables={{ delta: OLD }} onOpen={vi.fn()} />)
    await flush()
    await click(screen.getByRole('button', { name: 'By residue' }))
    await waitFor(() => expect(screen.getByRole('grid', { name: 'Mass shifts by residue' })).toBeTruthy())
    expect(screen.queryByRole('checkbox', { name: 'Pool rows by family' })).toBeNull()
    mock.nextPickFiles = [S493]
    await click(screen.getByRole('button', { name: 'Add tables…' }))
    await waitFor(() => expect(screen.getByText(/^Pooled:/)).toBeTruthy())
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'Localized at least' }), { target: { value: '0' } }))
    await click(screen.getByRole('checkbox', { name: 'Pool rows by family' }))
    const grid = screen.getByRole('grid', { name: 'Mass shifts by residue' })
    const ox = within(grid)
      .getAllByRole('row')
      .map((r) => within(r).queryAllByRole('gridcell').map((c) => c.textContent ?? ''))
      .filter((c) => c.length > 0 && Math.abs(Number(c[0]) - 16) < 0.03)
    // The old table's 15.9950 (84 spectra) leads the family it joined.
    expect(ox.map((c) => c.slice(0, 3))).toEqual([['15.9950', 'Oxidation (family)', '2']])
  })
})

describe('shiftMatrix: the accounting beside a table, and families', () => {
  it('names the accounting as the app names the run’s files', () => {
    expect(countsBeside('/lens/S4_93.delta.tsv')).toBe('/lens/S4_93.delta_counts.tsv')
    expect(countsBeside('C:\\r\\x.delta.tsv')).toBe('C:\\r\\x.delta_counts.tsv')
    expect(countsBeside('/r/delta.tsv')).toBe('/r/delta_counts.tsv')
  })

  it('reads the funnel only when the accounting is the table’s', () => {
    const t = parseDelta(s493Delta, S493)
    expect(surveyFunnel(s493Counts, t)).toEqual({ tagged: 22233, placed: 4166, clamped: 139, samples: 4027, exact: 969, region: 2924, terminal: 134, fragment: 259, sequence: 167, ambiguous: 943, unlocalized: 1555 })
    expect(surveyFunnel(s493Counts.replace(/^rows_spectra_sum\t4027$/m, 'rows_spectra_sum\t4026'), t)).toBeNull()
    expect(surveyFunnel(s493Counts.replace(/^gap_ambiguous\t943\n/m, ''), t)).toBeNull()
    expect(surveyFunnel(null, t)).toBeNull()
  })

  it('pools families across tables, the rows without one by mass', () => {
    const src = sourceOf(parseDelta(s493Delta, S493))!
    const one = poolTables([src], 'terminus', 0, 0.5, true)
    const two = poolTables([src, { ...src, path: '/lens/copy.delta.tsv' }], 'terminus', 0.004, 0.5, true)
    const ox = (m: typeof one) => m.rows.find((r) => r.name === 'Oxidation (family)')!
    expect([ox(one).spectra, ox(one).localized, ox(one).members, ox(one).tables]).toEqual([166, 20, 15, 1])
    expect([ox(two).spectra, ox(two).localized, ox(two).members, ox(two).tables]).toEqual([332, 40, 30, 2])
    expect(ox(one).names).toMatch(/^Family Oxidation: 15 rows\. Best names of the pooled rows: /)
    expect(two.rows).toHaveLength(one.rows.length)
    expect([one.spectra, one.localized, one.byFamily]).toEqual([3042, 419, true])
  })

  it('pools by mass first, so a table without families joins them and no shift is split', () => {
    const src = sourceOf(parseDelta(s493Delta, S493))!
    const bare = { ...src, path: '/old/copy.delta.tsv', rows: src.rows.map((r) => ({ ...r, family: '' })) }
    const one = poolTables([src], 'terminus', 0, 0.5, true)
    const mixed = poolTables([src, bare], 'terminus', 0.004, 0.5, true)
    const near16 = (m: typeof one) => m.rows.filter((r) => Math.abs(r.delta - 16) < 0.03)
    expect(near16(mixed).map((r) => [r.key, r.name, r.spectra, r.localized, r.members, r.tables])).toEqual([['15.9960', 'Oxidation (family)', 332, 40, 30, 2]])
    expect(mixed.rows).toHaveLength(one.rows.length)
    // Mass only: the same rows merged per mass, every one in both tables.
    const byMass = poolTables([src, bare], 'terminus', 0.004, 0.5, false)
    expect(near16(byMass).every((r) => r.tables === 2)).toBe(true)
    // A real 1.16 table (no family column) with the 1.23 one: one row from 15.97 to 16.03 Da (16.0325 is Met->Phe).
    const old = sourceOf(parseDelta(lensN57, '/lens/N57.delta.tsv'))!
    const both = poolTables([old, src], 'terminus', 0.004, 0.5, true)
    expect(near16(both).map((r) => [r.key, r.name, r.tables])).toEqual([['15.9950', 'Oxidation (family)', 2]])
  })
})
