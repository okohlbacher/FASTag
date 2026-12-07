// The screenshots of doc/MANUAL.md (doc/images/manual-*.png), taken in CI
// (gui-matrix.yml, dispatch input screenshots; owner decision 2026-12-07).
//
// The app is the e2e build, but nothing it shows is a fixture: Setup is
// driven as a user drives it; the input check (-probe_input) and the
// Spectrum tab's peaks (-dump_spectrum) are answered live by the real CLI;
// a run is the command line the app builds (Copy command line: the shipped
// Rust build_args when BUILD_ARGS is set), started on the real CLI, and its
// files are opened from History as the app opens any finished run (as
// replay.spec.ts does). The page names the files under the neutral folders
// the manual shows (/Users/Shared/...); here they are folders of MANUAL_WORK.
//
// FASTAG_BIN   the CLI (with its taxonomy index beside it: Characterize)
// MANUAL_DATA  Ecoli_MS2_small.mzML and .fasta (examples/), and PXD000001's
//              TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML
// MANUAL_WORK  an empty folder for the runs
// SHOTS_DIR    where the PNGs go (manual-01-setup.png ...), with runs.json:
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
import { chooseTask, toStep } from '../e2e-web/specs/fixtures'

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

/// Page paths to and from one folder of this machine: both page folders
/// map to @p dir (the inputs are linked there).
const toLocal = (s: string, dir: string): string => s.split(EX_DIR).join(dir).split(PXD_DIR).join(dir)
const toPage = (s: string, dir: string, pageDir: string): string => s.split(dir).join(pageDir)

// What the runs did, for runs.json.
const log: Record<string, unknown>[] = []
// Each page input's last run: its folder and argv (the Spectrum tab's dumps).
const runOf = new Map<string, { dir: string; argv: string[]; pageDir: string }>()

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
function argvOf(page: Page, call: RunCall): Promise<string[]> {
  if (process.env.BUILD_ARGS) {
    const r = spawnSync(process.env.BUILD_ARGS, [], { input: JSON.stringify({ in: call.in, out: call.out, params: call.params }), encoding: 'utf8' })
    expect(r.status, `build_args: ${r.stderr}`).toBe(0)
    return Promise.resolve(JSON.parse(r.stdout) as string[])
  }
  return page.evaluate((c) => window.__fastagE2E!.mock.commandOf(c as never).slice(1), call)
}

/// The run request Setup would start now, as Copy command line sends it.
async function currentCall(page: Page): Promise<RunCall> {
  const n = await page.evaluate(() => window.__fastagE2E!.mock.commandLineCalls.length)
  await page.locator('.view-setup').getByRole('button', { name: 'Copy command line' }).click()
  await expect.poll(() => page.evaluate(() => window.__fastagE2E!.mock.commandLineCalls.length)).toBeGreaterThan(n)
  return page.evaluate(() => JSON.parse(JSON.stringify(window.__fastagE2E!.mock.commandLineCalls.at(-1))) as RunCall)
}

/// The lines of a run's log its History record keeps (history.rs
/// summary_of_log), as replay.spec.ts.
function keptLines(text: string): string[] {
  const kept = text.split(/\r?\n/).filter((l) => !l.startsWith('Warning: spectrum ') && l.trim() !== '')
  return kept.length <= 400 ? kept : [...kept.slice(0, 200), ...kept.slice(-200)]
}

function tsv(text: string): { columns: string[]; rows: string[][] } {
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  return { columns: (lines.shift() ?? '').split('\t'), rows: lines.map((l) => l.split('\t')) }
}

interface Loaded {
  record: Record<string, unknown>
  reports: Record<string, string>
  tables: Record<string, { columns: string[]; rows: string[][] }>
  species: Record<string, unknown>
  tags: { columns: string[]; rows: string[][] }
  tagsText: string
  tagsPath: string
  fasta: Record<string, Record<string, string>>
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
  log.push({ name, argv: ['FASTag', ...argv], exit: r.status, seconds: (t1 - t0) / 1000, stdout, stderr })
  expect(r.status, `${name}: FASTag exited ${r.status}: ${lastLine(stderr)}`).toBe(0)
  runOf.set(call.in, { dir, argv: local, pageDir })

