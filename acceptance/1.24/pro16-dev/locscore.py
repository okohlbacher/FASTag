#!/usr/bin/env python3
"""Re-score FASTag's -delta_out site localization (TagRecon.cpp placeUnique, models unique/strict) per site.

usage: locscore.py delta_spectra.tsv peaks.tsv out.tsv [--tol-ppm 20] [--model strict|unique] [--cam]
Reads every gapped sample (region given, |delta| > 1e-6), re-scores each site of its region on the spectrum's
peaks and writes one row per sample: FASTag's fields, the re-scored ones (to check the re-implementation), and per
site 'residue@pos:score' (1-based peptide positions). Standard library only.
Assumptions (Dave's survey and the dev survey runs): b/y tags only, no variable modifications, no fixed terminal
label, Carbamidomethyl (C) fixed when --cam.
"""
import argparse, bisect, csv, sys

csv.field_size_limit(1 << 30)
MONO = {"G": 57.02146372, "A": 71.03711379, "S": 87.03202841, "P": 97.05276385, "V": 99.06841391,
        "T": 101.04767847, "C": 103.00918448, "L": 113.08406398, "I": 113.08406398, "N": 114.04292744,
        "D": 115.02694303, "Q": 128.05857751, "K": 128.09496302, "E": 129.04259309, "M": 131.04048463,
        "H": 137.05891186, "F": 147.06841391, "R": 156.10111103, "Y": 163.06332853, "W": 186.07931295,
        "U": 150.95363559, "O": 237.14772686}
CAM = 57.02146372
WATER = 18.0105646863
NH3 = 17.0265491015
PROTON = 1.007276466621


def load_peaks(path):
    pk = {}
    with open(path) as f:
        for line in f:
            sid, mz, _ = line.rstrip("\n").split("\t")
            pk[sid] = [float(x) for x in mz.split(",")] if mz else []
    return pk


class Scorer:
    def __init__(self, tol_ppm, cam):
        self.tol = tol_ppm * 1e-6
        self.res = dict(MONO)
        if cam:
            self.res["C"] = MONO["C"] + CAM

    def tolat(self, mz):
        return mz * self.tol

    def nearest(self, mzs, target):
        """FASTag (OpenMS findNearest(mz, tol)): the nearest peak, if within the tolerance at the target."""
        if not mzs:
            return -1
        i = bisect.bisect_left(mzs, target)
        best = -1
        for j in (i - 1, i):
            if 0 <= j < len(mzs) and (best < 0 or abs(mzs[j] - target) < abs(mzs[best] - target)):
                best = j
        return best if abs(mzs[best] - target) <= self.tolat(target) else -1

    def score(self, pep, lo, hi, d, charge, mzs, model):
        L = len(pep)
        Z = max(1, charge - 1)
        pre = [0.0]
        for c in pep:
            pre.append(pre[-1] + self.res[c.upper()])
        peak = lambda neutral, z: self.nearest(mzs, (neutral + z * PROTON) / z)
        bt = [0.0] * L
        yt = [0.0] * L
        pb0, pb1, py0, py1 = {}, {}, {}, {}
        for i in range(1, L):
            bt[i] = pre[i]
            yt[i] = pre[L] - pre[L - i] + WATER
            for z in range(1, Z + 1):
                pb0[i, z] = peak(bt[i], z); pb1[i, z] = peak(bt[i] + d, z)
                py0[i, z] = peak(yt[i], z); py1[i, z] = peak(yt[i] + d, z)
        excluded = []
        if model == "strict":
            sat = {z: [] for z in range(1, Z + 1)}
            for i in range(1, L):
                for z in range(1, Z + 1):
                    for m, ok in ((bt[i], pb0[i, z] >= 0), (yt[i], py0[i, z] >= 0)):
                        if ok:
                            sat[z] += [m - WATER, m - NH3]
            for z in sat:
                sat[z].sort()

            def is_sat(neutral, z):
                v = sat[z]
                tn = self.tolat((neutral + z * PROTON) / z) * z
                k = bisect.bisect_left(v, neutral - tn)
                return k < len(v) and v[k] <= neutral + tn
            for i in range(1, L):
                for z in range(1, Z + 1):
                    if pb1[i, z] >= 0 and is_sat(bt[i] + d, z):
                        pb1[i, z] = -1; excluded.append(f"b{i}+{z}")
                    if py1[i, z] >= 0 and is_sat(yt[i] + d, z):
                        py1[i, z] = -1; excluded.append(f"y{i}+{z}")
        scores = []
        for j in range(lo, hi + 1):
            peaks = set()
            for i in range(1, L):
                for z in range(1, Z + 1):
                    a = pb1[i, z] if j < i else pb0[i, z]
                    b = py1[i, z] if j >= L - i else py0[i, z]
                    if a >= 0: peaks.add(a)
                    if b >= 0: peaks.add(b)
            scores.append(len(peaks))
        ions = {"b0": {i: any(pb0[i, z] >= 0 for z in range(1, Z + 1)) for i in range(1, L)},
                "b1": {i: any(pb1[i, z] >= 0 for z in range(1, Z + 1)) for i in range(1, L)},
                "y0": {i: any(py0[i, z] >= 0 for z in range(1, Z + 1)) for i in range(1, L)},
                "y1": {i: any(py1[i, z] >= 0 for z in range(1, Z + 1)) for i in range(1, L)}}
        return scores, excluded, ions


