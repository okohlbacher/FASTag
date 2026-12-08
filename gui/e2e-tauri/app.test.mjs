// tauri-driver + WebKitWebDriver specs against the real debug app on Linux
// (GUI-DESIGN section 9, layer 4; P1). Limited to what runs inside the
// webview: probe, run, table, cancel, time to first rows on a generated 1M
// file, the IPC message rate of a chatty run, and (P4) a row opened in the
// Spectrum tab. Native dialogs cannot be
// driven, so a spec replaces only window.fastag.pickInput / pickResults with
// a function that returns its path; every other call goes through the real
// invoke, the real Rust backend and the CLI.
//
// Environment (run.sh sets it):
//   FASTAG_APP   the app binary (src-tauri/target/debug/fastag)
//   E2E_CLI      stub: the app runs gui/testing/stub-fastag/FASTag (FASTAG_BIN)
//                real: the app runs its bundled resources/fastag CLI
//   E2E_VERSION  real mode: the version the bundled CLI must report
//   E2E_MZML     real mode: the spectra to run (the public E. coli fixture)
//   E2E_CANCEL_COPIES  real mode: how many times the cancel spec repeats
//                E2E_MZML's spectra, so the run is still going at the Cancel
//                (default 500: 69,500 spectra, about 570 MB, at -threads 1)
//   E2E_BIN_PREFIX  optional: the probe must report a bundled CLI under this
//                path (the tarball smoke: the app found its own resources)
//   E2E_ONLY     optional: run only the specs whose name matches (run.sh)
//   E2E_OUT      a folder for tauri-driver-<mode>.json, the recorded gates
import { test, after } from 'node:test'
import assert from 'node:assert/strict'
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync, createWriteStream } from 'node:fs'
import { tmpdir } from 'node:os'
import { basename, dirname, join } from 'node:path'
import { once } from 'node:events'
import { spawnSync } from 'node:child_process'
import { fileURLToPath } from 'node:url'
import { ELEMENT, Session, toStep, until } from './wd.mjs'
import { repeatMzML } from './mzml.mjs'

const APP = process.env.FASTAG_APP
const MODE = process.env.E2E_CLI === 'real' ? 'real' : 'stub'
const OUT = process.env.E2E_OUT || tmpdir()
const HERE = dirname(fileURLToPath(import.meta.url))
assert.ok(APP && existsSync(APP), `FASTAG_APP (${APP}) is not a file`)

const gates = { mode: MODE, recorded: new Date().toISOString() }
after(() => {
  mkdirSync(OUT, { recursive: true })
  writeFileSync(join(OUT, `tauri-driver-${MODE}.json`), JSON.stringify(gates, null, 2) + '\n')
})

const lines = (p) => readFileSync(p, 'utf8').split('\n').filter((l) => l !== '').length
const tagsOf = (input) => join(dirname(input), basename(input).replace(/\.[^.]+$/, '') + '.tags.tsv')
const count = (s) => Number(s.replace(/,/g, ''))

/** A fresh copy of the spectra in a folder of its own, named @p name. */
function spectra(name) {
  const d = mkdtempSync(join(tmpdir(), 'fastag-wd-'))
  const p = join(d, name)
  if (MODE === 'real') copyFileSync(process.env.E2E_MZML, p)
  else writeFileSync(p, 'spectra (the stub reads nothing)\n')
  return p
}

// The single-instance plugin hands a second launch to the first one over
// D-Bus and exits, so each spec waits until the previous app is gone.
const appAlive = () => spawnSync('pgrep', ['-f', '--', APP]).status === 0

/** Launch the app, wait for the probe, run @p fn, close the app.
 *  @p beforeStart runs once the previous app has exited, before this one starts. */
async function withApp(fn, { beforeStart } = {}) {
  await until('the previous app to exit', () => !appAlive(), 30000, 200)
  if (beforeStart) await beforeStart()
  const s = await Session.start(APP)
  try {
    await s.waitText(/FASTag ready/, 60000)
    return await fn(s)
  } finally {
    await s.end()
    await until('the app to exit', () => !appAlive(), 30000, 200).catch(() => spawnSync('pkill', ['-9', '-f', '--', APP]))
  }
}

