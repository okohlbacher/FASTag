// The Run QC tile model (runQcTiles.ts): what each tile says of a QC
// report's TSV, the reason of a value the report does not give, the tiles
// only some reports have, and that no tile makes a verdict (owner decision 2).
import { describe, expect, it } from 'vitest'
import pxd from '../fixtures/cli-dev/pxd000001-qc/run.qc.tsv?raw'
import { naReason, sci } from './qcModel'
import { PSM_KEYS, runQcTiles, type RunQcTile } from './runQcTiles'
import { QC_SECTION } from './tileLinks'

const HEAD = 'section\tkey\tvalue\tn\tdescription\n'
const tsv = (rows: [string, string, string, string][]): string => HEAD + rows.map(([k, v, n, d]) => `qc\t${k}\t${v}\t${n}\t${d}`).join('\n') + '\n'
const tile = (ts: RunQcTile[], id: string): RunQcTile => {
  const t = ts.find((x) => x.id === id)
  if (!t) throw new Error(`no tile ${id}`)
  return t
}
const IONS: [string, string, string, string][] = [
  ['qc_version', '4', '-', 'The qc section follows format 4.'],
  ['tic_area_ms1', '32384541828837.086', '1431', 'The area under the MS1 total ion current against time (trapezoids; intensity x s).'],
  ['tic_area', '4568737535807.213', '7534', 'The area under the total ion current.'],
  ['base_peak_intensity_max', '1748255104', '7534', 'The highest base peak intensity.'],
  ['half_tic_median_ms1', '0.015', '1431', 'The median half-TIC of the MS1 spectra.']
]

describe('runQcTiles on a real report (PXD000001, format 3)', () => {
  const ts = runQcTiles(pxd)
  it('has the handful, in order, each opening a section of the QC page', () => {
    expect(ts.map((t) => t.id)).toEqual(['rq-tagged', 'rq-charge', 'rq-instrument', 'rq-type', 'rq-ion', 'rq-kit', 'rq-redundancy'])
    for (const t of ts) expect(Object.values(QC_SECTION)).toContain(t.section)
  })
  it('says the share tagged to one decimal, with the counts', () => {
    expect(tile(ts, 'rq-tagged')).toMatchObject({ label: 'Strong tag (E ≤ 0.01)', value: '48.9 %', sub: '2,982 of 6,103 MS2 spectra', section: QC_SECTION.spectra })
    expect(tile(ts, 'rq-tagged').title).toMatch(/not a quality call/)
  })
  it('a folded 6+ bar is "6+", not "6++"', () => {
    const ts = runQcTiles(tsv([['precursor_charge_2', '80', '100', 'x'], ['precursor_charge_6', '3', '100', 'x'], ['precursor_charge_8', '2', '100', 'x'], ['precursor_charge_3', '5', '100', 'x']]))
    expect(tile(ts, 'rq-charge').value).toBe('2+ 80.0 % · 3+ 5.0 %')
    const only = runQcTiles(tsv([['precursor_charge_6', '3', '100', 'x'], ['precursor_charge_8', '2', '100', 'x'], ['precursor_charge_2', '1', '100', 'x']]))
    expect(tile(only, 'rq-charge').value).toBe('6+ 5.0 % · 2+ 1.0 %')
  })
  it('says the two most frequent charges', () => {
    const c = tile(ts, 'rq-charge')
    expect(c.value).toBe('2+ 61.4 % · 3+ 32.0 %')
    expect(c.sub).toBe('of 6,103 MS2 spectra')
    expect(c.title).toMatch(/4\+ 6\.0 %/)
    expect(c.section).toBe(QC_SECTION.charge)
  })
  it('names the instrument with its serial', () => {
    expect(tile(ts, 'rq-instrument')).toMatchObject({ value: 'LTQ Orbitrap Velos', sub: 'serial Slot 144 · started 2010-06-15 19:01' })
  })
  it('a format 3 report has no ion current: the tile says so, and why', () => {
    const t = tile(ts, 'rq-ion')
    expect(t).toMatchObject({ value: 'n/a', section: QC_SECTION.ion })
    expect(t.na).toMatch(/format 3.*no ion current rows/)
    expect(t.sub).toBe('not in this report')
  })
  it('has no PSM estimate tile without its rows', () => {
    expect(ts.find((t) => t.id === 'rq-psm')).toBeUndefined()
  })
})

