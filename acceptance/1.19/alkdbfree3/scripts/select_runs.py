#!/usr/bin/env python3
"""alkdbfree3 (as alkdbfree2): run choice per held-out project, by file name and size only (PRIDE listing via `pxd get --dry-run`): the .raw
files, name-sorted, without blank/wash/qc/std/standard in the name, 200 MB to 3 GB; the first three are the
candidates, tried in that order (qualify.py). Run on an IBMI node with the mirror.
usage: select_runs.py <truth.tsv> <out candidates_files.tsv>"""
import csv, subprocess, sys
P = "/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd"
out = open(sys.argv[2], "w")
out.write("pxd\tclass\tfile_rank\tfile\tmb\n")
for r in csv.DictReader(open(sys.argv[1]), delimiter="\t"):
    if r["decision"] not in ("heldout", "eligible_not_used"):
        continue
    res = subprocess.run([P, "get", r["pxd"], "--category", "RAW", "--dry-run"], capture_output=True, text=True)
    files = []
    for line in res.stdout.splitlines():
        f = line.split("\t")
        if len(f) < 3 or not f[0].lower().endswith(".raw"):
            continue
        low = f[0].lower()
        if any(k in low for k in ("blank", "wash", "qc", "std", "standard")):
            continue
        v, u = (f[2].split() + ["", ""])[:2]
        try:
            mb = float(v) * (1024 if u == "GB" else 1 if u == "MB" else 1 / 1024 if u == "KB" else 0)
        except ValueError:
            continue
        if 200 <= mb <= 3072:
            files.append((f[0], mb))
    files.sort()
    for i, (name, mb) in enumerate(files[:3], 1):
        out.write(f"{r['pxd']}\t{r['class']}\t{i}\t{name}\t{mb:.0f}\n")
    if not files:
        out.write(f"{r['pxd']}\t{r['class']}\t0\t-\t0\n")
    out.flush()
