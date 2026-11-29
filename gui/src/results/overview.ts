// The Overview's content (GUI-DESIGN 3 S3, D8): key figures, the calls the
// CLI made, checks, and suggested search settings, built from calls.ts. Each
// tile names its cutoff or caveat, each suggested setting its evidence (a
// call, a default, a preset or the run itself); a value that was not measured
// says so. A tile whose report the run did not write offers to turn it on.
//
// The only thresholds here are display rules of the design, never calls: a
// call over fewer than MIN_TAGGED tagged spectra reads "too little evidence"
// (the CLI's own result stays in the note). Tagged spectra are counted by the
// census only; without one the cutoff is not applied and the Overview says
// so (the MS2 spectra processed are an upper bound, not a stand-in). A CLI
// no call is never overridden. The acquisition and tolerance checks repeat
// what the CLI wrote or was given. Pure, for vitest.

import { alkylationCall as alkylationReportCall, fmt, fmtQ, pct, type AlkylationCall as AlkylationReport, type Report } from '../digestReport'
import type { ParamValue } from '../ParamField'
import type { SpeciesReport } from '../types'
import { electronReadAsBy, noActivationMeta } from '../inspector/checks'
import { alkylationExtension, alkylationTagOnly, alkylationShipped, alkylationShort, alkylationTarget } from '../setup/products'
import { PARAM_BY_NAME, longestSeed } from '../paramLayout'
import { bestShiftName } from './shiftName'
import { kitCallOf, unassessedKits } from './calls'
import { TAG_YIELD_CONTEXT, noKitNote, shortTime } from './qcModel'
import {
  alkylationCall,
  censusFacts,
  labelCall,
  parseLog,
  proteaseCall,
  runFacts,
  speciesCall,
  tiedLeaders,
  type AlkylationCall,
  type LabelCall,
  type ProteaseCall,
  type SpeciesCall
} from './calls'

/// Calls over fewer tagged spectra than this read "too little evidence".
export const MIN_TAGGED = 1000

/// The species evidence cutoff the CLI already has: fewer spectra with taxon
/// evidence than -species_call_min_units (default 200) make its decoy
/// presence call a run-level no call (few_spectra). A ranking below it is
/// shown as too little evidence too, and suggests no database.
export const SPECIES_MIN_SPECTRA = Number(PARAM_BY_NAME.get('species_call_min_units')?.default ?? 200)

/// The species evidence cutoff of a run sent @p params: its
/// species_call_min_units, else the CLI's default.
export function speciesMinSpectra(params: Record<string, unknown> | null | undefined): number {
  const v = Number(String(params?.['species_call_min_units'] ?? '').trim() || NaN)
  return Number.isFinite(v) && v >= 0 ? v : SPECIES_MIN_SPECTRA
}

/// A ranking over too little evidence (speciesMinSpectra): the spectra with
/// taxon evidence (the log's Species line) and the cutoff; null when the
/// evidence reaches it. Without that line, @p ms2 (the MS2 spectra tagged,
/// an upper bound on those with taxon evidence) decides when it is below
/// the cutoff (atMost: the count is that bound); else nothing is known.
export function speciesLowEvidence(
  evidence: number | null | undefined,
  params: Record<string, unknown> | null | undefined,
  ms2?: number | null
): { spectra: number; min: number; atMost?: true } | null {
  const min = speciesMinSpectra(params)
  if (evidence != null) return evidence < min ? { spectra: evidence, min } : null
  return ms2 != null && ms2 < min ? { spectra: ms2, min, atMost: true } : null
}

/// Below this many placed spectra the gap distribution supports no
/// conclusion (provisional: the CLI's own gap peaks need 20 spectra, and a
/// share of 0.005 of the placed; 100 is where one such peak can stand out).
/// The Mass shifts tab and the Overview say so alike.
export const LOW_PLACED = 100

export type TileAction =
  | { kind: 'enable'; label: string; values: Record<string, ParamValue> }
  // Picks a FASTA, turns the mass-gap report on and runs again, with the
  // values beside (the extension raised so tags can be placed), if any.
  | { kind: 'add-fasta'; label: string; values?: Record<string, ParamValue> }

export interface Tile {
  id: string
  label: string
  value: string
  /// Its cutoff or caveat, in words: never empty.
  note: string
  /// figure: a count; call / nocall: what the CLI said; off: not assessed;
  /// low: too little evidence.
  tone: 'figure' | 'call' | 'nocall' | 'off' | 'low'
  action?: TileAction
  /// The value is shown, but muted, for this reason (a species call at a
  /// tolerance in Da): its tooltip.
  muted?: string
  /// M10: FASTag's reasoning behind the note, shown under Details.
  detail?: string
}

export interface Check {
  tone: 'ok' | 'flag' | 'muted'
  text: string
  /// The CLI's reasoning behind a short text, shown on request.
  detail?: string
  /// Only said next to a call it gates (the evidence cutoff).
  gates?: true
}

export interface Suggestion {
  setting: string
  value: string
  evidence: 'call' | 'ranking' | 'default' | 'preset' | 'run'
  note: string
}

export interface Overview {
  figures: Tile[]
  calls: Tile[]
  checks: Check[]
  suggestions: Suggestion[]
  caveats: string[]
  lowEvidence: boolean
  /// Whether the evidence cutoff could be applied: only with a census count
  /// of tagged spectra.
  cutoffApplied: boolean
  /// The suggested settings as plain text for Copy.
  copyText: string
  /// At least one suggested setting comes from a measured call or ranking:
  /// only then is the table worth showing.
  measured: boolean
  /// One warning above the tiles for a cause several calls share (a
  /// fragment tolerance in Da): said once, the tiles say only "no call".
  warning?: string
  /// M10: the log's lines about an output (an option's own warning or
  /// error, a failed write): why a report asked for was not written.
  outputNotes: string[]
  /// A-7: the Da tolerance ion-trap MS2 of a species run were tagged at
  /// (Tolerance by analyzer): the Species tab shows the caveat too.
  itmsDa?: number
}

export interface OverviewInputs {
  /// The run's log, in order.
  log: readonly string[]
  /// The reports the run wrote (digest, label, mass gap).
  reports: readonly Report[]
  species: SpeciesReport | null
  /// The census summary's text (FASTag 1.12 -census), if one was written.
  census: string | null
  /// The parameters the run was sent.
  params: Record<string, unknown>
  /// The input the run read (its format decides how Ion series auto reads
  /// ETD spectra); left out, an mzML is assumed.
  input?: string
  /// The instrument preset the run's tolerance came from (its label), if any.
  instrument: string | null
  /// The workflow reports' texts, when the run wrote them: the QC report,
  /// the protein shortlist, the mass-shift accounting and table.
  qc?: string | null
  shortlist?: string | null
  deltaCounts?: string | null
  delta?: string | null
  /// The shortlist's engine configuration was written.
  config?: boolean
  /// The reduced FASTA was written (the shortlist's proteins are kept in
  /// it); else they are kept on the shortlist only.
  reducedFasta?: boolean
  /// The identifiability table (-census_sorted_out): its ranking.
  triage?: string | null
}

/// The value column of a key/value report (QC: section key value n ...;
/// the mass-shift accounting: key value), by key.
export function keyValues(text: string | null | undefined): Map<string, string> {
  const m = new Map<string, string>()
  if (!text) return m
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t')
  const k = head.indexOf('key')
  const v = head.indexOf('value')
  if (k < 0 || v < 0) return m
  for (const l of lines.slice(1)) {
    const f = l.split('\t')
    if (f[k] !== undefined && !m.has(f[k])) m.set(f[k], f[v] ?? '')
  }
  return m
}

/// The rows of a key/value report with their descriptions, by key (the
/// first of a key wins, as in keyValues).
function keyRows(text: string | null | undefined): Map<string, { key: string; value: string; desc: string }> {
  const m = new Map<string, { key: string; value: string; desc: string }>()
  if (!text) return m
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t')
  const k = head.indexOf('key')
  const v = head.indexOf('value')
  const d = head.indexOf('description')
  if (k < 0 || v < 0) return m
  for (const l of lines.slice(1)) {
    const f = l.split('\t')
    if (f[k] !== undefined && !m.has(f[k])) m.set(f[k], { key: f[k], value: f[v] ?? '', desc: d >= 0 ? (f[d] ?? '') : '' })
  }
  return m
}

