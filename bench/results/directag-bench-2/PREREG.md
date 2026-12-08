# PREREG: directag-bench-2, FASTag against DirecTag across instrument classes and thread counts

Status: **draft for review** (2026-12-08). Frozen when the tag `prereg/directag-bench-2` names the commit that holds
this file, `runs.tsv`, `stage2.sh`, `bench2.sh` and `summarize.py`; `SHA256SUMS` lists them. No input of `runs.tsv`
has been timed by either tool for this benchmark. Later changes are dated amendments at the end, and an amendment made
after any timing of this benchmark has been read says so.

## 1. Question and the claim it decides

The website and README say: "92× faster and 146× less memory than DirecTag on one 3-million-spectrum timsTOF run
(PXD047793, 24.7 GB), both at 128 threads on the same node" (PR #329, #330). That is one run, one derived input, one
thread count. Owner decision 2026-12-08: measure 10 to 12 public runs across instrument classes and sizes, both tools,
1 to 128 threads, and only then propose a general wording. This benchmark answers:

1. How much faster is FASTag than DirecTag, and how much less memory does it use, per instrument class, size and
   thread count, at DirecTag's settings?
2. Which public inputs can DirecTag not read?

It does not measure accuracy (the accuracy records are separate: accuracy-1.21.3, doc/BENCHMARK-DirecTag.md).

## 2. Tools (frozen)

- **FASTag 1.21.6**: release asset `FASTag-1.21.6-linux-x64.tar.gz`, sha256 checked against the GitHub release
  digest before use. If v1.21.6 is not published when staging is done, the FASTag side runs with the head of `main`
  built on dax (commit recorded) and is re-run with the 1.21.6 release later under the same protocol; the headline
  then uses the 1.21.6 rows (`summarize.py --ft-label fastag-1.21.6`) and both are reported.
- **DirecTag 1.4.21142** (primary): `/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag`, sha256
  `1bdc5c63bed8fed386ea0605284e976efff96340f0a603d0242fb22840e59f04`, the bioconda
  `bumbershoot:3_0_21142_0e4f4a4` binary of every earlier record (site-why-1.14.0 to 1.21.3). Rank-sum cache of
  site-why-1.21.3, sha256 `b0f257711f15ca3c73564f38e690258b14a2c355597ed610a36cc60672e2d7da`.
