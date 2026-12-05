// Real-output replay (doc/TEST-SPEC.md 6.3): the GUI's views checked against
// files the real CLI wrote on this machine, on the e2e build (Playwright).
//
// test/spec/specrun.py --replay-out DIR copies each passed case marked
// `replay:` (one per workflow, plus the outputs no workflow writes by
// default) with replay.json: its argv, its workflow and its outputs by
// option. Each run here becomes a History record of the simulated backend,
// whose files are those real files; History > Open shows it as the app shows
// any finished run (useRun showRecord). The oracle (oracle.mjs) then says
// which views must exist and which numbers they must show, and its probe
// walks the Results view to check them. On macOS, where WKWebView has no
// WebDriver, this is how the views are checked against genuine outputs; on
// Linux and Windows visibility.test.mjs does the same on the real app.
//
//   python3 test/spec/specrun.py --fastag <FASTag> --tier fast --replay-out /tmp/replay
//   cd gui && npm run build:e2e && REPLAY_DIR=/tmp/replay npx playwright test -c e2e-real
import { test, expect, type Page } from '@playwright/test'
import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs'
import { join } from 'node:path'
import { argvDiff, compareNumbers, expectedViews, KNOWN_GAPS, normalizeArgv, PENDING_DECISIONS, PROBE, readTsv, SPECIES_DISPLAY_MIN, speciesEvidence } from './oracle.mjs'
import { spawnSync } from 'node:child_process'
import { parseSpecies } from '../src/results/species'
import { fileURLToPath } from 'node:url'

const DIR = process.env.REPLAY_DIR ?? ''
const runs = DIR && existsSync(DIR) ? readdirSync(DIR).filter((d) => existsSync(join(DIR, d, 'replay.json'))).sort() : []
const manifest = JSON.parse(readFileSync(fileURLToPath(new URL('../src/params.generated.json', import.meta.url)), 'utf8')) as { params: { name: string; type: string }[] }
const TYPE = new Map(manifest.params.map((p) => [p.name, p.type]))

interface Replay {
  case: string
  workflow: string
  input: string | null
  argv: string[]
  outputs: Record<string, string>
  version: string
  gui_ref?: string | null
}

/// The run's parameters as the GUI records them (useRun: the request's
/// params): each -option with its value, a switch as true, a list as a list.
function paramsOf(argv: string[]): Record<string, unknown> {
  const p: Record<string, unknown> = {}
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i]
    if (!/^-[a-z_]/.test(a)) continue
    const name = a.slice(1)
    const vals: string[] = []
    while (i + 1 < argv.length && !/^-[a-z_]/.test(argv[i + 1])) vals.push(argv[++i])
    const t = TYPE.get(name)
    p[name] = t === 'bool' ? true : t === 'string-list' ? vals : (vals[0] ?? '')
  }
  delete p['in']
  delete p['out']
  return p
}

function tsv(text: string): { columns: string[]; rows: string[][] } {
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  return { columns: (lines.shift() ?? '').split('\t'), rows: lines.map((l) => l.split('\t')) }
}

/// The lines of a run's log its History record keeps (history.rs
/// summary_of_log): no per-spectrum warning, no empty line, the first and the
/// last 200 of more than 400.
function keptLines(log: string): string[] {
  const kept = log.split(/\r?\n/).filter((l) => !l.startsWith('Warning: spectrum ') && l.trim() !== '')
  return kept.length <= 400 ? kept : [...kept.slice(0, 200), ...kept.slice(-200)]
}

