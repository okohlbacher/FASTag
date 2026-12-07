# site-why-1.21.3: FASTag 1.21.3 against DirecTag 1.4.21142

Measured on 2026-12-07 (13:08 to 14:17 CET) on **dax** (2x AMD EPYC 9654, 384 logical CPUs, 2.3 TB RAM,
node-local NVMe), with the protocol of [site-why-1.14.0](../site-why-1.14.0/RESULT.md) and
[site-why-1.15.0](../site-why-1.15.0/RESULT.md). **Both tools were re-run**: the 1.14.0 and 1.15.0 records are from
ibminode05 (1x AMD EPYC 7763), which another job had claimed, and times do not carry over between nodes. DirecTag's
tags do not depend on the node, so its PXD000001 accuracy (88.69% / 98.62%, 2026-09-07) is kept.

- FASTag 1.21.3: release asset `FASTag-1.21.3-linux-x64.tar.gz`, sha256 `2251a1fd…0a65`, which matches the GitHub
  release digest; `FASTag.bin` sha256 `cd5902c6…b90e3` (`binary.sha256`, `release.sha256`).
- DirecTag 1.4.21142: `/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag`, the binary of the 1.14.0
  record, `LC_ALL=C`, the rank-sum cache copied into each run directory.
- Inputs: the same files as the 1.14.0 and 1.15.0 records, copied from ibminode05 `/scratch`; every sha256 matches
  (`INPUTS.tsv`, `inputs.sha256`). The two timed inputs are derived files that are not publicly deposited; their raw
  `.d` sources are on PRIDE (see the 1.15.0 record).
- Harness: `site_why.sh` (and `stage.sh` for the copy and the release download); one row per run in `raw.tsv`.
- Protocol: 128 threads (of 384); each run waits until the 1-minute load per core is below 0.25 (recorded before
  each run: 0.007 to 0.045); the input is hashed first, which warms the page cache; one uncounted FASTag warm-up;
  3 reps, alternating F,D / D,F / F,D; `/usr/bin/time -v` (wall time, ru_maxrss in kB, MB = kB/1024). Tag files
  are hashed, then deleted.

```
FASTag -in X -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
       -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads 128 \
       [PXD028735 only: -acquisition_check warn]
directag -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance 0.02 -PrecursorMzTolerance 1.5 -cpus 128 X
```

## Per-run results

| tool | data | rep | wall s | maxrss kB | output |
|---|---|---|---|---|---|
| FASTag 1.21.3 | PXD047793 | 1 / 2 / 3 | 7.48 / 6.72 / 6.82 | 490,480 / 446,644 / 508,384 | 62,347,705 tags, sha `2440d7db…` (as 1.14.0 and 1.15.0), all reps |
| DirecTag | PXD047793 | 1 / 2 / 3 | 626.56 / 633.86 / 622.31 | 71,711,376 / 71,622,496 / 71,646,844 | read 3,086,644 spectra; 60,579,051 non-empty lines each (sha256 differs between reps) |
| FASTag 1.21.3 (warn) | PXD028735 | 1 / 2 / 3 | 10.72 / 10.76 / 10.76 | 1,491,904 / 1,498,048 / 1,485,760 | 864,815 tags, sha `1a8913d0…` (as 1.14.0 and 1.15.0), all reps |
| DirecTag | PXD028735 | 1 / 2 / 3 | 389.47 / 388.60 / 387.07 | 146,732 / 153,588 / 150,348 | `Read 0 spectra with 0 peaks`, exit 0 |

Warm-ups: FASTag PXD047793 6.87 s, PXD028735 10.68 s.

## Medians

| data | FASTag 1.21.3 | DirecTag 1.4.21142 | ratio |
|---|---|---|---|
| PXD047793 (timsTOF diaTracer pseudo-DDA, 24.7 GB) | 6.82 s, 479 MB | 626.56 s, 69,968 MB (70.0 GB) | 92x faster, 146x less memory |
| PXD028735 (raw diaPASEF, 32.3 GB) | 10.76 s, 1,457 MB | 388.60 s, read 0 spectra | DirecTag returns no tags |

