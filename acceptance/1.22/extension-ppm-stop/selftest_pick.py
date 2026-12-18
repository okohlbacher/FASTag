#!/usr/bin/env python3
"""Self-check of pick.py (PREREG-extension-ppm-stop §3's study rule; r1h 2026-12-18). Synthetic rows only: no PRIDE
record is read (accessions are placeholders such as T07).

usage: python3 -I -B selftest_pick.py      (exit 0 and 'ok N checks', else each failure and exit 1)

1. Newest first with ties broken by accession; a project sharing an instrument model with a study already taken is
   skipped (a multi-instrument project too); excluded, 5-RAW and 70-GB rows are skipped; the reserves are the next
   two after S4 whatever their instruments; nothing after R2 is used.
2. planned.tsv, studies.tsv (paths under P, genus taxids) and sel/proteomes.tsv (the studies' and the controls'
   proteomes, E. coli under Bacteria).
3. A pool with three usable projects: exit 3 and nothing written.
"""
import csv, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
P = "/scratch/x/p"
fails, n = [], 0


def check(what, got, want):
    global n
    n += 1
    if got != want:
        fails.append(f"{what}: got {got!r}, want {want!r}")


def tsv(path, cols, rows):
    with open(path, "w") as f:
        f.write("\t".join(cols) + "\n")
        f.writelines("\t".join(str(x) for x in r) + "\n" for r in rows)


def read(path):
    with open(path) as f:
        return list(csv.DictReader(f, delimiter="\t"))


COLS = ["accession", "published", "organism", "instruments", "n_raw", "raw_gb", "mq_files", "title"]
POOL = [  # accession, published, organism, instruments, n_raw, raw_gb, mq_files
    ("T01", "2026-12-12", "human", "Q Exactive HF", 10, 5.0, "txt.zip"),        # tie with T02, lower accession
    ("T02", "2026-12-12", "human", "Q Exactive HF", 12, 6.0, "msms.txt"),       # S1
    ("T03", "2026-12-11", "mouse", "Orbitrap Exploris 480", 9, 3.0, "msms.txt"),  # excluded
    ("T04", "2026-12-10", "mouse", "Orbitrap Exploris 480,Q Exactive HF", 9, 3.0, "msms.txt"),  # shares a model
    ("T05", "2026-12-09", "mouse", "Orbitrap Exploris 480", 7, 2.0, "msms.txt"),  # S2
    ("T06", "2026-12-08", "yeast", "Q Exactive", 5, 1.0, "msms.txt"),            # 5 RAWs
    ("T07", "2026-12-07", "yeast", "Q Exactive", 6, 70.5, "msms.txt"),           # 70.5 GB
    ("T08", "2026-12-06", "yeast", "Q Exactive", 6, 1.0, "txt.7z"),              # S3
    ("T09", "2026-12-05", "ecoli", "Orbitrap Fusion Lumos", 20, 9.0, "msms.txt"),  # S4
    ("T10", "2026-12-04", "human", "Q Exactive HF", 8, 4.0, "msms.txt"),        # R1 (instrument of S1: no matter)
    ("T11", "2026-12-03", "rat", "Orbitrap Eclipse", 8, 4.0, "msms.txt"),       # R2
    ("T12", "2026-12-02", "fly", "Orbitrap Exploris 240", 8, 4.0, "msms.txt"),  # never reached
]
CONTROLS = [("C1", "C2", f"{P}/raw/PXDC/C1.raw", "tabb", "/m/C1.psms.tsv.gz", 9605,
             f"{P}/proteomes/UP000005640_9606.fasta")]


def setup(root, pool):
    opt = os.path.join(root, "opt")
    os.makedirs(os.path.join(opt, "sel"))
    tsv(os.path.join(opt, "sel", "pride-candidates.tsv"), COLS, [r + (f'"title" of {r[0]}',) for r in pool])
    tsv(os.path.join(opt, "exclusions.tsv"), ["pxd", "reason"], [("T03", "fixed")])
    tsv(os.path.join(opt, "controls.tsv"), ["run", "study", "raw", "truth_kind", "truth", "taxids", "proteome"],
        CONTROLS)
    return opt


