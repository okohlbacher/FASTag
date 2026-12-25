// The Run QC page as a model (pure): headline tiles, the data of the small
// charts (spectra per MS level by analyser, precursor charges, resolution by
// m/z band, reporter assessability, reporter channels), the caveats worth a
// line, and every other row grouped for the "All values" disclosure. The
// kit is the existing kit call (calls.ts kitCallOf, reporterChannels and
// ReportTable qcSummary), not decided again here. Older reports (qc_version
// 1 and 2) have no kit call and no per-channel rows: the kit tile is the
// compatible-kits fallback and the channels come from reporter_observed_*.

import { evidenceText, kitCallOf, reporterChannels, type ReporterChannel } from './calls'
import { PARAM_BY_NAME, choiceText, humanName as labelOf } from '../paramLayout'
import type { ProbeReport } from '../inspector/probe'
import type { InputCheck } from '../types'

export interface Row {
  sec: string
  key: string
  value: string
  n: string
  desc: string
}
/// One entry of qcSummary (ReportTable.tsx).
export interface SummaryItem {
  label: string
  value: string
  title?: string
  /// A conflict of label mass and reporter channels: a warning, not a kit.
  warn?: boolean
}
/// One line of qcLines (ReportTable.tsx): a count merged with its share.
export interface Line {
  key: string
  label: string
  value: string
  n: string
  desc: string
  empty: boolean
}

export type Tone = 'tag' | 'peaks' | 'gap' | 'muted'

const num = (v: string | undefined): number | null => (v != null && v.trim() !== '' && Number.isFinite(Number(v)) ? Number(v) : null)
export const int = (n: number): string => Math.round(n).toLocaleString('en-US')
export const pctText = (share: number, d = 1): string => `${(share * 100).toFixed(d)} %`

// ---- how to read it (M3) ----------------------------------------------------------

/// What the page is and is not (owner decision 2: no verdict, context
/// only; the documented reference values, with their source, are in Help).
export const QC_HOW_TO_READ =
  'How to read this: these are measurements of the run, not a verdict. None of them has been validated as a quality call, so the page names no good or poor range; Help gives the reference values FASTag documents, with their source. Tag yield depends most on whether the spectra are centroided.'

/// Whether this run's MS2 were profile or centroided, from the QC report's
/// run rows (profile_ms2_picked, profile_ms2_kept: n = the profile MS2). The
/// CLI counts profile MS2 only where it centroids them: mzPeak input under
/// -pick_profile legacy (Centroid.h), and only the spectra it read (after
/// subsampling) that are typed PROFILE: a spectrum of unknown type is not
/// counted. So zero says none of those was marked profile, not that the file
/// is centroided. For any other input, or with picking off, the report does
/// not say, and neither does the line. Null for a report without those rows.
///
/// Where the report does not say (mzML, MGF, mzPeak with picking off), the
/// input check says (#172, owner decision 18): @p probe is the snapshot of
/// its answer the run was started with (typesOfCheck); null when the run has
/// none (an older record, or the check had not answered), and then the line
/// says "not counted for this run".
export function profileLine(rows: readonly { key: string; value: string; n: string }[], probe: SpectrumTypes | null = null): string | null {
  return profileState(rows, probe)?.line ?? null
}

/// What profileLine says, as a short kind for a tile (runQcTiles.ts) beside
/// its sentence: 'vendor' (Thermo .raw read as the vendor's centroids),
/// 'centroided' and 'profile' and 'mixed' (the input check's counts, or the
/// report's own), 'centroided-by-fastag' (profile MS2 FASTag centroided),
/// 'not-marked' (no MS2 marked as profile), 'unsaid' (no spectrum says), and
/// 'uncounted' (the run counted none). Null: the report has no profile rows.
export type ProfileKind = 'vendor' | 'assumed-centroided' | 'centroided' | 'profile' | 'mixed' | 'centroided-by-fastag' | 'partly-centroided' | 'not-marked' | 'unsaid' | 'uncounted'
export function profileState(rows: readonly { key: string; value: string; n: string }[], probe: SpectrumTypes | null = null): { kind: ProfileKind; line: string; from: 'report' | 'input check' | 'input' } | null {
  const get = (k: string): { value: string; n: string } | undefined => rows.find((r) => r.key === k)
  const picked = get('profile_ms2_picked')
  const kept = get('profile_ms2_kept')
  const input = get('input')?.value ?? ''
  // Thermo .raw: FASTag reads the vendor's centroids, whatever was acquired
  // (FASTag.cpp, Thermo::open CENTROID); an older report without the
  // profile rows says the input too.
  if (/\.raw$/i.test(input.trim()))
    return {
      kind: 'vendor',
      from: 'input',
      line: 'Read as vendor centroids: FASTag tags the centroided peaks the Thermo reader gives, whether the scans were acquired in profile or centroid mode.'
    }
  const mode = (get('pick_profile')?.value ?? 'legacy').trim()
  const picks = /\.mzpeak[\\/]?$/i.test(input.trim()) && mode !== 'off'
  // The report's own count wins where FASTag centroids, and wherever it
  // counted profile MS2 at all (an older report: -pick_profile auto also
  // centroided mzML).
  const counted = !!(picked || kept) && (picks || (num((picked ?? kept)!.n) ?? 0) > 0)
  if (!counted) {
    const said = probe ? probeTypeLine(probe, picks) : null
    if (said && probe) return { kind: probeKind(probe), line: said, from: probe.format === 'mgf' ? 'input' : 'input check' }
    if (!picked && !kept) return null
    return {
      kind: 'uncounted',
      from: 'report',
      line: 'Profile or centroided: not counted for this run. FASTag counts profile MS2 only on mzPeak input with Profile picking on; check the file\'s spectrum type before comparing its tag yield.'
    }
  }
  const profile = num((picked ?? kept)!.n) ?? 0
  const nKept = num(kept?.value) ?? 0
  const nPicked = num(picked?.value) ?? 0
  if (profile === 0)
    return {
      kind: 'not-marked',
      from: 'report',
      line: 'Not marked as profile: no MS2 spectrum FASTag read was counted as profile data (empty spectra and spectra of unknown type are not counted).'
    }
  if (nKept > 0)
    return {
      // Some of the profile MS2 were centroided, the rest left as profile.
      kind: nPicked > 0 ? 'partly-centroided' : 'profile',
      from: 'report',
      line: `Profile: ${int(nKept)} of ${int(profile)} MS2 spectra marked as profile could not be centroided and were left as profile data (Help, Run QC, says how that affects tag yield).`
    }
  return { kind: 'centroided-by-fastag', from: 'report', line: `Profile, centroided before tagging: ${int(nPicked)} of ${int(profile)} MS2 spectra marked as profile were centroided by FASTag.` }
}

