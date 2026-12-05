// A History record's outputs by option (HistoryView recordOutputs): 1.21's auto
// is the path the CLI derives from -out, and either census path brings the
// other (the release gate's real-output replay found History opening a
// literal ".../auto").
import { describe, expect, it } from 'vitest'
import { recordOutputs } from './HistoryView'
import type { RunRecord } from '../types'

const rec = (params: Record<string, unknown>, outputs: string[] = []): RunRecord =>
  ({ id: '1', input: '/d/a.mzML', outputs, cwd: '/d', argv: [], status: 'ok', exitCode: 0, message: null, start: 0, end: 1, params }) as unknown as RunRecord

describe('recordOutputs', () => {
  it('reads auto as the path derived from -out', () => {
    const o = recordOutputs(rec({ species_out: 'auto', glyco_out: 'auto' }), '/d/a.tags.tsv')
    expect([o.species_out, o.glyco_out]).toEqual(['/d/a.tags.species.tsv', '/d/a.tags.glyco.tsv'])
  })
  it('finds a derived report the record lists, and gives the census both its files', () => {
    const o = recordOutputs(rec({ census_out: 'auto' }, ['/x/run.tags.census.tsv', '/x/run.tags.census_summary.tsv']), '/x/run.tags.tsv')
    expect([o.census_out, o.census_summary_out]).toEqual(['/x/run.tags.census.tsv', '/x/run.tags.census_summary.tsv'])
  })
  it('keeps a path given, and the switches of a 1.20 record', () => {
    expect(recordOutputs(rec({ species_out: '/r/s.tsv' }), '/d/a.tags.tsv').species_out).toBe('/r/s.tsv')
    expect(recordOutputs(rec({ species: true, census: true }), '/d/a.tags.tsv')).toMatchObject({
      species_out: '/d/a.tags.species.tsv',
      census_out: '/d/a.tags.census.tsv',
      census_summary_out: '/d/a.tags.census_summary.tsv'
    })
  })
})
