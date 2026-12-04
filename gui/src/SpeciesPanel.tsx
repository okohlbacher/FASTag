import { useMemo, useState, type JSX, type ReactNode } from 'react'
import type { SpeciesReport, Taxon } from './types'
import { baseName, fmt, fmtQ } from './digestReport'
import { IconFlag, IconWarning } from './icons'
import { DA_SPECIES_CAVEAT, DECOY_CALL } from './results/overview'
import { SPECIES_MIN_SPECTRA, reportLowEvidence, speciesLowEvidence } from './results/speciesRule'
import { ExportShown, exportName } from './results/exportRows'
import { EValue } from './ResultsTable'
import ReportHeader from './results/ReportHeader'
import { HelpLink } from './help/HelpLink'
import { rankedBy, tiedLeaders } from './results/calls'
import { commonName } from './results/commonNames'

// Genera that turn up in almost any LC-MS/MS run regardless of the sample:
// porcine trypsin, bovine serum, keratin from handling. Flagged so a user does
// not read a reagent as a finding. A hint, never a verdict -- these are also
// perfectly valid samples.
const CONTAMINANT: Record<string, string> = {
  Sus: 'porcine trypsin',
  Bos: 'bovine serum / BSA',
  Oryctolagus: 'common reagent source',
  Gallus: 'common reagent source',
  Ovis: 'common reagent source',
  Equus: 'common reagent source',
  Homo: 'keratin / handling (or the sample itself)'
}

// fmtQ (digestReport.ts): null is the CLI's NA (1.12 #10, -species_orientation
// both). The analytic q-value is withheld there, so it is shown as
// uncalibrated, never as q = 1.

interface Props {
  report: SpeciesReport | null
  enabled: boolean
  tooShort: { reach: number; k: number; option: string } | null
  contributed: number | null
  totalMs2: number | null
  /// The form has species on although the run shown had it off: the switch
  /// the off message points to is already set, so say to run again instead.
  formOn?: boolean
  /// The input of the run shown, for that message.
  runInput?: string
  /// Tag rows read as c/z ions the report left out (it counts b/y only).
  czExcluded?: number | null
  /// The run's fragment tolerance when it is in Da (daSpeciesTolerance):
  /// the ranking is shown under the Overview's caveat, its top name muted.
  daTolerance?: number | null
  /// The tolerance in Da is that of the ion-trap MS2 only (Tolerance by
  /// analyser): how many of the MS2 it applies to, for the banner.
  daShare?: { tol: number; itms: number; of: number }
  /// The run's fragment tolerance is not known: a tolerance in Da cannot be
  /// ruled out, so no taxon is singled out.
  tolUnknown?: boolean
  /// The species evidence cutoff of the run (overview speciesMinSpectra):
  /// fewer spectra with taxon evidence read as too little evidence (C2).
  minSpectra?: number
}

/// The decoy call's status in words.
const CALL_WORDS: Record<string, string> = { present: 'called present', no_call: 'no call', not_detected: 'not detected' }

/// Why a c/z run's species report is sparse: said on the tab.
function CzNote({ n }: { n: number | null | undefined }): JSX.Element | null {
  if (!n) return null
  return (
    <p className="caveat" role="note">
      {n.toLocaleString('en-US')} tag rows read as c/z ions were left out: the species report counts b/y tags only,
      so a run read as c/z (Ion series “cz” or “auto”) has fewer species tags.
    </p>
  )
}

/// The caveat of a fragment tolerance in Da: on the ranking and on an empty report.
function DaBanner({ tol, share, children }: { tol: number | null | undefined; share?: { tol: number; itms: number; of: number }; children: ReactNode }): JSX.Element | null {
  if (tol == null) return null
  return (
    <p className="banner warn" role="note">
      <IconWarning />
      <span>
        <strong>Unreliable here.</strong>{' '}
        {share
          ? `${share.itms.toLocaleString('en-US')} of ${share.of.toLocaleString('en-US')} MS2 spectra were ion-trap spectra, tagged at ${fmt(share.tol)} Da`
          : `The fragment tolerance is ${fmt(tol)} Da`}
        : {DA_SPECIES_CAVEAT}. {children}
      </span>
    </p>
  )
}

