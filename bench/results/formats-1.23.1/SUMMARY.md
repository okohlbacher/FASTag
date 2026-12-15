# /scratch/kohlbach/bench-1.23.1/others/formats/fastag-1.23.1/runs.tsv

- runs used: 100 (warm-ups dropped: round=0); kept disturbed: 0; attempts in the file: 100; exit code != 0: 0

| threads | format | n | median wall s | min | max | median CPU s | median sys s | median RSS MiB | rc!=0 |
|---|---|---|---|---|---|---|---|---|---|
| 128 | mgf | 5 | 0.651 | 0.618 | 0.661 | 38.82 | 4.65 | 282 | 0 |
| 128 | mzml | 5 | 0.693 | 0.667 | 0.705 | 35.70 | 2.08 | 486 | 0 |
| 128 | point | 5 | 1.033 | 0.995 | 1.069 | 51.61 | 3.15 | 2,525 | 0 |
| 128 | chunked | 5 | 1.084 | 1.032 | 1.103 | 61.88 | 2.32 | 2,483 | 0 |
| 64 | mgf | 5 | 0.744 | 0.733 | 0.769 | 32.55 | 1.66 | 288 | 0 |
| 64 | mzml | 5 | 0.706 | 0.701 | 0.743 | 30.09 | 1.54 | 648 | 0 |
| 64 | point | 5 | 1.019 | 1.004 | 1.040 | 49.09 | 2.71 | 2,590 | 0 |
| 64 | chunked | 5 | 1.048 | 1.031 | 1.069 | 64.51 | 1.95 | 2,503 | 0 |
| 32 | mgf | 5 | 1.087 | 1.069 | 1.097 | 29.63 | 1.43 | 357 | 0 |
| 32 | mzml | 5 | 1.098 | 1.096 | 1.132 | 29.44 | 1.33 | 645 | 0 |
| 32 | point | 5 | 1.442 | 1.421 | 1.457 | 42.94 | 2.37 | 2,454 | 0 |
| 32 | chunked | 5 | 1.388 | 1.362 | 1.405 | 49.14 | 1.92 | 2,370 | 0 |
| 8 | mgf | 5 | 3.773 | 3.769 | 3.787 | 29.07 | 1.34 | 357 | 0 |
| 8 | mzml | 5 | 3.785 | 3.761 | 3.868 | 29.17 | 1.47 | 639 | 0 |
| 8 | point | 5 | 4.155 | 4.054 | 4.187 | 40.19 | 2.51 | 1,932 | 0 |
| 8 | chunked | 5 | 4.147 | 4.077 | 4.165 | 41.94 | 2.01 | 2,337 | 0 |
| 1 | mgf | 5 | 28.267 | 28.206 | 28.564 | 28.85 | 1.05 | 360 | 0 |
| 1 | mzml | 5 | 28.503 | 28.440 | 28.543 | 29.21 | 1.38 | 645 | 0 |
| 1 | point | 5 | 26.473 | 26.444 | 26.528 | 31.13 | 2.08 | 1,847 | 0 |
| 1 | chunked | 5 | 26.534 | 26.439 | 27.539 | 31.39 | 1.97 | 2,111 | 0 |

## Ratios of median wall (min-wall ratio in brackets)

| threads | mgf:mzml | point:mzml | chunked:mzml | chunked:point |
|---|---|---|---|---|
| 128 | 0.94 (0.93) | 1.49 (1.49) | 1.57 (1.55) | 1.05 (1.04) |
| 64 | 1.05 (1.05) | 1.44 (1.43) | 1.48 (1.47) | 1.03 (1.03) |
| 32 | 0.99 (0.98) | 1.31 (1.30) | 1.26 (1.24) | 0.96 (0.96) |
| 8 | 1.00 (1.00) | 1.10 (1.08) | 1.10 (1.08) | 1.00 (1.01) |
| 1 | 0.99 (0.99) | 0.93 (0.93) | 0.93 (0.93) | 1.00 (1.00) |

## Distinct md5 per cell and format

| threads | mgf | mzml | point | chunked |
|---|---|---|---|---|
| 128 | f51f23a1 x5 | a9d5b31d x5 | a9d5b31d x5 | a9d5b31d x5 |
| 64 | f51f23a1 x5 | a9d5b31d x5 | a9d5b31d x5 | a9d5b31d x5 |
| 32 | f51f23a1 x5 | a9d5b31d x5 | a9d5b31d x5 | a9d5b31d x5 |
| 8 | f51f23a1 x5 | a9d5b31d x5 | a9d5b31d x5 | a9d5b31d x5 |
| 1 | f51f23a1 x5 | a9d5b31d x5 | a9d5b31d x5 | a9d5b31d x5 |

## Distinct md5_cut per cell and format

| threads | mgf | mzml | point | chunked |
|---|---|---|---|---|
| 128 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 |
| 64 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 |
| 32 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 |
| 8 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 |
| 1 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 | 3f1a3d9d x5 |

Identity: -out md5 of mzml/point/chunked expected a9d5b31d3e7fd3aadc656fda4fbefb99; mgf: md5 of cut -f2- equal to mzml's (see the md5_cut table).
