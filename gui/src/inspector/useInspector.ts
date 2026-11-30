// The inspector's state (GUI-DESIGN 5 inspectorStore, P2b): what the CLI
// can do (--helphelp), the probe of each input, and which red flags the user
// chose to run anyway. The checks themselves are pure (checks.ts).
//
// The spectra file is probed on its own, keyed by the input alone: typing a
// FASTA path never re-probes it. The FASTA is a second, optional probe
// (-probe_input <input> -fasta <file>, as the contract has it) that only adds
// its fasta record; it waits until the field has stopped changing and names
// a FASTA file, and its failure only leaves the FASTA unchecked.

import { useCallback, useEffect, useMemo, useState } from 'react'
import type { ParamValue } from '../ParamField'
import { PARAM_BY_NAME } from '../paramLayout'
import { capabilitiesOf, NO_CAPABILITIES, type CliCapabilities } from './capabilities'
import { preStartChecks, shippedDataNeeds, type Check, type PreStart } from './checks'
import { parseProbe, type ProbeFasta, type ProbeReport } from './probe'
import type { DataStatus, TaxonomyStatus } from '../types'

interface Probed {
  report?: ProbeReport
  error?: string
  // The run shown: its input is not the file the run read (another identity,
  // or modified after the run started), so a probe now would not describe
  // it (it is not probed, or its answer is dropped).
  changed?: true
  // The run shown: its input is no longer there.
  gone?: true
  // The run shown: the identity of its input could not be read, so nothing
  // says it is the file the run read.
  unchecked?: true
}

/// What the inspector knows of the probe of a path.
export type ProbeState = 'none' | 'pending' | 'ok' | 'failed' | 'changed' | 'gone' | 'unchecked'

/// A path the CLI's probe reads (InputProbe.cpp: .mzML, .mzpeak, .mgf); any
/// other (.raw, .d) is not probed for the run shown.
export const probeable = (path: string): boolean => /\.(mzml|mzpeak|mgf)[\\/]?$/i.test(path.trim())
const SUPERSEDED = /superseded by a newer probe/
/// A probe cut by another one is asked again this often, this much later.
export const PROBE_RETRIES = 3
const PROBE_RETRY_MS = 400

export interface Inspector {
  caps: CliCapabilities | null
  pre: PreStart
  // Checks that keep Run disabled.
  blocks: Check[]
  // Red flags not yet answered with "Run anyway" (or fixed).
  unanswered: Check[]
  // The CLI's capabilities or the probe of the input are not known yet: Run
  // waits for them (a probe error or timeout releases it as "not checked").
  checking: boolean
  // Run waits: still checking, a block, or a red flag not answered.
  held: boolean
  isAnswered(id: string): boolean
  runAnyway(id: string): void
  // Take a "Run anyway" back.
  undoRunAnyway(id: string): void
  // Probe the input again (it may have changed on disk).
  recheck(): void
  // The engine says it reads Alkylation proteome auto as the shipped human
  // proteome (DataStatus.autoDbFree false). False while unknown, and for an
  // engine that does not say (no -data_paths).
  legacyAuto: boolean
  // The probe of the run shown (its input), null while it is not known, the
  // probe failed or the file changed since the run.
  shownReport: ProbeReport | null
  // Where the probe of the run shown stands (pending while it waits for the
  // form's own probe, which the backend would otherwise cancel).
  shownProbe: ProbeState
}

/// How long the FASTA field must stay unchanged before it is probed.
export const FASTA_PROBE_DELAY_MS = 700

const FASTA_FORMATS = PARAM_BY_NAME.get('fasta')?.formats ?? ['fasta', 'fa', 'faa']
/// An absolute path that names a FASTA file by its extension (the manifest's
/// formats of -fasta), so a half-typed path is not probed.
export function probeableFasta(f: string): boolean {
  if (!(f.startsWith('/') || /^[A-Za-z]:[\\/]/.test(f) || f.startsWith('\\\\'))) return false
  const ext = /\.([A-Za-z0-9]+)(?:\.gz)?$/.exec(f)?.[1]?.toLowerCase()
  return !!ext && FASTA_FORMATS.includes(ext)
}

const whyFailed = (r: { supported: boolean; ok: boolean; timed_out: boolean; code: number | null; reason: string | null }): string =>
  !r.supported
    ? (r.reason ?? 'not supported')
    : r.timed_out
      ? (r.reason ?? 'timed out')
      : `exit code ${r.code ?? '?'}${r.reason ? `: ${r.reason}` : ''}`

