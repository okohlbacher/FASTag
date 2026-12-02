// Review round 3: the Overview of the workflows that write no digest, label
// or mass-gap report. Run QC names the instrument from its QC report and
// shows its own figures; Database reduction and the Mass-shift survey show
// theirs; a species report at another rank is summarised at that rank; the
// suggested settings and the evidence cutoff appear only where they say
// something about the run.
import { describe, expect, it } from 'vitest'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import shortlistTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.shortlist.tsv?raw'
import { buildOverview, qcFacts, reportRank, shortlistFacts, shownRunQc, shownTiles, topShift, type Overview, type Tile } from './overview'
import type { SpeciesReport } from '../types'
import type { RunQcTile } from './runQcTiles'

const LOG = ['139 MS2 spectra, 2028 tags']
const base = { log: LOG, reports: [], species: null, census: null, instrument: null }
const rq = (o: Overview, id: string): RunQcTile => {
  const t = o.runQc.find((x) => x.id === id)
  if (!t) throw new Error(`no Run QC tile ${id}`)
  return t
}
const tile = (o: Overview, id: string): Tile | undefined => [...o.figures, ...o.calls].find((t) => t.id === id)

const QC_WITH_INSTRUMENT = qcTsv.replace(
  /\nqc\tqc_version/,
  '\nrun\tinstrument_model\tOrbitrap Exploris 480\t-\tThe instrument.\nrun\tinstrument_serial_number\tMA10001\t-\tThe serial.\nrun\tstart_timestamp\t2024-01-02T10:00:00\t-\tThe start.\nqc\tqc_version'
)

const DELTA = ['delta\tspectra\ttop_interps\tlocalized\tresidues\tunlocalized\tunimod\tpsimod', '0.00\t500\t-\t0\t-\t0\t-\t-', '15.99\t42\tOxidation:12\t30\tM\t12\tOxidation\t-', '-17.03\t60\tGln->pyro-Glu:20\t10\tQ\t50\tGln->pyro-Glu\t-'].join('\n')
const COUNTS = 'key\tvalue\nms2_read\t139\nms2_tagged\t100\nms2_placed\t61\ncheck_tagged_le_ms2\tok\n'

describe('the Overview of Run QC', () => {
  it('names the instrument, serial and start time from the QC report', () => {
    const o = buildOverview({ ...base, params: { qc_out: '/d/a.qc.tsv' }, qc: QC_WITH_INSTRUMENT })
    const t = rq(o, 'rq-instrument')
    expect(t).toMatchObject({ value: 'Orbitrap Exploris 480' })
    expect(t.sub).toMatch(/serial MA10001.*started 2024-01-02/)
    expect(qcFacts(QC_WITH_INSTRUMENT)!.instrument).toBe('Orbitrap Exploris 480')
    // The row says it: it is not a figure as well where the row is shown.
    expect(shownTiles(o, { qc_out: '/d/a.qc.tsv' }).figures.some((f) => f.id === 'instrument')).toBe(false)
    // Where the row is not shown (the run did not ask for the QC report), the instrument figure is.
    expect(shownTiles(o, { digest_out: 'd', label_out: 'l' }).figures.some((f) => f.id === 'instrument')).toBe(true)
  })

  it('shows its tag yield and charge mix in the Run QC row, and no suggested settings of defaults alone', () => {
    const o = buildOverview({ ...base, params: { qc_out: '/d/a.qc.tsv' }, qc: qcTsv })
    expect(rq(o, 'rq-tagged').value).toBe('18.7 %')
    expect(rq(o, 'rq-tagged').sub).toBe('26 of 139 MS2 spectra')
    expect(rq(o, 'rq-charge').value).toMatch(/^2\+ 69\.8 %/)
    const shown = shownTiles(o, { qc_out: '/d/a.qc.tsv' })
    expect(shown.figures.map((t) => t.id)).toEqual(['spectra', 'tags'])
    expect(shownRunQc(o, { qc_out: '/d/a.qc.tsv' }).map((t) => t.id)).toEqual(['rq-tagged', 'rq-charge', 'rq-instrument', 'rq-type', 'rq-ion', 'rq-kit', 'rq-redundancy'])
    // A run that did not ask for the QC report has no row.
    expect(shownRunQc(o, { digest_out: 'd' })).toEqual([])
    expect(o.measured).toBe(false)
    // The acquisition line is short; its reasoning is a detail.
    for (const c of o.checks) expect(c.text.length).toBeLessThan(140)
  })
})

