// The output-visibility oracle (doc/TEST-SPEC.md 7.4, GUI-V-01, GUI-N-*).
//
// From the outputs of one run (CLI option name -> file), it says where the
// GUI must show each one: a Results tab, a segment or section of it, or a
// file row with Reveal / Open (ProductFiles.tsx). From the files themselves
// it derives the numbers the GUI must show (row totals, QC value count, the
// top taxon). PROBE is a script both drivers run in the page (Playwright's
// page.evaluate and WebDriver's execute/async): it walks the Results view as
// a user would (clicks the tab, the segment) and reports what it found, so
// the oracle is the same on the e2e build and on the real app.
//
// No dependency beyond Node: the replay spec (Playwright) and the tauri-driver
// spec (node --test) both import it. oracle.test.mjs checks that every output
// option of the manifest and every product of gui/src/setup/products.ts has
// an entry here.
import { readFileSync } from 'node:fs'
import { basename } from 'node:path'

/// Where each output option must be visible. tab: the Results tab id
/// (results/tileLinks.ts TAB_LABEL); segment: a button of the tab's Table
/// switch (ReconView); section: an element id inside the tab; text: a text
/// the tab must show (a disclosure's summary); file: shown as a file row
/// (ProductFiles: Reveal… and Open with default app); count: the number
/// check of numbers() that applies.
export const OUTPUT_VIEWS = {
  out: { tab: 'results', label: 'Tags', count: 'tags' },
  qc_out: { tab: 'qc', label: 'QC report', count: 'qc' },
  recon_out: { tab: 'recon', segment: 'Placements', label: 'Tag placements', count: 'recon' },
  delta_out: { tab: 'recon', segment: 'Mass-shift table', label: 'Mass-shift table', count: 'delta' },
  // mzTab is a table of its own; idXML and mzid are file rows (ReconView).
  recon_id_out: { tab: 'recon', segment: 'Identifications (mzTab)', fileIf: /\.(idxml|mzid)$/i, label: 'Placements as identifications' },
  delta_spectra_out: { tab: 'recon', text: 'Spectra per mass shift', label: 'Spectra per mass shift' },
  delta_counts_out: { tab: 'recon', text: 'Mass-shift accounting', label: 'Mass-shift accounting' },
  massgap_out: { tab: 'digest', section: 'dg-gap', label: 'Mass-gap report' },
  species_out: { tab: 'species', label: 'Species report', count: 'species' },
  shortlist_out: { tab: 'shortlist', label: 'Protein shortlist', count: 'table' },
  fasta_out: { tab: 'shortlist', file: true, label: 'Reduced FASTA' },
  search_config_out: { tab: 'shortlist', file: true, label: 'Search-engine configuration' },
  census_out: { tab: 'triage', label: 'Identifiability table', count: 'table', unless: 'census_sorted_out' },
  census_sorted_out: { tab: 'triage', label: 'Spectra ranked by identifiability', count: 'table' },
  census_summary_out: { tab: 'triage', text: 'Run summary of the identifiability table', label: 'Identifiability summary' },
  digest_out: { tab: 'digest', section: 'dg-digest', label: 'Digest report' },
  label_out: { tab: 'digest', section: 'dg-label', label: 'Label report' },
  alkylation_out: { tab: 'digest', section: 'dg-alk', label: 'Alkylation report' },
  glyco_out: { tab: 'glyco', label: 'Glycopeptide report', count: 'table' },
  // A Digest section of its own since PR #164 (B-1 of the 1.16.5 UI test).
  check_header_out: { tab: 'digest', section: 'dg-charge', label: 'Precursor charge check' },
  // A file row under the Tags table (PR #164, D-01): reachable anywhere.
  // Reveal only: the app opens no mzML or mzPeak with another app
  // (reveal.rs may_open).
  out_spectra: { anywhere: true, revealOnly: true, label: 'Spectra with tags' }
}

/// Outputs the GUI is known not to show yet (output/test-spec/DEFECTS.md):
/// the specs report them as known defects instead of failing, and fail when
/// one becomes visible, so the entry is removed with the fix.
export const KNOWN_GAPS = {}
// D-01 (-out_spectra, -check_header_out, -alkylation_tags_out) is fixed by
// PR #164 on the integration branch of the 1.16.5 GUI fixes; 1.21 removed
// -alkylation_tags_out (-alkylation_out writes the same rows).