const numOf = (s: string | undefined): number | null => (s !== undefined && s.trim() !== '' && Number.isFinite(Number(s)) ? Number(s) : null)

/// What a QC report says: instrument, tag yield, the most frequent charge.
export function qcFacts(text: string | null | undefined): {
  instrument: string | null
  serial: string | null
  started: string | null
  /// The run rows' fragment tolerance.
  tolerance: { value: number; unit: 'ppm' | 'Da' } | null
  tagYield: number | null
  tagged: number | null
  topCharge: { z: number; share: number | null } | null
  /// The isobaric kit as the QC page's tile says it (qcSummary), null: the
  /// report has no reporter rows.
  kit: { text: string; called: boolean; note: string } | null
  /// Redundant MS2 (in spectrum clusters), and with the same best tag.
  redundancy: { share: number; tagShare: number | null; clusters: string | null; largest: string | null } | null
} | null {
  const kv = keyValues(text)
  if (kv.size === 0) return null
  const real = (s: string | undefined): string | null => (s && s !== '-' && s !== 'n/a' && s !== 'unknown' ? s : null)
  let top: { z: number; n: number; share: number | null } | null = null
  for (const [key, val] of kv) {
    const m = /^precursor_charge_(\d+)$/.exec(key)
    const n = numOf(val)
    if (!m || m[1] === '0' || n === null) continue
    if (!top || n > top.n) top = { z: Number(m[1]), n, share: numOf(kv.get(`${key}_share`)) }
  }
  return {
    instrument: real(kv.get('instrument_model')),
    serial: real(kv.get('instrument_serial_number')),
    started: real(kv.get('start_timestamp')),
    tolerance: ((): { value: number; unit: 'ppm' | 'Da' } | null => {
      const v = numOf(kv.get('fragment_tolerance'))
      const u = kv.get('fragment_tolerance_unit')
      return v != null && (u === 'ppm' || u === 'Da') ? { value: v, unit: u } : null
    })(),
    tagYield: numOf(kv.get('tag_yield')),
    tagged: numOf(kv.get('ms2_tagged_e001')),
    topCharge: top ? { z: top.z, share: top.share } : null,
    kit: qcKit(text),
    redundancy: ((): { share: number; tagShare: number | null; clusters: string | null; largest: string | null } | null => {
      const r = numOf(kv.get('redundancy_share'))
      return r == null ? null : { share: r, tagShare: numOf(kv.get('redundancy_tag_share')), clusters: kv.get('redundancy_clusters') ?? null, largest: kv.get('redundancy_largest') ?? null }
    })()
  }
}

/// The kit of a QC report in the words of the QC page's Isobaric kit tile
/// (ReportTable qcSummary): the kit call of qc_version 3, else the list of
/// compatible kits.
function qcKit(text: string | null | undefined): { text: string; called: boolean; note: string } | null {
  const rows = keyRows(text)
  const get = (k: string): { value: string; desc: string } | undefined => rows.get(k)
  const call = kitCallOf(get)
  if (call) return { text: call.text, called: call.call != null && call.call !== 'none', note: call.note }
  const kits = get('reporter_compatible_kits')
  if (!kits) return null
  const why = unassessedKits(kits.value, rows.values())
  if (why) return { text: 'Not assessable', called: false, note: `No kit could be assessed${why.length ? `: ${why.join('; ')}` : ''}.` }
  return kits.value === 'none' ? { text: 'None seen', called: false, note: noKitNote(rows.values()) ?? kits.desc } : { text: kits.value.replace(/,/g, ', '), called: true, note: kits.desc }
}

/// What a protein shortlist says: proteins kept of those with evidence.
export function shortlistFacts(text: string | null | undefined): { kept: number; of: number } | null {
  if (!text) return null
  const m = /proteins:\s*(\d+) with evidence,\s*(\d+) kept/.exec(text)
  if (m) return { kept: Number(m[2]), of: Number(m[1]) }
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t')
  const k = head.indexOf('kept')
  if (k < 0) return null
  const rows = lines.slice(1).map((l) => l.split('\t'))
  return { kept: rows.filter((r) => r[k] === '1').length, of: rows.length }
}

/// What an identifiability table says: the median score of the ranked
/// spectra and, with identifications given (census_ids), how many each
/// state has.
export function triageFacts(text: string | null | undefined): {
  ranked: number
  median: number | null
  ids: { identified: number; not: number; unknown: number } | null
  /// Triage candidates (triage = 1), when the table has the column.
  candidates?: number
} | null {
  if (!text) return null
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t').map((h) => h.trim())
  const sc = head.indexOf('ident_score')
  if (sc < 0) return null
  const rows = lines.slice(1).map((l) => l.split('\t'))
  const scores = rows.map((r) => Number(r[sc])).filter((x) => Number.isFinite(x)).sort((a, b) => a - b)
  const mid = scores.length ? (scores.length % 2 ? scores[(scores.length - 1) / 2] : (scores[scores.length / 2 - 1] + scores[scores.length / 2]) / 2) : null
  const idc = head.indexOf('identified')
  let ids: { identified: number; not: number; unknown: number } | null = null
  if (idc >= 0) {
    ids = { identified: 0, not: 0, unknown: 0 }
    for (const r of rows) {
      const t = (r[idc] ?? '').trim().toLowerCase()
      ids[t === '1' || t === 'true' || t === 'yes' ? 'identified' : t === '0' || t === 'false' || t === 'no' ? 'not' : 'unknown']++
    }
  }
  const trc = head.indexOf('triage')
  return { ranked: rows.length, median: mid, ids, ...(trc >= 0 ? { candidates: rows.filter((r) => (r[trc] ?? '').trim() === '1').length } : {}) }
}

/// The smallest mass shift counted as one (Da): nearer 0 is the
/// unmodified bin (calibration spread), not a shift. The Mass shifts view
/// counts its gap peaks the same way.
export const SHIFT_MIN_DA = 0.5

/// The most frequent mass shift of a mass-shift table (-delta_out) away
/// from 0, with its best name (bestShiftName, as the Mass shifts tables
/// show it), else its first interpretation, when it has one.
export function topShift(text: string | null | undefined): { delta: string; spectra: number; name: string | null } | null {
  if (!text) return null
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t').map((h) => h.trim())
  const [d, sp, un, ti, pm, iso] = ['delta', 'spectra', 'unimod', 'top_interps', 'psimod', 'isotope_error'].map((c) => head.indexOf(c))
  if (d < 0 || sp < 0) return null
  let best: { delta: string; spectra: number; name: string | null } | null = null
  for (const l of lines.slice(1)) {
    const f = l.split('\t')
    const delta = Number(f[d])
    const n = Number(f[sp])
    if (!Number.isFinite(delta) || !Number.isFinite(n) || Math.abs(delta) < SHIFT_MIN_DA) continue
    if (best && n <= best.spectra) continue
    const at = (j: number): string | undefined => (j >= 0 ? f[j] : undefined)
    const named = bestShiftName({ delta, unimod: at(un), psimod: at(pm), isotope: at(iso) })
    const interp = (ti >= 0 ? f[ti] : '')?.trim().split(/[;,]/)[0]?.replace(/:\d+$/, '').trim()
    const none = (x: string | undefined): boolean => !x || x === '-' || x === '?'
    const name = !none(named) ? named! : !none(interp) ? interp! : null
    best = { delta: f[d].trim(), spectra: n, name }
  }
  return best
}

/// Where a mass-shift table (-delta_out) with a residues column (1.15.2
/// on) is shown by residue, for the Top mass shift tile: the view, the file
/// (@p path, the run's delta_out) and the column. null for a table without
/// the column (it has no By residue view).
export function byResidueNote(text: string | null | undefined, path: unknown): string | null {
  const head = (text ?? '').split(/\r?\n/).find((l) => l !== '' && !l.startsWith('#'))
  if (!head || !head.split('\t').some((h) => h.trim() === 'residues')) return null
  const file = typeof path === 'string' && path.trim() !== '' ? (path.split(/[\\/]/).pop() ?? path) : '<run>.delta.tsv'
  return `mass shifts by residue: Mass shifts › By residue (the residues column of ${file})`
}

