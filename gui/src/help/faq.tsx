// Troubleshooting entries: what the user sees, the likely causes (most
// likely first), and what to do in the app.
//
// Write from what the user sees to what to change. Expand every abbreviation
// here again: readers land on this page first. Every fact must match the
// CLI (src/FASTag.cpp) and the docs; help.test.tsx checks that every digest
// no-call reason and every failure class below has an entry.
//
// Must not claim: that "no warning" means the data or settings are right;
// that a tag, a match or a call is an identification.
import type { JSX, ReactNode } from 'react'
import { HelpLink as L } from './HelpLink'
import { TAXONOMY_ASSET, WINDOWS_SETUP_ASSET } from '../releaseAssets'
import { groupOf } from './terms'
import { humanName } from '../paramLayout'

export interface FaqEntry {
  id: string
  group: string
  question: string
  /// What the user sees.
  symptoms: ReactNode
  causes: ReactNode[]
  fixes: ReactNode[]
}

export const FAQ_GROUPS = ['Running', 'Few or no tags', 'Species tab', 'Digest tab', 'Mass shifts tab', 'Files', 'Batch runs', 'Installing']

const C = ({ children }: { children: string }): JSX.Element => <code className="cli">{children}</code>

// One entry per digest no-call reason, keyed as the report writes it.
const DIGEST: Record<string, Omit<FaqEntry, 'id' | 'group'>> = {
  low_resolution: {
    question: 'No protease call: "the fragment tolerance is in Da"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>The run used a fragment tolerance in Da (daltons), as for ion-trap data. The mass windows at the tag ends (0.008 Da) then cannot be trusted, so FASTag makes no call. The report is still written.</>
    ],
    fixes: [
      <>If the MS2 spectra are high resolution (Orbitrap, Astral, TOF), run again with a tolerance in <L to="gloss-ppm">ppm</L> (parts per million), for example 20 ppm. See <L to="param-fragment_tolerance">Fragment tolerance</L>.</>,
      <>If they really are ion-trap spectra, the digest cannot be judged from the tag ends.</>
    ]
  },
  timstof: {
    question: 'No protease call: "the run is from a timsTOF"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>The file names a timsTOF instrument, the Bruker data format or ion mobility as timsTOF instruments measure it. On timsTOF data a C-terminal R is nearly invisible in the tag ends, so the counts cannot show the protease reliably.</>
    ],
    fixes: [<>None in FASTag: this rule protects the call. Use the label and mass-gap reports, which still apply.</>]
  },
  ms2_scan_window: {
    question: 'No protease call: "the MS2 scan range starts above m/z 147.21"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>In most MS2 spectra (the median) the scan range starts above <L to="gloss-mz">m/z</L> 147.21, which is the y1 ion of a C-terminal K (the last residue alone) plus 0.1. The smallest y ions, which show the residue before the cut, were never measured.</>
    ],
    fixes: [<>None in FASTag. A protease call needs MS2 spectra that start low enough, so set a lower first mass in the instrument method of future runs.</>]
  },
  ms2_first_peak: {
    question: 'No protease call: "the first MS2 peaks lie above m/z 147.21"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>In most MS2 spectra the lowest peak lies above m/z 147.21, so the y1 ion of a C-terminal K cannot be seen. This rule reads the peaks themselves, so it also works when the file has no instrument information (an MGF file, for example).</>
    ],
    fixes: [<>None in FASTag, as for the scan range above.</>]
  },
  ion_counts: {
    question: 'No protease call: "no instrument is named and the intensities are ion counts"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>The file names no instrument, and at least half of its peak intensities are whole numbers. timsTOF data look like this, so FASTag treats the run as timsTOF data (see the timsTOF entry above).</>,
      <>Rarely, an Orbitrap MGF file whose writer rounded the intensities to whole numbers.</>
    ],
    fixes: [<>If the run is from an Orbitrap, tag the mzML file it came from instead: it names its instrument.</>]
  },
  few_tags: {
    question: 'No protease call: "too few terminal tags"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>Fewer than 100 tag ends (the minimum) fit a residue. Only tags without a gap and with an <L to="gloss-e-value">E-value</L> of at most 1 are counted.</>,
      <>A sequence database was set: then only the tags written to the Tags tab are counted.</>,
      <>Only a small part of the run was tagged (subsampling).</>
    ],
    fixes: [
      <>Run without a sequence database and without subsampling.</>,
      <>Check the fragment tolerance (see <L to="faq-no-tags">Few or no tags</L>).</>
    ]
  },
  nonfinite_score: {
    question: 'No protease call: "a residue has probability 0 under a model"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>A residue seen at the tag ends is impossible under the best model or its runner-up. This happens with a protease table of your own (<C>digest_models</C>) that leaves out residues, or when the background share is 0.</>
    ],
    fixes: [<>Give every residue a frequency in your table, or keep the background share above 0 (the default is 0.05).</>]
  },
  tie: {
    question: 'No protease call: "two models of different classes fit equally well"',
    symptoms: <>The Digest tab shows <em>No call</em> with this reason.</>,
    causes: [
      <>Two proteases of different kinds explain the counts exactly equally well. This happens, for example, for Asp-N, Lys-N and unspecific cleavage when there are too few N-terminal tag ends to use: those models differ only at that end.</>
    ],
    fixes: [<>None needed: FASTag reports a tie instead of a call with a lead of 0.</>]
  }
}

export const DIGEST_REASONS = Object.keys(DIGEST)