describe('Run QC tiles on the Overview (PLAN-qc-clarity step 4)', () => {
  it('the isobaric kit and the redundancy as the QC page says them', () => {
    const o = buildOverview({ ...base, params: { qc_out: '/d/a.qc.tsv' }, qc: qcTsv })
    expect(rq(o, 'rq-kit')).toMatchObject({ label: 'Isobaric kit', value: 'None seen' })
    expect(rq(o, 'rq-redundancy').value).toMatch(/^\d+\.\d %$/)
  })
  it('a kit call of qc_version 3 is the kit', () => {
    const v3 = qcTsv.replace(/\nqc\treporter_compatible_kits[^\n]*/, '\nqc\treporter_kit\ttmt6plex\t100\tThe kit.\nqc\treporter_kit_candidates\ttmt6plex\t-\tCandidates.')
    expect(rq(buildOverview({ ...base, params: { qc_out: '/d/a.qc.tsv' }, qc: v3 }), 'rq-kit')).toMatchObject({ value: 'TMT 6-plex' })
  })
  it('a report without reporter or redundancy rows has neither tile', () => {
    const bare = qcTsv.split('\n').filter((l) => !/\t(reporter_|redundancy_)/.test(l)).join('\n')
    const o = buildOverview({ ...base, params: { qc_out: '/d/a.qc.tsv' }, qc: bare })
    expect(o.runQc.find((t) => t.id === 'rq-kit')).toBeUndefined()
    expect(o.runQc.find((t) => t.id === 'rq-redundancy')).toBeUndefined()
  })
  it('a run without a QC report has no row, and keeps its instrument figure', () => {
    const o = buildOverview({ ...base, params: { digest_out: 'd' } })
    expect(o.runQc).toEqual([])
    expect(o.figures.some((f) => f.id === 'instrument')).toBe(true)
  })
})

describe('the Overview of Database reduction and the Mass-shift survey', () => {
  it('shows how many proteins the shortlist kept and whether the configuration was written', () => {
    expect(shortlistFacts(shortlistTsv)).toEqual({ kept: 1, of: 3 })
    const o = buildOverview({ ...base, params: { shortlist_out: '/d/a.shortlist.tsv' }, shortlist: shortlistTsv, config: true })
    expect(tile(o, 'shortlist')).toMatchObject({ value: '1 of 3 proteins kept' })
    expect(tile(o, 'shortlist')!.note).toMatch(/configuration written/)
    expect(shownTiles(o, { shortlist_out: 'x' }).figures.map((t) => t.id)).toContain('shortlist')
  })

  it('shows the placed spectra and the top shift away from 0, with its UniMod name', () => {
    expect(topShift(DELTA)).toEqual({ delta: '-17.03', spectra: 60, name: 'Gln->pyro-Glu' })
    const o = buildOverview({ ...base, params: { delta_out: 'd', delta_counts_out: 'c' }, delta: DELTA, deltaCounts: COUNTS })
    expect(tile(o, 'placed')).toMatchObject({ value: '61' })
    expect(tile(o, 'placed')!.note).toMatch(/of 100 MS2 spectra with any tag/)
    expect(tile(o, 'topshift')!.value).toBe('-17.03 Da (Gln->pyro-Glu)')
    expect(shownTiles(o, { delta_out: 'd', delta_counts_out: 'c' }).figures.map((t) => t.id)).toEqual(['spectra', 'tags', 'placed', 'topshift'])
  })
})

describe('a species report at another rank', () => {
  const family: SpeciesReport = {
    path: '/d/a.species.tsv',
    taxa: [
      { rank: 'family', taxid: 543, name: 'Enterobacteriaceae', observed: 30, adjusted: 30, q: 1e-9, call: 'present' },
      { rank: 'family', taxid: 9604, name: 'Hominidae', observed: 3, adjusted: 3, q: 0.4, call: 'not_detected' }
    ]
  } as SpeciesReport

  it('is summarised at its own rank, not as "no genus"', () => {
    expect(reportRank(family, 'family')).toBe('family')
    expect(reportRank(family, undefined)).toBe('family')
    const o = buildOverview({ ...base, species: family, params: { species: true, species_rank: 'family' } })
    expect(tile(o, 'genus')).toMatchObject({ label: 'Species (family level)', value: 'Enterobacteriaceae', tone: 'call' })
  })

  it('owner decision 1: no evidence-cutoff line at all (the GUI\'s 1,000 cutoff is gone)', () => {
    const o = buildOverview({ ...base, species: family, params: { species: true } })
    expect(o.checks.find((c) => c.gates)).toBeUndefined()
    // The panel filters it by the shown calls: none for a QC run.
    expect(shownTiles(o, { qc_out: 'q' }).calls).toHaveLength(0)
  })
})
