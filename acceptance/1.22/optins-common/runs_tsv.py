#!/usr/bin/env python3
"""runs.tsv (the frozen manifest) of a 1.21 opt-in preregistration (acceptance/1.22), shared. Standard library only.

usage: runs_tsv.py studies.tsv drawn.tsv controls.tsv runs.tsv

studies.tsv (also eligibility.py's input): study, truth_kind, truth, runs, raw, taxids, proteome. `truth` and `raw`
are absolute paths on the node; '{run}' in them stands for the run (an msms.txt holds every run, so its path has
none). drawn.tsv: draw.py's output (study, run, ...). controls.tsv: the fixed controls of the preregistration,
columns run, study, raw, truth_kind, truth, taxids, proteome (absolute paths).
runs.tsv: run, study, role, raw, truth_kind, truth, taxids, proteome; the drawn runs (role heldout) in drawn.tsv's
order, then the controls (role control). Every path must be absolute and every drawn study must be in studies.tsv,
else exit 2 and no runs.tsv is written. RAWs need not exist yet (they are fetched after the freeze; run_lib.sh's
preflight checks them).
"""
import csv, os, sys

COLS = ["run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome"]


def fail(msg):
    print(f"runs_tsv.py: {msg}", file=sys.stderr)
    sys.exit(2)


def read(path, need):
    with open(path, newline="") as f:
        rows = list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))
    if rows:
        miss = [c for c in need if c not in rows[0]]
        if miss:
            fail(f"{path} lacks columns {miss}")
    return rows


def absolute(row, where):
    for c in ("raw", "truth", "proteome"):
        for p in row[c].split("|"):
            if not os.path.isabs(p):
                fail(f"{where}: {c} is not absolute: {p}")


def main(argv):
    if len(argv) != 4:
        fail(__doc__)
    studies_p, drawn_p, controls_p, out = argv
    studies = {s["study"]: s for s in read(studies_p, ["study", "truth_kind", "truth", "raw", "taxids", "proteome"])}
    rows = []
    for d in read(drawn_p, ["study", "run"]):
        s = studies.get(d["study"])
        if s is None:
            fail(f"drawn study {d['study']} is not in {studies_p}")
        if "{run}" not in s["raw"]:
            fail(f"{studies_p}: raw of {d['study']} has no '{{run}}'")
        r = {"run": d["run"], "study": d["study"], "role": "heldout", "raw": s["raw"].replace("{run}", d["run"]),
             "truth_kind": s["truth_kind"], "truth": s["truth"].replace("{run}", d["run"]), "taxids": s["taxids"],
             "proteome": s["proteome"]}
        absolute(r, d["run"]); rows.append(r)
    for c in read(controls_p, ["run", "study", "raw", "truth_kind", "truth", "taxids", "proteome"]):
        r = dict(c, role="control")
        absolute(r, c["run"]); rows.append(r)
    if not rows:
        fail("no rows")
    with open(out, "w", newline="") as f:
        w = csv.DictWriter(f, COLS, delimiter="\t", lineterminator="\n", extrasaction="ignore")
        w.writeheader(); w.writerows(rows)
    print(f"{out}: {sum(r['role'] == 'heldout' for r in rows)} held-out rows, "
          f"{sum(r['role'] == 'control' for r in rows)} controls", file=sys.stderr)


if __name__ == "__main__":
    main(sys.argv[1:])
