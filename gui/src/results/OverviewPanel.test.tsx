// The Overview tab as a component (GUI-DESIGN 3 S3), over the model of real
// gate-PXD CLI output (overview.ts).

import { act, render, screen, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import { parseReport } from '../digestReport'
import { CLI_CASES, logLines, type CliCase } from '../testing/cliFixtures'
import { speciesFromTsv } from '../testing/speciesTsv'
import { click } from '../testing/render'
import { buildOverview } from './overview'
import OverviewPanel from './OverviewPanel'

const model = (c: CliCase) =>
  buildOverview({
    log: logLines(c),
    reports: [parseReport(c.digest, '/d/r.digest.tsv'), parseReport(c.label, '/d/r.label.tsv')],
    species: speciesFromTsv(c.species, '/d/r.species.tsv'),
    census: null,
    params: c.params,
    instrument: null
  })

const tile = (name: string): HTMLElement => screen.getByRole('region', { name })

describe('Overview panel', () => {
  it('shows each tile with its value and its cutoff or caveat', () => {
    render(<OverviewPanel overview={model(CLI_CASES.v112)} input="/d/run01.mzML" busy={false} onAction={vi.fn()} />)
    expect(screen.getByRole('heading', { name: /Overview of run01\.mzML/ })).toBeDefined()
    expect(within(tile('Protease')).getByText('Trypsin')).toBeDefined()
    expect(within(tile('Species (genus level)')).getByText('Homo')).toBeDefined()
    expect(within(tile('Label')).getByText('none (label-free)')).toBeDefined()
    expect(within(tile('Alkylation')).getByText('not assessed')).toBeDefined()
    for (const t of screen.getAllByRole('region').filter((r) => r.classList.contains('tile')))
      expect(t.querySelector('.tile-note')?.textContent?.trim(), t.getAttribute('aria-label') ?? '').not.toBe('')
  })

  it('lists the suggested settings with their evidence, the C+57.021 line a default', () => {
    render(<OverviewPanel overview={model(CLI_CASES.v112)} input="/d/run01.mzML" busy={false} onAction={vi.fn()} />)
    const table = screen.getByRole('table', { name: 'Suggested search settings' })
    const row = within(table).getByRole('row', { name: /Fixed cysteine modification/ })
    expect(within(row).getByText('default')).toBeDefined()
    expect(row.textContent).toMatch(/alkylation not assessed \(alkylation report not written\)/)
    expect(within(within(table).getByRole('row', { name: /^Enzyme/ })).getByText('call')).toBeDefined()
  })

  it('a tile action names the report it adds and runs again; locked while busy', async () => {
    const onAction = vi.fn()
    const { rerender } = render(<OverviewPanel overview={model(CLI_CASES.v112)} input="/d/a.mzML" busy={false} onAction={onAction} />)
    await click(within(tile('Alkylation')).getByRole('button', { name: 'Add Alkylation report and run again' }))
    // feedback 202dbcf4: the report needs no database, so Extension is not raised.
    expect(onAction).toHaveBeenCalledWith({ kind: 'enable', label: 'Add Alkylation report and run again', values: { alkylation_out: 'alkylation.tsv' } })
    rerender(<OverviewPanel overview={model(CLI_CASES.v112)} input="/d/a.mzML" busy onAction={onAction} />)
    expect(within(tile('Alkylation')).getByRole('button', { name: 'Add Alkylation report and run again' }).hasAttribute('disabled')).toBe(true)
  })

  // The workflow's name is in the Results page header (overview.app.test.tsx).
  it('shows only the tiles of the reports asked for, and names a missing report', () => {
    render(
      <OverviewPanel
        overview={model(CLI_CASES.v112)}
        input="/d/a.mzML"
        busy={false}
        onAction={vi.fn()}
        params={{ qc_out: '/d/a.qc.tsv', glyco: true }}
        workflow="Run QC"
        missing={['Glycopeptide report']}
      />
    )
    expect(screen.getByRole('status').textContent).toMatch(/not written:\s*Glycopeptide report: FASTag gave no reason/)
    const names = screen.getAllByRole('region').filter((r) => r.classList.contains('tile')).map((r) => r.getAttribute('aria-label'))
    expect(names).toEqual(['MS2 spectra', 'Instrument', 'Tags', 'Glyco'])
  })

  it('copies the suggested settings as text', async () => {
    const writeText = vi.fn(() => Promise.resolve())
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true })
    render(<OverviewPanel overview={model(CLI_CASES.v112)} input="/d/a.mzML" busy={false} onAction={vi.fn()} />)
    await click(screen.getByRole('button', { name: 'Copy suggested settings' }))
    expect(writeText).toHaveBeenCalledWith(model(CLI_CASES.v112).copyText)
    expect(await screen.findByText('Copied.')).toBeDefined()
  })

  it('flags the checks: a Da run and electron activation', () => {
    render(<OverviewPanel overview={model(CLI_CASES.v112Da)} input="/d/a.mzML" busy={false} onAction={vi.fn()} />)
    const checks = within(screen.getByRole('list', { name: 'Checks' })).getAllByRole('listitem')
    expect(checks.filter((c) => c.classList.contains('flag'))).toHaveLength(1)
    // Round 6, 26: the Da cause once, above the tiles; the tiles say no call.
    expect(within(screen.getByRole('list', { name: 'Warning' })).getByRole('listitem').textContent).toMatch(/no protease or label call at a tolerance in Da/)
    expect(within(tile('Protease')).getByText('no call')).toBeDefined()
    expect(tile('Protease').textContent).toMatch(/in Da \(see above\)/)
  })

  it('clears copied feedback for another result and ignores an earlier pending copy', async () => {
    let finish!: () => void
    const writeText = vi.fn().mockResolvedValueOnce(undefined).mockImplementationOnce(() => new Promise<void>((resolve) => { finish = resolve }))
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true })
    const props = { input: '/d/a.mzML', busy: false, onAction: vi.fn() }
    const { rerender } = render(<OverviewPanel {...props} overview={model(CLI_CASES.v112)} />)
    await click(screen.getByRole('button', { name: 'Copy suggested settings' }))
    expect(screen.getByText('Copied.')).toBeDefined()
    rerender(<OverviewPanel {...props} overview={model(CLI_CASES.v112Tmt)} />)
    expect(screen.queryByText('Copied.')).toBeNull()
    await click(screen.getByRole('button', { name: 'Copy suggested settings' }))
    rerender(<OverviewPanel {...props} input="/d/b.mzML" overview={model(CLI_CASES.v112)} />)
    await act(async () => { finish() })
    expect(screen.queryByText('Copied.')).toBeNull()
  })
})