describe('the ion current (format 4)', () => {
  const base: [string, string, string, string][] = [['tag_yield', '0.5', '10', 'The share.']]
  it('shows the TIC area and the base peak without "e" notation', () => {
    const t = tile(runQcTiles(tsv([...base, ...IONS])), 'rq-ion')
    expect(t.value).toBe('4.57 × 10¹²')
    expect(t.sub).toBe('TIC area, intensity × s · highest base peak 1.75 × 10⁹')
    expect(t.na).toBeUndefined()
    expect(t.title).toMatch(/MS1 TIC area \(intensity × s\): 3\.24 × 10¹³/)
    expect(t.title).toMatch(/MS1 half-TIC \(median\): 1\.5 % of the peaks/)
    expect(t.value + t.sub + t.title).not.toMatch(/\de[+-]?\d/)
  })
  it('a subsampled run gives n/a with the report\'s reason', () => {
    const why = 'The area under the total ion current of every spectrum is not given: the spectra were subsampled, so it would be the sample\'s.'
    const t = tile(runQcTiles(tsv([...base, ['qc_version', '4', '-', 'v'], ['tic_area', 'n/a', '-', why]])), 'rq-ion')
    expect(t).toMatchObject({ value: 'n/a', na: "The spectra were subsampled, so it would be the sample's", section: QC_SECTION.ion })
    expect(t.title).toMatch(/subsampled/)
  })
  it('sci and naReason', () => {
    expect(sci(1748255104)).toBe('1.75 × 10⁹')
    expect(sci(999999999)).toBe('1.00 × 10⁹')
    expect(sci(12345)).toBe('12,345')
    expect(sci(999999.5)).toBe('1.00 × 10⁶')
    // No "e" notation near zero either.
    expect(sci(0.0000001)).toBe('1.00 × 10⁻⁷')
    expect(sci(0.0042)).toBe('0.0042')
    expect(sci(0)).toBe('0')
    expect(sci(0.5)).toBe('0.5')
    expect(naReason('X is not given: an mzPeak input keeps no MS1 peaks.')).toBe('An mzPeak input keeps no MS1 peaks')
    expect(naReason('X is 5.')).toBeNull()
  })
})

describe('values the report does not give', () => {
  it('a redundancy row with no value is an n/a tile with its reason, not a missing tile', () => {
    const ts = runQcTiles(tsv([['redundancy_ms2', '0', '0', 'x'], ['redundancy_share', 'n/a', '0', 'The share of those MS2 in clusters.']]))
    expect(tile(ts, 'rq-redundancy')).toMatchObject({ value: 'n/a', na: 'No MS2 spectrum had peaks and a precursor to cluster.', sub: 'no MS2 spectrum had peaks and a precursor to cluster' })
  })
  it('a reason goes through the report-sentence wording rules (no flags, a space before %)', () => {
    const ts = runQcTiles(tsv([['instrument_model', 'n/a', '-', 'The instrument model is not known: the file said 5% under -fragment_tolerance 20.']]))
    expect(tile(ts, 'rq-instrument').na).not.toMatch(/-fragment_tolerance|\d%/)
  })
  it('an instrument it does not name says why', () => {
    const t = tile(runQcTiles(tsv([['instrument_model', 'n/a', '-', 'The instrument model is not known: the input does not state it.']])), 'rq-instrument')
    expect(t).toMatchObject({ value: 'Not stated', na: 'The input does not state it', sub: 'the input does not name it' })
    expect(t.title).toMatch(/does not state it/)
  })
  it('an instrument another report names stands in', () => {
    expect(tile(runQcTiles(tsv([['instrument_model', 'n/a', '-', 'The instrument model is not known: the input does not state it.']]), null, 'Q Exactive'), 'rq-instrument')).toMatchObject({ value: 'Q Exactive' })
  })
  it('no tag yield, no charges', () => {
    const ts = runQcTiles(tsv([['count_ms2', '10', '10', 'x']]))
    expect(tile(ts, 'rq-tagged')).toMatchObject({ value: 'n/a' })
    expect(tile(ts, 'rq-tagged').na).toMatch(/no tag yield rows/)
    expect(tile(ts, 'rq-tagged').title).toMatch(/no tag yield rows/)
    expect(tile(ts, 'rq-charge').na).toMatch(/no precursor charge rows/)
  })
  it('charges all unknown: no MS2 states its charge', () => {
    const ts = runQcTiles(tsv([['precursor_charge_0', '10', '10', 'x']]))
    expect(tile(ts, 'rq-charge')).toMatchObject({ value: 'n/a', na: 'No MS2 spectrum states its precursor charge.' })
  })
  it('says an incomplete report may be the cause, not a CLI version', () => {
    expect(tile(runQcTiles(tsv([['qc_version', '4', '-', 'v']])), 'rq-ion').na).toBe('This report (format 4) has no ion current rows: it may be incomplete, or written with another report format.')
  })
  it('a missing file or an empty text gives no tiles', () => {
    expect(runQcTiles(null)).toEqual([])
    expect(runQcTiles('')).toEqual([])
  })
})