/// The rank a species report reports at: @p asked (the run's species_rank)
/// when it has rows there, else the rank of its first row.
export function reportRank(sp: SpeciesReport | null | undefined, asked?: unknown): string {
  const want = typeof asked === 'string' && asked.trim() !== '' ? asked.trim() : 'genus'
  if (!sp || sp.taxa.length === 0 || sp.taxa.some((t) => t.rank === want)) return want
  return sp.taxa[0].rank
}

/// An action that turns a report on and runs again, named after it
/// ("Add Digest report and run again").
const enable = (what: string, values: Record<string, ParamValue>): TileAction => ({ kind: 'enable', label: `Add ${what} and run again`, values })
const given = (v: unknown): boolean => (typeof v === 'string' ? v.trim() !== '' : v === true)
const count = (v: number | null): string => (v == null ? '–' : fmt(v))

// What a label call means for a search, as Unimod names; a lookup, not a rule.
const LABEL_MODS: Record<string, string> = {
  TMT: 'TMT6plex (K, N-term)',
  TMTpro: 'TMTpro (K, N-term)',
  // FASTag 1.16.3: the 304.2 Da label mass, which the tag ends cannot split
  'TMTpro/iTRAQ8': 'TMTpro or iTRAQ8plex (K, N-term)',
  iTRAQ4: 'iTRAQ4plex (K, N-term)',
  SILAC: 'Label:13C(6)15N(2) (K), Label:13C(6)15N(4) (R), variable'
}
const labelMods = (label: string): string =>
  label === 'label-free' ? 'none' : label.split('+').map((l) => LABEL_MODS[l] ?? l).join('; ')

