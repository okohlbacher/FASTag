# PREREG-silac-v5: held-out test of `-label_format 4` with the MS1 check of the heavy-only call

**Owner's order 2026-12-04 (Oliver): "Run the held-out test for #218 and roll #218 into main." That order is the OK
to freeze and run.** Written before any v5 held-out data file was fetched and before any held-out FASTag run. From
the freeze commit on, any change is a listed deviation in the result. Structure, truth rule, endpoints, thresholds
and decision rule are those of PREREG-silac-v4 (`acceptance/1.17/silac-v4/`), which took them from PREREG-silac-v3;
what differs is named below (sections 1, 3.1, 3.2, 3.3).

## 0. Freeze record (filled at the freeze)

| Item | Frozen value |
|---|---|
| Source | `feat/silac-v4` (PR #218) at **C++ commit `0a33b1af772abe24278125f3aa5d4f889d32021e`** (main 5b686640 merged in at 013ce1e6); the freeze commit adds only `acceptance/1.19/silac-v5/` and is tagged `prereg/silac-v5`; any later C++ change before the result voids this preregistration |
| Binary | CI run **47399454695** (build, PR #218, on 0a33b1af772abe24278125f3aa5d4f889d32021e; linux-x64 and linux-arm64 build and tests, gui, gui-windows, tauri-driver, gui-cli-consistency green), artifact `FASTag-linux-x64-portable`: tarball sha256 **d92278020c10dbda5223c9198c3a9a39326f1f7ceb38fb8692cb04d5f772a857**, `FASTag/FASTag.bin` sha256 **a28deb1c25b4d8ee10ec315d058550b48b27c88d33cda193a84acc88bcf28016**; installed read-only on dax as `/scratch/kohlbach/fastag/silac-v5-0a33b1af/`; `--version` "FASTag 1.19.0 (OpenMS 3.7.0-pre-HEAD-2026-12-03)"; smoke test on a development run (PXD061306 Lumos_01, heavy-only, v2 set) equal to the spock development build |
| Command | `FASTag -in <run> -out tags.tsv -label_out label.tsv -label_format 4 -threads 16 -no_progress`; everything else at the defaults of that build; `FASTAG_SILAC3_SET`, `FASTAG_SILAC3_DUMP`, `FASTAG_SILAC4_FEATURES`, `FASTAG_DIGEST_DIR` unset |
| Candidates | PRIDE `search/projects?keyword=SILAC`, newest first, 1000 projects, retrieved 2026-12-04 (`prereg/pride_silac_candidates.tsv`, `candidates_v5.py`), and the PRIDE JSON the screen read (`prereg/listing/`, sha256 per file in `prereg/listing-sha256.txt`) |
| Screen | `prereg/screen_v5.py` = v4's `screen_v4.py` with the changes of section 3.2; decisions in `prereg/screen-v5.tsv` |
| Run list | `manifest-silac-heldout-v5.tsv` (sha256 at the freeze), from metadata only: 195 runs (225.4 GB), 51 search files (35.2 GB) |
| Fetch | `fetch_v5.sh`: the group's PRIDE mirror (`pxd get` of the named files: Globus, then FTP, HTTPS; PRIDE MD5 and size checked), then `pxd stage` to dax scratch `/scratch/kohlbach/silac-heldout-v5/data/`; sha256 of every staged file in `fetch-log.tsv` |
| Runner | `run_heldout_v5.sh` (= `run_heldout_v4.sh`, names changed), on dax (claimed), 6 runs x 16 threads, niced |
| Scorer | `score_silac_v5.py` = `score_silac_v4.py` (header changed only); development check in `dev_check/` (section 7) |
| Secondary | `secondary_v5.py` (descriptive; decides nothing) |
| Truth | `truth_silac_v5.py` = `truth_silac_v4.py` with the changes v5-a and v5-b of section 3.3; extended only by readers and file maps for new deposit formats after the search files are fetched, **before any held-out run**; sha256s in the truth record |

## 1. What is tested

`-label_format 4` as tested in v4 (charge inference; Arg6 against heavy proline made from Arg10, with format 3's
median guard; PREREG-silac-v4 section 1), plus **the MS1 check of the heavy-only call** (commit 0a33b1af772abe24278125f3aa5d4f889d32021e). In v4,
format 4 failed E3 on two light-only-by-search runs (PXD076071) that it called Lys8 through the tag-end path (format-2
tag-end share >= 0.8, no MS1 pairs). A tag-end call now needs MS1 support:

- heavy-end features: the de-duplicated MS1 features whose MS2 has a counted tag ending in the label's heavy residue
  (K+4, R+6, K+8, R+10);
- **light/heavy pair**: of them, those with a light partner one label shift lower (the format-3 partner rules); passes
  with >= 20 at >= 2 x the features with a partner at the decoy shifts (mean of the two);
- **heavy-only MS1 evidence (enrichment peak)**: a 13C, 15N or 2H label at 98-99 % atom purity leaves one of its 4-10
  atoms light in 5-10 % of the heavy molecules, a peak one isotope spacing below the monoisotopic peak that an
  unlabelled peptide does not have. Counted when it is 0.03-0.3 of the monoisotopic peak (summed over the window) and
  co-elutes (Pearson >= 0.6 over >= 3 scans); its decoy is the same test two spacings below. Passes with >= 20 such
  features, >= 2 x the decoy count, and on >= 0.2 of the heavy-end features measured;
- `<L>.ms1_check` = `pass` (either test passes), `few` (fewer than 20 heavy-end features) or `fail`; the tag-end call
  is made only on `pass`. New format-4 rows: `<L>.heavy_ends`, `heavy_light_partner`, `heavy_light_decoys`,
  `heavy_enrichment`, `heavy_enrichment_decoys`, `ms1_check`.

Every other rule and constant is v4's. Formats 1-3 and the default outputs are byte-identical to main (section 7).

Questions as in v3 and v4: on fresh public SILAC and label-free runs, does format 4 (a) find the labels that are there,
(b) without calling labels that are not there, (c) and call more labelled runs correctly than the 1.16 `label_call`
without more false SILAC calls on light-only runs?

## 2. Frozen software and settings

As PREREG-silac-v4 section 2, with the command of section 0. Baseline (CFG-v1): the `label_call` rows of the same
`label.tsv`. Input: Thermo `.raw` and Bruker `.d.zip` read directly.

## 3. Held-out set

### 3.1 Strata and quotas

As v4: Orbitrap (`.raw`; any Orbitrap MS1 instrument, any MS2 analyzer) and timsTOF (`.d.zip`); <= 6 runs per PXD.
Orbitrap: **10 SILAC PXDs** (unchanged) and **20 label-free PXDs** (v4: 3); timsTOF: every eligible SILAC PXD and 3
label-free PXDs (unchanged). timsTOF with fewer than 10 eligible SILAC PXDs is inconclusive (owner's rule); the screen
finds **one** (PXD029481), so timsTOF is inconclusive before any data is fetched; its runs are run and reported
(secondary).

**Why 20 label-free Orbitrap PXDs (120 runs).** The failing v4 criterion, E3 light-only, allows format 4 at most
+0.02 more false SILAC calls per light-only run than the 1.16 call. With v4's 27 light-only runs a single false call
(0.037) failed it: the margin could not be met by anything but zero. With about 130 light-only Orbitrap runs (120
label-free plus the light-only runs of the SILAC PXDs) it allows two more false calls than the 1.16 call, and it
separates rates: if format 4's true false-SILAC rate on light-only runs is 0.5 % (and the 1.16 call makes none), it
passes with probability 0.97 (binomial, 130 runs, <= 2 calls); at 1 % 0.86; at 3 % 0.25; at 5 % 0.04. Twenty PXDs
(<= 6 runs each) spread it over instruments and labs, and a project-wide failure of one PXD (6 runs) still fails it.
The class is conclusive under the v3/v4 rule (>= 10 SILAC PXDs listed, >= 15 truth-present pairs, >= 15 light-only
runs); the light-only count is expected far above 15.

### 3.2 Candidates, exclusions and the list

Rules: `screen_v4.py` (PREREG-silac-v4 section 3.2, including the owner's Orbitrap rule of a readable per-run search
file by name), unchanged except:

1. **Excluded in addition:** the 16 PXDs of the v4 test (PXD076071, PXD075274, PXD074990, PXD074631, PXD073558,
   PXD073555, PXD073468, PXD071779, PXD070854, PXD070694, PXD087208, PXD086979, PXD086559, PXD084776, PXD084305,
   PXD084081); every PXD in the group's PRIDE mirror on 2026-12-04 (`prereg/mirror_pxds.txt`, 700, a superset of v4's
   593); every PXD whose runs other FASTag studies used (`prereg/other_studies_pxds.txt`, 464: the run lists, staging
   and truth tables of the alkylation held-out study and the qc-validation study). Still excluded: v2 (22), v3 (19),
   PXD067551, PXD045734, PXD046238 and the reserved list of v4.
2. **Label-free Orbitrap:** 20 PXDs (section 3.1), newest first from the PRIDE "Orbitrap" keyword listing (up to 20
   pages), same eligibility rules as v4.
3. The SILAC candidate listing is read to 1000 projects (v4: 600).

**Frozen list** (`manifest-silac-heldout-v5.tsv`; runs chosen of eligible by the v4 rule; from metadata only):

| Class | Group | PXD | Runs | Instrument | Search deposit (by name) |
|---|---|---|---|---|---|
| orbitrap | silac | PXD079779 | 6 of 8 | Q Exactive HF | PD .msf (heavy, light) |
| orbitrap | silac | PXD068487 | 6 of 23 | Orbitrap Fusion Lumos | MaxQuant txt.zip |
| orbitrap | silac | PXD068486 | 6 of 23 | LTQ Orbitrap XL, Elite | MaxQuant evidence.txt, msms.txt |
| orbitrap | silac | PXD067415 | 6 of 36 | Orbitrap Fusion, Q Exactive HF | MaxQuant *_Evidence.txt, *_Summary.txt |
| orbitrap | silac | PXD067091 | 6 of 54 | Orbitrap Exploris 480 | PD .msf (16) |
| orbitrap | silac | PXD067012 | 2 of 2 | Orbitrap Fusion | combined.zip |
| orbitrap | silac | PXD066763 | 4 of 4 | Q Exactive | search.zip |
| orbitrap | silac | PXD066753 | 3 of 3 | Q Exactive Plus | MaxQuant txt.zip |
| orbitrap | silac | PXD066402 | 6 of 8 | Orbitrap Fusion Lumos | PD .msf (8) |
| orbitrap | silac | PXD065857 | 6 of 96 | Q Exactive | *_MaxQuant.zip |
| orbitrap | label-free | PXD088456, PXD086447, PXD086239, PXD086064, PXD085265, PXD085150, PXD085067, PXD084771, PXD084702, PXD084420, PXD084341, PXD084247, PXD084218, PXD084236, PXD084202, PXD084070, PXD084004, PXD083934, PXD083695, PXD083697 | 6 each (120) | Orbitrap Fusion/Lumos/Eclipse/Ascend, Exploris 480, Q Exactive (Plus, HF), LTQ Orbitrap (Velos, Elite) | – (T2) |
| timstof | silac | PXD029481 | 6 of 6 | timsTOF Pro | PEAKS exports |
| timstof | label-free | PXD083139, PXD082795, PXD081773 | 6 each | timsTOF Pro | – (T2) |

195 runs (225.4 GB), 51 search files (35.2 GB). Orbitrap: 51 SILAC-project runs, 120 label-free runs. As in v4, a
readable file name does not guarantee per-run truth: runs without one are `no_search` (listed, not scored). **If fewer
than 15 truth-present Orbitrap pairs or 15 light-only Orbitrap runs result, Orbitrap is inconclusive by the v3 rule**;
no PXD is added after the freeze. Runs that FASTag refuses (raw DIA, an unreadable `.d.zip`) are task failures (a
miss where an endpoint needs a call; on a light-only run a task failure is no SILAC call; listed).

### 3.3 Truth per run

PREREG-silac-v4 section 3.3 (= v3; T1 search-based: present h_L >= 20 and share >= 0.05; absent h_L <= 2 or share <=
0.005 or the search could not see L; else ambiguous; T2 for label-free projects: every label absent; a run absent from
its search is `no_search`; Lys6-only projects are `other_label`), with two changes made from the v4 result, before
any v5 file was fetched, and checked on the used-up v4 set only (development):

- **v5-a, combined modifications:** a modification on K or R whose mass is a label's delta plus a TMT (229.162932),
  TMTpro (304.207146), iTRAQ4 (144.102063) or iTRAQ8 (304.205360) tag counts as that label in every mass-based reader.
  v4's truth missed TMTpro+K8 (312.2213 Da) in PXD073468 (two labelled runs scored as Lys8 absent). On the v4 set the
  change turns exactly those into Lys8 present (and one into Lys4 present, TMTpro+K4).
- **v5-b, a search that names no label:** in a SILAC project, a run whose best search names no SILAC label at all
  (labels seen: none) is tier `no_label_search`: every label ambiguous, design `unresolved`, listed and not scored. v4
  scored such runs light-only (every label absent because the search could not see it), which is how PXD076071's two
  runs, whose tag ends were 86-98 % K+8, counted as false SILAC calls. On the v4 set the change takes PXD076071's 3
  and PXD070694's 6 light-only runs out of scoring. A label that a labelled search could not see stays absent (as
  before): that keeps the cross-label absent pairs (e.g. Arg6 in an Arg10 run).

Readers for new deposit formats are added before any run and named in the truth record.

## 4. Endpoints

PREREG-silac-v4 section 4, unchanged (format 4's call: `ms1pair <L>.call`, run section `silac4`): E1 recall (class >=
0.70; pooled thresholds >= 0.80 with Wilson low >= 0.70), E2 false-present (class <= 0.08; pooled thresholds <= 0.05
with Wilson high <= 0.10), E3 against the 1.16 call (labelled runs v4 - v1 >= +0.20; light-only false SILAC v4 - v1 <=
+0.02). Class conclusive with >= 10 SILAC PXDs listed, >= 15 truth-present pairs, >= 15 light-only runs. The Orbitrap
class is also judged at the pooled thresholds ("orbitrap@pooled"), as in v4.

Secondary (decide nothing; `secondary_v5.py`): the MS1 check per label against truth (present, absent, ambiguous);
every call with basis `tag_ends` and its check counts; every light-only run with a format-4 SILAC call; per label and
class; charge inference; `Arg6.pro6`; per PXD; runtime; the timsTOF runs.

## 5. Decision rule (fixed now; v4's)

- timsTOF inconclusive (section 3.1): no change for it; pooled inconclusive as well.
- Orbitrap passes E1, E2 and E3 at the pooled thresholds: format 4 may replace format 3 as the experimental MS1-pair
  format and its SILAC call may replace the SILAC part of `label_call` **for Orbitrap runs only** (a default change),
  **proposed to the owner**; no threshold chosen from held-out results. Not part of the #218 merge.
- E2 fails: format 4 stays experimental and opt-in; false-present cases listed.
- E1 or E3 fails with E2 passing: format 4 stays opt-in (a reporting aid); no default change.
- Orbitrap with fewer than 15 truth-present pairs or 15 light-only runs: inconclusive; no change.

Whatever the outcome, #218 is merged into main as the opt-in, experimental `-label_format 4` (owner's order); no
default changes with it.

## 6. Steps (in order)

1. Freeze commit (`acceptance/1.19/silac-v5/`: this file, screen and candidates scripts, listing sha256s, manifest,
   exclusion lists, fetch, runner, scorer and its development check, secondary, truth script, FREEZE-SHA256.txt), tag
   `prereg/silac-v5`; frozen binary from CI of 0a33b1af772abe24278125f3aa5d4f889d32021e, installed read-only on dax, sha256s recorded before any run.
2. Fetch runs and search files through the mirror; stage to dax scratch; sizes, MD5 (pxd) and sha256 recorded.
3. Truth script on the search files only (readers for new formats added first); commit truth table and sha256s
   (truth record) before any FASTag run on a held-out file.
4. Run once; score once; RESULT-silac-v5.md with every endpoint, PASS/FAIL/INCONCLUSIVE and the per-run table. Nothing
   is tuned after unblinding.

## 7. Development evidence (in-sample; does not enter the decision)

Development data only: the used-up v3 held-out set (109 runs, 19 PXDs, its truth table), PXD067551 (24 timsTOF runs),
PXD045734 (177 label-free lens runs), and the six PXD061306 runs of the used-up v2 set (Lys4+Arg6, fully labelled,
heavy-only by truth). Builds on spock against OpenMS 685e0290 (log `LOG.md`). The v4 held-out set was not used for
the FASTag code (only, above, to check the truth changes).

- Enrichment peak (feature dump): on 0.45 of the heavy forms of Orbitrap pairs (M-2: 0.07), on 0.06 of the features of
  light-only Orbitrap runs (M-2: 0.01), on 0.06 of the lens features. The M-2 decoy alone undercounts the background
  (co-eluting envelopes reach M-1 more often than M-2), hence the share floor 0.2 (and enr_min 0.03 instead of the
  first build's 0.02).
- The 310 v3/PXD067551/lens runs (dev-s5b, the frozen rule): **no format-4 call changed** against v4's frozen code
  (dev-v4c; the tag-end path did not fire there). The check on the v3 set: truth-absent labels never pass (Orbitrap
  0/114: 103 few, 11 fail; timsTOF 0/96); truth-present Orbitrap pairs pass 58/66 (8 PXD078938 Lys4/Lys8 mixes with
  few heavy-end features; called by MS1 pairs anyway). Lens: Arg10 (R+10 = A+L alias ends) fails on 177/177 (746
  enrichment peaks against 771 decoys on 22,387 heavy-end features).
- PXD061306 (six heavy-only runs): Lys4 and Arg6 keep their tag-end calls; enrichment peaks on 0.31-0.42 of 1,563-3,377
  heavy-end features (decoys 0.02-0.04), light partners at decoy level. **Known limit:** in a fully labelled culture
  every precursor carries a label, so the check confirms labelled precursors, not which label (the Lys8 and Arg10
  checks pass there too); the tag-end share chooses the label.
- Scorer development check (`dev_check/`): `score_silac_v5.py` on the dev-s5b outputs of the v3 set gives the
  endpoints of v4's development check unchanged (Orbitrap E1, E2, E3 PASS; timsTOF inconclusive).
- Identity: on a build of main 5b686640, `baseline_identity_test` / `score_identity_test`: 83 + 40 comparisons SAME;
  only the `label_format` help line differs (interface text). `-label_format 2` and `3` on a v3 run: byte-identical.
- Known limits carried from v4: Lys6 (13C6 lysine, Arg6's mass shift) is called Arg6; timsTOF MS2 here show no y1;
  the per-pair heavy-proline test is near chance on timsTOF; label-free timsTOF Arg6 pair/decoy ratios of 2.1-2.4
  were seen in v4 (PXD084776) and are not addressed here.