def pick(opt):
    return subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "pick.py"), opt, P], capture_output=True,
                          text=True)


with tempfile.TemporaryDirectory() as root:
    opt = setup(os.path.join(root, "a"), POOL)
    p = pick(opt)
    check("exit", (p.returncode, p.stderr), (0, ""))
    log = p.stdout.splitlines()
    check("decisions", [l.split(" ")[:2] for l in log[:-1]],
          [["S1", "T02"], ["skip", "T01"], ["skip", "T03"], ["skip", "T04"], ["S2", "T05"], ["skip", "T06"],
           ["skip", "T07"], ["S3", "T08"], ["S4", "T09"], ["R1", "T10"], ["R2", "T11"]])
    check("skip reasons", [l.split(": ", 1)[1] for l in log if l.startswith("skip")],
          ["instrument taken (Q Exactive HF)", "in exclusions.tsv", "instrument taken (Q Exactive HF)",
           "5 RAWs, not 6-60", "70.5 GB, above 60"])
    check("summary", log[-1], "pool: 12 rows; 4 studies, 2 reserves")
    check("planned.tsv", [tuple(r.values()) for r in read(os.path.join(opt, "planned.tsv"))],
          [("T02", "8", "main", "0"), ("T05", "8", "main", "0"), ("T08", "8", "main", "0"), ("T09", "8", "main", "0"),
           ("T10", "8", "reserve", "1"), ("T11", "8", "reserve", "2")])
    st = read(os.path.join(opt, "studies.tsv"))
    check("studies.tsv columns", list(st[0]), ["study", "truth_kind", "truth", "runs", "raw", "taxids", "proteome"])
    check("studies.tsv T08", tuple(st[2].values()),
          ("T08", "msms", f"{P}/author/T08/msms.txt", "*", f"{P}/raw/T08/{{run}}.raw", "4930",
           f"{P}/proteomes/UP000002311_559292.fasta"))
    check("genus taxids", [r["taxids"] for r in st], ["9605", "10088", "4930", "561", "9605", "10114"])
    check("proteomes.tsv", [tuple(r.values()) for r in read(os.path.join(opt, "sel", "proteomes.tsv"))], sorted([
        (f"{P}/proteomes/UP000000589_10090.fasta", "https://ftp.uniprot.org/pub/databases/uniprot/current_release/"
         "knowledgebase/reference_proteomes/Eukaryota/UP000000589/UP000000589_10090.fasta.gz"),
        (f"{P}/proteomes/UP000000625_83333.fasta", "https://ftp.uniprot.org/pub/databases/uniprot/current_release/"
         "knowledgebase/reference_proteomes/Bacteria/UP000000625/UP000000625_83333.fasta.gz"),
        (f"{P}/proteomes/UP000002311_559292.fasta", "https://ftp.uniprot.org/pub/databases/uniprot/current_release/"
         "knowledgebase/reference_proteomes/Eukaryota/UP000002311/UP000002311_559292.fasta.gz"),
        (f"{P}/proteomes/UP000002494_10116.fasta", "https://ftp.uniprot.org/pub/databases/uniprot/current_release/"
         "knowledgebase/reference_proteomes/Eukaryota/UP000002494/UP000002494_10116.fasta.gz"),
        (f"{P}/proteomes/UP000005640_9606.fasta", "https://ftp.uniprot.org/pub/databases/uniprot/current_release/"
         "knowledgebase/reference_proteomes/Eukaryota/UP000005640/UP000005640_9606.fasta.gz")]))
    # 3. Thin pool: T02, T05, T08 usable (T01, T04 share models; T03 excluded; T06, T07 fail the RAW rules).
    opt = setup(os.path.join(root, "b"), POOL[:8])
    p = pick(opt)
    check("thin pool exit", p.returncode, 3)
    check("thin pool writes nothing", sorted(os.listdir(opt)) + sorted(os.listdir(os.path.join(opt, "sel"))),
          ["controls.tsv", "exclusions.tsv", "sel", "pride-candidates.tsv"])

for f in fails:
    print("FAIL", f)
print(f"{'FAILED' if fails else 'ok'} {n} checks")
sys.exit(1 if fails else 0)
