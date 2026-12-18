#!/usr/bin/env python3
"""Eligibility of candidate runs from the authors' files only (no RAW), shared by the 1.21 opt-in preregistrations
(acceptance/1.22). Standard library only. Runs the frozen truth readers of common.py, so a study whose files the
readers cannot map is ineligible before any RAW is fetched (before the freeze, or, for an option whose run.sh sets
OPTINS_POSTFREEZE_TAG, in postfreeze.py's post-tag step).

usage: eligibility.py studies.tsv eligibility.tsv [--analyzer ITMS|FTMS] [--fragmentation CID|HCD|any]
                      [--raw-list author-files.tsv]
(MaxQuant labels Orbitrap HCD as 'CID' in some versions (PXD066863, Exploris 480): an Orbitrap study passes
--fragmentation any and relies on the analyzer.)

studies.tsv: study, truth_kind (msms|mzid|tabb), truth, runs (more columns are ignored here; runs_tsv.py reads
raw, taxids, proteome)
  msms: truth = the msms.txt path (its directory holds parameters.txt or mqpar.xml); runs = '*' (every 'Raw file')
        or a comma list.
  mzid: truth = one mzid per run, '{run}' in the path stands for the run (an MGF likewise after '|');
        runs = comma list of run names (from PRIDE's file list).
  tabb: D. Tabb's per-run tables (development data only: the dry runs' stand-in studies), '{run}' as for mzid;
        the analyzer is decided post-fetch, the reader applies q <= 0.01.
Rules (each one a column; eligible = all hold):
  (a) analyzer/fragmentation: msms: >= 90 % of the run's PSMs have 'Mass analyzer' = --analyzer and
      'Fragmentation' = --fragmentation; mzid: not decidable from the files: 'post-fetch' (the scorer's -qc_out
      check decides after the RAW fetch, outcome-blind);
  (b) >= 300 truth scans after the reader's filters;
  (c) the authors' PSM FDR <= 0.01: msms from parameters.txt/mqpar.xml; mzid: passThreshold present (the
      threshold the authors applied is the file's); recorded;
  (d) every passing PSM maps to a scan (the reader raises otherwise: the run is ineligible, reason recorded);
  (e) only with --raw-list (r1i of PREREG-extension-ppm-stop, 2026-12-18): the run's RAW is in the study's frozen
      PRIDE file list (fetchlist.py's author-files.tsv, rows of kind 'raw': a file whose name is the run plus '.raw',
      the extension in any case). Without --raw-list there is no column e (the output is as before).
A study whose msms.txt or parameter files cannot be read (none fetched, none placed by postfreeze.py, an empty or
truncated table) is one row, run '*', eligible 0 (reason a,b,c,d[,e]), the error recorded (r1h; before, the script
stopped with a traceback): the draw then takes the next reserve. A run whose rows the reader cannot parse (an empty
or non-integer 'Scan number', a truncated row) is ineligible by (d), the error recorded (r1i).
"""
import csv, os, sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common as C  # noqa: E402

SHARE, FLOOR = 0.90, 300
# Errors of the data, not of this script: a missing or unreadable file (OSError, UnicodeDecodeError), a missing
# column (KeyError, C.Invalid), an empty table (TypeError: no header), a truncated row (TypeError, AttributeError: a
# missing cell is None), a non-number (ValueError), a malformed table (csv.Error).
DATA_ERRORS = (OSError, KeyError, ValueError, TypeError, AttributeError, csv.Error, C.Invalid)


def msms_shares(path, analyzer, frag):
    n, a = Counter(), Counter()
    with C.opn(path) as f:
        rd = csv.DictReader(f, delimiter="\t")
        has = {c: c in rd.fieldnames for c in ("Mass analyzer", "Fragmentation")}
        for r in rd:
            if r.get("Reverse") == "+":
                continue
            raw = r["Raw file"]; n[raw] += 1
            ok = (not has["Mass analyzer"] or r["Mass analyzer"].strip().upper() == analyzer) and \
                 (frag == "ANY" or not has["Fragmentation"] or r["Fragmentation"].strip().upper() == frag)
            a[raw] += ok
    return {k: a[k] / n[k] for k in n}, has