/// Load replay @p id into the simulated backend as one finished run.
async function load(page: Page, id: string): Promise<{ man: Replay; dir: string; outputs: Record<string, string> }> {
  const man = JSON.parse(readFileSync(join(DIR, id, 'replay.json'), 'utf8')) as Replay
  const cwd = `/replay/${id}`
  const reports: Record<string, string> = {}
  const tables: Record<string, { columns: string[]; rows: string[][] }> = {}
  const species: Record<string, unknown> = {}
  for (const f of readdirSync(join(DIR, id))) {
    if (f.startsWith('_') || f === 'replay.json' || statSync(join(DIR, id, f)).isDirectory()) continue
    const text = readFileSync(join(DIR, id, f), 'utf8')
    reports[`${cwd}/${f}`] = text
    if (/\.tsv$/i.test(f)) tables[`${cwd}/${f}`] = tsv(text)
    if (/species\.tsv$/i.test(f)) species[`${cwd}/${f}`] = parseSpecies(text, `${cwd}/${f}`) ?? { path: `${cwd}/${f}`, taxa: [] }
  }
  const tagsRel = man.outputs['out'] ?? 'run.tags.tsv'
  const tagsText = reports[`${cwd}/${tagsRel}`] ?? ''
  const tags = tsv(tagsText)
  const stdout = readFileSync(join(DIR, id, '_stdout.txt'), 'utf8')
  const ntags = /^\d+ MS2 spectra, (\d+) tags/m.exec(stdout)
  const params = paramsOf(man.argv)
  // The snapshot of the input check the app records as a run starts (#172,
  // owner decision 18), from the real CLI's -probe_input of the run's input
  // (specrun.py _probe.jsonl); none when there is no probe output.
  const probePath = join(DIR, id, '_probe.jsonl')
  const probeLines = existsSync(probePath) ? readFileSync(probePath, 'utf8').split('\n').filter((l) => l.trim().startsWith('{')).map((l) => JSON.parse(l)) : []
  const sp = probeLines.find((o) => o.record === 'spectra')
  const fileFormat = probeLines.find((o) => o.record === 'probe')?.file_format
  const inputCheck =
    sp && sp.ms2_probed > 0
      ? { input: `/replay-in/${man.input}`, ...(fileFormat ? { format: fileFormat } : {}), probed: sp.ms2_probed, centroid: sp.ms2_centroid, profile: sp.ms2_profile, unknown: sp.ms2_type_unknown ?? 0 }
      : null
  const record = {
    id: `replay-${id}`,
    input: `/replay-in/${man.input}`,
    outputs: Object.values(man.outputs).map((rel) => `${cwd}/${rel}`),
    cwd,
    argv: ['/e2e/FASTag', ...man.argv],
    status: 'ok',
    exitCode: 0,
    message: null,
    start: Date.now() - 2000,
    end: Date.now() - 1000,
    cleanup: { removed: [], renamed: [], failed: [] },
    params,
    tags: ntags ? Number(ntags[1]) : tags.rows.length,
    workflow: man.workflow,
    // The log lines the record keeps for its Overview (history.rs
    // summary_of_log, D-02): no per-spectrum warnings, at most 400.
    summary: keptLines(stdout),
    ...(inputCheck ? { inputCheck } : {})
  }
  await page.goto('/?fixture=default')
  await page.waitForFunction(() => !!window.__fastagE2E)
  await page.evaluate(
    ({ record, reports, tables, species, tags, tagsText, tagsPath }) => {
      const m = window.__fastagE2E!.mock as unknown as Record<string, any>
      m.history = [record]
      Object.assign(m.reportFiles, reports)
      Object.assign(m.tables, tables)
      Object.assign(m.speciesFiles, species)
      m.resultsColumns = tags.columns
      m.resultsRows = tags.rows
      m.tagsFiles[tagsPath] = tagsText
    },
    { record, reports, tables, species, tags, tagsText, tagsPath: `${cwd}/${tagsRel}` }
  )
  // History > Open, as a user opens a finished run.
  await page.locator('nav[aria-label="Views"] button[data-view="history"]').click()
  const open = page.getByRole('table', { name: 'Run history' }).getByRole('button', { name: 'Open', exact: true })
  await expect(open).toHaveCount(1)
  await open.click()
  await expect(page.locator('.view[data-view="results"]')).toBeVisible()
  await expect(page.getByRole('tablist', { name: 'Results' })).toBeVisible()
  const outputs: Record<string, string> = {}
  for (const [param, rel] of Object.entries(man.outputs)) outputs[param] = join(DIR, id, rel)
  return { man, dir: join(DIR, id), outputs }
}

type Probe = { ok: boolean; where: string | null; why: string | null; seen: Record<string, unknown>; tabs: string[] }

async function probe(page: Page, e: unknown, path: string): Promise<Probe> {
  // The page sees the run's paths (/replay/<case>/<file>), not this machine's.
  const ex = { ...(e as Record<string, unknown>), path, name: path.replace(/^.*[\\/]/, '') }
  return page.evaluate(`(async function () { ${PROBE} }).apply(null, [${JSON.stringify(ex)}])`) as Promise<Probe>
}