export function buildOverview(i: OverviewInputs): Overview {
  const log = parseLog(i.log)
  const kind = (k: Report['kind']): Report | undefined => i.reports.find((r) => r.kind === k)
  const digest = kind('digest')
  const label = kind('label')
  const massgap = kind('massgap')
  const census = i.census ? censusFacts(i.census) : null
  const facts = runFacts(digest ?? label ?? massgap)
  const tol = runTolerance(i.reports, i.params)
  const da = tol?.unit === 'Da'
  const fasta = given(i.params['fasta']) || given(i.params['recon_fasta'])

  const protease = proteaseCall(digest)
  const lab = labelCall(label)
  const alk = alkylationCall(massgap)
  // The full report, else the one read off the tags alone (B-1, review round 2).
  const alkReport = kind('alkylation') ?? kind('alkylationTags')
  const alkCall = alkReport ? alkylationReportCall(alkReport) : null
  const rank = reportRank(i.species, i.params['species_rank'])
  const sp = speciesCall(i.species, rank)
  // The CLI's species evidence cutoff (species_call_min_units) over the
  // spectra the log counts with taxon evidence: a ranking below it is no
  // result (C2).
  const spLow = sp.state === 'ranked' ? speciesLowEvidence(log.speciesEvidence, i.params, log.ms2) : null
  const qc = qcFacts(i.qc)
  const instrument = facts.instrument ?? qc?.instrument ?? null

  // The evidence the calls rest on: tagged spectra, as the census
  // counted them. Without a census the cutoff is not applied: the MS2
  // spectra processed are an upper bound on the tagged ones.
  const tagged = census?.tagged ?? log.census?.tagged ?? null
  const cutoffApplied = tagged != null
  const lowEvidence = tagged != null && tagged < MIN_TAGGED
  const fewer = `${fmt(tagged)} tagged spectra, fewer than ${fmt(MIN_TAGGED)}`
  const NOT_APPLIED = `evidence cutoff (${fmt(MIN_TAGGED)} tagged spectra) not applied: tagged spectra not counted`

  // ---- key figures
  const figures: Tile[] = [
    {
      id: 'spectra',
      label: 'MS2 spectra',
      value: count(log.ms2),
      tone: 'figure',
      note:
        log.ms2 == null
          ? 'not in the log (no summary line)'
          : log.subsample
            ? `MS2 spectra FASTag read for tags (those with peaks and a precursor); a sample of ${fmt(log.subsample.tagged)} of ${fmt(log.subsample.of)} input spectra`
            : 'MS2 spectra FASTag read for tags (those with peaks and a precursor)'
    },
    instrument
      ? {
          id: 'instrument',
          label: 'Instrument',
          value: instrument,
          tone: 'figure',
          note:
            !facts.instrument && qc
              ? `as the input names it (QC report)${qc.serial ? `; serial ${qc.serial}` : ''}${qc.started ? `; started ${shortTime(qc.started)}` : ''}`
              : 'as the input names it, from the report meta rows (no analyser named)'
        }
      : { id: 'instrument', label: 'Instrument', value: 'not named', tone: 'off', note: digest || label || massgap || qc ? 'the input names no instrument' : 'no report with meta rows was written' },
    census || log.census
      ? {
          id: 'tagged',
          label: 'Tagged',
          value: `${fmt(tagged)}${census?.taggedShare != null ? ` (${pct(census.taggedShare)})` : ''}`,
          tone: 'figure',
          note: 'MS2 spectra with any reported tag (identifiability table)'
        }
      : { id: 'tagged', label: 'Tagged', value: 'not counted', tone: 'off', note: 'counted by the identifiability table (Identifiability triage)' },
    // A-1: the rows of the tags table, as the Tags tab counts them (not the
    // summary line's count before the filter and the subsumed rows).
    {
      id: 'tags',
      label: 'Tags',
      value: count(log.written),
      tone: 'figure',
      note: `rows of the tags table, gapped tags included${log.subsumed ? `; ${fmt(log.subsumed)} near-copies of longer tags left out` : ''}`
    },
    (() => {
      const f = digest ? digest.rows.find((r) => r.section === 'count' && r.key === 'tags_filtered') : undefined
      return f
        ? { id: 'filtered', label: 'Tags E ≤ 1', value: count(f.n ?? null), tone: 'figure' as const, note: 'ungapped tags with an E-value ≤ 1 (the digest filter)' }
        : { id: 'filtered', label: 'Tags E ≤ 1', value: 'not counted', tone: 'off' as const, note: 'counted by the digest report', action: enable('Digest report', { digest_out: 'digest.tsv' }) }
    })(),
    log.glyco
      ? {
          id: 'glyco',
          label: 'Glyco',
          value: `${fmt(log.glyco.flagged)} flagged`,
          tone: 'figure',
          note: `of ${fmt(log.glyco.of)} MS2 spectra carry oxonium ions; evidence, not an identification`
        }
      : given(i.params['glyco'])
        ? { id: 'glyco', label: 'Glyco', value: '–', tone: 'off', note: 'the log has no glyco line' }
        : { id: 'glyco', label: 'Glyco', value: 'off', tone: 'off', note: 'oxonium flagging was off', action: enable('Glycopeptide report', { glyco: true }) }
  ]
  // ---- the workflows' own figures
  if (qc) {
    figures.push({
      id: 'qc-tagged',
      label: 'Strong tag (E ≤ 0.01)',
      // To one decimal, as the QC view's summary strip writes it.
      value: qc.tagYield != null ? `${(qc.tagYield * 100).toFixed(1)} %${qc.tagged != null ? ` (${fmt(qc.tagged)})` : ''}` : '–',
      tone: qc.tagYield != null ? 'figure' : 'off',
      note: `MS2 spectra whose best tag has E ≤ 0.01 (QC report). ${TAG_YIELD_CONTEXT} Not a quality call.`
    })
    figures.push({
      id: 'qc-charge',
      label: 'Top charge',
      value: qc.topCharge ? `${qc.topCharge.z}+${qc.topCharge.share != null ? ` (${(qc.topCharge.share * 100).toFixed(1)} %)` : ''}` : 'none given',
      tone: qc.topCharge ? 'figure' : 'off',
      note: qc.topCharge ? 'the most frequent precursor charge of the MS2 spectra (QC report)' : 'no MS2 spectrum states its precursor charge'
    })
    // The QC page's other headline values (qcModel qcTiles), each a link to it.
    if (qc.kit)
      figures.push({
        id: 'qc-kit',
        label: 'Isobaric kit',
        value: qc.kit.text,
        tone: qc.kit.called ? 'call' : 'nocall',
        note: `${qc.kit.note ? `${qc.kit.note.replace(/\.$/, '')}; ` : ''}from the reporter ions of the MS2 spectra (QC report)`
      })
    if (qc.redundancy)
      figures.push({
        id: 'qc-redundancy',
        label: 'Redundancy',
        value: `${(qc.redundancy.share * 100).toFixed(1)} %`,
        tone: 'figure',
        note: `MS2 spectra in clusters of the same precursor${qc.redundancy.clusters != null ? ` (${qc.redundancy.clusters} clusters, the largest of ${qc.redundancy.largest ?? '?'})` : ''}${
          qc.redundancy.tagShare != null ? `; same best tag: ${(qc.redundancy.tagShare * 100).toFixed(1)} %` : ''
        } (QC report)`
      })
  }
  const sl = shortlistFacts(i.shortlist)
  if (sl)
    figures.push({
      id: 'shortlist',
      label: 'Shortlist',
      value: `${fmt(sl.kept)} of ${fmt(sl.of)} proteins kept`,
      tone: 'figure',
      note: `proteins with tag evidence kept ${i.reducedFasta ? 'for the reduced FASTA' : 'on the shortlist'}; ${i.config ? 'search-engine configuration written' : 'no search-engine configuration written'}. A search-space reduction, not an identification`
    })
  // The triage's own result: the ranking, and the identifications given.
  const tf = triageFacts(i.triage)
  if (tf)
    figures.push({
      id: 'ident-score',
      label: 'Median identifiability',
      value: tf.median != null ? tf.median.toFixed(3) : '–',
      tone: tf.median != null ? 'figure' : 'off',
      note: `the middle score of ${fmt(tf.ranked)} ranked MS2 spectra (0 to 1); an experimental ranking, not a quality call`
    })
  if (tf?.ids)
    figures.push({
      id: 'identified',
      label: 'Identified',
      value: `${fmt(tf.ids.identified)} of ${fmt(tf.ranked)}`,
      tone: 'figure',
      note: `by the identifications given; ${fmt(tf.ids.not)} not identified, ${fmt(tf.ids.unknown)} unknown`
    })
  if (tf?.candidates != null)
    figures.push({
      id: 'candidates',
      label: 'Triage candidates',
      value: fmt(tf.candidates),
      tone: 'figure',
      note: 'not identified, with a tag at or below the Triage E-value: for a second search (Triage tab)'
    })
  const dc = keyValues(i.deltaCounts)
  const placed = numOf(dc.get('ms2_placed'))
  if (placed != null)
    figures.push({
      id: 'placed',
      label: 'Placed spectra',
      value: fmt(placed),
      tone: 'figure',
      note: `of ${fmt(numOf(dc.get('ms2_tagged')))} MS2 spectra with any tag, placed on the database (mass-shift accounting)`
    })
  const shift = topShift(i.delta)
  const byResidue = byResidueNote(i.delta, i.params['delta_out'])
  const fewPlaced = placed != null && placed < LOW_PLACED
  if (shift)
    figures.push({
      id: 'topshift',
      label: 'Top mass shift',
      value: `${Number(shift.delta) > 0 ? '+' : ''}${shift.delta} Da${shift.name ? ` (${shift.name})` : ''}`,
      tone: 'figure',
      note: `${fmt(shift.spectra)} spectra, away from 0; a candidate, not an identified modification${byResidue ? `; ${byResidue}` : ''}`
    })
  // The survey's main result has a tile whatever it found (shownTiles shows
  // it when the mass-shift table was asked for): none is a result too.
  else
    figures.push({
      id: 'topshift',
      label: 'Top mass shift',
      value: 'no shift peak',
      tone: 'nocall',
      note:
        i.delta == null
          ? 'the mass-shift table was not read'
          : fewPlaced
            ? `no shift of 0.5 Da or more; with ${fmt(placed)} placed spectra none could stand out (see below)`
            : 'the mass-shift table has no shift of 0.5 Da or more away from 0'
    })

  // ---- calls
  const calls: Tile[] = [
    proteaseTile(protease),
    // Round 5: a run reopened without its log (History) says what is not known.
    genusTile(sp, rank, spLow, log.ms2, log.speciesEvidence == null && log.ms2 == null),
    labelTile(lab),
    alkCall ? alkylationReportTile(alkCall, i.params) : alkylationTile(alk, fasta, i.params, log.reconMinLength)
  ]
  // A tolerance in Da: the protease and label no calls (rule
  // low_resolution) and the species caveat share one cause, said once
  // above the tiles; their tiles say only "no call".
  const lowRes: string[] = []
  if (da) {
    for (const [t, c, what] of [
      [calls[0], protease, 'protease'],
      [calls[2], lab, 'label']
    ] as const)
      if (c.state === 'no_call' && c.reason === 'low_resolution') {
        t.note = 'no call at a fragment tolerance in Da (see above)'
        lowRes.push(what)
      }
  }
  // A-7: ion-trap MS2 tagged at a Da tolerance (Tolerance by analyzer, the
  // default), whatever the run's own fragment tolerance: the same caveat,
  // with the counts the log gives.
  const itms = log.itmsTagged && log.itmsTagged.itms > 0 ? log.itmsTagged : null
  const speciesRun = i.species != null || given(i.params['species'])
  const daSpecies = (da || !!itms) && speciesRun
  // The species name stays, muted, as the Species tab shows it.
  if (daSpecies && calls[1].tone === 'call') calls[1].muted = `Unreliable: ${DA_SPECIES_CAVEAT}`
  const warning =
    !da && daSpecies && itms
      ? `${fmt(itms.itms)} of ${fmt(itms.itms + itms.other)} MS2 spectra were ion-trap spectra, tagged at ${fmt(itms.tol)} Da: ${DA_SPECIES_CAVEAT}.`
      : lowRes.length || daSpecies
      ? `The fragment tolerance is ${fmt(tol!.value)} Da: ${[
          lowRes.length ? `FASTag makes no ${lowRes.join(' or ')} call at a tolerance in Da` : '',
          daSpecies ? DA_SPECIES_CAVEAT : ''
        ]
          .filter(Boolean)
          .join(', and ')}.`
      : undefined
  for (const t of calls) {
    if (t.id === 'alkylation') continue
    // Only a call the CLI made is held back; its no call stands, with its
    // reason (a run-level rule such as low_resolution is not a count).
    if (lowEvidence && t.tone === 'call')
      Object.assign(t, { value: 'too little evidence', tone: 'low', note: `${fewer}; FASTag's result: ${t.note.startsWith(t.value) ? t.note.replace(/\.$/, '') : `${t.value} (${t.note.replace(/\.$/, '')})`}` })
    else if (lowEvidence && t.tone === 'nocall') t.note = addNote(t.note, `also ${fewer}`)
    // The cutoff not applied is said once, by the check line below, not
    // in every call tile.
  }

  // ---- checks
  const checks: Check[] = []
  // As the Mass shifts tab leads with it: a survey over so few placed
  // spectra must not read as clean.
  if (fewPlaced && (given(i.params['delta_out']) || given(i.params['delta_counts_out']) || given(i.params['recon_out'])))
    checks.push({
      tone: 'flag',
      text: `${placed === 0 ? 'No spectrum is placed' : `Only ${fmt(placed)} spectra are placed`} on the database: too few for any conclusion about modifications or alkylation (the Mass shifts tab asks for ${LOW_PLACED} placed spectra).`
    })
  if (!cutoffApplied)
    checks.push({
      tone: 'muted',
      gates: true,
      text: `Evidence cutoff not applied: this run did not count its tagged spectra, so calls on fewer than ${fmt(MIN_TAGGED)} are shown too.`
    })
  if (log.acquisition)
    checks.push({
      tone: log.acquisition.mode === 'DDA' || log.acquisition.mode === 'pseudo-DDA' ? 'ok' : 'flag',
      text: `Acquisition: ${log.acquisition.mode}`,
      detail: log.acquisition.why
    })
  else checks.push({ tone: 'muted', text: 'Acquisition not checked: this run\'s log has no acquisition check line' })
  // The species report counts b/y tags only: a c/z run's left-out rows
  // explain a sparse or empty report (the CLI says so in its log only).
  const czExcluded = ((): number | null => {
    for (const l of i.log) {
      const m = /Ion series: (\d+) tag rows read as c\/z-dot ions were left out of -species/.exec(l)
      if (m) return Number(m[1])
    }
    return null
  })()
  if (czExcluded)
    checks.push({
      tone: 'flag',
      text: `${fmt(czExcluded)} tag rows read as c/z ions were left out of the species report, which counts b/y tags only.`
    })
  // Only when they were read as b/y (Ion series by, or auto without
  // activation metadata): under cz or auto on mzML they are c/z tags.
  if (log.electron && log.electron.electron > 0 && electronReadAsBy(i.params['ion_series'], i.input ?? ''))
    checks.push({
      tone: 'flag',
      text: `${fmt(log.electron.electron)} of ${fmt(log.electron.of)} MS2 spectra were electron-activated (ETD, ECD or hybrid) and read as b/y ions; their tags are unreliable. ${
        noActivationMeta(i.input ?? '')
          ? 'This format carries no activation per spectrum: set Ion series to cz, or convert the run to mzML and use auto.'
          : 'Choose the Orbitrap ETD preset (Ion series auto), or the EThcD preset for hybrid spectra.'
      }`
    })
  // Under auto and cz the CLI warns in lines of its own (IonSeries.h).
  if (log.hybridAuto)
    checks.push({
      tone: 'flag',
      text: `${fmt(log.hybridAuto.hybrid)} of ${fmt(log.hybridAuto.of)} MS2 spectra were activated by a hybrid method (EThcD, ETciD) and tagged as b/y ions only; their c/z ions were not read. ${
        noActivationMeta(i.input ?? '')
          ? 'This format carries no activation per spectrum: set Ion series to cz, or convert the run to mzML and use auto.'
          : 'Set Hybrid ion series to both (or choose the Orbitrap EThcD preset).'
      }`
    })
  if (log.autoNoColumn)
    checks.push({
      tone: 'flag',
      text: `${fmt(log.autoNoColumn)} electron-activated MS2 spectra were tagged as b/y ions: Ion series auto reads the activation of mzML input only. Set Ion series to cz, or convert the run to mzML and use auto.`
    })
  if (log.collisionalCz)
    checks.push({
      tone: 'flag',
      text: `${fmt(log.collisionalCz.collisional)} of ${fmt(log.collisionalCz.of)} MS2 spectra were activated by collision (CID, HCD) but read as c/z ions under Ion series cz; their tags are unreliable. ${
        noActivationMeta(i.input ?? '') ? 'Use Ion series by, or convert the run to mzML and use auto.' : 'Use Ion series auto.'
      }`
    })

  // ---- suggested settings
  const callOk = !lowEvidence
  // The cysteine modification among the fixed modifications the run was
  // sent, when it is not the default Carbamidomethyl: null when its list has
  // no cysteine modification; undefined when it ran with Carbamidomethyl
  // (or the list is not known).
  const sentFixed = i.params['fixed_modifications']
  const sentC = Array.isArray(sentFixed) ? (sentFixed.map(String).find((m) => /\([^)]*\bC\b[^)]*\)\s*$/.test(m)) ?? null) : undefined
  const runFixedC: string | null | undefined = sentC !== undefined && sentC !== null && /^Carbamidomethyl\b/.test(sentC) ? undefined : sentC
  const suggestions: Suggestion[] = [
    protease.state === 'call' && callOk
      ? {
          setting: 'enzyme',
          value: protease.enzyme,
          evidence: 'call',
          note: `from the digest call${protease.margin != null && protease.runnerUp ? ` (margin ${fmt(protease.margin, 2)} over ${protease.runnerUp})` : ''}${cutoffApplied ? '' : `; ${NOT_APPLIED}`}`
        }
      : {
          setting: 'enzyme',
          value: 'Trypsin/P',
          evidence: 'default',
          note:
            protease.state === 'absent'
              ? 'default; digest report not written'
              : `default; no digest call (${protease.state === 'no_call' ? protease.reason : 'too little evidence'})`
        },
    { setting: 'missed cleavages', value: '2', evidence: 'default', note: 'default, not measured' },
    alkCall?.status === 'call' && alkCall.reagent && callOk
      ? {
          setting: 'fixed C',
          value: alkCall.reagent === 'none' ? 'None (cysteines not alkylated)' : `${alkCall.reagent} (C${alkCall.mass != null ? `, +${fmt(alkCall.mass, 3)}` : ''})`,
          evidence: 'call',
          note: `from the alkylation call (not validated)${cutoffApplied ? '' : `; ${NOT_APPLIED}`}`
        }
      : runFixedC !== undefined
        ? {
            // The run was sent its own fixed modifications (a run sends only
            // what differs from the CLI's Carbamidomethyl): those, as run.
            setting: 'fixed C',
            value: runFixedC ?? 'None (no fixed cysteine modification)',
            evidence: 'run',
            note: 'as this run used; alkylation not called'
          }
        : {
      setting: 'fixed C',
      value: 'Carbamidomethyl (C, +57.021)',
      evidence: 'default',
      note:
        alkCall
          ? `default; no alkylation call (${alkylationReason(alkCall.reason, alkCall.source)})`
          : alk.state === 'counts' && !alk.placed
          ? 'default, alkylation not assessed (no tag placed in the FASTA)'
          : alk.state === 'counts'
          ? 'default; the mass-gap report has Cys gap counts, no alkylation call'
          : fasta
            ? 'default, alkylation not assessed (mass-gap report not written)'
            : 'default, alkylation not assessed (alkylation report not written)'
    },
    lab.state === 'call' && callOk && !(lab.weak && lab.label === 'label-free')
      ? { setting: 'label', value: labelMods(lab.label), evidence: 'call', note: `from the label call (${lab.label})${cutoffApplied ? '' : `; ${NOT_APPLIED}`}` }
      : {
          setting: 'label',
          value: 'none',
          evidence: 'default',
          note:
            lab.state === 'absent'
              ? 'default; label report not written'
              : lab.state === 'not_called'
                ? 'default; the label report makes no label call'
                : lab.state === 'call' && lab.weak
                ? `default; label-free from ${fmt(lab.ends)} C-terminal tag ends only (no label rule fired)`
                : `default; no label call (${lab.state === 'no_call' ? lab.reason : 'too little evidence'})`
        },
    {
      setting: 'variable M+15.995',
      value: 'Oxidation (M)',
      evidence: 'default',
      note: massgap
        ? 'default; see the mass-gap peaks in the Digest tab'
        : fasta
          ? 'default; mass gaps not assessed (mass-gap report not written)'
          : 'default; mass gaps not assessed (no FASTA)'
    }
  ]
  if (tol)
    suggestions.push(
      i.instrument
        ? { setting: 'fragment tol.', value: `${fmt(tol.value)} ${tol.unit}`, evidence: 'preset', note: `from instrument preset ${i.instrument}` }
        : { setting: 'fragment tol.', value: `${fmt(tol.value)} ${tol.unit}`, evidence: 'run', note: 'as this run used; no instrument preset chosen' }
    )
  // A tie at the top names no proteome, called or ranked: which one would
  // be arbitrary (the Species tab says No single leader).
  // At a tolerance in Da no proteome is suggested: the Species tab says not
  // to read the top taxon as the sample's organism.
  const spSuggest = (sp.state === 'called' && sp.present.length > 0 && tiedLeaders(sp.present).length < 2) || (sp.state === 'ranked' && sp.tied.length < 2)
  if (spLow)
    suggestions.push({
      setting: 'database',
      value: 'not suggested',
      evidence: 'default',
      note: `too little species evidence (${spLow.atMost ? 'at most ' : ''}${fmt(spLow.spectra)} spectra, fewer than ${fmt(spLow.min)})`
    })
  else if (callOk && daSpecies && spSuggest)
    suggestions.push({
      setting: 'database',
      value: 'not suggested',
      evidence: 'default',
      note: 'species calls are unreliable at a fragment tolerance in Da'
    })
  else if (sp.state === 'called' && sp.present.length > 0 && tiedLeaders(sp.present).length < 2 && log.speciesEvidence == null && log.ms2 == null)
    suggestions.push({ setting: 'database', value: 'not suggested', evidence: 'default', note: 'the run\'s log is not at hand, so the tolerance its MS2 were tagged at is not known' })
  else if (callOk && sp.state === 'called' && sp.present.length > 0 && tiedLeaders(sp.present).length < 2)
    suggestions.push({
      setting: 'database',
      value: `${sp.present[0].name} proteome`,
      evidence: 'call',
      note: `from the species call (tested against decoy tags; not validated)${cutoffApplied ? '' : `; ${NOT_APPLIED}`}`
    })
  // A ranking whose evidence the log does not tell (a run reopened from
  // History has no log): no database from it, since the cutoff cannot be
  // checked (review round 3).
  else if (sp.state === 'ranked' && sp.tied.length < 2 && log.speciesEvidence == null && log.ms2 == null)
    suggestions.push({
      setting: 'database',
      value: 'not suggested',
      evidence: 'default',
      note: 'the species evidence of this run is not known (its log is not at hand)'
    })
  else if (callOk && sp.state === 'ranked' && sp.tied.length < 2)
    suggestions.push({
      setting: 'database',
      value: `${sp.top.name} proteome`,
      evidence: 'ranking',
      note: `first in the species ranking: a ranking, not a detection${cutoffApplied ? '' : `; ${NOT_APPLIED}`}`
    })

  const caveats = [
    'Not validated: these are what FASTag reports, not checked search settings.',
    // Only where the check line says so: a tolerance in Da, or none known.
    ...((da || !tol || itms) && speciesRun ? ['The species calls are unreliable on ion-trap/Da data.'] : [])
  ]
  const copyText = [
    ...suggestions.map((s) => `${settingWords(s.setting)}: ${s.value} (${s.note})`),
    ...caveats.map((c) => `* ${c}`)
  ].join('\n')
  const measured = suggestions.some((x) => x.evidence === 'call' || x.evidence === 'ranking')
  const outputNotes = i.log.map((l) => l.trim()).filter((l) => /^-[a-z_]+_out\b/.test(l) || /^Failed writing /.test(l))
  return { figures, calls, checks, suggestions, caveats, lowEvidence, cutoffApplied, copyText, measured, outputNotes, ...(warning ? { warning } : {}), ...(itms && speciesRun ? { itmsDa: itms.tol } : {}) }
}

