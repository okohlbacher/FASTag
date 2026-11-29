// @ts-nocheck -- test-only file
// F2 of the GUI fix round after the 1.16.5 UI test (output/ui-test-1.16.5,
// FIX-F2.md): the Results and export findings, each with a test that failed
// before its fix.
import { act, fireEvent, render, screen, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click, flush } from '../testing/render'
import { CLI_CASES, logLines } from '../testing/cliFixtures'
import { speciesFromTsv } from '../testing/speciesTsv'
import { alkylationCall, parseReport, section, value } from '../digestReport'
import { buildOverview, speciesLowEvidence, SPECIES_MIN_SPECTRA } from './overview'
import OverviewPanel, { noteAfterBadge, notWrittenReason } from './OverviewPanel'
import { cancelledNotice, noDatabaseNotice, clock, stamp } from './ResultTabs'
import SpeciesPanel from '../SpeciesPanel'
import DigestPanel, { plainSentence } from '../DigestPanel'
import DataTable from './DataTable'
import ReconView, { interpText } from './ReconView'
import { initialRange } from './MassGapChart'
import ReportTable, { qcSummary } from './ReportTable'
import { QC_HOW_TO_READ, profileLine, qcTiles } from './qcModel'
import ResultsTable, { columnLabel, columnTitle, EVALUE_TITLE } from '../ResultsTable'
import { workflowReportsOf } from './workflowReports'
import { REPORT_PARAMS } from '../app/paths'
import speciesTsv from '../fixtures/cli-1.15/workflows/species/run01.tags.species.tsv?raw'
import speciesOut from '../fixtures/cli-1.15/workflows/species/run01.stdout?raw'
import speciesErr from '../fixtures/cli-1.15/workflows/species/run01.stderr?raw'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import checkHeader from '../fixtures/cli-1.16/ecoli-extra-1.16.5/run01.check_header.tsv?raw'
import alkTags from '../fixtures/cli-1.16/ecoli-extra-1.16.5/run01.alkylation_tags.tsv?raw'
import humanDelta from '../fixtures/cli/v112-pxd014764-delta-ext3/run.delta.tsv?raw'
import chymoSpecies from '../fixtures/cli/batch/pxd040407-chymo/run.tags.species.tsv?raw'
import { suggestedOrganism, noOrganismReason } from './speciesRule'
import { spectraOutput } from './ResultTabs'

const speciesLog = [...speciesErr.split('\n'), ...speciesOut.split('\n')].filter((l) => l.trim() !== '')
const speciesRun = () =>
  buildOverview({ log: speciesLog, reports: [], species: speciesFromTsv(speciesTsv, '/d/run01.tags.species.tsv'), census: null, params: { species: true }, instrument: null })
const tile = (o, id) => [...o.figures, ...o.calls].find((t) => t.id === id)

describe('C2: a weak species ranking is no result', () => {
  it('the species cutoff is the CLI\'s own (species_call_min_units, 200)', () => {
    expect(SPECIES_MIN_SPECTRA).toBe(200)
    expect(speciesLowEvidence(47, {})).toEqual({ spectra: 47, min: 200 })
    expect(speciesLowEvidence(250, {})).toBeNull()
    expect(speciesLowEvidence(150, { species_call_min_units: '100' })).toBeNull()
    expect(speciesLowEvidence(null, {})).toBeNull()
  })

  it('the E. coli example (47 spectra with taxon evidence): too little evidence, genus level, no database suggested', () => {
    const o = speciesRun()
    const g = tile(o, 'genus')
    expect(g).toMatchObject({ label: 'Species (genus level)', value: 'too little evidence (47 spectra)', tone: 'low' })
    expect(g.note).toMatch(/^47 of 139 MS2 spectra gave taxon evidence, fewer than the 200 a species call needs\. First in the ranking: Cricetulus \(10 spectra\); a ranking, not a detection\.$/)
    expect(o.suggestions.find((s) => s.setting === 'database')).toMatchObject({ value: 'not suggested', evidence: 'default' })
    expect(o.suggestions.some((s) => /proteome/.test(s.value))).toBe(false)
  })

  it('no command-line words in any tile, and the decoy call in words', () => {
    const called = buildOverview({ log: logLines(CLI_CASES.v112Call), reports: [], species: speciesFromTsv(CLI_CASES.v112Call.species, '/d/a.species.tsv'), census: null, params: CLI_CASES.v112Call.params, instrument: null })
    expect(tile(called, 'genus').note).toMatch(/^called present \(tested against decoy tags\)/)
    for (const o of [called, speciesRun()]) for (const t of [...o.figures, ...o.calls]) expect(`${t.value} ${t.note}`).not.toMatch(/\bCLI\b|decoy null|-[a-z]+_[a-z_]+/)
    expect(called.caveats.join(' ')).not.toMatch(/prose-auto|ported|CLI/)
  })

  it('the Species tab says too little evidence, sorts by q, and marks no lowest q under a caveat', async () => {
    installMockBridge()
    const report = speciesFromTsv(speciesTsv, '/d/run01.tags.species.tsv')
    render(<SpeciesPanel report={report} enabled tooShort={null} contributed={47} totalMs2={139} />)
    expect(screen.getByTestId('species-low-evidence').textContent).toMatch(/Too little evidence \(47 spectra\)\..*fewer than the 200/)
    expect(screen.getByText('Most spectra: a ranking, not a detection')).toBeDefined()
    expect(document.querySelector('.chip.lowest-q')).toBeNull()
    expect(document.body.textContent).not.toMatch(/Lowest q-value/)
    // Sorted by q: the lowest first.
    await click(screen.getByRole('button', { name: /^q-value/ }))
    const firstRow = screen.getAllByRole('row')[1]
    expect(firstRow.querySelector('td').textContent).toBe('Serratia')
    expect(screen.getByRole('columnheader', { name: /q-value/ }).getAttribute('aria-sort')).toBe('ascending')
    expect(screen.getByRole('columnheader', { name: /q-value/ }).getAttribute('title')).toMatch(/corrected for testing many taxa/)
  })

  it('the lowest q is marked only without a caveat: not in Da, not without the log', () => {
    installMockBridge()
    const report = speciesFromTsv(speciesTsv, '/d/run01.tags.species.tsv')
    const { unmount } = render(<SpeciesPanel report={report} enabled tooShort={null} contributed={500} totalMs2={1000} />)
    expect(document.querySelector('.chip.lowest-q')?.closest('tr')?.querySelector('td')?.textContent).toBe('Serratia')
    unmount()
    const da = render(<SpeciesPanel report={report} enabled tooShort={null} contributed={500} totalMs2={1000} daTolerance={0.5} />)
    expect(document.querySelector('.chip.lowest-q')).toBeNull()
    da.unmount()
    render(<SpeciesPanel report={report} enabled tooShort={null} contributed={null} totalMs2={null} />)
    expect(document.querySelector('.chip.lowest-q')).toBeNull()
  })

  it('no low-evidence banner at or above the cutoff', () => {
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(speciesTsv, '/d/s.tsv')} enabled tooShort={null} contributed={200} totalMs2={1000} />)
    expect(screen.queryByTestId('species-low-evidence')).toBeNull()
  })
})

