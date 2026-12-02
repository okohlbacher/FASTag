#!/usr/bin/env python3
"""Truth table of the held-out projects: the reader's decision (one reader, from the record text only, before any
FASTag run on these projects) for the first 30 drawn per class (NEM: all 21; IAC: not used, its records are
unreliable: 2 of 2 development 'iodoacetic acid' projects behave as CAM and several records search CAM).
Eligible: one reagent stated in the sample processing (or, NONE, grades A/B/C of classify.py) with no
contradicting search setting. Each class keeps its first 20 eligible projects in draw order.
usage: truth.py <draw_order.tsv> <candidates.tsv> <out truth.tsv>"""
import csv, sys
# (class, rank) -> reason for exclusion; every other read rank is eligible
EXCLUDE = {
    "CAM": {6: "probe chemoproteomics, no alkylation reagent stated", 17: "alkylation reagent not stated",
            18: "no reduction/alkylation statement", 22: "NEM exposure then iodoacetamide (two reagents)",
            25: "top-down", 28: "iodoacetamide but propionamide searched (contradiction)"},
    "PROP": {2: "search setting only, no preparation statement", 4: "two workflows (CAM for phospho, propionamide for Ub)",
             5: "acrylamide but CAM searched (contradiction)", 8: "two workflows (CAM / propionamide)",
             9: "two workflows (CAM / propionamide)", 13: "in-gel, propionamide only as a variable search setting",
             14: "CAM and propionamide variable (no statement)", 21: "acrylamide but CAM searched (contradiction)",
             24: "acrylamide for capillary coating, CAM searched", 25: "two workflows (CAM / propionamide)",
             28: "two workflows (CAM / propionamide)", 30: "acrylamide but CAM searched (contradiction)"},
    "NEM": {"PXD042321": "NEM only for one of several extraction methods", "PXD050244": "NEM block then biotin switch, CAM searched",
            "PXD042724": "redox reagents, NEM variable with glutathione and sulfinic forms", "PXD020270": "NEM then maleimide-PEG2-biotin"},
    "MMTS": {3: "no alkylation statement", 7: "search setting only", 20: "MMTS but CAM searched (contradiction)",
             21: "search setting only (ProteinPilot)", 30: "MMTS but CAM searched (contradiction)"},
    "NONE": {1: "propionamide searched (gel?)", 3: "synthetic peptides", 4: "protocol by reference only; trioxidation (C)",
             5: "one-cysteine protein (no informative C)", 16: "covalent cysteine adducts searched",
             22: "sample source not described"},
}
READ = {"CAM": 30, "PROP": 30, "NEM": 21, "MMTS": 30, "NONE": 30}
CAP = 20
order = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
cand = {r["pxd"]: r for r in csv.DictReader(open(sys.argv[2]), delimiter="\t")}
truth_name = {"CAM": "Carbamidomethyl", "PROP": "Propionamide", "NEM": "Nethylmaleimide", "MMTS": "Methylthio", "NONE": "none"}
kept = {}
with open(sys.argv[3], "w") as out:
    out.write("pxd\tclass\ttruth\tdraw_rank\tdecision\treason\trule\tquote\n")
    for r in order:
        cls, rank = r["class"], int(r["draw_rank"])
        if cls not in READ or rank > READ[cls]:
            continue
        ex = EXCLUDE.get(cls, {})
        reason = ex.get(rank) or ex.get(r["pxd"])  # NEM was read before the per-class draw: keyed by PXD
        if reason:
            dec = "excluded"
        elif kept.get(cls, 0) >= CAP:
            dec, reason = "eligible_not_used", f"class cap {CAP} reached"
        else:
            dec, reason = "heldout", "-"
            kept[cls] = kept.get(cls, 0) + 1
        c = cand[r["pxd"]]
        out.write("\t".join([r["pxd"], cls, truth_name[cls], str(rank), dec, reason, c["rule"], c["quote"]]) + "\n")
print(kept)