/// The kind of the input check's counts (probeTypeLine says them in words).
function probeKind(t: SpectrumTypes): ProfileKind {
  // MGF states no spectrum type: FASTag reads it as centroided, which is not a finding.
  if (t.format === 'mgf') return 'assumed-centroided'
  if (t.profile === 0 && t.centroid === 0) return 'unsaid'
  if (t.profile === 0) return 'centroided'
  return t.centroid === 0 ? 'profile' : 'mixed'
}

/// The spectrum types of the MS2 spectra the input check read (the probe's
/// spectra record: ms2_probed, ms2_centroid, ms2_profile, ms2_type_unknown),
/// and the input's format (the probe record's file_format).
export interface SpectrumTypes {
  probed: number
  centroid: number
  profile: number
  unknown: number
  /// 'mgf': the format declares no spectrum type; the CLI counts every MS2
  /// as centroid because it tags them as read (InputProbe.cpp).
  format?: string
}
/// From the probe's spectra record; null when it read no MS2 or does not say.
export function spectrumTypesOf(
  sp: { probed: number | null; centroid: number | null; profile: number | null; typeUnknown: number | null } | null | undefined,
  format?: string | null
): SpectrumTypes | null {
  if (!sp || !sp.probed || sp.probed <= 0 || sp.centroid == null || sp.profile == null) return null
  return {
    probed: sp.probed,
    centroid: sp.centroid,
    profile: sp.profile,
    unknown: sp.typeUnknown ?? Math.max(0, sp.probed - sp.centroid - sp.profile),
    ...(format ? { format: format.toLowerCase() } : {})
  }
}
/// The snapshot a run keeps (#172, owner decision 18): the input check's
/// answer on @p input from its probe @p r, or null when it has none.
export function inputCheckOf(input: string, r: ProbeReport | null | undefined): InputCheck | null {
  const t = spectrumTypesOf(r?.spectra, r?.fileFormat)
  return t ? { input, ...(r?.fileFormat ? { format: r.fileFormat } : {}), probed: t.probed, centroid: t.centroid, profile: t.profile, unknown: t.unknown } : null
}
/// The spectrum types of a run's snapshot, when it is about @p input.
export function typesOfCheck(c: InputCheck | null | undefined, input: string): SpectrumTypes | null {
  if (!c || c.input !== input || !(c.probed > 0)) return null
  return { probed: c.probed, centroid: c.centroid, profile: c.profile, unknown: c.unknown, ...(c.format ? { format: c.format.toLowerCase() } : {}) }
}
/// The line of the input check's spectrum types: what the probed spectra
/// are marked as, no verdict (owner decision 2). @p picks: FASTag
/// centroids the profile MS2 itself (mzPeak input with Profile picking on).
/// The check reads the first spectra of the file (4,000 MS2 at most): the
/// line says so ("the N MS2 spectra it read").
export function probeTypeLine(t: SpectrumTypes, picks = false): string | null {
  const { probed, centroid, profile, unknown } = t
  if (probed <= 0) return null
  if (t.format === 'mgf')
    return 'Read as centroided: MGF does not say whether its spectra are profile or centroided, and FASTag tags its peaks as they are, as centroids.'
  const of = (n: number): string => (n === probed ? (probed === 1 ? 'the one MS2 spectrum it read' : `all ${int(probed)} MS2 spectra it read`) : `${int(n)} of the ${int(probed)} MS2 spectra it read`)
  const rest = unknown > 0 ? ` ${int(unknown)} ${unknown === 1 ? 'does' : 'do'} not say which.` : ''
  if (profile === 0 && centroid === 0)
    return `Profile or centroided: none of the ${int(probed)} MS2 ${probed === 1 ? 'spectrum' : 'spectra'} the input check read says which.`
  if (profile === 0) return `Centroided (input check at run start): ${of(centroid)} ${centroid === 1 ? 'is' : 'are'} centroided.${rest}`
  const asIs = picks
    ? 'FASTag centroids profile MS2 of mzPeak input before tagging.'
    : 'FASTag tags profile spectra of this input as they are, which gives fewer tags than centroided spectra.'
  if (centroid === 0) return `Profile (input check at run start): ${of(profile)} ${profile === 1 ? 'is' : 'are'} profile data.${rest} ${asIs}`
  return `Profile and centroided (input check at run start): of the ${int(probed)} MS2 spectra it read, ${int(profile)} ${profile === 1 ? 'is' : 'are'} profile data and ${int(centroid)} centroided.${rest} ${asIs}`
}

// ---- tiles ---------------------------------------------------------------------

export interface Tile {
  label: string
  value: string
  title?: string
  /// A line under the value (context, not a second headline).
  sub?: string
  /// A share drawn as a thin bar (0..1).
  meter?: number
  /// Said with the flag colour: no kit call (ambiguous, not assessable).
  low?: boolean
  /// Said as a warning: the label mass and the reporter channels disagree.
  warn?: boolean
}

