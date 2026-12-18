#!/usr/bin/env python3
"""PREREG-extension-ppm-stop §3's study rule, applied to pride_search.py's output (acceptance/1.22, r1h 2026-12-18).
Standard library only. Reads PRIDE metadata rows only (sel/pride-candidates.tsv), never a project's text or files.

usage: pick.py <option dir> <P>

Reads <option dir>/sel/pride-candidates.tsv (pride_search.py's pool; the PXDs of exclusions.tsv already skipped),
<option dir>/exclusions.tsv and <option dir>/controls.tsv. Writes <option dir>/planned.tsv, <option dir>/studies.tsv
and <option dir>/sel/proteomes.tsv, and prints every decision (the checklist keeps the output as sel/pick.log).
Rule: newest first (published, then accession, both descending); a project becomes a study when none of its
instrument models is a model of a study already taken, until four are taken; the reserves are the next two projects
after the fourth, whatever their instruments, in that order. A project in exclusions.tsv, outside 6-60 RAWs, above
60 GB, without a MaxQuant file or of an organism outside the rule (pride_search.py's own filters, checked again) is
skipped and printed. Fewer than four studies or two reserves: exit 3, nothing written (the owner decides, §11 Q5).
studies.tsv: truth_kind msms; truth <P>/author/<PXD>/msms.txt (placed there after the tag by postfreeze.py from the
files fetched into <P>/author/<PXD>/files/); runs '*'; raw <P>/raw/<PXD>/{run}.raw; the organism's genus taxid; its
UniProt reference proteome <P>/proteomes/<UP>_<taxid>.fasta. planned.tsv: 8 runs per study and per reserve.
proteomes.tsv: path and UniProt URL of every proteome named in studies.tsv or controls.tsv.
"""
import csv, os, sys

STUDIES, RESERVES, PLANNED = 4, 2, 8
U = "https://ftp.uniprot.org/pub/databases/uniprot/current_release/knowledgebase/reference_proteomes"
# pride_search.py's organism label -> (genus taxid, UniProt division, reference proteome, species taxid)
ORG = {"human": (9605, "Eukaryota", "UP000005640", 9606), "mouse": (10088, "Eukaryota", "UP000000589", 10090),
       "rat": (10114, "Eukaryota", "UP000002494", 10116), "yeast": (4930, "Eukaryota", "UP000002311", 559292),
       "ecoli": (561, "Bacteria", "UP000000625", 83333), "arabidopsis": (3701, "Eukaryota", "UP000006548", 3702),
       "fly": (7215, "Eukaryota", "UP000000803", 7227), "zebrafish": (7954, "Eukaryota", "UP000000437", 7955)}
FASTA = {f"{up}_{tax}.fasta": f"{U}/{div}/{up}/{up}_{tax}.fasta.gz" for _, div, up, tax in ORG.values()}


def read(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE))  # titles may hold quotes


def write(path, cols, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, cols, delimiter="\t", lineterminator="\n")
        w.writeheader(); w.writerows(rows)


def skip_reason(r, excl):
    if r["accession"] in excl:
        return "in exclusions.tsv"
    if not 6 <= int(r["n_raw"]) <= 60:
        return f"{r['n_raw']} RAWs, not 6-60"
    if float(r["raw_gb"]) > 60:
        return f"{r['raw_gb']} GB, above 60"
    if not r["mq_files"]:
        return "no MaxQuant file"
    if r["organism"] not in ORG:
        return f"organism {r['organism']} outside the rule"
    if not r["instruments"]:
        return "no instrument"
    return ""


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    opt, P = argv
    if not os.path.isabs(P):
        sys.exit(f"pick.py: P must be absolute: {P}")
    rows = read(os.path.join(opt, "sel", "pride-candidates.tsv"))
    excl = {r["pxd"] for r in read(os.path.join(opt, "exclusions.tsv"))}
    rows.sort(key=lambda r: (r["published"], r["accession"]), reverse=True)
    taken, studies, reserves = set(), [], []
    for r in rows:
        if len(reserves) == RESERVES:
            break
        desc = f"{r['accession']} {r['published']} [{r['instruments']}] {r['organism']} {r['n_raw']} RAWs {r['raw_gb']} GB"
        why = skip_reason(r, excl)
        if why:
            print(f"skip {desc}: {why}")
            continue
        models = set(r["instruments"].split(","))
        if len(studies) < STUDIES:
            if models & taken:
                print(f"skip {desc}: instrument taken ({', '.join(sorted(models & taken))})")
                continue
            studies.append(r); taken |= models
            print(f"S{len(studies)} {desc}")
        else:
            reserves.append(r)
            print(f"R{len(reserves)} {desc}")
    print(f"pool: {len(rows)} rows; {len(studies)} studies, {len(reserves)} reserves")
    if len(studies) < STUDIES or len(reserves) < RESERVES:
        print("pool too thin: nothing written (section 11 Q5: the owner decides)", file=sys.stderr)
        sys.exit(3)
    planned, spec, prot = [], [], set()
    for i, r in enumerate(studies + reserves):
        acc = r["accession"]
        genus, _, up, tax = ORG[r["organism"]]
        fasta = f"{P}/proteomes/{up}_{tax}.fasta"
        planned.append({"study": acc, "planned": PLANNED, "kind": "main" if i < STUDIES else "reserve",
                        "order": 0 if i < STUDIES else i - STUDIES + 1})
        spec.append({"study": acc, "truth_kind": "msms", "truth": f"{P}/author/{acc}/msms.txt", "runs": "*",
                     "raw": f"{P}/raw/{acc}/{{run}}.raw", "taxids": genus, "proteome": fasta})
        prot.add(fasta)
    prot |= {c["proteome"] for c in read(os.path.join(opt, "controls.tsv"))}
    unknown = [p for p in prot if os.path.basename(p) not in FASTA]
    if unknown:
        sys.exit(f"pick.py: no UniProt URL for {unknown}")
    write(os.path.join(opt, "planned.tsv"), ["study", "planned", "kind", "order"], planned)
    write(os.path.join(opt, "studies.tsv"), ["study", "truth_kind", "truth", "runs", "raw", "taxids", "proteome"], spec)
    write(os.path.join(opt, "sel", "proteomes.tsv"), ["path", "url"],
          [{"path": p, "url": FASTA[os.path.basename(p)]} for p in sorted(prot)])


if __name__ == "__main__":
    main(sys.argv[1:])
