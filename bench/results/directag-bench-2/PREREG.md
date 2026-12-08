# PREREG: directag-bench-2, FASTag against DirecTag on a panel of public runs, 1 to 128 threads

Status: **revised after review** (2026-12-08; codex gpt-6.2-astra and kimi, `output/directag2-review/`; §11). Frozen
when the tag `prereg/directag-bench-2` names the commit that holds this file, `runs.tsv`, `stage2.sh`, `bench2.sh`
and `summarize.py`; `SHA256SUMS` lists them. No input of `runs.tsv` has been timed by either tool for this benchmark.
Later changes are dated amendments in §12; an amendment made after any timing of this benchmark has been read says so.

## 1. Question and the claim it decides

The website and README say: "92× faster and 146× less memory than DirecTag on one 3-million-spectrum timsTOF run
(PXD047793, 24.7 GB), both at 128 threads on the same node" (PR #329, #330). That is one run, one derived input, one
thread count. Owner decision 2026-12-08: measure 10 to 12 public runs across instrument classes and sizes, both
tools, 1 to 128 threads, and only then propose a general wording. This benchmark answers, **for this panel of runs**:

1. How much less wall time and peak memory does FASTag need than DirecTag, per instrument class, size and thread
   count, at DirecTag's settings, on identical input files?
2. Which of the panel's inputs can DirecTag not read?

**Scope.** The result is descriptive of a hand-picked panel (§4) on one node. It supports a statement about "these
N public runs"; it does not estimate typical performance over all instruments, and the wording says so. It does not
measure accuracy (accuracy-1.21.3, doc/BENCHMARK-DirecTag.md) or end-to-end workflows (conversion is not timed).

## 2. Tools (frozen)

- **FASTag 1.21.6**: release asset `FASTag-1.21.6-linux-x64.tar.gz`, sha256 checked against the GitHub release
  digest when it is unpacked on dax; `bench2.sh` then pins `FASTag.bin` by its sha256 (`FT_SHA256`). If v1.21.6 is
  not published when staging is done, a first session runs the head of `main` built on dax (`FT_LABEL =
  fastag-main-<sha>`), and a second session with the 1.21.6 release re-runs **both tools** under the same protocol;
  the headline comes from the 1.21.6 session alone, and both sessions are published.
- **DirecTag 1.4.21142** (primary): `/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag`, sha256
  `1bdc5c63bed8fed386ea0605284e976efff96340f0a603d0242fb22840e59f04`, the bioconda
  `bumbershoot:3_0_21142_0e4f4a4` binary of every earlier record (site-why-1.14.0 to 1.21.3). Rank-sum cache of
  site-why-1.21.3, sha256 `b0f257711f15ca3c73564f38e690258b14a2c355597ed610a36cc60672e2d7da` (required; never
  regenerated).
