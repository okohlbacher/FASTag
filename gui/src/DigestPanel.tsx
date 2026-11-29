import { useEffect, useState, type JSX, type ReactNode } from 'react'
import { loadReports } from './results/reports'
import SequenceLogo, { LogoLegend } from './SequenceLogo'
import { HelpButton, HelpLink } from './help/HelpLink'
import ReportHeader from './results/ReportHeader'
import ReportTable from './results/ReportTable'
import ProductFiles from './results/ProductFiles'
import { ExportShown, exportName } from './results/exportRows'
import { alkylationReason, CANDIDATE_HINT, CANDIDATE_NOTE } from './results/overview'
import { labelCall } from './results/calls'
import {
  alkylationCall,
  backgroundWords,
  baseName,
  digestCall,
  fmt,
  gapHistogram,
  gapPeaks,
  groupDigits,
  labelFindings,
  modelLogo,
  num,
  observedLogo,
  pct,
  section,
  signedDa,
  topBins,
  value,
  type GapBin,
  type Report,
  type ReportRow
} from './digestReport'

// The digest, label and mass-gap reports. FASTag reports measurements; this
// pane shows them and their own sentences, and adds no judgement of its own.

export const REASON: Record<string, string> = {
  low_resolution: 'the fragment tolerance is in Da',
  timstof: 'the run is from a timsTOF',
  ms2_scan_window: 'the MS2 scan range starts above m/z 147.21 (the y1 ion of a C-terminal K, plus 0.1), so a K before the cut is missed',
  ms2_first_peak: 'the first MS2 peaks lie above m/z 147.21 (the y1 ion of a C-terminal K, plus 0.1), so a K before the cut is missed',
  ion_counts: 'no instrument is named and the intensities are ion counts, as on a timsTOF',
  few_tags: 'too few terminal tags',
  nonfinite_score: 'a residue has probability 0 under a model',
  tie: 'two models of different classes fit equally well'
}

const reasonWords = (k: string): string => REASON[k] ?? k

// The rules a report can mark `unknown`: what could not be checked, in words.
const UNCHECKED: Record<string, string> = {
  timstof: 'whether the run is from a timsTOF (no instrument or native ID format named)',
  ms2_scan_window: 'the MS2 scan window (no spectrum states it)',
  ms2_first_peak: 'the first MS2 peaks (no MS2 spectrum has a peak)',
  ion_counts: 'whether the intensities are ion counts'
}

// The heavy-SILAC rows of the label report, in words.
const HEAVY: Record<string, string> = {
  'K8.share': 'K8 share',
  'R10.share': 'R10 share',
  'K.tags': 'K tag ends',
  'R.tags': 'R tag ends',
  gate: 'Enough K and R tag ends to judge'
}
function heavyValue(key: string, v: string): string {
  const n = num(v)
  if (key.endsWith('.share')) return pct(n)
  if (n != null) return fmt(n, 4)
  return v === 'yes' ? 'Yes' : v === 'no' ? 'No' : v
}

/// Section heading with the report's file name, so reports of different
/// runs cannot be mistaken for one, followed by what the reader found wrong
/// with the file.
function Heading({ id, title, report, help }: { id: string; title: string; report: Report; help: string }): JSX.Element {
  return (
    <>
      <ReportHeader id={id} title={title} paths={[report.path]} helpButton={<HelpButton to={help} what={title} />} />
      {report.warnings.map((w) => (
        <div className="caveat" key={w}>
          {w}
        </div>
      ))}
    </>
  )
}

const ALT_SHOWN = 3

const BIN_LIMIT = 40

interface Props {
  reports: Report[]
  errors: string[]
  onOpen: () => void
  /// B-1: the run's other reports this tab reads (alkylation from tags, the
  /// precursor charge check), by path; read here, beside @p reports.
  extra?: readonly { label: string; path: string }[]
  /// Bumped when a run rewrote them: read again.
  gen?: unknown
}

/// The reports at @p files, read and parsed (a file that cannot be read is
/// a message, as loadReports says it).
function useExtraReports(files: readonly { label: string; path: string }[], gen: unknown): { reports: Report[]; errors: string[] } {
  const key = files.map((f) => f.path).join('\n')
  const [state, setState] = useState<{ key: string; gen: unknown; reports: Report[]; errors: string[] }>({ key: '', gen: undefined, reports: [], errors: [] })
  useEffect(() => {
    if (!key) return
    let live = true
    void loadReports(key.split('\n')).then((r) => live && setState({ key, gen, ...r }))
    return () => {
      live = false
    }
  }, [key, gen])
  return state.key === key && key ? state : { reports: [], errors: [] }
}

