// The fixed modifications field (m15 of the 1.16.5 UI test): a free list of
// OpenMS (Unimod) names, one per line, "Name (Site)". The CLI knows every
// Unimod entry, so an unknown line is never refused here; a line that is no
// common name is marked, with the name it most likely means.

import { UNIMOD_MARKS } from '../results/unimod'

const SINGLE = /^[A-Z]$/

/// "Name (Site)" for the common modifications the app names (results/unimod.ts):
/// each residue site, N-term and C-term.
export const KNOWN_MODS: readonly string[] = (() => {
  const out = new Set<string>()
  for (const m of UNIMOD_MARKS) {
    if (m.kind !== 'unimod') continue
    for (const site of m.site.split(/,\s*/)) {
      if (SINGLE.test(site) || site === 'N-term' || site === 'C-term') out.add(`${m.name} (${site})`)
    }
  }
  return [...out].sort()
})()

const norm = (s: string): string => s.toLowerCase().replace(/[^a-z0-9]/g, '')
const BY_NORM = new Map(KNOWN_MODS.map((k) => [norm(k), k]))

/// The lines of @p items that are no common name, each with the name it
/// most likely means (same letters, or the name alone with its usual site),
/// or null when none fits.
export function checkMods(items: readonly string[]): { line: string; suggestion: string | null }[] {
  const out: { line: string; suggestion: string | null }[] = []
  for (const raw of items) {
    const line = raw.trim()
    if (!line || KNOWN_MODS.includes(line)) continue
    const same = BY_NORM.get(norm(line))
    if (same) {
      out.push({ line, suggestion: same })
      continue
    }
    // The name alone: its usual site. A site given is kept (review round 1:
    // "Phospho (H)" is never offered as "Phospho (S)").
    const site = /\(([^)]*)\)\s*$/.exec(line)?.[1]
    const name = norm(line.replace(/\s*\(.*\)\s*$/, ''))
    const first = site ? undefined : KNOWN_MODS.find((k) => norm(k.replace(/\s*\(.*\)$/, '')) === name)
    out.push({ line, suggestion: first ?? null })
  }
  return out
}
