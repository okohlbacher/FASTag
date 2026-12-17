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
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, realpathSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { basename, dirname, isAbsolute, join, resolve } from 'node:path'
import { spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { fileURLToPath } from 'node:url'
import { ELEMENT, Session, chooseTask, toStep, until } from '../e2e-tauri/wd.mjs'
import { argvDiff, compareNumbers, expectedViews, KNOWN_GAPS, normalizeArgv, PROBE } from './oracle.mjs'

const APP = process.env.FASTAG_APP
const OUT = process.env.E2E_OUT || tmpdir()
const MZML = process.env.E2E_MZML
const FASTA = process.env.E2E_FASTA
const SPECIES = process.env.E2E_SPECIES === '1'
const PLATFORM = `${process.platform === 'win32' ? 'windows' : process.platform}-${process.arch}`
const HERE = dirname(fileURLToPath(import.meta.url))
const manifest = JSON.parse(readFileSync(join(HERE, '..', 'src', 'params.generated.json'), 'utf8'))
const TYPE = new Map(manifest.params.map((p) => [p.name, p.type]))
// The CLI reference case of each workflow (gui_ref in test/spec/matrix.yaml):
// its argv is what the GUI's run must send (CLI-X-06).
const MATRIX = JSON.parse(readFileSync(join(HERE, '..', '..', 'test', 'spec', 'matrix.json'), 'utf8'))
const REF = Object.fromEntries(MATRIX.cases.filter((c) => c.gui_ref).map((c) => [c.gui_ref, c]))
const REPO = join(HERE, '..', '..')
const fixturePath = (f) => (MATRIX.fixtures[f]?.path ? join(REPO, MATRIX.fixtures[f].path) : f)
const refArgv = (c) => ['-in', fixturePath(c.in), ...(c.bare ? [] : MATRIX.defaults?.args ?? []), ...(c.args ?? [])].map((a) => String(a).replace(/\{fixture:([^}]+)\}/g, (_, f) => fixturePath(f)))
/** An input file by its content (sha256), so a GUI run on the wrong file of the same name differs. */
const contentKey = (p) => {
  try {
    return 'sha256:' + createHash('sha256').update(readFileSync(p)).digest('hex').slice(0, 16)
  } catch {
    return `(unreadable) ${p}`
  }
}
/** A path as the OS names it, for comparing a recorded path with ours. */
const canonPath = (p) => {
  let r = resolve(p)
  try {
    r = realpathSync.native(r)
  } catch {}
  return process.platform === 'win32' ? r.toLowerCase() : r
}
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
    if (TYPE.get(n) === 'output-file' && i + 1 < a.length && !/^-[a-z_]/.test(a[i + 1])) o[n] = a[i + 1] === 'auto' ? 'auto' : abs(a[i + 1])
  }
  const stem = o.out.replace(/\.[^.\\/]+$/, '')
  const on = (n) => a.includes(`-${n}`)
  // 1.21: auto is the path the CLI derives from -out; a census path derives the other (until 1.20 the switches did).
  const derived = { species_out: '.species.tsv', glyco_out: '.glyco.tsv', census_out: '.census.tsv', census_summary_out: '.census_summary.tsv' }
  for (const [n, suffix] of Object.entries(derived)) if (o[n] === 'auto') o[n] = `${stem}${suffix}`
  const census = on('census') || !!o.census_out || !!o.census_summary_out
  if (on('species') && !o.species_out) o.species_out = `${stem}.species.tsv`
  if (on('glyco') && !o.glyco_out) o.glyco_out = `${stem}.glyco.tsv`
  if (census && !o.census_out) o.census_out = `${stem}.census.tsv`
  if (census && !o.census_summary_out) o.census_summary_out = `${stem}.census_summary.tsv`
  return o
}

/** Lines of an output as test/spec/contracts.py canon() masks them. */
const MASK = /^(run|qc|census|census_score)\t(threads|threads_used|wall|cpu|elapsed|seconds|time|date|started|finished|host)\b/
const canon = (p) => readFileSync(p, 'utf8').split(/\r?\n/).filter((l) => !MASK.test(l))

/** Run Setup's workflow @p label on a copy of the fixture and wait for its record. */
/** Choose @p path as the spectra file in Inputs, through the button the step
 *  shows: Choose file… on a fresh session, Change… once a file is chosen. */