export default function SpeciesPanel({
  report,
  enabled,
  tooShort,
  contributed,
  totalMs2,
  formOn,
  runInput,
  czExcluded,
  daTolerance,
  daShare,
  tolUnknown = false,
  minSpectra = SPECIES_MIN_SPECTRA
}: Props): JSX.Element {
  // The table's order: the report's (the ranking) or by q-value (C2).
  const [byQ, setByQ] = useState(false)
  const order = useMemo(() => {
    const ids = report ? report.taxa.map((_, i) => i) : []
    if (!byQ || !report) return ids
    const q = (i: number): number => report.taxa[i].q ?? Infinity
    return ids.sort((a, b) => q(a) - q(b) || a - b)
  }, [report, byQ])
  if (!enabled && formOn) {
    return (
      <div className="empty">
        The last run{runInput ? <> (<span className="mono">{baseName(runInput)}</span>)</> : null} did not detect species;
        run again to detect them.
      </div>
    )
  }
  if (!enabled) {
    return (
      <div className="empty">
        Species detection is off. Turn on <strong>Species report</strong> under Outputs (or choose the Species workflow).{' '}
        <HelpLink to="faq-species-off">How to use it</HelpLink>
      </div>
    )
  }

  if (tooShort) {
    return (
      <div className="warn big">
        <strong>Tags are too short for the species reference.</strong>
        <p>
          Tags are at most {tooShort.reach} residues long, but the species reference stores protein pieces of{' '}
          {tooShort.k} residues, so no tag can be looked up and FASTag refuses the run. Raise{' '}
          <strong>{tooShort.option === 'tag_lengths' ? 'Tag lengths' : 'Seed length'}</strong> to {tooShort.k}, or set <strong>Extension</strong> so the tags grow to{' '}
          {tooShort.k}. <HelpLink to="faq-species-short">More</HelpLink>
        </p>
      </div>
    )
  }

  if (!report) return <div className="empty">Species results appear here after a run.</div>
  if (report.taxa.length === 0) {
    return (
      <div className="species">
        <ReportHeader title="Species" paths={[report.path]} />
        <CzNote n={czExcluded} />
        <DaBanner tol={daTolerance} share={daShare}>An empty report at this tolerance says nothing about the sample.</DaBanner>
        <div className="empty-state">
          <h2>No taxon in the report</h2>
          <p>
            No taxon met the report thresholds. The run completed; this does not establish that an organism is
            absent. <HelpLink to="faq-species-none">Possible causes</HelpLink>
          </p>
        </div>
      </div>
    )
  }

  const top = report.taxa[0]
  const hasCalls = report.taxa.some((t) => t.call !== undefined)
  // Without -species_deconvolve the CLI writes adjusted = observed for every
  // taxon, so nothing was subtracted and the wording must not say so.
  const deconvolved = rankedBy(report.taxa) === 'adjusted'
  // An exact tie on both sort keys is not a call: the order inside the tied
  // block is only the CLI's taxid order (the digest call treats it the same).
  const tied = tiedLeaders(report.taxa)
  // rel. follows the ranking (adjusted), so the rank-1 taxon is 100%.
  const relBase = top.adjusted > 0 ? top.adjusted : 1
  const relOf = (t: Taxon): number => Math.min(100, Math.round((t.adjusted / relBase) * 100))
  const next = tied.length > 1 ? undefined : report.taxa[1]
  const pctSpectra =
    contributed != null && totalMs2 ? Math.round((contributed / totalMs2) * 1000) / 10 : null
  const counted = deconvolved ? 'adjusted' : 'observed'
  const da = daTolerance != null
  // C2: below the species evidence cutoff the ranking is no result, with or
  // without the decoy call's columns (the one rule, speciesRule.ts): the
  // log's count, else the MS2 spectra read as an upper bound on it.
  const lowEv = speciesLowEvidence(contributed, { species_call_min_units: minSpectra }, totalMs2)
  // The report's own few_spectra no call says the same without the log.
  const reportLow = !lowEv && reportLowEvidence(report, top.rank ?? 'genus')
  const low = !!lowEv || reportLow
  // The taxon with the lowest q-value, when it is not the first: on a
  // small run q is the better guide (README, Species).
  const qs = report.taxa.filter((t) => t.q != null)
  const bestQ = qs.length ? qs.reduce((a, b) => (b.q! < a.q! ? b : a)) : null
  // Only a single lowest q: a tie singles out no taxon. Never under a caveat
  // (too little evidence, a tolerance in Da, no log): a mark would read as a pick.
  const caveat = low || da || tolUnknown || (contributed == null && totalMs2 == null)
  const lowestQ = !caveat && bestQ && bestQ !== top && top.q != null && bestQ.q! < top.q && qs.filter((t) => t.q === bestQ.q).length === 1 ? bestQ : null
  return (
    <div className="species">
      <ReportHeader
        title="Species"
        paths={[report.path]}
       
        sub={
          <>
            {runInput && enabled && (
              <>
                Of <span className="mono" title={runInput}>{baseName(runInput)}</span> ·{' '}
              </>
            )}
            {top.rank && <>Rank {top.rank} · </>}
            {deconvolved ? 'Shared sequence subtracted' : 'No deconvolution'}
          </>
        }
      />
      <CzNote n={czExcluded} />
      {contributed == null && totalMs2 == null && (
        <p className="caveat" role="note" data-testid="species-no-log">
          {daTolerance != null
            ? 'The run\'s log is not at hand, so its species evidence is not known.'
            : 'The run\'s log is not at hand, so its species evidence and the tolerance its MS2 were tagged at are not known.'}{' '}
          Read the {hasCalls ? 'calls' : 'ranking'} with care.
        </p>
      )}
      {tolUnknown && daTolerance == null && !(contributed == null && totalMs2 == null) && (
        <p className="caveat" role="note" data-testid="species-tol-unknown">
          The fragment tolerance of this run is not known, so a tolerance in Da, at which {DA_SPECIES_CAVEAT}, cannot be ruled out. Read the{' '}
          {hasCalls ? 'calls' : 'ranking'} with care.
        </p>
      )}
      <DaBanner tol={daTolerance} share={daShare}>
        The ranking is shown, but do not read the top taxon as the sample&apos;s organism.
      </DaBanner>

      {low && (
        <p className="banner warn" role="note" data-testid="species-low-evidence">
          <IconWarning />
          <span>
            {lowEv ? (
              <>
                <strong>Too little evidence ({lowEv.atMost ? 'at most ' : ''}{lowEv.spectra.toLocaleString('en-US')} spectra).</strong>{' '}
                {lowEv.atMost ? `At most ${lowEv.spectra.toLocaleString('en-US')} spectra (the MS2 spectra read for tags) can have given` : `${lowEv.spectra.toLocaleString('en-US')} spectra gave`} taxon evidence, fewer than the {minSpectra.toLocaleString('en-US')} a species
                call needs.
              </>
            ) : (
              <>
                <strong>Too little evidence.</strong> The species call made no call for the whole run: too few spectra gave taxon evidence.
              </>
            )}{' '}
            The ranking below is shown for reference: do not read its first taxon as the sample&apos;s organism, nor
            choose a search database from it.
          </span>
        </p>
      )}
      <section className="cards" aria-label="Taxon ranking">
        <div className="card headline">
          <span className="card-label">Most spectra: a ranking, not a detection</span>
          <div className="call">
            <span className={`taxon${da || low ? ' muted' : ''}`} title={da ? 'Unreliable at a fragment tolerance in Da' : low ? 'Too little evidence for a result' : undefined}>{tied.length > 1 ? 'No single leader' : <TaxonName t={top} />}</span>
            {tied.length <= 1 && <Common t={top} />}
            {top.rank && <span className="rank">{top.rank} level</span>}
          </div>
          {tied.length > 1 && (
            <div className="sub">
              Tie between {tied.length} taxa: {tied.map((t) => t.name).join(', ')}
            </div>
          )}
          <div className="sub">
            {top.observed.toLocaleString('en-US')} spectra
            {deconvolved && <> · {top.adjusted.toLocaleString('en-US')} after subtracting shared sequence</>}
          </div>
          <div className="muted">
            Ranked first by {counted} spectra ·{' '}
            <span title={top.q === null ? Q_NA_TITLE : Q_TITLE}>q <QValue q={top.q} /></span>
            {next && (
              <>
                {' '}· next: <TaxonName t={next} />
                <Common t={next} /> at {relOf(next)} % of its evidence
              </>
            )}
          </div>
          <div className="caveat">
            {top.rank === 'species'
              ? 'Species names are not reliable: a reduced reference set and short tags cannot separate close relatives. Interpret the ranking at genus level.'
              : `${top.rank ? `${top.rank}-level ranking` : 'Ranking at an unstated rank'} — a reduced reference set and short tags cannot resolve species.`}
            {' '}Ranked evidence does not establish presence.{hasCalls && ` The Species call column says which taxa were ${DECOY_CALL}; that call is experimental and not calibrated.`}
            {lowestQ && (
              <>
                {' '}Lowest q-value: <TaxonName t={lowestQ} /> (q <QValue q={lowestQ.q} />, {lowestQ.observed.toLocaleString('en-US')} spectra), marked in the table.
              </>
            )}
          </div>
        </div>
        {contributed != null && (
          <div className="card evidence">
            <span className="card-label">Evidence</span>
            <span className="big">{contributed.toLocaleString('en-US')}</span>
            <span className="muted">
              {totalMs2 ? (
                <>
                  of {totalMs2.toLocaleString('en-US')} MS2 spectra ({pctSpectra} %) gave taxon evidence
                </>
              ) : (
                'spectra gave taxon evidence'
              )}
            </span>
          </div>
        )}
      </section>

      <div className="card table-card">
        <div className="dt-bar">
          <span className="muted">{byQ ? 'Sorted by q-value, smallest first' : `In the report's order: by ${counted} spectra`}</span>
          <ExportShown
            spec={{
              name: exportName(report.path, 'shown'),
              head: ['rank', 'taxid', 'name', 'observed', 'adjusted', 'qvalue', ...(hasCalls ? ['call', 'call_reason'] : [])],
              row: (i) => {
                const t = report.taxa[i]
                return [t.rank, String(t.taxid), t.name, String(t.observed), String(t.adjusted), t.q == null ? 'NA' : String(t.q), ...(hasCalls ? [t.call ?? '', t.callReason ?? ''] : [])]
              }
            }}
            ids={() => order}
          />
        </div>
        <table className="taxa">
          <caption>Taxa by {byQ ? 'q-value' : `${counted} spectra`}</caption>
          <thead>
            <tr>
              <th scope="col">Taxon</th>
              <th scope="col">Rank</th>
              {hasCalls && <th scope="col" title={`The optional species call: ${DECOY_CALL}, no call, or not detected. Experimental and not calibrated, separate from the ranking`}>Species call</th>}
              <th scope="col" className="rel-col" title={`Each taxon's ${counted} spectra as a share of the first taxon's; not a probability`}>Relative to top taxon</th>
              {/* The report's order is by the counted column (observed, or
                  adjusted when deconvolved): its heading holds the sort state. */}
              <th scope="col" className="num" aria-sort={!deconvolved && !byQ ? 'descending' : undefined} title={`Spectra whose best tag points to this taxon${deconvolved ? '' : ': the ranking\'s order'}`}>
                {deconvolved ? 'Observed' : (
                  <button type="button" className="th-sort" onClick={() => setByQ(false)}>
                    Observed
                  </button>
                )}
              </th>
              {deconvolved && (
                <th scope="col" className="num" aria-sort={!byQ ? 'descending' : undefined} title="Spectra left once sequence shared with stronger taxa is subtracted: the ranking's order">
                  <button type="button" className="th-sort" onClick={() => setByQ(false)}>
                    Adjusted
                  </button>
                </th>
              )}
              <th scope="col" className="num" title={Q_TITLE} aria-sort={byQ ? 'ascending' : undefined}>
                <button type="button" className="th-sort" onClick={() => setByQ(true)}>
                  q-value{byQ && <span aria-hidden="true"> ↑</span>}
                </button>
              </th>
            </tr>
          </thead>
          <tbody>
            {order.map((k) => report.taxa[k]).map((t: Taxon) => {
              // Keyed by genus: a species-rank row (Bos taurus) is flagged by its genus.
              const flag = CONTAMINANT[t.name.split(' ')[0]]
              // Relative evidence, normalized so the top is 100 %; not a probability.
              const rel = relOf(t)
              return (
                <tr key={t.taxid}>
                  <td>
                    <button
                      className="link"
                      title={`NCBI Taxonomy ${t.taxid}`}
                      onClick={() => window.fastag.openTaxon(t.taxid)}
                    >
                      <TaxonName t={t} />
                    </button>
                    <Common t={t} />
                    {flag && (
                      <span className="chip warn contam" title={`Common contaminant: ${flag}`}>
                        <IconFlag />
                        common contaminant<span className="sr-only">: {flag}</span>
                      </span>
                    )}
                  </td>
                  <td className="dim">{t.rank}</td>
                  {hasCalls && <td title={t.callReason?.replace(/_/g, ' ')}>{t.call ? (CALL_WORDS[t.call] ?? t.call.replace(/_/g, ' ')) : 'not reported'}</td>}
                  <td title={`${counted} spectra as a share of the top taxon`}>
                    <span className="relbar">
                      <span className="track">
                        <span className="minibar" style={{ width: `${rel}%` }} />
                      </span>
                      <span className="v">{rel} %</span>
                    </span>
                  </td>
                  <td className="num">{t.observed.toLocaleString('en-US')}</td>
                  {deconvolved && <td className="num">{t.adjusted.toLocaleString('en-US')}</td>}
                  <td className={t === lowestQ ? 'num' : 'num dim'} title={t.q === null ? Q_NA_TITLE : undefined}>
                    <QValue q={t.q} />
                    {t === lowestQ && <span className="chip lowest-q">lowest q</span>}
                  </td>
                </tr>
              )
            })}
          </tbody>
        </table>
      </div>

      <p className="footnote">
        {deconvolved ? (
          <>
            Ranked by the <em>adjusted</em> count — spectra remaining once sequence shared with other
            taxa has been subtracted.
          </>
        ) : (
          <>
            Ranked by observed spectra. Shared sequence was not subtracted, so close relatives share evidence
            with the top taxon; run again with <strong>Subtract shared evidence</strong> (Advanced › Species,
            advanced) to add an Adjusted column.
          </>
        )}{' '}
        Ranking by significance instead would favour a near neighbour, whose borrowed count is
        exactly what makes it significant. Relative values compare each taxon&apos;s {counted} spectra with the
        top taxon&apos;s (100 %); they are not probabilities. The q-value only helps sort the list. It is{' '}
        <em>not an error rate</em> you can rely on, because the background it assumes is approximate and spectra
        that mix two peptides can make a taxon look stronger than it is. “Common contaminant” marks genera that
        turn up in most runs, from reagents such as trypsin or serum, or from handling (keratin).{' '}
        <HelpLink to="species-limits">Limits of the ranking and optional calls</HelpLink>
      </p>
    </div>
  )
}