/** Choose @p path as the one spectra file in Inputs (step 2), confirming
 *  the selected task first on a fresh launch. */
async function chooseInput(s, path) {
  await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', path)
  await toStep(s, 'Inputs')
  await s.click(await s.button('Choose file…'))
}

/** Go to one of the shell's views (P2a) through the top bar, as a user
 *  does: the other views stay in the DOM but hidden, and their buttons cannot
 *  be clicked. */
async function view(s, id) {
  const nav = await until(`the ${id} view button`, async () => {
    const el = await s.exec(`return document.querySelector('nav[aria-label="Views"] button[data-view="' + arguments[0] + '"]')`, id)
    return el && (el[ELEMENT] ?? Object.values(el)[0])
  })
  await s.click(nav)
  await until(`the ${id} view`, () => s.exec(`const v = document.querySelector('.view[data-view="' + arguments[0] + '"]'); return !!v && !v.hidden`, id), 5000)
}

/** Start the session from FASTag's defaults through Presets › Load FASTag
 *  defaults on step 1 of Setup, as a user does (the app starts on "Export
 *  tags", which additionally enables per-residue confidence). The run
 *  and IPC specs check what a run from the defaults writes and shows, as the
 *  e2e-web smoke spec does with ?start=defaults. React's onChange on a select
 *  listens to the change event, so the value goes through the native setter
 *  and a bubbling change. */
async function fromDefaults(s) {
  await toStep(s, 'Task')
  await until('the Presets menu', () => s.exec("const e = document.getElementById('origin'); return !!e && e.getClientRects().length > 0"))
  // The dispatch returns what it saw (1.21.4 candidate, arm64 .deb: this wait
  // once timed out, cause unknown): the value the setter left, whether a
  // capturing listener on the document saw the change, and the page's
  // timeOrigin (a different one afterwards means the page was reloaded).
  const sent = await s.exec(`const e = document.getElementById('origin')
    const seen = []
    const spy = (ev) => seen.push(ev.target === e ? ev.target.value : 'other:' + (ev.target.id || ev.target.tagName))
    document.addEventListener('change', spy, true)
    const before = e.value
    Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'value').set.call(e, '__defaults')
    const set = e.value
    const dispatched = e.dispatchEvent(new Event('change', { bubbles: true }))
    document.removeEventListener('change', spy, true)
    return { origins: document.querySelectorAll('#origin').length, before, set, dispatched, seen,
      origin: document.querySelector('.origin-name strong')?.textContent ?? null,
      timeOrigin: performance.timeOrigin, readyState: document.readyState }`)
  // Defaults switch per-residue confidence off; the checkbox is in the
  // defaults' layout (the landing task's basic group), so it must be there.
  const isDefaults = "const e = document.querySelector('.origin-name strong'); const c = document.getElementById('p-columns-res_conf'); return !!e && e.textContent === 'FASTag defaults' && !!c && !c.checked"
  try {
    await until('the session to start from FASTag defaults', () => s.exec(isDefaults), 5000)
  } catch (err) {
    let now
    try {
      now = await s.exec(`return { origin: document.querySelector('.origin-name strong')?.textContent ?? null,
        step: document.querySelector('nav[aria-label="Setup steps"] [aria-current="step"]')?.getAttribute('data-step-btn') ?? null,
        resConf: document.getElementById('p-columns-res_conf')?.checked ?? 'absent',
        status: [...document.querySelectorAll('[role=status], [role=alert]')].map((x) => x.textContent.trim()).filter(Boolean).slice(0, 5),
        timeOrigin: performance.timeOrigin, readyState: document.readyState }`)
    } catch (e) {
      now = { error: String(e) }
    }
    try {
      const png = await s.cmd('GET', '/screenshot')
      mkdirSync(OUT, { recursive: true })
      writeFileSync(join(OUT, `fromDefaults-${MODE}-${Date.now()}.png`), Buffer.from(png, 'base64'))
    } catch {
      // The state above is the record; a screenshot is a bonus.
    }
    const reloaded = now.timeOrigin !== undefined && now.timeOrigin !== sent.timeOrigin
    throw new Error(`${err.message}\n  at the dispatch: ${JSON.stringify(sent)}\n  now: ${JSON.stringify(now)}${reloaded ? '\n  the page was reloaded after the dispatch' : ''}`)
  }
}

