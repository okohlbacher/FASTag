# PREREG: `-extension_da_stop` on fresh ion-trap data (held-out test of a 1.21 opt-in)

Status: **DRAFT r2, not frozen** (2026-12-08; revised after review, §9). No held-out RAW has been fetched and no
FASTag run of a held-out project exists. Frozen when the tag `prereg/extension-da-stop-1` names a commit that holds
this file, `extension-da-stop/` with `runs.tsv` and `FROZEN.sha256` (§8), and `optins-common/`. Was to be frozen together
with PREREG-gap-groups (shared runs, §3), which is withdrawn (option removed in 1.22.0, owner 2026-12-08): this
protocol is frozen on its own. RAWs are fetched only after the freeze. Scored once. Later changes are dated
amendments; an amendment after any held-out output was opened says so.

Owner decision 2026-12-05 (Q23) and 2026-12-08: each 1.21 opt-in gets a preregistered held-out test before
2027-03-01; an option that fails is removed in 1.22.0 (a row in `data/cli/removed-options.tsv`).

## 1. The option and the claim

- **Option (shipped, unchanged).** `-extension_da_stop` (flag since 1.21; `src/FASTagOptions.cpp:87`,
  `src/FASTagger.cpp:1175-1206`). With `-extension > 0`, on MS2 tagged at a Da tolerance (ion trap under the default
  per-analyser tolerance, 0.5 Da), extension stops at a step where more than one residue mass fits among the graph's
  retained edges (the graph keeps the nearest peak per residue, `src/FASTagger.cpp:776-793`), or whose peak has no
  complementary ion. The stopped walk is a prefix of the greedy one; ppm MS2 are never touched (`!p.tol_ppm`).
- **Claim under test (keep/remove).** On public ion-trap CID data that FASTag's development never saw, at the
  default tolerance and `-extension 6`, the flag raises the share of author-identified spectra whose best tag agrees
  with the authors' peptide by a large margin (G1, G3), keeps chance agreement low (G2), is not worse at the app
  presets' `-extension 2` and `3` (G4), and is a no-op where it claims to be one (I1, I2).
- **Not claimed.** That the flag should be the default; behaviour at a Da tolerance on high-resolution MS2 (reported
  only, §5.4). Species and the shortlist recipe are **default conditions** (§5.3): they decide only whether a later
  default change may be proposed (owner's call). Known risk: the species index needs k = 7 = 3 + 2 × 2, so a stop at
  `-extension 2` can empty the Species report (1.20.0 GUI gate `cli.w4.species`: 25 → 0 species rows).

## 2. Development evidence (why these thresholds)

#151 / PR #243 (rule chosen on 12 CPTAC + 8 Pandey dev runs, `output/ext151/`), opt-in by PR #246 (1.20.0), flag in
1.21. Validation with `-extension 6 -max_tags 25` (`output/ext151/RESULT-151.md`, `score151.py`; truth: D. Tabb's
MSFragger 4.4.1 re-search, target q ≤ 0.01):

| set | runs | best tag @1 off → on | any of 5 | chance @1 | best length |
|---|---|---|---|---|---|
| CPTAC PXD001945 (ITMS) | 143 | 5.2 → 52.8 % | 9.6 → 80.9 % | 0.01 → 0.64 % | 8.4 → 3.5 |
| Kuster PXD000865 0247 (ITMS) | 25 | 3.8 → 46.5 % | 7.2 → 75.9 % | 0.01 → 0.84 % | 8.7 → 3.5 |
| Pandey PXD000561 (FTMS, ppm) | 221 | 63.1 % both, byte-identical | | | |

Tagged truth scans rose 84.9 → 87.7 % on CPTAC: the stop can give a scan an E-value-passing tag where greedy
extension gave none, so "the longest tag per spectrum never grows" is not an invariant (reported, §5.4). No
extension scored 55.1 % on the CPTAC dev runs, ~4 pp above the stop (reported). The "Pandey 65.5 → 81.6 %" of #151
is a dev ppm variant that was never shipped and is not tested here.

**Power.** The dev effects (+42.7 and +47.6 pp, pooled; `output/ext151/scores.tsv` has no per-run values) are
about twice G1's pooled margin and four times its per-study margin. Author truth (MaxQuant, Mascot/Scaffold)
replaces the MSFragger re-search, which changes the denominator but not the direction; at ≥ 300 truth scans per run
and 6-8 runs per study, a per-study binomial standard error is < 1 pp, so run-to-run variation (fractions of one
specimen) dominates and the study-stratified bootstrap carries it. The dry run (§8) records the dev bootstrap width.

## 3. Held-out data (public; selection fixed before the freeze)

**Excluded** (never eligible): PXD001945, PXD000561, PXD000865 (dev and validation of this option; PXD000865 serves
only as a mechanical control, §4), the GUI gate fixture `Ecoli_MS2_small.mzML`, the lowres prereg's PXDs (PXD077995,
PXD067416, PXD060978, PXD041787, PXD078555, PXD001819, PXD003531), PXD010783, PXD060724, and every PXD in a FASTag
**run record** (run manifests, run lists, result tables, RESULT/LOG files of runs) under `output/`, `work/` and the
repo, plus the /ceph mirror catalog. Candidate pools, preregistration drafts and review logs are selection records,
not use. `exclusions.py` (freeze checklist) writes the list from a snapshot of those trees taken before this draft
(2026-12-08 00:00 CET) and the freeze hashes it.

