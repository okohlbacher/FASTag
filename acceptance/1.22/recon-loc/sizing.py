#!/usr/bin/env python3
"""PREREG-recon-loc-detail §3.1: eligibility, sizing and the draw, on the author files only (no RAW; r3e: after the
freeze tag, §3.2). Standard library.

usage: sizing.py plan.tsv out_dir

plan.tsv columns: study role pxd msms mqpar listing planned
  role     enriched (L1, L2: drawn until the drawn runs hold >= TARGET confident phospho PSMs, >= MIN_RUNS each)
           unenriched (NU: `planned` runs, no truth needed beyond the run list)
  msms     the authors' msms.txt (enriched: read with score.py's own truth reader); '-' for none
  mqpar    the authors' mqpar.xml ('-' for none): eligibility needs <peptideFdr> (MaxQuant's PSM FDR) <= 0.01
  listing  `pxd get <PXD> --all --dry-run` output: the RAW names PRIDE serves (name<TAB>would-download<TAB>size)
Writes out_dir/sizing.tsv (one row per RAW) and out_dir/draw.tsv (study, run, position).

Per run (enriched): truth_scans = scans the reader keeps (the scorer's join floor counts these); confident = scans
with one phospho, argmax probability >= 0.75, PEP <= 0.01. Eligible: the RAW is listed, the run is in msms.txt,
truth_scans >= score.TRUTH_FLOOR. A reader error (probability letters != Sequence, NaN, bad syntax) makes the whole
study ineligible (exit 2).
Draw (PREREG-extension-da-stop §3): eligible runs in byte order of the name, N of them; n runs at positions
floor(k*(N-1)/(n-1) + 1/2), k = 0..n-1 (n = 1: position 0). Enriched studies start at n = min(MIN_RUNS, N); while
the drawn runs of all enriched studies together hold < TARGET confident PSMs, the study with the fewer drawn
confident PSMs (ties: study name order) that still has n < N gets n + 1. A shortfall is reported, never filled.
"""
import csv, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # no __pycache__ next to frozen files (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(HERE, "..", "optins-common"))
import score as S  # noqa: E402
import common as C  # noqa: E402

TARGET, MIN_RUNS = 15000, 4


def positions(N, n):
    if n == 1:
        return [0]
    return [int(k * (N - 1) / (n - 1) + 0.5) for k in range(n)]


def listing(path):
    out = {}
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if len(f) >= 3 and f[0].lower().endswith(".raw"):
            out[f[0][:-4]] = f[2]
    return out


def fdr_ok(mqpar):
    if mqpar == "-":
        return None
    m = re.search(r"<peptideFdr>([^<]+)</peptideFdr>", open(mqpar, errors="replace").read())
    return bool(m) and float(m.group(1)) <= 0.01


def main():
    plan, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    rows, studies = [], {}
    for p in csv.DictReader(open(plan), delimiter="\t"):
        raws = listing(p["listing"])
        fdr = fdr_ok(p["mqpar"])
        per = {}
        if p["msms"] != "-":
            try:
                S.truth_msms(p["msms"], "\0")  # parses the whole table (every row checked), then fails on the name
            except C.Invalid as e:
                if "no 'Raw file'" not in str(e):
                    print(f"{p['study']}: INELIGIBLE, reader: {e}", file=sys.stderr); sys.exit(2)
            for run, T in S._MSMS[p["msms"]].items():
                conf = sum(1 for v in T.values() if v is not None and v[2] >= 0.75)
                per[run] = (len(T), conf)
        elig = []
        for run in sorted(set(raws) | set(per)):
            ts, conf = per.get(run, (0, 0))
            ok = run in raws and (p["role"] != "enriched" or (run in per and ts >= S.TRUTH_FLOOR and fdr))
            rows.append(dict(study=p["study"], pxd=p["pxd"], role=p["role"], run=run, listed=int(run in raws),
                             size=raws.get(run, ""), truth_scans=ts, confident=conf, fdr_ok=fdr, eligible=int(ok)))
            if ok:
                elig.append((run, conf))
        studies[p["study"]] = dict(role=p["role"], elig=sorted(elig), planned=int(p["planned"] or 0))
    n = {}
    for s, d in studies.items():
        N = len(d["elig"])
        n[s] = min(MIN_RUNS if d["role"] == "enriched" else d["planned"], N)
    drawn = lambda s: [studies[s]["elig"][i] for i in positions(len(studies[s]["elig"]), n[s])] if n[s] else []
    enr = sorted(s for s, d in studies.items() if d["role"] == "enriched")
    total = lambda: sum(c for s in enr for _, c in drawn(s))
    while total() < TARGET:
        grow = [s for s in enr if n[s] < len(studies[s]["elig"])]
        if not grow:
            break
        s = min(grow, key=lambda s: (sum(c for _, c in drawn(s)), s))
        n[s] += 1
    with open(os.path.join(out, "sizing.tsv"), "w") as f:
        w = csv.DictWriter(f, delimiter="\t", fieldnames=list(rows[0]) + ["drawn"])
        w.writeheader()
        dset = {(s, r) for s in studies for r, _ in drawn(s)}
        for r in rows:
            w.writerow(dict(r, drawn=int((r["study"], r["run"]) in dset)))
    with open(os.path.join(out, "draw.tsv"), "w") as f:
        f.write("study\trun\tposition\tconfident\n")
        for s in sorted(studies):
            pos = positions(len(studies[s]["elig"]), n[s]) if n[s] else []
            for i in pos:
                r, c = studies[s]["elig"][i]
                f.write(f"{s}\t{r}\t{i}\t{c}\n")
    for s in sorted(studies):
        d = drawn(s)
        print(f"{s}: eligible {len(studies[s]['elig'])}, drawn {len(d)}, confident {sum(c for _, c in d)}")
    t = total()
    print(f"enriched drawn confident phospho PSMs: {t} (target {TARGET})" + ("" if t >= TARGET else ": SHORTFALL, to the owner"))


if __name__ == "__main__":
    main()
