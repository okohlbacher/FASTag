// GUI fixes for 1.16.7: the Results side. #172: Run QC says whether the
// spectra are profile or centroided from the input check where the QC
// report does not count them (mzML, MGF; owner decision 2, no verdict).

import { act, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import type { RunRecord } from '../types'
import { click, flush, goTo, pickSingle, renderColdApp, runButton, chooseTask } from '../testing/render'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import ecoliProbe from '../fixtures/probe/ecoli_ms2_small.probe.jsonl?raw'
import { probeTypeLine, profileLine, reportCountsProfile, spectrumTypesOf } from './qcModel'

const CENTROIDED = 'Centroided (from the input check): all 139 MS2 spectra it read are centroided.'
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

describe('#172: profile or centroided from the input check', () => {
  it('the line says what the probed MS2 are marked, with no verdict', () => {
    const t = (probed: number, centroid: number, profile: number, unknown = probed - centroid - profile) => ({ probed, centroid, profile, unknown })
    expect(probeTypeLine(t(139, 139, 0))).toBe(CENTROIDED)
    expect(probeTypeLine(t(139, 0, 139))).toBe(
      'Profile (from the input check): all 139 MS2 spectra it read are profile data. FASTag tags profile spectra of this input as they are, which gives fewer tags than centroided spectra.'
    )
    expect(probeTypeLine(t(100, 60, 40))).toMatch(/^Profile and centroided \(from the input check\): of the 100 MS2 spectra it read, 40 are profile data and 60 centroided\./)
    expect(probeTypeLine(t(100, 90, 0))).toBe('Centroided (from the input check): 90 of the 100 MS2 spectra it read are centroided. 10 do not say which.')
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
    // No probe (a run reopened from History whose file is gone): not counted.
    expect(profileLine(r('run.mzML', 'legacy'), null)).toMatch(/^Profile or centroided: not counted for this run\./)
    // The probe still on its way; the input modified after the run.
    expect(profileLine(r('run.mzML', 'legacy'), 'pending')).toBe('Profile or centroided: checking the input file…')
    expect(profileLine(r('run.mzML', 'legacy'), 'changed')).toMatch(/^Profile or centroided: not counted for this run\. Its input file is no longer the one the run read/)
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

  it('a Run QC run on mzML: the QC page and the Overview say "Centroided (from the input check)"', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/d/a.mzML'] = ecoliProbe
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await waitFor(() => expect(screen.getAllByRole('tab').map((t) => t.textContent)).toContain('QC'))
    await openTab('QC')
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
    expect(strip()).not.toMatch(/not counted for this run/)
    await openTab('Overview')
    await waitFor(() => expect(document.getElementById('tabpanel')!.textContent).toContain(CENTROIDED))
  })

  const rec = (input: string): RunRecord => ({
    id: 'Q', input, outputs: ['/d/a.tags.tsv', '/d/a.qc.tsv'], cwd: '/d', argv: ['FASTag', '-in', input, '-out', '/d/a.tags.tsv', '-qc_out', '/d/a.qc.tsv'], status: 'ok', exitCode: 0,
    message: null, start: 1_000, end: 2_000, cleanup: { removed: [], renamed: [], failed: [] }, params: { qc_out: '/d/a.qc.tsv' }, workflow: 'run-qc'
  })
  for (const [what, probed, expected] of [
    ['a run reopened from History is probed: its input is still there', true, CENTROIDED],
    ['a run reopened from History whose input cannot be probed: not counted', false, 'Profile or centroided: not counted for this run.']
  ] as const) {
    it(what, async () => {
      const mock = installMockBridge()
      mock.reportFiles['/d/a.qc.tsv'] = qcTsv
      withProbe(mock)
      if (probed) mock.probeOutputs['/old/a.mzML'] = ecoliProbe
      mock.history = [rec('/old/a.mzML')]
      await renderColdApp(mock)
      await openHistoryRun()
      // The probe was asked and answered (not the fallback shown while it is on its way).
      await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toContain('/old/a.mzML'))
      await waitFor(() => expect(strip()).toContain(expected))
      expect(strip()).not.toContain('checking the input file')
    })
  }

  it('a History run whose input was modified after it started is not probed: not counted, and why', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [rec('/old/a.mzML')]
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => ({ ...x, mtime: 5_000 })))
    await renderColdApp(mock)
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain('Its input file is no longer the one the run read'))
    expect(mock.probeCalls.map((c) => c.input)).not.toContain('/old/a.mzML')
  })

  it('a History run of the form\'s own input, modified since the run: not the form\'s probe, "modified"', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [rec('/old/a.mzML')]
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => ({ ...x, mtime: 5_000 })))
    await renderColdApp(mock)
    await chooseTask('Run QC')
    // The same path in Setup, probed now (the file as it is today).
    await pickSingle(mock, '/old/a.mzML')
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toEqual(['/old/a.mzML']))
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain('Its input file is no longer the one the run read'))
    expect(strip()).not.toContain(CENTROIDED)
  })

  // The record's input identity (history.rs RunRecord.inputIdentity, taken
  // as the run started) decides, not the mtime: a copy moved over the path
  // keeps its own older mtime but is another file.
  const recWith = (identity: string): RunRecord => ({ ...rec('/old/a.mzML'), inputIdentity: identity })
  for (const [what, now, expected, probed] of [
    ['the input is still the file the run read: the input check answers', 'id:/old/a.mzML', CENTROIDED, true],
    ['an older copy moved over the input (another file, an mtime before the run): not counted, and why', 'id:older-copy', 'Its input file is no longer the one the run read', false],
    ['the input is gone: not counted, and why', null, 'Its input file is no longer there to check.', false]
  ] as const) {
    it(`identity: ${what}`, async () => {
      const mock = installMockBridge()
      mock.reportFiles['/d/a.qc.tsv'] = qcTsv
      withProbe(mock)
      mock.probeOutputs['/old/a.mzML'] = ecoliProbe
      mock.history = [recWith('id:/old/a.mzML')]
      mock.inputIdentities['/old/a.mzML'] = now
      // An mtime before the run's start: the mtime alone would let it through.
      const status = mock.pathStatus
      mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => ({ ...x, mtime: 500 })))
      await renderColdApp(mock)
      await openHistoryRun()
      await waitFor(() => expect(strip()).toContain(expected))
      expect(mock.probeCalls.map((c) => c.input).includes('/old/a.mzML')).toBe(probed)
    })
  }

  for (const [what, setup] of [
    ['the identity check fails', (m: ReturnType<typeof installMockBridge>) => (m.inputIdentity = () => Promise.reject(new Error('io')))],
    ['the file is there but cannot be read', (m: ReturnType<typeof installMockBridge>) => (m.inputIdentities['/old/a.mzML'] = 'unreadable')]
  ] as const) {
    it(`identity: ${what}: no evidence, not counted, and why (not the mtime fallback)`, async () => {
      const mock = installMockBridge()
      mock.reportFiles['/d/a.qc.tsv'] = qcTsv
      withProbe(mock)
      mock.probeOutputs['/old/a.mzML'] = ecoliProbe
      mock.history = [recWith('id:/old/a.mzML')]
      setup(mock)
      await renderColdApp(mock)
      await openHistoryRun()
      await waitFor(() => expect(strip()).toContain('Its input file could not be read to check that it is still the one the run read.'))
      expect(mock.probeCalls.map((c) => c.input)).not.toContain('/old/a.mzML')
    })
  }

  it('identity: checked again when the window gets the focus back (a replaced file, then the original restored)', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [recWith('id:/old/a.mzML')]
    await renderColdApp(mock)
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
    mock.inputIdentities['/old/a.mzML'] = 'id:replaced'
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(strip()).toContain('Its input file is no longer the one the run read'))
    mock.inputIdentities['/old/a.mzML'] = 'id:/old/a.mzML'
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
    // The same file as before: its answer stands, no second probe.
    expect(mock.probeCalls.filter((c) => c.input === '/old/a.mzML')).toHaveLength(1)
  })

  it('identity: a run whose input identity could not be read as it started: not counted, never the mtime fallback', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [recWith('unavailable')]
    await renderColdApp(mock)
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain('Its input file could not be read to check'))
    expect(mock.probeCalls.map((c) => c.input)).not.toContain('/old/a.mzML')
  })

  it('identity: reopening the same run checks its input again (no focus change)', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [recWith('id:/old/a.mzML')]
    await renderColdApp(mock)
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
    mock.inputIdentities['/old/a.mzML'] = 'id:replaced'
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain('Its input file is no longer the one the run read'))
  })

  it('identity: a file replaced while the input check read it: its answer is dropped', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.history = [recWith('id:/old/a.mzML')]
    const probe = mock.probeInput
    mock.probeInput = (input, fasta) => {
      // Moved over while the probe reads it.
      if (input === '/old/a.mzML') mock.inputIdentities[input] = 'id:moved-in'
      return probe(input, fasta)
    }
    await renderColdApp(mock)
    await openHistoryRun()
    await waitFor(() => expect(strip()).toContain('Its input file is no longer the one the run read'))
    expect(strip()).not.toContain(CENTROIDED)
  })

  it("the form's probe, cut by another one, is asked again; Setup is not left unchecked", async () => {
    const mock = installMockBridge()
    withProbe(mock)
    mock.probeOutputs['/d/new.mzML'] = ecoliProbe
    const probe = mock.probeInput
    let cut = 1
    mock.probeInput = (input, fasta) =>
      cut-- > 0
        ? (mock.probeCalls.push({ input, fasta }), Promise.resolve({ supported: true, ok: false, code: null, timed_out: false, stdout: '', reason: 'superseded by a newer probe' }))
        : probe(input, fasta)
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/new.mzML')
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toEqual(['/d/new.mzML', '/d/new.mzML']), { timeout: 3000 })
    await flush()
    expect(document.body.textContent).not.toMatch(/Not checked before the run/)
  })

  it('an mzPeak run whose report counts profile MS2 is not probed', () => {
    const mz = ['section\tkey\tvalue\tn\tdescription', 'run\tinput\trun.mzpeak\t-\t-', 'run\tpick_profile\tlegacy\t-\t-', 'run\tprofile_ms2_picked\t0\t0\t-'].join('\n')
    expect(reportCountsProfile(mz)).toBe(true)
    expect(reportCountsProfile(mz.replace('legacy', 'off'))).toBe(false)
    expect(reportCountsProfile(qcTsv)).toBe(false)
  })

  it("the shown run's probe waits for the form's own (the backend runs one at a time and cancels the older)", async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = qcTsv
    withProbe(mock)
    mock.probeOutputs['/old/a.mzML'] = ecoliProbe
    mock.probeOutputs['/d/new.mzML'] = ecoliProbe
    mock.history = [rec('/old/a.mzML')]
    mock.holdProbes = true
    await renderColdApp(mock)
    await chooseTask('Run QC')
    await pickSingle(mock, '/d/new.mzML')
    await openHistoryRun()
    await flush()
    // The form's probe is pending: the run shown waits, and says so.
    expect(mock.probeCalls.map((c) => c.input)).toEqual(['/d/new.mzML'])
    await waitFor(() => expect(strip()).toContain('checking the input file'))
    await act(async () => mock.releaseProbes())
    await waitFor(() => expect(mock.probeCalls.map((c) => c.input)).toEqual(['/d/new.mzML', '/old/a.mzML']))
    await act(async () => mock.releaseProbes())
    await waitFor(() => expect(strip()).toContain(CENTROIDED))
  })
})
