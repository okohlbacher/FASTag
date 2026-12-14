# formats-1.23.0: one run as MGF, mzML and mzPeak, FASTag 1.23.0

Measured on 2026-12-14 (11:04 to 11:27 CET) on **dax** (2x AMD EPYC 9654, 384 logical CPUs, node-local NVMe) with
the FASTag 1.23.0 release asset (`fastag-1.23.0.provenance`: sha256 equal to the GitHub digest, `FASTag.bin`
`d9978266…f01f`).

- Run: PXD064064 `1st_DDA_phospho_0_4` (Orbitrap HCD, 166,697 spectra) in four containers (`inputs.sha256`): the
  mzML (OpenMS FileConverter), the same run as point and as chunked mzPeak (mzpeak-convert 0.18.0), and an MGF of
  its MS2 written from the mzML by `mzml_to_mgf.py` (untimed).
- Settings: FASTag's defaults, 128, 64, 32, 8 and 1 threads.
- Protocol (`formats.sh`): per thread count 5 rounds of one run per format, the order rotated each round; one
  uncounted warm-up per file; every run under the node's timing lock after a busy-CPU check; wall time around
  `/usr/bin/time -v`; output on NVMe, hashed, then deleted. `runs.tsv` has one row per run, `SUMMARY.md` the medians
  (`cells.py`). 100 counted runs, none disturbed, all exit 0.
- Tags: mzML, point and chunked mzPeak write the same file (md5 `a9d5b31d`) in every run; the MGF's tags are the
  same once the spectrum id column is cut.

Median wall time in seconds, and the ratio to mzML:

| threads | MGF | mzML | point mzPeak | chunked mzPeak | point:mzML | chunked:mzML |
|---|---|---|---|---|---|---|
| 128 | 0.748 | 0.843 | 6.017 | 8.828 | 7.14 | 10.48 |
| 64 | 0.832 | 0.878 | 5.402 | 8.088 | 6.15 | 9.21 |
| 32 | 1.329 | 1.297 | 5.156 | 7.930 | 3.97 | 6.11 |
| 8 | 3.768 | 3.814 | 7.034 | 7.997 | 1.84 | 2.10 |
| 1 | 28.373 | 28.664 | 29.890 | 30.417 | 1.04 | 1.06 |

Median peak memory at 128 threads: MGF 291 MiB, mzML 492 MiB, point mzPeak 2,638 MiB, chunked mzPeak 3,455 MiB.