describe('C1 and M12: notices on the Results page', () => {
  it('a mass-shift run without a protein database says so', () => {
    expect(noDatabaseNotice('mass-shift', { extension: '3' })).toMatch(/^No mass shifts: this run had no protein database\. Choose a FASTA or a shipped proteome in Inputs and run again\.$/)
    expect(noDatabaseNotice('mass-shift', { recon_proteome: 'human' })).toBeNull()
    expect(noDatabaseNotice('mass-shift', { recon_fasta: '/d/e.fasta' })).toBeNull()
    expect(noDatabaseNotice('mass-shift', { fasta: '/d/e.fasta' })).toBeNull()
    expect(noDatabaseNotice('species', {})).toBeNull()
  })

  it('a cancelled run says when, after how long, and that nothing was written', () => {
    const at = new Date(2010, 1, 22, 16, 21).getTime()
    expect(clock(723_000)).toBe('12:03')
    expect(stamp(at)).toBe('2010-02-22 16:21')
    expect(cancelledNotice({ input: '/d/run01.mzML', ok: false, cancelled: true, at, ms: 723_000, cleaned: 2 }, null)).toBe(
      'Cancelled: the run of run01.mzML was stopped after 12:03 (2010-02-22 16:21); it wrote no complete output, and 2 partial files were removed.'
    )
    expect(cancelledNotice({ input: '/d/run01.mzML', ok: false, cancelled: true, at, ms: 1000, cleaned: 0, earlier: true }, '/d/run00.mzML')).toMatch(
      /^Cancelled: the run of run01\.mzML was stopped \(2010-02-22 16:21\); it wrote no complete output\. The results shown are from an earlier run of run00\.mzML\.$/
    )
    expect(cancelledNotice({ input: 'a', ok: true, cancelled: false, at, ms: 1, cleaned: 0 }, null)).toBeNull()
  })
})

describe('M3 and M8: the QC page reads with context, and the reporter chart says what it counts', () => {
  const rows = qcTsv
    .split('\n')
    .slice(1)
    .filter((l) => l.trim())
    .map((l) => {
      const [sec, key, value, n, desc] = l.split('\t')
      return { sec, key, value, n, desc }
    })
  it('the Strong-tag tile names no reference range; it says whether the report counted profile MS2', () => {
    const t = qcTiles(rows, qcSummary(rows)).find((x) => x.label === 'Strong tag (E ≤ 0.01)')
    expect(`${t.sub} ${t.title}`).not.toMatch(/25–78|0\.7–10|PXD000561|Documented/)
    // An mzML run: the CLI counts profile MS2 only on mzPeak input.
    expect(t.sub).toMatch(/^Profile or centroided: not counted for this run\./)
  })
  it('profile or centroided, as the QC report counts it', () => {
    const r = (input: string, mode: string, picked: number, kept: number, n: number) => [
      { key: 'input', value: input, n: '-' },
      { key: 'pick_profile', value: mode, n: '-' },
      { key: 'profile_ms2_picked', value: String(picked), n: String(n) },
      { key: 'profile_ms2_kept', value: String(kept), n: String(n) }
    ]
    // Zero counted is not proof of centroided data (unknown-typed spectra, subsampling).
    expect(profileLine(r('run.mzpeak', 'legacy', 0, 0, 0))).toBe('Not marked as profile: no MS2 spectrum FASTag read was counted as profile data (empty spectra and spectra of unknown type are not counted).')
    expect(profileLine(r('run.mzpeak', 'legacy', 90, 0, 90))).toMatch(/^Profile, centroided before tagging: 90 of 90 /)
    expect(profileLine(r('run.mzpeak', 'legacy', 80, 10, 90))).toMatch(/^Profile: 10 of 90 MS2 spectra marked as profile could not be centroided/)
    expect(profileLine(r('run.mzpeak', 'off', 0, 0, 0))).toMatch(/^Profile or centroided: not counted/)
    expect(profileLine(r('run.mzML', 'legacy', 0, 0, 0))).toMatch(/^Profile or centroided: not counted/)
    expect(profileLine([{ key: 'input', value: 'a.mzML', n: '-' }])).toBeNull()
  })
  it('no kit: what was looked at, per family', () => {
    const kit = qcSummary(rows).find((x) => x.label === 'Isobaric kit')
    expect(kit.value).toBe('None seen')
    expect(kit.title).toMatch(/^No isobaric kit fits the reporter channels seen. .*TMT: 66, iTRAQ: 43.$/)
  })
  it('the page says how to read it, and the reporter bars what they count', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run01.qc.tsv': qcTsv }
    render(<ReportTable kind="qc" path="/d/run01.qc.tsv" />)
    await flush()
    expect(screen.getByTestId('qc-how-to-read').textContent).toBe(QC_HOW_TO_READ)
    expect(QC_HOW_TO_READ).toMatch(/not a verdict/)
    const rep = screen.getByRole('region', { name: 'Reporter ions' })
    expect(rep.querySelector('figcaption').textContent).toBe('Could reporter ions be checked? Assessable: MS2 with peaks, not read in an ion trap, whose scan (without a scan range, its lowest peak) starts below the reporter region')
    expect(rep.textContent).toMatch(/66 of 139 assessable/)
    expect(rep.textContent).toMatch(/scan starts above the reporters/)
  })
})