/// The report's own sentences: the first few, which carry the call; the rest
/// stay in All report rows below (each row's description is there too).
const SAYS_SHOWN = 4

/// M10: a report sentence that counts nothing, in plain words: "A share of
/// 0 of the filtered tags end in …" reads "None of the filtered tags end in
/// …", "0 C-terminal tag ends match …" reads "No C-terminal tag ends match …".
/// Any other sentence is FASTag's as written.
export function plainSentence(d: string): string {
  return d
    .replace(/^A share of 0(?:\.0+)? of the /, 'None of the ')
    .replace(/^0 (?!(?:of|in|out)\b)([A-Za-z])/, (_, c: string) => `No ${c}`)
}

function Sentences({ rows }: { rows: ReportRow[] }): JSX.Element | null {
  const seen = new Set<string>()
  const list = rows.map((r) => r.description).filter((d) => d && !seen.has(d) && seen.add(d))
  if (!list.length) return null
  const more = list.length - SAYS_SHOWN
  return (
    <div className="says">
      <span className="card-label">FASTag says</span>
      <ul className="sentences">
        {list.slice(0, SAYS_SHOWN).map((d) => (
          <li key={d}>{groupDigits(plainSentence(d))}</li>
        ))}
      </ul>
      {more > 0 && (
        <p className="hint">
          {more} more {more === 1 ? 'sentence' : 'sentences'} in All report rows below.
        </p>
      )}
    </div>
  )
}

/// One figure of a card: a label over its value.
function Stat({ label, children, big = false }: { label: string; children: ReactNode; big?: boolean }): JSX.Element {
  return (
    <div className={big ? 'stat big' : 'stat'}>
      <dt>{label}</dt>
      <dd className={big ? 'taxon' : undefined}>{children}</dd>
    </div>
  )
}

