# PREREG-silac-v6 (DRAFT, not frozen): held-out test of the SILAC v6 candidate (`FASTAG_LABEL_FORMAT=5`)

**Status: draft for the owner (2026-12-16). Not frozen, not tagged, no held-out candidate listed or fetched.** Section
0 is filled at a freeze, which needs the owner's OK. Until then anything here may change; after it, any change is a
listed deviation in the result. Structure, endpoints, thresholds and decision rule are those of PREREG-silac-v5
(`acceptance/1.19/silac-v5/`, which took them from v4 and v3); what differs is named in sections 1, 3 and 7.

## 0. Freeze record (filled at the freeze)

| Item | Frozen value |
|---|---|
| Source | `feat/silac-v6` at C++ commit `<sha>`; the freeze commit adds only `acceptance/1.24/silac-v6/` and is tagged `prereg/silac-v6`; any later C++ change before the result voids this preregistration |
| Binary | CI run `<id>` on `<sha>`, artifact `FASTag-linux-x64-portable` (tarball and `FASTag.bin` sha256), installed read-only on dax; `--version`; smoke test on a development run equal to the development build |
| Command | `FASTAG_LABEL_FORMAT=5 FASTag -in <run> -out tags.tsv -label_out label.tsv -threads 16 -no_progress`; everything else at the defaults of that build; `FASTAG_SILAC3_SET`, `FASTAG_SILAC3_DUMP`, `FASTAG_SILAC4_FEATURES`, `FASTAG_DIGEST_DIR` unset |
| Candidates | PRIDE `search/projects?keyword=SILAC`, newest first, 1000 projects, retrieved at the freeze; the PRIDE JSON the screen reads (sha256 per file) |
| Screen | `screen_v6.py` = v5's `screen_v5.py` with the exclusions of section 3.2 |
| Run list | `manifest-silac-heldout-v6.tsv` (sha256 at the freeze), from metadata only |
| Fetch | private pxd root on dax scratch (v5 deviation D1 made the rule): `pxd get` of the named files (PRIDE MD5 and size checked); sha256 per file in `fetch-log.tsv` |
| Runner | `run_heldout_v6.sh` (= v5's with the command above), on dax, 6 runs x 16 threads, niced |
| Scorer | `score_silac_v6.py` = `score_silac_v5.py` reading the run section `silac5`; development check in `dev_check/` |
| Truth | `truth_silac_v6.py` = `truth_silac_v5.py` plus rule v6-c (section 3.3) with its label patterns (`design_labels()`); readers for new deposit formats added before any held-out run |

## 1. What is tested

Format 5 = format 4 as tested in v5 (charge inference; Arg6 against heavy proline; the MS1 check of the heavy-only
call), with two changes made from the v5 result on development data only (doc/DESIGN-digest.md, "Label report
format 5"):

- **(a)** the y1 check reads high-resolution MS2 only (an ion-trap MS2 does not vote), and an MS2 of the heavy form
  that shows both the light and the heavy y1 confirms. In v5 all nine recall misses were true pairs that the y1 check
  stopped.
- **(b)** an MS1-pair call needs the pairs' median measured shift within 2 mDa of the label's exact mass. In v5 a
  blank run's Lys4 call sat at the decoy-ratio threshold with a median 3.8 mDa off.

Every other rule and constant is v5's. Without the variable every output is byte-identical to main (section 7).

Questions as in v3-v5: on fresh public SILAC and label-free runs, does format 5 (a) find the labels that are there,
(b) without calling labels that are not there, (c) and call more labelled runs correctly than the 1.16 `label_call`
without more false SILAC calls on light-only runs?

## 2. Frozen software and settings

As PREREG-silac-v5 section 2, with the command of section 0. Baseline (CFG-v1): the `label_call` rows of the same
`label.tsv`. Input: Thermo `.raw` and Bruker `.d.zip` read directly.

## 3. Held-out set

### 3.1 Strata and quotas

As v5: Orbitrap (`.raw`; any Orbitrap MS1 instrument, any MS2 analyzer) and timsTOF (`.d.zip`). Orbitrap: **10
SILAC PXDs** (<= 6 runs each) and **label-free PXDs for about 120 light-only runs**; timsTOF: every eligible SILAC
PXD and 3 label-free PXDs (fewer than 10 SILAC PXDs: inconclusive by the owner's rule).

**Label-free Orbitrap: 30 PXDs x 4 runs (v5: 20 x 6).** E3 light-only allows format 5 at most +0.02 false SILAC calls
per light-only run more than the 1.16 call: with about 130 light-only runs, two. If format 5's true rate is 0.5 % it
passes with probability 0.97 (binomial, 130 runs, <= 2 calls); at 1 % 0.86; at 2 % 0.52; at 3 % 0.25. False calls
cluster by project (v5: four of five in one PXD), so more projects with fewer runs each measure the rate across
labs and instruments better for the same runs. Open point for the owner (Q, REPORT): 30 x 4 or v5's 20 x 6.

**E1 power.** At the pooled thresholds (>= 0.80 and Wilson low >= 0.70), 45 truth-present pairs need >= 38 called:
probability 0.92 at a true recall of 0.90, 0.64 at 0.85. v5 had 44 present pairs from 10 SILAC PXDs; the quota stays.

### 3.2 Candidates, exclusions and the list

Rules: `screen_v5.py` (PREREG-silac-v5 section 3.2: owner's Orbitrap rule of a readable per-run search file by name;
<= 6 runs per SILAC PXD), unchanged except the exclusions:

1. **Excluded in addition:** the 34 PXDs of the v5 test (its frozen `manifest-silac-heldout-v5.tsv`);
   every PXD in the group's PRIDE mirror at the freeze; every PXD whose runs other FASTag studies used at the freeze
   (run lists, staging and truth tables); every PXD read during the v6 development (section 7: only the v3, v4 and v5
   sets, already excluded). Still excluded: v2 (22), v3 (19), v4 (16), PXD067551, PXD045734, PXD046238, PXD061306
   and the reserved lists of v4 and v5.
2. **Label-free Orbitrap:** 30 PXDs x 4 runs (section 3.1), newest first from the PRIDE "Orbitrap" keyword listing,
   v5's eligibility rules.
3. **Recorded, not used for selection:** the MS2 analyzer each SILAC project's metadata names (Orbitrap or ion trap),
   for the secondary analysis of change (a).

As in v5, a readable file name does not guarantee per-run truth: runs without one are `no_search` (listed, not
scored). If fewer than 15 truth-present Orbitrap pairs or 15 light-only Orbitrap runs result, Orbitrap is
inconclusive; no PXD is added after the freeze. Runs FASTag refuses are task failures (a miss where an endpoint
needs a call; on a light-only run no SILAC call; listed).

### 3.3 Truth per run

PREREG-silac-v5 section 3.3 (T1 search-based: present h_L >= 20 and share >= 0.05; absent h_L <= 2 or share <= 0.005
or the search could not see L; else ambiguous; T2 label-free: every label absent; `no_search`, `other_label`; v5-a
combined modifications; v5-b a search that names no label), with one change:

- **v6-c, a search that sees only part of the design:** in a T1 run, a label the run's search could not see is
  `unseen` (not scored, as ambiguous) **when the project's PRIDE metadata names it**: title, project description,
  sample and data processing protocols and identified PTM names, read from the frozen screen listing, matched by the
  frozen patterns of `design_labels()` (e.g. "Lys8", "K8", "13C6 15N2 lysine", "8.0142"). A label the metadata does
  not name stays absent, which keeps the cross-label absent pairs (Arg6 in an Arg10 design). The design is recomputed:
  a run with an `unseen` label is not light-only. Made from the v5 result: PXD066402's protocol names a medium
  (Lys4/Arg6) and a heavy (Lys8/Arg10) medium; its search looked for Lys4/Arg6 only, so v5 scored its four Lys8+Arg10
  calls as false (4 of the 5 false SILAC calls).
- Reported alongside (secondary; decide nothing): the endpoints under the v5 rule (no v6-c) and under v6-c-strict
  (every label a search could not see `unseen`, named or not).

The metadata is read only through the frozen listing (as the screen reads it); no result file of a held-out run is
opened before the truth record is committed.

## 4. Endpoints

PREREG-silac-v5 section 4, unchanged, on format 5's call (`ms1pair <L>.call`, run section `silac5`): E1 recall (class
>= 0.70; pooled thresholds >= 0.80 with Wilson low >= 0.70), E2 false-present (class <= 0.08; pooled thresholds
<= 0.05 with Wilson high <= 0.10), E3 against the 1.16 call (labelled runs v6 - v1 >= +0.20; light-only false SILAC
v6 - v1 <= +0.02). Class conclusive with >= 10 SILAC PXDs listed, >= 15 truth-present pairs, >= 15 light-only runs.
The Orbitrap class is also judged at the pooled thresholds ("orbitrap@pooled").

Secondary (decide nothing): per label and class; `y1_check`, `y1_both`, `y1_low_res` and `shift_check` per pair
against truth; the calls (a) and (b) changed against format 4's rules on the same runs (the format-5 report holds the
counts); runs with ion-trap MS2; every light-only run with a SILAC call; per PXD; the timsTOF runs.

## 5. Decision rule (v5's)

- timsTOF inconclusive: no change for it; pooled inconclusive as well.
- Orbitrap passes E1, E2 and E3 at the pooled thresholds: format 5 may become an experimental, opt-in option
  (`-label_format 5` or a successor) and its SILAC call may replace the SILAC part of `label_call` **for Orbitrap
  runs only** (a default change), **proposed to the owner**; no threshold chosen from held-out results.
- E2 fails: format 5 stays a development variable; false-present cases listed.
- E1 or E3 fails with E2 passing: format 5 stays a development variable; no default change.
- Orbitrap inconclusive: no change.

## 6. Steps (in order, after the owner's OK)

1. Freeze commit (`acceptance/1.24/silac-v6/`: this file, screen and candidate scripts, listing sha256s, manifest,
   exclusion lists, fetch, runner, scorer and its development check, truth script, FREEZE-SHA256.txt), tag
   `prereg/silac-v6`; frozen binary from CI, installed read-only on dax, sha256s recorded before any run.
2. Fetch runs and search files (private pxd root on dax scratch); sizes, MD5 (pxd) and sha256 recorded.
3. Truth script on the search files and the frozen listing only; commit truth table and sha256s (truth record) before
   any FASTag run on a held-out file.
4. Run once; score once; RESULT-silac-v6.md with every endpoint, PASS/FAIL/INCONCLUSIVE and the per-run table.
   Nothing is tuned after unblinding.

## 7. Development evidence (in-sample; does not enter the decision)

Development data only: **the used-up v3, v4 and v5 held-out sets** (390 runs; 372 run: the 18 timsTOF label-free runs
v5 could not read were not fetched), refetched on 2026-12-16 into a private pxd root on dax scratch
(`dev/fetch_dev.sh`; the run list `tiers.tsv` is in the project folder with the results). **No new PXD was read** for v6; the fresh pool of section 3 is untouched.
Truth: each set's frozen table brought to the v5 rule (v4 set: v5-b from its `labels seen` column, PXD073468's labels
ambiguous for v5-a, `dev/patch_v4.txt`), then v6-c (`dev/truth_v6.py`, PRIDE metadata of the 34 development SILAC
PXDs in `dev/pride_meta/`). Builds on dax against OpenMS efc03828; the frozen v5 binary for format 4. Runner
`dev/eval_all.sh` (`dev/run_v6.sh`), scorer `dev/score_silac_v6.py` via `dev/eval_v6.py`; results in the project
folder `output/w1216-silac-next/` (REPORT.md, `dev-eval/`).

