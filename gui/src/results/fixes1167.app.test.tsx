// GUI fixes for 1.16.7: the Results side. #172: Run QC says whether the
// spectra are profile or centroided where the QC report does not count them
// (mzML, MGF; owner decision 2, no verdict), from the snapshot of the input
// check the run was started with (owner decision 18).

import { act, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import type { RunRecord } from '../types'
import { addBatch, click, goTo, pickSingle, renderApp, renderColdApp, runButton, chooseTask } from '../testing/render'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import ecoliProbe from '../fixtures/probe/ecoli_ms2_small.probe.jsonl?raw'
import { inputCheckOf, probeTypeLine, profileLine, spectrumTypesOf, typesOfCheck } from './qcModel'
import { parseProbe } from '../inspector/probe'

const CENTROIDED = 'Centroided (input check at run start): all 139 MS2 spectra it read are centroided.'
const strip = (): string => document.querySelector('.qc-strip')?.textContent ?? ''
const withProbe = (mock: ReturnType<typeof installMockBridge>): void => {
  mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: '' }
}
const openTab = async (name: string): Promise<void> => click(screen.getByRole('tab', { name }))
const openHistoryRun = async (): Promise<void> => {
  await goTo('history')
  const table = await screen.findByRole('table', { name: 'Run history' })
  await click(within(table).getByRole('button', { name: 'Open', exact: true } as never))
  await waitFor(() => expect(screen.getAllByRole('tab').map((t) => t.textContent)).toContain('QC'))
  await openTab('QC')
}

