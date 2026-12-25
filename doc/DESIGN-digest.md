# Digest, label and mass-gap reports

## Purpose

Three opt-in reports that describe how a run was digested and labelled, computed from the tags FASTag
already reports:

- `-digest_out`: the terminal residues of the tags and the protease call they support;
- `-label_out`: isobaric label gaps at either tag end (N- and C-terminal counts pooled, each given in the description) and heavy SILAC residues;
- `-massgap_out`: the precursor-vs-peptide mass-gap distribution, Cys alkylation counts and gap
  explanations as modification combinations.

FASTag reports measurements: counts, log-likelihoods, the call, its margin and the no-call reason.
Interpretation (confidence, thresholds for evidence) stays with the caller; see the last section.
The counting reproduces prose-auto 0.1.3 (`prose_auto/external.py`, `prose_auto/delta_combos.py`),
but on the internal doubles instead of the 4-decimal tag TSV values.

The tag TSV, `-recon_out`, `-delta_out` and the species report are byte-identical with and without
these options; `-out_spectra` mzML records every parameter, so it lists the new options and their
values. The three passes of a typical caller stay separate runs
(species at k=7, termini at k=4, mass gaps with `-recon_fasta`), since their settings differ.

## File format

Long-form TSV, one header row, no comment lines:

```
section	key	value	n	description
```

| Column | Content |
|---|---|
| `section` | group of rows (below) |
| `key` | name within the section; dotted sub-keys, e.g. `C.P1.K` |
| `value` | integer, decimal (shortest round-trip form of the double), or a word |
| `n` | number of tags or spectra the value is based on; `-` if none |
| `description` | one factual English sentence with the numbers, no confidence wording |

Example descriptions: "A share of 0.127 of the C-terminal tag ends are K or R, labelled ones
included." and "Chymotrypsin fits 0.673 log-likelihood per tag end better than unspecific." Every file starts with `run` rows: `version`,
`input`, `fragment_tolerance`, `fragment_tolerance_unit`, `tag_length`, `subsample_fraction`,
`subsample_spectra`, then the report's own settings: for `-digest_out` `window_da`, `tag_min`,
`background_share`, `models` and `background`; for `-label_out` `window_da`, `low_resolution` and
`silac_min`; for `-massgap_out` `window_da` (the window in effect), `min_spectra`, `min_share`,
`min_bin`, `max_mods` and `mods` (the number of modifications combined). `-massgap_top`,
`-massgap_silac_share` and `-massgap_silac_min` have no run row: the first sets how many `top` rows
there are, and the other two are named in the `silac call` description.

## Counting rules (`-digest_out`, `-label_out`)

All counts are over the tag rows FASTag writes (after `-max_tags`, `-max_evalue`, deduplication
and, with `-fasta`, the database filter, whose `efwd`/`erev` entrapment rows count too),
filtered as in `fastag_termini`: `gapped == 0` and `evalue <= 1`. Let `c` and `n` be the sorted
`cterm_mass` and `nterm_mass` values of these tags and `near(v, m)` the number of values within
`m ± w`, both ends inclusive, `w = -digest_window` (0.008 Da, `TERMINUS_WINDOW_DA`). Residue masses
are 0.1.3's table `_RES` (Ile (I) counted as Leu (L), C = 160.03065 for carbamidomethyl), H2O = 18.010565.

| Quantity | Definition (0.1.3 name) |
|---|---|
| `tags_filtered` | number of filtered tags (`len(c)`) |
| unmerged `C.<r>` | `near(c, m_r) + near(n, m_r + H2O)` for r in K, K+TMT, K+TMTpro, K+iTRAQ4, K+8, R, R+10 (`res`) |
| unmerged `N.<r>` | `near(n, m_r)` for the same r |
| `tot` | sum of `res` over all residue keys, including the labelled ones (`tot`) |
| `C.P1.<aa>` | merged C-terminal count: as `res`, with K+TMT, K+TMTpro, K+iTRAQ4 and K+8 added to K, R+10 left out (`cterm`) |
| `N.P1'.<aa>` | merged N-terminal count: `near(n, m)` with the same merging (`nterm`) |
| `n_c`, `n_n` | sums of the merged C- and N-terminal counts |
| `kr` | share of `tot` on keys starting with K or R (`kr`) |
| `anchors_LVFYM` | share of `tot` on L, V, F, Y, M |

Positions use the protease notation of Schechter and Berger: the cleavage falls between P1 and P1';
P1 is the last residue before it, P2 the one before P1, and P1' the first residue after it.
Positions P4..P2 and P2'..P4' come from the tag sequence of each tag counted at P1 or P1': a tag counted
through `cterm_mass` gives P2..P4 as its last three residues (right to left), one counted through
`nterm_mass + H2O` (a reversed b-ion tag) gives them as its first three, and one counted at P1' gives
P2'..P4' as its first three. Residues outside the 19-letter alphabet are not counted at that position.
The classifier uses P1 and P1' only.

**Classifier** (`protease_call`, `_tag_models`). For each model and end, the mixed distribution is
`p'(a) = (1 − s)·p(a) + s·bg(a)` over the 19 residues, `s = -digest_background_share` (0.05,
`NONSPECIFIC_SHARE`), with the background of the same end. The score is the multinomial
log-likelihood `Σ k_a·ln(p'(a)/Σp')` of the C-terminal counts plus, only when `n_n ≥ -digest_tag_min`
(100, `TAG_MIN`), that of the N-terminal counts. Sums run in the residue order `GASPVTCLNDQKEMHFRYW`, as in 0.1.3, and add
as Python's `sum()` does (Neumaier-compensated, CPython ≥ 3.12). The call
is the top model; the runner-up is the best model of **another class**; the margin is the score
difference divided by `n_c` (plus `n_n` when the N end is used). Ties go to the model listed first, and
a score that is not a number ranks last; an exact tie between the call and the runner-up is no call
(`tie`), never a margin of 0.

## `-digest_out` sections

