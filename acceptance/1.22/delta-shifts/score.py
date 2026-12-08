#!/usr/bin/env python3
"""Scores PREREG-delta-shifts (acceptance/1.22): held-out runs of PXD000865, 1.21.3 (before) vs the frozen candidate (after).

usage: score.py <runs.tsv> <before root> <after root> <authors PSMs csv> <out.json>

runs.tsv: run, role (enriched | unenriched | labelfree). Each root holds <run>/{delta.tsv, delta_counts.tsv, massgap.tsv,
delta_spectra.tsv}; the after root also <run>/iso_control.tsv (FASTAG_DELTA_ISO_DUMP: every isotope grouping the
candidate ran, with the gate's fake steps as FASTAG_DELTA_ISO_STEPS). Standard library only; deterministic.
Exit 0 when scored (gates pass or fail), 2 when the inputs are invalid (then no result.json is written).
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
SELECT = (0.90, 0.95, 1.05, 1.10)          # the rule's own fake steps (ShiftCompose::Settings::fake_steps)
GATE_STEPS = (0.85, 0.875, 1.125, 1.15)    # the gate's fake steps, disjoint from SELECT
CHECKS = ["check_tagged_le_ms2", "check_placed_le_tagged", "check_placed_eq_samples_plus_clamped",
          "check_samples_eq_exact_region_terminal", "check_region_eq_classes", "check_rows_sum_eq_samples",
          "check_isotope_parents_are_roots", "check_isotope_sum", "check_family_sum_eq_rows",
          "check_family_sum_le_samples", "check_sited_le_spectra"]
HEAD16 = ["delta", "spectra", "top_interps", "localized", "residues", "unlocalized", "unimod", "psimod", "isotope_error",
          "fragment_localized", "sequence_constrained", "ambiguous", "precursor_flank", "charge_assumed", "class", "isobars"]
NEW5 = ["composition", "composition_error", "family", "isotope_of", "isotope_spectra"]


class Invalid(Exception):
    pass


def read_tsv(p):
    with open(p, newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def lines(p):
    with open(p, newline="") as f:
        return [l.rstrip("\r\n") for l in f]


def kv(p):
    out = {}
    for l in lines(p)[1:]:
        k, _, v = l.partition("\t")
        if k in out:
            raise Invalid(f"{p}: key {k} twice")
        out[k] = v
    return out


def wilson_low(k, n, z=1.96):
    if n == 0:
        return None
    p = k / n
    return (p + z * z / (2 * n) - z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))) / (1 + z * z / n)


def massgap_peaks(rows, window, min_bin=2, min_spectra=20, min_share=0.005):
    """Digest::detectGaps over the -delta_out rows: (weighted delta, spectra, member row indices), in detection order."""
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
            peaks.append((dd, nn, mem))
    return peaks


def authors(path, runs):
    """Per run: scan -> {phospho, nphos, count_ok} over its PSMs at a finite q <= 0.01; scans whose PSMs disagree on
    phospho are dropped; count_ok is False when they disagree on the phospho count (left out of G4)."""
    psms = defaultdict(lambda: defaultdict(list))
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            if r["Rawfile"] not in runs:
                continue
            try:
                q = float(r["q_value"])
            except ValueError:
                continue
            if not math.isfinite(q) or q > 0.01:
                continue
            vm = r["Variable modifications"]
            psms[r["Rawfile"]][int(r["Scan"])].append(vm.count("Phospho@"))
    out = {}
    for run, by in psms.items():
        out[run] = {s: dict(phospho=c[0] > 0, nphos=c[0], count_ok=len(set(c)) == 1)
                    for s, c in by.items() if len({x > 0 for x in c}) == 1}
    return out


def scans(path):
    """delta_spectra.tsv: scan -> row; a scan twice is invalid input."""
    out = {}
    for s in read_tsv(path):
        m = re.search(r"scan=(\d+)", s["spectrum"])
        if not m:
            raise Invalid(f"{path}: native ID without scan= ({s['spectrum']})")
        sc = int(m.group(1))
        if sc in out:
            raise Invalid(f"{path}: scan {sc} twice")
        out[sc] = s["row"]
    return out


def measure(run, role, bdir, adir, A):
    m = {"run": run, "role": role}
    bd, ad = f"{bdir}/{run}", f"{adir}/{run}"
    # ---- G7 integrity: the 1.21 columns, byte for byte; the check rows; the counts rebuilt from the table ----
    bl, al = lines(f"{bd}/delta.tsv"), lines(f"{ad}/delta.tsv")
    if not bl or bl[0].split("\t") != HEAD16 or al[0].split("\t") != HEAD16 + NEW5:
        raise Invalid(f"{run}: -delta_out headers")
    m["first16_same"] = len(bl) == len(al) and len(bl) > 1 and \
        all(len(a.split("\t")) == 21 and "\t".join(a.split("\t")[:16]) == b for a, b in zip(al, bl))
    cnt = kv(f"{ad}/delta_counts.tsv")
    m["checks_ok"] = all(cnt.get(c) == "ok" for c in CHECKS) and \
        sorted(k for k in cnt if k.startswith("check_")) == sorted(CHECKS)
    after = read_tsv(f"{ad}/delta.tsv")
    by = {r["delta"]: r for r in after}
    fam, cred = defaultdict(int), defaultdict(int)
    for r in after:
        if r["family"] != "-":
            fam[r["family"]] += int(r["spectra"])
        if r["composition"] != "-" and ";" not in r["composition"]:
            for x in set(r["composition"].split(" + ")):
                cred[x] += int(r["spectra"]) + int(r["isotope_spectra"])
    got_f = {k[7:-8]: int(v) for k, v in cnt.items() if k.startswith("family_") and k.endswith("_spectra")}
    got_c = {k[7:-8]: int(v) for k, v in cnt.items() if k.startswith("credit_") and k.endswith("_spectra")}
    m["counts_rebuilt"] = dict(fam) == got_f and dict(cred) == got_c
    m["samples"] = sum(int(r["spectra"]) for r in after)
    m["shifted"] = int(cnt["shifted_samples"])
    m["labels"] = cnt["labels"]
    m["family_phospho"] = fam.get("Phospho", 0)
    m["credit_phospho"] = cred.get("Phospho", 0)
    # ---- the isotope chance control, as the candidate ran it ----
    ctl = read_tsv(f"{ad}/iso_control.tsv")
    m["parent_min"] = int(cnt["isotope_parent_min"])
    ch = [c for c in ctl if c["chosen"] == "1"] if m["parent_min"] else []
    step = {round(float(c["step"]), 6): int(c["spectra"]) for c in ch}
    m["iso_grouped"] = sum(int(r["spectra"]) for r in after if r["isotope_of"] != "-")
    m["iso_rows"] = sum(1 for r in after if r["isotope_of"] != "-")
    m["control_ok"] = (not m["parent_min"] and m["iso_grouped"] == 0 and int(cnt["isotope_chance_spectra"]) == 0) or \
        (m["parent_min"] and step.get(round(C13, 6)) == m["iso_grouped"]
         and max(step.get(s, -1) for s in SELECT) == int(cnt["isotope_chance_spectra"])
         and all(s in step for s in GATE_STEPS))
    m["gate_fake"] = {s: step.get(s) for s in GATE_STEPS} if m["parent_min"] else None
    m["gate_fake_max"] = max(step[s] for s in GATE_STEPS) if m["parent_min"] and all(s in step for s in GATE_STEPS) else None
    m["control_rungs"] = sorted({int(c["parent_min"]) for c in ctl})
    # ---- before: -massgap_out's Phospho credit, each spectrum once, peaks checked one by one against the report ----
    before = read_tsv(f"{bd}/delta.tsv")
    rows = [dict(delta=float(r["delta"]), n=int(r["spectra"]), key=r["delta"]) for r in before]
    mg = read_tsv(f"{bd}/massgap.tsv")
    window = float(next(r["value"] for r in mg if r["section"] == "run" and r["key"] == "window_da"))
    printed = defaultdict(dict)
    for r in mg:
        if r["section"] == "peak":
            i, _, what = r["key"].partition(".")
            printed[int(i)][what] = r["value"]
    peaks = massgap_peaks(rows, window)
    m["massgap_port_same"] = len(peaks) == len(printed) and all(
        abs(dd - float(printed[k + 1]["delta"])) <= 1e-9 and nn == int(printed[k + 1]["spectra"])
        for k, (dd, nn, _) in enumerate(peaks))
    mg_keys = {rows[j]["key"] for k, (_, _, mem) in enumerate(peaks)
               if "Phospho" in printed[k + 1].get("explained_by", "").split(" + ") for j in mem}
    m["massgap_phospho"] = sum(r["n"] for r in rows if r["key"] in mg_keys)
    # ---- per scan against the authors ----
    sa, sb = scans(f"{ad}/delta_spectra.tsv"), scans(f"{bd}/delta_spectra.tsv")
    a = A.get(run, {})
    m["authors_scans"] = len(a)
    m["authors_phospho_scans"] = sum(1 for p in a.values() if p["phospho"])
    c = dict(joined=0, tp=0, fp=0, fn=0, btp=0, bfn=0, var_n=0, var_ok=0)
    for sc, p in a.items():
        if sc not in sa:
            continue
        c["joined"] += 1
        row = sa[sc]
        r = by.get(row)
        root = (by.get(r["isotope_of"].split(":")[0]) if r["isotope_of"] != "-" else r) if r else None
        comp = root["composition"] if root else "-"
        credited = ";" not in comp and "Phospho" in comp.split(" + ")
        c["tp"] += credited and p["phospho"]
        c["fp"] += credited and not p["phospho"]
        c["fn"] += (not credited) and p["phospho"]
        bcred = sb.get(sc) in mg_keys
        c["btp"] += bcred and p["phospho"]
        c["bfn"] += (not bcred) and p["phospho"]
        if r and r["isotope_of"] != "-" and credited and p["count_ok"]:
            c["var_n"] += 1
            c["var_ok"] += p["nphos"] == comp.split(" + ").count("Phospho")
    m.update(c)
    # an enriched run's join must be real: the authors' rows found, and FASTag's scans among them
    m["join_ok"] = role != "enriched" or (m["authors_phospho_scans"] >= 100 and c["joined"] >= 50)
    return m


def main():
    runs_tsv, bdir, adir, psms, out = sys.argv[1:6]
    roles = {r["run"]: r["role"] for r in read_tsv(runs_tsv)}
    try:
        A = authors(psms, set(roles))
        M = [measure(run, role, bdir, adir, A) for run, role in roles.items()]
    except (Invalid, OSError, KeyError, ValueError, StopIteration) as e:
        print(f"INVALID INPUT: {e!r}")
        sys.exit(2)
    enr = [m for m in M if m["role"] == "enriched"]
    tmt = [m for m in M if m["role"] in ("enriched", "unenriched")]
    g = {}
    tp, fp, fn = (sum(m[k] for m in enr) for k in ("tp", "fp", "fn"))
    btp, bfn = sum(m["btp"] for m in enr), sum(m["bfn"] for m in enr)
    after_f, before_f = sum(m["family_phospho"] for m in enr), sum(m["massgap_phospho"] for m in enr)
    # G1 detection: every enriched run >= max(10, before) Phospho-family spectra, label TMT6plex; pooled >= max(100, 1.5 x before)
    g["G1"] = all(m["family_phospho"] >= max(10, m["massgap_phospho"]) and m["labels"] == "TMT6plex" for m in enr) and \
        after_f >= max(100, 1.5 * before_f)
    # G2 agreement: >= 100 credited scans with a PSM, pooled >= 0.95 and Wilson lower bound >= 0.90; each run with >= 20: >= 0.90
    lo = wilson_low(tp, tp + fp)
    g["G2"] = tp + fp >= 100 and tp / (tp + fp) >= 0.95 and lo >= 0.90 and \
        all(m["tp"] / (m["tp"] + m["fp"]) >= 0.90 for m in enr if m["tp"] + m["fp"] >= 20)
    # G3 coverage of the authors' sampled phospho scans: >= 0.20 and >= 1.5 x before
    cov = tp / (tp + fn) if tp + fn else 0.0
    bcov = btp / (btp + bfn) if btp + bfn else 0.0
    g["G3"] = tp + fn > 0 and cov >= 0.20 and cov >= 1.5 * bcov
    # G4 phospho-count agreement of credited isotope-variant scans: >= 30 scans, >= 0.95
    vn, vok = sum(m["var_n"] for m in enr), sum(m["var_ok"] for m in enr)
    g["G4"] = vn >= 30 and vok / vn >= 0.95
    # G5 chance: grouping on (13C >= 20 spectra) in >= 12 of the 16 TMT runs and >= 10 of the 13 enriched; where on, every
    # gate fake step groups <= 0.15 x the 13C grouping
    on = lambda m: m["parent_min"] > 0 and m["iso_grouped"] >= 20
    g["G5"] = sum(1 for m in tmt if on(m)) >= 12 and sum(1 for m in enr if on(m)) >= 10 and \
        all(m["gate_fake_max"] is not None and m["gate_fake_max"] <= 0.15 * m["iso_grouped"] for m in M if m["parent_min"])
    # G6 negative controls (>= 200 samples each): credit_Phospho <= max(3, 1 % of shifted); label-free: no label
    neg = [m for m in M if m["role"] != "enriched"]
    g["G6"] = all(m["samples"] >= 200 and m["credit_phospho"] <= max(3, 0.01 * m["shifted"]) for m in neg) and \
        all(m["labels"] == "-" for m in neg if m["role"] == "labelfree")
    # G7 integrity: 1.21 columns byte-identical, the eleven checks ok, counts rebuilt from the table, the candidate's chance
    # control consistent with its cells, -massgap_out's peaks rebuilt one by one, the enriched runs' author join real
    g["G7"] = all(m["first16_same"] and m["checks_ok"] and m["counts_rebuilt"] and m["control_ok"]
                  and m["massgap_port_same"] and m["join_ok"] for m in M)
    summary = dict(pooled=dict(tp=tp, fp=fp, wilson_low=lo, coverage=cov, coverage_before=bcov, var_n=vn, var_ok=vok,
                               family_phospho=after_f, massgap_phospho=before_f),
                   gates=g, all_pass=all(g.values()), runs=M)
    for m in M:
        print("\t".join(f"{k}={v}" for k, v in m.items()))
    print(json.dumps(summary["pooled"]))
    print(json.dumps(g), "ALL PASS" if summary["all_pass"] else "NOT ALL PASS")
    with open(out, "w") as f:
        json.dump(summary, f, indent=1, default=str)


if __name__ == "__main__":
    main()
