#!/usr/bin/env python3
"""Spec-driven CLI test runner (doc/TEST-SPEC.md 6.1).

Reads test/spec/matrix.yaml (or the generated matrix.json when PyYAML is
missing), expands its generators (pairwise and full products of option
levels), runs FASTag on the fixtures and checks every case's exit code,
stdout and stderr, the contract of each output file, the invariants between
outputs, and byte equality with other cases where the spec asks for it.

  specrun.py --fastag build/FASTag [--tier fast|full] [--only REGEX]
             [--platform linux-x64] [--json results.json] [--junit junit.xml]
             [--replay-out DIR] [--cache DIR] [--work DIR] [--list]
  specrun.py --export-json          # write matrix.json from matrix.yaml
  specrun.py --check-json           # matrix.json is current (exit 1 if not)

Exit: 0 all run cases passed, 1 a case failed, 77 nothing could run (ctest
SKIP), 2 usage or spec error. Standard library only (PyYAML optional).
"""

from __future__ import annotations

import argparse
import copy
import gzip
import hashlib
import itertools
import json
import os
import platform as _platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import urllib.request
import xml.sax.saxutils as su
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import contracts as C  # noqa: E402

MATRIX_YAML = os.path.join(HERE, "matrix.yaml")
MATRIX_JSON = os.path.join(HERE, "matrix.json")


# ---------------------------------------------------------------- matrix

def load_matrix(prefer_yaml: bool = True) -> dict:
    if prefer_yaml:
        try:
            import yaml  # type: ignore

            with open(MATRIX_YAML, encoding="utf-8") as f:
                return yaml.safe_load(f)
        except ImportError:
            pass
    with open(MATRIX_JSON, encoding="utf-8") as f:
        return json.load(f)


def export_json() -> str:
    import yaml  # type: ignore

    with open(MATRIX_YAML, encoding="utf-8") as f:
        m = yaml.safe_load(f)
    return json.dumps(m, indent=1, sort_keys=False, ensure_ascii=True) + "\n"


def merge(a: dict, b: dict) -> dict:
    """b over a: lists concatenate, dicts merge, scalars replace."""
    out = copy.deepcopy(a)
    for k, v in (b or {}).items():
        if k in out and isinstance(out[k], list) and isinstance(v, list):
            out[k] = out[k] + copy.deepcopy(v)
        elif k in out and isinstance(out[k], dict) and isinstance(v, dict):
            out[k] = merge(out[k], v)
        else:
            out[k] = copy.deepcopy(v)
    return out


def pairwise(factors: list[tuple[str, list[str]]], forbid: list[list[str]] | None = None) -> list[dict[str, str]]:
    """A greedy all-pairs set (IPOG-like): every pair of levels of every two
    factors appears in at least one row, except the pairs in @p forbid
    ([["factor=level", "factor=level"], ...]), which no row holds.
    Deterministic."""
    names = [f for f, _ in factors]
    levels = {f: ls for f, ls in factors}
    if len(names) < 2:
        return [{names[0]: l} for l in levels[names[0]]] if names else [{}]
    bad = {frozenset(x) for x in (forbid or [])}

    def ok(row: dict[str, str], f: str, lvl: str) -> bool:
        return all(frozenset((f"{f}={lvl}", f"{g}={v}")) not in bad for g, v in row.items())

    uncovered = set()
    for i, j in itertools.combinations(range(len(names)), 2):
        for a in levels[names[i]]:
            for b in levels[names[j]]:
                if frozenset((f"{names[i]}={a}", f"{names[j]}={b}")) not in bad:
                    uncovered.add((i, a, j, b))
    rows: list[dict[str, str]] = []
    while uncovered:
        best, best_n = None, -1
        # Seed with the first uncovered pair, then fill the other factors greedily.
        i, a, j, b = sorted(uncovered)[0]
        row = {names[i]: a, names[j]: b}
        for k, f in enumerate(names):
            if f in row:
                continue
            best, best_n = None, -1
            for lvl in levels[f]:
                if not ok(row, f, lvl):
                    continue
                n = 0
                for g, v in row.items():
                    gi = names.index(g)
                    key = (gi, v, k, lvl) if gi < k else (k, lvl, gi, v)
                    n += key in uncovered
                if n > best_n:
                    best, best_n = lvl, n
            if best is None:
                raise SystemExit(f"pairwise: no level of {f} fits {row} under the exclusions")
            row[f] = best
        for x, y in itertools.combinations(range(len(names)), 2):
            uncovered.discard((x, row[names[x]], y, row[names[y]]))
        rows.append(row)
    return rows


