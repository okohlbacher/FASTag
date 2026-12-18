#!/usr/bin/env python3
"""PREREG-extension-ppm-stop scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Unit and agreement as output/ext151/score151.py and PREREG-extension-da-stop (common.py: tags, agree): the first 25
tag rows of a truth scan in file order, I = L, a tag agrees when it occurs in the peptide in either direction;
chance = the same rows against the peptide of the scan half the run's sorted truth list away; a truth scan without
rows is a miss. Shared rules (manifest, truth binding, joins, analyzer rules, INVALID): ../optins-common/common.py.
Exit 2 = invalid input (run.sh records INVALID).
"""
import json, os, sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "optins-common"))
import common as C  # noqa: E402

COLS = ("run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome")
ROLES = {"heldout": None, "control": 4}
MIN_STUDIES, MIN_RUNS, TRUTH_FLOOR, FTMS_SHARE = 3, 3, 300, 0.90
# Characterize: the calls compared (report section -> keys); status and the called value.
CALLS = {"digest.tsv": ("call", ("status", "protease")), "label.tsv": ("label_call", ("status", "label", "silac")),
         "alkylation.tsv": ("alkylation_call", ("status", "reagent"))}


def calls(d):
    out = {}
    for f, (sec, keys) in CALLS.items():
        for r in C.rows(os.path.join(d, f)):
            if r.get("section") == sec and r.get("key") in keys:
                out[f"{f}:{r['key']}"] = r["value"]
        if f"{f}:status" not in out:
            raise C.Invalid(f"{d}/{f}: no {sec} status row")
    return out


