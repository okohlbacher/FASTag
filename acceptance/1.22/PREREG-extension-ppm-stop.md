# PREREG: `-extension_ppm_stop` on fresh Orbitrap data (held-out test of a new opt-in)

Status: **WITHDRAWN: option removed** (owner decision 2026-12-24: `-extension_ppm_stop` is removed in 1.29.0 without this
test; `data/cli/removed-options.tsv`, CHANGELOG "Removed"). Never frozen, never run on held-out data; kept as the
record. `extension-ppm-stop/run.sh` refuses to start. Earlier status follows.

Earlier status: **DRAFT r1g, not frozen** (2026-12-16; dev dry run and freeze-checklist test §10; r1c the same day: shared
exclusion tool, mzid binding, `P`, §9, and a new owner question on the pool, §11 Q7; r1d: the shared tool's r3d
changes and a date error in §3; r1e: the shared tool's r3e changes and §3's RAW-count rule against the recorded
search lists; r1f: the owner's PRIDE rule of 2026-12-16, §3, §11 Q3 and Q8; r1g, 2026-12-18: the option shipped in
1.25.0, §1, §4, §8, §11 Q2). Not reviewed yet. No
held-out file of any kind has been fetched or opened, and no FASTag run of a held-out project exists. Frozen when the
tag `prereg/extension-ppm-stop-1` names a commit that holds this file, `extension-ppm-stop/` (run.sh, score.py,
`runs.tsv`, `fixed-exclusions.txt`, `planned.tsv`, `controls.tsv`, `exclusions.tsv`, `exclusions-mirror.tsv`,
`exclusions-report.tsv`, `studies.tsv`, `eligibility.tsv`, `drawn.tsv`, `FROZEN.sha256`; `*.tsv` is gitignored, so
each is added with `git add -f`) and `optins-common/` (§8). RAWs are fetched only after the freeze. Scored once. Later changes are dated amendments; an
amendment after any held-out output was opened says so.

Origin: #151 follow-up (BACKLOG Science). The #151 rule was chosen on Da and ppm dev data, but shipped (1.21,
`-extension_da_stop`) for Da MS2 only; at ppm it raised Pandey dev best-tag agreement 65.5 → 81.6 %. Owner
decisions that apply: 2026-12-05/08 (each opt-in gets a preregistered held-out test; a default change needs its own
preregistration, Species and shortlist included), 2026-12-09 (options may be added or removed at any time; a removal
is a row in `data/cli/removed-options.tsv` in the next minor release).

## 1. The option and the claim