describe('profile or centroided', () => {
  const run = (rows: [string, string, string, string][], probe = null as Parameters<typeof runQcTiles>[1]): RunQcTile => tile(runQcTiles(tsv(rows), probe), 'rq-type')
  it('from the input check\'s snapshot', () => {
    const t = run([['input', 'a.mzML', '-', 'x'], ['tag_yield', '0.5', '10', 'x']], { probed: 100, centroid: 100, profile: 0, unknown: 0 })
    expect(t).toMatchObject({ value: 'Centroided', sub: 'input check at run start: 100 MS2 spectra read' })
    expect(t.title).toMatch(/Centroided \(input check at run start\): all 100 MS2 spectra/)
    expect(t.na).toBeUndefined()
  })
  it('profile and mixed', () => {
    const rows: [string, string, string, string][] = [['input', 'a.mzML', '-', 'x']]
    expect(run(rows, { probed: 10, centroid: 0, profile: 10, unknown: 0 }).value).toBe('Profile')
    expect(run(rows, { probed: 10, centroid: 4, profile: 6, unknown: 0 }).value).toBe('Profile and centroided')
  })
  it('a Thermo raw file is read as vendor centroids', () => {
    expect(run([['input', 'a.raw', '-', 'x']]).value).toBe('Vendor centroids')
  })
  it('without a snapshot: "Not counted", with the reason', () => {
    const t = run([['input', 'a.mzML', '-', 'x'], ['tag_yield', '0.5', '10', 'x']])
    expect(t).toMatchObject({ value: 'Not counted' })
    expect(t.na).toMatch(/no profile rows.*input check had no answer/)
  })
  it('the report\'s own count of profile MS2 wins', () => {
    const t = run([['input', 'a.mzpeak', '-', 'x'], ['profile_ms2_picked', '90', '100', 'x'], ['profile_ms2_kept', '0', '100', 'x']])
    expect(t).toMatchObject({ value: 'Centroided by FASTag', sub: 'from the QC report' })
  })
  it('profile MS2 FASTag centroided in part: partly centroided, not "Profile"', () => {
    const t = run([['input', 'a.mzpeak', '-', 'x'], ['profile_ms2_picked', '90', '100', 'x'], ['profile_ms2_kept', '10', '100', 'x']])
    expect(t.value).toBe('Partly centroided by FASTag')
    expect(run([['input', 'a.mzpeak', '-', 'x'], ['profile_ms2_picked', '0', '100', 'x'], ['profile_ms2_kept', '10', '100', 'x']]).value).toBe('Profile')
  })
  it('MGF: read as centroided, said as the format\'s assumption and not as a finding', () => {
    const t = run([['input', 'a.mgf', '-', 'x']], { probed: 10, centroid: 10, profile: 0, unknown: 0, format: 'mgf' })
    expect(t).toMatchObject({ value: 'Read as centroided', sub: 'from the input format' })
    expect(t.title).toMatch(/MGF does not say/)
  })
  it('an input check that says nothing is "Not stated"', () => {
    const t = run([['input', 'a.mzML', '-', 'x']], { probed: 5, centroid: 0, profile: 0, unknown: 5 })
    expect(t.value).toBe('Not stated')
    expect(t.na).toBeDefined()
  })
})