- The frozen v5 binary reproduces the v5 held-out Orbitrap result exactly on the refetched runs (E1 35/44, E2 10/527,
  E3 17/19 vs 3/19 and 5/124 vs 0/124).
- Orbitrap, the three sets together (v5 rule; with v6-c in brackets), format 4 -> format 5: E1 125/134 -> 133/134;
  E2 10/739 -> 9/739 (2/727 -> 1/727); labelled runs correct 53/55 -> 54/55 (1.16 call 12/55); light-only false
  SILAC 5/164 -> 4/164 (1/160 -> 0/160; 1.16 call 0). By the v5 endpoints: E1 and E2 pass at the pooled thresholds;
  E3 fails under the v5 rule (PXD066402's four Lys8+Arg10 runs) and passes under v6-c.
- v5 set alone: E1 35/44 -> 43/44. (a) recovers all nine v5 misses (seven by not counting ion-trap MS2: PXD068487 x4,
  PXD067012 x2, PXD066402 T11; one by both y1 ions: PXD066753 Seq76083); (b) loses one of them (PXD066763 R01_A
  Lys8, median 8.0101 Da, likely Arg10 pairs read two isotopes low) and removes the blank-run Lys4 false call
  (PXD084070, +3.8 mDa). The remaining false-present pair: PXD067415 OT_15 Lys4 (ratio 2.4, median -0.3 mDa; truth
  share 0.0047, just under the 0.005 absent line).
- v4 set: no scored Orbitrap call changed (E1 24/24, E2 0/98, E3 12/12, 0/18); timsTOF: (b) removes three
  label-free Arg6 calls (PXD084776, -3.1 to -2.8 mDa). v3 set: no scored call changed (Orbitrap E1 66/66, E2 0/114,
  E3 24/24 vs 8/24, 0/22; timsTOF 0/96, 0/24).
- Not scored: format 5 also turns 10 truth-ambiguous labels of SILAC projects from not detected to present (v5 set
  5, v4 set 3, v3 set 2), and 8 Arg6 labels from `not_assessable` (heavy proline next to Arg10) to not detected,
  because their shift check failed (3 of them truth-absent, PXD083695).
- Ablations (`FASTAG_SILAC3_SET`): (a) alone 134/134 with every false call of format 4; (b) alone keeps the nine
  misses. A decoy ratio of 3 on top of format 5 removes the last false-present pair but loses two Orbitrap
  and two timsTOF true pairs; not taken.
- Identity: without the variable, `tags.tsv`, `label.tsv` and the exit code equal a build of main df4d7b47 on 358
  of the 372 development runs, and the other 14 are refused alike (same exit code); `tags.tsv` equal with the variable; with the variable and no `-label_out`, the
  variable is ignored with a warning.
- Known limits: Lys6 (13C6 lysine) has Arg6's mass shift and is called Arg6; ion-trap MS2 runs rest on MS1 pairs
  alone (no y1 vote); the shift check can fail a true label when a second label's pairs, read at the wrong isotope,
  fall in its window (PXD066763 R01_A); timsTOF MS2 show no y1 here (the check says `few`), and timsTOF stays
  inconclusive (4 development SILAC PXDs in all).
