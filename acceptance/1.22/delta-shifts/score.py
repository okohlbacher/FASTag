#!/usr/bin/env python3
"""Scores PREREG-delta-shifts (acceptance/1.22): held-out runs of PXD000865, 1.21.3 (before) vs the frozen candidate (after).

usage: score.py <runs.tsv> <before root> <after root> <authors PSMs csv> <out.json>

runs.tsv: run, role (enriched | unenriched | labelfree). Each root holds <run>/{delta.tsv, delta_counts.tsv,
massgap.tsv, delta_spectra.tsv}. Standard library only; deterministic. Prints the per-run measures and the gates.
"""
import csv
import json
import math
import re
import statistics
import sys
from collections import defaultdict

C13 = 1.0033548378
DEAM = 0.984016
CAP = 0.00967
LADDER = (3, 5, 10, 20)          # ShiftCompose::Settings::parent_ladder
SELECT = (0.90, 0.95, 1.05, 1.10)  # ShiftCompose::Settings::fake_steps (the rule's own control)
CHANCE_LIMIT = 0.10
GATE_STEPS = (0.85, 0.875, 1.125, 1.15)  # the gate's fake steps, disjoint from SELECT
AA = dict(G=57.02146372, A=71.03711379, S=87.03202841, P=97.05276385, V=99.06841391, T=101.04767847, C=160.03064878,
          L=113.08406398, I=113.08406398, N=114.04292744, D=115.02694303, Q=128.05857751, K=128.09496302,
          E=129.04259309, M=131.04048491, H=137.05891186, F=147.06841391, R=156.10111103, Y=163.06332853,
          W=186.07931295)


def read_tsv(p):
    with open(p, newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def kv(p):
    with open(p) as f:
        next(f)
        return dict(line.rstrip("\n").split("\t", 1) for line in f)


def pepmass(p):
    return sum(AA.get(c, 0.0) for c in p) + 18.0105646837


def wilson_low(k, n, z=1.96):
    if n == 0:
        return None
    p = k / n
    return (p + z * z / (2 * n) - z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))) / (1 + z * z / n)


def port_rows(after_rows, samples):
    """The rows as ShiftCompose reads them (without the Unimod-name veto): delta, spectra, flank, tolerance."""
    masses = defaultdict(list)
    for s in samples:
        masses[s["row"]].append(pepmass(s["peptide"]))
    out = []
    for r in after_rows:
        m = masses.get(r["delta"], [])
        ref = statistics.median(m) if m else 0.0
        gapped = 0 if abs(float(r["delta"])) <= 1e-6 else int(r["spectra"])
        out.append(dict(delta=float(r["delta"]), n=int(r["spectra"]), prec=int(r["precursor_flank"]), gapped=gapped,
                        tol=1e-5 * ref, key=r["delta"]))
    return out


def group(rows, unit, parent_min):
    """ShiftCompose's isotope grouping at one step (13C or fake) and parent minimum: {variant: (parent, step)}."""
    n = len(rows)
    order = sorted(range(n), key=lambda i: (-rows[i]["n"], rows[i]["delta"], i))
    rank = {i: k for k, i in enumerate(order)}
    alt = DEAM * unit / C13
    link = {}
    for k, v in enumerate(order):
        V = rows[v]
        if V["gapped"] == 0 or V["prec"] != V["gapped"]:
            continue
        cap = min(V["tol"], CAP)
        best = None
        for st in (1, 2):
            for p in range(n):
                P = rows[p]
                if p == v or rank[p] >= k or p in link or P["n"] < parent_min:
                    continue
                off = V["delta"] - P["delta"]
                e = off - st * unit
                if abs(e) > cap or not all(abs(e) < abs(off - (st * unit - d * (unit - alt))) for d in range(1, st + 1)):
                    continue
                key = (abs(e), -P["n"], P["delta"])
                if best is None or key < best[0]:
                    best = (key, p, st)
        if best:
            link[v] = (best[1], best[2])
    return link


def grouped(rows, link):
    return sum(rows[i]["n"] for i in link)


def ladder(rows):
    """The parent minimum the chance control chooses (0 = grouping off) and that grouping."""
    for pm in LADDER:
        link = group(rows, C13, pm)
        real = grouped(rows, link)
        chance = max(grouped(rows, group(rows, st, pm)) for st in SELECT)
        if real > 0 and chance <= CHANCE_LIMIT * real:
            return pm, link
    return 0, {}


