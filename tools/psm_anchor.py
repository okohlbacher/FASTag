#!/usr/bin/env python3
"""Make a PSM estimate v2 calibration table from a few searched runs of your own lab (an anchor).

    python3 tools/psm_anchor.py --class FTMS --base data/digest/psm_calibration_v2.tsv \\
        --run run1.census.tsv run1.ids.tsv --run run2.census.tsv run2.ids.tsv -o my_psm_calibration.tsv

Then:  FASTag -in new_run.mzML -out tags.tsv -qc_out qc.tsv -qc_psm_calibration my_psm_calibration.tsv

Why: the shipped calibration's level does not carry over between labs (the preregistered held-out test of v1,
output/mzqc/RESULT-qc-validation.md, overestimated new projects by 40-160 % while ranking runs within a class well).
Rates refitted on runs of the same lab, instrument and method remove most of that offset. Development check (the
v1 study's test runs, now development data; leave one run out within a project, 34 runs from 12 projects): median
error 18 % instead of 82 % for the shipped v2 table on the same runs, Spearman 0.88; on a 20-run HeLa series
anchored on 1-3 runs, 3-7 % instead of 30 % (CompRef series: 10-11 %, as unanchored).
The worst cases were projects where an anchor or the predicted run had failed: anchor on good, typical runs.

Inputs per anchor run:
  census  FASTag's -census TSV of the run (columns spectrum, n_peaks, best_evalue; any FASTag version with them).
  ids     the spectra a search identified at your FDR: a Sage results.sage.tsv(.gz) (rank-1 targets with
          spectrum_q <= --fdr), or any TSV with a column `scan` (scan numbers) or `spectrum` (native ids), one row
          per identified spectrum.
Spectra are joined by scan number (native id scan=N, a Bruker precursor=N, or index=N).

Output: the base table with the --class row replaced: p_tagged, p_untagged, p_sparse from the anchor runs (tagged =
best tag E <= 0.01, near-empty = fewer than the base row's sparse_peaks peaks), the factor --factor (default 2.8,
see below), validated 0, and the base row's QC limits. Other classes
are dropped unless --keep-other-classes. The table records its anchor runs in `# anchor:` lines and its version
`anchor-<class>-<n>runs-<checksum>`.

--factor: the anchored estimate's 90 % interval factor. Default 2.8: the 90th percentile of the anchored error in the
development check above (median x/1.2, 80th percentile x/1.8). A lab with enough runs of its own should set it from
those.
"""
import argparse
import csv
import gzip
import hashlib
import io
import os
import re
import sys

TAG_EVALUE = 0.01


def opener(path):
    return gzip.open(path, "rt", newline="") if path.endswith(".gz") else open(path, newline="")


def scan_key(s):
    s = s.strip()
    if s.isdigit():
        return int(s)
    for pat in (r"precursor=(\d+)", r"scan=(\d+)", r"index=(\d+)"):
        m = re.search(pat, s)
        if m:
            return int(m.group(1))
    return None


def read_ids(path, fdr):
    ids = set()
    with opener(path) as f:
        r = csv.DictReader(f, delimiter="\t")
        cols = set(r.fieldnames or [])
        sage = {"scannr", "rank", "label", "spectrum_q"} <= cols
        if not sage and not ({"scan", "spectrum"} & cols):
            sys.exit(f"{path}: no column scan or spectrum, and not a Sage results file")
        for row in r:
            if sage:
                if row["rank"] != "1" or row["label"] != "1" or float(row["spectrum_q"]) > fdr:
                    continue
                k = scan_key(row["scannr"])
            else:
                k = scan_key(row["scan"] if "scan" in cols else row["spectrum"])
            if k is not None:
                ids.add(k)
    return ids


def read_census(path, ids, sparse_peaks):
    """Counts (n_tagged, y_tagged, n_untagged, y_untagged, n_sparse, y_sparse, joined) over the census MS2 rows."""
    c = [0] * 7
    with opener(path) as f:
        r = csv.DictReader(f, delimiter="\t")
        for need in ("spectrum", "n_peaks", "best_evalue"):
            if need not in (r.fieldnames or []):
                sys.exit(f"{path}: not a FASTag census (no column {need})")
        for row in r:
            k = scan_key(row["spectrum"])
            y = 1 if k is not None and k in ids else 0
            c[6] += y
            be = row["best_evalue"]
            tagged = be != "" and float(be) <= TAG_EVALUE
            if int(row["n_peaks"]) < sparse_peaks:
                c[4] += 1
                c[5] += y
            elif tagged:
                c[0] += 1
                c[1] += y
            else:
                c[2] += 1
                c[3] += y
    return c


