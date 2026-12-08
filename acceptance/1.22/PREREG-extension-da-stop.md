# PREREG: `-extension_da_stop` on fresh ion-trap data (held-out test of a 1.21 opt-in)

Status: **DRAFT, not frozen** (2026-12-08). No held-out RAW has been fetched and no FASTag run of a held-out project
exists. Frozen when the tag `prereg/extension-da-stop-1` names a commit that holds this file and
`extension-da-stop/` with `runs.tsv` filled (§3) and `SHA256SUMS`; only then are the RAWs fetched. Scored once.
Later changes are dated amendments; an amendment after any held-out output was opened says so.

Owner decision 2026-12-05 (Q23) and 2026-12-08: each 1.21 opt-in gets a preregistered held-out test before
2027-03-01; an option that fails is removed in 1.22.0 (a row in `data/cli/removed-options.tsv`).

## 1. The option and the claim

- **Option (shipped, unchanged).** `-extension_da_stop` (flag since 1.21; `src/FASTagOptions.cpp:87`,
  `src/FASTagger.cpp:1175-1206`). With `-extension > 0`, on MS2 tagged at a Da tolerance (ion trap under the default
  per-analyser tolerance, 0.5 Da), extension stops at a step that more than one (peak, residue mass) fits, or whose
  peak has no complementary ion. ppm MS2 are never touched.
- **Claim under test (keep/remove).** On public ion-trap CID data that FASTag's development never saw, at the
  default tolerance and `-extension 6`, the flag raises the share of author-identified spectra whose best tag agrees
  with the authors' peptide, by a large margin, without raising chance agreement; it does not lower agreement at
  the app presets' `-extension 2` and `3`; it is a no-op where it claims to be one.
