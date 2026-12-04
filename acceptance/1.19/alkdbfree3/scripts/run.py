#!/usr/bin/env python3
"""Run the five arms (section 2) of PREREG-alkdbfree3 on every manifest run with the frozen binary; refuses a
binary whose sha256 differs and a second start into a non-empty arm directory.
usage: run.py <manifest.tsv> <FASTag (wrapper)> <FASTag.bin sha256> <runs dir> <workers> <threads>"""
import csv, hashlib, json, os, shutil, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
ARMS = {"0": [], "A": ["-alkylation_alias_budget", "0.5"], "B": ["-alkylation_resolved_alias", "on"],
        "AB": ["-alkylation_alias_budget", "0.5", "-alkylation_resolved_alias", "on"],
        "ABG": ["-alkylation_alias_budget", "0.5", "-alkylation_resolved_alias", "on", "-alkylation_immonium_gate", "0.15"]}
man, binary, want, runs, W, T = sys.argv[1], sys.argv[2], sys.argv[3], Path(sys.argv[4]), int(sys.argv[5]), sys.argv[6]
# the portable package's FASTag is a wrapper; its FASTag.bin is the binary that is checked
real = Path(binary).with_name("FASTag.bin")
if hashlib.sha256(open(real if real.exists() else binary, "rb").read()).hexdigest() != want:
    sys.exit("binary sha256 mismatch")
rows = list(csv.DictReader(open(man), delimiter="\t"))
for r in rows:
    if hashlib.sha256(open(r["mzml"], "rb").read()).hexdigest() != r["mzml_sha256"]:
        sys.exit(f"mzML sha256 mismatch: {r['pxd']}")
jobs = []
for a, opts in ARMS.items():
    for r in rows:
        o = runs / a / r["pxd"]
        if (o / "status.json").exists():
            sys.exit(f"refusing a second start: {o}")
        jobs.append((a, opts, r, o))


def one(j):
    a, opts, r, o = j
    o.mkdir(parents=True)
    w = Path("/scratch/kohlbach/alkdbfree3/heldout_tmp") / a / r["pxd"]
    w.mkdir(parents=True, exist_ok=True)
    cmd = [binary, "-in", r["mzml"], "-out", str(w / "tags.tsv"), "-tag_length", "4", "-extension", "6",
           "-fixed_modifications", "", "-fragment_tolerance", "20", "-fragment_tolerance_unit", "ppm", "-threads", T,
           "-alkylation_tags_out", str(o / "alkt.tsv")] + opts
    t = time.time()
    with open(o / "run.log", "w") as fh:
        rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                            env=dict(os.environ, TMPDIR=str(w), OPENMS_TMPDIR=str(w))).returncode
    shutil.rmtree(w, ignore_errors=True)
    (o / "status.json").write_text(json.dumps({"rc": rc, "sec": round(time.time() - t, 1), "cmd": cmd}))


with ThreadPoolExecutor(W) as ex:
    list(ex.map(one, jobs))
print("RUN_DONE", len(jobs))
