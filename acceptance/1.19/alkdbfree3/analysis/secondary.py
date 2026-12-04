#!/usr/bin/env python3
"""Secondary tables of alkdbfree3 (no verdict; section 7 of the preregistration): per stratum and arm the calls and
no-call reasons, the gate verdicts of ABG with the called form's immonium rate, and the calls that differ between
arms. Reads manifest.tsv and runs/<arm>/<pxd>/alkt.tsv. usage: secondary.py <manifest.tsv> <runs dir>"""
import csv, sys
from collections import Counter, defaultdict
from pathlib import Path
ARMS = ["0", "A", "B", "AB", "ABG"]


def rep(f):
    d = {}
    if not f.exists():
        return None
    for line in open(f):
        p = line.rstrip("\n").split("\t")
        if len(p) >= 4:
            d[(p[0], p[1])] = (p[2], p[3])
    return d


def call(d):
    if d is None:
        return "no_report"
    if d.get(("alkylation_tags_call", "status"), ("",))[0] == "call":
        return d[("alkylation_tags_call", "reagent")][0]
    return "no_call:" + d.get(("alkylation_tags_call", "reason"), ("?",))[0]


man = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
runs = Path(sys.argv[2])
reps = {a: {r["pxd"]: rep(runs / a / r["pxd"] / "alkt.tsv") for r in man} for a in ARMS}
calls = {a: {p: call(d) for p, d in reps[a].items()} for a in ARMS}
truths = sorted({r["truth"] for r in man})
print("## Calls per stratum and arm\n")
for t in truths:
    ps = [r["pxd"] for r in man if r["truth"] == t]
    print(f"**{t}** ({len(ps)} runs)\n")
    print("| arm | " + " | ".join(["calls (value: runs)"]) + " |\n|---|---|")
    for a in ARMS:
        c = Counter(calls[a][p] for p in ps)
        print(f"| {a} | " + ", ".join(f"{k}: {v}" for k, v in sorted(c.items(), key=lambda x: -x[1])) + " |")
    print()
print("## Immonium gate (ABG): verdict per stratum, rate of the called form\n")
print("| truth | pxd | AB call | ABG call | verdict | seeable n | rate | F/Y reference |\n|---|---|---|---|---|---|---|---|")
for r in man:
    d = reps["ABG"][r["pxd"]] or {}
    v = d.get(("alkt_form", "immonium_gate.verdict"), ("-", "-"))
    if v[0] in ("-", "no_reagent_call"):
        continue
    cab = calls["AB"][r["pxd"]]
    rate = d.get(("alkt_form", "immonium." + cab), ("-", "-")) if not cab.startswith("no_") else ("-", "-")
    ref = d.get(("alkt_form", "immonium_gate.reference"), ("-", "-"))
    print(f"| {r['truth']} | {r['pxd']} | {cab} | {calls['ABG'][r['pxd']]} | {v[0]} | {v[1]} | {rate[0]} | {ref[0]} ({ref[1]}) |")
print("\n## Runs whose call differs between arms\n")
print("| truth | pxd | " + " | ".join(ARMS) + " |\n|---|---|" + "---|" * len(ARMS))
for r in man:
    cs = [calls[a][r["pxd"]] for a in ARMS]
    if len(set(cs)) > 1:
        print(f"| {r['truth']} | {r['pxd']} | " + " | ".join(cs) + " |")
print("\n## Wrong calls (call is a reagent or none that differs from the truth)\n")
for a in ARMS:
    w = [(r["truth"], r["pxd"], calls[a][r["pxd"]]) for r in man
         if not calls[a][r["pxd"]].startswith("no_") and calls[a][r["pxd"]] != r["truth"]]
    print(f"- arm {a}: {len(w)}" + (": " + "; ".join(f"{p} truth {t} called {c}" for t, p, c in w) if w else ""))