def summarize(scores, lo, hi):
    best, second, pos, ties = -1, -1, -1, 0
    for k, s in enumerate(scores):
        if s > best:
            second, best, pos, ties = best, s, lo + k, 1
        else:
            if s == best:
                ties += 1
            second = max(second, s)
    ev = best - second if hi > lo else 0
    return best, pos, ties, ev


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("delta_spectra")
    ap.add_argument("peaks")
    ap.add_argument("out")
    ap.add_argument("--tol-ppm", type=float, default=20.0)
    ap.add_argument("--model", default="strict")
    ap.add_argument("--cam", action="store_true")
    a = ap.parse_args()
    pk = load_peaks(a.peaks)
    sc = Scorer(a.tol_ppm, a.cam)
    n = agree = 0
    with open(a.delta_spectra) as f, open(a.out, "w", newline="") as o:
        w = csv.writer(o, delimiter="\t")
        w.writerow(["spectrum", "peptide", "delta_full", "region", "gap_side", "flank", "charge", "loc_class",
                    "f_site_pos", "f_score", "f_ties", "f_evidence", "f_excluded", "r_site_pos", "r_score", "r_ties",
                    "r_evidence", "r_excluded", "agree", "sites", "excluded_ions", "b0", "b1", "y0", "y1"])
        for r in csv.DictReader(f, delimiter="\t"):
            if r["region"] in ("-", "") or r["spectrum"] not in pk:
                continue
            lo, hi = (int(x) - 1 for x in r["region"].split("-"))
            d = float(r["delta_full"])
            if abs(d) <= 1e-6:
                continue
            pep = r["peptide"]
            scores, exc, ions = sc.score(pep, lo, hi, d, int(r["charge"]), pk[r["spectrum"]], a.model)
            best, pos, ties, ev = summarize(scores, lo, hi)
            fsite = int(r["site_pos"]) if r["site_pos"] not in ("-", "") else -1
            ok = (best == int(r["loc_score"]) and ties == int(r["loc_ties"]) and ev == int(r["loc_evidence"])
                  and (fsite < 0 or fsite == pos + 1) and len(exc) == int(r["loc_excluded"]))
            n += 1
            agree += ok
            sites = ";".join(f"{pep[lo + k]}{lo + k + 1}:{s}" for k, s in enumerate(scores))
            fmt = lambda dct: "".join("1" if dct[i] else "0" for i in range(1, len(pep)))
            w.writerow([r["spectrum"], pep, r["delta_full"], r["region"], r["gap_side"], r["flank"], r["charge"],
                        r["loc_class"], r["site_pos"], r["loc_score"], r["loc_ties"], r["loc_evidence"],
                        r["loc_excluded"], pos + 1, best, ties, ev, len(exc), int(ok), sites, ",".join(exc),
                        fmt(ions["b0"]), fmt(ions["b1"]), fmt(ions["y0"]), fmt(ions["y1"])])
    print(f"{n} gapped samples re-scored; {agree} agree with FASTag on score, ties, evidence, site and exclusions "
          f"({agree / max(n, 1):.4f})", file=sys.stderr)


if __name__ == "__main__":
    main()
