#!/usr/bin/env python3
"""PREREG-gap-groups scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

A manifest is either the preregistered run (heldout + 4 control rows) or the sizing pilot (pilot rows only); a mix
is Invalid. Isobaric respelling as the development evaluator (work/bench-harness-gapgroups/evaluators/
gap_groups.py): the same letters except one adjacent pair replaced by an isobaric partner pair (AD<->GE etc., either
order; CAM C). Per identified spectrum, exactly one class: gain (a W1-only agreeing top-25 tag is a respelling of a
W0 top-25 tag, and not the reverse), loss (the reverse), both, neither. The sign test uses gain vs loss.
Shared rules: ../optins-common/common.py. Exit 2 = invalid input.
"""
import json, math, os, sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "optins-common"))
import common as C  # noqa: E402

COLS = ("run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome")
TRUTH_FLOOR, TARGET_EVENTS, MAX_RUNS, MIN_EVENTS = 300, 50, 64, 25
ISO = [("AD", "GE"), ("AS", "GT"), ("AV", "GL"), ("AN", "GQ"), ("LS", "TV"), ("NT", "QS"), ("DT", "ES"),
       ("LN", "QV"), ("DL", "EV"), ("AY", "FS"), ("DQ", "EN"), ("CV", "MQ"), ("HY", "NW")]
PARTNER = defaultdict(set)
for a, b in ISO:
    for x in (a, a[::-1]):
        for y in (b, b[::-1]):
            PARTNER[x].add(y); PARTNER[y].add(x)


def respellings(t):
    return {t[:i] + p + t[i + 2:] for i in range(len(t) - 1) for p in PARTNER.get(t[i:i + 2], ())}


def top(path, keep=25):
    """scan -> first `keep` (tag, evalue) rows in file order; plus every (scan, tag) of the file."""
    first, allk = {}, set()
    for r in C.rows(path):
        s = C.scan_of(r["spectrum"])
        if s is None:
            raise C.Invalid(f"{path}: spectrum without scan")
        t = C.fold(r["tag"]); allk.add((s, t))
        lst = first.setdefault(s, [])
        if len(lst) < keep:
            lst.append((t, r["evalue"]))
    return first, allk


def agree(T, ids):
    sc = sorted(ids); k = len(sc) // 2; o = Counter()
    for i, s in enumerate(sc):
        r = T.get(s, []); pep = ids[s][0]; oth = ids[sc[(i + k) % len(sc)]][0] if len(sc) > 1 else ""
        o["n"] += 1; o["tagged"] += bool(r)
        for N in (1, 5, 25):
            o[f"top{N}"] += any(C.hit(x[0], pep) for x in r[:N])
        for N in (5, 25):
            o[f"chance{N}"] += any(C.hit(x[0], oth) for x in r[:N])
    return o


def classify(T0, T1, ids):
    c = Counter()
    for s, (pep, _) in ids.items():
        a = [x[0] for x in T0.get(s, [])]; b = [x[0] for x in T1.get(s, [])]
        sa, sb = set(a), set(b)
        g = any(C.hit(t, pep) and t not in sa and respellings(t) & sa for t in b)
        l = any(C.hit(t, pep) and t not in sb and respellings(t) & sb for t in a)
        c["both" if g and l else "gain" if g else "loss" if l else "neither"] += 1
    return c


def changed(T0, T1):
    rows = sum(abs(len(T0.get(s, [])) - len(T1.get(s, []))) + sum(1 for x, y in zip(T0.get(s, []), T1.get(s, []))
                                                                    if x != y) for s in set(T0) | set(T1))
    spectra = sum(T0.get(s) != T1.get(s) for s in set(T0) | set(T1))
    return rows, spectra


def cpu(path):
    try:
        e, u, s, m = open(path).read().split()[:4]
        return float(u) + float(s)
    except (OSError, ValueError):
        raise C.Invalid(f"no timing {path}")


