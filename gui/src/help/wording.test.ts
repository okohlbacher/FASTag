// @ts-nocheck -- test-only file; uses node APIs outside the app tsconfig
// The wording lint (wording.ts) over every source file of the app. Help must
// have no hit; in every other file each hit must be one wording-baseline.json
// records by its full text, and every recorded hit must still be there (their
// tracks fix them and remove the entry: the baseline only goes down, and a new
// hit fails even where an old one was removed). WORDING_REPORT=<file>
// writes every hit as TSV; WORDING_BASELINE=<file> writes the baseline.
import { writeFileSync } from 'node:fs'
import { join, relative } from 'node:path'
import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { uiStrings, wordingHits, wordingRules, type WordingHit } from './wording'
import baseline from './wording-baseline.json'

const src = join(__dirname, '..')
/// The most entries wording-baseline.json may hold. Only ever lowered by a
/// fix; raised only when a new lint rule finds text that was already there
/// (115: `--option` found in inspector/checks.ts, 2026-11-29).
const BASELINE_MAX = 115
const RULES = wordingRules((manifest.params as { name: string }[]).map((p) => p.name))

const files = import.meta.glob(['../**/*.tsx', '../**/*.ts', '!../**/*.test.ts', '!../**/*.test.tsx', '!../testing/**', '!../fixtures/**', '!../**/*.d.ts', '!./wording.ts'], {
  query: '?raw',
  import: 'default',
  eager: true
}) as Record<string, string>