  const outputs: string[] = []
  const reports: Record<string, string> = {}
  const tables: Record<string, { columns: string[]; rows: string[][] }> = {}
  const species: Record<string, unknown> = {}
  for (const f of readdirSync(dir).sort()) {
    const p = join(dir, f)
    if (lstatSync(p).isSymbolicLink() || statSync(p).isDirectory()) continue
    const pp = `${pageDir}/${f}`
    outputs.push(pp)
    const text = readFileSync(p, 'utf8')
    // A large tags table only once (resultsRows): PXD000001's is ~20 MB.
    if (pp === call.out && text.length > 4_000_000) continue
    reports[pp] = text
    if (/\.tsv$/i.test(f)) tables[pp] = tsv(text)
    if (/species\.tsv$/i.test(f)) species[pp] = parseSpecies(text, pp) ?? { path: pp, taxa: [] }
  }
  const tagsText = reports[call.out] ?? ''
  const tags = tsv(tagsText)
  // The input check the app records as a run starts (decision 18), from the real probe.
  const probe = spawnSync(BIN, ['-probe_input', toLocal(call.in, dir)], { encoding: 'utf8', maxBuffer: 1 << 28 })
  const lines = (probe.stdout ?? '').split('\n').filter((l) => l.trim().startsWith('{')).map((l) => JSON.parse(l) as Record<string, unknown>)
  const sp = lines.find((o) => o.record === 'spectra') as Record<string, number> | undefined
  const fileFormat = lines.find((o) => o.record === 'probe')?.file_format
  const inputCheck =
    sp && sp.ms2_probed > 0
      ? { input: call.in, ...(fileFormat ? { format: fileFormat } : {}), probed: sp.ms2_probed, centroid: sp.ms2_centroid, profile: sp.ms2_profile, unknown: sp.ms2_type_unknown ?? 0 }
      : null
  const ntags = /^\d+ MS2 spectra, (\d+) tags/m.exec(stdout)
  const record = {
    id: `manual-${name}`,
    input: call.in,
    outputs,
    cwd: pageDir,
    argv: ['/Applications/FASTag.app/Contents/MacOS/FASTag', ...argv],
    status: 'ok',
    exitCode: 0,
    message: null,
    start: t0,
    end: t1,
    cleanup: { removed: [], renamed: [], failed: [] },
    params: call.params,
    tags: ntags ? Number(ntags[1]) : tags.rows.length,
    workflow: call.workflow ?? null,
    summary: keptLines(`${stderr}\n${stdout}`),
    ...(inputCheck ? { inputCheck } : {})
  }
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
  return { record, reports, tables, species, tags, tagsText, tagsPath: call.out, fasta }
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
  await page.exposeFunction('__manualDump', (input: string, nativeId: string) => {
    const run = runOf.get(input)
    if (!run) return { ok: false, code: null, timedOut: false, missing: true, stdout: '', reason: `no run of ${input}`, cached: false }
    // spectrum.rs: the run's argv without its outputs, then -dump_spectrum.
    const args: string[] = []
    for (let i = 0; i < run.argv.length; i++) {
      const a = run.argv[i]
      if (a === '-out' || a === '-params_out' || /^-\w+_out$/.test(a)) i++
      else args.push(a)
    }
    const r = spawnSync(BIN, [...args, '-dump_spectrum', nativeId], { cwd: run.dir, encoding: 'utf8', maxBuffer: 1 << 28 })
    return { ok: r.status === 0, code: r.status, timedOut: false, missing: false, stdout: toPage(r.stdout ?? '', run.dir, run.pageDir), reason: r.status === 0 ? null : lastLine(r.stderr ?? ''), cached: false }
  })
  await page.addInitScript((exampleInput: string) => {
    type W = Window & {
      __manualProbe(i: string, f: string | null): Promise<unknown>
      __manualDump(i: string, id: string): Promise<unknown>
      __manualProbes?: number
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
      }
    })
  }, EX_IN)
}

