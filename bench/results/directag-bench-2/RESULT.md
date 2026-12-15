# directag-bench-2: FASTag against DirecTag 1.4.21142 on 12 public runs

A preregistered benchmark: [PREREG.md](PREREG.md), frozen at tag `prereg/directag-bench-2` (commit 8392f6f2) before
any timing, amendment 1 (§12) at tag `prereg/directag-bench-2a` (commit dcdb085d), amendment 2 (§12, FASTag 1.23.0)
at tag `prereg/directag-bench-2b` (commit 25080e3e) and amendment 3 (§12, FASTag 1.23.1) at tag
`prereg/directag-bench-2c` (commit a19d97ef). `SHA256SUMS` lists the frozen files (`PREREG.md`, `runs.tsv`,
`stage2.sh`, `bench2.sh`, `summarize.py`, `candidates-probe.tsv`); the harness checks them before it measures. Node:
dax (2× AMD EPYC 9654, 384 logical CPUs, node-local NVMe). The ratios below come from the outputs of the frozen
`summarize.py` in [results/amend3-1007](results/amend3-1007/) (FASTag 1.23.1),
[results/amend2-0718](results/amend2-0718/) (FASTag 1.23.0) and [results/amend1-1218](results/amend1-1218/) (FASTag
1.21.6). The figures without A2 and the weighting check are computed from those outputs' `ratios.tsv` and
`classes.tsv`, and the incident check of amend3-1007 from variant records ([incident-1007](incident-1007/)), as stated
where they appear. Run times and gate records come from each session's `raw.tsv`.

## Result for FASTag 1.23.1 (session amend3-1007)

The frozen paragraph, as `summarize.py` wrote it ([HEADLINE.md](results/amend3-1007/HEADLINE.md)):

> On these 12 selected public ProteomeXchange runs (Orbitrap HCD, ion-trap CID, timsTOF ddaPASEF, Q-TOF, Orbitrap
> Astral), tagged from identical MGF files written before timing (conversion not timed), with DirecTag's settings and
> both tools on the same 128 cores of one node, the DirecTag 1.4.21142/FASTag (fastag-1.23.1) wall-time ratio was
> 2.3× (Q1) to 65× (A2) (median 29×), and the DirecTag/FASTag peak-memory ratio 0.84× (Q1) to 16× (T2) (median
> 12×). On one core the wall-time ratio was 2.8× (O1) to 9.6× (Q2) (median 4.8×). FASTag used more peak memory than
> DirecTag on O1 (threads 32), Q1 (threads 32, 128).

The session is COMPLETE, all 12 runs are in the cohort and cover the five classes, and the build is the release that
amendment 3 names, so §7.5 gives the general wording and does not mark it provisional. Under amendment 3 it replaces
the 1.23.0 wording in the README and on the project page, named as that of FASTag 1.23.1; the 1.23.0 and 1.21.6
results below stay as the records of those releases.

Shortened under §7.6 (class list and run names dropped, no qualifier dropped):