/// @p note with @p more after it: "a; more", or, when the note ends a
/// sentence, "a. More." (never "a.; more").
export function addNote(note: string, more: string): string {
  if (!/[.!?]$/.test(note)) return `${note}; ${more}`
  return `${note} ${more.charAt(0).toUpperCase()}${more.slice(1)}${/[.!?]$/.test(more) ? '' : '.'}`
}

/// The run's fragment tolerance: as a report states it (digest, label, mass
/// gap), else as the run was sent.
export function runTolerance(reports: readonly Report[], params: Record<string, unknown> | null | undefined): { value: number; unit: 'ppm' | 'Da' } | null {
  const r = reports.find((x) => x.kind === 'digest') ?? reports.find((x) => x.kind === 'label') ?? reports.find((x) => x.kind === 'massgap')
  return runFacts(r).tolerance ?? paramTolerance(params ?? {})
}

/// The species caveat of a run at a fragment tolerance in Da (the Overview's
/// daSpecies): its tolerance in Da, else null. The Species tab says it too.
export function daSpeciesTolerance(reports: readonly Report[], params: Record<string, unknown> | null | undefined): number | null {
  const tol = runTolerance(reports, params)
  return tol?.unit === 'Da' ? tol.value : null
}

/// The caveat's text, as the Overview and the Species tab say it.
export const DA_SPECIES_CAVEAT = 'species calls are unreliable on ion-trap/Da data'