async function pickSpectra(s, path) {
  await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', path)
  await toStep(s, 'Inputs')
  const b = await until('the spectra button of Inputs', () => s.exec("return document.querySelector('#step-2 .input-card button, #step-2 .drop-zone button')"), 20000)
  await s.click(b[ELEMENT] ?? Object.values(b)[0])
  await until(`the input ${basename(path)}`, () => s.exec("const e = document.querySelector('#step-2 .input-card .fname'); return !!e && e.textContent === arguments[0]", basename(path)), 20000)
}

async function runWorkflow(s, label, { fasta } = {}) {
  await view(s, 'setup')
  await chooseTask(s, label)
  const input = spectraCopy(MZML)
  await pickSpectra(s, input)
  if (fasta) await setField(s, 'recon_fasta', fasta)
  const before = (await history(s)).map((r) => r.id)
  await toStep(s, 'Outputs & run')
  await until('the run name run01', () => s.exec("const e = document.getElementById('out-name'); return !!e && e.value === 'run01'"), 20000)
  const run = await until('the Run button', () => s.exec("const b = document.querySelector('button[data-run]'); return b && !b.disabled && b.getAttribute('aria-disabled') !== 'true' ? b : null"), 20000)
  await s.click(run[ELEMENT] ?? Object.values(run)[0])
  // An overwrite question (a file of an earlier run) is answered yes.
  const rec = await until(
    'the run to end',
    async () => {
      const yes = await s.buttonNow('Overwrite and run').catch(() => null)
      if (yes) await s.click(yes)
      const h = await history(s)
      return Array.isArray(h) ? h.find((r) => !before.includes(r.id) && canonPath(r.input) === canonPath(input) && r.status !== 'running') : null
    },
    600000,
    500
  )
  await until('the Results view', () => s.exec("const v = document.querySelector('.view[data-view=\"results\"]'); return !!v && !v.hidden && !!document.querySelector('[role=tablist][aria-label=\"Results\"]')"), 30000)
  // The run's landing: after the run ends, the app still reads its outputs
  // and then selects the workflow's tab (useRun.ts showResults: Species,
  // Overview, ...). The oracle opens tabs itself, so it starts once the
  // selected tab has stayed the same for a second (#227; the oracle also
  // re-clicks a tab the app takes away).
  let lastTab = null
  let since = Date.now()
  await until(
    'the landing tab',
    async () => {
      const t = await s.exec("const t = document.querySelector('[role=tablist][aria-label=\"Results\"] [role=tab][aria-selected=\"true\"]'); return t ? t.id : ''")
      if (t !== lastTab) { lastTab = t; since = Date.now(); return false }
      return Date.now() - since >= 1000
    },
    30000,
    200
  )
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
      // Only the documented symptom is the known defect.
      if (r.ok) problems.push(`${e.param} is visible now (${r.where}): remove it from KNOWN_GAPS (${KNOWN_GAPS[e.param]})`)
      else if (!/^no tab shows /.test(r.why ?? '')) problems.push(`${e.param}: ${r.why} (not the known defect's symptom)`)
      else known.push(`${e.param}: ${r.why} [${KNOWN_GAPS[e.param]}]`)
      continue
    }
    if (!r.ok) problems.push(`${e.param} (${e.name}) is not visible: ${r.why}`)
    else problems.push(...compareNumbers(e, r.seen || {}))
  }
  return { problems, found, known }
}

