import type { HelpPage } from './content'
import { HelpLink as L } from './HelpLink'
import { HISTORY_USE_SETTINGS, groupOf } from './terms'
import { revealLabel } from '../app/paths'
import { humanName } from '../paramLayout'

// Guides for the result and batch workflows. Keep thresholds and action
// descriptions aligned with overview.ts, batchSummary.ts and ReconView.tsx.
export const WORKFLOWS: HelpPage = {
  id: 'workflows',
  title: 'Results and workflows',
  lead: <>Read a completed run, compare several files, and return to earlier work.</>,
  sections: [
    {
      id: 'workflow-overview',
      title: 'Overview: read the evidence first',
      body: (
        <>
          <p>
            <strong>Characterize a run</strong> opens Results on <strong>Overview</strong>. Start with the file
            name and counts, then read each result with the explanation beneath it. Characterize reads all spectra by
            default; when Spectra to read is set to a share, the figures describe the processed subset, not the whole
            input.
          </p>
          <ul>
            <li><strong>MS2 spectra</strong> counts spectra processed by the tagger. <strong>With any tag</strong> counts spectra with any reported tag, when the run recorded that count.</li>
            <li><strong>Tags</strong> is the tag count from FASTag&apos;s final log summary; one spectrum can contribute several tags.</li>
            <li><strong>No call</strong> means the report did not support a classification; read its reason. <strong>Not assessed</strong> means the necessary analysis or report is missing. <strong>Not checked</strong> means the relevant check was unavailable. None establishes absence.</li>
            <li><strong>Too little evidence</strong> replaces the top taxon on the Overview when fewer spectra carry taxon evidence than the species call needs (200 by default); the Species tab keeps the ranking, for reference, under that warning (see <L to="species-limits">Limits of the ranking</L>). The protease, label and alkylation calls use FASTag&apos;s own minimums and say no call with the reason.</li>
          </ul>
          <p>
            <strong>Suggested search settings</strong> labels the source of every value: <em>call</em>,{' '}
            <em>ranking</em>, <em>default</em>, <em>preset</em> or <em>as run</em>. For example, a suggested fixed
            Carbamidomethyl modification can be a default even when alkylation was not assessed. A ranking does
            not establish presence, and no database is suggested from a ranking. <strong>Variable modifications</strong> is always
            Oxidation (M) only, a default, not measured: FASTag does not suggest modifications from data (a run&apos;s mass
            shifts as search settings failed two held-out tests). Run the <strong>Mass-shift survey</strong> to see the shifts the sample carries; the row
            offers <strong>Choose a FASTA and run again</strong> (or <strong>Write these reports and run again</strong>), the
            action of the Mass shifts tab, for the run on screen. <strong>Copy</strong> copies these suggestions and their caveats; it does not
            configure a search engine or change Setup. Check them before using them elsewhere.
          </p>
          <p>
            A tile whose figure needs a report the run did not write can offer an <strong>Add … and run
            again</strong> button; it starts a new analysis with that report enabled.
            Adding a FASTA for mass gaps can also raise the extension so tags can reach the database&apos;s required
            length. Read any overwrite prompts carefully. For detail, open <L to="species">Species</L>,{' '}
            <L to="digest">Digest</L> or <L to="results">Tags</L>.
          </p>
        </>
      )
    },
    {
      id: 'workflow-batch',
      title: 'Batch: run and compare several files',
      body: (
        <>
          <ol>
            <li>In Setup, choose the task, then switch Inputs (step 2) to <strong>Batch</strong> and add files or a folder. Every workflow can run as a batch; <strong>Characterize a run</strong> is the usual survey. An SDRF file is optional.</li>
            <li>Use <strong>Add files…</strong> (in Inputs; <strong>Add…</strong> in the Batch view) to select files or <strong>Add folder…</strong> for the spectra files directly inside a folder. Check the common settings in Setup; each file runs in turn with those settings.</li>
            <li>Use <strong>Change…</strong> beside Output folder (Inputs) or <strong>Choose output folder…</strong> (Batch view) if results should go elsewhere, for example when the inputs are read-only. <strong>Beside inputs</strong> restores the usual location. Changing the folder affects pending or retried jobs; completed jobs keep their existing output paths.</li>
            <li>Each file is checked, and the checks show in Inputs under the list of files: fix what a blocking check names, and fix a red flag or choose <strong>Run anyway</strong> beside it. Wait until every file is checked: a file whose first check is still running when the batch starts is only checked to exist when its turn comes, so its red flags are not shown. A file that changes on disk is checked again; if it changed while the batch ran, the batch stops before it, and
            the remaining files run once it has been checked. <strong>Run N files</strong> in the action bar of Setup (filled on Outputs) or <strong>Run N remaining files</strong> in the Batch view continues the queue. <strong>Retry failed</strong> retries failed jobs; once only failed files are left, it takes Run&apos;s place. <strong>Stop…</strong>, in the run status at the top right, asks while a file is running: <strong>Stop after this file</strong>, <strong>Stop now</strong> or <strong>Keep running</strong> (after Stop after this file, <strong>Run the whole batch</strong> takes it back); none removes the results of completed jobs.</li>
            <li>After processing stops, click a completed file to open its results. Each file&apos;s <strong>Log</strong> shows its own messages.</li>
          </ol>
          <p>
            The <strong>Summary</strong> compares each file&apos;s results. Choose <strong>Show cutoffs and caveats</strong>{' '}
            to read the qualifications beneath the values. A ≠ mark means a call differs from its column&apos;s
            majority, not that the sample is wrong. A majority needs at least three jobs with calls and more than
            half of those calls agreeing. No calls, rankings without a presence call, insufficient evidence and
            jobs without reports do not vote. For example, two trypsin calls and one Lys-C call give a trypsin
            majority; one of each gives none.
          </p>
          <p>
            <strong>Export summary TSV…</strong> writes the table and its difference flags, under a name no file has yet. To compare sample
            annotations instead, see <L to="workflow-sdrf">SDRF comparison</L>. For a failed job, see{' '}
            <L to="faq-batch-failed">batch troubleshooting</L>.
          </p>
        </>
      )
    },
    {
      id: 'workflow-sdrf',
      title: 'SDRF: compare sample annotations',
      body: (
        <>
          <p>
            An <L to="gloss-sdrf">SDRF</L> (sample and data relationship format) is a table describing the samples and data files in an
            experiment. In <strong>Batch</strong>, choose <strong>Load SDRF…</strong> or drop an{' '}
            <code>.sdrf.tsv</code> file onto the window. The app matches inputs to <code>comment[data file]</code>{' '}
            and compares organism, cleavage agent, label, modifications, instrument and fragment tolerance.
            Missing columns or unmatched files are reported; they are not evidence of disagreement.
          </p>
          <table className="help-table">
            <thead><tr><th scope="col">Result</th><th scope="col">Meaning</th></tr></thead>
            <tbody>
              <tr><td>✓ consistent</td><td>The comparable values agree. “Consistent at genus” can match a Homo call to a Homo sapiens annotation; it does not establish the species.</td></tr>
              <tr><td>✗ differs</td><td>A reported result disagrees with an annotation. Inspect the file&apos;s results before proposing a correction.</td></tr>
              <tr><td>≠ run setting differs</td><td>A tolerance or fixed-modification setting differs. These are settings, not measurements, and produce no correction.</td></tr>
              <tr><td>~ present, not called</td><td>In a mixed-sample annotation, the organism appears below the top called genus. It is not treated as a correction.</td></tr>
              <tr><td>– no call / not in the SDRF</td><td>FASTag has no usable call, or the SDRF supplies no value to compare.</td></tr>
              <tr><td>? not checkable</td><td>The value cannot be interpreted or compared by this app.</td></tr>
            </tbody>
          </table>
          <p>
            A row marked <strong>consistent</strong> can have other fields that were not checked: it means the
            available comparisons agree. A row with <strong>nothing to compare</strong> has no such agreement to
            assess. For organisms, the comparison uses NCBI taxonomy and the top called genus; a lower-ranked
            relative is not interchangeable with that call.
          </p>
          <p>
            <strong>Export SDRF corrections TSV…</strong> writes proposed differences with their evidence for a
            curator to review, under a new file name, as every export needs; the original SDRF stays unchanged. <strong>Close SDRF</strong> removes it from the comparison;
            it does not delete the file.
          </p>
        </>
      )
    },
    {
      id: 'workflow-history',
      title: 'History: reopen or repeat a run',
      body: (
        <>
          <p>
            <strong>History</strong> lists runs started by this app, with their input, status, duration, tag count
            and output paths. It is a record of work, not a backup of the result files.
          </p>
          <p>
            Each row has <strong>Open</strong>; the other actions are under <strong>More</strong> (also from the
            keyboard: arrow keys to move, Enter to choose, Escape to close).
          </p>
          <ul>
            <li><strong>Open</strong> reads a completed run&apos;s output. <strong>{revealLabel()}</strong> shows it in the file manager. If it was moved or deleted, the recorded path cannot restore it.</li>
            <li><strong>Copy command</strong> copies the command recorded for that run, including its output paths.</li>
            <li><strong>{HISTORY_USE_SETTINGS}</strong> loads the recorded input, output and parameters into Setup without starting a run. Use <strong>Undo</strong> to restore the previous form. For a changed experiment, review these settings and choose new output paths before running.</li>
            <li><strong>Re-run</strong> starts the recorded setup, rather than your current Setup edits. Re-run checks the run again as it is now: it runs the checks of Setup&apos;s Run on the recorded settings and on the files as they are today (the input is there and can be read, the input check, settings FASTag would refuse, shipped data, no E-value cutoff and no tag limit). A check that blocks the run starts nothing: History says why in one line, and <strong>Open its settings in Setup</strong> shows the check with its fix. What Setup waits for is asked again before it starts, in one question with existing outputs to overwrite: red flags, and no E-value cutoff and no tag limit (the other warnings are listed there too, but are not asked about alone, as in Setup). An answer you gave for the original run is not reused. If the input changes, or the FASTag program is replaced, while you are asked, the re-run does not start and History says so.</li>
            <li><strong>Delete record</strong> removes the history entry after confirmation and keeps its files. A record may be retained when it is the only warning that a surviving output is incomplete; the message explains what needs attention.</li>
          </ul>
          <p>
            Failed, cancelled and interrupted runs are marked <strong>incomplete</strong> and do not offer the
            normal Open action. Run again to obtain complete results. Older records without saved parameters
            cannot offer {HISTORY_USE_SETTINGS} or Re-run. See <L to="faq-incomplete">incomplete output</L> for
            details of cleanup and inspection.
          </p>
        </>
      )
    },
    {
      id: 'workflow-run-qc',
      title: 'Run QC: describe one run',
      body: (
        <>
          <p>
            <strong>Run QC</strong> writes a QC report of one run and opens it in the <strong>QC</strong> tab: MS/MS
            counts and stated resolution by analyser (ion trap, Orbitrap, TOF), precursor charges, the isobaric kit (one kit, decided by the label mass on the tags where it
            can be; otherwise the kits the reporter channels allow) with the number of spectra that show each reporter channel,
            the SILAC labels (experimental), tag yield and redundancy, and the instrument model, serial number and start
            time the file records.
          </p>
          <p>
            <strong>Reading the QC tab.</strong> Tiles at the top give the headline: MS2 spectra,{' '}
            <strong>Strong tag (E ≤ 0.01)</strong> (the tag yield: the share of the MS2 with a{' '}
            <L to="gloss-strong-tag">strong tag</L>),
            instrument, isobaric kit, SILAC labels and redundancy. Small charts show the spread: spectra per MS level by analyser,
            precursor charges, resolution by m/z band, and the reporter ions (which MS2 can show them, and how often
            each channel is seen). Hover a mark, or focus a chart and use the arrow keys, to see its numbers; Table shows
            them as a table. When the label mass and the reporter channels disagree, the kit tile says Conflict, as a
            warning, and no kit is called; in the channel chart and its table, the channels the report does not count as
            seen are dimmed. Every other value of the report is under <strong>All values</strong>, with a filter.
          </p>
          <p>
            <strong>SILAC labels (experimental).</strong> The report names a label (Lys4, Arg6, Lys6, Lys8, Arg10) when
            light and heavy peptides elute together in the MS1 spectra more often than chance gives, and the MS2 spectra
            of the heavy ones confirm it. <strong>Not confirmed</strong> names labels whose pairs the MS2 spectra do not
            confirm. Dimethyl and mTRAQ labels, which have mass differences of the same size,
            can show up there.{' '}
            <strong>None found</strong> does not rule SILAC out: a run with only heavy or only light peptides has no
            pairs. The call is n/a, with the reason, for MGF and mzPeak files, when only a part of the spectra is read,
            and for runs with few precursors; a report saved as .mzQC does not have it. It has not been tested on
            independent runs, and it is separate from the label call of the <L to="digest-labels">Digest tab</L>, which
            counts heavy tag ends.
          </p>
          <p>
            <strong>The run over time.</strong> Turn on{' '}
            <L to="param-qc_monitor">{humanName('qc_monitor')}</L> to add an <strong>Acquisition monitor</strong>{' '}
            section to the QC tab: the share of the MS2 with a strong tag for each minute of the run, drops of the MS1
            total ion current (how many, for how long, and whether the tag yield fell with them), gaps between MS1
            scans, and the median mass error of a reference ion in the MS2 and, when you name one, in the MS1 spectra.
            It needs every spectrum read and a report saved as .tsv. The thresholds are exploratory: a drop, a gap or
            a mass error is a place to look, not a fault found. Compare runs of the same method. The table of the
            single drops and the comparison with other runs are command-line options (doc/QC-MONITOR.md).
          </p>
          <p>
            <strong>Run QC on the Overview.</strong> The Overview shows a row of Run QC tiles, the numbers to look at
            first: the share of MS2 with a strong tag, the two most frequent precursor charges, the instrument with its
            serial number, whether the spectra are profile or centroided, the ion current, the run duration (with the MS2
            rate and the MS1 cycle time), the median ion injection times, the peaks per MS2, and, when the report has
            them, the isobaric kit, the SILAC labels and redundancy. A tile opens its section of the QC tab (a button in its heading, or a
            click on the tile). A value the report does not give reads n/a, with the reason on the tile and in its
            tooltip. The row names no good or poor range. When the report holds a PSM estimate (from a calibration
            table of your own lab, <L to="param-qc_psm_calibration">{humanName('qc_psm_calibration')}</L>; TSV reports
            only), its tile says &quot;estimate, opt-in&quot; and shows the 90 % interval and, for a report of FASTag
            1.20 or older, whether its calibration is a development one.
          </p>
          <p>
            <strong>No verdict.</strong> The QC tab gives no good or poor verdict: no threshold for one has been
            validated. For context, README.md (Run QC, Tag yield) reports the tag yield of profile and centroided
            conversions of the same runs (PXD000561 and PXD000865): 0.7–10 % from profile MS2, 25–78 % from centroided
            MS2. Profile MS2 in an mzML are tagged as read and give far fewer tags; for mzPeak input with profile picking
            on, the report counts the profile MS2 centroided before tagging. For mzML input, whose spectra are tagged as
            read, the report does not count them: the page shows what the input check found in the first MS2 spectra of
            the file when the run started, which the run keeps with its record (&quot;Centroided (input check at run
            start)&quot;, &quot;Profile …&quot;). MGF does not say whether its spectra are profile or centroided; FASTag reads them
            as centroided, and the page says so. A run without that snapshot (one recorded by an older version, one
            whose input check had not answered when it started, or a saved QC report opened on its own) says &quot;not
            counted for this run&quot;. Tooltips name the settings as Settings does (Centroid profile spectra: Legacy), not
            by FASTag&apos;s option names. A Thermo .raw run is read as vendor centroids: FASTag
            tags the centroided peaks the Thermo reader gives, whether the scans were acquired in profile or centroid
            mode. The reference values describe what was tagged (profile or centroided peaks), not how the scans were
            acquired. These are two data sets, not a normal range.
          </p>
          <p>
            <strong>Spectra to read</strong> set to a share or a number reads a random part of the spectra; the counts then
            describe that part only. Raw DIA files are refused by default; choose <strong>warn</strong> under DIA input to
            run them anyway. For many files, switch Inputs (step 2) to Batch.
          </p>
        </>
      )
    },
    {
      id: 'workflow-db-reduction',
      title: 'Database reduction: a shortlist for your search',
      body: (
        <>
          <p>
            <strong>Database reduction</strong> places the tags on a protein FASTA and writes a ranked protein
            shortlist, a reduced FASTA (the shortlisted proteins plus your background proteins) and a configuration
            for Sage, Comet or MSFragger (for Comet, a fragment to merge into your comet.params, unless you give your
            own Comet template under About these spectra). The shortlist is a search-space reduction, not an identification and not
            FDR-controlled: search the reduced FASTA with your engine. Sage and Comet make their own decoys; for
            MSFragger, FASTag appends reversed <code>rev_</code> decoys to the reduced FASTA while the Search-engine
            configuration is written too (without it, the reduced FASTA has no decoys).
          </p>
          <p>
            The workflow sets the shortlist recipe of doc/SHORTLIST.md (tag length 4, extension 6, at least 1 spectrum per
            shortlisted protein, gapped placements, E-value 100, shortest placed tag 6 residues, 2 missed cleavages;
            FASTag&apos;s <code>-preset db_reduction</code>) with every engine.
            With E-value 100 it passed its held-out test on large metaproteome databases (PXD045390, Sage: 96 % of the
            full-search peptides kept with 20–33 % of the proteins). The recipe at E-value 10 is <strong>not validated</strong>: with
            MSFragger and the tryptic shortlist it passed its second held-out test and failed the third (8 new runs:
            one run kept 53 % of the full search, another had an entrapment FDP of 2.1 %). Until 1.20 FASTag applied the
            recipe by default to every tryptic shortlist run; since 1.21 only the workflow (or <code>-preset db_reduction</code>)
            sets it. The app also sets it for other proteases, where it has no held-out test. With a protease other than trypsin only exact
            placements count; gapped placements are ignored. With trypsin, Count gapped placements is on; set it to off
            to count exact placements only. When the tag ends clearly show a protease that does not fit the one
            set (Lys-C and Arg-C fit Trypsin; an inconclusive call, an unspecific protease or a cleavage specificity of
            none refuses nothing), a run that asks for the reduced FASTA or the configuration fails, unless{' '}
            <strong>Write for non-tryptic runs</strong> (Advanced) is on: FASTag writes neither, the log says why, and
            the run counts as failed. A run that asks for the shortlist alone
            gets it, with the protease call in its header. Set the
            protease to the one used, or to Auto. Change the rest under Advanced. Add the host proteome and
            contaminants as <strong>Background proteins</strong>, so they are always searched. Details: doc/SHORTLIST.md
            in the FASTag sources.
          </p>
        </>
      )
    },
    {
      id: 'workflow-triage',
      title: 'Identifiability triage: which spectra could be identified',
      body: (
        <>
          <p>
            <strong>Identifiability triage</strong> writes one row per MS/MS spectrum, tagged or not, ranks the
            spectra by an identifiability score, and opens the ranking in the <strong>Triage</strong> tab. Give the
            identifications of the same run (idXML or mzIdentML with q-values, or see{' '}
            <L to="param-census_ids_accept">{humanName('census_ids_accept')}</L> for a file without them) to mark which spectra your search
            identified; an unidentified spectrum with a good tag is a triage candidate.
          </p>
          <p>
            The score ranks spectra; it is not a quality call and not an error rate. It is experimental
            (<L to="param-census_score">Identifiability score</L>): not yet validated on held-out data.
          </p>
          <p>
            <strong>Reading the overview.</strong> Above the table, the overview counts every spectrum, regardless
            of the filter. The headline is the share of the processed spectra whose best tag is at or below the{' '}
            <L to="param-census_triage_evalue">Triage E-value</L>, as its tile says: the value of the run when this
            app&apos;s History has the run&apos;s settings, else 0.01 (the default, a{' '}
            <L to="gloss-strong-tag">strong tag</L>), which can differ from the value FASTag marked the candidates
            with. The candidates are the
            ones FASTag marked in the table. A spectrum with any tag that passed the{' '}
            <L to="param-max_evalue">E-value cutoff</L> (20 by default) counts as{' '}
            <L to="gloss-tagged">tagged</L>; that is not a quality call. The first chart compares the peptide length the
            precursor mass implies with the length of the tags; if every tag has the same length (Extension 0),
            the tag length tells you nothing. The second shows how many tags a spectrum gives for its peaks, up to
            the <L to="param-max_tags">Tags per spectrum</L> limit (per seed length). The third shows how much
            of the peptide the tags cover; on a table from an older FASTag it is approximate: without a residue
            cover, or with one that read every tag as y ions and can count too many. Without
            a <L to="param-fasta">Filter database</L> match the app cannot tell a b from a y reading, so the cover
            is folded: a lower bound, marked approximate. A gapped tag also makes the cover a lower bound, since a gap
            does not say where its two residues meet.
          </p>
          <p>
            <strong>Reading the table.</strong> One row per MS2 spectrum: the{' '}
            <L to="gloss-census">identifiability table</L>. Besides figures of the best tag (its E-value, length
            and confidence) it gives{' '}
            <strong>Longest tag</strong> (the longest reported tag), <strong>Residues covered</strong> (how many
            residues of the peptide the tags cover together; on a current table a lower bound when marked approximate),
            the <L to="gloss-tic">Total ion current</L> (the summed peak intensity, as read) and{' '}
            <L to="gloss-xrea">Xrea</L> (how unevenly that intensity is spread over the peaks: 0 when all peaks are
            equally intense, higher when a few peaks stand out). A table written by an older FASTag has neither
            column. Both are candidate features for
            predicting identification; FASTag makes no call from them. An unidentified spectrum whose best
            tag is at or below the Triage E-value is a triage candidate.
          </p>
        </>
      )
    },
    {
      id: 'workflow-reconciliation',
      title: 'Mass shifts: inspect database placements',
      body: (
        <>
          <p>
            <L to="gloss-reconciliation">Reconciliation</L> places tags in database peptides and reports the mass
            left over. After a run without a protein database there is no <strong>Mass shifts</strong> tab: add
            a protein FASTA in Inputs and run again. Where the tab is shown without these reports, it offers{' '}
            <strong>Choose a FASTA and run again</strong> or <strong>Write these reports and run again</strong>. These actions enable
            the reconciliation table, mass-shift histogram and mass-gap report, and raise the extension, if it
            was lower, to what the seeds need to reach the shortest tag placed (8 residues unless set: 3 at seed
            length 3). You can instead open a recon, delta or mass-gap report from an earlier run.
          </p>
          <p>
            In Inputs, <strong>Protein database</strong> is one required choice: <strong>Your FASTA</strong>,{' '}
            <strong>A shipped proteome</strong> (human, mouse, yeast or E. coli) or <strong>None: tags only, no mass
            shifts</strong>; a Filter database can stand in for your FASTA: choose <strong>Your FASTA</strong> to use it (None is then not
            offered: remove the Filter database to run the tags only). Every shift report needs a database, the mass-gap report too
            (its gaps are those of the placements): a mass shift is the precursor mass minus the mass of the database peptide
            the spectrum&apos;s tags are placed on. A tag spells only a few residues, so the database supplies the rest of the
            peptide, and with it the peptide&apos;s mass. With no FASTA at hand, choose a shipped proteome. With None the run writes no shift report (the tags table, and any other report you chose), Run reads{' '}
            <strong>Run (tags only)</strong>, and Outputs says that the shift reports need a protein database. When a
            species report of the same file is open, the line under the proteome choice says what it found: too little
            evidence, unreliable ion-trap calls or evidence it cannot see suggest nothing; a taxon ranked first is named
            as a ranking; and a shipped proteome is suggested only when the species call found the organism present,
            never from a ranking.
          </p>
          <p>
            Give a target-only FASTA: tags are placed on decoy entries as on targets. The checks before the run read
            your FASTA and warn when it holds decoys, or when it is large enough (decoys included) that the shortest
            placed tag rises above 8 residues: 9 above 54.5 million residues, 10 above 801 million
            (<L to="faq-placement-db">why</L>).
          </p>
          <p>
            <strong>Placed spectra</strong> counts the spectra placed on the database, those with a gap under 0.5 Da
            in size included; <strong>Shifted</strong> counts those with a gap of 0.5 Da or more in size.{' '}
            <strong>Placements</strong> counts table rows; one spectrum can have several placements.{' '}
            <strong>Spectra with a placement</strong> counts the distinct spectra in that table. The view warns
            below 100 placed spectra: too few for a conclusion about modifications. If none were placed, check the
            minimum tag length in the log; <strong>Run again with extension N</strong> computes the extension the
            seeds need (with a FASTA filter, every seed must reach its floor) and, past the largest extension of
            12, suggests a longer seed instead. It may help, but does not guarantee a match.
          </p>
          <ul>
            <li>Switch the gap plot between <strong>Chart</strong> and <strong>Bins</strong> (a table of every bin with a shift, with the Best name the chart labels a row with; the Mass-shift table below has sites and Unimod names). The chart opens on <strong>±650 Da</strong>, where common modifications and labels lie. What the sticks, lines and labels mean, which window the lines match in, how to pick a row and zoom, which rows Bins lists, and why the tables name a shift differently: <L to="workflow-shift-reading">Reading the mass-shift chart and tables</L>. A nearby line, or an explanation FASTag gives for a peak, is a hypothesis, not an identified modification.</li>
            <li>In the placement table, <strong>Contains</strong> searches spectrum, tag, protein or peptide. <strong>|Δ| at least (Da)</strong> filters by the size of the gap in either direction. <strong>Interpretation</strong> selects modification, substitution or unexplained rows; <strong>One flank off</strong> keeps placements with a gap localized to one side of the tag.</li>
            <li>Every table of this tab (Bins, the Mass-shift table, By residue, the placements and Spectra per mass shift) lists only gaps of 0.5 Da or more in size (−0.98 Da is listed): a gap nearer 0 Da counts as unshifted (it shows no shift of 0.5 Da or more; it does not rule out a smaller modification or prove the placement right), and a line under each table gives the spectra, or placements, it leaves out. The files keep them, and the Placed spectra, Shifted (≥ 0.5 Da) and Placements counts above and the Overview count them as before.</li>
            <li>The tab fills the window&apos;s width, and its tables grow with the window&apos;s height (never below 420 px); on a small window they scroll in their own box.</li>
            <li><strong>By residue</strong>, beside the Mass-shift table, shows the same mass shifts as a matrix over the residues, for one run or several pooled: see <L to="workflow-shift-residues">Mass shifts by residue</L>.</li>
          </ul>
          <p>
            Table filters and sort order are kept when switching tabs. Reconciliation identifications are
            written as mzTab and shown here. An idXML or mzIdentML file (named so on purpose) is listed as a file,
            with buttons to reveal it or open it in another tool. These report tables have a
            128 MiB size limit (shown as 128 MB in the app); larger reports need an external tool. A larger identifications mzTab
            is listed as a file the same way, with buttons to reveal it or open it in another tool. This limit is
            separate from the large-file Tags browser. Placements are not FDR-controlled identifications;
            read <L to="digest-gaps">how mass gaps are interpreted</L> before drawing a conclusion.
          </p>
        </>
      )
    },
    {
      id: 'workflow-shift-reading',
      title: 'Reading the mass-shift chart and tables',
      body: (
        <>
          <p>
            The chart and the three tables of the Mass shifts tab (<strong>Bins</strong>, the <strong>Mass-shift
            table</strong> and <strong>By residue</strong>) read the same rows and count the same spectra. They differ in
            where their names come from, and so they can name one shift differently.
          </p>
          <p>
            <strong>The chart.</strong>
          </p>
          <ul>
            <li><strong>Gray sticks</strong>: one per row of the mass-shift table (or bin of the mass-gap report) in the range shown, as high as its spectra. The height scale is set by the tallest row with a shift (a gap of 0.5 Da or more), so only an unshifted row, the zero bin above all, can be taller: it is drawn cut at the top and marked ⫽ with its count, as a reference (labels of cut sticks never print over each other).</li>
            <li><strong>Bronze lines</strong> mark masses of the app&apos;s bundled list of 68 known masses (the mass-gap report&apos;s 38 modifications and 30 more), drawn where a row with at least 2 spectra lies within the matching window. They are drawn over the gray sticks, so a line at a tall or cut stick shows. A <strong>full</strong> line is a modification. A <strong>dotted</strong> line is not one: a precursor isotope error (+1.003 or +2.007 Da) or the residue of a missed cleavage (K +128.095, R +156.101 Da); the legend has a dotted key whenever one is drawn. <strong>All Unimod marks</strong> adds every other mass of the list in range, <strong>faint</strong>. A line is matched on mass alone: the site in its name (Oxidation (M)) is the usual one for that modification, not one seen in the run. Exact isobars are named together (below).</li>
            <li>A tall stick without a line has no mass of the list near it (the legend: &quot;No line: mass not in the bundled list&quot;): for example a fixed modification replaced by another (−43.006 Da: Methyl instead of Carbamidomethyl on C), an extension or truncation other than by K or R, or an unknown mass. Its Best name in the Mass-shift table may still name it.</li>
            <li><strong>The matching window</strong> is the mass-gap report&apos;s, when the run wrote one (open, or beside the table). Without one it is the window FASTag uses for the run&apos;s fragment tolerance (0.02 Da in ppm, 0.5 Da in Da) when the app knows the run (a run made here or opened from History), and the caption says so. Only a table opened on its own, whose run the app does not know, uses an assumed 0.5 Da window, and only then does the caption read &quot;window assumed 0.5 Da&quot;.</li>
            <li><strong>Labels</strong>: a stick is labelled with its Best name, the name the Mass-shift table gives the row from the survey&apos;s columns, else with a placement reading that more than half of its spectra share. A minority reading never labels a stick: on the S4_93 survey, the oxidation row read sub:A-&gt;S in 8 of its 67 spectra.</li>
            <li><strong>Picking</strong>: the pointer or the arrow keys pick the tallest row within 3 pixels, a shift before the unshifted zero bin (at ±650 Da, deamidation at +0.98 Da shares its pixels). Dozens of rows can share a pixel: the tooltip says how many, and how many of their spectra are unshifted. It names the row&apos;s Best name and, when the table has them, how many of its spectra are localized and on which sites.</li>
            <li><strong>Ranges</strong>: <strong>±650 Da</strong> (−650 to +650 Da, where common modifications and labels lie, two labels on one peptide too, such as 2 × TMTpro at +608.4 Da; the chart opens on it, or on Central 98 % when no gap lies there); <strong>Central 98 %</strong>, the central 98 % of the shifted spectra within ±650 Da, so far gaps do not widen it (only when no shift lies within ±650 Da is it taken over every shifted spectrum, and then it can be wider; its tooltip says which); <strong>All gaps</strong>. The caption counts the gap peaks and spectra outside the range shown.</li>
            <li><strong>Zoom</strong>: drag across the chart to zoom to that range; <strong>±25 Da</strong> zooms to small shifts, <strong>−</strong> and <strong>+</strong> zoom out and in, and <strong>Reset zoom</strong> (or a double-click) returns to the range chosen. The bar under the chart spans every gap (or the range chosen, when that is wider) and marks the part on screen; drag its window to pan. Without a mouse: on the focused chart, + and − zoom, Shift with the left or right arrow pans and 0 resets; on the focused bar, the arrow keys pan, Page Up and Page Down move by a whole screen, and Home and End go to the ends. Each zoom is read out to screen readers.</li>
            <li><strong>Bins follows a zoom</strong>, not a range button. After a drag, the zoom buttons or keys, ±25 Da, or its own <strong>Gap from</strong> and <strong>to</strong> fields (the range as typed; an empty field: that end of all gaps), Bins lists only the rows in that range, and the zoom stays while you switch between Chart and Bins. With ±650 Da, Central 98 % or All gaps and no zoom, Bins lists every bin with a shift. At ±650 Da the shifts of a few Da share a pixel: Bins lists them one per row.</li>
          </ul>
          <p>
            <strong>Four sources of names.</strong> Every column heading of Bins and of the Mass-shift table names its source in its tooltip (a screen reader reads it as the heading&apos;s description); the list below gives the same.
          </p>
          <ol>
            <li><strong>The bundled list</strong> (mass only, a usual site): the chart&apos;s lines, and the column <strong>Nearest known mass (usual site, not observed)</strong> of Bins and of the Mass-shift table (with Bins&apos; <strong>Off by (mDa)</strong>).</li>
            <li><strong>The placements&apos; interpretations</strong> (the run&apos;s variable modifications, none by default in the Mass-shift survey, and amino-acid substitutions): Bins&apos; Placement interpretations and the Mass-shift table&apos;s <strong>Top interpretations</strong>. They try only those, so a substitution can stand for a modification of the same mass: sub:A-&gt;S for Oxidation, sub:P-&gt;E for Dioxidation.</li>
            <li><strong>The survey, on the sites of localized spectra</strong> (Unimod and PSI-MOD entries that fit a residue the row&apos;s localized spectra sit on): the Mass-shift table&apos;s <strong>Sites</strong>, <strong>Unimod match</strong> and <strong>Isobars</strong> (all three empty on a row without localized spectra), a <strong>Best name</strong> with sites (Oxidation@W/M), and By residue.</li>
            <li><strong>The mass-gap report&apos;s list</strong> (combinations of up to 3 of its 38 modifications, mass only): Bins&apos; Mass-gap report peak when the report was written, and the Mass-shift table&apos;s <strong>Composition</strong> and <strong>Family</strong>.</li>
          </ol>
          <ul>
            <li><strong>Best name</strong> takes the first that applies: an isotope error (mass alone), a common modification on the sites, the composition (source 4), another Unimod or PSI-MOD entry on the sites. A name without sites (Glu-&gt;pyro-Glu, isotope error +1) comes from the mass alone, and a 13C isotope variant takes its parent row&apos;s name with &quot;+ isotope error&quot;: so a row without localized spectra can have a Best name. <strong>Localized</strong>, <strong>Unlocalized</strong> and <strong>Ambiguous</strong> are the survey&apos;s localization of the row&apos;s spectra, and every row has them.</li>
            <li>So the chart&apos;s lines and the nearest-mass columns never weigh a site: their Oxidation (M) names the usual site of the list, and cannot be W or P. A name with sites names a residue only where localized spectra sit on it, and Sites, beside Best name, says how many: Oxidation@W/M with W:3,M:2 rests on 5 spectra.</li>
            <li>Residues come from localized spectra only: a spectrum counts on a residue when the fragments chose the site with at least the localization margin, or when its gap region is one residue. Most shifted spectra are not localized; the line above the By residue matrix gives the share against all shifted spectra, and the survey&apos;s accounting, when written beside the table, where the others went.</li>
            <li>Mass alone never tells exact isobars apart, so the chart&apos;s labels and tooltips, Bins and the nearest-mass column name them together: −18.011 Da is Dehydrated (S, T) / Glu-&gt;pyro-Glu (N-term E), and a water loss alike; only a localized site can choose. The Isobars column lists the isobars of a row&apos;s best name. For dehydroalanine and dehydrobutyrine see <L to="faq-shift-dha">Looking for beta-elimination</L>.</li>
          </ul>
        </>
      )
    },
    {
      id: 'workflow-shift-residues',
      title: 'Mass shifts by residue (residue matrix)',
      body: (
        <>
          <p>
            <strong>Results › Mass shifts › By residue</strong> is the mass-shift-by-residue matrix of a
            Mass-shift survey: one row per mass shift, one column per residue, each cell the spectra of that
            shift localized on that residue. It reads the <code>residues</code> column of the Mass-shift table,{' '}
            <code>&lt;run&gt;.delta.tsv</code> (<L to="param-delta_out">Mass-shift table</L>), whose{' '}
            <code>site:count</code> pairs count localized spectra only; a table without that column (FASTag
            1.15.1 or earlier) has no By residue view.
          </p>
          <ul>
            <li>Each row gives the gap (Da), the best name, its spectra, and the row totals <strong>Localized</strong>, <strong>Unlocalized</strong> and <strong>Localized %</strong>: the site columns of a row add up to its Localized count, so a shift with few localized spectra says little about where it sits.</li>
            <li>The best name, as the Mass-shift table and the Overview&apos;s Top mass shift give it: an isotope error when the gap is 1, 2 or 3 × 1.00336 Da (the <code>isotope_error</code> column, or within 0.02 Da of it when the row lists no common modification), also added to a common modification (Deamidated + isotope error +1, within 0.005 Da); else the first common modification among the Unimod entries that fit a site of the row (Oxidation, Deamidated, Carbamidomethyl, Acetyl, Methyl, Phospho, Carbamyl, Formyl, Amidated, Dehydrated, Cation:Na, Cation:K, Ammonia-loss, Gln-&gt;pyro-Glu, Glu-&gt;pyro-Glu); else the row&apos;s composition, when the <code>composition</code> column gives one reading; else the first Unimod entry, else the first PSI-MOD name. A 13C isotope variant takes its parent row&apos;s name with &quot;+ isotope error&quot; (see <L to="workflow-shift-reading">Reading the mass-shift chart and tables</L>). The <code>unimod</code> column lists every entry; the first is often an exotic reading of a common shift (Label:15N(1) for an isotope error).</li>
            <li>The columns are the 20 residues, and <strong>N-term</strong> and <strong>C-term</strong> when the table has terminal-ambiguous sites (N-term|K: the N-terminus or the K side chain; Protein N-term|M). <strong>Terminal sites under their residue</strong> counts those under K or M instead. Hover a cell for the sites behind it. The shading follows the log of the count, so a rare modification still shows beside a frequent one such as oxidation.</li>
            <li><strong>Localized at least</strong> keeps the rows with that many localized spectra (1 at first); <strong>Hide empty residue columns</strong> leaves out residues that no shown row has. Click a heading to sort, by spectra (the initial order) or by gap; in the table the arrow keys, Page Up/Down, Home and End move the active row.</li>
            <li>The line above the matrix gives the run&apos;s share first: the localized spectra among all shifted spectra (on an aged-lens run 419 of 3,042, 14 %). Then the rows shown: Localized at least leaves out the rows without localized spectra, so their share is higher (31 % on that run). Localized spectra with a gap under 0.5 Da are left out of the matrix (below), so the survey&apos;s own count is higher (426).</li>
            <li>With the <L to="param-delta_counts_out">Mass-shift accounting</L> (<code>&lt;run&gt;.delta_counts.tsv</code>, which the Mass-shift survey writes) beside the table, figures above the matrix follow the run from placed spectra to sites: <strong>Placed</strong>; <strong>Sampled</strong> (each spectrum once, at its best placement; a clamped flank left out); <strong>Gap inside the peptide</strong> (only these can be localized: an exact placement or a gap at the peptide end has no site to choose); <strong>Localized</strong> (by the fragments or by a one-residue region, gaps under 0.5 Da included); <strong>Ambiguous</strong> (some site evidence, below the localization margin); and <strong>Unlocalized (tie)</strong>. The Unlocalized column counts the last two together. A line under the figures splits them further (by the fragments or by a one-residue region; placed exactly or with the gap at the peptide end). The figures are not shown for pooled tables, nor when the accounting is not the table&apos;s (its rows and spectra differ).</li>
            <li><strong>Pool rows by family</strong> (a table with a Family column, FASTag 1.21.6 or later) makes the rows of one family one row, named <em>Oxidation (family)</em>: the modification once, twice or more, with its isotope variants. A shift spread over several rows (oxidation over 15.98 to 16.03 Da) then counts as one, whatever the gaps; hover the gap for the rows pooled. Rows without a family stay as they are. Pooled tables merge by mass first and then by family, so a row of a table without the column (FASTag 1.21.5 or earlier) joins the family of the rows at its mass.</li>
            <li><strong>Rows under 0.5 Da are left out</strong> (by size: a gap of −0.98 Da is shown). A row with a gap under 0.5 Da in size (the threshold of the Shifted count) counts as unshifted: its localized sites are sequence-constrained by construction (the gap region is the residue the placement ends on, so C-term|K and C-term|R), not modification sites. The line under the matrix gives the spectra left out.</li>
            <li><strong>Export matrix…</strong> writes the rows and columns shown, in the order shown, as TSV, or as CSV when the file is named .csv: <code>delta</code>, <code>name</code>, <code>spectra</code>, <code>localized</code>, <code>unlocalized</code>, <code>localized_pct</code>, then one column per site (0 where the matrix is blank).</li>
          </ul>
          <p>
            <strong>Pooling several runs.</strong> <strong>Add tables…</strong> picks more mass-shift tables (<code>&lt;run&gt;.delta.tsv</code>, several at once)
            and pools them with the one shown into one matrix; after a batch, <strong>Pool the batch</strong> pools the
            tables of its finished jobs. While a matrix is pooled, the gap chart above, which shows the opened run only, is
            hidden; <strong>This table only</strong> goes back to the one table and brings the chart back. Hundreds of tables are read a few at
            a time, with a progress line.
          </p>
          <ul>
            <li>Rows of different tables are merged by mass, as FASTag merges the bins of one run: the row with the most spectra takes every row not yet taken within the tolerance of its gap, then the next, without chaining, so a pooled row is at most twice the tolerance wide. The tolerance is 0.004 Da, FASTag&apos;s row width; runs of FASTag 1.20 or older could set another, and when the app&apos;s History records every run with the same value, that one is used (a table does not record its own). The caption says which.</li>
            <li>A pooled row has the gap of its row with the most spectra; its spectra, localized, unlocalized and site counts are the sums of its rows. <strong>Tables</strong> counts the runs with the shift.</li>
            <li>The best name is the entry (the name before @) that most of the row&apos;s spectra carry, each run&apos;s row voting with its best name; it is written with the sites the runs named, most localized spectra first, the first three shown (hover for all names, with their spectra and tables).</li>
            <li>The caption names how many tables are pooled; hover it for the files. A file that is not a mass-shift table, or has no residues column, is named and left out.</li>
            <li><strong>Export matrix…</strong> of a pooled matrix adds a <code>tables</code> column and writes <code>&lt;name&gt;.sources.tsv</code> (or .csv) beside it: one line per table pooled, with its shifted rows and spectra, the unshifted ones left out, and the row width of its run (<code>-</code> when not recorded).</li>
          </ul>
          <p>
            The counts are candidates, not identifications: localization is by fragment ions, nothing is
            FDR-controlled, and a name is a hypothesis.
          </p>
        </>
      )
    }
  ]
}