/// A sentence of the CLI's report (its description column) as the page's
/// tooltips say it (C-m7 of the 1.16.5 UI test): its CLI options as Settings
/// names them (withoutFlags), "≤" and "≥" for "<=" and ">=", a space before
/// "%", a timestamp without its "T". The report's own text is not changed
/// (CLI output stays identical; exports keep it).
export const prose = (t: string): string =>
  withoutFlags(t)
    // Only as an operator between spaces ("E <= 0.01"), never inside a name.
    .replace(/ <= /g, ' ≤ ')
    .replace(/ >= /g, ' ≥ ')
    // A share ("20%"), not "%20", "5%v/v" or "20%.mzML".
    .replace(/(\d)%(?=$|[\s,;:)]|\.(?:\s|$))/g, '$1 %')
    // A whole ISO timestamp as a word: its fraction kept, Z said as UTC.
    .replace(/(^|[\s(])(\d{4}-\d{2}-\d{2})T(\d{2}:\d{2}:\d{2})(\.\d+)?(Z)?(?=$|[\s,;)]|\.(?:\s|$))/g, (_m, pre: string, d: string, h: string, f?: string, z?: string) => `${pre}${d} ${h}${f ?? ''}${z ? ' UTC' : ''}`)

/// Options a report of an older FASTag names that 1.21 merged into one
/// (-complement_window): their words.
const OLD_OPTIONS: Record<string, { label: string; type: string; choices?: string[] }> = {
  complement_tolerance: { label: 'Complement tolerance', type: 'double' },
  complement_tol_factor: { label: 'Complement tolerance factor', type: 'double' },
  complement_tolerance_unit: { label: 'Complement tolerance unit', type: 'string', choices: ['Da', 'fragment', 'auto'] }
}

/// The CLI options a report sentence names, as Settings names them (the
/// wording rule: no option names in the app's text). A whole CLI sentence
/// "… under -<option> <value>." reads "<Settings label>: <choice>." (the
/// label says what it is about); profile picking adds what it does, which
/// the CLI's sentence misstates for mzML. Elsewhere an option is rewritten
/// only after the CLI's own connecting words ("below -complement_tolerance")
/// or an opening bracket ("(-complement_tolerance_unit auto)"),
/// and a value is taken only when it is one of the option's choices, so a
/// file name with a "-word" in it stays as it is.
export function withoutFlags(t: string): string {
  const known = (name: string): { choices?: string[]; type?: string } | undefined => PARAM_BY_NAME.get(name) ?? OLD_OPTIONS[name]
  const humanName = (name: string): string => OLD_OPTIONS[name]?.label ?? labelOf(name)
  const valueOk = (name: string, v: string): boolean => {
    const spec = known(name) as { choices?: string[]; type?: string } | undefined
    if (!spec) return false
    if (spec.choices?.length) return spec.choices.includes(v)
    return (spec.type === 'double' || spec.type === 'int') && /^-?\d+(\.\d+)?$/.test(v)
  }
  const whole = /^[^.]*? under -([a-z][a-z0-9_]*) ([A-Za-z0-9_.+]+?)\.$/.exec(t.trim())
  if (whole && known(whole[1]) && valueOk(whole[1], whole[2])) {
    const [, name, v] = whole
    const said = `${humanName(name)}: ${choiceText(name, v)}`
    if (name === 'pick_profile')
      return v === 'off' ? `${said} (FASTag did not centroid profile MS2).` : `${said} (FASTag centroids the profile MS2 of mzPeak input; mzML and MGF are tagged as read).`
    return `${said}.`
  }
  return t.replace(
    /(^|\(|\b(?:under|below|above|is|with|of|by|and) )-([a-z][a-z0-9_]*)(?: ([A-Za-z0-9_.+]+?))?(?=$|[\s,;:)]|\.(?:\s|$))/gi,
    (m: string, pre: string, name: string, val?: string) => {
      if (!known(name)) return m
      const label = humanName(name)
      if (val && valueOk(name, val)) return `${pre}${label}: ${choiceText(name, val)}`
      return `${pre}${label}${val ? ` ${val}` : ''}`
    }
  )
}

/// "2010-06-15T19:01:07Z" as "2010-06-15 19:01".
export const shortTime = (t: string): string => {
  const m = /^(\d{4}-\d{2}-\d{2})[T ](\d{2}:\d{2})/.exec(t)
  return m ? `${m[1]} ${m[2]}` : t
}

/** The headline tiles: qcSummary's entries, the serial number and start time
 *  folded under the instrument, plus SILAC and redundancy. @p summary is
 *  qcSummary(rows); the values of its entries are kept as they are. */