function paramTolerance(p: Record<string, unknown>): { value: number; unit: 'ppm' | 'Da' } | null {
  const v = Number(p['fragment_tolerance'])
  const u = p['fragment_tolerance_unit']
  return Number.isFinite(v) && v > 0 && (u === 'ppm' || u === 'Da') ? { value: v, unit: u } : null
}

function proteaseTile(c: ProteaseCall): Tile {
  const base = { id: 'protease', label: 'Protease' }
  if (c.state === 'call')
    return {
      ...base,
      value: c.enzyme,
      tone: 'call',
      note: `${c.enzyme} fits the ${fmt(c.ends)} C-terminal tag ends best${c.runnerUp ? `; ${c.runnerUp} is next` : ''}`,
      ...(c.margin != null && c.runnerUp ? { detail: `Digest call: a lead of ${fmt(c.margin, 2)} log-likelihood per tag end over ${c.runnerUp}.` } : {})
    }
  if (c.state === 'no_call') return { ...base, value: 'no call', tone: 'nocall', note: c.why || `no digest call (${c.reason})` }
  return { ...base, value: 'not assessed', tone: 'off', note: 'the digest report was not written', action: enable('Digest report', { digest_out: 'digest.tsv' }) }
}

/// What a species tile adds when the run's log is not at hand (History).
const NO_LOG = "The run's log is not at hand, so its species evidence and the tolerance its MS2 were tagged at are not known."

/// The species tile's heading: the task is Species, the report ranks at
/// @p rank (genus by default), and says so.
export const speciesTileLabel = (rank = 'genus'): string => `Species (${rank} level)`

/// What the decoy presence call is, in words (the Species tab says the same).
export const DECOY_CALL = 'called present (tested against decoy tags)'

function genusTile(c: SpeciesCall, rank = 'genus', low: { spectra: number; min: number; atMost?: true } | null = null, ms2: number | null = null, noLog = false): Tile {
  const base = { id: 'genus', label: speciesTileLabel(rank) }
  // The Da caveat is the check line's (said once), not the tile's.
  const caveat = ''
  if (c.state === 'called') {
    // survey-5: the decoy presence call is experimental (Setup marks it so).
    const experimental = ' Experimental: the decoy presence call is not calibrated.'
    if (c.present.length === 0)
      return {
        ...base,
        value: c.noCall > 0 ? 'no presence call' : 'none detected',
        tone: 'nocall',
        note: `${c.runNoCall ? `no call for the whole run (${c.runNoCall === 'few_spectra' ? 'too few spectra with taxon evidence' : c.runNoCall === 'low_resolution' ? 'the fragment tolerance is in Da' : c.runNoCall.replace(/_/g, ' ')})` : `no ${rank} was ${DECOY_CALL}; ${c.noCall} no call, ${c.notDetected} not detected`}. This does not establish absence.${caveat}`
      }
    // Present taxa level at the top: the calls stand, no single leader.
    const tied = tiedLeaders(c.present)
    if (tied.length > 1)
      return {
        ...base,
        value: 'No single leader',
        tone: 'call',
        note: `${DECOY_CALL}, tied at the top: ${tied.map((t) => t.name).join(', ')}${
          c.present.length > tied.length ? `; also present: ${c.present.filter((t) => !tied.includes(t)).map((t) => t.name).join(', ')}` : ''
        }.${experimental}${caveat}`
      }
    const others = c.present.slice(1).map((t) => t.name)
    return {
      ...base,
      value: c.present[0].name,
      tone: 'call',
      note: `${DECOY_CALL}${others.length ? `; also present: ${others.join(', ')}` : ''}.${experimental}${noLog ? ` ${NO_LOG}` : ''}${caveat}`
    }
  }
  const by = (c: { counted: 'adjusted' | 'observed' }): string => (c.counted === 'adjusted' ? 'adjusted count' : 'observed spectra')
  // C2: below the species evidence cutoff a ranking is no result: said
  // as such, the ranking's first taxon only in the note.
  if ((c.state === 'ranked') && low)
    return {
      ...base,
      value: `too little evidence (${low.atMost ? 'at most ' : ''}${fmt(low.spectra)} spectra)`,
      tone: 'low',
      note: `${low.atMost ? `At most ${fmt(low.spectra)} spectra (the MS2 spectra read for tags) can have given` : `${fmt(low.spectra)}${ms2 != null ? ` of ${fmt(ms2)} MS2` : ''} spectra gave`} taxon evidence, fewer than the ${fmt(low.min)} a species call needs. First in the ranking: ${c.tied.length > 1 ? `a tie (${c.tied.map((t) => t.name).join(', ')})` : `${c.top.name} (${fmt(c.top.observed)} spectra)`}; a ranking, not a detection.${caveat}`
    }
  if (c.state === 'ranked' && c.tied.length > 1)
    return {
      ...base,
      value: 'No single leader',
      tone: 'nocall',
      note: `tie between ${c.tied.length} taxa at ${rank} rank: ${c.tied.map((t) => t.name).join(', ')}; a ranking, not a detection.${caveat}`
    }
  if (c.state === 'ranked')
    return {
      ...base,
      value: c.top.name,
      tone: 'call',
      note: `Most spectra (${fmt(c.top.observed)}): a ranking, not a detection. First of ${c.genera} taxa at ${rank} rank by ${by(c)}; q = ${c.top.q === null ? 'not available (tag orientation both)' : fmtQ(c.top.q)}.${noLog ? ` ${NO_LOG}` : ''}${caveat}`
    }
  if (c.state === 'none') return { ...base, value: `no ${rank}`, tone: 'nocall', note: `the species report lists no ${rank}.${caveat}` }
  return { ...base, value: 'not assessed', tone: 'off', note: 'species detection was off', action: enable('Species report', { species: true, extension: '2' }) }
}

