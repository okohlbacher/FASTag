#!/usr/bin/env python3
"""openms-pins.py [--base REV | --warn] [--root DIR]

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
for a job on a Windows runner unless .gitattributes keeps the file LF (-text,
eol=lf; the runner's git converts text files, autocrlf). An expression it
cannot evaluate, or a matrix job whose matrix is not ci.yml's legs, is an
error: update this script with the workflow.

  (no --base)  every key must be pinned, else exit 1.
  --base REV   a pull request: keys that are new against REV (this change moves
               OPENMS_REF, .github/env/openms.yml, a recipe, ...) cannot be
               pinned before main has built them, unless the dependency
               prerelease already has each archive and openms-prebuilt.sh
               verifies its tree digest. A missing pin there is a warning with
               what to do after the merge; a missing pin for a key REV already
               had is an error (the follow-up was forgotten), and so is an
               unverified pin this change adds or alters for a key that is new
               in it (main cannot have built that install yet).
  --warn       a main push, where the pins of a new key are made: a missing
               pin is a warning, not an error (the strict form, no option,
               runs in job version of a tag, a release candidate dispatch and
               a promotion dry run, before anything is built).

Also errors: OPENMS_REF differs between ci.yml and windows.yml (lockstep);
a key pinned twice (openms-prebuilt.sh uses the first line).
Prints GitHub annotations and, with GITHUB_STEP_SUMMARY, a summary.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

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

    def windows_crlf(self, path):
        """Does a Windows checkout (autocrlf) give this file CRLF endings?"""
        cmd = ["git", "-C", self.root, "check-attr"]
        if self.rev is not None:
            cmd.append("--source=%s" % self.rev)
        r = subprocess.run(cmd + ["text", "eol", "--", path], capture_output=True, text=True)
        if r.returncode != 0:
            fail("git check-attr %s: %s" % (path, r.stderr.strip()))
        attr = dict(l.rsplit(": ", 2)[1:] for l in r.stdout.splitlines() if l.count(": ") >= 2)
        return attr.get("text") != "unset" and attr.get("eol") != "lf"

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
        n_keys = 0
        for jname, job in wf["jobs"].items():
            steps = [st for st in job.get("steps") or [] if isinstance(st, dict)]
            # A job that restores or saves the OpenMS install computes its key in
            # a step named "OpenMS cache key", or this check would not see its
            # key at all (a renamed step dropped the platform silently).
            uses_install = any(str(st.get("uses", "")).startswith("actions/cache") and
                               "openms-install" in str((st.get("with") or {}).get("path", "")) for st in steps)
            if uses_install and not any(st.get("name") == "OpenMS cache key" for st in steps):
                fail("%s job %s caches openms-install without a step named 'OpenMS cache key'" % (wpath, jname))
            for step in job.get("steps") or []:
                if not isinstance(step, dict) or step.get("name") != "OpenMS cache key":
                    continue
                senv = step.get("env") or {}
                base_t, recipe = str(senv.get("BASE", "")), str(senv.get("RECIPE", ""))
                if not base_t or not recipe:
                    fail("%s job %s: step 'OpenMS cache key' without BASE or RECIPE" % (wpath, jname))
                windows = "windows" in json.dumps(job.get("runs-on", "")).lower() or wpath.endswith("windows.yml")
                uses_matrix = "matrix." in base_t
                if uses_matrix:
                    inc = str(((job.get("strategy") or {}).get("matrix") or {}).get("include", ""))
                    if not re.fullmatch(r"\$\{\{\s*fromJSON\(needs\.version\.outputs\.\w*leg\w*\)\s*\}\}", inc):
                        fail("%s job %s: its OpenMS cache key uses matrix values, but its matrix is not ci.yml's "
                             "build legs (%r)" % (wpath, jname, inc))
                    if legs is None:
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
                            rp = repo_path(tree, mm.group(1))
                            data = tree.read(rp)
                            return hash_files(crlf(data) if windows and tree.windows_crlf(rp) else data)
                        fail("%s job %s: cannot evaluate ${{ %s }} in the OpenMS cache key" % (wpath, jname, e))
                    base = EXPR.sub(ev, base_t)
                    rdata = tree.read(repo_path(tree, recipe)).replace(b"\r", b"")
                    key = "%s-recipe%s-v2" % (base, hashlib.sha256(rdata).hexdigest()[:16])
                    label = leg["name"] if leg else ("windows-x64" if windows else jname)
                    keys.setdefault(key, (os.path.basename(wpath), label))
                    n_keys += 1
        if not n_keys:
            fail("no step 'OpenMS cache key' in %s: every workflow that builds OpenMS has one" % wpath)
    if not keys:
        fail("no step 'OpenMS cache key' in %s" % ", ".join(WORKFLOWS))
    return keys, refs


def pins_of(tree, strict=True):
    pins = {}
    for line in tree.read(PIN_FILE).decode().splitlines():
        if line.strip() and not line.startswith("#"):
            parts = line.split()
            if len(parts) == 2 and re.fullmatch(r"[0-9a-f]{64}", parts[0]):
                if strict and parts[1] in pins:
                    fail("%s pins %s twice; openms-prebuilt.sh uses the first line: keep one" % (PIN_FILE, parts[1]))
                pins[parts[1]] = parts[0]
            elif strict:
                fail("%s: not a pin line (<64 hex>  <key>): %s" % (PIN_FILE, line))
    return pins


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=".")
    ap.add_argument("--base", help="the pull request's base revision")
    ap.add_argument("--warn", action="store_true", help="a missing pin is a warning (main pushes)")
    a = ap.parse_args()
    if a.warn and a.base:
        fail("--warn and --base do not combine")
    head = Tree(a.root)
    keys, refs = keys_of(head)
    if len(set(refs.values())) != 1 or not re.fullmatch(r"[0-9a-f]{40}", next(iter(refs.values()))):
        fail("OPENMS_REF must be one commit SHA in ci.yml and windows.yml (lockstep): %s" % refs)
    for wpath in WORKFLOWS:
        ref = refs["ci.yml"]
        for value in re.findall(rb"^\s+OPENMS_REF:\s*(.+?)\s*$", head.read(wpath), re.M):
            value = value.decode()
            if value != ref and value != "${{ inputs.openms_ref || '%s' }}" % ref:
                fail("job-level OPENMS_REF differs from the workflow pin %s: %s in %s" % (ref, value, wpath))
    old, old_pins = set(), {}
    if a.base:
        try:
            base = Tree(a.root, a.base)
            old = set(keys_of(base)[0])
            old_pins = pins_of(base, strict=False)
        except subprocess.CalledProcessError as e:
            fail("cannot read the base %s: %s" % (a.base, e.stderr.decode().strip()))
    pins = pins_of(head)
    missing_new, missing_old, early, lines = [], [], [], []
    for key, (wf, label) in sorted(keys.items(), key=lambda kv: kv[1]):
        ok = key in pins
        new = a.base is not None and key not in old
        lines.append("| %s | %s | %s |" % (label, "pinned" if ok else ("**not pinned** (new in this change)" if new else "**not pinned**"), key))
        if not ok:
            (missing_new if new else missing_old).append((label, key))
        elif new and old_pins.get(key) != pins[key]:
            early.append((label, key))
    if early:
        verified = True
        root = os.path.abspath(a.root)
        for label, key in early:
            with tempfile.TemporaryDirectory() as td:
                env = os.environ.copy()
                env.update({
                    "KEY": key,
                    "OPENMS_REF": refs["ci.yml"],
                    "PIN_FILE": os.path.join(root, PIN_FILE),
                    "GITHUB_OUTPUT": os.path.join(td, "out"),
                    "RUNNER_TEMP": td,
                })
                try:
                    result = subprocess.run(["bash", os.path.join(root, ".github/scripts/openms-prebuilt.sh"), "fetch"],
                                            env=env, capture_output=True, check=False, text=True, cwd=td)
                    content = ""
                    if os.path.exists(env["GITHUB_OUTPUT"]):
                        with open(env["GITHUB_OUTPUT"]) as f:
                            content = f.read()
                    if "got=true" not in content:
                            verified = False
                            print("first-pin archive verification failed for %s: %s%s" % (key, result.stdout, result.stderr))
                finally:
                    shutil.rmtree(os.path.join(td, "openms-install"), ignore_errors=True)
        if verified:
            print("first-pin dependency %s contains and verifies every new install" % ("deps-openms-" + refs["ci.yml"][:8]))
            early = []

    print("OPENMS_REF %s; %d OpenMS cache key(s):" % (refs["ci.yml"], len(keys)))
    for l in lines:
        print("  " + l)
    how = ("build the installs first and pin them in this same pull request: gh workflow run ci.yml --ref main "
           "-f openms_only=true -f openms_ref=<commit>, the same for windows.yml, then copy the four digest lines "
           "(doc/CI.md, \"One cold build per new pin\")")
    for label, key in missing_new:
        print("::warning title=OpenMS install not pinned yet (%s)::this change moves the OpenMS cache key to %s; %s"
              % (label, key, how))
    for label, key in missing_old:
        print("::%s title=OpenMS install not pinned (%s)::%s has no line in %s: every job builds OpenMS from source "
              "and a release candidate fails; %s" % ("warning" if a.warn else "error", label, key, PIN_FILE, how))
    for label, key in early:
        print("::error title=OpenMS install pinned too early (%s)::this change adds a pin for %s, a key that is new in "
              "it: no verified archive of that install exists yet; %s"
              % (label, key, how))
    summ = os.environ.get("GITHUB_STEP_SUMMARY")
    if summ:
        with open(summ, "a") as f:
            f.write("### OpenMS pins (%s)\n\n| leg | pin | cache key |\n|---|---|---|\n%s\n" % (refs["ci.yml"][:8], "\n".join(lines)))
    return 1 if (missing_old and not a.warn) or early else 0


if __name__ == "__main__":
    sys.exit(main())