/// The owner's GUI decisions (output/ui-test-1.16.5/DECISIONS.md, 2026-11-29)
/// that a tree does not implement yet. While one is pending, replay.spec.ts
/// records what the page shows instead of failing. None is pending since
/// #172 (1.16.7): the QC page says the input check's spectrum types.
///   speciesDisplay: below SPECIES_DISPLAY_MIN spectra the ranking shows
///     "too little evidence" (decision 1; the GUI's 1,000 cutoff goes)
///   noDatabaseFromRanking: no search database is suggested from a ranking (1)
///   qcProfileCentroid: the QC page says whether the spectra are profile or
///     centroided (2). For mzML the CLI counts profile MS2 only on mzPeak
///     with Profile picking; the page says it from the snapshot of the input
///     check the run was started with (#172, owner decision 18)
/// Decision 2's "no verdict" holds on main too and is checked strictly.
export const PENDING_DECISIONS = { speciesDisplay: false, noDatabaseFromRanking: false, qcProfileCentroid: false }
/// The CLI species call's cutoff, the one display rule of decision 1.
export const SPECIES_DISPLAY_MIN = 200

/// Output options a run of the app writes nothing to.
export const NOT_WRITTEN = {
  // -qc_merge is a command-line mode that tags nothing; the app never runs it (hidden, paramUi.ts).
  qc_merge_out: 'written only by the command-line -qc_merge mode, which the app does not run',
  qc_merge_tsv: 'written only by the command-line -qc_merge mode, which the app does not run',
  qc_dips_out: 'written only with the command-line -qc_monitor, which the app does not offer',
  // 1.21 (Q28): the parameters of the run, which the app writes on every run; Results does not show them
  // (History keeps the run).
  params_out: 'the parameters of the run (an INI beside the tags table); History keeps the run'
}

/// The expectations for the outputs of one run (@p outputs: option -> path).
export function expectedViews(outputs) {
  const list = []
  for (const [param, path] of Object.entries(outputs)) {
    if (!path || NOT_WRITTEN[param]) continue
    const v = OUTPUT_VIEWS[param]
    if (!v) {
      list.push({ param, path, unknown: true, label: param })
      continue
    }
    if (v.unless && outputs[v.unless]) continue
    const e = { param, path, name: basename(path), ...v }
    if (v.fileIf && v.fileIf.test(path)) {
      delete e.segment
      e.file = true
    }
    delete e.fileIf
    list.push(e)
  }
  return list
}

// ------------------------------------------------------------------ argv

/// An argv as the settings it gives the CLI (CLI-X-06: the GUI's run and the
/// CLI case of its workflow must agree): option -> value, a switch as
/// 'true', a list joined by '|'. Repeated options: the last wins, as on the
/// CLI. Left out: -out, -threads, -progress_events (-progress until 1.20), -params_out and the GUI's -data_paths (they
/// legitimately differ), and every option at its CLI default (the GUI names
/// some at their default, paramLayout ALWAYS_SENT). An option the manifest
/// does not know is kept, marked '?', so a misspelt option differs. Output
/// options count as present; input files (-in included) by @p fileKey: the
/// file's content hash where both runs read real files (visibility.test.mjs),
/// else its name. @p manifest is params.generated.json.
export function normalizeArgv(argv, manifest, fileKey = (p) => p.replace(/^.*[\\/]/, ''), ignore = []) {
  const spec = new Map(manifest.params.map((p) => [p.name, p]))
  const flag = (t) => /^-[a-z_][a-z0-9_]*$/.test(t)
  const out = {}
  for (let i = 0; i < argv.length; i++) {
    if (!flag(argv[i])) continue
    const name = argv[i].slice(1)
    const vals = []
    while (i + 1 < argv.length && !flag(argv[i + 1])) vals.push(argv[++i])
    if (['out', 'threads', 'progress', 'progress_events', 'params_out', 'data_paths', 'no_progress', ...ignore].includes(name)) continue
    const p = spec.get(name) ?? (name === 'in' ? { type: 'input-file', default: '' } : null)
    if (!p) {
      out[`?${name}`] = vals.join('|')
      continue
    }
    let v
    if (p.type === 'bool') v = vals.length ? String(vals[0]) : 'true'
    else if (p.type === 'string-list') v = vals.join('|')
    else if (p.type === 'output-file') v = vals.length && vals[0] !== '' ? '(written)' : ''
    else if (p.type === 'input-file') v = vals.filter((x) => x !== '').map(fileKey).join('|')
    else v = vals[0] ?? ''
    const d = Array.isArray(p.default) ? p.default.join('|') : String(p.default ?? '')
    const same = p.type === 'bool' ? v === String(d === 'true') || (v === 'false' && d !== 'true') : v === d || (v !== '' && d !== '' && Number(v) === Number(d))
    // A later occurrence at the default clears an earlier value (last wins).
    if (same && p.type !== 'output-file') delete out[name]
    else if (p.type === 'output-file' && v === '') delete out[name]
    else out[name] = v
  }
  return out
}

