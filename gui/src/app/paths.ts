// Output paths as the GUI names them before a run (moved from App.tsx, P1
// PR c). The paths a run wrote come from the backend (ResolvedOutputs); these
// only seed the form and a batch's per-job outputs.

import type { ResolvedOutputs } from '../types'
import { PARAM_BY_NAME, RENDERED } from '../paramLayout'
import type { ParamValue } from '../ParamField'

// The index of the last path separator, '/' or '\\'; -1 if there is none.
const lastSep = (p: string): number => Math.max(p.lastIndexOf('/'), p.lastIndexOf('\\'))

// Strip the final extension only when the dot sits inside the basename — a
// dotted directory (`/runs.2026/sample`) must not lose half its path. Mirrors
// the CLI's guard so the GUI reads exactly where the CLI writes.
export function stripExt(p: string): string {
  const dot = p.lastIndexOf('.')
  const slash = lastSep(p)
  return dot > slash ? p.slice(0, dot) : p
}

// Where -species_out auto writes (and -species without a path until 1.20):
// <out> minus its final extension, plus .species.tsv.
export function defaultSpeciesOut(out: string): string {
  return `${stripExt(out)}.species.tsv`
}

export function defaultOut(input: string): string {
  // run.d.zip and a run.d folder are named run, as run.mzML is; so are
  // run.mzML.gz and run.mgf.gz.
  const base = /\.d\.zip$/i.test(input) ? input.slice(0, -'.d.zip'.length) : /\.d[\\/]?$/i.test(input) ? input.replace(/\.d[\\/]?$/i, '') : stripExt(GZ_SPECTRA.test(input) ? input.slice(0, -3) : input)
  return `${base}.tags.tsv`
}

// The compressed spectra FASTag reads (1.24): gzip-compressed mzML and MGF.
export const GZ_SPECTRA = /\.(mzml|mgf)\.gz$/i
const COMPRESSION: Record<string, string> = { gz: 'gzip', bz2: 'bzip2', zip: 'zip', xz: 'xz', '7z': '7z', zst: 'zstd' }

const COMPRESSED = /\.(mzml|mgf|mzpeak|raw)\.(gz|bz2|zip|xz|7z|zst)$/i

/// Why FASTag does not take @p p as spectra: 'gzip', 'bzip2', … for spectra
/// compressed in a way it does not read, 'zip' / 'gz' for another archive,
/// null when it takes it (or it is not an archive).
function refusedArchive(p: string): { kind: 'compressed'; how: string } | { kind: 'zip' | 'gz' } | null {
  const s = p.trim()
  if (GZ_SPECTRA.test(s) || /\.d\.zip$/i.test(s)) return null
  const c = COMPRESSED.exec(s)
  if (c) return { kind: 'compressed', how: COMPRESSION[c[2].toLowerCase()] }
  if (/\.zip$/i.test(s)) return { kind: 'zip' }
  if (/\.gz$/i.test(s)) return { kind: 'gz' }
  return null
}

const baseOf = (p: string): string => p.trim().slice(lastSep(p.trim()) + 1)
const is = (n: number): string => (n === 1 ? 'is' : 'are')

/// @p names as one list: "a", "a and b", "a, b and c", at most five shown.
function nameList(names: readonly string[]): string {
  const shown = names.length > 5 ? [...names.slice(0, 4), `${names.length - 4} more`] : [...names]
  return shown.length === 1 ? shown[0] : `${shown.slice(0, -1).join(', ')} and ${shown[shown.length - 1]}`
}

/// Why FASTag does not take the picked or dropped file @p p as its spectra
/// input, in the app's words; null when it does. drop.rs routes the same
/// compressed spectra (Kind::Compressed) to DropRoute.compressed.
export function notSpectraInput(p: string): string | null {
  return notSpectraNote([p])
}

/// One note for the files of a pick, a drop or a folder that FASTag does not
/// take as spectra (notSpectraInput): a sentence per reason naming its
/// files, not a sentence per file. Null when it takes them all.
export function notSpectraNote(paths: readonly string[]): string | null {
  const by = { compressed: new Map<string, string[]>(), zip: [] as string[], gz: [] as string[] }
  for (const p of paths) {
    const r = refusedArchive(p)
    if (!r) continue
    if (r.kind === 'compressed') by.compressed.set(r.how, [...(by.compressed.get(r.how) ?? []), baseOf(p)])
    else by[r.kind].push(baseOf(p))
  }
  const out: string[] = []
  const packed = [...by.compressed]
  if (packed.length) {
    const n = packed.reduce((a, [, names]) => a + names.length, 0)
    const what = packed.map(([how, names]) => `${nameList(names)} ${is(names.length)} ${how}-compressed`).join(', ')
    out.push(`${what}; FASTag reads .mzML.gz and .mgf.gz, or uncompressed files: decompress ${n === 1 ? 'it' : 'them'} first.`)
  }
  if (by.zip.length)
    out.push(`${nameList(by.zip)} ${is(by.zip.length)} not ${by.zip.length === 1 ? 'a timsTOF .d.zip archive' : 'timsTOF .d.zip archives'}: of the .zip files, FASTag reads only those.`)
  if (by.gz.length)
    out.push(`${nameList(by.gz)} ${is(by.gz.length)} not ${by.gz.length === 1 ? 'a spectra file' : 'spectra files'}: of the .gz files, FASTag reads .mzML.gz and .mgf.gz.`)
  return out.length ? out.join(' ') : null
}

