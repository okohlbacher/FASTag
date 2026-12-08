#!/usr/bin/env python3
"""PREREG-gap-groups scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Truth readers and the agreement unit come from ../extension-da-stop/score.py (hashed with this file).
Roles: heldout (W0 W1 D0 D1), control (P0 P1), pilot (W0 W1; with only pilot runs the result is the sizing).
Exit 2 = invalid input.
"""
import csv, filecmp, importlib.util, json, math, os, re, sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("ext", os.path.join(HERE, "..", "extension-da-stop", "score.py"))
E = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(E)
Invalid, fold, hit, TRUTH = E.Invalid, E.fold, E.hit, E.TRUTH

MASS = dict(G=57.02146, A=71.03711, S=87.03203, P=97.05276, V=99.06841, T=101.04768, C=160.03065, L=113.08406,
            N=114.04293, D=115.02694, Q=128.05858, K=128.09496, E=129.04259, M=131.04049, H=137.05891,
            F=147.06841, R=156.10111, Y=163.06333, W=186.07931)


def rows_of(path, keep=25):
    """scan -> [(tag, charge, nterm, cterm, length)] first `keep` rows in file order."""
    if not os.path.exists(path):
        raise Invalid(f"missing {path}")
    out = {}
    with open(path) as f:
        h = f.readline().rstrip("\n").split("\t"); ix = {c: i for i, c in enumerate(h)}
        for line in f:
            c = line.rstrip("\n").split("\t")
            m = re.search(r"scan=(\d+)", c[0])
            if not m:
                continue
            lst = out.setdefault(int(m.group(1)), [])
            if len(lst) < keep:
                lst.append((fold(c[ix["tag"]]), c[ix["charge"]], c[ix["nterm_mass"]], c[ix["cterm_mass"]],
                            c[ix["length"]]))
    return out


def tmass(t):
    return sum(MASS.get(x, float("nan")) for x in t)


def respelling(a, b):
    return a[0] != b[0] and a[1:] == b[1:] and abs(tmass(a[0]) - tmass(b[0])) <= 0.001


def agree(T, ids):
    sc = sorted(ids); k = len(sc) // 2; o = Counter()
    for i, s in enumerate(sc):
        r = T.get(s, []); pep = ids[s]; oth = ids[sc[(i + k) % len(sc)]] if len(sc) > 1 else ""
        o["n"] += 1; o["tagged"] += bool(r)
        for N in (1, 5, 25):
            o[f"top{N}"] += any(hit(x[0], pep) for x in r[:N])
        for N in (5, 25):
            o[f"chance{N}"] += any(hit(x[0], oth) for x in r[:N])
    return o


def iso(T0, T1, ids):
    g = l = 0
    for s, pep in ids.items():
        a, b = T0.get(s, []), T1.get(s, [])
        sa, sb = {x[0] for x in a}, {x[0] for x in b}
        g += any(hit(x[0], pep) and x[0] not in sa and any(respelling(x, y) for y in a) for x in b)
        l += any(hit(x[0], pep) and x[0] not in sb and any(respelling(x, y) for y in b) for x in a)
    return g, l


def sign_p(g, l):
    n = g + l
    return sum(math.comb(n, k) for k in range(g, n + 1)) / 2 ** n if n else 1.0


def main():
    runs_tsv, W, out = sys.argv[1:4]
    with open(runs_tsv) as f:
        runs = list(csv.DictReader(f, delimiter="\t"))
    P = lambda arm, run, f="tags.tsv": os.path.join(W, arm, run, f)
    tot = {"W0": Counter(), "W1": Counter()}
    G = L = 0; per = {}; integ = defaultdict(list); changed_any = False
    for r in runs:
        run, role = r["run"], r["role"]
        if role == "control":
            for f in ("tags.tsv", "tags.census.tsv", "qc.tsv"):
                if not filecmp.cmp(P("P0", run, f), P("P1", run, f), shallow=False):
                    integ["I2"].append(f"{run} {f}")
            continue
        ids, _ = TRUTH[r["truth_kind"]](r["truth"], run)
        T0, T1 = rows_of(P("W0", run)), rows_of(P("W1", run))
        a0, a1 = agree(T0, ids), agree(T1, ids)
        g, l = iso(T0, T1, ids)
        per[run] = {"W0": dict(a0), "W1": dict(a1), "iso_gain": g, "iso_loss": l}
        if role == "pilot":
            G += g; L += l; continue
        tot["W0"].update(a0); tot["W1"].update(a1); G += g; L += l
        if len(ids) < 300 or a0["tagged"] < 0.5 * len(ids):
            integ["I4"].append(f"{run}: {len(ids)} truth, {a0['tagged']} tagged")
        for f in ("tags.tsv", "tags.census.tsv", "qc.tsv"):
            if not filecmp.cmp(P("D0", run, f), P("D1", run, f), shallow=False):
                integ["I1"].append(f"{run} {f}")
        k0 = {(s, x[0]) for s, v in T0.items() for x in v}
        changed_any |= any((s, x[0]) not in k0 for s, v in T1.items() for x in v)
    pilots = [r for r in runs if r["role"] == "pilot"]
    if pilots and len(pilots) == len(runs):
        rate = (G + L) / len(pilots)
        n = 64 if rate <= 0 else max(30, math.ceil(30 / rate))
        res = {"pilot": True, "runs": len(pilots), "discordant": G + L, "per_run_rate": rate,
               "heldout_runs": min(n, 64), "feasible": rate >= 30 / 64, "per_run": per}
        json.dump(res, open(out, "w"), indent=1, sort_keys=True); print("PILOT", rate, res["feasible"]); return
    if not tot["W0"]["n"]:
        raise Invalid("no held-out runs")
    fr = lambda arm, k: tot[arm][k] / tot[arm]["n"]
    d = {k: fr("W1", k) - fr("W0", k) for k in ("top1", "top5", "top25", "chance5", "chance25")}
    p = sign_p(G, L)
    gates = {
        "A1-A3": {"d": {k: d[k] for k in ("top1", "top5", "top25")},
                  "pass": d["top1"] >= -0.002 and d["top5"] >= -0.001 and d["top25"] >= -0.0005},
        "C1": {"d": {k: d[k] for k in ("chance5", "chance25")},
               "pass": d["chance5"] <= 0.001 and d["chance25"] <= 0.002},
        "S1": {"iso_gain": G, "iso_loss": L, "p": p, "decidable": G + L >= 15, "pass": G + L >= 15 and G > L and p < 0.05},
        "I1": {"failures": integ["I1"], "pass": not integ["I1"]},
        "I2": {"failures": integ["I2"], "pass": not integ["I2"]},
        "I3": {"pass": changed_any},
        "I4": {"failures": integ["I4"], "pass": not integ["I4"]},
    }
    verdict = "PASS" if all(g["pass"] for g in gates.values()) else (
        "NOT_DECIDABLE" if not gates["S1"]["decidable"] else "FAIL")
    json.dump({"verdict": verdict, "gates": gates, "pooled": {a: dict(c) for a, c in tot.items()}, "per_run": per},
              open(out, "w"), indent=1, sort_keys=True)
    print(verdict, json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
