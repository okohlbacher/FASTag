#!/usr/bin/env python3
"""Validate a -qc_merge mzQC file (and its -qc_merge_tsv) with pymzqc and recompute its set metrics.

    mzqc_set_check.py <merged.mzQC> <compare.tsv> <input.mzQC>...

  - pymzqc's syntax check against the mzQC schema tagged v1.0.0 and its semantic check: no ERROR, no WARNING;
  - the runQualities are the inputs' runQualities, in order, equal as JSON apart from a label or inputFile name
    -qc_merge had to make unique (each such change must be listed by the caller's log; here: names are unique);
  - one setQuality: its inputFiles are every run's, in order; FASTag is its analysisSoftware; its metrics are,
    for every MS: accession that is a single number in some run, the five-number summary of those runs' values
    computed here independently (numpy's default quantile = R type 7), with the first run's unit, name and
    definition, and no other; the file's description names the five numbers;
  - the comparison TSV: header accession, name, unit, the run labels, n, min, q1, median, q3, max; one row per
    set metric, the run values as the runQualities hold them and the five numbers as the set holds them.
Run it with the pinned environment of test/mzqc-validator-requirements.txt (as test/mzqc_check.py, whose CV
download and schema retry it uses). Exit 0 when everything holds, 1 otherwise.
"""
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mzqc_check  # noqa: E402  (patches pymzqc's CV loading: one download, pinned sha256)
from mzqc.MZQCFile import JsonSerialisable  # noqa: E402
from mzqc.SemanticCheck import SemanticCheck  # noqa: E402


def single(m):
    v = m.get("value")
    return v if isinstance(v, (int, float)) and not isinstance(v, bool) else None


def main():
    if len(sys.argv) < 4:
        sys.stderr.write(__doc__)
        return 2
    merged, tsv, inputs = sys.argv[1], sys.argv[2], sys.argv[3:]
    errs = []
    text = open(merged, encoding="utf-8").read()
    res = mzqc_check.syntax_checker().validate(text)["schema validation"]
    if not (isinstance(res, list) and res[-1] == "success" and len(res) == 2):
        errs.append(f"schema v1.0.0: {res}")
    sc = SemanticCheck(mzqc_obj=JsonSerialisable.from_json(text), file_path=merged)
    sc.validate()
    for cat, issues in sc.items():
        for i in issues:
            if i.severity in ("ERROR", "WARNING"):
                errs.append(f"semantic {cat}: {i._to_string()}")
            else:
                print(f"  {os.path.basename(merged)}: {i._to_string()}")

    doc = json.loads(text)["mzQC"]
    runs = doc.get("runQualities", [])
    want = []
    for p in inputs:
        want += json.load(open(p, encoding="utf-8"))["mzQC"]["runQualities"]
    if len(runs) != len(want):
        errs.append(f"{len(runs)} runQualities, the inputs hold {len(want)}")
    for k, (a, b) in enumerate(zip(runs, want)):
        a2, b2 = json.loads(json.dumps(a)), json.loads(json.dumps(b))
        for x in (a2, b2):
            x["metadata"]["label"] = ""
            for f in x["metadata"]["inputFiles"]:
                f["name"] = ""
        if a2 != b2:
            errs.append(f"runQuality {k} differs from the input's (beyond label and inputFile name)")
    labels = [r["metadata"]["label"] for r in runs]
    sets = doc.get("setQualities", [])
    if len(sets) != 1:
        errs.append(f"{len(sets)} setQualities")
        return report(errs)
    s = sets[0]
    if len(set(labels + [s["metadata"]["label"]])) != len(labels) + 1:
        errs.append(f"labels not unique: {labels} + {s['metadata']['label']}")
    files = [f for r in runs for f in r["metadata"]["inputFiles"]]
    if s["metadata"]["inputFiles"] != files:
        errs.append("the set's inputFiles are not every run's, in order")
    sw = s["metadata"]["analysisSoftware"]
    if not sw or sw[0].get("accession") != "MS:1003399" or sw[0].get("value") != "FASTag":
        errs.append(f"set analysisSoftware {sw}")

    order, unit = [], {}
    for r in runs:
        for m in r["qualityMetrics"]:
            if m["accession"].startswith("MS:") and single(m) is not None and m["accession"] not in unit:
                order.append(m["accession"])
                unit[m["accession"]] = m.get("unit")
    expect = []
    for acc in order:
        vals = []
        for r in runs:
            m = next((m for m in r["qualityMetrics"] if m["accession"] == acc and single(m) is not None), None)
            vals.append(None if m is None else m["value"])
        fin = [float(v) for v in vals if v is not None and math.isfinite(float(v))]
        if fin:
            q = np.quantile(np.array(fin), [0.25, 0.5, 0.75])
            expect.append((acc, vals, [min(fin), *q.tolist(), max(fin)], len(fin)))
    got = s["qualityMetrics"]
    if [m["accession"] for m in got] != [e[0] for e in expect]:
        errs.append(f"set metrics {[m['accession'] for m in got]} != {[e[0] for e in expect]}")
    for m, (acc, vals, five, n) in zip(got, expect):
        v = m.get("value")
        if not (isinstance(v, list) and len(v) == 5 and all(abs(a - b) <= 1e-12 * max(1.0, abs(b)) for a, b in zip(v, five))):
            errs.append(f"{acc}: {v} != {five}")
        if m.get("unit") != unit[acc]:
            errs.append(f"{acc}: unit {m.get('unit')} != {unit[acc]}")
        first = next(m2 for r in runs for m2 in r["qualityMetrics"] if m2["accession"] == acc and single(m2) is not None)
        if m.get("description") != first.get("description") or m.get("name") != first.get("name"):
            errs.append(f"{acc}: name or description is not the runs' (the CV's)")

    if "five-number summary" not in doc.get("description", ""):
        errs.append("the file's description does not say what the set metrics are")
    lines = [l.rstrip("\n").split("\t") for l in open(tsv, encoding="utf-8")]
    head = ["accession", "name", "unit"] + labels + ["n", "min", "q1", "median", "q3", "max"]
    if not lines or lines[0] != head:
        errs.append(f"TSV header {lines[0] if lines else None} != {head}")
    if len(lines) - 1 != len(got):
        errs.append(f"TSV has {len(lines) - 1} rows, the set {len(got)} metrics")
    for row, m, (acc, vals, five, n) in zip(lines[1:], got, expect):
        if row[0] != acc or row[1] != m["name"]:
            errs.append(f"TSV row {row[:2]} != {acc} {m['name']}")
            continue
        for k, v in enumerate(vals):
            cell = row[3 + k]
            if v is None or not math.isfinite(float(v)):
                ok = cell == "n/a"
            else:
                ok = float(cell) == float(v) and (not isinstance(v, int) or cell == str(v))
            if not ok:
                errs.append(f"TSV {acc} run {labels[k]}: {cell} != {v}")
        tail = row[3 + len(labels):]
        if tail[0] != str(n) or [float(x) for x in tail[1:]] != [float(x) for x in m["value"]]:
            errs.append(f"TSV {acc}: {tail} != n {n} and {m['value']}")
    return report(errs)


def report(errs):
    for e in errs:
        print(f"mzqc_set_check: {e}", file=sys.stderr)
    print(f"mzqc_set_check: {'ok' if not errs else str(len(errs)) + ' problems'}")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
