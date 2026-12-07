// The screenshots of doc/MANUAL.md (doc/images/manual-*.png), taken in CI
// (gui-matrix.yml, dispatch input screenshots; owner decision 2026-12-07).
//
// The app is the e2e build, but nothing it shows is a fixture: Setup is
// driven as a user drives it; the input check (-probe_input) and the
// Spectrum tab's peaks (-dump_spectrum) are answered live by the real CLI;
// Run starts the command line the app builds (the shipped Rust build_args
// when BUILD_ARGS is set) on the real CLI, whose log lines reach the app as
// a run's log events and whose files are the run's outputs. The page names
// the files under the neutral folders the manual shows (/Users/Shared/...);
// here they are folders of MANUAL_WORK.
//
// FASTAG_BIN   the CLI (with its taxonomy index beside it: Characterize)
// MANUAL_DATA  Ecoli_MS2_small.mzML and .fasta (examples/), and PXD000001's
//              TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML
// MANUAL_WORK  an empty folder for the runs
// SHOTS_DIR    where the PNGs go (manual-01-setup.png ...), with run-<name>.json:
//              each run's argv, exit code and log, for the manual's text
// BUILD_ARGS   optional: src-tauri's example build_args
//
// Not a check: expectations are soft, so one view that changed still leaves
// the other pictures; a failed soft expectation fails the job, and the PR
// that commits the pictures says which.
import { test, expect, type Page } from '@playwright/test'
import { spawnSync } from 'node:child_process'
import { existsSync, lstatSync, mkdirSync, readdirSync, readFileSync, statSync, symlinkSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { parseSpecies } from '../src/results/species'
import { chooseTask, goTo, toStep } from '../e2e-web/specs/fixtures'

const BIN = process.env.FASTAG_BIN ?? ''
const DATA = process.env.MANUAL_DATA ?? ''
const WORK = process.env.MANUAL_WORK ?? ''
const SHOTS = process.env.SHOTS_DIR ?? ''

// The folders the pictures show, and their files.
const EX_DIR = '/Users/Shared/FASTag-example'
const EX_IN = `${EX_DIR}/Ecoli_MS2_small.mzML`
const EX_FASTA = `${EX_DIR}/Ecoli_MS2_small.fasta`
const PXD_DIR = '/Users/Shared/FASTag-demo/PXD000001'
const PXD_NAME = 'TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML'
const PXD_IN = `${PXD_DIR}/${PXD_NAME}`

test.skip(!BIN || !DATA || !WORK || !SHOTS, 'set FASTAG_BIN, MANUAL_DATA, MANUAL_WORK and SHOTS_DIR')

interface RunCall {
  in: string
  out: string
  params: Record<string, unknown>
  workflow?: string
}

/// Page paths to and from one folder of this machine: a file of either page
/// folder maps into @p dir (the inputs are linked there). Any other absolute
/// path is refused: nothing the page names reaches the CLI or the disk
/// outside MANUAL_WORK. Other values (not a path) pass as they are.
function toLocal(s: string, dir: string): string {
  for (const pd of [EX_DIR, PXD_DIR]) if (s.startsWith(`${pd}/`) && !s.slice(pd.length).includes('/..')) return `${dir}${s.slice(pd.length)}`
  if (s.startsWith('/') || s.startsWith('\\') || /^[A-Za-z]:[\\/]/.test(s)) throw new Error(`not under ${EX_DIR} or ${PXD_DIR}: ${s}`)
  return s
}
const toPage = (s: string, dir: string, pageDir: string): string => s.split(dir).join(pageDir)

// Each page input's last run: its folder and argv (the Spectrum tab's dumps).
const runOf = new Map<string, { dir: string; call: RunCall; pageDir: string }>()

// spectrum.rs kept_for_a_dump: a dump keeps the options that prepare the
// peaks and build the tags; no file option, no report family, no subsampling.
const manifest = JSON.parse(readFileSync(new URL('../src/params.generated.json', import.meta.url), 'utf8')) as { params: { name: string; type: string }[] }
const TYPE = new Map(manifest.params.map((p) => [p.name, p.type]))
const NOT_FOR_A_DUMP = ['species', 'glyco', 'recon_', 'massgap_', 'digest_', 'label_', 'delta_', 'subsample']
const NOT_FOR_A_DUMP_EXACT = ['stream', 'log', 'test', 'progress_events', 'no_progress', 'dump_spectrum', 'probe_input']
const keptForADump = (name: string): boolean =>
  TYPE.get(name) !== 'input-file' && TYPE.get(name) !== 'output-file' && !NOT_FOR_A_DUMP_EXACT.includes(name) && !NOT_FOR_A_DUMP.some((p) => name.startsWith(p))

/// A folder of MANUAL_WORK with every file of MANUAL_DATA linked into it.
function runDir(name: string): string {
  const d = join(WORK, name)
  mkdirSync(d, { recursive: true })
  for (const f of readdirSync(DATA)) if (!existsSync(join(d, f))) symlinkSync(join(DATA, f), join(d, f))
  return d
}

function lastLine(s: string): string | null {
  const l = s.split(/\r?\n/).filter((x) => x.trim() !== '')
  return l.length ? l[l.length - 1] : null
}

/// The argv the app starts for @p call, binary left out: the Rust build_args
/// (BUILD_ARGS), else the e2e bridge's spelling of it.
function argvOf(page: Page | null, call: RunCall): Promise<string[]> {
  if (process.env.BUILD_ARGS) {
    const r = spawnSync(process.env.BUILD_ARGS, [], { input: JSON.stringify({ in: call.in, out: call.out, params: call.params }), encoding: 'utf8' })
    expect(r.status, `build_args: ${r.stderr}`).toBe(0)
    return Promise.resolve(JSON.parse(r.stdout) as string[])
  }
  if (!page) throw new Error('BUILD_ARGS is not set')
  return page.evaluate((c) => window.__fastagE2E!.mock.commandOf(c as never).slice(1), call)
}

function tsv(text: string): { columns: string[]; rows: string[][] } {
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  return { columns: (lines.shift() ?? '').split('\t'), rows: lines.map((l) => l.split('\t')) }
}

interface Loaded {
  reports: Record<string, string>
  tables: Record<string, { columns: string[]; rows: string[][] }>
  species: Record<string, unknown>
  tags: { columns: string[]; rows: string[][] }
  tagsText: string
  tagsPath: string
  fasta: Record<string, Record<string, string>>
  // The run's log as the app reads it (text, on stderr), and its end.
  lines: [string, boolean][]
  ok: boolean
  code: number | null
}

/// Run @p call on the real CLI in its own folder; what History needs to open it.
async function realRun(page: Page, name: string, call: RunCall, pageDir: string): Promise<Loaded> {
  const dir = runDir(name)
  const argv = await argvOf(page, call)
  // -progress_events is the app's channel for its progress bar, not log.
  const local = argv.filter((a) => a !== '-progress_events').map((a) => toLocal(a, dir))
  const t0 = Date.now()
  const r = spawnSync(BIN, local, { cwd: dir, encoding: 'utf8', maxBuffer: 1 << 30, timeout: 40 * 60_000 })
  const t1 = Date.now()
  const stdout = toPage(r.stdout ?? '', dir, pageDir)
  const stderr = toPage(r.stderr ?? '', dir, pageDir)
  writeFileSync(join(SHOTS, `run-${name}.json`), JSON.stringify({ name, argv: ['FASTag', ...argv], exit: r.status, seconds: (t1 - t0) / 1000, stdout, stderr }, null, 2))
  expect.soft(r.status, `${name}: FASTag exited ${r.status}: ${lastLine(stderr)}`).toBe(0)
  runOf.set(call.in, { dir, call, pageDir })

  const reports: Record<string, string> = {}
  const tables: Record<string, { columns: string[]; rows: string[][] }> = {}
  const species: Record<string, unknown> = {}
  for (const f of readdirSync(dir).sort()) {
    const p = join(dir, f)
    if (lstatSync(p).isSymbolicLink() || statSync(p).isDirectory()) continue
    const pp = `${pageDir}/${f}`
    const text = readFileSync(p, 'utf8')
    // A large tags table only once (resultsRows): PXD000001's is ~20 MB.
    if (pp === call.out && text.length > 4_000_000) continue
    reports[pp] = text
    if (/\.tsv$/i.test(f)) tables[pp] = tsv(text)
    if (/species\.tsv$/i.test(f)) species[pp] = parseSpecies(text, pp) ?? { path: pp, taxa: [] }
  }
  const tagsText = reports[call.out] ?? ''
  const tags = tsv(tagsText)
  // The databases the run read, for the Spectrum tab's alignment (fasta.rs).
  const fasta: Record<string, Record<string, string>> = {}
  for (const key of ['fasta', 'recon_fasta', 'entrapment_fasta']) {
    const given = call.params[key]
    if (typeof given !== 'string' || !given) continue
    const db: Record<string, string> = {}
    let id = ''
    for (const l of readFileSync(toLocal(given, dir), 'utf8').split(/\r?\n/)) {
      if (l.startsWith('>')) {
        id = l.slice(1).split(/\s/)[0]
        db[id] = `${l.slice(1 + id.length).trim()}\t`
      } else if (id) db[id] += l.replace(/[^A-Za-z]/g, '').toUpperCase()
    }
    fasta[given] = db
  }
  const of = (text: string, err: boolean): [string, boolean][] => text.split(/\r?\n/).filter((l) => l.trim() !== '').map((l) => [l, err])
  const lines = [...of(stderr, true), ...of(stdout, false)]
  return { reports, tables, species, tags, tagsText, tagsPath: call.out, fasta, lines, ok: r.status === 0, code: r.status }
}

/// The live CLI behind the page's input check and Spectrum tab, and the
/// example the app ships (File > Open Example Data), before the app starts.
async function wire(page: Page): Promise<void> {
  const probeDir = runDir('probe')
  await page.exposeFunction('__manualProbe', (input: string, fasta: string | null) => {
    const args = ['-probe_input', toLocal(input, probeDir), ...(fasta ? ['-fasta', toLocal(fasta, probeDir)] : [])]
    const r = spawnSync(BIN, args, { encoding: 'utf8', maxBuffer: 1 << 28, timeout: 10 * 60_000 })
    const stdout = toPage(r.stdout ?? '', probeDir, input.startsWith(PXD_DIR) ? PXD_DIR : EX_DIR)
    return { supported: true, ok: r.status === 0, code: r.status, timed_out: false, stdout, reason: r.status === 0 ? null : lastLine(r.stderr ?? '') }
  })
  await page.exposeFunction('__manualDump', async (input: string, nativeId: string) => {
    const run = runOf.get(input)
    // spectrum.rs dump_args: a native ID that could pass as an option is refused.
    if (!nativeId || nativeId.startsWith('-') || /[\n\r\0]/.test(nativeId))
      return { ok: false, code: null, timedOut: false, missing: false, stdout: '', reason: `not a native ID: ${JSON.stringify(nativeId)}`, cached: false }
    if (!run) return { ok: false, code: null, timedOut: false, missing: true, stdout: '', reason: `no run of ${input}`, cached: false }
    // spectrum.rs dump_args: the run's kept options through build_args, its
    // -out, -progress_events and -params_out left out, then -dump_spectrum.
    const params = Object.fromEntries(Object.entries(run.call.params).filter(([k]) => keptForADump(k)))
    const built = await argvOf(process.env.BUILD_ARGS ? null : page, { in: run.call.in, out: '', params })
    const args: string[] = []
    for (let i = 0; i < built.length; i++) {
      const a = built[i]
      if (a === '-progress_events') continue
      if (a === '-out' || a === '-params_out' || a === '-dump_spectrum' || a === '-probe_input') i++
      else args.push(toLocal(a, run.dir))
    }
    const r = spawnSync(BIN, [...args, '-dump_spectrum', nativeId], { cwd: run.dir, encoding: 'utf8', maxBuffer: 1 << 28 })
    return { ok: r.status === 0, code: r.status, timedOut: false, missing: false, stdout: toPage(r.stdout ?? '', run.dir, run.pageDir), reason: r.status === 0 ? null : lastLine(r.stderr ?? ''), cached: false }
  })
  let n = 0
  await page.exposeFunction('__manualRun', (call: RunCall) => {
    const dir = call.in.startsWith(PXD_DIR) ? PXD_DIR : EX_DIR
    return realRun(page, `${dir === PXD_DIR ? 'pxd000001' : 'example'}-${++n}`, call, dir)
  })
  await page.addInitScript((exampleInput: string) => {
    type W = Window & {
      __manualProbe(i: string, f: string | null): Promise<unknown>
      __manualDump(i: string, id: string): Promise<unknown>
      __manualRun(call: unknown): Promise<Loaded>
      __manualProbes?: number
      __manualRuns?: number
    }
    const w = window as unknown as W
    let v: unknown
    Object.defineProperty(window, '__fastagE2E', {
      configurable: true,
      get: () => v,
      set: (x: { mock: Record<string, any> }) => {
        v = x
        const m = x.mock
        // The CLI of the app's version has -probe_input (the e2e build leaves it out).
        if (!m.cliOptions.options.includes('probe_input')) m.cliOptions = { ...m.cliOptions, options: [...m.cliOptions.options, 'probe_input'] }
        m.nextExampleInput = exampleInput
        m.probeInput = (input: string, fasta?: string | null) => {
          m.probeCalls.push({ input, fasta })
          return w.__manualProbe(input, fasta ?? null).then((r) => {
            w.__manualProbes = (w.__manualProbes ?? 0) + 1
            return r
          })
        }
        m.spectrumPeaks = (input: string, nativeId: string, params: unknown) => {
          m.spectrumCalls.push({ input, nativeId, params })
          return w.__manualDump(input, nativeId)
        }
        // Run: the e2e bridge's run (the request recorded, the outputs
        // resolved as fastag.rs does), its scripted log silenced; the real
        // CLI's log and end instead, and its files as the run's outputs.
        const e2eRun = m.run
        const event = m.emitEvent
        const done = m.emitDone
        const live = new Set<number>()
        m.emitEvent = (id: number, e: unknown) => {
          if (!live.has(id)) event(id, e)
        }
        m.emitDone = (r: { runId?: number }) => {
          if (!live.has(r.runId ?? m.lastRunId)) done(r)
        }
        m.run = async (params: unknown, onEvent: unknown) => {
          const started = await e2eRun(params, onEvent)
          if (!started.started) return started
          const id: number = m.lastRunId
          live.add(id)
          void w.__manualRun(JSON.parse(JSON.stringify(params))).then((l) => {
            m.reportFiles = { ...l.reports }
            m.tables = { ...l.tables }
            Object.assign(m.speciesFiles, l.species)
            m.speciesResult = null
            m.resultsColumns = l.tags.columns
            m.resultsRows = l.tags.rows
            m.tagsFiles[l.tagsPath] = l.tagsText
            Object.assign(m.fastaFiles, l.fasta)
            event(id, { kind: 'phase', label: 'Tagging spectra' })
            event(id, { kind: 'log', lines: l.lines })
            done({ runId: id, ok: l.ok, code: l.code })
            w.__manualRuns = (w.__manualRuns ?? 0) + 1
          }, (err: unknown) => {
            // The run could not be started on the CLI: a failed run at once, not a 40-minute wait.
            event(id, { kind: 'log', lines: [[`manual-shots: ${String(err)}`, true]] })
            done({ runId: id, ok: false, code: null, message: String(err) })
            w.__manualRuns = (w.__manualRuns ?? 0) + 1
          })
          return started
        }
      }
    })
  }, EX_IN)
}

async function waitProbes(page: Page, n: number): Promise<void> {
  await expect
    .poll(() => page.evaluate(() => (window as unknown as { __manualProbes?: number }).__manualProbes ?? 0), { timeout: 10 * 60_000 })
    .toBeGreaterThanOrEqual(n)
  // The inspector's answer drawn.
  await page.waitForTimeout(600)
}

/// Run, as a user starts it (a red flag answered with Run anyway), until the
/// real CLI ended and the app shows Results.
async function run(page: Page): Promise<void> {
  const before = await page.evaluate(() => (window as unknown as { __manualRuns?: number }).__manualRuns ?? 0)
  const btn = page.locator('.view-setup .runbar').getByRole('button', { name: /^Run$/ })
  // Run waits for a red flag of the checks before the run: Run anyway
  // beside it in Inputs, as the run bar says.
  await page.waitForTimeout(500)
  if (await btn.isDisabled()) {
    await toStep(page, 'Inputs')
    const anyway = page.getByRole('button', { name: 'Run anyway' })
    for (let k = 0; k < 5 && (await anyway.count()) > 0; k++) {
      await anyway.first().click()
      await page.waitForTimeout(300)
    }
  }
  await expect(btn).toBeEnabled({ timeout: 30_000 })
  await btn.click()
  await expect
    .poll(() => page.evaluate(() => (window as unknown as { __manualRuns?: number }).__manualRuns ?? 0), { timeout: 40 * 60_000 })
    .toBeGreaterThan(before)
  await expect(page.getByRole('region', { name: 'Running' })).toHaveCount(0, { timeout: 60_000 })
  await goTo(page, 'Results')
  await expect(page.getByRole('tablist', { name: 'Results' })).toBeVisible()
  await page.waitForTimeout(800)
}

async function shot(page: Page, name: string, clipTo?: string): Promise<void> {
  await page.mouse.move(0, 0)
  await page.waitForTimeout(400)
  if (!clipTo) return void (await page.screenshot({ path: join(SHOTS, `${name}.png`) }))
  const box = await page.locator(clipTo).first().boundingBox()
  const vp = page.viewportSize()!
  const h = box ? Math.min(vp.height, Math.ceil(box.y + box.height + 16)) : vp.height
  await page.screenshot({ path: join(SHOTS, `${name}.png`), clip: { x: 0, y: 0, width: vp.width, height: h } })
}

/// Results tab @p name (its label starts so; a count may follow).
async function tab(page: Page, name: string): Promise<void> {
  const t = page.getByRole('tablist', { name: 'Results' }).getByRole('tab', { name: new RegExp(`^${name}`) })
  await expect.soft(t, `tab ${name}`).toHaveCount(1)
  if ((await t.count()) === 0) return
  await t.click()
  await page.waitForTimeout(800)
}

async function openAdvanced(page: Page): Promise<void> {
  const adv = page.locator('details.advanced > summary')
  if ((await adv.getAttribute('aria-expanded')) !== 'true') await adv.click()
  const closed = page.locator('details.advanced details:not([open]) > summary:visible')
  for (let k = 0; k < 80 && (await closed.count()) > 0; k++) await closed.first().click()
}

test.beforeAll(() => {
  if (SHOTS) mkdirSync(SHOTS, { recursive: true })
})

test('section 1-2: the example run (manual-01 to 04)', async ({ page }) => {
  await wire(page)
  await page.goto('/?fixture=workflows')
  await expect(page.getByText('FASTag ready')).toBeVisible()
  // File > Open Example Data, at the start (Generate tags is selected).
  await page.evaluate(() => window.__fastagE2E!.menu('open-example'))
  await waitProbes(page, 1)
  await toStep(page, 'Inputs')
  await expect.soft(page.locator('#step-2')).toContainText('Ecoli_MS2_small.mzML')
  await expect.soft(page.getByText('Checks before the run').first()).toBeVisible()
  await shot(page, 'manual-01-setup')

  // manual-02: One tolerance for every analyser (Advanced) on: the example's
  // ion-trap MS2 read at 20 ppm; Checks after the run over the result tabs.
  await toStep(page, 'Settings')
  await openAdvanced(page)
  const uniform = page.locator('#p-uniform_tolerance')
  await expect(uniform).toBeVisible()
  await uniform.check()
  await page.locator('details.advanced > summary').click()
  await run(page)
  const after = page.locator('section.after-run')
  await expect.soft(after, 'Checks after the run').toBeVisible()
  await shot(page, 'manual-02-checks-after-run', (await after.count()) > 0 ? 'section.after-run' : undefined)

  // manual-03/04: back to the defaults' tolerance, Ion trap CID 0.5 Da, and
  // the example's FASTA as Filter database (manual section 1, step 3; 2).
  await goTo(page, 'Setup')
  await toStep(page, 'Settings')
  await openAdvanced(page)
  await page.locator('#p-uniform_tolerance').uncheck()
  await page.locator('details.advanced > summary').click()
  await toStep(page, 'Inputs')
  await page.locator('#instrument').selectOption('iontrap-cid')
  await page.getByRole('combobox', { name: 'Add optional input' }).selectOption('fasta')
  await page.locator('#p-fasta').fill(EX_FASTA)
  await page.locator('#p-fasta').press('Tab')
  await page.waitForTimeout(800)
  await run(page)
  await tab(page, 'Tags')
  await expect.soft(page.locator('#tabpanel')).toContainText('Showing')
  await shot(page, 'manual-03-tags')
  // Its first row (the best E-value) in the Spectrum tab, as Enter opens it.
  const open = page.getByRole('button', { name: 'Open in Spectrum' }).first()
  if ((await open.count()) > 0 && (await open.isEnabled())) await open.click()
  else {
    await page.locator('[role="grid"] [role="row"]').nth(1).click()
    await page.keyboard.press('Enter')
  }
  await expect.soft(page.locator('.sp-svg')).toBeVisible({ timeout: 60_000 })
  const align = page.getByText('Alignment on the database')
  await expect.soft(align).toHaveCount(1)
  // The whole plot, its ladders' letters included, and as much of the
  // alignment below it as fits (manual section 2): the scrolling pane moved
  // until the plot's top sits just under the result tabs.
  if ((await align.count()) > 0)
    await page.locator('.sp-svg').first().evaluate((svg) => {
      let e: HTMLElement | null = svg.parentElement
      while (e && !(e.scrollHeight > e.clientHeight + 1 && /(auto|scroll)/.test(getComputedStyle(e).overflowY))) e = e.parentElement
      const tabs = document.querySelector('[role="tablist"][aria-label="Results"]')
      const under = (tabs?.getBoundingClientRect().bottom ?? 0) + 12
      ;(e ?? document.scrollingElement)?.scrollBy(0, Math.max(0, svg.getBoundingClientRect().top - under))
    })
  await page.waitForTimeout(800)
  await shot(page, 'manual-04-spectrum')
})

test('section 3, 7: a survey of PXD000001 (manual-05 to 09)', async ({ page }) => {
  test.skip(!existsSync(join(DATA, PXD_NAME)), `no ${PXD_NAME} in MANUAL_DATA`)
  await wire(page)
  await page.goto('/?fixture=workflows')
  await expect(page.getByText('FASTag ready')).toBeVisible()
  await chooseTask(page, 'Characterize a run')
  await page.evaluate((p) => {
    window.__fastagE2E!.mock.nextPickInput = p
  }, PXD_IN)
  await toStep(page, 'Inputs')
  await page.getByRole('button', { name: 'Choose file…' }).click()
  await waitProbes(page, 1)
  await toStep(page, 'Outputs & run')
  await expect.soft(page.locator('#out-alkylation_out')).toBeChecked()
  await shot(page, 'manual-05-setup-characterize')

  await run(page)
  await tab(page, 'Overview')
  await expect.soft(page.locator('#tabpanel')).toContainText('Main result')
  await shot(page, 'manual-06-overview')
  await tab(page, 'Species')
  await shot(page, 'manual-07-species')
  await tab(page, 'Digest')
  await shot(page, 'manual-08-digest')
  // Help (F1) beside the Overview.
  await tab(page, 'Overview')
  await page.keyboard.press('F1')
  await expect.soft(page.getByRole('button', { name: 'Close Help' })).toBeVisible()
  await page.waitForTimeout(600)
  await shot(page, 'manual-09-help')
})
