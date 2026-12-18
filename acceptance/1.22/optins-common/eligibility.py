#!/usr/bin/env python3
"""Eligibility of candidate runs from the authors' files only (no RAW), shared by the 1.21 opt-in preregistrations
(acceptance/1.22). Standard library only. Runs the frozen truth readers of common.py, so a study whose files the
readers cannot map fails here, before the freeze, not after it.

usage: eligibility.py studies.tsv eligibility.tsv [--analyzer ITMS|FTMS] [--fragmentation CID|HCD|any]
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
  (d) every passing PSM maps to a scan (the reader raises otherwise: the run is ineligible, reason recorded).
A study whose msms.txt or parameter files cannot be read (none fetched, or none placed by postfreeze.py) is one row,
run '*', eligible 0 (reason a,b,c,d), the error recorded (r1h of PREREG-extension-ppm-stop, 2026-12-18; before, the
script stopped with a traceback): the draw then takes the next reserve.
"""
import csv, os, sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common as C  # noqa: E402

SHARE, FLOOR = 0.90, 300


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


def main(argv):
    spec, out = argv[0], argv[1]
    analyzer = argv[argv.index("--analyzer") + 1] if "--analyzer" in argv else "ITMS"
    frag = (argv[argv.index("--fragmentation") + 1] if "--fragmentation" in argv else "CID").upper()
    with open(spec) as f:
        studies = list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))
    rows = []
    for st in studies:
        kind, truth = st["truth_kind"], st["truth"]
        if kind == "msms":
            try:
                shares, has = msms_shares(truth, analyzer, frag)
                fdr = C.maxquant_psm_fdr(os.path.dirname(truth))
            except (OSError, KeyError, ValueError, csv.Error, C.Invalid) as e:
                rows.append({"study": st["study"], "run": "*", "kind": kind, "truth_scans": 0, "share_a": "",
                             "psm_fdr": "", "a": 0, "c": 0, "error": f"study unreadable: {e!r}"})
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
    for r in rows:
        r["b"] = int(r["truth_scans"] >= FLOOR)
        r["d"] = int(not r["error"])
        r["eligible"] = int(r["a"] and r["b"] and r["c"] and r["d"])
        r["reason"] = ",".join(k for k in "abcd" if not r[k]) or "ok"
    cols = ["study", "run", "eligible", "reason", "kind", "truth_scans", "share_a", "psm_fdr", "a", "b", "c", "d", "error"]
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