/// Every output visible, every number equal: the failures, as text.
async function check(page: Page, id: string, outputs: Record<string, string>): Promise<{ problems: string[]; found: Record<string, string | null>; known: string[] }> {
  const problems: string[] = []
  const known: string[] = []
  const found: Record<string, string | null> = {}
  const gaps = KNOWN_GAPS as Record<string, string>
  const evidence = speciesEvidence(readFileSync(join(DIR, id, '_stdout.txt'), 'utf8'))
  for (const e of expectedViews(outputs).map((x) => ({ ...x, evidence }))) {
    const r = await probe(page, e, `/replay/${id}/${e.name}`)
    found[e.param] = r.ok ? r.where : null
    if (gaps[e.param]) {
      // Only the documented symptom is the known defect; a broken tab or
      // probe is a failure of its own.
      if (r.ok) problems.push(`${e.param} is visible now (${r.where}): remove it from KNOWN_GAPS (${gaps[e.param]})`)
      else if (!/^no tab shows /.test(r.why ?? '')) problems.push(`${e.param}: ${r.why} (not the known defect's symptom)`)
      else known.push(`${e.param} (${e.name}): ${r.why} [known defect ${gaps[e.param]}]`)
      continue
    }
    if (!r.ok) {
      problems.push(`${e.param} (${e.name}) is not visible: ${r.why}`)
      continue
    }
    problems.push(...compareNumbers(e, r.seen))
  }
  return { problems, found, known }
}

/// The workflows a replay must cover: one real run of each (the CLI cases
/// marked replay: in test/spec/matrix.yaml).
const WORKFLOWS = ['export-tags', 'run-qc', 'mass-shift', 'species', 'db-reduction', 'triage', 'characterize']

