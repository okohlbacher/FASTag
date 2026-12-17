#!/usr/bin/env python3
"""MSFragger open-search localization of +15.995 (1.16 development open search, six PXD045734 runs).

usage: msf_sites.py out.tsv run1.tsv [run2.tsv ...]
Per run: target-decoy competition on expectscore (lower is better), decoys 'rev_' (all proteins decoy), q <= 0.01.
A +15.995 PSM: |massdiff - 15.9949| <= 0.02. Its MSFragger sites: the lowercase residues of best_locs (several =
tied). Writes one row per +15.995 PSM (run, scan, peptide, best_locs, sites) and prints the site distribution.
"""
import csv, os, sys
from collections import Counter

csv.field_size_limit(1 << 30)


def qvalues(rows):
    rows = sorted(rows, key=lambda r: float(r["expectscore"]))
    t = d = 0
    out = []
    for r in rows:
        dec = all(p.startswith("rev_") for p in r["proteins"].split(","))
        d += dec
        t += not dec
        out.append((r, dec, d / max(t, 1)))
    q, best = [], 1.0
    for r, dec, fdr in reversed(out):
        best = min(best, fdr)
        q.append((r, dec, best))
    return q


def main():
    out_f, runs = sys.argv[1], sys.argv[2:]
    tab, n_all = Counter(), 0
    p_tab = Counter()
    with open(out_f, "w", newline="") as o:
        w = csv.writer(o, delimiter="\t")
        w.writerow(["run", "scan", "peptide", "best_locs", "sites", "has_P", "P_in_sites", "unique_site"])
        for f in runs:
            run = os.path.basename(f)[:-4]
            rows = [r for r in csv.DictReader(open(f), delimiter="\t") if r["hit_rank"] == "1"]
            for r, dec, q in qvalues(rows):
                if dec or q > 0.01:
                    continue
                n_all += 1
                if abs(float(r["massdiff"]) - 15.9949) > 0.02:
                    continue
                bl = r["best_locs"]
                sites = [c for c in bl if c.islower()]
                pep = r["peptide"]
                has_p = "P" in pep
                pin = "p" in sites
                uniq = len(sites) == 1
                w.writerow([run, r["scannum"], pep, bl, "".join(sites), int(has_p), int(pin), int(uniq)])
                tab["psm"] += 1
                key = sites[0].upper() if uniq else ("tied:" + "".join(sorted(set(s.upper() for s in sites)))
                                                    if sites else "none")
                tab[key] += 1
                if has_p:
                    p_tab["P-containing"] += 1
                    p_tab["P among sites"] += pin
                    p_tab["P unique site"] += pin and uniq
    print(f"MSFragger PSMs at q<=0.01: {n_all}; +15.995 PSMs: {tab['psm']}")
    for k, v in tab.most_common():
        if k != "psm":
            print(f"  {k}\t{v}")
    for k, v in p_tab.items():
        print(f"{k}\t{v}")


if __name__ == "__main__":
    main()
