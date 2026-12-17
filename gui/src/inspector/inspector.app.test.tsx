// The inspector in the app (P2b): the checks before a run from the probe
// fixtures (only with a CLI whose --helphelp lists -probe_input), Run held by
// a block or an unanswered red flag, the checks after a run from the real
// FASTag 1.12 digest report and log of the ion-trap gate input with the
// re-run offer, and the exit-11 raw-DIA refusal.

import { act, fireEvent, screen, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { TAXONOMY_ASSET } from '../releaseAssets'
import { click, currentStep, flush, goTo, key, openGroup, pickSingle, renderApp, renderCharacterizeApp, runButton, runHeld, showStep, showView } from '../testing/render'
import diaPseudoProbe from '../fixtures/probe/dia_pseudo.probe.jsonl?raw'
import { applyLastUsed, formValue } from '../testing/lastUsed'
import iontrapProbe from '../fixtures/probe/iontrap.probe.jsonl?raw'
import diaRawProbe from '../fixtures/probe/dia_raw.probe.jsonl?raw'
import noMs2Probe from '../fixtures/probe/no_ms2.probe.jsonl?raw'
import fastaProbe from '../fixtures/probe/fasta_nodecoys.probe.jsonl?raw'
import orbitrapProbe from '../fixtures/probe/orbitrap.probe.jsonl?raw'
import ecoliProbe1164 from '../fixtures/probe/ecoli_ms2_small.1.16.4.probe.jsonl?raw'
import it20Digest from '../fixtures/cli-1.12/iontrap_20ppm.digest.tsv?raw'
import it20Label from '../fixtures/cli-1.12/iontrap_20ppm.label.tsv?raw'
import it20Err from '../fixtures/cli-1.12/iontrap_20ppm.stderr?raw'
import it20Out from '../fixtures/cli-1.12/iontrap_20ppm.stdout?raw'
import orbiDigest from '../fixtures/cli-1.12/orbitrap_hcd.digest.tsv?raw'
import orbiErr from '../fixtures/cli-1.12/orbitrap_hcd.stderr?raw'
import diaErr from '../fixtures/cli-1.12/dia_raw.stderr?raw'
import diaOut from '../fixtures/cli-1.12/dia_raw.stdout?raw'

const IN = '/data/run01.mzML'

function withProbe(mock: MockBridge, probe: string, input = IN): void {
  mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: '' }
  mock.probeOutputs[input] = probe
}

// The visible "not checked" note (the live region repeats its text).
const notChecked = (text: RegExp): HTMLElement => screen.getByText(text, { selector: 'p.not-checked' })
const summary = (): string => screen.getByTestId('checks-summary').textContent ?? ''
const runDisabled = (): boolean => runHeld()
// Let focusLater's timeout run.
const settle = (ms = 0): Promise<void> =>
  act(async () => {
    await new Promise((r) => setTimeout(r, ms))
  })

const checksBefore = (): HTMLElement => screen.getByRole('list', { name: 'Checks before the run' })
const checkItem = (title: RegExp): HTMLElement => {
  const all = [...document.querySelectorAll<HTMLElement>('li.check')]
  const hit = all.find((li) => title.test(li.querySelector('strong')?.textContent ?? ''))
  if (!hit) throw new Error(`no check ${title}: ${all.map((l) => l.querySelector('strong')?.textContent).join(' | ')}`)
  return hit
}

// Play a real CLI log into the newest run, then end it.
async function playRun(mock: MockBridge, logs: string[], done: { ok: boolean; code: number }): Promise<void> {
  await act(async () => {
    for (const log of logs) for (const l of log.split('\n')) if (l.trim()) mock.emitLog(l)
    mock.emitDone({ ...done, runId: mock.lastRunId })
  })
  await flush()
}

