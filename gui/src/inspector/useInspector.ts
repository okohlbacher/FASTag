// The inspector's state (GUI-DESIGN 5 inspectorStore, P2b): what the CLI
// can do (--helphelp), the probe of each input, and which red flags the user
// chose to run anyway. The checks themselves are pure (checks.ts).
//
// The spectra file is probed on its own, keyed by the input alone: typing a
// FASTA path never re-probes it. The FASTA is a second, optional probe
// (-probe_input <input> -fasta <file>, as the contract has it) that only adds
// its fasta record; it waits until the field has stopped changing and names
// a FASTA file, and its failure only leaves the FASTA unchecked.

import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { ParamValue } from '../ParamField'
import { capabilitiesOf, NO_CAPABILITIES, type CliCapabilities } from './capabilities'
import { decoyAffixes, placementDb, placementDbChecks, shippedDataNeeds, type Check, type PreStart } from './checks'
import type { ProbeFasta, ProbeReport } from './probe'
import { inputChecks, probeFasta, probeSpectra, wantsFasta, type Probed } from './preRun'
import type { DataStatus, FastaStats, TaxonomyStatus } from '../types'
import { reportOn } from '../paramLayout'

export { probeableFasta } from './preRun'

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
  // The probe of @p path when it is the form's input and answered (the
  // snapshot a run keeps, #172); null otherwise.
  reportOf(path: string): ProbeReport | null
}

/// How long the FASTA field must stay unchanged before it is probed.
export const FASTA_PROBE_DELAY_MS = 700

const fastaKey = (input: string, fasta: string): string => `${input}\u0000${fasta}`

export function useInspector(o: { input: string; values: Record<string, ParamValue>; binOk: boolean }): Inspector {
  const { input, values, binOk } = o
  const fasta = typeof values['fasta'] === 'string' ? values['fasta'].trim() : ''
  const [caps, setCaps] = useState<CliCapabilities | null>(null)
  // input -> its probe.
  const [probes, setProbes] = useState<Record<string, Probed>>({})
  // input + FASTA -> the FASTA record (null: the FASTA probe gave none).
  const [fastas, setFastas] = useState<Record<string, ProbeFasta | null>>({})
  // `${input} ${check id}` of the red flags answered with Run anyway.
  const [answered, setAnswered] = useState<Set<string>>(() => new Set())
  const [generation, setGeneration] = useState(0)
  // Where a species run finds the taxonomy index; undefined while unknown.
  const [taxonomy, setTaxonomy] = useState<TaxonomyStatus | undefined>(undefined)
  const speciesOn = reportOn(values, 'species')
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
  const needsData = shippedDataNeeds(values).length > 0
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

  // The spectra file: once per input (and per "Check again"). While a probe
  // of it is on its way (a file chosen again, Check again) its earlier
  // answer is no snapshot for a run (inFlight, reportOf; #172).
  const inFlight = useRef<string | null>(null)
  // The answers at once, with inFlight: a run that starts before React
  // renders a fresh answer reads that answer, not the earlier one (review).
  const probesNow = useRef(probes)
  probesNow.current = probes
  useEffect(() => {
    if (!input || !caps?.probeInput) return
    let live = true
    inFlight.current = input
    const settle = (p: Probed): void => {
      if (!live) return
      probesNow.current = { ...probesNow.current, [input]: p }
      if (inFlight.current === input) inFlight.current = null
      setProbes((m) => ({ ...m, [input]: p }))
    }
    void probeSpectra(input).then(settle)
    return () => {
      live = false
      if (inFlight.current === input) inFlight.current = null
    }
    // generation: Check again.
  }, [input, caps?.probeInput, generation])

  // The FASTA: debounced, and only a path that names a FASTA file.
  const fk = fastaKey(input, fasta)
  const wantFasta = !!input && wantsFasta(caps, fasta)
  useEffect(() => {
    if (!wantFasta) return
    let live = true
    const t = setTimeout(() => {
      void probeFasta(input, fasta).then((rec) => live && setFastas((m) => ({ ...m, [fk]: rec ?? null })))
    }, FASTA_PROBE_DELAY_MS)
    return () => {
      live = false
      clearTimeout(t)
    }
  }, [fk, wantFasta, generation])

  // The database tags are placed on (D. Tabb, 2026-12-16): its decoys and
  // size, counted by the app (fasta_stats.rs), debounced as the FASTA probe;
  // a file it cannot read gives no check.
  const db = placementDb(values)
  const dbKey = db ? `${db}\u0000${decoyAffixes(values).join('\u0000')}` : ''
  const [dbStats, setDbStats] = useState<Record<string, FastaStats | null>>({})
  useEffect(() => {
    if (!dbKey || typeof window.fastag.fastaStats !== 'function') return
    let live = true
    const [path, ...affixes] = dbKey.split('\u0000')
    const t = setTimeout(() => {
      window.fastag.fastaStats(path, affixes).then(
        (st) => live && setDbStats((m) => ({ ...m, [dbKey]: st })),
        () => live && setDbStats((m) => ({ ...m, [dbKey]: null }))
      )
    }, FASTA_PROBE_DELAY_MS)
    return () => {
      live = false
      clearTimeout(t)
    }
  }, [dbKey, generation])
  const stats = dbKey ? dbStats[dbKey] : null

  const probed = probes[input]
  const fastaRecord = wantFasta ? fastas[fk] : undefined
  // The same checks a History Re-run runs (preRun.ts, decision 20).
  const pre = useMemo<PreStart>(() => {
    const base = inputChecks({ input, values, caps, probed, fasta: fastaRecord, taxonomy, data })
    return stats ? { ...base, checks: [...base.checks, ...placementDbChecks(values, db, stats)] } : base
  }, [input, values, caps, probed, fastaRecord, taxonomy, data, stats, db])

  const isAnswered = useCallback((id: string) => answered.has(`${input} ${id}`), [answered, input])
  const blocks = pre.checks.filter((c) => c.level === 'block')
  const unanswered = pre.checks.filter((c) => c.level === 'flag' && !answered.has(`${input} ${c.id}`))
  const checking = !!input && binOk && pre.pending
  return {
    caps,
    pre,
    reportOf: (path) => {
      if (!path || path !== input || inFlight.current === path) return null
      const r = probesNow.current[path]?.report
      return r && r.status === 'ok' ? r : null
    },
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
