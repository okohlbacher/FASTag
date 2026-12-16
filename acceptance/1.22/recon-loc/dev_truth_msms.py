#!/usr/bin/env python3
"""Development dry run only (PREREG-recon-loc-detail §8.2, §10): the `library` dev truth (dev_truth_sage.py) rewritten
as a MaxQuant msms.txt, so the scorer's `msms` path (MaxQuant parsing, probability argmax, the 0.75 cut, the scan
join against the census) runs end to end on development RAWs. No development study deposits an msms.txt
(PXD003531 has only peptides, sites and proteinGroups tables), so this is the only way to run that path before the
freeze. Standard library.

usage: dev_truth_msms.py dev_truth.tsv msms.txt

Per truth row: Raw file = run, Scan number = scan, Sequence = peptide, Modified sequence with "(Phospho (STY))"
after the site and "(Oxidation (M))" (on M) or "(Other)" after every other_mods index, Reverse empty, PEP 0.001.
Phospho (STY) Probabilities: the site 0.97, the rest 0.03 shared by the other S/T/Y (so the argmax is the site and
every row is confident, as in the library format).
"""
import csv, sys


def main():
    src, out = sys.argv[1:3]
    cols = ["Raw file", "Scan number", "Sequence", "Modified sequence", "Phospho (STY) Probabilities", "Reverse", "PEP"]
    n = 0
    with open(src) as f, open(out, "w") as g:
        g.write("\t".join(cols) + "\n")
        for r in csv.DictReader(f, delimiter="\t"):
            pep, site = r["peptide"], int(r["site"])
            other = {int(x) for x in (r.get("other_mods") or "").split(";") if x != ""}
            mod, prob = [], []
            sty = [i for i, c in enumerate(pep) if c in "STY" and i != site]
            for i, c in enumerate(pep):
                mod.append(c)
                if i == site:
                    mod.append("(Phospho (STY))")
                if i in other:
                    mod.append("(Oxidation (M))" if c == "M" else "(Other)")
                prob.append(c)
                if i == site:
                    prob.append("(0.97)")
                elif i in sty:
                    prob.append(f"({0.03 / len(sty):.4f})")
            g.write("\t".join([r["run"], r["scan"], pep, "_" + "".join(mod) + "_", "".join(prob), "", "0.001"]) + "\n")
            n += 1
    print(f"{n} rows", file=sys.stderr)


if __name__ == "__main__":
    main()