- **DirecTag 1.4 built from ProteoWizard 5211b18** (secondary, arm B2):
  `/ceph/ibmi/abi/oliver/fastag-directag-scaling-20261111/bin/directag-5211b18`, sha256
  `48f78f051e077b69c7f59baf1085bea445669ed32db4c335182d919b9ceb4669` (the commit of Bumbershoot 3_0_24337; build
  record in that folder's `environment/README.txt`; algorithm sources unchanged).
- Converters: OpenMS FileConverter 3.7.0-pre 70cebcd (`openms-develop-70cebcd144-vendor`, sha256 `248f45f3…`, the
  build that wrote the PXD mirror's mzML), AlphaTims 1.1.1 (`jpr-bench/envs/alphatims`), `fastag-bench mgf-filter`
  (bench/fastag-bench in this repository: drops MGF blocks whose PEPMASS is nan or whose CHARGE is 0).

## 3. Node

dax: 2× AMD EPYC 9654, 384 logical CPUs, 2.3 TB RAM, node-local NVMe (`/scratch`). Claimed for this benchmark with
the session lease tool before staging to dax and for the whole measurement; no other benchmark of this project runs
on it meanwhile. dax is a shared login node: other users' load is controlled by the gate below and recorded, not
prevented.

## 4. Runs (`runs.tsv`) and inputs (`stage2.sh`)

Twelve public runs, chosen before any timing, by class and size: three Orbitrap HCD (small/medium/large), three
ion-trap CID (small/medium/large), three timsTOF ddaPASEF (small/medium/large), two Q-TOF (Agilent 6550, SCIEX
ZenoTOF 7600; both small, the only Q-TOF deposits in the mirror), one Orbitrap Astral (large). Selection rules: data
dependent acquisition (isolation width ≤ 2 m/z in the first MS2; ddaPASEF = Frames with MsMsType 8); MS2 centroided
(Thermo: every MS2 in the first 30 MB of the mzML is `centroid spectrum`, checked 2026-12-08); public on
ProteomeXchange; in the IBMI PXD mirror; for Thermo, a mirror conversion exists. Within those rules the runs were
picked by hand for spread of instrument model and size. The runs are listed with accession, deposited file, route
and tolerance in `runs.tsv`.

**One input file per run, read by both tools: an MGF.** Readability pilot (2026-12-08, untimed, on the `data` node,
16 threads; §9): DirecTag 1.4.21142 refuses the mirror's FileConverter mzML (`[SAXParser::unescapeXML] Invalid escape
sequence`, PXD001945 and PXD045390), the msconvert 3.0.26175 ZenoTOF mzML (`Invalid cvParam accession "1003293"`)
and, as recorded in site-why-1.15.0 and doc/BENCHMARK-DirecTag.md, timsTOF mzML with an ion-mobility array and
Astral mzML; the 5211b18 build also refuses the FileConverter mzML. Both builds read the MGF of every pilot input.
So every run is tagged by both tools from the same MGF, written once (`stage2.sh`):

| route | runs | how |
|---|---|---|
| `fc-mgf` | O1–O3, I1–I3, Q2, A1 | FileConverter `-in <mzML> -out <id>.mgf -out_type mgf` from the mzML in `runs.tsv` (O1: the deposited mzML; Q2: msconvert 3.0.26175 of the deposited wiff; others: the mirror's FileConverter conversion of the deposited RAW) |
| `alphatims-mgf` | T1–T3 | the deposited `.d` (zip or 7z) → `alphatims export mgf --centroiding_window 5 --keep_n_most_abundant_peaks -1` → `mgf-filter` |
| `deposited-mgf` | Q1 | the deposited MGF as is |

The MGF is a conservative choice for FASTag (its mzML reader is its fast path); arm B1 measures FASTag on the mzML
too. Inputs are staged on `data`, copied to dax `/scratch/kohlbach/directag-bench-2/in`, and their sha256 and MGF
block counts recorded (`inputs.sha256`, `inputs.tsv`) before any timing.

## 5. Settings (DirecTag-matched, as site_why.sh)

```
FASTag -in X -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
       -fragment_tolerance TOL -fragment_tolerance_unit Da -fixed_modifications "" -threads T
directag -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance TOL -PrecursorMzTolerance 1.5 -cpus T X
```

TOL = 0.5 Da for the ion-trap runs (I1–I3), 0.02 Da otherwise, the same value for both tools. (FASTag's per-analyser
tolerance would tag ion-trap MS2 at 0.5 Da from mzML anyway; an MGF carries no analyser, so the value is given.) No
other option. LC_ALL=C, OPENBLAS_NUM_THREADS=1, no CPU pinning (as site_why.sh).

## 6. Protocol (`bench2.sh`)

1. **Arms.**
   - **A (primary)**: FASTag and DirecTag 1.4.21142 on the MGF, threads 128, 32, 8, 1 (in that order), 3 reps.
   - **B1 (secondary)**: FASTag on the run's mzML (runs with an mzML: O1–O3, I1–I3, Q2, A1), same threads, 3 reps.
   - **B2 (secondary)**: DirecTag 5211b18 on the MGF, 128 threads, 3 reps (does the build matter).
2. **Per input**: hash the input (records it and warms the page cache); one uncounted FASTag warm-up at 128 threads
   per input file. Each DirecTag run starts with its build's rank-sum cache copied into the run folder (the 5211b18
   cache is written by one uncounted run of that build on I1 before the first input).
3. **Readability.** DirecTag's first run of an input (arm A, 128 threads, rep 1) decides: readable iff exit 0 and it
   reports reading ≥ 90 % of the MGF's blocks (`Read N spectra`). An unreadable input gets no further DirecTag runs
   in arm A; FASTag's sweep still runs. The same rule for arm B2. FASTag's spectra count (`N MS2 spectra`) is
   recorded for every run.
4. **Order of reps**: F,D / D,F / F,D (rep 1, 2, 3), per thread count.
5. **Caps.** Every run is killed at 3 h wall (`timeout -s KILL 10800`); a capped run enters the medians with wall =
   10,800 s and its ratio is marked as a lower bound. A DirecTag cell at ≤ 32 threads whose rep 1 takes longer than
   45 min keeps n = 1 (reps 2–3 skipped, recorded in `STATUS`). FASTag cells always have 3 reps.
6. **Idle gate**: before each run wait until the 1-minute load per logical CPU is below 0.25 (at most 30 min, then run
   and record); record load before and after.
7. **Measures** (`/usr/bin/time -v`): wall time; CPU time = user + system; peak RSS (`ru_maxrss`, MB = kB/1024); exit
   status; spectra read; tag lines and the tag file's sha256 (then deleted).

Expected duration ≈ 10–14 h (DirecTag dominates: on PXD066701, 376,281 Astral MS2, the 5211b18 build took 763 s at
1 thread and 138 s at 64; scaling study 2026-11-11).

## 7. Analysis (`summarize.py`, frozen)

1. **Cell** = (arm, tool, input, threads): medians of wall, CPU and RSS over its counted reps (exit 0 or capped).
2. **Ratios** (arm A, readable inputs only): speed = DirecTag wall / FASTag wall; memory = DirecTag RSS / FASTag RSS;
   CPU = DirecTag CPU / FASTag CPU.
3. **Summaries**: per class and thread count, and over all readable inputs: median and range (min–max) of each ratio,
   every input weighted equally.
4. **Headline wording** (the template; numbers rounded down, one decimal below 10, integers from 10):
   > On {N} public ProteomeXchange runs ({classes}), with DirecTag's settings and both tools at 128 threads on the
   > same node, FASTag was {min}–{max}× faster than DirecTag 1.4.21142 (median {med}×) and used {min}–{max}× less
   > peak memory (median {med}×). At 1 thread it was {min}–{max}× faster (median {med}×). DirecTag could not read
   > {k} of the {N_all} runs.

   Rules: (a) no single larger ratio is stated without naming its run; (b) the 128-thread sentence and the 1-thread
   sentence always appear together; (c) a class whose median speed ratio is below 2× at any thread count is named
   with its ratio; (d) if FASTag is slower than DirecTag on any run at any thread count, the wording says so;
   (e) capped ratios are called lower bounds.
5. **Too few readable runs**: if fewer than 6 of the 12 runs are readable by DirecTag 1.4.21142, the general wording is
   not used; the page keeps per-run statements.
6. **Secondary results, reported, not in the headline**: arm B1 (FASTag on mzML against FASTag on MGF, per input and
   thread count); arm B2 (5211b18 against 1.4.21142 at 128 threads); CPU ratios; per-size-tier medians. If arm B2's
   wall time differs from 1.4.21142's by more than a factor 1.5 on the median input, the headline names the build
   difference.
7. **Sensitivity**: the overall medians recomputed without runs whose load per core after the run exceeded 0.5.
   Reported; the headline is not changed by it unless the median speed ratio at 128 threads moves by more than 25 %,
   in which case both are given.

## 8. What is published

Everything in `raw.tsv` (one row per run, including warm-ups, failed and capped runs), `STATUS`, `binary.sha256`,
`inputs.sha256`, `inputs.tsv`, `lscpu.txt`, and the outputs of `summarize.py`, in `bench/results/directag-bench-2/`.
The result goes to the owner first; the page and README change only after the owner has seen it.

## 9. Prior knowledge (disclosed)

- Earlier timings of FASTag against DirecTag: PXD047793 and PXD028735 (site-why-1.14.0 to 1.21.3; not in this set);
  PXD000001 and the PXD076528 Astral file (doc/BENCHMARK-DirecTag.md, emulated x86-64, 1 and 8 threads); the scaling
  study of 2026-11-11 on PXD066701 (FASTag 1.13.1 against DirecTag 5211b18: 4.3× at 1 thread, 40× at 64). PXD000001
  (O1) is in this set.
- The readability pilot of §4 (2026-12-08, `data`, `/scratch/kohlbach/db2-pilot*`): untimed, exit status, spectra
  read and tag rows only, on PXD001945 FR02, PXD045390 7A, PXD069532 Sample_1 and one PXD079630 run. FASTag 1.21.3
  read every input (11,463 MS2 from the I1 MGF).
- Header probes of the mirror's mzML (instrument, first MS2 filter, isolation width, spectrum count) and the
  ddaPASEF check of T1 and T3 (`analysis.tdf`).

## 10. Amendments

None.
