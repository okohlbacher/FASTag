#!/usr/bin/env python3
"""Fragment-ion observation by bond: how often a b or y ion is matched at a peptide bond, by the residues around it.

usage: bond_obs.py delta_spectra.tsv peaks.tsv [--tol-ppm 20]
Uses the exact samples (both flanks match: no gap) as unmodified peptides with Carbamidomethyl (C) fixed. A bond
k (between residues k-1 and k, 1 <= k < L) is observed when b_k or y_(L-k) is matched at a fragment charge up to the
precursor's less one (as the survey's localization). Prints the observed share for bonds after P (P-X), before P
(X-P), and all others, and per residue for the bond after it.
"""
import argparse, csv, sys
from collections import Counter

sys.path.insert(0, __import__("os").path.dirname(__file__))
from locscore import Scorer, load_peaks, WATER, PROTON  # noqa: E402

csv.field_size_limit(1 << 30)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("delta_spectra", nargs="+")
    ap.add_argument("--peaks", nargs="+", required=True)
    ap.add_argument("--tol-ppm", type=float, default=20.0)
    a = ap.parse_args()
    sc = Scorer(a.tol_ppm, True)
    tot, obs = Counter(), Counter()
    after_tot, after_obs = Counter(), Counter()
    n = 0
    for ds_f, pk_f in zip(a.delta_spectra, a.peaks):
        pk = load_peaks(pk_f)
        for r in csv.DictReader(open(ds_f), delimiter="\t"):
            if r["gap_side"] != "-" or r["spectrum"] not in pk:
                continue
            pep = r["peptide"].upper()
            L = len(pep)
            Z = max(1, int(r["charge"]) - 1)
            mzs = pk[r["spectrum"]]
            pre = [0.0]
            for c in pep:
                pre.append(pre[-1] + sc.res[c])
            n += 1
            for k in range(1, L):
                b, y = pre[k], pre[L] - pre[k] + WATER
                seen = any(sc.nearest(mzs, (m + z * PROTON) / z) >= 0 for m in (b, y) for z in range(1, Z + 1))
                left, right = pep[k - 1], pep[k]
                cls = "P-X (after P)" if left == "P" else "X-P (before P)" if right == "P" else "other"
                tot[cls] += 1
                obs[cls] += seen
                after_tot[left] += 1
                after_obs[left] += seen
    print(f"{n} exact samples")
    for c in ("P-X (after P)", "X-P (before P)", "other"):
        print(f"{c}\t{obs[c]}/{tot[c]}\t{obs[c] / max(tot[c], 1):.3f}")
    print("bond after residue X:")
    for x in sorted(after_tot, key=lambda x: after_obs[x] / after_tot[x]):
        print(f"  {x}\t{after_obs[x]}/{after_tot[x]}\t{after_obs[x] / after_tot[x]:.3f}")


if __name__ == "__main__":
    main()
