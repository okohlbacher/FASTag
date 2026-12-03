#!/usr/bin/env python3
"""openms-pins.py [--base REV] [--root DIR]

Is every OpenMS install CI builds pinned in .github/env/openms-prebuilt.sha256?
A job keeps a cached or prebuilt OpenMS only when its tree digest is pinned for
its cache key; an unpinned key makes every job build OpenMS from source (about
an hour, 90 minutes on Windows), and a release candidate then fails "The
shipped CLIs were built against the tested OpenMS" (1.18.0, doc/CI.md "CI: the
OpenMS pin").

The cache keys are computed as the workflows compute them, from the workflows
themselves: each step named "OpenMS cache key" (BASE and RECIPE, as
openms-key.sh turns them into BASE-recipe<16 hex>-v2), with ${{ env.X }} from
the workflow's env, ${{ matrix.name }}/${{ matrix.toolchain }} from ci.yml's
build legs (job version, step legs), and ${{ hashFiles('f') }} as actions
computes it for one file (sha256 of the file's sha256), over CRLF line endings
for a job on a Windows runner (its checkout converts them; .github/ is text).
An expression it cannot evaluate is an error: update this script with the
workflow.

  (no --base)  every key must be pinned, else exit 1.
  --base REV   a pull request: keys that are new against REV (this change moves
               OPENMS_REF, .github/env/openms.yml, a recipe, ...) cannot be
               pinned before main has built them, so a missing pin there is a
               warning with what to do after the merge; a missing pin for a key
               REV already had is an error (the follow-up was forgotten).

Also an error: OPENMS_REF differs between ci.yml and windows.yml (lockstep).
Prints GitHub annotations and, with GITHUB_STEP_SUMMARY, a summary.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

import yaml

WORKFLOWS = (".github/workflows/ci.yml", ".github/workflows/windows.yml")
PIN_FILE = ".github/env/openms-prebuilt.sha256"
EXPR = re.compile(r"\$\{\{\s*(.*?)\s*\}\}")


class Tree:
    """Files of the working tree (rev None) or of a git revision."""

    def __init__(self, root, rev=None):
        self.root, self.rev = root, rev

    def read(self, path):
        if self.rev is None:
            with open(os.path.join(self.root, path), "rb") as f:
                return f.read()
        return subprocess.run(["git", "-C", self.root, "show", "%s:%s" % (self.rev, path)],
                              check=True, capture_output=True).stdout

    def exists(self, path):
        try:
            self.read(path)
            return True
        except (OSError, subprocess.CalledProcessError):
            return False


def fail(msg):
    raise SystemExit("::error title=OpenMS pins::%s" % msg)


def hash_files(data):
    """actions' hashFiles() of one file: sha256 over the file's sha256."""
    return hashlib.sha256(hashlib.sha256(data).digest()).hexdigest()


def crlf(data):
    return re.sub(rb"(?<!\r)\n", b"\r\n", data)


def repo_path(tree, p):
    """A workflow path; windows.yml checks FASTag out into fastag/."""
    if tree.exists(p):
        return p
    q = p.split("/", 1)[1] if "/" in p else p
    if tree.exists(q):
        return q
    fail("no file %s (or %s) for the OpenMS cache key" % (p, q))


def legs_of(wf):
    for step in wf["jobs"].get("version", {}).get("steps", []):
        if step.get("id") == "legs":
            m = re.search(r"legs='(\[.*?\])'", step.get("run", ""), re.S)
            if m:
                return json.loads(m.group(1))
    fail("no build legs (job version, step legs) in ci.yml")


def keys_of(tree):
    """{key: (workflow, label)} and the OPENMS_REF of each workflow."""
    keys, refs = {}, {}
    for wpath in WORKFLOWS:
        wf = yaml.safe_load(tree.read(wpath))
        env = {k: str(v) for k, v in (wf.get("env") or {}).items()}
        refs[os.path.basename(wpath)] = env.get("OPENMS_REF", "")
        legs = None
        for jname, job in wf["jobs"].items():
            for step in job.get("steps") or []:
                if not isinstance(step, dict) or step.get("name") != "OpenMS cache key":
                    continue
                senv = step.get("env") or {}
                base_t, recipe = str(senv.get("BASE", "")), str(senv.get("RECIPE", ""))
                if not base_t or not recipe:
                    fail("%s job %s: step 'OpenMS cache key' without BASE or RECIPE" % (wpath, jname))
                windows = "windows" in json.dumps(job.get("runs-on", "")).lower() or wpath.endswith("windows.yml")
                uses_matrix = "matrix." in base_t
                if uses_matrix and legs is None:
                    legs = legs_of(wf)
                for leg in (legs if uses_matrix else [None]):
                    def ev(m, leg=leg):
                        e = m.group(1)
                        mm = re.fullmatch(r"env\.(\w+)", e)
                        if mm:
                            if mm.group(1) not in env:
                                fail("%s: env.%s is not a workflow env value" % (wpath, mm.group(1)))
                            return env[mm.group(1)]
                        mm = re.fullmatch(r"matrix\.(\w+)", e)
                        if mm and leg is not None and mm.group(1) in leg:
                            return str(leg[mm.group(1)])
                        mm = re.fullmatch(r"hashFiles\('([^'*?,]+)'\)", e)
                        if mm:
                            data = tree.read(repo_path(tree, mm.group(1)))
                            return hash_files(crlf(data) if windows else data)
                        fail("%s job %s: cannot evaluate ${{ %s }} in the OpenMS cache key" % (wpath, jname, e))
                    base = EXPR.sub(ev, base_t)
                    rdata = tree.read(repo_path(tree, recipe)).replace(b"\r", b"")
                    key = "%s-recipe%s-v2" % (base, hashlib.sha256(rdata).hexdigest()[:16])
                    label = leg["name"] if leg else ("windows-x64" if windows else jname)
                    keys.setdefault(key, (os.path.basename(wpath), label))
    if not keys:
        fail("no step 'OpenMS cache key' in %s" % ", ".join(WORKFLOWS))
    return keys, refs


def pins_of(tree):
    pins = {}
    for line in tree.read(PIN_FILE).decode().splitlines():
        if line.strip() and not line.startswith("#"):
            parts = line.split()
            if len(parts) == 2 and re.fullmatch(r"[0-9a-f]{64}", parts[0]):
                pins[parts[1]] = parts[0]
    return pins


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=".")
    ap.add_argument("--base", help="the pull request's base revision")
    a = ap.parse_args()
    head = Tree(a.root)
    keys, refs = keys_of(head)
    if len(set(refs.values())) != 1 or not re.fullmatch(r"[0-9a-f]{40}", next(iter(refs.values()))):
        fail("OPENMS_REF must be one commit SHA in ci.yml and windows.yml (lockstep): %s" % refs)
    old = set()
    if a.base:
        try:
            old = set(keys_of(Tree(a.root, a.base))[0])
        except subprocess.CalledProcessError as e:
            fail("cannot read the base %s: %s" % (a.base, e.stderr.decode().strip()))
    pins = pins_of(head)
    missing_new, missing_old, lines = [], [], []
    for key, (wf, label) in sorted(keys.items(), key=lambda kv: kv[1]):
        ok = key in pins
        new = a.base is not None and key not in old
        lines.append("| %s | %s | %s |" % (label, "pinned" if ok else ("**not pinned** (new in this change)" if new else "**not pinned**"), key))
        if not ok:
            (missing_new if new else missing_old).append((label, key))
    print("OPENMS_REF %s; %d OpenMS cache key(s):" % (refs["ci.yml"], len(keys)))
    for l in lines:
        print("  " + l)
    how = ("after the first main push on it, pin each install main's cache holds: the tree= of the job whose "
           "step \"Save OpenMS\" says \"Cache saved\" (doc/CI.md, \"CI: the OpenMS pin\")")
    for label, key in missing_new:
        print("::warning title=OpenMS install not pinned yet (%s)::this change moves the OpenMS cache key to %s; %s"
              % (label, key, how))
    for label, key in missing_old:
        print("::error title=OpenMS install not pinned (%s)::%s has no line in %s: every job builds OpenMS from source "
              "and a release candidate fails; %s" % (label, key, PIN_FILE, how))
    summ = os.environ.get("GITHUB_STEP_SUMMARY")
    if summ:
        with open(summ, "a") as f:
            f.write("### OpenMS pins (%s)\n\n| leg | pin | cache key |\n|---|---|---|\n%s\n" % (refs["ci.yml"][:8], "\n".join(lines)))
    return 1 if missing_old else 0


if __name__ == "__main__":
    sys.exit(main())
