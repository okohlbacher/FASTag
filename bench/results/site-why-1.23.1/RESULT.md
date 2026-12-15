# site-why-1.23.1: FASTag 1.23.1 against DirecTag 1.4.21142

Measured on **dax** (2x AMD EPYC 9654, 384 logical CPUs, 2.3 TB RAM, node-local NVMe) with the protocol of
[site-why-1.21.3](../site-why-1.21.3/RESULT.md): FASTag 1.23.1 on 2026-12-15 (08:12 to 08:14 CET). DirecTag 1.4.21142
was not run again (`DIRECTAG=0`); its rows are those of 2026-12-13 (21:49 to 22:43 CET) in
[site-why-1.23.0](../site-why-1.23.0/RESULT.md).

- FASTag 1.23.1: release asset `FASTag-1.23.1-linux-x64.tar.gz`, sha256 `194bfe9e…24fb`, equal to the GitHub
  release digest; `FASTag.bin` sha256 `d7f616b5…06d8` (`fastag-1.23.1.provenance`, `binary.sha256`).
- DirecTag 1.4.21142: the binary and rank-sum cache of site-why-1.21.3, `LC_ALL=C`; rows and log in
  [directag-2026-12-13.tsv](../site-why-1.23.0/directag-2026-12-13.tsv) and
  [directag-2026-12-13.STATUS](../site-why-1.23.0/directag-2026-12-13.STATUS).
- Inputs: the files of site-why-1.21.3; every sha256 matches (`inputs.sha256`). The two timed inputs are derived
  files that are not publicly deposited; their raw `.d` sources are on PRIDE (see
  [site-why-1.15.0](../site-why-1.15.0/RESULT.md)).
- Harness: `site_why.sh` (with `lib.sh`; `summary.py` writes the medians); one row per run in `raw.tsv`.
- Protocol: 128 threads (of 384); each run waits until the 1-minute load per core is below 0.25; the input is hashed
  first, which warms the page cache; one uncounted FASTag warm-up; 3 reps; `/usr/bin/time -v` (wall time, ru_maxrss
  in kB, MiB = kB/1024). Tag files are compared with those of site-why-1.21.3, then deleted. No run was disturbed.

```
FASTag -in X -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
       -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads 128 \
       [PXD028735 only: -acquisition_check warn]
directag -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance 0.02 -PrecursorMzTolerance 1.5 -cpus 128 X
```

## Per-run results

| tool | data | rep | wall s | maxrss kB | output |
|---|---|---|---|---|---|
| FASTag 1.23.1 | PXD047793 | 1 / 2 / 3 | 5.46 / 5.54 / 5.63 | 505,040 / 508,112 / 514,260 | 62,347,705 tags, the tag file of 1.21.3, all reps |
| DirecTag (2026-12-13) | PXD047793 | 1 / 2 / 3 | 665.36 / 623.02 / 658.80 | 71,564,496 / 71,721,640 / 71,531,852 | read 3,086,644 spectra; 60,579,051 non-empty lines each |
| FASTag 1.23.1 (warn) | PXD028735 | 1 / 2 / 3 | 4.54 / 4.60 / 4.63 | 1,428,480 / 1,462,272 / 1,431,552 | 864,815 tags, the tag file of 1.21.3, all reps |
| DirecTag (2026-12-13) | PXD028735 | 1 / 2 / 3 | 386.92 / 387.71 / 388.65 | 151,712 / 151,776 / 152,248 | `Read 0 spectra with 0 peaks`, exit 0 |

Warm-ups: FASTag PXD047793 5.52 s, PXD028735 4.62 s. PXD000001 at the same settings (accuracy only, not timed):
181,963 tags, the tag file of 1.21.3.

## Medians

| data | FASTag 1.23.1 (2026-12-15) | DirecTag 1.4.21142 (2026-12-13) | ratio DirecTag/FASTag |
|---|---|---|---|
| PXD047793 (timsTOF diaTracer pseudo-DDA, 24.7 GB) | 5.54 s, 496 MiB | 658.80 s, 69,887 MiB (68.2 GiB) | 119x wall time, 141x peak memory |
| PXD028735 (raw diaPASEF, 32.3 GB) | 4.60 s, 1,398 MiB | 387.71 s, read 0 spectra | DirecTag returns no tags |

DirecTag's own time on this node varies between sessions: 626.56 s on PXD047793 on 2026-12-07
(site-why-1.21.3) and 658.80 s on 2026-12-13, 5 % apart, so the ratio is given with the date of each tool's run. With
the 2026-12-07 time the wall-time ratio would be 113x.