/** Click Run once Setup holds @p input: Outputs & run names the run after
 *  it (Run name = the input's stem), so Run starts this file, not another. */
async function runOn(s, input) {
  const stem = basename(input).replace(/\.[^.]+$/, '')
  await toStep(s, 'Outputs & run')
  await until(`the run name ${stem}`, () => s.exec("const e = document.getElementById('out-name'); return !!e && e.value === arguments[0]", stem), 20000)
  await s.click(await s.button('Run'))
}

const lastRun = (s) => s.exec("const e = document.getElementById('run-status'); return e ? e.textContent : ''")

test('probe: the app finds its CLI and reads its version', { timeout: 120000 }, () =>
  withApp(async (s) => {
    const info = await s.execAsync(
      'const done = arguments[arguments.length - 1]; window.fastag.probe().then(done, (e) => done({ error: String(e) }))'
    )
    assert.equal(info.ok, true, JSON.stringify(info))
    // Decision 19: the CLI is the app's own version (the stub says the
    // version of gui/package.json, as the app's build does).
    const appVersion = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', 'package.json'), 'utf8')).version
    assert.equal(info.appVersion, appVersion, JSON.stringify(info))
    assert.equal(info.versionMismatch, false, JSON.stringify(info))
    if (MODE === 'stub') assert.equal(info.version, appVersion)
    else assert.equal(info.version, process.env.E2E_VERSION)
    const prefix = process.env.E2E_BIN_PREFIX
    if (prefix) {
      assert.equal(info.source, 'bundled', JSON.stringify(info))
      assert.ok(info.bin.startsWith(prefix), `the app runs ${info.bin}, not a CLI under ${prefix}`)
      gates.bin = info.bin
    }
    gates.webview = await s.exec('return navigator.userAgent')
  }))

test('help: keyboard search opens a CLI entry and Escape restores focus without changing Setup', { timeout: 120000 }, () =>
  withApp(async (s) => {
    await view(s, 'setup')
    await toStep(s, 'Settings')
    const before = await s.exec("return document.getElementById('p-tag_length').value")
    const help = await s.button('Help')
    await s.exec('arguments[0].focus()', { [ELEMENT]: help })
    await s.click(help)
    const search = await until('Help search', () => s.find('//input[@aria-label="Search Help"]'))
    // W3C element send-keys drives WebKit's actual keyboard defaults. A
    // synthetic keydown would miss Enter toggling a newly focused summary.
    // An option the form does not show (species_call moved into Advanced
    // with the workflow Setup): its entry says why.
    await s.cmd('POST', `/element/${search}/value`, { text: 'probe_input\uE007' })
    await until('the expanded probe-input help entry', () => s.exec("return document.getElementById('param-probe_input')?.open === true"))
    assert.match(await s.exec("return document.getElementById('param-probe_input').innerText"), /Not in the settings form: metadata probe for programs/)
    await s.cmd('POST', `/element/${search}/value`, { text: 'no-such-help-entry' })
    await s.waitText(/Nothing in Help matches/)
    await s.cmd('POST', `/element/${search}/value`, { text: '\uE00C' })
    await until('the cleared help query', () => s.exec("return document.querySelector('[aria-label=\"Search Help\"]').value === ''"))
    assert.equal(await s.exec("return !!document.getElementById('help-panel')"), true)
    await s.cmd('POST', `/element/${search}/value`, { text: '\uE00C' })
    await until('Help to close and focus to return', () => s.exec("return !document.getElementById('help-panel') && document.activeElement?.getAttribute('aria-label') === 'Help'"))
    assert.equal(await s.exec("return document.getElementById('p-tag_length').value"), before)
    gates.helpKeyboard = true
  }))

