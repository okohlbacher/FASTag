// The real app with the real CLI (doc/TEST-SPEC.md 6.2): every workflow is
// run through Setup as a user runs it, and then
//
//   - every output the run wrote is visible in Results (oracle.mjs: a view
//     or a file row), and every number the views show equals the file
//     (GUI-V-01, GUI-N-*);
//   - the GUI's run equals the CLI's: the argv History recorded, run again
//     on the CLI into another folder, writes byte-identical outputs (after
//     the masking of test/spec/contracts.py; GUI-N-06, CLI-X-06).
//
// tauri-driver + WebKitWebDriver (Linux) or msedgedriver (Windows); run.sh /
// run-windows.ps1 beside this file start them. Native dialogs cannot be
// driven: a spec replaces window.fastag.pickInput with a function that
// returns its path and types database paths into their fields; everything
// else goes through the real invoke, the Rust backend and the CLI.
//
// Environment:
//   FASTAG_APP   the app (Linux: the debug build, its CLI from FASTAG_BIN;
//                Windows: the installed fastag.exe and its bundled CLI)
//   E2E_MZML     test/fixtures/Ecoli_MS2_small.mzML
//   E2E_FASTA    test/fixtures/Ecoli_shortlist.fasta (Mass-shift survey, Database reduction)
//   E2E_REFUSED  test/fixtures/dia_like.mzML (raw DIA, refused)
//   E2E_SPECIES  1 when the CLI has the taxonomy index (Species, Characterize)
//   E2E_OUT      results: visibility-<platform>.json
//   E2E_ONLY     optional regex on the test names
import { test, after } from 'node:test'
import assert from 'node:assert/strict'
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { basename, dirname, isAbsolute, join } from 'node:path'
import { spawnSync } from 'node:child_process'
import { fileURLToPath } from 'node:url'
import { ELEMENT, Session, chooseTask, toStep, until } from '../e2e-tauri/wd.mjs'
import { compareNumbers, expectedViews, KNOWN_GAPS, PROBE } from './oracle.mjs'

const APP = process.env.FASTAG_APP
const OUT = process.env.E2E_OUT || tmpdir()
const MZML = process.env.E2E_MZML
const FASTA = process.env.E2E_FASTA
const SPECIES = process.env.E2E_SPECIES === '1'
const PLATFORM = `${process.platform === 'win32' ? 'windows' : process.platform}-${process.arch}`
const HERE = dirname(fileURLToPath(import.meta.url))
const manifest = JSON.parse(readFileSync(join(HERE, '..', 'src', 'params.generated.json'), 'utf8'))
const TYPE = new Map(manifest.params.map((p) => [p.name, p.type]))
assert.ok(APP && existsSync(APP), `FASTAG_APP (${APP}) is not a file`)
assert.ok(MZML && existsSync(MZML), `E2E_MZML (${MZML}) is not a file`)

const results = { platform: PLATFORM, app: APP, recorded: new Date().toISOString(), tests: [] }
after(() => {
  mkdirSync(OUT, { recursive: true })
  writeFileSync(join(OUT, `visibility-${PLATFORM}.json`), JSON.stringify(results, null, 2) + '\n')
})

/** A node:test test that records its outcome for test/spec/coverage.py. */
function spec(name, opts, fn) {
  test(name, opts, async (t) => {
    const rec = { name, status: 'fail', problems: [] }
    results.tests.push(rec)
    try {
      await fn(rec, t)
      rec.status = rec.skipped ? 'skip' : 'pass'
    } catch (e) {
      rec.problems.push(String(e && e.message ? e.message : e))
      throw e
    }
  })
}

// One app for all specs: launching it per spec costs more than the runs.
let session = null
async function app() {
  if (session) return session
  session = await Session.start(APP)
  await session.waitText(/FASTag ready/, 90000)
  return session
}
after(async () => {
  if (session) await session.end()
})

/** A fresh copy of the spectra in a folder of its own. */
function spectraCopy(src, name = 'run01.mzML') {
  const d = mkdtempSync(join(tmpdir(), 'fastag-vis-'))
  const p = join(d, name)
  copyFileSync(src, p)
  return p
}

/** Set a field of the form (#p-<name>) as typing would: the native setter, then input. */
async function setField(s, name, value) {
  await until(`the field ${name}`, () => s.exec("return !!document.getElementById('p-' + arguments[0])", name), 10000)
  await s.exec(`const i = document.getElementById('p-' + arguments[0]);
    const proto = i instanceof HTMLSelectElement ? HTMLSelectElement.prototype : HTMLInputElement.prototype;
    Object.getOwnPropertyDescriptor(proto, 'value').set.call(i, arguments[1]);
    i.dispatchEvent(new Event(i instanceof HTMLSelectElement ? 'change' : 'input', { bubbles: true }))`, name, value)
}

