// The inspector's checks: before a run from the probe fixtures and the form,
// after a run from the real FASTag 1.12 reports and log lines of the public
// gate inputs (src/fixtures/cli-1.12/), and the exit-11 refusal.
import { describe, expect, it } from 'vitest'
import { parseReport } from '../digestReport'
import { parseProbe } from './probe'
import { failureReason } from '../testing/mockBridge'
import capabilities from '../../src-tauri/capabilities/default.json'
import { DIASPEXTRACT_RELEASES } from '../releaseAssets'
import { derivedFloor, electronReadAsBy, noActivationMeta, placementDb, placementDbChecks, NOT_CHECKED_NO_PROBE, NOT_CHECKED_VENDOR, NOTE_LINE, noTaxdbCheck, postRunChecks, preStartChecks, pseudoPath, refusalOf, TAXONOMY_ASSET } from './checks'
import iontrapProbe from '../fixtures/probe/iontrap.probe.jsonl?raw'
import orbitrapProbe from '../fixtures/probe/orbitrap.probe.jsonl?raw'
import diaRawProbe from '../fixtures/probe/dia_raw.probe.jsonl?raw'
import diaPseudoProbe from '../fixtures/probe/dia_pseudo.probe.jsonl?raw'
import noMs2Probe from '../fixtures/probe/no_ms2.probe.jsonl?raw'
import profileProbe from '../fixtures/probe/profile.probe.jsonl?raw'
import fastaProbe from '../fixtures/probe/fasta_nodecoys.probe.jsonl?raw'
import newerProbe from '../fixtures/probe/newer_format.probe.jsonl?raw'
import truncatedProbe from '../fixtures/probe/truncated.probe.jsonl?raw'
import cli124Raw from '../fixtures/probe/cli-1.24/raw.probe.jsonl?raw'
import cli124RawNoDotnet from '../fixtures/probe/cli-1.24/raw_no_dotnet.stderr?raw'
import cli124RawNoDotnetRc from '../fixtures/probe/cli-1.24/raw_no_dotnet.rc?raw'
import cli124MzmlGz from '../fixtures/probe/cli-1.24/mzml_gz.probe.jsonl?raw'
import cli124MgfGzCut from '../fixtures/probe/cli-1.24/mgf_gz_cut.probe.jsonl?raw'
import it20Digest from '../fixtures/cli-1.12/iontrap_20ppm.digest.tsv?raw'
import it20Label from '../fixtures/cli-1.12/iontrap_20ppm.label.tsv?raw'
import it20Err from '../fixtures/cli-1.12/iontrap_20ppm.stderr?raw'
import it03Digest from '../fixtures/cli-1.12/iontrap_03da.digest.tsv?raw'
import it03Err from '../fixtures/cli-1.12/iontrap_03da.stderr?raw'
import orbiDigest from '../fixtures/cli-1.12/orbitrap_hcd.digest.tsv?raw'
import orbiErr from '../fixtures/cli-1.12/orbitrap_hcd.stderr?raw'
import diaErr from '../fixtures/cli-1.12/dia_raw.stderr?raw'
import diaOut from '../fixtures/cli-1.12/dia_raw.stdout?raw'
import diaRc from '../fixtures/cli-1.12/dia_raw.rc?raw'
import ecoliProbe from '../fixtures/probe/ecoli_ms2_small.probe.jsonl?raw'
import ecoliProbe1164 from '../fixtures/probe/ecoli_ms2_small.1.16.4.probe.jsonl?raw'
import ecoliFtmsProbe1164 from '../fixtures/probe/ecoli_ms2_small_ftms.1.16.4.probe.jsonl?raw'
import ecoliMgfProbe1164 from '../fixtures/probe/ecoli_ms2_small_mgf.1.16.4.probe.jsonl?raw'
import ecoliDigest from '../fixtures/cli-1.15/ecoli_ms2_small_20ppm.digest.tsv?raw'
import ecoliErr from '../fixtures/cli-1.15/ecoli_ms2_small_20ppm.stderr?raw'