> On 12 selected public ProteomeXchange runs from five instrument classes, tagged from identical MGF files written
> before timing (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one node, the
> DirecTag 1.4.21142/FASTag 1.23.1 wall-time ratio was 2.3× to 65× (median 29×), and the DirecTag/FASTag peak-memory
> ratio 0.84× to 16× (median 12×). On one core the wall-time ratio was 2.8× to 9.6× (median 4.8×). FASTag used more
> peak memory than DirecTag on two small runs, one at 32 threads and one at 32 and 128 threads.

The project page uses this paragraph with the tool versions named in its lead sentence instead of in the ratio, and
with DirecTag's settings, the node's CPUs and "(under 100 MB for both tools)" added. The README and
doc/BENCHMARK-DirecTag.md use it with the run names kept in the last sentence (O1 and Q1, with their peak memory).

The two runs are O1 (PXD000001, 6,103 MGF blocks; 86.5 MiB against DirecTag's 84.0 MiB at 32 threads; both 84.0 MiB
at 128 threads) and Q1 (PXD069532, 11,509 blocks; 69 and 75 MiB against 63 MiB at 32 and 128 threads). No other
qualifier of §7.6 applies: DirecTag read every MGF, no class has a median wall-time ratio below 2× at any thread
count, FASTag was faster in every cell, no DirecTag cell reached the 3 h limit, the B2 ratio is below the 1.5×
threshold and the sensitivity check did not move the 128-thread median (below).

DirecTag/FASTag ratios, median (range over the runs), from `classes.tsv` and `ratios.tsv`:

| group (runs) | wall time, 128 threads | wall time, 1 thread | peak memory, 128 threads |
|---|---|---|---|
| Orbitrap HCD (3) | 27× (3.2–38) | 4.1× (2.8–4.7) | 11× (1.0–14) |
| ion-trap CID (3) | 22× (8.6–39) | 8.2× (6.2–8.5) | 12× (5.6–14) |
| timsTOF ddaPASEF (3) | 33× (24–54) | 4.8× (4.5–4.9) | 12× (9.7–16) |
| Q-TOF (2) | 17× (2.3–32) | 6.6× (3.6–9.6) | 7.1× (0.84–13) |
| Orbitrap Astral (1, A2) | 65× | 5.0× | 14× |
| tier small, < 50,000 MGF blocks (5) | 8.6× (2.3–32) | 6.2× (2.8–9.6) | 5.6× (0.84–14) |
| tier medium (5) | 33× (24–65) | 4.9× (4.1–8.2) | 12× (9.7–16) |
| tier large, > 150,000 (2) | 46× (38–54) | 4.7× (4.7–4.8) | 13× (12–14) |
| **all 12 runs** | **29× (2.3–65)** | **4.8× (2.8–9.6)** | **12× (0.84–16)** |
| without A2 (11) | 27× (2.3–54) | 4.8× (2.8–9.6) | 12× (0.84–16) |

- **Without A2** (amendment 1, repeated by amendment 3; not part of the wording): the medians and ranges of the other
  11 runs' ratios in `ratios.tsv`, computed with the frozen rounding (two significant figures, half up).
- **Weighting check** (median of the class medians): 27× wall time and 12× peak memory at 128 threads, 5.0× wall
  time on one core.
- **8 and 32 threads**: median 12× (3.8–19) and 27× (3.6–40) wall time over the 12 runs.
- **B2** (DirecTag built from ProteoWizard 5211b18, 128 threads): 1.08× to 1.17× the wall time of 1.4.21142 on the
  12 runs (median 1.1×; `b2.tsv`), under the 1.5× that would have added a note.
- **B1** (FASTag on the mzML of O1–O3, I1–I3 and A2): 0.53× to 1.2× its MGF wall time (`b1.tsv`). DirecTag cannot
  read these mzML files, so this gives no two-tool ratio on mzML (§4).
- **Sensitivity** (§7.9): two DirecTag reps ran `contended` (below), so the cohort without busy-node repetitions drops I1
  and I3 and keeps 10 runs. Its 128-thread median wall ratio is 29×, the same as the primary one (29.477 in
  both), so the wording carries no note.
- **Tag identity** (amendment 3, decides nothing): the 247 FASTag rows of `raw.tsv` (19 warm-ups, 144 in arm A, 84 in
  arm B1) joined on (arm, id, input, threads, rep) with those of `amend1-1218` and with those of `amend2-0718`: 247
  equal `out_sha256` in each comparison, 0 different, 0 unmatched on either side. Checked before any timing column or
  summary of the session was read; only its progress log (`STATUS`, each cell's completion time) had been seen.
- **Other benchmarks of this update** (FASTag only; they decide nothing here): accuracy, site-why (without DirecTag),
  control, input formats and mzPeak speed with the 1.23.1 release asset, dax, 2026-12-15 08:07–09:53 CET, all exit 0.
  The session started at 10:07, after their end marker (`build.txt`).
- **Build** (`build.txt`): release asset `FASTag-1.23.1-linux-x64.tar.gz`, sha256 `194bfe9e…24fb` on dax, equal to
  GitHub's digest; `FASTag.bin` sha256 `d7f616b5…06d8`; version line 1.23.1 (OpenMS 3.7.0-pre-HEAD-2026-12-14). The
  release source check of amendment 3 (`srccheck_1231.py`) passed: in the checked paths v1.23.1 (4b95a906) differs from
  merge commit dc095008 only in the `project()` version line of `CMakeLists.txt` and four added lines of
  `.github/env/openms-prebuilt.sha256`. No `MALLOC_*` or `GLIBC_TUNABLES` variable was set.

### Load from other jobs during the session

**Another benchmark, 14:18:13 to about 14:22:55 CET.** Another session of this account ran 8 Sage lanes on dax (24
threads each, CPUs 0–191, 1-minute load up to about 110) while the session held the dax timing lock. The lanes were
paused at 14:22–14:23 and later ended by their owner. §3 claims dax for the whole measurement, so this is a deviation
from §3.

- **Runs it overlapped** (`raw.tsv`, `start_utc` plus `wall_s`): one counted run, DirecTag 1.4.21142 on T3 at 1 thread,
  rep 3 (CPU 8), 14:16:08–14:18:31 CET, during its last 18 s (13 % of its 143.14 s). Its gate had passed (CPUs idle,
  load 0.009 per logical CPU before and 0.051 after the run; not contended). The cell's reps took 144.08, 143.36 and
  143.14 s, so the overlapping rep is the fastest, and the cell value is rep 2's 143.36 s (amend2-0718: 143.33,
  143.04 and 142.78 s). The next run, the 5211b18 warm-up on T3, waited 275 s at the gate (14:18:32–14:23:07) and
  started on idle CPUs. No other run overlapped the window.
- **What the protocol says**: other load is gated and recorded, not prevented (§3, §6.6). The gate acts before each
  run; a run that has waited 30 min starts anyway and is marked `contended`; load before and after each run is
  recorded. The only analysis rule for such load is the sensitivity check (§7.9: reps that are contended or have a
  load above 0.5 per logical CPU after the run are dropped, and a note is added if the 128-thread median moves by more
  than 25 %); it removes nothing from the headline. No rule excludes or repeats a run that overlapped other load, the
  number of reps is fixed (§6), and a new attempt is allowed only after an abort (amendments 2 and 3); this session
  did not abort. The overlapping rep meets neither §7.9 criterion and stays in both cohorts. **The frozen
  headline stands as computed**; this deviation is reported beside it.
- **Could it change the wording?** (a check that is not preregistered) Other load can only lengthen a run, and the
  overlapping rep was already the fastest of its cell, so without the disturbance the cell value and every ratio would
  be the same. The frozen `summarize.py`, run unchanged on copies of the records in which that rep's measurements are
  replaced by those of rep 1 or of rep 2, writes the same paragraph word for word. With the rep left out, T3's cell has
  two reps and is invalid (§7.1), so T3 leaves the cohort and §7.5 gives no general wording; the other 11 runs give 27×
  (2.3–65) at 128 threads, 4.9× (2.8–9.6) on one core and 12× (0.84–16) peak memory. That change comes from removing a
  run, not from the measurement. Record: [incident-1007](incident-1007/). `incident.py` finds the runs that overlapped
  the other job (`incident.out`) and writes the three variant folders from results/amend3-1007 (`python3
  incident-1007/incident.py results/amend3-1007/raw.tsv results/amend2-0718/raw.tsv results/amend1-1218/raw.tsv <dir>`;
  their sha256 in `variants.sha256`); `run_incident_sens.sh` ran the frozen `summarize.py` of tag
  `prereg/directag-bench-2c` on each (`run_incident_sens.out`), and `out-drop/`, `out-rep1/` and `out-rep2/` hold its
  outputs.

**Other load.** Between 10:39 and 13:11 CET the CPUs of the next run or their SMT siblings were often 5 % busy or
more, and the gate held 24 runs for more than 10 s (two more waited longer than 10 s outside that period: 20 s at
10:11, and the warm-up after the Sage lanes). In all the session spent 2.8 h at the gate, against 0.6 h in
amend2-0718, where no run waited longer than 10 s. The 1-minute load recorded before and after each run stayed under
the gate's limit (at most 0.19 per logical CPU); the source of this load is not recorded. Two DirecTag reps reached the 30-minute limit and ran
`contended`, both at 32 threads: I1 rep 3 (11:09 CET; the reps took 4.76, 6.52 and 5.54 s, cell value 5.54 s) and I3
rep 1 (12:43 CET; 36.82, 36.68 and 34.61 s, cell value 36.68 s). §7.9 drops both (above). Against amend2-0718, 47 of
the 48 arm-A cells of DirecTag 1.4.21142 (the same binary) are within ±5 % (median 0.999); the exception is I1 at 32
threads, 5.54 against 4.84 s. The other records show nothing unusual: every run exited 0 with status `ok`,
`preflight.txt` passed every check, `cpusets.tsv`, `lscpu.txt` and `uname.txt` equal those of amend2-0718, and
`free.txt` shows 899 GiB free at the start.

## Result for FASTag 1.23.0 (session amend2-0718, the record of that release)

The frozen paragraph, as `summarize.py` wrote it ([HEADLINE.md](results/amend2-0718/HEADLINE.md)):

> On these 12 selected public ProteomeXchange runs (Orbitrap HCD, ion-trap CID, timsTOF ddaPASEF, Q-TOF, Orbitrap
> Astral), tagged from identical MGF files written before timing (conversion not timed), with DirecTag's settings and
> both tools on the same 128 cores of one node, the DirecTag 1.4.21142/FASTag (fastag-1.23.0) wall-time ratio was
> 2.4× (Q1) to 59× (A2) (median 27×), and the DirecTag/FASTag peak-memory ratio 0.84× (Q1) to 16× (T2) (median
> 12×). On one core the wall-time ratio was 2.9× (O1) to 9.6× (Q2) (median 4.8×). FASTag used more peak memory than
> DirecTag on O1 (threads 128), Q1 (threads 8, 32, 128).

At that release, the README and the project page shortened it under §7.6 (class list and run names dropped, no qualifier dropped):

> On 12 selected public ProteomeXchange runs from five instrument classes, tagged from identical MGF files written
> before timing (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one node, the
> DirecTag 1.4.21142/FASTag 1.23.0 wall-time ratio was 2.4× to 59× (median 27×), and the DirecTag/FASTag peak-memory
> ratio 0.84× to 16× (median 12×). On one core the wall-time ratio was 2.9× to 9.6× (median 4.8×). FASTag used more
> peak memory than DirecTag on two small runs, one at 128 threads and one at 8, 32 and 128 threads.

The two runs are O1 (PXD000001, 6,103 MGF blocks; 87 MiB against DirecTag's 84 MiB at 128 threads) and Q1
(PXD069532, 11,509 blocks; 69 MiB against 67 MiB at 8 threads, 69 and 75 MiB against 63 MiB at 32 and 128). No other
qualifier of §7.6 applies: DirecTag read every MGF, no class has a median wall-time ratio below 2× at any thread
count, FASTag was faster in every cell, no DirecTag cell reached the 3 h limit, the B2 ratio is below the 1.5×
threshold and the sensitivity check changed nothing (below).

DirecTag/FASTag ratios, median (range over the runs), from `classes.tsv` and `ratios.tsv`:

| group (runs) | wall time, 128 threads | wall time, 1 thread | peak memory, 128 threads |
|---|---|---|---|
| Orbitrap HCD (3) | 23× (3.2–35) | 4.1× (2.9–4.7) | 11× (0.97–14) |
| ion-trap CID (3) | 21× (8.1–34) | 8.2× (6.3–8.7) | 12× (5.7–13) |
| timsTOF ddaPASEF (3) | 30× (22–46) | 4.8× (4.5–4.9) | 12× (9.8–16) |
| Q-TOF (2) | 17× (2.4–32) | 6.6× (3.6–9.6) | 7.0× (0.84–13) |
| Orbitrap Astral (1, A2) | 59× | 5.0× | 14× |
| tier small, < 50,000 MGF blocks (5) | 8.1× (2.4–32) | 6.3× (2.9–9.6) | 5.7× (0.84–13) |
| tier medium (5) | 30× (22–59) | 4.9× (4.1–8.2) | 12× (9.8–16) |
| tier large, > 150,000 (2) | 41× (35–46) | 4.7× (4.7–4.8) | 13× (12–14) |
| **all 12 runs** | **27× (2.4–59)** | **4.8× (2.9–9.6)** | **12× (0.84–16)** |
| without A2 (11) | 23× (2.4–46) | 4.8× (2.9–9.6) | 12× (0.84–16) |

- **Without A2** (amendment 1; not part of the wording): the medians and ranges of the other 11 runs' ratios in
  `ratios.tsv`, computed with the frozen rounding (two significant figures, half up).
- **Weighting check** (median of the class medians): 23× wall time and 12× peak memory at 128 threads, 5.0× wall
  time on one core.
- **8 and 32 threads**: median 12× (3.8–19) and 23× (3.4–37) wall time over the 12 runs.
- **B2** (DirecTag built from ProteoWizard 5211b18, 128 threads): 1.07× to 1.17× the wall time of 1.4.21142 on the
  12 runs (median 1.1×; `b2.tsv`), under the 1.5× that would have added a note.
- **B1** (FASTag on the mzML of O1–O3, I1–I3 and A2): 0.51× to 1.1× its MGF wall time (`b1.tsv`). DirecTag cannot
  read these mzML files, so this gives no two-tool ratio on mzML (§4).
- **Sensitivity** (§7.9): the cohort without busy-node repetitions kept all 12 runs, so the wording carries no note.
- **Tag identity** (amendment 2, decides nothing): the 247 FASTag rows of `raw.tsv` joined with those of
  `amend1-1218` on (arm, id, input, threads, rep): 247 equal `out_sha256`, 0 different, 0 unmatched on either side.
  Checked before the session's timing rows and summaries were read; only its progress log (`STATUS`, each cell's
  completion time) had been seen.
- **Other benchmarks of this update** (they decide nothing here): amendment 2 placed them between its tag and the
  pre-release session and called them FASTag only. They ran there with the pre-release build (dax, 2026-12-13 21:44
  to 2026-12-14 00:07 CET: accuracy, site-why, control, input formats, mzPeak speed), and the site-why part also timed
  DirecTag 1.4.21142 on PXD047793 and PXD028735, which are not in the panel (21:49–22:43 CET). The runs with the
  release asset could only follow its publication, so they ran after the pre-release session and timed FASTag only:
  accuracy, site-why and control on 2026-12-14 07:05–07:18 CET (before this session), input formats and mzPeak speed
  11:04–12:22 CET (after it).
- **Build** (`build.txt`): release asset `FASTag-1.23.0-linux-x64.tar.gz`, sha256 `37ee6c43…c953` on dax, equal to
  GitHub's digest; `FASTag.bin` sha256 `d9978266…f01f`; version line 1.23.0. In the FASTag source the release differs
  from the pre-release build (merge commit f56f0770) only in the version line of `CMakeLists.txt`. No `MALLOC_*` or
  `GLIBC_TUNABLES` variable was set.

## Result for FASTag 1.21.6 (session amend1-1218, the record of that release)

The frozen paragraph, as `summarize.py` wrote it ([HEADLINE.md](results/amend1-1218/HEADLINE.md)):

> On these 12 selected public ProteomeXchange runs (Orbitrap HCD, ion-trap CID, timsTOF ddaPASEF, Q-TOF, Orbitrap
> Astral), tagged from identical MGF files written before timing (conversion not timed), with DirecTag's settings and
> both tools on the same 128 cores of one node, the DirecTag 1.4.21142/FASTag (fastag-1.21.6) wall-time ratio was
> 2.3× (Q1) to 59× (A2) (median 27×), and the DirecTag/FASTag peak-memory ratio 0.84× (Q1) to 14× (O3) (median
> 12×). On one core the wall-time ratio was 2.8× (O1) to 9.5× (Q2) (median 4.7×). FASTag used more peak memory than
> DirecTag on O1 (threads 128), Q1 (threads 32, 128).

At that release, the README and the project page shortened it under §7.6 (class list and run names dropped, no qualifier dropped):

> On 12 selected public ProteomeXchange runs from five instrument classes, tagged from identical MGF files written
> before timing (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one node, the
> DirecTag 1.4.21142/FASTag 1.21.6 wall-time ratio was 2.3× to 59× (median 27×), and the DirecTag/FASTag peak-memory
> ratio 0.84× to 14× (median 12×). On one core the wall-time ratio was 2.8× to 9.5× (median 4.7×). FASTag used more
> peak memory than DirecTag on two small runs, one at 128 threads and one at 32 and 128 threads.

The two runs are O1 (PXD000001, 6,103 MGF blocks; 87 MiB against DirecTag's 84 MiB) and Q1 (PXD069532, 11,509 blocks;
69 and 75 MiB against 63 MiB). No other qualifier of §7.6 applies: DirecTag read every MGF, no class has a median
wall-time ratio below 2× at any thread count, FASTag was faster in every cell, no DirecTag cell reached the 3 h limit,
the B2 ratio is below the 1.5× threshold and the sensitivity check changed nothing (below).

DirecTag/FASTag ratios, median (range over the runs), from `classes.tsv`:

| group (runs) | wall time, 128 threads | wall time, 1 thread | peak memory, 128 threads |
|---|---|---|---|
| Orbitrap HCD (3) | 24× (3.1–34) | 3.9× (2.8–4.5) | 12× (0.97–14) |
| ion-trap CID (3) | 20× (8.2–35) | 8.3× (6.1–8.3) | 12× (5.6–14) |
| timsTOF ddaPASEF (3) | 30× (22–45) | 4.6× (4.4–4.8) | 12× (10–14) |
| Q-TOF (2) | 17× (2.3–31) | 6.5× (3.5–9.5) | 7.2× (0.84–14) |
| Orbitrap Astral (1, A2) | 59× | 5.0× | 12× |
| tier small, < 50,000 MGF blocks (5) | 8.2× (2.3–31) | 6.1× (2.8–9.5) | 5.6× (0.84–14) |
| tier medium (5) | 30× (22–59) | 4.8× (3.9–8.3) | 12× (10–14) |
| tier large, > 150,000 (2) | 39× (34–45) | 4.6× (4.5–4.6) | 13× (12–14) |
| **all 12 runs** | **27× (2.3–59)** | **4.7× (2.8–9.5)** | **12× (0.84–14)** |
| without A2 (11) | 24× (2.3–45) | 4.6× (2.8–9.5) | 12× (0.84–14) |

- **Without A2** (amendment 1 commits to reporting it; not part of the wording): the medians and ranges of the other
  11 runs' ratios in `ratios.tsv`, computed with the frozen rounding (two significant figures, half up).
- **Weighting check** (median of the class medians): 24× wall time and 12× peak memory at 128 threads, 5.0× wall
  time on one core.
- **8 and 32 threads**: median 11× (3.7–18) and 23× (3.4–37) wall time over the 12 runs.
- **B2** (DirecTag built from ProteoWizard 5211b18, 128 threads): 1.06× to 1.19× the wall time of 1.4.21142 on the
  12 runs (median 1.1×; `b2.tsv`), under the 1.5× that would have added a note.
- **B1** (FASTag on the mzML of O1–O3, I1–I3 and A2): 0.58× to 1.2× its MGF wall time (`b1.tsv`). DirecTag cannot
  read these mzML files, so this gives no two-tool ratio on mzML (§4).
- **Sensitivity** (§7.9): the cohort without busy-node repetitions kept all 12 runs, and its 128-thread median did not
  move by more than 25 %, so the wording carries no note.

## Sessions

| session | when (CET) | outcome |
|---|---|---|
| [main-1216](results/main-1216/) | 2026-12-08 06:30–10:19 | COMPLETE, but **no general wording**: FASTag refused every A1 run (PXD080350, a narrow-window DIA run that the selection rule of §4 did not catch; `raw_dia`). Kept unchanged as a record. Its 11 other runs gave 24× (2.4–48) wall time at 128 threads, 4.6× (2.8–9.4) on one core and 12× (0.88–16) peak memory. |
| [amend1-1218](results/amend1-1218/) | 2026-12-08 12:18–15:31 | COMPLETE (grid check: 0 missing, extra or duplicate rows); A1 replaced by A2 (PXD061848, Orbitrap Astral DDA) under amendment 1; all 12 runs readable by both DirecTag builds and in the cohort. The 1.21.6 headline comes from this session alone; no row of main-1216 is reused. |
| [amend2-pr-0007](results/amend2-pr-0007/) | 2026-12-14 00:07–03:15 | COMPLETE (grid check: 0 missing, extra or duplicate rows); amendment 2's pre-release session: the CI build of PR #354 (head 0099fb55, merge commit f56f0770, version line 1.22.0; `build.txt`). PROVISIONAL by design; no wording is taken from it. It gave 26× (2.3–58) wall time at 128 threads, 4.8× (2.9–9.7) on one core and 12× (0.84–16) peak memory. Tag identity against amend1-1218: 247 equal, 0 different, 0 unmatched; this check ran about two minutes after the session's headline had been read, not before as amendment 2 requires (it decides nothing). |
| [amend2-0718](results/amend2-0718/) | 2026-12-14 07:19–10:19 | COMPLETE (grid check: 0 missing, extra or duplicate rows); amendment 2's release session with the v1.23.0 release asset; all 12 runs readable by both DirecTag builds and in the cohort. **The 1.23.0 headline comes from this session alone**; no row of another session is reused. |
| [amend3-1007](results/amend3-1007/) | 2026-12-15 10:07–15:17 | COMPLETE (grid check: 0 missing, extra or duplicate rows); amendment 3's release session with the v1.23.1 release asset; all 12 runs readable by both DirecTag builds and in the cohort. **The 1.23.1 headline comes from this session alone**; no row of another session is reused. Another benchmark ran on dax from 14:18 to 14:23 (see the 1.23.1 result). |

## Records (PREREG §8)

Each session folder holds the session records as the harness wrote them on dax, and the outputs of `summarize.py`.

- **Session records**: `raw.tsv` (one row per run, warm-ups included: arm, tool, build, input, threads, CPU set,
  gate wait, busy fraction and load, exit status, run status, wall, user and system time, peak RSS, spectra read,
  tag records and the tag file's sha256), `STATUS` (progress log), `COMPLETE`, `DONE`, `last.txt`,
  `grid-check.txt` (missing, extra and duplicate rows against the plan), `preflight.txt` (frozen files, binaries and
  inputs checked), `binary.sha256`, `fastag-version.txt`, `frozen-SHA256SUMS`, `runs.tsv`, `inputs.sha256` and
  `inputs.tsv` (the staged MGF and mzML files with their MGF block counts), `readability.tsv` (both DirecTag
  builds), `cpusets.tsv`, `lscpu.txt`, `uname.txt` and `free.txt`; in the amendment 2 and 3 sessions also `build.txt`
  (build digests, version line, malloc environment check and, for the release sessions, the release source check; for
  amend3-1007 also the end of the other benchmarks).
- **Outputs of `summarize.py`**: `HEADLINE.md` (the wording or why there is none, and every run's fate),
  `classes.tsv` (per class, per size tier and overall, for each thread count: n, median, range with the runs
  attaining it), `ratios.tsv` (per run and thread count), `cells.tsv` (median wall time, CPU time and peak RSS per
  arm, tool, run and thread count), `accounting.tsv` (accession, MGF blocks, readability, fate), `b1.tsv` and
  `b2.tsv`. `python3 summarize.py results/<session> <out>` (for the amendment 2 sessions with `--release-label fastag-1.23.0`,
  for amend3-1007 with `--release-label fastag-1.23.1`) rebuilds all seven, byte for byte, from the records in the
  same folder.

[staging/](staging/) holds the staging records from `data`, where `stage2.sh` ran: `STATUS` (both staging passes,
the second after amendment 1, with each run's MGF blocks), `done/` (per run: route, source file and digest, output
digests), and `logs/` (source digests, FileConverter, 7-Zip, AlphaTims and `mgf-filter` logs, the converters'
digests and versions, and the sha256 check of the copy on dax). A1's files there are from the first pass.

Not published: the MGF and mzML inputs (public deposits or files made from them; `inputs.sha256` and the source digests
identify them) and the tag files (their sha256 per run is in `raw.tsv`).
