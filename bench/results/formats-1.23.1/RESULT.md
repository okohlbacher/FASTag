# formats-1.23.1: one run as MGF, mzML and mzPeak, FASTag 1.23.1

Measured on 2026-12-15 (08:22 to 08:42 CET) on **dax** (2x AMD EPYC 9654, 384 logical CPUs, node-local NVMe) with
the FASTag 1.23.1 release asset (`fastag-1.23.1.provenance`: sha256 equal to the GitHub digest, `FASTag.bin`
`d7f616b5…06d8`), with the inputs and protocol of [formats-1.23.0](../formats-1.23.0/RESULT.md).

- Run: PXD064064 `1st_DDA_phospho_0_4` (Orbitrap HCD, 166,697 spectra) in four containers (`inputs.sha256`): the
  mzML (OpenMS FileConverter), the same run as point and as chunked mzPeak (mzpeak-convert 0.18.0), and an MGF of
  its MS2 written from the mzML by `mzml_to_mgf.py` (untimed; `large.mgf.log`). The MGF was written again for this
  run and has the same sha256 as that of formats-1.23.0 (`large.mgf.sha256`).
- Settings: FASTag's defaults, 128, 64, 32, 8 and 1 threads.
- Protocol (`formats.sh`): per thread count 5 rounds of one run per format, the order rotated each round; one
  uncounted warm-up per file; every run under the node's timing lock after a busy-CPU check; wall time around
  `/usr/bin/time -v`; output on NVMe, hashed, then deleted. `runs.tsv` has one row per run, `SUMMARY.md` the medians
  (`cells.py`). 100 counted runs, none disturbed, all exit 0.
- Tags: mzML, point and chunked mzPeak write the same file (md5 `a9d5b31d`) in every run; the MGF's tags are the
  same once the spectrum id column is cut. Both digests are those of formats-1.23.0.

Median wall time in seconds, and the ratio to mzML:

| threads | MGF | mzML | point mzPeak | chunked mzPeak | point:mzML | chunked:mzML |
|---|---|---|---|---|---|---|
| 128 | 0.651 | 0.693 | 1.033 | 1.084 | 1.49 | 1.57 |
| 64 | 0.744 | 0.706 | 1.019 | 1.048 | 1.44 | 1.48 |
| 32 | 1.087 | 1.098 | 1.442 | 1.388 | 1.31 | 1.26 |
| 8 | 3.773 | 3.785 | 4.155 | 4.147 | 1.10 | 1.10 |
| 1 | 28.267 | 28.503 | 26.473 | 26.534 | 0.93 | 0.93 |

Median peak memory at 128 threads: MGF 282 MiB, mzML 486 MiB, point mzPeak 2,525 MiB, chunked mzPeak 2,483 MiB.