def subst_row(v, row: dict):
    """{row.<factor>} in any string of a generated case: that factor's level."""
    if isinstance(v, str):
        return re.sub(r"\{row\.(\w+)\}", lambda m: row[m.group(1)], v)
    if isinstance(v, list):
        return [subst_row(x, row) for x in v]
    if isinstance(v, dict):
        return {k: subst_row(x, row) for k, x in v.items()}
    return v


def expand(matrix: dict) -> list[dict]:
    """The cases of the matrix with its generators expanded."""
    defaults = matrix.get("defaults", {})
    # bare: the case's own arguments only (a mode such as -version refuses others).
    cases = [merge({k: v for k, v in defaults.items() if not (c.get("bare") and k == "args")}, c) for c in matrix.get("cases", [])]
    # A generator whose template is bare starts from the defaults without their args.
    bare_defaults = {k: v for k, v in defaults.items() if k != "args"}
    for g in matrix.get("generators", []):
        factors = [(f, list(lv.keys())) for f, lv in g["factors"].items()]
        if g["mode"] == "pairwise":
            rows = pairwise(factors, g.get("forbid"))
        elif g["mode"] == "product":
            rows = [dict(zip([f for f, _ in factors], combo)) for combo in itertools.product(*[ls for _, ls in factors])]
        else:
            raise SystemExit(f"generator {g['id']}: mode {g['mode']}")
        for row in rows:
            c = merge(bare_defaults if g.get("template", {}).get("bare") else defaults, g.get("template", {}))
            for f, lvl in row.items():
                c = merge(c, g["factors"][f][lvl] or {})
            c = subst_row(c, row)
            c["id"] = g["id"] + "." + ".".join(row[f] for f, _ in factors)
            c["covers"] = list(dict.fromkeys(g.get("covers", []) + c.get("covers", [])))
            c["tier"] = c.get("tier", g.get("tier", "full"))
            c["generator"] = g["id"]
            if any(re.search(x, c["id"]) for x in g.get("exclude", [])):
                continue
            cases.append(c)
    ids = [c["id"] for c in cases]
    dup = {i for i in ids if ids.count(i) > 1}
    if dup:
        raise SystemExit(f"duplicate case ids: {sorted(dup)}")
    return cases


# ---------------------------------------------------------------- fixtures

def sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


class FixtureError(Exception):
    """A fixture that is wrong (missing in the repository, a checksum that
    does not match): the case fails. Only an unreachable download in
    --offline mode makes it skip."""


