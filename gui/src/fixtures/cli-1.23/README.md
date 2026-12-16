Mass-shift table (-delta_out), survey accounting (-delta_counts_out) and
mass-gap report (-massgap_out) of run
pQE4_pp_6215_20230123_S4_93_USF_IN_0pt6uL_4 of the public PRIDE data set
PXD045734 (human eye lens, 93 years, urea-soluble fraction, inner nucleus;
Q Exactive Plus, HCD), the run of D. Tabb's usability report on the 1.23.2
Windows app (2026-12-16). Written by the released FASTag 1.23.2 Linux CLI
(FASTag-1.23.2-linux-x64.tar.gz, sha256 af75911b...ebfa38a2fe; OpenMS
3.7.0-pre-HEAD-2026-12-14) on dax, on the mirror's OpenMS FileConverter mzML
(548,459,427 bytes), with the shipped human proteome (UP000005640, 2026_04)
and the values the app's Mass-shift survey sends (20 ppm, extension 3, fixed
Carbamidomethyl (C), no variable modifications, the reports of the workflow).
Copied unchanged (lens.delta.tsv and lens.delta_counts.tsv, renamed after the
run). Never hand-edited.

  FASTag -in pQE4_pp_6215_20230123_S4_93_USF_IN_0pt6uL_4.mzML -out lens.tags.tsv \
    -recon_fasta human_up000005640_2026_04.fasta -recon_out lens.recon.tsv -delta_out lens.delta.tsv \
    -delta_spectra_out lens.delta_spectra.tsv -delta_counts_out lens.delta_counts.tsv \
    -extension 3 -threads 32 -params_out lens.params.ini

The same run with -massgap_out added, which the survey workflow does not
write, wrote byte-identical files (same md5) and S4_93.massgap.tsv (its
run/window_da is 0.02 Da), copied unchanged from
dax:/scratch/kohlbach/w1216-dave/chart/runs/ms/.

| file | md5 | rows | spectra | rows / spectra with abs(delta) < 0.5 Da |
|---|---|---|---|---|
| pxd045734-s4_93-survey/S4_93.delta.tsv | d821e52f38f40a3925b1edcebdc1f1e7 | 1394 | 4027 | 13 / 985 |
| pxd045734-s4_93-survey/S4_93.delta_counts.tsv | f578935c08bba99d4db3315c386640bb | | | |
| pxd045734-s4_93-survey/S4_93.massgap.tsv | 5daf050cb3f7d8c678c78d5d54ffc78d | 1394 hist rows | 4027 | |

Its log line: "Delta counts: 4166 MS2 placed of 22233 tagged; 4027 samples (969
exact, 2924 gapped, 134 terminal gaps); gaps 259 fragment-localized, 167
sequence-constrained, 943 ambiguous, 1555 unlocalized; 4027 in 1394 rows".
Read off the table with awk: 1381 rows with |delta| >= 0.5 Da hold 3042
spectra, 419 of them localized; 215 of those rows have a localized spectrum
(1343 spectra, 876 unlocalized); the 13 rows under 0.5 Da hold 985 spectra,
7 of them localized (426 in all). 108 shifted rows carry one of 21 families:
Oxidation 15 rows, 166 spectra, 20 localized; Deamidated 14 rows, 289
spectra, 48 localized.

Rows the chart tests read: 0.0000 (973 spectra, the zero bin), 0.9850 (150,
Deamidated@Q/N; top_interps sub:Q->E:74 of 150, a minority), 0.9905 (90),
15.9960 (67, Oxidation@Y/M/E/F/W; sub:A->S:8, a minority), 31.9925 (63),
-42.9990 (35, Methyl@C[-Carbamidomethyl], no bundled mark), 43.0105 (34,
Carbamyl).

PXD045734 is development data (examined in depth for the 1.24.0 usability
work): never use it in a preregistration.