/// The differences between two normalized argvs, as text.
export function argvDiff(gui, cli) {
  const keys = [...new Set([...Object.keys(gui), ...Object.keys(cli)])].sort()
  return keys.filter((k) => gui[k] !== cli[k]).map((k) => `-${k}: GUI ${gui[k] === undefined ? '(default)' : JSON.stringify(gui[k])}, CLI case ${cli[k] === undefined ? '(default)' : JSON.stringify(cli[k])}`)
}

// ------------------------------------------------------------------ numbers

/// Header and rows of a TSV, comment lines skipped.
export function readTsv(path) {
  const lines = readFileSync(path, 'utf8').split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const header = (lines.shift() ?? '').split('\t')
  return { header, rows: lines.map((l) => l.split('\t')) }
}

/// The mass-shift tables list a gap of 0.5 Da or more (or none: not a
/// number); a smaller one is the unshifted placement, and one line under the
/// table counts what it leaves out (doc/TEST-SPEC.md 7.4, results/unshifted.tsx).
export const SHIFT_MIN_DA = 0.5
const listed = (cell) => {
  const d = Number(cell)
  return Number.isNaN(d) || Math.abs(d) >= SHIFT_MIN_DA
}
const en = (n) => Number(n).toLocaleString('en-US')

/// The spectra that contributed taxon evidence, from a run's stdout.
export function speciesEvidence(stdout) {
  const m = /^Species: (\d+) spectra contributed taxon evidence/m.exec(stdout || '')
  return m ? Number(m[1]) : null
}

/// The numbers the GUI must show for output @p e (an expectedViews entry):
/// { what, value } pairs, compared with what PROBE reads off the page
/// ('shows': a text the tab must hold).
export function numbers(e) {
  try {
    if (e.count === 'tags') return [{ what: 'tags total', value: readTsv(e.path).rows.length }]
    if (e.count === 'table') return [{ what: 'rows', value: readTsv(e.path).rows.length }]
    if (e.count === 'recon') {
      const { header, rows } = readTsv(e.path)
      const d = header.indexOf('delta_mass')
      const n = rows.filter((r) => listed(r[d])).length
      return [{ what: 'rows', value: n }, ...(rows.length > n ? [{ what: 'not listed', value: rows.length - n }] : [])]
    }
    if (e.count === 'delta') {
      const { header, rows } = readTsv(e.path)
      const d = header.indexOf('delta')
      const sp = header.indexOf('spectra')
      const keep = rows.filter((r) => listed(r[d]))
      const off = rows.filter((r) => !listed(r[d])).reduce((n, r) => n + Number(r[sp]), 0)
      return [{ what: 'rows', value: keep.length }, ...(off ? [{ what: 'not listed', value: off }] : [])]
    }
    if (e.count === 'qc') {
      // The figures a QC page always shows, as the file has them.
      const { rows } = readTsv(e.path)
      const v = (k) => rows.find((r) => r[0] === 'qc' && r[1] === k)?.[2]
      const out = []
      if (v('count_ms2') != null) out.push({ what: 'shows', value: en(v('count_ms2')) })
      if (v('instrument_model') && v('instrument_model') !== '-') out.push({ what: 'shows', value: v('instrument_model') })
      return out
    }
    if (e.count === 'species') {
      const { header, rows } = readTsv(e.path)
      const name = header.indexOf('name')
      const obs = header.indexOf('observed')
      if (!rows.length) return []
      // Decision 1: below the cutoff of the CLI call, on the spectra that
      // contributed taxon evidence (stdout "Species: N spectra contributed"),
      // the ranking reads "too little evidence".
      if (!PENDING_DECISIONS.speciesDisplay && e.evidence != null && e.evidence < SPECIES_DISPLAY_MIN)
        return [{ what: 'shows', value: 'too little evidence' }, { what: 'taxa', value: rows.length }]
      // A tie at the top reads "No single leader" (SpeciesPanel): the same
      // observed and the same adjusted count.
      const adj = header.indexOf('adjusted')
      const tie = rows.length > 1 && rows[1][0] === rows[0][0] && Number(rows[1][obs]) === Number(rows[0][obs]) && (adj < 0 || Number(rows[1][adj]) === Number(rows[0][adj]))
      return [
        { what: 'top taxon', value: tie ? 'No single leader' : rows[0][name], exact: true },
        { what: 'top taxon spectra', value: Number(rows[0][obs]) },
        { what: 'taxa', value: rows.length }
      ]
    }
  } catch (err) {
    // An unreadable file is a failure of its own, not "nothing to compare".
    return [{ what: 'readable', value: `cannot read ${e.path}: ${err.message}` }]
  }
  return []
}

