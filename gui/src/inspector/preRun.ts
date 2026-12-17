// The checks before a run, read in one place for Setup's Run and History's
// Re-run (owner decision 20). Setup's inspector (useInspector) gathers its
// evidence as the form changes and Run waits for it; a Re-run gathers the
// same evidence once, when Re-run is chosen, on its recorded call, and runs
// the same checks on it (checks.ts preStartChecks, paramLayout invalidParams
// and conflicts, plan.ts noTagLimits). Nothing is taken from the run it
// repeats: the files and the install are read as they are now, and every
// red flag and warning is asked again.

import type { ParamValue } from '../ParamField'
import { conflicts, humanName, invalidParams, PARAM_BY_NAME, RENDERED, reportOn } from '../paramLayout'
import { capabilitiesOf, NO_CAPABILITIES, type CliCapabilities } from './capabilities'
import { decoyAffixes, placementDb, placementDbChecks, preStartChecks, shippedDataNeeds, type Level, type PreStart } from './checks'
import { parseProbe, type ProbeFasta, type ProbeReport } from './probe'
import { NO_TAG_LIMITS_TITLE, NO_TAG_LIMITS_WHY, noTagLimits } from '../setup/plan'
import { initialValues } from '../setup/useSession'
import { baseName } from '../digestReport'
import type { DataStatus, TaxonomyStatus } from '../types'

/// The input check of one spectra file: its report, or why it failed.
export interface Probed {
  report?: ProbeReport
  error?: string
}

const whyFailed = (r: { supported: boolean; ok: boolean; timed_out: boolean; code: number | null; reason: string | null }): string =>
  !r.supported
    ? (r.reason ?? 'not supported')
    : r.timed_out
      ? (r.reason ?? 'timed out')
      : `exit code ${r.code ?? '?'}${r.reason ? `: ${r.reason}` : ''}`

type ProbeRun = Awaited<ReturnType<typeof window.fastag.probeInput>>
/// The backend runs one input check of each kind at a time: a newer one (a
/// file chosen in Setup, a batch file's check) supersedes an older one, and
/// says so in these exact words (inspect.rs probe_input); a file whose name
/// says "superseded" is not mistaken for it (review round 2).
const superseded = (r: ProbeRun): boolean => !r.ok && r.code == null && (r.reason ?? '').trim() === 'superseded by a newer probe'

/// One input check, never rejecting. @p retry: a check superseded by a
/// newer one is asked again (up to 5 times, as a batch job's check is), so
/// a Re-run never runs on no answer; Setup's own probe is not (its newer
/// probe is the answer it waits for).
async function probeRun(input: string, fasta: string | null, retry: boolean): Promise<ProbeRun> {
  let r: ProbeRun | null = null
  for (let n = 0; n < (retry ? 5 : 1); n++) {
    if (n > 0) await new Promise((res) => setTimeout(res, 300))
    r = await window.fastag
      .probeInput(input, fasta)
      .catch((e: unknown): ProbeRun => ({ supported: true, ok: false, code: null, timed_out: false, stdout: '', reason: e instanceof Error ? e.message : String(e) }))
    if (!superseded(r)) break
  }
  return r!
}

/// The input check of @p input (-probe_input), never rejecting. With
/// @p retry, a check still superseded after its retries says so in
/// `superseded`.
export async function probeSpectra(input: string, retry = false): Promise<Probed & { superseded?: boolean }> {
  const r = await probeRun(input, null, retry)
  if (superseded(r)) return { error: whyFailed(r), superseded: true }
  return r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: whyFailed(r) }
}

/// The FASTA record of the input check of @p input with @p fasta; null when
/// the check gave none (its failure only leaves the FASTA unchecked);
/// undefined when, with @p retry, it was still superseded.
export async function probeFasta(input: string, fasta: string, retry = false): Promise<ProbeFasta | null | undefined> {
  const r = await probeRun(input, fasta, retry)
  if (superseded(r)) return retry ? undefined : null
  const rep = r.supported && r.ok ? parseProbe(r.stdout) : null
  return rep?.status === 'ok' ? (rep.fasta ?? null) : null
}

