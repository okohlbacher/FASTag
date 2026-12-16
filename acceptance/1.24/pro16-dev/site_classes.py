#!/usr/bin/env python3
"""Pro+16 blind spot, step 2: FASTag's survey outcome for Sage single-modification PSMs, by Sage site class.

usage: site_classes.py sage.tsv run.mzML-name-or-'' delta_spectra.tsv rescore.tsv tags.tsv out_prefix [--mods M:15.9949,...]
For every rank-1 target PSM at spectrum_q <= 0.01 with exactly one variable modification (fixed CAM aside):
  - sampled / same peptide (I/L folded) and same shift (|delta - mod| <= 0.02 Da) in FASTag's survey;
  - for a matched sample: is Sage's site inside FASTag's gap region; FASTag's loc_class; is Sage's site among the
    sites with the best re-scored score (tied or unique); FASTag's site = Sage's site when localized;
  - tag check (every written tag of the spectrum, both orientations, every occurrence in Sage's peptide): a tag
    CONTRADICTS Sage's site when it covers the site (reads that residue unmodified) and both of its flanks fit the
    peptide with the whole shift on one side of the tag (20 ppm: the precursor-derived flank at the peptide's mass,
    the other at its own); it SUPPORTS when it does not cover the site and both flanks fit Sage's reading.
Writes <out>.psms.tsv and prints a table per class.
"""
import argparse, csv, re, sys
from collections import Counter, defaultdict

csv.field_size_limit(1 << 30)
MONO = {"G": 57.02146372, "A": 71.03711379, "S": 87.03202841, "P": 97.05276385, "V": 99.06841391,
        "T": 101.04767847, "C": 103.00918448 + 57.02146372, "L": 113.08406398, "I": 113.08406398,
        "N": 114.04292744, "D": 115.02694303, "Q": 128.05857751, "K": 128.09496302, "E": 129.04259309,
        "M": 131.04048463, "H": 137.05891186, "F": 147.06841391, "R": 156.10111103, "Y": 163.06332853,
        "W": 186.07931295}
WATER = 18.0105646863


def parse(p):
    """stripped sequence and [(index, residue, mass)] of the variable modifications (CAM on C dropped)."""
    seq, mods, k = [], [], 0
    nterm = 0.0
    while k < len(p):
        c = p[k]
        if c == "[":
            j = p.index("]", k)
            m = float(p[k + 1:j])
            if not seq:  # N-terminal "[+42.01]-"
                nterm += m
                k = j + 1
                if k < len(p) and p[k] == "-":
                    k += 1
                continue
            if not (seq[-1] == "C" and abs(m - 57.0215) < 0.01):
                mods.append((len(seq) - 1, seq[-1], m))
            k = j + 1
            continue
        seq.append(c)
        k += 1
    if nterm:
        mods.append((0, "^", nterm))
    return "".join(seq), mods


def fold(s):
    return s.replace("I", "L")


