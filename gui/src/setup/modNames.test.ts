// m15 of the 1.16.5 UI test: the fixed modifications field marks a line that
// is no common Unimod name and offers the name it most likely means.
import { describe, expect, it } from 'vitest'
import { checkMods, KNOWN_MODS } from './modNames'

describe('fixed modification names', () => {
  it('knows the common names with their sites', () => {
    for (const n of ['Carbamidomethyl (C)', 'Propionamide (C)', 'TMT6plex (K)', 'TMT6plex (N-term)', 'Oxidation (M)']) expect(KNOWN_MODS).toContain(n)
  })
  it('passes common names, suggests the spelling Unimod uses, and says when nothing fits', () => {
    expect(checkMods(['Carbamidomethyl (C)', ''])).toEqual([])
    expect(checkMods(['carbamidomethyl c'])).toEqual([{ line: 'carbamidomethyl c', suggestion: 'Carbamidomethyl (C)' }])
    expect(checkMods(['Carbamidomethyl'])).toEqual([{ line: 'Carbamidomethyl', suggestion: 'Carbamidomethyl (C)' }])
    expect(checkMods(['tmt6plex(k)'])).toEqual([{ line: 'tmt6plex(k)', suggestion: 'TMT6plex (K)' }])
    expect(checkMods(['Iodoacetamide'])).toEqual([{ line: 'Iodoacetamide', suggestion: null }])
    // A site given is kept: never another residue (review round 1).
    expect(checkMods(['Phospho (H)'])).toEqual([{ line: 'Phospho (H)', suggestion: null }])
  })
})
