// The Run QC tiles of the Overview tab (PLAN-qc-clarity step 4): a compact
// row of the numbers a user wants first, read from the QC report's TSV (the
// only report the app reads). Pure, for vitest.
//
// Owner decision 2: the tiles are context, never a verdict. No tile has a
// good or poor state, a threshold or a flag colour; the optional PSM
// estimate says it is an estimate and opt-in. A value the report does not
// give says why, in the tile's line and its tooltip; a tile for a report
// that is only sometimes written (kit, redundancy, PSM estimate) is left
// out when its rows are absent. Each tile names the Run QC page section it
// opens (tileLinks.ts QC_SECTION).

import {
  chargeBars,
  int,
  ionCurrentRows,
  naReason,
  pctText,
  profileState,
  PSM_KEYS,
  psmReason,
  psmRows,
  psmWithheld,
  runLevelRows,
  prose,
  sci,
  shortTime,
  type ProfileKind,
  type SpectrumTypes
} from './qcModel'
import { keyRows, qcKit } from './qcReport'
import { QC_SECTION } from './tileLinks'

export { PSM_KEYS }

export interface RunQcTile {
  id: string
  label: string
  /// "n/a" (or a word such as "Not stated") when the report gives none.
  value: string
  /// A line under the value.
  sub?: string
  /// Why there is no value: shown in the sub line and the tooltip.
  na?: string
  /// The tooltip: what the number is, and its source.
  title: string
  /// The id of the Run QC page's section the tile opens (QC_SECTION).
  section: string
  /// A label beside the value ("estimate, opt-in").
  badge?: string
}

const num = (v: string | undefined): number | null => (v != null && v.trim() !== '' && Number.isFinite(Number(v)) ? Number(v) : null)
const real = (s: string | undefined): string | null => (s && s.trim() !== '' && s !== '-' && s !== 'n/a' && s !== 'unknown' ? s : null)

const SPECTRUM_TYPE_VALUE: Record<ProfileKind, string> = {
  vendor: 'Vendor centroids',
  centroided: 'Centroided',
  profile: 'Profile',
  mixed: 'Profile and centroided',
  'assumed-centroided': 'Read as centroided',
  'centroided-by-fastag': 'Centroided by FASTag',
  'partly-centroided': 'Partly centroided by FASTag',
  'not-marked': 'Not marked as profile',
  unsaid: 'Not stated',
  uncounted: 'Not counted'
}
const SPECTRUM_TYPE_FROM = { report: 'from the QC report', 'input check': 'input check at run start', input: 'from the input format' } as const

/// The tooltip of a run-level tile: each value with the report's own definition, or why it has none.
const runTitle = (ms: ({ label: string; value: string; reason: string | null; title: string } | undefined)[]): string =>
  ms
    .filter((x): x is NonNullable<typeof x> => !!x)
    .map((x) => `${x.label}: ${x.reason ? `n/a (${x.reason})` : x.value}. ${x.title}`)
    .join(' ')