describe('M9: mass shifts read in words', () => {
  it('"?" is unexplained, the nearest Unimod delta is named, every shift is listed, and a filter says what it hides', async () => {
    expect(interpText('?')).toBe('unexplained')
    expect(interpText('mod:Oxidation')).toBe('mod:Oxidation')
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run.delta.tsv': humanDelta }
    render(<ReconView massgap={null} tables={{ delta: '/d/run.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    const grid = screen.getByRole('grid', { name: 'Mass-shift table' })
    expect(within(grid).getByRole('button', { name: /^Nearest Unimod mass/ })).toBeDefined()
    expect(grid.textContent).not.toMatch(/\? \d/)
    // C-M9: no default filter, so no shift is hidden.
    expect(grid.getAttribute('aria-rowcount')).toBe('271')
    expect(screen.queryByTestId('shifts-hidden')).toBeNull()
    fireEvent.change(screen.getByRole('spinbutton', { name: 'Spectra at least' }), { target: { value: '2' } })
    expect(screen.getByText(/^24 of 270 rows/)).toBeDefined()
    expect(screen.getByTestId('shifts-hidden').textContent).toBe('246 mass shifts with fewer than 2 spectra not listed (nor exported): set Spectra at least to 1 to list them.')
    expect(screen.getByText('Placed spectra (best placement)')).toBeDefined()
  })
})

describe('B-1: the charge check and the alkylation from tags have a view', () => {
  it('Open report… reads both real 1.16.5 files', () => {
    const ch = parseReport(checkHeader, '/d/run01.check_header.tsv')
    expect(ch.kind).toBe('chargeCheck')
    expect(value(ch, 'count', 'spectra')).toBe('139')
    expect(Object.fromEntries(section(ch, 'verdict').map((r) => [r.key, r.value]))).toEqual({ agree: '123', nocall: '13', ambiguous: '2', disagree: '1' })
    const at = parseReport(alkTags, '/d/run01.alkylation_tags.tsv')
    expect(at.kind).toBe('alkylationTags')
    // Its rows as the file has them (91), none made up.
    expect(at.rows).toHaveLength(alkTags.trim().split('\n').length - 1)
    expect(alkylationCall(at)).toMatchObject({ status: 'no_call', reason: 'few_cys_spectra', source: 'tags', format: 4 })
  })
  it('the Digest tab shows them; a run lists them for it, not for the shortlist', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run01.check_header.tsv': checkHeader }
    render(<DigestPanel reports={[parseReport(checkHeader, '/d/run01.check_header.tsv'), parseReport(alkTags, '/d/run01.alkylation_tags.tsv')]} errors={[]} onOpen={vi.fn()} />)
    await flush()
    expect(screen.getByRole('heading', { name: 'Precursor charge check' })).toBeDefined()
    expect(screen.getByRole('heading', { name: 'Alkylation from tags' })).toBeDefined()
    expect(screen.getByRole('table', { name: 'Precursor charge verdicts' }).textContent).toMatch(/agree.*123/)
    // A run reads both as its reports (and names them when not written).
    expect(REPORT_PARAMS).toEqual(expect.arrayContaining(['alkylation_tags_out', 'check_header_out']))
    expect(workflowReportsOf({ out: '/d/run01.tags.tsv', check_header_out: '/d/c.tsv', fasta_out: '/d/r.fasta' }).files).toEqual([{ label: 'reduced FASTA', path: '/d/r.fasta' }])
  })
})

describe('B-3: every filtered table exports the rows shown', () => {
  it('in the order shown, never over the file read', async () => {
    const mock = installMockBridge()
    const writes = []
    mock.saveFile = vi.fn(async () => '/d/out.tsv')
    window.fastag.saveFile = mock.saveFile
    window.fastag.writeSummary = vi.fn(async (dest, text) => void writes.push({ dest, text }))
    const rows = [['b', '2'], ['a', '1'], ['c', '3']]
    render(
      <DataTable
        label="T"
        columns={[{ id: 'k', label: 'Key', text: (i) => rows[i][0] }, { id: 'n', label: 'N', num: true, text: (i) => rows[i][1] }]}
        ids={[0, 1, 2]}
        total={3}
        sort={{ column: 'n', desc: false }}
        exportAs={{ name: '/d/t.shown.tsv', protect: ['/d/t.tsv'] }}
      />
    )
    await click(screen.getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(writes).toEqual([{ dest: '/d/out.tsv', text: 'Key\tN\na\t1\nb\t2\nc\t3\n' }])
    expect(screen.getByText('3 rows written to /d/out.tsv, in the order shown.')).toBeDefined()
    window.fastag.saveFile = vi.fn(async () => '/d/t.tsv')
    await click(screen.getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(screen.getByText(/^Not written: \/d\/t\.tsv is a file this view reads/)).toBeDefined()
    expect(writes).toHaveLength(1)
  })
})

describe('M5 and m13: the tags table explains its columns and keeps resize handles out of the Tab order', () => {
  it('header tooltips, Fragment charge, the E-value defined', async () => {
    expect(columnLabel('charge')).toBe('Fragment charge')
    expect(columnTitle('evalue')).toBe(EVALUE_TITLE)
    expect(EVALUE_TITLE).toMatch(/lower is better.*not a calibrated count of chance tags/)
    const mock = installMockBridge()
    mock.resultsColumns = ['spectrum', 'tag', 'charge', 'evalue']
    mock.resultsRows = [['controllerType=0 controllerNumber=1 scan=11482', 'ADGWAQA', '1', '4.17011e-08']]
    render(<ResultsTable path="/x.tags.tsv" />)
    await flush()
    for (const sep of screen.getAllByRole('separator')) expect(sep.getAttribute('tabindex')).toBe('-1')
    const head = screen.getByRole('button', { name: 'Fragment charge' })
    expect(head.getAttribute('title')).toMatch(/^Sort by Fragment charge\. The charge of the fragment ions.*not the precursor charge/)
    const before = screen.getAllByRole('separator')[2].getAttribute('aria-valuenow')
    await act(async () => void fireEvent.keyDown(head, { key: 'ArrowRight', altKey: true }))
    expect(Number(screen.getAllByRole('separator')[2].getAttribute('aria-valuenow'))).toBe(Number(before) + 16)
  })
})

describe('m8 and M10: plain notes', () => {
  it('no "default default"', () => {
    expect(noteAfterBadge('default', 'default; digest report not written')).toBe('digest report not written')
    expect(noteAfterBadge('default', 'default, not measured')).toBe('not measured')
    expect(noteAfterBadge('call', 'from the digest call')).toBe('from the digest call')
  })
  it('a report not written names FASTag\'s reason from the log', () => {
    const notes = ['-alkylation_out: no tags reach the proteome.', 'Failed writing /d/run01.qc.tsv.']
    expect(notWrittenReason('Alkylation report', notes, {})).toBe('no tags reach the proteome.')
    expect(notWrittenReason('QC report', notes, { qc_out: '/d/run01.qc.tsv' })).toBe('Failed writing /d/run01.qc.tsv.')
    expect(notWrittenReason('Digest report', notes, {})).toBeNull()
  })
  it('zero counts read as words', () => {
    expect(plainSentence('A share of 0 of the filtered tags end in the TMT gap.')).toBe('None of the filtered tags end in the TMT gap.')
    expect(plainSentence('0 C-terminal tag ends match a residue key.')).toBe('No C-terminal tag ends match a residue key.')
    expect(plainSentence('0 of 139 MS2 spectra were read.')).toBe('0 of 139 MS2 spectra were read.')
  })
  it('the label and protease tiles lead with a plain verdict, the rule under Details', () => {
    const c = CLI_CASES.v112
    const o = buildOverview({ log: logLines(c), reports: [parseReport(c.digest, '/d/a.digest.tsv'), parseReport(c.label, '/d/a.label.tsv')], species: null, census: null, params: c.params, instrument: null })
    expect(tile(o, 'protease').note).toMatch(/^Trypsin fits the 4,257 C-terminal tag ends best/)
    expect(tile(o, 'protease').detail).toMatch(/log-likelihood per tag end/)
    expect(tile(o, 'label').note).toMatch(/^(No label found|.* found) on [\d,]+ C-terminal tag ends\.$/)
    render(<OverviewPanel overview={o} input="/d/a.mzML" busy={false} onAction={vi.fn()} />)
    expect(within(screen.getByRole('region', { name: 'Label' })).getByText('Details')).toBeDefined()
  })
})

// Lane A (the real app) findings given to F2.
import realSpecies from '../fixtures/cli-1.16/ecoli-extra-1.16.5/species.run01.tags.species.tsv?raw'
import realLog from '../fixtures/cli-1.16/ecoli-extra-1.16.5/species.run.stdout?raw'
import { parseLog } from './calls'
import ResultTabs from './ResultTabs'

const realRun = () =>
  buildOverview({
    log: realLog.split('\n').filter((l) => l.trim()),
    reports: [],
    species: speciesFromTsv(realSpecies, '/d/run01.tags.species.tsv'),
    census: null,
    params: { species: true, fragment_tolerance: '20', fragment_tolerance_unit: 'ppm' },
    instrument: null
  })

describe('A-1: the tag count is the rows of the tags table', () => {
  it('the real 1.16.5 log: 6,632 tags before 457 subsumed rows, 6,175 written', () => {
    expect(parseLog(realLog.split('\n'))).toMatchObject({ tags: 6632, subsumed: 457, written: 6175 })
    expect(tile(realRun(), 'tags')).toMatchObject({ value: '6,175' })
    expect(tile(realRun(), 'tags').note).toMatch(/457 near-copies of longer tags left out/)
  })
  it('with the filter its count; a later summary resets', () => {
    expect(parseLog(['139 MS2 spectra, 2028 tags -> 5 after filtering', 'Subsumed tags dropped: 2']).written).toBe(5)
    expect(parseLog(['9 MS2 spectra, 90 tags', 'Subsumed tags dropped: 10', '9 MS2 spectra, 80 tags']).written).toBe(80)
    expect(parseLog(['no summary']).written).toBeNull()
  })
})

describe('A-7: the ion-trap caveat reaches the result', () => {
  it('the real E. coli species run: caveat said once, the ranking no result, no database', () => {
    const o = realRun()
    expect(o.warning).toBe('139 of 139 MS2 spectra were ion-trap spectra, tagged at 0.5 Da: species calls are unreliable on ion-trap/Da data.')
    expect(o.itmsDa).toEqual({ tol: 0.5, itms: 139, of: 139 })
    expect(tile(o, 'genus')).toMatchObject({ value: 'too little evidence (64 spectra)', tone: 'low' })
    expect(o.suggestions.find((s) => s.setting === 'database')?.value).toBe('not suggested')
    expect(o.caveats).toContain('The species calls are unreliable on ion-trap/Da data.')
  })
})

describe('A-5 and A-6: a cancelled or failed run on the Results page', () => {
  const base = {
    tab: 'results',
    setTab: vi.fn(),
    species: null,
    speciesRun: null,
    speciesOn: false,
    tooShort: null,
    evidence: { contributed: null, ms2: null, czExcluded: null },
    reports: { list: [], errors: [] },
    batchMiss: null,
    results: null,
    setResults: vi.fn(),
    running: false,
    busy: false,
    setFailure: vi.fn(),
    copied: null,
    setCopied: vi.fn(),
    openResults: vi.fn(),
    openReport: vi.fn(),
    openLog: vi.fn()
  }
  it('cancelled: the notice, and the empty state says so', () => {
    installMockBridge()
    render(<ResultTabs {...base} failure={null} lastRun={{ input: '/d/run01.mzML', ok: false, cancelled: true, at: Date.now(), ms: 4000, cleaned: 1 }} />)
    expect(screen.getByTestId('cancelled-notice').textContent).toMatch(/^Cancelled\. The run of run01\.mzML was stopped after 0:04.*its partial file was removed/)
    expect(screen.getByText('No results: the last run was cancelled')).toBeDefined()
  })
  it('failed: the workflow and the input of its run record stay on the page', async () => {
    const mock = installMockBridge()
    const end = Date.now()
    window.fastag.historyList = vi.fn(async () => [{ id: 'r1', input: '/d/run01.mzML', status: 'failed', workflow: 'characterize', start: end - 1000, end, argv: [], outputs: [], params: {}, cleanup: { removed: [] } }])
    render(
      <ResultTabs
        {...base}
        failure={{ title: 'FASTag failed', reasons: [{ text: 'exit 5' }] }}
        lastRun={{ input: '/d/run01.mzML', ok: false, cancelled: false, at: Date.now(), ms: 1000, cleaned: 0 }}
      />
    )
    await flush()
    expect(document.querySelector('.run-workflow')?.textContent).toBe('Characterize a run')
    expect(screen.getByText('No results: the last run failed')).toBeDefined()
    void mock
  })
  it('failed, adversarial: a later refusal, an old record, or another report on the page takes no workflow from it', async () => {
    installMockBridge()
    const end = Date.now()
    const rec = (at) => [{ id: 'r1', input: '/d/run01.mzML', status: 'failed', workflow: 'characterize', start: at - 1000, end: at, argv: [], outputs: [], params: {}, cleanup: { removed: [] } }]
    const last = { input: '/d/run01.mzML', ok: false, cancelled: false, at: end, ms: 1000, cleaned: 0 }
    window.fastag.historyList = vi.fn(async () => rec(end))
    // The run's own failure: its context; then a refusal five seconds later on the same lastRun: none.
    const { rerender, unmount } = render(<ResultTabs {...base} failure={{ title: 'run01.mzML failed (exit 5)', reasons: [] }} lastRun={last} />)
    await flush()
    expect(document.querySelector('.run-workflow')?.textContent).toBe('Characterize a run')
    rerender(<ResultTabs {...base} failure={{ title: 'Not started: an output is also an input', reasons: [] }} lastRun={last} />)
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
    // Dismissing the refusal does not bring the old run back.
    rerender(<ResultTabs {...base} failure={null} lastRun={last} />)
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
    unmount()
    // The newest record is an older failure of the same input.
    window.fastag.historyList = vi.fn(async () => rec(end - 600_000))
    const second = render(<ResultTabs {...base} failure={{ title: 'FASTag failed', reasons: [{ text: 'exit 5' }] }} lastRun={last} />)
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
    second.unmount()
    // A report of another run opened after the failure: the page is that report's.
    window.fastag.historyList = vi.fn(async () => rec(end))
    render(<ResultTabs {...base} reports={{ list: [parseReport(checkHeader, '/d/b.check_header.tsv')], errors: [] }} failure={{ title: 'x failed', reasons: [] }} lastRun={last} />)
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
  })

})

// Review round 2.
import { jobCells } from '../run/batchSummary'
import { exportCell } from './DataTable'
import MassGapChart from './MassGapChart'

describe('review round 2', () => {
  it('a run with only the alkylation report from tags: the Overview tile and the Batch cell read it', () => {
    const at = parseReport(alkTags, '/d/run01.alkylation_tags.tsv')
    const o = buildOverview({ log: realLog.split('\n'), reports: [at], species: null, census: null, params: { alkylation_tags_out: '/d/run01.alkylation_tags.tsv' }, instrument: null })
    const a = tile(o, 'alkylation')
    expect(a).toMatchObject({ value: 'no call', tone: 'nocall' })
    const c = jobCells({ log: realLog.split('\n'), reports: [at], species: null, census: null, params: { alkylation_tags_out: '/d/run01.alkylation_tags.tsv' } })
    expect(c.cells.alkylation.text).toBe('no call')
    expect(c.tags).toBe(6175)
  })
  it('an export writes counts without thousands separators, as shown otherwise', () => {
    const col = (num, text) => ({ id: 'x', label: 'X', num, text: () => text })
    expect(exportCell(col(true, '1,234,567'), 0)).toBe('1234567')
    expect(exportCell(col(true, '2.4 × 10⁻⁵'), 0)).toBe('2.4 × 10⁻⁵')
    expect(exportCell(col(false, 'A,B,C'), 0)).toBe('A,B,C')
  })
  it('the Bins export protects every file the chart reads', async () => {
    const mock = installMockBridge()
    window.fastag.saveFile = vi.fn(async () => '/d/run.massgap.tsv')
    const protects = []
    window.fastag.writeSummary = vi.fn(async (_d, _t, p) => void protects.push(p))
    render(<MassGapChart bins={[{ gap: 15.995, key: '15.9950', spectra: 3 }]} window={0.5} source="run.delta.tsv" sourcePath="/d/run.delta.tsv" sourcePaths={['/d/run.massgap.tsv', '/d/run.delta.tsv']} />)
    await click(screen.getByRole('button', { name: 'Bins' }))
    await click(screen.getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(screen.getByText(/^Not written: \/d\/run\.massgap\.tsv is a file this view reads/)).toBeDefined()
    expect(protects).toEqual([])
    void mock
  })
  it('the Species tab bounds the evidence by the MS2 count when the log has no Species line', () => {
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(realSpecies, '/d/s.tsv')} enabled tooShort={null} contributed={null} totalMs2={139} />)
    expect(screen.getByTestId('species-low-evidence').textContent).toMatch(/^Too little evidence \(at most 139 spectra\)\. At most 139 spectra \(the MS2 spectra read for tags\) can have given taxon evidence/)
  })
})

// Review round 3.
import { StrictMode } from 'react'
import { sameRun } from './reports'

describe('review round 3', () => {
  it('a charge check and a long-form report of one run (folder, name) are one run without History records', () => {
    const d = parseReport(alkTags, '/d/run01.alkylation_tags.tsv')
    const c = parseReport(checkHeader, '/d/run01.check_header.tsv')
    expect(sameRun(d, c)).toBe(true)
    expect(sameRun(d, parseReport(checkHeader, '/d/run02.check_header.tsv'))).toBe(false)
  })
  it('a ranking reopened without its log suggests no database', () => {
    const o = buildOverview({ log: [], reports: [], species: speciesFromTsv(realSpecies, '/d/s.tsv'), census: null, params: { species: true }, instrument: null })
    expect(o.suggestions.find((s) => s.setting === 'database')).toMatchObject({ value: 'not suggested' })
  })
  it('the Mass-shift table export protects the sibling mass-gap report the view reads', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/d/run.delta.tsv': humanDelta }
    window.fastag.saveFile = vi.fn(async () => '/d/run.massgap.tsv')
    window.fastag.writeSummary = vi.fn(async () => {})
    render(<ReconView massgap={null} tables={{ delta: '/d/run.delta.tsv' }} onOpen={vi.fn()} />)
    await flush()
    await click(within(document.querySelector('.recon-tables')).getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(screen.getByText(/^Not written: \/d\/run\.massgap\.tsv is a file this view reads/)).toBeDefined()
    expect(window.fastag.writeSummary).not.toHaveBeenCalled()
  })
  const base = {
    tab: 'results', setTab: vi.fn(), species: null, speciesRun: null, speciesOn: false, tooShort: null,
    evidence: { contributed: null, ms2: null, czExcluded: null }, reports: { list: [], errors: [] }, batchMiss: null,
    results: null, setResults: vi.fn(), running: false, busy: false, setFailure: vi.fn(), copied: null, setCopied: vi.fn(),
    openResults: vi.fn(), openReport: vi.fn(), openLog: vi.fn()
  }
  it('under StrictMode a run failure keeps its context; a lastRun from an earlier session pairs with no banner', async () => {
    installMockBridge()
    const end = Date.now()
    window.fastag.historyList = vi.fn(async () => [{ id: 'r1', input: '/d/run01.mzML', status: 'failed', workflow: 'characterize', start: end - 1000, end, argv: [], outputs: [], params: {}, cleanup: { removed: [] } }])
    const last = { input: '/d/run01.mzML', ok: false, cancelled: false, at: end, ms: 1000, cleaned: 0 }
    const a = render(<StrictMode><ResultTabs {...base} failure={{ title: 'run01.mzML failed (exit 5)', reasons: [] }} lastRun={last} /></StrictMode>)
    await flush()
    expect(document.querySelector('.run-workflow')?.textContent).toBe('Characterize a run')
    a.unmount()
    render(<ResultTabs {...base} failure={{ title: 'Not started: an output is also an input', reasons: [] }} lastRun={{ ...last, earlier: true }} />)
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
  })
})

// Review round 4.
import { ReadFilesContext } from './exportRows'
import { sniffLongForm } from './workflowReports'

describe('review round 4', () => {
  it('an export never writes over any file the page reads, not only its own', async () => {
    installMockBridge()
    window.fastag.saveFile = vi.fn(async () => '/d/run.census_summary.tsv')
    window.fastag.writeSummary = vi.fn(async () => {})
    const rows = [['a']]
    render(
      <ReadFilesContext.Provider value={['/d/run.census_summary.tsv', '/d/run.recon.tsv']}>
        <DataTable label="T" columns={[{ id: 'k', label: 'K', text: (i) => rows[i][0] }]} ids={[0]} total={1} exportAs={{ name: '/d/t.shown.tsv', protect: ['/d/t.tsv'] }} />
      </ReadFilesContext.Provider>
    )
    await click(screen.getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(screen.getByText(/^Not written: \/d\/run\.census_summary\.tsv is a file this view reads/)).toBeDefined()
    expect(window.fastag.writeSummary).not.toHaveBeenCalled()
  })
  it('Open tags… reads a precursor charge check as a report, not as tags', () => {
    expect(sniffLongForm(checkHeader)).toBe(true)
    expect(sniffLongForm('spectrum\ttag\tevalue\n')).toBe(false)
  })
  it('a failed record that began before the run that failed is not its record', async () => {
    installMockBridge()
    const end = Date.now()
    // The run (1 s) began at end - 1000; this record began a minute before.
    window.fastag.historyList = vi.fn(async () => [{ id: 'old', input: '/d/run01.mzML', status: 'failed', workflow: 'characterize', start: end - 60_000, end: end - 5_000, argv: [], outputs: [], params: {}, cleanup: { removed: [] } }])
    render(
      <ResultTabs
        tab="results" setTab={vi.fn()} species={null} speciesRun={null} speciesOn={false} tooShort={null}
        evidence={{ contributed: null, ms2: null, czExcluded: null }} reports={{ list: [], errors: [] }} batchMiss={null}
        results={null} setResults={vi.fn()} running={false} busy={false} setFailure={vi.fn()} copied={null} setCopied={vi.fn()}
        openResults={vi.fn()} openReport={vi.fn()} openLog={vi.fn()}
        failure={{ title: 'run01.mzML failed (exit 3)', reasons: [] }} lastRun={{ input: '/d/run01.mzML', ok: false, cancelled: false, at: end, ms: 1000, cleaned: 0 }}
      />
    )
    await flush()
    expect(document.querySelector('.run-workflow')).toBeNull()
  })
})

// Review round 5.
describe('review round 5', () => {
  const base5 = {
    setTab: vi.fn(), species: null, speciesRun: null, speciesOn: false, tooShort: null,
    evidence: { contributed: null, ms2: null, czExcluded: null }, batchMiss: null,
    results: null, setResults: vi.fn(), running: false, busy: false, failure: null, setFailure: vi.fn(), copied: null, setCopied: vi.fn(),
    openResults: vi.fn(), openReport: vi.fn(), openLog: vi.fn()
  }
  it('the Tags export sends every file the page reads to the backend', async () => {
    const mock = installMockBridge()
    mock.resultsColumns = ['spectrum', 'tag', 'evalue']
    mock.resultsRows = [['controllerType=0 controllerNumber=1 scan=1', 'PEPT', '0.001']]
    mock.nextPickOutput = '/d/run01.census_summary.tsv'
    const seen = []
    const orig = window.fastag.exportResults
    window.fastag.exportResults = (...a) => {
      seen.push(a[6])
      return orig(...a)
    }
    render(
      <ReadFilesContext.Provider value={['/d/run01.census_summary.tsv']}>
        <ResultsTable path="/d/run01.tags.tsv" />
      </ReadFilesContext.Provider>
    )
    await flush()
    window.fastag.saveFile = vi.fn(async () => '/d/run01.census_summary.tsv')
    await click(screen.getByRole('button', { name: 'Export shown rows…' }))
    await flush()
    expect(seen[0]).toEqual(expect.arrayContaining(['/d/run01.tags.tsv', '/d/run01.census_summary.tsv']))
  })
  it("the batch's mass-shift tables and the page's other files are protected from a report's export", async () => {
    installMockBridge()
    window.fastag.report = vi.fn(async () => checkHeader)
    window.fastag.saveFile = vi.fn(async () => '/b/job2.delta.tsv')
    window.fastag.writeSummary = vi.fn(async () => {})
    render(<ResultTabs {...base5} tab="digest" reports={{ list: [parseReport(checkHeader, '/d/run01.check_header.tsv')], errors: [] }} batchDeltas={['/b/job2.delta.tsv']} />)
    await flush()
    await click(screen.getByText(/^All 139 spectra/))
    await flush()
    await click(screen.getAllByRole('button', { name: 'Export shown rows…' })[0])
    await flush()
    expect(screen.getByText(/^Not written: \/b\/job2\.delta\.tsv is a file this view reads/)).toBeDefined()
    expect(window.fastag.writeSummary).not.toHaveBeenCalled()
  })
  it('the Species tab says when the run log is not at hand', () => {
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(realSpecies, '/d/s.tsv')} enabled tooShort={null} contributed={null} totalMs2={null} />)
    expect(screen.getByTestId('species-no-log').textContent).toMatch(/log is not at hand/)
  })
})

// Review round 6.
import { cutoffText } from './TriagePanel'
import { triageSettings } from './triageOverview'

describe('review round 6', () => {
  it('the Triage cutoff comes from the census summary when it records one, and reads exactly', () => {
    const summary = { columns: ['section', 'key', 'value', 'n', 'description'], rows: [['census_ids', 'triage_evalue', '0.001', '-', ''], ['census', 'ms2_seen', '139', '-', '']] }
    const s = triageSettings(null, summary, 139)
    expect(s).toMatchObject({ triageEvalue: 0.001, triageEvalueKnown: true })
    expect(triageSettings(null, null, 139)).toMatchObject({ triageEvalue: 0.01, triageEvalueKnown: false })
    expect(cutoffText(0.01)).toBe('0.01')
    expect(cutoffText(0.0100004)).toBe('1.00004 × 10⁻²')
    expect(cutoffText(2.4e-7)).toBe('2.4 × 10⁻⁷')
  })
  it('the Species tab notes a missing log for a report with calls too, and does not contradict a known Da tolerance', () => {
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(CLI_CASES.v112Call.species, '/d/c.tsv')} enabled tooShort={null} contributed={null} totalMs2={null} daTolerance={0.5} />)
    expect(screen.getByTestId('species-no-log').textContent).toBe("The run's log is not at hand, so its species evidence is not known. Read the calls with care.")
  })
})