// The folder part of a path, separator kept.
export function dirName(p: string): string {
  return p.slice(0, lastSep(p) + 1)
}

// The file manager's own name for "show this file" (owner decision,
// 2026-11-29): Show in Finder on macOS, Show in Explorer on Windows, Show in
// folder elsewhere. The platform first, as setup/shortcuts isMac reads it: a
// user agent can name another system than the one the app runs on.
export function revealLabel(): string {
  const os = typeof navigator === 'undefined' ? '' : navigator.platform || navigator.userAgent
  if (/Mac/.test(os)) return 'Show in Finder'
  if (/Win/.test(os)) return 'Show in Explorer'
  return 'Show in folder'
}

// The report options whose files the Digest tab reads: keys of
// ResolvedOutputs, so a key the backend does not send fails the typecheck
// (alkylation_tags_out: a run of 1.20 or older, from History).
export const REPORT_PARAMS = ['digest_out', 'label_out', 'massgap_out', 'alkylation_out', 'alkylation_tags_out', 'check_header_out'] as const satisfies readonly (keyof ResolvedOutputs)[]

// A batch must not write every job's extra outputs to one configured path, or
// each job overwrites the last. Each configured output-file option gets a
// per-job path from the (unique) tags output, keeping the configured
// extension: <stem>.<option without _out>.<ext>, e.g. a.glyco.tsv, and
// a.spectra.mzpeak for out_spectra. A species report goes to auto instead,
// so the CLI derives its own per-input path (auto stays auto).
//
// census_ids is blanked too: the identifications of one run are no
// identifications of another, and the scan-number fallback would mark
// spectra of unrelated runs identified. Until a batch maps each input to its
// own file, a batch sends none (the Setup field says so).
export function perJobOutputs(values: Record<string, unknown>, tagsOut: string): Record<string, ParamValue> {
  return { ...rebaseOutputs(values, tagsOut), species_out: String(values['species_out'] || '') ? 'auto' : '', census_ids: '' }
}

// The middle part of an output's file name: digest_out writes <stem>.digest.tsv,
// out_spectra <stem>.spectra.mzML. Two names would read badly by that rule
// (<stem>.fasta.fasta, <stem>.search_config.json) and are spelt out.
const KIND: Record<string, string> = { fasta_out: 'reduced', search_config_out: 'search' }
export function outputKind(name: string): string {
  return KIND[name] ?? name.replace(/_out$/, '').replace(/^out_/, '')
}

// The report options whose value auto is the path the CLI derives from
// -out (1.21 C1), and their suffixes (FASTag.cpp defaultReportPath).
export const AUTO_SUFFIX: Readonly<Record<string, string>> = {
  glyco_out: '.glyco.tsv',
  species_out: '.species.tsv',
  census_out: '.census.tsv',
  census_summary_out: '.census_summary.tsv'
}
export const AUTO_REPORTS: readonly string[] = Object.keys(AUTO_SUFFIX)

// The path report option @p name writes beside @p out: its value, or for
// auto the path the CLI derives (<out> with its extension replaced).
export function reportPath(name: string, value: unknown, out: string): string {
  const v = String(value ?? '').trim()
  return v === 'auto' && AUTO_SUFFIX[name] ? (out ? `${stripExt(out)}${AUTO_SUFFIX[name]}` : '') : v
}

// Each run writes its reports beside its own tags output. The configured
// report paths persist across runs, sessions (lastUsed) and presets, so
// without this step sample B would overwrite sample A's digest/recon/...
// files. Each configured output-file option is moved beside the new tags
// output and keeps its extension: /res/A.digest.tsv -> /d/B.digest.tsv.
// Keeping the configured folder is not enough: /runA/sample.mzML and
// /runB/sample.mzML would both write /res/sample.digest.tsv. Unset options
// stay unset, and auto (the path the CLI derives from -out) stays auto.
export function rebaseOutputs(values: Record<string, unknown>, tagsOut: string): Record<string, ParamValue> {
  const stem = tagsOut.endsWith('.tags.tsv') ? tagsOut.slice(0, -'.tags.tsv'.length) : stripExt(tagsOut)
  const o: Record<string, ParamValue> = {}
  for (const name of RENDERED) {
    if (PARAM_BY_NAME.get(name)?.type !== 'output-file') continue
    const cfg = String(values[name] || '')
    if (!cfg) continue
    if (cfg === 'auto' && AUTO_REPORTS.includes(name)) {
      o[name] = cfg
      continue
    }
    const ext = cfg.slice(stripExt(cfg).length) || (name === 'out_spectra' ? '.mzML' : '.tsv')
    o[name] = `${stem}.${outputKind(name)}${ext}`
  }
  return o
}