export function qcTiles(rows: Row[], summary: SummaryItem[], probe: SpectrumTypes | null = null): Tile[] {
  const get = (k: string): Row | undefined => rows.find((r) => r.key === k)
  const has = (label: string): boolean => summary.some((s) => s.label === label)
  const out: Tile[] = []
  for (const s of summary) {
    const t: Tile = { ...s }
    if (s.label === 'MS2 spectra') {
      const read = num(get('spectra_read')?.value)
      const input = num(get('spectra_input')?.value)
      if (read != null) t.sub = get('subsampled')?.value === '1' && input != null ? `of ${int(read)} read (subsampled from ${int(input)})` : `of ${int(read)} spectra read`
    } else if (s.label === 'Strong tag (E ≤ 0.01)') {
      const y = num(get('tag_yield')?.value)
      if (y != null) t.meter = Math.max(0, Math.min(1, y))
      t.sub = profileLine(rows, probe) ?? undefined
      t.title = [s.title, 'Strong tag: MS2 spectra whose best tag has an E-value of 0.01 or less.'].filter(Boolean).join(' ')
    } else if (s.label === 'Instrument') {
      const serial = get('instrument_serial_number')?.value
      const start = get('start_timestamp')?.value
      t.sub = [serial && `serial ${serial}`, start && `started ${shortTime(start)}`].filter(Boolean).join(' · ') || undefined
      t.title = [s.title, serial && `Serial number ${serial}.`, start && `Started ${start}.`].filter(Boolean).join(' ')
    } else if ((s.label === 'Serial' || s.label === 'Started') && has('Instrument')) continue
    else if (s.label === 'Isobaric kit') t.low = s.value === 'Not assessable' || s.value.startsWith('Ambiguous')
    if (t.title) t.title = prose(t.title)
    out.push(t)
  }
  // Its rows stay under All values too: the pair counts are in their descriptions.
  const silac = silacCall(get)
  if (silac) out.push({ label: 'SILAC (experimental)', value: silac.text, sub: silac.sub ?? undefined, title: silac.title })
  const red = num(get('redundancy_share')?.value)
  if (red != null) {
    const tag = num(get('redundancy_tag_share')?.value)
    const v = (k: string): string => get(k)?.value ?? '?'
    out.push({
      label: 'Redundancy',
      value: pctText(red),
      meter: Math.max(0, Math.min(1, red)),
      sub: tag != null ? `same best tag: ${pctText(tag)}` : undefined,
      title:
        `Redundant MS2 in spectrum clusters: ${v('redundancy_clusters')} clusters, the largest of ${v('redundancy_largest')} spectra.` +
        (tag != null ? ` Same best tag: ${v('redundancy_tag_clusters')} clusters, the largest of ${v('redundancy_tag_largest')}.` : '')
    })
  }
  return out
}


// ---- ion current ---------------------------------------------------------------

const SUPERSCRIPT: Record<string, string> = { '-': '⁻', '0': '⁰', '1': '¹', '2': '²', '3': '³', '4': '⁴', '5': '⁵', '6': '⁶', '7': '⁷', '8': '⁸', '9': '⁹' }
/// A large number as "4.57 × 10¹²" (the wording rule: no "e" notation);
/// below a million, with thousands separators.
export function sci(v: number): string {
  if (!Number.isFinite(v)) return String(v)
  // A value near zero would print as "1e-7": it takes the same form as a large one.
  if (Math.abs(Math.round(v)) < 1e6 && (v === 0 || Math.abs(v) >= 1e-3)) return Math.abs(v) >= 100 ? int(v) : String(Number(v.toPrecision(3)))
  let exp = Math.floor(Math.log10(Math.abs(v)))
  let mant = Number((v / 10 ** exp).toPrecision(3))
  if (Math.abs(mant) >= 10) {
    mant /= 10
    exp += 1
  }
  return `${mant.toFixed(2)} × 10${String(exp).split('').map((c) => SUPERSCRIPT[c] ?? c).join('')}`
}

/// The reason a report row gives for having no value: what follows "is not
/// given:" (or "not known", "not measured") in its description, as a
/// sentence start; null when the description says none.
export function naReason(desc: string): string | null {
  const m = /\bnot (?:given|known|measured|available)[^:]*:\s*(.+?)\.?\s*$/i.exec(desc)
  return m ? prose(m[1].charAt(0).toUpperCase() + m[1].slice(1)) : null
}

/// The SILAC call of a report (rows silac and silac_unconfirmed, qc_version 7,
/// experimental) in the app's words, for the QC page, the Overview and the
/// batch table; null for an older report. call: the report's value, null when
/// it gives none, or none but names labels nothing confirms; na: why it gives none.
export function silacCall(get: (k: string) => { value: string; desc: string } | undefined): { text: string; call: string | null; sub: string | null; na: string | null; title: string } | null {
  const s = get('silac')
  if (!s) return null
  const given = (v: string | undefined): boolean => v != null && !['', '-', 'n/a'].includes(v)
  const words = (v: string): string => v.replace(/\+/g, ', ')
  const u = get('silac_unconfirmed')
  const open = u && given(u.value) && u.value !== 'none' ? words(u.value) : null
  const none = s.value === 'none'
  const na = given(s.value) ? null : (naReason(s.desc) ?? 'The report does not say why.')
  return {
    text: na ? 'n/a' : !none ? words(s.value) : open ? 'None confirmed' : 'None found',
    call: na || (none && open) ? null : s.value,
    sub: na ?? (open && `not confirmed: ${open}`),
    na,
    title: [prose(s.desc), open && prose(u!.desc)].filter(Boolean).join(' ')
  }
}

/// One ion-current value of the report (qc_version 4), or the reason it has none.
export interface Measure {
  key: string
  label: string
  /// "n/a" when the report gives none.
  value: string
  /// The reason, when there is no value.
  reason: string | null
  /// The report's own sentence (prose).
  title: string
}
const ION: { key: string; label: string; text: (v: number) => string }[] = [
  { key: 'tic_area_ms1', label: 'MS1 TIC area (intensity × s)', text: sci },
  { key: 'tic_area_ms2', label: 'MS2 TIC area (intensity × s)', text: sci },
  { key: 'tic_area', label: 'TIC area, every spectrum', text: sci },
  { key: 'base_peak_intensity_max', label: 'Highest base peak intensity', text: sci },
  { key: 'half_tic_median_ms1', label: 'MS1 half-TIC (median)', text: (v) => `${pctText(v)} of the peaks` },
  { key: 'half_tic_median_ms2', label: 'MS2 half-TIC (median)', text: (v) => `${pctText(v)} of the peaks` }
]
/// The keys of the ion-current rows.
export const ION_KEYS = ION.map((i) => i.key)

// ---- run-level rows (qc_version 5) -----------------------------------------------

