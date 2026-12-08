#!/usr/bin/env python3
"""Why macOS killed a test process: the crash reports of ctest.log's "Killed: 9" pids.

    macos_kill_reasons.py CTEST_LOG [--since EPOCH] [--reports DIR] [--wait SECONDS] [--rerun-list FILE]

A shell test whose program is killed with SIGKILL prints "<line>: <pid> Killed: 9 ...". macOS writes
a crash report (.ips) for such a kill when it has a reason: CODESIGNING (a code page that fails its
signature check), an exception, a watchdog. This prints, per killed pid, one GitHub warning naming
the test, the signal, the termination namespace and indicator, and the image of the faulting region
(its file name only), or that no report of that pid exists (out of memory, a timeout or a kill by
hand leave none). ci.yml runs it after a failed Test step on macOS (doc/CI.md, "Flake proofs").

The reports are those of the account the job runs as, read from its passwd home (a self-hosted
runner overrides $HOME), or from --reports / FASTAG_DIAG_REPORTS. Only reports modified at or after
--since (the Test step's start) and whose body names the pid count. It waits up to --wait seconds
(default 10) for a report that is still being written. Always exits 0.

--rerun-list FILE (owner decision 2026-12-08): FILE gets the names of the failed tests, one per line,
only when every failed test of the log was killed by macOS for an invalid code signature and nothing
else failed: at least one failed test; each failed test has at least one "Killed: 9" pid; each such
pid has a report whose signal is SIGKILL with "Code Signature Invalid" or namespace CODESIGNING; each
name is a plain test name. Otherwise FILE is written empty. ci.yml's Test step then re-runs exactly
those tests once (doc/CI.md, "A test killed by macOS").
"""
import argparse
import json
import os
import re
import sys
import time
from pathlib import Path

KILLED = re.compile(r"\b(\d+) Killed: 9\b")
TEST = re.compile(r"Test +#\d+: (\S+)")
# A result line: "<i>/<n> Test #<k>: <name> ....   Passed" (or ***Failed, ***Skipped, ***Timeout,
# ***Exception: ..., Not Run, ...); the result word follows the dots.
RESULT = re.compile(r"^\s*\d+/\d+ +Test +#\d+: (\S+) \.*\s*(.*?)\s*$")
# ctest's closing summary: "\t<k> - <name> (Failed)".
SUMMARY_ROW = re.compile(r"^\s*\d+ - (\S+) \((.*)\)\s*$")
SUMMARY_LINE = re.compile(r"^\s*\d+% tests passed, \d+ tests? failed out of \d+")
# What the test scripts print for a failed check (shell: "FAIL ...", Python: an assertion).
MARKER = re.compile(r"\bFAIL(ED)?\b|Traceback|AssertionError")
PLAIN_NAME = re.compile(r"^[A-Za-z0-9_-]+$")  # also a literal in ctest -R
MAX_REPORTS = 300


def esc(s: str) -> str:
    """A GitHub workflow command's message: %, CR and LF escaped."""
    return s.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def killed_pids(log: str):
    """(pid, test) for each "Killed: 9" line, the test being the last result line above it."""
    test, out, seen = "?", [], set()
    for line in log.splitlines():
        m = TEST.search(line)
        if m:
            test = m.group(1)
        k = KILLED.search(line)
        if k and k.group(1) not in seen:
            seen.add(k.group(1))
            out.append((int(k.group(1)), test))
    return out


def results(log: str):
    """[(name, result, block)] per result line, block being the lines printed below it (the test's
    output with --output-on-failure) up to the next result line or ctest's summary."""
    out = []
    for line in log.splitlines():
        m = RESULT.match(line)
        if m:
            out.append((m.group(1), m.group(2), []))
        elif line.strip().startswith(("The following tests FAILED:", "Errors while running CTest")) or SUMMARY_LINE.match(line):
            out.append(("", "", []))  # ends the last block
        elif out:
            out[-1][2].append(line)
    return [r for r in out if r[0]]


def summary_failed(log: str):
    """The rows of "The following tests FAILED:" ({name: result}), or None without that block."""
    rows, seen = {}, False
    for line in log.splitlines():
        if line.strip().startswith("The following tests FAILED:"):
            seen = True
            continue
        if seen:
            r = SUMMARY_ROW.match(line)
            if not r:
                break
            rows[r.group(1)] = r.group(2)
    return rows if seen else None


def is_codesign_kill(b: dict) -> bool:
    exc = b.get("exception") or {}
    term = b.get("termination") or {}
    sig = str(exc.get("signal") or "")
    return sig.startswith("SIGKILL") and ("Code Signature Invalid" in sig or term.get("namespace") == "CODESIGNING")