async function view(s, id) {
  await s.exec(`document.querySelector('nav[aria-label="Views"] button[data-view="' + arguments[0] + '"]')?.click()`, id)
  await until(`the ${id} view`, () => s.exec(`const v = document.querySelector('.view[data-view="' + arguments[0] + '"]'); return !!v && !v.hidden`, id), 10000)
}

const history = (s) =>
  s.execAsync('const done = arguments[arguments.length - 1]; window.fastag.historyList(20).then(done, (e) => done({ error: String(e) }))')

/** The outputs of a recorded run by option (shell/HistoryView.tsx recordOutputs): its output
 *  options, relative ones against its folder, and the reports the CLI names from -out. */
function outputsOf(rec) {
  const abs = (p) => (isAbsolute(p) || !rec.cwd ? p : join(rec.cwd, p))
  const o = {}
  const a = rec.argv
  for (let i = 1; i < a.length; i++) {
    if (!/^-[a-z_]/.test(a[i])) continue
    const n = a[i].slice(1)
    if (TYPE.get(n) === 'output-file' && i + 1 < a.length && !/^-[a-z_]/.test(a[i + 1])) o[n] = abs(a[i + 1])
  }
  const stem = o.out.replace(/\.[^.\\/]+$/, '')
  const on = (n) => a.includes(`-${n}`)
  if (on('species') && !o.species_out) o.species_out = `${stem}.species.tsv`
  if (on('glyco') && !o.glyco_out) o.glyco_out = `${stem}.glyco.tsv`
  if (on('census') && !o.census_out) o.census_out = `${stem}.census.tsv`
  if (on('census') && !o.census_summary_out) o.census_summary_out = `${stem}.census_summary.tsv`
  return o
}

/** Lines of an output as test/spec/contracts.py canon() masks them. */
const MASK = /^(run|qc|census|census_score)\t(threads|threads_used|wall|cpu|elapsed|seconds|time|date|started|finished|host)\b/
const canon = (p) => readFileSync(p, 'utf8').split(/\r?\n/).filter((l) => !MASK.test(l))

/** Run Setup's workflow @p label on a copy of the fixture and wait for its record. */
async function runWorkflow(s, label, { fasta } = {}) {
  await view(s, 'setup')
  await chooseTask(s, label)
  const input = spectraCopy(MZML)
  await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', input)
  await toStep(s, 'Inputs')
  await s.click(await s.button('Choose file…'))
  if (fasta) await setField(s, 'recon_fasta', fasta)
  const before = (await history(s)).map((r) => r.id)
  await toStep(s, 'Outputs & run')
  await until('the run name run01', () => s.exec("const e = document.getElementById('out-name'); return !!e && e.value === 'run01'"), 20000)
  const run = await until('the Run button', () => s.exec("const b = document.querySelector('button[data-run]'); return b && !b.disabled ? b : null"), 20000)
  await s.click(run[ELEMENT] ?? Object.values(run)[0])
  // An overwrite question (a file of an earlier run) is answered yes.
  const rec = await until(
    'the run to end',
    async () => {
      const yes = await s.buttonNow('Overwrite and run').catch(() => null)
      if (yes) await s.click(yes)
      const h = await history(s)
      return Array.isArray(h) ? h.find((r) => !before.includes(r.id) && r.input === input) : null
    },
    600000,
    500
  )
  await until('the Results view', () => s.exec("const v = document.querySelector('.view[data-view=\"results\"]'); return !!v && !v.hidden && !!document.querySelector('[role=tablist][aria-label=\"Results\"]')"), 30000)
  return { input, rec }
}

/** The oracle on the run shown: problems, where each output was found, known gaps. */
async function checkVisible(s, outputs) {
  const problems = []
  const found = {}
  const known = []
  for (const e of expectedViews(outputs)) {
    if (!existsSync(e.path)) {
      problems.push(`${e.param}: the CLI did not write ${e.path}`)
      continue
    }
    const r = await s.execAsync(
      'const done = arguments[arguments.length - 1]; (async function () { ' + PROBE + ' }).apply(null, [arguments[0]]).then(done, (err) => done({ ok: false, why: String(err), seen: {} }))',
      e
    )
    found[e.param] = r.ok ? r.where : null
    if (KNOWN_GAPS[e.param]) {
      if (r.ok) problems.push(`${e.param} is visible now (${r.where}): remove it from KNOWN_GAPS (${KNOWN_GAPS[e.param]})`)
      else known.push(`${e.param}: ${r.why} [${KNOWN_GAPS[e.param]}]`)
      continue
    }
    if (!r.ok) problems.push(`${e.param} (${e.name}) is not visible: ${r.why}`)
    else problems.push(...compareNumbers(e, r.seen || {}))
  }
  return { problems, found, known }
}