// The wizard's cold start (doc/GUI-SETUP-WIZARD.md): Continue, Choose
// file…, Run, as the app opens; Generate tags writes its tags.
test('cold start: Continue, Choose file…, Run', { timeout: 300000 }, () =>
  withApp(async (s) => {
    await until('step 1 of Setup', () => s.exec("return document.querySelector('nav[aria-label=\"Setup steps\"] [aria-current=\"step\"]')?.getAttribute('data-step-btn') === '1'"), 10000)
    await s.click(await s.button('Continue with Generate tags ›'))
    const input = spectra('run01.mzML')
    await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', input)
    await s.click(await s.button('Choose file…'))
    await s.click(await s.button('Run'))
    await s.waitText(/Showing ([\d,]+) of ([\d,]+)/, 240000)
    assert.ok(existsSync(tagsOf(input)), `${tagsOf(input)} was not written`)
  }))

/** The text of the table's first data row, once it holds data. "Showing N of
 *  M" stays while the rows are replaced: the E-value order arriving after a
 *  file-order page clears the cached pages (ResultsTable's swap), and a row
 *  whose page is on its way is one "…" cell until it is back (read that way
 *  twice, 2026-12-05 and 12-07). A row with data carries aria-selected, the
 *  placeholder does not; its text is read in the same call that finds it. */
const FIRST_DATA_ROW = '.rt-rows > [role=row][aria-rowindex="2"][aria-selected]'
async function firstRow(s, timeoutMs = 20000) {
  const read = `const r = document.querySelector('${FIRST_DATA_ROW}')
    return r ? r.innerText.trim() : ''`
  try {
    return await until('the first row of the table to hold data', () => s.exec(read), timeoutMs)
  } catch (err) {
    const shown = await s
      .exec("const r = document.querySelector('.rt-rows > [role=row]'); const e = document.querySelector('.view[data-view=\"results\"] [role=alert]'); return { row: r ? r.innerText : null, alert: e ? e.textContent : null }")
      .catch((e) => ({ error: String(e) }))
    throw new Error(`${err.message}; the table shows ${JSON.stringify(shown)}`)
  }
}

/** Choose a data row of the table and return its spectrum (the first cell's
 *  title): the row Open in Spectrum opens. Rows are keyed by position, so a
 *  ranked swap between finding a row, reading it and clicking it can change
 *  which row that element shows (or make it a placeholder, whose click does
 *  nothing); a click on the row that is already active takes the choice back.
 *  So: one call reads the active row and the first data row together; with an
 *  active row its spectrum is the answer (the choice is by file row, it
 *  survives a swap); without one, and with no ranking under way, the first
 *  data row is clicked once, and no second click is made until that one has
 *  had time to land (never on an active row). */
async function chooseRow(s, timeoutMs = 20000) {
  const look = `const cell = (r) => r ? r.querySelector('[role=gridcell]')?.getAttribute('title') ?? null : null
    const a = document.querySelector('.rt-rows > .rt-row.active[aria-selected="true"]')
    const f = document.querySelector('${FIRST_DATA_ROW}')
    return { active: cell(a), first: f, firstTitle: cell(f), ranking: !!document.querySelector('.rt-rank'),
      row: (document.querySelector('.rt-rows > [role=row]')?.innerText ?? '').slice(0, 200) }`
  const end = Date.now() + timeoutMs
  let clickedAt = 0
  let last = null
  for (;;) {
    last = await s.exec(look)
    if (last.active) return last.active
    const settled = Date.now() - clickedAt > 5000
    if (settled && !last.ranking && last.first && last.firstTitle) {
      await s.click(last.first[ELEMENT] ?? Object.values(last.first)[0])
      clickedAt = Date.now()
    }
    if (Date.now() > end) {
      throw new Error(`timed out after ${timeoutMs} ms choosing a row of the table: ${JSON.stringify({ ...last, first: !!last.first })}`)
    }
    await new Promise((r) => setTimeout(r, 100))
  }
}