test.describe('real-output replay', () => {
  test('replay set: a real run of every workflow (export-tags, run-qc, mass-shift, species, db-reduction, triage, characterize)', () => {
    const have = new Set(runs.map((id) => (JSON.parse(readFileSync(join(DIR, id, 'replay.json'), 'utf8')) as Replay).workflow))
    const missing = WORKFLOWS.filter((w) => !have.has(w))
    if (!runs.some((id) => id.includes('extras'))) missing.push('the extra outputs (cli.out.extras)')
    const refs = new Set(runs.map((id) => (JSON.parse(readFileSync(join(DIR, id, 'replay.json'), 'utf8')) as Replay).gui_ref).filter(Boolean))
    for (const w of WORKFLOWS) if (!refs.has(w)) missing.push(`the GUI reference run (gui_ref) of ${w}`)
    expect(missing, `no replay of ${missing.join(', ')} under ${DIR} (did their CLI cases fail or skip?)`).toEqual([])
  })

  test.skip(!DIR, 'REPLAY_DIR names the --replay-out folder of test/spec/specrun.py')
  test.skip(!!DIR && runs.length === 0, `no replay.json under ${DIR}`)

  for (const id of runs) {
    const man = JSON.parse(readFileSync(join(DIR, id, 'replay.json'), 'utf8')) as Replay
    const what = id.includes('extras') ? 'extra outputs' : man.workflow
    test(`${what}: every output visible, numbers equal the files (${id})`, async ({ page }, info) => {
      const { outputs } = await load(page, id)
      const { problems, found, known } = await check(page, id, outputs)
      for (const k of known) info.annotations.push({ type: 'known defect', description: k })
      await info.attach('visibility.json', { body: JSON.stringify({ case: id, workflow: man.workflow, found, problems, known }, null, 2), contentType: 'application/json' })
      expect(problems, problems.join('\n')).toEqual([])
    })
  }

  // Known defect D-02 (output/test-spec/DEFECTS.md): a run opened from History
  // has no log, so its Overview says "MS2 spectra: not in the log (no summary
  // line)" for a run that printed one. The test asserts the defect's own
  // symptom, so anything else that breaks (History > Open, the Overview)
  // fails it, and so does the fix: then assert the MS/MS count instead.
  test('Overview of a real run opened from History: its figures from the files and its kept log (D-02, fixed by PR #165)', async ({ page }) => {
    const id = runs.find((r) => r.includes('w7.characterize')) ?? runs[0]
    test.skip(!id, 'no replay')
    await load(page, id)
    const ov = page.locator('#tab-overview')
    await expect(ov).toBeVisible()
    await ov.click()
    const panel = page.locator('#tabpanel')
    await expect(panel.getByRole('heading', { level: 2 })).toContainText('Overview')
    await expect(panel).not.toContainText('Asked for, but not written')
    // The figures that come from the reports are there (the species tile).
    await expect(panel).toContainText('Species (genus level)')
    // And those of the log the record kept (D-02): the MS2 count of its summary line.
    const ms2 = /^(\d+) MS2 spectra, \d+ tags/m.exec(readFileSync(join(DIR, id!, '_stdout.txt'), 'utf8'))
    expect(ms2, 'the run printed no summary line').not.toBeNull()
    await expect(panel).not.toContainText('not in the log (no summary line)')
    await expect(panel).toContainText(Number(ms2![1]).toLocaleString('en-US'))
  })

  // The owner's decisions (output/ui-test-1.16.5/DECISIONS.md), one test each:
  // a decision main does not implement yet (PENDING_DECISIONS) is annotated
  // 'pending decision' and reported as pending by test/spec/coverage.py,
  // never as a pass.
  const decision = (info: { annotations: { type: string; description?: string }[] }, name: string, ok: boolean, what: string): void => {
    if ((PENDING_DECISIONS as Record<string, boolean>)[name]) info.annotations.push({ type: 'pending decision', description: `${name}: ${ok ? 'already holds' : 'not yet'}: ${what}` })
    else expect(ok, what).toBe(true)
  }
  test('decision 1a: the species ranking reads "too little evidence" below the 200-spectrum cutoff', async ({ page }, info) => {
    const sp = runs.find((r) => r.includes('w7.characterize'))
    test.skip(!sp, 'no characterize replay')
    const evidence = speciesEvidence(readFileSync(join(DIR, sp!, '_stdout.txt'), 'utf8'))
    expect(evidence, 'the run printed no "Species: N spectra contributed taxon evidence" line').not.toBeNull()
    await load(page, sp!)
    await page.locator('#tab-species').click()
    const text = await page.locator('#tabpanel').innerText()
    const below = evidence! < SPECIES_DISPLAY_MIN
    decision(info, 'speciesDisplay', below === /too little evidence/i.test(text), `${evidence} spectra contributed (cutoff ${SPECIES_DISPLAY_MIN}): "too little evidence" ${below ? 'must' : 'must not'} show`)
  })
  test('decision 1b: no search database is suggested from the species ranking', async ({ page }, info) => {
    const sp = runs.find((r) => r.includes('w7.characterize'))
    test.skip(!sp, 'no characterize replay')
    await load(page, sp!)
    await page.locator('#tab-overview').click()
    const ov = await page.locator('#tabpanel').innerText()
    // No suggestion block at all holds too (Characterize shows none). With
    // one, the database row's value (overview.ts: "<organism> proteome" only
    // from the decoy call, else "not suggested"), not words in its note:
    // the fixture's species evidence is below the 200-spectrum cutoff.
    const settings = ov.split(/Suggested search settings/)[1]
    const row = settings == null ? null : (/^database\b[^\n]*/im.exec(settings)?.[0] ?? '')
    decision(info, 'noDatabaseFromRanking', row == null || /^database\s+not suggested\b/i.test(row), `the suggested database is "${(row ?? '').replace(/\s+/g, ' ')}"`)
  })
  test('decision 2: Run QC gives no verdict and says whether the spectra are profile or centroided', async ({ page }, info) => {
    const qc = runs.find((r) => r.includes('w2.qc'))
    test.skip(!qc, 'no QC replay')
    await load(page, qc!)
    await page.locator('#tab-qc').click()
    // Read once the report and the input check have answered.
    await expect(page.locator('#tabpanel .qc-strip')).toBeVisible()
    await expect(page.locator('#tabpanel')).not.toContainText(/Reading…/)
    const text = await page.locator('#tabpanel').innerText()
    // An affirmative verdict, not the page's own "not a verdict" line.
    const verdict = /\b(verdict:|run (passes|fails|passed|failed)|(good|poor|bad|acceptable|unusable|excellent) (run|quality)|quality: (good|poor|bad|excellent))/i.exec(text)
    decision(info, 'qcNoVerdict', !verdict && /not a verdict/i.test(text), verdict ? `the QC page gives a verdict: "${verdict[0]}"` : 'the QC page lacks its "How to read this … not a verdict" line')
    // The spectrum-type statement itself (results/qcModel.ts), not the words
    // in the how-to-read line. The fixture is centroided mzML, for which the
    // CLI counts no profile MS2 (only mzPeak with Profile picking): the page
    // says it from the snapshot of the input check at run start (#172,
    // owner decision 18), "Centroided (input check at run start)".
    const kind =
      /(Centroided|Profile and centroided|Profile \(input check at run start\)|Profile or centroided: none of the|Read as centroided|Profile, centroided before tagging|Profile: [\d,]+|Not marked as profile|Profile or centroided: not counted for this run)/.exec(text)?.[0] ?? null
    expect(kind, 'the QC page makes no profile-or-centroided statement').not.toBeNull()
    // The fixture is centroided mzML with its real probe (_probe.jsonl): the
    // page must say it from the record's snapshot, not fall back to "not counted".
    decision(info, 'qcProfileCentroid', kind === 'Centroided' && /Centroided \(input check at run start\)/.test(text), `the QC page says "${kind}" for centroided spectra`)
  })

  test('theme: every view of a real run renders in dark and light', async ({ page }) => {
    const id = runs.find((r) => r.includes('w3')) ?? runs[0]
    test.skip(!id, 'no replay')
    for (const scheme of ['dark', 'light'] as const) {
      await page.emulateMedia({ colorScheme: scheme })
      const { outputs } = await load(page, id)
      const { problems } = await check(page, id, outputs)
      expect(problems, `${scheme}: ${problems.join('\n')}`).toEqual([])
      const bg = await page.evaluate(() => getComputedStyle(document.body).backgroundColor)
      expect(bg, `${scheme} body background`).not.toBe('')
    }
  })

  test('window 960x600: every output still reachable, no sideways scroll', async ({ page }) => {
    const id = runs.find((r) => r.includes('w6')) ?? runs[0]
    test.skip(!id, 'no replay')
    await page.setViewportSize({ width: 960, height: 600 })
    const { outputs } = await load(page, id)
    const { problems } = await check(page, id, outputs)
    expect(problems, problems.join('\n')).toEqual([])
    const sideways = await page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth)
    expect(sideways, 'horizontal overflow at 960 px').toBeLessThanOrEqual(1)
  })

  test('accessible names: every control of a real run’s Results has a name', async ({ page }) => {
    const id = runs.find((r) => r.includes('w5')) ?? runs[0]
    test.skip(!id, 'no replay')
    await load(page, id)
    const tabs = await page.locator('[role=tablist][aria-label="Results"] [role=tab]').all()
    const unnamed: string[] = []
    for (const t of tabs) {
      const label = (await t.textContent())?.trim()
      await t.click()
      const bad = await page.evaluate(() =>
        [...document.querySelectorAll('#tabpanel button, #tabpanel input, #tabpanel select, #tabpanel [role=tab]')]
          .filter((el) => (el as HTMLElement).getClientRects().length > 0)
          .filter((el) => {
            const name = (el.getAttribute('aria-label') || el.getAttribute('title') || (el as HTMLElement).innerText || '').trim()
            const labelled = el.id && document.querySelector(`label[for="${el.id}"]`)
            const wrapped = el.closest('label')
            return !name && !labelled && !wrapped && !el.getAttribute('aria-labelledby')
          })
          .map((el) => el.outerHTML.slice(0, 120))
      )
      unnamed.push(...bad.map((b) => `${label}: ${b}`))
    }
    expect(unnamed, unnamed.join('\n')).toEqual([])
  })
})