def rerun_list(log: str, found):
    """(names, reason): the tests to re-run, or [] and why not. Fails closed: any doubt, no re-run."""
    if not any(SUMMARY_LINE.match(line) for line in log.splitlines()):
        return [], "no ctest summary line (an incomplete log)"
    summary = summary_failed(log)
    if not summary:
        return [], "no \"The following tests FAILED:\" rows (an incomplete log)"
    failed = [(n, r, blk) for n, r, blk in results(log) if not (r.startswith("Passed") or r.startswith("***Skipped"))]
    if sorted({n for n, _, _ in failed}) != sorted(summary) or len(failed) != len(summary):
        return [], "the result lines and ctest's list of failed tests differ"
    for t, res, blk in failed:
        if not PLAIN_NAME.match(t):
            return [], f"test name {t!r} is not a plain name"
        # Only a plain failure (the test's exit status): never a timeout, an exception or Not Run.
        if res.split()[:1] != ["***Failed"] or summary[t] != "Failed":
            return [], f"{t}: {res or '?'}, not a plain failure"
        kills = [(i, int(k.group(1))) for i, line in enumerate(blk) for k in [KILLED.search(line)] if k]
        if not kills:
            return [], f"{t} failed without a \"Killed: 9\" line"
        # A check that failed before the first kill is a failure of its own.
        if any(MARKER.search(line) for line in blk[:kills[0][0]]):
            return [], f"{t} reported a failure before its first kill"
        for _, pid in kills:
            b = found.get(pid)
            if not b:
                return [], f"{t}: no crash report of pid {pid}"
            if not is_codesign_kill(b):
                return [], f"{t}: pid {pid} was not killed for an invalid code signature"
    # Failed checks printed after the first kill are taken as its consequences (a killed run fails
    # the checks of its output); counted in the message, so the re-run's warning shows them.
    after = sum(1 for _, _, blk in failed for line in blk if MARKER.search(line))
    return [n for n, _, _ in failed], f"{after} failed check(s) printed after the kills"


def read_ips(p: Path):
    """The body of an .ips report (line 1 is its metadata), or None."""
    try:
        text = p.read_text(errors="replace")
        _meta, body = text.split("\n", 1)
        b = json.loads(body)
        return b if isinstance(b, dict) else None
    except (OSError, ValueError):
        return None


def describe(b: dict) -> str:
    exc = b.get("exception") or {}
    term = b.get("termination") or {}
    what = str(exc.get("signal") or exc.get("type") or "killed")
    ns, ind = term.get("namespace"), term.get("indicator")
    if ns:
        what += f", {ns}" + (f' "{ind}"' if ind else "")
    # The faulting region: vmRegionInfo's "--->" line ends with the image path.
    region = ""
    for line in str(b.get("vmRegionInfo") or "").splitlines():
        if line.startswith("--->"):
            parts = line.split()
            kind = parts[1] if len(parts) > 1 else ""
            img = os.path.basename(parts[-1]) if len(parts) > 2 and "/" in parts[-1] else ""
            region = f" in {img} ({kind})" if img else f" in a {kind} region" if kind else ""
            break
    if not region:
        # Else the image the faulting thread was executing.
        try:
            th = b["threads"][int(b.get("faultingThread", 0))]
            img = b["usedImages"][th["frames"][0]["imageIndex"]].get("name") or ""
            region = f" while executing in {img}" if img else ""
        except (KeyError, IndexError, TypeError, ValueError):
            pass
    hint = " (a kernel code-signing kill of a mapped page, not a crash in that code)" if ns == "CODESIGNING" else ""
    return what + region + hint


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--since", type=float, default=0.0)
    ap.add_argument("--reports")
    ap.add_argument("--wait", type=float, default=10.0)
    ap.add_argument("--rerun-list")
    a = ap.parse_args()

    def decide(names, why):
        if not a.rerun_list:
            return
        Path(a.rerun_list).write_text("".join(n + "\n" for n in names))
        if names:
            print(f"macos_kill_reasons: re-run once (every failed test killed for an invalid code signature): {' '.join(names)} ({why})")
        else:
            print(f"macos_kill_reasons: no re-run: {why}")

    if a.rerun_list:
        Path(a.rerun_list).write_text("")  # empty unless decided below
    try:
        log = Path(a.log).read_text(errors="replace")
    except OSError as e:
        print(f"macos_kill_reasons: cannot read {a.log}: {e.strerror}")
        decide([], "no log")
        return 0
    kills = killed_pids(log)
    if not kills:
        decide([], "no \"Killed: 9\" line in the log")
        return 0
    d = a.reports or os.environ.get("FASTAG_DIAG_REPORTS")
    if not d:
        import pwd  # macOS/Linux only; the tests pass --reports
        d = os.path.join(pwd.getpwuid(os.getuid()).pw_dir, "Library/Logs/DiagnosticReports")
    found = {}
    deadline = time.time() + max(a.wait, 0.0)
    while True:
        try:
            ips = sorted((p for p in Path(d).glob("*.ips") if p.stat().st_mtime >= a.since), key=lambda p: p.stat().st_mtime, reverse=True)[:MAX_REPORTS]
        except OSError:
            ips = []
        for p in ips:
            b = read_ips(p)
            if b and b.get("pid") in {pid for pid, _ in kills} and b["pid"] not in found:
                found[b["pid"]] = b
        if len(found) == len(kills) or time.time() >= deadline:
            break
        time.sleep(1)
    for pid, test in kills:
        b = found.get(pid)
        if b:
            msg = f"{test}: pid {pid} ({b.get('procName') or '?'}): {describe(b)}"
        else:
            msg = f"{test}: pid {pid} was killed (SIGKILL); macOS wrote no crash report of it (out of memory, a timeout or a kill by hand leave none)"
        print(f"::warning title=macOS killed a test process::{esc(msg)}")
    decide(*rerun_list(log, found))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:  # a diagnostic never fails the job
        print(f"macos_kill_reasons: {type(e).__name__}: {e}")
        sys.exit(0)