/// Files with no allowance: Help. help/terms.ts mirrors labels other
/// screens show (the History menu), which their owner renames.
const STRICT = (f: string): boolean => f.startsWith('help/') && f !== 'help/terms.ts'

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
    ).map((x) => `${x.code ? 'code: ' : ''}${x.text}`)
    expect(s).toEqual(['A CLI hint', 'Run with', 'code: -max_evalue 20', 'or -extension 2.', 'tags per spectrum and more'])
  })

  it('checks single words a JSX element shows, interpolated percentages, and spelling inside code', () => {
    const rules = (src: string): string[] => wordingHits(src, 'x.tsx', RULES).map((h) => h.rule)
    expect(rules('const a = <span>{"UniMod"}</span>')).toEqual(['unimod'])
    expect(rules('const a = <b aria-label={"Reveal"} />')).toEqual(['reveal'])
    expect(rules('const a = <span>{`${share}% of tags`}</span>')).toEqual(['percent'])
    expect(rules('const a = <code>CLI UniMod analyzer -max_evalue</code>')).toEqual(['unimod', 'analyzer'])
    expect(rules('const a = <p>labeled in color</p>')).toEqual(['labeled', 'color'])
    expect(rules('const s = { width: "20%" }')).toEqual([])
    expect(rules('fetch("https://example.test/blob/abc1e-20f with words")')).toEqual([])
    expect(rules('const a = <p>q below 1E-3 and .1e-3</p>')).toEqual(['e-notation'])
    expect(rules('const a = <span>{pct}% of the spectra</span>')).toEqual(['percent'])
    expect(rules('const a = <Chart legend={<span>UniMod</span>} className="a b" />')).toEqual(['unimod'])
    expect(rules('const a = <>{pct}%</>')).toEqual(['percent'])
    expect(rules("const a = <span>{pct}{'%'}</span>")).toEqual(['percent'])
    expect(rules("const label = '1E-3'")).toEqual(['e-notation'])
    expect(rules('const a = <stop offset="20%" />')).toEqual([])
    expect(rules('const a = <i style={x} width={`${w}%`} />')).toEqual([])
    expect(rules("const a = <>{pct}{' '}{'%'}</>")).toEqual([])
    expect(rules("const a = <p>{20.9}{'%'}</p>")).toEqual(['percent'])
    expect(rules('const a = <p>{20}%</p>')).toEqual(['percent'])
    expect(rules('const a = <div aria-valuetext={`${share}% of spectra`} />')).toEqual(['percent'])
    expect(rules("const items = [{ label: 'Reveal' }]")).toEqual(['reveal'])
    expect(rules("const c = <BarChart legend={[{ label: 'UniMod' }]} />")).toEqual(['unimod'])
    expect(rules('const a = <stop offset={active ? "20%" : "30%"} />')).toEqual([])
    expect(rules("const a = <p>unpack it with tar -xzf file.tar.gz, or use [-max_evalue 20]</p>")).toEqual(['flag'])
    expect(rules("const series = [{ name: 'UniMod' }]")).toEqual(['unimod'])
    expect(rules("const stops = [{ offset: '20%', stopColor: '#fff' }]")).toEqual([])
    expect(rules("const a = <p>the N-term, Lys-C and −0.98 Da, - not a flag</p>")).toEqual([])
    expect(rules('const a = <p>Try --threads 4.</p>')).toEqual(['flag'])
    expect(rules('const a = <button title="--help">Continue</button>')).toEqual(['flag'])
    // An argv element ('-in', '-out' of a copyable command) is code, not text.
    expect(rules("const argv = ['DIAspeXtract', '-in', x]")).toEqual([])
    // A bare option is code (an argv element) outside text; shown, it is text.
    expect(rules("const argv = ['FASTag', '-max_evalue', '20']")).toEqual([])
    expect(rules("const a = <p>{'--threads'}</p>")).toEqual(['flag'])
    expect(rules("const opt = '-max_evalue'; const hint = <p>{opt}</p>")).toEqual(['flag'])
    expect(rules("const s = <div style={{ width: selected ? '20%' : '30%' }} />")).toEqual([])
    expect(rules("const stops = [{ offset: active ? '20%' : '30%' }]")).toEqual([])
    expect(rules("const opt = '--threads'; const hint = <p>{opt}</p>")).toEqual(['flag'])
    expect(rules("const labels = ['-max_evalue']; const hint = <p>{labels[0]}</p>")).toEqual(['flag'])
    expect(rules("const opts = ['--threads']; const hint = <p>{opts}</p>")).toEqual(['flag'])
    expect(rules("const opt2 = '-in'")).toEqual(['flag'])
    expect(rules("const s = <div style={{ width: override || '20%' }} />")).toEqual([])
    // Review N5: arrays are command lines only for a known program or by name.
    expect(rules("const opts = <select>{['Default', '--threads'].map((o) => <option key={o}>{o}</option>)}</select>")).toEqual(['flag'])
    expect(rules("const labels = ['Use', ' ', '--threads']; const hint = <p>{labels}</p>")).toEqual(['flag'])
    expect(rules("const flag = '--max-threads'; const a = <label>{flag}</label>")).toEqual(['flag'])
    expect(rules("const args = ['-in', input, '-out', output]; spawn(bin, args)")).toEqual([])
    expect(rules("spawn(bin, ['-in', input])")).toEqual([])
    expect(rules("const c = ['/usr/local/bin/FASTag', '-ini', x]")).toEqual([])
    expect(rules("const a = <p>{'Use {-max_evalue}.'}</p>")).toEqual(['flag'])
    expect(rules("box.style.setProperty('--actionbar-h', '1px')")).toEqual([])
    // Review N6: an array shown in JSX is text, whatever its name or first element.
    expect(rules("const args = ['--help']; const hint = <p>{args[0]}</p>")).toEqual(['flag'])
    expect(rules("const args = ['--threads']; const hint = <p>{args}</p>")).toEqual(['flag'])
    expect(rules("const cmd = ['FASTag', '--help']; const hint = <p>{cmd.join(' ')}</p>")).toEqual(['flag'])
    expect(rules("const hint = <p>{['FASTag', '--help'].join(' ')}</p>")).toEqual(['flag'])
    expect(rules("const r = spawnSync('git', ['rev-parse', '--is-inside-work-tree'])")).toEqual([])
    expect(rules("const r = execFileSync('git', ['rev-parse', '--is-inside-work-tree'])")).toEqual([])
    expect(rules('const a = <p>Use `--threads` here</p>')).toEqual(['flag'])
    expect(rules('const actions = { right: <button title="Use --help">Help</button> }')).toEqual(['flag'])
    expect(rules('const a = <BarChart rule={{ at: 1, label: `seen: ${s * 100}%` }} legend={[{ label: `seen threshold (${s}% of the MS2)` }]} />')).toEqual(['percent', 'percent'])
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

  it('every hit outside Help is one the baseline records', () => {
    const base = baseline as Record<string, string[]>
    const left = new Map(Object.entries(base).map(([k, v]) => [k, [...v]]))
    const fresh: string[] = []
    for (const h of all) {
      if (STRICT(h.file)) continue
      const k = `${h.file}\t${h.rule}`
      const texts = left.get(k) ?? []
      const i = texts.indexOf(h.text)
      if (i >= 0) texts.splice(i, 1)
      else fresh.push(`${h.file}:${h.line} ${h.rule}: ${h.text}`)
    }
    if (process.env.WORDING_REPORT)
      writeFileSync(process.env.WORDING_REPORT, ['file\tline\trule\ttext', ...all.map((h) => `${h.file}\t${h.line}\t${h.rule}\t${h.text.replace(/\s+/g, ' ')}`)].join('\n') + '\n')
    if (process.env.WORDING_BASELINE) {
      const out: Record<string, string[]> = {}
      for (const h of all) if (!STRICT(h.file)) (out[`${h.file}\t${h.rule}`] ??= []).push(h.text)
      writeFileSync(process.env.WORDING_BASELINE, JSON.stringify(Object.fromEntries(Object.entries(out).sort()), null, 2) + '\n')
    }
    expect(
      fresh,
      'new wording hits: fix them (the rules are in src/help/wording.ts). A hit in a string you only edited must be fixed too; then remove its old entry from wording-baseline.json. Do not regenerate the baseline to accept a new hit.'
    ).toEqual([])
    // The baseline only shrinks: a new entry would raise this count, and the
    // count may only be lowered (to the new total) when entries go.
    const total = Object.values(base).reduce((a, v) => a + v.length, 0)
    expect(total, `wording-baseline.json holds ${total} entries; BASELINE_MAX is ${BASELINE_MAX}: lower BASELINE_MAX to ${total} when you remove entries; never raise it to accept a new hit`).toBeLessThanOrEqual(BASELINE_MAX)
    const stale = [...left].flatMap(([k, v]) => v.map((t) => `${k}: ${t}`))
    expect(stale, 'fixed hits still in wording-baseline.json: remove them (or regenerate it with WORDING_BASELINE)').toEqual([])
  })
})