def massgap_peaks(rows, window=0.02, min_bin=2, min_spectra=20, min_share=0.005):
    """Digest::detectGaps' peaks (row indices), in detection order."""
    hist = [i for i, r in enumerate(rows) if r["n"] >= min_bin]
    placed = sum(rows[i]["n"] for i in hist)
    bins = sorted(hist, key=lambda i: (rows[i]["delta"], rows[i]["n"]))
    claimed, peaks = set(), []
    thr = max(min_spectra, min_share * placed)
    for k in sorted(range(len(bins)), key=lambda k: -rows[bins[k]]["n"]):
        i = bins[k]
        if i in claimed or abs(rows[i]["delta"]) <= window:
            continue
        d = rows[i]["delta"]
        mem = [j for j in bins if j not in claimed and d - window <= rows[j]["delta"] <= d + window]
        claimed.update(mem)
        nn = sum(rows[j]["n"] for j in mem)
        dd = sum(rows[j]["delta"] * rows[j]["n"] for j in mem) / nn
        if nn >= thr and abs(dd) > 2 * window:
            peaks.append(mem)
    return peaks


def authors(path, runs):
    """Per run: scan -> {phospho, nphos} of the best (lowest q) PSM at q <= 0.01; scans with discordant phospho calls dropped."""
    best = defaultdict(dict)
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            if r["Rawfile"] not in runs:
                continue
            try:
                q = float(r["q_value"])
            except ValueError:
                continue
            if q > 0.01:
                continue
            s, ph = int(r["Scan"]), "Phospho@" in r["Variable modifications"]
            b = best[r["Rawfile"]]
            disc = s in b and (b[s]["disc"] or b[s]["phospho"] != ph)
            if s not in b or q < b[s]["q"]:
                b[s] = dict(q=q, phospho=ph, nphos=r["Variable modifications"].count("Phospho@"), disc=disc)
            else:
                b[s]["disc"] = disc
    return {run: {s: v for s, v in b.items() if not v["disc"]} for run, b in best.items()}


def measure(run, bdir, adir, A):
    after = read_tsv(f"{adir}/{run}/delta.tsv")
    before = read_tsv(f"{bdir}/{run}/delta.tsv")
    cnt = kv(f"{adir}/{run}/delta_counts.tsv")
    samp = read_tsv(f"{adir}/{run}/delta_spectra.tsv")
    m = {"run": run}
    cols = list(before[0].keys()) if before else []
    m["first16_same"] = len(before) == len(after) and all([b[c] for c in cols] == [a[c] for c in cols]
                                                          for b, a in zip(before, after))
    m["checks_ok"] = all(v == "ok" for k, v in cnt.items() if k.startswith("check_"))
    m["shifted"] = int(cnt["shifted_samples"])
    m["labels"] = cnt["labels"]
    m["family_phospho"] = int(cnt.get("family_Phospho_spectra", 0))
    m["credit_phospho"] = int(cnt.get("credit_Phospho_spectra", 0))
    rows = port_rows(after, samp)
    pm, link = ladder(rows)
    m["parent_min"] = int(cnt["isotope_parent_min"])
    cpp = {i: r["isotope_of"] for i, r in enumerate(after) if r["isotope_of"] != "-"}
    port = {i: f'{rows[p]["key"]}:13C+{st}' for i, (p, st) in link.items()}
    m["port_same"] = pm == m["parent_min"] and port == cpp
    m["iso_grouped"] = sum(int(after[i]["spectra"]) for i in cpp)
    m["gate_fake_max"] = max(grouped(rows, group(rows, st, pm)) for st in GATE_STEPS) if pm else None
    # -massgap_out's Phospho credit, each spectrum once (the rows of peaks explained with Phospho)
    ex = [r["value"] for r in read_tsv(f"{bdir}/{run}/massgap.tsv") if r["section"] == "peak" and r["key"].endswith(".explained_by")]
    peaks = massgap_peaks(rows)
    m["massgap_port_same"] = len(peaks) == len(ex)
    mg_keys = {rows[j]["key"] for mem, e in zip(peaks, ex) if "Phospho" in e.split(" + ") for j in mem}
    m["massgap_phospho"] = sum(rows[i]["n"] for i, r in enumerate(rows) if r["key"] in mg_keys)
    # per spectrum against the authors
    by = {r["delta"]: r for r in after}
    a = A.get(run, {})
    c = dict(tp=0, fp=0, fn=0, btp=0, bfn=0, var_n=0, var_ok=0, psm_sampled=0)
    for s in samp:
        mm = re.search(r"scan=(\d+)", s["spectrum"])
        if not mm or int(mm.group(1)) not in a or s["row"] == "-":
            continue
        p, r = a[int(mm.group(1))], by[s["row"]]
        c["psm_sampled"] += 1
        root = by.get(r["isotope_of"].split(":")[0]) if r["isotope_of"] != "-" else r
        comp = root["composition"] if root else "-"
        credited = ";" not in comp and "Phospho" in comp.split(" + ")
        c["tp"] += credited and p["phospho"]
        c["fp"] += credited and not p["phospho"]
        c["fn"] += (not credited) and p["phospho"]
        bcred = s["row"] in mg_keys
        c["btp"] += bcred and p["phospho"]
        c["bfn"] += (not bcred) and p["phospho"]
        if r["isotope_of"] != "-" and credited:
            c["var_n"] += 1
            c["var_ok"] += p["nphos"] == comp.split(" + ").count("Phospho")
    m.update(c)
    return m


