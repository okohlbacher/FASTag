// The reports of the workflows as Results views (doc/GUI-WORKFLOWS.md 3):
// the QC report of Run QC as headline tiles, small charts and every other
// row under "All values" (qcModel.ts, QcCharts.tsx),
// the protein shortlist of Database reduction as a ranked table with its
// reduced FASTA and engine configuration, the identifiability ranking of
// Identifiability triage with an identified/unknown/not identified filter,
// and any other FASTag TSV (the survey's per-spectrum and accounting tables,
// the census summary) as a generic table. Each reads the file the backend
// resolved for the run; a report that cannot be read says so.

import { useEffect, useMemo, useRef, useState, type JSX } from 'react'
import DataTable, { type Column } from './DataTable'
import { baseName } from '../digestReport'
import { stripExt } from '../app/paths'
import { EVALUE_TITLE, evalueText, spectrumHint } from '../ResultsTable'
import { PARAM_BY_NAME, choiceText, humanName } from '../paramLayout'
import ReportHeader from './ReportHeader'
import ProductFiles from './ProductFiles'
import { ExportShown, exportName } from './exportRows'
import { evidenceText, isKitCallKey, kitCallOf, reporterChannels, unassessedKits, type ReporterChannel } from './calls'
import { SHIFT_MIN_DA, shortlistFacts } from './overview'
import { UnshiftedLine, listedGap } from './unshifted'
import TriageOverview, { NO_IDS } from './TriagePanel'
import { OBSERVED_SHARE, QC_HOW_TO_READ, prose, noKitNote, TILE_KEYS, assessability, caveats, chargeBars, ionCurrentRows, psmRows, runLevelRows, kitLine, msLevels, pctText, qcChannels, qcTiles, resolutionClasses, valueGroups, type Group as QcGroup, type ResClass, type SpectrumTypes } from './qcModel'
import { BarChart, ResolutionChart, StackChart } from './QcCharts'
import { QC_SECTION, QC_TILE_SECTION, focusHeading } from './tileLinks'
import { MONITOR_KEYS, monitorRows, monitorWindows, yieldBars } from './qcMonitor'
import { IconChevron } from '../icons'

export type ReportKind = 'qc' | 'shortlist' | 'triage' | 'generic'

interface Tsv {
  /// Lines starting with '#' before the header (the shortlist's caveats).
  notes: string[]
  columns: string[]
  rows: string[][]
}