let fullRows = -1
test('run: Choose file, Run, and the table shows what the CLI wrote', { timeout: 300000 }, () =>
  withApp(async (s) => {
    await fromDefaults(s)
    const input = spectra('run01.mzML')
    await chooseInput(s, input)
    await runOn(s, input)
    const m = await s.waitText(/Showing ([\d,]+) of ([\d,]+)/, 240000)
    const out = tagsOf(input)
    assert.ok(existsSync(out), `${out} was not written`)
    fullRows = lines(out) - 1
    assert.ok(fullRows > 0, 'the run wrote no tags')
    assert.equal(count(m[2]), fullRows, 'the table total is not the row count of the file')
    assert.match(await firstRow(s), /scan=/)
    if (MODE === 'stub') assert.equal(fullRows, 1)
  }))

// The CLI processes of a run: the stub (a shell script) or the bundled CLI.
const CLI_PATTERN = MODE === 'stub' ? 'testing/stub-fastag/FASTag' : 'resources/fastag/bin/FASTag'
const cliAlive = () => spawnSync('pgrep', ['-f', '--', CLI_PATTERN]).status === 0
/** Nothing of an earlier app may survive it (a leftover is an app defect).
 *  Checked once the previous app has exited and before the next one starts:
 *  a started app runs CLI probes of its own (the version, then --helphelp once
 *  the version is known), which a check inside it can catch on their way out
 *  (12-05, twice: a stub process seen, gone a moment later). One snapshot
 *  gives the verdict and the message. */
function noCliLeftOver() {
  const ps = spawnSync('pgrep', ['-af', '--', CLI_PATTERN], { encoding: 'utf8' })
  const procs = ps.stdout.trim()
  assert.ok(ps.status === 1 && procs === '', `a ${CLI_PATTERN} process outlived the previous app: ${procs || `pgrep exit ${ps.status}`}`)
}

/** Open Advanced and its Performance group and set -threads to @p n through the form. */
async function setThreads(s, n) {
  await toStep(s, 'Settings')
  await s.exec(`const adv = document.querySelector('details.advanced > summary.disclosure')
    if (adv && adv.getAttribute('aria-expanded') !== 'true') adv.click()`)
  await s.exec(`for (const b of document.querySelectorAll('summary.disclosure')) {
      if ((b.querySelector('.sec-title') || {}).textContent === 'Performance' && b.getAttribute('aria-expanded') !== 'true') b.click()
    }`)
  await until('the threads field', () => s.exec("return !!document.getElementById('p-threads')"), 10000)
  // A React controlled input: the native setter, then the input event.
  await s.exec(`const i = document.getElementById('p-threads');
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(i, arguments[0]);
    i.dispatchEvent(new Event('input', { bubbles: true }))`, String(n))
  await until(`threads = ${n}`, () => s.exec("return document.getElementById('p-threads').value === arguments[0]", String(n)), 5000)
}

