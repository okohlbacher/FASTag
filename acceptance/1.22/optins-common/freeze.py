#!/usr/bin/env python3
"""FROZEN.sha256 of a 1.21 opt-in preregistration (acceptance/1.22), shared. Standard library only. Writes; never
tags, never commits (the freeze is the owner's step: commit FROZEN.sha256, then the tag names that commit).

usage: freeze.py write <option dir> <runs.tsv> <FASTag bundle dir> --out <option dir>/FROZEN.sha256 [--studies FILE]
                       [--extra PATH ...]
       freeze.py raws <runs.tsv> --out <option dir>/FROZEN-RAW.sha256   (after the RAW fetch: a dated amendment)
       freeze.py check <FROZEN file>                                      (= sha256sum -c, from /)

Run on the node, from the checkout run.sh will be started from. Relative arguments (the option dir, runs.tsv, the
bundle, --out, every --extra path) are made absolute against the current directory; the paths inside runs.tsv must
be absolute already, as the run will see them. `write` hashes:
  - every file of the FASTag bundle (launcher, binary, libraries, the species index and taxonomy, the digest models),
    symbolic links followed (a link is hashed by the content it points to, under its own path; a linked directory
    is walked, each real directory once): the binary and the species index are one frozen object;
  - the option's *.sh and *.py and runs.tsv, and optins-common/*.py and *.sh;
  - every file named in runs.tsv's truth (an MGF after '|' too) and proteome columns;
  - --studies (r1h of PREREG-extension-ppm-stop, 2026-12-18): studies.tsv and every file in its proteome column,
    not its truth column;
  - --extra files (the exclusion, eligibility and draw records).
An option whose manifest is written after the tag (postfreeze.py; OPTINS_POSTFREEZE_TAG in its run.sh) passes its
controls.tsv in place of runs.tsv (the rows whose truth and proteome are known at the freeze) and --studies; its
author files, eligibility.tsv, drawn.tsv, draw.log and runs.tsv are hashed after the tag in postfreeze.sha256.
RAWs are not in FROZEN.sha256: they are fetched after the freeze; `raws` hashes them before the run, and run_lib.sh
checks FROZEN-RAW.sha256 too. A path that is missing, not absolute or not a regular file is an error (exit 2), and
so is an existing --out file (a freeze is never overwritten). Every hash is computed before anything is written; the
output is written to a temporary file beside --out and renamed into place, so a failure leaves no --out file and no
temporary file. Lines are sorted by path, so the file is reproducible.
"""
import argparse, csv, hashlib, os, sys, tempfile


def fail(msg):
    print(f"freeze.py: {msg}", file=sys.stderr)
    sys.exit(2)


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def need(path):
    if not os.path.isabs(path):
        fail(f"not absolute: {path}")
    if not os.path.isfile(path):
        fail(f"not a regular file: {path}")
    return path


def manifest(runs):
    with open(runs) as f:
        return list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))


def lines(paths):
    return [f"{sha(need(p))}  {p}\n" for p in sorted(set(paths))]


def write_atomic(out, text):
    """All or nothing: a temporary file in --out's directory, flushed, then renamed over the (absent) --out."""
    if os.path.lexists(out):
        fail(f"{out} exists: a freeze is never overwritten (move it away first)")
    d = os.path.dirname(out)
    if not os.path.isdir(d):
        fail(f"no directory {d}")
    fd, tmp = tempfile.mkstemp(prefix=".freeze-", suffix=".tmp", dir=d)
    try:
        with os.fdopen(fd, "w") as f:
            f.writelines(text)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(tmp, 0o644)
        os.rename(tmp, out)
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise
    print(f"{out}: {len(text)} hashes", file=sys.stderr)


def main(argv):
    ap = argparse.ArgumentParser(prog="freeze.py", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("write")
    w.add_argument("opt"); w.add_argument("runs"); w.add_argument("bundle")
    w.add_argument("--out", required=True); w.add_argument("--extra", nargs="+", default=[])
    w.add_argument("--studies")
    r = sub.add_parser("raws")
    r.add_argument("runs"); r.add_argument("--out", required=True)
    c = sub.add_parser("check")
    c.add_argument("frozen")
    a = ap.parse_args(argv)
    if a.cmd == "write":
        opt, runs, bundle, out = (os.path.abspath(x) for x in (a.opt, a.runs, a.bundle, a.out))
        for d in (opt, bundle):
            if not os.path.isdir(d):
                fail(f"not a directory: {d}")
        common = os.path.join(os.path.dirname(opt), "optins-common")
        paths = [need(runs)]
        for d, exts in ((opt, (".sh", ".py")), (common, (".sh", ".py"))):
            paths += [os.path.join(d, f) for f in os.listdir(d) if f.endswith(exts)]
        seen = set()
        for root, dirs, files in os.walk(bundle, followlinks=True):
            real = os.path.realpath(root)
            if real in seen:  # a link back to a directory already walked
                dirs[:] = []
                continue
            seen.add(real)
            dirs.sort()
            for f in files:
                p = os.path.join(root, f)
                if not os.path.isfile(p):
                    fail(f"in the bundle, not a file (a dangling link?): {p}")
                paths.append(p)
        for row in manifest(runs):
            for p in row.get("truth", "").split("|") + [row.get("proteome", "")]:
                if p:
                    paths.append(p)
        if a.studies:
            studies = need(os.path.abspath(a.studies))
            paths.append(studies)
            paths += [row["proteome"] for row in manifest(studies) if row.get("proteome")]
        paths += [os.path.abspath(x) for x in a.extra]
        write_atomic(out, lines(paths))
    elif a.cmd == "raws":
        runs, out = os.path.abspath(a.runs), os.path.abspath(a.out)
        write_atomic(out, lines(row["raw"] for row in manifest(runs)))
    else:
        bad = 0
        with open(a.frozen) as f:
            for line in f:
                h, _, p = line.rstrip("\n").partition("  ")
                if not os.path.isfile(p) or sha(p) != h:
                    print(f"FAILED {p}"); bad += 1
        print("OK" if not bad else f"{bad} FAILED")
        sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main(sys.argv[1:])
