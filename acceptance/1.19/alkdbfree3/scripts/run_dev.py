#!/usr/bin/env python3
"""Run a FASTag build with -alkylation_tags_out and extra options on job lists. usage: run_proto.py <jobs.tsv> <bin> <outdir> <workers> <threads> [extra options...]
jobs.tsv: name, input, tol, unit"""
import csv, json, os, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
jobs_f, binary, out, W, T = sys.argv[1], sys.argv[2], Path(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
DECOYS = False
EXTRA = sys.argv[6:]
def one(r):
    o = out / r["name"]; o.mkdir(parents=True, exist_ok=True)
    st = o / "status.json"
    if st.exists() and json.loads(st.read_text())["rc"] == 0: return
    w = Path("/scratch/kohlbach/alkdbfree3/tmp") / out.name / r["name"]; w.mkdir(parents=True, exist_ok=True)
    cmd = [binary, "-in", r["input"], "-out", str(w / "tags.tsv"), "-tag_length", "4", "-extension", "6",
           "-fixed_modifications", "", "-fragment_tolerance", r["tol"], "-fragment_tolerance_unit", r["unit"],
           "-threads", T, "-alkylation_tags_out", str(o / "alkt.tsv")] + EXTRA
    env = dict(os.environ, TMPDIR=str(w), OPENMS_TMPDIR=str(w))
    if DECOYS:
        env["FASTAG_ALKT_DECOYS"] = "1"
    t = time.time()
    with open(o / "run.log", "w") as fh:
        rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, env=env, stdin=subprocess.DEVNULL).returncode
    subprocess.run(["rm", "-rf", str(w)])
    st.write_text(json.dumps({"rc": rc, "sec": round(time.time() - t, 1), "cmd": cmd}))
rows = list(csv.DictReader(open(jobs_f), delimiter="\t"))
with ThreadPoolExecutor(W) as ex: list(ex.map(one, rows))
print("DONE", len(rows))