describe('inspector before a run', () => {
  // A fresh install has no taxonomy index (a separate release asset): the
  // Characterize preset's species report would stop with exit 6. Run is
  // blocked with the how-to; the fix runs without the species report, and
  // an index unpacked meanwhile is found when the window has the focus back.
  it('Characterize without the taxonomy index: blocked, with the way to run without the species report', async () => {
    const mock = installMockBridge()
    const dir = 'C:\\Users\\u\\AppData\\Local\\Programs\\FASTag\\resources\\fastag\\share\\FASTag\\taxonomy'
    mock.taxonomyStatusResult = { index: null, dir, expected: `${dir}\\tax_k7.taxdb`, fromEnv: false }
    await renderCharacterizeApp(mock)
    await pickSingle(mock, IN)
    await flush()
    const block = checkItem(/^Blocks the run: The species report needs the taxonomy index/)
    expect(block.textContent).toContain(`not found at ${dir}\\tax_k7.taxdb`)
    expect(block.textContent).toContain(TAXONOMY_ASSET)
    expect(runDisabled()).toBe(true)
    expect(summary()).toMatch(/1 block/)
    expect(mock.taxonomyStatusCalls.length).toBeGreaterThan(0)
    // Unpacked meanwhile: the focus back re-checks.
    mock.taxonomyStatusResult = { ...mock.taxonomyStatusResult, index: `${dir}\\tax_k7.taxdb` }
    await act(async () => {
      window.dispatchEvent(new Event('focus'))
    })
    await flush()
    expect(document.querySelector('li.check[data-check="no-taxdb"]')).toBeNull()
    expect(runDisabled()).toBe(false)
    // Gone again: the fix turns the species report off and the run goes.
    mock.taxonomyStatusResult = { ...mock.taxonomyStatusResult, index: null }
    await act(async () => {
      window.dispatchEvent(new Event('focus'))
    })
    await flush()
    await click(within(checkItem(/needs the taxonomy index/)).getByRole('button', { name: 'Run without the species report' }))
    await settle()
    expect(document.querySelector('li.check[data-check="no-taxdb"]')).toBeNull()
    expect(runDisabled()).toBe(false)
    await click(runButton())
    expect(mock.runCalls).toHaveLength(1)
    expect(mock.runCalls[0].params['species']).not.toBe(true)
  })

  it('with a CLI that has no -probe_input, the file is "not checked", never probed and Run is not held', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, IN)
    // No prose line under the card (SPEC step 2): the sentence is behind the
    // (?) of the Instrument brief, one click away.
    expect(document.querySelector('p.not-checked')).toBeNull()
    const why = screen.getByRole('button', { name: 'Why the file was not checked' })
    expect(why.closest('.field')?.querySelector('#instrument')).not.toBeNull()
    await click(why)
    expect(within(screen.getByRole('dialog', { name: 'Not checked before the run' })).getByText(/^This FASTag program cannot read a file before the run, so the instrument and the checks come from its reports afterwards\.$/, { selector: 'p.not-checked' })).toBeDefined()
    notChecked(/^This FASTag program cannot read a file before the run, so the instrument and the checks come from its reports afterwards\.$/)
    expect(summary()).toMatch(/^This FASTag program cannot read a file before the run, so the instrument and the checks come from its reports afterwards\./)
    expect(mock.probeCalls).toEqual([])
    expect(screen.queryByRole('list', { name: 'Checks before the run' })).toBeNull()
    // Round 4, 17: no section heading over checks that did not run.
    expect(screen.queryByRole('heading', { name: 'Checks before the run' })).toBeNull()
    expect(runHeld()).toBe(false)
  })

  it('ion-trap MS2 at 20 ppm: the red flag holds Run until fixed; the stale index is only a warning', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    expect(mock.probeCalls).toEqual([{ input: IN, fasta: null }])
    const flag = checkItem(/^Red flag: Ion-trap MS2 with a 20 ppm tolerance/)
    expect(flag.textContent).toContain('From the input check.')
    expect(screen.getByText(/Instrument: LTQ Orbitrap XL/)).toBeDefined()
    expect(within(checksBefore()).getAllByRole('listitem')).toHaveLength(3)
    expect(summary()).toBe('Checks before the run: 1 red flag, 2 warnings.')
    expect(runHeld()).toBe(true)
    expect(runButton().getAttribute('aria-describedby')).toBe('run-held')
    expect(document.getElementById('run-held')?.textContent).toMatch(/^Run waits for the checks before the run/)
    // The preset list marks the detected one.
    expect(screen.getByRole('option', { name: 'Ion trap CID 0.5 Da (suggested by the file)' })).toBeDefined()

    const fix = within(flag).getByRole('button', { name: 'Use Ion trap CID 0.5 Da' })
    fix.focus()
    await click(fix)
    await settle()
    expect(() => checkItem(/Ion-trap MS2/)).toThrow()
    checkItem(/^Warning: The mzML index does not match/)
    expect(runHeld()).toBe(false)
    // The fix button is gone: focus moved on to Run, not to the page body.
    expect(document.activeElement).toBe(runButton())
    expect(runButton().getAttribute('aria-describedby')).toBeNull()
    await click(runButton())
    expect(mock.runCalls[0].params).toMatchObject({ fragment_tolerance: '0.5', fragment_tolerance_unit: 'Da' })
  })

  // The real FASTag 1.16.4 probe of test/fixtures/Ecoli_MS2_small.mzML, the
  // file the installed-app specs (e2e-tauri) run at the defaults: its ITMS
  // MS2 are tagged at 0.5 Da by analyzer, so Run is not held.
  it('the real 1.16.4 probe of the E. coli fixture at 20 ppm: a warning, and Run stays enabled', async () => {
    const mock = installMockBridge()
    withProbe(mock, ecoliProbe1164)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    const w = checkItem(/^Warning: Ion-trap MS2 with a 20 ppm tolerance: tagged at 0.5 Da/)
    expect(w.textContent).toContain('say ITMS')
    expect(screen.getByRole('option', { name: 'Ion trap CID 0.5 Da (suggested by the file)' })).toBeDefined()
    expect(runHeld()).toBe(false)
    expect(runButton().getAttribute('aria-describedby')).toBeNull()
    await click(runButton())
    expect(mock.runCalls).toHaveLength(1)
  })

  it('held on Settings: Review input checks goes to Inputs and focuses the red flag to answer', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    showStep(3)
    const held = document.getElementById('run-held')!
    expect(held.textContent).toMatch(/^Run waits for the checks before the run: fix them, or choose Run anyway beside each red flag in Inputs\./)
    await click(within(held).getByRole('button', { name: 'Review input checks' }))
    await settle()
    expect(currentStep()).toBe(2)
    const flag = checkItem(/^Red flag: Ion-trap MS2 with a 20 ppm tolerance/)
    expect(flag.contains(document.activeElement)).toBe(true)
    expect(document.activeElement?.closest('.check-actions')).not.toBeNull()
    // On Inputs the checks are on screen: no link.
    expect(within(document.getElementById('run-held')!).queryByRole('button', { name: 'Review input checks' })).toBeNull()
  })

  // D. Tabb, 2026-12-16: a click on a held Run is never ignored silently; it
  // goes where the reason is, as Review input checks does.
  it('a click on Run held by a red flag goes to Inputs and focuses the flag to answer', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    showStep(4)
    expect(runButton().getAttribute('title')).toMatch(/^Run waits for the checks before the run: fix them/)
    await click(runButton())
    await settle()
    expect(mock.runCalls).toHaveLength(0)
    expect(currentStep()).toBe(2)
    expect(checkItem(/^Red flag: Ion-trap MS2 with a 20 ppm tolerance/).contains(document.activeElement)).toBe(true)
  })

  it('held by a block on Outputs: no Run anyway in the bar, and Review input checks focuses the block', async () => {
    const mock = installMockBridge()
    withProbe(mock, diaRawProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    showStep(4)
    const held = document.getElementById('run-held')!
    expect(held.textContent).toMatch(/^Run waits for the checks before the run: an input check blocks the run/)
    expect(held.textContent).not.toContain('Run anyway')
    await click(within(held).getByRole('button', { name: 'Review input checks' }))
    await settle()
    expect(currentStep()).toBe(2)
    expect(checkItem(/^Blocks the run: Raw DIA/).contains(document.activeElement)).toBe(true)
  })

  it('the Orbitrap gate input (stale index, as FASTag 1.12 reports it) proposes Orbitrap HCD and holds nothing', async () => {
    const mock = installMockBridge()
    withProbe(mock, orbitrapProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    expect(within(checksBefore()).getAllByRole('listitem')).toHaveLength(1)
    checkItem(/^Warning: The mzML index does not match/)
    expect(screen.getByRole('option', { name: 'Orbitrap/TOF HCD 20 ppm (suggested by the file)' })).toBeDefined()
    // Added file, then Run: two actions, as without the probe.
    expect(runHeld()).toBe(false)
    await click(runButton())
    expect(mock.runCalls).toHaveLength(1)
  })

  it('a file that really is indexed shows no problem', async () => {
    const mock = installMockBridge()
    withProbe(mock, diaPseudoProbe)
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    expect(screen.getByText("No problem found in the file's metadata.")).toBeDefined()
    expect(summary()).toBe('Checks before the run: no problem found.')
    expect(runHeld()).toBe(false)
  })

  it('Run waits while the probe is in flight, and the result then decides', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe)
    withProbe(mock, orbitrapProbe, '/data/orbi.mzML')
    mock.holdProbes = true
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    expect(mock.probeCalls).toHaveLength(1)
    expect(screen.getAllByText('Checking the file with FASTag…').length).toBeGreaterThan(0)
    expect(runDisabled()).toBe(true)
    expect(document.getElementById('run-held')?.textContent).toMatch(/^Checking the input with FASTag/)
    expect(runButton().getAttribute('aria-describedby')).toBe('run-held')
    // Neither the click nor the shortcut starts a run.
    await click(runButton())
    await key({ key: 'Enter', metaKey: true, ctrlKey: true })
    expect(mock.runCalls).toEqual([])
    await act(async () => mock.releaseProbes())
    await flush()
    checkItem(/^Red flag: Ion-trap MS2 with a 20 ppm tolerance/)
    expect(runDisabled()).toBe(true)
    expect(document.getElementById('run-held')?.textContent).toMatch(/^Run waits for the checks/)

    await pickSingle(mock, '/data/orbi.mzML')
    await flush()
    expect(runDisabled()).toBe(true)
    await act(async () => mock.releaseProbes())
    await flush()
    expect(runDisabled()).toBe(false)
  })

  it('Run anyway is a pressed toggle that can be taken back, and focus moves on to Run', async () => {
    const mock = installMockBridge()
    withProbe(mock, orbitrapProbe)
    mock.settings.lastUsed = { species: true, fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da' }
    await renderApp(mock)
    await applyLastUsed(3)
    await pickSingle(mock, IN)
    await flush()
    const da = checkItem(/^Red flag: Species detection with a tolerance in Da/)
    expect(runDisabled()).toBe(true)
    const anyway = within(da).getByRole('button', { name: 'Run anyway' })
    expect(anyway.getAttribute('aria-pressed')).toBe('false')
    anyway.focus()
    await click(anyway)
    await settle()
    expect(runDisabled()).toBe(false)
    expect(document.activeElement).toBe(runButton())
    const chosen = within(checkItem(/^Red flag: Species detection/)).getByRole('button', { name: 'Run anyway: chosen' })
    expect(chosen.getAttribute('aria-pressed')).toBe('true')
    await click(chosen)
    expect(runDisabled()).toBe(true)
    expect(within(checkItem(/^Red flag: Species detection/)).getByRole('button', { name: 'Run anyway' }).getAttribute('aria-pressed')).toBe('false')
  })

  it('typing a FASTA path never re-probes the spectra file; the FASTA is probed once, after the typing', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe)
    mock.probeOutputs[IN] = iontrapProbe
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    checkItem(/^Red flag: Ion-trap MS2/)
    expect(mock.probeCalls).toEqual([{ input: IN, fasta: null }])
    // The FASTA probe's output (the gate FASTA, no decoys).
    mock.probeOutputs[IN] = fastaProbe
    // FASTag defaults: the Filter database is an optional input of step 2.
    await act(async () => {
      fireEvent.change(screen.getByRole('combobox', { name: 'Add optional input' }), { target: { value: 'fasta' } })
    })
    const field = document.getElementById('p-fasta') as HTMLInputElement
    const path = '/data/db.fasta'
    await act(async () => {
      for (let i = 1; i <= path.length; i++) fireEvent.change(field, { target: { value: path.slice(0, i) } })
    })
    await flush()
    // The spectra checks stay while typing.
    checkItem(/^Red flag: Ion-trap MS2/)
    expect(mock.probeCalls).toHaveLength(1)
    await settle(900)
    await flush()
    expect(mock.probeCalls).toEqual([
      { input: IN, fasta: null },
      { input: IN, fasta: '/data/db.fasta' }
    ])
    checkItem(/^Warning: The FASTA has no decoys/)
    // The spectra checks are still the spectra probe's.
    checkItem(/^Red flag: Ion-trap MS2/)
  })

  it('raw DIA blocks the run and names DIAspeXtract; no MS2 blocks it too', async () => {
    const mock = installMockBridge()
    withProbe(mock, diaRawProbe)
    withProbe(mock, noMs2Probe, '/data/ms1only.mzML')
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    const block = checkItem(/^Blocks the run: Raw DIA/)
    expect(within(block).queryByRole('button', { name: 'Run anyway' })).toBeNull()
    expect(within(block).getByRole('button', { name: 'Copy DIAspeXtract command' })).toBeDefined()
    expect(block.textContent).toContain('DIAspeXtract -in /data/PXD006096/100815_MM_ABPP_H1993_DMSO_DIA1_new.mzML')
    // Where DIAspeXtract comes from (D. Tabb, 2026-12-16).
    await click(within(block).getByRole('button', { name: 'Open download page' }))
    expect(mock.diaspextractOpened).toBe(1)
    expect(runHeld()).toBe(true)
    await pickSingle(mock, '/data/ms1only.mzML')
    await flush()
    checkItem(/^Blocks the run: No MS2 spectra/)
    expect(runHeld()).toBe(true)
  })

  // A-4 of the 1.16.5 UI test: a file the probe cannot read is one a run
  // cannot read either: Run waits, as for a FASTA that is not found.
  it('a file the probe cannot read holds Run as a red flag, with the reason and Run anyway', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe, '/elsewhere.mzML')
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    const li = document.querySelector<HTMLElement>('li.check[data-check="unreadable-input"]')!
    expect(li.textContent).toMatch(/FASTag could not read this file.*exit code 1: Error: File not found \(the file '\/data\/run01\.mzML' could not be found\)/)
    expect(runHeld()).toBe(true)
    await click(within(li).getByRole('button', { name: 'Run anyway' }))
    expect(runHeld()).toBe(false)
  })

  // Dave Tabb's report (1.23.2, Windows): a Thermo .raw got the red flag
  // "FASTag could not read this file", with TOPP's timing line as the
  // reason. The run reads it: the probe's refusal is "not checked".
  const RAW = '/data/S4_93.raw'
  const TOOK = 'FASTag took 0.00 s (wall), 0.00 s (CPU), 0.00 s (system), 0.00 s (user); Peak Memory Usage: 42 MB.\n'
  for (const [what, setUp] of [
    [
      'as 1.23 refused it (exit 6)',
      (mock: MockBridge) =>
        (mock.probeFailures[RAW] = { code: 6, stderr: `-probe_input does not read Thermo .raw files yet; tag the run directly with -in, or convert it to mzML first.\n${TOOK}` })
    ],
    [
      'as 1.24 answers (not_probed, exit 0)',
      (mock: MockBridge) =>
        (mock.probeOutputs[RAW] = `{"record":"probe","format":1,"version":"1.24.0","input":"${RAW}","status":"not_probed","reason":"-probe_input does not read Thermo .raw files yet; the run reads them."}\n{"record":"end"}\n`)
    ]
  ] as const) {
    it(`a Thermo .raw the input check does not read, ${what}: "not checked", and Run starts at once`, async () => {
      const mock = installMockBridge()
      withProbe(mock, iontrapProbe, '/elsewhere.mzML')
      setUp(mock)
      await renderApp(mock)
      await pickSingle(mock, RAW)
      await flush()
      expect(document.querySelector('li.check')).toBeNull()
      notChecked(/^Not checked before the run: the input check does not read Thermo \.raw \/ timsTOF files yet; the run reads them and the checks come from its reports afterwards\.$/)
      expect(document.body.textContent).not.toMatch(/could not read|FASTag took/)
      expect(runHeld()).toBe(false)
      await click(runButton())
      expect(mock.runCalls).toHaveLength(1)
      expect(mock.runCalls[0].in).toBe(RAW)
    })
  }

  it('a build that cannot read the .raw keeps the red flag, with FASTag\'s reason', async () => {
    const mock = installMockBridge()
    withProbe(mock, iontrapProbe, '/elsewhere.mzML')
    mock.probeFailures[RAW] = { code: 6, stderr: `this build cannot read Thermo .raw files: its openms_thermo_bridge/managed folder is missing.\n${TOOK}` }
    await renderApp(mock)
    await pickSingle(mock, RAW)
    await flush()
    const li = document.querySelector<HTMLElement>('li.check[data-check="vendor-unreadable"]')!
    expect(li.textContent).toMatch(/This FASTag cannot read this file.*The input check says: this build cannot read Thermo \.raw files: its openms_thermo_bridge\/managed folder is missing\./)
    expect(li.textContent).not.toContain('FASTag took')
    expect(runHeld()).toBe(true)
  })

  // D. Tabb, 2026-12-16: 1.24 reads .mzML.gz and .mgf.gz; another compressed
  // spectra file picked is named with what to do, and is not taken.
  it('a picked .mzML.gz is the input; a .bz2 gets a note to decompress it', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/data/run01.mzML.bz2')
    expect(screen.getByText('run01.mzML.bz2 is bzip2-compressed; FASTag reads .mzML.gz and .mgf.gz, or uncompressed files: decompress it first.')).toBeDefined()
    await pickSingle(mock, '/data/run01.mzML.gz')
    expect(screen.queryByText(/is bzip2-compressed/)).toBeNull()
    await click(runButton())
    expect(mock.runCalls.map((c) => [c.in, c.out])).toEqual([['/data/run01.mzML.gz', '/data/run01.tags.tsv']])
  })

  it('a probe that times out says so and holds nothing', async () => {
    const mock = installMockBridge()
    mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: '' }
    const probe = mock.probeInput
    mock.probeInput = (i, f) => probe(i, f).then(() => ({ supported: true, ok: false, code: null, timed_out: true, stdout: '', reason: 'timed out after 30 s' }))
    await renderApp(mock)
    await pickSingle(mock, IN)
    await flush()
    notChecked(/Not checked before the run: the input check failed \(timed out after 30 s\)/)
    expect(runHeld()).toBe(false)
  })
})

