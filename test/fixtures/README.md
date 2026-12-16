# Test fixtures

`Ecoli_MS2_small.mzML` — OpenMS's own example file
(`share/OpenMS/examples/ID/Ecoli_MS2_small.mzML` at OpenMS `release/3.5.0`,
sha256 `30717211f2a832e281604a4cdc12d13d74f484d9fb51a5d94a62f80713c16f6e`),
vendored because bioconda's `openms` package ships `share/OpenMS` without its
`examples/` tree. CI copies it into every release bundle at
`share-OpenMS/examples/ID/` and runs the tag-time taxonomy smoke on it. OpenMS
is BSD-3-Clause; see `BOM.md`.

`Ecoli_MS2_small.fasta` — three proteins (prsA, metK, rplF) that tags from
`Ecoli_MS2_small.mzML` place in, copied verbatim from OpenMS's
`share/OpenMS/examples/TOPPAS/data/Identification/target_decoy_Ecoli_K12_TaxID_83333.proteomes.fasta`
at `release/3.5.0` (that file's sha256
`51970c68c90e23b65b947f3448c88b36b5faa9ec4740cca563eb98b507475d29`). Also
BSD-3-Clause.

`Ecoli_MS2_small.mgf` — `Ecoli_MS2_small.mzML` written as MGF by
`tools/mzml_to_mgf.py` (pyteomics 5.0.2, psims 1.4.0, numpy 1.26.4, Python
3.11), sha256
`08090b35962547c1c29163419b9a082bd4e97c8be8686f6834a7a75538c72e54`. All 139
spectra are MS2 with a charge; m/z is 64-bit and intensity 32-bit in the
source, and both are written as the shortest text that parses back to the same
value, so the MGF holds exactly the mzML's peaks. The source's `scan start
time` is in **seconds** and is written unchanged as RTINSECONDS (the converter
converts by the cvParam's unit; the JPR harness writer it is derived from
multiplies by 60 whatever the unit). TITLE is the mzML native ID and SCANS its
scan number. Vendored so ctest needs no Python. Derived from an OpenMS example,
so BSD-3-Clause as well.

`diatracer_like.mzML` and `ddapasef_empty.mzML` — the input of
`mzml_to_mgf_test` (the converter `tools/mzml_to_mgf.py` and FASTag on its
MGF). Written by `make_converter_fixtures.py` (pyteomics 5.0.2, numpy 1.26.4;
`ddapasef_empty.mzML` rewritten with pyteomics 5.0.1, numpy 2.4.6, which
reproduces `diatracer_like.mzML` byte for byte)
from `Ecoli_MS2_small.mzML`: the peaks are spectra 0-59 and 60-119 of that file,
so BSD-3-Clause as well, and only the mzML around them is reshaped after real
timsTOF files. Both are indexedmzML with an exact index.

- `diatracer_like.mzML` (60 MS2) follows diaTracer 2.2.1 output (PXD047793):
  native IDs `frame=<n>` under a source file that claims the Thermo nativeID
  format, detector cvParams with `accession="UNKNOWN"`, the precursor m/z only
  as `isolation window target m/z` (the selectedIon holds charge and intensity,
  no m/z), an empty `<activation/>`, `spectrum title`, scan start time in
  minutes, ion mobility on the scan, 64-bit zlib m/z and intensity.
- `ddapasef_empty.mzML` (10 MS1, 60 MS2) follows msconvert-style ddaPASEF
  output: native IDs `merged=<k> frame=<f> scanStart=.. scanEnd=..`, selected
  ion m/z with charge and ion mobility, an isolation window target rounded to
  0.1, 64-bit m/z and 32-bit intensity. Four MS2 have no peaks: two as zlib
  arrays of length 0, one as uncompressed arrays of length 0, one with no
  binary arrays at all (the form the converter failed on before). One MS2 has a
  precursor without any m/z and one has no precursorList. Three have
  precursors FASTag's mzML reader does not count as one: a `<precursor>` with
  only isolation window offsets and an empty `<activation/>` (no
  selectedIonList), one whose only m/z is a target of 0, and one such before a
  second, normal `<precursor>` (FASTag takes the second).