def main():
    runs_tsv, W, out = sys.argv[1:4]
    runs = C.load_manifest(runs_tsv, COLS, ROLES)
    P = lambda arm, r, f="tags.tsv": os.path.join(C.job_dir(W, arm, r), f)
    # Analyzer rule (outcome-blind, before any agreement): a held-out run with < 90 % Orbitrap (FTMS) MS2 is dropped
    # and recorded, never replaced.
    dropped, held = {}, []
    for r in (x for x in runs if x["role"] == "heldout"):
        sh = C.analyzer_share(P("e6off", r, "qc.tsv"), "FTMS")
        if sh < FTMS_SHARE:
            dropped[r["run"]] = round(sh, 4)
        else:
            held.append(r)
    # Every held-out study of the manifest is a key, so a study whose runs all fail the analyzer rule counts as 0
    # scored runs (study_floor: INVALID), not as absent (r1i, 2026-12-18; codex review of r1h).
    studies = defaultdict(list, {r["study"]: [] for r in runs if r["role"] == "heldout"})
    for r in held:
        studies[r["study"]].append(r["run"])
    if len(studies) < MIN_STUDIES:
        raise C.Invalid(f"{len(studies)} held-out studies < {MIN_STUDIES}")
    C.study_floor(studies, MIN_RUNS)
    per, integ, lens = {}, defaultdict(list), Counter()
    s2 = defaultdict(Counter); s1 = []; s3 = {}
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
            s2[r["study"]][(arm, C.species_call(P(arm, r, "species.tsv"), tx))] += 1
        groups = Counter(v[1] for v in T.values() if v[1])
        fa = C.fasta_accs(r["proteome"])
        A = [g for g, n in groups.items() if n >= 2 and g & fa]
        if A:
            kept = {a: C.shortlist_kept(P(a, r, "shortlist.tsv")) for a in ("sloff", "slon")}
            rec = [sum(bool(g & kept[a]) for g in A) / len(A) for a in ("sloff", "slon")]
            s1.append({"run": run, "groups": len(A), "off": rec[0], "on": rec[1],
                       "size_off": len(kept["sloff"]), "size_on": len(kept["slon"])})
        co, cn = calls(C.job_dir(W, "choff", r)), calls(C.job_dir(W, "chon", r))
        s3[run] = {"same": co == cn, "off": co, "on": cn}
    for r in (x for x in runs if x["role"] == "control"):
        # C2 is an ion-trap control only if every MS2 is ITMS (tagged at a Da tolerance by analyzer).
        a = C.ms2_analyzers(P("i6off", r, "qc.tsv"))
        if sum(a.values()) == 0 or a.get("ITMS", 0) != sum(a.values()):
            raise C.Invalid(f"control {r['run']}: MS2 by analyser {a}, not all ITMS")
        if not C.same_nonempty(P("i6off", r), P("i6on", r)):
            integ["I2"].append(r["run"])

    def pool(rs, arm):
        c = Counter()
        for x in rs:
            c.update(per[x][arm])
        return c

    def diff(rs, a, b, k):
        return C.frac(pool(rs, a), k) - C.frac(pool(rs, b), k)

    allr = [r["run"] for r in held]
    bs = C.boot(studies, lambda rs: diff(rs, "e6on", "e6off", "a1"))
    p1 = diff(allr, "e6on", "e6off", "a1"); lb = bs[int(0.025 * len(bs))]
    p1s = {s: diff(v, "e6on", "e6off", "a1") for s, v in studies.items()}
    p2 = C.frac(pool(allr, "e6on"), "c1")
    p3 = diff(allr, "e6on", "e6off", "a5")
    p4 = {e: {"pooled": diff(allr, f"{e}on", f"{e}off", "a1"),
              "per_study": {s: diff(v, f"{e}on", f"{e}off", "a1") for s, v in studies.items()}} for e in ("e2", "e3")}
    gates = {
        "P1": {"pooled": p1, "boot_lo": lb, "per_study": p1s,
               "pass": p1 >= 0.08 and lb >= 0.04 and all(v >= 0.02 for v in p1s.values())},
        "P2": {"chance1_on": p2, "chance1_off": C.frac(pool(allr, "e6off"), "c1"), "pass": p2 <= 0.01},
        "P3": {"pooled": p3, "pass": p3 >= 0.05},
        "P4": dict(p4, **{"pass": all(v["pooled"] >= -0.01 and all(x >= -0.03 for x in v["per_study"].values())
                                      for v in p4.values())}),
        "I1": {"failures": integ["I1"], "pass": not integ["I1"]},
        "I2": {"failures": integ["I2"], "pass": not integ["I2"]},
    }
    passed = all(g["pass"] for g in gates.values())
    right = lambda arm: sum(c[(arm, "right")] for c in s2.values())
    wrong = lambda arm: sum(c[(arm, "wrong")] for c in s2.values())
    s2_ok = right("spon") >= right("spoff") and wrong("spon") <= wrong("spoff") and right("spon") >= len(held) / 2
    med = C.median([x["on"] - x["off"] for x in s1])
    s1_ok = len(s1) >= 3 and med >= -0.02
    s3_ok = all(v["same"] for v in s3.values())
    result = {
        "verdict": "PASS" if passed else "FAIL",
        "gates": gates,
        "dropped_analyzer": dropped,
        "runs_scored": {s: len(v) for s, v in studies.items()},
        "bootstrap_P1": {"reps": len(bs), "lo2.5": lb, "hi97.5": bs[int(0.975 * len(bs)) - 1]},
        "default_conditions": {
            "S1_shortlist": s1, "S1_median_delta": med, "S1_pass": s1_ok,
            "S2_species": {s: {f"{a}_{b}": n for (a, b), n in c.items()} for s, c in s2.items()}, "S2_pass": s2_ok,
            "S3_characterize": s3, "S3_pass": s3_ok,
            "default_change_may_be_proposed": passed and s1_ok and s2_ok and s3_ok},
        "reported": {
            "lengths": dict(lens),
            "best1": {a: C.frac(pool(allr, a), "a1") for a in ("e0", "e2off", "e2on", "e3off", "e3on", "e6off", "e6on")},
            "any5": {a: C.frac(pool(allr, a), "a5") for a in ("e0", "e6off", "e6on")},
            "best_length": {a: pool(allr, a)["len1"] / max(1, pool(allr, a)["tagged"]) for a in ("e0", "e6off", "e6on")},
            "e01_accuracy_e6on": pool(allr, "e6on")["e1"] / max(1, pool(allr, "e6on")["e"]),
            "per_study": {s: {a: dict(pool(v, a)) for a in ("e6off", "e6on", "e0")} for s, v in studies.items()},
        },
        "per_run": {x: {a: dict(c) for a, c in v.items()} for x, v in per.items()},
    }
    with open(out, "w") as f:
        json.dump(result, f, indent=1, sort_keys=True)
    print(result["verdict"], json.dumps({k: v["pass"] for k, v in gates.items()}),
          "default change may be proposed:", result["default_conditions"]["default_change_may_be_proposed"])


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
