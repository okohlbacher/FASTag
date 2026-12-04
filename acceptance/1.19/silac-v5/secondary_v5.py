"""PREREG-silac-v5 section 4, secondary (decides nothing): per run and label, the format-4 call, its basis, the MS1
check of the heavy-only call and its counts, the format-2 tag-end share, and the truth.

Usage: python3 -I secondary_v5.py TRUTH_TSV RUNS_TSV OUT_TSV
Prints: the MS1 check by truth (present / absent / ambiguous) and class; every call with basis tag_ends; every
light-only run with a format-4 SILAC call.
"""
import collections, csv, os, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
KEYS = ("call", "basis", "ms1_check", "heavy_ends", "heavy_light_partner", "heavy_light_decoys", "heavy_enrichment",
        "heavy_enrichment_decoys", "pairs", "decoys")


def report(path):
    out = {}
    if path and os.path.exists(path):
        for r in csv.reader(open(path), delimiter="\t"):
            if len(r) >= 3: out[(r[0], r[1])] = r[2]
    return out


def main():
    truth_p, runs_p, out_p = sys.argv[1:4]
    truth = {(r["pxd"], r["file"]): r for r in csv.DictReader(open(truth_p), delimiter="\t")}
    runs = {(r["pxd"], r["file"]): r for r in csv.DictReader(open(runs_p), delimiter="\t")}
    rows, by = [], collections.Counter()
    for key, t in sorted(truth.items()):
        rp = report(runs.get(key, {}).get("label_tsv", ""))
        for L in LABELS:
            r = dict(pxd=key[0], file=key[1], instrument_class=t["instrument_class"], design=t["design"], label=L,
                     truth=t["truth_" + L], silac4=rp.get(("silac4", "silac"), "-"),
                     s2_share=rp.get(("silac2", L + ".share"), "-"))
            for k in KEYS: r[k] = rp.get(("ms1pair", L + "." + k), "-")
            rows.append(r)
            by[(t["instrument_class"], r["truth"], r["ms1_check"])] += 1
    with open(out_p, "w") as f:
        w = csv.DictWriter(f, list(rows[0]), delimiter="\t"); w.writeheader(); w.writerows(rows)
    print("MS1 check by class, truth and value:")
    for k in sorted(by): print(" ", *k, by[k])
    print("Calls by tag ends:")
    for r in rows:
        if r["basis"] == "tag_ends": print(" ", r["pxd"], r["file"], r["label"], "truth", r["truth"], "check", r["ms1_check"],
                                           "share", r["s2_share"], "heavy_ends", r["heavy_ends"], "enr", r["heavy_enrichment"],
                                           "/", r["heavy_enrichment_decoys"], "partners", r["heavy_light_partner"], "/", r["heavy_light_decoys"])
    print("Light-only runs with a format-4 SILAC call:")
    seen = set()
    for r in rows:
        if r["design"] == "light-only" and r["silac4"] not in ("none", "-") and (r["pxd"], r["file"]) not in seen:
            seen.add((r["pxd"], r["file"])); print(" ", r["pxd"], r["file"], r["silac4"])


if __name__ == "__main__":
    main()