// The Setup task tile of each workflow (setup/tasks.ts label), for the live replay.
const TASK_LABEL: Record<string, string> = {
  'export-tags': 'Generate tags',
  'run-qc': 'Run QC',
  'mass-shift': 'Mass-shift survey',
  species: 'Species',
  'db-reduction': 'Database reduction',
  triage: 'Identifiability triage',
  characterize: 'Characterize a run'
}
// Workflows that read a protein database: typed into its field (#p-recon_fasta).
const NEEDS_FASTA = new Set(['mass-shift', 'db-reduction'])

/// The outputs a run request writes, as fastag.rs resolves them (the same
/// rules as testing/mockBridge.ts mockOutputs): relative names beside the
/// input, the switched reports derived from -out.
function resolveOutputs(call: { in: string; out: string; params: Record<string, unknown> }): Record<string, string> {
  const dir = call.in.slice(0, call.in.lastIndexOf('/') + 1)
  const abs = (p: string): string => (p.startsWith('/') ? p : dir + p)
  const out = abs(call.out)
  const stem = out.replace(/\.[^./]+$/, '')
  const o: Record<string, string> = { out }
  // 1.21: auto is the path the CLI derives from -out; either census path brings the other (until 1.20 the switches did).
  const derived: Record<string, string> = { species_out: '.species.tsv', glyco_out: '.glyco.tsv', census_out: '.census.tsv', census_summary_out: '.census_summary.tsv' }
  for (const [n, t] of TYPE) {
    const v = typeof call.params[n] === 'string' ? String(call.params[n]).trim() : ''
    if (t !== 'output-file' || n === 'out' || !v) continue
    o[n] = v === 'auto' && derived[n] ? `${stem}${derived[n]}` : abs(v)
  }
  const census = call.params['census'] === true || !!o.census_out || !!o.census_summary_out
  if (call.params['species'] === true && !o.species_out) o.species_out = `${stem}.species.tsv`
  if (call.params['glyco'] === true && !o.glyco_out) o.glyco_out = `${stem}.glyco.tsv`
  if (census && !o.census_out) o.census_out = `${stem}.census.tsv`
  if (census && !o.census_summary_out) o.census_summary_out = `${stem}.census_summary.tsv`
  // -params_out (1.21, Q28): the app's own file of every run, which no CLI case writes.
  delete o.params_out
  return o
}

