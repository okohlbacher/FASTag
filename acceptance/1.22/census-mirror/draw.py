#!/usr/bin/env python3
"""PREREG-census-mirror-check: the draw of runs.tsv (acceptance/1.22), DRAFT. Standard library only; on dax.

usage: draw.py heldout|dev RAW_DIR OUT_DIR
       draw.py groups        (the pool's project groups, one name prefix per line; run.sh's development guard)

Reads truth tables only (after the freeze tag, by run.sh); never a FASTag output. Per group: candidates = the group's
truth tables (Tabb: <run>.psms.tsv.gz with the group's name prefix whose RAW is in the mirror; Ursgal: the title
prefixes of the protease's accepted CSV), minus EXCLUDED, sorted by name (byte order); eligible = at least
MIN_TRUTH truth scans as the scorer counts them (common.truth: Tabb target q <= 0.01, Ursgal accepted, a scan with two
peptides dropped); drawn = n evenly spread positions floor((k + 0.5) * N / n), k = 0 .. n-1, of the N eligible.
No-FASTA controls (role nofasta): the first two drawn runs of each stratum by name. Reserves: the eligible runs
not drawn, by name; a drawn run FASTag cannot read is replaced by its group's first reserve (a dated amendment).
Writes OUT_DIR/runs[-dev].tsv (the manifest score.py reads), reserves[-dev].tsv and draw[-dev].log (every
candidate with its truth count). The RAW column names RAW_DIR/<run>.raw, the staged copy the run reads.
"""
import os, sys

sys.dont_write_bytecode = True  # no __pycache__ beside the hashed scripts (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "optins-common"))
import common as C  # noqa: E402

PXD = "/ceph/ibmi/abi/data/PXD"
K865 = f"{PXD}/PXD000865"
TABB = f"{K865}/refs/tabb-pepxml/psms-2026-12-08"
URS = f"{PXD}/PXD037803/raw/{{}}__Detroit562_cell__pmap_unified_merged_percolator_3_4_0_validated_combine_FDR_0_1_withFDR_fbySpecT_accepted.csv"
FASTA = "/ceph/ibmi/abi/oliver/fastag-bench/qc-validation/fasta/uniprot-UP000005640-sp.fasta"
MIN_TRUTH = 300
COLS = ("run", "stratum", "role", "raw", "truth_kind", "truth", "fasta", "label")

