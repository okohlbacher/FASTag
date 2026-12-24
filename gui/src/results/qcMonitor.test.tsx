import { render, screen, waitFor } from '@testing-library/react'
import { createElement } from 'react'
import { describe, expect, it } from 'vitest'
import ReportTable, { qcKeyText } from './ReportTable'
import { installMockBridge } from '../testing/mockBridge'
import monitored from '../fixtures/cli-dev/ecoli-qc-monitor/run01.qc.tsv?raw'
import plain from '../fixtures/cli-dev/ecoli-run-qc/run01.qc.tsv?raw'
import { hasMonitor, monitorRows, monitorWindows, yieldBars } from './qcMonitor'

const row = (key: string, value: string, n = '0', sec = 'monitor') => ({ sec, key, value, n, desc: key })

// As -qc_monitor writes them (examples/Ecoli_MS2_small.mzML has no MS1: n/a rows; the rest as a run with MS1 gives them).
const ROWS = [
  row('ms2_tagged_e001', '76', '139', 'qc'),
  row('tic_drop_alert', '1'),
  row('dip_events', '3'),
  row('dip_tag_loss', '2', '3'),
  row('tic_loss_max', '0.93'),
  row('tic_loss_rt_s', '1830'),
  row('ms1_gap_count', 'n/a'),
  row('ms2_ref_ppm', '-1.234'),
  row('rt_5040s_ms2', '29', '29'),
  row('rt_5040s_tagged', '20', '29'),
  row('rt_4980s_ms2', '110', '110'),
  row('rt_4980s_tagged', '56', '110'),
  row('rt_5100s_ms2', '0', '0'),
  row('rt_4980s_ms2_ppm', 'n/a')
]

describe('the acquisition monitor rows of a QC report', () => {
  it('is absent from a report written without the monitor', () => {
    const plain = ROWS.filter((r) => r.sec !== 'monitor')
    expect(hasMonitor(plain)).toBe(false)
    expect(monitorRows(plain)).toEqual([])
    expect(monitorWindows(plain)).toEqual([])
  })

  it('says the run-level rows in the page order, with a reason where the report has none', () => {
    const m = monitorRows(ROWS)
    expect(m.map((x) => x.key)).toEqual(['tic_drop_alert', 'dip_events', 'dip_tag_loss', 'tic_loss_max', 'tic_loss_rt_s', 'ms1_gap_count', 'ms2_ref_ppm'])
    const by = Object.fromEntries(m.map((x) => [x.key, x]))
    expect(by.tic_drop_alert.value).toMatch(/^Yes/)
    expect(by.dip_tag_loss.value).toBe('2 of 3 comparable')
    expect(by.tic_loss_max.value).toBe('93 %')
    expect(by.tic_loss_rt_s.value).toBe('30.5 min')
    expect(by.ms2_ref_ppm.value).toBe('-1.23 ppm')
    expect(by.ms1_gap_count.value).toBe('n/a')
    expect(by.ms1_gap_count.reason).toMatch(/MS1/)
  })

  it('orders the minutes by time and gives an empty minute no share', () => {
    const w = monitorWindows(ROWS)
    expect(w).toEqual([
      { startS: 4980, ms2: 110, tagged: 56 },
      { startS: 5040, ms2: 29, tagged: 20 },
      { startS: 5100, ms2: 0, tagged: 0 }
    ])
    const bars = yieldBars(w)
    expect(bars[0]).toMatchObject({ label: '83', share: 56 / 110, n: 110 })
    expect(bars[2]).toMatchObject({ share: null, muted: true })
    // A minute the report leaves out is an empty bar: the axis is time.
    expect(yieldBars([w[0], { startS: 5160, ms2: 4, tagged: 1 }]).map((b) => b.id)).toEqual(['4980', '5040', '5100', '5160'])
  })

  it('labels about eight minutes of a long run', () => {
    const bars = yieldBars(Array.from({ length: 120 }, (_, i) => ({ startS: i * 60, ms2: 10, tagged: 5 })))
    expect(bars.filter((b) => b.label !== '').length).toBe(8)
  })
})

describe('the Run QC page of a monitored run (the CLI\'s own report)', () => {
  it('has the Acquisition monitor section with the minutes, and keeps the said rows out of All values', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/a.qc.tsv'] = monitored
    render(createElement(ReportTable, { kind: 'qc', path: '/d/a.qc.tsv' }))
    const sec = await waitFor(() => screen.getByRole('region', { name: 'Acquisition monitor' }))
    const text = sec.textContent ?? ''
    expect(text).toContain('TIC drops to review')
    expect(text).toMatch(/n\/a: Needs timed MS1 scans/)
    expect(text).toContain('per minute of the run')
    expect(document.getElementById('qc-sec-monitor')).not.toBeNull()
    // All values has the monitor's other rows, not the ones the section says.
    const all = document.querySelector('[aria-label="All values: monitor"]')?.textContent ?? ''
    expect(all).toContain(qcKeyText('ms2_tic_median'))
    expect(all).not.toContain(qcKeyText('tic_drop_alert'))
  })

  it('has no such section for a run without the monitor', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/b.qc.tsv'] = plain
    render(createElement(ReportTable, { kind: 'qc', path: '/d/b.qc.tsv' }))
    await waitFor(() => expect(screen.getByLabelText('QC summary')).toBeDefined())
    expect(screen.queryByRole('region', { name: 'Acquisition monitor' })).toBeNull()
  })
})