const ppm = { fragment_tolerance: '20', fragment_tolerance_unit: 'ppm' }
const da = { fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da' }
const pre = (probe: string, values: Record<string, string | boolean> = ppm) =>
  preStartChecks({ input: '/data/run01.mzML', values, supported: true, probe: parseProbe(probe) })
const ids = (cs: { id: string; level: string }[]): string[] => cs.map((c) => `${c.level}:${c.id}`)
// The lines useRun keeps from a run's log.
const notes = (...logs: string[]): string[] => logs.flatMap((l) => l.split('\n')).filter((l) => NOTE_LINE.test(l))

describe('preStartChecks (from the probe)', () => {
  it('ion-trap MS2 at 20 ppm: a red flag whose fix is the 0.5 Da preset, and ion trap is detected', () => {
    const r = pre(iontrapProbe)
    expect(r.notChecked).toBeNull()
    expect(r.detected).toMatchObject({ family: 'ion-trap', preset: 'iontrap-cid', text: 'LTQ Orbitrap XL', source: 'the input check' })
    const flag = r.checks.find((c) => c.id === 'iontrap-ppm')!
    expect(flag.level).toBe('flag')
    expect(flag.fix).toEqual({ label: 'Use Ion trap CID 0.5 Da', instrument: 'iontrap-cid' })
    expect(flag.detail).toContain('ion trap')
    // The stale index (as FASTag 1.12 reports it for this file) and the ETD
    // half of the run are warnings.
    expect(ids(r.checks)).toEqual(['flag:iontrap-ppm', 'warn:stale-index', 'warn:electron'])
  })

  it('the same file at 0.3 Da: no tolerance flag', () => {
    expect(ids(pre(iontrapProbe, da).checks)).toEqual(['warn:stale-index', 'warn:electron'])
  })

  // Round 5, 10 and round 6, 3: electron (ETD, ECD) and hybrid (EThcD,
  // ETciD) spectra are judged apart, by input format, Ion series and Hybrid
  // ion series; each fix sets the ion settings only, never the tolerance.
  it('electron activation warns only when the spectra are read as b/y ions', () => {
    expect(ids(pre(iontrapProbe, { ...da, ion_series: 'auto' }).checks)).toEqual(['warn:stale-index'])
    expect(ids(pre(iontrapProbe, { ...da, ion_series: 'cz' }).checks)).toEqual(['warn:stale-index'])
    const e = pre(iontrapProbe, da).checks.find((c) => c.id === 'electron')!
    expect(e.fix).toEqual({ label: 'Read ETD/ECD spectra as c/z (Ion series “auto”)', params: { ion_series: 'auto' } })
    expect(e.detail).toMatch(/Orbitrap ETD preset/)
    // The fix's values clear the warning, and leave the tolerance alone.
    expect(ids(pre(iontrapProbe, { ...da, ...e.fix!.params } as Record<string, string>).checks)).toEqual(['warn:stale-index'])
    expect(Object.keys(e.fix!.params!)).not.toContain('fragment_tolerance')
    expect(ids(postRunChecks({ reports: [parseReport(it03Digest, '/d/a.digest.tsv')], notes: notes(it03Err), ionSeries: 'auto', input: '/d/a.mzML' }).checks)).toEqual([])
  })

  it('hybrid spectra under auto need Hybrid ion series both; the fix sets both', () => {
    const hybrid = iontrapProbe.replace('"electron":2000,"hybrid":0', '"electron":0,"hybrid":2000')
    const auto = pre(hybrid, { ...da, ion_series: 'auto' }).checks.find((c) => c.id === 'electron')!
    expect(auto.title).toBe('Hybrid activation')
    expect(auto.detail).toMatch(/With Ion series “auto” and Hybrid ion series “by”, FASTag reads the hybrid spectra as b\/y ions only/)
    expect(auto.detail).toMatch(/EThcD preset/)
    expect(auto.fix).toEqual({ label: 'Read ETD as c/z, EThcD as both (Ion series “auto”, Hybrid ion series “both”)', params: { ion_series: 'auto', ion_series_hybrid: 'both' } })
    expect(ids(pre(hybrid, { ...da, ...auto.fix!.params } as Record<string, string>).checks)).toEqual(['warn:stale-index'])
    // Under by the hybrid spectra are flagged too, with the same fix.
    expect(pre(hybrid, da).checks.find((c) => c.id === 'electron')!.fix?.params).toEqual({ ion_series: 'auto', ion_series_hybrid: 'both' })
    // Electron and hybrid together: the ETD preset alone (auto, hybrid by)
    // leaves the hybrid spectra b/y, so the warning stays.
    const both = iontrapProbe.replace('"electron":2000,"hybrid":0', '"electron":1000,"hybrid":1000')
    expect(ids(pre(both, { ...da, ion_series: 'auto' }).checks)).toContain('warn:electron')
    expect(ids(pre(both, { ...da, ion_series: 'auto', ion_series_hybrid: 'both' }).checks)).not.toContain('warn:electron')
  })

  it('on MGF and mzPeak auto reads b/y: the fix is cz with a caution, not the ETD preset', () => {
    for (const input of ['/data/run01.mgf', '/data/run01.mzpeak']) {
      for (const series of ['by', 'auto']) {
        const r = preStartChecks({ input, values: { ...da, ion_series: series }, supported: true, probe: parseProbe(iontrapProbe) })
        const e = r.checks.find((c) => c.id === 'electron')!
        expect(e.fix).toEqual({ label: 'Read every spectrum as c/z (Ion series “cz”)', params: { ion_series: 'cz' } })
        expect(e.detail).toMatch(/collisional ones included/)
        expect(e.detail).toMatch(/convert the run to mzML/)
        expect(e.detail).not.toMatch(/Orbitrap ETD preset/)
        const fixed = preStartChecks({ input, values: { ...da, ...e.fix!.params }, supported: true, probe: parseProbe(iontrapProbe) })
        expect(ids(fixed.checks)).not.toContain('warn:electron')
      }
    }
  })

  it('the advice after a run follows the input format and the hybrid count', () => {
    const line = notes(it03Err)
    const mz = postRunChecks({ reports: [], notes: line, ionSeries: 'by', input: '/d/a.mzML' }).checks.find((c) => c.id === 'electron')!
    expect(mz.detail).toMatch(/Orbitrap ETD preset/)
    const mgf = postRunChecks({ reports: [], notes: line, ionSeries: 'auto', input: '/d/a.mgf' }).checks.find((c) => c.id === 'electron')!
    expect(mgf.detail).toMatch(/set Ion series to “cz”|Set Ion series to “cz”/)
    expect(mgf.detail).not.toMatch(/Orbitrap ETD preset/)
    const hy = line.map((l) => l.replace('980 electron, 0 hybrid', '0 electron, 980 hybrid'))
    expect(postRunChecks({ reports: [], notes: hy, ionSeries: 'auto', input: '/d/a.mzML' }).checks.map((c) => c.id)).toContain('electron')
    expect(postRunChecks({ reports: [], notes: hy, ionSeries: 'auto', ionSeriesHybrid: 'both', input: '/d/a.mzML' }).checks.map((c) => c.id)).not.toContain('electron')
  })

  // Round 6, 10: under auto on mzML the ETD spectra are read as c/z and
  // left out of the species report; on MGF and mzPeak auto stays b/y.
  it('warns before the run when auto leaves ETD spectra out of the species report', () => {
    const v = { ...da, species_out: 'auto', ion_series: 'auto' }
    const part = pre(iontrapProbe, v).checks.find((c) => c.id === 'cz-species')!
    expect(part.title).toBe('Species detection leaves the ETD spectra out')
    expect(part.detail).toMatch(/2,000 of 4,000/)
    const all = iontrapProbe.replace('"collisional":2000,"electron":2000', '"collisional":0,"electron":4000')
    expect(pre(all, v).checks.find((c) => c.id === 'cz-species')!.detail).toMatch(/it will be empty/)
    const mgf = preStartChecks({ input: '/data/run01.mgf', values: v, supported: true, probe: parseProbe(iontrapProbe) })
    expect(mgf.checks.map((c) => c.id)).not.toContain('cz-species')
    expect(pre(iontrapProbe, { ...v, ion_series: 'by' }).checks.map((c) => c.id)).not.toContain('cz-species')
  })

  it('the Orbitrap HCD gate input (its index stale, as FASTag 1.12 says): only a warning, and Orbitrap HCD proposed', () => {
    const r = pre(orbitrapProbe)
    expect(ids(r.checks)).toEqual(['warn:stale-index'])
    expect(r.checks[0].title).toBe('The mzML index does not match the file')
    expect(r.detected?.preset).toBe('orbitrap-hcd')
  })

  it('a file that really is indexed (the DIAspeXtract output) passes every check', () => {
    const r = pre(diaPseudoProbe)
    expect(r.notChecked).toBeNull()
    expect(r.checks).toEqual([])
  })

  it('a missing index is a warning too', () => {
    const absent = orbitrapProbe.replace('{"record":"index","state":"stale"}', '{"record":"index","state":"absent"}')
    expect(absent).not.toBe(orbitrapProbe) // guard
    const r = pre(absent)
    expect(ids(r.checks)).toEqual(['warn:stale-index'])
    expect(r.checks[0].title).toBe('The mzML file has no index')
  })

  it('an LTQ FT Ultra whose probe names no MS2 analyser gets no ion-trap red flag at ppm', () => {
    const ft = iontrapProbe.replace('"name":"LTQ Orbitrap XL"', '"name":"LTQ FT Ultra"').replace(/"ms2_analyzer":"[^"]*"/, '"ms2_analyzer":null')
    expect(ft).toContain('"name":"LTQ FT Ultra"') // guard
    const r = pre(ft)
    expect(r.detected).toMatchObject({ family: 'hybrid-ion-trap', preset: null })
    expect(ids(r.checks)).not.toContain('flag:iontrap-ppm')
  })

  it('raw DIA is a block with the DIAspeXtract command; pseudo-DDA passes', () => {
    const r = pre(diaRawProbe)
    const block = r.checks.find((c) => c.id === 'raw-dia')!
    expect(block.level).toBe('block')
    expect(block.title).toMatch(/Raw DIA/)
    expect(block.detail).toContain('DIAspeXtract')
    expect(block.command).toEqual([
      'DIAspeXtract',
      '-in',
      '/data/PXD006096/100815_MM_ABPP_H1993_DMSO_DIA1_new.mzML',
      '-out',
      '/data/PXD006096/100815_MM_ABPP_H1993_DMSO_DIA1_new.pseudo.mzML'
    ])
    expect(pre(diaPseudoProbe).checks).toEqual([])
  })

  it('no MS2 is a block; profile MS2 a red flag; a FASTA without decoys a warning', () => {
    expect(ids(pre(noMs2Probe).checks)).toEqual(['block:no-ms2'])
    expect(ids(pre(profileProbe).checks)).toEqual(['flag:profile'])
    expect(ids(pre(fastaProbe).checks)).toEqual(['warn:stale-index', 'warn:fasta-decoys'])
  })

  it('profile MS2: mzML and MGF recommend centroiding first (never the removed -pick_profile auto), and mzPeak (centroided by FASTag) is not flagged', () => {
    expect(profileProbe).toContain('"file_format":"mzML"') // guard
    expect(pre(profileProbe).checks[0].detail).toContain('centroid them first')
    expect(pre(profileProbe).checks[0].detail).not.toContain('-pick_profile')
    const mgf = pre(profileProbe.replace('"file_format":"mzML"', '"file_format":"MGF"')).checks
    expect(ids(mgf)).toEqual(['flag:profile'])
    expect(mgf[0].detail).toContain('Centroid them first')
    expect(mgf[0].detail).not.toContain('-pick_profile')
    expect(pre(profileProbe.replace('"file_format":"mzML"', '"file_format":"mzPeak"')).checks).toEqual([])
  })

  it('species with a Da tolerance is a red flag from the settings, probe or not', () => {
    const values = { ...da, species_out: 'auto' }
    expect(ids(pre(orbitrapProbe, values).checks)).toEqual(['flag:da-species', 'warn:stale-index'])
    const none = preStartChecks({ input: '/d/a.mzML', values, supported: false, probe: null })
    expect(ids(none.checks)).toEqual(['flag:da-species'])
  })

  // A fresh install has the taxonomy dumps but not the k-mer index (a
  // separate release asset): a run with the species report would stop with
  // exit 6, "-species: no taxdb". Blocked before the run, with the how-to.
  it('the species report without its taxonomy index blocks the run and says where the index goes', () => {
    const dir = 'C:\\Program Files\\FASTag\\resources\\fastag\\share\\FASTag\\taxonomy'
    const missing = { index: null, dir, expected: `${dir}\\tax_k7.taxdb`, fromEnv: false }
    const values = { ...ppm, species_out: 'auto' }
    const r = preStartChecks({ input: '/d/a.mzML', values, supported: false, probe: null, taxonomy: missing })
    expect(ids(r.checks)).toEqual(['block:no-taxdb'])
    const c = r.checks[0]
    expect(c.title).toBe('The species report needs the taxonomy index')
    expect(c.detail).toContain(`not found at ${dir}\\tax_k7.taxdb`)
    expect(c.detail).toContain(TAXONOMY_ASSET)
    expect(c.detail).toContain(`copy tax_k7.taxdb from its share-FASTag-taxonomy folder into ${dir} (writing there needs an administrator) and press Check again`)
    expect(c.detail).toContain('FASTAG_TAXONOMY_DIR')
    expect(c.detail).toContain('FASTag would stop before tagging') // round 15: no CLI text on screen
    expect(c.fix).toEqual({ label: 'Run without the species report', params: { species_out: '' } })
    expect(c.faq).toBe('faq-species-reference')
    // Found, unknown yet, or the species report off: nothing.
    const found = { ...missing, index: missing.expected }
    expect(noTaxdbCheck(values, found)).toBeNull()
    expect(noTaxdbCheck(values, undefined)).toBeNull()
    expect(noTaxdbCheck({ ...values, species_out: '' }, missing)).toBeNull()
    // Before the probe and with a probe: the same block.
    expect(ids(pre(orbitrapProbe, values).checks)).not.toContain('block:no-taxdb')
    const probed = preStartChecks({ input: '/d/a.mzML', values, supported: true, probe: parseProbe(orbitrapProbe), taxonomy: missing })
    expect(ids(probed.checks)[0]).toBe('block:no-taxdb')
  })

  it('a -taxdb of its own that does not exist, and no taxonomy folder at all, are named as such', () => {
    const values = { ...ppm, species_out: 'auto', taxdb: '/refs/my.taxdb' }
    const c = noTaxdbCheck(values, { index: null, dir: '/refs', expected: '/refs/my.taxdb', fromEnv: false })!
    expect(c.detail).toContain('not found at /refs/my.taxdb')
    expect(c.detail).toContain('Point the taxonomy index field at an existing tax_k7.taxdb')
    expect(c.detail).not.toContain(TAXONOMY_ASSET)
    const none = noTaxdbCheck({ ...ppm, species_out: 'auto' }, { index: null, dir: null, expected: null, fromEnv: false })!
    expect(none.detail).toContain('not found beside FASTag (there is no taxonomy folder)')
    expect(none.detail).toContain('into a folder of your choice')
    const env = noTaxdbCheck({ ...ppm, species_out: 'auto' }, { index: null, dir: 'D:\\tax', expected: 'D:\\tax\\tax_k7.taxdb', fromEnv: true })!
    expect(env.detail).toContain('into D:\\tax (the folder FASTAG_TAXONOMY_DIR names) and press Check again')
  })

  it('without -probe_input nothing is checked from the file and nothing is guessed', () => {
    const r = preStartChecks({ input: '/d/a.mzML', values: ppm, supported: false, probe: null })
    expect(r).toEqual({ checks: [], detected: null, notChecked: NOT_CHECKED_NO_PROBE, pending: false })
  })

  it('a probe in flight is pending; a newer, cut or failed probe is "not checked"', () => {
    expect(preStartChecks({ input: '/d/a.mzML', values: ppm, supported: true, probe: null }).pending).toBe(true)
    expect(pre(newerProbe).notChecked).toMatch(/format 2, newer/)
    expect(pre(truncatedProbe).notChecked).toMatch(/incomplete/)
    expect(pre(truncatedProbe).checks).toEqual([])
    // A probe that exits as a run on an unreadable file would (A-4 of the
    // 1.16.5 UI test): a block, since the run would stop the same way.
    const failed = preStartChecks({ input: '/d/a.mzML', values: ppm, supported: true, probe: null, probeError: 'exit code 3' })
    expect(failed.notChecked).toBeNull()
    // A red flag with Run anyway (the issue review), not a block.
    expect(failed.checks.map((c) => `${c.level}:${c.id}`)).toEqual(['flag:unreadable-input'])
    // Exit 5 (CANNOT_WRITE_OUTPUT_FILE: the probe's own stdout) says
    // nothing of the file: "not checked", nothing held (Dave's report).
    const five = preStartChecks({ input: '/d/a.mzML', values: ppm, supported: true, probe: null, probeError: 'exit code 5: -probe_input: cannot write to stdout.' })
    expect(five.checks).toEqual([])
    expect(five.notChecked).toBe('Not checked before the run: the input check failed (exit code 5: -probe_input: cannot write to stdout.).')
    const timedOut = preStartChecks({ input: '/d/a.mzML', values: ppm, supported: true, probe: null, probeError: 'timed out' })
    expect(timedOut.notChecked).toMatch(/input check failed \(timed out\)/)
  })

  it('pseudoPath follows FASTag: the extension is cut only inside the file name', () => {
    expect(pseudoPath('/d/run.mzML')).toBe('/d/run.pseudo.mzML')
    expect(pseudoPath('/d.v2/run')).toBe('/d.v2/run.pseudo.mzML')
    expect(pseudoPath('C:\\d\\run.mzML')).toBe('C:\\d\\run.pseudo.mzML')
  })
})

// The real stderr of FASTag 1.23.2's -probe_input refusals (the fixtures'
// README), read as the app reads them: the exit code, and the reason
// inspect.rs failure_reason takes (never TOPP's timing line), as
// preRun.ts whyFailed joins them.
const REFUSALS = import.meta.glob('../fixtures/probe/stderr-1.23.2/*.{stderr,rc}', { query: '?raw', import: 'default', eager: true }) as Record<string, string>
const refusal = (name: string): string => {
  const at = (ext: string): string => REFUSALS[`../fixtures/probe/stderr-1.23.2/${name}.${ext}`]
  return `exit code ${at('rc').trim()}: ${failureReason(at('stderr'))}`
}
const checkOf = (input: string, probeError: string | null, probe: string | null = null) =>
  preStartChecks({ input, values: ppm, supported: true, probe: probe == null ? null : parseProbe(probe), probeError })

// D. Tabb, 2026-12-16: a Mass-shift survey on a target-decoy FASTA placed
// tags on decoys, and the decoys raised the derived floor; nothing said so
// before the run.
describe('the database tags are placed on', () => {
  it('derives the floor as the CLI does (Recon index lines of the 1.23.2 build)', () => {
    // human+mouse+yeast+ecoli with reversed decoys: 51,070,368 residues, "min tag length 8 (derived)";
    // that twice: 102,140,736 residues, 9.
    expect(derivedFloor(51_070_368)).toBe(8)
    expect(derivedFloor(102_140_736)).toBe(9)
    expect(derivedFloor(25_535_184)).toBe(8)
    expect(derivedFloor(54_500_000)).toBe(8)
    expect(derivedFloor(54_600_000)).toBe(9)
    // The CLI's next step (FASTag.cpp: "9 up to 801.3 M, 10 above").
    expect(derivedFloor(801_000_000)).toBe(9)
    expect(derivedFloor(801_400_000)).toBe(10)
    expect(derivedFloor(0)).toBe(1)
  })

  const ms = { recon_out: 'recon.tsv', recon_fasta: '/db/td.fasta', recon_min_length: '0' }
  it('is -recon_fasta, else -fasta, for the mass shifts; none for a shipped proteome, a .gz or a hand-off', () => {
    expect(placementDb(ms)).toBe('/db/td.fasta')
    expect(placementDb({ ...ms, recon_fasta: '', fasta: '/db/t.fa' })).toBe('/db/t.fa')
    expect(placementDb({ ...ms, recon_fasta: 'human' })).toBe('')
    expect(placementDb({ ...ms, recon_fasta: '/db/td.fasta.gz' })).toBe('')
    expect(placementDb({ ...ms, shortlist_out: 'sl.tsv' })).toBe('')
    expect(placementDb({ recon_fasta: '/db/td.fasta' })).toBe('')
  })

  it('warns of decoys placed like targets, and of a floor above 8; never blocks', () => {
    const big = { entries: 192652, residues: 102_140_736, decoys: 96326, decoyResidues: 51_070_368, affix: 'rev_' }
    const c = placementDbChecks(ms, '/db/td.fasta', big)
    expect(c.map((x) => [x.id, x.level])).toEqual([['recon-decoys', 'warn'], ['recon-floor', 'warn']])
    expect(c[0].detail).toBe(
      'td.fasta holds 96,326 decoy entries (prefix rev_): tags are placed on them as on targets, in the mass shifts and the reports built on the placements. Derived from the database size, the shortest placed tag is 9 residues with the decoys and 8 without them. Give a target-only FASTA to place on targets alone.'
    )
    expect(c[1].title).toBe('A large database: tags place from 9 residues')
    expect(c[1].detail).toMatch(/^td\.fasta holds 102,140,736 residues, so the shortest placed tag is derived as 9 residues \(8 up to 54\.5 million residues, 9 up to 801 million, 10 above\)/)
    // A floor set by hand: no floor warning; the decoy one says what the run places from.
    const set = placementDbChecks({ ...ms, recon_min_length: '7' }, '/db/td.fasta', big)
    expect(set.map((x) => x.id)).toEqual(['recon-decoys'])
    expect(set[0].detail).toContain('9 residues with the decoys and 8 without them; this run places from 7 (')
    // A small target-decoy database: the floor is the same either way.
    const td = placementDbChecks(ms, '/db/td.fasta', { entries: 96326, residues: 51_070_368, decoys: 48163, decoyResidues: 25_535_184, affix: '_rev' })
    expect(td.map((x) => x.id)).toEqual(['recon-decoys'])
    expect(td[0].detail).toContain('(suffix _rev)')
    expect(td[0].detail).toContain('the shortest placed tag is 8 residues, with or without them.')
    // No decoys, a small database: nothing to say.
    expect(placementDbChecks(ms, '/db/t.fasta', { entries: 4, residues: 1000, decoys: 0, decoyResidues: 0, affix: null })).toEqual([])
  })
})

// The DIAspeXtract download page the app opens is the one URL besides
// NCBI's that the opener allows (D. Tabb, 2026-12-16).
describe('DIAspeXtract download page', () => {
  it('is allowed by the app capability, exactly', () => {
    const opener = capabilities.permissions.find((p) => typeof p === 'object' && p.identifier === 'opener:allow-open-url') as { allow: { url: string }[] }
    expect(opener.allow.map((a) => a.url)).toContain(DIASPEXTRACT_RELEASES)
  })
})

describe('vendor, compressed and broken inputs (Dave Tabb, 2026-12-16)', () => {
  it('a gzip-compressed MGF has no activation metadata, as an MGF', () => {
    expect(noActivationMeta('/d/a.mgf.gz')).toBe(true)
    expect(noActivationMeta('/d/a.mzML.gz')).toBe(false)
    expect(electronReadAsBy('auto', '/d/a.MGF.GZ')).toBe(true)
  })

  it('the reason is FASTag\'s, never the timing line', () => {
    expect(refusal('raw')).toBe('exit code 6: -probe_input does not read Thermo .raw files yet; tag the run directly with -in, or convert it to mzML first.')
    for (const n of ['raw', 'bruker_d', 'mzml_gz', 'mgf_gz', 'mzml_bz2', 'corrupt_mzml', 'missing']) expect(refusal(n)).not.toMatch(/took|Peak Memory/)
  })

  it('a .raw or .d the 1.23 probe refused is "not checked", with no red flag and nothing held', () => {
    for (const [input, name] of [['/d/run01.raw', 'raw'], ['/d/run01.RAW', 'raw'], ['/d/run01.d', 'bruker_d'], ['/d/run01.d.zip', 'bruker_d']]) {
      const r = checkOf(input, refusal(name))
      expect(r.checks).toEqual([])
      expect(r.pending).toBe(false)
      expect(r.notChecked).toBe(NOT_CHECKED_VENDOR)
    }
    expect(NOT_CHECKED_VENDOR).toBe(
      'Not checked before the run: the input check does not read Thermo .raw / timsTOF files yet; the run reads them and the checks come from its reports afterwards.'
    )
  })

  it('1.24: a vendor input the probe calls not_probed (exit 0) is "not checked" too', () => {
    const notProbed = (input: string) =>
      `{"record":"probe","format":1,"version":"1.24.0","input":"${input}","status":"not_probed","reason":"-probe_input does not read Thermo .raw files yet; the run reads them."}\n{"record":"end"}\n`
    const raw = checkOf('/d/run01.raw', null, notProbed('/d/run01.raw'))
    expect(raw).toEqual({ checks: [], detected: null, notChecked: NOT_CHECKED_VENDOR, pending: false })
    // A record without "end", or the status on a record of its own: the same.
    expect(checkOf('/d/run01.d', null, '{"record":"not_probed","status":"not_probed","reason":"timsTOF"}\n').notChecked).toBe(NOT_CHECKED_VENDOR)
    expect(parseProbe(notProbed('/d/run01.raw'))).toMatchObject({ status: 'not_probed', notProbed: '-probe_input does not read Thermo .raw files yet; the run reads them.' })
    // Another file the probe did not read: its reason.
    expect(checkOf('/d/run01.mzML.gz', null, '{"record":"probe","format":1,"status":"not_probed","reason":"compressed input is read in the run only"}\n{"record":"end"}\n').notChecked).toBe(
      "Not checked before the run: the input check did not read this file (compressed input is read in the run only); the checks come from the run's reports afterwards."
    )
  })

  it('a build that cannot read the vendor input keeps a red flag, with its reason', () => {
    const r = checkOf('/d/run01.raw', 'exit code 6: this build cannot read Thermo .raw files: it has no Thermo reader. Convert the run to mzML first.')
    expect(ids(r.checks)).toEqual(['flag:vendor-unreadable'])
    expect(r.checks[0].title).toBe('This FASTag cannot read this file')
    expect(r.checks[0].detail).toMatch(/^The input check says: this build cannot read Thermo \.raw files: it has no Thermo reader\. Convert the run to mzML first\. A run with this FASTag stops with the same error\./)
    expect(r.checks[0].detail).toContain('every download but the Linux AppImage reads Thermo .raw')
    expect(r.notChecked).toBeNull()
    // With FASTag's prefix too.
    expect(ids(checkOf('/d/run01.raw', 'exit code 6: -probe_input: this build cannot read Thermo .raw files.').checks)).toEqual(['flag:vendor-unreadable'])
  })

  // The real output of the 1.24 command line (#386; fixtures/probe/cli-1.24):
  // the app and the CLI agree on not_probed, "this build cannot read" and the
  // .gz probe that stops early.
  it('1.24 CLI: a .raw it reads is "Not checked before the run", nothing held', () => {
    expect(parseProbe(cli124Raw)).toMatchObject({ status: 'not_probed', fileFormat: 'Thermo RAW' })
    expect(checkOf('/d/run01.raw', null, cli124Raw)).toEqual({ checks: [], detected: null, notChecked: NOT_CHECKED_VENDOR, pending: false })
  })

  it('1.24 CLI: a Thermo reader without its .NET runtime is a red flag with the CLI\'s message', () => {
    const why = `exit code ${cli124RawNoDotnetRc.trim()}: ${failureReason(cli124RawNoDotnet)}`
    expect(why).toMatch(/^exit code 6: this build cannot read Thermo \.raw files: no \.NET 8 \(or newer\) runtime was found/)
    const r = checkOf('/d/run01.raw', why)
    expect(ids(r.checks)).toEqual(['flag:vendor-unreadable'])
    expect(r.notChecked).toBeNull()
    expect(r.checks[0].detail).toMatch(/^The input check says: this build cannot read Thermo \.raw files: no \.NET 8/)
    expect(r.checks[0].detail).toContain('A run with this FASTag stops with the same error. Every FASTag download but the Linux AppImage carries the Thermo reader\'s files and a .NET runtime, so reinstalling FASTag restores them.')
    // The managed files message gets the same advice.
    const managed = checkOf('/d/run01.raw', "exit code 6: this build cannot read Thermo .raw files: the Thermo reader's managed files (ThermoWrapperManaged.dll and its runtimeconfig.json) are missing (looked in /x and OPENMS_THERMO_MANAGED_DIR).")
    expect(managed.checks[0].detail).toContain('reinstalling FASTag restores them')
  })

  it('1.24 CLI: a .mzML.gz probe is used as the plain file\'s; one that stopped early has no counts and holds nothing', () => {
    const gz = parseProbe(cli124MzmlGz)
    expect(gz).toMatchObject({ status: 'ok', fileFormat: 'mzML', spectra: { ms1: 0, ms2: 139 }, index: { state: 'ok' } })
    const full = checkOf('/d/ecoli_ms2_small.mzML.gz', null, cli124MzmlGz)
    expect(full.notChecked).toBeNull()
    expect(ids(full.checks).filter((c) => c.startsWith('block:'))).toEqual([])
    const cut = parseProbe(cli124MgfGzCut)
    expect(cut).toMatchObject({ status: 'ok', fileFormat: 'MGF', spectra: { ms1: null, ms2: null, probed: 1 } })
    // index "not_applicable" for MGF; an unknown state such as not_checked is dropped.
    expect(parseProbe(cli124MzmlGz.replace('"state":"ok"', '"state":"not_checked"')).index).toBeUndefined()
    const r = checkOf('/d/ecoli_ms2_small.mgf.gz', null, cli124MgfGzCut)
    expect(r.notChecked).toBeNull()
    expect(ids(r.checks)).not.toContain('block:no-ms2')
  })

  it('compressed, corrupt or missing spectra stay a red flag that names FASTag\'s reason', () => {
    for (const [input, name, why] of [
      ['/d/run01.mzML.gz', 'mzml_gz', "Input 'run01.mzML.gz' is compressed"],
      ['/d/run01.mgf.gz', 'mgf_gz', "Input 'run01.mgf.gz' is compressed"],
      ['/d/run01.mzML.bz2', 'mzml_bz2', "Input 'run01.mzML.bz2' is compressed"],
      ['/d/run01.mzML', 'corrupt_mzml', "Couldn't find end of Start Tag cv("],
      ['/data/gone.mzML', 'missing', 'Error: File not found']
    ]) {
      const r = checkOf(input, refusal(name))
      expect(ids(r.checks)).toEqual(['flag:unreadable-input'])
      expect(r.checks[0].detail).toContain(why)
      expect(r.checks[0].detail).not.toMatch(/took|Peak Memory/)
    }
  })
})

describe('postRunChecks (from the reports and the log of a real 1.12 run)', () => {
  const rep = (t: string, p: string) => parseReport(t, p)

  it('the ion-trap fixture at 20 ppm: the Da red flag and the re-run offer', () => {
    const r = postRunChecks({ reports: [rep(it20Digest, '/d/a.digest.tsv'), rep(it20Label, '/d/a.label.tsv')], notes: notes(it20Err) })
    const flag = r.checks.find((c) => c.id === 'iontrap-ppm')!
    expect(flag.level).toBe('flag')
    expect(flag.fix).toEqual({ label: 'Re-run with 0.5 Da', instrument: 'iontrap-cid', rerun: true })
    expect(flag.detail).toContain('LTQ Orbitrap XL')
    expect(flag.detail).toContain('0.600 Th')
    expect(flag.source).toBe("the digest report and FASTag's log")
    expect(r.detected).toMatchObject({ text: 'LTQ Orbitrap XL', family: 'hybrid-ion-trap', preset: 'iontrap-cid', source: 'the digest report' })
    expect(ids(r.checks)).toEqual(['flag:iontrap-ppm', 'warn:electron'])
  })

  it('from the meta rows alone: an ion trap at ppm is flagged, a hybrid is not', () => {
    const ionTrapOnly = it20Digest.replace('meta\tinstrument\tLTQ Orbitrap XL', 'meta\tinstrument\tLTQ XL')
    expect(ids(postRunChecks({ reports: [rep(ionTrapOnly, '/d/a.digest.tsv')], notes: [] }).checks)).toEqual(['flag:iontrap-ppm'])
    expect(postRunChecks({ reports: [rep(it20Digest, '/d/a.digest.tsv')], notes: [] }).checks).toEqual([])
  })

  it('an LTQ FT Ultra (linear trap + FT-ICR) at ppm: no red flag from the meta rows alone, one with the low-resolution warning', () => {
    const ft = it20Digest.replace('meta\tinstrument\tLTQ Orbitrap XL', 'meta\tinstrument\tLTQ FT Ultra')
    expect(ft).not.toBe(it20Digest) // guard
    const alone = postRunChecks({ reports: [rep(ft, '/d/a.digest.tsv')], notes: [] })
    expect(alone.checks).toEqual([])
    expect(alone.detected).toMatchObject({ text: 'LTQ FT Ultra', family: 'hybrid-ion-trap', preset: null })
    const withLog = postRunChecks({ reports: [rep(ft, '/d/a.digest.tsv')], notes: notes(it20Err) })
    expect(ids(withLog.checks)).toEqual(['flag:iontrap-ppm', 'warn:electron'])
    expect(withLog.checks[0].detail).not.toContain('an ion trap.')
  })

  it('the same file at 0.3 Da, and an Orbitrap HCD run: no flag', () => {
    expect(ids(postRunChecks({ reports: [rep(it03Digest, '/d/a.digest.tsv')], notes: notes(it03Err) }).checks)).toEqual(['warn:electron'])
    const orbi = postRunChecks({ reports: [rep(orbiDigest, '/d/b.digest.tsv')], notes: notes(orbiErr) })
    expect(orbi.checks).toEqual([])
    expect(orbi.detected).toMatchObject({ family: 'orbitrap', preset: 'orbitrap-hcd' })
  })

  it('no reports: nothing detected', () => {
    expect(postRunChecks({ reports: [], notes: [] })).toEqual({ checks: [], detected: null })
  })

  it('no reports, but the log names low-resolution MS2: red flag with the re-run', () => {
    const r = postRunChecks({ reports: [], notes: notes(it20Err) })
    expect(ids(r.checks)).toContain('flag:iontrap-ppm')
    expect(r.checks[0].title).toBe('The fragment tolerance is too narrow; the MS2 look like ion trap')
    expect(r.checks[0].fix).toMatchObject({ instrument: 'iontrap-cid', rerun: true })
  })
})

describe('refusalOf (FASTag 1.12 exit 11)', () => {
  it('reads the real raw-DIA refusal with the DIAspeXtract command FASTag proposes', () => {
    expect(Number(diaRc.trim())).toBe(11)
    const r = refusalOf(notes(diaErr, diaOut), 11)!
    const input = '/scratch/kohlbach/gate-in-1.12/PXD006096/100815_MM_ABPP_H1993_DMSO_DIA1_new.mzML'
    expect(r).toMatchObject({ kind: 'raw_dia', input, windows: 126, medianWidth: 8 })
    expect(r.command).toEqual(['DIAspeXtract', '-in', input, '-out', input.replace(/\.mzML$/, '.pseudo.mzML')])
    expect(r.message).toMatch(/is raw DIA: .*DIAspeXtract/)
  })

  it('the sentinel alone decides; without it, exit 11 and the message do', () => {
    expect(refusalOf(['FASTAG_REFUSED reason=raw_dia windows=10 median_width=25'], 1)).toMatchObject({ windows: 10, command: null })
    const msg = notes(diaErr).filter((l) => !l.startsWith('FASTAG_REFUSED'))
    expect(refusalOf(msg, 11)?.command?.[0]).toBe('DIAspeXtract')
    expect(refusalOf(msg, 1)).toBeNull()
    expect(refusalOf(['FASTAG_REFUSED reason=other'], 11)).toBeNull()
    expect(refusalOf(notes(it20Err), 0)).toBeNull()
  })
})

// test/fixtures/Ecoli_MS2_small.mzML (LTQ Orbitrap XL, ion-trap CID MS2,
// no two peaks closer than 0.600 Th): the real FASTag 1.15.0 probe and run
// (fixtures/cli-1.15/README.md). Its one instrument configuration names the
// orbitrap and no MS2 references it, so the probe's analyser is the run's
// default, which says nothing of where the MS2 were read.
describe('Ecoli_MS2_small.mzML: the checks before and after the run agree', () => {
  const rep = (t: string, p: string) => parseReport(t, p)

  it('before the run: no preset is detected, and 20 ppm is questioned, not recommended', () => {
    const r = pre(ecoliProbe)
    expect(r.notChecked).toBeNull()
    expect(r.detected).toMatchObject({ family: 'hybrid-ion-trap', preset: null, text: 'LTQ Orbitrap XL', source: 'the input check' })
    expect(ids(r.checks)).toEqual(['warn:hybrid-ppm'])
    const w = r.checks[0]
    expect(w.detail).toContain('do not say which')
    expect(w.detail).toContain('names the orbitrap, but no MS2 spectrum references it')
    expect(w.fix).toEqual({ label: 'Use Ion trap CID 0.5 Da', instrument: 'iontrap-cid' })
    // Nothing anywhere proposes the Orbitrap preset.
    expect(JSON.stringify(r)).not.toContain('orbitrap-hcd')
  })

  // FASTag 1.16.4's probe also counts the MS2 filter strings (ITMS / FTMS).
  // The real probe of the file the installed-app specs run (e2e-tauri,
  // E2E_MZML): its ITMS MS2 are tagged at 0.5 Da by analyser (unless
  // -uniform_tolerance, off by default), so 20 ppm only warns and Run is not held.
  it('1.16.4 probe: ITMS filter strings make it ion trap; tagged at 0.5 Da by analyzer, so a warning, not a red flag', () => {
    const r = pre(ecoliProbe1164)
    expect(r.detected).toMatchObject({ family: 'ion-trap', preset: 'iontrap-cid', text: 'LTQ Orbitrap XL' })
    expect(ids(r.checks)).toEqual(['warn:iontrap-ppm-tagged'])
    expect(r.checks[0].detail).toContain('The filter strings of 139 probed MS2 of LTQ Orbitrap XL say ITMS')
    expect(r.checks[0].detail).toContain('FASTag tags them at 0.5 Da')
    expect(r.checks[0].fix).toEqual({ label: 'Use Ion trap CID 0.5 Da', instrument: 'iontrap-cid' })
    expect(r.checks.some((c) => c.level === 'flag' || c.level === 'block')).toBe(false)
    expect(pre(ecoliProbe1164, { ...ppm, fragment_tolerance_itms: '0.6' }).checks[0].title).toBe(
      'Ion-trap MS2 with a 20 ppm tolerance: tagged at 0.6 Da'
    )
  })

  it('1.16.4 probe, one tolerance for every analyser: every MS2 at 20 ppm, the red flag', () => {
    const r = pre(ecoliProbe1164, { ...ppm, uniform_tolerance: true })
    expect(ids(r.checks)).toEqual(['flag:iontrap-ppm'])
    expect(r.checks[0].detail).toContain('the filter strings of 139 probed MS2 say ITMS')
  })

  it('1.16.4 probe of the MGF twin (no filter strings, no instrument): nothing to question', () => {
    const r = pre(ecoliMgfProbe1164)
    expect(r.detected?.family).toBe('unknown')
    expect(r.checks).toEqual([])
  })

  it('1.16.4 probe of the FTMS twin: no ion-trap warning at 20 ppm, the Orbitrap preset is detected', () => {
    const r = pre(ecoliFtmsProbe1164)
    expect(r.detected).toMatchObject({ family: 'orbitrap', preset: 'orbitrap-hcd', text: 'LTQ Orbitrap XL' })
    expect(r.checks).toEqual([])
  })

  it('before the run at 0.3 Da: nothing to question', () => {
    const r = pre(ecoliProbe, da)
    expect(r.checks).toEqual([])
    expect(r.detected?.preset).toBeNull()
  })

  it('after a 20 ppm run: the red flag, from the digest report and the peak-spacing line of the log', () => {
    const r = postRunChecks({ reports: [rep(ecoliDigest, '/d/e.digest.tsv')], notes: notes(ecoliErr) })
    expect(ids(r.checks)).toEqual(['flag:iontrap-ppm'])
    expect(r.checks[0].detail).toContain('closer than 0.600 Th')
    expect(r.checks[0].fix).toEqual({ label: 'Re-run with 0.5 Da', instrument: 'iontrap-cid', rerun: true })
    expect(r.detected).toMatchObject({ family: 'hybrid-ion-trap', preset: 'iontrap-cid' })
  })

  // 1.21 (cli-review PROPOSAL 7): the CLI's no-effect warnings are a check after the run.
  it('an option the run gave but FASTag did not read is said after the run', () => {
    const line = '-glyco_min_fraction is only read for -glyco_out; it is ignored here.'
    expect(NOTE_LINE.test(line)).toBe(true)
    const r = postRunChecks({ reports: [], notes: [line] })
    expect(ids(r.checks)).toEqual(['warn:ignored-options'])
    expect(r.checks[0].title).toBe('A setting had no effect')
    expect(r.checks[0].detail).toContain(line)
    expect(postRunChecks({ reports: [], notes: [] }).checks).toEqual([])
  })

  it('after a run with the species report: the re-run leaves it out and says why', () => {
    const r = postRunChecks({ reports: [rep(ecoliDigest, '/d/e.digest.tsv')], notes: notes(ecoliErr), species: true })
    const flag = r.checks[0]
    expect(flag.fix).toEqual({ label: 'Re-run with 0.5 Da, without species', instrument: 'iontrap-cid', params: { species_out: '' }, rerun: true })
    expect(flag.detail).toContain('Species calls are not validated with a tolerance in Da')
    // The re-run's settings raise no species check before it.
    const values = { ...ppm, species_out: 'auto', ...flag.fix!.params, fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da' }
    expect(pre(ecoliProbe, values).checks).toEqual([])
  })
})