test.describe('live replay: a run started in Setup plays the real CLI log and files', () => {
  test.skip(!DIR, 'REPLAY_DIR names the --replay-out folder of test/spec/specrun.py')
  for (const id of runs) {
    const man = JSON.parse(readFileSync(join(DIR, id, 'replay.json'), 'utf8')) as Replay
    if (!man.gui_ref) continue
    const label = TASK_LABEL[man.workflow]
    if (!label) throw new Error(`no Setup task for the workflow ${man.workflow} of ${id}`)
    test(`live ${man.workflow}: Setup asks for the outputs the CLI case writes; Overview and every view show the files (${id})`, async ({ page }, info) => {
      // fixture=slow: the simulated CLI never ends a run on its own; this
      // test sends the real log and the end.
      await page.goto('/?fixture=slow')
      await page.waitForFunction(() => !!window.__fastagE2E)
      const tile = page.locator('button.task-tile', { has: page.locator('.task-tile-label', { hasText: new RegExp(`^${label}$`) }) })
      await tile.click()
      await page.getByRole('button', { name: `Continue with ${label} ›` }).click()
      await page.getByRole('button', { name: 'Choose file…' }).click()
      if (NEEDS_FASTA.has(man.workflow)) {
        const db = man.argv[man.argv.indexOf('-recon_fasta') + 1]
        await page.locator('#p-recon_fasta').fill(`/data/${db.replace(/^.*[\\/]/, '')}`)
      }
      await page.locator('nav[aria-label="Setup steps"] button[data-step-btn="4"]').click()
      await expect(page.locator('#out-name')).toHaveValue('run01')
      await page.locator('button[data-run]').click()
      await page.waitForFunction(() => (window.__fastagE2E!.mock.runCalls.length ?? 0) > 0)
      const call = (await page.evaluate(() => {
        const m = window.__fastagE2E!.mock
        return { ...m.runCalls[m.runCalls.length - 1], id: m.lastRunId }
      })) as unknown as { in: string; out: string; params: Record<string, unknown>; id: number }
      const gui = resolveOutputs(call)
      // The workflow's outputs in the GUI are the CLI case's, option by option.
      const want = Object.keys(man.outputs).sort()
      const asked = Object.keys(gui).sort()
      expect(asked, `GUI ${man.workflow} asks for ${asked.join(', ')}; the CLI case writes ${want.join(', ')}`).toEqual(want)
      // And with the same settings (CLI-X-06): the argv the run starts (the
      // request as build_args spells it) against the CLI case's argv.
      // BUILD_ARGS: the shipped Rust builder (src-tauri example build_args),
      // which gui-matrix.yml builds; without it a JavaScript spelling of it.
      let guiArgv: string[] = []
      if (process.env.BUILD_ARGS) {
        const r = spawnSync(process.env.BUILD_ARGS, [], { input: JSON.stringify({ in: call.in, out: call.out, params: call.params }), encoding: 'utf8' })
        expect(r.status, `build_args: ${r.stderr}`).toBe(0)
        guiArgv = JSON.parse(r.stdout) as string[]
        info.annotations.push({ type: 'argv', description: 'from the Rust build_args' })
      } else {
        guiArgv = ['-in', call.in, '-out', call.out]
        for (const [n, v] of Object.entries(call.params)) {
          if (v === true) guiArgv.push(`-${n}`)
          else if (Array.isArray(v)) {
            const items = v.map(String).filter((x) => x.trim() !== '')
            if (items.length) guiArgv.push(`-${n}`, ...items)
          } else if ((typeof v === 'string' && v.trim() !== '') || typeof v === 'number') guiArgv.push(`-${n}`, String(v).trim())
        }
      }
      // -in: the replay's spectra are a virtual /data path; the CLI case read the fixture.
      const diff = argvDiff(normalizeArgv(guiArgv, manifest, undefined, ['in']), normalizeArgv(man.argv, manifest, undefined, ['in']))
      expect(diff, `the GUI's ${man.workflow} run and ${id} differ:\n${diff.join('\n')}`).toEqual([])
      // The real files where the GUI's run reply names them.
      const reports: Record<string, string> = {}
      const tables: Record<string, { columns: string[]; rows: string[][] }> = {}
      const species: Record<string, unknown> = {}
      for (const [param, path] of Object.entries(gui)) {
        const text = readFileSync(join(DIR, id, man.outputs[param]), 'utf8')
        reports[path] = text
        if (/\.tsv$/i.test(path)) tables[path] = tsv(text)
        if (param === 'species_out') species[path] = parseSpecies(text, path) ?? { path, taxa: [] }
      }
      const tagsText = reports[gui.out]
      const log = ['_stderr.txt', '_stdout.txt'].flatMap((f) => readFileSync(join(DIR, id, f), 'utf8').split(/\r?\n/)).filter((l) => l.trim() !== '')
      await page.evaluate(
        ({ reports, tables, species, tags, tagsText, tagsPath, log, id }) => {
          const m = window.__fastagE2E!.mock as unknown as Record<string, any>
          Object.assign(m.reportFiles, reports)
          Object.assign(m.tables, tables)
          Object.assign(m.speciesFiles, species)
          m.resultsColumns = tags.columns
          m.resultsRows = tags.rows
          m.tagsFiles[tagsPath] = tagsText
          for (const l of log) m.emitEvent(id, { kind: 'log', lines: [[l, true]] })
          m.emitEvent(id, { kind: 'progress', done: 1, total: 1 })
          m.emitDone({ runId: id, ok: true, code: 0 })
        },
        { reports, tables, species, tags: tsv(tagsText), tagsText, tagsPath: gui.out, log, id: call.id }
      )
      await expect(page.locator('.view[data-view="results"]')).toBeVisible({ timeout: 15_000 })
      // Overview: the log's MS2 count, and nothing asked for is missing.
      await page.locator('#tab-overview').click()
      const panel = page.locator('#tabpanel')
      const ms2 = /^(\d+) MS2 spectra/m.exec(readFileSync(join(DIR, id, '_stdout.txt'), 'utf8'))?.[1]
      if (ms2) await expect(panel).toHaveText(new RegExp(`(^|[^\\d,.])${Number(ms2).toLocaleString('en-US').replace(',', '\\,')}([^\\d,.]|$)`))
      await expect(panel).not.toContainText('Asked for, but not written')
      await expect(panel).not.toContainText('not in the log')
      // Every output visible, every number equal (the GUI's paths).
      const problems: string[] = []
      for (const e of expectedViews(Object.fromEntries(Object.entries(gui).map(([k]) => [k, join(DIR, id, man.outputs[k])])))) {
        const r = await probe(page, e, gui[e.param])
        const gap = (KNOWN_GAPS as Record<string, string>)[e.param]
        if (gap) {
          if (r.ok) problems.push(`${e.param} is visible now (${r.where}): remove it from KNOWN_GAPS (${gap})`)
          else if (!/^no tab shows /.test(r.why ?? '')) problems.push(`${e.param}: ${r.why} (not the known defect's symptom)`)
          else info.annotations.push({ type: 'known defect', description: `${e.param}: ${r.why} [${gap}]` })
          continue
        }
        if (!r.ok) problems.push(`${e.param} not visible: ${r.why}`)
        else problems.push(...compareNumbers(e, r.seen))
      }
      await info.attach('live.json', { body: JSON.stringify({ case: id, call, gui, problems }, null, 2), contentType: 'application/json' })
      expect(problems, problems.join('\n')).toEqual([])
    })
  }
})
