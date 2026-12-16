Mass-shift table (-delta_out) and survey accounting (-delta_counts_out) of run
pQE4_pp_6215_20230123_S4_93_USF_IN_0pt6uL_4 of the public PRIDE data set
PXD045734 (human eye lens, 93 years, urea-soluble fraction, inner nucleus;
Q Exactive Plus, HCD), the run of D. Tabb's usability report on the 1.23.2
Windows app. Written by the released FASTag 1.23.2 Linux CLI
(FASTag-1.23.2-linux-x64.tar.gz, OpenMS 3.7.0-pre-HEAD-2026-12-14) on dax, on
the mirror's OpenMS FileConverter mzML, with the shipped human proteome
(UP000005640, 2026_04) and the values the app's Mass-shift survey sends
(extension 3, the reports of the workflow; no variable modifications). Copied
unchanged (lens.delta.tsv and lens.delta_counts.tsv, renamed after the run).
Never hand-edited. The same run with -massgap_out added wrote byte-identical
files (same md5).

  FASTag -in pQE4_pp_6215_20230123_S4_93_USF_IN_0pt6uL_4.mzML -out lens.tags.tsv \
    -recon_fasta human_up000005640_2026_04.fasta -recon_out lens.recon.tsv -delta_out lens.delta.tsv \
    -delta_spectra_out lens.delta_spectra.tsv -delta_counts_out lens.delta_counts.tsv \
    -extension 3 -threads 32 -params_out lens.params.ini

| file | md5 | rows | spectra |
|---|---|---|---|
| pxd045734-s4_93-survey/S4_93.delta.tsv | d821e52f38f40a3925b1edcebdc1f1e7 | 1394 | 4027 |
| pxd045734-s4_93-survey/S4_93.delta_counts.tsv | f578935c08bba99d4db3315c386640bb | | |

Its log line: "Delta counts: 4166 MS2 placed of 22233 tagged; 4027 samples (969
exact, 2924 gapped, 134 terminal gaps); gaps 259 fragment-localized, 167
sequence-constrained, 943 ambiguous, 1555 unlocalized; 4027 in 1394 rows".
Read off the table with awk: 1381 rows with |delta| >= 0.5 Da hold 3042
spectra, 419 of them localized; 215 of those rows have a localized spectrum
(1343 spectra, 876 unlocalized); the 13 rows under 0.5 Da hold 985 spectra,
7 of them localized (426 in all). 108 shifted rows carry one of 21 families:
Oxidation 15 rows, 166 spectra, 20 localized; Deamidated 14 rows, 289
spectra, 48 localized.

PXD045734 is development data (examined in depth for the 1.24.0 usability
work): never use it in a preregistration.
