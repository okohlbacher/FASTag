# accuracy-1.21.3: tag accuracy of FASTag 1.21.3 at its defaults and at DirecTag's settings

Measured on 2026-12-07 (14:02 to 14:07 CET) on dax (2x AMD EPYC 9654) with the release
`FASTag-1.21.3-linux-x64.tar.gz` (sha256 `2251a1fd…0a65`, matches the GitHub release digest), 32 threads, with the
protocol of [accuracy-1.15.0](../accuracy-1.15.0/RESULT.md): the same inputs (sha256 in `pxd000001/inputs.sha256`,
`inputs-sage.sha256`), the same Sage 0.14.7 truth runs (copied, not re-run; `sage-truth.sha256` equals the 1.15.0
values), the same scorers (`tools/pxd000001_truth.py` and the fastag-bench `accuracy` harness, unchanged between the
1.15.0 record and v1.21.3). Script: `run.sh`; config `accuracy-dax-v1213.yaml` (only the paths and `result_tag`
differ from the 1.15.0 config); table: `summarize.py` → `summary.tsv` (`python3 summarize.py . > summary.tsv`).
Settings, truth and scoring rules: as in the 1.15.0 record.

## Results

| data set | truth | setting | truth spectra | tagged | rank-1 % | top 5 % | top 50 % | any valid tag % |
|---|---|---|---|---|---|---|---|---|
| PXD000001 | Mascot | matched | 2,254 | 2,254 | 90.91 | 97.91 | 98.62 | 98.62 |
| PXD000001 | Mascot | default | 2,254 | 2,254 | **93.12** | 97.96 | 98.71 | **98.71** |
| PXD000001 | Mascot | default_samplemods | 2,254 | 2,254 | 93.35 | 97.96 | 98.71 | 98.71 |
| PXD054073 timsTOF | Sage | matched | 72,067 | 71,278 | 64.85 | 80.73 | 85.90 | 84.96 |
| PXD054073 timsTOF | Sage | default | 72,067 | 72,034 | **67.34** | 83.07 | 90.13 | **90.09** |
| PXD076528 Astral | Sage | matched | 44,015 | 43,623 | 47.97 | 60.87 | 67.09 | 66.50 |
| PXD076528 Astral | Sage | default | 44,015 | 44,003 | **53.84** | 67.39 | 79.65 | **79.63** |

## Against 1.15.0

Eight of the nine tag files are byte-identical to the 1.15.0 ones (`pxd000001/*/tags.sha256_rows`,
`harness/tags.sha256_rows.tsv`), so their scores are unchanged. The one that changed is **PXD054073 at the matched
settings**: 3,565,063 tags against 3,564,345 (+718), rank-1 64.85% against 64.70%, top 5 80.73 (80.68), top 50 85.90
(85.89), any valid tag 84.96 (84.95). Cause: since 1.15.5 a run with `-fragment_tolerance_unit Da` and no complement
option measures its complement window on the run (`-complement_window auto`); on this run it measured 0.0243 Da
instead of the fixed 0.02 Da of 1.15.0 (the run's log: "Complement tolerance (auto): measured
0.024276778552099469 Da, in force"; the 1.15.0 log has no such line). On the other runs the probe kept 0.02 Da or the window changed no tag.
`-complement_window 0.02Da` restores the 1.15.0 behaviour.

At the defaults the matched-to-default gain on PXD054073 is now +2.5 points at rank-1 (was +2.6); the PXD000001 and
PXD076528 gains are unchanged (+2.2 and +5.9).