## Old vs new (page)

| row | 1.15.0 (ibminode05, FASTag 2026-11-18, DirecTag 2026-11-15) | 1.21.3 (dax, both 2026-12-07) |
|---|---|---|
| PXD047793 FASTag | 7.13 s, 544 MB | 6.82 s, 479 MB |
| PXD047793 DirecTag | 732.69 s, 70.3 GB | 626.56 s, 70.0 GB |
| PXD047793 ratio | 103x faster, 129x less memory | 92x faster, 146x less memory |
| PXD028735 FASTag | 7.70 s, 1,305 MB, 864,815 tags | 10.76 s, 1,457 MB, 864,815 tags |
| PXD028735 DirecTag | 479.90 s, 0 spectra | 388.60 s, 0 spectra |
| PXD000001 rank-1 / top 50 (matched) | 90.91 / 98.62 vs DirecTag 88.69 / 98.62 | unchanged (same tag file) |

## Control: 1.15.0 and 1.21.3 on the same node

The ratio fell because DirecTag runs 14% faster on dax than on ibminode05 (626.56 against 732.69 s), and because FASTag 1.21.3 is slower than
1.15.0. To separate the two, `control2.sh` ran the 1.15.0 release (`FASTag-1.15.0-linux-x64.tar.gz`, sha256
`804d5168…872c`, digest OK), the 1.21.3 release, and 1.21.3 with the run probes switched off
(`-uniform_tolerance -complement_window 0.02Da`), interleaved, on dax at the same settings and protocol (one warm-up,
5 counted reps each; load per core 0.06 to 0.22; `control2.tsv`). All three write byte-identical tags on both files.

| data | 1.15.0 | 1.21.3 | 1.21.3, probes off |
|---|---|---|---|
| PXD047793 | 5.07 s, 473 MB | 6.65 s, 485 MB | 6.33 s, 468 MB |
| PXD028735 (warn) | 4.68 s, 1,135 MB | 10.71 s, 1,475 MB | 4.65 s, 1,163 MB |

- **PXD028735: the whole difference is the probes.** Since 1.15.5 a run with `-fragment_tolerance_unit Da` and no
  complement option measures its complement window on a 500-spectrum probe (`auto`), and the per-analyser tolerance
  (default since 1.15.5, a flag since 1.21) draws an ion-trap probe. On raw diaPASEF frames (about 24,000 peaks per
  MS2) these probes cost about 6 s and 340 MB; the probe finds too few complement pairs and falls back to 0.02 Da, so
  the tags are unchanged. With the probes off 1.21.3 equals 1.15.0.
- **PXD047793: the probes explain 0.3 s of the 1.6 s.** The remaining ~1.3 s (+25%) is not explained by this record;
  it lies in the releases between 1.15.0 and 1.21.3 (not bisected).
- The first control (`control.sh`, `control1.tsv`) ran 1.15.0 alone (PXD028735 4.68 s, PXD047793 5.21 s); its
  probes-off variant used the option spelling removed in 1.21 (`-tolerance_by_analyzer off`) and exited 6.

## PXD000001 accuracy

At the matched settings and 128 threads FASTag 1.21.3 writes 181,963 tags, sha256 `fcdd1822…bfc32`, the same file
as 1.14.0 and 1.15.0, so the scores are those of the 1.15.0 record: rank-1 **90.91%**, top 5 97.91%, top 50
**98.62%** (`tools/pxd000001_truth.py`, 2,254 Mascot PSMs at 1% FDR). DirecTag 1.4.21142 at the same settings:
88.69% and 98.62% (2026-09-07, [doc/BENCHMARK-DirecTag.md](../../../doc/BENCHMARK-DirecTag.md)). Accuracy at FASTag's
defaults and on timsTOF and Astral runs: [accuracy-1.21.3](../accuracy-1.21.3/RESULT.md).
