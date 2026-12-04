#!/usr/bin/env python3
"""alkdbfree3 (as alkdbfree2; pxd with PXD_ROOT on node scratch, set by the caller): stage the held-out runs after the freeze (section 3.6): per project in truth order, try its candidate files in
order: pxd get (PRIDE MD5 checked), pxd convert --to mzML, qualify.py; the first that qualifies is the run. A class
whose project has no qualifying run takes the next eligible_not_used project of the class. Writes manifest.tsv
(pxd, class, truth, run, mzml, mzml_sha256) and staging_log.tsv (every file tried).
usage: stage.py <truth.tsv> <candidate_files.tsv> <outdir>"""
import csv, hashlib, subprocess, sys
from pathlib import Path
P = "/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd"
HERE = Path(__file__).parent
truth = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
cands = {}
for r in csv.DictReader(open(sys.argv[2]), delimiter="\t"):
    if r["file"] != "-":
        cands.setdefault(r["pxd"], []).append(r["file"])
out = Path(sys.argv[3])
log = open(out / "staging_log.tsv", "a")


def sha(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 22), b""):
            h.update(b)
    return h.hexdigest()


def try_project(pxd):
    for f in cands.get(pxd, []):
        g = subprocess.run([P, "get", pxd, "--files", f], capture_output=True, text=True)
        m = subprocess.run([P, "path", pxd, f, "--kind", "mzML"], capture_output=True, text=True).stdout.strip()
        if not m:
            subprocess.run([P, "convert", pxd, "--files", f, "--to", "mzML", "--threads", "8"], capture_output=True, text=True)
            m = subprocess.run([P, "path", pxd, f, "--kind", "mzML"], capture_output=True, text=True).stdout.strip()
        if not m:
            log.write(f"{pxd}\t{f}\tno_mzml\t{g.stdout.strip()[-120:]}\n"); log.flush()
            continue
        q = subprocess.run(["python3", "-I", str(HERE / "qualify.py"), m], capture_output=True, text=True).stdout.strip()
        log.write(f"{pxd}\t{f}\t{q}\t{m}\n"); log.flush()
        if q.startswith("qualifies"):
            return f, m
    return None, None


done = set()
man = out / "manifest.tsv"
if man.exists():
    done = {r["pxd"] for r in csv.DictReader(open(man), delimiter="\t")}
else:
    man.write_text("pxd\tclass\ttruth\trun\tmzml\tmzml_sha256\treplaces\n")
need = {}
for r in truth:
    if r["decision"] == "heldout":
        need.setdefault(r["class"], []).append(r)
spare = {}
for r in truth:
    if r["decision"] == "eligible_not_used":
        spare.setdefault(r["class"], []).append(r)
with open(man, "a") as mf:
    for cls, rows in need.items():
        for r in rows:
            cur, replaces = r, "-"
            while cur is not None:
                if cur["pxd"] in done:
                    break
                f, m = try_project(cur["pxd"])
                if f:
                    mf.write("\t".join([cur["pxd"], cls, cur["truth"], f, m, sha(m), replaces]) + "\n"); mf.flush()
                    done.add(cur["pxd"])
                    break
                replaces = cur["pxd"] if replaces == "-" else replaces + "," + cur["pxd"]
                cur = spare[cls].pop(0) if spare.get(cls) else None
print("STAGE_DONE")