describe('C-M9: the gap chart opens where the shifts are', () => {
  const bin = (gap: number, spectra = 1) => ({ gap, spectra })
  it('every gap when the modification window would hide a listed shift or a report peak', () => {
    // The E. coli example (1.16.5): its only shift is −798.3375 Da, one spectrum.
    expect(initialRange([bin(-798.3375), bin(-0.013), bin(0.008, 2)], [])).toBe('all')
    // A gap under 0.5 Da is no shift (the table's rule), so +0.10 does not keep the window.
    expect(initialRange([bin(0.1, 5), bin(-798.3375)], [])).toBe('all')
    expect(initialRange([bin(15.995, 3), bin(-798.3)], [])).toBe('all')
    expect(initialRange([bin(15.995, 3), bin(229.163, 40)], [])).toBe('mods')
    expect(initialRange([bin(15.995, 3), bin(980.1, 4)], [{ index: 1, delta: 980.1, spectra: 4, explainedBy: '', alternatives: [], context: '' }])).toBe('all')
    expect(initialRange([bin(0.01)], [])).toBe('mods')
  })
})

describe('new-work round 2: what a reopened report and an unknown tolerance say', () => {
  it('PXD040407-chymo opened without its log: the report\'s few_spectra no call is too little evidence, no lowest q', () => {
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(chymoSpecies, '/d/run.tags.species.tsv')} enabled tooShort={null} contributed={null} totalMs2={null} />)
    expect(screen.getByTestId('species-low-evidence').textContent).toMatch(/^Too little evidence\. The species call made no call for the whole run/)
    expect(document.querySelector('.chip.lowest-q')).toBeNull()
  })
  it('an unknown tolerance suggests no proteome and marks no lowest q', () => {
    const report = { path: '/d/a.species.tsv', taxa: [{ rank: 'genus', taxid: 9606, name: 'Homo', observed: 900, adjusted: 900, q: 0.001, call: 'present' }] }
    const f = { report, evidence: 3000, ms2: 5000, params: {}, da: false, tolKnown: false }
    expect(suggestedOrganism(f)).toBeNull()
    expect(noOrganismReason(f)).toBe('the fragment tolerance of the run is not known, so a tolerance in Da cannot be ruled out')
    expect(suggestedOrganism({ ...f, tolKnown: true })).toBe('Homo')
    installMockBridge()
    render(<SpeciesPanel report={speciesFromTsv(speciesTsv, '/d/run01.tags.species.tsv')} enabled tooShort={null} contributed={500} totalMs2={1000} tolUnknown />)
    expect(screen.getByTestId('species-tol-unknown')).toBeDefined()
    expect(document.querySelector('.chip.lowest-q')).toBeNull()
  })
  it('D-02: a run reopened without its log says the log is not at hand, not that it lacks lines', () => {
    const o = buildOverview({ log: [], reports: [], species: null, census: null, params: { glyco: true }, instrument: null })
    expect(tile(o, 'spectra').note).toMatch(/^the run's log is not at hand/)
    expect(tile(o, 'glyco').note).toMatch(/^the run's log is not at hand/)
    expect(o.checks.map((c) => c.text).join(' ')).toMatch(/Acquisition check not shown: the run's log is not at hand/)
    expect(o.checks.map((c) => c.text).join(' ')).not.toMatch(/has no acquisition check line/)
  })
  it('D-01: the spectra file a run wrote is found in its record', () => {
    const r = { argv: ['FASTag', '-in', 'a.mzML', '-out', 'a.tags.tsv', '-out_spectra', 'a.spectra.mzML'], outputs: ['/d/a.tags.tsv', '/d/a.spectra.mzML'] }
    expect(spectraOutput(r as never)).toBe('/d/a.spectra.mzML')
    expect(spectraOutput({ argv: ['FASTag'], outputs: [] } as never)).toBeNull()
  })
})
