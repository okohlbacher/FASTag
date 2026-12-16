#!/usr/bin/env python3
"""PREREG-census-mirror-check: truth-only check of a manifest before the freeze (acceptance/1.22), DRAFT.

usage: truthcheck.py runs.tsv

Reads the truth tables only, through the scorer's own readers (common.truth, score.ursgal_mods, score.prefix_sets),
never a FASTag output. Per held-out run: truth scans (>= 300, the draw's rule), scans the scorer could not score
(a residue outside the mass table, an unknown Ursgal modification; the scorer refuses a run above 5 % of its
identified rows), the Ursgal modification names and the title prefix. Exit 1 on any problem.
"""
import os, sys
from collections import Counter

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import score as S  # noqa: E402

C = S.C


def main():
    runs = C.load_manifest(sys.argv[1], S.COLS, {"heldout": None, "nofasta": None})
    bad = 0
    print("run\tstratum\ttruth_kind\ttruth_scans\tunscorable\tmods")
    for r in runs:
        if r["role"] != "heldout":
            continue
        T = C.truth(r)
        um = S.ursgal_mods(r["truth"], r["run"]) if r["truth_kind"] == "ursgal" else {}
        uns, names = 0, Counter()
        for s, (pep, _) in T.items():
            if any(c not in S.MASS for c in pep) or (r["truth_kind"] == "ursgal" and um.get(s, 0) is None):
                uns += 1
                continue
            S.prefix_sets(pep, r["label"], r["stratum"], um.get(s) if r["truth_kind"] == "ursgal" else None)
            for _, m in (um.get(s) or []):
                names[round(m, 3)] += 1
        ok = len(T) >= 300 and uns <= 0.05 * len(T)
        bad += not ok
        print(f"{r['run']}\t{r['stratum']}\t{r['truth_kind']}\t{len(T)}\t{uns}\t"
              f"{dict(names) if names else ''}\t{'' if ok else 'PROBLEM'}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