function labelTile(c: LabelCall): Tile {
  const base = { id: 'label', label: 'Label' }
  if (c.state === 'call')
    return {
      ...base,
      value: c.label === 'label-free' ? 'none (label-free)' : c.label,
      tone: 'call',
      // A weak label-free (fewer tag ends than a call needs) says so itself.
      note: c.weak ? c.why : c.label === 'label-free' ? `No label found on ${fmt(c.ends)} C-terminal tag ends.` : `${c.label} found on ${fmt(c.ends)} C-terminal tag ends.`,
      ...(c.why && !c.weak ? { detail: c.why } : {})
    }
  if (c.state === 'no_call') return { ...base, value: 'no call', tone: 'nocall', note: c.why || `no label call (${c.reason})` }
  if (c.state === 'not_called')
    return { ...base, value: 'not called', tone: 'off', note: 'the label report has counts but no label call; the counts are in the Digest tab' }
  return { ...base, value: 'not assessed', tone: 'off', note: 'the label report was not written', action: enable('Label report', { label_out: 'label.tsv' }) }
}

/// The extension "Add FASTA and run again" runs with: tags of tag_length +
/// 2 x extension residues must reach the minimum length the recon index
/// derives for the database (8 for the human proteome on the gate, its log
/// says; the gate's fasta_recon case uses extension 3). Characterize's 2
/// gives 7 with the default tag length 3, and the CLI then places nothing.
export const FASTA_EXTENSION = 3

const intParam = (v: unknown, dflt: number): number => {
  const x = typeof v === 'string' && v.trim() !== '' ? Number(v) : typeof v === 'number' ? v : NaN
  return Number.isFinite(x) ? x : dflt
}

function alkylationTile(c: AlkylationCall, fasta: boolean, params: Record<string, unknown>, reconMin: number | null): Tile {
  const base = { id: 'alkylation', label: 'Alkylation' }
  const ext = intParam(params['extension'], 0)
  // The longest seed (tag_lengths replaces tag_length).
  const len = longestSeed(params) ?? 3
  if (c.state === 'counts' && !c.placed) {
    // Nothing placed: no measurement, not an absence of alkylation.
    const longest = len + 2 * ext
    const short = reconMin != null && longest < reconMin
    const need = reconMin != null ? Math.ceil((reconMin - len) / 2) : null
    return {
      ...base,
      value: 'not assessed (no tag placed in the FASTA)',
      tone: 'off',
      note: short
        ? `tags reach at most ${longest} residues (tag length ${len} + 2 × extension ${ext}); the recon index needs ${reconMin} (its log line)`
        : 'the mass-gap report counts no placed spectrum',
      ...(short && need != null ? { action: { kind: 'enable' as const, label: `Run again with extension ${need}`, values: { extension: String(need) } } } : {})
    }
  }
  if (c.state === 'counts') {
    const hits = c.sites.filter((s) => (s.spectra ?? 0) > 0)
    const placed = fmt(c.placed)
    return {
      ...base,
      value: 'no call (counts only)',
      tone: 'nocall',
      note: `${hits.length ? hits.map((s) => `${s.name} ${fmt(s.spectra)} of ${placed} placed spectra`).join(', ') : `no Cys alkylation gap among ${placed} placed spectra`}; this mass-gap report contains counts, not an alkylation call. The alkylation report (Characterize a run) makes that call`
    }
  }
  // Asked for and not written: the notice above the tiles says why; no action to add it.
  if (given(params['alkylation_out'])) return { ...base, value: 'not assessed', tone: 'off', note: 'the alkylation report was asked for but not written (see above)' }
  if (given(params['alkylation_tags_out'])) return { ...base, value: 'not assessed', tone: 'off', note: 'the alkylation report from tags was asked for but not written (see above)' }
  // The alkylation report places tags on a shipped proteome (or the FASTA
  // given): the extension it needs follows the proteome and the tag length
  // (products.ts alkylationExtension), as the Setup toggle raises it.
  const withAlk = { ...(params as Record<string, ParamValue>), alkylation_out: 'alkylation.tsv' }
  // On a FASTA of the user's nothing is raised (its length follows its
  // size): the note says what a human-sized one needs.
  const raise = alkylationExtension(withAlk)
  const short = alkylationShipped(withAlk) ? null : alkylationShort(withAlk)
  const target = alkylationTarget(withAlk)
  return {
    ...base,
    value: 'not assessed',
    tone: 'off',
    note: `the alkylation report was not written${raise ? `; adding it raises the extension from ${ext} to ${raise}, so tags reach the ${target} residues the proteome needs` : short ? `; on this database it needs extension ${short}${Number(String(params['recon_min_length'] ?? '')) > 0 ? '' : ' for a human-sized one'}` : alkylationTagOnly(withAlk) ? '; it needs no database (the call is read off the tags)' : ''}`,
    action: enable('Alkylation report', { alkylation_out: 'alkylation.tsv', ...(raise ? { extension: raise } : {}) })
  }
}

/// The reasons of an alkylation no call, in words; @p source: the call's
/// (format 2), whose tag votes are not spectra with one cysteine.
export function alkylationReason(reason: string | undefined, source?: string): string {
  const fromTags = source === 'tags' || source === 'tags+placement'
  switch (reason) {
    case 'tags_too_short':
      return 'no tag reaches the length the proteome needs (8 residues for human or mouse, 7 for yeast or E. coli)'
    case 'few_cys_spectra':
      return fromTags ? 'too few tag votes for a cysteine form' : 'too few spectra with one cysteine'
    case 'ambiguous':
      return 'no reagent has a clear majority'
    case 'unresolved_forms':
      return 'the fragment tolerance cannot tell two cysteine forms apart'
    case 'disagree':
      return 'the tags and the placements on the database call different reagents'
    case 'alias_needs_database':
      return 'the reagent the tags favour has the mass of two residues, so it needs a protein database to confirm'
    default:
      return reason ? reason.replace(/_/g, ' ') : 'no reason given'
  }
}

/// Codex7 review n1: what the Overview tile and the Digest panel say of a
/// tag candidate only a protein database can confirm (no_call
/// alias_needs_database).
export const CANDIDATE_NOTE = (name: string): string => `Candidate: ${name} — needs a protein database to confirm`
export const CANDIDATE_HINT =
  'run again with a FASTA (Protein database) or a shipped proteome (Alkylation proteome): its placements confirm the candidate'

