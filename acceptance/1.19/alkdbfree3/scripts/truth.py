#!/usr/bin/env python3
"""Truth table of the alkdbfree3 held-out projects: the reader's decision (one reader, PRIDE record text only, before
any FASTag run on these projects), read in draw order per class up to READ[cls]. The decisions are in
inputs/reader_decisions.tsv (pxd, class, decision = eligible | excluded, reason); a drawn project inside the read
range without a decision row is an error. Eligible: one reagent stated in the sample processing (NONE: grades A to C
of classify.py) with no contradicting search setting. Each class keeps its first CAP[cls] eligible projects in draw
order; the rest of the eligible ones are spares (eligible_not_used), used in draw order when a project has no
qualifying run (stage.py).
usage: truth.py <draw_order.tsv> <candidates.tsv> <reader_decisions.tsv> <out truth.tsv>"""
import csv, sys
CAP = {"CAM": 40, "PROP": 25, "NEM": 25, "MMTS": 20, "NONE": 20}
READ = {"CAM": 60, "PROP": 45, "NEM": 999, "MMTS": 60, "NONE": 35}
NAME = {"CAM": "Carbamidomethyl", "PROP": "Propionamide", "NEM": "Nethylmaleimide", "MMTS": "Methylthio", "NONE": "none"}
order = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
cand = {r["pxd"]: r for r in csv.DictReader(open(sys.argv[2]), delimiter="\t")}
dec = {(r["class"], r["pxd"]): r for r in csv.DictReader(open(sys.argv[3]), delimiter="\t")}
kept = {}
missing = []
with open(sys.argv[4], "w") as out:
    out.write("pxd\tclass\ttruth\tdraw_rank\tdecision\treason\trule\tquote\n")
    for r in order:
        cls, rank = r["class"], int(r["draw_rank"])
        if cls not in READ or rank > READ[cls]:
            continue
        d = dec.get((cls, r["pxd"]))
        if d is None:
            missing.append(f"{cls}:{r['pxd']}")
            continue
        if d["decision"] == "excluded":
            decision, reason = "excluded", d["reason"]
        elif d["decision"] != "eligible":
            sys.exit(f"bad decision {d['decision']} for {r['pxd']}")
        elif kept.get(cls, 0) >= CAP[cls]:
            decision, reason = "eligible_not_used", f"class cap {CAP[cls]} reached"
        else:
            decision, reason = "heldout", "-"
            kept[cls] = kept.get(cls, 0) + 1
        c = cand[r["pxd"]]
        out.write("\t".join([r["pxd"], cls, NAME[cls], str(rank), decision, reason, c["rule"], c["quote"]]) + "\n")
if missing:
    sys.exit("no reader decision for: " + " ".join(missing))
print(kept)
