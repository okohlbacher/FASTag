#!/usr/bin/env python3
"""The files of a release, with their sha256 (the release run, doc/CI.md).

Every job that attaches release files to the draft writes a part (each
file's release name, size and sha256, and the runner that built it);
ci.yml's release-complete checks the draft against all parts.

  rc-manifest.py part --job J --artifact A [--group G] --runner E --out F NAME=PATH...
        (E: the runner that built the files: github-hosted, or self-hosted:<name>)
  rc-manifest.py inventory ASSETS.json EXPECT.json... [--unexpected-out F]
        the release holds EXACTLY the files of the EXPECT documents (any
        JSON with a "files" list of name, size, sha256): nothing missing,
        every digest and size as expected, nothing else (the ids of other
        assets go to F, one per line, for the caller to remove from the draft)
Exit 0 on success; any mismatch prints the reason and exits 1.
"""
import argparse
import hashlib
import json
import os
import sys


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def die(msg):
    print("rc-manifest: " + msg, file=sys.stderr)
    sys.exit(1)


def cmd_part(a):
    runner = a.runner  # runner.environment, set by the runner itself; no env fallback (a step can shadow env)
    if not runner:
        die("which runner built these files? give --runner (runner.environment)")
    files = []
    for spec in a.files:
        if "=" not in spec:
            die("expected NAME=PATH, got %r" % spec)
        name, path = spec.split("=", 1)
        if not os.path.isfile(path):
            die("%s: no file %s" % (name, path))
        files.append({"name": name, "artifact": a.artifact, "path": os.path.basename(path),
                      "group": a.group or a.job, "job": a.job, "runner": runner,
                      "size": os.path.getsize(path), "sha256": sha256(path)})
    with open(a.out, "w") as f:
        json.dump({"job": a.job, "files": files}, f, indent=1)
    for x in files:
        print("%s  %s (%d bytes, artifact %s)" % (x["sha256"], x["name"], x["size"], x["artifact"]))


def load_files(path):
    """any JSON with a "files" list (a manifest, a part, release gates)"""
    try:
        with open(path) as f:
            m = json.load(f)
    except (OSError, ValueError) as e:
        die("cannot read %s: %s" % (path, e))
    if not isinstance(m, dict) or not isinstance(m.get("files"), list):
        die("%s has no files list" % path)
    return m


def cmd_inventory(a):
    with open(a.assets) as f:
        assets = json.load(f)
    if isinstance(assets, dict):
        assets = assets.get("assets", [])
    want = {}
    for e in a.expect:
        with open(e) as f:
            doc = json.load(f)
        for x in doc.get("files", []):
            if x["name"] in want and want[x["name"]]["sha256"] != x["sha256"]:
                die("%s is expected twice with different digests" % x["name"])
            want[x["name"]] = x
    if not want:
        die("nothing expected")
    have = {x["name"]: x for x in assets}
    bad = 0
    for n, x in sorted(want.items()):
        r = have.get(n)
        d = ((r or {}).get("digest") or "").replace("sha256:", "")
        if r is None:
            print("MISSING     %s" % n); bad = 1
        elif d != x["sha256"] or int(r.get("size", -1)) != int(x["size"]):
            print("DIFFERS     %s (release %s, %s bytes; expected %s, %s bytes)" % (n, d or "no digest", r.get("size"), x["sha256"], x["size"])); bad = 1
        else:
            print("ok          %s  %s" % (d, n))
    extra = [r for n, r in sorted(have.items()) if n not in want]
    for r in extra:
        print("UNEXPECTED  %s (asset %s)" % (r["name"], r.get("id")))
    if a.unexpected_out:
        with open(a.unexpected_out, "w") as f:
            f.write("".join("%s\n" % r.get("id") for r in extra))
    print("inventory: %d expected, %d on the release, %d unexpected" % (len(want), len(have), len(extra)))
    sys.exit(1 if bad or extra else 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    p = sp.add_parser("part"); p.add_argument("--job", required=True); p.add_argument("--artifact", required=True)
    p.add_argument("--group"); p.add_argument("--runner"); p.add_argument("--out", required=True)
    p.add_argument("files", nargs="+")
    p = sp.add_parser("inventory"); p.add_argument("assets"); p.add_argument("expect", nargs="+")
    p.add_argument("--unexpected-out")
    a = ap.parse_args()
    {"part": cmd_part, "inventory": cmd_inventory}[a.cmd](a)


if __name__ == "__main__":
    main()