function RawRows({ report }: { report: Report }): JSX.Element {
  return (
    <details className="raw">
      <summary>
        All {fmt(report.rows.length)} report rows of <span className="mono">{report.path}</span>
      </summary>
      {/* Focusable: it scrolls, and nothing in it takes focus. */}
      <div className="tablewrap" tabIndex={0} role="region" aria-label="Report rows">
        <table>
          <thead>
            <tr>
              <th>section</th>
              <th>key</th>
              <th>value</th>
              <th className="num">n</th>
              <th>description</th>
            </tr>
          </thead>
          <tbody>
            {report.rows.map((r, i) => (
              <tr key={i}>
                <td>{r.section}</td>
                <td className="mono">{r.key}</td>
                <td className="mono">{r.value}</td>
                <td className="num">{r.n ?? '–'}</td>
                <td className="wrap">{r.description}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </details>
  )
}

function Digest({ report }: { report: Report }): JSX.Element {
  const call = digestCall(report)
  const observed = observedLogo(report)
  const called = call.model ? modelLogo(report, call.model) : null
  const runner = call.runnerUp ? modelLogo(report, call.runnerUp) : null
  const maxBits = Math.max(
    1,
    ...[observed, called ?? [], runner ?? []].flat().map((c) => c.bits)
  )
  const bg = backgroundWords(value(report, 'run', 'background'))
  const tagMin = value(report, 'run', 'tag_min')
  const hasBg = section(report, 'background').length > 0
  const nocall = section(report, 'nocall')
  const nC = num(value(report, 'count', 'n_c'))
  const nN = num(value(report, 'count', 'n_n'))
  const filtered = report.rows.find((r) => r.section === 'count' && r.key === 'tags_filtered')?.n ?? null
  return (
    <section className="dg-block card" aria-labelledby="dg-digest">
      <Heading id="dg-digest" title="Protease" report={report} help="digest-protease" />
      <dl className="headline stats">
        {call.status === 'call' ? (
          <>
            <Stat label="Protease call" big>
              {call.model}
              {call.cls && call.cls !== call.model && <span className="rank">{call.cls}</span>}
            </Stat>
            {call.runnerUp && (
              <Stat label="Runner-up, other enzyme class">
                {call.runnerUp}
                {call.runnerUpClass && call.runnerUpClass !== call.runnerUp ? ` (${call.runnerUpClass})` : ''}
              </Stat>
            )}
            {call.margin != null && <Stat label="Lead over runner-up (log-likelihood per tag end)">{fmt(call.margin, 4)}</Stat>}
          </>
        ) : call.status === 'no_call' ? (
          <>
            <Stat label="Protease call" big>
              No call
            </Stat>
            <Stat label="Reason">
              {call.reason ? reasonWords(call.reason) : 'not stated'}
              {call.fired.length > 1 && (
                <> · also {call.fired.filter((f) => f !== call.reason).map(reasonWords).join(', ')}</>
              )}
            </Stat>
          </>
        ) : (
          <Stat label="Protease call">The report has no call rows.</Stat>
        )}
        {/* The digest filter's count: the tags the call reads (moved from
            the Overview, round 10). */}
        {filtered != null && <Stat label="Tags E ≤ 1">{fmt(filtered)}</Stat>}
        {(nC != null || nN != null || call.usesNterm != null) && (
          <Stat label="Tag ends used">
            {[nC != null && `${fmt(nC)} C`, nN != null && `${fmt(nN)} N`].filter(Boolean).join(' · ')}
            {call.usesNterm === false && <span className="sub">N end not used</span>}
          </Stat>
        )}
      </dl>
      {call.status === 'no_call' && call.reason && REASON[call.reason] && (
        <p className="sub">
          <HelpLink to={`faq-digest-${call.reason}`}>What this no-call means, and what to do</HelpLink>
        </p>
      )}
      {call.unknown.length > 0 && (
        <div className="caveat">Could not check: {call.unknown.map((k) => UNCHECKED[k] ?? k).join('; ')}.</div>
      )}
      <div className="logo-row">
        {observed.some((c) => c.letters.length) && (
          <div className="logos">
            <SequenceLogo title="Observed" columns={observed} maxBits={maxBits} showN />
            {called && <SequenceLogo title={`Called: ${call.model}`} columns={called} maxBits={maxBits} />}
            {runner && <SequenceLogo title={`Runner-up: ${call.runnerUp}`} columns={runner} maxBits={maxBits} />}
            <LogoLegend />
            <p className="footnote">
              Each column is one position around the cut: P4 to P1 are the last four residues before it, P1′ to P4′
              the first four after it. The height of a stack shows how far that position differs from the background
              {bg ? ` (${bg})` : ''}
              {hasBg ? '' : ' (the report carries none, so a uniform one is used)'}. Each letter&apos;s height is its share
              at that position, so the largest letter is the most common residue. Positions before the cut are
              compared with the C-terminal background, positions after it with the N-terminal one. Observed columns
              are corrected for the pattern a small sample shows by chance. Columns with fewer than{' '}
              {tagMin ?? 'the minimum of'} tag ends are grey, and so are the P′ columns when the call does not use the
              N end. Model logos show what each protease predicts, before mixing with the background.
              {call.model && !called && ' The report carries no model distributions, so the model logos are not drawn.'}{' '}
              <HelpLink to="digest-logo">About the logos</HelpLink>
            </p>
          </div>
        )}
        <Sentences
          rows={[
            // Not the lines that restate the call (its model, its class), nor
            // those the Reason figure states already: the first rule's id
            // ("The first no-call rule that applies is low_resolution.") and
            // the sentences of the rules it names.
            // The status sentence of a no call ("No protease is called: the
            // fragment tolerance is in Da, ...") restates the Reason figure too.
            ...section(report, 'call').filter(
              (r) =>
                !['model', 'class', 'runner_up_class', 'reason'].includes(r.key) &&
                !(r.key === 'status' && call.status === 'no_call' && !!call.reason && !!REASON[call.reason])
            ),
            ...nocall.filter((r) => r.value !== 'no' && !(call.status === 'no_call' && call.fired.includes(r.key) && REASON[r.key])),
            ...section(report, 'count'),
            ...section(report, 'share')
          ]}
        />
      </div>
      <RawRows report={report} />
    </section>
  )
}

function Label({ report }: { report: Report }): JSX.Element {
  const labels = labelFindings(report)
  const heavy = section(report, 'heavy')
  // Counts only, as the report gives them: a label with tag ends is named,
  // to be compared with the chance count 0.5 Da above it, in the column below.
  const seen = labels.filter((l) => (l.count ?? 0) > 0)
  const lowRes = value(report, 'run', 'low_resolution') === 'yes'
  // The CLI's label call leads (SILAC, a kit, label-free, or no call); the
  // isobaric tag-end counts below are its evidence, not a call of their own.
  const call = labelCall(report)
  return (
    <section className="dg-block card" aria-labelledby="dg-label">
      <Heading id="dg-label" title="Labels" report={report} help="digest-labels" />
      {(call.state === 'call' || call.state === 'no_call') && (
        <div className="chip-line label-call">
          {call.state === 'call' ? (
            <span className={`chip ${call.label === 'label-free' ? 'ok' : 'warn'}`}>
              Label call: {call.label === 'label-free' ? 'none (label-free)' : call.label}
            </span>
          ) : (
            <span className="chip">No label call</span>
          )}
          <span className="muted">{call.why}</span>
        </div>
      )}
      {labels.length > 0 && (call.state === 'call' || call.state === 'no_call') && <h4 className="dg-sub">Isobaric tag ends</h4>}
      {labels.length > 0 && (
        <div className="chip-line">
          {seen.length === 0 && lowRes ? (
            // At a tolerance in Da the label windows do not hold: no count
            // of 0 reads as a verified "unlabelled".
            <>
              <span className="chip">Not assessable (tolerance in Da)</span>
              <span className="muted">{labels.map((l) => l.label).join(', ')}: 0 tag ends each.</span>
            </>
          ) : seen.length === 0 ? (
            <>
              <span className="chip ok">No label tag ends</span>
              <span className="muted">{labels.map((l) => l.label).join(', ')}: 0 tag ends each.</span>
            </>
          ) : (
            <>
              <span className="chip warn">Tag ends at {seen.map((l) => l.label).join(', ')}</span>
              <span className="muted">
                Counts at 0.5 Da above each label mass show how many ends match by chance; a real label clearly
                exceeds them.
              </span>
            </>
          )}
        </div>
      )}
      {/* Said once: the call line names the reason when there is one. */}
      {lowRes && call.state !== 'call' && call.state !== 'no_call' && (
        <div className="caveat">The fragment tolerance is in Da, so the label windows do not hold.</div>
      )}
      {labels.length > 0 && (
        <table className="taxa narrow">
          <thead>
            <tr>
              <th scope="col">Label</th>
              <th scope="col" className="num">Tag ends</th>
              <th scope="col" className="num">Chance (0.5 Da above)</th>
              <th scope="col" className="num">Share of tags</th>
            </tr>
          </thead>
          <tbody>
            {labels.map((l) => (
              <tr key={l.label}>
                <td>{l.label}</td>
                <td className="num">{fmt(l.count)}</td>
                <td className="num dim">{fmt(l.background)}</td>
                <td className="num">{pct(l.share)}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      {heavy.length > 0 && (
        <table className="taxa narrow">
          <thead>
            <tr>
              <th scope="col">Heavy SILAC label (Lys8, Arg10)</th>
              <th scope="col" className="num">Value</th>
            </tr>
          </thead>
          <tbody>
            {heavy.map((h) => (
              <tr key={h.key}>
                <td>{HEAVY[h.key] ?? h.key}</td>
                <td className="num">{heavyValue(h.key, h.value)}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      <Sentences rows={[...section(report, 'nlabel').filter((x) => x.key.endsWith('.share')), ...heavy.filter((x) => x.key === 'gate')]} />
      <RawRows report={report} />
    </section>
  )
}

function MassGap({ report }: { report: Report }): JSX.Element {
  const [all, setAll] = useState(false)
  const bins = gapHistogram(report)
  const shown = topBins(bins, all ? null : BIN_LIMIT)
  // The zero bin holds most spectra; scale the bars to the largest shifted
  // bin so the others stay visible, and mark the bins that run off the scale.
  // Shifted means more than twice the window from zero, as the CLI counts it.
  const w = num(value(report, 'run', 'window_da')) ?? 0.02
  const shiftedAt = 2 * w
  const shifted = bins.filter((b) => Math.abs(b.gap) > shiftedAt)
  const maxS = Math.max(1, ...(shifted.length ? shifted : bins).map((b) => b.spectra))
  const clipped = shown.some((b) => b.spectra > maxS)
  const peaks = gapPeaks(report)
  const cys = section(report, 'cys')
  const top = section(report, 'top')
  const silac = value(report, 'silac', 'call')
  const alk = alkylation(report)
  return (
    <section className="dg-block card" aria-labelledby="dg-gap">
      <Heading id="dg-gap" title="Precursor mass gaps" report={report} help="digest-gaps" />
      {top.length > 0 && (
        <div className="sub">
          Most frequent modifications: {top.map((t) => t.value).join(', ')}
          {silac && <> · SILAC: {silac}</>}
        </div>
      )}
      <Sentences rows={[...section(report, 'combo'), ...cys.filter((c) => c.value !== '0'), ...section(report, 'silac').slice(0, 1)]} />
      {bins.length > 0 && <GapHistogram bins={bins} />}
      {bins.length > 0 && (
        <>
          <table className="taxa narrow gaps">
            <caption>
              Gap distribution{bins.length > shown.length ? `: the ${shown.length} fullest of ${fmt(bins.length)} bins` : ''}
              {shifted.length > 0 && shifted.length < bins.length ? `; bars scaled to the largest bin beyond ±${fmt(shiftedAt, 4)} Da` : ''}
              {clipped ? '; ⫽ marks a bar cut off at that scale' : ''}
            </caption>
            <thead>
              <tr>
                <th className="num">gap (Da)</th>
                <th className="num">spectra</th>
              </tr>
            </thead>
            <tbody>
              {shown.map((b, i) => (
                // A hand-edited report can repeat a gap; the index keeps the rows apart.
                <tr key={`${b.key}#${i}`}>
                  <td className="num">{b.key}</td>
                  <td className="num bar-cell">
                    <span className="minibar" style={{ width: `${Math.min(100, Math.round((b.spectra / maxS) * 100))}%` }} />
                    <span className="v">
                      {b.spectra > maxS && (
                        <span className="clip" title="The bar is cut off: it runs past the scale of the shifted bins.">
                          ⫽{' '}
                        </span>
                      )}
                      {fmt(b.spectra)}
                    </span>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
          <div className="row tight">
            {bins.length > BIN_LIMIT && (
              <button className="link" onClick={() => setAll((a) => !a)}>
                {all ? `Show the ${BIN_LIMIT} fullest bins` : `Show all ${fmt(bins.length)} bins`}
              </button>
            )}
            <ExportShown
              spec={{ name: exportName(report.path, 'gaps_shown'), protect: [report.path], head: ['gap_da', 'spectra'], row: (i) => [shown[i].key, String(shown[i].spectra)] }}
              ids={() => shown.map((_, i) => i)}
            />
          </div>
        </>
      )}
      {peaks.length > 0 && (
        <ExportShown
          label="Export peaks…"
          spec={{
            name: exportName(report.path, 'peaks'),
            protect: [report.path],
            head: ['gap_da', 'spectra', 'explained_by', 'alternatives', 'context'],
            row: (i) => [peaks[i].delta == null ? '' : String(peaks[i].delta), peaks[i].spectra == null ? '' : String(peaks[i].spectra), peaks[i].explainedBy, peaks[i].alternatives.join(', '), peaks[i].context]
          }}
          ids={() => peaks.map((_, i) => i)}
        />
      )}
      {peaks.length > 0 && (
        <table className="taxa narrow">
          <thead>
            <tr>
              <th scope="col" className="num">Gap (Da)</th>
              <th scope="col" className="num">Spectra</th>
              <th scope="col">Explained by</th>
              <th scope="col">Alternatives</th>
              <th scope="col">Context</th>
            </tr>
          </thead>
          <tbody>
            {peaks.map((p) => (
              <tr key={p.index}>
                <td className="num">{signedDa(p.delta)}</td>
                <td className="num">{fmt(p.spectra)}</td>
                <td className={p.explainedBy === 'none' ? 'dim' : ''}>{p.explainedBy}</td>
                <td className="dim alts" title={p.alternatives.join(', ')}>
                  {p.alternatives.slice(0, ALT_SHOWN).join(', ')}
                  {p.alternatives.length > ALT_SHOWN && ` +${p.alternatives.length - ALT_SHOWN} more`}
                </td>
                <td className="dim">{p.context}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      {alk && (
        <div className="chip-line">
          <span className={alk.count > 0 ? 'chip ok' : 'chip'}>
            {alk.count > 0 ? `Cysteine alkylation: ${alk.name}` : 'No cysteine alkylation gap'}
          </span>
          <span className="muted">
            {alk.count > 0
              ? `${fmt(alk.count)} of the ${fmt(alk.placed)} spectra placed in a database peptide`
              : `none of the ${fmt(alk.placed)} spectra placed in a database peptide has an alkylation gap`}
          </span>
        </div>
      )}
      <RawRows report={report} />
    </section>
  )
}

/// The Cys alkylation the gaps point to: the cys row with the most spectra,
/// out of the placed spectra the section counts. null without a cys section.
function alkylation(r: Report): { name: string; count: number; placed: number } | null {
  const rows = section(r, 'cys')
  const placed = num(value(r, 'cys', 'spectra'))
  if (!rows.length || placed == null) return null
  let best = { name: '', count: 0 }
  for (const x of rows) {
    if (x.key === 'spectra' || x.key === 'zero_bin') continue
    const n = num(x.value) ?? 0
    if (n > best.count) best = { name: x.key, count: n }
  }
  return { ...best, placed }
}

const MAX_COLS = 72
/// The gaps in whole-Da steps (wider when the range is wide), as columns. The
/// range holds the central 98% of the spectra and 0, so a few far gaps do not
/// squeeze the rest into one column; what lies outside is counted in the
/// caption. The bin around 0 holds most spectra: the bars are scaled to the
/// fullest other bin, and the 0 bin is drawn cut at that height with its count.
function GapHistogram({ bins }: { bins: GapBin[] }): JSX.Element {
  const total = bins.reduce((n, b) => n + b.spectra, 0)
  const quantile = (q: number): number => {
    let seen = 0
    for (const b of bins) {
      seen += b.spectra
      if (seen >= q * total) return b.gap
    }
    return bins[bins.length - 1].gap
  }
  const lo = Math.min(0, Math.round(quantile(0.01)))
  const hi = Math.max(0, Math.round(quantile(0.99)))
  const step = Math.max(1, Math.ceil((hi - lo + 1) / MAX_COLS))
  const n = Math.floor((hi - lo) / step) + 1
  const cols = Array.from({ length: n }, (_, i) => ({ from: lo + i * step, spectra: 0 }))
  let outside = 0
  for (const b of bins) {
    const g = Math.round(b.gap)
    if (g < lo || g > lo + n * step - 1) outside += b.spectra
    else cols[Math.floor((g - lo) / step)].spectra += b.spectra
  }
  const zero = cols.findIndex((c) => c.from <= 0 && 0 < c.from + step)
  const others = cols.filter((_, i) => i !== zero)
  const scale = Math.max(1, ...(others.some((c) => c.spectra > 0) ? others : cols).map((c) => c.spectra))
  const top = cols
    .map((c, i) => ({ ...c, i }))
    .filter((c) => c.i !== zero && c.spectra > 0)
    .sort((a, b) => b.spectra - a.spectra)
    .slice(0, 3)
  const peakAt = new Set(top.map((c) => c.i))
  const da = (v: number): string => (v > 0 ? `+${v}` : v < 0 ? `−${-v}` : '0')
  const at = (c: { from: number }): string => (step === 1 ? da(c.from) : `${da(c.from)} to ${da(c.from + step - 1)}`)
  // Axis labels by priority, each far enough from the ones already placed
  // to stay legible: 0, the peaks, then the two ends.
  const ticks: number[] = []
  for (const i of [zero, ...top.map((c) => c.i), 0, n - 1]) {
    if (i >= 0 && ticks.every((t) => Math.abs(t - i) >= Math.max(1, n * 0.12))) ticks.push(i)
  }
  const summary =
    `Spectra by precursor minus peptide mass, ${step === 1 ? 'in 1 Da steps' : `in ${step} Da steps`} from ${da(lo)} to ${da(lo + n * step - 1)} Da` +
    (zero >= 0 ? `: ${fmt(cols[zero].spectra)} at ${at(cols[zero])}${cols[zero].spectra > scale ? ' (bar cut)' : ''}` : '') +
    (top.length ? `; next ${top.map((c) => `${at(c)} (${fmt(c.spectra)})`).join(', ')}` : '') +
    (outside > 0 ? `; ${fmt(outside)} outside this range` : '')
  return (
    <figure className="gap-hist">
      <figcaption>
        Spectra placed in a database peptide, by precursor − peptide mass (Da)
        {zero >= 0 && cols[zero].spectra > scale ? '; the 0 bin is cut and labelled' : ''}
        {outside > 0 ? `; ${fmt(outside)} beyond ${da(lo)} to ${da(lo + n * step - 1)} Da are not drawn` : ''}
      </figcaption>
      <div className="hist" role="img" aria-label={summary} style={{ gridTemplateColumns: `repeat(${n}, minmax(0, 1fr))` }}>
        {cols.map((c, i) => {
          const cut = c.spectra > scale
          const h = Math.min(100, (c.spectra / scale) * 100)
          return (
            <div
              key={c.from}
              className={`bar${i === zero || peakAt.has(i) ? ' peak' : ''}${cut ? ' cut' : ''}`}
              style={{ height: `${c.spectra > 0 ? Math.max(h, 2) : 0}%` }}
              title={`${at(c)} Da: ${fmt(c.spectra)} spectra`}
            >
              {cut && <span className="cut-label">{fmt(c.spectra)}</span>}
            </div>
          )
        })}
      </div>
      <div className="hist-axis" aria-hidden="true">
        {ticks.map((i) => (
          <span key={i} style={{ left: `${((i + 0.5) / n) * 100}%` }}>
            {step === 1 || i === zero ? da(i === zero ? 0 : cols[i].from) : da(cols[i].from + Math.floor(step / 2))}
          </span>
        ))}
      </div>
    </figure>
  )
}

// What a call of each source has been tested on (doc/ALKYLATION-REPORT.md,
// "What a call means"). The held-out test ran on report format 2; format 3
// (alias check, per-vote twin guard, conflicts in the share) and format 4
// (immonium rule) changed the votes and were not tested again, so a later
// report names the format the result belongs to.
const TAG_HELD_OUT = '40 of 57 runs called, 37 right, at tag length 4 and Extension 6'
function tagTested(format: number | null): string {
  if (format == null || format <= 2)
    return `Tag call: passed a held-out test at the margin (${TAG_HELD_OUT}); a call to check, not a setting to copy.`
  return `Tag call: its held-out test passed at the margin on report format 2 (${TAG_HELD_OUT}); this report is format ${format}, whose voting rules were not tested again: a call to check, not a setting to copy.`
}
const PLACEMENT_UNTESTED = 'Not validated on held-out data: a call to check, not a setting to copy.'

/// The alkylation report (-alkylation_out): the reagent called, or why no
/// call was made. Format 2 reads the call off the tags (their votes), with a
/// database also from the placements (source); format 1 from placements on
/// a shipped proteome or the FASTA given (spectra with one cysteine).
function Alkylation({ report, title = 'Alkylation' }: { report: Report; title?: string }): JSX.Element {
  const c = alkylationCall(report)
  const db = value(report, 'alk_run', 'database')
  const fromTags = c.source === 'tags' || c.source === 'tags+placement'
  const p = c.placement
  const reagentOf = (r: string | undefined): string | undefined => (r === 'none' ? 'none (not alkylated)' : r)
  return (
    <section className="dg-block card" aria-labelledby="dg-alk">
      <Heading id={title === 'Alkylation' ? 'dg-alk' : 'dg-alkt'} title={title} report={report} help="digest-gaps" />
      <dl className="stats">
        <Stat label={c.status === 'call' ? 'Reagent' : 'No call'} big>
          {c.status === 'call'
            ? reagentOf(c.reagent)
            : c.reason === 'alias_needs_database'
              ? CANDIDATE_NOTE(c.candidate ?? 'a reagent')
              : alkylationReason(c.reason, c.source)}
        </Stat>
        {c.binned != null && <Stat label={fromTags ? 'Votes from tags' : 'Spectra with one cysteine'}>{fmt(c.binned)}</Stat>}
        {c.share != null && c.status === 'call' && <Stat label="Share">{pct(c.share)}</Stat>}
        {p && (
          <Stat label="Placement call">
            {p.status === 'call' ? `${reagentOf(p.reagent)}${p.binned != null ? ` (${fmt(p.binned)} spectra with one cysteine)` : ''}` : `no call: ${alkylationReason(p.reason)}`}
          </Stat>
        )}
        {db && <Stat label="Database">{db}</Stat>}
      </dl>
      {c.reason === 'alias_needs_database' && (
        <p className="hint" data-testid="alk-candidate-hint">
          {c.candidate ?? 'This reagent'}&apos;s cysteine has the mass of two residues (carbamidomethyl C = C + G,
          propionamide C = A + C), so no spectrum tells them apart without a protein database.{' '}
          {c.databaseSource && c.databaseSource !== 'none'
            ? `The placements on the database do not confirm it (${alkylationReason(p?.reason)}).`
            : `To confirm it, ${CANDIDATE_HINT}.`}
        </p>
      )}
      <p className="hint">
        {c.source === 'tags'
          ? tagTested(c.format)
          : c.source === 'tags+placement'
            ? `${tagTested(c.format)} The placement call is not validated and the combination is a rule of this version.`
            : PLACEMENT_UNTESTED}
      </p>
      <RawRows report={report} />
    </section>
  )
}

/// A key per Report object: the table under it is read again when the
/// report was (Open report… on the same path, a run that rewrote it).
const reportKeys = new WeakMap<Report, number>()
let reportKeyNext = 0
function reportKey(r: Report): string {
  if (!reportKeys.has(r)) reportKeys.set(r, ++reportKeyNext)
  return `${r.path}#${reportKeys.get(r)}`
}

/// The verdicts of the precursor charge check, in words (B-1).
const VERDICT_WORDS: Record<string, string> = {
  agree: 'agree with the charge evidence',
  disagree: 'disagree with the charge evidence',
  ambiguous: 'two close charges supported, neither the header one',
  nocall: 'no charge evidence either way'
}

/// The precursor charge check (-check_header_out): the verdicts counted,
/// and the table itself, with its export (B-1).
function ChargeCheck({ report }: { report: Report }): JSX.Element {
  const total = num(value(report, 'count', 'spectra')) ?? 0
  const verdicts = section(report, 'verdict')
  return (
    <section className="dg-block card" aria-labelledby="dg-charge">
      <Heading id="dg-charge" title="Precursor charge check" report={report} help="files-outputs" />
      <p className="hint">
        Each MS2 spectrum&apos;s precursor charge, as the file states it, against the charge its peaks support (complement
        pairs, the MS1 isotope spacing). The tagged charge column says which charges each spectrum was tagged at. Experimental.
      </p>
      <table className="taxa narrow" aria-label="Precursor charge verdicts">
        <thead>
          <tr>
            <th scope="col">Verdict</th>
            <th scope="col" className="num">Spectra</th>
            <th scope="col" className="num">Share</th>
          </tr>
        </thead>
        <tbody>
          {verdicts.map((v) => (
            <tr key={v.key}>
              <td>
                {v.key} <span className="muted">{VERDICT_WORDS[v.key] ? `(${VERDICT_WORDS[v.key]})` : ''}</span>
              </td>
              <td className="num">{fmt(num(v.value))}</td>
              <td className="num">{total ? pct((num(v.value) ?? 0) / total) : '–'}</td>
            </tr>
          ))}
        </tbody>
      </table>
      <details className="raw">
        <summary>All {fmt(total)} spectra</summary>
        {/* Read again for each report read (a file rewritten at one path). */}
        <ReportTable key={reportKey(report)} kind="generic" title="Precursor charge per spectrum" path={report.path} />
      </details>
    </section>
  )
}

export default function DigestPanel({ reports: listed, errors: listedErrors, onOpen, extra = [], gen }: Props): JSX.Element {
  const more = useExtraReports(extra.filter((f) => !listed.some((r) => r.path === f.path)), gen)
  const reports = [...listed, ...more.reports]
  const errors = [...listedErrors, ...more.errors]
  const by = (k: Report['kind']): Report | undefined => reports.find((r) => r.kind === k)
  const d = by('digest')
  const l = by('label')
  const m = by('massgap')
  const a = by('alkylation')
  // B-1: the database-free alkylation report, as a section of its own
  // (the full alkylation report holds the same tag call: then it is a file
  // to show in the file manager), and the precursor charge check.
  const at = by('alkylationTags')
  const ch = by('chargeCheck')
  const shown = [d, l, a, at, m, ch].filter((r): r is Report => !!r)
  const onlyCharge = shown.length > 0 && shown.every((r) => r === ch)
  return (
    <div className="digest">
      {/* The tab's title row, as every report tab has (round 4, 19). */}
      {shown.length > 0 && (
        <ReportHeader title={onlyCharge ? 'Precursor charge check' : 'Digest and labels'} paths={shown.map((r) => r.path)} />
      )}
      {errors.map((e) => (
        <p className="warn" key={e} role="alert">
          {e}
        </p>
      ))}
      {shown.length === 0 && errors.length === 0 && (
        <div className="empty-state">
          <h2>No digest or label report</h2>
          <p>
            The Digest, Label, Mass-gap and Alkylation reports appear here after a run that writes them: check them in
            Outputs &amp; run of Characterize a run (or under Settings › Advanced, Other analyses).
          </p>
          <div className="row-actions">
            <button className="secondary" onClick={onOpen}>
              Open a report…
            </button>
            <HelpLink to="faq-digest-empty">How to write them</HelpLink>
          </div>
        </div>
      )}
      {d && <Digest report={d} />}
      {l && <Label report={l} />}
      {a && <Alkylation report={a} />}
      {at && !a && <Alkylation report={at} title="Alkylation from tags" />}
      {at && a && <ProductFiles files={[{ label: 'Alkylation from tags', path: at.path, note: 'The tag call of the alkylation report above, written on its own.', openable: false }]} label="Alkylation from tags" />}
      {m && <MassGap report={m} />}
      {ch && <ChargeCheck report={ch} />}
      {shown.length > 0 && (
        <button className="secondary" onClick={onOpen}>
          Open another report…
        </button>
      )}
    </div>
  )
}