/// Seconds as "78.6 s", "12 min 5 s" or "1 h 18 min" (rounded once, so
/// 3599.7 s is "1 h 0 min", never "59 min 60 s"); a negative or absurd value
/// is shown as a number of seconds.
export function durationText(s: number): string {
  if (!Number.isFinite(s) || s < 0 || s > 1e9) return `${fixed(s, 2)} s`
  if (s < 120) return Number(s.toFixed(1)) >= 120 ? '2 min 0 s' : `${Number(s.toFixed(1))} s`
  if (s < 3600) {
    const t = Math.round(s)
    return t >= 3600 ? '1 h 0 min' : `${Math.floor(t / 60)} min ${t % 60} s`
  }
  const m = Math.round(s / 60)
  return `${Math.floor(m / 60)} h ${m % 60} min`
}
/// A number with its first digits kept: "0.0049", not "0".
const fixed = (v: number, d = 1): string => (Number.isFinite(v) && v !== 0 && Math.abs(v) < 1 ? String(Number(v.toPrecision(2))) : v.toLocaleString('en-US', { maximumFractionDigits: d }))
const RUN: { key: string; label: string; text: (v: number) => string }[] = [
  { key: 'run_duration', label: 'Run duration', text: durationText },
  { key: 'ms2_rate', label: 'MS2 rate', text: (v) => `${fixed(v, v < 10 ? 2 : 1)} per s` },
  { key: 'cycle_time_median_ms1', label: 'MS1 cycle time (median)', text: durationText },
  { key: 'injection_time_median_ms1', label: 'MS1 injection time (median)', text: (v) => `${fixed(v, 2)} ms` },
  { key: 'injection_time_median_ms2', label: 'MS2 injection time (median)', text: (v) => `${fixed(v, 2)} ms` },
  { key: 'peak_density_median_ms2', label: 'Peaks per MS2 (median)', text: (v) => fixed(v, 1) },
  { key: 'empty_ms2', label: 'Empty MS2 spectra', text: int }
]
/// The keys of the run-level rows.
export const RUN_KEYS = RUN.map((r) => r.key)

/** The run-level rows the report has (qc_version 5), in the page's order;
 *  empty for an older report. A row with no value says why. */
export function runLevelRows(rows: readonly { key: string; value: string; desc: string }[]): Measure[] {
  const out: Measure[] = []
  for (const i of RUN) {
    const r = rows.find((x) => x.key === i.key)
    if (!r) continue
    const v = num(r.value)
    out.push({ key: i.key, label: i.label, value: v == null ? 'n/a' : i.text(v), reason: v == null ? (naReason(r.desc) ?? 'The report does not say why.') : null, title: prose(r.desc) })
  }
  return out
}

// ---- PSM estimate (opt-in) -------------------------------------------------------

/// The keys of the opt-in PSM estimate (FASTag's PSM estimate option, the
/// qc rows psm_estimate*, FASTag RunQC.cpp; optional rows after the seven run-level
/// rows of qc_version 5, which do not count them). The tile and
/// the page's section appear only when the psm_estimate row is there.
export const PSM_KEYS = {
  count: 'psm_estimate',
  low: 'psm_estimate_low',
  high: 'psm_estimate_high',
  cls: 'psm_estimate_class',
  fraction: 'psm_estimate_fraction',
  validated: 'psm_estimate_validated',
  calibration: 'psm_estimate_calibration'
} as const
/// The five rows only the PSM estimate v2 writes, after the seven above.
export const PSM_V2_KEYS = {
  model: 'psm_estimate_model',
  sparse: 'psm_estimate_sparse_ms2',
  qc: 'psm_estimate_qc',
  reasons: 'psm_estimate_qc_reasons',
  unflagged: 'psm_estimate_unflagged'
} as const

/// v2 withholds the number of a run far outside its class's development range (value qc_failure; the
/// description "QC failure (<names>): <values against limits>, far outside the <class> range of the calibration table; ...").
/// Said without a verdict (owner decision 2: the limits are not validated): where the run lies, and that the
/// number is withheld.
export function psmWithheld(desc: string): string {
  const m = /^QC failure \([^)]*\): (.+?), far outside the (\S+) (?:development range|range of the calibration table)/i.exec(desc)
  return m ? prose(`Outside the ${m[2]} range of the calibration table (${m[1]}): the number is withheld`) : 'Outside the range of the calibration table for its class: the number is withheld'
}

/// Why the run has no PSM estimate: the report's sentence "No PSM estimate: <reason>.".
export function psmReason(desc: string): string {
  const raw = /^No PSM estimate: (.+?)\.?\s*$/i.exec(desc)?.[1]
  return raw ? prose(raw.charAt(0).toUpperCase() + raw.slice(1)) : (naReason(desc) ?? 'The report does not say why')
}

/// Why the 90 % interval has no value although the estimate has one, when the report does not say (a report
/// older than #322 wrote "inf" for an end that is not a finite number).
export const PSM_INTERVAL_NA = 'An end of the interval is not a finite number'

