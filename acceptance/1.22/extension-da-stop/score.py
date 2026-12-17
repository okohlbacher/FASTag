#!/usr/bin/env python3
"""PREREG-extension-da-stop scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Unit and agreement as output/ext151/score151.py (tagyield_topn): the first 25 tag rows of a truth scan in file
order (FASTag writes a spectrum's rows by E-value), I = L, a tag agrees when it occurs in the peptide in either
direction; chance = the same rows against the peptide of the scan half the run's sorted truth list away. A truth
scan without rows is a miss. Shared rules (manifest, truth binding, joins, INVALID): ../optins-common/common.py.
Exit 2 = invalid input (run.sh records INVALID).
"""
import json, os, re, sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "optins-common"))
import common as C  # noqa: E402

COLS = ("run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome")
ROLES = {"heldout": None, "control": 4}
MIN_STUDIES, MIN_RUNS, TRUTH_FLOOR, ITMS_SHARE = 3, 3, 300, 0.90


def main():
    runs_tsv, W, out = sys.argv[1:4]
    runs = C.load_manifest(runs_tsv, COLS, ROLES)
    P = lambda arm, r, f="tags.tsv": os.path.join(C.job_dir(W, arm, r), f)
    # Analyzer rule (outcome-blind, before any agreement): a held-out run with < 90 % ion-trap MS2 (-qc_out of
    # e6off) is dropped and recorded, never replaced (the mzid studies' eligibility (a) is decided here).
    dropped, held = {}, []
    for r in (x for x in runs if x["role"] == "heldout"):
        sh = C.analyzer_share(P("e6off", r, "qc.tsv"), "ITMS")
        if sh < ITMS_SHARE:
            dropped[r["run"]] = round(sh, 4)
        else:
            held.append(r)
    studies = defaultdict(list)
    for r in held:
        studies[r["study"]].append(r["run"])
    if len(studies) < MIN_STUDIES:
        raise C.Invalid(f"{len(studies)} held-out studies < {MIN_STUDIES}")
    C.study_floor(studies, MIN_RUNS)
    per, integ, lens = {}, defaultdict(list), Counter()
    d1 = defaultdict(Counter); d2 = []
    for r in held:
        run = r["run"]
        T = C.truth(r)
        C.join_check(run, T, C.census_scans(P("e6off", r, "census.tsv")), TRUTH_FLOOR)
        res, TT = {}, {}
        for arm in ("e6off", "e6on", "e3off", "e3on", "e2off", "e2on", "e0"):
            TT[arm] = C.tags(P(arm, r))
            res[arm] = C.agree(TT[arm][0], T)
        per[run] = res
        if not C.same_nonempty(P("e0", r), P("e0on", r)):
            integ["I1"].append(run)
        lo, ln = TT["e6off"][1], TT["e6on"][1]
        both = set(lo) & set(ln)
        lens["both"] += len(both); lens["longer_on"] += sum(ln[s] > lo[s] for s in both)
        lens["only_on"] += len(set(ln) - set(lo)); lens["only_off"] += len(set(lo) - set(ln))
        tx = set(r["taxids"].split(","))
        for arm in ("spoff", "spon"):
            d1[r["study"]][(arm, C.species_call(P(arm, r, "species.tsv"), tx))] += 1
        groups = Counter(v[1] for v in T.values() if v[1])
        fa = C.fasta_accs(r["proteome"])
        A = [g for g, n in groups.items() if n >= 2 and g & fa]
        if A:
            kept = {a: C.shortlist_kept(P(a, r, "shortlist.tsv")) for a in ("sloff", "slon")}
            rec = [sum(bool(g & kept[a]) for g in A) / len(A) for a in ("sloff", "slon")]
            d2.append({"run": run, "groups": len(A), "off": rec[0], "on": rec[1],
                       "size_off": len(kept["sloff"]), "size_on": len(kept["slon"])})
    ctrl = {}
    for r in (x for x in runs if x["role"] == "control"):
        # C1 is a ppm control only if every MS2 is Orbitrap (FTMS): checked before its identity is read.
        a = C.ms2_analyzers(P("p6off", r, "qc.tsv"))
        if sum(a.values()) == 0 or a.get("FTMS", 0) != sum(a.values()):
            raise C.Invalid(f"control {r['run']}: MS2 by analyser {a}, not all FTMS")
        if not C.same_nonempty(P("p6off", r), P("p6on", r)):
            integ["I2"].append(r["run"])
        T = C.truth(r)
        C.join_check(r["run"], T, C.census_scans(P("d6off", r, "census.tsv")), 100)
        ctrl[r["run"]] = {a: C.agree(C.tags(P(a, r))[0], T) for a in ("d6off", "d6on")}

    def pool(rs, arm, src=per):
        c = Counter()
        for x in rs:
            c.update(src[x][arm])
        return c

    def diff(rs, a, b, k, src=per):
        return C.frac(pool(rs, a, src), k) - C.frac(pool(rs, b, src), k)

    allr = [r["run"] for r in held]
    bs = C.boot(studies, lambda rs: diff(rs, "e6on", "e6off", "a1"))
    g1 = diff(allr, "e6on", "e6off", "a1"); lb = bs[int(0.025 * len(bs))]
    g1s = {s: diff(v, "e6on", "e6off", "a1") for s, v in studies.items()}
    g2 = C.frac(pool(allr, "e6on"), "c1")
    g3 = diff(allr, "e6on", "e6off", "a5")
    g4 = {e: {"pooled": diff(allr, f"{e}on", f"{e}off", "a1"),
              "per_study": {s: diff(v, f"{e}on", f"{e}off", "a1") for s, v in studies.items()}} for e in ("e2", "e3")}
    gates = {
        "G1": {"pooled": g1, "boot_lo": lb, "per_study": g1s,
               "pass": g1 >= 0.20 and lb >= 0.10 and all(v >= 0.10 for v in g1s.values())},
        "G2": {"chance1_on": g2, "chance1_off": C.frac(pool(allr, "e6off"), "c1"), "pass": g2 <= 0.02},
        "G3": {"pooled": g3, "pass": g3 >= 0.20},
        "G4": dict(g4, **{"pass": all(v["pooled"] >= -0.01 and all(x >= -0.03 for x in v["per_study"].values())
                                      for v in g4.values())}),
        "I1": {"failures": integ["I1"], "pass": not integ["I1"]},
        "I2": {"failures": integ["I2"], "pass": not integ["I2"]},
    }
    keep = all(g["pass"] for g in gates.values())
    # default conditions
    right = lambda arm: sum(c[(arm, "right")] for c in d1.values())
    wrong = lambda arm: sum(c[(arm, "wrong")] for c in d1.values())
    sp_ok = right("spon") >= right("spoff") and wrong("spon") <= wrong("spoff") and right("spon") >= len(held) / 2
    med = C.median([x["on"] - x["off"] for x in d2])
    sl_ok = len(d2) >= 3 and med >= -0.05
    result = {
        "verdict": "PASS" if keep else "FAIL",
        "gates": gates,
        "dropped_analyzer": dropped,
        "runs_scored": {s: len(v) for s, v in studies.items()},
        "bootstrap_G1": {"reps": len(bs), "lo2.5": lb, "hi97.5": bs[int(0.975 * len(bs)) - 1]},
        "default_conditions": {"D1_species": {s: {f"{a}_{b}": n for (a, b), n in c.items()} for s, c in d1.items()},
                               "D1_pass": sp_ok, "D2_shortlist": d2, "D2_median_delta": med, "D2_pass": sl_ok},
        "reported": {
            "G5_da_highres": {"d6on_minus_d6off_best1": diff(list(ctrl), "d6on", "d6off", "a1", ctrl)},
            "I3_lengths": dict(lens),
            "best1": {a: C.frac(pool(allr, a), "a1") for a in ("e0", "e2off", "e2on", "e3off", "e3on", "e6off", "e6on")},
            "best_length_e6": {a: pool(allr, a)["len1"] / max(1, pool(allr, a)["tagged"]) for a in ("e6off", "e6on")},
            "e01_accuracy_e6on": pool(allr, "e6on")["e1"] / max(1, pool(allr, "e6on")["e"]),
            "per_study": {s: {a: dict(pool(v, a)) for a in ("e6off", "e6on", "e0")} for s, v in studies.items()},
        },
        "per_run": {x: {a: dict(c) for a, c in v.items()} for x, v in per.items()},
        "controls": {x: {a: dict(c) for a, c in v.items()} for x, v in ctrl.items()},
    }
    with open(out, "w") as f:
        json.dump(result, f, indent=1, sort_keys=True)
    print(result["verdict"], json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
