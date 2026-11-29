// database-3: the line under Shipped proteome names the organism of a species
// report at rank genus too (the Species workflow's default).
import { describe, expect, it } from 'vitest'
import { proteomeHint, PROTEOME_HELP, suggestedProteome, topSpecies } from './proteomeHint'
import type { SpeciesReport } from '../types'

const report = (...taxa: SpeciesReport['taxa']): SpeciesReport => ({ path: '/d/a.tags.species.tsv', taxa })
const genus = (taxid: number, name: string, call?: string): SpeciesReport['taxa'][number] => ({ rank: 'genus', taxid, name, observed: 9, adjusted: 9, q: 0, ...(call ? { call } : {}) })

describe('proteomeHint at rank genus (database-3)', () => {
  it('maps the genus of each shipped proteome', () => {
    expect(topSpecies(report(genus(9605, 'Homo')))).toMatchObject({ name: 'Homo', proteome: 'human' })
    expect(topSpecies(report(genus(10088, 'Mus')))).toMatchObject({ name: 'Mus', proteome: 'mouse' })
    expect(topSpecies(report(genus(4930, 'Saccharomyces')))).toMatchObject({ name: 'Saccharomyces', proteome: 'yeast' })
    expect(topSpecies(report(genus(561, 'Escherichia')))).toMatchObject({ name: 'Escherichia', proteome: 'ecoli' })
  })
  // C2 of the 1.16.5 UI test: a ranking suggests nothing; a present call does.
  it('a ranking names its first genus and suggests nothing; a present call suggests its proteome', () => {
    const sp = report(genus(9605, 'Homo'), genus(9541, 'Macaca'))
    expect(proteomeHint(sp, '')).toBe('Species detection ranks Homo first in this file; a ranking is no detection, so no shipped proteome is suggested.')
    const called = report(genus(9605, 'Homo', 'present'), genus(9541, 'Macaca'))
    expect(proteomeHint(called, '')).toBe('Species detection calls Homo present in this file: choose Human.')
    expect(proteomeHint(called, 'human')).toBe('Species detection calls Homo present in this file.')
    expect(proteomeHint(called, '', { spectra: 500, min: 200, ionTrap: true })).toMatch(/^Species calls are unreliable on ion-trap spectra/)
    expect(suggestedProteome(called, { spectra: 500, min: 200 })).toBe('human')
    expect(suggestedProteome(sp, { spectra: 500, min: 200 })).toBeNull()
    expect(suggestedProteome(called, { spectra: 100, min: 200 })).toBeNull()
    expect(suggestedProteome(called, { spectra: 500, min: 200, ionTrap: true })).toBeNull()
  })
  it('a present genus without a shipped proteome asks for its FASTA', () => {
    expect(proteomeHint(report(genus(9913, 'Bos', 'present')), '')).toBe('Species detection calls Bos present in this file; no shipped proteome fits: give its FASTA as Protein database.')
  })
  it('skips a genus called not detected, and prefers a species row', () => {
    expect(topSpecies(report(genus(9605, 'Homo', 'not_detected'), genus(10088, 'Mus')))?.proteome).toBe('mouse')
    const both = report(genus(9605, 'Homo'), { rank: 'species', taxid: 10090, name: 'Mus musculus', observed: 9, adjusted: 9, q: 0 })
    expect(topSpecies(both)).toMatchObject({ name: 'Mus musculus', proteome: 'mouse' })
  })
  it('no report, or one without genus or species rows: the default line', () => {
    expect(proteomeHint(null, '')).toBe(PROTEOME_HELP)
    expect(proteomeHint(report({ rank: 'family', taxid: 9604, name: 'Hominidae', observed: 9, adjusted: 9, q: 0 }), '')).toBe(PROTEOME_HELP)
  })
  // Review round 7: a genus called present is suggested over one ranked above it with no call.
  it('a present call wins over a higher-ranked taxon without one', () => {
    const sp = report(genus(9606, 'Homo', 'no_call'), genus(10088, 'Mus', 'present'))
    expect(topSpecies(sp)).toMatchObject({ name: 'Mus', proteome: 'mouse', present: true })
    expect(suggestedProteome(sp, { spectra: 500, min: 200 })).toBe('mouse')
  })
  // Review round 6: a report with no taxon evidence says so.
  it('a report without evidence says there is too little', () => {
    expect(proteomeHint(report(), '', { spectra: 0, min: 200 })).toMatch(/^Species detection found too little evidence in this file \(0 spectra, fewer than 200\)/)
    expect(proteomeHint(report(), '', { spectra: 150, atMost: true, min: 200 })).toMatch(/\(at most 150 spectra, fewer than 200\)/)
  })
})

// Owner decision 1: Setup suggests only what results/speciesRule.ts suggests.
describe('proteomeHint follows the one species rule (integration)', () => {
  const ok = { spectra: 500, min: 200 }
  it('two taxa called present: no organism, not even the FASTA of the first', () => {
    const two = report(genus(9913, 'Bos', 'present'), genus(9605, 'Homo', 'present'))
    expect(suggestedProteome(two, ok)).toBeNull()
    const line = proteomeHint(two, '', ok)
    expect(line).not.toMatch(/give its FASTA/)
    expect(line).toMatch(/no shipped proteome is suggested: several taxa/)
  })
  it('a tolerance not known: nothing suggested, and said why', () => {
    const one = report(genus(9605, 'Homo', 'present'))
    expect(suggestedProteome(one, { ...ok, tolKnown: false })).toBeNull()
    expect(proteomeHint(one, '', { ...ok, tolKnown: false })).toMatch(/fragment tolerance of the run is not known/)
    expect(suggestedProteome(one, ok)).toBe('human')
  })
})