/// The Run QC tiles of the QC report @p text; empty when there is none.
/// @p probe: the input check's snapshot of the run (Run QC says profile or
/// centroided from it where the report does not). @p instrument: an
/// instrument the run's other reports name, used when the QC report names
/// none.
export function runQcTiles(text: string | null | undefined, probe: SpectrumTypes | null = null, instrument: string | null = null): RunQcTile[] {
  const rows = keyRows(text)
  if (rows.size === 0) return []
  const get = (k: string): { value: string; n: string; desc: string } | undefined => rows.get(k)
  const list = [...rows.values()]
  const fmt = real(get('qc_version')?.value)
  // A run that wrote its QC as mzQC: the CLI's -qc_read gives back only the rows with a PSI-MS term (qc_source mzQC).
  const fromMzqc = get('qc_source')?.value === 'mzQC'
  const missing = (what: string): string =>
    fromMzqc
      ? `This run wrote its QC as mzQC, which holds only the metrics with a PSI-MS term: ${what} is in the QC report only when it is saved as .tsv.`
      : `This report${fmt ? ` (format ${fmt})` : ''} has no ${what} rows: it may be incomplete, or written with another report format.`
  /// The line a tile shows for a missing value (the full reason is its tooltip).
  const NOT_IN = 'not in this report'
  const out: RunQcTile[] = []

  // ---- MS2 spectra with a strong tag
  {
    const y = get('tag_yield')
    const share = num(y?.value)
    const tagged = num(get('ms2_tagged_e001')?.value)
    const read = num(y?.n) ?? num(get('ms2_tagged_e001')?.n)
    const sub = tagged != null && read != null ? `${int(tagged)} of ${int(read)} MS2 spectra${get('subsampled')?.value === '1' ? ' read (subsampled)' : ''}` : undefined
    const meaning = 'Strong tag: an MS2 spectrum whose best tag has an E-value of 0.01 or less. A measurement of the run, not a quality call.'
    const why = share == null ? (y ? (naReason(y.desc) ?? 'The report does not say why.') : missing('tag yield')) : null
    out.push({
      id: 'rq-tagged',
      label: 'Strong tag (E ≤ 0.01)',
      value: share != null ? pctText(share) : 'n/a',
      ...(sub ? { sub } : {}),
      ...(why ? { na: why, sub: y ? why : NOT_IN } : {}),
      title: `${y ? prose(y.desc) : (why ?? '')} ${meaning}`.trim(),
      section: QC_SECTION.spectra
    })
  }

  // ---- precursor charge mix
  {
    const bars = chargeBars(list.map((r) => ({ sec: 'qc', ...r })))
    const known = bars.filter((b) => b.id !== '?')
    // The folded bar's label already ends in "+" ("6+").
    const word = (b: { label: string; share: number | null; value: number }): string => `${b.label.endsWith('+') ? b.label : `${b.label}+`} ${b.share != null ? pctText(b.share) : int(b.value)}`
    const top = [...known].sort((a, b) => (b.share ?? b.value / 1e12) - (a.share ?? a.value / 1e12)).slice(0, 2)
    const unknown = bars.find((b) => b.id === '?')
    const n = known[0]?.n ?? null
    const haveRows = list.some((r) => /^precursor_charge_\d+$/.test(r.key))
    const why = known.length === 0 ? (haveRows ? 'No MS2 spectrum states its precursor charge.' : missing('precursor charge')) : null
    const subs = [n != null ? `of ${int(n)} MS2 spectra` : null, unknown?.share != null ? `${pctText(unknown.share)} without a charge` : null].filter(Boolean)
    out.push({
      id: 'rq-charge',
      label: 'Precursor charge',
      value: top.length ? top.map(word).join(' · ') : 'n/a',
      ...(subs.length ? { sub: subs.join(' · ') } : {}),
      ...(why ? { na: why, sub: haveRows ? 'no MS2 states its charge' : NOT_IN } : {}),
      title: known.length ? `The two most frequent precursor charges of the MS2 spectra. All: ${known.map(word).join(', ')}${unknown && unknown.value > 0 ? `; no charge given: ${int(unknown.value)}` : ''}.` : (why ?? ''),
      section: QC_SECTION.charge
    })
  }

  // ---- instrument
  {
    const model = real(get('instrument_model')?.value) ?? instrument
    const serial = real(get('instrument_serial_number')?.value)
    const start = real(get('start_timestamp')?.value)
    const m = get('instrument_model')
    const why = model ? null : (m ? (naReason(m.desc) ?? 'The input does not state it.') : missing('instrument'))
    const sub = [serial && `serial ${serial}`, start && `started ${shortTime(start)}`].filter(Boolean).join(' · ')
    out.push({
      id: 'rq-instrument',
      label: 'Instrument',
      value: model ?? 'Not stated',
      ...(sub ? { sub } : {}),
      ...(why ? { na: why, sub: [m ? 'the input does not name it' : NOT_IN, sub].filter(Boolean).join(' · ') } : {}),
      title: [model ? `Instrument model ${model}, as the input's run metadata names it.` : why, serial && `Serial number ${serial}.`, start && `Started ${start.replace('T', ' ').replace(/Z$/, ' UTC')}.`].filter(Boolean).join(' '),
      section: QC_SECTION.summary
    })
  }

  // ---- profile or centroided
  {
    const st = profileState(list, probe)
    const value = st ? SPECTRUM_TYPE_VALUE[st.kind] : 'Not counted'
    const unsaid = !st || st.kind === 'unsaid' || st.kind === 'uncounted'
    const why = !st ? 'The report has no profile rows and the input check had no answer when the run started, so this run did not count it.' : unsaid ? st.line : null
    out.push({
      id: 'rq-type',
      label: 'Spectrum type',
      value,
      ...(st && !unsaid ? { sub: st.from === 'input check' && probe ? `${SPECTRUM_TYPE_FROM[st.from]}: ${int(probe.probed)} MS2 spectra read` : SPECTRUM_TYPE_FROM[st.from] } : {}),
      ...(why ? { na: why, sub: !st ? 'no input check answer at run start' : st.kind === 'unsaid' ? 'the input check does not say' : 'the report does not count it for this input' } : {}),
      title: `${st?.line ?? why} Tag yield depends on whether the spectra are centroided.`,
      section: QC_SECTION.summary
    })
  }

  // ---- ion current
  {
    const ion = ionCurrentRows(list)
    const area = ion.find((m) => m.key === 'tic_area')
    const base = ion.find((m) => m.key === 'base_peak_intensity_max')
    const why = area ? (area.reason ?? null) : missing('ion current')
    const sub = area?.reason == null && area ? (base && base.reason == null ? `TIC area, intensity × s · highest base peak ${base.value}` : 'TIC area, intensity × s') : undefined
    out.push({
      id: 'rq-ion',
      label: 'Ion current',
      value: area && area.reason == null ? area.value : 'n/a',
      ...(sub ? { sub } : {}),
      ...(why ? { na: why, sub: area ? why! : NOT_IN } : {}),
      title: ion.length ? ion.map((m) => `${m.label}: ${m.value}${m.reason ? ` (${m.reason})` : ''}`).join('; ') + '.' : (why ?? ''),
      section: QC_SECTION.ion
    })
  }

  // ---- run duration, injection time, peaks per MS2 (qc_version 5; left out of an older report)
  {
    const run = runLevelRows(list)
    const m = (k: string): (typeof run)[number] | undefined => run.find((x) => x.key === k)
    const val = (k: string): string => m(k)?.value ?? 'not in this report'
    const dur = m('run_duration')
    if (dur) {
      const rate = m('ms2_rate')
      const cyc = m('cycle_time_median_ms1')
      const sub = dur.reason ? dur.reason : [rate && !rate.reason ? `MS2 rate ${rate.value}` : null, cyc && !cyc.reason ? `MS1 cycle ${cyc.value} (median)` : null].filter(Boolean).join(' · ')
      out.push({
        id: 'rq-duration',
        label: 'Run duration',
        value: dur.value,
        ...(sub ? { sub } : {}),
        ...(dur.reason ? { na: dur.reason } : {}),
        title: runTitle([dur, rate, cyc]),
        section: QC_SECTION.run
      })
    }
    const i1 = m('injection_time_median_ms1')
    const i2 = m('injection_time_median_ms2')
    if (i1 || i2) {
      const both = (!i1 || i1.reason) && (!i2 || i2.reason)
      // All n/a: the reason is the tile's. Only one: its reason is on the line, the other value stays.
      const gone = [i1, i2].find((x) => x?.reason)
      const why = both ? ((i2 ?? i1)!.reason ?? null) : null
      const partial = !both && gone ? `${gone.label.startsWith('MS1') ? 'MS1' : 'MS2'}: ${gone.reason!.charAt(0).toLowerCase()}${gone.reason!.slice(1)}` : null
      out.push({
        id: 'rq-injection',
        label: 'Injection time (median)',
        value: both ? 'n/a' : `MS1 ${val('injection_time_median_ms1')} · MS2 ${val('injection_time_median_ms2')}`,
        ...(why ? { na: why, sub: why } : {}),
        ...(partial ? { sub: partial } : {}),
        title: runTitle([i1, i2]),
        section: QC_SECTION.run
      })
    }
    const pk = m('peak_density_median_ms2')
    if (pk) {
      const empty = m('empty_ms2')
      const sub = pk.reason ? pk.reason : empty && !empty.reason ? `${empty.value} empty MS2 ${empty.value === '1' ? 'spectrum' : 'spectra'}` : undefined
      out.push({
        id: 'rq-peaks',
        label: 'Peaks per MS2',
        value: pk.reason ? 'n/a' : `${pk.value} (median)`,
        ...(sub ? { sub } : {}),
        ...(pk.reason ? { na: pk.reason } : {}),
        title: runTitle([pk, empty]),
        section: QC_SECTION.run
      })
    }
  }

  // ---- isobaric kit (when the report has reporter rows)
  {
    const kit = qcKit(text)
    if (kit)
      out.push({ id: 'rq-kit', label: 'Isobaric kit', value: kit.text, title: prose(`${kit.note ? `${kit.note.replace(/\.$/, '')}. ` : ''}From the reporter ions of the MS2 spectra.`), section: QC_SECTION.reporters })
  }

  // ---- SILAC (qc_version 7; left out of an older report)
  {
    const s = get('silac')
    if (s) {
      const why = real(s.value) ? null : (naReason(s.desc) ?? 'The report does not say why.')
      const open = real(get('silac_unconfirmed')?.value)
      const more = open && open !== 'none' ? `not confirmed: ${open.replace(/\+/g, ', ')}` : null
      out.push({
        id: 'rq-silac',
        label: 'SILAC',
        value: why ? 'n/a' : s.value === 'none' ? 'None found' : s.value.replace(/\+/g, ', '),
        badge: 'experimental',
        ...((why ?? more) ? { sub: (why ?? more)! } : {}),
        ...(why ? { na: why } : {}),
        title: [prose(s.desc), more && prose(get('silac_unconfirmed')!.desc)].filter(Boolean).join(' '),
        section: QC_SECTION.summary
      })
    }
  }

  // ---- redundancy (when the report has it)
  {
    const r = get('redundancy_share')
    const share = num(r?.value)
    if (r && share == null) {
      // The row is there with no value (no MS2 with peaks and a precursor to cluster): n/a, with its reason.
      const none = num(get('redundancy_ms2')?.value) === 0
      const why = none ? 'No MS2 spectrum had peaks and a precursor to cluster.' : (naReason(r.desc) ?? 'The report gives no value.')
      out.push({ id: 'rq-redundancy', label: 'Redundancy', value: 'n/a', sub: why.replace(/\.$/, '').replace(/^N/, 'n'), na: why, title: `${prose(r.desc)} ${why}`, section: QC_SECTION.summary })
    }
    if (r && share != null) {
      const tag = num(get('redundancy_tag_share')?.value)
      const v = (k: string): string => get(k)?.value ?? '?'
      out.push({
        id: 'rq-redundancy',
        label: 'Redundancy',
        value: pctText(share),
        ...(tag != null ? { sub: `same best tag: ${pctText(tag)}` } : {}),
        title: `MS2 spectra in clusters of the same precursor: ${v('redundancy_clusters')} clusters, the largest of ${v('redundancy_largest')} spectra.${tag != null ? ` Same best tag: ${v('redundancy_tag_clusters')} clusters, the largest of ${v('redundancy_tag_largest')}.` : ''}`,
        section: QC_SECTION.summary
      })
    }
  }

  // ---- PSM estimate (opt-in: only when its rows are there)
  {
    const p = get(PSM_KEYS.count)
    if (p) {
      const v = num(p.value)
      const lo = num(get(PSM_KEYS.low)?.value)
      const hi = num(get(PSM_KEYS.high)?.value)
      // Both ends written, one not a finite number (n/a since #322, "inf" before): the interval is n/a, not left
      // out. A report without one of the rows shows none, as before.
      const interval = lo != null && hi != null ? `90 % interval ${int(lo)} to ${int(hi)}` : get(PSM_KEYS.low) && get(PSM_KEYS.high) ? '90 % interval n/a' : null
      const cls = real(get(PSM_KEYS.cls)?.value)
      const cal = real(get(PSM_KEYS.calibration)?.value)
      const validated = get(PSM_KEYS.validated)?.value
      // v2's withheld number (value qc_failure): where the run lies, without a verdict (owner decision 2).
      const withheld = p.value === 'qc_failure'
      const why = v == null ? (withheld ? psmWithheld(p.desc) : psmReason(p.desc)) : null
      // Provenance, not a verdict: the calibration is a development one until a class passes its preregistered test.
      // A table tools/psm_anchor.py made (version anchor-...) is the user's own, not a development one.
      const calibration = cal?.startsWith('anchor-') ? 'own calibration' : validated === '1' ? 'validated calibration' : validated === '0' ? 'development calibration' : null
      const sub = v != null ? [interval, calibration].filter(Boolean).join(' · ') : ''
      out.push({
        id: 'rq-psm',
        label: 'PSM estimate',
        value: v != null ? int(v) : 'n/a',
        badge: 'estimate, opt-in',
        ...(sub ? { sub } : {}),
        ...(why ? { na: why, sub: why } : {}),
        title: [
          withheld ? why : prose(p.desc),
          cls && `Calibration class ${cls}${cal ? `, version ${cal}` : ''}.`,
          'An estimate of the peptide-spectrum matches a search would give, from the tagged and untagged MS2 counts. It is opt-in, and not an identification.'
        ]
          .filter(Boolean)
          .join(' '),
        section: QC_SECTION.psm
      })
    }
  }
  return out
}
