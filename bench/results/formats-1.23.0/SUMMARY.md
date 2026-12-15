# /scratch/kohlbach/bench-1.23.0/others/formats/fastag-1.23.0/runs.tsv

- runs used: 100 (warm-ups dropped: round=0); kept disturbed: 0; attempts in the file: 100; exit code != 0: 0

| threads | format | n | median wall s | min | max | median CPU s | median sys s | median RSS MiB | rc!=0 |
|---|---|---|---|---|---|---|---|---|---|
| 128 | mgf | 5 | 0.748 | 0.744 | 0.754 | 40.34 | 4.30 | 291 | 0 |
| 128 | mzml | 5 | 0.843 | 0.761 | 0.873 | 36.88 | 2.08 | 492 | 0 |
| 128 | point | 5 | 6.017 | 5.958 | 6.679 | 105.20 | 26.08 | 2,638 | 0 |
| 128 | chunked | 5 | 8.828 | 8.362 | 10.134 | 131.92 | 28.54 | 3,455 | 0 |
| 64 | mgf | 5 | 0.832 | 0.829 | 0.852 | 33.14 | 1.69 | 296 | 0 |
| 64 | mzml | 5 | 0.878 | 0.863 | 0.906 | 30.38 | 1.57 | 645 | 0 |
| 64 | point | 5 | 5.402 | 5.315 | 5.493 | 68.94 | 7.88 | 2,661 | 0 |
| 64 | chunked | 5 | 8.088 | 7.787 | 8.206 | 100.65 | 10.31 | 3,270 | 0 |
| 32 | mgf | 5 | 1.329 | 1.308 | 1.342 | 29.86 | 1.51 | 354 | 0 |
| 32 | mzml | 5 | 1.297 | 1.286 | 1.339 | 29.66 | 1.46 | 645 | 0 |
| 32 | point | 5 | 5.156 | 5.133 | 5.641 | 52.44 | 4.67 | 2,604 | 0 |
| 32 | chunked | 5 | 7.930 | 7.685 | 8.068 | 90.15 | 4.89 | 3,123 | 0 |
| 8 | mgf | 5 | 3.768 | 3.749 | 3.783 | 28.96 | 1.27 | 359 | 0 |
| 8 | mzml | 5 | 3.814 | 3.784 | 3.833 | 29.20 | 1.44 | 639 | 0 |
| 8 | point | 5 | 7.034 | 6.949 | 7.204 | 49.67 | 3.60 | 2,485 | 0 |
| 8 | chunked | 5 | 7.997 | 7.736 | 8.367 | 69.67 | 3.49 | 3,205 | 0 |
| 1 | mgf | 5 | 28.373 | 28.271 | 28.515 | 28.77 | 1.09 | 357 | 0 |
| 1 | mzml | 5 | 28.664 | 28.576 | 28.737 | 29.22 | 1.48 | 647 | 0 |
| 1 | point | 5 | 29.890 | 29.503 | 30.325 | 37.39 | 4.59 | 2,172 | 0 |
| 1 | chunked | 5 | 30.417 | 30.291 | 30.783 | 41.01 | 4.35 | 2,219 | 0 |

## Ratios of median wall (min-wall ratio in brackets)

| threads | mgf:mzml | point:mzml | chunked:mzml | chunked:point |
|---|---|---|---|---|
| 128 | 0.89 (0.98) | 7.14 (7.82) | 10.48 (10.98) | 1.47 (1.40) |
| 64 | 0.95 (0.96) | 6.15 (6.16) | 9.21 (9.03) | 1.50 (1.47) |
| 32 | 1.02 (1.02) | 3.97 (3.99) | 6.11 (5.98) | 1.54 (1.50) |
| 8 | 0.99 (0.99) | 1.84 (1.84) | 2.10 (2.04) | 1.14 (1.11) |
| 1 | 0.99 (0.99) | 1.04 (1.03) | 1.06 (1.06) | 1.02 (1.03) |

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
