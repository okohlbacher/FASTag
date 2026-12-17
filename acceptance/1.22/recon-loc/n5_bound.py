#!/usr/bin/env python3
"""PREREG-recon-loc-neutral-loss §5 (r3e: after the freeze tag, reported only): an upper bound on N5's units from
the truth tables alone (no RAW, no FASTag run). Standard library; reads the truth with score.py's own readers.

usage: n5_bound.py runs.tsv out.tsv

runs.tsv is the scorer's manifest (columns of score.COLS). Before the staging, pass a copy whose `truth` column
points at the author files. Unenriched runs are skipped (no truth). Per run, from the truth only:
  truth_scans   scans the reader keeps (msms: PEP <= 0.01, not reverse; a scan whose PSMs disagree is dropped)
  confident     truth with one phospho site at probability >= 0.75 (library truth: every row)
  pY            confident, the site is a Y
  pY_ST         pY whose peptide also holds an S or T (a move to S/T needs one)
  units         distinct (peptide (I = L), site) of pY_ST: score.py's N5 key (run, peptide, site)
  peptides      distinct peptides of pY_ST
A unit counts in N5 only if FASTag also places that peptide in a phospho gap whose region holds the site and an
S/T (with no other modification inside it), and DET calls the site right and uniquely. So `units` bounds N5's
denominator from above; the share that qualifies is known only after the run.
"""
import csv, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # no __pycache__ next to frozen files (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(HERE, "..", "optins-common"))
import score as S  # noqa: E402
import common as C  # noqa: E402

FIELDS = ["study", "role", "run", "truth_scans", "confident", "pY", "pY_ST", "units", "peptides"]


def count(T):
    conf = [v for v in T.values() if v is not None and v[2] >= 0.75]
    py = [v for v in conf if v[0][v[1]] == "Y"]
    pst = [v for v in py if any(c in "ST" for c in v[0])]
    return dict(truth_scans=len(T), confident=len(conf), pY=len(py), pY_ST=len(pst),
                units=len({(v[0], v[1]) for v in pst}), peptides={v[0] for v in pst})


def main():
    runs_tsv, out = sys.argv[1:3]
    runs = C.load_manifest(runs_tsv, S.COLS, {k: None for k in S.ROLES})
    rows, peps = [], {}
    for r in runs:
        if r["role"] == "unenriched":
            continue
        T = (S.truth_msms(r["truth"], r["run"]) if r["truth_kind"] == "msms"
             else S.truth_library(r["truth"], r["run"]))
        c = count(T)
        peps.setdefault(r["study"], set()).update(c["peptides"])
        rows.append(dict(c, study=r["study"], role=r["role"], run=r["run"], peptides=len(c["peptides"])))
    with open(out, "w") as f:
        w = csv.DictWriter(f, delimiter="\t", fieldnames=FIELDS, lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
    for s in sorted(peps):
        x = [r for r in rows if r["study"] == s]
        print(f"{s}: runs {len(x)}, pY {sum(r['pY'] for r in x)}, pY_ST {sum(r['pY_ST'] for r in x)}, "
              f"units {sum(r['units'] for r in x)}, distinct peptides {len(peps[s])}")
    print(f"units in all: {sum(r['units'] for r in rows)} (N5 needs >= 60 that qualify)")


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, IndexError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