- **Not claimed.** That the flag should be the default. Species and the shortlist recipe are measured as
  **default conditions** (§5.3): they decide only whether a later default change may be proposed (owner's call),
  not keep/remove. Known risk: the species index needs k = 7 = 3 + 2 × 2, so a stop at `-extension 2` can empty the
  Species report (1.20.0 GUI gate, `cli.w4.species`: 25 → 0 species rows on `Ecoli_MS2_small.mzML`).

## 2. Development evidence (why these thresholds)

#151 / PR #243 (rule chosen on 12 CPTAC + 8 Pandey dev runs, `output/ext151/`), opt-in by PR #246 (1.20.0), flag in
1.21. Validation with `-extension 6 -max_tags 25` (`output/ext151/RESULT-151.md`, `score151.py`; truth: D. Tabb's
MSFragger 4.4.1 re-search, target q ≤ 0.01):

| set | runs | best tag @1 off → on | any of 5 | chance @1 | best length |
|---|---|---|---|---|---|
| CPTAC PXD001945 (ITMS) | 143 | 5.2 → 52.8 % | 9.6 → 80.9 % | 0.01 → 0.64 % | 8.4 → 3.5 |
| Kuster PXD000865 0247 (ITMS) | 25 | 3.8 → 46.5 % | 7.2 → 75.9 % | 0.01 → 0.84 % | 8.7 → 3.5 |
| Pandey PXD000561 (FTMS, ppm) | 221 | 63.1 % both, byte-identical | | | |

No extension (`-extension 0`) scored 55.1 % on the CPTAC dev runs, ~4 pp above the stop (reported, §5.4). The
"Pandey 65.5 → 81.6 %" of #151 is a dev ppm variant that was never shipped; it is not tested here.

## 3. Held-out data (public; selection fixed before the freeze)

**Excluded** (never eligible): PXD001945, PXD000561, PXD000865 (dev and validation of this option; PXD000865 is
used only as a mechanical control, §4), the GUI gate fixture, every PXD of the lowres prereg (PXD077995, PXD067416,
PXD060978, PXD041787, PXD078555, PXD001819, PXD003531), PXD010783, and every PXD named in `output/`, `work/`, the
repo's acceptance/bench/doc/test trees, README, CHANGELOG, BACKLOG and HANDOFF, plus the /ceph mirror catalog
(the alkdbfree3/psm-v2 rule; the list is regenerated at the freeze by the exclusion script and hashed).

**Studies** (PRIDE v3, ion-trap MS2 stated in the protocol, author PSM tables that map to RAW scans; found
2026-12-08, none in the exclusion list):

| study | PXD | instrument, organism | truth (author) | RAWs | runs drawn |
|---|---|---|---|---|---|
| S1 | PXD071827 | LTQ Orbitrap Velos, CID 0.5 Da; human (teratoma) | MaxQuant `msms.txt` (1 % PSM FDR) | 39 × ~1.25 GB | 8 |
| S2 | PXD059094 | Velos CID; *P. falciparum* in human RBC | MaxQuant `msms.txt` | 6 × ~0.27 GB | 6 |
| S3 | PXD068462 | Velos; *Borrelia burgdorferi* | MaxQuant `msms.txt` (4,712 PSMs) | 10 × ~0.3 GB | 8 |
| S4 | PXD054592 | Orbitrap Elite, 0.5 Da; mouse lung | Scaffold-exported Mascot mzid + MGF | 24 × ~0.9 GB | 8 |
| R | PXD059520, then PXD060631 | Velos CID; rat retina / *Fagus* | mzid + MGF / `msms.txt` | | reserves |

**Eligibility, checked on the author files only, before the freeze** (the result tables may be fetched before the
freeze; no RAW): (a) the MS2 analyser is the ion trap for ≥ 90 % of the run's PSMs (`msms.txt` "Mass analyzer" =
ITMS; for mzid studies the protocol text and the MGF's precursor/fragment precision); (b) ≥ 300 author PSMs in
the run; (c) every PSM maps to a RAW scan number (`msms.txt` "Scan number"; mzid: the MGF `TITLE` or
`spectrumID` must yield the scan for 100 % of the run's results, else the study is replaced by the next reserve).
S3's `msms.txt` labels MS2 "HCD/ITMS": accepted as ion-trap readout if (a) holds.

**Draw.** Per study, the eligible runs sorted by file name, `n` runs at evenly spread positions
round(k·(N−1)/(n−1)), k = 0..n−1. A run that turns out unreadable is replaced by the next eligible run in name order
(recorded). `runs.tsv` (columns of §4) is written by this rule and hashed at the freeze.

**Controls (no staging).** C1: four PXD000865 FTMS label-free HCD runs with Tabb truth, never run with
`-extension_da_stop` (the first four of `psms-2026-12-08/FTMS-labelfree` by name outside the 00644 and 0247 series).

## 4. Pipeline (`extension-da-stop/run.sh`, frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze (expected 1.21.6), installed read-only under
  `/ceph/ibmi/abi/oliver/opt/fastag-<ver>`; its sha256 goes into the freeze record. Same binary for every arm.
- **Arms** (each run, its own directory; `-threads 16 -no_progress`; nothing else set):

| arm | options |
|---|---|
| e6off / e6on | `-extension 6 -max_tags 25` / + `-extension_da_stop` |
| e3off / e3on | `-extension 3 -max_tags 25` / + flag |
| e2off / e2on | `-extension 2 -max_tags 25` / + flag |
| e0 / e0on | `-max_tags 25` (no extension) / + flag (identity check) |
| spoff / spon | `-preset species -species_out species.tsv` / + flag |
| sloff / slon | `-preset db_reduction -recon_fasta <proteome> -shortlist_out shortlist.tsv` / + flag |
| C1: p6off / p6on | `-extension 6 -max_tags 25` at the default (ppm) / + flag |
| C1: d6off / d6on | `-uniform_tolerance -fragment_tolerance 0.02 -fragment_tolerance_unit Da -extension 6 -max_tags 25` / + flag |

- **Proteomes** (shortlist and species truth): UniProt reference proteomes of the study organisms (human
  UP000005640, mouse UP000000589, *P. falciparum* 3D7 UP000001450 + human, *B. burgdorferi* UP000001807), fetched
  at the freeze, hashed.
- **Execution.** `run.sh <FASTag> runs.tsv <new work dir>`: refuses an existing directory; every exit other than 0 is STATUS
  `INVALID` (an invalid execution, rerun from scratch, not a gate result); `inputs.sha256` records the binary,
  scripts, `runs.tsv`, every RAW, truth file and proteome; `PREREG_DONE` only after `result.json`.

## 5. Measures and gates (`extension-da-stop/score.py`, standard library)

**Truth.** `msms.txt`: rows of the run, `Reverse` ≠ `+`, one sequence per scan (a scan with two different sequences
is dropped). mzid: rank-1 items with `passThreshold="true"`. Peptide letters only, I = L.
**Unit** (as `output/ext151/score151.py`): every truth scan; the first 25 tag rows of the scan in file order. Best @1
= the first row's tag occurs in the peptide in either direction; any of 5 likewise; chance @1 = the first tag tested
against the peptide of the scan half the run's truth list away. A truth scan without tag rows counts as a miss.
Pooled = summed over runs. The bootstrap resamples runs within each study (2,000, seed 20261208).

### 5.1 Keep/remove gates (all must hold)

| gate | measure | threshold | dev value |
|---|---|---|---|
| G1 primary | best @1, e6on − e6off | pooled ≥ +20 pp, bootstrap 2.5 % ≥ +10 pp, every study ≥ +10 pp | +47.6 / +42.7 pp |
| G2 chance | chance @1 of e6on | pooled ≤ 2 % | 0.64 / 0.84 % |
| G3 any of 5 | any of 5, e6on − e6off | pooled ≥ +20 pp | +71 / +69 pp |
| G4 presets | best @1, e2on − e2off and e3on − e3off | pooled ≥ 0 each | not measured |
| G5 Da on high-res | C1 best @1, d6on − d6off | pooled ≥ −2 pp | not measured |

### 5.2 Integrity (all must hold; a failure fails the option)

- I1: e0 and e0on byte-identical (`tags.tsv`) on every run (no extension, no effect).
- I2: C1 p6off and p6on byte-identical (ppm MS2 untouched).
- I3: per spectrum, the longest tag of e6on ≤ that of e6off (a stop never lengthens).
- I4: each held-out run has ≥ 300 truth scans and ≥ 50 % of them have a tag row in e6off (the join is real).

### 5.3 Default conditions (no keep/remove verdict)

- D1 Species: a call = rank-1 row of `species.tsv` with `qvalue` ≤ 0.01; correct when its `taxid` is in the study's
  taxid list (`runs.tsv`). Holds when spon has ≥ as many runs with a correct call as spoff, and no more wrong calls.
- D2 Shortlist: recall of author proteins with ≥ 2 PSMs (UniProt accession, present in the proteome) in
  `shortlist.tsv`; holds when the median over runs of slon − sloff ≥ −0.05. Shortlist sizes reported.
- Both hold → a default change may be proposed (new negative flag; presets cannot set a flag). Either fails → the
  option stays opt-in; the Species/shortlist carve-out is the owner's decision.

### 5.4 Reported without a verdict

e0 vs e6on (dev: no extension ahead by ~4 pp); best length; agreement at E ≤ 0.01; per-study tables.

## 6. Outcome

- **All of 5.1 and 5.2 pass:** the option stays (opt-in); its help and README say "validated by
  PREREG-extension-da-stop (acceptance/1.22/RESULT-extension-da-stop.md)"; §5.3 goes to the owner.
- **Any fails:** reported as failed; `-extension_da_stop` is removed in 1.22.0. No retuning on these runs; another
  attempt needs a new preregistration on unused data.
- **INVALID** (execution) is rerun from scratch; **not decidable** (fewer than 3 eligible studies at the freeze)
  is reported to the owner before any RAW is fetched.

## 7. Cost and staging

- **Staging** (`/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd get <PXD> --files ...` after the freeze; `--dry-run` first):
  ~11 GB RAW for S1, 1.6 GB S2, 2.4 GB S3, ~7 GB RAW + 8 MGF for S4, plus the author tables (S1 `msms.txt` 1.65 GB).
  ~25 GB in all; check the abi quota (89 % full on 2026-12-08). Author tables first (before the freeze, §3).
- **Node time** (dax, 8 lanes × 16 threads): 30 runs × 12 arms + 4 × 4 control runs. Tag arms take 5-30 s per run
  (dev: 5.5 s wall on Kuster ITMS at 8 threads); species and shortlist arms 1-3 min. ≈ 1 node-hour, ≤ 3 worst case.
- **Before the freeze:** dry run of `run.sh` + `score.py` on development data (4 Kuster 0247 ITMS runs with Tabb
  truth through a `tabb` reader) to prove the scripts; its numbers go to §8, they do not move the thresholds.

## 8. Review and changes

(to be filled after the adversarial review of this draft)