const Q_NA_TITLE =
  'With Tag orientation set to both no analytic background applies, so the q-value is NA. The optional decoy q-value and call of Presence call Decoy are experimental and also uncalibrated.'

const Q_TITLE =
  'q-value: how likely a count this high is by chance for this taxon, corrected for testing many taxa; smaller is stronger evidence. On a small run, where a large proteome can rank first on chance hits, it is the better guide (FASTag documentation); a near relative of the true taxon can have a small q too. Use it to compare taxa, not as an error rate.'

/// Genus and species names are italic, as taxonomy writes them.
function TaxonName({ t }: { t: Taxon }): JSX.Element {
  return t.rank === 'genus' || t.rank === 'species' ? <em>{t.name}</em> : <>{t.name}</>
}
/// The common name after a taxon (results/commonNames.ts), when it has one.
function Common({ t }: { t: Taxon }): JSX.Element | null {
  const c = commonName(t.name)
  return c ? <span className="common muted"> ({c})</span> : null
}

/// A q-value as the other tables write small values: 2.4 × 10⁻⁵ below
/// 0.001 (EValue), else as fmtQ writes it (uncalibrated, <1e-300, 0.012).
function QValue({ q }: { q: number | null }): JSX.Element {
  if (q === null || q === 0 || q >= 0.001) return <>{fmtQ(q)}</>
  return <EValue text={String(q)} />
}
