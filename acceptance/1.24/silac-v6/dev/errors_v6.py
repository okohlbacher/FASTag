"""silac-next: the scored errors (false-present, missed) per variant, and the false SILAC runs, of one eval set/rule.

Usage: python3 -I errors_v6.py EVALDIR/<set>/<rule> VARIANT...
"""
import csv, os, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
d, variants = sys.argv[1], sys.argv[2:]
for v in variants:
    print(f"== {v}")
    for r in csv.DictReader(open(os.path.join(d, v, "per_run.tsv")), delimiter="\t"):
        for L in LABELS:
            t, c = r[f"truth_{L}"], r[f"call_{L}"]
            if (t == "absent" and c.startswith("present")) or (t == "present" and not c.startswith("present")):
                sh = float(r[f"shift_{L}"] or 0)
                print(f"  {t:7} {r['pxd']} {r['file'][:40]:40} {L:5} {c:22} pairs {r[f'pairs_{L}']:>5} decoys {r[f'decoys_{L}']:>7}"
                      f" shift {sh:.5f} {r[f'shiftck_{L}'] or '-':4} y1 {r[f'y1_{L}']:4} conf {r[f'y1c_{L}'] or '-'} both"
                      f" {r[f'y1b_{L}'] or '-'} lowres {r[f'y1lr_{L}'] or '-'} design {r['design']}")
        if r["v3_false"] == "True":
            print(f"  FALSE-SILAC {r['pxd']} {r['file'][:40]} {r['v3_silac']}")
