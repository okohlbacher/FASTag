#!/usr/bin/env python3
"""The Studio preflight's job runner (doc/CI.md, "The Studio preflight").

Runs on the Studio, started by tools/studio-preflight.sh. It replays ci.yml's
macOS jobs (build-macos, then test-macos's build and ctest) from plan.json,
which tools/studio-preflight/plan.py made from the workflow file: the same
`run:` scripts, shells, `if:` conditions and environment as the runner, in a
scratch folder of its own, without GitHub and without secrets:

  - HOME is the scratch folder's home/ (with Library/Preferences, so the
    keychain search list of a signing step stays there, as on the runner);
  - PATH is the one the runner's jobs get (the running listener's, else the
    runner's .path), STUDIO_PYTHON a copy of the runner's pristine Python;
  - `uses:` steps are emulated: setup-micromamba creates the env from the
    same file and arguments with the same micromamba, actions/cache saves and restores with the
    command line actions/cache runs on macOS (tar + zstdmt / unzstd), so a
    missing compressor fails here too; upload-artifact checks its path;
  - secrets are a throwaway self-signed code-signing identity (made here,
    deleted at the end); xcrun stapler/notarytool are skipped (they need
    Apple), and the dmg is checked unsigned.

Python 3.9, standard library only (/usr/bin/python3 of the Command Line Tools).
Writes summary.tsv (group, step, result, seconds), logs/, result (PASS/FAIL).
"""
import base64
import glob
import hashlib
import json
import os
import re
import secrets as pysecrets
import shutil
import subprocess
import sys
import time

# ------------------------------------------------------------ expressions
# The subset of GitHub's expression language that ci.yml's macOS jobs use.
# Anything else fails the step loudly ("unsupported expression"), so a new
# construct in ci.yml shows up here instead of silently evaluating wrong.

TOKEN = re.compile(r"""\s*(?:
    (?P<num>-?\d+(?:\.\d+)?)
  | '(?P<str>(?:[^']|'')*)'
  | (?P<op>==|!=|<=|>=|&&|\|\||[!<>(),\[\]])
  | (?P<dot>\.)
  | (?P<star>\*)
  | (?P<id>[A-Za-z_][A-Za-z0-9_-]*)
)""", re.X)


class ExprError(Exception):
    pass


def tokenize(s):
    pos, out = 0, []
    s = s.strip()
    while pos < len(s):
        m = TOKEN.match(s, pos)
        if not m or m.end() == pos:
            raise ExprError("cannot parse %r at %d" % (s, pos))
        pos = m.end()
        for k in ("num", "str", "op", "dot", "star", "id"):
            v = m.group(k)
            if v is not None:
                out.append((k, v.replace("''", "'") if k == "str" else v))
                break
    return out


def truthy(v):
    return not (v is None or v is False or v == "" or v == 0)


def as_str(v):
    if v is None:
        return ""
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, float) and v.is_integer():
        return str(int(v))
    if isinstance(v, (dict, list)):
        return json.dumps(v)
    return str(v)


def _num(x):
    if x is None:
        return 0
    if isinstance(x, bool):
        return 1 if x else 0
    if isinstance(x, (int, float)):
        return x
    if isinstance(x, str):
        t = x.strip()
        if not t:
            return 0
        try:
            return int(t, 16) if t.lower().startswith("0x") else float(t)
        except ValueError:
            return float("nan")
    return float("nan")  # arrays and objects


def loose_eq(a, b):
    """GitHub's ==: the same type compares directly (strings ignoring case,
    objects by identity); otherwise both sides are coerced to numbers
    (null 0, booleans 1/0, '' 0, an unparsable string NaN)."""
    if isinstance(a, str) and isinstance(b, str):
        return a.lower() == b.lower()
    if a is None and b is None:
        return True
    if isinstance(a, bool) and isinstance(b, bool):
        return a == b
    if isinstance(a, (dict, list)) or isinstance(b, (dict, list)):
        return a is b
    return _num(a) == _num(b)