# (stratum, truth kind, truth location, run-name prefix, n, label, RAW directory in the mirror)
HELDOUT = [
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0223_", 2, "TMT", f"{K865}/raw"),
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0243_", 2, "TMT", f"{K865}/raw"),
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0270_", 2, "TMT", f"{K865}/raw"),
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0277_F1_R2_", 2, "TMT", f"{K865}/raw"),  # 0277 R1: no TMT label
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0351_", 2, "TMT", f"{K865}/raw"),
    ("T", "tabb", f"{TABB}/FTMS-iTRAQ", "2520_", 6, "iTRAQ", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-Chymo", "00782_", 3, "none", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-Chymo", "00783_", 3, "none", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-Chymo", "00794_", 3, "none", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-Chymo", "00818_", 3, "none", f"{K865}/raw"),
    ("F", "ursgal", URS.format("chymotrypsin"), "DT_M2105_", 8, "none", None),
    ("F", "ursgal", URS.format("trypsin"), "DT_M2105_", 8, "none", None),
]
# Development data of the dry run (PREREG §2.2): PXD000865 TMT sub-projects outside the held-out pool (0268, 0299;
# delta-shifts runs, spent), LysC (a non-tryptic stand-in: no chymotryptic Tabb truth exists outside the pool), the
# two Pandey dev runs with the most census over-counts in output/wave-2026-12-02/census-palindromes, and the F path:
# PXD037803 DT_M2105 Glu-C runs of the authors' gluc accepted CSV (same Ursgal format, cell line and instrument as
# F; Glu-C is outside the pool, which holds the chymotrypsin and trypsin CSVs only).
DEV = [
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0268_", 3, "TMT", f"{K865}/raw"),
    ("T", "tabb", f"{TABB}/FTMS-TMT", "0299_", 3, "TMT", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-LysC", "00704_", 1, "none", f"{K865}/raw"),
    ("C", "tabb", f"{TABB}/FTMS-LysC", "00705_", 1, "none", f"{K865}/raw"),
    ("P", "tabb", f"{PXD}/PXD000561/refs/tabb-pepxml/psms", "Adult_Frontalcortex_bRP_Elite_85_f16", 1, "none",
     f"{PXD}/PXD000561/raw"),
    ("P", "tabb", f"{PXD}/PXD000561/refs/tabb-pepxml/psms", "Adult_Kidney_Gel_Elite_55_f22", 1, "none",
     f"{PXD}/PXD000561/raw"),
    ("F", "ursgal", URS.format("gluc"), "DT_M2105_", 2, "none", None),
]
# Never eligible, whatever the prefixes above select (PREREG §3).
EXCLUDED = set()


def pool_groups():
    """Project groups of the held-out pool (PREREG §3), as run-name prefixes: a PXD000865 sub-project (the first
    field of a Tabb run name: 0277_ covers R1 and R2) or a PXD037803 series (DT_M2105_, every protease). run.sh
    refuses a development run of these groups unless CENSUS_MIRROR_DEV_SIBLINGS names it (r3d)."""
    return sorted({prefix.split("_")[0] + "_" if kind == "tabb" else prefix for _, kind, _, prefix, *_ in HELDOUT})


def candidates(kind, loc, prefix, rawdir):
    if kind == "tabb":
        out = []
        for f in sorted(os.listdir(loc)):
            if f.startswith(prefix) and f.endswith(".psms.tsv.gz"):
                run = f[: -len(".psms.tsv.gz")]
                if os.path.exists(f"{rawdir}/{run}.raw"):
                    out.append((run, f"{loc}/{f}"))
        return out
    runs = set()
    with C.opn(loc) as fh:
        import csv
        for r in csv.DictReader(fh):
            t = r["Spectrum Title"]
            if t.startswith(prefix):
                runs.add(t.split(".")[0])
    return [(r, loc) for r in sorted(runs)]


def main():
    if sys.argv[1:] == ["groups"]:
        print("\n".join(pool_groups()))
        return
    mode, raw_dir, out_dir = sys.argv[1:4]
    groups = HELDOUT if mode == "heldout" else DEV if mode == "dev" else sys.exit("mode: heldout | dev")
    sfx = "" if mode == "heldout" else "-dev"
    rows, reserves, log = [], [], []
    for st, kind, loc, prefix, n, label, rawdir in groups:
        group = prefix if kind == "tabb" else f"{os.path.basename(loc).split('__')[0]}:{prefix}"
        cand = [(r, p) for r, p in candidates(kind, loc, prefix, rawdir) if r not in EXCLUDED]
        elig = []
        for run, p in cand:
            k = len(C.truth({"truth_kind": kind, "truth": p, "run": run}))
            log.append(f"{st}\t{group}\t{run}\t{k}\t{'eligible' if k >= MIN_TRUTH else 'too few'}")
            if k >= MIN_TRUTH:
                elig.append((run, p))
        if len(elig) < n:
            sys.exit(f"group {st} {group}: {len(elig)} eligible runs < {n}")
        idx = [int((k + 0.5) * len(elig) / n) for k in range(n)]
        for i, (run, p) in enumerate(elig):
            (rows if i in idx else reserves).append(
                {"run": run, "stratum": st, "role": "heldout", "raw": f"{raw_dir}/{run}.raw", "truth_kind": kind,
                 "truth": p, "fasta": FASTA, "label": label, "group": group})
    for st in sorted({r["stratum"] for r in rows}):
        for r in sorted((r for r in rows if r["stratum"] == st), key=lambda r: r["run"])[:2]:
            rows.append(dict(r, role="nofasta"))
    rows.sort(key=lambda r: (r["role"] != "heldout", r["stratum"], r["run"]))
    with open(f"{out_dir}/runs{sfx}.tsv", "w") as f:
        f.write("\t".join(COLS) + "\n")
        for r in rows:
            f.write("\t".join(r[c] for c in COLS) + "\n")
    with open(f"{out_dir}/reserves{sfx}.tsv", "w") as f:
        f.write("\t".join(("group",) + COLS) + "\n")
        for r in reserves:
            f.write("\t".join([r["group"]] + [r[c] for c in COLS]) + "\n")
    with open(f"{out_dir}/draw{sfx}.log", "w") as f:
        f.write("stratum\tgroup\trun\ttruth_scans\tstatus\n" + "\n".join(log) + "\n")
    print(f"{sum(r['role'] == 'heldout' for r in rows)} held-out, {sum(r['role'] == 'nofasta' for r in rows)} "
          f"no-FASTA, {len(reserves)} reserves")


if __name__ == "__main__":
    try:
        main()
    except C.Invalid as e:
        sys.exit(f"draw failed: {e}")
