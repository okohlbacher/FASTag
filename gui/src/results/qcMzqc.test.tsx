// A run that wrote its QC as mzQC (-qc_out run.mzQC): the app reads it through the CLI (report.rs ->
// FASTag -qc_read), which gives back the -qc_out TSV rows the file's PSI-MS metrics hold. Real CLI output
// (fixtures/cli-dev/ecoli-run-qc-mzqc): the same run's TSV report, its mzQC file and what -qc_read printed.
import { render, screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import ReportTable, { qcSummary } from './ReportTable'
import { qcTiles, type Row } from './qcModel'
import { runQcTiles } from './runQcTiles'
import { installMockBridge } from '../testing/mockBridge'
import read from '../fixtures/cli-dev/ecoli-run-qc-mzqc/run01.qc-read.tsv?raw'
import report from '../fixtures/cli-dev/ecoli-run-qc-mzqc/run01.qc.tsv?raw'

const rowsOf = (text: string): Row[] =>
  text
    .trimEnd()
    .split('\n')
    .slice(1)
    .map((l) => {
      const [sec, key, value, n, desc] = l.split('\t')
      return { sec, key, value, n: n ?? '', desc: desc ?? '' }
    })

describe('the run QC of an mzQC file, as -qc_read gives it back', () => {
  it('every row but qc_source is a row of the same run\'s TSV report, with the same value', () => {
    const tsv = new Map(rowsOf(report).map((r) => [`${r.sec}\t${r.key}`, r.value]))
    const rows = rowsOf(read).filter((r) => r.key !== 'qc_source')
    expect(rows.length).toBeGreaterThan(10)
    for (const r of rows) expect([r.key, tsv.get(`${r.sec}\t${r.key}`)]).toEqual([r.key, r.value])
    expect(rowsOf(read).find((r) => r.key === 'qc_source')).toMatchObject({ sec: 'run', value: 'mzQC' })
  })

  it('the Overview tiles show what the file holds and give the reason for the rest', () => {
    const ts = runQcTiles(read)
    const byId = new Map(ts.map((t) => [t.id, t]))
    expect(byId.get('rq-charge')!.value).toBe('2+ 69.8 % · 3+ 23.7 %')
    expect(byId.get('rq-instrument')!.value).toBe('LTQ Orbitrap XL')
    // Tag yield has no PSI-MS term: not in an mzQC file.
    expect(byId.get('rq-tagged')!.value).toBe('n/a')
    expect(byId.get('rq-tagged')!.title).toMatch(/mzQC/)
    // The tiles of the TSV report that the mzQC file holds say the same.
    const full = new Map(runQcTiles(report).map((t) => [t.id, t]))
    for (const id of ['rq-charge', 'rq-instrument']) expect(byId.get(id)!.value).toBe(full.get(id)!.value)
  })

  it('the Run QC page opens on it: MS2 spectra and instrument tiles, no error', async () => {
    const rows = rowsOf(read)
    const tiles = qcTiles(rows, qcSummary(rows))
    expect(tiles.find((t) => t.label === 'MS2 spectra')).toMatchObject({ value: '139' })
    expect(tiles.find((t) => t.label === 'Instrument')).toMatchObject({ value: 'LTQ Orbitrap XL' })
    const mock = installMockBridge()
    mock.reportFiles['/d/run01.mzQC'] = read
    render(<ReportTable kind="qc" path="/d/run01.mzQC" />)
    await waitFor(() => expect(screen.getByLabelText('QC summary')).toBeDefined())
    expect(document.body.textContent).toContain('LTQ Orbitrap XL')
  })
})