/// The PSM estimate as label and value pairs (the Overview tile says the
/// first two), or null when the report has none. The estimate has no value
/// when the run cannot make one: its rows then read n/a with the reason.
export function psmRows(rows: readonly { key: string; value: string; desc: string }[]): Measure[] | null {
  const get = (k: string): { value: string; desc: string } | undefined => rows.find((r) => r.key === k)
  const p = get(PSM_KEYS.count)
  if (!p) return null
  const v = num(p.value)
  const sparse = get(PSM_V2_KEYS.sparse)
  // The threshold is the calibration table's (the shipped one: 15); the row's description names it.
  const below = sparse ? /fewer than (\d+) peaks/.exec(sparse.desc)?.[1] : undefined
  const sparseRow: Measure[] = sparse && num(sparse.value) != null ? [{ key: PSM_V2_KEYS.sparse, label: below ? `Near-empty MS2 (fewer than ${below} peaks)` : 'Near-empty MS2', value: int(num(sparse.value)!), reason: null, title: prose(sparse.desc) }] : []
  if (p.value === 'qc_failure') {
    const why = psmWithheld(p.desc)
    const un = num(get(PSM_V2_KEYS.unflagged)?.value)
    return [
      { key: PSM_KEYS.count, label: 'PSM estimate', value: 'n/a', reason: why, title: why },
      ...(un != null ? [{ key: PSM_V2_KEYS.unflagged, label: 'Estimate outside the range', value: int(un), reason: null, title: 'The v2 estimate of this run, computed although the run lies outside the development range of its class.' }] : []),
      ...sparseRow
    ]
  }
  if (v == null) {
    return [{ key: PSM_KEYS.count, label: 'PSM estimate', value: 'n/a', reason: psmReason(p.desc), title: prose(p.desc) }]
  }
  const loRow = get(PSM_KEYS.low)
  const hiRow = get(PSM_KEYS.high)
  const lo = num(loRow?.value)
  const hi = num(hiRow?.value)
  const frac = num(get(PSM_KEYS.fraction)?.value)
  const cls = get(PSM_KEYS.cls)?.value
  const cal = get(PSM_KEYS.calibration)?.value
  const val = get(PSM_KEYS.validated)?.value
  const out: Measure[] = [{ key: PSM_KEYS.count, label: 'PSM estimate', value: int(v), reason: null, title: prose(p.desc) }]
  if (lo != null && hi != null) out.push({ key: PSM_KEYS.low, label: '90 % interval', value: `${int(lo)} to ${int(hi)}`, reason: null, title: prose(loRow!.desc) })
  // Both ends written, one not a finite number (FASTag writes n/a since #322, older reports "inf"): the interval
  // is n/a with the report's reason. A report without one of the rows shows no interval, as before.
  else if (loRow && hiRow) {
    const naRow = hi == null ? hiRow : loRow
    out.push({ key: PSM_KEYS.low, label: '90 % interval', value: 'n/a', reason: naReason(naRow.desc) ?? PSM_INTERVAL_NA, title: prose(naRow.desc) })
  }
  if (frac != null) out.push({ key: PSM_KEYS.fraction, label: 'Share of the MS2 read', value: pctText(frac), reason: null, title: prose(get(PSM_KEYS.fraction)!.desc) })
  if (cls && cls !== 'n/a') out.push({ key: PSM_KEYS.cls, label: 'Calibration class', value: cls, reason: null, title: prose(get(PSM_KEYS.cls)!.desc) })
  if (cal && cal !== 'n/a' && val !== undefined)
    out.push({ key: PSM_KEYS.calibration, label: 'Calibration', value: `${cal}, ${val === '1' ? 'validated' : 'a development calibration, not validated'}`, reason: null, title: prose(get(PSM_KEYS.validated)!.desc) })
  return [...out, ...sparseRow]
}

/// The rows the tiles say (besides qcSummary's own, summaryKeys).
export const TILE_KEYS = ['instrument_serial_number', 'start_timestamp', 'redundancy_share', 'redundancy_tag_share', ...ION_KEYS, ...RUN_KEYS, ...Object.values(PSM_KEYS), ...Object.values(PSM_V2_KEYS)]
// The run-level rows are said by the page's Run section (RUN_KEYS), kept out of All values below.

/** The ion-current rows the report has (qc_version 4), in the page's order;
 *  empty for a report without them. A row with no value says why. */
export function ionCurrentRows(rows: readonly { key: string; value: string; desc: string }[]): Measure[] {
  const out: Measure[] = []
  for (const i of ION) {
    const r = rows.find((x) => x.key === i.key)
    if (!r) continue
    const v = num(r.value)
    out.push({
      key: i.key,
      label: i.label,
      value: v == null ? 'n/a' : i.text(v),
      reason: v == null ? (naReason(r.desc) ?? 'The report does not say why.') : null,
      title: prose(r.desc)
    })
  }
  return out
}

// ---- MS levels by analyser -----------------------------------------------------

export interface Segment {
  id: string
  label: string
  value: number
  tone: Tone
}
export interface Stack {
  label: string
  total: number
  segments: Segment[]
  note?: string
}

const ANALYZER_TONE: Record<string, Tone> = { FTMS: 'tag', ITMS: 'peaks', TOF: 'gap' }
const ANALYZER_WORDS: Record<string, string> = { FTMS: 'FTMS (Orbitrap, FT-ICR)', ITMS: 'ITMS (ion trap)', TOF: 'TOF', unknown: 'unknown analyser' }
export const analyzerText = (a: string): string => ANALYZER_WORDS[a] ?? a

/** One bar per MS level with spectra (count_ms<L>), split by analyser class
 *  (count_ms<L>_<class>); what the classes leave is "unknown". */
export function msLevels(rows: Row[]): Stack[] {
  const out: Stack[] = []
  for (const r of rows) {
    const m = /^count_ms(\d+)$/.exec(r.key)
    const total = num(r.value)
    if (!m || total == null || total <= 0) continue
    const segments: Segment[] = rows.flatMap((s) => {
      const a = new RegExp(`^count_ms${m[1]}_(.+)$`).exec(s.key)
      const v = num(s.value)
      return a && v != null && v > 0 ? [{ id: a[1], label: a[1], value: v, tone: ANALYZER_TONE[a[1]] ?? 'muted' }] : []
    })
    const rest = total - segments.reduce((n, s) => n + s.value, 0)
    if (rest > 0) segments.push({ id: 'unknown', label: 'unknown', value: rest, tone: 'muted' })
    const sps = m[1] === '3' ? num(rows.find((x) => x.key === 'sps_ms3')?.value) : null
    out.push({ label: `MS${m[1]}`, total, segments, note: sps ? `SPS ${int(sps)}` : undefined })
  }
  return out
}