class Fixtures:
    def __init__(self, spec: dict, cache: str, offline: bool):
        self.spec = spec
        self.cache = cache
        self.offline = offline
        self.done: dict[str, str] = {}
        self.missing: dict[str, str] = {}

    def get(self, fid: str) -> str | None:
        if fid in self.done:
            return self.done[fid]
        if fid in self.missing:
            return None
        f = self.spec.get(fid)
        if f is None:
            raise FixtureError(f"unknown fixture {fid}")
        try:
            path = self._make(fid, f)
        except FixtureError:
            raise
        except OSError as e:
            # A cache that cannot be written is a broken setup, not an absent download.
            raise FixtureError(f"fixture {fid}: {e}")
        except Exception as e:  # noqa: BLE001
            self.missing[fid] = str(e)
            return None
        self.done[fid] = path
        return path

    def _make(self, fid: str, f: dict) -> str:
        if "path" in f:
            p = os.path.join(REPO, f["path"])
            if not os.path.exists(p):
                raise FixtureError(f"fixture {fid}: {f['path']} is not in the repository")
            return p
        os.makedirs(self.cache, exist_ok=True)
        name = f.get("name") or fid
        out = os.path.join(self.cache, name)
        if "url" in f:
            if os.path.exists(out) and sha256(out) != f["sha256"] and self.offline:
                raise FixtureError(f"fixture {fid}: the cached {out} has sha256 {sha256(out)}, not the pinned {f['sha256']}")
            if not (os.path.exists(out) and sha256(out) == f["sha256"]):
                if self.offline:
                    raise RuntimeError("offline: not downloaded")
                tmp = out + ".part"
                last = None
                for attempt in range(3):
                    try:
                        req = urllib.request.Request(f["url"], headers={"User-Agent": "fastag-spec-tests"})
                        with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as w:
                            shutil.copyfileobj(r, w)
                        break
                    except Exception as e:  # noqa: BLE001
                        last = e
                        time.sleep(5 * (attempt + 1))
                else:
                    raise FixtureError(f"fixture {fid}: download failed 3 times: {last}")
                got = sha256(tmp)
                if got != f["sha256"]:
                    os.remove(tmp)
                    raise FixtureError(f"fixture {fid}: sha256 {got} != pinned {f['sha256']}")
                os.replace(tmp, out)
            return out
        d = f["derive"]
        if d == "empty":
            open(out, "wb").close()
            return out
        src = self.get(f["from"])
        if src is None:
            raise RuntimeError(f"needs {f['from']}: {self.missing.get(f['from'])}")
        if os.path.exists(out) and d != "zip":
            return out
        if d == "gzip":
            with open(src, "rb") as r, open(out, "wb") as raw, gzip.GzipFile(fileobj=raw, mode="wb", mtime=0) as w:
                shutil.copyfileobj(r, w)
        elif d == "copy":
            # A copy under another name (spaces, non-ASCII, another extension).
            if os.path.isdir(src):
                shutil.copytree(src, out, dirs_exist_ok=True)
            else:
                shutil.copyfile(src, out)
        elif d == "zip":
            if not os.path.exists(out):
                base = os.path.basename(src.rstrip("/\\"))
                with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
                    for root, _, files in os.walk(src):
                        for fn in files:
                            full = os.path.join(root, fn)
                            z.write(full, os.path.join(base, os.path.relpath(full, src)))
        elif d == "truncate":
            with open(src, "rb") as r, open(out, "wb") as w:
                w.write(r.read(int(f.get("bytes", 4096))))
        elif d == "reverse-fasta":
            # Every sequence reversed, accessions prefixed: a FASTA that shares
            # no k-mer neighbourhood with the source (an entrapment database).
            with open(src, encoding="utf-8") as r, open(out, "w", encoding="utf-8", newline="\n") as w:
                head, seq = None, []
                for line in list(r) + [">"]:
                    if line.startswith(">"):
                        if head is not None:
                            w.write(">REV_" + head[1:].lstrip() + "".join(seq)[::-1] + "\n")
                        head, seq = line.rstrip("\n") + "\n", []
                    else:
                        seq.append(line.strip())
        else:
            raise RuntimeError(f"derive {d}")
        return out


# ---------------------------------------------------------------- running

def this_platform() -> str:
    s = sys.platform
    m = _platform.machine().lower()
    arch = "arm64" if m in ("arm64", "aarch64") else "x64"
    if s.startswith("linux"):
        return f"linux-{arch}"
    if s == "darwin":
        return f"macos-{arch}"
    if s.startswith("win"):
        return f"windows-{arch}"
    return f"{s}-{arch}"


