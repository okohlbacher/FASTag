#!/usr/bin/env python3
"""PREREG-recon-loc-detail §3.1 (r3e: after the freeze tag, §3.2; PXD009449 is spent): NY truth (PXD009449
ProteomeTools pY pool) in the scorer's `library` format, from the authors' own MaxQuant search of the run
(SEARCH_Ymod_Phospho.zip, msms.txt). Standard library; uses score.py's MaxQuant parsing.

usage: ny_truth.py msms.txt RUN out.tsv [sequences.fasta out.fasta]

Keeps rows of RUN ('Raw file'), Reverse != '+', PEP <= 0.01, whose Sequence holds exactly one Y and whose
Modified sequence carries exactly one phosphorylation: the synthesis site is that Y, whatever residue the search
localized the phosphate on (the peptide identity comes from the authors' search, the site from the synthesis).
other_mods = the indices of other modifications. A scan with two different records is dropped. A Modified
sequence that does not spell Sequence is invalid input (exit 2).
The deposited sequences.fasta names every packet ">Packet: <name>": six entries share the identifier "Packet:".
With the optional arguments the FASTA is rewritten with the packet's name as the identifier (">PTM_Trainingskit_Ymod
Packet: PTM_Trainingskit_Ymod"), sequences unchanged, so FASTag's `protein` column and the scorer's FASTA lookup are
unambiguous; every truth peptide must lie in that FASTA (else exit 2).
"""
import csv, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # no __pycache__ next to frozen files (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(HERE, "..", "optins-common"))
import score as S  # noqa: E402
import common as C  # noqa: E402


def main():
    path, run, out = sys.argv[1:4]
    keep, bad, n_rows, why = {}, set(), 0, {}
    with C.opn(path) as f:
        rd = csv.DictReader(f, delimiter="\t")
        for c in ("Raw file", "Scan number", "Sequence", "Modified sequence", "Reverse", "PEP"):
            if c not in rd.fieldnames:
                raise C.Invalid(f"{path}: no column {c}")
        for r in rd:
            if r["Raw file"] != run:
                continue
            n_rows += 1
            if r["Reverse"] == "+" or not float(r["PEP"]) <= 0.01:
                why["reverse_or_pep"] = why.get("reverse_or_pep", 0) + 1; continue
            seq, mods = S.mq_mods(r["Modified sequence"])
            if seq != r["Sequence"]:
                raise C.Invalid(f"{path}: modified sequence {r['Modified sequence']} vs {r['Sequence']}")
            isph = lambda m: m.startswith("Phospho") or m == "ph"
            ph = [k for k, v in mods.items() for m in v if isph(m)]
            if seq.count("Y") != 1 or len(ph) != 1:
                why["not_one_Y_one_phospho"] = why.get("not_one_Y_one_phospho", 0) + 1; continue
            other = sorted(k for k, v in mods.items() if any(not isph(m) for m in v))
            rec = (seq, seq.index("Y"), ";".join(str(max(k, 0)) for k in other))
            sc = int(r["Scan number"])
            if sc in bad:
                continue
            if sc in keep and keep[sc] != rec:
                del keep[sc]; bad.add(sc); continue
            keep[sc] = rec
    if not n_rows:
        raise C.Invalid(f"{path}: no row of {run}")
    with open(out, "w") as f:
        f.write("run\tscan\tpeptide\tsite\tother_mods\n")
        for sc, (seq, site, other) in sorted(keep.items()):
            f.write(f"{run}\t{sc}\t{seq}\t{site}\t{other}\n")
    if len(sys.argv) > 5:
        fin, fout, seqs, names = sys.argv[4], sys.argv[5], [], set()
        for line in open(fin):
            line = line.rstrip("\r\n")
            if line.startswith(">"):
                w = line[1:].split()
                name = w[1] if len(w) > 1 and w[0] == "Packet:" else w[0]
                if name in names:
                    raise C.Invalid(f"{fin}: packet {name} twice")
                names.add(name); seqs.append([name, line[1:], ""])
            elif seqs:
                seqs[-1][2] += line.strip()
        missing = sorted({p for p, _, _ in keep.values() if not any(p in q for _, _, q in seqs)})
        if missing:
            raise C.Invalid(f"{fin}: truth peptides not in the FASTA: {missing[:5]}")
        with open(fout, "w") as f:
            for name, head, q in seqs:
                f.write(f">{name} {head}\n")
                for i in range(0, len(q), 60):
                    f.write(q[i:i + 60] + "\n")
    st = sum(1 for seq, _, _ in keep.values() if any(c in "ST" for c in seq))
    print(f"{run}: {n_rows} rows; truth scans {len(keep)} ({len({s for s, _, _ in keep.values()})} peptides), "
          f"{st} with an S/T in the peptide; conflicting scans dropped {len(bad)}; skipped {why}")


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