test('cancel: a Cancel mid-run ends the CLI and leaves no truncated output', { timeout: 300000 }, () =>
  withApp(async (s) => {
    // The stub keeps running on a .slow. input. The real CLI reads the
    // 139-spectrum fixture in well under a second, so it gets the fixture's
    // spectra repeated, on one thread: still running at the Cancel.
    let input
    if (MODE === 'stub') input = spectra('run02.slow.mzML')
    else {
      input = join(mkdtempSync(join(tmpdir(), 'fastag-wd-')), 'run02.mzML')
      const copies = Number(process.env.E2E_CANCEL_COPIES || 500)
      gates.cancelSpectra = await repeatMzML(process.env.E2E_MZML, input, copies)
    }
    const out = tagsOf(input)
    try {
      await chooseInput(s, input)
      if (MODE === 'real') await setThreads(s, 1)
      // Choosing the input starts the inspector's probe (-probe_input), a CLI
      // process of its own; on the real CLI and the repeated fixture it is still
      // reading when Settings is reached (ci-1, 1.16.1). Wait for it to end, so
      // the CLI seen at the Cancel is the run's.
      await until(`the input probe to end (${CLI_PATTERN})`, () => !cliAlive(), 120000, 100)
      await runOn(s, input)
      const cancel = await s.button('Cancel', 60000)
      // The run is under way: the app shows the CLI's progress past the
      // first spectrum (FASTAG_PROGRESS done >= 1, the Run progress bar).
      // Not a file: with atomic outputs (#168) the CLI writes under a
      // temporary name and puts nothing at -out before the run succeeds, so
      // where its files are says nothing reliable about the run.
      const underWay = () =>
        s.exec(`return [...document.querySelectorAll('[role=progressbar][aria-label="Run progress"]')].some((e) => Number(e.getAttribute('aria-valuenow')) >= 1)`)
      await until('the run progress past its first spectrum', underWay, 120000, 100)
      assert.ok(cliAlive(), 'the CLI is not running when Cancel is clicked')
      const t0 = Date.now()
      await s.click(cancel)
      // Cancel always asks (Stop now / Keep running).
      await s.click(await s.button('Stop now', 10000))
      const end = await until('the run to end', async () => {
        const l = await lastRun(s)
        if (/^Cancelled/m.test(l)) return 'cancelled'
        if (/Showing [\d,]+ of/.test(await s.bodyText())) return 'finished'
        return null
      }, 60000)
      assert.equal(end, 'cancelled', `the run finished before the Cancel took effect${MODE === 'real' ? ': raise E2E_CANCEL_COPIES' : ''}`)
      // Nothing at an output path is deleted (the CLI writes to a temporary
      // file and renames it once finished; one that writes in place leaves
      // its partial table, marked incomplete); no staged file stays.
      assert.ok(!readdirSync(dirname(out)).some((n) => n.includes('.fastag-tmp-')), 'a staged file survived the cancel')
      // The real CLI renames -out into place only when the run succeeds: a
      // cancelled run leaves nothing at the fresh -out (the stub writes in place).
      if (MODE === 'real') assert.ok(!existsSync(out), `a cancelled run left ${basename(out)} at its final path`)
      await until(`no ${CLI_PATTERN} process`, () => !cliAlive(), 5000, 100)
      gates.cancel = { end, cliGoneMs: Date.now() - t0 }
    } finally {
      rmSync(dirname(input), { recursive: true, force: true })
    }
  }, { beforeStart: noCliLeftOver }))

test('table: time to first rows on a generated 1M-row file (recorded)', { timeout: 300000 }, async () => {
  const src = readFileSync(join(HERE, '..', 'e2e-web', 'fixtures', 'ecoli.tags.tsv'), 'utf8').trimEnd().split('\n')
  const [head, ...rows] = src
  const d = mkdtempSync(join(tmpdir(), 'fastag-wd-1m-'))
  const big = join(d, 'big.tags.tsv')
  const w = createWriteStream(big)
  w.write(head + '\n')
  const N = 1_000_000
  for (let i = 0; i < N; i++) {
    const r = rows[i % rows.length].split('\t')
    r[0] = `controllerType=0 controllerNumber=1 scan=${100000 + i}`
    if (!w.write(r.join('\t') + '\n')) await once(w, 'drain')
  }
  w.end()
  await once(w, 'finish')
  await withApp(async (s) => {
    await s.exec('const p = arguments[0]; window.fastag.pickResults = async () => p', big)
    await view(s, 'results') // P2a: "Open tags..." is in the Results header
    const open = await s.button('Open tags…')
    const t0 = Date.now()
    await s.click(open)
    // The first DATA row (aria-selected; a placeholder row of a page on its way, one "…" cell, has none: it once
    // counted as "first rows", the same read as the "…" flake firstRow() fixed in #321).
    await until('the first row', () => s.exec(`return !!document.querySelector('${FIRST_DATA_ROW}')`), 60000, 10)
    const firstRows = Date.now() - t0
    await s.waitText(/Showing 1,000,000 of 1,000,000/, 120000)
    gates.firstRowsMs1M = firstRows
    gates.fullCountMs1M = Date.now() - t0
  })
})