describe('#172: profile or centroided from the input check at run start (owner decision 18)', () => {
  it('the line says what the probed MS2 are marked, with no verdict', () => {
    const t = (probed: number, centroid: number, profile: number, unknown = probed - centroid - profile) => ({ probed, centroid, profile, unknown })
    expect(probeTypeLine(t(139, 139, 0))).toBe(CENTROIDED)
    expect(probeTypeLine(t(139, 0, 139))).toBe(
      'Profile (input check at run start): all 139 MS2 spectra it read are profile data. FASTag tags profile spectra of this input as they are, which gives fewer tags than centroided spectra.'
    )
    expect(probeTypeLine(t(100, 60, 40))).toMatch(/^Profile and centroided \(input check at run start\): of the 100 MS2 spectra it read, 40 are profile data and 60 centroided\./)
    expect(probeTypeLine(t(100, 90, 0))).toBe('Centroided (input check at run start): 90 of the 100 MS2 spectra it read are centroided. 10 do not say which.')
    expect(probeTypeLine(t(50, 0, 0))).toBe('Profile or centroided: none of the 50 MS2 spectra the input check read says which.')
    // MGF declares no type: the CLI counts its MS2 as centroid by convention.
    expect(probeTypeLine({ ...t(139, 139, 0), format: 'mgf' })).toBe(
      'Read as centroided: MGF does not say whether its spectra are profile or centroided, and FASTag tags its peaks as they are, as centroids.'
    )
    // mzPeak with Profile picking on: FASTag centroids them itself.
    expect(probeTypeLine(t(10, 0, 10), true)).toMatch(/FASTag centroids profile MS2 of mzPeak input before tagging\.$/)
    expect(spectrumTypesOf({ ms1: 0, ms2: 0, probed: 0, centroid: 0, profile: 0, typeUnknown: 0 } as never)).toBeNull()
    expect(spectrumTypesOf(null)).toBeNull()
  })
  it('the report wins where it counts (mzPeak with picking on, Thermo .raw); the probe where it does not', () => {
    const r = (input: string, mode: string) => [
      { key: 'input', value: input, n: '-' },
      { key: 'pick_profile', value: mode, n: '-' },
      { key: 'profile_ms2_picked', value: '0', n: '0' },
      { key: 'profile_ms2_kept', value: '0', n: '0' }
    ]
    const probe = { probed: 139, centroid: 139, profile: 0, unknown: 0 }
    expect(profileLine(r('run.mzML', 'legacy'), probe)).toBe(CENTROIDED)
    expect(profileLine(r('run.mzpeak', 'off'), probe)).toBe(CENTROIDED)
    expect(profileLine(r('run.mzpeak', 'legacy'), probe)).toMatch(/^Not marked as profile/)
    expect(profileLine(r('run.raw', 'legacy'), probe)).toMatch(/^Read as vendor centroids/)
    // No snapshot (an older record, or the check had not answered): not counted.
    expect(profileLine(r('run.mzML', 'legacy'), null)).toMatch(/^Profile or centroided: not counted for this run\./)
    // An older report that counted profile MS2 on mzML (-pick_profile auto, 1.13) keeps its count.
    const old = [
      { key: 'input', value: 'run.mzML', n: '-' },
      { key: 'pick_profile', value: 'auto', n: '-' },
      { key: 'profile_ms2_picked', value: '4000', n: '4000' },
      { key: 'profile_ms2_kept', value: '0', n: '4000' }
    ]
    expect(profileLine(old, probe)).toMatch(/^Profile, centroided before tagging: 4,000 of 4,000 /)
    // A Thermo .raw report without the profile rows still says how it was read.
    expect(profileLine([{ key: 'input', value: 'run.raw', n: '-' }])).toMatch(/^Read as vendor centroids/)
  })

  it('the snapshot: from the probe of that input; only about the run\'s own input', () => {
    const c = inputCheckOf('/d/a.mzML', parseProbe(ecoliProbe))
    expect(c).toEqual({ input: '/d/a.mzML', format: 'mzML', probed: 139, centroid: 139, profile: 0, unknown: 0 })
    expect(typesOfCheck(c, '/d/a.mzML')).toEqual({ probed: 139, centroid: 139, profile: 0, unknown: 0, format: 'mzml' })
    expect(typesOfCheck(c, '/d/other.mzML')).toBeNull()
    expect(inputCheckOf('/d/a.mzML', null)).toBeNull()
  })

  it('snapshot present: a Run QC run keeps the input check of its input, and the QC page and the Overview show it', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    mock.recordRuns = true
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    // Sent with the run (the backend keeps it in the record, the marker and its reply).
    expect((mock.runCalls[0] as unknown as { inputCheck?: unknown }).inputCheck).toEqual({ input: '/d/a.mzML', format: 'mzML', probed: 139, centroid: 139, profile: 0, unknown: 0 })
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await waitFor(() => expect(screen.getAllByRole('tab').map((t) => t.textContent)).toContain('QC'))
    await openTab('QC')
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
    await openTab('Overview')
    // The Overview's Spectrum type tile says it, the sentence is its tooltip.
    await waitFor(() => expect(screen.getByRole('region', { name: 'Spectrum type' }).textContent).toMatch(/Centroided.*input check at run start: 139 MS2 spectra read/))
    expect(within(screen.getByRole('region', { name: 'Spectrum type' })).getByText('Centroided').getAttribute('title')).toContain(CENTROIDED)
    // Its record keeps it too.
    expect(mock.history[0].inputCheck?.centroid).toBe(139)
  })

  const rec = (input: string, inputCheck?: RunRecord['inputCheck']): RunRecord => ({
    id: 'Q', input, outputs: ['/d/a.tags.tsv', '/d/a.qc.tsv'], cwd: '/d', argv: ['FASTag', '-in', input, '-out', '/d/a.tags.tsv', '-qc_out', '/d/a.qc.tsv'], status: 'ok', exitCode: 0,
    message: null, start: 1_000, end: 2_000, cleanup: { removed: [], renamed: [], failed: [] }, params: { qc_out: '/d/a.qc.tsv' }, workflow: 'run-qc',
    ...(inputCheck !== undefined ? { inputCheck } : {})
  })
  const snapshot = { input: '/old/a.mzML', format: 'mzML', probed: 139, centroid: 139, profile: 0, unknown: 0 }
  for (const [what, record, expected] of [
    ['snapshot present in a History record: shown, the file is not probed again', rec('/old/a.mzML', snapshot), CENTROIDED],
    ['snapshot absent (an older record): not counted', rec('/old/a.mzML'), 'Profile or centroided: not counted for this run.'],
    ['a snapshot about another file: not counted', rec('/old/a.mzML', { ...snapshot, input: '/old/b.mzML' }), 'Profile or centroided: not counted for this run.']
  ] as const) {
    it(what, async () => {
      const mock = installMockBridge()
      mock.reportFiles['/d/a.qc.tsv'] = qcTsv
      withProbe(mock)
      mock.probeOutputs['/old/a.mzML'] = ecoliProbe
      mock.history = [record]
      await renderColdApp(mock)
      await openHistoryRun()
      await waitFor(() => expect(strip()).toContain(expected))
      // A snapshot, not a check now: the file is never probed for it.
      expect(mock.probeCalls.map((c) => c.input)).not.toContain('/old/a.mzML')
    })
  }

  it('the check had not answered at Run (a CLI without the input check): no snapshot, not counted', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    // The default mock CLI has no -probe_input: the run goes "not checked".
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    expect((mock.runCalls[0] as unknown as { inputCheck?: unknown }).inputCheck).toBeUndefined()
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await waitFor(() => expect(screen.getAllByRole('tab').map((t) => t.textContent)).toContain('QC'))
    await openTab('QC')
    await waitFor(() => expect(strip()).toContain('Profile or centroided: not counted for this run.'))
  })

  it('the check of a file chosen again is still on its way at Run: no snapshot (not its earlier answer)', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    mock.probeOutputs['/d/b.mzML'] = ecoliProbe
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await pickSingle(mock, '/d/b.mzML')
    // a.mzML again (replaced meanwhile, say): its new check does not answer yet.
    mock.holdProbes = true
    await pickSingle(mock, '/d/a.mzML')
    await waitFor(() => expect(mock.probeCalls.filter((c) => c.input === '/d/a.mzML')).toHaveLength(2))
    // Run is not held by the earlier answer's checks; the run keeps no snapshot.
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect((mock.runCalls[0] as unknown as { inputCheck?: unknown }).inputCheck).toBeUndefined()
  })

  it("a batch job keeps its own batch check's answer, never the form's", async () => {
    const mock = installMockBridge()
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    mock.probeOutputs['/d/b.mzML'] = ecoliProbe
    await renderApp(mock)
    // The form checks b.mzML first: centroided.
    await pickSingle(mock, '/d/b.mzML')
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toContain('/d/b.mzML'))
    // Replaced; the batch reads it again: 10 of 139 profile.
    mock.probeOutputs['/d/b.mzML'] = ecoliProbe.replace('"ms2_centroid":139,"ms2_profile":0', '"ms2_centroid":129,"ms2_profile":10')
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await waitFor(() => expect(screen.getByText(/2 files checked\./)).toBeDefined())
    await click(screen.getByRole('button', { name: /^Run 2 files$/ }))
    // Each job as it starts (the mock ends each when told).
    for (const n of [1, 2]) {
      await waitFor(() => expect(mock.runCalls.length).toBe(n))
      if (n === 1) await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    }
    const of = (input: string) => (mock.runCalls.find((c) => c.in === input) as unknown as { inputCheck?: { input: string; profile: number } }).inputCheck
    expect(of('/d/a.mzML')).toMatchObject({ input: '/d/a.mzML', profile: 0 })
    expect(of('/d/b.mzML')).toMatchObject({ input: '/d/b.mzML', profile: 10 })
  })

  it('the same file chosen again is checked again: the run keeps the answer on the file as it is now', async () => {
    const mock = installMockBridge()
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toEqual(['/d/a.mzML']))
    // Replaced at the same path with a partly profile conversion, then chosen again.
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe.replace('"ms2_centroid":139,"ms2_profile":0', '"ms2_centroid":129,"ms2_profile":10')
    await pickSingle(mock, '/d/a.mzML')
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toEqual(['/d/a.mzML', '/d/a.mzML']))
    await waitFor(() => expect((runButton() as HTMLButtonElement).disabled).toBe(false))
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect((mock.runCalls[0] as unknown as { inputCheck?: { profile: number } }).inputCheck?.profile).toBe(10)
  })

  it('a re-check that answers just before Run goes ahead: the run keeps that answer, not the earlier one', async () => {
    const mock = installMockBridge()
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    mock.probeOutputs['/d/b.mzML'] = ecoliProbe
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await pickSingle(mock, '/d/b.mzML')
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe.replace('"ms2_centroid":139,"ms2_profile":0', '"ms2_centroid":129,"ms2_profile":10')
    mock.holdProbes = true
    await pickSingle(mock, '/d/a.mzML')
    // Run's output check is held, and answers in the same step as the probe.
    const check = mock.outputsCheck
    let go: () => void = () => {}
    mock.outputsCheck = (params) => new Promise((res) => (go = () => void check(params).then(res)))
    await click(runButton())
    await act(async () => {
      mock.releaseProbes()
      go()
    })
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    const sent = (mock.runCalls[0] as unknown as { inputCheck?: { profile: number } }).inputCheck
    // Either the fresh answer or none: never the earlier, centroided one.
    expect(sent === undefined || sent.profile === 10).toBe(true)
  })
})