/// What files on disk are now (size and modification time), by path, to
/// tell that one changed between its check and its run; '' when not known.
export async function stampsOf(paths: string[]): Promise<Record<string, string>> {
  const out: Record<string, string> = Object.fromEntries(paths.map((p) => [p, '']))
  if (!paths.length || typeof window.fastag.pathStatus !== 'function') return out
  const st = await Promise.resolve()
    .then(() => window.fastag.pathStatus(paths))
    .catch(() => [])
  for (const x of st) out[x.path] = x.exists ? `${x.size ?? '?'}:${x.mtime ?? '?'}` : 'gone'
  return out
}

const FASTA_FORMATS = PARAM_BY_NAME.get('fasta')?.formats ?? ['fasta', 'fa', 'faa']
/// An absolute path that names a FASTA file by its extension (the manifest's
/// formats of -fasta), so a half-typed path is not probed.
export function probeableFasta(f: string): boolean {
  if (!(f.startsWith('/') || /^[A-Za-z]:[\\/]/.test(f) || f.startsWith('\\\\'))) return false
  const ext = /\.([A-Za-z0-9]+)(?:\.gz)?$/.exec(f)?.[1]?.toLowerCase()
  return !!ext && FASTA_FORMATS.includes(ext)
}

/// Whether the FASTA of @p values is read by the input check (a CLI with
/// -probe_input and -fasta, and a path that names a FASTA file).
export const wantsFasta = (caps: CliCapabilities | null, fasta: string): boolean =>
  !!caps?.probeInput && caps.options.includes('fasta') && probeableFasta(fasta)

/// The checks of the input @p input with @p values from what was read:
/// the CLI's capabilities (null: not known yet), the input check, its FASTA
/// record, the taxonomy index and the shipped data.
export function inputChecks(o: {
  input: string
  values: Record<string, ParamValue>
  caps: CliCapabilities | null
  probed: Probed | undefined
  fasta?: ProbeFasta | null
  taxonomy?: TaxonomyStatus
  data?: DataStatus
}): PreStart {
  const { input, values, caps, probed, taxonomy, data } = o
  if (!input) {
    // No file: only the checks of the settings.
    const s = preStartChecks({ input, values, supported: false, probe: null, taxonomy, data })
    return { ...s, notChecked: null }
  }
  const report = probed?.report
  return preStartChecks({
    input,
    values,
    // Not known yet: the probe is pending, never "not checked".
    supported: caps ? caps.probeInput : true,
    // The FASTA record comes from its own probe only.
    probe: report ? { ...report, fasta: o.fasta ?? undefined } : null,
    probeError: probed?.error ?? null,
    taxonomy,
    data
  })
}

/// The form's values for a run sent @p params (history.rs RunRecord.params,
/// what paramLayout sentValues gave): FASTag's defaults, with each rendered
/// parameter it was sent. An option it was not sent ran at the CLI's default.
export function valuesOfParams(params: Record<string, unknown>): Record<string, ParamValue> {
  const v: Record<string, ParamValue> = initialValues()
  for (const [name, x] of Object.entries(params)) {
    if (!RENDERED.includes(name)) continue
    if (typeof x === 'string' || typeof x === 'boolean') v[name] = x
    else if (typeof x === 'number') v[name] = String(x)
    else if (Array.isArray(x) && x.every((i) => typeof i === 'string')) v[name] = x as string[]
  }
  return v
}

/// What a run of the settings @p values is refused for before it starts,
/// as Setup holds Run (useSession blocked): a value the CLI would refuse,
/// or a combination it refuses before reading a spectrum (rc 6).
export function settingsRefusals(values: Record<string, unknown>, ctx: Parameters<typeof conflicts>[1]): string[] {
  const invalid = Object.entries(invalidParams(values)).map(([n, why]) => `${humanName(n)}: ${why}.`)
  return [...invalid, ...conflicts(values, ctx).map((c) => c.note)]
}

/// One question before a run: a red flag or a warning of the checks.
export interface RunAsk {
  level: Extract<Level, 'flag' | 'warn'>
  title: string
  detail: string
}

/// What the checks say before a run of a recorded call.
export interface PreRunVerdict {
  // Why it may not start, one sentence each (block checks and the settings
  // the CLI refuses).
  blocks: string[]
  // What Setup holds Run for until it is answered: red flags, and D-03,
  // which decision 20 names. Asked before it starts (Run anyway or Don't run).
  asks: RunAsk[]
  // The other warnings: Setup shows them and never asks, so they are shown
  // in the run question only when it is asked anyway.
  notes: RunAsk[]
  // The input check's report on the input (the run's snapshot, decision 18).
  report: ProbeReport | null
}

