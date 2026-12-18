#!/usr/bin/env python3
"""Self-check of exclusions.py's mirror input and of where a PRIDE search listing may lie (acceptance/1.22; r1i of
PREREG-extension-ppm-stop, 2026-12-18). Standard library only. Synthetic files only; the accessions are of the form
PXD9999nn, which PRIDE has not issued.

usage: python3 -I -B selftest_exclusions.py      (exit 0 and 'ok N checks', else each failure and exit 1)

1. --mirror: an empty file, a file without the dump's header, and a header without rows are refused (exit 2,
   nothing written); a dump with rows is read (rule 3).
2. pride_search.py's raw listing (a dict keyed by accession): under a listing/ folder it is a selection record; at
   the place r1h's step 4 moved it to, it would be a run record for every PXD in it (why step 4 now uses listing/).
"""
import json, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import exclusions as X  # noqa: E402

fails, n = [], 0


def check(what, got, want):
    global n
    n += 1
    if got != want:
        fails.append(f"{what}: got {got!r}, want {want!r}")


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


with tempfile.TemporaryDirectory() as root:
    roots = os.path.join(root, "roots")
    put(os.path.join(roots, "run", "manifest.tsv"), "PXD999901\n")
    fixed = os.path.join(root, "fixed.txt")
    put(fixed, "PXD999902  # fixed\n")

    def run(mirror_text):
        m = os.path.join(root, "mirror.tsv")
        put(m, mirror_text)
        out = os.path.join(root, "excl.tsv")
        if os.path.exists(out):
            os.unlink(out)
        p = subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "exclusions.py"), "--roots", roots,
                            "--fixed", fixed, "--mirror", m, "--out", out], capture_output=True, text=True)
        return p.returncode, (open(out).read() if os.path.exists(out) else None)

    for what, text in (("empty", ""), ("no header", "PXD999903\t2\n"), ("header only", "accession\traw_files\n")):
        check(f"mirror refused: {what}", run(text), (2, None))
    rc, out = run("accession\traw_files\nPXD999903\t2\nPXD999904\t0\n")
    check("mirror read", (rc, out), (0, "pxd\treason\nPXD999901\trun record: " + os.path.join(roots, "run", "manifest.tsv") +
                                     "\nPXD999902\tfixed\nPXD999903\tmirror: 2 RAW files\n"))
    rec = {"accession": "PXD999905", "title": "t", "submissionDate": "2026-01-01"}
    data = json.dumps({"PXD999905": rec}).encode()
    check("raw listing under listing/: selection",
          X.selection("/x/output/prereg-extension-ppm-stop/listing/pride-search-raw.json", data), True)
    check("raw listing beside it: not a selection record (a run record)",
          bool(X.selection("/x/output/prereg-extension-ppm-stop/pride-search-raw.json", data)), False)

for f in fails:
    print("FAIL", f)
print(f"{'FAILED' if fails else 'ok'} {n} checks")
sys.exit(1 if fails else 0)