| Section | Keys | Value |
|---|---|---|
| `run` | as above, plus `window_da`, `tag_min`, `background_share`, `models` (`shipped` or path), `background` (`shipped_human`, `fasta:<path>` or `models_table`; for a FASTA the sentence says whether a pseudocount was added) | |
| `meta` | `instrument`, `instrument_model`, `native_id_format` (accession), `ion_mobility` (`yes`/`no`/`absent`), `ion_mobility_unit` (`1/K0`, `ms`, `FAIMS CV`, `other` or `-`), `ms2_scan_window_low` (median lower limit, m/z), `ms2_first_peak_mz` (median m/z of the first peak of each MS2, the input of 0.1.3's gate), `ms2_whole_intensity_share` (share of the MS2 peak intensities above 0 that are whole numbers; `n` = those peaks) | word, m/z or decimal |
| `count` | `tags_filtered`, `tot`, `n_c`, `n_n` | integer |
| `residue` | `C.K`, `C.K+TMT`, `C.K+TMTpro`, `C.K+iTRAQ4`, `C.K+8`, `C.R`, `C.R+10`, same with `N.` | integer |
| `pos` | `C.P4.<aa>` .. `C.P1.<aa>`, `N.P1'.<aa>` .. `N.P4'.<aa>` (19 residues each) | integer |
| `share` | `kr`, `anchors_LVFYM`, `nterm_D` | decimal |
| `model` | `<model>.loglik`, `<model>.class`, and `<model>.C.<aa>`, `<model>.N.<aa>` (the model's distribution, normalised, before mixing; an end that is the background has the background's values), all written when `n_c ≥ tag_min` | decimal, word |
| `background` | `C.<aa>`, `N.<aa>` (19 residues each): the background in use, normalised | decimal |
| `call` | `status` (`call`/`no_call`); on a call `model`, `class`, `runner_up`, `runner_up_class`, `margin` (log-likelihood per tag), `uses_nterm`; on no call `reason`, and on a tie `tied` (the tied models) | |
| `nocall` | `low_resolution`, `timstof`, `ms2_scan_window`, `ms2_first_peak`, `ion_counts`, `few_tags`, `nonfinite_score`, `tie`: whether each rule fired (`yes`/`no`/`unknown`) | word |

No call is written as `status no_call` with a `reason`, never as a call with margin 0.

## No-call rules and metadata

Checked in this order; `reason` is the first that fires, and `nocall` lists all of them.

| Rule | Fires when | Source |
|---|---|---|
| `low_resolution` | `-fragment_tolerance_unit Da`, or (1.16.3) a ppm run where more than half of the filtered tags come from spectra tagged at a Da tolerance (ion-trap MS2 at `-fragment_tolerance_itms` under `-tolerance_by_analyzer on`; `Digest::reportSettings`); `n` is then the number of Da-tagged tags, also when fewer than half are (the row stays `no` and says so) | option, per-spectrum tolerance; the file is still written |
| `timstof` | instrument name or model contains "timsTOF", or the native ID format is Bruker TDF (MS:1002818/MS:1002819), or MS2 ion mobility is in 1/K0 | metadata |
| `ms2_scan_window` | median MS2 scan-window lower limit > y1(K) + 0.1 = 147.2128 m/z (`Y1_K`); not 0.1.3's gate | metadata |
| `ms2_first_peak` | median m/z of the lowest peak of each MS2 > 147.2128 (0.1.3's gate, `external.py` `ms2_low_mz > Y1_K + 0.1`, there over a sample of 20,000 MS2) | peaks |
| `ion_counts` | the input names no instrument, model or native ID format (`timstof` reads `unknown`) and at least half of the MS2 peak intensities above 0 are whole numbers (`kWholeShare` 0.5); zero-intensity peaks are left out; native ID formats that name no vendor count as none: MS:1000774/MS:1000775 (multiple/single peak list), MS:1000776 (scan number only), MS:1000777 (spectrum identifier, which OpenMS writes when the type is unknown) and MS:1000824 (no nativeID format); `no` whenever real metadata is present, `unknown` without peaks; not in 0.1.3 | peaks |
| `few_tags` | `tot < tag_min` (gate in `fastag_termini`) or `n_c < tag_min` (gate in `protease_call`) | counts |
| `nonfinite_score` | the call's or the runner-up's log-likelihood is not finite: a residue seen at the tag ends has probability 0 (0.1.3 raises `ValueError` here) | scores |
| `tie` | the runner-up's log-likelihood equals the call's (e.g. Asp-N, Lys-N and unspecific when the N end is not used) | scores |

Metadata (OpenMS develop APIs):

- **Instrument:** `ExperimentalSettings::getInstrument()` → `Instrument::getName()`, `getModel()`;
  native ID format `ExperimentalSettings::getSourceFiles()` → `SourceFile::getNativeIDTypeAccession()`.
  MS:1000774, MS:1000775, MS:1000776, MS:1000777 and MS:1000824 are reported in `native_id_format`
  but name no vendor, so `timstof` and `ion_counts` treat them as absent.
  mzML: the run header read with `MzMLFile` and `PeakFileOptions::setMetadataOnly(true)` (parsing stops
  at `<spectrumList>`), because FASTag's fast mzML reader skips run-level metadata. mzPeak: the
  `ExperimentalSettings` that `MzPeakFile::transform` hands to FASTag's consumer.
- **Ion mobility:** `IMTypes::determineIMFormat(const MSSpectrum&)` (`IMFormat::IM_PEAK` /
  `IM_SPECTRUM`), unit from `MSSpectrum::getIMData()` (per-peak arrays, `containsIMData()`) or
  `MSSpectrum::getDriftTimeUnit()`; `DriftTimeUnit::VSSC` means TIMS. FAIMS
  (`FAIMS_COMPENSATION_VOLTAGE`) is ion mobility but not timsTOF.
- **Scan window:** `SpectrumSettings::getInstrumentSettings()` → `InstrumentSettings::getScanWindows()`
  → `ScanWindow::begin` (lowest per MS2, median over MS2). The fast mzML reader reads the scan window and
  the scan's ion mobility cvParams for this.

When a rule's metadata is missing, the rule reads `unknown`, the call is made normally, and the
`description` says "metadata absent".

**Why the metadata rules exist, and what replaces them without metadata.** prose-auto 0.1.3 makes no
call on timsTOF (ddaPASEF, diaPASEF), where C-terminal R is nearly invisible (unusable on its 23
DIA/timsTOF runs), and on MS2 that start above y1 of K (147.11), where the C-terminal K and R ions
cannot be seen. `ms2_first_peak` is 0.1.3's own gate for the second case and needs no metadata;
`ms2_scan_window` reads the same thing from the scan window. An MGF (and a converted pseudo-spectrum
mzML) names no instrument, native ID format or scan window, so `timstof` and `ms2_scan_window` read
`unknown` there. `ion_counts` stands in for `timstof` on such input: timsTOF intensities are ion
counts, whole numbers, and Orbitrap intensities are not. Measured on public runs (FASTag 1.9.0
differential set and MGFs written by `tools/mzml_to_mgf.py`):

| Runs (mzML and MGF of each give the same share) | whole-number share |
|---|---|
| 35 Orbitrap runs (Q Exactive, Exploris, Fusion, Lumos, Eclipse, Velos, Elite, Astral) | 0.00001 – 0.008 |
| 11 timsTOF runs (PXD017703, PXD047793 diaTracer; PXD010012, PXD054073 ddaPASEF) | 0.957 – 1 |

MGF writers that cut intensities to 6 significant digits (OpenMS FileConverter) raise the share of
Orbitrap data, because large intensities then end in zeros: rewritten with `%g`, the Orbitrap MGFs
of the parity set (35 runs, first 2 million peaks above 0 of each) reach 0.0006 to 0.187 (median
0.066), against 0.0000 to 0.0095 as written. The threshold 0.5 is still above that, but an
Orbitrap run whose MS2 intensities are mostly at or above 1e5 and written with 6 significant digits,
or an MGF whose writer rounds intensities to integers, would cross it and be withheld while its mzML
is called. Independently written Orbitrap MGFs (jpr-bench PXD000001 0.016, PXD003531 0.0011,
PXD076528 subset 0.0002) stay low. Every timsTOF mzML with
metadata is withheld by `timstof` (11 runs), and every scan-window run by `ms2_scan_window` (11 runs).
Their MGFs are withheld too: by `ms2_first_peak` on all 11 scan-window runs and on 11 of the 12
timsTOF MGFs, and by `ion_counts` on all 12. Only one of the 12 needs `ion_counts`: PXD054073's own
deposited AlphaTims MGF (centroided, median first peak 131.5; the MGF written from the run's
mzpeak-convert mzML has 185.1): under the earlier rules it is called `unspecific`, on a HeLa tryptic
digest. Every Orbitrap MGF whose mzML is called (19 runs) keeps the call. On the 1.9.0 differential set (199 runs, 43 of them converted
pseudo-spectra without metadata, whole-number share at most 0.038) `ion_counts` fires on none, and
every other row is unchanged. Converted timsTOF pseudo-spectra whose intensities are not whole numbers
are not caught by it; there `ms2_first_peak` fired on every timsTOF run of the set. Other TOF
instruments that write ion counts (SCIEX, Agilent, Waters) are withheld the same way when their
metadata is missing; with metadata `ion_counts` reads `no` and `timstof` decides. An mzML that
OpenMS writes from an MGF names only a native ID format without vendor (FileConverter: the generic
MS:1000777; FASTag `-out_spectra`: the peak-list MS:1000774), which is not metadata: `timstof` reads `unknown` there and `ion_counts` decides, so
PXD054073's AlphaTims MGF converted to mzML is withheld as the MGF is (before this, its mzML was
called `unspecific`). timsTOF MGFs whose intensities were scaled or averaged (not whole numbers) are
not caught; zero-intensity peaks are left out of the share, so profile-like MGFs padded with zeros
do not fire the rule. The rule comes after
`ms2_first_peak`, so it changes no reason that 1.9.0 already gave.

### Instrument class of the detection weights (1.12, #3c)

`meta instrument_class` (written with any 1.12 v2 option) picks the detection weights of
`-digest_detection shipped`. Detection is a property of the MS2 analyzer and the fragmentation,
so the class is read from them, not from the instrument name alone (`Digest::instrumentClass`):

- `timstof`: the `timstof` or `ion_counts` no-call rule reads `yes`.
- `orbitrap_hcd`: an Orbitrap-family run (name or model contains Orbitrap, Q Exactive, Exploris,
  Astral, Lumos, Fusion, Eclipse or Ascend, or the run header lists an Orbitrap analyzer) whose MS2
  are mostly beam-type CID (HCD: PSI-MS MS:1000422, or a filter-string `@hcd` token when the
  activation terms say nothing) and not mostly read in the ion trap (`ITMS` filter strings). With no
  activation information at all, only the HCD-only families (Q Exactive, Exploris, Astral) or a
  header with an Orbitrap and no ion-trap analyzer.
- `other`: everything else, in particular LTQ Orbitrap, Velos and Elite runs with ion-trap CID MS2
  (the vendored LTQ Orbitrap XL fixture is `other`).

The per-MS2 counts are taken in the tagging loop only with `-digest_out`. This rule is fixed before
the DEV fit, so the fitted `orbitrap_hcd` weights pool no ion-trap CID runs; PREREG-chem.md records
it when it is written.

### Digestion quality (1.13, `-digest_quality`, experimental)

`-digest_quality <enzyme>` appends a `quality` section after every other `-digest_out` row (so the
report without it, and its 1.12 rows with it, are byte-identical to 1.12). `<enzyme>` is a model of
the table in use (`Trypsin`, `Asp-N`, ...; another name stops with exit code 6) or `auto`, the model of
the report's `call` (after every 1.12 rule, `-digest_min_confidence` included); a no-call is
`status not_measured`, `reason no_call`. Counted from the tags alone, no database.

For each end of the model that is not the background (`C` = P1; `N` = P1' for Asp-N and Lys-N):

| Key | Value |
|---|---|
| `<E>.sites` | the cleaving residues S: model probability above the background's, both normalised over the 19 (Trypsin `K,R`) |
| `<E>.ends` | the merged P1 (P1') counts, `count.n_c` (`n_n`); the sentence says how many are at S |
| `<E>.measured` | `yes` when the ends are ≥ `-digest_tag_min`; else `no` and no further rows for that end |
| `<E>.mc_measured` | `yes` when the ends at S (the specific ends; the `n` column) are ≥ `-digest_tag_min` as well; else `no`, a row `<E>.mc_reason` `mc_few_specific`, and `mc_site_share` and `mc_retention` are `-` (the counts and the non-specific rows are still written) |
| `<E>.nonspecific_share` | share of the ends whose P1 is not in S |
| `<E>.nonspecific_mle` | the background share s in [0, 1] that maximises Σ k_a ln((1 − s) p_a + s bg_a) over the P1 counts k (the classifier's mixture with s estimated; concave, bisection). It counts the non-specific ends that fall on S by chance too |
| `<E>.mc_positions` | residues at P2..P4 (P2'..P4') of the tags counted at a P1 (P1') in S; the positions are the tag residues next to the end, as for `pos` (`TerminusCounter::cq`, `nq`) |
| `<E>.mc_sites` | of them in S: internal cleavage sites of a peptide with a specific end, i.e. missed cleavages |
| `<E>.mc_site_share` | `mc_sites / mc_positions`; `-` when `mc_measured` is `no` |
| `<E>.mc_background_share` | b_S, the background share of S |
| `<E>.mc_retention` | (mc_sites / (mc_positions − mc_sites)) / (b_S / (1 − b_S)): the odds of a site at an internal position against the background; 0 = every site cut, 1 = as often as in the proteome; `-` when undefined or when `mc_measured` is `no` |

There is no proline rule: K or R before P counts as a site, in the tags and in the Sage reference
below alike. `quality` also has `enzyme`, `basis` (`named` or `call`) and `status` (`measured`,
`not_measured` with `reason` `low_resolution`, `no_call`, `no_specific_end` (every end of the model is
the background, e.g. `unspecific`) or `few_tags`). On a Da fragment tolerance the 0.008 Da tag-end
windows do not hold, so every enzyme, named or `auto`, is `not_measured` with `reason`
`low_resolution` and no end rows, as the protease and label calls of the same report refuse it.

The two gates are separate because the missed-cleavage ratios are built from the specific ends
only: a run with many ends but few at S (a non-tryptic or poorly digested sample with
`-digest_quality Trypsin`) passes the ends gate on the total and would otherwise report an odds
ratio from a handful of counts. In `auto` the model is the `call model` row of a report whose `call
status` is `call` (`Digest::reportQuality`); a no-call, or a model not in the table, is `no_call`.

**Comparison with Sage (descriptive).** The registered evaluation is in
`acceptance/1.13/item23/` (PREREG `acceptance/1.13/PREREG-item23.md`, branch `acceptance/1.13`): FASTag's `C.mc_retention` against the same odds
ratio from Sage's target PSMs (1 % spectrum q-value, K/R C-terminus, P2..P4 of the peptide, same
background) and against Sage's own missed-cleavage share, on public tryptic runs. It reports
correlations and ratios and has no pass/fail criterion; the option stays experimental.
Scored once (2026-11-09, binary of 2fd1297, `-tag_length 4 -subsample_fraction 0.25`, 20 ppm): 32 of
35 runs (one with 43 C-terminal ends is not measured; two have no Sage PSM at 1 %). Spearman 0.83 and
Pearson 0.90 against the Sage odds ratio, Spearman 0.72 against Sage's missed-cleavage share; median
FASTag/Sage ratio 0.86; medians 0.078 (FASTag) and 0.071 (Sage), Sage MC share 0.108, FASTag
`nonspecific_mle` 0.059. That scoring is of 2fd1297, before the `mc_measured` gate and the
`low_resolution` refusal were added; it is not re-scored. Of its 35 runs the gate changes one at the
default `-digest_tag_min 100`: PXD065430_fat (787 ends, about 41 specific), which was not scored
either way (no Sage PSM at 1 %); its `mc_retention` 0.54 is now `-` (`mc_few_specific`). The
`eval` runs are all ppm (the ion-trap runs were excluded), so the Da refusal changes none.

## Model table (`-digest_models`)

```
# source header lines start with #
model	class	end	residue	freq
```

- `end` is `C` (P1) or `N` (P1'). Give `freq` values that sum to 1 for each end of each model and of
  the background. They are mixed with the background as given, before the score normalizes, so a table
  in counts or percentages changes the background share and can change the call.
- `class` drives the runner-up rule: the runner-up is the best model of another class.
- Rows with `model = background` are the mixing component, not a model, and must cover all 19 residues
  at both ends. A table without them is mixed with the FASTA composition when a FASTA is given, else
  with the shipped human background.
- `residue = *` (`freq` `-`) sets that end of a model to the background; an end with no rows is the
  background too.
- The table is read as it is: no renaming and no derived models.

**Background choice.** With `-digest_models`, its `background` rows are used, even when a FASTA is
given. Without `-digest_models`, the shipped table is used with its background replaced by the residue
composition of `-recon_fasta`, else `-fasta`, when one is given (Ile (I) counted as Leu (L), other
letters skipped; read as a stream). When the FASTA lacks one of the 19 residues, one count is added to
every residue, so no model scores −∞. The `run.background` row states which.

**Shipped table** `share/FASTag/digest/digest_models.tsv`, installed beside `share/FASTag/taxonomy`
and found the same way; a binary outside its install tree needs `FASTAG_DIGEST_DIR` set to the
directory. Cleavage rules, uniform over the cleaving residues, the other end background:

| Model | Class | C (P1) | N (P1') |
|---|---|---|---|
| Trypsin | Trypsin | K, R | background |
| Lys-C | Lys-C | K | background |
| Arg-C | Arg-C | R | background |
| Glu-C | Glu-C | E | background |
| Chymotrypsin | Chymotrypsin | F, Y, W, L | background |
| Asp-N | Asp-N | background | D |
| Lys-N | Lys-N | background | K |
| unspecific | unspecific cleavage | background | background |

The residues follow the ExPASy PeptideCutter rules and OpenMS `ProteaseDB` (`Enzymes.xml`), except
Glu-C, which is E only (bicarbonate; `ProteaseDB`'s "glutamyl endopeptidase" also cuts after D). The
background is the residue composition of the UniProt human reference proteome (UP000005640; download
date and counts in the file header), Ile (I) counted as Leu (L), normalized over 19 residues. Source: UniProt
(The UniProt Consortium, *Nucleic Acids Res.* 2025), CC BY 4.0. FASTag ships no MEROPS or MHC Motif
Atlas data: HLA ligand and proteasome models are available only through a user `-digest_models`
table. Tests use synthetic tables.

## `-label_out` sections

| Section | Keys | Value |
|---|---|---|
| `run` | as above, plus `window_da`, `low_resolution` (`yes` on a Da tolerance, where the label windows do not hold, and (1.16.3) on a ppm run whose filtered tags come mostly from spectra tagged at a Da tolerance; `n` = those tags whenever there are any), `silac_min` | |
| `count` | `tags_filtered` | integer |
| `nlabel` | `<L>.count` = `near(n, m) + near(c, m)`, `<L>.background` = the same at `m + 0.5` Da, `<L>.share` = count / `tags_filtered`, for L = `TMT` (229.162932), `TMTpro` (304.207146), `iTRAQ4` (144.102063) (`_NLABEL`) | integer, decimal |
| `heavy` | `K8.share` = `s(K+8) / max(s(K+8) + s(K), 1e-9)`, `R10.share` likewise, with `s = res / tot` as in 0.1.3; `K.tags` = `res[K] + res[K+8]`, `R.tags` = `res[R] + res[R+10]`; `gate` = `yes` when both are ≥ `-digest_silac_min` (50, `SILAC_MIN_TAGS`) | decimal, integer, word |
| `label_call` (1.12, appended last; the rows above are byte-identical to 1.11) | `status` (`call`, `no_call`), `label` (`TMT`, `TMTpro/iTRAQ8` (1.16.3; `TMTpro` before, and when `-digest_window` is below the 1.786 mDa between them), `iTRAQ4`, `SILAC`, joined with `+` when several pass, isobaric first; `label-free` when none passes; `-` on a no call), `basis` (`nterm_gap`, `heavy_share`, `nterm_gap+heavy_share`, `none`), `silac` (`none`, `weak`, `strong`), `reason` (`low_resolution`, `few_tags` (not at the experimental `-label_call_min_tags 0`, 1.13); `-` on a call) | word |

`label_call` is prose-auto 0.1.10's termini label rule (`prose_auto/external.py` `fastag_termini` /
`termini_evidence`, commit e15aaf7), ported rule for rule (`FASTag::Digest::labelCall`):

- no call on a Da tolerance (`low_resolution`; prose-auto runs the termini only on ppm runs; since 1.16.3
  also when more than half of the filtered tags come from spectra tagged at a Da tolerance, the ion-trap
  MS2 that `-tolerance_by_analyzer` (1.15.5, default on) tags at 0.5 Da: their tag-end masses are as
  coarse as on a Da run, and before 1.16.3 such a run was called, mostly label-free) and below
  175 C-terminal tag ends, `count.tot` of `-digest_out` (`few_tags`; prose-auto's `TAG_MIN`; see
  "Label call minimum" below);
- an isobaric label when `<L>.count` ≥ 0.01 × `tags_filtered` and ≥ 20 × max(`<L>.background`, 1);
  the TMTpro row says that iTRAQ8plex has the same mass; since 1.16.3 the label is written
  `TMTpro/iTRAQ8` (`Digest::labelCallName`) while iTRAQ8plex (Unimod 730, 304.205360 Da, 1.786 mDa below
  TMTpro) lies inside the label window (`-digest_window`, 0.008 Da), since the tag ends cannot tell the two
  apart; `-qc_out`'s `reporter_kit` decides between them from the reporter ions (on PXD031575, 262 of 265
  iTRAQ8 runs `itraq8plex`, where the 1.16.2 label call said `TMTpro` on 254);
- SILAC (Lys8/Arg10) when `K8.share` and `R10.share` are both ≥ 0.2, the K/R share (`share.kr` of
  `-digest_out`) rounded to 3 decimals is ≥ 0.8 (`KR_TRYPTIC`; prose-auto compares the rounded value),
  and `heavy.gate` is `yes`; `strong` when both shares are ≥ 0.3, else `weak`.

It reads only the tag-end counts, never the mass-gap result, so `-massgap_out` and `-recon_out` do not
change it. Parity (1.12, i.e. with the 175 minimum, still the default): 100 % identical
calls with prose-auto 0.1.10 on the 193 label-evaluable SDRF runs of
the digest validation (fastag-bench `table_s3_digest_truth_v190.tsv`), run with prose-auto's own
termini command.

### Label call minimum (1.13, backlog #8; `-label_call_min_tags`, removed in 1.14)

1.12 ported prose-auto 0.1.10's `TAG_MIN` (175 C-terminal tag ends) as `no_call few_tags`. prose-auto
itself never returns "no call" for the label: below `TAG_MIN` its termini give no label evidence and its
answer is label-free, the default. Ported as a no-call, it cost 30 of the 193 development runs (28 of
them label-free), and `label_call` scored 150/193 (77.7 %), below "always label-free" (159/193). On the
other 163 runs its label equalled the harness's (prose-auto 0.1.3's thresholds, no tag minimum; 178/193)
(project output `output/jpr-paper/carryover-1.12/label_call.md`, not in this repository; all in-sample).

1.13 added `-label_call_min_tags <n>` (default **175**, the 1.12 rule): the `count.tot` a call needs. At 0
  (experimental) every ppm run is called:
  the isobaric, SILAC and `KR_TRYPTIC` rules above run on whatever ends there are, and when none fires the
  call is label-free. This is the harness rule except that `label_call` compares the K/R share rounded
  to 3 decimals (as prose-auto does) where the harness compares it unrounded; the two can differ only
  for a K/R share in [0.7995, 0.8). On the 193 development runs the regenerated calls equal the
  harness termini calls on 193/193 (178/193 correct), not 180/193: the 2 mass-gap SILAC runs stay
  label-free, because `label_call` still never reads `-massgap_out`. At the default 175 the
  -label_out reports of the 209 runs equal the 1.12.0 RC's byte for byte (run version row aside).
- A call from fewer than 175 ends adds to the `status` row's description that "label-free" then means
  only that no label rule fired. Keys, values and the five-row layout are unchanged.
- No C-terminal end at all (`tot = 0`): no SILAC test (the heavy shares are undefined); label-free unless
  an isobaric gap passes.
- `low_resolution` stays a no-call and comes first at any minimum.
- The default (175) writes the 1.12 rows byte for byte.

Status: removed in 1.14 (the option is accepted with a warning and has no effect; the minimum is the
constant 175 again, `Digest::kLabelTagMin`). Held-out test (`acceptance/1.13`, `PREREG-item08.md`,
preregistered before the run; 172 public runs of the never-scored item03 held-out draw, label-free 150,
SILAC 15, TMT 4, TMTpro/iTRAQ8 3): **FAIL**. At 0, 149/172 correct (0.866, Wilson 0.807-0.909)
against the threshold 0.922 (always label-free 0.872 + 0.05); at 175, 83/172. The gain is the 66
label-free runs below 175 ends, and on those 75 few-tag-end runs 0 made no false label (post hoc,
descriptive); but SILAC recall is 3/15, TMT 2/4 and TMTpro/iTRAQ8 0/3 under both settings, so the call
stays below the always-label-free baseline. The second endpoint (0 no worse than 175 on the same runs)
holds by construction and carries no information. Per the preregistered decision rule the default stays
175.

### Label report format 2 (1.17, `-label_format 2`; experimental, off by default)

*History. The option went in 1.21; the code (`silac2Call`, the `route` and `silac2` rows, the route counts) went
with the reduction of the experimental SILAC detector on 2026-12-24 (see "Experimental SILAC, reduced" below).*

Added after the PXD067551 investigation (project folder `output/silac-067551/REPORT.md`; timsTOF Pro 2,
Lys8-only, Arg10-only and mixed cultures): 0 of 12 labelled runs were called SILAC, for three reasons the 1.16
report cannot show. (1) Arg10 is an alias: the end mass of R+10 (166.1094 Da) is A+L less H2O (166.1106 Da,
1.2 mDa; the y1 of Arg10, 185.1277, and the b2 of AL, 185.1285, differ by 4 ppm); 10,004 of 10,011 R+10 ends
came from the `nterm_mass` route and 98 % of them are peptide N-termini AL/LA/AI/IA, so unlabelled runs show
Arg10 shares of 0.65-0.94. (2) That timsTOF data has no y1 ends: the `cterm_mass` route gives 0-1 K, R ends
per run, so the K/R share pools reversed reads only and fails 0.8 on every run. (3) The 1.16 rule needs both
heavy shares at 0.2, so a single-label design cannot be called.

`-label_format 2` appends two sections after `label_call`; every row before them, `label_call` included, is the
format-1 report byte for byte, and no other output changes. Format 1 (the default) writes no new row.

| Section | Keys | Value |
|---|---|---|
| `route` | `format` (`2`); per key k in `K`, `K+4`, `K+8`, `R`, `R+6`, `R+10`, `W`: `<k>.y` = `near(c, m_k)` (the y1-anchored route), `<k>.b` = `near(n, m_k + H2O)` (a reversed b-ion read; the series offset for c/z-dot), `<k>.alias` (the dipeptides whose end mass is within the window of `m_k`, or `-`), `<k>.y_alias`, `<k>.b_alias` (the route's ends whose end mass, `c` or `n − H2O`, is also within the window of an alias end mass); `y.K.tags` (y-route K, K+4, K+8), `y.R.tags` (R, R+6, R+10), `y.gate` (`yes` when both are ≥ `-digest_silac_min`), `y.tot` (y-route ends of every residue key, K+4 and R+6 included), `y.kr` (K/R share of `y.tot`; `-` when `y.gate` is `no`) | integer, word, decimal |
| `silac2` | per label L in `Lys4` (K+4), `Arg6` (R+6), `Lys8` (K+8), `Arg10` (R+10): `<L>.route` (`y+b`, or `y` for an aliased label), `<L>.count` (heavy ends; `n` = heavy + light), `<L>.share` (heavy / (heavy + light)), `<L>.ci_low`, `<L>.ci_high` (Wilson score 95 % interval, z = 1.959964), `<L>.call` (`present`, `not_detected`, `not_assessable`), `<L>.reason` (`low_resolution`, `few_ends`, `alias_<XY>`, or `-`); then `status` (`call`, `no_call`), `silac` (the present labels joined by `+` in the order above, `none`, or `-` on a no call), `reason` (`low_resolution`, `no_y1_ends`, `few_ends`, `alias_<XY>`, or `-`) | word, integer, decimal |

Masses: K+4 = K + 4.025107 (Label:2H(4)), R+6 = R + 6.020129 (Label:13C(6)), K+8 and R+10 as above, W 186.07931.
An alias of a key is a pair of residues a ≤ b (AAS order, I counted as L) with |m(a) + m(b) − m_k| ≤ w (two
residues in the flank) or |m(a) + m(b) − H2O − m_k| ≤ w (a b2 ion read as y1, or a peptide N-terminus a+b on the
`nterm_mass` route). At w = 0.008 Da: R+10 = A+L less H2O, W = G+F less H2O; K, K+4, K+8, R and R+6 have none
(at 0.02 Da R is also G+V).

Rules (`FASTag::Digest::silac2Call`):

1. Routes apart: each label uses the y and b routes, light and heavy alike, unless the heavy or the light key
   has an alias; then it uses the y route alone (Arg10 at the default window). The b route of an aliased key
   is never pooled.
2. Per label: n = heavy + light ends on its routes. `not_assessable` when n < `-digest_silac_min` (50):
   `alias_<XY>` for an aliased label (Arg10 without 50 y-route R and R+10 ends: `alias_AL`), `few_ends`
   otherwise; `present` when share ≥ 0.2 (`HEAVY_MIN`, the 1.16 constant, per label); else `not_detected`.
   No rule ties two labels together.
3. Run: on a Da tolerance `no_call low_resolution`. A call naming the present labels when any is present (also
   without y1 ends: an unaliased label on the b route). None present and `y.gate` `no`: `no_call no_y1_ends`,
   where format 1 says label-free. All four `not_detected`: call `none`. Otherwise `no_call` with the first
   not-assessable label's reason.

The K/R share is reported on the y route only (`y.kr`) and is not a condition of the call: each share is a
ratio within one residue. The isobaric labels stay in `label_call`. Nothing here was chosen on held-out data;
the thresholds are the 1.16 constants (0.2, 50). The preregistered held-out test (project folder
`output/silac-067551/PREREG-silac-v2.md`) decides whether format 2 or any of its rules becomes a default.

### Label report format 3 (1.17, `-label_format 3`; experimental, off by default)

*History, and the base of the code that is left: the MS1 pair rule, its decoys and the y1 check are unchanged. The
heavy-only call by tag ends described here, the format-2 rows before these sections, the label name `Arg6` and the
meaning of `present` changed on 2026-12-24 (see "Experimental SILAC, reduced" below).*

Format 2 failed its preregistered held-out test (project folder `output/silac-067551/RESULT-silac-v2.md`): 21 of
28 false labels were Arg10 through the A+L alias, and pairwise shares inflated where the light form is rare. A
SILAC pair in MS1 has no fragment alias: two isotope envelopes of one charge that elute together (on a timsTOF at
the same 1/K0), one label mass apart. `-label_format 3` writes the format-2 report (every row, byte for byte)
and appends two sections. No other output changes; formats 1 and 2 are unchanged. Code: `src/SilacPairs.h`.

**Reading.** The MS2 precursors (stated m/z, charge, retention time, 1/K0; charge ≥ 2, `low_charge` and
`no_charge` are counted) are collected in the tagging loop, with the tag ends and the y1 ions of each MS2. After
the loop the MS1 spectra are read in retention-time order: mzML and Thermo `.raw` through the loop's readers;
Bruker `.d`/`.d.zip` by a second read of the MS1 frames alone (`BrukerTimsFile::transform`, raw detector peaks
with their 1/K0). MGF and mzPeak input give `no_call no_ms1`, as do a Bruker run whose MS1 frames cannot be read (the run and its other outputs are
unaffected) and a run whose MS1 spectra state no retention times, or one for all. Each MS1 scan within ±18 s of a precursor adds
the summed intensity (±10 ppm; ±0.03 V·s/cm² of the precursor's 1/K0 where the scan has ion mobility) at
isotopes −3..2 of 49 envelopes: the precursor's own, the four labels (Lys4 4.025107, Arg6 6.020129, Lys8
8.014199, Arg10 10.008269 Da; n = 1 and 2 labelled residues; partner above or below) and one decoy pair per
label shift.

**Per precursor** (rules a-f): the monoisotopic peak (the stated m/z or up to two isotopes lower when the averagine
envelope says so); a feature when its first two isotopes are seen and it elutes as a peak (apex ≥ 3 × the lower of
the window's edge means; this removes constant background ions). A partner (a) shows its first two isotopes,
(b) has the precursor's envelope shape (cosine of the first three ≥ 0.9), (c) co-elutes (Pearson ≥ 0.6 over the
window, both seen in ≥ 3 scans), (d) is at least 3 × the lighter form's averagine tail at that position (Arg6
is exactly the light M+6, Lys4 4.013 vs 4.025), (e) has no unexpected peak one isotope below (≤ 0.5 × what an
envelope one lower would put there), (f) and no other shift of the same kind within 0.06 Da has a stronger
partner (Lys4 n = 2 is 8.0502, 0.036 Da from Lys8).

**Decoys** sit one isotope spacing (1.00335 Da) below and above each label shift. Random partners crowd at
whole-number mass differences (peptide mass defects), so decoys a fraction of a Da away undercount them: on the
development runs a decoy offset of 0.08 Da gave label-free pair/decoy ratios of 1.3-3.5, ±1.00335 Da 0.8-1.2 on
timsTOF. A decoy on a real heavy form's M+1 fails rule (e), so labelled runs do not inflate the decoys.

**Per label** (section `ms1pair`): `pairs` (de-duplicated: the same peptide fragmented again, or both forms
fragmented, counts once: same charge, within 10 ppm, MS2 up to 36 s apart, same 1/K0 or none), `decoys` (mean of the two decoy shifts), `rate` = (pairs − decoys) / features, Wilson
interval of pairs / features, `heavy_fraction` (Σ heavy / Σ (heavy + light) over the pairs), `heavy_precursor`,
`shift_median` (median measured mass difference: monoisotopic centroids within ±25 ppm, × z), `pairs_n2` and
`decoys_n2` (reported only), and three checks:

- `ends_check` (reported only, not part of the call): a pair of one labelled residue sits on a peptide ending in
  that residue; `pass` when ≥ 0.7 of ≥ 20 paired spectra whose counted tags end in K or R only (y or b route;
  Arg10 ends left out) are the label's. It was part of the call until the Orbitrap development check (below):
  true Arg6 and Arg10 pairs had 0.43-0.45 R ends there.
- `y1_check`: the MS2 of the heavy form of a pair shows the heavy y1 (K+4 151.138, K+8 155.127, R+6 181.139,
  R+10 185.127), not the light one (147.113, 175.119). With ≥ 10 such MS2 showing exactly one of the two (peak
  ≥ 5 % of the base peak within 20 ppm), ≥ 0.5 must show the heavy one.
- Arg6 `pro_conversion`: heavy arginine is converted to heavy proline (¹³C₅¹⁵N₁, +6.0138 Da per Pro, 0.0063 Da
  from Arg6), so an Arg10 culture shows Arg6-like pairs. Arg6 is `not_assessable pro_conversion` when Arg10 is
  present or its `shift_median` is nearer 6.0138 than 6.0201.

A label is `present` (basis `ms1_pairs`) with ≥ 20 pairs, pairs ≥ 2 × decoys (decoys counted as at least 1), rate ≥
0.005 and no failed y1 check;
`not_assessable few_features` below 200 features. A heavy-only run has no light partner: an unaliased label
(not Arg10) whose format-2 tag-end call is `present` with share ≥ 0.8 and Wilson lower bound ≥ 0.5 is `present`
(basis `tag_ends`), unless its y1 check failed. Section `silac3`: `status` (`call`, `no_call`), `silac` (the present labels joined by `+`, or
`none`), `reason` (`no_ms1`, `few_features`).

**Development evidence (in-sample; these runs chose the rules and constants above).** Branch builds on kim
(project folder `output/wave-2026-12-02/silac3/`). PXD067551 (timsTOF Pro 2, 24 runs): the 6 Lys8+Arg10 mixes
call `Lys8+Arg10` (pair/decoy ratios Lys8 4.5-5.0, Arg10 5.1-7.0; median measured shifts 8.0138 and 10.0083 Da),
the 3 Lys8-only runs `Lys8` (3.6-4.0), the 12 unlabelled runs `none` (every ratio ≤ 1.68); of the 3 Arg10-only
runs (fully heavy, little light left) one is called `Arg10` (2.8) and two `none` (1.5, 1.8); their Arg6-like pairs
are heavy proline (measured 6.0144, `pro_conversion`). PXD045734
(Q Exactive, label-free human lens, 177 runs): `none` on all 177. Without the y1 check 22 of them called Arg10:
the lens has R-ending peptide pairs 10.008 Da apart (a chemical variant; ratios up to 4.3) whose heavy-form MS2
show the light R y1 in 97 % and the R+10 y1 in 6 %, as any MS2 there. timsTOF MS2 show neither y1 (the low-m/z
end is missing on this data), so there the y1 check is `few` and the call rests on MS1 alone. Orbitrap SILAC
development check (one run of a PXD spent by the format-2 test, chosen by rule: the first Orbitrap T1 mixed run with
Arg10 present in name order, PXD046238 LM05805, a pulsed triplex; truth Arg6 0.05, Lys8 0.29, Arg10 0.48): with
the first constants (pairs ≥ 3 × decoys, rate ≥ 0.01, tag-end check in the call) only Lys8 was called. Arg10 had
981 pairs against 390 decoys (2.5; heavy fraction 0.90: little light left in a pulse), rate 0.0067 (88,014 features:
a deep run dilutes the rate), and the tag-end check failed for Arg6 and Arg10 (0.45, 0.43) while their y1 checks
passed (30/57, 70/101). Hence the decoy ratio 2, rate 0.005 and the tag-end check out of the call; on the 201 runs
above this changes one call (an Arg10-only run, now `Arg10`). Not tested: Lys4, Orbitrap label-free SILAC
controls beyond the lens set.

**Held-out test (PREREG-silac-v3, `acceptance/1.17/silac-v3/RESULT-silac-v3.md`): Orbitrap E1 FAIL, E2 PASS, E3
PASS; timsTOF inconclusive; format 3 stays opt-in.** 109 runs of 19 fresh PXDs. Orbitrap: recall 45/66 = 0.68
(all 21 misses not assessable: 9 Arg6 `pro_conversion` next to Arg10, 12 Lys8/Arg10 of a TMT-SPS deposit whose MS2
precursors have no charge); false-present 0/114; labelled runs correct 0.75 against 0.33 for the 1.16 call, no false
SILAC call on 22 light-only runs. timsTOF: 3 SILAC PXDs (fewer than 10: inconclusive by rule), 0/96 false-present. A preregistered held-out test on fresh
PXDs decides whether any of this becomes a default.

### Label report format 4 (`-label_format 4`; experimental, opt-in)

*History. Charge inference and the heavy-proline split are in the code; the MS1 check of the heavy-only call went
with that call on 2026-12-24 (see "Experimental SILAC, reduced" below).*

Format 3 with three changes; the run section is `silac4`.

- **Charge inference.** A precursor without a stated charge is looked up at 2..5. A candidate charge is kept when its
  first two isotope peaks are there, nothing sits at half spacing, and its +1 isotope is 0.3-3 x the averagine ratio
  at that charge; of those, the one with the largest +1 isotope. `ms1pair charge_inferred` counts them.
- **Arg6 against heavy proline.** An Arg6-window pair is counted apart (`Arg6.pro6`, decoys alike) when its measured
  shift is nearer 6.0138 Da (13C5 15N1 proline made from Arg10) than 6.0201 Da, when its lighter form is the heavy
  form of an Arg10 pair, or when its heavy form's MS2 shows the R+10 y1 and not the R+6 one. Format 3's median
  guard stays; its "Arg6 next to Arg10 is not assessable" rule is off.
- **MS1 check of the heavy-only call.** The tag-end path (basis `tag_ends`) needs MS1 support. Among the
  de-duplicated features whose MS2 has a counted tag ending in the label's heavy residue (K+4, R+6, K+8, R+10):
  `<L>.heavy_ends`; of them, those with a light partner one label shift lower (`heavy_light_partner`, against the
  decoy shifts, `heavy_light_decoys`), and those with an **enrichment peak** (`heavy_enrichment`): a 13C, 15N or
  2H label at 98-99 % atom purity leaves one of its 4-10 atoms light in 5-10 % of the heavy molecules, a co-eluting
  peak one isotope spacing below the monoisotopic peak that an unlabelled peptide does not have. It counts at 0.03-0.3
  of the monoisotopic peak (summed over the window), co-eluting (Pearson >= 0.6, >= 3 scans); its decoy is the same
  test two spacings below (`heavy_enrichment_decoys`). `<L>.ms1_check` is `pass` with >= 20 heavy-end features and
  either >= 20 light partners at >= 2 x their decoys, or >= 20 enrichment peaks at >= 2 x their decoys on >= 0.2 of
  the heavy-end features measured; `few` below 20 heavy-end features; else `fail`. A tag-end call needs `pass`.
  The M-2 decoy alone undercounts the background (co-eluting envelopes reach M-1 more often than M-2): hence the
  share floor.

**Development evidence (in-sample; these runs chose the constants).** Development data: the used-up v3 held-out set
(109 runs), PXD067551 (24), PXD045734 (177 lens runs) and the six heavy-only PXD061306 runs of the used-up v2 set
(Lys4+Arg6, fully labelled). An enrichment peak was seen on 0.45 of the heavy forms of Orbitrap pairs (M-2: 0.07)
and on 0.06 of the features of light-only Orbitrap runs (M-2: 0.01). On the 310 v3/PXD067551/lens runs no
format-4 call changed (the tag-end path did not fire there); on the v3 set the check never passed on a truth-absent
label (Orbitrap 0 of 114, timsTOF 0 of 96), and on v3 and PXD061306 together it passed on 74 of 82 truth-present
Orbitrap pairs (the 8 misses: PXD078938 Lys4/Lys8 mixes with few heavy-end features, called by MS1 pairs anyway). On the six heavy-only runs
Lys4 and Arg6 keep their tag-end calls: enrichment peaks on 0.31-0.42 of 1,563-3,377 heavy-end features (decoys
0.02-0.04), light partners at decoy level. On the lens set R+10 ends (the A+L alias) are frequent and the check
fails on all 177 runs (Arg10: 746 enrichment peaks against 771 decoys on 22,387 heavy-end features). **Known limit:**
in a fully labelled culture every precursor carries a label, so the check confirms labelled precursors, not which
label; the tag-end share chooses the label (on the Lys4+Arg6 runs the Lys8 and Arg10 checks pass as well, while
their tag-end shares stay low).

**Held-out test v4 (PREREG-silac-v4, `acceptance/1.17/silac-v4/RESULT-silac-v4.md`; before the MS1 check): Orbitrap
E1 PASS 27/27, E2 PASS 4/139, E3 FAIL; timsTOF inconclusive; no default change.** E3 failed on two light-only runs
(by their search) called Lys8 through the tag-end path. The MS1 check is the response; it is tested on fresh data
under PREREG-silac-v5.

**Held-out test v5 (PREREG-silac-v5, `acceptance/1.19/silac-v5/RESULT-silac-v5.md`; with the MS1 check): Orbitrap
E1 PASS at the class threshold (35/44 = 0.795; pooled threshold 0.80 missed), E2 PASS (10/527), E3 FAIL (light-only
false SILAC 5/124 vs 0/124); timsTOF inconclusive; no default change.** The tag-end path made no call on the 195 runs,
so the check changed none. The false calls are MS1-pair calls: Lys8+Arg10 on four PXD066402 runs whose search looked
for Lys4/Arg6 only (exact shift medians 8.0141 and 10.0083 Da; the truth may be wrong), and Lys4 on a label-free blank
run at the decoy-ratio threshold. All nine recall misses are true pairs stopped by the y1 check.

### Experimental SILAC, reduced (the `silac` rows of `-qc_out`; `FASTAG_LABEL_FORMAT=5` with `-label_out`)

Since 1.29 the detector runs with every `-qc_out` (not with `-subsample`, whose MS1 scans have gaps, nor for an `.mzQC` report beside `-out`, which has no such rows) and the run QC
gives its call in the rows `silac` and `silac_unconfirmed` (`qc_version` 7). The full evidence is for development: the
environment variable `FASTAG_LABEL_FORMAT=5` with `-label_out` appends the sections `ms1pair` and `silac5` after
`label_call`. No other output changes. Code: `src/SilacPairs.h`.

Format 5 is format 4's MS1 pair rule with three rules added in December 2026, each set on runs that had been seen:
only high-resolution MS2 vote in the y1 check (`<L>.y1_low_res` counts the MS2 of an ion trap or of an unknown
analyzer), and the median measured shift of the pairs must lie within 2 mDa of the
label's mass (`<L>.pairs_shift_median`, `<L>.shift_check`); for the 6.0201 Da shift the y1 check counts only the
pairs left after the heavy-proline split.

**The reduction of 2026-12-24.** A review of the detector on its 358 development runs found that its wrong answers
came from claiming more than MS1 can know: a residue, a heavy-only label, and certainty without fragment evidence.
Those claims were removed; no threshold was added.

- **`present` needs fragment evidence.** A label whose pairs pass the MS1 rule (≥ 20 pairs, ≥ 2 × decoys, rate ≥
  0.005, no failed shift check) is `present` when its y1 check, its tag-end check or its contrast check is `pass`,
  and `unconfirmed` (a new call value, basis `ms1_pairs`) otherwise. The tag-end and contrast checks confirm; a
  `fail` is no veto. A failed y1 check makes the label `not_detected` only when no check of the label passes: a
  co-isolated light peptide gives the light y1 as well. `silac5 silac` lists the present labels (`none`: "No SILAC label was confirmed."), the new row
  `silac5 unconfirmed` the unconfirmed ones (`none`, or `-` on a no call).
- **Both checks read the heavy form, one vote per pair.** A de-duplicated pair votes once, with the MS2 of its
  heavy form taken together, however often it was fragmented.
  - y1 check: the pair shows the heavy y1 and not the light one (confirms) or the light and not the heavy one
    (contradicts); a pair showing both does not vote (`<L>.y1_both`). `pass` with ≥ 0.5 of ≥ 10 votes.
  - Tag-end check: of the pairs whose heavy-form MS2 have a counted tag ending in K or R (light or heavy; y or b
    route), ≥ 0.7 of ≥ 20 must have one ending in the label's heavy residue (K+4, R+6, K+8, R+10). A light end
    on the heavy form counts against: a label elsewhere on the peptide (ICPL, dimethyl: the same 4.0251 and
    6.0201 Da) leaves the C-terminal residue light.
  - Contrast check (rows `<L>.contrast_check`, with z in the n column, `ends_light`, `y1_light`): a light form
    cannot end in the heavy residue, so the MS2 of the light forms are the control for chance ends. `pass` when
    ≥ 20 pairs have a heavy end in the heavy form's MS2 and that end is ≥ 5 standard errors more frequent there
    than in the light forms' MS2 (pooled two-proportion z).
  - Ion-trap tags: a heavy end counts within 0.3 Da (the light ends keep 0.008 Da: K is Q and R is G+V at 0.3
    Da). No residue lies within 0.9 Da of a heavy K or R; what chance adds, the control shows alike.
  - The Arg10 alias: the R+10 y1 (185.1272) lies 6.7 ppm from the b2 of AL/LA/AI/IA (185.1285). A spectrum that
    shows that b2's a2 ion (157.1335, ≥ 5 % of the base peak within 20 ppm) gives no R+10 y1 and no R+10 end.
- **The 6.0201 Da shift is `Arg6 or Lys6`.** ¹³C₆ on arginine and on lysine weigh the same; the Lys6 project
  PXD057266 had been called `Arg6 present`. The label and its row keys are `Arg6 or Lys6` (`Arg6 or Lys6.pairs`,
  ...). The shift is judged twice, each reading on its own y1 and tag-end check: as Arg6 (R+6 y1 181.139, R+6
  ends; rows `y1_*`, `ends_*`) and as Lys6 (K+6 y1 153.133, K+6 ends; rows `lys6_y1_*`, `lys6_ends_*`). The row
  `Arg6 or Lys6.residue` and the run rows name the reading that passes: `Arg6`, `Lys6`, `Arg6+Lys6`, else `-`
  (`Arg6 or Lys6` in the run rows, `unconfirmed`).
- **No heavy-only call.** The call by tag ends (basis `tag_ends`), its enrichment-peak check (`ms1_check`,
  `heavy_*` rows) and the Arg10 alias resolver are removed, and with them the format-2 tag-end report they read
  (sections `route`, `silac2`). The resolver tested the Arg10 y1 (185.1272) within 20 ppm, where the b2 of
  AL/LA/AI/IA (185.1285) lies 6.7 ppm away: the ion that causes the alias. The path made 2 calls on the 358 runs
  and none in the v5 held-out set. A fully heavy run now reads `not_detected`.
- **No development variables.** `FASTAG_SILAC3_SET` (27 settable constants), `FASTAG_SILAC3_DUMP` and
  `FASTAG_SILAC4_FEATURES` are gone; set, they do nothing.

**In-sample numbers (descriptive; the 358 development runs run again with a linux-x64 build of this rule set on
2026-12-24; the truth is the development truth of the v6 work, from the projects' own searches).** These runs chose
every rule here; the numbers say what the rule does on them, not how often it is right. Not measured: ICPL runs, and
fresh SILAC runs outside this set. Heavy synthetic peptide standards with their light counterparts
meet every rule here.

- Orbitrap, 134 true labels: 127 `present`, 6 `unconfirmed`, 1 `not_detected` (before the contrast check, the 0.3
  Da ion-trap end and the narrower y1 veto: 79, 53, 2). The 6 are Lys8 in PXD087571, ion-trap MS2 whose heavy and
  light forms end in K+8 equally often (131-178 of about 7,400 each). The Lys8 of one PXD066763 run fails the
  shift check.
- timsTOF, 6 true labels: 5 `present`, 1 `unconfirmed`.
- Labels the truth calls absent (727 Orbitrap, 156 timsTOF): none `present`, 3 `unconfirmed` (1 Orbitrap, 2
  timsTOF); none of the 883 passes any of the three fragment checks, whatever its MS1 pairs. Of the 196 label-free
  runs none has a `present` label and 2 (timsTOF, PXD084776) an `unconfirmed` one.
- Labels with undecided truth (searched without the label, or not searched): 132 `present` (101 before).
- Lys6: PXD057266 (Lys6, 6 timsTOF runs) is `present` as `Lys6` on 3 runs and `unconfirmed` on 3. The 12 runs of
  PXD070694 and PXD067091, whose searches set no label, are `present` as `Lys6`; whether they hold a ¹³C₆-lysine
  standard is not decided here.
- PXD066753 (searched with Arg6 only; its paper describes heavy lysine and arginine): `present` as `Arg6+Lys6` on
  all 3 runs.

**Controls outside the set (2026-12-24).** 12 dimethyl runs (PXD071110, PXD068196, PXD066819, PXD002770) and 9 mTRAQ
runs (PXD026411, PXD002665, PXD004520): none `present`; `unconfirmed` on 3 dimethyl runs (Lys4, 4.025 Da) and 7 mTRAQ
runs (Lys8: the 8.0142 Da shift is the same). In PXD066819 only the shift check keeps the 6 Da label out: dimethyl
lysine lies within the 0.3 Da window of an R+6 end on ion-trap tags.

Not measured: any fresh SILAC run, ICPL, and null shifts.

## `-massgap_out` (requires `-recon_out`, like `-delta_out`)

Input is the `-delta_out` histogram (0.0005 Da bins, local-max grouped), built whether or not
`-delta_out` is written. The window `t` is `-massgap_window` (0.02 Da) on ppm runs and
`-massgap_window_da` (0.5 Da) on Da runs.

| Section | Keys | Value |
|---|---|---|
| `hist` | key = gap (Da, 4 decimals as in `-delta_out`) | spectra |
| `cys` | `spectra` (all rows), `zero_bin` (`|d| ≤ t`), and per 0.1.3 `DELTA_CANDIDATES` entry (`Carbamidomethyl (C)` 57.021464, `Propionamide (C)` 71.037114, `Nethylmaleimide (C)` 125.047679, `Methylthio (C)` 45.987721, `Carboxymethyl (C)` 58.005479): spectra with `|d − m| ≤ t` | integer |
| `combo` | `placed_spectra` (rows with ≥ `-massgap_min_bin` = 2 spectra), `shifted_spectra` (those with `|d| > 2t`; 0 when there are none, where 0.1.3's stats show 1, its division guard) | integer |
| `peak` | `<i>.delta` (the count-weighted mean, full precision), `<i>.spectra`, `<i>.explained_by` (`A + B` or `none`), `<i>.alternatives` (`A + B;C`, `-` when there are none), `<i>.context` (`-`, or `members seen as single-modification peaks` when that rule chose the explanation). Members are joined by space-plus-space, since names contain `+` but no space (`Oxidation + Met-loss+Acetyl`) | |
| `share` | per modification: spectra of the peaks it explains / `shifted_spectra` | decimal |
| `top` | `1` .. `-massgap_top` (5): modifications by share | word |
| `silac` | `call` (`SILAC (Lys8/Arg10)`, `SILAC (Lys4/Arg6)`, `SILAC triplex (Lys4/Arg6, Lys8/Arg10)` or `none`), `Lys4`, `Arg6`, `Lys8`, `Arg10` shares | word, decimal |

**Combination search** (port of `delta_combos.detect`, `explain`, `silac_from_gaps`):

- Modifications: the 38 of 0.1.3's `MODS` (e.g. Oxidation, Deamidated, Acetyl, Phospho, GG, TMTpro,
  Label:13C(6)15N(4)) with their priors, shipped as `share/FASTag/digest/massgap_mods.tsv` (columns
  `name`, `site` as an OpenMS full id such as `Cation:Na (D)`, `prior`). Masses come from
  `ModificationsDB::getInstance()->getModification(site)` → `ResidueModification::getDiffMonoMass()`;
  all 38 are in OpenMS develop's `unimod.xml` with the same masses as 0.1.3's constants.
- Candidates: every multiset of up to `-massgap_max_mods` (3) modifications, sorted by mass.
- Peaks: rows with ≥ 2 spectra, taken by decreasing count (ties: lower gap first); each sums the
  unclaimed rows within `t` of it, centred at the count-weighted mean. A peak is kept when it has
  ≥ `max(-massgap_min_spectra 20, -massgap_min_share 0.005 × placed_spectra)` spectra and `|d| > 2t`.
- Explanations: combinations within `t` of the peak, ranked by fewest modifications, then highest prior
  product, then smallest mass error. Among equal-size combinations, one whose members also occur as
  single-modification peaks wins. A three-modification explanation is kept only when all three occur
  alone; otherwise it becomes an alternative and the peak reads `none`.
- SILAC: Lys4, Arg6, Lys8, Arg10 each count when their share is ≥ `-massgap_silac_share` (0.08); a call
  needs two of them and ≥ `-massgap_silac_min` (500) shifted spectra.

## Options

| Option | Default | Notes |
|---|---|---|
| `-digest_out <tsv>` | | |
| `-label_out <tsv>` | | |
| `-massgap_out <tsv>` | | requires `-recon_out` |
| `-digest_models <tsv>` | shipped table | |
| `-digest_tag_min` | 100 | advanced |
| `-digest_window` | 0.008 Da | advanced |
| `-digest_background_share` | 0.05 | advanced; below 1 |
| `-digest_silac_min` | 50 | advanced |
| `-label_format` | 1 | experimental (1.17); 2 appends the route and silac2 sections to `-label_out` |
| `-label_call_min_tags` | 175 | removed in 1.14; no effect |
| `-massgap_window`, `-massgap_window_da` | 0.02, 0.5 Da | advanced |
| `-massgap_min_spectra`, `-massgap_min_share`, `-massgap_min_bin` | 20, 0.005, 2 | advanced |
| `-massgap_max_mods`, `-massgap_top` | 3, 5 | advanced |
| `-massgap_silac_share`, `-massgap_silac_min` | 0.08, 500 | advanced |
| `-digest_quality <enzyme\|auto>` | empty (off) | experimental (1.13); requires `-digest_out` |

`-digest_models`, `-digest_tag_min` and `-digest_background_share` without `-digest_out`,
`-digest_window` without `-digest_out` or `-label_out`, and `-digest_silac_min` and `-label_format` without
`-label_out` are ignored with a warning.

**`FASTAG_FULL_PRECISION=1`** (environment, not in `--help`): the tag TSV writes `nterm_mass`,
`cterm_mass` and `evalue` in shortest round-trip form instead of 4 decimals and 6 significant digits,
so a reader of the TSV sees the doubles the reports use. For differential tests only.

## GUI: Digest tab

Always present. With no report loaded, it offers to open a digest, label or mass-gap report.

- The call (or "no call" with the reason), runner-up, margin and the `description` sentences. With a
  models table that has no model of another class the CLI writes `runner_up none` and margin `-`;
  the tab then shows neither, and no runner-up logo.
- The observed sequence logo P4..P1 | P1'..P4' in bits against the background in use
  (letter height `f_a · I`, `I = Σ_b f_b log2(f_b/q_b) − (s − 1)/(2n ln 2)` clamped at 0, the
  small-sample correction over `s` residues; `n` under each column). Columns with fewer than `tag_min`
  tag ends are greyed, and so are the P' columns when the call does not use the N end. Below it, drawn the same way, the
  logos of the called model and the runner-up (P1 and P1' only; their other positions are the
  background and stay empty).
- The label rows and the heavy shares. Each block names its report file; opening a report of another
  run closes the reports of the previous one. Two reports come from one run when they sit in one
  folder and their `run` rows agree (input, version, fragment tolerance and unit, tag length,
  subsampling); `run input` holds only the input's file name, so it cannot tell two inputs of one
  name apart on its own.
- The mass gaps: a line with the most frequent modifications (the `top` rows) and the SILAC call
  when there is one; the `combo`, `cys` and `silac` sentences; a histogram of the gaps in whole-Da
  columns, with the column at 0 cut at the height of the fullest other column; the gap table with the
  bar cells already used in the Species tab (the fullest bins, expandable to all); the peaks with
  their explanations, alternatives and context; and a chip naming the Cys alkylation gap that the
  most placed spectra show, or saying that there is none.

The logo is a small React SVG component in `gui/src`; no new dependency.

## What stays in prose-auto

- Evidence confidence formulas (enzyme, label, alkylation, modifications).
- The margin = 0 override when isobaric K (`residue` K+TMT, K+TMTpro, K+iTRAQ4) exceeds half the merged K
  and a Lys-C/Arg-C call has Trypsin as runner-up.
- The alkylation call rule, the 2 % / 10 % variable-modification and enrichment shares, and the HLA
  class mapping. FASTag 1.12 also has an alkylation call of its own (`-alkylation_out`, opt-in,
  doc/ALKYLATION-REPORT.md): it bins the single-Cys placements of the reconciler instead of taking
  prose-auto's argmax over all gap placements, so it can call "none"; prose-auto switches to it only
  by a later decision, after the held-out test. The label rule (≥ 1 % of the tags and ≥ 20× background, the SILAC heavy-share
  thresholds and the `KR_TRYPTIC` gate) is also in FASTag since 1.12 (`label_call`, above); prose-auto
  switches to reading it only by a later decision.
- Reagent-genus handling of the species report.
- A PASEF acquisition-mode gate: converted diaPASEF pseudo-spectra carry no instrument, native-ID or
  scan-window metadata and their 1/K0 only on the precursor, so `timstof` reads `unknown` on them
  (`ion_counts` fires on them when their intensities are ion counts).

## Checks

Unit tests with synthetic model tables and tag lists cover `near`, merging, positions, the classifier
and its ties, each no-call rule, the background choice and the combination search. A differential run
on public PXD data (199 termini and 186 mass-gap runs, `FASTAG_FULL_PRECISION=1`) compared the reports
with 0.1.3's Python detectors on the same tag TSV. Under CPython ≥ 3.12 every count, score, call and
peak matched, except `shifted_spectra`, which reads 0 where 0.1.3 shows its division guard 1. Under
CPython 3.11, whose `sum()` is not compensated, scores differ by up to 8e-14 relative and equal-mass
alternatives can swap order. P2..P4 and P2'..P4' were checked against an independent implementation
of the rule above, as 0.1.3 has none.