- **DirecTag 1.4 built from ProteoWizard 5211b18** (secondary, arm B2):
  `/ceph/ibmi/abi/oliver/fastag-directag-scaling-20261111/bin/directag-5211b18`, sha256
  `48f78f051e077b69c7f59baf1085bea445669ed32db4c335182d919b9ceb4669` (the commit of Bumbershoot 3_0_24337; build
  record in that folder's `environment/README.txt`; algorithm sources unchanged). Its rank-sum cache is written once
  before any timing (§6.2) and its digest recorded.
- Converters (staging only, untimed): OpenMS FileConverter 3.7.0-pre 70cebcd (`openms-develop-70cebcd144-vendor`,
  sha256 `248f45f3…`, the build that wrote the PXD mirror's mzML; checked); AlphaTims 1.1.1
  (`jpr-bench/envs/alphatims`; version and `pip freeze` recorded); `fastag-bench mgf-filter` (bench/fastag-bench in this
  repository: drops MGF blocks whose PEPMASS is nan or whose CHARGE is 0; the installed module's sha256 recorded).

`bench2.sh` checks every binary and the 1.4.21142 cache against these digests before the first run and aborts on a
mismatch.

## 3. Node

dax: 2× AMD EPYC 9654 (96 cores, 2 threads per core, 2 NUMA nodes), 384 logical CPUs, 2.3 TB RAM, node-local NVMe
(`/scratch`). Claimed for this benchmark with the session lease tool for the whole measurement; no other benchmark of
this project runs on it meanwhile. dax is a shared login node: other users' load is gated and recorded (§6.6), not
prevented.

## 4. Runs (`runs.tsv`) and inputs (`stage2.sh`)

Twelve public runs, chosen by hand before any timing: three Orbitrap HCD (O1–O3), three ion-trap CID (I1–I3), three
timsTOF ddaPASEF (T1–T3), two Q-TOF (Q1 Agilent 6550, Q2 SCIEX ZenoTOF 7600; both small, the only Q-TOF deposits in
the mirror), one Orbitrap Astral (A1). Rules: data-dependent acquisition (isolation width ≤ 2 m/z in the first MS2;
ddaPASEF = Frames with MsMsType 8 in `analysis.tdf`); MS2 centroided (Thermo: every MS2 in the first 30 MB of the
mzML is `centroid spectrum`); public on ProteomeXchange; in the IBMI PXD mirror; for Thermo, a mirror conversion
exists. Within those rules the runs were picked for spread of instrument model and size, and O1 is a run with prior
timings (§10). The candidate frame was the 1,105 conversions of the mirror catalog (`catalog.sqlite`, table
`conversions`) plus its timsTOF and Q-TOF deposits; the header probe of 78 candidates is kept with the result. This is
a convenience panel; the size tiers in `runs.tsv` are descriptive, the analysis uses tiers by MGF blocks (§7.7).

**One input file per run, read by both tools: an MGF.** Readability pilot (2026-12-08, untimed, on `data`; §10):
DirecTag 1.4.21142 refuses the mirror's FileConverter mzML (`[SAXParser::unescapeXML] Invalid escape sequence`,
PXD001945 and PXD045390) and the msconvert 3.0.26175 ZenoTOF mzML (`Invalid cvParam accession "1003293"`); it is
known to refuse timsTOF mzML with an ion-mobility array and Astral mzML (site-why-1.15.0, doc/BENCHMARK-DirecTag.md);
the 5211b18 build also refuses the FileConverter mzML. Both builds read the MGF of every pilot input. So every run
is tagged by both tools from the same MGF, written once before timing:

| route | runs | how |
|---|---|---|
| `fc-mgf` | O1–O3, I1–I3, A1 | FileConverter `-in <mzML> -out <id>.mgf -out_type mgf` from the mzML in `runs.tsv` (O1: the deposited mzML; others: the mirror's FileConverter conversion of the deposited RAW) |
| `alphatims-mgf` | T1–T3 | the deposited `.d` (zip or 7z; exactly one `.d` with `analysis.tdf`) → `alphatims export mgf --centroiding_window 5 --keep_n_most_abundant_peaks -1` → `mgf-filter` (exported and kept block counts recorded) |
| `deposited-mgf` | Q1, Q2 | the deposited MGF as is (Q2: FileConverter refused the msconvert 3.0.26175 mzML of this run, a spectrum exceeding its 10,000-peak MGF limit, found in staging before freezing) |

Every output is written to a `.part` path, checked (BEGIN/END IONS counts equal and > 0), then renamed; an
interrupted run is redone, never resumed. Source files are hashed. The staged set must equal the set `runs.tsv`
implies (12 MGFs, 7 mzMLs for arm B1), is copied to dax `/scratch/kohlbach/directag-bench-2/in` with `rsync
--delete`, and is verified there by sha256 (`inputs.sha256`) with its MGF block counts (`inputs.tsv`).

The MGF removes work that DirecTag does on mzML (its ProteoWizard read and centroiding pass) and moves FASTag off its
mzML path; it is a controlled comparison of tagging from identical files, not of native-format workflows. Arm B1
reports FASTag on the mzML for scale; it cannot give the direction of the change in the two-tool ratio, and the
wording names the MGF condition.

## 5. Settings (DirecTag-matched, as site_why.sh)

```
FASTag -in X -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
       -fragment_tolerance TOL -fragment_tolerance_unit Da -fixed_modifications "" -threads T
directag -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance TOL -PrecursorMzTolerance 1.5 -cpus T X
```

TOL = 0.5 Da for the ion-trap runs (I1–I3), 0.02 Da otherwise, the same value for both tools (an MGF carries no
analyser, so FASTag's per-analyser tolerance cannot act). No other option. LC_ALL=C, OPENBLAS_NUM_THREADS=1.

## 6. Protocol (`bench2.sh`)

1. **Session.** One campaign = one new folder `sessions/<name>`; the harness refuses an existing one. It first checks
   the digests of §2, that the staged inputs are exactly those of `runs.tsv` and match `inputs.sha256`, and copies
   `runs.tsv`, `inputs.tsv` and `inputs.sha256` into the session.
2. **Caches.** Each DirecTag run starts with its build's rank-sum cache copied (and compared) into the run folder. The
   5211b18 cache is written by one uncounted run of that build on I1 (0.5 Da, 128 threads) before the first input;
   the session aborts if that run fails or writes no cache.
3. **Per input**: read the MGF once (page cache); one uncounted warm-up of each tool at 128 threads. **DirecTag's
   warm-up decides readability**: unreadable iff it was not capped and reported reading fewer than 90 % of the MGF's
   blocks (or no count). An unreadable input gets no DirecTag runs in arm A; a capped warm-up leaves the input in
   the sweep (unresolved). FASTag's sweep always runs.
4. **Arms.**
   - **A (primary)**: FASTag and DirecTag 1.4.21142 on the MGF, threads 128, 32, 8, 1, 3 reps each; which tool runs
     first alternates by input and rep (input i, rep r: FASTag first iff i + r is even).
   - **B1 (secondary)**: FASTag on the run's mzML (O1–O3, I1–I3, A1), after its own warm-up, same threads, 3 reps.
   - **B2 (secondary)**: DirecTag 5211b18 on the MGF, 128 threads, after its own warm-up (which decides its
     readability by the same rule), 3 reps.
5. **CPU set.** A run with T threads is pinned (`taskset`) to the same T physical cores for both tools: the first T
   CPUs from CPU 8 up whose thread-sibling list starts with themselves (for T = 128: 96 cores of socket 0 from CPU 8
   and 32 of socket 1). CPUs 0–7 are left to the system.
6. **Gate.** Before each run wait until the 1-minute load per logical CPU is below 0.25 **and** the run's CPU set was
   less than 5 % busy over 5 s; after 30 min the run starts anyway and is marked `contended`. Load before and after
   is recorded.
7. **Caps and status.** Every run runs under `timeout -k 60 10800` (TERM at 3 h, KILL 60 s later). The shell status
   is kept. Status of a run: `capped` (timeout status 124, or 137 with wall ≥ 3 h); `telemetry_fail` (no wall, CPU or
   RSS in `time.txt`); `tool_fail` (exit ≠ 0); `short_read` (DirecTag reported fewer spectra than the MGF's blocks;
   FASTag fewer than 98 % of them, since it skips spectra without peaks: 11,463 of 11,471 on I1 in the pilot);
   `no_output` (no tag record); else `ok`. Measures from `/usr/bin/time -v`: wall time, CPU = user + system, peak
   RSS (`ru_maxrss`, of the tool process; both tools are single multithreaded processes), plus spectra read, tag
   records (FASTag: TSV rows without the header; DirecTag: `T` records) and the tag file's sha256 (then deleted).
8. **Completeness.** After the last input the harness checks that every planned row exists and writes `COMPLETE` or
   `INCOMPLETE` (with the missing rows).

No adaptive reduction of reps. Expected duration about 12–16 h (DirecTag dominates: on PXD066701, 376,281 Astral
MS2, the 5211b18 build took 763 s at 1 thread and 138 s at 64; scaling study 2026-11-11).

## 7. Analysis (`summarize.py SESSION OUT`, frozen)

1. **Cell** = (arm, tool, input, threads). Valid only with exactly 3 reps, each `ok` or `capped`. Reps are ordered by
   wall time with capped reps last; the cell is **exact** when its median rep is `ok` (wall = that rep's wall; CPU and
   RSS = medians over its `ok` reps), **censored** when its median rep is capped (wall = 10,800 s, a lower bound),
   otherwise invalid.
2. **Cohort**: inputs not unreadable whose four FASTag arm-A cells are exact and whose four DirecTag arm-A cells are
   exact or censored. Every input has one fate: in cohort, DirecTag cannot read the MGF, or failed measurement (with
   the failing cells), listed in `accounting.tsv` and under the headline.
3. **Ratios** (cohort, per input and thread count): wall = DirecTag / FASTag; peak RSS = DirecTag / FASTag; CPU =
   DirecTag / FASTag. A ratio from a censored DirecTag cell is a lower bound (marked +); its RSS and CPU ratios are
   not computed.
4. **Summaries**: per class, per size tier and over the cohort, for each thread count: median and range (min, max,
   with the runs that attain them), every input weighted equally; the median of class medians as a weighting check.
5. **The general wording is produced only if** the session is `COMPLETE`, every input is in the cohort or cannot be
   read, the cohort has at least 8 runs, and it covers at least 4 of the 5 classes. Otherwise `HEADLINE.md` says why,
   and the page keeps per-run statements.
6. **Wording** (generated verbatim by `summarize.py`, ratios to two significant figures, half up, decimal):
   > On {N} public ProteomeXchange runs ({classes}), tagged from identical MGF files written before timing
   > (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one node, FASTag
   > ({version}) took {min}× ({run}) to {max}× ({run}) less wall time than DirecTag 1.4.21142 (median {med}×), and
   > DirecTag's peak memory was {min}× ({run}) to {max}× ({run}) FASTag's (median {med}×). On one core the
   > wall-time ratio was {min}× ({run}) to {max}× ({run}) (median {med}×).

   followed by every triggered qualifier, in this order: the runs DirecTag could not read; each class whose median
   wall ratio is below 2× at any thread count; every run and thread count where FASTag was slower, or used more peak
   memory; the lower-bound note; the B2 note (7.8); the sensitivity note (7.9). The page and README may shorten the
   paragraph only by dropping the class list and run names, never a qualifier, and only after the owner has seen it.
7. **Size tiers** by MGF blocks: small < 50,000; medium 50,000–150,000; large > 150,000.
8. **Secondary arms.** B1: FASTag mzML wall / MGF wall per input and thread count (`b1.tsv`), not in the wording. B2:
   per cohort input with exact cells, 5211b18 wall / 1.4.21142 wall at 128 threads; g = median of these ratios; if g
   > 1.5 or g < 1/1.5 the wording adds "A 2024 ProteoWizard build of DirecTag took g× the wall time of 1.4.21142".
9. **Sensitivity**: drop every rep marked `contended` or with load per core after the run > 0.5; cells keep the
   3-rep rule, so an affected cell drops out and the cohort is recomputed. If the 128-thread median wall ratio of
   that cohort differs from the primary one by more than 25 % (|s′/s − 1| > 0.25), the wording adds it.

## 8. What is published

`raw.tsv` (one row per run, warm-ups and failed or capped runs included), `STATUS`, `preflight.txt`,
`binary.sha256`, `frozen-files.sha256`, `grid-check.txt`, `inputs.sha256`, `inputs.tsv`, the staging logs, `lscpu.txt`
and every output of `summarize.py`, in `bench/results/directag-bench-2/` (one folder per session). The result goes to
the owner first; the page and README change only after the owner has seen it.

## 9. Not decided by this benchmark

Accuracy; end-to-end conversion cost; other DirecTag builds or settings; other nodes.

## 10. Prior knowledge (disclosed)

- Earlier timings of FASTag against DirecTag: PXD047793 and PXD028735 (site-why-1.14.0 to 1.21.3; not in this
  panel); PXD000001 and the PXD076528 Astral file (doc/BENCHMARK-DirecTag.md, emulated x86-64, 1 and 8 threads); the
  scaling study of 2026-11-11 on PXD066701 (FASTag 1.13.1 against DirecTag 5211b18: 4.3× at 1 thread, 40× at 64).
  PXD000001 (O1) is in this panel.
- The readability pilots of §4 (2026-12-08, `data`, `/scratch/kohlbach/db2-pilot*`): untimed, exit status, spectra
  read and tag rows only, on PXD001945 FR02, PXD045390 7A, PXD069532 Sample_1 and PXD079630
  250403_P2572A_Tragelaphus_strepsiceros. FASTag 1.21.3 read every input (11,463 MS2 from the I1 MGF).
- Header probes of the mirror's mzML (instrument, first MS2 filter, isolation width, spectrum count) and the
  ddaPASEF check of T1 and T3 (`analysis.tdf`).
- Staging with the pre-review `stage2.sh` started on `data` on 2026-12-08 04:57 CET (conversions only; it stopped at
  Q2, see §4); its outputs are discarded and the inputs staged again with the frozen script.
- Harness smoke test (2026-12-08, dax, session `smoke1` in `/scratch/kohlbach/db2-smoke`): the full grid on one
  non-panel input (PXD069532 Sample_2.mgf) with FASTag 1.21.3, to check pinning, gating, parsing, statuses, the
  5211b18 cache step and the completeness check. It found two harness bugs (the busy-fraction awk, the session's
  `runs.tsv` name), fixed before freezing. Its times were not compared.

## 11. Review (2026-12-08, before freezing)

Codex (gpt-6.2-astra) and kimi reviewed commit 341604b; both: "freeze after fixes", keep the common MGF, the panel and
per-input ratios. Adopted: `runs.tsv` was gitignored (`*.tsv`) and is now committed; readability no longer conflates
a crash or cap after reading with "cannot read" (warm-up based, capped = unresolved); every counted rep is validated
(read count, output, telemetry) for both tools; caps from the timeout status, bounds only for censored DirecTag
medians, never for FASTag; immutable sessions, duplicate rows rejected, a release re-run repeats both tools; the
headline needs a COMPLETE session, every input accounted for and a paired cohort over all four thread counts; the B2
and sensitivity rules are implemented; memory reversals are qualified, extremes are named; binaries and the 21142
cache are digest-checked and abort on mismatch; staging is atomic with exact-set checks and source hashes;
first-tool order alternates by input, both tools get warm-ups, CPU pinning and a per-core busy gate; the adaptive
n = 1 rule is dropped; the wording states the MGF condition and the panel scope. Not adopted: equal class weighting
as the primary summary (reported as a check); a stratified random selection (the panel is declared a convenience
panel instead).

## 12. Amendments

None.