const text = (v: unknown): string => (typeof v === 'string' ? v.trim() : '')

/// The checks of Setup's Run on the call @p call ({in, out, params,
/// workflow}, history.rs rerun_params), on the files and the install as they
/// are now: the settings, the input check (with its FASTA), the taxonomy
/// index, the shipped data and D-03.
export async function preRunChecks(call: Record<string, unknown>): Promise<PreRunVerdict> {
  const input = text(call['in'])
  const params = (call['params'] ?? {}) as Record<string, unknown>
  // As the run sends them: the recorded params are what it was sent
  // (sentValues of tasks.ts runValues), so they are checked as they are,
  // never run through runValues again (that would hide a database report a
  // record still sends).
  const values = valuesOfParams(params)
  const taxdb = text(values['taxdb'])
  const fasta = text(values['fasta'])
  const [taxdbK, caps, taxonomy, data] = await Promise.all([
    Promise.resolve()
      .then(() => window.fastag.taxdbInfo(taxdb || undefined))
      .then((i) => (i ? i.k : null))
      .catch(() => null),
    Promise.resolve()
      .then(() => window.fastag.cliCapabilities())
      .then((c) => (c.ok ? capabilitiesOf(c.options) : NO_CAPABILITIES))
      .catch(() => NO_CAPABILITIES),
    reportOn(values, 'species')
      ? Promise.resolve()
          .then(() => window.fastag.taxonomyStatus(taxdb || undefined))
          .catch(() => undefined)
      : Promise.resolve(undefined),
    shippedDataNeeds(values).length > 0
      ? Promise.resolve()
          .then(() => window.fastag.dataStatus())
          .catch(() => undefined)
      : Promise.resolve(undefined)
  ])
  const refused = settingsRefusals(values, { taxdbK, input })
  // Superseded by a newer check (Setup's, a batch file's) even after its
  // retries: no verdict, so no run.
  const notChecked = (): never => {
    throw new NotStarted(`Not started: the input check of ${baseName(input)} was interrupted by another check. Re-run it again.`, false)
  }
  const probed = caps.probeInput && input ? await probeSpectra(input, true) : undefined
  if (probed?.superseded) notChecked()
  const fastaRecord = probed?.report && wantsFasta(caps, fasta) ? await probeFasta(input, fasta, true) : undefined
  if (probed?.report && wantsFasta(caps, fasta) && fastaRecord === undefined) notChecked()
  const pre = inputChecks({ input, values, caps, probed, fasta: fastaRecord, taxonomy, data })
  // The database tags are placed on (useInspector does the same).
  const db = placementDb(values)
  const st = db && typeof window.fastag.fastaStats === 'function'
    ? await Promise.resolve()
        .then(() => window.fastag.fastaStats(db, decoyAffixes(values)))
        .catch(() => null)
    : null
  if (st) pre.checks.push(...placementDbChecks(values, db, st))
  const blocks = [...refused, ...pre.checks.filter((c) => c.level === 'block').map((c) => `${c.title}.`)]
  const of = (level: 'flag' | 'warn'): RunAsk[] => pre.checks.filter((c) => c.level === level).map((c) => ({ level, title: c.title, detail: c.detail }))
  const asks = of('flag')
  // D-03: no E-value cutoff and no tag limit, which Setup shows above Run.
  if (noTagLimits(values)) asks.push({ level: 'warn', title: NO_TAG_LIMITS_TITLE, detail: NO_TAG_LIMITS_WHY })
  const report = probed?.report && probed.report.status === 'ok' ? probed.report : null
  return { blocks, asks, notes: of('warn'), report }
}

/// A run that was not started, with its reason in one line. @p inSetup: the
/// run's settings, opened in Setup, show the check to fix (History offers
/// to open them).
export class NotStarted extends Error {
  readonly inSetup: boolean
  constructor(message: string, inSetup: boolean) {
    super(message)
    this.name = 'NotStarted'
    this.inSetup = inSetup
  }
}
