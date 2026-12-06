"""Re-run the digest-validation termini (A: prose-auto models, B: shipped models) and mass-gap (C) passes with a
FASTag release bundle, same options as rerun180.py (1.8.0) and fastag-digest-val/run_one.py (RC 71a68e0); only the
binary and the output dirs change. Default: FASTag 1.9.0 -> jpr-bench/sdrf/rerun190.
Usage: rerun190.py <i>   (env FASTAG_VER=1.9.0 selects /ceph/ibmi/abi/oliver/opt/fastag-<ver>/FASTag/FASTag)"""
import json, os, subprocess, sys, time

V = "/ceph/ibmi/abi/oliver/fastag-digest-val"
VER = os.environ.get("FASTAG_VER", "1.9.0")
TAG = VER.replace(".", "")[:3]  # 1.9.0 -> 190
OUT = f"/ceph/ibmi/abi/oliver/jpr-bench/sdrf/rerun{TAG}"
W = f"/scratch/kohlbach/sdrf-rerun{TAG}"
FASTAG = f"/ceph/ibmi/abi/oliver/opt/fastag-{VER}/FASTag/FASTag"
MODELS = f"{V}/prose_auto_013_digest_models.tsv"
TH = os.environ.get("VAL_THREADS", "8")


def run(cmd, log, env):
    t = time.time()
    with open(log, "w") as fh:
        rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT, env=env).returncode
    return rc, round(time.time() - t, 2)


R = json.load(open(f"{V}/runs.json"))
i = int(sys.argv[1]); r = R[i]
name = f"{r['set']}__{r['acc']}__{r['run']}"
d, o = f"{W}/{name}", f"{OUT}/{name}"
os.makedirs(d, exist_ok=True); os.makedirs(o, exist_ok=True)
env = dict(os.environ, FASTAG_FULL_PRECISION="1", OPENMS_TMPDIR="/dev/shm/kohlbach-tmp", TMPDIR="/dev/shm/kohlbach-tmp")
env.pop("FASTAG_DIGEST_DIR", None)
st = {"cmd": {}}
# -subsample_fraction F is -subsample <100F>% from FASTag 1.21 on (the old name exits 6 there)
if tuple(int(x) for x in VER.split(".")[:2]) >= (1, 21):
    SUB = ["-subsample", "25%"]
else:
    SUB = ["-subsample_fraction", "0.25"]  # removed-name-ok: FASTag 1.20 and older
term = [FASTAG, "-in", r["input"], "-tag_length", "4", "-threads", TH, *SUB,
        "-fragment_tolerance", "20.0", "-fragment_tolerance_unit", "ppm"]
if "cterm_tags" in r["termini"]:
    a = term + ["-out", f"{d}/A.tags.tsv", "-digest_out", f"{o}/A.digest.tsv", "-label_out", f"{o}/A.label.tsv", "-digest_models", MODELS]
    b = term + ["-out", f"{d}/B.tags.tsv", "-digest_out", f"{o}/B.digest.tsv", "-label_out", f"{o}/B.label.tsv"]
    st["A"] = run(a, f"{o}/A.log", env); st["cmd"]["A"] = a
    st["B"] = run(b, f"{o}/B.log", env); st["cmd"]["B"] = b
if r.get("gap_cmd"):
    c = list(r["gap_cmd"]); c[0] = FASTAG
    for k, v in (("-out", f"{d}/C.tags.tsv"), ("-recon_out", f"{d}/C.recon.tsv"), ("-delta_out", f"{d}/C.delta.tsv"), ("-threads", TH)):
        c[c.index(k) + 1] = v
    c += ["-massgap_out", f"{o}/C.massgap.tsv"]
    st["C"] = run(c, f"{o}/C.log", env); st["cmd"]["C"] = c
for f in os.listdir(d):
    os.remove(f"{d}/{f}")
json.dump(st, open(f"{o}/status.json", "w"))
print(i, name, {k: v for k, v in st.items() if k != "cmd"}, flush=True)
