#!/usr/bin/env python3
"""FROZEN.sha256 of a 1.21 opt-in preregistration (acceptance/1.22), shared. Standard library only. Writes; never
tags, never commits (the freeze is the owner's step: commit FROZEN.sha256, then the tag names that commit).

usage: freeze.py write <option dir> <runs.tsv> <FASTag bundle dir> [--extra PATH ...] > <option dir>/FROZEN.sha256
       freeze.py raws <runs.tsv> > <option dir>/FROZEN-RAW.sha256      (after the RAW fetch: a dated amendment)
       freeze.py check <FROZEN file>                                     (= sha256sum -c, from /)

All paths absolute, as the run will see them (run on the node, from the checkout run.sh will be started from).
`write` hashes:
  - every regular file of the FASTag bundle (launcher, binary, libraries, the species index and taxonomy, the digest
    models): the binary and the species index are one frozen object;
  - the option's *.sh and *.py and runs.tsv, and optins-common/*.py and *.sh;
  - every file named in runs.tsv's truth (an MGF after '|' too) and proteome columns;
  - --extra files (e.g. the exclusion list and the eligibility record).
RAWs are not in FROZEN.sha256: they are fetched after the freeze; `raws` hashes them before the run, and run_lib.sh
checks FROZEN-RAW.sha256 too. A path that is missing, not absolute or not a regular file is an error (exit 2).
Lines are sorted by path, so the file is reproducible.
"""
import csv, hashlib, os, sys


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def need(path):
    if not os.path.isabs(path):
        sys.exit(f"freeze.py: not absolute: {path}")
    if not os.path.isfile(path):
        sys.exit(f"freeze.py: not a regular file: {path}")
    return path


def manifest(runs):
    with open(runs) as f:
        return list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))


def emit(paths):
    for p in sorted(set(paths)):
        print(f"{sha(need(p))}  {p}")


def main(argv):
    if not argv:
        sys.exit(__doc__)
    cmd = argv[0]
    if cmd == "write":
        opt, runs, bundle = (os.path.abspath(a) for a in argv[1:4])
        extra = argv[argv.index("--extra") + 1:] if "--extra" in argv else []
        common = os.path.join(os.path.dirname(opt), "optins-common")
        paths = [need(runs)]
        for d, exts in ((opt, (".sh", ".py")), (common, (".sh", ".py"))):
            paths += [os.path.join(d, f) for f in os.listdir(d) if f.endswith(exts)]
        for root, dirs, files in os.walk(bundle):
            dirs.sort()
            paths += [os.path.join(root, f) for f in files if os.path.isfile(os.path.join(root, f))
                      and not os.path.islink(os.path.join(root, f))]
        for r in manifest(runs):
            for p in r.get("truth", "").split("|") + [r.get("proteome", "")]:
                if p:
                    paths.append(p)
        paths += extra
        emit(paths)
    elif cmd == "raws":
        emit(r["raw"] for r in manifest(os.path.abspath(argv[1])))
    elif cmd == "check":
        bad = 0
        with open(argv[1]) as f:
            for line in f:
                h, _, p = line.rstrip("\n").partition("  ")
                if not os.path.isfile(p) or sha(p) != h:
                    print(f"FAILED {p}"); bad += 1
        print("OK" if not bad else f"{bad} FAILED")
        sys.exit(1 if bad else 0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