// P4 PR a (GUI-DESIGN 3 S5, 9 layer 4, 10 P4): open a row of the Tags table
// in the Spectrum tab through the real backend: spectrum_support asks the CLI's
// --helphelp, spectrum_peaks runs `-dump_spectrum` and the ladder is drawn on
// the peaks it printed. The stub serves the G1 CLI's real --helphelp and
// dumps (src/fixtures/cli/v112-ecoli-dump); the real CLI dumps the E. coli
// fixture, whose CLI-default tags e2e-web/fixtures/ecoli.tags.tsv are. A real
// CLI without -dump_spectrum (before G1 ships) must hide the tab instead.
test('spectrum: a row of the Tags table opens in the Spectrum tab with its ladder on the dumped peaks', { timeout: 300000 }, async () => {
  const d = mkdtempSync(join(tmpdir(), 'fastag-wd-spectrum-'))
  const tags = join(d, 'run01.tags.tsv')
  const input = join(d, 'run01.mzML')
  copyFileSync(join(HERE, '..', 'e2e-web', 'fixtures', 'ecoli.tags.tsv'), tags)
  if (MODE === 'real') copyFileSync(process.env.E2E_MZML, input)
  else writeFileSync(input, 'spectra (the stub reads nothing)\n')
  try {
    await withApp(async (s) => {
      const support = await s.execAsync('const done = arguments[arguments.length - 1]; window.fastag.spectrumSupport().then(done, (e) => done({ error: String(e) }))')
      gates.spectrumSupport = support
      if (MODE === 'stub') assert.equal(support.supported, true, JSON.stringify(support))
      await s.exec('const p = arguments[0]; window.fastag.pickResults = async () => p', tags)
      await view(s, 'results')
      await s.click(await s.button('Open tags…'))
      await s.waitText(/Showing 2,028 of 2,028/, 60000)
      // The row and its spectrum together, once chosen (no read-then-click race with the ranked swap).
      const spectrum = await chooseRow(s)
      if (!support.supported) {
        // A CLI without -dump_spectrum: no tab, and the row action says so.
        assert.equal(await s.exec("return [...document.querySelectorAll('[role=tab]')].some((t) => t.textContent === 'Spectrum')"), false)
        assert.match(await s.bodyText(), /Spectrum view needs FASTag 1\.17 or later/)
        return
      }
      await s.click(await s.button('Open in Spectrum'))
      // No run of this app wrote the table: its input is located.
      await s.exec('const p = arguments[0]; window.fastag.pickInput = async () => p', input)
      const t0 = Date.now()
      await s.click(await s.button('Locate input…'))
      // The ladder takes about 130 ms. A timeout says what the panel showed
      // (it once was "Cannot read the tags: cancelled": the panel's own
      // queries cancelled each other's view build, fixed in P5).
      let last = ''
      const verdict = await until(
        'the ladder',
        async () => {
          const v = await s.exec(`const v = document.querySelector('[data-testid=ladder-verdict]');
            const p = document.querySelector('.sp[role=region]');
            return { verdict: v ? v.textContent : '', text: p ? p.innerText.replace(/\\s+/g, ' ').slice(0, 1500) : '(no Spectrum panel)' }`)
          last = v.text
          return v.verdict
        },
        60000,
        100
      ).catch((e) => {
        throw new Error(`${e.message}; the panel shows: ${last}`)
      })
      gates.spectrumMs = Date.now() - t0
      assert.match(verdict, /^on \d+ of \d+ positions within the run's tolerance$/, verdict)
      // The heading shows the short scan hint; its title, and the dump
      // (the LRU check below), keep the full native ID of the row.
      assert.equal(await s.exec("return document.querySelector('.sp-head h2').getAttribute('title')"), spectrum)
      assert.equal(await s.exec("return document.querySelector('.sp-head h2').textContent"), /\bscan=\d+/.exec(spectrum)[0])
      const on = Number(/^on (\d+)/.exec(verdict)[1])
      assert.equal(await s.exec("return document.querySelectorAll('.sp-svg [data-peak=ladder]').length"), on)
      // Every tag of the spectrum lies on its peaks.
      const off = await s.exec("return [...document.querySelectorAll('.sp-tags-table tbody tr')].filter((r) => /not on the peaks/.test(r.textContent)).length")
      assert.equal(off, 0)
      // A second dump of the same spectrum comes from the backend's LRU.
      const again = await s.execAsync(
        'const [i, id, done] = arguments; window.fastag.spectrumPeaks(i, id, null).then((d) => done(d.cached), (e) => done(String(e)))',
        input,
        spectrum
      )
      assert.equal(again, true)
    })
  } finally {
    rmSync(d, { recursive: true, force: true })
  }
})

// Counts delivered log LINES, not messages: today every line is one
// fastag:log event through window.fastag.onLog (the pre-batching baseline).
// P1 PR a (#16) drops onLog: each run gets a Channel<RunEvent> passed to
// window.fastag.run(params, onEvent), and one {kind: 'log', lines} message
// carries every line of a 50-100 ms flush. The spec reads whichever of the
// two the app has, so it keeps counting every line after PR a lands.
test('IPC: every log line of a chatty run reaches the webview; message rate recorded', { timeout: 300000, skip: MODE !== 'stub' && 'the stub only' }, () =>
  withApp(async (s) => {
    const via = await s.exec(
      `const w = (window.__wd = { messages: 0, lines: 0, t0: 0, t1: 0 })
      const seen = (n) => {
        const t = performance.now()
        if (!w.messages) w.t0 = t
        w.t1 = t
        w.messages++
        w.lines += n
      }
      const f = window.fastag
      if (typeof f.onLog === 'function') {
        f.onLog((p) => seen(Array.isArray(p) ? p.length : p && Array.isArray(p.lines) ? p.lines.length : 1))
        return 'fastag:log events (onLog)'
      }
      if (typeof f.run === 'function' && f.run.length >= 2) {
        const run = f.run
        f.run = (params, onEvent, ...rest) =>
          run(params, (e) => {
            if (e && e.kind === 'log') seen(Array.isArray(e.lines) ? e.lines.length : 1)
            return onEvent(e)
          }, ...rest)
        return 'the run Channel (RunEvent log)'
      }
      return null`
    )
    assert.ok(via, 'neither window.fastag.onLog nor a run(params, onEvent) Channel: point this spec at the log API')
    await fromDefaults(s)
    const input = spectra('run03.chatty.mzML')
    await chooseInput(s, input)
    await runOn(s, input)
    await s.waitText(/Showing 1 of 1/, 120000)
    const w = await until('the log to settle', async () => {
      const a = await s.exec('return window.__wd')
      await new Promise((r) => setTimeout(r, 300))
      const b = await s.exec('return window.__wd')
      return a.lines === b.lines && b.lines > 0 ? b : null
    })
    assert.ok(w.lines >= 5000, `only ${w.lines} log lines arrived (${w.messages} messages)`)
    const secs = Math.max((w.t1 - w.t0) / 1000, 1e-3)
    gates.ipc = {
      via,
      messages: w.messages,
      lines: w.lines,
      seconds: Number(secs.toFixed(3)),
      messagesPerSecond: Math.round(w.messages / secs),
      linesPerSecond: Math.round(w.lines / secs),
      batching: w.messages === w.lines ? 'none (one event per line: the pre-batching baseline)' : 'batched'
    }
  }))