/** Run the recorded argv on the CLI into a folder of its own; the outputs must equal the GUI run's. */
function cliRerun(rec, outputs) {
  const dir = mkdtempSync(join(tmpdir(), 'fastag-cli-'))
  const swap = new Map(Object.values(outputs).map((p) => [p, join(dir, basename(p))]))
  const argv = rec.argv.slice(1).map((a) => {
    const full = isAbsolute(a) || !rec.cwd ? a : join(rec.cwd, a)
    return swap.get(full) ?? a
  })
  const env = { ...process.env, OPENBLAS_NUM_THREADS: '1' }
  if (process.platform === 'win32') env.OPENMS_DATA_PATH = join(dirname(rec.argv[0]), '..', 'share', 'OpenMS')
  const r = spawnSync(rec.argv[0], argv, { cwd: rec.cwd || dir, env, encoding: 'utf8', timeout: 600000 })
  const problems = []
  if (r.status !== 0) problems.push(`the CLI re-run exited ${r.status}: ${(r.stderr || '').split('\n').slice(-3).join(' | ')}`)
  for (const [gui, cli] of swap) {
    if (!existsSync(gui)) continue
    if (!existsSync(cli)) {
      problems.push(`the CLI re-run did not write ${basename(cli)}`)
      continue
    }
    if (/\.(mzML|mzpeak|mzid|idXML|mzTab)$/i.test(gui)) continue // carry dates and paths
    const a = canon(gui)
    const b = canon(cli).map((l) => l.split(dir).join(dirname(gui)))
    if (a.length !== b.length || a.some((l, i) => l !== b[i])) {
      const i = a.findIndex((l, k) => l !== b[k])
      problems.push(`${basename(gui)}: the GUI run and the CLI run differ at line ${i + 1}: ${JSON.stringify(a[i]?.slice(0, 120))} vs ${JSON.stringify(b[i]?.slice(0, 120))}`)
    }
  }
  return problems
}

const WORKFLOWS = [
  { id: 'export-tags', label: 'Generate tags' },
  { id: 'run-qc', label: 'Run QC' },
  { id: 'mass-shift', label: 'Mass-shift survey', fasta: true },
  { id: 'species', label: 'Species', species: true },
  { id: 'db-reduction', label: 'Database reduction', fasta: true },
  { id: 'triage', label: 'Identifiability triage' },
  { id: 'characterize', label: 'Characterize a run', species: true }
]

const only = process.env.E2E_ONLY ? new RegExp(process.env.E2E_ONLY) : null

for (const w of WORKFLOWS) {
  const name = `${w.id}: every output visible, numbers equal the files; GUI run equals the CLI run`
  const skip = (only && !only.test(name)) || (w.species && !SPECIES && 'no taxonomy index (E2E_SPECIES)') || (w.fasta && !FASTA && 'no E2E_FASTA')
  spec(name, { timeout: 900000, skip }, async (rec) => {
    const s = await app()
    const { rec: run } = await runWorkflow(s, w.label, { fasta: w.fasta ? FASTA : null })
    assert.equal(run.status, 'ok', `the run ended ${run.status} (exit ${run.exitCode}): ${run.message}`)
    const outputs = outputsOf(run)
    const { problems, found, known } = await checkVisible(s, outputs)
    rec.found = found
    rec.known = known
    rec.argv = run.argv
    problems.push(...cliRerun(run, outputs))
    rec.problems = problems
    assert.deepEqual(problems, [], problems.join('\n'))
  })
}

spec('refused input: raw DIA is blocked or refused with its reason, and writes no tags', { timeout: 300000, skip: (only && !only.test('refused input')) || (!process.env.E2E_REFUSED && 'no E2E_REFUSED') }, async () => {
  const s = await app()
  await view(s, 'setup')
  await chooseTask(s, 'Generate tags')
  const input = spectraCopy(process.env.E2E_REFUSED, 'dia01.mzML')
  await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', input)
  await toStep(s, 'Inputs')
  await s.click(await s.button('Choose file…'))
  await s.waitText(/DIA/, 120000)
  // Whether the check blocks Run or the CLI refuses it (exit 11), no tags appear.
  const run = await s.exec("const b = document.querySelector('button[data-run]'); return b && !b.disabled ? b : null")
  if (run) {
    await toStep(s, 'Outputs & run')
    await s.click(run[ELEMENT] ?? Object.values(run)[0])
    await s.waitText(/refused|DIA|exit 11/i, 120000)
  }
  assert.ok(!existsSync(join(dirname(input), 'dia01.tags.tsv')), 'a refused run wrote a tags table')
})