def main():
    runs_tsv, bdir, adir, psms, out = sys.argv[1:6]
    roles = {r["run"]: r["role"] for r in read_tsv(runs_tsv)}
    A = authors(psms, set(roles))
    M = [dict(measure(run, bdir, adir, A), role=role) for run, role in roles.items()]
    enr = [m for m in M if m["role"] == "enriched"]
    tmt = [m for m in M if m["role"] in ("enriched", "unenriched")]
    g = {}
    # G1 detection: every enriched run >= its rebuilt -massgap_out credit; pooled >= 1.5 x
    g["G1"] = all(m["family_phospho"] >= m["massgap_phospho"] for m in enr) and \
        sum(m["family_phospho"] for m in enr) >= 1.5 * sum(m["massgap_phospho"] for m in enr)
    # G2 agreement: pooled >= 0.95 with Wilson lower bound >= 0.90; each run with >= 20 credited PSM scans >= 0.90
    tp, fp = sum(m["tp"] for m in enr), sum(m["fp"] for m in enr)
    lo = wilson_low(tp, tp + fp)
    g["G2"] = tp + fp >= 100 and tp / (tp + fp) >= 0.95 and lo is not None and lo >= 0.90 and \
        all(m["tp"] / (m["tp"] + m["fp"]) >= 0.90 for m in enr if m["tp"] + m["fp"] >= 20)
    # G3 coverage: pooled after >= 1.5 x before (the rebuilt -massgap_out credit)
    fn, btp, bfn = sum(m["fn"] for m in enr), sum(m["btp"] for m in enr), sum(m["bfn"] for m in enr)
    cov, bcov = tp / max(1, tp + fn), btp / max(1, btp + bfn)
    g["G3"] = cov >= 1.5 * bcov
    # G4 isotope chemistry: credited variant scans whose authors' phospho count is the parent's, pooled >= 0.95 (n >= 30)
    vn, vok = sum(m["var_n"] for m in enr), sum(m["var_ok"] for m in enr)
    g["G4"] = vn >= 30 and vok / vn >= 0.95
    # G5 chance: where grouping is on, the gate's fake steps group <= 0.15 x the 13C grouping; on in >= 12 of the TMT runs
    g["G5"] = all(m["gate_fake_max"] <= 0.15 * m["iso_grouped"] for m in M if m["parent_min"]) and \
        sum(1 for m in tmt if m["parent_min"]) >= 12
    # G6 negative controls: unenriched and label-free credit_Phospho <= max(3, 1 % of shifted); label-free: no label
    g["G6"] = all(m["credit_phospho"] <= max(3, 0.01 * m["shifted"]) for m in M if m["role"] != "enriched") and \
        all(m["labels"] == "-" for m in M if m["role"] == "labelfree")
    # G7 integrity: first 16 columns as 1.21.3, checks ok, the ports reproduce the C++ cells
    g["G7"] = all(m["first16_same"] and m["checks_ok"] and m["port_same"] and m["massgap_port_same"] for m in M)
    summary = dict(pooled=dict(tp=tp, fp=fp, wilson_low=lo, coverage=cov, coverage_before=bcov, var_n=vn, var_ok=vok,
                               family_phospho=sum(m["family_phospho"] for m in enr),
                               massgap_phospho=sum(m["massgap_phospho"] for m in enr)),
                   gates=g, all_pass=all(g.values()), runs=M)
    for m in M:
        print("\t".join(f"{k}={v}" for k, v in m.items()))
    print(json.dumps(summary["pooled"]))
    print(json.dumps(g), "ALL PASS" if summary["all_pass"] else "NOT ALL PASS")
    with open(out, "w") as f:
        json.dump(summary, f, indent=1, default=str)


if __name__ == "__main__":
    main()