**Studies** (PRIDE v3, ion-trap CID MS2 stated in the protocol, author PSM tables mapping to RAW scans; found
2026-12-08, none in a run record):

| study | PXD | instrument, organism | truth (author) | RAWs | runs drawn | genus taxid |
|---|---|---|---|---|---|---|
| S1 | PXD071827 | LTQ Orbitrap Velos, CID 0.5 Da; human (teratoma) | MaxQuant `msms.txt` | 39 × ~1.25 GB | 8 | 9605 |
| S2 | PXD059094 | Velos CID; *P. falciparum* in human RBC | MaxQuant `msms.txt` | 6 × ~0.27 GB | 6 | 5820 (9605 counted wrong) |
| S3 | PXD068462 | Velos; *Borrelia burgdorferi* | MaxQuant `msms.txt` (4,712 PSMs) | 10 × ~0.3 GB | 8 | 64895, 138 |
| S4 | PXD054592 | Orbitrap Elite, 0.5 Da; mouse lung | Scaffold-exported Mascot mzid + MGF | 24 × ~0.9 GB | 8 | 10088 |
| R | PXD059520, then PXD060631 | Velos CID; rat retina / *Fagus* | mzid + MGF / `msms.txt` | | reserves, in this order | |

**Eligibility, on the author files only, before the freeze** (result tables, mqpar and MGFs may be fetched; no
RAW): (a) ≥ 90 % of the run's PSMs ion-trap CID (`msms.txt` "Mass analyzer" = ITMS and "Fragmentation" = CID; mzid
studies: the protocol states ion-trap CID and the MGF fragment m/z carry ≤ 2 decimals); S3 qualifies only if (a)
holds, else it is replaced by the next reserve; (b) ≥ 300 author PSMs in the run; (c) MaxQuant: `mqpar.xml`
`psmFdr` ≤ 0.01; mzid: target/decoy flags present and the threshold the authors applied is recorded; (d) every PSM
maps to a RAW scan (`msms.txt` "Scan number"; mzid `spectrumID` `scan=`, or `index=` through the run's MGF, or the
title), checked by running the frozen truth reader on the author files; a study whose files fail is replaced.

**Draw.** Per study, the eligible runs sorted by file name (byte order), `n = min(planned, eligible)` runs at
positions round(k·(N−1)/(n−1)), k = 0..n−1, distinct by construction (n ≤ N). An unreadable RAW is replaced by the
next eligible, not yet drawn run in name order after it (wrapping), recorded in the RESULT. Fewer than 3 eligible
studies at the freeze: not decidable, reported to the owner before any RAW is fetched.

**Controls (no staging).** C1: the first four PXD000865 FTMS label-free HCD runs by name in
`psms-2026-12-08/FTMS-labelfree` outside the 00644 and 0247 series, never run with the flag (Tabb truth). Every MS2
of a C1 run is checked FTMS in its census before the identity check is read.

## 4. Pipeline (`extension-da-stop/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze (expected 1.21.6), read-only under
  `/ceph/ibmi/abi/oliver/opt/fastag-<ver>`; its sha256 in `FROZEN.sha256`. Same binary for every arm.
