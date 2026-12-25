// The Run QC tile model (runQcTiles.ts): what each tile says of a QC
// report's TSV, the reason of a value the report does not give, the tiles
// only some reports have, and that no tile makes a verdict (owner decision 2).
import { describe, expect, it } from 'vitest'
import pxd from '../fixtures/cli-dev/pxd000001-qc/run.qc.tsv?raw'
import { PSM_INTERVAL_NA, durationText, naReason, psmRows, sci } from './qcModel'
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

const RUN5: [string, string, string, string][] = [
  ['qc_version', '5', '-', 'The qc section follows format 5.'],
  ['run_duration', '4716.000000000007', '132', 'The run duration.'],
  ['ms2_rate', '1.5267175572519072', '120', 'MS2 per second.'],
  ['empty_ms2', '3', '120', 'Empty MS2.'],
  ['peak_density_median_ms2', '25', '120', 'Median peaks.'],
  ['injection_time_median_ms1', '12.5', '11', 'MS1 injection.'],
  ['injection_time_median_ms2', '54.000001', '120', 'MS2 injection.'],
  ['cycle_time_median_ms1', '6.600000000000005', '11', 'MS1 cycle.']
]
describe('the SILAC tile (qc_version 7)', () => {
  // RunQC.cpp's words.
  const WHAT = 'The SILAC labels of the run (Lys4, Arg6, Lys6, Lys8, Arg10): light and heavy isotope envelopes that elute together in MS1'
  const EXP = ' Experimental: not validated on independent runs.'
  const silac = (value: string, desc: string, open = 'none'): RunQcTile => tile(runQcTiles(tsv([['silac', value, '5000', desc + EXP], ['silac_unconfirmed', open, '5000', `${WHAT}, but no y1 ion or tag end confirms the label.${EXP}`]])), 'rq-silac')
  it('names the labels, and those not confirmed', () => {
    const t = silac('Lys8+Arg10', `${WHAT}, confirmed by the heavy forms' y1 ions or tag ends. Lys8: 321 pairs, 4.5 expected by chance.`, 'Lys4')
    expect(t).toMatchObject({ label: 'SILAC', value: 'Lys8, Arg10', badge: 'experimental', sub: 'not confirmed: Lys4' })
    expect(t.title).toMatch(/321 pairs/)
    expect(t.na).toBeUndefined()
  })
  it('none is an answer, not a missing value', () => {
    const t = silac('none', `${WHAT}.`)
    expect(t.value).toBe('None found')
    expect(t.sub).toBeUndefined()
    expect(t.na).toBeUndefined()
  })
  it('labels that nothing confirms are not "None found"', () => {
    expect(silac('none', `${WHAT}.`, 'Arg6 or Lys6')).toMatchObject({ value: 'None confirmed', sub: 'not confirmed: Arg6 or Lys6' })
  })
  it('n/a says why', () => {
    const na = 'The SILAC call (experimental) is not given: an MGF has no MS1 spectra.'
    expect(tile(runQcTiles(tsv([['silac', 'n/a', '-', na], ['silac_unconfirmed', 'n/a', '-', na]])), 'rq-silac')).toMatchObject({ value: 'n/a', sub: 'An MGF has no MS1 spectra', na: 'An MGF has no MS1 spectra' })
  })
  it('an older report has no such tile', () => {
    expect(runQcTiles(pxd).find((t) => t.id === 'rq-silac')).toBeUndefined()
  })
})