// ---- precursor charge ----------------------------------------------------------

export interface Bar {
  id: string
  label: string
  value: number
  share: number | null
  n: number | null
  muted?: boolean
  desc?: string
}

/** One bar per precursor charge (precursor_charge_<z>), "?" for 0 (no charge
 *  in the file); 6 and above as one "6+" bar when the run has charges above 6. */
export function chargeBars(rows: Row[]): Bar[] {
  const list = rows.flatMap((r) => {
    const m = /^precursor_charge_(\d+)$/.exec(r.key)
    const v = num(r.value)
    return m && v != null ? [{ z: Number(m[1]), v, n: num(r.n) }] : []
  })
  if (list.length === 0) return []
  const fold = list.some((c) => c.z > 6)
  const bars: Bar[] = []
  for (const c of list.sort((a, b) => a.z - b.z)) {
    const id = c.z === 0 ? '?' : fold && c.z >= 6 ? '6+' : String(c.z)
    const b = bars.find((x) => x.id === id)
    if (b) b.value += c.v
    else bars.push({ id, label: id === '?' ? '?' : `${id}`, value: c.v, share: null, n: c.n, muted: c.z === 0 })
  }
  for (const b of bars) b.share = b.n ? b.value / b.n : null
  // A "?" bar of 0 says nothing.
  return bars.filter((b) => !(b.id === '?' && b.value === 0))
}

// ---- resolution ----------------------------------------------------------------

export interface Band {
  band: string
  value: number
  n: number | null
}
export interface ResClass {
  cls: string
  label: string
  /// resolution_<cls>: the stated value, else the median measured.
  value: number | null
  source: string | null
  stated: number | null
  bands: Band[]
  /// Why nothing was measured, in words (from resolution_measured_<cls>).
  why: string | null
}

/// FTMS_ms1 as FTMS MS1.
export const classText = (cls: string): string => cls.replace(/_ms(\d)$/, ' MS$1')
/// mz400-800 as 400–800, mz2000+ as 2000+.
export const bandText = (b: string): string => b.replace(/^mz/, '').replace('-', '–')
const bandLow = (b: string): number => Number(/^mz(\d+)/.exec(b)?.[1] ?? Infinity)

export function resolutionClasses(rows: Row[]): ResClass[] {
  const out: ResClass[] = []
  for (const r of rows) {
    const m = /^resolution_(.+_ms\d+)$/.exec(r.key)
    if (!m || /^(stated|measured|source)_/.test(m[1])) continue
    const cls = m[1]
    const get = (k: string): Row | undefined => rows.find((x) => x.key === k)
    const bands = rows.flatMap((x) => {
      const b = x.key.startsWith(`resolution_measured_${cls}_`) ? x.key.slice(`resolution_measured_${cls}_`.length) : null
      const v = num(x.value)
      return b && v != null ? [{ band: b, value: v, n: num(x.n) }] : []
    })
    const measured = get(`resolution_measured_${cls}`)
    const why = measured && num(measured.value) == null ? (/Not measured: ([a-z_]+)/i.exec(measured.desc)?.[1].replace(/_/g, ' ') ?? 'not measured') : null
    const source = get(`resolution_source_${cls}`)?.value
    out.push({
      cls,
      label: classText(cls),
      value: num(r.value),
      source: source && source !== 'n/a' ? source : null,
      stated: num(get(`resolution_stated_${cls}`)?.value),
      bands: bands.sort((a, b) => bandLow(a.band) - bandLow(b.band)),
      why
    })
  }
  return out
}

/// Every band of @p classes, by m/z.
export const bandsOf = (classes: ResClass[]): string[] => [...new Set(classes.flatMap((c) => c.bands.map((b) => b.band)))].sort((a, b) => bandLow(a) - bandLow(b))

/// Fewer peaks than this in a band: drawn hollow, "few peaks".
export const FEW_PEAKS = 20

// ---- reporter ions -------------------------------------------------------------

const REASON_WORDS: Record<string, string> = {
  ion_trap_ms2: 'ion-trap MS2',
  low_mass_cutoff: 'scan starts above, or within 0.5 Da below, the reporters',
  no_peaks: 'no peaks'
}
const REASON_TONE: Record<string, Tone> = { low_mass_cutoff: 'gap', ion_trap_ms2: 'peaks' }
export const reasonText = (r: string): string => REASON_WORDS[r] ?? r.replace(/_/g, ' ')

/** One 100 % bar per reporter family (reporter_assessable_<family>): the MS2
 *  that can show its reporters and why the others cannot. */
export function assessability(rows: Row[]): Stack[] {
  const out: Stack[] = []
  for (const r of rows) {
    const m = /^reporter_assessable_(.+)$/.exec(r.key)
    const v = num(r.value)
    if (!m || v == null) continue
    const fam = m[1]
    const segments: Segment[] = [{ id: 'assessable', label: 'assessable', value: v, tone: 'tag' }]
    for (const x of rows) {
      const reason = x.key.startsWith(`reporter_${fam}_`) ? x.key.slice(`reporter_${fam}_`.length) : null
      const c = num(x.value)
      if (reason && c != null && c > 0) segments.push({ id: reason, label: reasonText(reason), value: c, tone: REASON_TONE[reason] ?? 'muted' })
    }
    const sum = segments.reduce((n, s) => n + s.value, 0)
    const total = Math.max(num(r.n) ?? sum, sum)
    if (total <= 0) continue
    if (total > sum) segments.push({ id: 'other', label: 'other', value: total - sum, tone: 'muted' })
    out.push({ label: fam, total, segments: segments.filter((s) => s.value > 0) })
  }
  return out
}

export interface Channels {
  channels: ReporterChannel[]
  /// From reporter_observed_* of an older report: only the channels seen in
  /// at least 20 % of the assessable MS2, without their m/z, and their
  /// rounded shares without counts (seen null).
  partial: boolean
}

