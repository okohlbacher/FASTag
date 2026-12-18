# PREREG: `-census_mirror_check` on held-out labelled, chymotryptic and fresh data (1.21 opt-in)

Status: **FROZEN r3f (2026-12-18): the annotated tag `prereg/census-mirror-1` names the commit that adds
`census-mirror/FROZEN.sha256`.** The owner answered Q1–Q6 on 2026-12-17 as recommended and ordered the freeze; on
2026-12-18 the owner answered Q7 with (a), an exception for this protocol's pre-freeze reads of 2026-12-16 (§8) (r2
2026-12-08 after review, §9; r3 to r3f changes §10). The draw is done (`census-mirror/runs.tsv`), the scripts ran end
to end on development data (§2.2) and were shown to fail on damaged inputs (`selftest.py`, §5.4). At the freeze no
FASTag run with `-fasta` and the census exists for any drawn or reserve run; the 16 F RAWs were fetched and all 44
held-out RAWs staged on dax for the freeze (§8 step 3) and hashed in `FROZEN.sha256` with the binary, the truth tables,
the FASTA and the scripts. The truth tables of the held-out runs were read on 2026-12-16, for the draw, the truth check
and format checks (§8, PRIDE rule, and Q7's exception); since r3e such reads happen only after the tag, in the runner
(§4). Three
development runs are siblings of held-out runs (same project group): PXD037803 DT_M2105_423 and _434 and PXD000865
2520_F1_R1_P55506A06_ITRAQ (§3 Exposure; accepted by the owner, §8 Q6). Frozen when the tag `prereg/census-mirror-1`
names a commit that holds this file, `census-mirror/` with `runs.tsv`, `reserves.tsv`, `draw.log` and
`FROZEN.sha256`, and `optins-common/`. Scored once; later changes are dated amendments.

Owner decisions: 2026-12-05 (Q23) a preregistered held-out test or removal; 2026-12-08 held-out PXD000865
(TMT/iTRAQ/chymotrypsin) + PXD037803, removal if it fails; 2026-12-09 no deadline (options may be added or removed at
any time); 2026-12-16 the PRIDE rule; 2026-12-17 its extension, and for this protocol Q1–Q6 as recommended, "freeze
now (after #376's optins-common fixes are in), then run"; 2026-12-18 Q7 "(a) Exception, freeze now" (§8). An earlier
draft
(`output/wave-2026-12-02/census-palindromes/PREREG-census-mirror.md`, a default-change
test) was never frozen or run; this one tests the opt-in as shipped.

## 1. The option and the claim

- **Option (shipped, unchanged since 1.18).** `-census_mirror_check` (#207; at df4d7b47: gate
  `src/FASTag.cpp:3230-3234`, fold `src/FASTag.cpp:5303-5310`, rule `src/Census.h:558-702`, summary
  `src/Census.h:974-985`). With `-census_out` and `-fasta`, each tag's orientation comes from the database
  (forward-only: y read; reverse-only: b read, mirrored about the precursor; both: unresolved, folded anyway). On a
  near-palindromic stretch two tags can place the same residues as mirror images, and `res_cover` counts them twice
  (PXD000001 scan 5647: 16 for a 15-residue peptide). The check folds such a spectrum: `res_cover` = min(placed,
  folded) (never higher), `res_cover_exact` 0; the summary gains one row `census mirror_folded <n> <processed>
  <description>`. Without `-fasta` it is inert. `res_cover` feeds the app's coverage display
  (`gui/src/results/triageOverview.ts`); no scoring model reads it.
- **Claim under test (keep/remove).** On held-out runs with `-fasta`: the check removes at least a quarter of the
  census over-counts (`res_cover` > peptide length on identified spectra; E1), changes only what it says it changes
  (E2, NC1), does not make `res_cover` materially worse against the residues the right tags cover (E3), and most of
  the counts it lowers move toward those residues (E4).
- **Known limit, stated not tested.** A peptide that is itself a mass mirror can make two correct reads conflict
  (LTDMMDVP; `test/census_test.cpp` §9): an under-count by design. E3 and E4 bound its cost.

## 2. Development evidence

### 2.1 Development of the option (2026-12-02, dev build 1d0ee3f0)

`output/wave-2026-12-02/census-palindromes/LOG.md`, `dev-eval-w1.tsv` (`-fasta` placement recipe, 16 threads):

| set | rows changed | identified with res_cover > L, off → on | fixed / new |
|---|---|---|---|
| PXD000001 (TMT6, Mascot q ≤ 1 %) | 459 / 3,104 (14.8 %) | 139 → 54 (ratio 0.39) | 85 / 0 |
| Pandey, 22 runs | 2,292 / 70,213 (3.3 %) | 150 → 95 (0.63) | 55 / 0 |
| CPTAC, 20 runs | 823 / 16,603 (5.0 %) | 18 → 3 (0.17) | 15 / 0 |
| no `-fasta`, 6 runs | 0 / 45,453 | | |

Mean |res_cover − residues under the right tags| on PXD000001: 1.606 → 1.624 (+0.018). In all 106 dev runs only
`res_cover` / `res_cover_exact` changed and no `res_cover` went up. Chymotrypsin (PXD040407) changed 14.3 % of rows
(254 folds, 215 visibly changed rows), TMT10 (PXD004541) 4.2 %.

### 2.2 Dry run of this protocol (2026-12-16, FASTag 1.23.2, dax)

The frozen-to-be scripts, unchanged, on development data with author truth in two of the held-out formats, Tabb
tables and the authors' Ursgal CSVs (`census-mirror/runs-dev.tsv`, drawn by `draw.py dev`): T-dev = PXD000865 TMT8
sub-projects 0268 and 0299 (3 runs each; outside the held-out pool, see §3), C-dev = PXD000865 FTMS-LysC 00704_E01
and 00705_E01 (a non-tryptic stand-in: no chymotryptic Tabb truth exists outside the pool), P = the Pandey runs
Adult_Frontalcortex_bRP_Elite_85_f16 and Adult_Kidney_Gel_Elite_55_f22, F-dev (r3c) = PXD037803 DT_M2105_423 and
DT_M2105_434, two Glu-C runs of the authors' `gluc__Detroit562_cell__…_accepted.csv` (same project, series, cell
line, instrument and Ursgal format as F; the pool holds only the chymotrypsin and trypsin CSVs, so they are not
candidates, but they are siblings of the 16 drawn F runs: §3 Exposure, §8 Q6); 2 no-FASTA controls per stratum.
`CENSUS_MIRROR_DEV=T=6,C=2,P=2,F=2 run.sh` (dry run 5, FASTag 1.23.2) → 40 jobs, all exit 0, `PREREG_DONE`,
`DEV_PASS`. Since r3d the runner refuses these two runs unless they are named:
`CENSUS_MIRROR_DEV=T=6,C=2,P=2,F=2 CENSUS_MIRROR_DEV_SIBLINGS=DT_M2105_423,DT_M2105_434 run.sh` (dry run 6, r3d, §10;
15:42-15:44 CET, once with PR #376's `optins-common/` and once with this branch's: the same 40 jobs, `PREREG_DONE`,
`DEV_PASS`, `result.json` byte-identical to dry run 5; of the 248 output files 208 are byte-identical and the 40
`run.out` logs differ only in their own paths and the timing line). Without the names the runner refuses both
manifests (the F-dev runs and the iTRAQ run) before any job. Its outputs of the 32 jobs of dry runs 2–4 (no F-dev) are byte-identical to theirs (136 files), and so
were those three runs among themselves. Evidence: `output/w1216-prereg-census-mirror/` (`dry-run-r3c/`: result.json,
STATUS, job times, self-test, the F and iTRAQ path checks; `dry-run-r3b/`: dry run 4).

| dev stratum | identified rows with res_cover (right tag) | over-counts off → on | E3 (ON − OFF) | E4: adjudicable lowered counts closer / further / tie | mirror_folded |
|---|---|---|---|---|---|
| T-dev (6) | 23,850 (83 %) | 392 → 272 (0.69) | −0.059 | 360 / 109 / 24: 0.73 | 1,215 |
| C-dev LysC (2) | 361 (90 %) | 0 → 0 | +0.011 | 3 / 1 / 1: 0.60 | 7 |
| P (2) | 7,452 (83 %) | 21 → 15 (0.71) | −0.024 | 75 / 40 / 12: 0.59 | 231 |
| F-dev Glu-C (2) | 413 (80 %) | 1 → 0 | −0.068 | 8 / 3 / 1: 0.67 | 34 |
| pooled | 32,076 | 414 → 287 (0.69; bootstrap 97.5 % UB 0.74) | −0.051 | 446 / 153 / 38: 0.70 (2.5 % LB 0.66) | 1,487 |

E2 and NC1 held in every run (8 no-FASTA pairs byte-identical, no `mirror_folded` row). Right-tag share per run
0.77–0.92. Near-palindrome covariate 18 % of identified peptides. 115 further lowered counts had no right tag
(unadjudicable). In every run the spectra of `tags.tsv` are exactly the census rows with a `res_cover`. Restricting
acetyl to protein N-terminal peptides (r3b) changed 3 of 23,850 T-dev rows and no gate value; limiting the Tabb
states to the searches' limits (r3c: at most one TMT-labelled S, at most 3 variable modifications) changed nothing
(dry run 4 rescored: identical result.json). Without F-dev (dry run 4, r3b) the pooled values were 413 → 287,
E3 −0.050, E4 438 / 150 / 37.
**F path (Ursgal, r3c).** The title-to-census scan join holds for every truth scan (3,880 of 3,880 and 3,705 of
3,705). Only 413 truth scans (5 %) have a `res_cover`, as in the LysC runs: on non-tryptic runs few tags survive the
`-fasta` placement. 330 of the 413 hold a right tag by the flank test with the row's own `Modifications` (the
fixed-mod branch). The modifications matter: of the 18 rows with an oxidised M, 5 hold a right tag with them and
none without. The held-out chymotrypsin and trypsin CSVs carry the same two modifications only (Carbamidomethyl on
C, Oxidation on M; positions 1-based, checked on every row).
**iTRAQ path (r3c).** Every FTMS-iTRAQ run with Tabb truth is a candidate of the pool's 2520 group: the 46 tables
are 6 drawn runs, 39 reserves and 2520_F1_R1_P55506A06_ITRAQ, which is below the 300-scan floor (215 truth scans;
Tabb's search had 280 queries for its 4,871 MS2, a poor acquisition), so it is neither drawn nor a reserve, but it is
a sibling of the six drawn 2520 runs (same sub-project; plate P55506, like the drawn A04 and A14; r3c wrote "outside
the pool", which was wrong: §3 Exposure, §8 Q6). That run went through `run.sh` with the iTRAQ
command (`runs-dev-itraq.tsv`, with the T-dev run 0268_F1_R1_P75412E05_TMT8 as the stratum's second run): 8 jobs,
all exit 0; the scorer stopped it as INVALID at the floor, as designed. With the floor lowered to 200 in a dev-only
wrapper (not part of the protocol) the join held, E2 and NC1 held for the iTRAQ run, and its 5 identified rows with
a `res_cover` all hold a right tag (too few for E1/E4: DEV_NOT_DECIDABLE). On its no-FASTA tags the flank test with
the iTRAQ masses finds a right tag for 123 of the 194 tagged truth scans, 9 without the label (TMT control
0268_E05: 7,997 of 8,313, 94 without): FASTag's `nterm_mass` under the iTRAQ command and the scorer's iTRAQ prefix
masses agree. The iTRAQ runs of T remain the first iTRAQ volume this protocol scores.
**Power.** T-dev gives 65 OFF over-counts per run (1.6 % of identified rows with a `res_cover`): the 16 T runs
project ≈ 1,000, far above E1's floor of 100; F (label-free, like P) adds about 10 per tryptic run and almost none
per non-tryptic one (F-dev Glu-C: 1 in 2 runs). E4 projects ≈ 2,000
adjudicable lowered counts (floor 50).
**E1 margin is small:** with 1.23.2 the dev ratios are 0.69 / 0.71, near the 0.75 bound (the 1.17-era dev build gave
0.39 / 0.63 / 0.17); the threshold is not moved (§8 Q3). **Timing:** median 9.9 s per job at 16 threads (≈ 30,000
MS2 per TMT RAW, ≈ 105,000 per DT_M2105 Glu-C RAW, 12.7 s at most); 40 jobs in 38 s at 8 lanes (dry run 5).
**Chymotrypsin mechanics (no truth):** the dev gate run PXD040407 (yeast, `Hog1p_WT_Rep3_Chymo_5uL`) with `-fasta`:
exit 0, 2,571 tags, 329 recon rows, a shortlist of **one** protein: a sparse chymotryptic run can have an empty
shortlist, so E2 compares the shortlist by identity only (§10).

## 3. Data

**Never eligible (excluded):** PXD000001; the five gate runs (PXD003531, PXD004541, PXD040407, PXD014764,
PXD010783); all of PXD000561 and PXD001945; the census triage preregs' PXDs (PXD003903, PXD016143, PXD017427,
PXD034582, PXD037976, PXD069084, PXD003400, PXD028322, PXD032145, PXD042242, PXD044743, PXD067571, PXD068740,
PXD073999). In PXD000865 the pool is only the groups below; outside it, explicitly: sub-projects 0267 (TMT phospho),
0268 and 0299 (delta-shifts held-out and dev runs; this protocol's T-dev), 1818 (mixed CID/HCD), 00644 (delta-shifts),
the nine unlabelled 0277 R1 files (0277_F1_R1_P76637B01–B08, B16), the LysC runs (00704, 00705; this protocol's
C-dev) and every label-free or ion-trap set. In PXD037803 the pool is the DT_M2105 runs of the authors' chymotrypsin
and trypsin accepted CSVs (Detroit 562); the other proteases (elastase, gluc, nonspecific) and series (CAGT_M1910,
DT_M2101, DT_M2106, LH_*) are not drawn (Glu-C DT_M2105_423 and _434 are this protocol's F-dev). Below the
300-scan floor, 2520_F1_R1_P55506A06_ITRAQ is a 2520 candidate that is neither drawn nor a reserve (this protocol's
iTRAQ dev run, a sibling of the drawn 2520 runs).

| stratum | source | why | runs | truth |
|---|---|---|---|---|
| T | PXD000865 FTMS-TMT 0223, 0243, 0270, 0277 R2, 0351 (2 runs each) and FTMS-iTRAQ 2520 (6) | labels on N-term and K make b/y ladders near-symmetric; PXD000001 was the strongest dev case | 16 | D. Tabb MSFragger 4.4.1 (`psms-2026-12-08/FTMS-TMT`, `FTMS-iTRAQ`), target, per-RAW q ≤ 0.01 |
| C | PXD000865 FTMS-Chymo 00782, 00783, 00794, 00818 (3 each) | highest dev change rate | 12 | Tabb `psms-2026-12-08/FTMS-Chymo` (searched as chymotrypsin; the 2026-12-04 set searched it as trypsin and is not used) |
| F | **PXD037803** DT_M2105 (Detroit 562, human, QE HF-X HCD) | fresh for this option, two proteases | 8 chymotrypsin + 8 trypsin | the authors' Ursgal 5-engine + Percolator `*_accepted.csv` (every row `estimated_FDR` ≤ 0.01, no decoy rows; per-PSM `Modifications`) |
| NC | the first two drawn runs (by name) of each stratum, without `-fasta` | the switch must be inert | 6 | |

**Draw (`census-mirror/draw.py heldout`, done 2026-12-16; since r3e reproduced byte for byte by the runner after the
tag, before any job, §4).** Per group,
candidates = its truth tables (Tabb: `<run>.psms.tsv.gz` with the group's prefix whose RAW is in the mirror; Ursgal:
title prefixes of the protease's CSV), sorted by name; eligible = ≥ 300 truth scans as the scorer counts them
(`common.truth`); drawn = positions floor((k + 0.5) N / n), k = 0 … n − 1, of the N eligible; reserves = the rest, by
name. Result: 44 held-out + 6 no-FASTA rows (`runs.tsv`), 275 reserves (`reserves.tsv`), 343 candidates with their
truth counts (`draw.log`; 24 below 300, 23 of them chymotryptic). Drawn truth scans: T 5,837–20,727, C 306–3,186,
F 424–21,968. A drawn run FASTag cannot read (exit ≠ 0 in the OFF arm with a reader error) is replaced by its group's
first reserve in a dated amendment, before any census output is opened.
**Truth facts checked (2026-12-16, `truthcheck.py runs.tsv`: 0 unscorable rows in all 44 runs; a pre-freeze read,
§8 PRIDE rule; since r3e the runner repeats it after the tag, §4).** Tabb tables carry
plain peptides; the searches (`extracted-2026-12-08/*/fragger.params`): FTMS-TMT K +229.163 fixed, peptide N-term
+229.163, S +229.163, M ox and protein N-term acetyl variable; FTMS-iTRAQ the same with +144.102 and no S; FTMS-Chymo
chymotrypsin (FLWY, not before P), CAM fixed, M ox and acetyl variable. Ursgal: one row per title, title
`<run>.<scan>.<scan>.<z>`, Carbamidomethyl on every C (6,640 / 6,640 chymotrypsin, 19,616 / 19,616 trypsin), Oxidation
only on M, positions 1-based. The 0351 runs are TMT10 (same 229.163 mass).
**Exposure, stated (r3d; r3c's text was wrong after its own dry run 5).** PXD000865: every RAW was tagged in the
Kuster benchmark (FASTag 1.19.0, from 2026-12-04; labelled RAWs later) with `-census` but **without `-fasta`**, where
the check cannot act. The drawn 0270 B03 and B07 were also examined in the 0270/0299 investigation
(`output/tabb-pepxml/KUSTER-0270-0299.md`: FASTag 1.19 QC, digest and label reports, a Sage search; no census with
`-fasta`); 0270 carries heavy arginine (Arg10 at 53–56 % of tag ends at R), which Tabb's search did not consider, so
those spectra are not in the truth and are not scored. **One run of a pool group now has database-oriented census
output:** 2520_F1_R1_P55506A06_ITRAQ (sub-project 2520, plate P55506 like the drawn A04 and A14; 215 truth scans,
below the floor, so never drawn or a reserve) ran through `run.sh` on 2026-12-16 at 14:10 (r3c's iTRAQ check) with
`-fasta`, the census and `-census_mirror_check` in both arms, and its outputs were scored with a dev-only floor of
200. PXD037803: label-discovery used LH_P2010_248 only (`output/label-discovery/eval2/`). **Two DT_M2105 runs now
have census output:** dry run 5 (2026-12-16, 14:09, r3c) ran the Glu-C runs DT_M2105_423 and DT_M2105_434 (same
project, cell line, instrument and series as the 16 drawn F runs; another protease, so not candidates) with `-fasta`
in both arms. No drawn or reserve run of either project has a FASTag census with `-fasta`. **Nothing was tuned
on the three sibling runs:** the scripts that ran them (`score.py`, `draw.py`, `selftest.py`, `truthcheck.py`,
`make_frozen.sh`, `common.py`, `run_lib.sh`; hashes in each run's `inputs.sha256`) are byte-identical to the r3c commit
0f0d6c20; `run.sh` differs from that commit by one character of an error message (":" → ","). No threshold, gate,
modification state or reader changed after their outputs were seen. What changed was text only: the F-dev row and the
pooled values of §2.2 (414 → 287, E3 −0.051, E4 446 / 153 / 38), the F- and iTRAQ-path paragraphs, the power note on
F, and the bias counts of §5.2 and Q2 (573 of 637, 263 ended below). r3d then changed code, none of it a threshold,
gate, modification state or reader of valid output: a runner guard (§4, with `draw.py groups`), an ON output that is
not UTF-8 scored as an E2 (NC1) failure instead of INVALID (§5.1; every dev output is UTF-8), three self-test cases;
dry run 6 reproduces dry run 5's `result.json` byte for byte (§2.2). And, here and in §8 Q1 and Q6, this account. Both projects are held-out **for this option** under the owner's rule; under the stricter
alkdbfree3 blanket rule PXD000865 would not be (§8 Q1).
**FASTA:** `uniprot-UP000005640-sp.fasta` (as PREREG-delta-shifts), hashed.

## 4. Pipeline (`census-mirror/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest linux-x64 release at the freeze, unpacked on dax `/scratch`; every file of the release tree
  is in `FROZEN.sha256`. The dev dry runs used 1.23.2 (`FASTag-1.23.2-linux-x64.tar.gz`, sha256
  af75911bf9f4c7ccd4282989167fabe29ddc5f48dac4af7582ae36ebfa38a2fe); the newest on 2026-12-18 at 00:30 CET is 1.24.1
  (1.25.0 is due the same day). Freeze step 3 writes the version and tarball sha256 here. **At the freeze
  (2026-12-18, 02:09 CET): FASTag 1.24.1, the newest release** (1.25.0 not out), `FASTag-1.24.1-linux-x64.tar.gz`,
  sha256 90490c10a5b3f7ac5a148d3e968e712ed2105bee1509d606103e4f58a507a282 (the release asset's digest), unpacked on
  dax at `/scratch/kohlbach/prereg-census-mirror-1/opt/FASTag/` (binary `opt/FASTag/FASTag`, `--version` "FASTag 1.24.1
  (OpenMS 3.7.0-pre-HEAD-2026-12-14)"); the scripts run from `/scratch/kohlbach/prereg-census-mirror-1/code/`, a copy
  of the tagged commit's `acceptance/1.22/census-mirror/` and `optins-common/`.
- **Command** (the tutorial's placement recipe in the current syntax): `-fasta <FASTA> -extension 3 -recon_out
  recon.tsv -shortlist_out shortlist.tsv -census_out census.tsv -census_summary_out census_summary.tsv -census_score
  -threads 16`, + `-fixed_modifications "Carbamidomethyl (C)" "TMT6plex (K)" "TMT6plex (N-term)"` (TMT) or
  `"iTRAQ4plex (K)" "iTRAQ4plex (N-term)"` (iTRAQ); C and F keep the default fixed Carbamidomethyl (C). Arm ON adds
  `-census_mirror_check`. NC arms drop `-fasta`, `-recon_out`, `-shortlist_out`. (The default shortlist uses tryptic
  windows; on non-tryptic runs its identity between arms is a regression check only.)
- **Staging** (RAWs only; no FASTag): `pxd stage PXD000865 --files <28 T/C RAWs> --to
  /scratch/kohlbach/prereg-census-mirror-1`; `pxd get PXD037803 --files <16 DT_M2105 RAWs>` then `pxd stage PXD037803 … --to` the same directory. `pxd stage`
  writes into `<dir>/raw/`, the `raw` column of `runs.tsv`.
- **Execution:** `run.sh <FASTag> runs.tsv <new dir>`; `FROZEN.sha256` checked first (binary, release tree,
  manifest, reserves, `draw.log` (r3e), scripts, every RAW, truth table and FASTA); INVALID on any failure;
  `PREREG_DONE`. **After the freeze check and before any job (r3e)**, a preregistered run repeats the draw and the
  truth check: `draw.py heldout <the manifest's RAW directory> <dir>/postfreeze` and `truthcheck.py <manifest>`;
  INVALID unless the draw reproduces the frozen `runs.tsv`, `reserves.tsv` and `draw.log` byte for byte and the truth
  check exits 0; their outputs stay in `postfreeze/`, hashed in `postfreeze.sha256` (the owner's PRIDE rule,
  extended 2026-12-17: such reads after the tag, outputs hashed and checked by the runner; §8). Before any
  job, `run.sh` refuses to start without `FROZEN.sha256` unless `CENSUS_MIRROR_DEV` is set, refuses
  `CENSUS_MIRROR_DEV` beside `FROZEN.sha256`, and refuses a development run whose manifest names a run of
  `runs.tsv` or `reserves.tsv` (r3c; the scorer refuses the first two cases again), or a run of a project group of
the pool (r3d: `draw.py groups`, the run-name prefixes 0223_, 0243_, 0270_, 0277_, 0351_, 2520_, 00782_, 00783_,
00794_, 00818_ of PXD000865 and DT_M2105_ of PXD037803) unless `CENSUS_MIRROR_DEV_SIBLINGS` names that run; a
development run exports `OPTINS_DRY_RUN=1`, so it starts with the shared runner of either version (the one of
PR #376 refuses a run without `FROZEN.sha256` otherwise).

## 5. Measures and gates (`census-mirror/score.py`, `optins-common/common.py`)

### 5.1 Validity (INVALID otherwise)

**Freeze:** without `CENSUS_MIRROR_DEV` the scorer runs only beside a `FROZEN.sha256` that lists, with current
hashes, every script of `census-mirror/` and `optins-common/` at the paths that run and the manifest given;
`CENSUS_MIRROR_DEV` is refused beside a `FROZEN.sha256`. **Manifest:** exactly 16 T, 12 C, 16 F held-out and 2 NC
per stratum, each NC one of the held-out runs. **Identified:** the run's truth PSM for the census row's scan (Tabb:
target, q ≤ 0.01, the table of that RAW by file name; Ursgal: accepted, the run's title prefix; a scan with two
peptides dropped). **Join**, all from the OFF arm (an ON arm that misbehaves is an E2 failure, never INVALID): ≥ 300
truth scans and ≥ 95 % of them census rows; the spectra of `tags.tsv` and the census rows with a `res_cover` share
≥ 90 % of either set (dev: identical); per run with ≥ 10 identified rows with a `res_cover`, ≥ 25 % hold a right tag
by the flank test, with ≥ 50 such rows ≥ 50 % (a broken join places almost none; dev 77–92 %); per stratum ≥ 200
such rows and ≥ 50 % with a right tag; ≤ 5 % of identified rows unscorable (a residue outside the mass table such as
U, an unknown modification). Non-empty OFF `tags.tsv`, `recon.tsv` and census; an OFF shortlist with its header;
every OFF `res_cover` empty or a count; every job of both arms finished with exit 0 (its `rc`). An ON output of a
finished job that differs from a non-empty OFF one is an E2 failure (NC1 for a no-FASTA run), never INVALID:
missing, 0 bytes or comment lines only, short or long rows included (r3c), and an ON census or summary that is not
valid UTF-8 (r3d; r3c ended INVALID there).

### 5.2 Definitions

L = peptide letters. **Over-count:** `res_cover` > L. **Truth cover:** peptide residues under tags placed right by
the flank test of `tools/pxd000001_truth.py` (0.05 Da; forward: prefix mass = `nterm_mass`; reversed: prefix mass =
`cterm_mass` + H2O; tags as FASTag's base sequence, I = L). Prefix masses: Ursgal rows by their own `Modifications`;
Tabb rows (no modifications in the table) by the states the search allowed (§3; `fragger.params` of each set):
peptide N-term label or none; acetyl only on a peptide that starts a `-fasta` protein (at residue 1, or 2 after M)
and never with the label; M oxidation; TMT on S for TMT, at most one per peptide; K label always; at most 3 of these
variable modifications per peptide; identically for both arms. Different tags of one row may use different states
(lenient): for a fixed lowered row a higher truth cover can only move it from closer toward further, so the
leniency works against E4 there; which rows are adjudicable can move either way (r3b and r3c dev effect: nil, §2.2).
**The opposite bias, stated (r3c).** The truth cover counts only the tags the flank test can verify. A right tag it
cannot verify (an unmodelled modification, a flank error above 0.05 Da) is
missing from it, so the truth cover of that row is too low. A count lowered toward a too-low truth cover looks
closer, and the error to it looks smaller: this favours E4 and E3 (makes them easier to pass). It cannot be
corrected, because the scorer cannot tell an unverifiable right tag from a wrong one. Its size in dev (dry run 5):
573 of the 637 adjudicable lowered counts started above the truth cover; 374 stayed at or above it (all closer) and
263 ended below it (72 closer, 153 further, 38 ties). E4 therefore mostly measures whether a lowered count stays at
or above the residues the verified right tags cover.
**Lowered count:** an identified row whose ON `res_cover` is below OFF; adjudicable when its truth cover > 0;
**closer** when |ON − truth cover| < |OFF − truth cover|, **further** when >, else a **tie**.

### 5.3 Gates

| gate | measure | threshold | dev (§2.2) |
|---|---|---|---|
| E1 benefit | over-counts ON / OFF, pooled over T, C, F | ≥ 100 OFF over-counts (else **not decidable**); ratio ≤ 0.75; bootstrap (runs within strata, 2,000, seed 20261208) 97.5 % upper bound < 1 | 0.69 (UB 0.74) |
| E2 invariants | every held-out run | `tags.tsv`, `recon.tsv` byte-identical and non-empty; `shortlist.tsv` byte-identical; same census header and rows (else E2 fails); only `res_cover`/`res_cover_exact` differ; every changed row has `res_cover` in both arms, ON exact 0, ON ≤ OFF; summaries differ only by exactly one 5-field `census mirror_folded` row whose count ≥ the changed rows; no new over-count | 12 / 12 runs |
| E3 harm | mean \|res_cover − truth cover\| over identified rows with a `res_cover`, ON − OFF | pooled ≤ +0.05; each stratum ≤ +0.10 | −0.051 (T −0.059, C +0.011, P −0.024, F-dev −0.068) |
| E4 fold precision | adjudicable lowered counts: closer / (closer + further + tie), pooled | ≥ 50 adjudicable lowered counts (else **not decidable**); share > 0.50 and bootstrap (as E1) 2.5 % lower bound > 0.50 | 0.70 (LB 0.66) |
| NC1 inert | runs without `-fasta` | tags, census and summary byte-identical and non-empty; no `mirror_folded` row | 8 / 8 runs |

**Verdict:** PASS when all five pass; FAIL when any gate that is decidable fails; else NOT_DECIDABLE. E3 is
measured over the rows both arms count; a stratum (or the pool) where the ON arm leaves no count is undefined and
fails E3 (r3c; E2 fails there too). Bootstrap
bounds: of the 2,000 sorted replicates, the 1,950th (E1 upper) and the 51st (E4 lower); a replicate without OFF
over-counts or without adjudicable lowered counts counts as a failure (ratio ∞, share −∞). The floor of 50: at a
true share of 0.70, 50 rows give a binomial 95 % interval of about 0.56–0.81, so E4 can pass at its floor.
Reported without a verdict: per-stratum tables and E4 shares, rows changed and `mirror_folded` per stratum,
adjudicable and unadjudicable lowered counts and the adjudicable ones whose OFF `res_cover` exceeded the truth cover,
the OFF-arm validity counts, the error on changed rows (OFF and ON), the
near-palindrome covariate (share of identified peptides with a ≥ 7-residue stretch within Hamming distance 2 of its
reverse). A fold can leave both values unchanged (254 folds vs 215 changed rows in the dev chymotrypsin run): E4
reads lowered counts only and the summary's fold count is reported.

### 5.4 Can it fail? (`census-mirror/selftest.py`, dev outputs, 2026-12-16)

31 cases as expected (r3d, on dry run 6 and on dry run 4; r3c had 28; r3e: 31 on dry run 4 with main's
`optins-common/`, 2026-12-18): the untouched dry run scores exactly
as its saved result.json; E2 alone fails for ON `res_cover` above OFF on an unchanged row, ON exact 1 on a lowered
row, another census column changed, an ON `res_cover` emptied, ON tags changed or empty (exit 0), a `mirror_folded`
row with 4 fields, a `mirror_folded` count below the changed rows, ON recon, shortlist and summary missing (exit 0),
an ON summary that is not UTF-8 (r3d), an ON census row short by one field or with an extra field; E2 (at least) for
a census row missing in ON and for an ON census of 0 bytes, of comment lines only, missing (exit 0) or not UTF-8
(r3d); E2 and E3 (at least) when every ON count of a stratum is blanked
(E3 undefined there, no crash); NC1 alone for a `mirror_folded` row in both no-FASTA arms (byte identity holds, so
only the explicit check sees it), for a missing no-FASTA ON census (exit 0) and for a no-FASTA ON summary that is
not UTF-8 (r3d); E1, E2, E4 (at least) for swapped
arms;
INVALID with the expected reason for empty OFF tags, tags that do not join the census, a missing job directory, a
manifest one run short, another run's truth file, development mode beside `FROZEN.sha256`, the preregistered mode
without a freeze, and a copied scorer run with the original's freeze list.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-census-mirror-check".
- **Any fails, or E1/E4 not decidable:** `-census_mirror_check` is removed (owner rule 2026-12-08; a row in
  `data/cli/removed-options.tsv`).
- INVALID executions are rerun from scratch; a reader failure uses the reserve rule (§3).

## 7. Cost and staging

- **Staging:** T and C RAWs are in the mirror (PXD000865, 28 RAWs, 16.8 GB); F: 16 DT_M2105 RAWs (1.3–2.0 GB each,
  25.6 GB) are not in the mirror yet: fetched at freeze step 3, then all 44 staged to dax `/scratch` (42 GB). The PXD037803 truth CSVs, SDRF
  and info.csv are in the mirror since 2026-12-16 (read for the draw).
- **Node time:** 100 jobs at ≈ 10 s each (16 threads, 8 lanes) plus hashing 42 GB: **≈ 5–10 minutes on dax.**

## 8. Freeze checklist, owner answers and the PRIDE rule

Freeze checklist (r3e; steps 1–5 done 2026-12-18 in r3f, the run of step 6 after the tag; none of steps 1–5 runs
FASTag on a held-out run, and none of them reads a truth table before the tag):
1. Owner answers: Q1–Q6 answered 2026-12-17, Q7 answered 2026-12-18 with (a) (below). Amend this file if an
   answer differs from the recommendation. (Done: all seven as recommended.)
2. Without reading a truth table: the Tabb candidate listing (table names of the ten pool groups whose RAW is in the
   mirror) equals the 323 Tabb candidates of `draw.log`, and the two PXD037803 CSVs are the files fetched on
   2026-12-16 (size, modification time). (Checked 2026-12-18, 00:2x CET: listing identical; CSVs unchanged since
   10:09 on 2026-12-16; the Tabb directories unchanged since 2026-12-07. Repeated at the freeze, 02:08 CET: the same;
   chymotrypsin CSV 23,279,935 bytes, trypsin 67,028,901 bytes.)
3. Fetch and stage the 44 RAWs (§4); unpack the newest linux-x64 release on dax `/scratch` and write its version and
   tarball sha256 into §4. (Done 2026-12-18: §4 and §10 r3f.)
4. `make_frozen.sh <binary> <abs path of census-mirror/runs.tsv> census-mirror/FROZEN.sha256` (binary and manifest
   exactly as passed to `run.sh`; `reserves.tsv` and `draw.log` beside the manifest; it hashes the truth tables'
   bytes and parses none); commit; annotated tag `prereg/census-mirror-1` on that commit.
   (Rehearsed on dev data 2026-12-16: 539 files hashed, `freeze verified`, the scorer's own freeze check passed and
   it refused the dev manifest's counts; a changed script stopped the run with "frozen inputs changed". r3e
   rehearsals of the runner's post-freeze draw: §10.) (Done 2026-12-18, 02:41 CET: 600 files hashed; the commit
   that adds `FROZEN.sha256` carries the tag; §10 r3f.)
5. Check that `optins-common/` and `census-mirror/` hold no `__pycache__` (move it aside if they do). Since #376
   (merged from main in r3e) `run_lib.sh` hashes only `optins-common/*.py` and `*.sh` and runs Python as
   `python3 -I -B`, so a `__pycache__` no longer stops a run (r3d's hazard, Q5); the check stays. (Done
   2026-12-18: none, in the repository or in the dax copy.)
6. Run: `run.sh <binary> <abs path of runs.tsv> /scratch/kohlbach/prereg-census-mirror-1/run1 8` on dax. Before any
   job the runner repeats the draw and the truth check (§4; r3d's pre-freeze step 2, moved after the tag in r3e);
   score once; RESULT-census-mirror-check.md.

**Owner answers (2026-12-17, BACKLOG "Owner decisions 2026-12-17 evening": "#374: accept Q1-Q6; freeze now (after
#376's optins-common fixes are in), then run").** Q1 yes (but see Q7). Q2 yes: E4 as redefined in r3, with the bias of
§5.2. Q3 keep E1's bound at 0.75. Q4 yes, run the test. Q5 freeze now, with `optins-common/` as it is at the freeze
commit: #376's version (main f1a34542, merged into this branch in r3e), which carries the shared runner fixes (r3b's
P1 and P4: `python3 -I -B`, only `*.py` and `*.sh` hashed, `--version` after the freeze check, a literal path
comparison, a run without `FROZEN.sha256` refused unless `OPTINS_DRY_RUN=1`); later changes to `optins-common/` do
not reach this protocol. Q6 accept the three sibling development runs.

**Owner answer Q7 (2026-12-18, about 00:40 CET): "(a) Exception, freeze now".** An owner exception to the PRIDE
rule's extension of 2026-12-17, for this protocol only. What it covers, and only that: this protocol's reads of
2026-12-16 of PXD037803's authors' accepted CSVs (chymotrypsin and trypsin) by its scripts: `draw.py heldout`
(truth-scan counts per candidate, for eligibility and the draw), `truthcheck.py runs.tsv` (parsing every truth PSM of
the drawn F runs with its modifications) and the same day's format check of the Ursgal modification positions
(`ursgal_pos.py`, an evidence script outside the repository, named in Q7 as asked). Counts and truth parsing; none of
them read a FASTag result. PXD037803 (DT_M2105) therefore stays held-out for `-census_mirror_check`. Q7 (a) answers
no for PXD000865 as well: its truth tables are D. Tabb's own searches, not the authors' result files, so the
extension's wording does not reach them. The extension otherwise stands: every read still to come happens after the
tag, in the runner (§4), and the exception covers no other read, protocol or PXD. **Not audited:** what the drafting
sessions of 2026-12-08 (r1, r2) read of either project (the session-record audit of 2026-12-16 covered
PREREG-extension and PREREG-recon-loc, not this draft); the exception rests on the reads listed above, not on an audit
of those sessions. Since the exception covers only those past reads, `draw.py`'s docstring line "Reads truth tables
only (allowed before the freeze)" no longer stated the rule; r3f changed that comment to "(after the freeze tag, by
run.sh)" and nothing else in the file (§10 r3f).

**The owner's PRIDE rule (2026-12-16) and its extension (2026-12-17).** 2026-12-16: reading the PRIDE metadata
fields a frozen selection rule reads (description, organism part, instrument, file list) keeps a PXD eligible;
reading its result or search files, or browsing the project by hand (an agent reading its text to develop a rule
counts), spends it. 2026-12-17: pre-freeze reads of authors' result files by committed scripts also spend a PXD; such
reads (eligibility, draw, sizing) move after the freeze tag, their outputs hashed and checked by the runner. What it
means here:
- **Reads still to come move after the tag (r3e).** r3d's freeze step 2, the draw and the truth check repeated before
  the freeze, is now done by `run.sh` after the freeze check and before any job, its outputs compared byte for byte
  with the frozen files and hashed (§4). `make_frozen.sh` hashes the truth tables' bytes, as `optins-common/freeze.py`
  does for the other preregistrations, and parses none. No other step reads a truth table before the tag. The r3e
  development checks read no PXD037803 file and no held-out truth table (§10).
- **Reads already made (2026-12-16), which cannot be moved.** `draw.py heldout` counted the truth scans of all 343
  candidates: D. Tabb's tables of the ten PXD000865 groups and the authors' chymotrypsin and trypsin accepted CSVs of
  PXD037803. `truthcheck.py runs.tsv` parsed every truth PSM of the 44 held-out runs, with the Ursgal modifications.
  Ad-hoc checks read the modification positions of every row of the three PXD037803 CSVs (§3, "positions 1-based").
  And r3 moved the floor of identified rows with a `res_cover` (≥ 200) from per run to per stratum after the drawn
  chymotryptic runs' truth counts were seen (306–370 truth scans, §10). No FASTag output of a drawn or reserve run
  was read. Not audited: what the drafting sessions of 2026-12-08 (r1, r2) read of either project; the session-record
  audit of 2026-12-16 covered PREREG-extension and PREREG-recon-loc, not this draft.
- Under the extension, as the owner applied it the same evening to PREREG-recon-loc (NU PXD068397 and NY PXD009449
  spent by committed-script reads of 2026-12-16), these reads spend **PXD037803** for this protocol. **PXD000865**'s
  tables are D. Tabb's own searches (2026-12-08), not the authors' result files: the extension's wording does not
  reach them; the 2026-12-16 rule's "its result or search files" may. Q1 as asked named FASTag exposure only (§3
  Exposure), so the answer of 2026-12-17 did not weigh these reads. Hence Q7, answered 2026-12-18 with (a), an
  exception for these reads (above).

Owner questions (recommended answer after each; Q1–Q6 as asked in r3d, answered 2026-12-17 above):
- **Q1.** "Accept PXD000865 (sub-projects 0223, 0243, 0270, 0277 R2, 0351, 2520, 00782, 00783, 00794, 00818) and
  PXD037803 (DT_M2105) as held-out for `-census_mirror_check`, given their full exposure (§3): every PXD000865 RAW was
  tagged in the Kuster benchmark without `-fasta`; the drawn 0270 B03 and B07 were examined in the 0270/0299
  investigation (no census with `-fasta`); and this protocol's own development runs include three siblings of
  held-out runs, run with `-fasta`, the census and `-census_mirror_check` in both arms on 2026-12-16: PXD037803
  DT_M2105_423 and DT_M2105_434 (Glu-C; same project, cell line, instrument and series as the 16 drawn F runs) and
  PXD000865 2520_F1_R1_P55506A06_ITRAQ (a 2520 candidate below the floor, same plate as the drawn A04 and A14)?"
  **Recommended: yes**, if Q6 is answered yes. No drawn or reserve run has a census with `-fasta`, the check is inert
  without `-fasta`, and nothing was tuned on the three sibling runs (§3).
- **Q2.** "Accept E4 as redefined in r3 (of the identified rows whose `res_cover` the check lowered and that hold a
  right tag, more than half move closer to the residues the right tags cover, ties counted against; bootstrap lower
  bound > 0.5) in place of r2's 'share of changed rows holding a mis-oriented tag', which scored 0 of 632 on the dev
  dry run because it cannot count a tag whose truth peptide is in the FASTA (§10)?" **Recommended: yes** (dev 0.70,
  lower bound 0.66). Know its bias (§5.2, r3c): the truth cover misses right tags the flank test cannot verify, so it
  can be too low, and a count lowered toward it then looks closer. This makes E4 (and E3) easier to pass. In dev,
  every adjudicable lowered count that stayed at or above the truth cover was closer (374 of 637); E4 mostly measures
  whether the check stops there.
- **Q3.** "Keep E1's bound at 0.75 ('removes at least a quarter of the over-counts') now that the 1.23.2 dry run
  gives 0.69 / 0.71 on development data?" **Recommended: keep 0.75.** It is the claim worth an option; moving it
  toward the dev value would tune the test to pass, and a fail only removes an opt-in that changes no tag.
- **Q4.** "Is 'fewer over-counts at a bounded under-count' worth keeping an option for, now that the app shows
  `res_cover`?" **Recommended: yes, run the test** (≈ 10 minutes of node time; the dev dry run showed a lower
  error, −0.051 in dry run 5, not the +0.018 of 2.1).
- **Q5.** "Freeze now, or in January with the other opt-ins?" **Recommended: freeze as soon as Q1–Q3 are answered,
  with `optins-common/` as it is at the freeze commit.** No runs are shared with the other preregistrations, but code
  is: the frozen bundle includes `optins-common/` (`run_lib.sh`, `common.py`), which the other opt-in
  preregistrations use and the extension agent owns, with changes pending (P1–P4 in the item's report). Freezing now
  freezes `run_lib.sh` as it is, including the hazard that its line 29 hashes `optins-common/*` and stops at a
  `__pycache__` directory (an INVALID run, not a wrong result; freeze checklist step 5 guards it). If the shared fixes
  land before the freeze, this protocol takes them; later ones do not reach it.
- **Q6 (r3d).** "Accept the three sibling development runs (DT_M2105_423, DT_M2105_434, 2520_F1_R1_P55506A06_ITRAQ),
  or replace what they touch?" What changed after their outputs were seen: no threshold, gate, modification state or
  reader; in r3c only text (§2.2, §5.2, Q2) and one character of a `run.sh` error message; in r3d the runner guard,
  the not-UTF-8 rule and three self-test cases, with dry run 6 byte-identical to dry run 5 in `result.json` (§3,
  Exposure). The alternatives: (a) replace the F stratum's project: a fresh label-free project with per-PSM author
  truth in a format the scorer reads, a new draw of 16 runs, and its own dev check of that format (the Ursgal path
  was proven only on DT_M2105); (b) replace the 2520 group: all 46 FTMS-iTRAQ Tabb tables are 2520, so its 6 runs
  could only become more TMT runs, and the protocol would test no iTRAQ label. **Recommended: accept**, because
  nothing was tuned on them and the alternatives cost the F path's only proven truth format or T's iTRAQ runs. If not accepted, (a) and (b) are amendments before the freeze, and the
  dev runs move to projects outside the pool's groups (`run.sh` now refuses such runs unless they are named in
  `CENSUS_MIRROR_DEV_SIBLINGS`, §4).
- **Q7 (r3e, 2026-12-18; answered (a) the same day, above).** "Do this protocol's pre-freeze reads of 2026-12-16 (the
  draw, the truth check and the format checks, above) spend PXD037803, and PXD000865, for `-census_mirror_check`?"
  (a) **No, by an owner exception for this protocol**, recorded here: the owner named both projects on 2026-12-08,
  eight days before the draw read their truth tables; r2 (2026-12-08, on main) said "truth tables may be read before
  the freeze; census outputs may not" and set the 300-scan floor; the reads were counts per run, parse checks and
  modification positions, never a FASTag output; the one rule that moved after them (the per-stratum floor) decides
  whether a stratum can be scored, not whether it passes. Then freeze as ordered, with the reads still to come after
  the tag (r3e). (b) **Yes for PXD037803** (the extension's wording), no for PXD000865 (D. Tabb's tables, not the
  authors'): before the freeze, (b1) drop F (16 T and 12 C held-out, 2 NC each; E1, E3 and E4 over T and C; a change
  of the manifest counts and of the claim's "fresh data"; E1's power rests on T, about 1,000 projected OFF
  over-counts against the floor of 100, §2.2), or (b2) replace F by a project chosen by a committed metadata-only
  search, its truth read and drawn only after the tag; the Ursgal path was proven only on PXD037803, so its format
  check needs another project. (c) **Yes for both**: no held-out data is left; every stratum needs a new project.
  **Recommended: (a)**, because nothing that was read can show how the check acts on a held-out run, and (b) keeps
  the same kind of read for T and C while costing F; it is an exception to the rule as applied to PREREG-recon-loc,
  and it should be recorded as one. If the owner holds to the rule, (b1) is the cheapest way that keeps every
  threshold.

## 9. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-census-mirror-check/` (codex
gpt-6.2-astra, kimi). Both: revise before freezing. Verified and changed:
- **An incomplete experiment could pass; controls and held-out runs shared directories** (codex reproduced a
  one-run PASS): exact manifest counts; `<role>__<run>` directories.
- **Bad joins became FAIL or a measuring-nothing PASS; Tabb tables not bound to the run** (both): bound, joined,
  minimum share of rows with a right tag, INVALID.
- **E3's modification states contradicted the searches** (codex: TMT on S, acetyl): the search's own states;
  Ursgal rows by their `Modifications`; U and unknown modifications unscorable (≤ 5 %).
- **E2 accepted (8, 0) → (7, 1), ON-only columns, a malformed summary row** (codex): checked.
- **Precision only reported; low-precision folds could pass** (both): E4 gate on visible changes (redefined in r3).
- **Promised reported measures missing** (both): added. **Runner** (codex): frozen hashes, INVALID on launcher errors.
- **Facts** (kimi, codex): PXD037803's earlier label-discovery use, the GUI reads `res_cover`, the Kuster exposure
  chronology, the unlabelled 0277 files: corrected. "Most over-counts" became "a substantial share (≤ 0.75)".

Disagreement noted: on E3 leniency kimi calls a common truth-cover inflation conservative, codex shows it can move
the paired difference either way. The search-consistent states above reduce it; the residual is accepted and
stated.

## 10. Changes in r3 (2026-12-16, freeze readiness)

Found by the dev dry run, the self-test and a re-read of r2; each would have made the held-out run unpassable,
unfinishable or wrong:
- **E4 could not pass.** r2 counted a changed row as a correct fold when it held a `fwd` tag right only reversed (or
  a `rev` tag right only forward). A tag right only reversed has its reverse in the truth peptide, hence in the FASTA,
  so FASTag prints `fwd` but treats it as unresolved (folded with or without the check); a `rev` tag right forward
  would match forward. With the peptide in the FASTA the count is ~0 by construction: dev 0 of 632 adjudicable
  changed rows (5 such tags in 31,663 rows, from peptides missing in Swiss-Prot). The canonical case (PXD000001
  scan 5647: AALESTLAA matched forward, mirror-placed) is a tag right in neither orientation, and so is a tag in
  every one of the 625 adjudicable lowered dev rows (`output/w1216-prereg-census-mirror/dry-run-final/`). Redefined as the share
  of lowered counts that move toward the truth cover (§5.2-5.3; Q2).
- **Sparse runs would have been INVALID forever.** r2 required ≥ 200 identified rows with a `res_cover` per run;
  four drawn chymotryptic runs have 306–370 truth scans, and in the LysC dev runs only 5–6 % of truth scans were
  such rows. Now
  per stratum (≥ 200), with the right-tag share per run only from 50 rows.
- **A changed census row set was INVALID**, so an option that changed rows could never fail: now an E2 failure.
- **An empty shortlist was INVALID** (`same_nonempty`); a sparse chymotryptic run can have none (§2.2): identity only.
- **The runner died on a `__pycache__`** (dev dry run 1: `run_lib.sh` hashes `optins-common/*`, and importing
  `common.py`, e.g. by `draw.py`, creates the directory): `score.py`, `draw.py`, `truthcheck.py` write no bytecode.
- **Verdict:** a decidable failure is FAIL even when E1 or E4 is not decidable.
- **Tag strings:** inline `X[Name]` annotations are dropped before folding (FASTag's base sequence); none occur in
  this recipe.
- **Binary** "newest 1.21.x" → the newest release at the freeze; **node time** 1–2 h → minutes (measured).
- **New files:** `draw.py`, `runs.tsv`, `reserves.tsv`, `draw.log`, `runs-dev.tsv`, `truthcheck.py`, `selftest.py`,
  `make_frozen.sh`.

**r3b (2026-12-16): review of r3** (commit c665921a, codex; brief and answer in
`output/w1216-prereg-census-mirror/review-r3/`): "revise before freezing", 4 blockers, 4 major, 1 minor. Verified
and changed:
- **An E2 violation could still be INVALID** (ON `res_cover` emptied → `int('')`) and **an E2-failing run, dropped
  from the paired measures, could push a sparse stratum below its validity floor** (INVALID): validity now comes from
  the OFF arm alone; ON rows without a count are skipped after E2 records them.
- **E4's denominator** dropped ties, so "more than half" was not what it measured: ties now count against (dev 0.745
  → 0.70); E4 reads ON < OFF only (r3 read any change).
- **A broken sparse run could hide in its stratum:** every run's `tags.tsv` must join its census rows with a
  `res_cover` (≥ 90 % both ways; dev 100 %), and runs with ≥ 10 such rows need ≥ 25 % right tags.
- **Freeze enforcement:** the scorer checks its own scripts and the manifest against `FROZEN.sha256` (a copied
  scorer or a run without a freeze is INVALID); `make_frozen.sh` requires `reserves.tsv` and hashes symlinks of the
  release tree too.
- **Acetyl** only on protein N-terminal peptides, never with the label (dev effect nil).
- **Self-test** cases that could pass for the wrong reason rewritten (row choice against OFF, separate summary
  defects, NC row in both arms, swapped arms checks E1, E2, E4, baseline compared with the saved result); 6 cases
  added.
- **Reporting:** no Infinity/NaN in result.json (null); unadjudicable lowered counts reported; the two PXD037803
  reserve groups named by protease.
Not changed, with reason: codex asked that an empty ON output be INVALID like an empty OFF one. An empty OFF output
means the baseline run failed (INVALID); an ON output that FASTag wrote with exit 0 and that differs from a non-empty
OFF one is the option's behaviour, so it fails E2 (an INVALID would let an option that empties its output escape the
test). Crashes are INVALID through the exit code. `run_lib.sh` points (regex path match, `--version` before the hash
check, `*` hashing a `__pycache__`) are proposed to its owner (optins-common) rather than changed here.

**r3c (2026-12-16): independent verification of r3b** (`output/w1216-prereg-census-mirror/REPORT.md`, "Fixes after
review"). Verified and changed:
- **r3b's "an ON arm that misbehaves is never INVALID" did not hold.** A 0-byte, comment-only or missing ON census
  (FASTag exit 0) was INVALID (`common.rows`), so were missing ON recon, shortlist and summary files; a stratum whose
  ON counts were all blank crashed in E3 (division by zero, so INVALID through the exit code); a short ON census row
  crashed the paired loop. Now each is an E2 (NC1) failure and E3 fails for a stratum without ON counts; a job
  without `rc` 0 is INVALID (§5.1). 8 self-test cases added (28 in all, §5.4).
- **The runner started FASTag on any manifest without a freeze**, and only the scorer refused afterwards: `run.sh`
  now refuses before any job (§4).
- **The Tabb modification states were a superset of the search's:** at most one TMT-labelled S and at most 3
  variable modifications per peptide now (§5.2; dev effect nil).
- **The F (Ursgal) path and the iTRAQ command had never run on FASTag output.** Dry run 5 adds two PXD037803 Glu-C
  dev runs (F-dev); the iTRAQ command ran on the only FTMS-iTRAQ run outside the pool and reserves (§2.2). Nothing
  broke: the Ursgal title join holds for every truth scan, its modifications are positioned right, and the iTRAQ
  prefix masses match FASTag's.
- **Stated:** the truth cover's downward bias, which favours E3 and E4 (§5.2, Q2), and the shared `optins-common/`
  code in the frozen bundle (Q5, freeze checklist step 5).

**r3d (2026-12-16): reconciliation with the other opt-in drafts and a second verification of r3c.** Verified and
changed:
- **The exposure statement was false after r3c's own dry run 5** ("no DT_M2105 run was ever read by FASTag"), and
  Q1 did not tell the owner: dry run 5 ran DT_M2105_423 and _434, and the iTRAQ check ran 2520_F1_R1_P55506A06_ITRAQ,
  a candidate of the pool's 2520 group that r3c called "outside the pool". §3 (Exposure), §2.2, Q1 and the new Q6
  now say so, with what changed after their outputs were seen (no threshold, gate, modification state or reader).
- **The runner's development guard checked only `runs.tsv` and `reserves.tsv`**, so it let those siblings run:
  `run.sh` now refuses any run of a project group of the pool (`draw.py groups`) unless `CENSUS_MIRROR_DEV_SIBLINGS`
  names it, and a development run exports `OPTINS_DRY_RUN=1`. The shared runner of PR #376 refuses a run without
  `FROZEN.sha256` unless that variable is set; r3c's comment "run_lib.sh only notes a missing freeze" was true only
  of the old runner. Dry run 6 (§2.2) ran with PR #376's `optins-common/` and again with this branch's: both gave
  dry run 5's `result.json` byte for byte, and its FASTag outputs except the `run.out` logs' paths and run times.
- **An ON output that is not UTF-8 ended INVALID** (the decode error is a `ValueError`): now an E2 (NC1) failure;
  3 self-test cases added (§5.4). Self-test on dax: 31 of 31 as expected on dry run 6 and on dry run 4 (15:44-15:53
  CET); both runners refused the F-dev and the iTRAQ manifests without `CENSUS_MIRROR_DEV_SIBLINGS`
  (`output/w1216-prereg-census-mirror/dry-run-r3d/`).

**r3e (2026-12-18): the owner's answers, #376's shared code, the PRIDE rule.** Merged origin/main (2a192b19, which
holds #376, f1a34542) into this branch without conflicts: the branch never edited `optins-common/`, so #376's version
is taken whole. §8 records the answers of 2026-12-17 (Q1–Q6 as recommended, freeze now) and the PRIDE rule with its
extension; the freeze waits for the new Q7. Changed:
- **Truth reads after the tag** (the extension): `run.sh` repeats the draw and the truth check in a preregistered run,
  after the freeze check and before any job, and is INVALID unless the draw reproduces `runs.tsv`, `reserves.tsv` and
  `draw.log` byte for byte and the truth check exits 0 (§4). r3d's pre-freeze step 2 is gone; a step that reads no
  truth table (file names, sizes and times) takes its place (§8 step 2).
- **`make_frozen.sh`** hashes `draw.log` too (the runner compares with it).
- **The run_lib hazards** (r3b P1, Q5's `__pycache__` at r3d's line 29, PREREG-recon-loc's question 8, `-B` and
  `*.py *.sh`): fixed in #376's `run_lib.sh` (`python3 -I -B`; only `optins-common/*.py` and `*.sh` hashed;
  `--version` after the freeze check; literal path comparison). Nothing to apply here; freeze step 5 stays.
- Not changed: `score.py`, `draw.py`, `truthcheck.py`, `selftest.py`, the manifests and every threshold, gate,
  modification state and reader (byte-identical to r3d, 61f665fc). #376's final `common.py` differs from the one dry
  run 6 ran with (that of 83ae42d3) only in `sd_stem`'s extension list (mzIdentML), which this protocol does not use.

Checks (dax, 2026-12-18 00:16–00:23 CET; development data only, D. Tabb's tables of PXD000865 0268, 0299 and LysC
and of the Pandey runs; no PXD037803 file and no held-out truth table read;
`output/w1216-prereg-census-mirror/dry-run-r3e/`):
- self-test on dry run 4 with the merged scripts: 31 of 31 as expected;
- dry run 7 (dry run 4's manifest, FASTag 1.23.2, merged scripts, `CENSUS_MIRROR_DEV=T=6,C=2,P=2`): 32 jobs,
  `PREREG_DONE`, `DEV_PASS`, `result.json` byte-identical to dry run 4's, the 168 FASTag outputs other than the logs
  byte-identical;
- freeze-path rehearsals of the new runner step (a copy whose `draw.py heldout` draws the development groups without
  F, a stub binary, `make_frozen.sh` 39 files): (A) `freeze verified`, then the draw reproduced all three files and the
  truth check passed, then the stub failed every job (INVALID, as designed); (B) a frozen `runs.tsv` with two rows
  swapped: INVALID "the draw after the freeze does not reproduce the frozen runs.tsv", no job started; (C) `draw.log`
  changed after `make_frozen.sh`: INVALID "frozen inputs changed" (`draw.log: FAILED`) before the binary first ran; a
  copied harness with the original freeze list: "is not the frozen manifest";
- no `__pycache__` in any checked-out or copied `census-mirror/` or `optins-common/`;
- freeze step 2 (no truth read): the Tabb candidate listing equals `draw.log`'s 323 Tabb candidates; the PXD037803
  CSVs are unchanged since their fetch (2026-12-16 10:09).

**r3f (2026-12-18): Q7 answered, the freeze.** The owner answered Q7 on 2026-12-18 (about 00:40 CET): "(a) Exception,
freeze now". Changed:
- §8 records the answer, what the exception covers and what it does not; the status, the owner-decision line, §4's
  binary and the checklist say what was done.
- **`draw.py`: one docstring line**, "(allowed before the freeze)" → "(after the freeze tag, by run.sh)". Why: the
  exception covers only this protocol's reads of 2026-12-16; outside it the extension of 2026-12-17 stands, under which
  a committed script's pre-freeze read of authors' result files spends the PXD, so "allowed before the freeze" stated a
  rule that no longer holds, and since r3e the draw runs after the tag (§4). No code changed; the draw's outputs do not
  read the docstring. (`truthcheck.py`'s docstring still calls it a check "before the freeze", its use until r3d; left
  byte-identical.)
- Not changed: every threshold, gate, modification state and reader; `runs.tsv`, `reserves.tsv`, `draw.log`;
  `score.py`, `truthcheck.py`, `selftest.py`, `run.sh`, `make_frozen.sh` and `optins-common/` (byte-identical to r3e,
  cbbd3986).

Freeze steps 2–5 (dax, 2026-12-18; evidence `output/w1216-prereg-census-mirror/freeze-r3f/`):
- step 2 repeated at 02:08 CET (file names, sizes and times only): the listing equals `draw.log`'s 323 Tabb
  candidates, the two CSVs are unchanged since 2026-12-16 10:09, the Tabb directories since 2026-12-07;
- step 3: the 28 PXD000865 RAWs staged by `pxd stage` (02:11–02:14, 16 GB, 28 copied); the 16 DT_M2105 RAWs fetched
  into the mirror by `pxd get` (02:09–02:36 CET: EMBL-EBI's Globus endpoint timed out on every connect for 10
  minutes, so the Globus task was cancelled and the files came by FTP and HTTPS; `pxd` checked every file against
  PRIDE's MD5 and size) and staged by `pxd stage` (02:36–02:40, 16 copied, MD5 checked at the target); all 44 RAWs of
  the manifest, and only they, are in `/scratch/kohlbach/prereg-census-mirror-1/raw/` (40 GB); FASTag 1.24.1
  unpacked (§4);
- step 4: `make_frozen.sh /scratch/kohlbach/prereg-census-mirror-1/opt/FASTag/FASTag
  /scratch/kohlbach/prereg-census-mirror-1/code/acceptance/1.22/census-mirror/runs.tsv …/census-mirror/FROZEN.sha256`
  (02:40:34–02:41:04 CET): 600 files hashed (the release tree with the binary, 508 files; `runs.tsv`, `reserves.tsv`,
  `draw.log`; the 14 scripts of `census-mirror/` and `optins-common/`; 44 RAWs, 28 Tabb tables, the two PXD037803
  CSVs and the FASTA); `sha256sum -c` passes; `FROZEN.sha256` has sha256
  9c1f593885b3fa34da44e77344ef078b8330980272ad32043fd1065df4e4e961; the dax copy of the scripts is byte-identical to
  the committed ones;
- step 5: no `__pycache__` in `census-mirror/` or `optins-common/`, in the repository or in the dax copy.

A check of the frozen binary on development data (not a checklist step; no PXD037803 file, no held-out truth table):
dry run 8 = dry run 4's manifest (`CENSUS_MIRROR_DEV=T=6,C=2,P=2`) with FASTag 1.24.1 and the r3f scripts, 02:11 CET:
32 jobs, `PREREG_DONE`, `DEV_PASS`, `result.json` byte-identical to dry run 4's (FASTag 1.23.2).