const fastaKey = (input: string, fasta: string): string => `${input}\u0000${fasta}`

/// @p shown: the input of the run whose results are shown, probed too when
/// it is not the form's (the Run QC page says its spectrum types, #172);
/// @p shownSince: when that run started (ms), so a file modified since is
/// not described by a probe of what it holds now; @p shownIdentity: the
/// input as the run started on it (RunRecord.inputIdentity), which the file
/// must still be (a copy moved over the path is another file, whatever its
/// mtime). Without one (older records) the mtime decides.
export function useInspector(o: {
  input: string
  values: Record<string, ParamValue>
  binOk: boolean
  shown?: string
  shownSince?: number
  shownIdentity?: string | null
  /// Changes each time a run is shown (the same one again too): a re-check.
  shownNonce?: number
}): Inspector {
  const { input, values, binOk } = o
  const shown = o.shown && probeable(o.shown) ? o.shown : ''
  const shownSince = o.shownSince
  const shownIdentity = o.shownIdentity ?? null
  const fasta = typeof values['fasta'] === 'string' ? values['fasta'].trim() : ''
  const [caps, setCaps] = useState<CliCapabilities | null>(null)
  // input -> its probe.
  const [probes, setProbes] = useState<Record<string, Probed>>({})
  // input + FASTA -> the FASTA record (null: the FASTA probe gave none).
  const [fastas, setFastas] = useState<Record<string, ProbeFasta | null>>({})
  // `${input} ${check id}` of the red flags answered with Run anyway.
  const [answered, setAnswered] = useState<Set<string>>(() => new Set())
  const [generation, setGeneration] = useState(0)
  // Where a -species run finds the taxonomy index; undefined while unknown.
  const [taxonomy, setTaxonomy] = useState<TaxonomyStatus | undefined>(undefined)
  const speciesOn = values['species'] === true
  const taxdbField = typeof values['taxdb'] === 'string' ? values['taxdb'].trim() : ''
  // The taxonomy: whenever the species report is on, its -taxdb field
  // changes, Check again is pressed, or the window gets the focus back (the
  // index may just have been unpacked).
  const [focusCount, setFocusCount] = useState(0)
  useEffect(() => {
    const onFocus = (): void => setFocusCount((n) => n + 1)
    window.addEventListener('focus', onFocus)
    return () => window.removeEventListener('focus', onFocus)
  }, [])
  useEffect(() => {
    if (!binOk || !speciesOn) return
    let live = true
    window.fastag
      .taxonomyStatus(taxdbField || undefined)
      .then((t) => live && setTaxonomy(t))
      .catch(() => live && setTaxonomy(undefined))
    return () => {
      live = false
    }
  }, [binOk, speciesOn, taxdbField, generation, focusCount])
  // The shipped digest data and proteomes: whenever an output that needs
  // them is on, at the same moments as the taxonomy.
  const [data, setData] = useState<DataStatus | undefined>(undefined)
  // As an engine from before 1.16 would need it (auto read as human): the
  // status says which engine it is, so it is asked for whenever it may matter.
  const needsData = shippedDataNeeds(values, { autoDbFree: false }).length > 0
  useEffect(() => {
    if (!binOk || !needsData) return
    let live = true
    // A bridge without data_status leaves the data unknown (no check).
    Promise.resolve()
      .then(() => window.fastag.dataStatus())
      .then((d) => live && setData(d))
      .catch(() => live && setData(undefined))
    return () => {
      live = false
    }
  }, [binOk, needsData, generation, focusCount])

  useEffect(() => {
    if (!binOk) return
    let live = true
    window.fastag
      .cliCapabilities()
      .then((c) => live && setCaps(c.ok ? capabilitiesOf(c.options) : NO_CAPABILITIES))
      .catch(() => live && setCaps(NO_CAPABILITIES))
    return () => {
      live = false
    }
  }, [binOk])

  // The spectra file: once per input (and per "Check again"). The backend
  // runs one spectra probe at a time and kills the older (inspect.rs
  // PROBE_GEN); one cut by another caller (the run shown, a batch check)
  // while it was still wanted is asked again, at most PROBE_RETRIES times.
  const [formInFlight, setFormInFlight] = useState('')
  // Retries are counted per input and Check again (a new one starts at 0
  // without re-running the probe).
  const formKey = `${input}\u0000${generation}`
  const [formRetry, setFormRetry] = useState<{ key: string; n: number }>({ key: '', n: 0 })
  const formRetries = formRetry.key === formKey ? formRetry.n : 0
  useEffect(() => {
    if (!input || !caps?.probeInput) return
    let live = true
    setFormInFlight(input)
    const settle = (p: Probed): void => {
      if (!live) return
      setProbes((m) => ({ ...m, [input]: p }))
      setFormInFlight((f) => (f === input ? '' : f))
    }
    window.fastag
      .probeInput(input, null)
      .then((r) => {
        if (!live) return
        if (!r.ok && SUPERSEDED.test(r.reason ?? '') && formRetries < PROBE_RETRIES) {
          setTimeout(() => live && setFormRetry({ key: formKey, n: formRetries + 1 }), PROBE_RETRY_MS)
          return
        }
        settle(r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: whyFailed(r) })
      })
      .catch((e: unknown) => settle({ error: e instanceof Error ? e.message : String(e) }))
    return () => {
      live = false
      setFormInFlight((f) => (f === input ? '' : f))
    }
    // generation: Check again.
  }, [input, caps?.probeInput, generation, formRetries])

  // The input of the run shown (a run reopened from History, a batch job,
  // the last run), in a cache of its own keyed by path and the run's start:
  // a probe answers what the file holds now, so when the file was modified
  // after the run started it is not probed (changed). The form's probe
  // stands in only for the run just made of the form's input in this
  // session (no start known). It waits while the form's own probe is on
  // its way, and one that was cut is asked again (bounded, delayed: the
  // batch checks retry too).
  const shownKey = shown ? `${shown}\u0000${shownSince ?? ''}\u0000${shownIdentity ?? ''}` : ''
  const useForm = !!shown && shown === input && shownSince == null && shownIdentity == null
  // visit: when it was last checked; known: the probe's answer for the
  // recorded identity, kept while the file is another one (a restored file
  // needs no second probe).
  const [shownProbes, setShownProbes] = useState<Record<string, Probed & { visit?: number; known?: ProbeReport }>>({})
  const [shownRetry, setShownRetry] = useState<{ key: string; n: number }>({ key: '', n: 0 })
  // Each time the run is shown again, and when the window gets the focus
  // back, the file is checked again (a cached answer may be about a file
  // replaced since, or a restored one may count again).
  const [shownVisit, setShownVisit] = useState(0)
  useEffect(() => {
    if (shownKey) setShownVisit((v) => v + 1)
  }, [shownKey, focusCount, o.shownNonce])
  const shownCached = shownKey ? shownProbes[shownKey] : undefined
  const shownFresh = !!shownCached && shownCached.visit === shownVisit
  const formBusy = !!formInFlight || (!!input && !!caps?.probeInput && !(input in probes))
  const retries = shownRetry.key === shownKey ? shownRetry.n : 0
  useEffect(() => {
    if (!shownKey || useForm || shownFresh || !caps?.probeInput || formBusy) return
    let live = true
    const visit = shownVisit
    const known = shownCached?.report ?? shownCached?.known
    const settle = (p: Probed): void => {
      if (live) setShownProbes((m) => ({ ...m, [shownKey]: { ...p, visit, known: p.report ?? known } }))
    }
    // Is the file at the path still the one the run read? By its identity
    // when the record has one; a failed check is no evidence (unchecked).
    // Else (older records) by its mtime against the run's start; else it is
    // taken as it is.
    const still = async (): Promise<'same' | 'changed' | 'gone' | 'unchecked'> => {
      if (shownIdentity != null) {
        // The run could not read it as it started (fasta.rs UNAVAILABLE).
        if (shownIdentity === 'unavailable' || typeof window.fastag.inputIdentity !== 'function') return 'unchecked'
        const now = await window.fastag.inputIdentity(shown).catch(() => undefined)
        if (!now) return 'unchecked'
        if (now.token == null) return now.missing ? 'gone' : 'unchecked'
        return now.token === shownIdentity ? 'same' : 'changed'
      }
      if (shownSince != null && typeof window.fastag.pathStatus === 'function') {
        const st = await window.fastag.pathStatus([shown]).catch(() => null)
        const mtime = st?.[0]?.mtime
        if (mtime != null && mtime > shownSince) return 'changed'
      }
      return 'same'
    }
    const notSame = (v: 'changed' | 'gone' | 'unchecked'): Probed => (v === 'gone' ? { gone: true } : v === 'changed' ? { changed: true } : { unchecked: true })
    void (async () => {
      const before = await still()
      if (!live) return
      if (before !== 'same') return settle(notSame(before))
      // The same file as when it was last probed: that answer stands.
      if (known) return settle({ report: known })
      try {
        const r = await window.fastag.probeInput(shown, null)
        if (!live) return
        if (!r.ok && SUPERSEDED.test(r.reason ?? '') && retries < PROBE_RETRIES) {
          setTimeout(() => live && setShownRetry({ key: shownKey, n: retries + 1 }), PROBE_RETRY_MS)
          return
        }
        // Replaced while it was read: its answer is not the run's input.
        const after = r.supported && r.ok ? await still() : 'same'
        if (!live) return
        if (after !== 'same') return settle(notSame(after))
        settle(r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: whyFailed(r) })
      } catch (e: unknown) {
        settle({ error: e instanceof Error ? e.message : String(e) })
      }
    })()
    return () => {
      live = false
    }
    // shownCached: read for its report only (shownFresh decides a re-run).
  }, [shownKey, useForm, shownFresh, shownVisit, caps?.probeInput, formBusy, retries])
  const shownEntry: Probed | undefined = !shown ? undefined : useForm ? probes[input] : shownProbes[shownKey]

  // The FASTA: debounced, and only a path that names a FASTA file.
  const fk = fastaKey(input, fasta)
  const wantFasta = !!input && !!caps?.probeInput && caps?.options.includes('fasta') === true && probeableFasta(fasta)
  useEffect(() => {
    if (!wantFasta) return
    let live = true
    const t = setTimeout(() => {
      window.fastag
        .probeInput(input, fasta)
        .then((r) => {
          if (!live) return
          const rep = r.supported && r.ok ? parseProbe(r.stdout) : null
          setFastas((m) => ({ ...m, [fk]: rep?.status === 'ok' ? (rep.fasta ?? null) : null }))
        })
        .catch(() => live && setFastas((m) => ({ ...m, [fk]: null })))
    }, FASTA_PROBE_DELAY_MS)
    return () => {
      live = false
      clearTimeout(t)
    }
  }, [fk, wantFasta, generation])

  const probed = probes[input]
  const fastaRecord = wantFasta ? fastas[fk] : undefined
  const pre = useMemo<PreStart>(() => {
    if (!input) {
      // No file: only the checks of the settings.
      const s = preStartChecks({ input, values, supported: false, options: caps?.options.length ? caps.options : null, probe: null, taxonomy, data })
      return { ...s, notChecked: null }
    }
    const report = probed?.report
    return preStartChecks({
      input,
      values,
      // Not known yet: the probe is pending, never "not checked".
      supported: caps ? caps.probeInput : true,
      options: caps?.options.length ? caps.options : null,
      // The FASTA record comes from its own probe only.
      probe: report ? { ...report, fasta: fastaRecord ?? undefined } : null,
      probeError: probed?.error ?? null,
      taxonomy,
      data
    })
  }, [input, values, caps, probed, fastaRecord, taxonomy, data])

  const isAnswered = useCallback((id: string) => answered.has(`${input} ${id}`), [answered, input])
  const blocks = pre.checks.filter((c) => c.level === 'block')
  const unanswered = pre.checks.filter((c) => c.level === 'flag' && !answered.has(`${input} ${c.id}`))
  const checking = !!input && binOk && pre.pending
  return {
    caps,
    pre,
    legacyAuto: data?.autoDbFree === false,
    shownReport: shownEntry?.report?.status === 'ok' ? shownEntry.report : null,
    shownProbe: !shown
      ? 'none'
      : !shownEntry
        ? caps?.probeInput !== false && (caps === null ? binOk : caps.probeInput)
          ? 'pending'
          : 'none'
        : shownEntry.changed
          ? 'changed'
          : shownEntry.gone
            ? 'gone'
            : shownEntry.unchecked
              ? 'unchecked'
            : shownEntry.report?.status === 'ok'
            ? 'ok'
            : 'failed',
    blocks,
    unanswered,
    checking,
    held: checking || blocks.length > 0 || unanswered.length > 0,
    isAnswered,
    runAnyway: (id) => setAnswered((s) => new Set(s).add(`${input} ${id}`)),
    undoRunAnyway: (id) =>
      setAnswered((s) => {
        const n = new Set(s)
        n.delete(`${input} ${id}`)
        return n
      }),
    recheck: () => {
      setProbes((m) => {
        const n = { ...m }
        delete n[input]
        return n
      })
      setFastas((m) => {
        const n = { ...m }
        delete n[fk]
        return n
      })
      setGeneration((g) => g + 1)
    }
  }
}
