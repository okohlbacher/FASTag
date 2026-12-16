#!/usr/bin/env python3
"""Development dry run only (PREREG-recon-loc-detail §8.2): Sage PSMs -> the scorer's `library` truth format.

usage: dev_truth_sage.py out.tsv results.sage.tsv [...]

Keeps rank 1, target (label 1), spectrum_q <= 0.01 and exactly one +79.966 modification (Sage's best isoform, as
in development: output/wave-2026-12-02/f5-followups/eval_fu.py). site = the 0-based index of the phosphorylated
residue; other_mods = the indices of any other variable modification (the static +57.021 on C is not one).
A scan with two different records is dropped. Standard library.
"""
import csv, os, re, sys

PH, CAM = 79.96633, 57.021464
TOK = re.compile(r"([A-Z])((?:\[[+-][0-9.]+\])*)")


def parse(p):
    """'EELEQQT[+79.96633]DGDC[+57.021465]K' -> (sequence, phospho indices, other indices)."""
    nterm = p.startswith("[")  # an N-terminal modification: counted as other on residue 0
    p = re.sub(r"^(\[[+-][0-9.]+\])+-?", "", p)
    seq, ph, other = [], [], set()
    for m in TOK.finditer(p):
        i = len(seq); seq.append(m.group(1))
        for d in re.findall(r"\[([+-][0-9.]+)\]", m.group(2)):
            d = float(d)
            if abs(d - PH) < 0.01:
                ph.append(i)
            elif not (m.group(1) == "C" and abs(d - CAM) < 0.01):
                other.add(i)
    if nterm:
        other.add(0)
    return "".join(seq), ph, other


def main():
    out, keep, bad = sys.argv[1], {}, set()
    for path in sys.argv[2:]:
        with open(path) as f:
            for r in csv.DictReader(f, delimiter="\t"):
                if r["rank"] != "1" or r["label"] != "1" or not float(r["spectrum_q"]) <= 0.01:
                    continue
                seq, ph, other = parse(r["peptide"])
                if len(ph) != 1:
                    continue
                run = os.path.splitext(os.path.basename(r["filename"]))[0]
                scan = int(re.search(r"scan=(\d+)", r["scannr"]).group(1))
                rec = (seq, ph[0], ";".join(str(i) for i in sorted(other)))
                k = (run, scan)
                if k in bad:
                    continue
                if k in keep and keep[k] != rec:
                    del keep[k]; bad.add(k); continue
                keep[k] = rec
    with open(out, "w") as f:
        f.write("run\tscan\tpeptide\tsite\tother_mods\n")
        for (run, scan), (seq, site, other) in sorted(keep.items()):
            f.write(f"{run}\t{scan}\t{seq}\t{site}\t{other}\n")
    print(f"{len(keep)} PSMs, {len(bad)} conflicting scans dropped", file=sys.stderr)


if __name__ == "__main__":
    main()