describe('inspector after a run (real 1.12 reports and log)', () => {
  function ionTrapRun(mock: MockBridge): void {
    mock.reportFiles = { '/data/run01.digest.tsv': it20Digest, '/data/run01.label.tsv': it20Label }
  }

  it('the ion-trap gate input at 20 ppm: the red flag from the meta rows and the log, and a re-run at 0.5 Da', async () => {
    const mock = installMockBridge()
    ionTrapRun(mock)
    // Characterize writes the digest report and has species on.
    await renderCharacterizeApp(mock)
    await pickSingle(mock, IN)
    await click(runButton())
    expect(mock.runCalls[0].params).toMatchObject({ digest_out: '/data/run01.digest.tsv' })
    await playRun(mock, [it20Err, it20Out], { ok: true, code: 0 })
    await goTo('results')
    const after = screen.getByRole('list', { name: 'Checks after the run' })
    const flag = within(after).getByText(/^Red flag: This run used 20 ppm; the MS2 look like ion trap/).closest('li')!
    expect(flag.textContent).toContain('LTQ Orbitrap XL')
    expect(flag.textContent).toContain("From the digest report and FASTag's log.")
    expect(within(after).getByText(/^Warning: Electron activation/)).toBeDefined()
    // The finish announcement names the red flag after the run.
    expect(screen.getAllByRole('status').some((s) => /^Finished run01\.mzML.* 1 red flag after the run/.test(s.textContent ?? ''))).toBe(true)

    // Species is on: species calls are not validated in Da, so the re-run
    // at 0.3 Da says so and leaves the species report out, and starts at
    // once (no Da red flag holds it on Setup).
    expect(flag.textContent).toContain('Species calls are not validated with a tolerance in Da')
    await click(within(flag).getByRole('button', { name: 'Re-run with 0.5 Da, without species' }))
    await flush()
    expect(mock.runCalls).toHaveLength(2)
    expect(mock.runCalls[1].params).toMatchObject({ fragment_tolerance: '0.5', fragment_tolerance_unit: 'Da' })
    expect(mock.runCalls[1].params['species']).not.toBe(true)
    showView('setup')
    expect(screen.queryByText(/^Red flag: Species detection with a tolerance in Da/)).toBeNull()
  })

  it('without species the re-run starts at once', async () => {
    const mock = installMockBridge()
    ionTrapRun(mock)
    // From the defaults, with the digest report written.
    mock.settings.lastUsed = { digest_out: '/data/run01.digest.tsv' }
    await renderApp(mock)
    await applyLastUsed(1)
    expect(await formValue('digest_out')).toBe('/data/run01.digest.tsv') // guard
    await pickSingle(mock, IN)
    await click(runButton())
    expect(mock.runCalls[0].params).toMatchObject({ digest_out: '/data/run01.digest.tsv' })
    expect(mock.runCalls[0].params['species']).not.toBe(true) // guard: species off
    await playRun(mock, [it20Err], { ok: true, code: 0 })
    await goTo('results')
    await click(screen.getByRole('button', { name: 'Re-run with 0.5 Da' }))
    await flush()
    expect(mock.runCalls).toHaveLength(2)
    expect(mock.runCalls[1].params).toMatchObject({ fragment_tolerance: '0.5', fragment_tolerance_unit: 'Da' })
  })

  it('an Orbitrap HCD run shows no checks after it', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { '/data/run01.digest.tsv': orbiDigest }
    await renderCharacterizeApp(mock)
    await pickSingle(mock, IN)
    await click(runButton())
    await playRun(mock, [orbiErr], { ok: true, code: 0 })
    await goTo('results')
    // Guard: the digest report was read, so its meta rows were looked at.
    expect(mock.reportCalls).toContain('/data/run01.digest.tsv')
    // A Characterize run lands on the Overview (P2b #25, D8), not on the
    // Digest tab: the digest report is there, and no checks after the run.
    expect(screen.getByRole('tab', { name: /Overview/ }).getAttribute('aria-selected')).toBe('true')
    expect(screen.getByRole('tab', { name: /Digest/ })).toBeDefined()
    expect(screen.queryByRole('list', { name: 'Checks after the run' })).toBeNull()
    await click(screen.getByRole('tab', { name: /Digest/ }))
    expect(screen.getByRole('tab', { name: /Digest/ }).getAttribute('aria-selected')).toBe('true')
    expect(screen.queryByRole('list', { name: 'Checks after the run' })).toBeNull()
  })
})

