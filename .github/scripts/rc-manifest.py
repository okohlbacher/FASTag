#!/usr/bin/env python3
"""The release-candidate manifest: which files a full-payload dry run made,
with their sha256, and the run they came from.

A full-payload dry run (ci.yml / windows.yml dispatched with gui_dry_run and
gui_full_payload) is a release CANDIDATE: every job that makes a release
file writes a part (the file's release name, the artifact and path it sits
in, its size and sha256); the job "release candidate" runs only when every
gate of the run passed, merges the parts with the run's identity into
manifest.json and uploads it as the artifact release-candidate-manifest. A
v* tag build of the same git tree then attaches exactly those files instead
of building them again (.github/scripts/release-candidate.sh finds the run;
this script checks every byte).

  rc-manifest.py part --job J --artifact A [--group G] [--runner E] --out F NAME=PATH...
        (E: the environment of the runner that built the files, runner.environment:
        github-hosted or self-hosted. Required.)
  rc-manifest.py merge --out M [--meta K=V]... [--require NAME]... [--exact] PART...
        (--exact: the files are exactly the required ones, nothing more)
  rc-manifest.py verify M --tree T --version V --run-id R --workflow-id W [--meta K=V]...
  rc-manifest.py list M [--group G]            (artifact<TAB>path<TAB>name<TAB>sha256 per file)
  rc-manifest.py check M --dir D --out O [--group G]
        D/<artifact>/<path> must have the manifest's sha256; copied to O/<name>
  rc-manifest.py release M ASSETS.json [--group G]
        the release's assets (gh api .../releases/<id> .assets) carry the
        sha256 digest of each file of M (a manifest or a part) in the group
  rc-manifest.py inventory ASSETS.json EXPECT.json... [--unexpected-out F]
        the release holds EXACTLY the files of the EXPECT documents (any
        JSON with a "files" list of name, size, sha256: a manifest, a part,
        windows.yml's release gates): nothing missing, every digest and size
        as expected, nothing else (the ids of other assets go to F, one per
        line, for the caller to remove from the draft)
Exit 0 on success; any mismatch prints the reason and exits 1.

Only GitHub-hosted builds can become a release candidate: every part records
the runner environment of the job that built its files, merge refuses any file
not built on a GitHub-hosted runner, and verify refuses a manifest that does
not say so for every file. A self-hosted runner (the mac-studio fallback,
doc/CI.md) builds for CI only; its files are never promoted to a release.
"""
import argparse
import hashlib
import json
import os
import shutil
import sys

SCHEMA = 1
HOSTED = "github-hosted"
# The owner's self-hosted Mac (doc/CI.md): ci.yml records it as
# self-hosted:<runner.name>. Any other self-hosted runner is refused.
STUDIO = "self-hosted:mac-studio"
TRUSTED = (HOSTED, STUDIO)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def die(msg):
    print("rc-manifest: " + msg, file=sys.stderr)
    sys.exit(1)


def load(path):
    try:
        with open(path) as f:
            m = json.load(f)
    except (OSError, ValueError) as e:
        die("cannot read %s: %s" % (path, e))
    if not isinstance(m, dict) or m.get("schema") != SCHEMA or not isinstance(m.get("files"), list):
        die("%s is not a schema-%d manifest" % (path, SCHEMA))
    return m


def files_of(m, group):
    return [f for f in m["files"] if group is None or f.get("group") == group]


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


def meta_pairs(pairs):
    out = {}
    for p in pairs or []:
        if "=" not in p:
            die("expected KEY=VALUE, got %r" % p)
        k, v = p.split("=", 1)
        out[k] = v
    return out


def cmd_merge(a):
    files, names = [], set()
    for p in a.parts:
        with open(p) as f:
            part = json.load(f)
        for x in part["files"]:
            if x["name"] in names:
                die("%s is in two parts" % x["name"])
            if x.get("runner") not in TRUSTED:
                die("%s was built on a %s runner, not a GitHub-hosted one or the studio: a release candidate "
                    "takes only builds of those" % (x["name"], x.get("runner") or "unrecorded"))
            names.add(x["name"])
            files.append(x)
    missing = [n for n in a.require or [] if n not in names]
    if missing:
        die("the candidate lacks " + ", ".join(missing))
    extra = sorted(names - set(a.require or [])) if a.exact else []
    if extra:
        die("the candidate has files outside the release set: " + ", ".join(extra))
    m = {"schema": SCHEMA}
    m.update(meta_pairs(a.meta))
    m["runner"] = ",".join(sorted({x["runner"] for x in files})) or HOSTED
    for k in ("tree", "version", "run_id", "workflow_id"):
        if not m.get(k):
            die("--meta %s=... is required" % k)
    m["files"] = sorted(files, key=lambda x: x["name"])
    with open(a.out, "w") as f:
        json.dump(m, f, indent=1, sort_keys=True)
    print("manifest: %d files, tree %s, version %s, run %s" % (len(files), m["tree"], m["version"], m["run_id"]))