def read_table(path):
    comments, rows = [], []
    with open(path, newline="") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if line.startswith("#"):
                comments.append(line)
            elif line:
                rows.append(line.split("\t"))
    return comments, rows[0], rows[1:]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--class", dest="cls", required=True, choices=["FTMS", "ITMS", "timsTOF"])
    ap.add_argument("--base", required=True, help="a v2 table (data/digest/psm_calibration_v2.tsv)")
    ap.add_argument("--run", nargs=2, action="append", metavar=("CENSUS", "IDS"), required=True)
    ap.add_argument("--fdr", type=float, default=0.01, help="Sage spectrum_q cut-off (default 0.01)")
    ap.add_argument("--factor", type=float, default=2.8)
    ap.add_argument("--min-spectra", type=int, default=100,
                    help="fewest tagged and untagged MS2 the anchor runs need (default 100 each)")
    ap.add_argument("--keep-other-classes", action="store_true")
    ap.add_argument("-o", "--out", required=True)
    a = ap.parse_args(argv)
    if a.factor < 1:
        sys.exit("--factor must be >= 1")
    comments, head, rows = read_table(a.base)
    col = {h: i for i, h in enumerate(head)}
    for need in ("class", "p_tagged", "p_untagged", "p_sparse", "sparse_peaks", "factor", "validated"):
        if need not in col:
            sys.exit(f"{a.base}: not a v2 table (no column {need})")
    base = [r for r in rows if r[col["class"]] == a.cls]
    if not base:
        sys.exit(f"{a.base}: no class {a.cls}")
    sparse_peaks = int(base[0][col["sparse_peaks"]])
    total = [0] * 7
    lines = []
    for census, ids_path in a.run:
        ids = read_ids(ids_path, a.fdr)
        c = read_census(census, ids, sparse_peaks)
        if ids and c[6] == 0:
            sys.exit(f"{census}: none of the {len(ids)} identified spectra of {ids_path} is in the census "
                     "(another run, or scan numbers that do not match?)")
        total = [x + y for x, y in zip(total, c)]
        lines.append(f"# anchor: {os.path.basename(census)} + {os.path.basename(ids_path)}: MS2 {c[0] + c[2] + c[4]}, "
                     f"identified {c[6]}, tagged {c[0]} ({c[1]} identified), untagged {c[2]} ({c[3]}), "
                     f"near-empty {c[4]} ({c[5]})")
    if total[0] < a.min_spectra or total[2] < a.min_spectra:
        sys.exit(f"too few spectra: {total[0]} tagged and {total[2]} untagged MS2 (need {a.min_spectra} each)")
    p_t, p_u = total[1] / total[0], total[3] / total[2]
    p_s = total[5] / total[4] if total[4] else 0.0
    row = list(base[0])
    row[col["p_tagged"]], row[col["p_untagged"]], row[col["p_sparse"]] = f"{p_t:.6f}", f"{p_u:.6f}", f"{p_s:.6f}"
    row[col["factor"]], row[col["validated"]] = f"{a.factor:.6g}", "0"
    if "source" in col:
        row[col["source"]] = f"anchor: {len(a.run)} run(s) of the user's lab; QC limits from {os.path.basename(a.base)}"
    keep = [r for r in rows if r[col["class"]] != a.cls] if a.keep_other_classes else []
    body = "\t".join(head) + "\n" + "\n".join("\t".join(r) for r in [row] + keep) + "\n"
    digest = hashlib.sha256(("\n".join(lines) + body).encode()).hexdigest()[:8]
    out = io.StringIO()
    out.write(f"# FASTag PSM estimate calibration, anchored (tools/psm_anchor.py) on {len(a.run)} searched run(s) of "
              f"class {a.cls}; base table {os.path.basename(a.base)}.\n")
    out.write("# Holds for runs like the anchors (same lab, instrument, method and database); not validated.\n")
    for l in lines:
        out.write(l + "\n")
    out.write(f"# version: anchor-{a.cls}-{len(a.run)}runs-{digest}\n")
    out.write(body)
    with open(a.out, "w", newline="") as f:
        f.write(out.getvalue())
    print(f"{a.out}: {a.cls} p_tagged {p_t:.4f} p_untagged {p_u:.4f} p_sparse {p_s:.4f} from {len(a.run)} run(s)")


if __name__ == "__main__":
    main()
