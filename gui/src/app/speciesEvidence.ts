// The species display rule (owner decision 1, 2026-11-29): one rule for how
// a species ranking is shown, the CLI species call's own evidence cutoff
// (-species_call_min_units, 200 by default). Below it a ranking reads "too
// little evidence"; no search database is ever suggested from a ranking.
// Setup (setup/proteomeHint.ts) and Results import this one module. Same
// names and behaviour as F2's results/overview.ts speciesMinSpectra and
// speciesLowEvidence, which move here when the branches meet.

import { PARAM_BY_NAME } from '../paramLayout'

/// The CLI's species evidence cutoff (-species_call_min_units' default).
export const SPECIES_MIN_SPECTRA = Number(PARAM_BY_NAME.get('species_call_min_units')?.default ?? 200)

/// The species evidence cutoff of a run sent @p params: its
/// species_call_min_units, else the CLI's default.
export function speciesMinSpectra(params: Record<string, unknown> | null | undefined): number {
  const v = Number(String(params?.['species_call_min_units'] ?? '').trim() || NaN)
  return Number.isFinite(v) && v >= 0 ? v : SPECIES_MIN_SPECTRA
}

/// A ranking over too little evidence: the spectra with taxon evidence (the
/// log's Species line) and the cutoff; null when the evidence reaches it.
/// Without that line, @p ms2 (the MS2 spectra tagged, an upper bound)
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