class Runner:
    def __init__(self, a: argparse.Namespace, matrix: dict):
        self.a = a
        self.matrix = matrix
        self.fix = Fixtures(matrix.get("fixtures", {}), a.cache, a.offline)
        self.work = a.work or tempfile.mkdtemp(prefix="fastag-spec-")
        self.results: dict[str, dict] = {}
        self.case_by_id: dict[str, dict] = {}
        self.env = dict(os.environ)
        self.env.update({"LC_ALL": "C", "LANG": "C"})
        for kv in a.env or []:
            k, v = kv.split("=", 1)
            self.env[k] = v
        self.version = self._version()
        self.caps = set(a.capability or [])
        # Atomic outputs (#168, CLI-X-21..23): found by trying, unless the
        # runner was told the build has them (then a missing one fails).
        if "atomic" not in self.caps and self._writes_atomically():
            self.caps.add("atomic")
        self.manifest = [p["name"] for p in json.load(open(os.path.join(REPO, "gui", "src", "params.generated.json")))["params"]]

    def _writes_atomically(self) -> bool:
        """The CLI stages its outputs and renames them on success (#168): a
        -write_ini whose rename the test hook refuses leaves no file and
        fails (a CLI that writes in place writes it and exits 0)."""
        d = tempfile.mkdtemp(prefix="fastag-spec-atomic-")
        try:
            env = dict(self.env, FASTAG_TEST_HOOKS="1", FASTAG_TEST_FAIL_RENAME="probe.ini")
            r = subprocess.run([self.a.fastag, "-write_ini", "probe.ini"], cwd=d, capture_output=True, timeout=120, env=env, stdin=subprocess.DEVNULL)
            # The injected failure itself, not any failure (a broken wrapper).
            said = b"FASTAG_TEST_FAIL_RENAME" in (r.stdout + r.stderr)
            return r.returncode != 0 and said and not os.path.exists(os.path.join(d, "probe.ini"))
        except Exception:  # noqa: BLE001
            return False
        finally:
            shutil.rmtree(d, ignore_errors=True)

    def _version(self) -> str | None:
        try:
            r = subprocess.run([self.a.fastag, "-version"], capture_output=True, text=True, timeout=60, env=self.env, stdin=subprocess.DEVNULL)
        except Exception:  # noqa: BLE001
            return None
        m = re.search(r"FASTag (\d+\.\d+\.\d+)", r.stdout + r.stderr)
        return m.group(1) if m else None

    def subst(self, s: str, cdir: str) -> str:
        def rep(m: re.Match) -> str:
            kind, val = m.group(1), m.group(2)
            if kind == "fixture":
                try:
                    p = self.fix.get(val)
                except FixtureError as e:
                    raise CaseError(str(e))
                if p is None:
                    raise Skip(f"fixture {val}: {self.fix.missing.get(val)}")
                return p
            if kind == "case":
                cid, rel = val.split("/", 1)
                r = self.run_case(self.case_by_id[cid])
                if r["status"] != "pass":
                    raise Skip(f"needs case {cid} ({r['status']})")
                return os.path.join(r["dir"], rel)
            if kind == "dir":
                return cdir
            raise SystemExit(f"bad placeholder {m.group(0)}")

        return re.sub(r"\{(fixture|case|dir):?([^}]*)\}", rep, s)

    def run_case(self, c: dict) -> dict:
        if c["id"] in self.results:
            return self.results[c["id"]]
        self.results[c["id"]] = {"id": c["id"], "status": "running"}
        t0 = time.time()
        cdir = os.path.join(self.work, re.sub(r"[^A-Za-z0-9._-]", "_", c["id"]))
        res = {"id": c["id"], "covers": c.get("covers", []), "dir": cdir, "tier": c.get("tier", "full")}
        if os.path.exists(cdir):
            shutil.rmtree(cdir)
        os.makedirs(cdir)
        try:
            try:
                errs, argv = self._run(c, cdir)
            except (CaseError, FixtureError) as e:
                errs, argv = [str(e)], []
            except Skip:
                raise
            except Exception as e:  # noqa: BLE001  a broken output must fail its case, not the run
                errs, argv = [f"harness error: {type(e).__name__}: {e}"], []
            res["argv"] = argv
            res["status"] = "fail" if errs else "pass"
            res["errors"] = errs
            b = os.path.join(cdir, "_branch.txt")
            if os.path.exists(b):
                res["branch"] = open(b).read()
            # A known defect (output/test-spec/DEFECTS.md): its failure is
            # expected and reported as xfail; a pass (xpass) says the defect
            # may be fixed and the marker should go.
            if c.get("xfail"):
                xf = c["xfail"] if isinstance(c["xfail"], dict) else {"id": c["xfail"]}
                if not xf.get("match"):
                    raise SystemExit(f"case {c['id']}: xfail needs a match (the error the defect gives)")
                res["xfail"] = xf["id"]
                # Only the failure the defect describes is expected; any other is a failure.
                if not errs:
                    res["status"] = "xpass"
                elif all(re.search(xf.get("match", ""), e) for e in errs):
                    res["status"] = "xfail"
                else:
                    res["status"] = "fail"
        except Skip as s:
            res["status"] = "skip"
            res["reason"] = str(s)
        res["seconds"] = round(time.time() - t0, 3)
        self.results[c["id"]] = res
        return res

    def _run(self, c: dict, cdir: str) -> tuple[list[str], list[str]]:
        plats = c.get("platforms") or ["all"]
        if "all" not in plats and self.a.platform not in plats:
            raise Skip(f"not on {self.a.platform}")
        for cap in c.get("requires", []):
            if cap not in self.caps:
                raise Skip(f"this CLI has no {cap} outputs (a build before #168; --capability {cap} makes it a failure)")
        argv = [self.a.fastag]
        input_path = None
        if c.get("in"):
            spec_in = c["in"]
            input_path = self.subst("{fixture:" + spec_in + "}" if spec_in in self.matrix.get("fixtures", {}) else spec_in, cdir)
            argv += ["-in", input_path]
        out = c.get("out", "run.tags.tsv")
        if out and c.get("in"):
            argv += ["-out", out]
        if c.get("ini"):
            ini = c["ini"]
            text = open(self.subst(ini["from"], cdir), encoding="utf-8").read()
            for k, v in ini.get("set", {}).items():
                if isinstance(v, list):
                    # a list option (an ITEMLIST): its items replaced by these
                    vs = [su.escape(self.subst(str(x), cdir), {chr(34): "&quot;"}) for x in v]
                    pat = re.compile(r'(<ITEMLIST name="' + re.escape(k) + r'"[^>]*>).*?(</ITEMLIST>)', re.S)
                    if not pat.search(text):
                        raise CaseError(f"ini: no ITEMLIST {k} in {ini['from']}")
                    items = "".join(f'\n<LISTITEM value="{x}"/>' for x in vs)
                    text = pat.sub(lambda m: m.group(1) + items + "\n" + m.group(2), text, count=1)
                    continue
                v = self.subst(str(v), cdir)
                pat = re.compile(r'(<ITEM name="' + re.escape(k) + r'" value=")[^"]*(")')
                if not pat.search(text):
                    raise CaseError(f"ini: no ITEM {k} in {ini['from']}")
                text = pat.sub(lambda m: m.group(1) + su.escape(v, {chr(34): "&quot;"}) + m.group(2), text, count=1)
            with open(os.path.join(cdir, ini["to"]), "w", encoding="utf-8") as f:
                f.write(text)
        argv += [self.subst(str(x), cdir) for x in c.get("args", [])]
        timeout = c.get("timeout", 600)
        stdin = subprocess.DEVNULL
        # Earlier outputs (CLI-X-21): files the case folder holds before the run.
        for rel, text in (c.get("seed") or {}).items():
            with open(os.path.join(cdir, rel), "w", encoding="utf-8", newline="") as f:
                f.write(text)
        env = dict(self.env, **{k: str(v) for k, v in (c.get("env") or {}).items()}) if c.get("env") else self.env
        try:
            if c.get("kill"):
                r = self._run_killed(c["kill"], argv, cdir, env, timeout)
            else:
                r = subprocess.run(argv, cwd=cdir, capture_output=True, text=True, timeout=timeout, env=env, stdin=stdin, encoding="utf-8", errors="replace")
        except subprocess.TimeoutExpired:
            return [f"timed out after {timeout} s"], argv
        with open(os.path.join(cdir, "_stdout.txt"), "w", encoding="utf-8") as f:
            f.write(r.stdout)
        with open(os.path.join(cdir, "_stderr.txt"), "w", encoding="utf-8") as f:
            f.write(r.stderr)
        with open(os.path.join(cdir, "_argv.json"), "w", encoding="utf-8") as f:
            json.dump(argv, f)
        exp = c.get("expect", {})
        for s in exp.get("skip_if", []):
            if re.search(s["stderr"], r.stderr + r.stdout, re.M):
                # Not a skip when the runner was told the build has it (--capability taxonomy).
                if s.get("capability") in self.caps:
                    return [f"{s['reason']}, but this build must have {s['capability']}"], argv
                raise Skip(s["reason"])
        ctx = C.Ctx(c, argv, r.stdout, r.stderr, cdir, self.version, input_path)
        alts = exp.get("alternatives")
        if alts:
            notes = []
            for alt in alts:
                if alt.get("unless_capability") in self.caps:
                    notes.append(f"[{alt.get('label', '?')}] not acceptable: this build has {alt['unless_capability']}")
                    continue
                e = self._expect(alt, r, ctx, c)
                if not e:
                    if alt.get("label"):
                        with open(os.path.join(cdir, "_branch.txt"), "w") as f:
                            f.write(alt["label"])
                    return [], argv
                notes.append(f"[{alt.get('label', '?')}] " + "; ".join(e[:3]))
            return ["no alternative held: " + " | ".join(notes)], argv
        return self._expect(exp, r, ctx, c), argv

    def _run_killed(self, kill: dict, argv: list[str], cdir: str, env: dict, timeout: float) -> subprocess.CompletedProcess:
        """Start the CLI, wait until its output matches kill.when (a regex;
        e.g. the hold-before-commit test hook's line), then send kill.signal
        (TERM or KILL) and wait for it to end (CLI-X-21, CLI-X-22)."""
        out_p, err_p = os.path.join(cdir, "_stdout.txt"), os.path.join(cdir, "_stderr.txt")
        with open(out_p, "w", encoding="utf-8") as fo, open(err_p, "w", encoding="utf-8") as fe:
            # A group of its own: the signal reaches a CLI behind a wrapper
            # that does not exec it, as the GUI's Cancel signals the group.
            proc = subprocess.Popen(argv, cwd=cdir, stdout=fo, stderr=fe, env=env, stdin=subprocess.DEVNULL, start_new_session=True)
            group = lambda sig: os.killpg(proc.pid, sig)  # noqa: E731
            t0, seen = time.time(), False
            while proc.poll() is None and time.time() - t0 < timeout:
                text = open(out_p, encoding="utf-8", errors="replace").read() + open(err_p, encoding="utf-8", errors="replace").read()
                if re.search(kill["when"], text, re.M):
                    seen = True
                    break
                time.sleep(0.05)
            if proc.poll() is None:
                group(getattr(signal, "SIG" + kill.get("signal", "TERM")) if seen else signal.SIGKILL)
            try:
                proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                group(signal.SIGKILL)
                proc.wait()
            # Nothing of the run may outlive it (it could still commit).
            try:
                group(signal.SIGKILL)
            except ProcessLookupError:
                pass
        stdout = open(out_p, encoding="utf-8", errors="replace").read()
        stderr = open(err_p, encoding="utf-8", errors="replace").read()
        if not seen:
            stderr += f"\nspecrun: the run never printed /{kill['when']}/ (ended or timed out first)\n"
        return subprocess.CompletedProcess(argv, proc.returncode if seen else 999, stdout, stderr)

    def _expect(self, exp: dict, r: subprocess.CompletedProcess, ctx: C.Ctx, c: dict) -> list[str]:
        errs: list[str] = []
        want = exp.get("exit", 0)
        if r.returncode != want:
            tail = (r.stderr.strip().splitlines() or [""])[-1][:200]
            errs.append(f"exit {r.returncode}, expected {want} (stderr: {tail})")
            return errs
        for rx in exp.get("stdout", []):
            if not re.search(rx, r.stdout, re.M):
                errs.append(f"stdout lacks /{rx}/")
        for rx in exp.get("stderr", []):
            if not re.search(rx, r.stderr, re.M):
                errs.append(f"stderr lacks /{rx}/")
        for rx in exp.get("not_stderr", []):
            m = re.search(rx, r.stderr, re.M)
            if m:
                errs.append(f"stderr has /{rx}/: {m.group(0)[:120]}")
        for rel in exp.get("absent", []):
            if os.path.exists(ctx.path(rel)):
                errs.append(f"{rel} exists but must not")
        outputs = merge(c.get("outputs", {}), exp.get("outputs", {}))
        for rel, spec in outputs.items():
            p = ctx.path(rel)
            if not os.path.exists(p):
                errs.append(f"output {rel} missing")
                continue
            spec = dict(spec or {})
            kind = spec.pop("contract", "nonempty")
            spec.pop("param", None)
            if kind == "table":
                spec = merge(C.TABLES[spec["table"]], spec)
                spec["name"] = spec["table"]
            if kind == "ini":
                spec["_manifest"] = self.manifest
            errs += [f"{rel}: {e}" for e in C.CONTRACTS[kind](p, ctx, spec)]
        for inv in c.get("invariants", []) + exp.get("invariants", []):
            inv = dict(inv)
            name = inv.pop("check")
            if name == "manifest_matches_cli":
                inv["_manifest"] = self.manifest
            try:
                errs += [f"{name}: {e}" for e in C.INVARIANTS[name](ctx, inv)]
            except FileNotFoundError as e:
                errs.append(f"{name}: {e}")
        same = c.get("same_as")
        if same:
            other = self.run_case(self.case_by_id[same["case"]])
            if other["status"] != "pass":
                errs.append(f"same_as {same['case']}: that case is {other['status']}")
            else:
                files = same["files"]
                if files == "*":
                    names = sorted(f for f in os.listdir(other["dir"]) if not f.startswith("_"))
                    files = {n: n for n in names}
                    if not names:
                        errs.append(f"same_as {same['case']}: that case wrote no files")
                    # Both ways: a file only this run wrote differs too.
                    extra = sorted(f for f in os.listdir(ctx.workdir) if not f.startswith("_") and f not in names)
                    if extra:
                        errs.append(f"same_as {same['case']}: this run also wrote {extra}, that one did not")
                for mine, theirs in files.items():
                    if not os.path.exists(ctx.path(mine)):
                        errs.append(f"same_as: {mine} missing here, {same['case']} wrote it")
                        continue
                    errs += C.compare(ctx.path(mine), os.path.join(other["dir"], theirs), drop_first_column=same.get("drop_first_column", False))
        return errs

    def replay(self, c: dict, res: dict, root: str) -> None:
        """Copy a passed case's outputs for the GUI replay (gui/e2e-real/replay.spec.ts)."""
        wf = c.get("replay")
        if not wf or res["status"] != "pass":
            return
        dest = os.path.join(root, c["id"])
        if os.path.exists(dest):
            shutil.rmtree(dest)
        shutil.copytree(res["dir"], dest)
        outputs = {}
        for rel, spec in c.get("outputs", {}).items():
            if spec and spec.get("param"):
                outputs[spec["param"]] = rel
        man = {
            "case": c["id"],
            "workflow": wf,
            "input": os.path.basename(res["argv"][res["argv"].index("-in") + 1]) if "-in" in res["argv"] else None,
            "argv": res["argv"][1:],
            "outputs": outputs,
            "version": self.version,
            "platform": self.a.platform,
            "covers": c.get("covers", []),
            "gui_ref": c.get("gui_ref"),
        }
        with open(os.path.join(dest, "replay.json"), "w", encoding="utf-8") as f:
            json.dump(man, f, indent=1)
        # The input check the GUI runs on every input (-probe_input), for the
        # replay's Run QC spectrum types (#172). A CLI without it writes none.
        if "-in" in res["argv"]:
            try:
                r = subprocess.run([self.a.fastag, "-probe_input", res["argv"][res["argv"].index("-in") + 1]], cwd=res["dir"], capture_output=True, text=True,
                                   timeout=120, env=self.env, stdin=subprocess.DEVNULL, encoding="utf-8", errors="replace")
                if r.returncode == 0 and '"record":"end"' in r.stdout:
                    with open(os.path.join(dest, "_probe.jsonl"), "w", encoding="utf-8") as f:
                        f.write(r.stdout)
            except (OSError, subprocess.TimeoutExpired):
                pass


