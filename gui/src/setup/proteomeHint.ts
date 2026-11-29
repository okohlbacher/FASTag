// The line under Shipped proteome (Mass-shift survey, step 2): which of the
// shipped proteomes fits, from a species report of the same file when there
// is one (feedback 422372a2). Pure: the form passes the report the run state
// holds and whether it belongs to the file in Inputs.

import type { SpeciesReport } from '../types'
import { choiceText } from '../paramLayout'

/// The NCBI taxa of the shipped proteomes (data/alkylation/proteomes.tsv),
/// with the strains a species report may name.
export const SHIPPED_TAXA: Readonly<Record<number, string>> = {
  9606: 'human',
  10090: 'mouse',
  4932: 'yeast',
  559292: 'yeast',
  562: 'ecoli',
  83333: 'ecoli'
}

/// The genera of those taxa: the Species workflow reports at rank genus by
/// default (database-3), and each of these genera has one shipped proteome.
export const SHIPPED_GENERA: Readonly<Record<number, string>> = {
  9605: 'human',
  10088: 'mouse',
  4930: 'yeast',
  561: 'ecoli'
}

/// The default line, when no species report of this file is open.
export const PROTEOME_HELP = "The organism's shipped proteome, when you have no FASTA of your own. Not sure of the organism? Species names it, with no database."

/// The shipped proteome a species report of the file points to: its first
/// taxon at rank species (the CLI's order), unless the call says it is not
/// there; a report at rank genus (the Species workflow's default) gives its
/// first genus. null when the report has neither.
export function topSpecies(sp: SpeciesReport | null): { name: string; proteome: string | null; present: boolean } | null {
  const live = (sp?.taxa ?? []).filter((t) => t.call !== 'not_detected')
  // A taxon called present before one only ranked above it (the CLI orders
  // by counts, not by its call: review round 7).
  const first = (rank: string) => live.find((t) => t.rank === rank && t.call === 'present') ?? live.find((t) => t.rank === rank)
  const top = first('species')
  if (top) return { name: top.name, proteome: SHIPPED_TAXA[top.taxid] ?? null, present: top.call === 'present' }
  const genus = first('genus')
  return genus ? { name: genus.name, proteome: SHIPPED_GENERA[genus.taxid] ?? null, present: genus.call === 'present' } : null
}

/// What the species run says about itself, beside its report: the spectra
/// with taxon evidence (its Species line; null when not known here, a run
/// opened from History), the CLI's evidence cutoff
/// (-species_call_min_units), and whether its MS2 were tagged at a Da
/// tolerance (ion trap), where species calls are unreliable.
export interface SpeciesContext {
  spectra: number | null
  /// spectra is the MS2 count, an upper bound (no Species line: review round 8).
  atMost?: boolean
  min: number
  ionTrap?: boolean
}

/// The proteome Setup may suggest from @p sp (C2 of the 1.16.5 UI test,
/// with F2's rule): only a taxon the CLI's decoy call names present, with
/// enough evidence and no ion-trap caveat; never a ranking.
export function suggestedProteome(sp: SpeciesReport | null, ctx?: SpeciesContext): string | null {
  const top = topSpecies(sp)
  if (!top?.proteome || !top.present) return null
  if (ctx && (ctx.ionTrap || ctx.spectra == null || ctx.spectra < ctx.min)) return null
  return top.proteome
}

/// The line under Shipped proteome: @p sp is a species report of the file
/// in Inputs (null when there is none), @p chosen the proteome chosen now,
/// @p ctx what the run says about itself (SpeciesContext). A ranking
/// names its first taxon and suggests nothing; a present call suggests its
/// proteome (C2 of the 1.16.5 UI test).
export function proteomeHint(sp: SpeciesReport | null, chosen: string, ctx?: SpeciesContext): string {
  const top = topSpecies(sp)
  // A report with no evidence at all says so too (review round 6).
  if (!sp) return PROTEOME_HELP
  if (ctx?.ionTrap) return `Species calls are unreliable on ion-trap spectra at Da tolerances: no shipped proteome is suggested. ${PROTEOME_HELP}`
  if (ctx && ctx.spectra != null && ctx.spectra < ctx.min)
    return `Species detection found too little evidence in this file (${ctx.atMost ? 'at most ' : ''}${ctx.spectra.toLocaleString('en-US')} spectra, fewer than ${ctx.min.toLocaleString('en-US')}) to name the organism. ${PROTEOME_HELP}`
  if (!top) return PROTEOME_HELP
  if (!top.present) return `Species detection ranks ${top.name} first in this file; a ranking is no detection, so no shipped proteome is suggested.`
  const said = `Species detection calls ${top.name} present in this file`
  if (ctx && ctx.spectra == null) return `${said}; its evidence is not known here, so no shipped proteome is suggested.`
  if (!top.proteome) return `${said}; no shipped proteome fits: give its FASTA as Protein database.`
  if (chosen === top.proteome) return `${said}.`
  return `${said}: choose ${choiceText('recon_proteome', top.proteome)}.`
}