def raw_list(path):
    """study -> the run names of its RAWs in fetchlist.py's author-files.tsv (kind 'raw': '<run>.raw', any case)."""
    out = defaultdict(set)
    with open(path, newline="") as f:
        for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if r["kind"] == "raw" and r["file"].lower().endswith(".raw"):
                out[r["study"]].add(r["file"][:-4])
    return out


def main(argv):
    spec, out = argv[0], argv[1]
    analyzer = argv[argv.index("--analyzer") + 1] if "--analyzer" in argv else "ITMS"
    frag = (argv[argv.index("--fragmentation") + 1] if "--fragmentation" in argv else "CID").upper()
    raws = raw_list(argv[argv.index("--raw-list") + 1]) if "--raw-list" in argv else None
    with open(spec) as f:
        studies = list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))
    rows = []
    for st in studies:
        kind, truth = st["truth_kind"], st["truth"]
        if kind == "msms":
            try:
                shares, has = msms_shares(truth, analyzer, frag)
                fdr = C.maxquant_psm_fdr(os.path.dirname(truth))
            except DATA_ERRORS as e:
                rows.append({"study": st["study"], "run": "*", "kind": kind, "truth_scans": 0, "share_a": "",
                             "psm_fdr": "", "a": 0, "c": 0, "e": 0, "error": f"study unreadable: {e!r}"})
                continue
            if frag == "ANY":
                has["Fragmentation"] = True
            runs = sorted(shares) if st["runs"] == "*" else st["runs"].split(",")
            for run in runs:
                r = {"study": st["study"], "run": run, "kind": kind}
                try:
                    T = C.truth({"truth_kind": "msms", "truth": truth, "run": run})
                    r["truth_scans"] = len(T); r["error"] = ""
                except C.Invalid as e:
                    r["truth_scans"] = 0; r["error"] = str(e)
                except DATA_ERRORS as e:
                    r["truth_scans"] = 0; r["error"] = f"unreadable rows: {e!r}"
                if raws is not None:
                    r["e"] = int(run in raws.get(st["study"], ()))
                r["share_a"] = f"{shares.get(run, 0):.3f}" + ("" if all(has.values()) else " (columns missing)")
                r["psm_fdr"] = "" if fdr is None else fdr
                r["a"] = int(all(has.values()) and shares.get(run, 0) >= SHARE)
                r["c"] = int(fdr is not None and fdr <= 0.01)
                rows.append(r)
        elif kind in ("mzid", "tabb"):
            for run in st["runs"].split(","):
                p = truth.replace("{run}", run)
                r = {"study": st["study"], "run": run, "kind": kind, "share_a": "post-fetch", "a": 1,
                     "psm_fdr": "passThreshold" if kind == "mzid" else "q<=0.01"}
                try:
                    T = C.truth({"truth_kind": kind, "truth": p, "run": run})
                    r["truth_scans"] = len(T); r["error"] = ""; r["c"] = 1
                except (C.Invalid, OSError, ValueError) as e:
                    r["truth_scans"] = 0; r["error"] = repr(e); r["c"] = 0
                rows.append(r)
        else:
            raise SystemExit(f"unknown truth_kind {kind}")
    keys = "abcde" if raws is not None else "abcd"
    for r in rows:
        r["b"] = int(r["truth_scans"] >= FLOOR)
        r["d"] = int(not r["error"])
        if raws is not None:
            r.setdefault("e", int(r["run"] in raws.get(r["study"], ())))
        r["eligible"] = int(all(r[k] for k in keys))
        r["reason"] = ",".join(k for k in keys if not r[k]) or "ok"
    cols = ["study", "run", "eligible", "reason", "kind", "truth_scans", "share_a", "psm_fdr", *keys, "error"]
    with open(out, "w", newline="") as f:
        w = csv.DictWriter(f, cols, delimiter="\t", lineterminator="\n", extrasaction="ignore")
        w.writeheader(); w.writerows(rows)
    by = defaultdict(lambda: [0, 0])
    for r in rows:
        by[r["study"]][0] += 1; by[r["study"]][1] += r["eligible"]
    for s, (n, e) in by.items():
        print(f"{s}: {e} of {n} runs eligible")


if __name__ == "__main__":
    main(sys.argv[1:])