class Skip(Exception):
    pass


class CaseError(Exception):
    pass


def junit(results: list[dict], path: str) -> None:
    fails = sum(r["status"] in ("fail", "xpass") for r in results)
    skips = sum(r["status"] in ("skip", "xfail") for r in results)
    with open(path, "w", encoding="utf-8") as f:
        f.write(f'<?xml version="1.0" encoding="UTF-8"?>\n<testsuite name="fastag-spec" tests="{len(results)}" failures="{fails}" skipped="{skips}">\n')
        for r in results:
            f.write(f'  <testcase classname="spec" name="{su.escape(r["id"])}" time="{r.get("seconds", 0)}">')
            if r["status"] in ("fail", "xpass"):
                f.write(f'<failure message="{su.escape("; ".join(r.get("errors", []))[:500], {chr(34): "&quot;"})}"/>')
            elif r["status"] in ("skip", "xfail"):
                f.write(f'<skipped message="{su.escape(r.get("reason", "") or ("known defect " + r.get("xfail", "")), {chr(34): "&quot;"})}"/>')
            f.write("</testcase>\n")
        f.write("</testsuite>\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fastag")
    ap.add_argument("--tier", choices=["fast", "full"], default="full", help="fast: the ctest subset; full: everything")
    ap.add_argument("--only", help="regex on case ids")
    ap.add_argument("--platform", default=this_platform())
    ap.add_argument("--cache", default=os.environ.get("FASTAG_SPEC_CACHE") or os.path.join(tempfile.gettempdir(), "fastag-spec-cache"))
    ap.add_argument("--work")
    ap.add_argument("--json")
    ap.add_argument("--junit")
    ap.add_argument("--replay-out")
    ap.add_argument("--offline", action="store_true", help="no downloads: cases on remote fixtures skip")
    ap.add_argument("--env", action="append", help="KEY=VALUE for the CLI's environment")
    ap.add_argument("--capability", action="append", help="a reader or feature this build must have (thermo, bruker, taxonomy, atomic): its absence fails instead of skipping")
    ap.add_argument("--source", default="", help="where the CLI under test came from (recorded in --json)")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--export-json", action="store_true")
    ap.add_argument("--check-json", action="store_true")
    a = ap.parse_args()

    if a.export_json:
        with open(MATRIX_JSON, "w", encoding="utf-8", newline="\n") as f:
            f.write(export_json())
        return 0
    if a.check_json:
        try:
            want = export_json()
        except ImportError:
            print("SKIP: PyYAML missing", file=sys.stderr)
            return 77
        have = open(MATRIX_JSON, encoding="utf-8").read() if os.path.exists(MATRIX_JSON) else ""
        if want != have:
            print("test/spec/matrix.json is stale: run test/spec/specrun.py --export-json", file=sys.stderr)
            return 1
        return 0

    matrix = load_matrix()
    cases = expand(matrix)
    sel = [c for c in cases if (a.tier == "full" or c.get("tier") == "fast") and (not a.only or re.search(a.only, c["id"]))]
    if a.list:
        for c in sel:
            print(f"{c['id']}\t{c.get('tier')}\t{','.join(c.get('covers', []))}")
        print(f"{len(sel)} of {len(cases)} cases", file=sys.stderr)
        return 0
    if not a.fastag:
        ap.error("--fastag is required")
    # Absolute: each case runs in its own folder.
    a.fastag = os.path.abspath(a.fastag)
    a.cache = os.path.abspath(a.cache)
    if a.work:
        a.work = os.path.abspath(a.work)
    if not os.path.exists(a.fastag):
        print(f"SKIP: no CLI at {a.fastag}", file=sys.stderr)
        return 77
    run = Runner(a, matrix)
    if run.version is None:
        print(f"FAIL: {a.fastag} -version printed no version", file=sys.stderr)
        return 1
    run.case_by_id = {c["id"]: c for c in cases}
    t0 = time.time()
    for c in sel:
        r = run.run_case(c)
        mark = {"pass": "ok  ", "fail": "FAIL", "skip": "skip", "xfail": "xfail", "xpass": "XPASS"}[r["status"]]
        detail = "; ".join(r.get("errors", [])[:3]) if r["status"] in ("fail", "xfail") else r.get("reason", "") or (f"[{r['branch']}]" if r.get("branch") else "")
        if r["status"] in ("xfail", "xpass"):
            detail = f"[{r['xfail']}] " + detail
        print(f"{mark} {c['id']} ({r.get('seconds', 0):.2f}s){'  ' + detail if detail else ''}", flush=True)
        if a.replay_out:
            run.replay(c, r, a.replay_out)
    # Only the selected cases count (a same_as dependency outside the selection ran too).
    results = [run.results[c["id"]] for c in sel]
    n = {s: sum(r["status"] == s for r in results) for s in ("pass", "fail", "skip", "xfail", "xpass")}
    print(f"\nFASTag {run.version} on {a.platform}: {n['pass']} passed, {n['fail']} failed, {n['skip']} skipped, "
          f"{n['xfail']} known defects (xfail), {n['xpass']} xpass of {len(results)} cases in {time.time() - t0:.1f} s (work: {run.work})")
    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump({"tool": "specrun", "fastag": a.fastag, "version": run.version, "platform": a.platform, "tier": a.tier, "source": a.source, "capabilities": sorted(run.caps),
                       "finished": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "counts": n,
                       "cases": [{k: v for k, v in r.items() if k != "dir"} for r in results]}, f, indent=1)
    if a.junit:
        junit(results, a.junit)
    if n["fail"] or n["xpass"]:
        return 1
    # 77 (ctest SKIP) only when nothing ran at all: every case skipped.
    return 77 if n["skip"] == len(results) else 0


if __name__ == "__main__":
    sys.exit(main())
