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
  // No view of their own (yet): the invariant still asks for each to be
  // reachable, as a view or as a file row anywhere in Results (GUI-V-01).
  alkylation_tags_out: { anywhere: true, label: 'Alkylation from tags' },
  check_header_out: { anywhere: true, label: 'Precursor charge check' },
  out_spectra: { anywhere: true, label: 'Spectra with tags' }
}

/// Outputs the GUI is known not to show yet (output/test-spec/DEFECTS.md):
/// the specs report them as known defects instead of failing, and fail when
/// one becomes visible, so the entry is removed with the fix.
export const KNOWN_GAPS = {
  // PR #164 (B-1 of the 1.16.5 UI test) shows these two on the Digest tab:
  // after it merges, give them their section in OUTPUT_VIEWS and drop them here.
  check_header_out: 'D-01 (PR #164)',
  alkylation_tags_out: 'D-01 (PR #164)',
  out_spectra: 'D-01'
}

/// Output options that write nothing (removed from the CLI).
export const NOT_WRITTEN = { label_discovery_out: 'removed in 1.14, no effect', search_shifts_out: 'removed in 1.14, no effect' }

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
      return [
        { what: 'top taxon', value: rows[0][name] },
        { what: 'top taxon spectra', value: Number(rows[0][obs]) }
      ]
    }
  } catch {
    return []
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
const until = async (fn, ms = 6000) => { const end = Date.now() + ms; for (;;) { const v = fn(); if (v) return v; if (Date.now() > end) return null; await sleep(50) } }
const visible = (el) => !!el && el.getClientRects().length > 0
const nav = document.querySelector('nav[aria-label="Views"] button[data-view="results"]')
if (nav && nav.getAttribute('aria-current') !== 'page') nav.click()
await until(() => { const v = document.querySelector('.view[data-view="results"]'); return v && !v.hidden })
const tabs = () => [...document.querySelectorAll('[role=tablist][aria-label="Results"] [role=tab]')]
const open = async (id) => {
  const t = document.getElementById('tab-' + id)
  if (!t) return false
  if (t.getAttribute('aria-selected') !== 'true') t.click()
  return !!(await until(() => t.getAttribute('aria-selected') === 'true' && document.getElementById('tabpanel')))
}
const panel = () => document.getElementById('tabpanel')
// The numbers of the tab shown.
const read = async () => {
  const seen = {}
  const p = panel()
  if (!p) return seen
  await until(() => !/Loading|Reading/.test(norm(p.innerText)) || null, 3000)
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
  seen.text = (p.textContent || '').slice(0, 400000)
  const all = [...p.querySelectorAll('summary')].map((s) => norm(s.textContent)).find((t) => /^All values \(/.test(t))
  const av = all && /All values \(([\d,]+)\)/.exec(all)
  if (av) seen['QC values'] = Number(av[1].replace(/,/g, ''))
  const tx = p.querySelector('section[aria-label="Taxon ranking"] .taxon')
  if (tx) seen['top taxon'] = norm(tx.textContent)
  const sub = p.querySelector('section[aria-label="Taxon ranking"] .headline .sub')
  const sm = sub && /([\d,]+) spectra/.exec(norm(sub.textContent))
  if (sm) seen['top taxon spectra'] = Number(sm[1].replace(/,/g, ''))
  return seen
}
const fileRow = (root) => [...(root || document).querySelectorAll('.written-files button')].find((b) => b.title === e.path || norm(b.textContent).includes('(' + e.name + ')'))
const out = { ok: false, where: null, why: null, seen: {}, tabs: tabs().map((t) => t.id.replace(/^tab-/, '')) }
if (e.anywhere || e.unknown) {
  for (const t of tabs()) {
    const id = t.id.replace(/^tab-/, '')
    if (id === 'spectrum') continue
    await open(id)
    await sleep(150)
    const p = panel()
    if (fileRow(p)) { out.ok = true; out.where = id + ': file row'; return out }
    const named = [...p.querySelectorAll('h2, h3, summary, [aria-label]')].find((el) => visible(el) && (norm(el.textContent).includes(e.name) || (el.getAttribute('aria-label') || '').includes(e.label)))
    if (named) { out.ok = true; out.where = id + ': ' + (named.getAttribute('aria-label') || norm(named.textContent)).slice(0, 80); return out }
  }
  out.why = 'no tab shows ' + e.name + ' (' + e.label + ') as a view or a file row'
  return out
}
if (!(await open(e.tab))) { out.why = 'no ' + e.tab + ' tab (tabs: ' + out.tabs.join(', ') + ')'; return out }
await sleep(100)
const p = panel()
if (e.segment) {
  const b = await until(() => [...p.querySelectorAll('button')].find((x) => norm(x.textContent) === e.segment && visible(x)))
  if (!b) { out.why = 'tab ' + e.tab + ' has no "' + e.segment + '" switch'; return out }
  if (b.getAttribute('aria-pressed') !== 'true') b.click()
  await until(() => b.getAttribute('aria-pressed') === 'true')
  await sleep(150)
  out.where = e.tab + ' > ' + e.segment
} else if (e.section) {
  const s = await until(() => { const x = document.getElementById(e.section); return x && p.contains(x) && visible(x) ? x : null })
  if (!s) { out.why = 'tab ' + e.tab + ' has no #' + e.section; return out }
  out.where = e.tab + ' > #' + e.section
} else if (e.text) {
  const s = await until(() => norm(p.innerText).includes(e.text))
  if (!s) { out.why = 'tab ' + e.tab + ' does not show "' + e.text + '"'; return out }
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

/// Compares what PROBE saw with numbers(@p e); returns the mismatches.
export function compareNumbers(e, seen) {
  const bad = []
  for (const { what, value } of numbers(e)) {
    if (what === 'shows') {
      if (!String(seen.text || '').includes(String(value))) bad.push(`${e.param}: the ${e.tab} tab does not show ${JSON.stringify(value)}`)
      continue
    }
    if (!(what in seen)) {
      bad.push(`${e.param}: the page shows no ${what} (file: ${value})`)
      continue
    }
    const got = seen[what]
    const same = typeof value === 'number' ? Number(got) === value : String(got).includes(String(value))
    if (!same) bad.push(`${e.param}: ${what} shown ${JSON.stringify(got)}, file ${JSON.stringify(value)}`)
  }
  return bad
}
