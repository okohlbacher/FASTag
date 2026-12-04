#!/usr/bin/env python3
"""Synthetic test of score.py (alkdbfree3): builds fake reports for 30 runs and checks every verdict path. Prints SYNTHETIC TEST PASS."""
import csv, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import score

def rep(d, call):
    d.mkdir(parents=True, exist_ok=True)
    with open(d / "alkt.tsv", "w") as f:
        f.write("section\tkey\tvalue\tn\tdescription\n")
        if call == "no_call":
            f.write("alkylation_tags_call\tstatus\tno_call\t0\t-\n")
        else:
            f.write(f"alkylation_tags_call\tstatus\tcall\t0\t-\nalkylation_tags_call\treagent\t{call}\t0\t-\n")

def run(spec):
    t = Path(tempfile.mkdtemp())
    man = []
    for i, (truth, calls) in enumerate(spec):
        p = f"PXD{i:06d}"
        man.append({"pxd": p, "class": "-", "truth": truth, "run": "-"})
        for a, c in zip(score.ARMS, calls):
            if c != "no_report":
                rep(t / a / p, c)
    return score.evaluate(man, t)

C, P, N, M, Z = "Carbamidomethyl", "Propionamide", "Nethylmaleimide", "Methylthio", "none"
nc = "no_call"
base = [(C, [nc, C, nc, C, C])] * 12 + [(P, [nc, P, nc, P, P])] * 4 + [(N, [nc, nc, N, N, N])] * 8 + [(M, [M, M, M, M, M])] * 5 + [(Z, [nc] * 5)] * 4
_, res, v = run(base)
assert v == {"A": "PASS", "B": "PASS", "G": "PASS", "G_MMTS": "PASS"}, v
bad = base + [(Z, [nc, C, nc, C, nc]), (M, [nc, P, nc, P, nc])]
_, res, v = run(bad)
assert v["A"] == "FAIL" and v["G"] == "PASS", v  # two wrong CAM/Prop calls on other truths; the gate removes them
few = [(C, [nc, nc, nc, nc, nc])] * 12 + base[12:]
_, res, v = run(few)
assert v["A"] == "FAIL", v
lost = [(C, [nc, C, nc, C, nc])] * 12 + base[12:]
_, res, v = run(lost)
assert v["G"] == "FAIL", v
nem_bad = base + [(C, [nc, nc, N, N, N]), (M, [nc, nc, N, N, N])]
_, res, v = run(nem_bad)
assert v["B"] == "FAIL", v
tech = base + [(C, ["no_report"] * 5)] * 5
_, res, v = run(tech)
assert all(x.startswith("INCONCLUSIVE") for x in v.values()), v
# B needs at least 8 NEM runs
nem_few = [x for x in base if x[0] != N] + [(N, [nc, nc, N, N, N])] * 7
_, res, v = run(nem_few)
assert v["B"].startswith("INCONCLUSIVE"), v
# G_MMTS: the gate loses 2 of 5 right Methylthio calls -> FAIL (G overall still PASS: 2 lost allowed)
mm_lost = [x for x in base if x[0] != M] + [(M, [M, M, M, M, nc])] * 2 + [(M, [M, M, M, M, M])] * 3
_, res, v = run(mm_lost)
assert v["G_MMTS"] == "FAIL" and v["G"] == "PASS", v
mm_one = [x for x in base if x[0] != M] + [(M, [M, M, M, M, nc])] + [(M, [M, M, M, M, M])] * 4
_, res, v = run(mm_one)
assert v["G_MMTS"] == "PASS", v
mm_few = [x for x in base if x[0] != M] + [(M, [M, M, M, M, M])] * 4
_, res, v = run(mm_few)
assert v["G_MMTS"].startswith("INCONCLUSIVE"), v
# A: 20 of 22 right (alkdbfree2) fails on the Wilson margin; 30 of 33 passes it
a22 = [(C, [nc, C, nc, C, C])] * 20 + [(Z, [nc, C, nc, C, C])] * 2 + [(N, [nc, nc, N, N, N])] * 8
_, res, v = run(a22)
assert v["A"] == "FAIL" and abs(res["A"]["wilson_lo"] - 0.722) < 0.001, (v, res["A"])
a33 = [(C, [nc, C, nc, C, C])] * 30 + [(Z, [nc, C, nc, C, C])] + [(M, [nc, Z, nc, Z, Z])] * 2 + [(N, [nc, nc, N, N, N])] * 8
_, res, v = run(a33)
assert res["A"]["called"] == 33 and res["A"]["right"] == 30 and v["A"] == "PASS", (v, res["A"])
print("SYNTHETIC TEST PASS")