- **Arms** (each run, its own directory `<arm>/<role>__<run>`; `-threads 16 -no_progress`; nothing else set):

| arm | options |
|---|---|
| e6off / e6on | `-extension 6 -max_tags 25` (+ `-census_out`: the MS2 list for the join check) / + `-extension_da_stop` |
| e3off / e3on, e2off / e2on | `-extension 3` / `2` `-max_tags 25` / + flag |
| e0 / e0on | `-max_tags 25` (no extension) / + flag |
| spoff / spon | `-preset species -species_out species.tsv` / + flag |
| sloff / slon | `-preset db_reduction -recon_fasta <proteome> -shortlist_out shortlist.tsv` / + flag |
| C1: p6off / p6on | `-extension 6 -max_tags 25` at the default (ppm) / + flag |
| C1: d6off / d6on | `-uniform_tolerance -fragment_tolerance 0.02 -fragment_tolerance_unit Da -extension 6 -max_tags 25` / + flag (reported only) |

- **Proteomes:** UniProt reference proteomes (human UP000005640, mouse UP000000589, *P. falciparum* 3D7 UP000001450
  + human, *B. burgdorferi* UP000001807), fetched before the freeze, hashed. The species index and taxonomy of the
  frozen binary are hashed with it.
- **Execution.** `run.sh <FASTag> runs.tsv <new dir>`: absolute paths; `sha256sum -c FROZEN.sha256` before any job;
  any FASTag exit other than 0, launcher error or scorer error is STATUS `INVALID` (rerun from scratch, not a gate
  result); `PREREG_DONE` only after `result.json`.

## 5. Measures and gates (`extension-da-stop/score.py`, `optins-common/common.py`)

