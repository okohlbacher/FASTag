// The one species rule of the app (owner decision 1, 2026-11-29): Results
// (the Overview, the Species tab) import it, and Setup's shipped-proteome
// hint (setup/proteomeHint.ts) import it, so they cannot disagree.
//
// - Display only: below the CLI species call's own cutoff (species_call_min_units,
//   200 spectra with taxon evidence) a ranking reads "too little evidence".
// - No search database or proteome is ever suggested from a ranking: only from
//   the one taxon the decoy species call called present (several present is
//   a ranking among them), with enough evidence, at a ppm tolerance, with the
//   run's log at hand (its tolerance known).
// - The ion-trap caveat applies when any MS2 was tagged at a tolerance in Da.
// Pure, for vitest.

import { PARAM_BY_NAME } from '../paramLayout'
import type { SpeciesReport } from '../types'
import { speciesCall, tiedLeaders } from './calls'

/// The CLI species call's evidence cutoff: fewer spectra with taxon evidence
/// than -species_call_min_units (default 200) make its decoy call a run-level
/// no call (few_spectra).
export const SPECIES_MIN_SPECTRA = Number(PARAM_BY_NAME.get('species_call_min_units')?.default ?? 200)

/// The cutoff of a run sent @p params: its species_call_min_units, else the CLI's default.
export function speciesMinSpectra(params: Record<string, unknown> | null | undefined): number {
  const v = Number(String(params?.['species_call_min_units'] ?? '').trim() || NaN)
  return Number.isFinite(v) && v >= 0 ? v : SPECIES_MIN_SPECTRA
}

/// A ranking over too little evidence: the spectra with taxon evidence (the
/// log's "Species: N spectra contributed taxon evidence") and the cutoff;
/// null when the evidence reaches it. Without that line, @p ms2 (the MS2
/// spectra read for tags, an upper bound on those with taxon evidence)
/// decides when it is below the cutoff (atMost); else nothing is known.
export function speciesLowEvidence(
  evidence: number | null | undefined,
  params: Record<string, unknown> | null | undefined,
  ms2?: number | null
): { spectra: number; min: number; atMost?: true } | null {
  const min = speciesMinSpectra(params)
  if (evidence != null) return evidence < min ? { spectra: evidence, min } : null
  return ms2 != null && ms2 < min ? { spectra: ms2, min, atMost: true } : null
}

/// The report's own word on its evidence: its decoy call made no call for
/// the whole run for too few spectra with taxon evidence (every row
/// no_call, few_spectra). Known without the log.
export function reportLowEvidence(report: SpeciesReport | null, rank = 'genus'): boolean {
  const c = speciesCall(report, rank)
  return c.state === 'called' && c.runNoCall === 'few_spectra'
}

/// What the species results rest on, as a run tells it.
export interface SpeciesFacts {
  report: SpeciesReport | null
  /// The rank shown (genus by default).
  rank?: string
  /// The log's spectra with taxon evidence, and the MS2 spectra read (null: no log).
  evidence: number | null
  ms2: number | null
  params: Record<string, unknown> | null | undefined
  /// Some MS2 were tagged at a tolerance in Da (the run's unit, or ion-trap
  /// MS2 under Tolerance by analyser).
  da: boolean
  /// The run's fragment tolerance is known (its parameters or reports);
  /// unknown, a tolerance in Da cannot be ruled out.
  tolKnown: boolean
}

/// The organism a search may use, or null: only the one taxon the decoy
/// call called present, never the top of a ranking (of all taxa, or of
/// several present ones), never under a caveat.
export function suggestedOrganism(f: SpeciesFacts): string | null {
  const c = speciesCall(f.report, f.rank ?? 'genus')
  if (c.state !== 'called' || c.present.length !== 1) return null
  if (f.da || !f.tolKnown) return null
  if (f.evidence == null && f.ms2 == null) return null
  if (speciesLowEvidence(f.evidence, f.params, f.ms2)) return null
  return c.present[0].name
}

/// Why no organism is suggested, in words (for the suggestion's note).
export function noOrganismReason(f: SpeciesFacts): string {
  const c = speciesCall(f.report, f.rank ?? 'genus')
  const low = speciesLowEvidence(f.evidence, f.params, f.ms2)
  if (!low && reportLowEvidence(f.report, f.rank ?? 'genus')) return 'too little species evidence (the species call made no call for the whole run: too few spectra with taxon evidence)'
  if (low) return `too little species evidence (${low.atMost ? 'at most ' : ''}${low.spectra.toLocaleString('en-US')} spectra, fewer than ${low.min.toLocaleString('en-US')})`
  if (f.da) return 'species calls are unreliable when MS2 are tagged at a tolerance in Da'
  if (c.state === 'ranked') return 'a ranking is not a detection: no search database is suggested from it'
  if (!f.tolKnown) return 'the fragment tolerance of the run is not known, so a tolerance in Da cannot be ruled out'
  if (f.evidence == null && f.ms2 == null) return 'the run\'s log is not at hand, so its species evidence and tolerance are not known'
  if (c.state === 'called' && c.present.length > 1)
    return `${tiedLeaders(c.present).length > 1 ? 'several taxa tied at the top' : 'several taxa were called present'} (${c.present.map((t) => t.name).join(', ')}): no single organism to search`
  return 'no taxon was called present'
}