def main():
    runs_tsv, W, out = sys.argv[1:4]
    with open(runs_tsv) as f:
        roles = {l.split("\t")[2] for l in f.read().splitlines()[1:] if l}
    pilot = roles == {"pilot"}
    if not pilot and not roles <= {"heldout", "control"}:
        raise C.Invalid(f"roles {roles}: a pilot manifest and a held-out manifest are scored apart")
    runs = C.load_manifest(runs_tsv, COLS, {"pilot": None} if pilot else {"heldout": None, "control": 4})
    P = lambda arm, r, f="tags.tsv": os.path.join(C.job_dir(W, arm, r), f)
    tot = {"W0": Counter(), "W1": Counter()}; ev = Counter(); per = {}; integ = defaultdict(list)
    by_study = defaultdict(Counter); rep = Counter(); new_rows = 0
    for r in runs:
        run = r["run"]
        if r["role"] == "control":
            for f in ("tags.tsv", "tags.census.tsv", "qc.tsv"):
                if not C.same_nonempty(P("P0", r, f), P("P1", r, f)):
                    integ["I2"].append(f"{run} {f}")
            continue
        T = C.truth(r)
        C.join_check(run, T, C.census_scans(P("W0", r, "tags.census.tsv")), TRUTH_FLOOR)
        (T0, k0), (T1, k1) = top(P("W0", r)), top(P("W1", r))
        a0, a1 = agree(T0, T), agree(T1, T)
        c = classify(T0, T1, T)
        per[run] = {"W0": dict(a0), "W1": dict(a1), "classes": dict(c)}
        ev.update(c); by_study[r["study"]].update(c)
        if pilot:
            continue
        tot["W0"].update(a0); tot["W1"].update(a1)
        new_rows += len(k1 - k0)
        rc, sc = changed(T0, T1); rep["rows_changed"] += rc; rep["spectra_changed"] += sc
        rep["cpu_W0"] += cpu(P("W0", r, "time.txt")); rep["cpu_W1"] += cpu(P("W1", r, "time.txt"))
        for f in ("tags.tsv", "tags.census.tsv", "qc.tsv"):
            if not C.same_nonempty(P("D0", r, f), P("D1", r, f)):
                integ["I1"].append(f"{run} {f}")
    events = ev["gain"] + ev["loss"]
    if pilot:
        rate = events / len(runs)
        need = math.ceil(TARGET_EVENTS / rate) if rate > 0 else None
        res = {"pilot": True, "runs": len(runs), "classes": dict(ev), "events_per_run": rate,
               "heldout_runs": None if need is None or need > MAX_RUNS else max(30, need),
               "feasible": need is not None and need <= MAX_RUNS, "per_run": per}
        json.dump(res, open(out, "w"), indent=1, sort_keys=True)
        print("PILOT", rate, res["feasible"])
        return
    fr = lambda arm, k: tot[arm][k] / tot[arm]["n"]
    d = {k: fr("W1", k) - fr("W0", k) for k in ("top1", "top5", "top25", "chance5", "chance25")}
    p = C.sign_p(ev["gain"], ev["loss"])
    consistent = all(c["gain"] >= c["loss"] for c in by_study.values() if c["gain"] + c["loss"] >= 5)
    gates = {
        "A1-A3": {"d": {k: d[k] for k in ("top1", "top5", "top25")},
                  "pass": d["top1"] >= -0.002 and d["top5"] >= -0.001 and d["top25"] >= -0.0005},
        "C1": {"d": {k: d[k] for k in ("chance5", "chance25")},
               "pass": d["chance5"] <= 0.001 and d["chance25"] <= 0.002},
        "S1": {"classes": dict(ev), "p": p, "decidable": events >= MIN_EVENTS, "per_study_consistent": consistent,
               "pass": events >= MIN_EVENTS and ev["gain"] > ev["loss"] and p < 0.05 and consistent},
        "I1": {"failures": integ["I1"], "pass": not integ["I1"]},
        "I2": {"failures": integ["I2"], "pass": not integ["I2"]},
        "I3": {"new_rows_W1": new_rows, "pass": new_rows > 0},
    }
    verdict = "PASS" if all(g["pass"] for g in gates.values()) else (
        "NOT_DECIDABLE" if not gates["S1"]["decidable"] else "FAIL")
    rep["cpu_ratio"] = rep["cpu_W1"] / rep["cpu_W0"] if rep["cpu_W0"] else float("nan")
    json.dump({"verdict": verdict, "gates": gates, "reported": dict(rep),
               "per_study": {s: dict(c) for s, c in by_study.items()},
               "pooled": {a: dict(c) for a, c in tot.items()}, "per_run": per},
              open(out, "w"), indent=1, sort_keys=True)
    print(verdict, json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