**Truth.** `msms.txt`: rows whose "Raw file" equals the run, `Reverse` ≠ `+` (the table already holds only PSMs at
the search's PSM FDR, checked in §3c); mzid: rank-1 items with `passThreshold="true"`, no decoy evidence. A scan
whose PSMs name two different peptides is dropped. Peptide letters only, I = L. **Join (INVALID otherwise):** ≥ 300
truth scans per run, ≥ 95 % of them MS2 of the run (e6off census). **Unit** (as `output/ext151/score151.py`): every
truth scan; its first 25 tag rows in file order (E-value order). Best @1 = the first row's tag occurs in the
peptide in either direction; any of 5 likewise; chance @1 = the first tag against the peptide of the scan half the
run's sorted truth list away. A truth scan without rows counts as a miss. Pooled = summed over runs. Bootstrap:
runs resampled within each study, 2,000, seed 20261208.

### 5.1 Keep/remove gates (all must hold)

| gate | measure | threshold | dev value |
|---|---|---|---|
| G1 primary | best @1, e6on − e6off | pooled ≥ +20 pp, bootstrap 2.5 % ≥ +10 pp, every study ≥ +10 pp | +47.6 / +42.7 pp |
| G2 chance | chance @1 of e6on | pooled ≤ 2 % ("stays low", not "does not rise") | 0.64 / 0.84 % |
| G3 any of 5 | any of 5, e6on − e6off | pooled ≥ +20 pp | +71 / +69 pp |
| G4 presets | best @1, e2on − e2off and e3on − e3off | pooled ≥ −1 pp and every study ≥ −3 pp, each | not measured (greedy appends wrong residues at both) |

### 5.2 Integrity (all must hold; a failure fails the option)

- I1: e0 and e0on `tags.tsv` byte-identical on every run (no extension, no effect); each with tag rows.
- I2: C1 p6off and p6on byte-identical (ppm MS2 untouched); each with tag rows.

### 5.3 Default conditions (no keep/remove verdict)

- D1 Species: a call = rank-1 row of `species.tsv` with `qvalue` ≤ 0.01; right when its `taxid` is in the study's
  genus-level list. Holds when spon has ≥ as many right calls as spoff, no more wrong calls, and right calls in
  ≥ half the runs.
- D2 Shortlist: author protein groups (the `Proteins` of a PSM) with ≥ 2 PSMs that hold a proteome accession;
  recalled when a member is a kept shortlist row (`kept` = 1). Holds when ≥ 3 runs have such groups and the median
  over runs of slon − sloff ≥ −0.05. Shortlist sizes reported.
- Both hold → a default change may be proposed (a new negative flag; presets cannot set a flag). Either fails → the
  option stays opt-in; a Species/shortlist carve-out is the owner's decision.

### 5.4 Reported without a verdict

e0 vs e6on; best length; agreement at E ≤ 0.01; per-study tables; C1 d6on − d6off (a Da tolerance on HCD, an explicit
override outside the claim; PXD000865 is development data); per-spectrum longest tag on vs off (scans tagged in both
arms with a longer tag under the stop; scans tagged in one arm only).

## 6. Outcome

- **All of 5.1 and 5.2 pass:** the option stays (opt-in); its help and README say "validated by
  PREREG-extension-da-stop (acceptance/1.22/RESULT-extension-da-stop.md)"; §5.3 goes to the owner.
- **Any fails:** reported as failed; `-extension_da_stop` is removed in 1.22.0. No retuning on these runs.
- **INVALID** (execution or join) is rerun from scratch after the cause is fixed and recorded as an amendment.

## 7. Cost and staging

- **Staging** (`/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd get <PXD> --files ...`, `--dry-run` first): author tables,
  mqpar, MGFs and proteomes before the freeze (S1 `msms.txt` 1.65 GB; S4 8 MGFs ~0.8 GB); RAWs after the freeze:
  ~11 GB S1, 1.6 GB S2, 2.4 GB S3, ~7 GB S4. **~25 GB** in all; the abi quota was 89 % full on 2026-12-08.
- **Node time** (dax, 8 lanes × 16 threads): 30 runs × 12 arms + 4 × 4 control runs. Tag arms 5-30 s per run (dev:
  5.5 s wall on Kuster ITMS at 8 threads); species and shortlist arms 1-3 min. **≈ 1 node-hour, ≤ 3 worst case.**

## 8. Freeze checklist (all before the tag)

1. `exclusions.py` and its list (§3); the eligibility record of every candidate run (author files only).
2. `runs.tsv` by the draw; `FROZEN.sha256` (binary, species index, `runs.tsv`, scripts, `optins-common/`, every
   truth file, MGF, proteome; RAW hashes appended after the fetch, before the run, as a dated amendment).
3. **Dry run on development data** with the frozen scripts: 4 Kuster 0247 ITMS runs (Tabb truth) as held-out rows
   and the C1 runs, through `run.sh`; **plus** both production truth readers (`msms`, `mzid`) on the real author files
   of S1-S4 (truth only). Its numbers go to §9; they do not move thresholds.
4. Freeze (PREREG-gap-groups, planned as a joint freeze, is withdrawn: option removed in 1.22.0).

## 9. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-extension-da-stop/` (codex gpt-6.2-astra,
kimi). Both: revise before freezing. Verified and changed:
- **I3 "a stop never lengthens" would fail on genuine improvements** (codex; kimi disagreed): verified, the E-value
  filter runs after extension and the dev tagged share rose 84.9 → 87.7 %. I3 is now reported only.
- **`runs.tsv` was not in the commit** (kimi): `*.tsv` is gitignored; force-added.
- **Bad joins became FAIL** (both): truth bound to its run, a census-based join check, INVALID.
- **mzid reader** (both): `spectrumID` and MGF `index=` mapping, scoped to the run's SpectraData, decoy evidence
  and ambiguous rank-1 items drop the scan, unresolved references are INVALID.
- **D2 read every shortlist row, crashed on `#` comments, used one protein per PSM** (both): kept rows, protein
  groups, ≥ 3 runs, a true median. **D1 compared species taxids with the genus-level report** (both): genus taxids,
  a non-vacuity floor.
- **Vacuous identity checks** (both): non-empty outputs required. **G5 on development data and outside the claim**
  (both): reported only. **G4 "≥ 0" would fail by noise** (both): non-inferiority margins.
- **The blanket exclusion excludes the candidates themselves** (both): run records only, snapshot before this draft.
- **Runner** (both): absolute paths, frozen hashes checked, launcher errors INVALID. **Dry run exercised only the
  `tabb` reader** (kimi): both production readers are now run on the real author files before the freeze.
- **Mechanism wording** (both): "retained edges".

Kept, with reason: G2's 2 % ceiling (the claim is now "stays low"; dev 0.64-0.84 %); author truth instead of a
uniform re-search (independent of FASTag; the gates are paired on/off).
