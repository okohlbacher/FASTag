// @ts-nocheck -- test-only file; uses node APIs outside the app tsconfig
// The wording lint (wording.ts) over every source file of the app. Help and
// the other files Help owns must have no hit; the other files may not get
// more hits than wording-baseline.json records for them (their tracks fix
// them; the baseline only goes down). WORDING_REPORT=<file> writes every hit
// as TSV.
import { writeFileSync } from 'node:fs'
import { join, relative } from 'node:path'
import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { uiStrings, wordingHits, wordingRules, type WordingHit } from './wording'
import baseline from './wording-baseline.json'

const src = join(__dirname, '..')
const RULES = wordingRules((manifest.params as { name: string }[]).map((p) => p.name))

const files = import.meta.glob(['../**/*.tsx', '../**/*.ts', '!../**/*.test.ts', '!../**/*.test.tsx', '!../testing/**', '!../fixtures/**', '!../**/*.d.ts', '!./wording.ts'], {
  query: '?raw',
  import: 'default',
  eager: true
}) as Record<string, string>

/// Files with no allowance: Help, and the words of the tasks Help shows.
const STRICT = (f: string): boolean => f.startsWith('help/')

const all: WordingHit[] = Object.entries(files).flatMap(([p, text]) => wordingHits(text, relative(src, join(__dirname, p)), RULES))

describe('wording lint', () => {
  it('finds the strings a user reads, not code', () => {
    const s = uiStrings(
      `const a = <p title="A CLI hint">Run with <code>-max_evalue 20</code> or -extension 2.</p>
       const b = 'tags per spectrum and more'
       const c = /-species: no /
       if (x === 'needs the CLI here') y()
       el.querySelector('.a b')
       const d = { 'key with space': 1 }`,
      'x.tsx'
    ).map((x) => x.text)
    expect(s).toEqual(['A CLI hint', 'Run with', 'or -extension 2.', 'tags per spectrum and more'])
  })

  it('flags each rule and leaves its look-alikes alone', () => {
    const hit = (t: string): string[] => wordingHits(`const s = ${JSON.stringify(t)}`, 'x.ts', RULES).map((h) => h.rule)
    expect(hit('Shown by the CLI here')).toEqual(['cli'])
    expect(hit('a tag passed -max_evalue 20')).toEqual(['flag'])
    expect(hit('the N-term and Lys-C ends')).toEqual([])
    expect(hit('sites and UniMod names')).toEqual(['unimod'])
    expect(hit('resolution by analyzer')).toEqual(['analyzer'])
    expect(hit('option tolerance_by_analyzer is on')).toEqual([])
    expect(hit('q = <1e-300 here')).toEqual(['e-notation'])
    expect(hit('a share of 20.9% of them')).toEqual(['percent'])
    expect(hit('a share of 20.9 % of them')).toEqual([])
    expect(hit('Reveal the file')).toEqual(['reveal'])
  })

  it('Help has no hit', () => {
    expect(all.filter((h) => STRICT(h.file))).toEqual([])
  })

  it('no other file has more hits than the baseline', () => {
    const count = new Map<string, number>()
    for (const h of all) if (!STRICT(h.file)) count.set(`${h.file}\t${h.rule}`, (count.get(`${h.file}\t${h.rule}`) ?? 0) + 1)
    const over = [...count].filter(([k, n]) => n > ((baseline as Record<string, number>)[k] ?? 0)).map(([k, n]) => `${k}: ${n} > ${(baseline as Record<string, number>)[k] ?? 0}`)
    if (process.env.WORDING_REPORT) {
      writeFileSync(process.env.WORDING_REPORT, ['file\tline\trule\ttext', ...all.map((h) => `${h.file}\t${h.line}\t${h.rule}\t${h.text}`)].join('\n') + '\n')
      if (process.env.WORDING_BASELINE) writeFileSync(process.env.WORDING_BASELINE, JSON.stringify(Object.fromEntries([...count].sort()), null, 2) + '\n')
    }
    expect(over).toEqual([])
  })
})