- **Option (new, opt-in, default off; branch `prereg/optins-freeze-ready-ext`, #376, shipped in 1.25.0).**
  `-extension_ppm_stop`. With `-extension > 0`, on MS2 tagged at a ppm fragment tolerance (Orbitrap and TOF under
  the default per-analyser tolerance, 20 ppm), extension stops at a step where more than one residue mass fits among
  the graph's retained edges, or whose peak has no complementary ion: the rule of `-extension_da_stop`, gated by the
  MS2's tolerance unit (`extendPath()`: `stop = tol_ppm ? extension_ppm_stop : extension_da_stop`). The stopped
  walk is a prefix of the greedy one. Da MS2 are never touched, and `-extension_da_stop` does not act on ppm MS2
  (ctest `extension_ppm_stop_cli_test`; test 25 of `fastag_test` checks the complement rule and, since r1b, the
  ambiguity rule at ppm). Without the flag every output is byte-identical to main before the change (26 cases, 107
  files, §10); the parameter files (`-write_ini`, and `-params_out`, which the app writes on every run) and
  `--helphelp` differ by the new option's entry only.
- **Claim under test.** On public Orbitrap HCD data that FASTag's development never saw, at the default tolerance and
  `-extension 6`, the flag raises the share of author-identified spectra whose best tag agrees with the authors'
  peptide (P1, primary), keeps chance agreement low (P2), raises any-of-5 agreement (P3), is not worse at the app
  presets' `-extension 2` and `3` (P4), and is a no-op where it claims to be one (I1, I2).
- **Not claimed.** That the flag should be the default: the shortlist recipe, Species and Characterize are
  **default conditions** (§5.3) that only decide whether a default change may be proposed (owner's call). That
  extension beats no extension: in the dev data `-extension 0` agrees slightly more often than the stopped walk
  (83.1 vs 81.6 %), with tags of 3 residues instead of ~4 (reported, §5.4).

## 2. Development evidence (why these thresholds)

#151 dev runs (8 Pandey PXD000561 Orbitrap runs, `output/ext151/`; truth: D. Tabb's MSFragger re-search, q ≤ 0.01),
`-extension 6 -max_tags 25`, the #151 dev build with the rule switched on at ppm:

| arm | best tag @1 | any of 5 | chance @1 | best length |
|---|---|---|---|---|
| greedy (1.23 default) | 65.5 % | 82.4 % | 0.11 % | 8.07 |
| stop at ppm | 81.6 % | 93.3 % | 0.53 % | 4.28 |
| no extension (`-extension 0`) | 83.1 % | | | 3 |

**Dev dry run with the branch build (2026-12-16, §10; 12 runs of 3 development studies, one with the authors' own
MaxQuant `msms.txt`):** P1 +16.9 pp pooled (study-stratified bootstrap 2.5-97.5 %: +15.9 to +18.0 pp), per study
+14.2 to +20.2 pp, per run +10.8 to +22.5 pp; chance @1 0.58 % (greedy 0.15 %); any of 5 +11.7 pp; P4 at
`-extension 2` +7.3 pp, at `-extension 3` +10.5 pp (every study ≥ +6.3 pp).

**Thresholds.** P1 asks for half the dev effect pooled (+8 pp), a bootstrap lower bound of +4 pp and +2 pp in every
study: the smallest dev run gained +10.8 pp, so a study below +2 pp means the rule does not carry over to it. P2's
1 % ceiling is above the dev value (0.5-0.6 %) and equals what tags of 3 residues give (dry run e0: 1.0 %). P3 +5 pp
is less than half the dev gain. P4 is non-inferiority (−1 pp pooled, −3 pp per study), as in PREREG-extension-da-stop.

**Power.** At 6-8 runs per study and ≥ 300 truth scans per run, the bootstrap half-width at 12 runs was ~1 pp; the
dev effect is twice P1's pooled margin. What can fail P1 is a real difference between Orbitrap studies (instrument
generation, acquisition, search), which is the question.

## 3. Held-out data (public; selection fixed before the freeze)

**Pool rule.** PRIDE Archive v3 projects (metadata only: titles, instruments, organisms, protocols, file names and
sizes; `extension-ppm-stop/pride_search.py <dir> 15`, 2026-12-16) with: every instrument an Orbitrap with HCD MS2
(Q Exactive family, Exploris 240/480, Fusion Lumos, Eclipse); one organism among human, mouse, rat, yeast,
*E. coli*, *Arabidopsis*, fly, zebrafish; MaxQuant named in the metadata; no labelling (TMT, iTRAQ, SILAC), PTM
(phospho, glyco, ubiquitin, acetylome), cross-linking, DIA, single-cell or immunopeptidomics term in it; a MaxQuant
`msms.txt` or txt archive in the file list; 6-60 RAW files, ≤ 60 GB. Sorted by publication date, newest first.

**Exclusions** (never eligible; `optins-common/exclusions.py`, its output `exclusions.tsv` hashed), as
PREREG-extension-da-stop §3: (1) `extension-ppm-stop/fixed-exclusions.txt`: the #151 sets (PXD000561, PXD001945,
PXD000865), this draft's dev studies (PXD066863), PREREG-extension-da-stop's S1-S4 and reserves and its fixed list,
and PXD085156 (phosphotyrosine enrichment by file name); (2) any PXD in a FASTag run record; (3) any PXD with a RAW in
the group mirror. The two pools are disjoint by construction (ion trap here is a control only; each fixed list names
the other's studies).

**Studies** (newest first, the first four of the pool after exclusions with distinct instrument models; reserves:
the next two after the fourth by date, in that order. A first search of the 400 newest projects per instrument term
found 26 candidates, 25 of them already used; the search of 1,500 per term found 64 unused. Both searches allowed 4-60
RAWs, not this rule's 6-60 (r1e, below); with 6-60 the counts are 24, 23 and 60):

| study | PXD (published) | instrument, organism | truth (author) | RAWs | runs planned | genus taxid |
|---|---|---|---|---|---|---|
| S1 | PXD064112 (2026-12-11) | Q Exactive HF; human | MaxQuant `txt.zip` | 21, 46.3 GB | 8 | 9605 |
| S2 | PXD076516 (2026-12-10) | Orbitrap Exploris 480; human (HEK interactome) | MaxQuant `msms.txt` | 12, 4.2 GB | 8 | 9605 |
| S3 | PXD076514 (2026-12-10) | Q Exactive; mouse | MaxQuant `msms.txt` | 18, 29.9 GB | 8 | 10088 |
| S4 | PXD064734 (2026-10-21) | Orbitrap Fusion Lumos; mouse liver pull-down | MaxQuant `msms.txt` | 7, 8.7 GB | 8 (n = 7) | 10088 |
| R1, R2 | PXD074273 (Orbitrap Eclipse; human; `msms.txt`), then PXD064460 (Exploris 480; human; `txt.7z`) | | | 8 / 6 | 8 each | 9605 |

Skipped on the way (pool rule or instrument already taken): PXD081865 (Q Exactive, taken by S3), PXD062363 (4 RAWs).
Check of 2026-12-16 (`output/w1216-prereg-extension/selection/`), repeated at 14:08 with the §8 step 3 command in the
freeze-checklist test (18,503 PXDs excluded: 18 fixed, 18,498 in run records, 600 with RAWs in the mirror): the six
are in no run record and have no RAW in the mirror; besides this draft's own files they occur only in PRIDE listings
of the PSM-v2 selection (`work/scratch/wave-1216/psm-v2/a5l-search/listing/`), a selection record. Proteomes: UniProt
UP000005640 (human), UP000000589 (mouse).
**r1c: the shared exclusion tool changed, and with it the pool.** `exclusions.py` (r3c of PREREG-extension-da-stop §3)
now counts draw orders, pools, PRIDE project records and other harnesses' exclusion lists as selection records. Its scan
of 16:18 CET excludes 3,638 PXDs (18 fixed, 3,577 in run records, 600 with RAWs in the mirror); the six still pass. But
the pool above was built with r1b's list: of the 25 first-search candidates it counted as used, 19 are not excluded now
(they were only in the alkylation draw's order, pool and PRIDE records or in the PSM-v2 exclusion list), 18 of them
with 6-60 RAWs, and the widened search skipped every PXD r1b's list excluded without recording it. On the recorded
lists the §3 rule still gives S1-S4: two of the 18 are newer than S4, but PXD074149 is an Exploris 480 like S2 and
PXD076462 a Q Exactive HF like S1; PXD080235 (2026-11-02, Q Exactive HF) has 4 RAWs and fails the 6-60 rule (r1d
named it as ruled out by its instrument only; corrected in r1e). Between S4 (2026-10-21) and R2 PXD064460
(2026-09-06) by date lie two of the 18: PXD074919 (2026-10-15, Q
Exactive HF), newer than R1 PXD074273 (2026-10-07), and PXD074288 (2026-09-21, Q Exactive HF-X), older than R1 (r1c
said both were newer than R1; corrected in r1d). So the reserves by the rule would be PXD074919, then PXD074273;
PXD074288 would come next. The table above is unchanged pending §11 Q7. Records:
`work/scratch/wave-1216/prereg-trio/exclusions-r3c-b-first26-report.tsv`; dates and instruments:
`output/w1216-prereg-extension/selection/pride-candidates-4pages.tsv` and `-15pages.tsv`. The r3d tool (scan
of 16:48 CET, PREREG-extension-da-stop §3) excludes the same 3,638 PXDs; PXD064520 (2026-03-17), the one first-search
candidate excluded only through PSM-v2 records, is now held only by the three A5-L `stage1.tsv` screens (its PRIDE file
listing no longer counts), and is older than both reserves either way.
**r1e: the recorded lists were searched with 4-60 RAWs.** `pride-candidates-4pages.tsv` and `-15pages.tsv` were written
by a copy of `pride_search.py` that kept 4-60 RAWs (`output/w1216-prereg-extension/selection/pride_search.py:74`);
the pool rule above and the committed `extension-ppm-stop/pride_search.py:74` say 6-60. Six listed projects have
fewer than 6: PXD080235 and PXD083032 (4 each) in the first search, PXD062363, PXD066260, PXD058847 (4 each) and
PXD038660 (5) in the second. None is a study or a reserve: S1-S4 have 21, 12, 18 and 7 RAWs, R1 and R2 8 and 6, and
the rule's reserves on the recorded lists, PXD074919 and PXD074273, 24 and 8 (PXD074288, next, 8); the selection does
not change. Q7's pool redo starts from a new search with the committed `pride_search.py` (6-60), not from these lists.
**r1f: the owner's PRIDE rule of 2026-12-16** (PREREG-extension-da-stop §11 Q6, decided): "Reading the fields a frozen
selection rule reads (description, organism part, instrument, file list) keeps a PXD eligible; reading result or
search files, or browsing a project by hand (an agent reading its text to develop a rule counts), spends it." For this
pool: S1-S4, R1, R2 and the rule's reserves PXD074919 and PXD074273 were seen only as rows of `pride_search.py`'s
output (published date, organism, instruments, RAW count and size, MaxQuant file names, title), while the script was
written on 2026-12-16. No description, protocol, result or search file of any of them was printed or read: the session
records of the 2026-12-16 agents were checked, and the PSM-v2 agent's record names none of them. The PSM-v2 listings
that name them are metadata (selection records). So they stay eligible, unless the owner counts rows seen while the
script was being written as reading by hand (§11 Q8). PXD085156 was set aside by hand from a file name
(`Robbins-pY-TXT.zip`), a field the rule reads; it stays in `fixed-exclusions.txt`. Q7's redo, the committed
`pride_search.py` run unchanged, is the frozen metadata rule the owner's rule names. The eligibility step below reads
author tables before the freeze, which under the rule spends the candidates: §11 Q3.

**Eligibility, on the author files only, at the freeze** (`optins-common/eligibility.py --analyzer FTMS
--fragmentation any`, output `eligibility.tsv`, hashed; MaxQuant labels HCD on some Orbitraps as "CID", so the
fragmentation column is not used): (a) ≥ 90 % of the run's PSMs have "Mass analyzer" = FTMS; (b) ≥ 300 truth scans
after the frozen reader's filters; (c) PSM FDR ≤ 0.01 (`parameters.txt` "PSM FDR" or `mqpar.xml` `psmFdr`); (d) every
passing PSM maps to a RAW scan through the frozen reader. A study whose files the reader cannot read, or with fewer
than 3 eligible runs, is replaced by the next reserve.

**Draw** (`optins-common/draw.py` with `planned.tsv`: S1-S4 8 each, R1, R2 reserves of 8 in that order; then
`optins-common/runs_tsv.py` writes `runs.tsv` from `studies.tsv`, `drawn.tsv` and `controls.tsv`): as
PREREG-extension-da-stop §3 (byte order, `n = min(8, N)`, integer rounding, ≥ 3 runs, wrap-around replacement of an
unreadable RAW, recorded). Fewer than 3 usable studies: not decidable,
reported to the owner before any RAW is fetched.

**Controls C2 (development data, fixed in `extension-ppm-stop/controls.tsv`):** the first four PXD000865 0247
ion-trap runs by name, as in the dev dry run (0247_F1_R1_P74830B01, B02, B03, B04; Tabb truth, read from the mirror;
the RAWs are copied from the mirror in §8 step 8). Every MS2 must be ITMS (`-qc_out` of i6off), else INVALID.

## 4. Pipeline (`extension-ppm-stop/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The first FASTag linux-x64 release that ships `-extension_ppm_stop` (1.25.0), installed
  read-only under `/ceph/ibmi/abi/oliver/opt/fastag-<ver>`; every file of the bundle in `FROZEN.sha256`.
- **Arms** (each run in its own directory; `-threads 16 -no_progress`; `*on` adds `-extension_ppm_stop`):

| arm | options |
|---|---|
| e6off / e6on | `-extension 6 -max_tags 25` (+ `-census_out`, `-qc_out`: join check, analyzer rule) |
| e3off / e3on, e2off / e2on | `-extension 3` / `2` `-max_tags 25` |
| e0 / e0on | `-max_tags 25` |
| spoff / spon | `-preset species -species_out species.tsv` |
| sloff / slon | `-preset db_reduction -recon_fasta <proteome> -shortlist_out shortlist.tsv` |
| choff / chon | `-preset characterize -digest_out -label_out -alkylation_out` |
| C2: i6off / i6on | `-extension 6 -max_tags 25` on ion-trap runs (+ `-census_out`, `-qc_out`) |

- **Proteomes:** UniProt reference proteomes of the studies' organisms, fetched before the freeze, hashed.
- **Execution:** as PREREG-extension-da-stop §4 (freeze and RAW hashes checked before the binary first runs,
  literal path checks, INVALID without FROZEN.sha256 unless `OPTINS_DRY_RUN=1` marks a development dry run,
  preflight, INVALID, `PREREG_DONE`).

## 5. Measures and gates (`extension-ppm-stop/score.py`, `optins-common/common.py`)

**Analyzer rule (before any agreement, outcome-blind).** A held-out run with < 90 % FTMS MS2 by `-qc_out` of e6off
is dropped and recorded, never replaced; every study keeps ≥ 3 scored runs and ≥ 3 studies remain, else INVALID.
**Truth, join, unit, bootstrap:** as PREREG-extension-da-stop §5 (`msms.txt` rows of the run, `Reverse` ≠ `+`;
≥ 300 truth scans, ≥ 95 % of them MS2 of the run; first 25 tag rows; I = L; either direction; 2,000 study-stratified
resamples, seed 20261208).

### 5.1 Keep/remove gates (all must hold)

| gate | measure | threshold | dev value (#151 / dry run) |
|---|---|---|---|
| P1 primary | best @1, e6on − e6off | pooled ≥ +8 pp, bootstrap 2.5 % ≥ +4 pp, every study ≥ +2 pp | +16.1 pp; +16.9 pp (14.2-20.2 per study) |
| P2 chance | chance @1 of e6on | pooled ≤ 1 % | 0.53 %; 0.58 % |
| P3 any of 5 | any of 5, e6on − e6off | pooled ≥ +5 pp | +10.9 pp; +11.7 pp |
| P4 presets | best @1, e2on − e2off and e3on − e3off | pooled ≥ −1 pp and every study ≥ −3 pp, each | +7.3 / +10.5 pp |

### 5.2 Integrity (all must hold)

- I1: e0 and e0on `tags.tsv` byte-identical on every run (no extension, no effect); each with tag rows.
- I2: C2 i6off and i6on byte-identical (Da MS2 untouched); each with tag rows; all MS2 ITMS.

### 5.3 Default conditions (no keep/remove verdict)

- S1 shortlist recipe (`-preset db_reduction`, which extends by 6): author protein groups with ≥ 2 PSMs holding a
  proteome accession, recalled when a member is a kept row; median over runs of slon − sloff ≥ −0.02 with ≥ 3 runs.
  Shortlist sizes reported.
- S2 Species: as PREREG-extension-da-stop D1 (first row, q ≤ 0.01, genus taxid; spon ≥ spoff right calls, no more
  wrong calls, right calls in ≥ half the runs).
- S3 Characterize: the digest call (status, protease), the label call (status, label, SILAC) and the alkylation call
  (status, reagent) identical between choff and chon on every run.
- All three hold → a default change may be proposed (a new negative flag; presets cannot set a flag). Any fails → the
  option stays opt-in. Dev dry run: S1 fails (median −0.089; shortlists about half the size), S2 holds (12 of 12 runs
  right in both arms), S3 fails (the alkylation call is lost in 2 of 4 PXD000865 runs).

### 5.4 Reported without a verdict

e0 vs e6on (dry run: 82.0 vs 80.2 %); best length (dry run 7.19 → 4.01); agreement at E ≤ 0.01; per-study tables;
per-spectrum longest tag on vs off; runs dropped by the analyzer rule.

## 6. Outcome

- **All of 5.1 and 5.2 pass:** the option stays (opt-in); its help and README say "validated by
  PREREG-extension-ppm-stop"; §5.3 goes to the owner.
- **Any fails:** reported as failed; the option is removed in the next minor release (owner's OK). No retuning on
  these runs.
- **INVALID** is rerun from scratch after the cause is fixed and recorded as an amendment.

## 7. Cost and staging

Author tables and proteomes at the freeze; RAWs after it (`pxd get`, `--dry-run` first, `pxd stage` to dax
`/scratch`). 8 RAWs per study: ~18 GB (S1), ~3 GB (S2), ~13 GB (S3), ~9 GB (S4), **~43 GB** in all. Node time: the dry run's 176 jobs (12 runs × 14 arms + 4 × 2 controls) took ~1 min of
FASTag and ~3 min of scoring on dax.

## 8. Freeze checklist (in this order; nothing after step 1 without the owner's OK of step 1)

The command lines run as written (tested on a scratch copy with development stand-ins on 2026-12-16, §10). Two
steps are manual and say so: fetching the author files and RAWs (file names differ per study) and writing
`studies.tsv`. `*.tsv` is gitignored, so every TSV is added with `git add -f`. Set these first, on the laptop and in
the dax session alike:

```
L=/path/to/the/laptop/checkout          # absolute; the branch to be frozen is checked out there
G=prereg/optins-freeze-ready-ext        # that branch, pushed
R=/Users/kohlbach/AI/OpenMS/Tools/FASTag
P=/scratch/kohlbach/prereg-extension-ppm-stop   # must be the directory controls.tsv names (below)
V=1.25.0                                # the first release with -extension_ppm_stop (§4, §11 Q2)
I=/ceph/ibmi/abi/oliver/opt/fastag-$V
```

`P` is not free: `extension-ppm-stop/controls.tsv` holds absolute paths under
`/scratch/kohlbach/prereg-extension-ppm-stop` (its `raw` and `proteome` columns), and the commands below put the
control RAWs and the proteomes under `$P`. Keep `P` as set, or rewrite those two columns of `controls.tsv` to the new
`P` before the freeze step (the freeze-checklist test did, §10). With any other `P`, `freeze.py write` stops at the
missing control proteome (rc 2, nothing written). This line, run in `$L/acceptance/1.22`, prints every control row
whose paths are not under `$P`, and nothing when they agree (added in r1c, after the test):
```
awk -F'\t' -v p="$P/" 'NR > 1 && (index($3, p) != 1 || index($7, p) != 1)' extension-ppm-stop/controls.tsv
```

1. Owner: OK of this draft after a review (codex, kimi), and the answer to §11 Q3 (when the author files may be
   read, under the PRIDE rule of 2026-12-16); answers to the other questions of §11.
2. A FASTag release with `-extension_ppm_stop` exists (`V`).
3. Exclusions (laptop). A study with `excluded` = 1 in `exclusions-report.tsv` is left out of `studies.tsv` in step
   5; the draw then takes the next reserve.
   ```
   cd "$L/acceptance/1.22"
   ssh dax python3 -I -B - --dump-mirror /ceph/ibmi/abi/data/PXD/catalog.sqlite < optins-common/exclusions.py > extension-ppm-stop/exclusions-mirror.tsv
   python3 -I -B optins-common/exclusions.py --roots "$L" "$R/output" "$R/work" --fixed extension-ppm-stop/fixed-exclusions.txt --mirror extension-ppm-stop/exclusions-mirror.tsv --out extension-ppm-stop/exclusions.tsv --candidates PXD064112,PXD076516,PXD076514,PXD064734,PXD074273,PXD064460 --report extension-ppm-stop/exclusions-report.tsv
   git add -f extension-ppm-stop/exclusions.tsv extension-ppm-stop/exclusions-mirror.tsv extension-ppm-stop/exclusions-report.tsv
   git commit -m "PREREG-extension-ppm-stop: exclusion scan" && git push origin "$G"
   ```
4. Binary, proteomes and checkout (dax; skip the install when `$I` exists):
   ```
   mkdir -p "$I" && curl -fsSL https://github.com/okohlbacher/FASTag/releases/download/v$V/FASTag-$V-linux-x64.tar.gz | tar -xz -C "$I" && chmod -R a-w "$I"
   mkdir -p $P/proteomes && cd $P/proteomes
   U=https://ftp.uniprot.org/pub/databases/uniprot/current_release/knowledgebase/reference_proteomes
   for x in Eukaryota/UP000005640/UP000005640_9606 Eukaryota/UP000000589/UP000000589_10090; do curl -fsSL $U/$x.fasta.gz | gunzip > ${x##*/}.fasta; done
   cd $P && git clone -q --branch "$G" https://github.com/okohlbacher/FASTag.git FASTag
   ```
5. Author files and eligibility (dax). Manual: `pxd get <PXD> --files <author files> --dry-run`, then without
   `--dry-run` (MaxQuant `msms.txt` or the txt archive, `parameters.txt`/`mqpar.xml`; never a RAW); an archive is
   unpacked to `$P/author/<PXD>/`. Manual: write `extension-ppm-stop/studies.tsv`, one row per study of §3 not
   excluded in step 3 (S1-S4, R1, R2), columns `study truth_kind truth runs raw taxids proteome`: `truth` the absolute
   path of `msms.txt`, `runs` `*`, `raw` `$P/raw/<PXD>/{run}.<ext as in PRIDE's file list>`, `taxids` and `proteome`
   (`$P/proteomes/...`) of §3.
   ```
   cd $P/FASTag/acceptance/1.22
   python3 -I -B optins-common/eligibility.py extension-ppm-stop/studies.tsv extension-ppm-stop/eligibility.tsv --analyzer FTMS --fragmentation any
   python3 -I -B optins-common/draw.py extension-ppm-stop/eligibility.tsv extension-ppm-stop/planned.tsv extension-ppm-stop/drawn.tsv
   python3 -I -B optins-common/runs_tsv.py extension-ppm-stop/studies.tsv extension-ppm-stop/drawn.tsv extension-ppm-stop/controls.tsv extension-ppm-stop/runs.tsv
   ```
   Fewer than 3 usable studies (draw.py's log): stop and report to the owner (§11 Q5).
6. The development dry run again with the release binary and the scripts to be frozen (dax, same directory; the
   development manifest of §10):
   ```
   OPTINS_DRY_RUN=1 extension-ppm-stop/run.sh $I/FASTag/FASTag /scratch/kohlbach/w1216-prereg-extension/runs/b-runs.tsv $P/dry-run 6
   ```
7. Freeze (dax), commit (laptop), tag (owner), check the tagged checkout (dax):
   ```
   python3 -I -B optins-common/freeze.py write extension-ppm-stop extension-ppm-stop/runs.tsv $I/FASTag --out extension-ppm-stop/FROZEN.sha256 --extra extension-ppm-stop/fixed-exclusions.txt extension-ppm-stop/exclusions.tsv extension-ppm-stop/exclusions-mirror.tsv extension-ppm-stop/studies.tsv extension-ppm-stop/eligibility.tsv extension-ppm-stop/planned.tsv extension-ppm-stop/drawn.tsv extension-ppm-stop/controls.tsv
   ```
   ```
   cd "$L/acceptance/1.22"
   for f in studies.tsv eligibility.tsv drawn.tsv runs.tsv FROZEN.sha256; do scp -q dax:$P/FASTag/acceptance/1.22/extension-ppm-stop/$f extension-ppm-stop/; done
   git add -f extension-ppm-stop/studies.tsv extension-ppm-stop/eligibility.tsv extension-ppm-stop/drawn.tsv extension-ppm-stop/runs.tsv extension-ppm-stop/FROZEN.sha256
   git commit -m "PREREG-extension-ppm-stop: freeze" && git push origin "$G"
   ```
   The owner tags `prereg/extension-ppm-stop-1` on that commit and pushes the tag. Then on dax (prints `OK`):
   ```
   cd $P/FASTag && git fetch -q --tags origin && git checkout -q -f prereg/extension-ppm-stop-1 && python3 -I -B acceptance/1.22/optins-common/freeze.py check acceptance/1.22/extension-ppm-stop/FROZEN.sha256
   ```
8. After the tag. Manual: `pxd get` the drawn RAWs of `runs.tsv` and copy them to the `raw` paths it names. Then
   the controls, the RAW hashes (dax), their commit as a dated amendment (laptop) and the run (dax):
   ```
   mkdir -p $P/raw/PXD000865 && for r in $(tail -n +2 $P/FASTag/acceptance/1.22/extension-ppm-stop/controls.tsv | cut -f1); do cp /ceph/ibmi/abi/data/PXD/PXD000865/raw/$r.raw $P/raw/PXD000865/; done
   cd $P/FASTag/acceptance/1.22
   python3 -I -B optins-common/freeze.py raws extension-ppm-stop/runs.tsv --out extension-ppm-stop/FROZEN-RAW.sha256
   ```
   ```
   cd "$L/acceptance/1.22" && scp -q dax:$P/FASTag/acceptance/1.22/extension-ppm-stop/FROZEN-RAW.sha256 extension-ppm-stop/
   git add extension-ppm-stop/FROZEN-RAW.sha256 && git commit -m "PREREG-extension-ppm-stop: RAW hashes (amendment)" && git push origin "$G"
   ```
   ```
   cd $P/FASTag/acceptance/1.22 && extension-ppm-stop/run.sh $I/FASTag/FASTag extension-ppm-stop/runs.tsv $P/run-1 8
   ```
   `STATUS` ends in `PREREG_DONE`; `result.json` and the RESULT go to the owner.

## 9. Reviews

No review of this draft yet. The shared harness (`optins-common/`) carries the r2/r3/r3b fixes of
PREREG-extension-da-stop §9. **r1b (2026-12-16), after an adversarial verification of r1:** §8 holds exact commands
(tested, §10) with `git add -f` for the TSVs and `freeze.py --out` (atomic); C2's runs named as the dry run ran them
(B01-B04; r1 named B01, B09, B17, B25, the da-stop dry run's 0247 runs); test 25 (d) covers the ambiguity rule at
ppm; `-params_out` listed among the outputs that differ by the new option. **r1c (2026-12-16):** the shared
`exclusions.py` and `common.sd_stem` changes of PREREG-extension-da-stop §9 r3c (the pool consequence: §3, §11 Q7);
§8 says that `P` must match `controls.tsv`. **r1d (2026-12-16):** the shared tool's r3d changes (PRIDE file records
as selection records, a longer `sd_stem` extension list with `selftest_sd_stem.py`, `--allow`; PREREG-extension-da-stop
§9 r3d; no exclusion changes); §3's dates of PXD074288 corrected (older than R1, newer only than R2). **r1e
(2026-12-16):** the shared tool's r3e changes (each scanned file counted once, by real path; vendor and peak-list
`sd_stem` extensions; PREREG-extension-da-stop §9 r3e; the same excluded PXDs, and the six studies still pass); §3:
PXD080235 has 4 RAWs and fails the 6-60 rule, the recorded search lists were built with 4-60 RAWs, and Q7's redo
starts from a 6-60 search (S1-S4 and the reserves all have 6-60 RAWs). **r1f (2026-12-16, night):** the owner's PRIDE
rule (§3 r1f): the six studies and the rule's reserves stay eligible (seen as metadata rows only); Q3 now reads against
the rule; new Q8 (rows seen while the selection script was written). No tool, threshold, gate or study changed.
**r1g (2026-12-18):** the option shipped in 1.25.0 (#376), not in 1.24.0 as r1f expected: §1, §4, §8's `V` and §11 Q2
name that release. No tool, threshold, gate or study changed.

## 10. Development dry run (2026-12-16, dax, development data only)

Binary: the branch build (`prereg/optins-freeze-ready-ext`, FASTag 1.23.2 + `-extension_ppm_stop`, built on dax
against the OpenMS develop build of 2026-12-08; the release uses that of 2026-12-14) with the 1.23.2 release's
species index, digest models and .NET; every arm, off and on, ran on this one binary. Runs drawn by `draw.py` from development candidates
(`output/w1216-prereg-extension/dry-run-b/`): PXD000561 (4 of the 8 #151 Pandey dev runs; Tabb truth), PXD000865
FTMS label-free (4 of 667; Tabb truth), PXD066863 (4 of 6 mirrored runs; used up by the SILAC held-out test; truth:
the authors' MaxQuant `msms.txt`, PSM FDR 0.01, the held-out format); C2 as §3. 176 jobs, `PREREG_DONE`, scorer verdict
PASS (development data: no evidential value). Eligibility tool on PXD066863's `msms.txt`: 32 of 32 runs eligible
(3,312-8,074 truth scans, 100 % FTMS); with the ion-trap rule (`--analyzer ITMS --fragmentation CID`) 0 of 32, as
it should be. The `msms` reader needed one fix (a UTF-8 byte-order mark at the start of MaxQuant's tables).

**Default identity (Mac, branch build vs a build of main df4d7b47, after 1.23.2):** 26 cases on four test inputs
(Ecoli_MS2_small, profile_ms2_small, wwa_dda_like, census_edge): the default, `-extension 6` (with and without
`-uniform_tolerance`), `-extension 3 -extension_da_stop`, the characterize reports, the shortlist recipe at the
per-analyser and a ppm tolerance, `-out_spectra`: 107 output files, 0 different. `-write_ini` and `--helphelp`
differ only by the new option, and so does the `-params_out` file (checked again 2026-12-16 on Ecoli_MS2_small: one
added `extension_ppm_stop` item). Full ctest (152
tests, -j6): all passed; again after r1b (test 25 (d) added; with the ambiguity branch switched off at ppm it fails).

**Rerun after r1b** (`OPTINS_DRY_RUN=1`, 14:09): `result.json` byte-identical to the dry run above; again after r1c
(the shared `common.py` changed; 15:39-15:42): byte-identical; again after r1d (`SPECTRA_EXT`; 16:59-17:02): byte-identical.
Not rerun after r1e (no new dax runs: its `/scratch` is 98 % full), although `common.py`'s hash changed: this draft
has no mzid truth (dev: Tabb and `msms.txt`; held-out: MaxQuant only), so `SPECTRA_EXT` cannot change `result.json`,
and `exclusions.py` takes no part in a run.

**Freeze-checklist test (r1b, same day):** every command block of §8, extracted from this file and run unchanged on a
scratch clone, with the stand-ins of PREREG-extension-da-stop §10 and the branch build as `I` (no release ships the flag
yet, so the install line was skipped; `I` was a symbolic link to the dry run's development bundle, so step 4's block was
not run as written, and `controls.tsv` was rewritten to the scratch `P`). Results: step 3 (exclusions) as in §3; step 5:
all 12 runs eligible (3,576-7,069 truth scans per run), all drawn, and `runs.tsv`'s held-out rows equal the dry run's
manifest; step 6 (dry run on `I`): `result.json` byte-identical; step 7: the first write hashed only 2 bundle files,
because the development bundle links its share directories and `freeze.py` skipped links; `freeze.py` now follows them
(same day) and the command wrote 346 hashes; after commit, tag and `git checkout -f` on dax `freeze.py check` printed
`OK`; step 8: 16 RAW hashes, and the frozen run ended `freeze verified`, `PREREG_DONE`, with a `result.json`
byte-identical to the dry run's (14:27-14:31).

## 11. Owner questions (each with a recommendation)

- **Q1. Primary measure: best tag @1 at `-extension 6`, although no extension agrees slightly more often (dev 83.1 vs
  81.6 %)?** The option's purpose is longer correct tags for database search (4 vs 3 residues), not beating
  `-extension 0`. **Recommended: keep P1 as is; e0 vs e6on reported.**
- **Q2. Binary: the flag shipped, opt-in, in 1.25.0 (#376, 2026-12-18).** **Recommended: freeze this draft on 1.25.0;
  PREREG-extension-da-stop may use the same release.**
- **Q3. Read the candidates' author tables for eligibility before the freeze?** Same as PREREG-extension-da-stop Q1.
  **Recommended: yes, only through `eligibility.py`.** **Since 2026-12-16:** under the owner's PRIDE rule, reading
  author result or search files before the freeze spends the candidates. As in PREREG-extension-da-stop Q1: (a) move
  §8 step 5 after the tag, as part of the frozen protocol, or (b) an owner exception for the committed
  `eligibility.py`. **Recommended: (a).** No author file of this pool has been read.
- **Q4. S1 and S3 will probably fail (dry run).** **Recommended: keep them; the option stays opt-in either way; a
  default change would need the shortlist recipe and Characterize carved out, which is the owner's call later.**
- **Q5. Pool thinness:** r1b's list counted 25 of the first 26 candidates as used by other selections (alkylation,
  SILAC, PSM v2); r1c's list, which no longer counts pools, draw orders, PRIDE records and exclusion lists as use,
  excludes 6 of them, one by this draft's fixed list (Q7). (These lists allowed 4-60 RAWs; with §3's 6-60, 23 of the
  first 24, of which r1c's list excludes 5; §3 r1e.) **Recommended: accept the four studies of §3 (or the rule's
  result after Q7); if eligibility removes two, widen the pool rule to mzIdentML studies by amendment before the
  freeze.**
- **Q6. Overlap with other selections in flight:** the six studies occur in PRIDE listings of the PSM-v2 selection (a
  selection record, not a use). **Recommended: the first preregistration frozen keeps a shared study; the other
  replaces it by its next reserve before its own freeze, through a line in its `fixed-exclusions.txt` (run lists of
  the 1.22 preregistrations are selection records, so the scan alone does not catch them).**
- **Q7. Redo the pool with the r1c exclusion list?** (§3, r1c.) The studies were picked newest first from a pool
  that r1b's over-broad list had thinned (25 of the first 26 candidates "used"; 19 of those 25 pass now; with §3's
  6-60 RAWs, 23 of 24 and 18 of those 23). The rule is fixed, so the pool should be the one the frozen list gives.
  **Recommended: before the freeze, rerun the committed `extension-ppm-stop/pride_search.py` (6-60 RAWs, as §3; the
  recorded lists came from a 4-60 copy, §3 r1e; PRIDE metadata only) with the r1c `exclusions.tsv` and apply the §3
  rule as written; on the recorded lists that keeps S1-S4 and makes the reserves PXD074919, then PXD074273.** The
  alternative, keeping the six as selected, departs from the written rule and needs a dated note.
- **Q8 (r1f). Do metadata rows seen while the selection script was written spend a PXD?** The owner's rule of
  2026-12-16 keeps a PXD eligible when only the fields a frozen selection rule reads were read, and spends it when an
  agent reads its text to develop a rule. This pool's projects were seen as rows of `pride_search.py`'s output (title,
  date, organism, instruments, RAW count and size, MaxQuant file names) before the script was final; no description,
  protocol or author file was read (§3 r1f). Options: (a) eligible: the rows hold only fields the rule reads, and Q7
  reruns the committed script unchanged before the freeze; (b) spent: every PXD in the recorded lists
  (`pride-candidates-4pages.tsv`, `-15pages.tsv`) is excluded, and the pool comes from a later run of the frozen script.
  **Recommended: (a).** The same answer decides PREREG-extension-da-stop Q8's 117 screening rows of 2026-12-08.
