#!/usr/bin/env python3
"""Why macOS killed a test process: the crash reports of ctest.log's "Killed: 9" pids.

    macos_kill_reasons.py CTEST_LOG [--since EPOCH] [--reports DIR] [--wait SECONDS]

A shell test whose program is killed with SIGKILL prints "<line>: <pid> Killed: 9 ...". macOS writes
a crash report (.ips) for such a kill when it has a reason: CODESIGNING (a code page that fails its
signature check), an exception, a watchdog. This prints, per killed pid, one GitHub warning naming
the test, the signal, the termination namespace and indicator, and the image of the faulting region
(its file name only), or that no report of that pid exists (out of memory, a timeout or a kill by
hand leave none). ci.yml runs it after a failed Test step on macOS (doc/CI.md, "Flake proofs").

The reports are those of the account the job runs as, read from its passwd home (a self-hosted
runner overrides $HOME), or from --reports / FASTAG_DIAG_REPORTS. Only reports modified at or after
--since (the Test step's start) and whose body names the pid count. It waits up to --wait seconds
(default 10) for a report that is still being written. Read only; always exits 0.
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
    a = ap.parse_args()
    try:
        log = Path(a.log).read_text(errors="replace")
    except OSError as e:
        print(f"macos_kill_reasons: cannot read {a.log}: {e.strerror}")
        return 0
    kills = killed_pids(log)
    if not kills:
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
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:  # a diagnostic never fails the job
        print(f"macos_kill_reasons: {type(e).__name__}: {e}")
        sys.exit(0)