class Parser:
    def __init__(self, toks, ctx):
        self.t, self.i, self.ctx = toks, 0, ctx

    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else (None, None)

    def take(self, kind=None, val=None):
        k, v = self.peek()
        if k is None or (kind and k != kind) or (val and v != val):
            raise ExprError("expected %s %s, got %s %s" % (kind, val, k, v))
        self.i += 1
        return v

    def parse(self):
        v = self.or_()
        if self.i != len(self.t):
            raise ExprError("trailing tokens: %r" % (self.t[self.i:],))
        return v

    def or_(self):
        v = self.and_()
        while self.peek() == ("op", "||"):
            self.take()
            r = self.and_()
            v = v if truthy(v) else r
        return v

    def and_(self):
        v = self.cmp()
        while self.peek() == ("op", "&&"):
            self.take()
            r = self.cmp()
            v = r if truthy(v) else v
        return v

    def cmp(self):
        v = self.unary()
        while self.peek()[0] == "op" and self.peek()[1] in ("==", "!=", "<", ">", "<=", ">="):
            op = self.take()
            r = self.unary()
            if op == "==":
                v = loose_eq(v, r)
            elif op == "!=":
                v = not loose_eq(v, r)
            else:
                a, b = _num(v), _num(r)  # NaN on anything unparsable: false, as on GitHub
                v = {"<": a < b, ">": a > b, "<=": a <= b, ">=": a >= b}[op]
        return v

    def unary(self):
        if self.peek() == ("op", "!"):
            self.take()
            return not truthy(self.unary())
        return self.primary()

    def primary(self):
        k, v = self.peek()
        if k == "op" and v == "(":
            self.take()
            r = self.or_()
            self.take("op", ")")
            return r
        if k == "num":
            self.take()
            return float(v) if "." in v else int(v)
        if k == "str":
            self.take()
            return v
        if k == "id":
            self.take()
            if v in ("true", "false"):
                return v == "true"
            if v == "null":
                return None
            if self.peek() == ("op", "("):
                self.take()
                args = []
                if self.peek() != ("op", ")"):
                    args.append(self.or_())
                    while self.peek() == ("op", ","):
                        self.take()
                        args.append(self.or_())
                self.take("op", ")")
                return self.path(self.ctx.call(v, args), v)
            return self.path(self.ctx.root(v), v)
        raise ExprError("unexpected %s %s" % (k, v))

    def path(self, cur, name):
        while True:
            k, v = self.peek()
            if k == "dot":
                self.take()
                key = self.take("id")
                cur = cur.get(key) if isinstance(cur, dict) else None
                name += "." + key
            elif (k, v) == ("op", "["):
                self.take()
                key = self.or_()
                self.take("op", "]")
                if isinstance(cur, list):
                    try:
                        cur = cur[int(key)]
                    except (ValueError, TypeError, IndexError):
                        cur = None
                else:
                    cur = cur.get(as_str(key)) if isinstance(cur, dict) else None
            else:
                return cur


class Context:
    def __init__(self, drv):
        self.d = drv
        self.status = "success"

    def root(self, name):
        d = self.d
        roots = {
            "github": d.github, "inputs": d.inputs, "needs": d.needs, "runner": d.runner,
            "matrix": d.matrix, "env": d.cur_env, "secrets": d.secrets, "steps": d.steps_ctx(),
            "vars": {}, "job": {"status": self.status},
        }
        if name not in roots:
            raise ExprError("unsupported context %r" % name)
        return roots[name]

    def call(self, fn, args):
        f = fn.lower()
        if f == "success":
            return self.status == "success"
        if f == "failure":
            return self.status == "failure"
        if f == "always":
            return True
        if f == "cancelled":
            return False
        if f == "startswith":
            return as_str(args[0]).lower().startswith(as_str(args[1]).lower())
        if f == "endswith":
            return as_str(args[0]).lower().endswith(as_str(args[1]).lower())
        if f == "contains":
            h = args[0]
            if isinstance(h, list):
                return any(loose_eq(x, args[1]) for x in h)
            return as_str(args[1]).lower() in as_str(h).lower()
        if f == "format":
            s = as_str(args[0])
            for i, a in enumerate(args[1:]):
                s = s.replace("{%d}" % i, as_str(a))
            return s
        if f == "fromjson":
            return json.loads(as_str(args[0]))
        if f == "tojson":
            return json.dumps(args[0])
        if f == "join":
            return as_str(args[1] if len(args) > 1 else ",").join(as_str(x) for x in args[0])
        if f == "hashfiles":
            return self.d.hash_files([as_str(a) for a in args])
        raise ExprError("unsupported function %s()" % fn)


def evaluate(expr, ctx):
    return Parser(tokenize(expr), ctx).parse()


EXPR = re.compile(r"\$\{\{(.*?)\}\}", re.S)


def interpolate(s, ctx):
    return EXPR.sub(lambda m: as_str(evaluate(m.group(1), ctx)), s)


# ------------------------------------------------------------ the driver

STATUS_FN = re.compile(r"\b(success|failure|always|cancelled)\s*\(")
# ci.yml writes a few fixed names under /tmp (shared with every other job on
# the machine): here they go to the scratch tmp/ instead.
TMP = re.compile(r"(?<![\w./$])/tmp(?=/|\s|$|\"|')")
ACTIONS_CACHE_TAR = "/usr/bin/tar"
MICROMAMBA_RELEASES = "https://github.com/mamba-org/micromamba-releases/releases"


