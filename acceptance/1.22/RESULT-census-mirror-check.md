# RESULT: PREREG census-mirror-check (`-census_mirror_check`, #207)

**INVALID, in both executions. No endpoint was scored, and the protocol's decision rule gives no keep/remove
decision.** The frozen scorer stopped at a per-run validity check (PREREG §5.1) on the held-out run DT_M2105_416
(stratum F, PXD037803, the authors' trypsin CSV): 15 identified rows with a `res_cover`, 2 of them with a right tag
(13 %; the rule requires at least 25 % in a run with at least 10 such rows). The rerun from scratch that §6 prescribes
for an INVALID execution reproduced it, and every FASTag output byte for byte. `-census_mirror_check` is unchanged:
still an opt-in, not removed. What happens next is the owner's decision (below).

| What | Value |
|---|---|
| Preregistration | `PREREG-census-mirror-check.md` r3f, frozen as the annotated tag `prereg/census-mirror-1` on 7bb7afef (2026-12-18, 02:43 CET); owner decisions 2026-12-17 Q1–Q6, 2026-12-18 Q7 (a) |
| Freeze list | `census-mirror/FROZEN.sha256`, 600 files (sha256 9c1f5938…e961): FASTag 1.24.1 release tree, manifest, reserves, `draw.log`, 14 scripts, 44 RAWs, 28 Tabb tables, 2 PXD037803 CSVs, FASTA |
| Binary | FASTag 1.24.1 linux-x64 (`FASTag-1.24.1-linux-x64.tar.gz`, sha256 90490c10…a282), dax `/scratch/kohlbach/prereg-census-mirror-1/opt/FASTag/FASTag` |
| Command | `run.sh /scratch/kohlbach/prereg-census-mirror-1/opt/FASTag/FASTag /scratch/kohlbach/prereg-census-mirror-1/code/acceptance/1.22/census-mirror/runs.tsv /scratch/kohlbach/prereg-census-mirror-1/run1 8` (dax; `CENSUS_MIRROR_DEV`, `CENSUS_MIRROR_DEV_SIBLINGS`, `OPTINS_DRY_RUN` unset) |
| Execution 1 (`run1`) | 2026-12-18 02:43:34 CET: `freeze verified`; after the freeze the draw reproduced `runs.tsv`, `reserves.tsv` and `draw.log` byte for byte and the truth check passed (02:44:52); preflight 100 jobs; all 100 FASTag jobs exit 0 (02:46:55); `score.py` exit 2: **INVALID** |
| Execution 2 (`run2`, §6 rerun from scratch) | 02:49:11–02:52:24 CET, the same steps and the same INVALID; `inputs.sha256` and `postfreeze.sha256` identical to run1's; all 576 FASTag output and `rc` files of the 100 jobs byte-identical to run1's (logs and timings excluded) |
| Timing | median 9.8 s per job (16 threads, 8 lanes), at most 13.2 s |
| Evidence | dax `/scratch/kohlbach/prereg-census-mirror-1/` (`run1/`, `run2/`, all outputs kept); `output/w1216-prereg-census-mirror/heldout-run/` (STATUS, score.log, inputs and post-freeze hashes, post-freeze draw and truth check, job logs, output hash lists; no RAW, no census) |

Scorer message (`run1/score.log`, `run2/score.log`, the only line):
`INVALID input: Invalid('DT_M2105_416: 15 identified rows, 2 with a right tag (join or mod model)')`

## Endpoints

| gate | verdict | value |
|---|---|---|
| E1 benefit | not scored | – |
| E2 invariants | not scored | – |
| E3 harm | not scored | – |
| E4 fold precision | not scored | – |
| NC1 inert | not scored | – |
| **overall** | **INVALID** | no `result.json` |

The scorer stops at the first INVALID and writes no `result.json`. It reads the manifest in order (held-out C, F, T,
then the no-FASTA controls): the manifest counts, the 12 C runs and the 8 F runs before DT_M2105_416 passed its
checks; the 7 later F runs, the 16 T runs and the 6 no-FASTA controls were not reached. No gate value was computed or
seen. DT_M2105_416 is the trypsin candidate with the fewest truth scans (424 in `draw.log`; the other nine trypsin
candidates have 11,025–21,968). Why its tags rarely place right was not examined: that would need further reads of
held-out outputs or PXD037803 files outside the protocol.

## What the protocol's decision rule says

- §6: "INVALID executions are rerun from scratch; a reader failure uses the reserve rule (§3)." The rerun was made
  and is INVALID for the same reason (FASTag's outputs are deterministic). This is not a reader failure (every job
  exit 0, both arms), and §3's reserve rule applies only "before any census output is opened", which the scorer has
  now done.
- §6's keep/remove rule needs a verdict: all gates pass → the option stays opt-in; any gate fails, or E1/E4 not
  decidable → `-census_mirror_check` is removed. An INVALID execution is neither, so **the frozen protocol reaches no
  keep/remove decision.** No default was changed and nothing was removed.

## For the owner

Any way forward is a dated amendment made after held-out census outputs were opened (only the scorer's one INVALID
line and the OFF-arm checks behind it were seen; no ON comparison, no gate value). The options, as facts, not a
recommendation:
- replace DT_M2105_416 by its group's first reserve (`reserves.tsv`: trypsin DT_M2105_463), which extends §3's reserve
  rule beyond reader failures; the reserve's RAW must be fetched and hashed in the amendment;
- change the per-run validity rule (for example its minimum of 10 rows), which changes a rule after its outcome on
  held-out data is known;
- take the INVALID as the test not passed, which is the owner's rule of 2026-12-08 ("removal if it fails") read
  broadly; §6 as written does not say it.