describe('the exit-11 raw-DIA refusal (real 1.12 output)', () => {
  it('is a clear block with the DIAspeXtract command, not a generic failure', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, IN)
    await click(runButton())
    await playRun(mock, [diaErr, diaOut], { ok: false, code: 11 })
    await goTo('results')
    const alert = screen.getByRole('alert')
    expect(within(alert).getByText('run01.mzML: raw DIA, not tagged (exit code 11)')).toBeDefined()
    expect(alert.textContent).toContain('FASTag did not tag this file: it is raw DIA (126 isolation windows, median width 8 Th)')
    expect(within(alert).getByRole('button', { name: 'Copy DIAspeXtract command' })).toBeDefined()
    const input = '/scratch/kohlbach/gate-in-1.12/PXD006096/100815_MM_ABPP_H1993_DMSO_DIA1_new'
    expect(alert.textContent).toContain(`DIAspeXtract -in ${input}.mzML -out ${input}.pseudo.mzML`)
    // FASTag's own reason, not its sentinel line, and the Help entry for it.
    const reason = [...alert.querySelectorAll('code.why')].find((c) => !c.closest('.check-command'))
    expect(reason?.textContent).toMatch(/is raw DIA: /)
    // C13: it repeats the block's explanation and command, so it is behind
    // a closed disclosure; the block is one paragraph and one command.
    const more = reason?.closest('details.why-more') as HTMLDetailsElement | null
    expect(more).not.toBeNull()
    expect(more!.open).toBe(false)
    expect(more!.querySelector('summary')?.textContent).toBe("FASTag's full message")
    // The explanation, and where DIAspeXtract comes from (D. Tabb, 2026-12-16).
    expect(alert.querySelectorAll('.refusal p')).toHaveLength(2)
    expect(alert.querySelector('.refusal .dia-get')!.textContent).toMatch(/^DIAspeXtract is free: its releases on GitHub \(okohlbacher\/diaspextract\) have .* installers for Windows, macOS and Linux\. Open download page$/)
    await click(within(alert).getByRole('button', { name: 'Open download page' }))
    expect(mock.diaspextractOpened).toBe(1)
    expect(alert.querySelector('.why-label')).toBeNull()
    expect(alert.textContent).not.toContain('FASTAG_REFUSED')
    expect(within(alert).getByRole('button', { name: 'What to do' }).getAttribute('data-help')).toBe('faq-raw-dia')
  })
})