def tag_check(seq, site, dmod, tags, ppm=20.0):
    L = len(seq)
    pre = [0.0]
    for c in seq:
        pre.append(pre[-1] + MONO[c])
    pep_mass = pre[L] + WATER
    fs = fold(seq)
    tol = lambda m: max(m, 0.0) * ppm * 1e-6
    contra = support = 0
    alt = None  # residues where the contradicting tags put the shift (intersection)
    for t in tags:
        tg = fold(t["tag"])
        nm, cm = float(t["nterm_mass"]), float(t["cterm_mass"])
        for rev in (False, True):
            q = tg[::-1] if rev else tg
            s = fs.find(q)
            while s >= 0:
                e = s + len(q)
                db_n, db_c = pre[s], pre[L] - pre[e]
                want_n, want_c = (cm + WATER, max(0.0, nm - WATER)) if rev else (nm, cm)
                n_tol = tol(pep_mass) if not rev else tol(max(db_n, want_n))
                c_tol = tol(max(db_c, want_c)) if not rev else tol(pep_mass)
                covers = s <= site < e
                if covers:
                    for dn, dc in ((dmod, 0.0), (0.0, dmod)):
                        if abs(want_n - db_n - dn) <= n_tol and abs(want_c - db_c - dc) <= c_tol:
                            contra += 1
                            span = set(range(0, s)) if dn else set(range(e, L))
                            alt = span if alt is None else alt & span
                            break
                else:
                    dn, dc = (dmod, 0.0) if site < s else (0.0, dmod)
                    if abs(want_n - db_n - dn) <= n_tol and abs(want_c - db_c - dc) <= c_tol:
                        support += 1
                s = fs.find(q, s + 1)
    return contra, support, ("" if alt is None else "".join(seq[k] for k in sorted(alt)) or "(none)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sage")
    ap.add_argument("filename", help="Sage 'filename' to keep ('' = all)")
    ap.add_argument("delta_spectra")
    ap.add_argument("rescore")
    ap.add_argument("tags")
    ap.add_argument("out")
    ap.add_argument("--mods", default="M:15.9949,W:15.9949,P:15.9949,W:31.9898,W:3.9949,N:0.9840,Q:0.9840")
    a = ap.parse_args()
    keep = {(x.split(":")[0], round(float(x.split(":")[1]), 2)) for x in a.mods.split(",")}
    psms = []
    with open(a.sage) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["label"] != "1" or float(r["spectrum_q"]) > 0.01 or r.get("rank", "1") != "1":
                continue
            if a.filename and r["filename"] != a.filename:
                continue
            seq, mods = parse(r["peptide"])
            if len(mods) != 1:
                continue
            i, res, m = mods[0]
            if (res, round(m, 2)) not in keep:
                continue
            psms.append((r, seq, i, res, m))
    want = {r["scannr"] for r, *_ in psms}
    ds = {}
    with open(a.delta_spectra) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["spectrum"] in want:
                ds[r["spectrum"]] = r
    rs = {}
    with open(a.rescore) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["spectrum"] in want:
                rs[r["spectrum"]] = r
    tags = defaultdict(list)
    with open(a.tags) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["spectrum"] in want:
                tags[r["spectrum"]].append(r)
    out, tab = [], defaultdict(Counter)
    for r, seq, i, res, m in psms:
        cls = f"{res}{m:+.3f}"
        s = ds.get(r["scannr"])
        o = {"filename": r["filename"], "scan": r["scannr"], "class": cls, "peptide": r["peptide"], "site": i + 1}
        c = tab[cls]
        c["psms"] += 1
        con, sup, altres = tag_check(seq, i, m, tags.get(r["scannr"], []))
        o["tags_contradict"], o["tags_support"], o["tag_alt_residues"] = con, sup, altres
        o["other_ox_residues"] = sum(1 for k, x in enumerate(seq) if x in "MWYFHPC" and k != i)
        c["tag_contradicts"] += con > 0
        c["tag_supports_only"] += con == 0 and sup > 0
        if s is None:
            o["outcome"] = "not sampled"
        else:
            c["sampled"] += 1
            same = fold(s["peptide"]) == fold(seq) and abs(float(s["delta_full"] or 0) - m) <= 0.02
            if not same:
                o["outcome"] = "other peptide or shift"
            else:
                c["matched"] += 1
                lo, hi = ((int(x) - 1 for x in s["region"].split("-")) if s["region"] not in ("-", "") else (0, -1))
                inreg = lo <= i <= hi
                o.update({"region": s["region"], "gap_side": s["gap_side"], "flank": s["flank"],
                          "loc_class": s["loc_class"], "f_site_pos": s["site_pos"], "evidence": s["loc_evidence"]})
                if not inreg:
                    o["outcome"] = "site outside region"
                    c["outside_region"] += 1
                    c["outside_region_tag_contradicts"] += con > 0
                else:
                    c["in_region"] += 1
                    rr = rs.get(r["scannr"])
                    best = topset = None
                    if rr:
                        sc = {int(re.match(r"[A-Z](\d+):", x).group(1)) - 1: int(x.split(":")[1])
                              for x in rr["sites"].split(";")}
                        best = max(sc.values())
                        topset = {k for k, v in sc.items() if v == best}
                        o["site_score"], o["best_score"], o["n_top"] = sc.get(i), best, len(topset)
                    lc = s["loc_class"]
                    c["in_region_" + lc] += 1
                    loc = lc in ("fragment", "sequence")
                    if loc:
                        agree = int(s["site_pos"]) == i + 1
                        c["localized"] += 1
                        c["localized_agree"] += agree
                        o["outcome"] = "localized, " + ("same site" if agree else "other site")
                    else:
                        intop = topset is not None and i in topset
                        c["in_region_site_in_top"] += intop
                        o["outcome"] = lc + (", Sage site among the best" if intop else ", Sage site below the best")
        out.append(o)
    keys = []
    for o in out:
        for k in o:
            if k not in keys:
                keys.append(k)
    with open(a.out + ".psms.tsv", "w", newline="") as f:
        w = csv.DictWriter(f, keys, delimiter="\t", restval="")
        w.writeheader()
        w.writerows(out)
    cols = ["psms", "sampled", "matched", "outside_region", "outside_region_tag_contradicts", "in_region",
            "localized", "localized_agree", "in_region_ambiguous", "in_region_unlocalized", "in_region_site_in_top",
            "tag_contradicts", "tag_supports_only"]
    print("class\t" + "\t".join(cols))
    for cls in sorted(tab):
        print(cls + "\t" + "\t".join(str(tab[cls][k]) for k in cols))


if __name__ == "__main__":
    main()
