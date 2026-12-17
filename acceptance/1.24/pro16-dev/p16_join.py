#!/usr/bin/env python3
"""Pro+16 blind spot, step 1: join Sage closed P+16 PSMs with FASTag's survey samples (delta_spectra.tsv).

usage: p16_join.py sage_closed.tsv delta_spectra.tsv out_prefix
Sage: rank-1 target PSMs at spectrum_q <= 0.01. A P+16 PSM carries P[+15.99...] in its peptide.
Writes <out>.joined.tsv (one row per Sage PSM with the FASTag sample, if any) and prints a funnel.
"""
import csv, re, sys
from collections import Counter

csv.field_size_limit(1 << 30)
MOD = re.compile(r"([A-Z])\[([+-]\d+\.\d+)\]")
OX = 15.9949


def strip(p):
    return re.sub(r"\[[^\]]*\]", "", p)


def mods(p):
    """[(0-based index in the stripped peptide, residue, mass)] of every bracketed modification."""
    out, i = [], 0
    k = 0
    while k < len(p):
        c = p[k]
        if c == "[":
            j = p.index("]", k)
            out.append((i - 1, p[k - 1], float(p[k + 1:j])))
            k = j + 1
            continue
        i += 1
        k += 1
    return out


def fold(s):
    return s.replace("I", "L")


def main():
    sage_f, ds_f, outp = sys.argv[1:4]
    psms = []
    with open(sage_f) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["label"] != "1" or float(r["spectrum_q"]) > 0.01 or r.get("rank", "1") != "1":
                continue
            psms.append(r)
    ds = {}
    with open(ds_f) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            ds[r["spectrum"]] = r
    n_all = len(psms)
    p16 = []
    for r in psms:
        ms = mods(r["peptide"])
        var = [(i, a, m) for i, a, m in ms if not (a == "C" and abs(m - 57.0215) < 0.01)]
        pox = [(i, a, m) for i, a, m in var if a == "P" and abs(m - OX) < 0.01]
        if pox:
            p16.append((r, var, pox))
    print(f"Sage rank-1 target PSMs at q<=0.01: {n_all}; P+16 PSMs: {len(p16)}")
    rows, cnt = [], Counter()
    for r, var, pox in p16:
        seq = strip(r["peptide"])
        net = sum(m for _, _, m in var)
        only = len(var) == 1
        has_mw = any(c in "MW" for c in seq)
        s = ds.get(r["scannr"])
        o = {
            "scan": r["scannr"], "sage_peptide": r["peptide"], "seq": seq, "len": len(seq),
            "p_index": pox[0][0], "n_var": len(var), "net_var": f"{net:.4f}", "single_P16": int(only),
            "has_M_or_W": int(has_mw), "sage_charge": r["charge"], "hyperscore": r["hyperscore"],
            "sampled": int(s is not None),
        }
        cnt["p16"] += 1
        cnt["single" if only else "multi"] += 1
        if s is not None:
            cnt["sampled"] += 1
            same_pep = fold(s["peptide"]) == fold(seq)
            d = float(s["delta"]) if s["delta"] not in ("", "-") else 0.0
            same_shift = abs(d - net) <= 0.02
            o.update({
                "f_peptide": s["peptide"], "same_peptide": int(same_pep), "f_delta": s["delta"],
                "same_shift": int(same_shift), "row": s["row"], "tag": s["tag"], "f_pos": s["pos"],
                "orientation": s["orientation"], "gap_side": s["gap_side"], "flank": s["flank"],
                "region": s["region"], "site": s["site"], "site_pos": s["site_pos"], "localized": s["localized"],
                "loc_class": s["loc_class"], "loc_evidence": s["loc_evidence"], "loc_score": s["loc_score"],
                "loc_ties": s["loc_ties"], "loc_excluded": s["loc_excluded"], "obs_class": s["obs_class"],
                "f_charge": s["charge"], "charge_source": s["charge_source"], "interp": s["interp"],
            })
            if same_pep and same_shift:
                cnt["matched"] += 1
                cnt["loc:" + s["loc_class"]] += 1
        rows.append(o)
    keys = []
    for o in rows:
        for k in o:
            if k not in keys:
                keys.append(k)
    with open(outp + ".joined.tsv", "w", newline="") as f:
        w = csv.DictWriter(f, keys, delimiter="\t", restval="")
        w.writeheader()
        w.writerows(rows)
    for k, v in sorted(cnt.items()):
        print(f"{k}\t{v}")


if __name__ == "__main__":
    main()