def cmd_verify(a):
    m = load(a.manifest)
    want = {"tree": a.tree, "version": a.version, "run_id": str(a.run_id), "workflow_id": str(a.workflow_id)}
    want.update(meta_pairs(a.meta))
    for k, v in want.items():
        if str(m.get(k, "")) != v:
            die("%s is %r in the manifest, expected %r" % (k, m.get(k), v))
    if not m.get("runner") or any(r not in TRUSTED for r in str(m["runner"]).split(",")):
        die("the manifest's runner is %r: only builds of GitHub-hosted runners and the studio (%s) are promoted"
            % (m.get("runner"), STUDIO))
    if not m["files"]:
        die("the manifest lists no file")
    for x in m["files"]:
        for k in ("name", "artifact", "path", "sha256", "size"):
            if k not in x:
                die("an entry lacks %s: %r" % (k, x))
        if a.version not in x["name"]:
            die("%s does not carry version %s" % (x["name"], a.version))
        if x.get("runner") not in TRUSTED:
            die("%s was built on a %s runner: only builds of GitHub-hosted runners and the studio are promoted"
                % (x["name"], x.get("runner") or "unrecorded"))
    print("manifest of run %s: tree, version, workflow and %d files as expected" % (m["run_id"], len(m["files"])))


def cmd_list(a):
    for x in files_of(load(a.manifest), a.group):
        print("\t".join((x["artifact"], x["path"], x["name"], x["sha256"])))


def cmd_check(a):
    m = load(a.manifest)
    fs = files_of(m, a.group)
    if not fs:
        die("no file in group %s" % a.group)
    os.makedirs(a.out, exist_ok=True)
    for x in fs:
        src = os.path.join(a.dir, x["artifact"], x["path"])
        if not os.path.isfile(src):
            die("%s: %s is missing" % (x["name"], src))
        got = sha256(src)
        if got != x["sha256"] or os.path.getsize(src) != x["size"]:
            die("%s: sha256 %s, the manifest has %s" % (x["name"], got, x["sha256"]))
        shutil.copyfile(src, os.path.join(a.out, x["name"]))
        print("%s  %s: as in the candidate" % (got, x["name"]))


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


def cmd_release(a):
    m = load_files(a.manifest)
    with open(a.assets) as f:
        assets = json.load(f)
    if isinstance(assets, dict):
        assets = assets.get("assets", [])
    have = {x["name"]: x for x in assets}
    bad = 0
    for x in files_of(m, a.group):
        r = have.get(x["name"])
        if r is None:
            print("MISSING on the release: %s" % x["name"]); bad = 1; continue
        d = (r.get("digest") or "").replace("sha256:", "")
        if d != x["sha256"] or int(r.get("size", -1)) != x["size"]:
            print("DIFFERS on the release: %s (digest %s, size %s; manifest %s, %d)"
                  % (x["name"], d or "none", r.get("size"), x["sha256"], x["size"])); bad = 1; continue
        print("%s  %s: the release asset is the candidate's file" % (d, x["name"]))
    sys.exit(bad)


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
    p = sp.add_parser("merge"); p.add_argument("--out", required=True); p.add_argument("--meta", action="append")
    p.add_argument("--require", action="append"); p.add_argument("--exact", action="store_true")
    p.add_argument("parts", nargs="*")
    p = sp.add_parser("verify"); p.add_argument("manifest"); p.add_argument("--tree", required=True)
    p.add_argument("--version", required=True); p.add_argument("--run-id", required=True)
    p.add_argument("--workflow-id", required=True); p.add_argument("--meta", action="append")
    p = sp.add_parser("list"); p.add_argument("manifest"); p.add_argument("--group")
    p = sp.add_parser("check"); p.add_argument("manifest"); p.add_argument("--dir", required=True)
    p.add_argument("--out", required=True); p.add_argument("--group")
    p = sp.add_parser("release"); p.add_argument("manifest"); p.add_argument("assets"); p.add_argument("--group")
    p = sp.add_parser("inventory"); p.add_argument("assets"); p.add_argument("expect", nargs="+")
    p.add_argument("--unexpected-out")
    a = ap.parse_args()
    {"part": cmd_part, "merge": cmd_merge, "verify": cmd_verify, "list": cmd_list,
     "check": cmd_check, "release": cmd_release, "inventory": cmd_inventory}[a.cmd](a)


if __name__ == "__main__":
    main()