// ------------------------------------------------------------------ the page probe

/// An async function body run in the page with one argument (the
/// expectation, JSON): it opens the Results view and the expectation's tab
/// and returns { ok, where, why, seen: {tags total, rows, QC values, top
/// taxon, ...} }. Plain ES2020 and DOM only: it runs in Chromium, WebKit,
/// WebKitGTK and WebView2.
export const PROBE = String.raw`
const e = arguments[0]
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const norm = (s) => (s || '').replace(/\s+/g, ' ').trim()
const until = async (fn, ms = 6000) => { const end = Date.now() + ms; for (;;) { const v = await fn(); if (v) return v; if (Date.now() > end) return null; await sleep(50) } }
const visible = (el) => !!el && el.getClientRects().length > 0
const nav = document.querySelector('nav[aria-label="Views"] button[data-view="results"]')
if (nav && nav.getAttribute('aria-current') !== 'page') nav.click()
await until(() => { const v = document.querySelector('.view[data-view="results"]'); return v && !v.hidden })
const tabs = () => [...document.querySelectorAll('[role=tablist][aria-label="Results"] [role=tab]')]
// The tab selected now ('' for none).
const selectedTab = () => ((document.querySelector('[role=tablist][aria-label="Results"] [role=tab][aria-selected="true"]') || {}).id || '').replace(/^tab-/, '')
// Why the last open() failed, for the report.
let openWhy = ''
const open = async (id) => {
  const t = document.getElementById('tab-' + id)
  if (!t) { openWhy = 'no tab ' + id; return false }
  const mine = () => t.getAttribute('aria-selected') === 'true' && document.getElementById('tabpanel')?.getAttribute('aria-labelledby') === 'tab-' + id
  // The app may still select a tab of its own after a run: showResults
  // (useRun.ts) reads the outputs and then lands on the workflow's tab
  // (Overview for Characterize, Species when taxa came back). A click that
  // came before that landing loses the selection (#227). So: click, and click
  // again when the app took the selection away, a few times.
  for (let attempt = 1; attempt <= 4; attempt++) {
    if (t.getAttribute('aria-selected') !== 'true') t.click()
    // The panel must be the selected tab's...
    if (!(await until(mine))) { openWhy = 'tab ' + id + ' not selected (selected: ' + (selectedTab() || 'none') + ', try ' + attempt + ')'; continue }
    // ...and settled: the same non-empty text on two reads 150 ms apart, not
    // loading, while the tab stays selected.
    let last = null
    let lost = false
    const settled = await until(async () => {
      if (!mine()) { lost = true; return true }
      const now = (document.getElementById('tabpanel') || {}).innerText || ''
      const same = now !== '' && now === last && !/Loading|Reading/.test(now)
      last = now
      if (!same) await sleep(100)
      return same
    }, 10000)
    if (settled && !lost) { openWhy = ''; return true }
    openWhy = lost
      ? 'the app selected ' + (selectedTab() || 'no tab') + ' while ' + id + ' was settling (try ' + attempt + ')'
      : 'the ' + id + ' tab did not settle in 10 s: ' + JSON.stringify((last || '').slice(0, 160))
    if (!lost) return false
  }
  return false
}
const panel = () => document.getElementById('tabpanel')
// The numbers of the tab shown.
const read = async (scope) => {
  const seen = {}
  const p = scope || panel()
  if (!p) return seen
  const st = p.querySelector('.rt-status')
  const m = st && /Showing ([\d,]+) of ([\d,]+)/.exec(norm(st.textContent))
  if (m) seen['tags total'] = Number(m[2].replace(/,/g, ''))
  const counts = [...p.querySelectorAll('.dt-count')].filter(visible).map((c) => norm(c.textContent))
  for (const c of counts) {
    const k = /(?:of )?([\d,]+) rows?/.exec(c.replace(/^([\d,]+) of /, ''))
    if (k) { seen.rows = Number(k[1].replace(/,/g, '')); break }
  }
  const un = [...p.querySelectorAll('.unshifted-note')].filter(visible).map((x) => /([\d,]+) (?:placements?|spectra|spectrum) with a gap/.exec(norm(x.textContent))).find(Boolean)
  if (un) seen['not listed'] = Number(un[1].replace(/,/g, ''))
  // innerText: what is rendered, with breaks between blocks (textContent runs cells together).
  seen.text = (p.innerText || '').slice(0, 400000)
  const all = [...p.querySelectorAll('summary')].map((s) => norm(s.textContent)).find((t) => /^All values \(/.test(t))
  const av = all && /All values \(([\d,]+)\)/.exec(all)
  if (av) seen['QC values'] = Number(av[1].replace(/,/g, ''))
  const taxa = document.querySelectorAll('#tabpanel table.taxa tbody tr')
  if (taxa.length) seen.taxa = taxa.length
  const tx = p.querySelector('section[aria-label="Taxon ranking"] .taxon')
  if (tx) seen['top taxon'] = norm(tx.textContent)
  const sm = [...p.querySelectorAll('section[aria-label="Taxon ranking"] .headline .sub')].map((x) => /^([\d,]+) spectra/.exec(norm(x.textContent))).find(Boolean)
  if (sm) seen['top taxon spectra'] = Number(sm[1].replace(/,/g, ''))
  return seen
}
// A file row: its Reveal and its Open button, in the same row, both for
// this very file (ProductFiles: title = the path; Reveal reads "<reveal>:
// <label> (<file>)", Open has the aria-label "Open … with the default app").
const fileRow = (root) => {
  for (const row of (root || document).querySelectorAll('.written-files .written-file')) {
    const bs = [...row.querySelectorAll('button')].filter((b) => b.title === e.path && visible(b) && !b.disabled)
    const open = bs.find((b) => /^Open .* with the default app$/.test(b.getAttribute('aria-label') || ''))
    const reveal = bs.find((b) => b !== open && norm(b.textContent).endsWith('(' + e.name + ')'))
    if (reveal && (open || e.revealOnly)) return reveal
  }
  return null
}
const out = { ok: false, where: null, why: null, seen: {}, tabs: tabs().map((t) => t.id.replace(/^tab-/, '')) }
if (e.anywhere || e.unknown) {
  for (const t of tabs()) {
    const id = t.id.replace(/^tab-/, '')
    if (id === 'spectrum') continue
    // A tab that does not open is a failure of its own, not "no tab shows it".
    if (!(await open(id))) { out.why = 'the ' + id + ' tab did not settle: ' + openWhy; return out }
    await sleep(150)
    const p = panel()
    if (fileRow(p)) { out.ok = true; out.where = id + ': file row'; return out }
    // A view of its own: a heading or section that names this file.
    const named = [...p.querySelectorAll('h2, h3, summary')].find((el) => visible(el) && norm(el.textContent).split(/[\s()]+/).includes(e.name))
    if (named) { out.ok = true; out.where = id + ': ' + (named.getAttribute('aria-label') || norm(named.textContent)).slice(0, 80); return out }
  }
  out.why = 'no tab shows ' + e.name + ' (' + e.label + ') as a view or a file row'
  return out
}
if (!document.getElementById('tab-' + e.tab)) { out.why = 'no ' + e.tab + ' tab (tabs: ' + out.tabs.join(', ') + ')'; return out }
if (!(await open(e.tab))) { out.why = 'the ' + e.tab + ' tab did not settle: ' + openWhy; return out }
await sleep(100)
const p = panel()
if (e.segment) {
  const b = await until(() => [...p.querySelectorAll('button')].find((x) => norm(x.textContent) === e.segment && visible(x)))
  if (!b) { out.why = 'tab ' + e.tab + ' has no "' + e.segment + '" switch'; return out }
  if (b.getAttribute('aria-pressed') !== 'true') b.click()
  if (!(await until(() => b.getAttribute('aria-pressed') === 'true'))) { out.why = 'the "' + e.segment + '" switch does not select'; return out }
  // The segment's table, loaded: a count or rows in its section.
  const sec = b.closest('section') || p
  if (!(await until(() => [...sec.querySelectorAll('.dt-count, table tbody tr, [role=row]')].find(visible)))) { out.why = 'the "' + e.segment + '" segment shows no table'; return out }
  out.where = e.tab + ' > ' + e.segment
  // The counts of this segment's table, not of another table on the tab.
  out.seen = await read(b.closest('section') || p)
  out.ok = true
  return out
} else if (e.section) {
  const s = await until(() => { const x = document.getElementById(e.section); return x && p.contains(x) && visible(x) ? x : null })
  if (!s) { out.why = 'tab ' + e.tab + ' has no #' + e.section; return out }
  // The section shows the report: some content beyond its heading (the id
  // may be the heading's; the section is then the one it labels).
  const block = document.querySelector('[aria-labelledby="' + e.section + '"]') || s.closest('section') || s
  const body = norm(block.innerText).replace(norm(s.textContent || ''), '')
  if (body.length < 10) { out.why = '#' + e.section + ' is empty'; return out }
  out.where = e.tab + ' > #' + e.section
} else if (e.text) {
  // A disclosure: its summary, and once open, a table with rows.
  const sum = await until(() => [...p.querySelectorAll('summary')].find((x) => visible(x) && norm(x.textContent).startsWith(e.text)))
  if (!sum) { out.why = 'tab ' + e.tab + ' has no "' + e.text + '" disclosure'; return out }
  const d = sum.closest('details')
  if (d && !d.open) sum.click()
  const body = await until(() => d && [...d.querySelectorAll('table tbody tr, [role=row], .dt-count, dl div')].find(visible))
  if (!body) { out.why = 'the "' + e.text + '" disclosure shows no rows'; return out }
  out.where = e.tab + ' > ' + e.text
} else if (e.file) {
  const r = await until(() => fileRow(p))
  if (!r) { out.why = 'tab ' + e.tab + ' has no file row for ' + e.name; return out }
  out.where = e.tab + ': file row'
} else out.where = e.tab
out.seen = await read()
out.ok = true
return out
`

/// The text holds @p value as a whole token: 139 is not found in 1,139.
const token = (text, value) => {
  const v = String(value).replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
  return new RegExp(`(^|[^\\w,.])${v}($|[^\\w,.])`, 'i').test(String(text || '').replace(/\s+/g, ' '))
}

/// Compares what PROBE saw with numbers(@p e); returns the mismatches.
export function compareNumbers(e, seen) {
  const bad = []
  for (const { what, value, exact } of numbers(e)) {
    if (what === 'readable') {
      bad.push(`${e.param}: ${value}`)
      continue
    }
    if (what === 'shows') {
      if (!token(seen.text, value)) bad.push(`${e.param}: the ${e.tab} tab does not show ${JSON.stringify(value)}`)
      continue
    }
    if (!(what in seen)) {
      bad.push(`${e.param}: the page shows no ${what} (file: ${value})`)
      continue
    }
    const got = seen[what]
    const same = typeof value === 'number' ? Number(got) === value : exact ? String(got).trim() === String(value) : String(got).includes(String(value))
    if (!same) bad.push(`${e.param}: ${what} shown ${JSON.stringify(got)}, file ${JSON.stringify(value)}`)
  }
  return bad
}