/// A TSV as FASTag writes its reports: '#' comment lines, a header, rows.
export function parseTsv(text: string): Tsv {
  const lines = text.replace(/\r/g, '').split('\n')
  const notes: string[] = []
  let i = 0
  for (; i < lines.length && lines[i].startsWith('#'); i++) notes.push(lines[i].replace(/^#\s*/, ''))
  const columns = (lines[i] ?? '').split('\t').filter((c, j, a) => c !== '' || j < a.length - 1)
  const rows = lines
    .slice(i + 1)
    .filter((l) => l.trim() !== '' && !l.startsWith('#'))
    .map((l) => l.split('\t'))
  return { notes, columns, rows }
}

const isNum = (s: string): boolean => s.trim() !== '' && Number.isFinite(Number(s))
const fmtInt = (n: number): string => n.toLocaleString('en-US')

/// A header in words: ident_score -> Ident score.
export const headText = (c: string): string => {
  const s = c.replace(/_/g, ' ')
  return s.charAt(0).toUpperCase() + s.slice(1)
}

/// The report at @p path, read again on each @p gen (an explicit open or a
/// finished run bumps it: the file may have been rewritten at that path).
function useReport(path: string, gen = 0): { tsv: Tsv | null; error: string | null } {
  const [state, setState] = useState<{ path: string; gen: number; tsv: Tsv | null; error: string | null }>({ path: '', gen: 0, tsv: null, error: null })
  useEffect(() => {
    let live = true
    window.fastag
      .report(path)
      .then((t) => live && setState({ path, gen, tsv: t == null ? null : parseTsv(t), error: t == null ? 'The run did not write this report.' : null }))
      .catch((e: unknown) => live && setState({ path, gen, tsv: null, error: `Cannot read ${path}: ${e instanceof Error ? e.message : String(e)}` }))
    return () => {
      live = false
    }
  }, [path, gen])
  return state.path === path && state.gen === gen ? state : { tsv: null, error: null }
}

/// How a column of a FASTag table is shown: its header in words, and its
/// cells as the Tags table shows them (scan number with the native ID as a
/// tooltip, m/z to 4 decimals, RT in minutes).
interface Format {
  label?: string
  /// What the column holds: its header tooltip (M5, B m1).
  head?: string
  text?(v: string): string
  title?(v: string): string | undefined
  num?: boolean
}

/// The shortlist's reasons in words.
const REASON_WORDS: Record<string, string> = {
  selected: 'kept',
  below_min_spectra: 'too few spectra',
  below_top: 'beyond the top proteins kept',
  subsumed: 'its spectra belong to a higher-ranked protein',
  decoy: 'a decoy entry'
}

/// The census status in words (tagged: a tag passed the E-value cutoff, as
/// the glossary's Tagged spectrum).
export const statusText = (v: string): string => v.replace(/_/g, ' ')

/// The identified column (census_ids): 1 identified, 0 not, empty unknown
/// (the CLI could not tell).
export type IdState = 'identified' | 'not' | 'unknown'
export function idState(v: string | undefined): IdState {
  const t = (v ?? '').trim().toLowerCase()
  if (t === '1' || t === 'true' || t === 'yes') return 'identified'
  if (t === '0' || t === 'false' || t === 'no') return 'not'
  return 'unknown'
}

const FORMATS: Record<string, Format> = {
  spectrum: { label: 'Spectrum', head: 'The spectrum: its scan number (the full native ID in the cell tooltip).', text: (v) => spectrumHint(v) || v, title: (v) => v },
  precursor_mz: { label: 'Precursor m/z', head: 'The m/z of the precursor ion the spectrum was recorded from.', text: (v) => (isNum(v) ? Number(v).toFixed(4) : v), num: true },
  rt: { label: 'RT (min)', head: 'Retention time, in minutes.', text: (v) => (isNum(v) ? (Number(v) / 60).toFixed(2) : v), num: true },
  ident_rank: { label: 'Rank', head: 'The spectrum\'s place in the ranking by identifiability (1 = most identifiable).' },
  ident_score: { label: 'Identifiability', head: 'How identifiable the spectrum looks from its tags, 0 to 1 (higher is better); an experimental ranking, not a quality call.', text: (v) => (isNum(v) ? Number(v).toFixed(3) : v) },
  best_evalue: { label: 'Best E-value', head: `The E-value of the spectrum's best tag. ${EVALUE_TITLE}`, text: evalueText, num: true },
  pre_best_evalue: { label: 'Best E-value before filtering', head: `The best tag's E-value before the database filter removed tags. ${EVALUE_TITLE}`, text: evalueText, num: true },
  evalue: { label: 'E-value', head: EVALUE_TITLE, text: evalueText, num: true },
  best_len: { label: 'Best tag length', head: 'Residues in the best tag (lowest E-value).' },
  // database-10: in words, as MANUAL 3 names them.
  max_len: { label: 'Longest tag', head: 'Residues in the longest reported tag.' },
  res_cover: { label: 'Residues covered', head: 'Residues of the peptide the reported tags cover together; comparable with the peptide length.' },
  pre_best_len: { label: 'Best tag length before filtering', head: 'Residues in the best tag before the database filter.' },
  best_min_conf: { label: 'Lowest residue confidence', head: 'The weakest step score of the best tag, from 0 to 1.' },
  best_mean_conf: { label: 'Mean residue confidence', head: 'The average step score of the best tag, from 0 to 1.' },
  pre_best_mean_conf: { label: 'Mean residue confidence before filtering', head: 'The average step score of the best tag before the database filter, from 0 to 1.' },
  best_tic: { label: 'Tag intensity', head: 'The summed intensity of the best tag\'s peaks.' },
  tag_cover: { label: 'Tag coverage (m/z)', head: 'The m/z range covered by the reported tags together.' },
  pre_tag_cover: { label: 'Tag coverage before filtering', head: 'The m/z range covered by the tags before the database filter.' },
  charge_given: { label: 'Charge given', head: 'The precursor charge the file states (0 = none).' },
  charge_used: { label: 'Precursor charge', head: 'The precursor charge FASTag used (2 when the file states none).' },
  index: { label: 'Index', head: 'The spectrum\'s position in the input.' },
  n_peaks: { label: 'Peaks', head: 'Peaks in the spectrum (positive intensity).' },
  n_peaks_kept: { label: 'Peaks kept', head: 'Peaks left after the precursor cut, deisotoping and the peak budget.' },
  n_edges: { label: 'Residue steps', head: 'Pairs of peaks one residue mass apart, over all fragment charges.' },
  n_compl: { label: 'Complement pairs', head: 'Kept peaks whose complement (precursor minus the peak) is there too.' },
  int_gini: { label: 'Intensity spread (Gini)', head: 'How unevenly the intensity is spread over the peaks, 0 (even) to 1.' },
  // Census 4: summed intensity and Xrea (Na & Paek 2006) of the peaks as read.
  tic: { label: 'Total ion current', head: 'Total ion current: the summed intensity of the spectrum\'s peaks (positive, finite), as read, before any processing.', text: (v) => (isNum(v) ? Number(v).toPrecision(4) : v), num: true },
  xrea: { label: 'Xrea', head: 'Xrea (Na and Paek, 2006): how unevenly the intensity is spread over the peaks, 0 to below 1; high when a few strong peaks of similar height stand over many weak ones, 0 for equal intensities.' },
  n_found: { label: 'Tags found', head: 'Tags found in the spectrum before the database filter.' },
  n_reported: { label: 'Tags reported', head: 'Tags written to the tags table for the spectrum.' },
  // The CLI's tag status (tagged, no tags, ...), not the identification.
  status: { label: 'Tag status', head: 'tagged: a tag at or below the E-value cutoff; placed: placed on the database; no tags, too few peaks, filtered and others: why there is none.', text: (v) => statusText(v) },
  identified: {
    label: 'Identified',
    head: 'Whether the identifications given name this spectrum: yes, no, or unknown.',
    text: (v) => {
      const s = idState(v)
      return s === 'identified' ? 'yes' : s === 'not' ? 'no' : 'unknown'
    },
    num: false
  },
  // -census_ids: an unidentified spectrum with a tag at or below the triage E-value.
  triage: { label: 'Triage candidate', head: 'Not identified, with a tag at or below the Triage E-value: for a second search.', text: (v) => (v === '1' ? 'yes' : v === '0' ? 'no' : ''), num: false },
  accession: { label: 'Accession', head: 'The protein\'s database identifier.' },
  kept: { label: 'Kept', head: 'Whether the protein is kept on the shortlist.', text: (v) => (v === '1' ? '✓' : v === '0' ? '–' : v), num: false },
  reason: { label: 'Reason', head: 'Why the protein is kept or not.', text: (v) => REASON_WORDS[v] ?? v.replace(/_/g, ' ') },
  nsaf: { label: 'NSAF', head: 'Normalized spectral abundance factor: spectra per protein length, normalized over the shortlist.', text: (v) => (isNum(v) ? Number(v).toPrecision(3) : v) }
}

/// B m7: the columns of the survey's per-spectrum table (-delta_spectra_out,
/// README) and of the accounting, in words: their header tooltips, and a
/// label where the plain words of the column name mislead.
const AUTO_HEAD: Record<string, string> = {
  delta: 'The mass shift (Da): precursor mass minus peptide mass.',
  row: 'The row of the mass-shift table this spectrum counts in (- for none).',
  interp: 'What the shift could be: sub: a substitution, mod: a modification; ? or unexplained: none.',
  peptide: 'The database peptide the tag is placed on.',
  site: 'The residue of the best-scoring site.',
  site_pos: 'The position of that site in the peptide (1-based).',
  localized: 'The site class when the shift is localized; - when it is not, or exact.',
  loc_evidence: 'Site-determining ions or peaks for the localization.',
  delta_full: 'The mass shift (Da), unrounded.',
  tag: 'The tag that was placed.',
  protein: 'The database protein.',
  pos: 'Where the tag starts in the peptide (1-based).',
  orientation: 'forward: read as a y ion series; reversed: read as b ions.',
  gap_side: 'The side of the tag the mass gap is on: N, C, or - when exact.',
  flank: 'precursor: the flank is the precursor less a fragment (where an isotope or charge error lands); fragment: a fragment mass.',
  region: 'The residues (1-based) the shift may sit on.',
  charge: 'The precursor charge used.',
  charge_source: 'Where the charge comes from: given by the file, inferred, or assumed 2+.',
  precursor_isotope: 'The precursor isotope offset of the tagged hypothesis.',
  loc_class: 'How the site was decided: fragment, sequence, ambiguous, unlocalized, or -.',
  loc_score: 'The score of the best site.',
  loc_ties: 'Other sites with the same score.',
  loc_excluded: 'Loss satellites not counted for the localization.',
  null_class: 'The site class on shifted peaks (the false-localization null), when that check was on.',
  null_evidence: 'The site evidence on shifted peaks (the false-localization null).',
  obs_class: 'The observation class of the spectrum (see Help, Mass-shift survey).',
  obs_detail: 'The detail of that class.',
  n_placements: 'Placements of the selected tag on the database.',
  n_exact: 'Of them, placements without a mass shift.',
  n_gapped: 'Of them, placements with a mass shift.',
  n_peptides: 'Distinct peptides among them (I and L counted as one).',
  tag_support: 'Other placed tags of the spectrum that agree: same peptide, shift within 0.05 Da.',
  tags_placed: 'Tags of the spectrum placed on the database.',
  placements: 'Every placement: protein|peptide|position|forward or reversed|shift.',
  res_cover_exact: '1 when every tag was placed exactly (Residues covered is then exact); 0 when it is a lower bound.',
  key: 'What is counted.',
  value: 'The count or value.',
  n: 'What the value is out of.',
  description: 'The row in words.'
}
const AUTO_LABEL: Record<string, string> = {
  interp: 'Interpretation',
  pos: 'Tag start',
  loc_evidence: 'Site evidence',
  delta_full: 'Shift (unrounded)',
  obs_class: 'Observation class',
  obs_detail: 'Observation detail',
  n_exact: 'Exact placements',
  n_gapped: 'Shifted placements',
  n_placements: 'Placements',
  n_peptides: 'Peptides',
  null_class: 'Null site class',
  null_evidence: 'Null site evidence',
  loc_class: 'Site class',
  loc_score: 'Site score',
  loc_ties: 'Site ties',
  loc_excluded: 'Satellites left out',
  res_cover_exact: 'Residues covered exactly',
  delta: 'Shift (Da)'
}

/// The columns of a table, numbers right-aligned and sorted as numbers.
function columnsOf(tsv: Tsv): Column[] {
  return tsv.columns.map((c, j) => {
    const f = FORMATS[c] ?? {}
    const num = f.num ?? tsv.rows.slice(0, 50).every((r) => r[j] === undefined || r[j] === '' || r[j] === '-' || isNum(r[j]))
    const raw = (i: number): string => tsv.rows[i][j] ?? ''
    return {
      id: c,
      label: f.label ?? AUTO_LABEL[c] ?? headText(c),
      title: f.head ?? AUTO_HEAD[c],
      num,
      mono: c === 'accession',
      text: f.text ? (i: number) => f.text!(raw(i)) : c === 'interp' ? (i: number) => (raw(i).trim() === '?' ? 'unexplained' : raw(i)) : raw,
      // A blank cell is no value: it sorts last, not as 0 (Number('')).
      key: num ? (i: number) => (raw(i).trim() === '' ? NaN : Number(raw(i))) : undefined,
      cellTitle: f.title ? (i: number) => f.title!(raw(i)) : undefined,
      // The native ID: the scan links to the Spectrum tab (spectrumLink.ts).
      spectrum: c === 'spectrum' ? (i: number) => (raw(i) === '-' ? '' : raw(i)) : undefined
    }
  })
}

// ---- QC --------------------------------------------------------------------

export type QcRow = { sec: string; key: string; value: string; n: string; desc: string }

function qcRows(tsv: Tsv): QcRow[] {
  const col = (n: string): number => tsv.columns.indexOf(n)
  const [s, k, v, n, d] = [col('section'), col('key'), col('value'), col('n'), col('description')]
  return tsv.rows.map((r) => ({ sec: r[s] ?? '', key: r[k] ?? '', value: r[v] ?? '', n: n >= 0 ? (r[n] ?? '') : '', desc: d >= 0 ? (r[d] ?? '') : '' }))
}

/// A row that says nothing: a count of 0 out of none ("0 of 0 …").
const empty = (r: QcRow): boolean => /^0(\.0+)?$/.test(r.value) && (r.n === '0' || r.n === '-' || r.n === '')

/// Rows that only say which format the report follows.
const FORMAT_KEYS = new Set(['qc_version', 'run_report_version'])

/// QC keys in words. A key not listed reads as its words (headText), with
/// MS1, MS2, TMT and iTRAQ spelt as such.
const QC_WORDS: Record<string, string> = {
  version: 'FASTag version',
  input: 'Input',
  spectra_input: 'Spectra in the input',
  spectra_read: 'Spectra read',
  subsampled: 'Subsampled',
  count_ms1: 'MS1 spectra',
  count_ms2: 'MS2 spectra',
  sps_ms3: 'SPS MS3 spectra',
  ms2_tagged_e001: 'MS2 with a tag at E ≤ 0.01',
  tag_yield: 'Tag yield (E ≤ 0.01)',
  tag_end_kr_share: 'Tag ends at K or R (cleavage)',
  silac: 'SILAC labels (experimental)',
  silac_unconfirmed: 'SILAC labels not confirmed (experimental)',
  redundancy_ms2: 'MS2 clustered for redundancy',
  redundancy_share: 'Redundant MS2 (spectrum clusters)',
  redundancy_clusters: 'Spectrum clusters',
  redundancy_largest: 'Largest spectrum cluster',
  redundancy_pairs_compared: 'Spectrum pairs compared',
  redundancy_components_split: 'Large groups split',
  redundancy_tag_share: 'Redundant MS2 (same best tag)',
  redundancy_tag_clusters: 'Same-tag clusters',
  redundancy_tag_largest: 'Largest same-tag cluster',
  redundancy_tag_pairs_compared: 'Same-tag pairs compared',
  redundancy_tag_components_split: 'Large same-tag groups split',
  reporter_compatible_kits: 'Compatible isobaric kits',
  instrument_model: 'Instrument',
  instrument_serial_number: 'Serial number',
  start_timestamp: 'Started',
  unknown_charge: 'Precursors without a charge',
  isotope_error: 'Precursor isotope offsets',
  ion_series: 'Ion series',
  ion_series_by: 'Read as b/y ions',
  ion_series_cz: 'Read as c/z ions',
  pick_profile: 'Profile picking',
  profile_ms2_picked: 'Profile MS2 centroided',
  profile_ms2_kept: 'Profile MS2 tagged as profile'
}
const TOKEN_WORDS: Record<string, string> = { ms1: 'MS1', ms2: 'MS2', ms3: 'MS3', tmt: 'TMT', itraq: 'iTRAQ', sps: 'SPS' }

/// A QC key in words: count_ms2_FTMS -> MS2 spectra, FTMS.
export function qcKeyText(key: string): string {
  if (Object.prototype.hasOwnProperty.call(QC_WORDS, key)) return QC_WORDS[key]
  let m = /^precursor_charge_(\d+)$/.exec(key)
  if (m) return m[1] === '0' ? 'Precursor charge unknown' : `Precursor charge ${m[1]}`
  m = /^count_ms(\d)_(.+)$/.exec(key)
  if (m) return `MS${m[1]} spectra, ${m[2]}`
  m = /^analyzer_source_(.+)$/.exec(key)
  if (m) return `Analyser class from ${m[1] === 'none' ? 'nothing (unknown)' : m[1] === 'run' ? 'the run default' : `the ${m[1]}`}`
  m = /^activation_(.+)$/.exec(key)
  if (m) return `Activation: ${m[1]}`
  m = /^charge_(.+)$/.exec(key)
  if (m) return `Charge ${m[1]}`
  m = /^resolution_(stated|measured|source)_(.+)$/.exec(key)
  if (m) return `Resolution ${m[1]}, ${m[2].replace(/_ms(\d)$/, ' MS$1')}`
  m = /^resolution_(.+)$/.exec(key)
  if (m) return `Resolution, ${m[1].replace(/_ms(\d)$/, ' MS$1')}`
  const words = key.split('_').map((w, i) => TOKEN_WORDS[w.toLowerCase()] ?? (/[A-Z]/.test(w) ? w : i === 0 ? w.charAt(0).toUpperCase() + w.slice(1) : w))
  return words.join(' ')
}

/// One shown row of the QC table: a count merged with its share
/// (precursor_charge_2 with precursor_charge_2_share: 97 (69.8%)).
export interface QcLine {
  key: string
  label: string
  value: string
  n: string
  desc: string
  empty: boolean
}

const pct = (v: string): string => (isNum(v) ? `${(Number(v) * 100).toFixed(1)} %` : v)

export function qcLines(rows: QcRow[]): QcLine[] {
  const byKey = new Map(rows.map((r) => [r.key, r]))
  const out: QcLine[] = []
  for (const r of rows) {
    if (FORMAT_KEYS.has(r.key)) continue
    // A share row goes with its count.
    if (r.key.endsWith('_share') && byKey.has(r.key.slice(0, -'_share'.length))) continue
    const share = byKey.get(`${r.key}_share`)
    const value = share && isNum(r.value) ? `${fmtInt(Number(r.value))} (${pct(share.value)})` : r.key.endsWith('_share') || r.key === 'tag_yield' ? pct(r.value) : isNum(r.value) && /^\d+$/.test(r.value) ? fmtInt(Number(r.value)) : r.value
    out.push({ key: r.key, label: qcKeyText(r.key), value, n: r.n, desc: share ? `${r.desc} ${share.desc}` : r.desc, empty: empty(r) })
  }
  return out
}

/// The n most rows of @p lines count out of, said once over the section.
function commonN(lines: QcLine[]): string | null {
  const counts = new Map<string, number>()
  for (const l of lines) if (l.n && l.n !== '-') counts.set(l.n, (counts.get(l.n) ?? 0) + 1)
  let best: string | null = null
  for (const [n, c] of counts) if (best === null || c > counts.get(best)!) best = n
  return best
}

/// The headline numbers of a QC report (MS/MS read, tag yield, instrument,
/// serial, start time, isobaric kit), each when the report has it.
export function qcSummary(rows: QcRow[]): { label: string; value: string; title?: string; warn?: boolean }[] {
  const get = (k: string): QcRow | undefined => rows.find((r) => r.key === k)
  const out: { label: string; value: string; title?: string; warn?: boolean }[] = []
  const ms2 = get('count_ms2')
  if (ms2) out.push({ label: 'MS2 spectra', value: isNum(ms2.value) ? fmtInt(Number(ms2.value)) : ms2.value, title: ms2.desc })
  const yieldRow = get('tag_yield')
  const tagged = get('ms2_tagged_e001')
  if (yieldRow && isNum(yieldRow.value))
    out.push({
      label: 'Strong tag (E ≤ 0.01)',
      value: `${(Number(yieldRow.value) * 100).toFixed(1)} %${tagged && isNum(tagged.value) ? ` (${fmtInt(Number(tagged.value))})` : ''}`,
      title: yieldRow.desc
    })
  for (const [k, label] of [
    ['instrument_model', 'Instrument'],
    ['instrument_serial_number', 'Serial'],
    ['start_timestamp', 'Started']
  ] as const) {
    const r = get(k)
    if (r) out.push({ label, value: r.value, title: r.desc })
  }
  // qc_version 3: one kit, or the short list the channels leave, said
  // with how it was decided; it replaces the list of compatible kits.
  const call = kitCallOf(get)
  if (call) {
    out.push({
      label: 'Isobaric kit',
      value: call.text,
      title: [evidenceText(call.evidence), call.note].filter(Boolean).join('. '),
      // A conflict of label mass and channels is a warning, not a kit.
      ...(call.evidence === 'label_conflict' ? { warn: true } : {})
    })
    return out
  }
  const kits = get('reporter_compatible_kits')
  // "none" also when no kit could be assessed (unassessedKits): that is no
  // call, said as such, with the reason as the tooltip.
  const why = kits ? unassessedKits(kits.value, rows) : null
  if (kits)
    out.push(
      why
        ? { label: 'Isobaric kit', value: 'Not assessable', title: `No kit could be assessed${why.length ? `: ${why.join('; ')}` : ''}.` }
        : kits.value === 'none'
          ? { label: 'Isobaric kit', value: 'None seen', title: noKitNote(rows) ?? kits.desc }
          : { label: 'Isobaric kit', value: kits.value.replace(/,/g, ', '), title: kits.desc }
    )
  return out
}

/// The rows the summary strip shows (qcSummary): said there once, not again
/// in the table. The yield's count goes with the yield.
const SUMMARY_KEYS: Record<string, string[]> = {
  'MS2 spectra': ['count_ms2'],
  'Strong tag (E ≤ 0.01)': ['tag_yield', 'ms2_tagged_e001'],
  Instrument: ['instrument_model'],
  Serial: ['instrument_serial_number'],
  Started: ['start_timestamp'],
  'Isobaric kit': ['reporter_compatible_kits']
}
export const summaryKeys = (summary: { label: string }[]): Set<string> => new Set(summary.flatMap((x) => SUMMARY_KEYS[x.label] ?? []))

/// The QC page: headline tiles, small charts of the distributions, and every
/// other row behind one "All values" disclosure (qcModel.ts, QcCharts.tsx).
function QcView({ tsv, path, spectrumTypes = null }: { tsv: Tsv; path: string; spectrumTypes?: SpectrumTypes | null }): JSX.Element {
  const rows = useMemo(() => qcRows(tsv), [tsv])
  const summary = useMemo(() => qcSummary(rows), [rows])
  const model = useMemo(() => {
    const strip = summaryKeys(summary)
    for (const k of TILE_KEYS) strip.add(k)
    for (const k of MONITOR_KEYS) strip.add(k)
    // With a kit call (qc_version 3) its rows are the kit tile and the
    // channel table; the list of compatible kits is left out.
    const v3 = rows.some((r) => r.key === 'reporter_kit')
    const said = (k: string): boolean => strip.has(k) || (v3 && (isKitCallKey(k) || k === 'reporter_compatible_kits'))
    return {
      tiles: qcTiles(rows, summary, spectrumTypes),
      levels: msLevels(rows),
      caveats: caveats(rows),
      charge: chargeBars(rows),
      resolution: resolutionClasses(rows),
      assess: assessability(rows),
      channels: qcChannels(rows),
      kit: kitLine(rows, summary),
      ion: ionCurrentRows(rows),
      psm: psmRows(rows),
      run: runLevelRows(rows),
      monitor: monitorRows(rows),
      minutes: yieldBars(monitorWindows(rows)),
      groups: valueGroups(rows, qcLines(rows), said)
    }
  }, [rows, summary, spectrumTypes])
  const run = (k: string): string | undefined => rows.find((r) => r.key === k)?.value
  // A kit call (qc_version 3) is said also without assessability or channel rows.
  const reporters = model.assess.length > 0 || model.channels.channels.length > 0 || rows.some((r) => r.key === 'reporter_kit')
  // Every MS2 assessable for every family: one sentence, not a chart of full bars.
  const assessAll = model.assess.length > 0 && model.assess.every((s) => s.segments.length === 1 && s.segments[0].id === 'assessable')
  // The sections on the page a tile can move to.
  const shownSections = new Set<string>([
    ...(model.levels.length > 0 ? [QC_SECTION.spectra] : []),
    ...(model.charge.length > 0 ? [QC_SECTION.charge] : []),
    ...(reporters ? [QC_SECTION.reporters] : [])
  ])
  const toSection = (id: string): void => {
    const el = document.getElementById(id)
    if (el) focusHeading(el)
  }
  return (
    <div className="qc-view">
      {model.tiles.length > 0 && (
        <h3 className="section-label" id={QC_SECTION.summary}>
          Summary
        </h3>
      )}
      {model.tiles.length > 0 && (
        <p className="hint qc-read" data-testid="qc-how-to-read">
          {QC_HOW_TO_READ}
        </p>
      )}
      {model.tiles.length > 0 && (
        <dl className="qc-strip qc-tiles" aria-label="QC summary">
          {model.tiles.map((x) => {
            // A tile with a section below moves to it (tileLinks.ts).
            const to = QC_TILE_SECTION[x.label]
            const go = to && shownSections.has(to) ? () => toSection(to) : null
            return (
            <div key={x.label} className={`stat${x.low ? ' low' : ''}`} data-link={go ? '' : undefined} title={x.title} onClick={go ? (e) => { if (!(e.target as HTMLElement).closest('button') && !window.getSelection()?.toString()) go() } : undefined}>
              <dt>
                {go ? (
                  <button type="button" className="tile-open" onClick={go} aria-label={`${x.label}: go to its section`}>
                    {x.label}
                    <IconChevron size={10} />
                  </button>
                ) : (
                  x.label
                )}
              </dt>
              <dd className={x.warn ? 'warn-text' : undefined}>{x.value}</dd>
              {x.sub && <dd className="qc-sub">{x.sub}</dd>}
              {x.meter != null && (
                <dd className="qc-meter" aria-hidden="true">
                  <span style={{ width: `${x.meter * 100}%` }} />
                </dd>
              )}
            </div>
            )
          })}
        </dl>
      )}
      {model.levels.length > 0 && (
        <section className="qc-block" aria-label="Spectra">
          <h3 className="section-label" id={QC_SECTION.spectra}>Spectra</h3>
          <StackChart
            caption="Spectra per MS level, by analyser"
            rowName="MS level"
            stacks={model.levels}
            end={(s) => `${fmtInt(s.total)}${s.segments.length === 1 ? ` · ${s.segments[0].label}` : ''}${s.note ? ` · ${s.note}` : ''}`}
            summary={model.levels.map((s) => `${s.label} ${fmtInt(s.total)} (${s.segments.map((g) => `${g.label} ${fmtInt(g.value)}`).join(', ')})`).join('; ')}
          />
          {model.caveats.length > 0 && (
            <ul className="qc-notes">
              {model.caveats.map((c) => (
                <li key={c}>{c}</li>
              ))}
            </ul>
          )}
        </section>
      )}
      {(model.charge.length > 0 || model.resolution.length > 0) && (
        <div className="qc-pair">
          {model.charge.length > 0 && (
            <section className="qc-block" aria-label="Precursor charge">
              <h3 className="section-label" id={QC_SECTION.charge}>Precursor charge</h3>
              <BarChart
                caption="Share of the MS2 by precursor charge"
                bars={model.charge}
                xTitle="charge"
                tableLabel="Precursor charge"
                tip={(b) => ({
                  head: b.id === '?' ? 'No charge in the file' : `Charge ${b.label}`,
                  lines: [
                    `${fmtInt(b.value)}${b.n ? ` of ${fmtInt(b.n)} MS2` : ''}${b.share != null ? ` (${pctText(b.share)})` : ''}`,
                    ...(b.id === '?' && run('unknown_charge') ? [`Precursors without a charge: ${run('unknown_charge')}`] : [])
                  ]
                })}
                columns={[
                  { id: 'z', label: 'Charge', text: (i) => model.charge[i].label },
                  { id: 'n', label: 'MS2', num: true, text: (i) => fmtInt(model.charge[i].value), key: (i) => model.charge[i].value },
                  { id: 'share', label: 'Share', num: true, text: (i) => (model.charge[i].share == null ? '' : pctText(model.charge[i].share!)), key: (i) => model.charge[i].share ?? NaN }
                ]}
                summary={`Precursor charges: ${model.charge.map((b) => `${b.label} ${b.share != null ? pctText(b.share) : fmtInt(b.value)}`).join(', ')}`}
              />
            </section>
          )}
          {model.resolution.length > 0 && (
            <section className="qc-block" aria-label="Resolution">
              <h3 className="section-label">Resolution</h3>
              {model.resolution.some((c) => c.bands.length > 0 || c.stated != null) ? (
                <ResolutionChart classes={model.resolution} summary={`Resolution: ${model.resolution.map((c) => `${c.label} ${c.value != null ? fmtInt(c.value) : 'not measured'}`).join(', ')}`}>
                  <ResolutionNotes classes={model.resolution} />
                </ResolutionChart>
              ) : (
                <ResolutionNotes classes={model.resolution} />
              )}
            </section>
          )}
        </div>
      )}
      {model.run.length > 0 && (
        <section className="qc-block" aria-label="Run">
          <h3 className="section-label" id={QC_SECTION.run}>Run</h3>
          <dl className="qc-ion">
            {model.run.map((m) => (
              <div key={m.key} title={m.title}>
                <dt>{m.label}</dt>
                <dd className={m.reason ? 'muted' : undefined}>{m.reason ? `n/a: ${m.reason}` : m.value}</dd>
              </div>
            ))}
          </dl>
          <p className="qc-notes">Measured over the spectra read; a run read in part (subsampled) gives no duration, rate, cycle time or empty count.</p>
        </section>
      )}
      {model.ion.length > 0 && (
        <section className="qc-block" aria-label="Ion current">
          <h3 className="section-label" id={QC_SECTION.ion}>Ion current</h3>
          <dl className="qc-ion">
            {model.ion.map((m) => (
              <div key={m.key} title={m.title}>
                <dt>{m.label}</dt>
                <dd className={m.reason ? 'muted' : undefined}>{m.reason ? `n/a: ${m.reason}` : m.value}</dd>
              </div>
            ))}
          </dl>
          <p className="qc-notes">Areas are trapezoids of the total ion current against time. The half-TIC is the share of a spectrum's peaks, most intense first, that holds half of its total ion current.</p>
        </section>
      )}
      {model.monitor.length > 0 && (
        <section className="qc-block" aria-label="Acquisition monitor">
          <h3 className="section-label" id={QC_SECTION.monitor}>Acquisition monitor</h3>
          <dl className="qc-ion">
            {model.monitor.map((m) => (
              <div key={m.key} title={m.title}>
                <dt>{m.label}</dt>
                <dd className={m.reason ? 'muted' : undefined}>{m.reason ? `n/a: ${m.reason}` : m.value}</dd>
              </div>
            ))}
          </dl>
          {model.minutes.length > 1 && (
            <BarChart
              caption="Share of the MS2 with a tag at E ≤ 0.01, per minute of the run"
              bars={model.minutes}
              xTitle="retention time (min)"
              tableLabel="Tag yield per minute"
              tip={(b) => ({
                head: `Minute ${fmtInt(Number(b.id) / 60)}`,
                lines: [b.n ? `${fmtInt(b.value)} of ${fmtInt(b.n)} MS2 tagged${b.share != null ? ` (${pctText(b.share)})` : ''}` : 'No MS2 in this minute']
              })}
              columns={[
                { id: 'min', label: 'Minute', num: true, text: (i) => fmtInt(Number(model.minutes[i].id) / 60), key: (i) => Number(model.minutes[i].id) },
                { id: 'ms2', label: 'MS2', num: true, text: (i) => fmtInt(model.minutes[i].n ?? 0), key: (i) => model.minutes[i].n ?? 0 },
                { id: 'tagged', label: 'Tagged', num: true, text: (i) => fmtInt(model.minutes[i].value), key: (i) => model.minutes[i].value },
                { id: 'share', label: 'Share', num: true, text: (i) => (model.minutes[i].share == null ? '' : pctText(model.minutes[i].share!)), key: (i) => model.minutes[i].share ?? NaN }
              ]}
              summary={`Tag yield per minute over ${fmtInt(model.minutes.length)} minutes of the run`}
            />
          )}
          <p className="qc-notes">A drop is a fall of the MS1 total ion current to 20 % of its running level or below, for 2 s or longer by default. The thresholds are exploratory: a drop, a gap or a mass error is a place to look, not a fault found. Compare runs of the same method.</p>
        </section>
      )}
      {model.psm && (
        <section className="qc-block" aria-label="PSM estimate">
          <h3 className="section-label" id={QC_SECTION.psm}>PSM estimate (estimate, opt-in)</h3>
          <dl className="qc-ion">
            {model.psm.map((m) => (
              <div key={m.key} title={m.title}>
                <dt>{m.label}</dt>
                <dd className={m.reason ? 'muted' : undefined}>{m.reason ? `n/a: ${m.reason}` : m.value}</dd>
              </div>
            ))}
          </dl>
          <p className="qc-notes">Estimated identified MS2 from the tagged and untagged MS2 counts and a calibration of the instrument class. It is a planning figure, not a count of identifications.</p>
        </section>
      )}
      {reporters && (
        <section className="qc-block" aria-label="Reporter ions">
          <h3 className="section-label" id={QC_SECTION.reporters}>Reporter ions</h3>
          {model.kit && (
            <p className="qc-kit">
              Isobaric kit: <strong className={summary.some((s) => s.label === 'Isobaric kit' && s.warn) ? 'warn-text' : undefined}>{model.kit}</strong>
            </p>
          )}
          {assessAll && (
            <p className="qc-kit">
              Every MS2 can show {model.assess.map((a) => a.label).join(' and ')} reporters ({model.assess.map((a) => `${fmtInt(a.total)}`).filter((v, i, l) => l.indexOf(v) === i).join(', ')} MS2).
            </p>
          )}
          <div className="qc-pair">
            {model.assess.length > 0 && !assessAll && (
              <StackChart
                caption="Could reporter ions be checked? Assessable: MS2 with peaks, not read in an ion trap, whose scan (without a scan range, its lowest peak) starts at least 0.5 Da below the reporter region"
                rowName="Family"
                stacks={model.assess}
                relative
                // C-M8: the CLI's rule (RunQC assessReporters): peaks, the scan
                // starting below the family's reporters, not an ion trap. The
                // other parts of the bar say why the rest are not assessable.
                end={(s) => `${fmtInt(s.segments.find((g) => g.id === 'assessable')?.value ?? 0)} of ${fmtInt(s.total)} assessable`}
                summary={model.assess.map((s) => `${s.label}: ${s.segments.map((g) => `${g.label} ${fmtInt(g.value)}`).join(', ')}`).join('; ')}
              />
            )}
            {model.channels.channels.length > 0 && (
              <BarChart
                caption="Share of the assessable MS2 with each reporter channel"
                bars={model.channels.channels.map((c) => ({ id: c.label, label: c.label, value: c.seen ?? c.share ?? 0, share: c.share, n: c.assessable, muted: c.observed === false || (c.observed == null && (c.share ?? 0) < OBSERVED_SHARE) }))}
                xTitle="channel"
                rule={{ at: OBSERVED_SHARE, label: `seen: ${OBSERVED_SHARE * 100} %` }}
                legend={[
                  { tone: 'peaks', label: 'seen' },
                  { tone: 'muted', label: 'not seen' },
                  { tone: 'muted', shape: 'rule', label: `seen threshold (${OBSERVED_SHARE * 100} % of the MS2)` }
                ]}
                tableLabel="Reporter channels"
                tip={(b) => {
                  const c = model.channels.channels.find((x) => x.label === b.id)!
                  return {
                    head: `Channel ${c.label}`,
                    lines: [
                      ...(c.mz != null ? [`m/z ${c.mz.toFixed(4)}`] : []),
                      c.seen == null
                        ? `${c.share != null ? pctText(c.share) : '–'} of ${fmtInt(c.assessable)} assessable MS2 (the report gives the share only)`
                        : `${fmtInt(c.seen)} of ${fmtInt(c.assessable)} assessable MS2${c.share != null ? ` (${pctText(c.share)})` : ''}`
                    ]
                  }
                }}
                tableView={<ReporterChannels channels={model.channels.channels} />}
                summary={`Reporter channels: ${model.channels.channels.map((c) => `${c.label} ${c.share != null ? pctText(c.share) : c.seen != null ? fmtInt(c.seen) : '–'}`).join(', ')}`}
              >
                <p className="footnote">
                  Seen: the reporter ion within 20 ppm at 3× the median peak or more.
                  {model.channels.partial && ' Older report: shares only, no per-channel counts; only the channels seen in 20 % of the MS2 or more are listed.'}
                </p>
              </BarChart>
            )}
          </div>
        </section>
      )}
      <AllValues groups={model.groups} path={path} />
    </div>
  )
}

/// The classes of the resolution chart in words: the value of each, and why
/// a class has none ("ITMS MS2: not measured (centroid only)").
function ResolutionNotes({ classes }: { classes: ResClass[] }): JSX.Element {
  return (
    <ul className="qc-notes">
      {classes.map((c) => (
        <li key={c.cls}>
          {c.label}: {c.value != null ? `${fmtInt(c.value)}${c.source ? ` (${c.source})` : ''}` : `not measured${c.why ? ` (${c.why})` : ''}`}
        </li>
      ))}
    </ul>
  )
}

/// Every row the page does not say on a tile or as the kit call (its
/// channel counts are the channel chart's Table view), grouped, with a filter.
function AllValues({ groups, path }: { groups: QcGroup[]; path: string }): JSX.Element | null {
  const [all, setAll] = useState(false)
  const [filter, setFilter] = useState('')
  const total = groups.reduce((n, g) => n + g.lines.length, 0)
  if (total === 0) return null
  const hidden = groups.reduce((n, g) => n + g.lines.filter((l) => l.empty).length, 0)
  const f = filter.trim().toLowerCase()
  const match = (l: QcLine): boolean => f === '' || `${l.label} ${l.key} ${l.value}`.toLowerCase().includes(f)
  const shownLines = groups.flatMap((g) => g.lines.filter((l) => (all || !l.empty) && match(l)).map((l) => ({ g: g.name, l })))
  return (
    <details className="qc-all">
      <summary className="section-label">All values ({fmtInt(total)})</summary>
      <div className="qc-all-bar">
        <input type="search" aria-label="Filter the values" placeholder="Filter" value={filter} onChange={(e) => setFilter(e.target.value)} />
        {hidden > 0 && (
          <label className="check-inline">
            <input type="checkbox" checked={all} onChange={(e) => setAll(e.target.checked)} /> Show {hidden} empty {hidden === 1 ? 'row' : 'rows'}
          </label>
        )}
        {/* B-3: the values the filter shows, as the report has them. */}
        <ExportShown
          spec={{ name: exportName(path, 'values_shown'), head: ['group', 'key', 'value', 'n', 'description'], row: (i) => [shownLines[i].g, shownLines[i].l.key, shownLines[i].l.value, shownLines[i].l.n, shownLines[i].l.desc] }}
          ids={() => shownLines.map((_, i) => i)}
        />
      </div>
      {groups.map((g) => {
        const lines = g.lines.filter((l) => (all || !l.empty) && match(l))
        if (lines.length === 0) return null
        const n = commonN(lines)
        return (
          <section key={g.name} className="qc-section" aria-label={`All values: ${g.name}`}>
            <h3>
              {g.name}
              {n && isNum(n) && <span className="muted small"> · of {fmtInt(Number(n))} {g.name === 'SILAC' ? 'precursors with an MS1 isotope envelope' : 'spectra unless stated'}</span>}
            </h3>
            <table className="kv">
                <tbody>
                  {lines.map((l, i) => (
                    // The row's sentence is its tooltip, not a column.
                    <tr key={`${l.key}-${i}`} title={l.desc ? prose(l.desc) : undefined}>
                      <th scope="row">{l.label}</th>
                      <td className="mono">{l.value}</td>
                      <td className="muted">{l.n && l.n !== '-' && l.n !== n ? `of ${isNum(l.n) ? fmtInt(Number(l.n)) : l.n}` : ''}</td>
                    </tr>
                  ))}
                </tbody>
            </table>
          </section>
        )
      })}
    </details>
  )
}

/// The reporter channels of the run (qc_version 3): in how many assessable
/// MS2 each reporter ion was seen above the noise threshold.
function ReporterChannels({ channels }: { channels: ReporterChannel[] }): JSX.Element {
  const families = new Set(channels.map((c) => c.assessable))
  const n = channels[0]?.assessable ?? 0
  return (
    <section className="qc-section" aria-label="Reporter channels">
      <h3>
        Reporter channels
        <span className="muted small">
          {' '}
          · MS2 with the reporter ion within 20 ppm at 3× the median peak or more{families.size === 1 ? `, of ${fmtInt(n)} assessable MS2` : ''}
        </span>
      </h3>
      <table className="kv qc-channels">
        <thead>
          <tr>
            <th scope="col">Channel</th>
            <th scope="col" className="num">
              m/z
            </th>
            <th scope="col" className="num">
              MS2 with the ion
            </th>
            <th scope="col" className="num">
              Assessable MS2
            </th>
            <th scope="col" className="num">
              Share
            </th>
          </tr>
        </thead>
        <tbody>
          {channels.map((c) => (
            <tr key={c.label} className={(c.observed ?? (c.seen ?? 0) > 0) ? undefined : 'muted'}>
              <th scope="row" className="mono">
                {c.label}
              </th>
              <td className="num mono">{c.mz == null ? '–' : c.mz.toFixed(4)}</td>
              <td className="num mono">{c.seen == null ? '–' : fmtInt(c.seen)}</td>
              <td className="num mono">{fmtInt(c.assessable)}</td>
              <td className="num mono">{c.share == null ? '–' : `${(c.share * 100).toFixed(1)} %`}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </section>
  )
}

// ---- Shortlist ---------------------------------------------------------------

/// The shortlist's '#' lines as a labelled list in the GUI's words: the
/// caveat as one sentence, "key: value" lines as rows, the settings line
/// split into its options under their field names.
const SETTING_PARAM: Record<string, string> = {
  max_evalue: 'shortlist_max_evalue',
  min_spectra: 'shortlist_min_spectra',
  gapped: 'shortlist_gapped',
  parsimony: 'shortlist_parsimony',
  top: 'shortlist_top'
}
/// A shortlist setting's CLI token in the form's words: 0 proteins kept at
/// most is no limit, a switch is on or off, a choice its name (none: off).
export function settingValue(param: string | undefined, v: string): string {
  const t = v.trim()
  if (!param) return t
  const spec = PARAM_BY_NAME.get(param)
  if (param === 'shortlist_top' && Number(t) === 0) return 'no limit'
  if (t === 'none') return 'off'
  // The CLI writes a switch as yes/no in the settings line (gapped yes).
  if (spec?.type === 'bool' || /^(true|false|yes|no)$/.test(t))
    return /^(true|1|on|yes)$/.test(t) ? 'on' : /^(false|0|off|no)$/.test(t) ? 'off' : t
  if (spec?.choices?.includes(t)) return choiceText(param, t)
  return t
}

export function shortlistNotes(notes: string[]): { caveat: string | null; rows: { label: string; value: string }[] } {
  let caveat: string | null = null
  const rows: { label: string; value: string }[] = []
  for (const n of notes) {
    if (/protein shortlist:/i.test(n)) {
      caveat = 'A search-space reduction from tag placements: not an identification, not protein inference and not FDR-controlled.'
      continue
    }
    const m = /^([a-z_ ]+):\s*(.*)$/i.exec(n)
    if (!m) {
      rows.push({ label: 'Note', value: n })
      continue
    }
    const key = m[1].trim().toLowerCase()
    if (key === 'settings') {
      for (const part of m[2].split(/,\s*/)) {
        const [k, ...v] = part.trim().split(/\s+/)
        const param = SETTING_PARAM[k]
        rows.push({ label: param ? humanName(param) : headText(k), value: settingValue(param, v.join(' ')) })
      }
    } else if (key === 'input') {
      // "input: run01.mzML; database: ecoli.fasta"
      for (const part of n.split(/;\s*/)) {
        const [k, ...v] = part.split(':')
        rows.push({ label: headText(k.trim()), value: v.join(':').trim() })
      }
    } else rows.push({ label: headText(key), value: m[2] })
  }
  return { caveat, rows }
}

function ShortlistNotes({ notes }: { notes: string[] }): JSX.Element | null {
  const { caveat, rows } = useMemo(() => shortlistNotes(notes), [notes])
  if (!caveat && rows.length === 0) return null
  return (
    <div className="report-notes">
      {caveat && <p className="hint">{caveat}</p>}
      {rows.length > 0 && (
        <table className="kv shortlist-notes" aria-label="Shortlist settings">
          <tbody>
            {rows.map((r, i) => (
              <tr key={`${r.label}-${i}`}>
                <th scope="row">{r.label}</th>
                <td>{r.value}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </div>
  )
}

function ShortlistView({ tsv, files, path }: { tsv: Tsv; files: { label: string; path: string }[]; path: string }): JSX.Element {
  const columns = useMemo(() => columnsOf(tsv), [tsv])
  const kept = tsv.columns.indexOf('kept')
  const reason = tsv.columns.indexOf('reason')
  // Background proteins (-shortlist_background) are rows without evidence:
  // counted apart, never as proteins with evidence. The CLI's header line
  // ("proteins: N with evidence, M kept") is the count, as the Overview's.
  const background = reason >= 0 ? tsv.rows.filter((r) => r[reason] === 'background').length : 0
  const head = shortlistFacts(tsv.notes.map((n) => `# ${n}`).join('\n'))
  const nKept = head ? head.kept : kept >= 0 ? tsv.rows.filter((r) => r[kept] === '1' && r[reason] !== 'background').length : tsv.rows.length - background
  const nOf = head ? head.of : tsv.rows.length - background
  const ids = useMemo(() => Uint32Array.from(tsv.rows.map((_, i) => i)), [tsv])
  // Only a run that wrote the reduced FASTA keeps them in it; a shortlist
  // opened alone, or one without -fasta_out, keeps them on the list.
  const reduced = files.some((f) => f.label === 'reduced FASTA')
  return (
    <>
      <p className="report-sum">
        <strong>{nKept}</strong> of {nOf} proteins with evidence are kept {reduced ? 'in the reduced FASTA' : 'on the shortlist'}
        {background > 0 && <>, plus {background} {background === 1 ? 'protein' : 'proteins'} kept as background</>}.
      </p>
      <ShortlistNotes notes={tsv.notes} />
      <ProductFiles files={files} label="Shortlist files" />
      <DataTable label="Protein shortlist" columns={columns} ids={ids} total={tsv.rows.length} keep={tsv} exportAs={rawExport(tsv, path, 'shortlist_shown')} />
    </>
  )
}

// ---- Triage ------------------------------------------------------------------

const FILTERS = [
  { id: 'all', label: 'All spectra' },
  { id: 'candidates', label: 'Triage candidates' },
  { id: 'identified', label: 'Identified' },
  { id: 'not', label: 'Not identified' },
  { id: 'unknown', label: 'Unknown' }
] as const
type Filter = (typeof FILTERS)[number]['id']


interface TriageViewProps {
  tsv: Tsv
  path: string
  openSpectrum?: (spectrum: string) => void
  params?: Record<string, unknown> | null
  summaryPath?: string | null
  summaryGen?: number
}

function TriageView({ tsv, path, openSpectrum, params, summaryPath, summaryGen }: TriageViewProps): JSX.Element {
  // The ranking first: rank, score, identified, candidate, status, then what the spectrum is.
  const columns = useMemo(() => {
    const all = columnsOf(tsv)
    const lead = ['ident_rank', 'ident_score', 'identified', 'triage', 'status', 'spectrum', 'best_evalue', 'best_len', 'charge_used', 'precursor_mz', 'rt']
    const at = (c: Column): number => (lead.includes(c.id) ? lead.indexOf(c.id) : lead.length)
    return all.map((c, i) => ({ c, i })).sort((x, y) => at(x.c) - at(y.c) || x.i - y.i).map((x) => x.c)
  }, [tsv])
  const st = tsv.columns.indexOf('status')
  const idc = tsv.columns.indexOf('identified')
  const trc = tsv.columns.indexOf('triage')
  const sp = tsv.columns.indexOf('spectrum')
  // A census without -census_score has no ranking: it is shown in file
  // order and named as what it is. A scored census not yet sorted
  // (census_out) is sorted by its score.
  const scored = tsv.columns.includes('ident_score')
  const sorted = tsv.columns.includes('ident_rank')
  const [filter, setFilter] = useState<Filter>('all')
  const states = useMemo(() => (idc < 0 ? [] : tsv.rows.map((r) => idState(r[idc]))), [tsv, idc])
  const isCandidate = (i: number): boolean => trc >= 0 && (tsv.rows[i][trc] ?? '').trim() === '1'
  const off = (f: Filter): boolean => f !== 'all' && (f === 'candidates' ? trc < 0 : idc < 0)
  const count = (f: Filter): number =>
    f === 'all' ? tsv.rows.length : f === 'candidates' ? tsv.rows.filter((_, i) => isCandidate(i)).length : states.filter((x) => x === f).length
  const ids = useMemo(() => {
    const keep = tsv.rows
      .map((_, i) => i)
      .filter((i) => filter === 'all' || off(filter) || (filter === 'candidates' ? isCandidate(i) : states[i] === filter))
    return Uint32Array.from(keep)
  }, [tsv, filter, idc, trc, states])
  const counts = st >= 0 ? Object.entries(tsv.rows.reduce<Record<string, number>>((m, r) => ({ ...m, [r[st]]: (m[r[st]] ?? 0) + 1 }), {})) : []
  const label = scored ? 'Spectra ranked by identifiability' : 'Spectra, one row each'
  // The shown rows to a TSV (the candidates for a second search, or any
  // other filter): every column, in the file's order; the table itself is
  // never written over.
  const [saved, setSaved] = useState<{ ok: boolean; text: string } | null>(null)
  // The rows in the order the table shows them (the user's sort).
  const shownOrder = useRef<readonly number[] | null>(null)
  async function exportShown(): Promise<void> {
    setSaved(null)
    const suffix = filter === 'candidates' ? 'triage_candidates' : filter === 'all' ? 'all' : filter
    // The rows as shown now, before the save dialog (review round 3).
    const clean = (v: string): string => v.replace(/[\t\r\n]+/g, ' ')
    const order = shownOrder.current && shownOrder.current.length === ids.length ? shownOrder.current : Array.from(ids)
    const text = [tsv.columns.join('\t'), ...order.map((i) => tsv.rows[i].map((v) => clean(v ?? '')).join('\t'))].join('\n') + '\n'
    const dest = await window.fastag.saveFile(`${stripExt(path)}.${suffix}.tsv`, ['tsv'])
    if (!dest) return
    try {
      await window.fastag.writeSummary(dest, text)
      setSaved({ ok: true, text: `${fmtInt(order.length)} rows written to ${dest}, in the order shown.` })
    } catch (e) {
      setSaved({ ok: false, text: `Could not write the rows: ${e instanceof Error ? e.message : String(e)}` })
    }
  }
  return (
    <>
      {/* The overview of every row first, then the table it summarizes. */}
      <TriageOverview tsv={tsv} params={params} summaryPath={summaryPath} summaryGen={summaryGen} source={baseName(path)} />
      <h3 className="section-label tri-table-head">{label}</h3>
      <p className="report-sum">
        {fmtInt(tsv.rows.length)} MS2 spectra{scored ? ', ranked by how identifiable they are' : ' in file order (no identifiability score)'}
        {trc >= 0 && <>; {fmtInt(count('candidates'))} triage candidates</>}
        {counts.length > 0 && <>; tag status: {counts.map(([k, n]) => `${fmtInt(n)} ${statusText(k)}`).join(', ')}</>}.
      </p>
      <div className="row tight" role="group" aria-label="Show">
        {FILTERS.map((f) => (
          <label key={f.id} className={`seg-opt small${off(f.id) ? ' off' : ''}`} title={off(f.id) ? NO_IDS : undefined}>
            <input type="radio" name="triage-filter" checked={filter === f.id} disabled={off(f.id)} onChange={() => setFilter(f.id)} />
            {f.label}
            {!off(f.id) && f.id !== 'all' && <span className="count">{fmtInt(count(f.id))}</span>}
          </label>
        ))}
        {idc < 0 && <span className="muted">{NO_IDS}</span>}
        <button type="button" className="secondary small" disabled={ids.length === 0} onClick={() => void exportShown()}>
          {filter === 'candidates' ? 'Export candidate table…' : 'Export shown rows…'}
        </button>
      </div>
      {saved && (
        <p className={saved.ok ? 'hint' : 'warn'} role="status">
          {saved.text}
        </p>
      )}
      <p className="hint">
        {scored && 'The score ranks spectra; it is not a quality call and not an error rate.'}
        {trc >= 0 && ' Triage candidates: spectra not identified whose best tag is at or below the Triage E-value. Run a second (for example semi-specific) search of the run and join its identifications to this list by the spectrum column (native ID).'}
        {idc >= 0 && ' Unknown: the identifications neither name nor rule out the spectrum.'}
      </p>
      <DataTable
        label={label}
        columns={columns}
        ids={ids}
        total={tsv.rows.length}
        keep={tsv}
        sort={scored && !sorted ? { column: 'ident_score', desc: true } : null}
        onOrder={(o) => {
          shownOrder.current = o
        }}
        onOpen={openSpectrum && sp >= 0 ? (i) => openSpectrum(tsv.rows[i][sp] ?? '') : undefined}
        openLabel="Open in Spectrum"
      />
    </>
  )
}

/// The export of a report's shown rows in its own columns, as the file has them (B-3).
function rawExport(tsv: Tsv, path: string, what: string): { name: string; head: string[]; row(id: number): string[] } {
  return { name: exportName(path, what), head: tsv.columns, row: (i) => tsv.columns.map((_, j) => tsv.rows[i][j] ?? '') }
}

/// @p shift: the gap column of a mass-shift table (Spectra per mass shift's
/// delta): its rows under SHIFT_MIN_DA are not listed, and counted under it.
function GenericView({ tsv, label, shift, path }: { tsv: Tsv; label: string; shift?: string; path: string }): JSX.Element {
  const columns = useMemo(() => columnsOf(tsv), [tsv])
  const at = shift ? tsv.columns.indexOf(shift) : -1
  const ids = useMemo(() => {
    const keep = tsv.rows.flatMap((r, i) => (at < 0 || listedGap(Number((r[at] ?? '').trim() || NaN)) ? [i] : []))
    return Uint32Array.from(keep)
  }, [tsv, at])
  return (
    <>
      <DataTable label={label} columns={columns} ids={ids} total={ids.length} keep={tsv} empty={at >= 0 && ids.length === 0 ? `No row with a shift: every gap is under ${SHIFT_MIN_DA} Da.` : undefined} exportAs={rawExport(tsv, path, 'shown')} />
      {at >= 0 && <UnshiftedLine n={tsv.rows.length - ids.length} />}
    </>
  )
}

export interface ReportTableProps {
  kind: ReportKind
  path: string
  /// Bumped on each open or run that wrote the file: it is read again.
  gen?: number
  /// Shortlist: the reduced FASTA and the engine configuration, when written.
  files?: { label: string; path: string }[]
  /// Triage: open the spectrum of a row (its native ID) in the Spectrum tab.
  openSpectrum?(spectrum: string): void
  /// Triage: the parameters of the run that wrote the table, and its census
  /// summary (the overview reads -max_tags, the Triage E-value and more).
  params?: Record<string, unknown> | null
  summaryPath?: string | null
  summaryGen?: number
  /// The heading of a generic report; without one, its file name as written
  /// (database-12: never "Run01.delta spectra.tsv").
  title?: string
  /// A generic report that is a mass-shift table: its gap column. Rows with
  /// a gap under 0.5 Da are not listed (unshifted.tsx).
  shift?: string
  /// Run QC: the spectrum types the input check found in the run's input,
  /// said where the report does not (#172).
  spectrumTypes?: SpectrumTypes | null
}

const REPORT_TITLE: Partial<Record<ReportKind, string>> = {
  qc: 'Run QC',
  shortlist: 'Protein shortlist',
  triage: 'Spectra ranked by identifiability'
}
const REPORT_HELP: Partial<Record<ReportKind, { to: string; label: string }>> = {
  qc: { to: 'workflow-run-qc', label: 'How to read the QC report' },
  shortlist: { to: 'workflow-db-reduction', label: 'How to read the shortlist' },
  triage: { to: 'workflow-triage', label: 'How to read the ranking' }
}

export default function ReportTable({ kind, title: given, path, gen, files = [], openSpectrum, params, summaryPath, summaryGen, shift, spectrumTypes }: ReportTableProps): JSX.Element {
  const { tsv, error } = useReport(path, gen)
  // A census without a score is no ranking (TriageView says the same).
  const census = kind === 'triage' && !!tsv && !tsv.columns.includes('ident_score')
  const title = census ? 'Spectra, one row each (no identifiability score)' : (given ?? REPORT_TITLE[kind] ?? baseName(path))
  const help = census ? { to: 'workflow-triage', label: 'How to read this table' } : REPORT_HELP[kind]
  return (
    <div className={`report-view report-${kind}`}>
      <ReportHeader title={title} paths={[path]} help={help} />
      {error ? (
        <p className="warn" role="alert">
          {error}
        </p>
      ) : !tsv ? (
        <p className="muted" data-loading="">Reading…</p>
      ) : kind === 'qc' ? (
        <QcView tsv={tsv} path={path} spectrumTypes={spectrumTypes} />
      ) : kind === 'shortlist' ? (
        <ShortlistView tsv={tsv} files={files} path={path} />
      ) : kind === 'triage' ? (
        <TriageView tsv={tsv} path={path} openSpectrum={openSpectrum} params={params} summaryPath={summaryPath} summaryGen={summaryGen} />
      ) : (
        <GenericView tsv={tsv} label={baseName(path)} shift={shift} path={path} />
      )}
    </div>
  )
}