describe('the PSM estimate (opt-in)', () => {
  const dev = ' Development calibration, not validated: a planning figure, not a count of identifications.'
  const psm: [string, string, string, string][] = [
    ['psm_estimate_class', 'FTMS', '6103', 'The calibration class of the run.'],
    [PSM_KEYS.count, '1234', '6103', `Estimated identified MS2.${dev}`],
    [PSM_KEYS.low, '1000', '6103', `The lower end.${dev}`],
    [PSM_KEYS.high, '1500', '6103', `The upper end.${dev}`],
    [PSM_KEYS.calibration, 'qcval-g3-00c7eeaf', '-', 'The calibration table\'s version.'],
    [PSM_KEYS.validated, '0', '-', 'The class has not passed the preregistered validation (yet).']
  ]
  it('is a tile only with its rows, last, with its interval and its label', () => {
    const ts = runQcTiles(tsv([['tag_yield', '0.5', '10', 'x'], ...psm]))
    const last = ts[ts.length - 1]
    expect(last).toMatchObject({ id: 'rq-psm', label: 'PSM estimate', value: '1,234', badge: 'estimate, opt-in', sub: '90 % interval 1,000 to 1,500 · development calibration' })
    expect(last.title).toMatch(/Calibration class FTMS, version qcval-g3-00c7eeaf\..*opt-in, and not an identification/)
    expect(last.title).toMatch(/not validated/)
  })
  it('a validated class says so', () => {
    const ok = psm.map((r) => (r[0] === PSM_KEYS.validated ? ([r[0], '1', r[2], r[3]] as [string, string, string, string]) : r))
    expect(tile(runQcTiles(tsv(ok)), 'rq-psm').sub).toBe('90 % interval 1,000 to 1,500 · validated calibration')
  })
  it('an estimate the run cannot make says why (the rows read n/a)', () => {
    const why = 'No PSM estimate: no analyser class holds 90 % of the MS2.'
    const ts = runQcTiles(tsv([['psm_estimate_class', 'n/a', '-', why], [PSM_KEYS.count, 'n/a', '-', why], [PSM_KEYS.low, 'n/a', '-', why], [PSM_KEYS.high, 'n/a', '-', why], [PSM_KEYS.validated, 'n/a', '-', why]]))
    expect(tile(ts, 'rq-psm')).toMatchObject({ value: 'n/a', na: 'No analyser class holds 90 % of the MS2', sub: 'No analyser class holds 90 % of the MS2', badge: 'estimate, opt-in' })
  })
  it('without an interval shows none', () => {
    expect(tile(runQcTiles(tsv([psm[1]])), 'rq-psm').sub).toBeUndefined()
  })
})

describe('no verdict (owner decision 2)', () => {
  it('no tile says good, poor, pass, fail, low or high of itself', () => {
    const ts = runQcTiles(tsv([['tag_yield', '0.01', '10', 'x'], ...IONS]))
    for (const t of ts) expect(`${t.value} ${t.sub ?? ''} ${t.title}`).not.toMatch(/\b(good|poor|bad|pass|fail|low|high|ok)\b/i)
    // The PSM tile and its tooltip too.
    const psm = runQcTiles(tsv([['psm_estimate', '5', '10', 'Estimated identified MS2. Development calibration, not validated: a planning figure, not a count of identifications.']]))
    for (const t of psm) expect(`${t.value} ${t.sub ?? ''}`).not.toMatch(/\b(good|poor|bad|pass|fail|low|high|ok)\b/i)
  })
})