export const FAQ: FaqEntry[] = [
  // Running
  {
    id: 'faq-will-not-start',
    group: 'Running',
    question: 'The title bar says "FASTag cannot start"',
    symptoms: <>A red label in the title bar, or a run that ends at once with "FASTag could not start".</>,
    causes: [
      <>The FASTag program that comes with the app is missing or cannot be run on this computer. Hover over the label to see where the app looked for it.</>
    ],
    fixes: [<>Install the app again from the release page. The label turns into "FASTag ready" when the program can be run.</>]
  },
  {
    id: 'faq-version-mismatch',
    group: 'Running',
    question: 'The title bar says the FASTag program does not match the app',
    symptoms: (
      <>
        A red label such as &quot;FASTag 1.16.6 does not match the app (1.16.9)&quot;, Run is grey, and the message above Run says
        &quot;This app is FASTag …; the FASTag program it found is …&quot;. A Re-run from History is not started either.
      </>
    ),
    causes: [
      <>
        The app runs only with the FASTag program of exactly its own version: the same three numbers, and the same suffix when there
        is one (1.16.9 and 1.16.9-dev do not match). Results, Help and the questions before a run describe that program; another
        version could read settings differently or lack some, so the app does not start it, also not for the checks before a run.
      </>,
      <>
        <C>FASTAG_BIN</C>, a setting for developers, names a FASTag program of another version (the message shows its path), or the
        program in the app was replaced. A program that does not say its version is refused too.
      </>
    ],
    fixes: [
      <>Use the program that came with the app: remove <C>FASTAG_BIN</C> and start the app again.</>,
      <>Or set <C>FASTAG_BIN</C> to a FASTag program of the app&apos;s version (About FASTag names it), and start the app again.</>,
      <>If the program in the app itself does not match, install the app again from the release page. The label turns into &quot;FASTag ready&quot; once the versions match; the app asks again whenever its window gets the focus.</>
    ]
  },
  {
    id: 'faq-run-disabled',
    group: 'Running',
    question: 'The Run button is grey',
    symptoms: <>Run is grey, or a click on it starts nothing. A grey Run still takes the click: it says why beside the button (also in its tooltip) and moves the focus there, or to the check that holds it. So do a batch's Run n files and Retry failed.</>,
    causes: [
      <>No input file is chosen yet.</>,
      <>The tags output path is empty. Choose where to save the tags TSV under Spectra › Output.</>,
      <>The title bar says "FASTag cannot start": the program bundled with the app is unavailable.</>,
      <>The title bar says the FASTag program does not match the app: the app runs only with the program of its own version.</>,
      <>Checks before the run are still running, a check blocks the run, or a red flag has not been answered.</>,
      <>A value is marked red: FASTag would refuse it. The reason is written under the field and above the Run button.</>,
      <>Two settings do not go together, for example species detection with tags that are too short. The reason is written above the Run button.</>,
      <>Files are queued for a batch: the bar runs the queue (Run n files in Setup, Run n remaining files in Batch). When no files remain to run, Run is gone; if files failed, Retry failed takes its place.</>,
      <>A run is still in progress.</>
    ],
    fixes: [
      <>Click Run, or hover over it: the reason it holds is shown. Fix what the message above the Run button names. For an input check, wait for it to finish, then read its suggested fix. Run anyway sits in Inputs, beside the red flag (from Settings or Outputs, <strong>Review input checks</strong> in the bar's message goes there); choose it only once you understand the flag; a blocking check cannot be overridden. See <L to="faq-inspector">What the checks mean</L>.</>,
      <>If FASTag cannot start, see <L to="faq-will-not-start">Restoring the bundled program</L>; if its version does not match, see <L to="faq-version-mismatch">The FASTag program does not match the app</L>. Loading FASTag defaults changes parameters only; it cannot fix missing files or an unavailable program.</>
    ]
  },
  {
    id: 'faq-run-failed',
    group: 'Running',
    question: 'A run failed with an exit code',
    symptoms: <>A red box above the results: "… failed (exit code N)" and FASTag&apos;s reason.</>,
    causes: [
      <>The reason line is FASTag&apos;s own message, and usually says what to change. The exit code says what kind of problem it was: 1, a file was not found (OpenMS checks this before FASTag starts); 2, the input cannot be read; 3, an input cannot be decoded (the spectra, a protease table of your own, or the species reference); 4, an input holds nothing usable; 5, an output cannot be written; 6, settings that do not go together, a value out of range, or an input of a type FASTag does not read; 11, the input is raw DIA (see below), or ion-mobility spectra cannot be written as mzPeak; 13, see the entries on the spectra file and the entrapment database below.</>
    ],
    fixes: [
      <>Show full log opens the run log. The drawer shows the last 500 lines; the app retains at most 5,000 lines for a run, so this is not a complete log of a long run. Copy command copies the command line, to run it in a terminal or to include with a question. If you need every message, rerun in a terminal and save its standard output and error output to a file.</>
    ]
  },
  {
    id: 'faq-shipped-data',
    group: 'Running',
    question: "The run fails because FASTag's shipped data is missing",
    symptoms: (
      <>
        The check before the run, or FASTag&apos;s reason (exit code 6), says the mass-gap report, the digest report, the database reduction or the
        alkylation report with a named proteome needs a file of FASTag&apos;s shipped data (massgap_mods.tsv, digest_models.tsv, a proteome such as human.fasta.gz) and it is not
        found.
      </>
    ),
    causes: [
      <>
        FASTag finds its shipped data next to the program. A FASTag built from source and not installed, or a copy of the program on its own (for example one
        named by <C>FASTAG_BIN</C>), has none beside it. The desktop app and an installed FASTag have it.
      </>,
      <>
        <C>FASTAG_DIGEST_DIR</C> or <C>FASTAG_ALKYLATION_DIR</C> is set to a folder that does not exist or lacks the file.
      </>
    ],
    fixes: [
      <>Use an installed FASTag: <code>cmake --install</code> puts the data in &lt;prefix&gt;/share/FASTag/digest and share/FASTag/alkylation.</>,
      <>
        Or set <C>FASTAG_DIGEST_DIR</C> to a folder that holds the file (data/digest in the FASTag sources), and for the alkylation report{' '}
        <C>FASTAG_ALKYLATION_DIR</C> (data/alkylation). Then start FASTag again.
      </>,
      <>Or run without the report that needs it. The alkylation report needs no proteome at its default (auto): its call is read from the tags.</>
    ]
  },
  {
    id: 'faq-min-filter',
    group: 'Running',
    question: 'The run is refused: no tag can reach the minimum filter length',
    symptoms: <>The run fails with exit code 6, and the reason says the database needs tags of at least N residues.</>,
    causes: [
      <>A short tag matches almost any database by chance, so FASTag sets a minimum length from the size of the sequence database: about 4 residues for one protein, 7 or 8 for a proteome. Tags are at most tag length + 2 × extension long; with the defaults (3 and 0) that is 3.</>
    ],
    fixes: [
      <>Raise <L to="param-extension">extension</L> or <L to="param-tag_length">tag length</L> so that tag length + 2 × extension reaches the length the reason names.</>,
      <>Or set <L to="param-fasta_min_length">minimum filter length</L> yourself, and accept more chance matches: read the chance table in the log (see <L to="results-fasta">Matching a sequence database</L>).</>
    ]
  },
  {
    id: 'faq-placement-db',
    group: 'Running',
    question: 'The checks warn about decoys or a large database for the mass shifts',
    symptoms: <>Under Checks before the run: &quot;Decoys in the database tags are placed on&quot;, or &quot;A large database: tags place from N residues&quot;. The log of the run says the same.</>,
    causes: [
      <>The database the Mass-shift survey places tags on (<L to="param-recon_fasta">{humanName('recon_fasta')}</L>, else <L to="param-fasta">{humanName('fasta')}</L>) holds decoy entries, by the affixes of <L to="param-shortlist_decoy_affix">{humanName('shortlist_decoy_affix')}</L>. Tags are placed on decoys as on targets, so shifts and placements may come from decoys, and the decoys count toward the database size.</>,
      <>The shortest tag worth placing is derived from the database size (<L to="param-recon_min_length">{humanName('recon_min_length')}</L> 0): 8 residues up to 54.5 million residues, 9 up to 801 million and 10 above. Only longer tags then place, and fewer spectra place than on a smaller database. A target-decoy database doubles the size.</>
    ],
    fixes: [
      <>Give a target-only FASTA (the same proteins without the decoy entries) as the database for the placements.</>,
      <>Or set {humanName('recon_min_length')} yourself: a shorter floor places more tags, and more of them by chance.</>
    ]
  },
  {
    id: 'faq-incomplete',
    group: 'Running',
    question: 'The Tags tab says Outdated, Removed or Incomplete',
    symptoms: <>A box in the Tags tab: &quot;Outdated&quot; while a run is in progress, &quot;Removed&quot; after a run stopped part-way, or &quot;Incomplete&quot; with an Open it anyway link.</>,
    causes: [
      <>Outdated: a run is writing a new tags file for the path shown. FASTag writes it under a temporary name, so the file at the path stays as it was until the run finishes and replaces it.</>,
      <>Removed: the run was cancelled or failed and wrote no tags file. The app deletes nothing at an output path; it removes only the run&apos;s own temporary files. A file that was at an output path before the run is unchanged: open it again with Open tags… or from History.</>,
      <>Incomplete: an output that a FASTag writing in place (before outputs were written under a temporary name) had begun when the run stopped. The app leaves it as it is and marks it incomplete in Results and History (it is not removed or offered for removal), and the log says &quot;The run did not finish: … may be incomplete (left as it is)&quot;. It may hold only part of the table, or none, also when opened in a later session. Only when the app itself was killed during a run does the next start offer that run&apos;s temporary files (never a file at an output path) as leftovers to remove; its outputs stay, marked incomplete.</>
    ],
    fixes: [
      <>Run again to get a complete tags file and reports.</>,
      <>Open it anyway shows what an incomplete file holds. That is safe for inspection, but the rows may stop part-way: do not count or export them as a full result.</>
    ]
  },
  {
    id: 'faq-modification',
    group: 'Running',
    question: 'The run fails with "Unknown modification"',
    symptoms: <>FASTag&apos;s reason names a modification it does not know.</>,
    causes: [<>A modification is not written as OpenMS names it, for example "Carbamidomethyl" without its residue.</>],
    fixes: [
      <>Write the Unimod name with the residue in brackets, one per line: <code>Carbamidomethyl (C)</code>, <code>Oxidation (M)</code>, <code>TMT6plex (N-term)</code>. See <L to="param-fixed_modifications">Fixed modifications</L>.</>
    ]
  },

  {
    id: 'faq-raw-dia',
    group: 'Running',
    question: 'FASTag refuses the file as raw DIA (exit code 11)',
    symptoms: <>The run stops at once with "raw DIA, not tagged", or the checks before the run say "Raw DIA: FASTag will not tag this file".</>,
    causes: [
      <>The file is <L to="gloss-acquisition">data-independent acquisition (DIA)</L>: its MS2 spectra repeat a cycle of isolation windows, and each one mixes the fragments of several peptides. Its "precursor" is a window, not a peptide, so the tags would get wrong flanking masses and complement statistics. Since FASTag 1.12, the acquisition check (<C>acquisition_check</C>) refuses such files, before any output is written.</>
    ],
    fixes: [
      <>Generate <L to="gloss-acquisition">pseudo-DDA spectra</L> first with DIAspeXtract (for Bruker .d also diaTracer), then run FASTag on the .pseudo.mzML file it writes; that file passes the check. The app shows the DIAspeXtract command to copy.</>,
      <>
        DIAspeXtract is free. Its releases on GitHub (github.com/okohlbacher/diaspextract) have the command-line program and a desktop app with installers for Windows, macOS and Linux; the check and the failure banner link there too.{' '}
        <button type="button" className="link" onClick={() => void window.fastag.openDiaspextract()}>
          Open download page
        </button>
      </>,
      <>Experts who want to tag the raw DIA spectra anyway can set <L to="param-acquisition_check">{humanName('acquisition_check')}</L> (Advanced › {groupOf('acquisition_check')}) to warn, or run the command line with <C>-acquisition_check warn</C>; the flanks and complements are then wrong.</>
    ]
  },
  {
    id: 'faq-no-ms2',
    group: 'Running',
    question: 'The checks say the file has no MS2 spectra',
    symptoms: <>"Blocks the run: No MS2 spectra" under Checks before the run, and Run is disabled.</>,
    causes: [<>The file holds only MS1 spectra (a survey or a converted MS1 file), or its MS2 spectra were filtered out when it was converted.</>],
    fixes: [<>FASTag tags MS2 spectra only. Convert the run again with its MS2 spectra (for example with msconvert, without an MS level filter).</>]
  },
  {
    id: 'faq-inspector',
    group: 'Running',
    question: 'What the checks before and after a run mean',
    symptoms: <>A list of checks under the input on the Setup screen, or over the results after a run.</>,
    causes: [
      <>Before a run, FASTag reads the metadata of the file (instrument, MS2 count, centroid or profile, the index, the acquisition) and the app checks the settings against them. A FASTag without this probe (<C>probe_input</C>, from FASTag 1.12) cannot check a file before the run: the app then says "Not checked" and makes no guess.</>,
      <>The probe does not read the spectra of Thermo .raw files or timsTOF .d folders and .d.zip archives yet; it checks only that the file is such a run. For them the app says "Not checked before the run" and holds nothing: the run reads them, and the checks after the run come from its reports. Only a FASTag that cannot read the file at all gives a red flag, with FASTag&apos;s reason: the Linux AppImage has no Thermo reader, and a Thermo reader that cannot find its .NET runtime or its files cannot start.</>,
      <>After a run, the app reads the instrument from the digest report and FASTag's own warnings from the log.</>
    ],
    fixes: [
      <>"Blocks the run" disables Run until the file or the settings change. A red flag waits for its fix or for "Run anyway". A warning changes nothing.</>,
      <>The absence of a warning does not mean the data or the settings are right. The checks propose an instrument preset; the choice stays yours.</>
    ]
  },

  // Few or no tags
  {
    id: 'faq-no-tags',
    group: 'Few or no tags',
    question: 'The run wrote no tags, or very few',
    symptoms: <>The Tags tab says "The file has no tags", or shows far fewer tags than spectra.</>,
    causes: [
      <>The <L to="gloss-tolerance">fragment tolerance</L> does not fit the instrument. A <L to="gloss-ppm">ppm</L> tolerance on ion-trap spectra finds almost nothing: on one ion-trap file, 20 ppm gave 3,007 tags and 0.3 Da gave 824,959. For an MGF file, or with {humanName('uniform_tolerance')} on, the log can warn that no two peaks are closer than the tolerance allows; the absence of a warning does not confirm that the tolerance is correct.</>,
      <>The MS2 spectra in an mzML file are profile data (raw curves, not peaks). They are tagged without centroiding, which finds fewer tags.</>,
      <>A sequence database is set: only tags that occur in it are written.</>,
      <>The <L to="gloss-e-value">E-value</L> cutoff (<C>max_evalue</C>) is low, or the file holds no MS2 spectra.</>
    ],
    fixes: [
      <>Set the Instrument to the analyser that measured the MS2 spectra: 20 ppm for Orbitrap, Astral and TOF data, Ion trap CID 0.5 Da for an ion trap. Unless {humanName('uniform_tolerance')} is on (it is off by default, Advanced › {groupOf('uniform_tolerance')}), ion-trap spectra that the file marks as such are tagged at the ion-trap tolerance (0.5 Da by default) regardless of the preset. See <L to="param-fragment_tolerance">Fragment tolerance</L>.</>,
      <>Centroid profile spectra first (for example with OpenMS PeakPickerHiRes or msconvert), or convert the run to mzPeak, which FASTag centroids as it reads.</>,
      <>Run once without a sequence database to see how many tags there are in total.</>
    ]
  },
  {
    id: 'faq-tolerance-warning',
    group: 'Few or no tags',
    question: 'The log warns "No two peaks anywhere in this file are closer than …"',
    symptoms: <>A warning in the log that names a distance between peaks and the fragment tolerance.</>,
    causes: [<>The peaks of this file lie much further apart than the tolerance. That is what low-resolution (ion-trap) spectra look like when read with a high-resolution tolerance. FASTag gives this warning for an MGF file, which names no analyser, or when {humanName('uniform_tolerance')} is on; otherwise ion-trap spectra that the file marks as such are tagged at their own tolerance (0.5 Da by default).</>],
    fixes: [<>If the MS2 spectra come from an ion trap, choose the Instrument preset Ion trap CID 0.5 Da. The input checks may identify the instrument and suggest an Instrument preset. Confirm the analyser that measured MS2 before applying it: an instrument with more than one analyser does not always say which one was used.</>]
  },
  {
    id: 'faq-stale-index',
    group: 'Few or no tags',
    question: 'The log warns that the mzML file "has no index, or one that no longer matches"',
    symptoms: <>A warning naming the input file; the run still finishes.</>,
    causes: [<>The mzML file has no index (a table of where each spectrum starts), or a tool changed the file without updating it. FASTag rebuilt the index by reading the file once more.</>],
    fixes: [<>Nothing is wrong with the results. To skip the extra pass next time, write the file again with an index, for example with OpenMS FileConverter.</>]
  },

  {
    id: 'faq-placement-floor',
    group: 'Few or no tags',
    question: 'The log warns about decoy entries, or about the shortest placed tag',
    symptoms: <>A warning in the log of a run that places tags on a protein database (the Mass-shift survey, for one): the database &quot;holds N decoy entries&quot;, or &quot;the shortest placed tag is derived as 9 residues&quot;. The run still finishes.</>,
    causes: [
      <>The protein database is a target-decoy FASTA: its decoy entries are named by a decoy marker such as REV_ or DECOY_ ({humanName('shortlist_decoy_affix')}). Tags are placed on decoys as on targets, in the placements, the mass-gap table and the reports built on them, and the decoys count toward the database size from which the shortest placed tag is derived. The warning gives that length with and without the decoys. A run that writes a protein shortlist or a search configuration gives its own warning instead: decoys never enter the shortlist.</>,
      <>The database is large. At {humanName('recon_min_length')} 0 (the default), the shortest placed tag is 8 residues up to 54.5 million residues, 9 up to 801 million and 10 above, so on a large database fewer tags are long enough to place and fewer spectra get a placement.</>
    ],
    fixes: [
      <>For the survey, give a FASTA of the target proteins only; keep the target-decoy FASTA for the search engine.</>,
      <>To place shorter tags, set <L to="param-recon_min_length">{humanName('recon_min_length')}</L> yourself. A shorter length lets more tags place, and more of them by chance.</>
    ]
  },

  // Species tab
  {
    id: 'faq-species-off',
    group: 'Species tab',
    question: 'The Species tab says species detection is off',
    symptoms: <>"Species detection is off", or "The last run … did not detect species".</>,
    causes: [<>The run was made without <C>species</C>.</>],
    fixes: [<>Under Database &amp; taxonomy › Species detection, tick Species. For the bundled reference, tag length 3 with extension 2 is the starting point used by Characterize a run; check these under Tagging, then run again. Only tags that actually reach 7 residues contribute to the species report. See <L to="species-howto">How species detection works</L>.</>]
  },
  {
    id: 'faq-species-short',
    group: 'Species tab',
    question: 'Tags are too short for the species reference',
    symptoms: <>The Species tab or the message beside Run says the tags cannot reach the index length k = 7.</>,
    causes: [<>The species reference stores protein pieces of 7 residues (<L to="gloss-kmer">k-mers</L>). A tag shorter than that cannot be looked up, so FASTag refuses the run. The longest seed length plus 2 × extension must reach 7.</>],
    fixes: [<>Use the extension fix offered above Run. For the bundled reference, tag length 3 with extension 2 can reach 7 residues, as in Characterize a run; a seed length of 7 also works. With a custom index, the longest seed length plus 2 × extension must reach its k. Only tags that actually reach k contribute: check the Evidence card afterwards.</>]
  },
  {
    id: 'faq-species-none',
    group: 'Species tab',
    question: 'No organism was supported by the tags',
    symptoms: <>The run finished, and the Species tab says no taxon was supported.</>,
    causes: [
      <>Too few tags were found in the reference: an organism (a <L to="gloss-taxon">taxon</L>) needs at least 5 supporting spectra to be listed.</>,
      <>A sequence database was set, so only its matching tags counted.</>,
      <>Too small a subsample, or few tags overall (see <L to="faq-no-tags">Few or no tags</L>).</>
    ],
    fixes: [<>Run without a sequence database and with more spectra. This is a negative result, not an error.</>]
  },
  {
    id: 'faq-species-unexpected',
    group: 'Species tab',
    question: 'The expected organism ranks low, or unexpected relatives rank high',
    symptoms: <>Close relatives of the sample (Macaca next to Homo), or unrelated organisms, appear near the top.</>,
    causes: [
      <>Close relatives share most short protein pieces, so they share evidence. The top organism usually still leads, but only by a few percent.</>,
      <>The organism is not in the reference (about 50 genera), so it cannot be called. It may show up as a related genus that is in the reference, or give little evidence at all.</>,
      <>Common contaminants such as trypsin (Sus), serum albumin (Bos) or keratin (Homo) are often in the sample. See <L to="species-contaminants">Common contaminants</L>.</>,
      <><L to="gloss-gapped">Gapped tags</L> were included (<C>species_use_gapped</C>), or the spectra are low resolution.</>
    ],
    fixes: [
      <>On high-resolution data with the relatives in the reference, try <L to="species-deconvolve">deconvolution</L>.</>,
      <>Read the call at the genus or family level. See <L to="species-limits">When to trust a call</L>.</>
    ]
  },
  {
    id: 'faq-species-reference',
    group: 'Species tab',
    question: 'The run fails because the species reference is missing',
    symptoms: <>FASTag&apos;s reason says it found no taxonomy, or could not load the index.</>,
    causes: [
      <>The species reference is not where FASTag looks for it, next to the program. Every desktop app downloaded from the release page includes it, packed (tax_k7.ftz, 219 MB); a build of your own or a copied install may not.</>,
      <>An index, nodes or names file of your own was given without the other two.</>
    ],
    fixes: [
      <>Clear all three reference fields to use the bundled reference, or give all three.</>,
      <>If the taxonomy files that come with the app are missing, install the app again.</>,
      <>
        For a build or install without the index: download {TAXONOMY_ASSET} from the release page and unpack it (for example with <code>tar -xzf {TAXONOMY_ASSET}</code>). Copy tax_k7.taxdb from its share-FASTag-taxonomy folder into the folder the check before the run names, or set the environment variable FASTAG_TAXONOMY_DIR to the unpacked share-FASTag-taxonomy folder itself, which holds the taxonomy files beside the index, and start the app again. The experimental decoy presence call also needs its settings file: species_call.tsv in that folder, which the index-only download lacks (it is in data/taxonomy of the FASTag sources), or a file of your own under <L to="param-species_call_params">{humanName('species_call_params')}</L>. Or turn the species report off.
      </>
    ]
  },

  // Digest tab
  {
    id: 'faq-digest-empty',
    group: 'Digest tab',
    question: 'The Digest tab is empty',
    symptoms: <>The Digest tab offers only to open a report.</>,
    causes: [<>The run wrote none of the digest, label or mass-gap reports. FASTag writes them only when asked; Characterize a run asks for the digest and label reports.</>],
    fixes: [
      <>In Outputs &amp; run, check <strong>Digest report</strong> and <strong>Label report</strong>, or choose Characterize a run. The <strong>Mass-gap report</strong> belongs to the Mass-shift survey and needs a protein database for the tag placements. See <L to="digest">The Digest tab</L>.</>
    ]
  },
  ...DIGEST_REASONS.map((k) => ({ id: `faq-digest-${k}`, group: 'Digest tab', ...DIGEST[k] })),

  // Mass shifts tab (D. Tabb's report on 1.23.2)
  {
    id: 'faq-mass-shift-lines',
    group: 'Mass shifts tab',
    question: 'A tall peak in the mass-shift chart has no bronze line, or a dotted one',
    symptoms: <>The gap chart of the Mass shifts tab draws gray sticks; some carry a full or a dotted bronze line, others, tall ones among them, none.</>,
    causes: [
      <>
        A bronze line is one of the 68 known masses of a bundled list (the mass-gap report&apos;s 38 modifications and 30 more common deltas; exact isobars among them are named together), drawn when a row of 2
        spectra or more lies within the matching window. It matches on mass alone and shows the site the modification usually has, not the site observed. A mass the list does not hold gets no line: a
        fixed-modification replacement (−43.0 Da is Methyl in place of Carbamidomethyl on C), an extension or truncation, an unknown shift.
      </>,
      <>A dotted line is not a modification: an isotope error (+1.003 or +2.007 Da, the precursor&apos;s 13C peak was picked) or the residue of a missed cleavage (K +128.095 Da, R +156.101 Da).</>,
      <>At ±650 Da dozens of rows share a pixel, so a small shift sits beside the tall zero stick.</>
    ],
    fixes: [
      <>
        Read the row&apos;s <strong>Best name</strong> in the Mass-shift table or in the chart&apos;s tooltip: it is FASTag&apos;s own reading. A name with sites (Oxidation@W/M) rests on localized spectra: the row&apos;s own,
        whose Sites column says how many spectra a site rests on, or for a 13C isotope variant its parent row&apos;s. A name without sites comes from the mass alone: an isotope error, or a composition of the mass-gap
        report&apos;s list. So a row without localized spectra can have a name.
      </>,
      <>
        Zoom in: <strong>±25 Da</strong> for small shifts, or drag across the chart; the Bins table then lists the gaps of the zoom. See <L to="workflow-shift-reading">Reading the mass-shift chart and tables</L>.
      </>
    ]
  },
  {
    // On an aged-lens run: no beta-elimination in the survey.
    id: 'faq-shift-dha',
    group: 'Mass shifts tab',
    question: 'Looking for beta-elimination: no dehydroalanine or dehydrobutyrine in the Mass-shift survey',
    symptoms: (
      <>
        A sample expected to carry dehydroalanine (DHA, from serine or cysteine) or dehydrobutyrine (DHB, from threonine) shows no row named Dehydrated on S or T. The rows at −18.011 Da are unlocalized, of Observation class loss, or read as Glu-&gt;pyro-Glu.
      </>
    ),
    causes: [
      <>
        Under the default <L to="param-delta_loc_model">{humanName('delta_loc_model')}</L>, <em>strict</em>, a peak of a shifted fragment that could be the water or ammonia loss of an observed unshifted fragment does not count as site evidence. In HCD spectra such loss peaks are common, and a −18.011 Da gap moves every fragment that carries it onto exactly such a peak. Strict keeps water losses from being localized as modifications, and so it leaves a dehydrated residue unlocalized too.
      </>,
      <>
        The survey classes a gap before it names one, and a −18.011 Da gap is a loss (H2O) before it is a residue: in the Mass-shift table such rows are of Observation class loss, even when their gaps are localized on S or T.
      </>,
      <>
        −18.011 Da is an exact isobar of Glu-&gt;pyro-Glu (N-term E) and of a water loss. The mass-gap report&apos;s list has Glu-&gt;pyro-Glu but not Dehydrated, so the Composition column reads such a row as Glu-&gt;pyro-Glu; mass alone cannot choose.
      </>,
      <>
        Other forms have other masses: DHA from cysteine is −91.009 Da against carbamidomethylated cysteine (named <code>Cys-&gt;Dha@C[-Carbamidomethyl]</code>), and DHA or DHB together with an oxidation or a deamidation on the same peptide gives the sum (−2.016 or −17.027 Da), which the survey does not read as DHA or DHB (−17.027 Da is also Gln-&gt;pyro-Glu).
      </>,
      <>A gap is seen only where a placed tag leaves the modified residue in the gap: most modified peptides of a run are placed exactly elsewhere, or not at all.</>
    ],
    fixes: [
      <>
        Set {humanName('delta_loc_model')} (Advanced › {groupOf('delta_loc_model')}) to <em>unique</em> (on the command line <C>-delta_loc_model unique</C>) and run again: loss peaks then count as site evidence, so −18.011 Da gaps can be localized on S or T. Expect some water losses to be localized as well.
      </>,
      <>
        In the Mass-shift table, read the rows at −18.011 Da whose Observation class is loss: <strong>Sites</strong> and <strong>Unimod match</strong> say where their localized spectra sit. S or T (Dehydrated@S/T) is a beta-elimination candidate, an N-terminal E is pyro-Glu, and a row without localized spectra leaves every reading open: its Best name, without sites (Glu-&gt;pyro-Glu), comes from the mass alone. See <L to="workflow-shift-reading">Reading the mass-shift chart and tables</L>.
      </>,
      <>Every such row is a candidate, not an identification: confirm it with a database search that has Dehydrated (S, T) as a variable modification (and Cys-&gt;Dha (C) for cysteine).</>
    ]
  },

  // Files
  {
    id: 'faq-input',
    group: 'Files',
    question: 'The input file cannot be read',
    symptoms: <>The run fails with exit code 1, 2, 3, 4 or 6, and the reason names the input.</>,
    causes: [
      <>The file was moved, renamed or deleted after it was chosen (&quot;File not found&quot;, exit code 1).</>,
      <>The file is not mzML, mzPeak, MGF, Thermo .raw or a Bruker timsTOF .d folder or .d.zip archive. A .raw needs a FASTag build with Thermo support (every download but the Linux AppImage); other vendor formats need conversion to mzML first. A Waters .raw folder and an Agilent .d folder are such formats: the input checks say the file is no Thermo .raw file, or that the .d folder has no analysis.tdf.</>,
      <>The mzML or MGF file is compressed other than with gzip (.bz2, .zip), or a .gz file is not really gzip-compressed (a renamed file); FASTag reads .mzML.gz and .mgf.gz, and every other format uncompressed. A .gz file that is cut short (an incomplete download) fails with exit code 3.</>,
      <>The MGF file is cut short, or holds no BEGIN IONS block.</>,
      <>The mzPeak file uses an encoding OpenMS cannot decode.</>
    ],
    fixes: [
      <>Convert vendor files first, for example with msconvert or ThermoRawFileParser (to mzML). Decompress a .bz2 or .zip file, or compress it with gzip instead, and download a cut-short .gz again. See <L to="files-inputs">Input files</L>.</>
    ]
  },
  {
    id: 'faq-cannot-write',
    group: 'Files',
    question: 'An output cannot be written',
    symptoms: <>The run fails with exit code 5 ("Cannot open output file", "Failed writing") or 6 ("name the same file").</>,
    causes: [
      <>The folder cannot be written to, or the disk is full (exit code 5).</>,
      <>The folder takes no new file (read-only) although the output file in it could be written: FASTag writes every output under a temporary name and renames it, never in place, so it refuses the output (exit code 5).</>,
      <>Two outputs name the same file, or an output names the input file (exit code 6).</>
    ],
    fixes: [<>Choose another folder or file name under Output, or free disk space.</>]
  },
  {
    id: 'faq-export-partial',
    group: 'Files',
    question: 'An export to a USB stick or network drive left an incomplete file',
    symptoms: (
      <>
        After the app quit or crashed during an export or save, the file you named is there but shorter than it
        should be, and a new export under that name gives &quot;A file with this name exists. Choose another name.&quot;
      </>
    ),
    causes: [
      <>
        Every export and save is a new file: the app writes it under a temporary name beside the one you chose and
        gives it that name only when it is complete, by a move that never replaces a file. Some drives cannot do
        that move: exFAT (common on USB sticks and SD cards) and many network or other mounted (FUSE) drives. There
        the app creates the file under your name, refusing it if a file appeared there first, and copies the
        content into it. While that copy runs the file is incomplete; if the app stops during it (a crash, a power
        cut), the incomplete file stays. Cancel does not stop this last copy once it has begun. An existing file is
        never replaced or changed, on any drive.
      </>
    ],
    fixes: [
      <>Delete the incomplete file, or choose another name, and export again.</>,
      <>Export to an internal disk (or an APFS, ext4 or NTFS drive) and copy the file to the stick afterwards.</>
    ]
  },
  {
    id: 'faq-out-spectra-none',
    group: 'Files',
    question: 'The spectra file was not written (exit code 13)',
    symptoms: <>The reason says no spectrum carried a reported tag.</>,
    causes: [
      <>With an <L to="gloss-entrapment">entrapment database</L>, every tag left matched only the entrapment database (efwd, erev in Database hit); such spectra are not written.</>,
      <>With "Spectra with tags" set, no spectrum had a tag to write, for example because no tag matched the sequence database.</>
    ],
    fixes: [
      <>Exit code 13 is a failed run: FASTag writes none of its output files, not even the tags table, and an earlier file at an output path stays as it was; the log says why. Clear the “Spectra with tags” output and run again to inspect the tags and reports. An absence of matching spectra does not show that the protein is absent. See <L to="faq-no-tags">Few or no tags</L>.</>
    ]
  },
  {
    id: 'faq-entrapment',
    group: 'Files',
    question: 'The entrapment database is refused (exit code 13)',
    symptoms: <>The reason says the entrapment database shares its sequence space with the target database.</>,
    causes: [<>Every tag that could match the <L to="gloss-entrapment">entrapment database</L> could also match the sequence database, so no chance rate can be estimated. Exit code 13 is a failed run: FASTag writes none of its output files, not even the tags table, and an earlier file at an output path stays as it was; the log says why.</>],
    fixes: [<>Choose a more distant organism for the entrapment database, for example archaea for a human sample.</>]
  },
  {
    id: 'faq-empty-database',
    group: 'Files',
    question: 'The reduced FASTA was not written (exit code 13)',
    symptoms: <>The reason says the reduced database would be empty.</>,
    causes: [
      <>No protein of the shortlist reached the <L to="param-shortlist_min_spectra">Minimum spectra per protein</L> and no <L to="param-shortlist_background">Background proteins</L> were given, so the Reduced FASTA would hold no protein. Neither it nor the Search-engine configuration is written.</>,
      <>Often the run was not digested with trypsin: with the <L to="param-shortlist_protease">Protease</L> set to trypsin and <L to="param-shortlist_force">Write for non-tryptic runs</L> on, the tryptic placement finds almost nothing in, for example, an Asp-N digest.</>
    ],
    fixes: [
      <>Search the full database instead. If the protease is not trypsin, set the Protease (Inputs › About these spectra) to it or to auto. Exit code 13 is a failed run: FASTag writes none of its output files, not even the tags table, and an earlier file at an output path stays as it was; the log says why.</>
    ]
  },

  // Batch runs
  {
    id: 'faq-batch-failed',
    group: 'Batch runs',
    question: 'Some files of a batch failed',
    symptoms: <>A red box "N of M batch jobs failed", and failed files marked in the batch list.</>,
    causes: [<>Each failed file has its own reason, shown in the red box and on the file in the batch list.</>],
    fixes: [<>Fix the cause, then click Retry failed: it runs only the failed files again. See <L to="start-batch">Batch runs</L>.</>]
  },

  // Installing
  {
    id: 'faq-windows-install',
    group: 'Installing',
    question: 'Where FASTag installs on Windows, and what uninstall leaves',
    symptoms: <>You need to know where the app, its data and its settings are, how much space it takes, or how to deploy it to many PCs.</>,
    causes: [
      <>
        The app: for all users in C:\Program Files\FASTag (the choice preselected when an administrator starts the installer), or for one user in
        %LOCALAPPDATA%\Programs\FASTag (no administrator needed; an install of 1.13.3 or earlier stays in %LOCALAPPDATA%\FASTag). About 0.6 GB,
        with the taxonomy index of the species report packed inside (tax_k7.ftz, 219 MB).
      </>,
      <>
        The unpacked taxonomy index: the first species run unpacks it once into %LOCALAPPDATA%\de.openms.fastag\taxdb (1.14 GB). See{' '}
        <L to="faq-taxonomy-cache">The first species run takes longer</L>.
      </>,
      <>Settings: %APPDATA%\de.openms.fastag (they follow you to other PCs). History, run records and the failure log: %LOCALAPPDATA%\de.openms.fastag, with the WebView2 data. Outputs: where you chose, beside the input by default.</>,
      <>The app needs the Microsoft Edge WebView2 runtime, which current Windows 10 and 11 have. It also runs on Windows on ARM64 (emulated).</>
    ],
    fixes: [
      <>Silent install: {WINDOWS_SETUP_ASSET} /S (for all users when run as administrator), /S /AllUsers or /S /CurrentUser. Silent uninstall: uninstall.exe /S in the install folder.</>,
      <>Installing for all users removes a per-user install of FASTag first (and the other way round, for an administrator), so an upgrade leaves one copy.</>,
      <>
        Uninstall removes the installed files, the packed index among them, and the Start-menu entry. It keeps your settings, your history and the unpacked index
        (%LOCALAPPDATA%\de.openms.fastag\taxdb, 1.14 GB) unless you tick Delete app data, keeps an index you copied into the install folder yourself, and never touches
        your outputs (unless you saved them inside the app&apos;s data folders, which Delete app data removes).
      </>
    ]
  },
  {
    id: 'faq-taxonomy-cache',
    group: 'Installing',
    question: 'The first species run takes longer, and 1.14 GB appeared in a cache folder',
    symptoms: <>The first run with the species report takes a few seconds longer than later ones, and a folder named taxdb holds a file of about 1.14 GB.</>,
    causes: [
      <>
        The app ships the taxonomy index of the species report in packed form (tax_k7.ftz, 219 MB). The first species run unpacks it once into a folder in your own user
        account, and later runs read it from there. That folder is ~/Library/Caches/de.openms.fastag/taxdb on macOS, ~/.cache/de.openms.fastag/taxdb on Linux (or
        de.openms.fastag/taxdb in XDG_CACHE_HOME, when that is set to a full path) and %LOCALAPPDATA%\de.openms.fastag\taxdb on Windows. On a fast computer the unpacking takes
        about 3 seconds.
      </>,
      <>If several runs start at the same time, only one unpacks the index and the others wait for it, for up to 5 minutes by default (FASTAG_TAXDB_CACHE_WAIT, in seconds); a run that waits longer unpacks the index in memory for itself.</>
    ],
    fixes: [
      <>Nothing needs fixing. You can delete the taxdb folder to free the space; the next species run unpacks the index again.</>,
      <>
        To keep the unpacked index elsewhere, for example on a larger disk, set the environment variable FASTAG_TAXDB_CACHE to a new folder of its own: FASTag creates it private to your account, and does not use a folder that other accounts can write (it then unpacks in memory). Set it to off to unpack the
        index in memory for every species run instead: that needs no disk space, but each run takes longer and needs about 1.4 GB of memory. When the folder cannot
        be used, FASTag unpacks in memory and says so in the log.
      </>,
      <>
        On Windows, uninstalling keeps the unpacked index unless you tick Delete app data, which removes the app&apos;s data folders and what lies inside them; a folder you set with FASTAG_TAXDB_CACHE outside them is not removed. See <L to="faq-windows-install">Where FASTag installs on Windows</L>.
      </>
    ]
  }
]

export const FAQ_BY_ID = new Map(FAQ.map((f) => [f.id, f]))

/// The entry for a failure message from FASTag or the app.
export const CLASSES: [RegExp, string][] = [
  [/FASTAG_REFUSED reason=raw_dia|' is raw \S*DIA\b|-acquisition_check warn/, 'faq-raw-dia'],
  [/cannot reach the index k/, 'faq-species-short'],
  [/-species: no |[Nn]o taxonomy directory|Failed to load (-taxdb|taxonomy)|no shipped species_call\.tsv/, 'faq-species-reference'],
  [/shipped digest data|no shipped \w+ proteome|FASTAG_DIGEST_DIR|FASTAG_ALKYLATION_DIR/, 'faq-shipped-data'],
  [/Unknown modification/, 'faq-modification'],
  [/reach the minimum filter length/, 'faq-min-filter'],
  [/No spectrum carried a reported tag/, 'faq-out-spectra-none'],
  [/entrapment database shares/i, 'faq-entrapment'],
  [/reduced database would be empty/, 'faq-empty-database'],
  [/Cannot open output file|Failed writing|Cannot write|disk full|name the same file|is the input file/i, 'faq-cannot-write'],
  [/runs only with the program of its own version|does not match the app/, 'faq-version-mismatch'],
  [/could not start|cannot start|cannot (run|execute)/i, 'faq-will-not-start'],
  [/^Input '|is neither|BEGIN IONS|File not found|not readable|does not exist|compressed|mzPeak support|cannot be (read|opened|decoded)|this build cannot read|gzip stream ends early|gzip data are damaged|no Thermo \.raw file|not a Thermo \.raw file|no analysis\.tdf|no \.d directory with analysis\.tdf/i, 'faq-input']
]
export function faqForMessage(text: string): string {
  return CLASSES.find(([re]) => re.test(text))?.[1] ?? 'faq-run-failed'
}