describe('the run-level tiles (qc_version 5)', () => {
  const ts = runQcTiles(tsv([['tag_yield', '0.5', '10', 'x'], ...RUN5]))
  it('says duration with the MS2 rate and cycle time, injection times, peaks per MS2', () => {
    expect(tile(ts, 'rq-duration')).toMatchObject({ value: '1 h 19 min', sub: 'MS2 rate 1.53 per s · MS1 cycle 6.6 s (median)', section: QC_SECTION.run })
    expect(tile(ts, 'rq-injection')).toMatchObject({ value: 'MS1 12.5 ms · MS2 54 ms' })
    expect(tile(ts, 'rq-peaks')).toMatchObject({ value: '25 (median)', sub: '3 empty MS2 spectra' })
  })
  it('is left out of an older report', () => {
    const old = runQcTiles(tsv([['tag_yield', '0.5', '10', 'x']]))
    expect(old.map((t) => t.id).filter((i) => /duration|injection|peaks/.test(i))).toEqual([])
  })
  it('a subsampled run and an input with no injection times say why', () => {
    const why = 'The run duration is not given: the spectra were subsampled, so it would be the sample\'s.'
    const inj = 'The median ion injection time is not given: no MS1 states an injection time.'
    const t2 = runQcTiles(tsv([['run_duration', 'n/a', '-', why], ['ms2_rate', 'n/a', '-', why], ['injection_time_median_ms1', 'n/a', '0', inj], ['injection_time_median_ms2', 'n/a', '0', inj], ['peak_density_median_ms2', '25', '10', 'x']]))
    expect(tile(t2, 'rq-duration')).toMatchObject({ value: 'n/a', na: "The spectra were subsampled, so it would be the sample's", sub: "The spectra were subsampled, so it would be the sample's" })
    expect(tile(t2, 'rq-injection')).toMatchObject({ value: 'n/a', na: 'No MS1 states an injection time' })
    expect(tile(t2, 'rq-peaks').sub).toBeUndefined()
  })
  it('one injection time n/a: the reason is on the tile, the other value stays', () => {
    const t = tile(runQcTiles(tsv(RUN5.map((r) => (r[0] === 'injection_time_median_ms1' ? [r[0], 'n/a', '0', 'The median ion injection time is not given: no MS1 states an injection time.'] as [string, string, string, string] : r)))), 'rq-injection')
    expect(t).toMatchObject({ value: 'MS1 n/a · MS2 54 ms', sub: 'MS1: no MS1 states an injection time' })
    expect(t.na).toBeUndefined()
  })
  it('a small value keeps its digits, the rate says what it is, the tooltips carry the definitions, "1 empty MS2 spectrum"', () => {
    const ts = runQcTiles(tsv(RUN5.map((r) => (r[0] === 'ms2_rate' ? [r[0], '0.0049', r[2], r[3]] as [string, string, string, string] : r[0] === 'empty_ms2' ? [r[0], '1', r[2], r[3]] as [string, string, string, string] : r))))
    expect(tile(ts, 'rq-duration').sub).toBe('MS2 rate 0.0049 per s · MS1 cycle 6.6 s (median)')
    expect(tile(ts, 'rq-duration').title).toMatch(/Run duration: 1 h 19 min\. The run duration\./)
    expect(tile(ts, 'rq-peaks').sub).toBe('1 empty MS2 spectrum')
  })
  it('durations', () => {
    expect(durationText(78.6000007)).toBe('78.6 s')
    expect(durationText(725)).toBe('12 min 5 s')
    expect(durationText(7199)).toBe('2 h 0 min')
    expect(durationText(3600)).toBe('1 h 0 min')
    expect(durationText(3599.7)).toBe('1 h 0 min')
    expect(durationText(179.7)).toBe('3 min 0 s')
    expect(durationText(119.96)).toBe('2 min 0 s')
    expect(durationText(-1.5)).toBe('-1.5 s')
    expect(runQcTiles(tsv([['ms2_rate', '0.0049', '1', 'r']])).find((t) => t.id === 'rq-duration')).toBeUndefined()
  })
  it('no verdict', () => {
    for (const t of ts) expect(`${t.value} ${t.sub ?? ''} ${t.title}`).not.toMatch(/\b(good|poor|bad|pass|fail|low|high)\b/i)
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
  it('an interval end that is not a finite number is n/a (FASTag since #322; "inf" from older reports)', () => {
    const na = 'The upper end of the estimate\'s 90 % interval (estimate x the class\'s factor). The value is not given: it is not a finite number (the class\'s factor in the calibration table, 1.7e+308, is too large).'
    const cases: [string, string, string, string][] = [
      ['n/a', '6103', na, 'It is not a finite number (the class\'s factor in the calibration table, 1.7e+308, is too large)'],
      ['inf', '6103', `The upper end.${dev}`, PSM_INTERVAL_NA],
      ['Infinity', '6103', 'x', PSM_INTERVAL_NA],
      ['-inf', '6103', 'x', PSM_INTERVAL_NA],
      ['nan', '6103', 'x', PSM_INTERVAL_NA]
    ]
    for (const [value, n, desc, reason] of cases) {
      const rows = psm.map((r) => (r[0] === PSM_KEYS.high ? ([r[0], value, n, desc] as [string, string, string, string]) : r))
      const t = tile(runQcTiles(tsv(rows)), 'rq-psm')
      expect(t).toMatchObject({ value: '1,234', sub: '90 % interval n/a · development calibration' })
      expect(t.na).toBeUndefined()
      const m = psmRows(rows.map(([key, v, , d]) => ({ key, value: v, desc: d })))!
      expect(m.find((x) => x.label === '90 % interval')).toMatchObject({ value: 'n/a', reason })
      expect(m[0]).toMatchObject({ label: 'PSM estimate', value: '1,234', reason: null })
      expect(`${t.sub} ${reason}`).not.toMatch(/\b(inf|infinity|nan|good|poor|bad|pass|fail|low|high|ok)\b/i)
    }
  })
  it('a report without one of the interval rows shows no interval, as before', () => {
    for (const missing of [PSM_KEYS.high, PSM_KEYS.low]) {
      const rows = psm.filter((r) => r[0] !== missing)
      expect(tile(runQcTiles(tsv(rows)), 'rq-psm').sub).toBe('development calibration')
      expect(psmRows(rows.map(([key, v, , d]) => ({ key, value: v, desc: d })))!.some((x) => x.label === '90 % interval')).toBe(false)
    }
  })
  it('v2 withholds the number of a run outside its class\'s range: said as where the run lies, no verdict (decision 2)', () => {
    const q = 'QC failure (low_peak_density): median MS2 peak count 42 < 49.83, far outside the FTMS range of the calibration table; the estimate would not hold. psm_estimate_unflagged keeps the number.'
    const rows: [string, string, string, string][] = [
      ['psm_estimate_class', 'FTMS', '5969', 'The calibration class of the run.'],
      [PSM_KEYS.count, 'qc_failure', '5969', q], [PSM_KEYS.low, 'qc_failure', '5969', q], [PSM_KEYS.high, 'qc_failure', '5969', q],
      [PSM_KEYS.calibration, 'psmv2-dev-20261202-r3', '-', 'v'], [PSM_KEYS.validated, '0', '-', 'v'],
      ['psm_estimate_model', 'v2', '-', 'm'], ['psm_estimate_sparse_ms2', '1982', '5969', 'Near-empty MS2: fewer than 15 peaks of positive intensity.'],
      ['psm_estimate_qc', 'qc_failure', '-', q], ['psm_estimate_qc_reasons', 'low_peak_density', '-', 'd'],
      ['psm_estimate_unflagged', '876.2', '5969', 'u']
    ]
    const t = tile(runQcTiles(tsv(rows)), 'rq-psm')
    expect(t.value).toBe('n/a')
    expect(t.na).toBe('Outside the FTMS range of the calibration table (median MS2 peak count 42 < 49.83): the number is withheld')
    expect(`${t.value} ${t.sub ?? ''} ${t.na ?? ''} ${t.title}`).not.toMatch(/\b(good|poor|bad|pass|fail|failure|low|high|ok)\b/i)
    const m = psmRows(rows.map(([key, value, , desc]) => ({ key, value, desc })))!
    expect(m.map((x) => [x.label, x.value])).toEqual([['PSM estimate', 'n/a'], ['Estimate outside the range', '876'], ['Near-empty MS2 (fewer than 15 peaks)', '1,982']])
    for (const x of m) expect(`${x.value} ${x.reason ?? ''} ${x.title}`).not.toMatch(/\b(pass|fail|failure|low|high)\b/i)
  })
  it('v2 on a run inside the range: the number, and the near-empty MS2 on the page', () => {
    const rows = [...psm, ['psm_estimate_sparse_ms2', '12', '6103', 'Near-empty MS2: fewer than 20 peaks of positive intensity.'] as [string, string, string, string]]
    expect(tile(runQcTiles(tsv(rows)), 'rq-psm').value).toBe('1,234')
    const m = psmRows(rows.map(([key, value, , desc]) => ({ key, value, desc })))!
    expect(m[m.length - 1]).toMatchObject({ label: 'Near-empty MS2 (fewer than 20 peaks)', value: '12' }) // the table's threshold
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
