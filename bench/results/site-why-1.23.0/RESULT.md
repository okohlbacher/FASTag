# site-why-1.23.0: FASTag 1.23.0 against DirecTag 1.4.21142

Measured on **dax** (2x AMD EPYC 9654, 384 logical CPUs, 2.3 TB RAM, node-local NVMe) with the protocol of
[site-why-1.21.3](../site-why-1.21.3/RESULT.md): FASTag 1.23.0 on 2026-12-14 (07:10 to 07:12 CET), DirecTag
1.4.21142 on 2026-12-13 (21:49 to 22:43 CET).

- FASTag 1.23.0: release asset `FASTag-1.23.0-linux-x64.tar.gz`, sha256 `37ee6c43…c953`, equal to the GitHub
  release digest; `FASTag.bin` sha256 `d9978266…f01f` (`fastag-1.23.0.provenance`, `binary.sha256`).
- DirecTag 1.4.21142: the binary and rank-sum cache of site-why-1.21.3 (the harness checks the cache's sha256),
  `LC_ALL=C`. Its rows (`directag-2026-12-13.tsv`, `directag-2026-12-13.STATUS`) are from the run of 2026-12-13,
  in which it alternated with a pre-release build of 1.23.0 (F,D / D,F / F,D); that build's rows are not used here.
- Inputs: the files of site-why-1.21.3; every sha256 matches (`inputs.sha256`). The two timed inputs are derived
  files that are not publicly deposited; their raw `.d` sources are on PRIDE (see
  [site-why-1.15.0](../site-why-1.15.0/RESULT.md)).
- Harness: `site_why.sh` (with `lib.sh`; `summary.py` writes the medians); one row per run in `raw.tsv`.
- Protocol: 128 threads (of 384); each run waits until the 1-minute load per core is below 0.25; the input is hashed
  first, which warms the page cache; one uncounted FASTag warm-up; 3 reps; `/usr/bin/time -v` (wall time, ru_maxrss
  in kB, MB = kB/1024). Tag files are compared with those of site-why-1.21.3, then deleted.

```
FASTag -in X -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
       -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads 128 \
       [PXD028735 only: -acquisition_check warn]
directag -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance 0.02 -PrecursorMzTolerance 1.5 -cpus 128 X
```

## Per-run results

| tool | data | rep | wall s | maxrss kB | output |
|---|---|---|---|---|---|
| FASTag 1.23.0 | PXD047793 | 1 / 2 / 3 | 5.48 / 5.36 / 5.49 | 511,172 / 508,100 / 505,028 | 62,347,705 tags, the tag file of 1.21.3, all reps |
| DirecTag | PXD047793 | 1 / 2 / 3 | 665.36 / 623.02 / 658.80 | 71,564,496 / 71,721,640 / 71,531,852 | read 3,086,644 spectra; 60,579,051 non-empty lines each |
| FASTag 1.23.0 (warn) | PXD028735 | 1 / 2 / 3 | 4.58 / 4.55 / 4.53 | 1,410,048 / 1,431,552 / 1,443,840 | 864,815 tags, the tag file of 1.21.3, all reps |
| DirecTag | PXD028735 | 1 / 2 / 3 | 386.92 / 387.71 / 388.65 | 151,712 / 151,776 / 152,248 | `Read 0 spectra with 0 peaks`, exit 0 |

Warm-ups: FASTag PXD047793 5.40 s, PXD028735 4.61 s. PXD000001 at the same settings (accuracy only, not timed):
181,963 tags, the tag file of 1.21.3.

## Medians

| data | FASTag 1.23.0 (2026-12-14) | DirecTag 1.4.21142 (2026-12-13) | ratio DirecTag/FASTag |
|---|---|---|---|
| PXD047793 (timsTOF diaTracer pseudo-DDA, 24.7 GB) | 5.48 s, 496 MB | 658.80 s, 69,887 MB (69.9 GB) | 120x wall time, 141x peak memory |
| PXD028735 (raw diaPASEF, 32.3 GB) | 4.55 s, 1,398 MB | 387.71 s, read 0 spectra | DirecTag returns no tags |

DirecTag's own time on this node varies between sessions: 626.56 s on PXD047793 on 2026-12-07
(site-why-1.21.3) and 658.80 s on 2026-12-13, 5 % apart, so the ratio is given with the date of each tool's run.
