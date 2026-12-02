# PREREG-silac-v3: held-out test of `-label_format 3` (SILAC from MS1 precursor pairs)

**FROZEN 2026-12-02 (freeze commit on `feat/silac-ms1-pairs`, `acceptance/1.17/silac-v3/`).** Drafted 2026-12-02; approved by the owner the same day with
the decisions in section 8. Written before any held-out data file was fetched and before any held-out FASTag run.
From the freeze commit on nothing below changes; any later change is a listed deviation in the result.

## 0. Freeze record

| Item | Frozen value |
|---|---|
| Source | `feat/silac-ms1-pairs` C++ at **`5cd7a52443dc2612b60f377468acb4568d7d5d5d`** (draft PR #209); the freeze commit adds only `acceptance/1.17/silac-v3/`; any later C++ change voids this preregistration |
| Binary | CI run 46864687603 (build, workflow_dispatch on that commit; the pull_request run did not start), artifact `FASTag-linux-x64-portable`: tarball and `FASTag/FASTag.bin` sha256 recorded in the truth-record commit, before any held-out run (the artifact did not exist yet at the freeze); installed read-only as `/ceph/ibmi/abi/oliver/fastag-bench/fastag/silac-v3-<sha8>/` (`VERSION.txt`) |
| Command | `FASTag -in <run> -out tags.tsv -label_out label.tsv -label_format 3 -threads 16 -no_progress`; everything else at the defaults of that build; `FASTAG_SILAC3_SET`, `FASTAG_SILAC3_DUMP`, `FASTAG_DIGEST_DIR` unset |
| Candidates | `prereg/pride_silac_candidates.tsv` (PRIDE `search/projects?keyword=SILAC`, newest first, 600 projects, retrieved 2026-12-02) and the PRIDE JSON in `prereg/listing/` (search pages, per-project `files/all`; 17 MB, kept on Ceph `/ceph/ibmi/abi/oliver/fastag-bench/silac-heldout-v3/listing/`, sha256 per file in `prereg/listing-sha256.txt`); made by `candidates.py`, `screen_v3.py` |
| Run list | `manifest-silac-heldout-v3.tsv` (sha256 in the freeze commit): 109 runs (139.3 GB) and 69 search files (43.6 GB) of 19 PXDs, made by `screen_v3.py` (sha256 in the freeze commit) from metadata only |
| Runner | `run_heldout_v3.sh` (sha256 in the freeze commit): the frozen binary once per run, niced, 16 threads, 6 runs at a time, on kim (claimed) |
| Fetch | `fetch_v3.py`: HTTPS from the PRIDE FTP locations; size checked, PRIDE MD5 checked where PRIDE lists one (it lists none for most files), sha256 recorded in `fetch-log.tsv` |
| Scorer | `score_silac_v3.py` (sha256 in the freeze commit), checked before the freeze on development outputs only (`dev_check/`) |
| Truth | the rule of section 3.3, implemented by `truth_silac_v3.py`, written after the search files are fetched and **before any held-out FASTag run**; its sha256 and the truth table's are committed ("truth record") before the run |

## 1. What is tested

Branch `feat/silac-ms1-pairs` adds `-label_format 3` (doc/DESIGN-digest.md, "Label report format 3"): after the
format-2 rows (unchanged), sections `ms1pair` and `silac3`. Per MS2 precursor (charge ≥ 2) the MS1 scans of its
±18 s window are searched for a co-eluting isotope envelope of the same shape one label mass away (Lys4 4.025107,
Arg6 6.020129, Lys8 8.014199, Arg10 10.008269 Da; one labelled residue; either direction; ±10 ppm; ±0.03
V·s/cm² 1/K0 on timsTOF), with isotope-tail, peak-shape and cross-talk rules, against decoy shifts one isotope
spacing (1.00335 Da) away. Call per label (`ms1pair <L>.call`): `present` with ≥ 20 pairs, pairs ≥ 2 × decoys
(at least one decoy counted), (pairs − decoys)/features ≥ 0.005 and no failed y1 check (basis `ms1_pairs`; the
heavy-form MS2 must show the heavy y1 where ≥ 10 show one of the two), or, for a heavy-only run, an unaliased label
(not Arg10) whose format-2 tag-end share is ≥ 0.8 with Wilson lower bound ≥ 0.5 and no failed y1 check (basis
`tag_ends`); `not_assessable` below 200 features (`few_features`), without MS1 (`no_ms1`), or for Arg6 next to a
present Arg10 or with a measured shift nearer heavy proline (`pro_conversion`); else `not_detected`. The tag-end
check (`ends_check`) is reported only. Run call: `silac3 silac` = the present labels, or `none`.

Questions: on public SILAC and label-free runs from Orbitrap and timsTOF instruments that FASTag has never seen,
(a) does format 3 find the labels that are there, (b) without calling labels that are not there, (c) and does it
call more labelled runs correctly than the 1.16 `label_call` without more false SILAC calls on label-free runs?
Every constant was set on development data (section 7; in-sample, not evidence here).

## 2. Frozen software and settings

| What | Value |
|---|---|
| Source, binary, command | section 0 |
| Data | shipped `share/FASTag/digest` of that build |
| Baseline (CFG-v1) | the `label_call` rows of the same `label.tsv` (the 1.16 report byte for byte; label_format_cli_test); no second run |
| Input | Thermo `.raw` and Bruker `.d.zip` read directly by the frozen binary |

Thread count does not change any report (the MS1 pass sorts its queries totally). A task that fails or does not
finish is a run with no call (a miss where an endpoint needs a call, not a false call; listed).

## 3. Held-out set

### 3.1 Strata and quotas

Instrument class from the PRIDE instrument list and the run format: **Orbitrap** (`.raw`; Q Exactive family,
Exploris, Orbitrap Fusion/Lumos/Eclipse/Ascend; any MS2 analyzer, the call reads MS1) and **timsTOF** (`.d.zip`;
timsTOF instruments). Out: Astral-only, DIA-only projects, labels other than the four (listed, not scored).

Design per run (from truth, 3.3): light-only, heavy-only (every label used ≥ 0.8), single-label, mixed (two or
more labels present, light present); flag arg-only (an Arg label without a Lys label).

Quotas: Orbitrap 10 SILAC PXDs + 3 label-free; timsTOF every eligible SILAC PXD in the listing + 3 label-free;
≤ 6 runs per PXD. **timsTOF: fewer than 10 eligible SILAC PXDs (owner decision 2026-12-02: strict truth rule kept)
makes the timsTOF class inconclusive**; the screen found 3 (PXD057266, PXD037501, PXD033811), so timsTOF is
**inconclusive by this rule before any data is fetched**. Its runs are still fetched, run and scored descriptively
(secondary), and they enter the pooled numbers, which are reported but cannot decide (section 5).

### 3.2 Candidates, exclusions and the frozen list

`screen_v3.py` (rules in its header, applied to PRIDE metadata only): SILAC PXDs newest first from the candidate
listing; per class by run format with an instrument of the class; the text names SILAC; not DIA-only; runs =
RAW-category files of the format, no DIA token, ≤ 4 GB; a per-run search deposit (SEARCH-category file or a
search-named file); Orbitrap until 10 PXDs, timsTOF all. Label-free: newest first from the PRIDE keyword listings
"Orbitrap" and "timsTOF", instruments of the class only, no label or DIA word in title/description/protocols/
quantification methods, ≥ 6 runs; 3 per class. Runs per PXD: name-sorted eligible files at indices
round(i(n−1)/5), i = 0..5.

**Excluded:** the 22 PXDs of the v2 test; PXD067551 and PXD045734 (development); every PXD in the FASTag data mirror
`/ceph/ibmi/abi/data/PXD` (593: bench, development and earlier held-out data; `prereg/mirror_pxds.txt`); the
reserved PXD042192, PXD051488, PXD082747; the v2 freeze drop-outs PXD046777, PXD070104, PXD050961, PXD047397,
PXD057350, PXD066866, PXD059885. PXD046238 (used as development data for format 3, section 7) is a v2 PXD.

**Frozen list** (`manifest-silac-heldout-v3.tsv`; runs; eligible runs; search files):

| Class | Group | PXD | Runs | Instrument |
|---|---|---|---|---|
| orbitrap | silac | PXD087571 | 6 of 240 | Orbitrap Ascend |
| orbitrap | silac | PXD086824 | 6 of 192 | Q Exactive |
| orbitrap | silac | PXD082712 | 6 of 36 | Orbitrap Exploris 480 |
| orbitrap | silac | PXD082146 | 1 of 1 | Q Exactive HF |
| orbitrap | silac | PXD079777 | 6 of 8 | Orbitrap Exploris 480 |
| orbitrap | silac | PXD079310 | 6 of 136 | Q Exactive |
| orbitrap | silac | PXD079319 | 6 of 200 | Q Exactive |
| orbitrap | silac | PXD078938 | 6 of 48 | Orbitrap Eclipse |
| orbitrap | silac | PXD077924 | 6 of 60 | Q Exactive |
| orbitrap | silac | PXD077889 | 6 of 212 | Q Exactive |
| orbitrap | label-free | PXD088101, PXD088142, PXD087980 | 6 each | Exploris 240, Exploris 240, Q Exactive |
| timstof | silac | PXD057266, PXD037501, PXD033811 | 6 each | timsTOF HT, timsTOF fleX, timsTOF Pro |
| timstof | label-free | PXD086659, PXD086072, PXD085661 | 6 each | timsTOF, timsTOF Pro 2, timsTOF Pro 2 |

Screen decisions for every candidate looked at: `prereg/screen-v3.tsv`. A candidate is replaced only by the next
eligible one in the listing, before the freeze; after the freeze nothing is replaced.

### 3.3 Truth per run (before any FASTag run, by a script committed with the truth record)

As PREREG-silac-v2 section 3.3, unchanged: per run r and label L, tier T1 (search-based): h_L = identifications
carrying L, e_L = identifications whose peptide C-terminus is L's residue, share_L = h_L / e_L; **present** when h_L
≥ 20 and share_L ≥ 0.05; **absent** when the search included L and (h_L ≤ 2 or share_L ≤ 0.005), or the search
could not see L but the protocol rules it out; otherwise **ambiguous** (excluded from the per-label endpoints,
listed). A run without a row in its project's search is `no_search` (every label ambiguous, listed). Tier T2
(design-based) for the label-free projects (light-only). Identifications: MaxQuant evidence rows identified by
MS/MS, FragPipe psm/peptide tables, Proteome Discoverer PSM exports (txt or msf), pepXML top hits with
PeptideProphet ≥ 0.95, mzIdentML rank-1 passing items, as in `truth_silac_v2.py`, which `truth_silac_v3.py`
extends only by readers and file maps for the new deposits.

## 4. Endpoints

Units: label-run pairs (r, L) with truth present or absent, and runs. A pair is called present when
`ms1pair <L>.call` is `present` (either basis); `not_assessable` and failed tasks are not present.

Primary (Orbitrap class; timsTOF and pooled reported, section 3.1):

- **E1 recall:** truth-present pairs called present (not-assessable counts as a miss). PASS (class): ≥ 0.70;
  (pooled and `orbitrap@pooled`): ≥ 0.80 with Wilson 95% lower bound ≥ 0.70.
- **E2 false labels:** truth-absent pairs called present. PASS (class): ≤ 0.08; (pooled and `orbitrap@pooled`):
  ≤ 0.05 with Wilson 95% upper bound ≤ 0.10. Light-only runs contribute four pairs each.
- **E3 against the 1.16 call (runs):** labelled runs: v3 correct when `silac3 silac` names at least one
  truth-present label and no truth-absent label; v1 correct when `label_call silac` is `weak` or `strong`. PASS:
  v3 correct ≥ v1 correct + 0.20 (paired), and on light-only runs the v3 false-SILAC rate ≤ v1's + 0.02.

A class is conclusive with ≥ 10 SILAC PXDs in the frozen list, ≥ 15 truth-present pairs and ≥ 15 light-only runs.

Secondary (decide nothing alone): per label and class recall and false-present rate; per stratum; `y1_check`,
`ends_check` and `pro_conversion` outcomes on present and absent pairs; `heavy_fraction` against share_L
(Spearman) and `shift_median` against the label mass; per-PXD results and E1/E2 leaving one PXD out; runtime and
memory; the whole timsTOF class.

## 5. Decision rule (fixed now)

- timsTOF is inconclusive (section 3.1): no change for it, whatever its numbers; the pooled verdict is
  inconclusive as well.
- Orbitrap passes E1, E2 and E3 at the pooled thresholds (`orbitrap@pooled`): the format-3 SILAC call may replace
  the SILAC part of `label_call` **for Orbitrap runs only** (a default change), **proposed to the owner**; isobaric
  part unchanged; no threshold chosen from held-out results.
- E2 fails (Orbitrap class or `orbitrap@pooled`): format 3 stays experimental and opt-in; false-present cases listed.
- E1 or E3 fails with E2 passing: format 3 stays opt-in (a reporting aid); no default changes.
- Orbitrap with fewer than 15 truth-present pairs or 15 light-only runs: inconclusive; no change.
- A label never truth-present in ≥ 10 pairs of the class gets no claim; documentation says so.

## 6. Steps (in order)

1. Freeze commit (`acceptance/1.17/silac-v3/`: this file, screen, listing, manifest, fetch, runner, scorer, dev
   check, sha256s; the binary installed and its sha256s in `VERSION.txt`).
2. Fetch runs and search files (HTTPS), record sizes and sha256 (`fetch-log.tsv`).
3. Truth script on the search files only; commit truth table and sha256s (truth record).
4. Run once (`run_heldout_v3.sh`); score once (`score_silac_v3.py`); RESULT-silac-v3.md with every endpoint,
   PASS/FAIL/INCONCLUSIVE and the per-run table. No stop at intermediate gates except where this text says so.

## 7. Development evidence (in-sample; does not enter the decision)

Branch builds on kim, 2026-12-02 (log `output/wave-2026-12-02/silac3/LOG.md`, tables `dev/`).

- PXD067551 (timsTOF Pro 2, 24 runs): 6/6 Lys8+Arg10 mixes `Lys8+Arg10`, 3/3 Lys8-only `Lys8`, 12/12 unlabelled
  `none` (pair/decoy ratios ≤ 1.68); Arg10-only (fully heavy) 1/3 `Arg10`, 2/3 `none`.
- PXD045734 (Q Exactive, label-free lens, 177 runs): 177/177 `none`; the y1 check removes 22 Arg10 calls from a
  chemical +10.008 Da variant on R-ending peptides.
- Orbitrap SILAC development check (owner's decision 1): PXD046238 LM05805, the first run in name order of the v2
  truth table with class Orbitrap, tier T1, design mixed and Arg10 present (a pulsed triplex; truth Arg6 0.05,
  Lys8 0.29, Arg10 0.48; this PXD was spent by the v2 test and is development data now). With the first constants
  only Lys8 was called; Arg10 had a pair/decoy ratio of 2.5 (heavy fraction 0.90), rate 0.0067 on 88,014 features,
  and true Arg6/Arg10 pairs failed the tag-end check (0.43-0.45) while passing the y1 check. Changes: decoy ratio
  3 → 2, rate 0.01 → 0.005, tag-end check out of the call. On the 201 runs above one call changes (an Arg10-only
  run, now `Arg10`, correct); LM05805 with the frozen binary: recorded in the truth-record commit (development only).
- **Known limits:** heavy-only runs (no light partner; only unaliased labels via tag ends, never Arg10); Arg6 in
  Arg-labelled cultures (`pro_conversion`); timsTOF MS2 here show no y1, so on timsTOF the call rests on MS1 and the
  decoy ratio alone; one label-free Orbitrap tissue type among the development data; no Lys4 development data.

## 8. Owner decisions (2026-12-02, relayed)

1. Before the freeze, run the y1 rule as development data on one Orbitrap SILAC run of a used v2 PXD, picked by a
   stated rule; adjust rules/constants only if needed and say how the 201 development runs change (section 7).
   Then freeze, run the held-out test and score once, without stopping at intermediate gates unless this text
   says so.
2. timsTOF: keep the strict truth rule; fewer than 10 eligible timsTOF PXDs makes that class inconclusive
   (section 3.1).