sha256: `diatracer_like.mzML` `fbff96360f591209a7f1ac9f38899a6724c6ffaebdcbb6df3c883b421b4fce0d`,
`ddapasef_empty.mzML` `37d838f8cef462c81755144b8dd76b6787b590a360947ae4e5a60069fc9f596d`.

Acquisition-check fixtures (1.12 item #7), written by
`make_acquisition_fixtures.py` (pyteomics 5.0.1, numpy 2.4.6, Python 3.11; it
reuses the helpers of `make_converter_fixtures.py` and is deterministic) from
`Ecoli_MS2_small.mzML`: the peaks are the 25 most intense of that file's
spectra, cycled, so BSD-3-Clause as well; only the acquisition layout around
them is synthetic. All mzMLs are indexedmzML with an exact index. Read by
`acquisition_test` and `acquisition_cli_test`.

- `dia_like.mzML`: raw Orbitrap DIA, msconvert-style (PXD006096-like): 20
  windows of 25 Th over 400-900, selected ion at the window target, no charge,
  6 cycles with one MS1 each. Refused.
- `astral_dia_like.mzML`: Astral narrow-window DIA, 300 windows of 2 Th over
  380-980, one cycle and the first 30 windows of the next. Refused.
- `diapasef_split_like.mzML`: diaPASEF converted frame by frame, 10 windows of
  25 Th over 400-650, 4 consecutive MS2 per window with a 1/K0 on the scan, 4
  cycles. Refused as diaPASEF.
- `dia_shifted_target.mzML`: raw DIA whose selected ion is 8 Th above the
  window target in every other window, offsets -3/+13: the windows tile
  400-720 only when read from the target. Refused.
- `dia_pseudo_like.mzML`: DIAspeXtract 1.7.0 output (as its PXD006096
  pseudo.mzML): its software entry, `spx:` run userParams, `spx_*` spectrum
  userParams, a charged mono m/z inside its DIA window. Passes.
- `dia_pseudo_repeat_like.mzML`: the same provenance on uncharged spectra whose
  m/z repeats with the DIA cycle (raw DIA but for the provenance). Passes.
- `prm_like.mzML`: PRM, 8 scattered charged targets of 2 Th, 15 cycles. Passes.
- `wwa_dda_like.mzML`: wide-window DDA, 12 Th windows centred near a charged
  mono m/z, an MS1 every 10 MS2. Passes.
- `dia_nowin_like.mgf`: raw DIA as MGF, PEPMASS cycling through 20 window
  centres, no CHARGE. Refused.
- `prm_noz_like.mgf`: an uncharged PRM / inclusion list as MGF, 40 random
  targets over 400-1000 (seed 17) every cycle, 12 cycles, no CHARGE: periodic
  and uncharged without windows, but not a window grid. Passes.

sha256: `dia_like.mzML` `85708ffbfecb481fe65fc4fac8fa1f4663077df4398deb930a2bd68185a875f5`, `astral_dia_like.mzML` `f61384d896ed1e7441629aff878d709e18d851c530ae2dff5ef26a3e6901a3bc`,
`diapasef_split_like.mzML` `32b88e6d7df7f37c6772d4558a6d742171643e1b84cfa13e3f3e5f894dab3515`, `dia_shifted_target.mzML` `4fb2541dbb6782cc5ade93bda0f4f280a6206b2a7279d4cf826a0e8af724d08a`,
`dia_pseudo_like.mzML` `15827a97f0f39c45812593175f8dff906320c764779c0a3b4f8cabafc680c96a`, `dia_pseudo_repeat_like.mzML` `846f6d12fa6ac7be27b3d8fecbf8b804fa672caf42d7ffa315f9e3d9faa53f1b`,
`prm_like.mzML` `f10e516500089eb86fae255c48849b8772a975bda101fe885809b4f04290194d`, `wwa_dda_like.mzML` `ab13880d8223152904ee9f5d2538b2167b1e892abbd91d515633999542209ec3`, `dia_nowin_like.mgf` `c7cb54169823a0bf6fd53973864f0c5f561b269afab8a5dd1c9172af5eb5e122`, `prm_noz_like.mgf` `9d666015736332de22efbd662f297e82beae0324dd24fa8cc9298716007af012`.

`profile_ms2_small.mzML`, `profile_ms2_untyped.mzML`,
`profile_ms2_paramgroup.mzML` and `profile_ms2_lowres.mzML` — the profile-MS2
fixtures of `profile_cli_test`, `gui_cli_test`, `input_probe_test` and
`indexed_mzml_test` (FASTag 1.12 #9, `-pick_profile`; since 1.14, when
`-pick_profile auto` was removed, mzML profile MS2 is never picked, and these
check that, and the mzPeak archive `profile_cli_test` writes from them). Written by `make_profile_fixtures.py` (Python 3.15.0, zlib
1.2.12, standard library only) from `Ecoli_MS2_small.mzML`: each centroid of
the source spectra becomes a sampled Gaussian with its intensity as apex, so
BSD-3-Clause as well. Native IDs, retention times, precursors and scan windows
are the source's; 64-bit m/z, 32-bit intensity, zlib; indexedmzML with an exact
index and SHA-1 checksum.

- `profile_ms2_small.mzML`: source spectra 0-9, resolving power 60,000 (FWHM =
  m/z / 60000), 6 samples per FWHM, MS:1000128 in each spectrum's cvParams,
  orbitrap analyser.
- `profile_ms2_untyped.mzML`: spectra 0-3 as above with no MS:1000127/128.
- `profile_ms2_paramgroup.mzML`: spectra 0-3 as above, the type only in a
  `referenceableParamGroup` (the MS level stays an own cvParam).
- `profile_ms2_lowres.mzML`: spectra 10-13, FWHM 0.3 Th sampled every 0.05 Th,
  linear ion trap analyser.

sha256: `profile_ms2_small.mzML` `d2b63aab24eaf2fc3d30e4576efcf379269b91e0102657c1aa1d6a5de59a8344`,
`profile_ms2_untyped.mzML` `be6b92b3c7aacb3db1324e486170346a13714f39594f88f15488cefbbac9aceb`,
`profile_ms2_paramgroup.mzML` `745df24ee8f5a923003c2308427ff295271d8926eefb678799382ea266de9147`,
`profile_ms2_lowres.mzML` `30d1f9d64f016e5824493da0a0ae18cb9cb6846e50c523d533c410225e523338`.

`census_edge.mzML` (12 spectra: 1 MS1, 11 MS2) — the input of
`census_cli_test`, written by `make_converter_fixtures.py` (pyteomics 5.0.1,
numpy 2.4.6, Python 3.11; the same run reproduces `diatracer_like.mzML` and
`ddapasef_empty.mzML` byte for byte) from spectra 0-11 of
`Ecoli_MS2_small.mzML`, so BSD-3-Clause as well. One case per census status:
index 0 an MS1, 1 an MS2 without peaks, 2 an MS2 without precursorList, 3 an
MS2 whose selected ion m/z is `nan`, 4 an MS2 with 2 peaks, 5 an MS2 whose
intensities are all 0, 6 one whose intensities are all NaN, 7-11 five MS2 as
in the source, index 9 without a charge state. 64-bit m/z, 32-bit intensity,
indexedmzML with an exact index. sha256
`673eff96641ceb6a56b419385f73b6065cd75df25c729032a7cb18b9e62ca0db`.

`label_1.12.0_Ecoli_MS2_small_ppm.tsv` — the `-label_out` report of the FASTag
1.12.0 release candidate a117801 (FASTag.bin sha256 `c4c2ad67...`, node data
`/scratch/kohlbach/fastag-heldout-1.12/rc-a117801/opt/FASTag`) on
`Ecoli_MS2_small.mzML` with `-tag_length 4 -threads 2` (20 ppm): 0 C-terminal
tag ends, so `label_call` is `no_call few_tags`. `test/digest_cli_test.sh`
checks that the default writes it byte for byte, the
`run version` row aside. sha256
`8b3c5fa97ddc22fddf26daa61e785c95ed42467838ea4abbf4e58f57c27b104f`. Derived
from the OpenMS example, so BSD-3-Clause as well.

(The 1.11.0 `-label_out`/`-digest_out` references at 0.5 Da were removed in 1.21: 1.11 tagged gaps at a Da
tolerance, which no 1.21 option restores.)

`Ecoli_shortlist.fasta`, `chymo_insilico.mgf` — the #5 shortlist fixtures
(FASTag 1.12), written by `make_shortlist_fixtures.py` (standard library,
Python 3) from OpenMS `release/3.5.0`
`share/OpenMS/examples/TOPPAS/data/Identification/crap.fasta` (sha256
`2f346d83abc0f4d742a93d07e4a6ccb879c030932b8fffc5a93734b67e6eefc5`) and
`target_decoy_Ecoli_K12_TaxID_83333.proteomes.fasta` (sha256 above), so
BSD-3-Clause as well.

- `Ecoli_shortlist.fasta` (37 entries): prsA, metK and rplF verbatim (as in
  `Ecoli_MS2_small.fasta`), the first 30 crap.fasta entries as foreign
  proteins, the reversed prsA/metK/rplF of the target-decoy FASTA renamed from
  `rev_` to `DECOY_`, and `rev_VIMSS15051` verbatim.
- `chymo_insilico.mgf` (300 MS2): in-silico spectra of chymotryptic peptides
  (after F, W, Y, L, not before P; 7-20 residues, no C) of the first 400 target
  proteins, charge 2, singly charged b2..b(n-1) and y1..y(n-1) at exact
  monoisotopic masses, fixed seed. The protease check's non-tryptic negative
  without shipping a real chymotrypsin run.

`comet_template.params` — a Comet parameter file in the key layout OpenMS's
CometAdapter writes (createParamFile_, OpenMS develop), with Comet's comments,
as the stand-in for a `comet -p` file until the engine acceptance run records
the real one. Required keys are left out, TMT and Carbamidomethyl are set and
the enzyme is Lys_C on purpose (see its header).

sha256: `Ecoli_shortlist.fasta` `842262adfd982bcee9e0f135ba4b6214ea21282c06bf8b9d4982d32d5ae87ed4`,
`chymo_insilico.mgf` `d5bbde1229e2862f7f308626f735455b4328689f60dc0d0b777799c7ebaa6582`,
`comet_template.params` `75966c005779290916dfc104024f439924d91cf6010d6ea1d6ff3bd7658983c9`.

**Ion series (1.12 #15 phase B).** No fixture file is committed. The tests
derive what they need at run time:
- `ion_series_cli_test.sh` edits `Ecoli_MS2_small.mzML` into `etd_all`,
  `etd_1`/`etd_2`, `ethcd_all` and `filter_etd` (activation terms or the filter
  string only, at equal byte length where the index must stay exact; peaks
  untouched), as in phase A;
- `ion_series_test --write-mzml <fasta> <out.mzML> cz|by [n]` writes the
  synthetic runs `ion_series_cli_test.sh` and `threads_test.sh` use: 40
  tryptic peptides of `Ecoli_MS2_small.fasta` (up to one missed cleavage,
  8-18 residues, no C), precursor charge 2 and 3 alternately, c and z-dot ions
  (activation ETD, plus the unreacted precursor and its charge-reduced
  species) or b and y ions (activation CID) from OpenMS
  TheoreticalSpectrumGenerator at fragment charges 1 .. z-1, 15 noise peaks,
  fixed seed;
- `indexed_mzml_test` writes `etd_like` (every CID term of the indexed gate
  fixture replaced by ETD) and `etd_paramgroup` (ETD, EThcD and CID in param
  groups and own terms, one filter-string-only spectrum).

`msfragger_4.4.1_closed.params` — written by `java -jar MSFragger-4.4.1.jar
--config closed` (MSFragger 4.4.1, OpenJDK 21.0.12.1, node data, 2026-11-09),
unedited, sha256
`0bb456769c6afc8e6c0759624b65def1cc87dae0a397a6bd6be9d70e5aeff0cd`.
`msfragger_config_test` checks the key set and order of FASTag's MSFragger
configuration against it. Note: MSFragger 4.4.1 does not run this file as it
is (its `labile_fragment_ion_series` line carries a comment after spaces,
which MSFragger reads as the value).

`msfragger_4.4.1_echo.txt` — what MSFragger 4.4.1 read from the golden plan
of `test/msfragger_config_test.cpp`: `msfragger_config_test --emit
golden.params` (sha256 `3025697178e64d55869c1aff20a19ff54ba18931722562a303d10c2cf44cb631`),
then `java -Xmx24g -jar MSFragger-4.4.1.jar golden.params run.mzML` with
`run.mzML` = `Ecoli_MS2_small.mzML` and `golden_td.fasta` =
`Ecoli_shortlist.fasta` plus a reversed `rev_` copy of every entry (exit 0;
log sha256 `c6a2ad55...`, pepXML sha256 `80f8bdc7...`). The file holds the
log's "Parameters:" block verbatim and the pepXML's sorted unique
`<aminoacid_modification>` and `<terminal_modification>` elements except the
26 mass-offset entries. Changing the golden plan needs a new run.

## Complement-tolerance fixtures (1.13 item 15)

`compltol_hires.mgf` and `compltol_lowres.mgf` (250 MS2 each), written by
`make_compltol_fixture.py Ecoli_MS2_small.fasta .` (standard library only):
in-silico charge-2 spectra of the tryptic peptides of `Ecoli_MS2_small.fasta`
(b2..b(n-1), y1..y(n-1), 25 noise peaks), every fragment m/z with a Gaussian
error of sd 0.004 Da (hires; a complement pair's 95% window 0.0111 Da) or
0.1 Da (lowres; 0.277 Da). `complement_tol_cli_test` measures the window of
`-complement_window auto` on them. sha256: `compltol_hires.mgf`
`ff0210b513bf9c5515f845774617ca1de2959ed5c7f19d52d56e375e1cd3a7e0`,
`compltol_lowres.mgf` `3437bfdef43f685735c8d00e39c302009ad4350d5173e5bd47e7254790ed8aa2`.

`psimod_mini.obo` — five PSI-MOD terms (MOD:00719, MOD:00189, MOD:00040,
MOD:00793, MOD:00425, plus the cross-link MOD:00119) copied from OpenMS's
`share/OpenMS/CHEMISTRY/PSI-MOD.obo` at the pinned develop commit 70cebcd144
and cut to the fields FASTag reads, with two synthetic terms (MOD:99901,
MOD:99902) that the reader must leave out. For `shift_survey_test`: a PSI-only
term, Unimod-linked terms, a terminal term and the exclusions. PSI-MOD is
CC BY 4.0.

`delta_sites.mgf` — written by `make_delta_sites_fixture.py` (standard library,
seed 20261118): 12 in-silico b/y spectra of four `Ecoli_MS2_small.fasta`
peptides, three copies each, every one carrying a modification FASTag is not
told about (Oxidation on M, Cys->Dha on a Cys without the fixed
Carbamidomethyl, Acetyl on the peptide N-terminus, Dehydrated on S). For
`delta_sites_cli_test`. Derived from the OpenMS example FASTA, so
BSD-3-Clause.

`delta_compose.mgf` (1.21.6) — written by `make_delta_compose_fixture.py`
(standard library, seed 20261207): 60 in-silico b/y spectra of
`TLTLSGMLAEAIR` with an unsearched TMT6plex on the N-terminus (24), TMT6plex +
Phospho on T3 (24), 2 x Phospho without the label (6), and TMT6plex + Phospho
with the precursor on the 13C peak (6). For `delta_sites_cli_test`'s
compositions, isotope variants and families. Derived from the OpenMS example
FASTA, so BSD-3-Clause.

## Bruker timsTOF fixture (1.16)

`bruker/PXD040281_SA_02_trim.d/` — 44 consecutive frames (source frames
30005-30048, about 4.6 s at 52.8 min) of the DDA-PASEF run
`20220224_TIMS02_ThNo_SA_02_N756_DDA_120min_Glycerol_DVP_C2_1_8962.d` of
PRIDE PXD040281 (Bulk.zip member, licence CC0; the `.d.zip` fetched by byte
range has CRC32 `8018e2a6` as Bulk.zip's central directory states and sha256
`d5560ddc2c9fe5dc008f67afb35cbeab8d9ab7c0e85a5d84597e9f1d896ea526`), made by
`make_bruker_fixture.py <run.d> <out.d> 30005 44`. Frames are renumbered from
1; the 40 DDA-PASEF frames keep their frame data byte for byte, the 4 MS1
frames keep their rows but not their data (FASTag reads MS2 only); 164
precursors are kept (those whose PASEF windows all lie in the range), 3 of
them without a charge; calibration and metadata tables are unchanged.
`analysis.tdf` sha256
`b9cfbcd63404798c2ddf0c0745a17358c58e651996e6887607d81d94eb507549`,
`analysis.tdf_bin` sha256
`c9ccd0ec752e0449ec492d917bfa92dbf7c931beaff894cbe23ed0c255c2e44e`.
OpenMS's `BrukerTimsFile` reads it (164 MS2 spectra); readers built on
mzdata/timsrust (mzpeak-convert, BRFP) write no spectra from it, presumably
because of the emptied MS1 frames. `bruker_cli_test.sh` zips it and adds a
`DiaFrameMsMsWindows` table at test time for the `.d.zip` and dia-PASEF cases.

## SCIEX fixtures (1.16)

`sciex_paramgroup.mzML` — 14 spectra of
`250226_Sterre_P2020__250226_Sterre_P2020_1.mzML` of PRIDE PXD079630 (SCIEX
ZenoTOF, converted by SCIEX MS Data Converter; licence CC0; source sha256
`9682cd34af2015e3a1ed0ddf57b82bf3841d786f523e6cf468e045778201cd0f`), made by
`make_sciex_fixture.py <source.mzML> <out.mzML>`: the two empty MS1 scans at
the run start and the MS2 of cycle 1610, experiments 2-13, byte for byte. The
converter's layout is kept: CRLF line ends, the MS level and the scan windows
only in `referenceableParamGroup`s (the group list cut to the 26 the kept
spectra reference), and an index whose offsets point into the whitespace
before each `<spectrum` (10 bytes early for the first, 9 for the others) and
whose `indexListOffset` points at the CR before `<indexList`. No chromatogram
list. sha256 `c5a4a5100f7a3f80b3a066bb671a36178092e362014020e5dafde87b504b3f69`.

`sciex_mascot.mzid` — the deposited Mascot Server 3.1 mzid of the same run
(PXD079630, `250226_Sterre_P2020.mzid`, CC0, sha256
`43ce2523e4162a637346b221b99dfef3c9ffc2e5d0f1566c7051ed3ae294a6ef`; searched
on an MSConvert MGF, homology threshold p < 0.01, no decoys, no q-values; its
references are `index=<n>` and the native ids are in the spectrum titles), made
by `make_sciex_mzid_fixture.py <source.mzid> sciex_paramgroup.mzML <out.mzid>`:
the two results that name a spectrum of `sciex_paramgroup.mzML` (cycle 1610,
experiments 3 and 13) with the sequences, peptides and evidence they
reference; the protein detection step and list are dropped. One edit: every
hit of the second result is set to `passThreshold="false"`, so that
`-census_ids_accept threshold` and `all` differ. sha256
`3c45b62916944ccc94a6f7a8cb9eeab9c72e8fc8ab68f572dba7d15eb2aa3b0e`.
Both are read by `sciex_cli_test.sh`, the mzML also by `indexed_mzml_test`.

## Non-ASCII userParam name

`nonascii_userparam.mzML` — the first 6 spectra (all MS2) of
`Ecoli_MS2_small.mzML` (BSD-3-Clause, as that file), made by
`make_nonascii_fixture.py Ecoli_MS2_small.mzML nonascii_userparam.mzML`
(Python 3.15.2, standard library only). Each spectrum gets one userParam
`Column temperature (°C)` = 40 (UTF-8; before its `<scanList>`), which the
OpenMS of the pin refuses since OpenMS/OpenMS#11046; the XML declaration says
UTF-8. Otherwise the run header and the spectra are the source's byte for byte;
no chromatogram list; a new exact index (offsets at each `<spectrum`, SHA-1
file checksum). Read by `nonascii_userparam_cli_test.sh`. sha256
`97ef47bfbd74c03d52dba2b13edbb195e1fb6fe5314ce1907bf09f1e59a918c5`.
