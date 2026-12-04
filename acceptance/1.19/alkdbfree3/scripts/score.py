#!/usr/bin/env python3
"""Scorer of PREREG-alkdbfree3 (the alkdbfree2 rules for A, B and G unchanged; new: B is INCONCLUSIVE with fewer
than 8 NEM-truth runs, and G_MMTS judges the gate on the Methylthio-truth runs). Reads manifest.tsv (pxd, class, truth, run) and per arm <runs>/<arm>/<pxd>/alkt.tsv;
prints the per-arm tables, the endpoints and the verdict per arm (section 5 of the preregistration).
usage: score.py <manifest.tsv> <runs dir> [--json out.json]"""
import csv, json, math, sys
from pathlib import Path
ARMS = ["0", "A", "B", "AB", "ABG"]
REAGENT = {"Carbamidomethyl", "Propionamide", "Nethylmaleimide", "Methylthio", "Carboxymethyl"}


def wilson(k, n, z=1.959963984540054):
    if n == 0:
        return (float("nan"), float("nan"))
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (max(0.0, c - h), min(1.0, c + h))


def call_of(f):
    if not f.exists():
        return "no_report"
    rep = {}
    for line in open(f):
        p = line.rstrip("\n").split("\t")
        if len(p) >= 3:
            rep[(p[0], p[1])] = p[2]
    if rep.get(("alkylation_tags_call", "status")) == "call":
        return rep.get(("alkylation_tags_call", "reagent"), "no_report")
    return "no_call"


def evaluate(man, runs):
    calls = {a: {r["pxd"]: call_of(Path(runs) / a / r["pxd"] / "alkt.tsv") for r in man} for a in ARMS}
    truth = {r["pxd"]: r["truth"] for r in man}
    res = {}
    for a in ARMS:
        c = calls[a]
        called = [p for p in c if c[p] not in ("no_call", "no_report")]
        right = [p for p in called if c[p] == truth[p]]
        lo, hi = wilson(len(right), len(called))
        res[a] = {
            "no_report": sum(c[p] == "no_report" for p in c),
            "called": len(called), "right": len(right), "accuracy": (len(right) / len(called)) if called else None,
            "wilson_lo": lo,
            "right_cam": sum(c[p] == "Carbamidomethyl" and truth[p] == "Carbamidomethyl" for p in c),
            "right_prop": sum(c[p] == "Propionamide" and truth[p] == "Propionamide" for p in c),
            "right_nem": sum(c[p] == "Nethylmaleimide" and truth[p] == "Nethylmaleimide" for p in c),
            "wrong_camprop_on_other": sum(c[p] in ("Carbamidomethyl", "Propionamide") and
                                          truth[p] not in ("Carbamidomethyl", "Propionamide") for p in c),
            "camprop_confusion": sum((c[p], truth[p]) in (("Carbamidomethyl", "Propionamide"),
                                                          ("Propionamide", "Carbamidomethyl")) for p in c),
            "wrong_nem_on_other": sum(c[p] == "Nethylmaleimide" and truth[p] != "Nethylmaleimide" for p in c),
            "wrong": len(called) - len(right),
        }
    # gate: right calls of AB that ABG does not make
    res["ABG"]["right_lost_vs_AB"] = sum(calls["AB"][p] == truth[p] and calls["ABG"][p] != truth[p] for p in truth)
    mm = [p for p in truth if truth[p] == "Methylthio"]
    res["ABG"]["mmts_runs"] = len(mm)
    res["ABG"]["mmts_right_AB"] = sum(calls["AB"][p] == "Methylthio" for p in mm)
    res["ABG"]["mmts_right_lost_vs_AB"] = sum(calls["AB"][p] == "Methylthio" and calls["ABG"][p] != "Methylthio" for p in mm)
    res["ABG"]["mmts_wrong_removed_vs_AB"] = sum(calls["AB"][p] not in ("no_call", "no_report", "Methylthio") and
                                                 calls["ABG"][p] in ("no_call", "no_report") for p in mm)
    # secondary: accuracy among the CAM / Propionamide calls only
    for a in ARMS:
        cp = [p for p in truth if calls[a][p] in ("Carbamidomethyl", "Propionamide")]
        res[a]["camprop_called"] = len(cp)
        res[a]["camprop_right"] = sum(calls[a][p] == truth[p] for p in cp)
    n = len(man)
    verdict = {}
    if any(res[a]["no_report"] > 0.1 * n for a in ARMS):
        return calls, res, {a: "INCONCLUSIVE (technical)" for a in ("A", "B", "G", "G_MMTS")}
    A, B, AB, ABG, Z = res["A"], res["B"], res["AB"], res["ABG"], res["0"]
    ok_a = (A["right_cam"] + A["right_prop"] >= Z["right_cam"] + Z["right_prop"] + 10 and
            A["wrong_camprop_on_other"] <= 1 and A["camprop_confusion"] <= 1 and
            A["accuracy"] is not None and A["accuracy"] >= 0.85 and A["wilson_lo"] >= 0.75)
    verdict["A"] = "PASS" if ok_a else "FAIL"
    ok_b = (B["right_nem"] >= Z["right_nem"] + 4 and B["wrong_nem_on_other"] <= 1 and
            B["accuracy"] is not None and B["accuracy"] >= 0.85)
    n_nem = sum(t == "Nethylmaleimide" for t in truth.values())
    verdict["B"] = ("INCONCLUSIVE (fewer than 8 NEM runs)" if n_nem < 8 else "PASS" if ok_b else "FAIL")
    ok_g = ABG["wrong"] <= AB["wrong"] and ABG["right_lost_vs_AB"] <= 2
    verdict["G"] = "PASS" if ok_g else "FAIL"
    # G_MMTS: of AB's right Methylthio calls, ABG keeps all but at most 1 (needs at least 5 such calls to judge)
    if ABG["mmts_right_AB"] < 5:
        verdict["G_MMTS"] = "INCONCLUSIVE (fewer than 5 right Methylthio calls of AB)"
    else:
        verdict["G_MMTS"] = "PASS" if ABG["mmts_right_lost_vs_AB"] <= 1 else "FAIL"
    return calls, res, verdict


def main():
    man = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
    calls, res, verdict = evaluate(man, sys.argv[2])
    for a in ARMS:
        print(a, json.dumps(res[a]))
    for k, v in verdict.items():
        print(f"VERDICT arm {k}: {v}")
    if "--json" in sys.argv:
        json.dump({"calls": calls, "results": res, "verdict": verdict}, open(sys.argv[sys.argv.index("--json") + 1], "w"),
                  indent=1)


if __name__ == "__main__":
    main()
