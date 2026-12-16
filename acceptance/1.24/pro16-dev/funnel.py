#!/usr/bin/env python3
"""Why a Sage PSM has no FASTag survey sample on its peptide: the placement funnel, by Sage modification class.

usage: funnel.py sage.tsv filename tags.tsv recon.tsv delta_spectra.tsv [--floor 8]
Classes: single-modification PSMs (P+16, M+16, W+16, W+32, N/Q+0.984), all P+16 PSMs, and unmodified PSMs.
Steps per PSM: no tag at all; no tag of >= floor residues; a tag >= floor but none places (not in recon.tsv);
placed but not sampled (clamped flank); sampled on another peptide or shift; sampled on Sage's peptide and shift.
"""
import argparse, csv, sys
from collections import Counter, defaultdict

sys.path.insert(0, __import__("os").path.dirname(__file__))
from site_classes import parse, fold  # noqa: E402

csv.field_size_limit(1 << 30)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sage"); ap.add_argument("filename"); ap.add_argument("tags"); ap.add_argument("recon")
    ap.add_argument("delta_spectra"); ap.add_argument("--floor", type=int, default=8)
    a = ap.parse_args()
    psms = {}
    for r in csv.DictReader(open(a.sage), delimiter="\t"):
        if r["label"] != "1" or float(r["spectrum_q"]) > 0.01 or (a.filename and r["filename"] != a.filename):
            continue
        seq, mods = parse(r["peptide"])
        classes = []
        if not mods:
            classes.append("unmodified")
        if any(res == "P" and abs(m - 15.9949) < 0.01 for _, res, m in mods):
            classes.append("P+16 (any)")
        if len(mods) == 1:
            _, res, m = mods[0]
            classes.append(f"single {res}{m:+.3f}")
        psms[r["scannr"]] = (seq, sum(m for *_, m in mods), classes)
    maxlen = defaultdict(int)
    for r in csv.DictReader(open(a.tags), delimiter="\t"):
        if r["spectrum"] in psms:
            maxlen[r["spectrum"]] = max(maxlen[r["spectrum"]], int(r["length"]))
    placed = set()
    for r in csv.DictReader(open(a.recon), delimiter="\t"):
        if r["spectrum"] in psms:
            placed.add(r["spectrum"])
    ds = {r["spectrum"]: r for r in csv.DictReader(open(a.delta_spectra), delimiter="\t") if r["spectrum"] in psms}
    tab = defaultdict(Counter)
    for sid, (seq, d, classes) in psms.items():
        if sid not in maxlen:
            step = "1 no tag"
        elif maxlen[sid] < a.floor:
            step = f"2 no tag >= {a.floor}"
        elif sid not in placed:
            step = "3 tags >= floor, none placed"
        elif sid not in ds:
            step = "4 placed, clamped"
        elif fold(ds[sid]["peptide"]) != fold(seq) or abs(float(ds[sid]["delta_full"] or 0) - d) > 0.02:
            step = "5 sampled, other peptide or shift"
        else:
            step = "6 sampled, same peptide and shift"
        for c in classes:
            tab[c][step] += 1
            tab[c]["n"] += 1
    steps = ["1 no tag", f"2 no tag >= {a.floor}", "3 tags >= floor, none placed", "4 placed, clamped",
             "5 sampled, other peptide or shift", "6 sampled, same peptide and shift"]
    print("class\tn\t" + "\t".join(steps))
    for c in sorted(tab, key=lambda c: -tab[c]["n"]):
        if tab[c]["n"] >= 20:
            n = tab[c]["n"]
            print(c + f"\t{n}\t" + "\t".join(f"{tab[c][s]} ({100 * tab[c][s] / n:.0f}%)" for s in steps))


if __name__ == "__main__":
    main()