/// A fresh app with the run @p l in History, opened as a user opens it.
async function openFromHistory(page: Page, l: Loaded): Promise<void> {
  // workflows: the tags table served with the browser's filters and sorts
  // over whatever resultsColumns/resultsRows hold (e2eBridge.ts).
  await page.goto('/?fixture=workflows')
  await expect(page.getByText('FASTag ready')).toBeVisible()
  await page.evaluate((l) => {
    const m = window.__fastagE2E!.mock as unknown as Record<string, any>
    m.history = [l.record]
    m.reportFiles = { ...l.reports }
    m.tables = { ...l.tables }
    Object.assign(m.speciesFiles, l.species)
    m.speciesResult = null
    m.resultsColumns = l.tags.columns
    m.resultsRows = l.tags.rows
    m.tagsFiles[l.tagsPath] = l.tagsText
    Object.assign(m.fastaFiles, l.fasta)
  }, l)
  await page.locator('nav[aria-label="Views"] button[data-view="history"]').click()
  const open = page.getByRole('table', { name: 'Run history' }).getByRole('button', { name: 'Open', exact: true })
  await expect(open).toHaveCount(1)
  await open.click()
  await expect(page.locator('.view[data-view="results"]')).toBeVisible()
  await expect(page.getByRole('tablist', { name: 'Results' })).toBeVisible()
}

async function waitProbes(page: Page, n: number): Promise<void> {
  await expect
    .poll(() => page.evaluate(() => (window as unknown as { __manualProbes?: number }).__manualProbes ?? 0), { timeout: 10 * 60_000 })
    .toBeGreaterThanOrEqual(n)
  // The inspector's answer drawn.
  await page.waitForTimeout(600)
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

async function tab(page: Page, id: string): Promise<void> {
  const t = page.locator(`#tab-${id}`)
  await expect.soft(t, `tab ${id}`).toBeVisible()
  if ((await t.count()) === 0) return
  await t.click()
  await page.waitForTimeout(800)
}

test.afterAll(() => {
  if (SHOTS) writeFileSync(join(SHOTS, 'runs.json'), JSON.stringify(log, null, 2))
})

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
  await expect.soft(page.getByText('Checks before the run')).toBeVisible()
  await shot(page, 'manual-01-setup')

  // manual-02: the run with one tolerance for every analyser (Advanced): the
  // example's ion-trap MS2 read at 20 ppm.
  await toStep(page, 'Settings')
  const adv = page.locator('details.advanced > summary')
  if ((await adv.getAttribute('aria-expanded')) !== 'true') await adv.click()
  const closed = page.locator('details.advanced details:not([open]) > summary:visible')
  for (let k = 0; k < 80 && (await closed.count()) > 0; k++) await closed.first().click()
  const uniform = page.locator('#p-uniform_tolerance')
  await expect(uniform).toBeVisible()
  await uniform.check()
  const callUniform = await currentCall(page)
  await uniform.uncheck()
  await page.locator('details.advanced > summary').click()

  // manual-03/04: Ion trap CID 0.5 Da and the example's FASTA as Filter database.
  await toStep(page, 'Inputs')
  await page.locator('#instrument').selectOption('iontrap-cid')
  await page.getByRole('combobox', { name: 'Add optional input' }).selectOption('fasta')
  await page.locator('#p-fasta').fill(EX_FASTA)
  await page.locator('#p-fasta').press('Tab')
  await page.waitForTimeout(500)
  const callTags = await currentCall(page)

  const uniformRun = await realRun(page, 'example-uniform', { ...callUniform, workflow: callUniform.workflow ?? 'export-tags' }, EX_DIR)
  const tagsRun = await realRun(page, 'example-fasta', { ...callTags, workflow: callTags.workflow ?? 'export-tags' }, EX_DIR)

  await openFromHistory(page, uniformRun)
  const after = page.locator('section.after-run')
  await expect.soft(after, 'Checks after the run').toBeVisible()
  await shot(page, 'manual-02-checks-after-run', (await after.count()) > 0 ? 'section.after-run' : undefined)

  await openFromHistory(page, tagsRun)
  await tab(page, 'tags')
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
  await expect.soft(page.getByText('Alignment on the database')).toBeVisible()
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
  const call = await currentCall(page)

  const survey = await realRun(page, 'pxd000001-characterize', { ...call, workflow: call.workflow ?? 'characterize' }, PXD_DIR)
  await openFromHistory(page, survey)
  await tab(page, 'overview')
  await expect.soft(page.locator('#tabpanel')).toContainText('Main result')
  await shot(page, 'manual-06-overview')
  await tab(page, 'species')
  await shot(page, 'manual-07-species')
  await tab(page, 'digest')
  await shot(page, 'manual-08-digest')
  // Help (F1) beside the Overview.
  await tab(page, 'overview')
  await page.keyboard.press('F1')
  await expect.soft(page.getByRole('button', { name: 'Close Help' })).toBeVisible()
  await page.waitForTimeout(600)
  await shot(page, 'manual-09-help')
})