def micromamba_url(w):
    """Where setup-micromamba gets micromamba for a step's `with:` (macOS arm64).
    ci.yml pins micromamba-version to its MICROMAMBA_VERSION, a release tag of
    mamba-org/micromamba-releases such as 2.10.0-0 (a bare 2.10.0 is build 0
    there too), so the preflight installs the same release. A tree from
    before the pin has none: its jobs got the latest release, and so does
    the preflight."""
    if w.get("micromamba-url"):
        return w["micromamba-url"]
    ver = w.get("micromamba-version") or "latest"
    if ver == "latest":
        return MICROMAMBA_RELEASES + "/latest/download/micromamba-osx-arm64"
    if not re.search(r"-\d+$", ver):
        ver += "-0"
    return MICROMAMBA_RELEASES + "/download/%s/micromamba-osx-arm64" % ver


class Driver:
    def __init__(self, plan, root):
        self.plan = plan
        self.root = root
        self.ws = os.path.join(root, "ws")
        self.home = os.path.join(root, "home")
        self.tmp = os.path.join(root, "tmp")
        self.logs = os.path.join(root, "logs")
        self.cache = plan["cache_dir"]
        self.runner_dir = plan["runner_dir"]
        for p in (self.home, self.tmp, self.logs, self.cache,
                  os.path.join(self.home, "Library", "Preferences"),
                  os.path.join(self.home, "Library", "Keychains")):
            os.makedirs(p, exist_ok=True)
        self.summary = open(os.path.join(root, "summary.tsv"), "a")
        self.n = 0
        self.failed = False
        self.notes = []
        self.job_steps = {}
        self.job = None
        self.leg = plan["matrix"]
        self.github = {
            "event_name": "workflow_dispatch", "ref": "refs/heads/studio-preflight", "ref_name": "studio-preflight",
            "token": "", "workspace": self.ws, "repository": "okohlbacher/FASTag", "sha": plan["sha"],
            "actor": "okohlbacher", "triggering_actor": "okohlbacher", "run_id": "0", "run_attempt": "1",
            "server_url": "https://github.com", "event": {},
        }
        self.inputs = dict(plan["inputs"])
        self.needs = {"version": {"result": "success", "outputs": {
            "version": plan["version"], "release": "", "publish": "false", "promote": "false",
            "code": "true", "macos_runner": "studio", "release_id": ""}}}
        self.runner = {"os": "macOS", "arch": "ARM64", "temp": self.tmp, "tool_cache": os.path.join(root, "tool"),
                       "environment": "self-hosted", "name": "mac-studio", "debug": ""}
        self.matrix = self.leg
        self.base_env = self.make_base_env()
        self.added_env = {}
        self.added_path = []
        self.cur_env = {}
        self.wfjob_env = {}
        self.secrets = {}
        self.ctx = Context(self)

    # -- environment ---------------------------------------------------
    def make_base_env(self):
        p = self.plan
        env = {
            "HOME": self.home, "USER": os.environ.get("USER", "oliver"), "LOGNAME": os.environ.get("USER", "oliver"),
            "SHELL": "/bin/bash", "TMPDIR": self.tmp + "/", "LANG": "en_US.UTF-8",
            "PATH": p["job_path"], "CI": "true", "GITHUB_ACTIONS": "true",
            "GITHUB_WORKSPACE": self.ws, "GITHUB_REPOSITORY": "okohlbacher/FASTag", "GITHUB_SHA": p["sha"],
            "GITHUB_REF": "refs/heads/studio-preflight", "GITHUB_REF_NAME": "studio-preflight",
            "GITHUB_EVENT_NAME": "workflow_dispatch", "GITHUB_RUN_ID": "0", "GITHUB_RUN_ATTEMPT": "1",
            "GITHUB_ACTOR": "okohlbacher", "GITHUB_SERVER_URL": "https://github.com",
            "RUNNER_OS": "macOS", "RUNNER_ARCH": "ARM64", "RUNNER_TEMP": self.tmp,
            "RUNNER_TOOL_CACHE": os.path.join(self.root, "tool"), "RUNNER_ENVIRONMENT": "self-hosted",
            "RUNNER_NAME": "mac-studio",
            # rustup's toolchains are the runner's (read only); cargo's registry is ours.
            "RUSTUP_HOME": os.path.join(self.runner_dir, "home", ".rustup"),
            "CARGO_HOME": os.path.join(self.home, ".cargo"),
            "STUDIO_PREFLIGHT": "1",
        }
        for k, v in p["runner_env"].items():
            # Never the runner's HOME, cargo, rustup or PATH: those stay the run's.
            if k in ("HOME", "PATH", "CARGO_HOME", "RUSTUP_HOME", "TMPDIR", "STUDIO_PYTHON",
                     "ACTIONS_RUNNER_HOOK_JOB_STARTED", "ACTIONS_RUNNER_HOOK_JOB_COMPLETED"):
                continue
            env[k] = v
        env["STUDIO_PYTHON"] = p["studio_python"]
        return env

    def steps_ctx(self):
        return self.job_steps.setdefault(self.job, {})

    def hash_files(self, patterns):
        files = []
        for pat in patterns:
            files += sorted(f for f in glob.glob(os.path.join(self.ws, pat), recursive=True) if os.path.isfile(f))
        if not files:
            return ""
        h = hashlib.sha256()
        for f in files:
            with open(f, "rb") as fh:
                h.update(hashlib.sha256(fh.read()).digest())
        return h.hexdigest()

    # -- bookkeeping ---------------------------------------------------
    def record(self, group, name, result, secs, note=""):
        self.summary.write("%s\t%s\t%s\t%.0f\t%s\n" % (group, name, result, secs, note.replace("\t", " ")))
        self.summary.flush()
        print("[%s] %-6s %6.0fs  %s%s" % (group, result, secs, name, ("  (" + note + ")") if note else ""), flush=True)
        if result == "FAIL":
            self.failed = True
            self.ctx.status = "failure"

    def log_path(self, name):
        self.n += 1
        slug = re.sub(r"[^A-Za-z0-9]+", "-", name).strip("-")[:60]
        return os.path.join(self.logs, "%02d-%s.log" % (self.n, slug))

    def run_cmd(self, cmd, log, env=None, cwd=None, shell=False, timeout=None):
        with open(log, "a") as fh:
            fh.write("$ %s\n" % (cmd if shell else " ".join(cmd)))
            fh.flush()
            try:
                return subprocess.call(cmd, stdout=fh, stderr=subprocess.STDOUT, env=env or self.env_for({}),
                                       cwd=cwd or self.ws, shell=shell, timeout=timeout)
            except subprocess.TimeoutExpired:
                fh.write("::error::the step's timeout-minutes (%d) passed\n" % (timeout // 60))
                return 124

    def env_for(self, step_env):
        # base < workflow and job env < GITHUB_ENV < step env (the runner's order).
        env = dict(self.base_env)
        env.update(self.wfjob_env)
        env.update(self.added_env)
        if self.added_path:
            env["PATH"] = ":".join(reversed(self.added_path)) + ":" + env["PATH"]
        env.update(step_env)
        return env

    # -- the files a step writes --------------------------------------
    @staticmethod
    def read_kv(path):
        out = {}
        if not os.path.exists(path):
            return out
        lines = open(path, errors="replace").read().split("\n")
        i = 0
        while i < len(lines):
            line = lines[i]
            m = re.match(r"^([^=<]+)<<(.+)$", line)
            if m:
                key, delim, val = m.group(1), m.group(2), []
                i += 1
                while i < len(lines) and lines[i] != delim:
                    val.append(lines[i])
                    i += 1
                out[key] = "\n".join(val)
            elif "=" in line:
                k, v = line.split("=", 1)
                out[k] = v
            i += 1
        return out

    # -- steps ---------------------------------------------------------
    def condition(self, step):
        cond = step.get("if")
        if cond is None or cond == "":
            return self.ctx.status == "success"
        if isinstance(cond, bool):
            return cond and self.ctx.status == "success"
        c = str(cond).strip()
        m = re.fullmatch(r"\$\{\{(.*)\}\}", c, re.S)
        if m:
            c = m.group(1)
        if not STATUS_FN.search(c):
            c = "success() && (%s)" % c
        return truthy(evaluate(c, self.ctx))

    def run_step(self, job, step, group, ov):
        self.job = job
        name = step.get("name") or step.get("uses") or "step"
        sid = step.get("id")
        t0 = time.time()
        try:
            self.wfjob_env, self.cur_env = {}, {}
            for k, v in self.plan["workflow_env"].items():
                self.wfjob_env[k] = self.cur_env[k] = as_str(interpolate(as_str(v), self.ctx))
            for k, v in (self.plan["jobs"][job].get("env") or {}).items():
                self.wfjob_env[k] = self.cur_env[k] = as_str(interpolate(as_str(v), self.ctx))
            self.cur_env.update(self.added_env)
            if not self.condition(step):
                self.record(group, name, "skip", 0)
                if sid:
                    self.steps_ctx()[sid] = {"outputs": {}, "outcome": "skipped", "conclusion": "skipped"}
                return
            senv = {k: as_str(interpolate(as_str(v), self.ctx)) for k, v in (step.get("env") or {}).items()}
            senv.update(ov.get("env", {}))
            self.cur_env.update(senv)
            env = self.env_for(senv)
            log = self.log_path(name)
            if self.plan.get("openms_source") and name in ("Restore OpenMS", "Fetch the prebuilt OpenMS (cache miss)"):
                rc, outputs, note = 0, {"cache-hit": "false", "got": "false"}, "SKIP: --openms-source"
            elif ov.get("trusted_cache") and self.trusted_cache(env):
                rc, outputs, note = 0, {"ok": "true"}, "the preflight's own saved OpenMS install (unpinned key: preflight only)"
            elif step.get("uses"):
                rc, outputs, note = self.uses(step, env, log)
            else:
                if "run" in ov:
                    step = dict(step, run=ov["run"], shell=ov.get("shell", step.get("shell")))
                for a, b in ov.get("sub", []):
                    if a not in step["run"]:
                        raise ExprError("override for %r: %r is no longer in the step" % (name, a))
                    step = dict(step, run=step["run"].replace(a, b))
                rc, outputs, note = self.shell_step(step, env, log)
                if ("run" in ov or "sub" in ov) and rc == 0 and not note:
                    note = "preflight variant of the step (plan.py OVERRIDES)"
        except ExprError as e:
            self.record(group, name, "FAIL", time.time() - t0, "unsupported expression: %s" % e)
            return
        res = "PASS" if rc == 0 else "FAIL"
        if rc == 0 and note.startswith("SKIP"):
            res = "skip"
        if rc != 0 and step.get("continue-on-error"):
            res = "warn"
        self.record(group, name, res, time.time() - t0, note if rc == 0 else (note or "exit %d, %s" % (rc, log)))
        if sid:
            oc = "success" if rc == 0 else "failure"
            self.steps_ctx()[sid] = {"outputs": outputs, "outcome": oc,
                                     "conclusion": "success" if res in ("PASS", "warn", "skip") else oc}
        if res == "warn":
            self.ctx.status = "success"

    def trusted_cache(self, env):
        """The restored install is the one this preflight saved (its recorded digest) and its key has no pin."""
        key = env.get("KEY", "")
        pins = open(os.path.join(self.ws, ".github", "env", "openms-prebuilt.sha256")).read().split("\n")
        if any(l.split()[1:2] == [key] for l in pins if l.strip() and not l.startswith("#")):
            return False
        side = self.cache_file(key) + ".digest"
        inst = os.path.join(self.ws, "openms-install")
        if not (os.path.exists(side) and os.path.isdir(inst)):
            return False
        det = os.path.join(self.ws, ".github", "scripts", "det-tar.py")
        dg = subprocess.run([sys.executable, det, "digest", inst], capture_output=True, text=True).stdout.strip()
        return bool(dg) and dg == open(side).read().strip()

    def shell_step(self, step, env, log):
        run = interpolate(step["run"], self.ctx)
        run = TMP.sub(self.tmp, run)
        shell = step.get("shell") or self.plan["jobs"][self.job].get("shell")
        files = {}
        for k in ("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE"):
            files[k] = os.path.join(self.tmp, "_runner_file_%s_%d" % (k.lower(), self.n))
            open(files[k], "w").close()
            env[k] = files[k]
        script = os.path.join(self.tmp, "step-%02d.sh" % self.n)
        with open(script, "w") as fh:
            fh.write(run)
        if not shell:
            cmd = ["bash", "-e", script]
        elif shell == "bash":
            cmd = ["bash", "--noprofile", "--norc", "-eo", "pipefail", script]
        elif "{0}" in shell:
            cmd = [w.replace("{0}", script) for w in shell.split()]
        else:
            return 1, {}, "unsupported shell %r" % shell
        wd = step.get("working-directory")
        cwd = os.path.join(self.ws, interpolate(wd, self.ctx)) if wd else self.ws
        tm = step.get("timeout-minutes")
        rc = self.run_cmd(cmd, log, env=env, cwd=cwd, timeout=int(float(tm) * 60) if tm else None)
        outputs = self.read_kv(files["GITHUB_OUTPUT"])
        self.added_env.update(self.read_kv(files["GITHUB_ENV"]))
        for line in open(files["GITHUB_PATH"]).read().splitlines():
            if line.strip():
                self.added_path.append(line.strip())
        with open(os.path.join(self.root, "step-summary.md"), "a") as fh:
            fh.write(open(files["GITHUB_STEP_SUMMARY"]).read())
        errs = [l.split("::", 2)[-1] for l in open(log, errors="replace").read().splitlines()
                if l.startswith("::error")]
        return rc, outputs, ("; ".join(errs)[:300] if rc and errs else "")

    # -- `uses:` steps -------------------------------------------------
    def uses(self, step, env, log):
        u = step["uses"].split("@")[0]
        w = {k: as_str(interpolate(as_str(v), self.ctx)) for k, v in (step.get("with") or {}).items()}
        if u == "actions/checkout":
            return 0, {}, "SKIP: the tree came from git archive"
        if u == "mamba-org/setup-micromamba":
            return self.micromamba(w, env, log)
        if u in ("actions/cache", "actions/cache/restore"):
            return self.cache_restore(w, env, log)
        if u == "actions/cache/save":
            return self.cache_save(w, env, log)
        if u == "actions/upload-artifact":
            return self.upload(w, log)
        if u == "actions/setup-node":
            return self.node(w, log)
        if u == "actions/setup-python":
            return 0, {}, "SKIP: not on a self-hosted runner"
        return 1, {}, "no emulation for %s" % u

    def micromamba(self, w, env, log):
        # The micromamba setup-micromamba installs; the job-started hook
        # removes the runner's copy every job.
        mb = os.path.join(self.home, "micromamba-bin", "micromamba")
        os.makedirs(os.path.dirname(mb), exist_ok=True)
        url = micromamba_url(w)
        if self.run_cmd(["curl", "-fsSL", "--retry", "3", "-o", mb, url], log, env=env):
            return 1, {}, "cannot download micromamba (%s)" % url
        os.chmod(mb, 0o755)
        prefix = os.path.join(self.home, "micromamba")
        env = dict(env, MAMBA_ROOT_PREFIX=prefix, CONDA_PKGS_DIRS=os.path.join(self.cache, "mamba-pkgs"))
        args = [mb, "create", "-y", "-r", prefix, "-n", "fastag", "-f", w["environment-file"]] + w.get("create-args", "").split()
        rc = self.run_cmd(args, log, env=env)
        if rc:
            return rc, {}, "micromamba create failed"
        with open(os.path.join(self.home, ".bash_profile"), "a") as fh:
            fh.write('\nexport MAMBA_EXE=%s\nexport MAMBA_ROOT_PREFIX=%s\n'
                     'eval "$("$MAMBA_EXE" shell hook --shell bash --root-prefix "$MAMBA_ROOT_PREFIX" 2>/dev/null)"\n'
                     'micromamba activate fastag\n' % (mb, prefix))
        return 0, {"environment-path": os.path.join(prefix, "envs", "fastag")}, ""

    def cache_file(self, key):
        return os.path.join(self.cache, "actions-cache", re.sub(r"[^A-Za-z0-9._-]", "_", key) + ".tzst")

    def cache_restore(self, w, env, log):
        paths = [p for p in w["path"].split("\n") if p.strip()]
        if paths != ["openms-install"]:
            # The cargo cache is not emulated: always a cold build here. CI on
            # the studio may restore what its cargo-warm saved (key without
            # ImageOS: "img"), so a broken cached dependency shows only there.
            return 0, {"cache-hit": "false"}, "SKIP: cache %s not emulated (cold build)" % w["key"][:40]
        d = os.path.join(self.cache, "actions-cache")
        for i, k in enumerate([w["key"]] + [x.strip() for x in w.get("restore-keys", "").split("\n") if x.strip()]):
            f = self.cache_file(k)
            if i > 0:
                # A restore key is a prefix: the newest saved key that starts with it.
                pre = os.path.basename(self.cache_file(k))[:-len(".tzst")]
                cand = sorted((os.path.join(d, n) for n in (os.listdir(d) if os.path.isdir(d) else [])
                               if n.startswith(pre) and n.endswith(".tzst")), key=os.path.getmtime)
                f = cand[-1] if cand else f
            if os.path.exists(f):
                # actions/cache's extraction on macOS (BSD tar, zstd): unzstd must be on PATH.
                rc = self.run_cmd([ACTIONS_CACHE_TAR, "-xf", f, "-P", "-C", self.ws, "--use-compress-program", "unzstd --long=30"],
                                  log, env=env)
                if rc:
                    return rc, {}, "restore with the job PATH failed (actions/cache needs unzstd)"
                return 0, {"cache-hit": "true" if k == w["key"] else "false", "cache-matched-key": k}, "restored %s" % k[:50]
        return 0, {"cache-hit": "false"}, "no preflight cache"

    def cache_save(self, w, env, log):
        paths = [p for p in w["path"].split("\n") if p.strip()]
        if paths != ["openms-install"]:
            return 0, {}, "SKIP: not emulated"
        f = self.cache_file(w["key"])
        os.makedirs(os.path.dirname(f), exist_ok=True)
        if os.path.exists(f):
            # As on GitHub: a key, once saved, is never replaced.
            return 0, {}, "SKIP: the preflight cache already has %s (keys are immutable)" % w["key"][:50]
        man = os.path.join(self.tmp, "manifest.txt")
        with open(man, "w") as fh:
            fh.write("openms-install\n")
        part = "%s.%d.part" % (f, os.getpid())
        # The exact command line actions/cache uses on macOS (BSD tar, zstd).
        rc = self.run_cmd([ACTIONS_CACHE_TAR, "--posix", "-cf", part, "--exclude", part, "-P", "-C", self.ws,
                           "--files-from", man, "--use-compress-program", "zstdmt --long=30"], log, env=env)
        if rc:
            return rc, {}, "save with the job PATH failed (actions/cache needs zstdmt)"
        # The round trip: extract it again as the restore does and compare trees.
        chk = os.path.join(self.tmp, "cache-roundtrip")
        shutil.rmtree(chk, ignore_errors=True)
        os.makedirs(chk)
        rc = self.run_cmd([ACTIONS_CACHE_TAR, "-xf", part, "-P", "-C", chk, "--use-compress-program", "unzstd --long=30"],
                          log, env=env)
        if rc:
            return rc, {}, "restore of the saved archive failed (actions/cache needs unzstd)"
        det = os.path.join(self.ws, ".github", "scripts", "det-tar.py")
        a = subprocess.run([sys.executable, det, "digest", os.path.join(self.ws, "openms-install")],
                           capture_output=True, text=True).stdout.strip()
        b = subprocess.run([sys.executable, det, "digest", os.path.join(chk, "openms-install")],
                           capture_output=True, text=True).stdout.strip()
        shutil.rmtree(chk, ignore_errors=True)
        if not a or a != b:
            return 1, {}, "the cache round trip changed the tree (%s vs %s)" % (a[:12], b[:12])
        os.replace(part, f)
        with open(f + ".digest", "w") as fh:
            fh.write(a + "\n")
        mb = os.path.getsize(f) / 1e6
        return 0, {}, "tar+zstdmt round trip ok, %.0f MB, tree %s" % (mb, a[:12])

    def upload(self, w, log):
        paths = [p for p in w.get("path", "").split("\n") if p.strip()]
        found = []
        for p in paths:
            if p.startswith("!"):
                continue
            pat = os.path.expanduser(p)
            for g in glob.glob(pat if os.path.isabs(pat) else os.path.join(self.ws, pat), recursive=True):
                if os.path.isfile(g) or any(fs for _, _, fs in os.walk(g)):
                    found.append(g)
        if not found and w.get("if-no-files-found", "warn") == "error":
            return 1, {}, "artifact %s: no files at %s" % (w.get("name"), ", ".join(paths))
        return 0, {}, "SKIP: artifact %s (%d path(s) present)" % (w.get("name"), len(found))

    def node(self, w, log):
        want = w.get("node-version", "")
        base = os.path.join(self.runner_dir, "_work", "_tool", "node")
        vers = sorted((v for v in os.listdir(base) if v.split(".")[0] == want.split(".")[0]),
                      key=lambda v: [int(x) for x in re.findall(r"\d+", v)]) if os.path.isdir(base) else []
        if not vers:
            return 0, {}, "SKIP: no node %s in the runner's tool cache; using PATH's" % want
        self.added_path.append(os.path.join(base, vers[-1], "arm64", "bin"))
        return 0, {}, "node %s from the runner's tool cache" % vers[-1]


# ------------------------------------------------------------ main


def throwaway_identity(drv):
    """A self-signed code-signing certificate as the job's 'secrets'. Its
    password goes to openssl through the environment, never a command line
    (any process of the account can read those); the key files are removed
    whatever happens."""
    d = os.path.join(drv.tmp, "throwaway")
    os.makedirs(d, mode=0o700, exist_ok=True)
    name = "FASTag preflight throwaway %s" % drv.plan["stamp"]
    pw = pysecrets.token_hex(16)
    env = dict(os.environ, PF_P12_PASS=pw)
    old = os.umask(0o077)
    try:
        cnf = os.path.join(d, "cs.cnf")
        with open(cnf, "w") as fh:
            fh.write("[req]\ndistinguished_name=dn\nx509_extensions=ext\nprompt=no\n[dn]\nCN=%s\n"
                     "[ext]\nbasicConstraints=critical,CA:false\nkeyUsage=critical,digitalSignature\n"
                     "extendedKeyUsage=critical,codeSigning\n" % name)
        subprocess.check_call(["/usr/bin/openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout",
                               os.path.join(d, "k.pem"), "-out", os.path.join(d, "c.pem"), "-days", "2", "-config", cnf],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.check_call(["/usr/bin/openssl", "pkcs12", "-export", "-inkey", os.path.join(d, "k.pem"), "-in",
                               os.path.join(d, "c.pem"), "-out", os.path.join(d, "c.p12"), "-passout", "env:PF_P12_PASS"],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
        b64 = base64.b64encode(open(os.path.join(d, "c.p12"), "rb").read()).decode()
    finally:
        os.umask(old)
        shutil.rmtree(d, ignore_errors=True)
    return {"MACOS_CERTIFICATE_BASE64": b64, "MACOS_CERTIFICATE_PASSWORD": pw, "MACOS_SIGNING_IDENTITY": name,
            "MACOS_APPLE_ID": "", "MACOS_TEAM_ID": "", "MACOS_NOTARY_PASSWORD": ""}


def account_keychains():
    """The account's own keychain search list (its real HOME), to prove it is never touched."""
    env = dict(os.environ, HOME=os.path.expanduser("~" + os.environ.get("USER", "oliver")))
    r = subprocess.run(["security", "list-keychains", "-d", "user"], capture_output=True, text=True, env=env)
    d = subprocess.run(["security", "default-keychain", "-d", "user"], capture_output=True, text=True, env=env)
    return r.stdout.strip() + " | default " + d.stdout.strip()


def main():
    root = os.path.dirname(os.path.abspath(sys.argv[1]))
    plan = json.load(open(sys.argv[1]))
    drv = Driver(plan, root)
    t_all = time.time()
    # The hook's clean slate: .bash_profile with STUDIO_PYTHON first (path_helper).
    with open(os.path.join(drv.home, ".bash_profile"), "w") as fh:
        fh.write('PATH="%s:$PATH"; export PATH\n' % os.path.dirname(plan["studio_python"]))
    # A shim for the Apple-online parts (notarization, stapling) that need secrets.
    shim = os.path.join(root, "shims")
    os.makedirs(shim, exist_ok=True)
    with open(os.path.join(shim, "xcrun"), "w") as fh:
        fh.write('#!/bin/bash\n# studio-preflight: notarization and stapling need Apple and the real secrets.\n'
                 'case "$1" in\n'
                 '  notarytool) echo \'{"id":"00000000-0000-0000-0000-000000000000","status":"Accepted",'
                 '"message":"studio-preflight: notarytool skipped (needs Apple)"}\'; exit 0 ;;\n'
                 '  stapler) echo "studio-preflight: xcrun stapler skipped (needs Apple)"; exit 0 ;;\n'
                 'esac\nexec /usr/bin/xcrun "$@"\n')
    os.chmod(os.path.join(shim, "xcrun"), 0o755)
    drv.base_env["PATH"] = shim + ":" + drv.base_env["PATH"]
    before = account_keychains()
    drv.secrets = throwaway_identity(drv)

    # Checks of the runner itself (tools/studio-preflight.sh collected them).
    for name, ok, note in plan["config_checks"]:
        drv.record("runner config", name, "PASS" if ok == "PASS" else ok, 0, note)
    drv.ctx.status = "success"  # a config finding does not stop the replay

    overrides = plan.get("overrides", {})
    for job, idx, group in plan["sequence"]:
        # As on the runner, a failure skips the later steps (except always()
        # and failure() ones); --keep-going runs them anyway, to find more.
        if plan.get("keep_going"):
            drv.ctx.status = "success"
        step = plan["jobs"][job]["steps"][idx]
        drv.run_step(job, step, group, overrides.get(step.get("name") or "", {}))

    after = account_keychains()
    drv.record("signing", "the account's keychain search list and default keychain unchanged",
               "PASS" if before == after else "FAIL", 0, "" if before == after else "before %s, after %s" % (before, after))
    leftover = glob.glob(os.path.join(drv.tmp, "*.keychain-db"))
    drv.record("signing", "no job keychain left behind", "FAIL" if leftover else "PASS", 0, " ".join(leftover))
    for kc in leftover:
        subprocess.call(["security", "delete-keychain", kc], env=dict(os.environ, HOME=drv.home))
    res = "FAIL" if drv.failed else "PASS"
    drv.summary.write("TOTAL\t\t%s\t%.0f\t\n" % (res, time.time() - t_all))
    drv.summary.close()
    with open(os.path.join(root, "result"), "w") as fh:
        fh.write(res + "\n")
    print("RESULT %s in %.1f min" % (res, (time.time() - t_all) / 60))
    return 0 if res == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