/// The tile of an alkylation report (-alkylation_out): its call or its no
/// call with the reason; too short tags offer the run with extension 3.
function alkylationReportTile(c: AlkylationReport, params: Record<string, unknown>): Tile {
  const base = { id: 'alkylation', label: 'Alkylation' }
  const db = c.databaseSource ? ` on ${c.databaseSource.replace(/^bundled:/, 'the shipped ').replace(/^proteome$/, 'the proteome given')}` : ''
  // Format 2: the call is read off the tags (no database); the placements
  // on a database, when given, refine it (source).
  const fromTags = c.source === 'tags' || c.source === 'tags+placement'
  // Release-gate review n4: the share is over the reported denominator (the
  // share row's n), which from format 3 holds the conflicted votes too, and
  // from format 4 the abstained tag votes (codex6 review n1).
  const abstained = c.abstained ?? 0
  const extra = c.voted != null && c.binned != null && c.voted > c.binned ? c.voted - c.binned : 0
  const conflicted = Math.max(0, extra - abstained)
  const parts = [`${fmt(c.binned)} for a form`, ...(conflicted ? [`${fmt(conflicted)} conflicted`] : []), ...(abstained ? [`${fmt(abstained)} abstained`] : [])]
  const counted = extra
    ? fromTags
      ? `${fmt(c.voted)} tag votes (${parts.join(', ')})${c.source === 'tags+placement' ? `; the placements${db} agree` : ', no database'}`
      : `${fmt(c.voted)} spectra with one cysteine (${fmt(c.binned)} binned, ${fmt(conflicted)} conflicted)${db}`
    : fromTags
      ? `${fmt(c.binned)} spectra whose tags read a cysteine${c.source === 'tags+placement' ? `; the placements${db} agree` : ', no database'}`
      : `${fmt(c.binned)} spectra with one cysteine${db}`
  if (c.status === 'call')
    return {
      ...base,
      value: c.reagent === 'none' ? 'none (not alkylated)' : (c.reagent ?? 'call'),
      tone: 'call',
      note: `${c.share != null ? `${pct(c.share)} of ` : ''}${counted}; ${fromTags ? 'experimental' : 'not validated'}`
    }
  // Codex7 review n1: the tags favour a form whose C reads like two residues
  // (CAM = C + G): named as the candidate only, to confirm with a database.
  if (c.reason === 'alias_needs_database') {
    const name = c.candidate ?? 'a reagent'
    const placed = c.databaseSource != null && c.databaseSource !== 'none'
    return {
      ...base,
      value: `Candidate: ${name}`,
      tone: 'nocall',
      note: `needs a protein database to confirm${c.share != null ? ` (${pct(c.share)} of ${fmt(c.voted)} tag votes)` : ''}; ${placed ? `the placements on the database do not confirm it (${alkylationReason(c.placement?.reason)})` : CANDIDATE_HINT}`
    }
  }
  // Too short tags for the proteome: the call's reason (format 1, where it is
  // the placement call), or the placement call's in format 2, where the
  // report's call is then the tag call's no call (neither calls).
  const short = c.reason === 'tags_too_short' || c.placement?.reason === 'tags_too_short'
  const fewVotes = c.source === 'tags' && c.reason === 'few_cys_spectra'
  if (fewVotes && !short)
    return {
      ...base,
      value: 'no call',
      tone: 'nocall',
      note: `${fmt(c.binned)} spectra vote from their tags, fewer than the call needs; longer tags (Extension) give more votes`
    }
  // The extension the run's proteome needs at its tag length; a FASTA of
  // the user's needs about 8 residues (its index sets the length). A format
  // 1 report on a shipped proteome may come from auto, which then meant
  // human: its database_source names the proteome.
  const shipped = c.databaseSource?.startsWith('bundled:') ? c.databaseSource.slice('bundled:'.length) : null
  const p = (shipped ? { ...params, alkylation_proteome: shipped } : params) as Record<string, ParamValue>
  const need = short ? alkylationShort(p) : null
  const target = alkylationTarget(p)
  const tooShort = `no tag reaches the ${target} residues the proteome needs`
  const tags = fewVotes ? `${fmt(c.binned)} spectra vote from their tags, fewer than the call needs` : alkylationReason(c.reason, c.source)
  return {
    ...base,
    value: 'no call',
    tone: 'nocall',
    note: c.reason === 'tags_too_short' ? tooShort : short ? `${tags}; the placements: ${tooShort}` : alkylationReason(c.reason, c.source),
    ...(need ? { action: { kind: 'enable' as const, label: `Run again with extension ${need}`, values: { extension: need } } } : {})
  }
}

// ---- what the Overview shows of a workflow ---------------------------------

/// The tiles of @p o worth showing for a run sent @p params: MS2 spectra and
/// tags always, every other only when the run asked for its report
/// (doc/GUI-WORKFLOWS.md 3: no "not assessed" tile for a report nobody
/// asked for).
export function shownTiles(o: Overview, params: Record<string, unknown>): { figures: Tile[]; calls: Tile[] } {
  const on = (n: string): boolean => given(params[n])
  const want: Record<string, boolean> = {
    spectra: true,
    tags: true,
    instrument: on('digest_out') || on('label_out') || on('massgap_out') || on('qc_out'),
    'qc-tagged': on('qc_out'),
    'qc-charge': on('qc_out'),
    'qc-kit': on('qc_out'),
    'qc-redundancy': on('qc_out'),
    shortlist: on('shortlist_out'),
    placed: on('delta_counts_out'),
    topshift: on('delta_out'),
    tagged: on('census') || on('census_sorted_out'),
    'ident-score': on('census_sorted_out'),
    identified: on('census_sorted_out') && on('census_ids'),
    candidates: on('census_sorted_out') && on('census_ids'),
    // The digest filter's count is the Digest tab's (DigestPanel), not a
    // figure of the run.
    filtered: false,
    glyco: on('glyco'),
    protease: on('digest_out'),
    genus: on('species'),
    label: on('label_out'),
    alkylation: on('alkylation_out') || on('alkylation_tags_out') || on('massgap_out')
  }
  return { figures: o.figures.filter((t) => want[t.id]), calls: o.calls.filter((t) => want[t.id]) }
}

/// The tiles of each workflow's main result (doc/GUI-WORKFLOWS.md 1): shown
/// first, in the grid of the counts, not on a row of their own below them.
const LEAD_TILES: Record<string, string[]> = {
  'run-qc': ['qc-tagged', 'instrument', 'qc-charge', 'qc-kit', 'qc-redundancy'],
  'mass-shift': ['topshift', 'placed'],
  species: ['genus'],
  'db-reduction': ['shortlist'],
  triage: ['ident-score', 'identified', 'candidates', 'tagged'],
  characterize: ['protease', 'label', 'genus', 'glyco', 'alkylation']
}

/// @p tiles with the workflow's own (LEAD_TILES) first among the figures.
export function leadTiles(tiles: { figures: Tile[]; calls: Tile[] }, workflowId?: string | null): { figures: Tile[]; calls: Tile[]; lead?: number } {
  const ids = (workflowId && LEAD_TILES[workflowId]) || []
  if (!ids.length) return tiles
  const all = [...tiles.figures, ...tiles.calls]
  const lead = ids.map((id) => all.find((t) => t.id === id)).filter((t): t is Tile => !!t)
  const isLead = (t: Tile): boolean => lead.includes(t)
  return { figures: [...lead, ...tiles.figures.filter((t) => !isLead(t))], calls: tiles.calls.filter((t) => !isLead(t)), lead: lead.length }
}

// A suggested setting in the words of the search engine forms (the key
// stays the short token the tests and exports match on).
const SETTING_WORDS: Record<string, string> = {
  enzyme: 'Enzyme',
  'missed cleavages': 'Missed cleavages',
  'fixed C': 'Fixed cysteine modification',
  label: 'Label',
  'variable M+15.995': 'Variable modification (M +15.995)',
  'fragment tol.': 'Fragment tolerance',
  database: 'Database'
}
export const settingWords = (s: string): string => SETTING_WORDS[s] ?? s