/** The reporter channels: the per-channel counts of qc_version 3
 *  (reporterChannels), else the channels an older report lists as seen. */
export function qcChannels(rows: Row[]): Channels {
  const channels = reporterChannels(rows)
  if (channels.length > 0) return { channels, partial: false }
  const old = rows.flatMap((r) => {
    if (!r.key.startsWith('reporter_observed_') || r.value === 'none') return []
    const n = num(r.n) ?? 0
    return r.value.split(',').flatMap((p) => {
      const [label, s] = p.split(':').map((x) => x.trim())
      const share = num(s)
      // The share is written to 4 decimals (RunQC.cpp share()): above 10,000
      // assessable MS2 it names no count, so none is made up from it.
      return label && share != null ? [{ label, mz: null, seen: null, assessable: n, share, observed: true }] : []
    })
  })
  return { channels: old, partial: old.length > 0 }
}

/// The share above which the report calls a channel seen.
export const OBSERVED_SHARE = 0.2

/// M8: what "no kit" means for this run, from the assessable counts
/// (reporter_assessable_<family>): no family's reporters seen in the MS2
/// that cover its region. null without assessable rows.
export function noKitNote(rows: Iterable<{ key: string; value: string }>): string | null {
  const fams: string[] = []
  for (const r of rows) {
    const m = /^reporter_assessable_(.+)$/.exec(r.key)
    const v = num(r.value)
    if (m && v != null) fams.push(`${m[1]}: ${int(v)}`)
  }
  if (!fams.length) return null
  return `No isobaric kit fits the reporter channels seen. MS2 assessable for each family's reporters (with peaks, not read in an ion trap, the scan, or without a scan range the lowest peak, at least 0.5 Da below the reporters): ${fams.join(', ')}.`
}

/** The kit as the reporter section says it: the kit call and how it was
 *  made (kitCallOf), else the kit tile of an older report. */
export function kitLine(rows: Row[], summary: SummaryItem[]): string | null {
  const call = kitCallOf((k) => rows.find((r) => r.key === k))
  if (call) {
    const ev = rows.find((r) => r.key === 'reporter_family_evidence')
    const ends = call.evidence === 'label_mass' && num(ev?.n) ? ` (${int(num(ev!.n)!)} tag ends)` : ''
    return `${call.text}${call.evidence ? `, ${evidenceText(call.evidence)}${ends}` : ''}`
  }
  const kit = summary.find((s) => s.label === 'Isobaric kit')
  return kit ? kit.value : null
}

// ---- caveats -------------------------------------------------------------------

/** Facts about the spectra worth a line, only when they say something: spectra
 *  with no analyser class, a subsampled run, mixed activation. */
export function caveats(rows: Row[]): string[] {
  const v = (k: string): number | null => num(rows.find((r) => r.key === k)?.value)
  const out: string[] = []
  const none = v('analyzer_source_none')
  if (none) out.push(`${int(none)} spectra have no analyser class: the file does not say.`)
  const read = v('spectra_read')
  const input = v('spectra_input')
  if (rows.find((r) => r.key === 'subsampled')?.value === '1' && read != null && input != null)
    out.push(`Subsampled: ${int(read)} of ${int(input)} spectra read; the counts describe that share.`)
  const act = ['collisional', 'electron', 'hybrid', 'unknown'].map((k) => ({ k, n: v(`activation_${k}`) ?? 0 })).filter((a) => a.n > 0)
  const all = act.reduce((n, a) => n + a.n, 0)
  if (act.length > 1) out.push(`Activation: ${act.map((a) => `${pctText(a.n / all, 0)} ${a.k}`).join(', ')}.`)
  return out
}

// ---- All values ----------------------------------------------------------------

export interface Group {
  name: string
  lines: Line[]
}

const GROUPS: [string, RegExp][] = [
  ['Instrument', /^(instrument_|start_timestamp$)/],
  ['Spectra', /^(spectra_|subsampled$|count_ms|analyzer_source_|sps_)/],
  ['Resolution', /^resolution_/],
  ['Precursor charge', /^precursor_charge_/],
  ['Reporter ions', /^reporter_/],
  ['Tags', /^(ms2_tagged|tag_yield$|tag_end_kr_share$)/],
  ['SILAC', /^silac(_unconfirmed)?$/],
  ['Redundancy', /^redundancy_/],
  ['Ion current', /^(tic_area|base_peak_intensity_max|half_tic_median_)/],
  ['Run', /^(run_duration|ms2_rate|empty_ms2|peak_density_|injection_time_|cycle_time_)/]
]

/** The rows of @p lines (qcLines) the page does not say elsewhere, in
 *  groups: the qc section by topic, then the run settings and any other
 *  section. @p said: a key a tile or the kit call already says. */
export function valueGroups(rows: Row[], lines: Line[], said: (key: string) => boolean): Group[] {
  const secOf = new Map(rows.map((r) => [r.key, r.sec]))
  const shown = lines.filter((l) => !said(l.key))
  const groups = new Map<string, Line[]>()
  const add = (name: string, l: Line): void => void groups.set(name, [...(groups.get(name) ?? []), l])
  for (const l of shown) {
    const sec = secOf.get(l.key) ?? ''
    if (sec === 'qc') add(GROUPS.find(([, re]) => re.test(l.key))?.[0] ?? 'Other', l)
    else add(sec === 'run' ? 'Run settings' : sec || 'Other', l)
  }
  const order = [...GROUPS.map(([g]) => g), 'Other', 'Run settings']
  return [...groups.entries()]
    .sort(([a], [b]) => (order.indexOf(a) < 0 ? order.length : order.indexOf(a)) - (order.indexOf(b) < 0 ? order.length : order.indexOf(b)))
    .map(([name, ls]) => ({ name, lines: ls }))
}