/** A data file as one key: its real path's content hash (the same file, or a copy of the same bytes, gives the same key). */
const fileKeys = new Map()
function fileKey(p) {
  const real = realpathSync(resolve(p))
  if (!fileKeys.has(real)) fileKeys.set(real, createHash('sha256').update(readFileSync(real)).digest('hex'))
  return fileKeys.get(real)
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
    // Identifications by their rows (mzTab PSM/PEP/PRT lines; the MTD header
    // carries dates and paths); mzML, mzPeak, idXML and mzid by existence
    // only (dates, ids and paths in their XML).
    if (/\.mzTab$/i.test(gui)) {
      const rows = (p) => readFileSync(p, 'utf8').split(/\r?\n/).filter((l) => /^(PSM|PEP|PRT|PSH|PEH|PRH)\t/.test(l))
      const a = rows(gui)
      const b = rows(cli)
      if (a.join('\n') !== b.join('\n')) problems.push(`${basename(gui)}: the GUI run and the CLI run identify differently (${a.length} vs ${b.length} rows)`)
      continue
    }
    if (/\.(mzML|mzpeak|mzid|idXML)$/i.test(gui)) continue
    // -params_out (1.21, Q28; the app sets it on every run): the data files a run resolved for an option left empty
    // (taxonomy index and dumps, species-call parameters) are named by their path, which the app and a CLI started
    // alone spell differently for the same file (FASTAG_TAXONOMY_DIR vs <bin>/../share): compared as files (the
    // same real path, else the same bytes); every other line exactly.
    const dataPaths = (p) =>
      /\.params\.ini$/i.test(p)
        ? canon(p).map((l) =>
            l.replace(/(<ITEM name="(?:taxdb|taxonomy_nodes|taxonomy_names|species_call_params)" value=")([^"]+)(")/, (m, pre, v, post) => {
              const path = v.replace(/&amp;/g, '&')
              return existsSync(path) ? `${pre}@file:${fileKey(path)}${post}` : m
            })
          )
        : canon(p)
    const a = dataPaths(gui)
    // Paths of the other folder, also as JSON spells them on Windows (\\).
    const esc = (p) => p.replace(/\\/g, '\\\\')
    const b = dataPaths(cli).map((l) => l.split(dir).join(dirname(gui)).split(esc(dir)).join(esc(dirname(gui))))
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
    // Every file the record lists is one the oracle checks: none goes unseen.
    const listed = new Set(Object.values(outputs).map(canonPath))
    const unlisted = run.outputs.filter((p) => existsSync(p) && !listed.has(canonPath(p)))
    // The GUI's argv equals its workflow's CLI reference case (CLI-X-06).
    const ref = REF[w.id]
    const abs = (p) => (isAbsolute(p) || !run.cwd ? p : join(run.cwd, p))
    const diff = ref
      ? argvDiff(normalizeArgv(run.argv.slice(1), manifest, (p) => contentKey(abs(p))), normalizeArgv(refArgv(ref), manifest, contentKey))
      : [`no gui_ref case for ${w.id} in test/spec/matrix.yaml`]
    const { problems, found, known } = await checkVisible(s, outputs)
    rec.found = found
    rec.known = known
    rec.argv = run.argv
    problems.push(...unlisted.map((p) => `the run wrote ${p}, which no output option of its argv names (the oracle cannot place it)`))
    problems.push(...diff.map((d) => `argv differs from ${ref?.id ?? 'the CLI case'}: ${d}`))
    problems.push(...cliRerun(run, outputs))
    rec.problems = problems
    assert.deepEqual(problems, [], problems.join('\n'))
  })
}

spec('refused input: raw DIA is blocked or refused with its reason, and writes no tags', { timeout: 300000, skip: (only && !only.test('refused input')) || (!process.env.E2E_REFUSED && 'no E2E_REFUSED') }, async (rec) => {
  const s = await app()
  await view(s, 'setup')
  await chooseTask(s, 'Generate tags')
  const input = spectraCopy(process.env.E2E_REFUSED, 'dia01.mzML')
  const before = (await history(s)).map((r) => r.id)
  await pickSpectra(s, input)
  // The probe before the run: a "Blocks the run" check quoting FASTag's
  // classification (as windows.test.mjs asserts), and Run not offered.
  const block = await until('the raw-DIA check', () => s.exec(`const f = document.querySelector('li.check-block[data-check="raw-dia"]'); return f ? f.innerText : ''`), 120000, 300)
  rec.block = block.slice(0, 600)
  assert.match(block, /DIA/, `the raw-DIA check does not say why: ${block}`)
  await toStep(s, 'Outputs & run')
  // The Run state once the checks have settled: the same for 3 s.
  let run = null
  let seen = []
  await until('a settled Run state', async () => {
    run = await s.buttonNow('Run')
    seen.push(!!run)
    seen = seen.slice(-6)
    return seen.length === 6 && seen.every((x) => x === seen[0])
  }, 30000, 500)
  rec.outcome = run ? 'run offered' : 'blocked'
  if (run) {
    // Offered anyway: the run must end refused (exit 11), with no tags.
    await s.click(run)
    const r = await until('the refused run in History', async () => {
      const h = await history(s)
      return Array.isArray(h) ? h.find((x) => !before.includes(x.id) && canonPath(x.input) === canonPath(input) && x.status !== 'running') : null
    }, 240000, 500)
    assert.equal(r.exitCode, 11, `Run was offered for raw DIA and the run exited ${r.exitCode} (${r.status}), not 11`)
  }
  assert.ok(!existsSync(join(dirname(input), 'dia01.tags.tsv')), 'a refused run left a tags table')
})
