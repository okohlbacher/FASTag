// The QC report (-qc_out TSV) as the Overview reads it: its key/value rows
// and the isobaric kit as the Run QC page's tile says it. Pure, shared by
// overview.ts and runQcTiles.ts (which both read only the TSV).

import { kitCallOf, unassessedKits } from './calls'
import { noKitNote } from './qcModel'

/// The rows of a key/value report with their descriptions, by key (the
/// first of a key wins, as in keyValues).
export function keyRows(text: string | null | undefined): Map<string, { key: string; value: string; n: string; desc: string }> {
  const m = new Map<string, { key: string; value: string; n: string; desc: string }>()
  if (!text) return m
  const lines = text.split(/\r?\n/).filter((l) => l !== '' && !l.startsWith('#'))
  const head = (lines[0] ?? '').split('\t')
  const k = head.indexOf('key')
  const v = head.indexOf('value')
  const d = head.indexOf('description')
  const nn = head.indexOf('n')
  if (k < 0 || v < 0) return m
  for (const l of lines.slice(1)) {
    const f = l.split('\t')
    if (f[k] !== undefined && !m.has(f[k])) m.set(f[k], { key: f[k], value: f[v] ?? '', n: nn >= 0 ? (f[nn] ?? '') : '', desc: d >= 0 ? (f[d] ?? '') : '' })
  }
  return m
}

/// The kit of a QC report in the words of the QC page's Isobaric kit tile
/// (ReportTable qcSummary): the kit call of qc_version 3, else the list of
/// compatible kits.
export function qcKit(text: string | null | undefined): { text: string; called: boolean; note: string } | null {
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

