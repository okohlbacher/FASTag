# PREREG: directag-bench-2, FASTag against DirecTag on a panel of public runs, 1 to 128 threads

Status: **revised after two review rounds** (2026-12-08; codex gpt-6.2-astra and kimi, `output/directag2-review/`;
§11). Frozen when the tag `prereg/directag-bench-2` names the commit that holds this file, `runs.tsv`, `stage2.sh`,
`bench2.sh`, `summarize.py` and `candidates-probe.tsv`; `SHA256SUMS` lists them and `bench2.sh` checks them. No input of `runs.tsv` has been timed by either tool for this benchmark.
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

- **FASTag 1.21.6**: release asset `FASTag-1.21.6-linux-x64.tar.gz` (published 2026-12-08 05:14 CET), sha256
  `1c1e733975138a0923bac044db72a8e8d18dcda413669b97aa8aaeca3a834918`, equal to the GitHub release digest, unpacked on
  dax at `/scratch/kohlbach/directag-bench-2/opt/fastag-1.21.6`; `FASTag.bin` sha256
  `2ef28440f2e9719140bc37a1c5303cea2b5bcf39bfe6c86c96de39d117971387` (`FT_SHA256`), version line `1.21.6 (OpenMS
  3.7.0-pre-HEAD-2026-12-03)`. The release was out before freezing, so the fallback below is not expected to apply. If v1.21.6 is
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

## 6. Protocol (`bench2.sh SESSION`)

1. **Session and preflight.** One campaign = one new folder `sessions/<name>`, created atomically; an existing name
   is refused. The run list is the `runs.tsv` next to the script. Before anything else the harness checks the frozen
   files against `SHA256SUMS`, the digests of §2 (FASTag.bin, and that `$FT` is the wrapper of that FASTag.bin), that
   the files in `in/`, the entries of `inputs.sha256` and the MGF entries of `inputs.tsv` are each exactly the set
   `runs.tsv` implies, and the input digests; it copies `runs.tsv`, `inputs.tsv`, `inputs.sha256` and `SHA256SUMS`
   into the session and measures from those copies. Any failure aborts the session (`ABORTED`).
2. **Caches.** Each DirecTag run starts with its build's rank-sum cache copied and compared into the run folder. The
   5211b18 cache is written by one uncounted run of that build on I1 (0.5 Da, 128 threads) in a temporary folder,
   published by rename, and its sha256 written to a marker; it is reused only while the marker matches. The session
   aborts if that run fails or writes no cache.
