# PREREG-silac-v4: held-out test of `-label_format 4` (format 3 + charge inference + Arg6 vs heavy proline)

**APPROVED by the owner 2026-12-02 with the two changes of section 8; FROZEN 2026-12-02 by the freeze commit
(`acceptance/1.17/silac-v4/` on `feat/silac-v4`, FREEZE-SHA256.txt).**
Written before any held-out data file was fetched and before any held-out FASTag run. From the freeze commit on any
change is a listed deviation in the result. Structure, truth rule,
endpoints and decision rule are those of PREREG-silac-v3 (`acceptance/1.17/silac-v3/` in main); what differs is
named.

## 0. Freeze record (filled at the freeze)

| Item | Frozen value |
|---|---|
| Source | `feat/silac-v4` at **2a29d9c9cdd92f1da1d0499704da5daa9d9a0219** (draft PR #218; includes main d729fc53); the freeze commit adds only `acceptance/1.17/silac-v4/`; any later C++ change voids this preregistration |
| Binary | CI run **46948063949** (build, PR #218, on 2a29d9c9; linux-x64 build and tests, linux-arm64, gui, gui-windows, tauri-driver, gui-cli-consistency green; **macos-arm64 cancelled for want of a runner**, so the run reads "failure"), artifact `FASTag-linux-x64-portable`: tarball sha256 **8827b33fd84f9b498ed1e49b76c40d4ec75061841f9c18735e225b0a80af3f16**, `FASTag/FASTag.bin` sha256 **16c4d1dc370f7443284f49a96531e78deef20a97de40161669937838333941e1**; installed read-only on spock as `/scratch/kohlbach/fastag/silac-v4-2a29d9c9/` (`VERSION.txt`; node scratch, Ceph is full); `--version` "FASTag 1.17.0 (OpenMS 3.7.0-pre-HEAD-2026-11-02)" |
| Command | `FASTag -in <run> -out tags.tsv -label_out label.tsv -label_format 4 -threads 16 -no_progress`; everything else at the defaults of that build; `FASTAG_SILAC3_SET`, `FASTAG_SILAC3_DUMP`, `FASTAG_DIGEST_DIR` unset |
| Candidates | the v3 candidate listing (`prereg/pride_silac_candidates.tsv`, PRIDE `search/projects?keyword=SILAC`, newest first, 600 projects, retrieved 2026-12-02) and its PRIDE JSON (`prereg/listing/`, sha256 per file), `screen_v4.py` = `screen_v3.py` with the 19 v3 PXDs excluded |
| Run list | `manifest-silac-heldout-v4.tsv` (sha256 at the freeze), from metadata only |
| Fetch, runner | `fetch_v4.py` (= v3's corrected `fetch_v3_d2.py`: PRIDE checksums are SHA-1), `run_heldout_v4.sh` (= `run_heldout_v3.sh` with `-label_format 4`), on spock (claimed; kim is offline), data and outputs on spock scratch `/scratch/kohlbach/silac-heldout-v4/` |
| Scorer | `score_silac_v4.py` = `score_silac_v3.py` reading the run section `silac4`; checked before the freeze on development outputs only (`dev_check/`: dev-v4c on the v3 set, Orbitrap E1 66/66, E2 0/114, E3 24/24 vs 8/24, light-only 0/22; timsTOF 0/96) |
| Truth | `truth_silac_v3.py`, extended only by readers and file maps for the new deposits after their search files are fetched, **before any held-out run**; sha256s in the truth record |

## 1. What is tested

Branch `feat/silac-v4` adds `-label_format 4`: the format-3 report (`-label_format 3` of #209, unchanged) with
(a) **charge inference**: a precursor without a stated charge is looked up at 2..5; the candidate kept has its first
two isotope peaks, nothing at half spacing, and a +1 isotope 0.3–3 × the averagine ratio at that charge; of those the
largest +1 isotope; and (b) **Arg6 against heavy proline made from Arg10** (13C5 15N1, +6.0138 Da, 0.0063 Da from
Arg6): an Arg6-window pair is counted apart (`Arg6.pro6`, decoys alike) when its measured mass difference is nearer
6.0138 than 6.0201 Da, when its lighter form is itself the heavy form of an Arg10 pair, or when its heavy form's MS2
shows the R+10 y1 and not the R+6 one; format 3's "Arg6 next to Arg10 is not assessable" rule is off, its median
guard stays (Arg6 is `not_assessable pro_conversion` when the median measured shift of all Arg6-window pairs, heavy
proline included, is nearer 6.0138 than 6.0201 Da; owner's decision 1). Run call:
section `silac4`. Every other rule and constant is format 3's (PREREG-silac-v3 section 1).

Questions as in v3: on fresh public SILAC and label-free runs, does format 4 (a) find the labels that are there,
(b) without calling labels that are not there, (c) and call more labelled runs correctly than the 1.16 `label_call`
without more false SILAC calls on label-free runs?

## 2. Frozen software and settings

As PREREG-silac-v3 section 2, with the command of section 0. Baseline (CFG-v1): the `label_call` rows of the same
`label.tsv`. Input: Thermo `.raw` and Bruker `.d.zip` read directly.

## 3. Held-out set

### 3.1 Strata and quotas

As v3: Orbitrap (`.raw`; any Orbitrap MS1 instrument, any MS2 analyzer) and timsTOF (`.d.zip`); Orbitrap 10 SILAC
PXDs + 3 label-free, timsTOF every eligible SILAC PXD + 3 label-free; ≤ 6 runs per PXD. **timsTOF: fewer than 10
eligible SILAC PXDs makes the class inconclusive (owner's rule, unchanged).** The metadata screen run while drafting
(below) finds **no eligible fresh timsTOF SILAC PXD**, so timsTOF is expected to be inconclusive before any data is
fetched; its label-free runs are run and reported (secondary).

### 3.2 Candidates, exclusions and the expected list

Rules: `screen_v3.py` (PREREG-silac-v3 section 3.2), unchanged except the exclusions. **Excluded:** the 22 PXDs of
the v2 test; **the 19 PXDs of the v3 test** (PXD087571, PXD086824, PXD082712, PXD082146, PXD079777, PXD079310,
PXD079319, PXD078938, PXD077924, PXD077889, PXD057266, PXD037501, PXD033811, PXD088101, PXD088142, PXD087980,
PXD086659, PXD086072, PXD085661: development data for format 4); PXD067551, PXD045734, PXD046238 (development); every
PXD in the FASTag data mirror (593); the 1.12/1.13 label held-out draws; the reserved and v2 drop-out PXDs of v3.

**Orbitrap screening rule (owner's decision 2, before the freeze, metadata and file listings only):** an Orbitrap
SILAC PXD counts only with a **readable per-run search file by name** — a file whose name contains evidence or msms
and ends in .txt, or ends in psm.tsv, PSMs.txt, .msf, .pep.xml, .pepXML or .mzid(.gz), or an archive whose name says
txt, combined, MaxQuant/MQ, search, FragPipe or psm; protein-level tables (proteinGroups, *protein*, .xlsx), parameter
files (mqpar, parameters) and DIA reports do not count (`screen_v4.py`, rule in its header). Order: the candidate
listing newest first, until 10 such Orbitrap PXDs are taken. Screened and left out for this rule alone (in listing
order): PXD077447 (mqpar.xml only), PXD076262 (two unnamed zips), PXD075307 (.xlsx), PXD074299 (PEAKS protein/peptide
csv), PXD074293 (proteinGroups .xlsx), PXD072448, PXD070877; every decision is in `prereg/screen-v4.tsv`.

**Frozen list** (`manifest-silac-heldout-v4.tsv`; runs chosen of eligible; instrument; readable search by name):

| Class | Group | PXD | Runs | Instrument | Search deposit |
|---|---|---|---|---|---|
| orbitrap | silac | PXD076071 | 6 of 55 | Orbitrap Fusion Lumos | MaxQuant msms*.txt (4) |
| orbitrap | silac | PXD075274 | 3 of 3 | LTQ Orbitrap Elite | MaxQ_txt.zip |
| orbitrap | silac | PXD074990 | 1 of 1 | Orbitrap Exploris 480 | *_search_results.zip |
| orbitrap | silac | PXD074631 | 6 of 12 | Orbitrap Fusion Lumos | msms.txt, mqpar.xml |
| orbitrap | silac | PXD073558 | 4 of 4 | Orbitrap Exploris 480 | evidence.txt |
| orbitrap | silac | PXD073555 | 6 of 36 | LTQ Orbitrap Elite | txt.zip |
| orbitrap | silac | PXD073468 | 6 of 128 | Orbitrap Fusion Lumos, Ascend, Q Exactive HF | PD PSMs.txt, FragPipe psm.tsv |
| orbitrap | silac | PXD071779 | 6 of 19 | Orbitrap Fusion, LTQ Orbitrap Elite | msms.txt |
| orbitrap | silac | PXD070854 | 6 of 8 | Orbitrap Exploris 480 | *_SEARCH.zip |
| orbitrap | silac | PXD070694 | 6 of 12 | Orbitrap Exploris 480 | PD .msf (8) |
| orbitrap | label-free | PXD087208, PXD086979, PXD086559 | 6 each | Orbitrap Fusion, Q Exactive Plus, Q Exactive HF | – (T2) |
| timstof | label-free | PXD084776, PXD084305, PXD084081 | 6 each | timsTOF HT, timsTOF, timsTOF Pro 2 | – (T2) |

86 runs (118.5 GB), 44 search files (23.3 GB). A readable file name does not guarantee per-run truth (a search may
not name its labels, as four v3 deposits did): such runs are `no_search` (listed, not scored). **If fewer than 15
truth-present Orbitrap pairs or 15 light-only Orbitrap runs result, Orbitrap is inconclusive by the v3 rule**; no PXD
is added after the freeze. Runs of a deposit that FASTag refuses (raw DIA) are task failures (a miss where an endpoint
needs a call; listed).

### 3.3 Truth per run

PREREG-silac-v3 section 3.3, unchanged (T1 search-based: present h_L ≥ 20 and share ≥ 0.05; absent h_L ≤ 2 or share ≤
0.005 or the search could not see L; else ambiguous; T2 for label-free projects; a run absent from its search is
`no_search`; Lys6-only projects are `other_label`, listed, not scored). Readers for new deposit formats (MaxQuant
msms.txt, PEAKS exports) are added before any run and named in the truth record.

## 4. Endpoints

PREREG-silac-v3 section 4, unchanged, with v3's call replaced by format 4's (`ms1pair <L>.call`, run section `silac4`):
E1 recall (class ≥ 0.70; pooled thresholds ≥ 0.80 with Wilson low ≥ 0.70), E2 false-present (class ≤ 0.08; pooled
thresholds ≤ 0.05 with Wilson high ≤ 0.10), E3 against the 1.16 call (labelled runs v4 − v1 ≥ +0.20; light-only false
SILAC v4 − v1 ≤ +0.02). Class conclusive with ≥ 10 SILAC PXDs listed, ≥ 15 truth-present pairs, ≥ 15 light-only runs.

Secondary (decide nothing): per label and class; `charge_inferred` per run and the calls on runs whose precursors carry
no charge; `Arg6.pro6` against Arg6 pairs and the Arg6 calls on Arg-labelled runs (triplex, Arg10-only); y1 and
tag-end checks; per-PXD results and E1/E2 leaving one PXD out; runtime; the timsTOF label-free runs.

## 5. Decision rule (fixed now)

- timsTOF inconclusive (section 3.1): no change for it; pooled inconclusive as well.
- Orbitrap passes E1, E2 and E3 at the pooled thresholds: format 4 may replace format 3 as the experimental MS1-pair
  format and its SILAC call may replace the SILAC part of `label_call` **for Orbitrap runs only** (a default change),
  **proposed to the owner**; no threshold chosen from held-out results.
- E2 fails: format 4 stays experimental and opt-in; false-present cases listed.
- E1 or E3 fails with E2 passing: format 4 stays opt-in (a reporting aid); no default change.
- Orbitrap with fewer than 15 truth-present pairs or 15 light-only runs: inconclusive; no change.

## 6. Steps (in order)

1. Owner approves this text.
2. Freeze commit (`acceptance/1.17/silac-v4/`: this file, screen, listing sha256s, manifest, fetch, runner, scorer
   and its development check, sha256s); frozen binary from CI of the C++ commit, installed read-only, sha256s recorded
   before any run.
3. Fetch runs and search files to node scratch (HTTPS; size and SHA-1 checks; sha256 recorded).
4. Truth script on the search files only; commit truth table and sha256s (truth record).
5. Run once; score once; RESULT-silac-v4.md with every endpoint, PASS/FAIL/INCONCLUSIVE and the per-run table. No stop
   at intermediate gates except where this text says so.

## 7. Development evidence (in-sample; does not enter the decision)

Branch builds on spock, 2026-12-02 (log `output/wave-2026-12-02/silac4/LOG.md`). Development data: the used-up v3
held-out set (109 runs, 19 PXDs, its truth table), PXD067551 (24), PXD045734 (177 lens runs).

- v3 set, Orbitrap (format 4, dev-v4b): recall **66/66** (format 3: 45/66: the 12 Lys8/Arg10 pairs of PXD087571, whose
  MS2 precursors carry no charge, are found through charge inference — 40–43k inferred features per run; the 9 Arg6
  pairs of the triplex runs are assessable with heavy-proline pairs set apart), false-present **0/114**, labelled runs
  correct 24/24 vs 8/24 for the 1.16 call, light-only false SILAC 0/22.
- v3 set, timsTOF light-only: 0/96 false-present (the first format-4 build, dev-v4a, made 12 false Arg10 calls on 12
  label-free timsTOF runs: on raw timsTOF frames a wrongly inferred charge 5 let a peptide's own M+2 pass as an Arg10
  partner; fixed by the +1-isotope rule before dev-v4b).
- PXD067551: as format 3 (mixes 6/6, Lys8-only 3/3, unlabelled 12/12 none, Arg10-only 1/3). PXD045734: 177/177 none.
- Median guard (owner's decision 1): on two unscored timsTOF development runs without truth (PXD033811 rxnB, rxnE;
  heavy Lys8/Arg10 cells) the per-pair heavy-proline test leaked on timsTOF's mass accuracy and format 4 called Arg6;
  the Arg6-window median there is 6.016 Da (heavy-proline-like), on the triplex truth-present runs 6.0196–6.0200 Da.
  Format 4 keeps format 3's median guard. dev-v4c (the frozen code, all 310 development runs): the scored numbers
  are unchanged from dev-v4b (v3 set: Orbitrap 66/66, 0/114, labelled runs 24/24, light-only 0/22; timsTOF 0/96;
  PXD067551 as before; lens 177/177 none); three unscored runs changed: PXD033811 rxnB and rxnE Arg6 → none
  (`pro_conversion`), and one unscored PXD079310 run Arg6+Lys8+Arg10 → Lys8+Arg10.
- **Known limits:** heavy-only runs (no light partner); a Lys6 (13C6 lysine) label has Arg6's mass shift and is called
  Arg6 (PXD057266, development: 6/6 runs called Arg6; Lys6 is outside the tested labels); timsTOF MS2 here show no y1;
  the measured-shift test for heavy proline is near chance on timsTOF (mass accuracy), so there Arg6 relies on the
  other two tests; no Lys4 single-label and no pulse-chase timsTOF data among the development runs.

## 8. Owner decisions (2026-12-02, relayed)

1. Median guard: apply — keep format 3's median-shift guard in format 4, drop only "Arg6 next to Arg10"; re-run every
   development run and confirm the scored numbers unchanged; log the rxnB/rxnE outcome.
2. Orbitrap: screen further before the freeze (metadata and file listings only, no FASTag run on candidates) until
   10 Orbitrap SILAC PXDs with a readable per-run search file are listed, label-free controls as drafted; record the
   screening rule and order (section 3.2).
3. Prereg approved with these two changes; timsTOF inconclusive up front (section 3.1); Lys6 outside the tested labels
   (section 7, `other_label`).