3. **Per input**: read the MGF once (page cache); one uncounted warm-up of each tool at 128 threads. **DirecTag's
   warm-up decides readability**: `unreadable` needs positive reader evidence, i.e. a reported count below 90 % of the
   MGF's blocks (10 × count < 9 × blocks), or no count and a reader error in the log (`unescapeXML`, `Invalid
   cvParam`, `SAXParser`, `Unsupported`, `cannot/could not/unable to read`, `parse error`, `Compression error`); a
   capped warm-up, or a failed one without such evidence, is `unresolved` and the sweep runs; otherwise `readable`.
   An unreadable input gets no DirecTag runs in arm A; FASTag's sweep always runs. The same rule decides B2 for the
   5211b18 build.
4. **Arms.**
   - **A (primary)**: FASTag and DirecTag 1.4.21142 on the MGF, threads 128, 32, 8, 1, 3 reps each; which tool runs
     first alternates by input and rep (input i, rep r: FASTag first iff i + r is even).
   - **B1 (secondary)**: FASTag on the run's mzML (O1–O3, I1–I3, A1), after its own warm-up, same threads, 3 reps.
   - **B2 (secondary)**: DirecTag 5211b18 on the MGF, 128 threads, after its own warm-up, 3 reps.
5. **CPU set.** A run with T threads is pinned (`taskset`) to the same T CPUs for both tools: from CPU 8 up, the
   first CPU of each SMT pair (one per physical core); for T = 128 that is CPUs 8–95 (88 cores of socket 0) and
   96–135 (40 of socket 1). CPUs 0–7 are left to the system. The harness aborts if it cannot find T such CPUs and
   records the sets (`cpusets.tsv`).
6. **Gate.** Before each run wait until the 1-minute load per logical CPU is below 0.25 **and** the run's CPUs and
   their SMT siblings were less than 5 % busy over 5 s; after 30 min the run starts anyway and is marked `contended`.
   Load before and after is recorded.
7. **Caps and status.** Every run runs under `timeout -k 60 10800` (TERM at 3 h, KILL 60 s later); the shell status is
   kept. Status of a run, in this order: `capped` (shell status 124 or 137 **and** wall ≥ 10,800 s);
   `telemetry_fail` (wall, CPU or RSS missing from `time.txt`, or not > 0); `tool_fail` (shell status ≠ 0);
   `count_mismatch` (no count; DirecTag: count ≠ the MGF's blocks; FASTag: count < 98 % or > 100 % of them, in integer
   arithmetic, since it skips spectra without peaks: 11,463 of 11,471 on I1 in the pilot; B1 compares the mzML run's
   count with the same MGF blocks); `no_output` (FASTag: no TSV with the `spectrum	tag` header and at least one row of
   12 fields; DirecTag: no `T` record); else `ok`. Measures from `/usr/bin/time -v`: wall time, CPU = user + system,
   peak RSS (`ru_maxrss`, of the tool process; both tools are single multithreaded processes), plus spectra read, tag
   records and the tag file's sha256 (then deleted).
8. **Completeness.** After the last input the harness compares the rows of `raw.tsv` with the planned set (all
   warm-ups, arm A for both tools except DirecTag on unreadable inputs, B1, B2 except where the 5211b18 warm-up is
   unreadable) and writes `COMPLETE` only if nothing is missing, extra or duplicated and the session did not abort;
   otherwise `INCOMPLETE` (with the rows in `grid-check.txt`).

No adaptive reduction of reps. Expected duration about 12–16 h (DirecTag dominates: on PXD066701, 376,281 Astral
MS2, the 5211b18 build took 763 s at 1 thread and 138 s at 64; scaling study 2026-11-11).

## 7. Analysis (`summarize.py SESSION OUT`, frozen)

1. **Cell** = (arm, tool, input, threads). Valid only with exactly 3 reps, each `ok` or `capped`. Reps are ordered by
   wall time with capped reps last; the cell is **exact** when its median rep is `ok` (wall = that rep's wall; CPU and
   RSS = medians over its `ok` reps), **censored** when its median rep is capped (wall = 10,800 s, a lower bound),
   otherwise invalid.
2. **Cohort**: inputs whose DirecTag warm-up was readable or unresolved, whose four FASTag arm-A cells are exact and
   whose four DirecTag arm-A cells are exact or censored. Every input has one fate: in cohort, DirecTag cannot read
   the MGF, not attempted, or failed measurement (with every failing or missing cell), in `accounting.tsv` and under
   the headline.
3. **Ratios** (cohort, per input and thread count): wall = DirecTag / FASTag; peak RSS = DirecTag / FASTag; CPU =
   DirecTag / FASTag. A wall ratio from a censored DirecTag cell is a lower bound; its RSS and CPU ratios are not
   computed, so memory and CPU summaries can have fewer runs than the wall summary, and say so. **Bounds in
   summaries**: a lower bound can only rise, so a median or a maximum is a lower bound (printed `≥`) if any member is,
   and a minimum is if the run attaining it is.
4. **Summaries** (`classes.tsv`): per class, per size tier and over the cohort, for each thread count and each ratio:
   n, median, range with the runs attaining it, and whether the median is a lower bound; every input weighted
   equally; the median of class medians (wall and RSS) as a weighting check.
5. **The general wording is produced only if** the session is `COMPLETE`, every input is in the cohort or cannot be
   read, the cohort has at least 8 runs, and it covers at least 4 of the 5 classes. Otherwise `HEADLINE.md` says why,
   and the page keeps per-run statements. A session whose FASTag build is not `fastag-1.21.6` is marked
   PROVISIONAL and its wording is not for publication.
6. **Wording** (generated verbatim by `summarize.py`; ratios to two significant figures, half up, decimal
   arithmetic, e.g. 0.84, 31, 150):
   > On these {N} selected public ProteomeXchange runs ({classes}), tagged from identical MGF files written before
   > timing (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one node, the
   > DirecTag 1.4.21142/FASTag ({version}) wall-time ratio was {min}× ({run}) to {max}× ({run}) (median {med}×), and
   > the DirecTag/FASTag peak-memory ratio {min}× ({run}) to {max}× ({run}) (median {med}×)[ over the {n} runs where
   > DirecTag finished]. On one core the wall-time ratio was {min}× ({run}) to {max}× ({run}) (median {med}×).

   followed by every triggered qualifier, in this order: the runs DirecTag could not read; each class whose median
   wall ratio is below 2× at any thread count (said "at least" when that median is a lower bound); every run and
   thread count where FASTag took longer or used more peak memory than DirecTag; the lower-bound note naming the
   censored runs and thread counts; the B2 note (7.8); the sensitivity note (7.9). The page and README may shorten
   the paragraph only by dropping the class list and run names, never a qualifier, and only after the owner has seen
   it.
7. **Size tiers** by MGF blocks: small < 50,000; medium 50,000–150,000; large > 150,000.
8. **Secondary arms.** B1: FASTag mzML wall / MGF wall per input and thread count (`b1.tsv`), not in the wording. B2:
   per cohort input with exact cells, 5211b18 wall / 1.4.21142 wall at 128 threads; g = median of these ratios; if g
   > 1.5 or g < 1/1.5 the wording adds "A 2024 ProteoWizard build of DirecTag (5211b18) took g× the wall time of
   1.4.21142"; if no input has both cells exact, it says that no comparison was available.
9. **Sensitivity**: drop every rep marked `contended` or with load per core after the run > 0.5; cells keep the
   3-rep rule, so an affected cell drops out and the cohort is recomputed. If the 128-thread median wall ratio of
   that cohort differs from the primary one by more than 25 % (|s′/s − 1| > 0.25), the wording adds it; if that
   cohort is empty, the wording says so.

## 8. What is published

`raw.tsv` (one row per run, warm-ups and failed or capped runs included), `STATUS`, `preflight.txt`,
`binary.sha256`, `frozen-SHA256SUMS`, `cpusets.tsv`, `readability.tsv`, `grid-check.txt`, `inputs.sha256`,
`inputs.tsv`, the staging logs, `lscpu.txt` and every output of `summarize.py`, in
`bench/results/directag-bench-2/` (one folder per session). The result goes to the owner first; the page and README
change only after the owner has seen it.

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
  `runs.tsv` name), fixed before freezing. Its times were not compared. The round-two harness ran the same grid
  again (session `smoke3`, COMPLETE, grid check 0 missing/extra/duplicate) before freezing.

## 11. Review (2026-12-08, before freezing)

Round one: codex (gpt-6.2-astra) and kimi reviewed commit 341604b; both: "freeze after fixes", keep the common MGF, the panel and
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

Round two (commit 8266aae; `codex2.md`, `kimi2.md`): both "freeze after the listed fixes", round-one items fixed or
partly fixed. Adopted: the completeness check covers warm-ups and B2 and rejects extra or duplicate rows; "cannot read"
needs positive reader evidence, other failures stay unresolved, and B2 uses the same rule; caps need wall ≥ 3 h for
status 124 as for 137; integer thresholds, an exact DirecTag count, a FASTag count within 98–100 %, a TSV header and
12-field rows, positive telemetry; the 5211b18 cache is published atomically behind a digest marker; preflight checks
the frozen files, the wrapper, and the exact entry sets of `inputs.sha256` and `inputs.tsv`, and measures from the
session copies; staging markers bind route, source digest and output digests; the gate watches SMT siblings and the
CPU count is asserted (the socket split in §6.5 corrected to 88/40); bounds are propagated to medians and range
endpoints; memory and CPU summaries state their own n; true two-significant-figure rounding; the wording says "these
N selected runs" and "DirecTag/FASTag wall-time ratio"; missing B2 or sensitivity comparisons are stated; a non-release
session is marked provisional; class and tier tables carry the attaining runs.

## 12. Amendments

### Amendment 1 (2026-12-08, after the timings of session main-1216 had been read; tag `prereg/directag-bench-2a`)

**What happened.** Session `main-1216` (frozen tag `prereg/directag-bench-2`, FASTag 1.21.6, dax, 2026-12-08 06:30 to
10:19 CET) ended COMPLETE (grid check 0 missing, extra or duplicate). Under §7.5 it produced **no general wording**:
FASTag refused every A1 run (`FASTAG_REFUSED reason=raw_dia`). A1 (PXD080350 `Astral_MSP2501323_GV32_N1`) is a
narrow-window DIA run: its MS2 cycle through the same 300 isolation windows of 2 m/z (381.4–980.7 m/z), all
uncharged. The §4 rule (isolation width ≤ 2 m/z in the first MS2) did not catch that, so A1 should never have been
in the panel; this is a selection error, not a measurement result. For each of the other 11 runs, the FASTag warm-up
of `main-1216` logged `Acquisition check: DDA` explicitly. Their panel membership is not reopened. **The timings of `main-1216` for all 12 runs have been read** (DirecTag/FASTag
ratios of the 11 other runs, reported to the owner); `main-1216` is kept unchanged as an immutable record and
published with the result.

**Owner decision (2026-12-08):** replace A1 by a public Orbitrap Astral DDA run chosen by a mechanical rule and verified
as DDA before any timing, then run a new full session; every other frozen rule stays as it is.

**Replacement rule (mechanical, applied once).** Candidates: the rows of the frozen candidate frame
`candidates-probe.tsv` whose first-MS2 filter string (column 5) starts with `ASTMS` (Orbitrap Astral; 13 rows, one of
them, PXD066659, without the instrument name in column 4) and carries Thermo's data-dependent flag (` d ` before
`Full ms2`). Among them, in order of spectrum count (column 3, descending; ties by accession, ascending), take the
first that passes both checks on its mirror mzML: (1) FASTag 1.21.6's acquisition check logs `Acquisition check: DDA`;
(2) a scan of the first 60 MB of the mzML, counting only complete `<spectrum>` elements with `ms level` 2: the number
of distinct `selected ion m/z` values rounded to two decimals divided by the number of those spectra is at least 0.5,
and the share with a `charge state` is at least 0.9. If no candidate passes, the panel has 11 runs without an Astral
class and the other rules apply unchanged. The rule uses no timing, and it is applied once: if A2 later fails a
measurement, the frozen accounting applies (no general wording), not another replacement.

**Result of the rule (2026-12-08, `data`, untimed).** One candidate carries the flag: PXD061848
`2023107_Demo_Beatson_TMT_11SPD_F7` (Orbitrap Astral, TMT, 144,791 spectra, isolation window lower offset 0.25 m/z). (1) FASTag 1.21.6:
"Acquisition check: DDA (no repeating window scheme (periodicity 0.02 over 2259 repeat gaps, cycle 5, 1719 distinct
precursor m/z, 0% uncharged, 4000 MS2 probed))"; that verification run tagged the file at 16 threads, and only its
check and count lines were read (116,619 MS2). (2) Header scan: 1,220 MS2, 987 distinct precursor m/z (81 %), 1,220
with a charge state (100 %), all with the ` d ` flag. It becomes run **A2** (class astral, route `fc-mgf`, mzML for
arm B1, 0.02 Da; its size tier is set from its MGF blocks per §7.7, as for every run).

**Overrides of the frozen text.** In §4 and §6.4, A1 reads A2, and A2's §4 description is "one Orbitrap Astral (A2,
medium: 116,624 MGF blocks after staging)". §4's "chosen by hand before any timing" holds for the other 11 runs; A2 was chosen by
the rule above after the timings of `main-1216` had been read.

**What else changes.** Only `runs.tsv` (the A1 row replaced by A2) and `SHA256SUMS`. A new session re-measures **all 12
runs, both tools**, under the frozen `bench2.sh` and `summarize.py`; the headline comes from that session alone, not
from `main-1216`, and no row of `main-1216` is reused. Staging of A2 uses the frozen `stage2.sh` (the other 11 inputs
are unchanged and their staging markers are verified, not redone); A1's staged files are removed from the input set.

**Bias.** The swap is decided by a rule that reads only acquisition metadata, applied to a candidate frame frozen
before any timing, and the replacement was fixed before it was timed. The 11 runs whose ratios were read stay in the
panel as they are and are measured again. What the reading of `main-1216` could still influence is the decision to
re-run at all rather than to keep the no-wording outcome; that decision is the owner's, recorded here, and both
sessions are published. Reviewed by kimi (`output/directag2-review/kimi3.md`, "tag after fixes"); the fixes
(explicit DDA lines for the 11, the exact second check and tie order, the overrides, the tier, the no-second-swap
rule, the without-A2 report) are in this text. A2 alone decides the Astral class and may set an overall extreme, so the report gives, besides
the frozen headline, the new session's overall medians and ranges at 1 and 128 threads without A2 (median of the
other 11 runs' ratios in `ratios.tsv`); this is reported, not part of the wording.

### Amendment 2 (2026-12-13, after the timings of sessions main-1216 and amend1-1218 had been read and published; tag `prereg/directag-bench-2b`)

**What happened.** Session `amend1-1218` (FASTag 1.21.6) gave the general wording. RESULT.md, README.md,
doc/BENCHMARK-DirecTag.md and the project page quote it as "DirecTag 1.4.21142/FASTag 1.21.6" (#345). FASTag 1.23.0 is
1.22.0 plus PR #352 (mzPeak input: one metadata pass) and PR #354 (branch `perf/tagger-scratch`: the tagger's scratch
reused per thread, which affects arms A and B1; with glibc, a heap pad for mzML and mzPeak input at more than one
thread, which affects arm B1 and not arm A).

**Timings read before this amendment.** All of the following were read before it was written; none timed DirecTag or a
panel MGF:
- FASTag-only development timings of these changes on the run of O3 (PXD064064 `1st_DDA_phospho_0_4`): PR #352 on its
  mzPeak archives (`data`, 2026-12-09; output/mzpeak-speed-2026-12-09); PR #354 on dax on 2026-12-13, 18:28–20:42 CET,
  on its mirror mzML (byte-identical to `in/O3.mzML`, sha256
  `cdeb347015dba7992058cdd48a6b7989cbb50f2ac786988ba3aa4b465ebb2b8a`) and its mzPeak archives
  (output/mzpeak-skip-peaks-2026-12-10/workcost/tsmain).
- The same PR on files outside the panel (PXD003531 gate files, PXD028735 Gamma_01 mzML, PXD046192 profile mzML).

**Timings that follow this amendment and precede its sessions.** The other benchmarks of this update (FASTag only:
input formats, mzPeak speed across versions, site-why, accuracy) run after this amendment is tagged and before the
pre-release session, on O3's mirror mzML, its mzPeak archives, an MGF written from that mzML by `tools/mzml_to_mgf.py`
(not the panel's `O3.mgf`) and the site-why and accuracy inputs. They decide nothing in this benchmark.

**Owner request (2026-12-13):** update every benchmark for FASTag 1.23.0 and give an updated overview.

**What changes: the FASTag build, nothing else.**

- **Pre-release session** (first). The build is fixed now: `ci.yml` run 49158146682 of PR #354, head commit 0099fb55d46a1520ed2375daebfeb1364628f051,
  merge commit f56f07703f5b38495c866bb51010cbfb26adf07d (the tree CI built), artifact `FASTag-linux-x64-portable` (id 16694907389, GitHub digest
  sha256 8810a5062ee80c29b41a37d3c85adc257ddc6ddf74cd34dd5be22e7e76445606). Recorded when it is unpacked on dax: the sha256 of the downloaded artifact (must equal
  that digest, or no session runs), of the tarball inside it and of `FASTag.bin`, and the version line (it reads
  1.22.0; the version is raised at release). It is unpacked at `/scratch/kohlbach/directag-bench-2/opt/fastag-pr-0099fb55`
  with `FT_LABEL` `fastag-pr-0099fb55`. This session takes the place of the first session of §2's fallback clause, with
  a CI build in place of a build on dax. `summarize.py` marks it PROVISIONAL; it is published with its records and
  summaries, and no wording, page or README text is taken from it.
- **Release source, fixed now.** The release session runs on v1.23.0 only if the FASTag source of v1.23.0 equals that of
  merge commit f56f07703f5b38495c866bb51010cbfb26adf07d except the release's version fields and CHANGELOG (the version-bump-only release commit the
  release process requires). FASTag source here means `src/`, `include/`, `cmake/`, `CMakeLists.txt`, `data/`,
  `tools/` and `.github/env/` (the OpenMS pin). If v1.23.0 differs there in anything else, no session of this
  amendment runs on it, and a new amendment is needed. If 1.23.0 is not published by 2027-01-31, the pre-release
  record is published, the 1.21.6 wording stays (named as that of FASTag 1.21.6) and no substitute session runs.
- **Release session** (second). Once v1.23.0 is published and its source passes the check above, one session with the
  release asset `FASTag-1.23.0-linux-x64.tar.gz` measures all 12 runs again, both tools, under the frozen `bench2.sh`.
  Its sha256, computed on dax, must equal the digest GitHub reports for the asset, or no session runs. It is unpacked
  at `/scratch/kohlbach/directag-bench-2/opt/fastag-1.23.0`; `FT_LABEL` is `fastag-1.23.0`, `FT_SHA256` the sha256 of
  its `FASTag.bin`, and its version line must name 1.23.0. The release session must run whatever the pre-release
  session showed, and it is published whatever its outcome. **The headline comes from this session alone**; no row of
  another session is reused.
- **No general wording.** If the release session gives no general wording (§7.5), `HEADLINE.md` says why, as §7.5
  requires. This amendment then overrides §7.5's "the page keeps per-run statements": the page and README keep the
  wording of `amend1-1218`, named as that of FASTag 1.21.6, with a notice beside it, as prominent as the wording, that
  the FASTag 1.23.0 session gave no general wording, linked to its `HEADLINE.md`. No further 1.23.0 session runs without
  a new amendment.
- **Attempts.** Every session folder `bench2.sh` creates is an attempt and is published, whatever happens to it. An
  attempt that aborts before its first timed run (preflight, cache, CPU selection: no timed row in `raw.tsv`) may be
  followed by a new attempt under a new name, after the cause is fixed and recorded. An attempt that aborts after its
  first timed run (`bench2.sh` marks it `ABORTED`) is treated as INCOMPLETE (§6), gives no wording, and has
  `INCOMPLETE` added to its `STATUS` when it is published; a new attempt may follow only for a cause outside both
  tools (node failure, disk, power, another job's crash), recorded in its `STATUS`, never because of a result. Each of
  the two sessions (pre-release, release) has at most three attempts in all; a fourth needs a new amendment. Where
  `summarize.py` cannot run (no `raw.tsv`), the attempt is published as its folder.
- **Malloc environment.** Each session is started only if `env | grep -E '^(MALLOC_|GLIBC_TUNABLES)'` prints nothing in
  the shell that starts `bench2.sh` (these variables switch 1.23.0's heap pad off); the check runs before the session
  and is recorded in `build.txt`. If it prints anything, the session is not started.
- **DirecTag** is measured again in every session, both builds as frozen in §2: the same binaries and 1.4.21142 cache,
  checked by the harness, and the 5211b18 cache written before `main-1216` (sha256
  `822a22cdad6cb45c88c4489f340635e6d15ceb33cd2dff53f6c3b97d9bd231f3`), reused while its marker matches (§6.2).
- **Analysis.** In §7.5, "not `fastag-1.21.6`" reads "not `fastag-1.23.0`" for these sessions: both are summarized with
  `summarize.py SESSION OUT --release-label fastag-1.23.0`, an argument the frozen script already has (line 69; lines
  239–241 mark every other label PROVISIONAL). Its default stays `fastag-1.21.6`, so the published outputs of
  `main-1216` and `amend1-1218` still rebuild byte for byte without it. The report without A2 (amendment 1) is given
  for the release session too.
- **Tag identity, reported.** Before a session's timings are read, its FASTag rows of `raw.tsv` are joined with those
  of `amend1-1218` on (`arm`, `id`, `input`, `threads`, `rep`), and the `out_sha256` of each pair is compared. RESULT.md
  reports the counts of equal, different and unmatched rows (unmatched on either side) and lists the rows that differ;
  the result decides nothing.

**Unchanged.** The runs (`runs.tsv`, 12 runs with A2) and their inputs, staged on 2026-12-08 and not staged again (on
2026-12-13 the 19 files in dax `in/` matched `inputs.sha256`, and the staging markers on `data` were byte-identical to
the published ones); settings (§5); node and protocol (§3, §6); analysis, rounding, qualifiers and wording rules (§7,
except the override above); what is published (§8). Sessions `main-1216` and `amend1-1218` stay published unchanged,
and RESULT.md keeps the 1.21.6 headline as the record of that release beside the new sessions.

**What else changes.** Only `PREREG.md` (this text) and `SHA256SUMS`. `bench2.sh`, `summarize.py`, `stage2.sh`,
`runs.tsv` and `candidates-probe.tsv` stay byte-identical: the harness takes the build from `FT`, `FT_LABEL` and
`FT_SHA256` (bench2.sh lines 4–5, 12) and checks `FASTag.bin` and its wrapper (lines 36–37). The sessions are named
`amend2-pr-<HHMM>` and `amend2-<HHMM>` (local start time) and run from a checkout of the tag `prereg/directag-bench-2b`
on dax. Each session's published folder adds `build.txt` with the build records above and the malloc check; for the
release session it also holds `git log --left-right --oneline f56f07703f5b38495c866bb51010cbfb26adf07d...v1.23.0`, the
list of files the version-bump commit changes, and the full source diff
`git diff f56f07703f5b38495c866bb51010cbfb26adf07d v1.23.0 -- src include cmake CMakeLists.txt data tools .github/env`,
in which every changed line must be a version field.

**Bias.** This amendment is made after the 1.21.6 ratios and the FASTag-only timings above were read. It changes only
the FASTag build; runs, inputs, settings, analysis and wording rules stay fixed. The release source is fixed before the
pre-release session runs, the release session must run and be published, and its outcome rules are fixed above, so the
pre-release results cannot select the release build or the session that gives the headline.

### Amendment 3 (2026-12-14, after the timings of sessions main-1216, amend1-1218, amend2-pr-0007 and amend2-0718 had been read; tag `prereg/directag-bench-2c`)

**What happened.** The release session of amendment 2, `amend2-0718` (FASTag 1.23.0), ended COMPLETE and gave the
general wording; the pre-release session `amend2-pr-0007` is its PROVISIONAL record. Both were read and are proposed
for publication in pull request #357, which also proposes the 1.23.0 wording for README.md and
doc/BENCHMARK-DirecTag.md (#358 for the project page); neither is merged. FASTag 1.23.1 is 1.23.0 plus pull request
#359 (merge commit dc0950082b253c0761947d4f65873703283f891a): the OpenMS pin moves from `efc0382897` to the head of
OpenMS/OpenMS#11233 (`cabcbfec42b1d0c00a3f45edaea995f180acfbc9`), which changes OpenMS's mzML and mzPeak reading;
FASTag's mzPeak input code changes (no panel arm reads mzPeak); and FASTag writes the tag table while a run is tagged,
not block by block, which affects arms A and B1. Its CHANGELOG states that the tags are byte-identical to those of
1.23.0.

**Timings read before this amendment.** All of the following were read before it was written. None timed a panel MGF,
and DirecTag was timed only where stated:
- FASTag-only development timings of the 1.23.1 changes on dax, data and spock (2026-12-09 to 2026-12-14): on O3's run
  (its mirror mzML, sha256 `cdeb347015dba7992058cdd48a6b7989cbb50f2ac786988ba3aa4b465ebb2b8a`, byte-identical to
  `in/O3.mzML`, and its mzPeak archives) and on the PXD003531 gate files; in output/mzpeak-skip-peaks-2026-12-10 also on
  PXD028735 `Gamma_01` and a PXD046192 profile mzML. Records: output/mzpeak-speed-2026-12-09 (data),
  output/mzpeak-skip-peaks-2026-12-10, output/mzpeak-why-1.23.0 and output/release-1.23.1. The last (dax, 2026-12-14,
  20:43–21:03 CET) compared 1.23.0 with a candidate build (FASTag 72e07b4c on OpenMS 74bca84528, before the final pin)
  at 1 to 128 threads.
- The other benchmarks of the 1.23.0 update (output/bench-1.23.0): FASTag on O1's and O3's mirror mzML, on O3's mzPeak
  archives, on an MGF written from O3's mzML and on the site-why and accuracy inputs; and DirecTag 1.4.21142 in its
  site-why part, on PXD047793 and PXD028735, which are not in the panel (dax, 2026-12-13, 21:49–22:43 CET).

**Timings that follow this amendment and precede its session.** The other benchmarks of this update (FASTag only:
accuracy, site-why, the control runs of 1.21.3, 1.22.0 and 1.23.0, input formats, mzPeak speed) run with the 1.23.1
release asset after this amendment is tagged and before the session, on the inputs of the 1.23.0 update listed above.
They decide nothing in this benchmark: the session starts after they have ended, whatever their outcome, which its
`build.txt` records.

**Owner request (2026-12-14):** update the benchmarks for the paper with FASTag 1.23.1.

**What changes: the FASTag build, nothing else.**

- **Release source, fixed now.** The session runs on v1.23.1 only if (1) `git diff
  dc0950082b253c0761947d4f65873703283f891a v1.23.1 -- src include cmake CMakeLists.txt data tools .github/env
  .github/workflows .github/scripts` changes nothing but CMakeLists.txt's `project(FASTag VERSION …)` line (1.23.0 to
  1.23.1) and `.github/env/openms-prebuilt.sha256` (the pinned digests of the prebuilt OpenMS installs CI may use; the
  release process adds them after a pin move; they change no source file, and the build recipe they refer to is
  covered by the other paths), and (2) v1.23.1's `.github/workflows/ci.yml` names `OPENMS_REF`
  `cabcbfec42b1d0c00a3f45edaea995f180acfbc9` once (the value at dc0950082b, so (1) implies it). The check is
  `srccheck_1231.py` beside this file (sha256 `21bc184b0784465667ad0dac52ea067ad9e62fbf1ce9438517e1b8140fe0e6be`),
  run on the Mac once v1.23.1 is tagged; its output must end in `RELEASE SOURCE CHECK: PASS` and goes into `build.txt`.
  If the check fails, no session of this amendment runs, and a new amendment is needed. If 1.23.1 is not published by
  2027-01-31, no session of this amendment runs.
- **One session, on the release.** No pre-release session runs. Once v1.23.1 is published and passes the check above,
  one session with the release asset `FASTag-1.23.1-linux-x64.tar.gz` measures all 12 runs again, both tools, under the
  frozen `bench2.sh`. Its sha256, computed on dax, must equal the digest GitHub reports for the asset, or no session
  runs. It is unpacked at `/scratch/kohlbach/directag-bench-2/opt/fastag-1.23.1`; `FT_LABEL` is `fastag-1.23.1`,
  `FT_SHA256` the sha256 of its `FASTag.bin`, and its version line must name 1.23.1. The session is published whatever
  its outcome. **The headline for FASTag 1.23.1 comes from this session alone**; no row of another session is reused.
- **Wording on the page and in the README.** If the session gives the general wording, the page and README carry it,
  named as that of FASTag 1.23.1 (shortened only as §7.6 allows), in place of the 1.23.0 wording; `amend2-0718` stays in
  RESULT.md as the record of that release. If the session gives no general wording (§7.5), `HEADLINE.md` says why, and
  the page and README carry the wording of `amend2-0718` (as proposed in #357 and #358), named as that of FASTag 1.23.0,
  with a notice beside it, as prominent as the wording, that the FASTag 1.23.1 session gave no general wording, linked
  to its `HEADLINE.md`. No further 1.23.1 session runs without a new amendment.
- **Attempts, malloc environment, DirecTag.** As in amendment 2: every session folder is an attempt and is published;
  an attempt that aborts before its first timed row may be followed by a new attempt under a new name after the cause
  is fixed and recorded; one that aborts after it is INCOMPLETE, gives no wording, and may be followed only for a
  cause outside both tools; at most three attempts in all. The session starts only if
  `env | grep -E '^(MALLOC_|GLIBC_TUNABLES)'` prints nothing in the shell that starts `bench2.sh` (recorded in
  `build.txt`). DirecTag is measured again, both builds as frozen in §2, with the caches named in amendment 2.
- **Analysis.** In §7.5, "not `fastag-1.21.6`" reads "not `fastag-1.23.1`" for this session: it is summarized with
  `summarize.py SESSION OUT --release-label fastag-1.23.1`. The report without A2 (amendment 1) is given too.
- **Tag identity, reported.** Before the session's timings are read, its FASTag rows of `raw.tsv` are joined with those
  of `amend1-1218` and of `amend2-0718` on (`arm`, `id`, `input`, `threads`, `rep`), and the `out_sha256` of each pair
  is compared. RESULT.md reports the counts of equal, different and unmatched rows and lists the rows that differ;
  the result decides nothing.

**Unchanged.** The runs (`runs.tsv`, 12 runs with A2) and their inputs, staged on 2026-12-08 and not staged again
(checked against `inputs.sha256` by the harness); settings (§5); node and protocol (§3, §6); analysis, rounding,
qualifiers and wording rules (§7, except the overrides above); what is published (§8). Sessions `main-1216`,
`amend1-1218`, `amend2-pr-0007` and `amend2-0718` stay as they are, and RESULT.md keeps the 1.23.0 and 1.21.6
headlines as the records of those releases beside the new session.

**What else changes.** `PREREG.md` (this text) and its line in `SHA256SUMS`; `srccheck_1231.py` is added beside them.
`bench2.sh`, `summarize.py`, `stage2.sh`, `runs.tsv` and `candidates-probe.tsv` stay byte-identical. The session is
named `amend3-<HHMM>` (local start time) and runs from the files of the tag `prereg/directag-bench-2c` (git archive) on
dax, after the other benchmarks of this update have ended (the end marker `run_all.sh` writes), since §3 allows no
other benchmark of this project on dax during a session; the dax timing lock is held for its duration. Its published
folder adds `build.txt` with the asset digest and the sha256 computed on dax, the sha256 of `FASTag.bin`, the version
line, the malloc check, the outcome of the other benchmarks, and the output of `srccheck_1231.py` (the left-right log
`dc0950082b…v1.23.1`, the files changed, the `OPENMS_REF` line and the full diff of the paths in (1)).

**Bias.** This amendment is made after the 1.23.0 ratios and the timings above were read. It changes only the FASTag
build; runs, inputs, settings, analysis and wording rules stay fixed. The release source and the check are fixed before
the session, the session must run and be published whatever the other benchmarks show, and which wording the page and
README carry follows from its outcome by the rule above, so no result can select the build, the session or the
published wording.
