#!/usr/bin/env python3
""".github/scripts/macos_kill_reasons.py on a synthetic ctest.log and synthetic crash reports.

    macos_kill_reasons_test.py <.github/scripts/macos_kill_reasons.py>

The case of 2026-12-07 (mac-studio-test): nontryptic_cli_test's FASTag pid 31393 "Killed: 9", its
report a CODESIGNING "Invalid Page" kill in libxml2.16.dylib. Checks: that pid's warning names the
test, the signal, the namespace, the indicator and the image's file name only (never its path); a
second killed pid without a report says so; a report older than --since, one of another pid and a
malformed one are ignored; workflow-command characters are escaped; a log without kills prints
nothing; a missing log and a missing reports folder still exit 0.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TOOL = sys.argv[1]


def run(*args):
    r = subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True)
    assert r.returncode == 0, (r.returncode, r.stdout, r.stderr)
    return r.stdout


def ips(path: Path, pid: int, proc: str = "FASTag", mtime: float = None, **body):
    meta = {"app_name": proc, "bug_type": "309", "name": proc}
    b = {"pid": pid, "procName": proc, "procPath": "/Users/USER/*/" + proc}
    b.update(body)
    path.write_text(json.dumps(meta) + "\n" + json.dumps(b, indent=2))
    if mtime is not None:
        os.utime(path, (mtime, mtime))


CODESIGNING = {
    "exception": {"type": "EXC_BAD_ACCESS", "signal": "SIGKILL (Code Signature Invalid)"},
    "termination": {"flags": 0, "code": 2, "namespace": "CODESIGNING", "indicator": "Invalid Page"},
    "vmRegionInfo": "0x101719772 is in 0x101638000-0x10172c000;  bytes after start: 923506\n"
                    "      REGION TYPE    START - END   [ VSIZE] PRT/MAX SHRMOD  REGION DETAIL\n"
                    "      __LINKEDIT     101618000-101638000 [ 128K] r--/rwx SM=COW  /Users/oliver/secret/env/lib/libcurl.4.dylib\n"
                    "--->  __TEXT         101638000-10172c000 [ 976K] r-x/rwx SM=COW  /Users/oliver/secret/env/lib/libxml2.16.dylib\n",
}

with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    rep = d / "reports"
    rep.mkdir()
    since = time.time() - 60
    log = d / "ctest.log"
    log.write_text(
        " 98/145 Test #129: gui_notices_appimage_test ..............   Passed    0.06 sec\n"
        "        Start 130: vendor_bundle_gatekeeper_test\n"
        " 99/145 Test #105: nontryptic_cli_test ....................***Failed    3.46 sec\n"
        "/Users/oliver/gh-runners/FASTag-test.noindex/_work/FASTag/FASTag/test/nontryptic_cli_test.sh: line 70: 31393 Killed: 9               \"$BIN\" \"$@\" > run.log 2>&1\n"
        "FAIL: unspecific: exit non-zero\n"
        "100/145 Test #131: mzpeak_e2e .............................***Skipped   0.01 sec\n"
        "120/145 Test #139: sciex_cli_test .........................***Failed    2.11 sec\n"
        "test/sciex_cli_test.sh: line 9: 4242 Killed: 9  \"$BIN\" -in x\n"
    )
    ips(rep / "FASTag-2026-12-07-171955.ips", 31393, **CODESIGNING)
    ips(rep / "FASTag-old.ips", 4242, mtime=since - 3600, termination={"namespace": "OLD"})  # before --since
    ips(rep / "FASTag-other.ips", 777, termination={"namespace": "OTHER"})
    (rep / "broken.ips").write_text("{not json\n{")
    out = run(str(log), "--since", str(since), "--reports", str(rep), "--wait", "0")
    lines = out.strip().splitlines()
    assert len(lines) == 2, out
    a, b = lines
    assert a.startswith("::warning title=macOS killed a test process::nontryptic_cli_test: pid 31393 (FASTag): "), a
    for want in ("SIGKILL (Code Signature Invalid)", 'CODESIGNING "Invalid Page"', "in libxml2.16.dylib (__TEXT)", "code-signing kill"):
        assert want in a, (want, a)
    assert "/Users/" not in a and "secret" not in a, "the image's path leaked: " + a
    assert b.startswith("::warning title=macOS killed a test process::sciex_cli_test: pid 4242 was killed"), b
    assert "no crash report" in b and "OLD" not in b and "OTHER" not in out, b

    # The faulting thread's image when the region names none; escaping.
    ips(rep / "FASTag-31393b.ips", 5150, procName="FA%ST\nag",
        exception={"type": "EXC_BAD_ACCESS", "signal": "SIGKILL"}, faultingThread=0,
        threads=[{"frames": [{"imageIndex": 1}]}], usedImages=[{"name": "FASTag"}, {"name": "libOpenMS.dylib"}])
    log.write_text("Test #1: x_test ..\nline 3: 5150 Killed: 9 FASTag\n")
    out = run(str(log), "--since", str(since), "--reports", str(rep), "--wait", "0")
    assert "while executing in libOpenMS.dylib" in out and "FA%25ST%0Aag" in out and "\nag" not in out.strip(), out

    # Nothing killed: nothing printed. A missing log or reports folder: exit 0.
    log.write_text(" 1/2 Test #1: a ... Passed\n 2/2 Test #2: b ...***Failed\nFAIL: b\n")
    assert run(str(log), "--reports", str(rep), "--wait", "0") == ""
    assert "cannot read" in run(str(d / "missing.log"), "--wait", "0")
    log.write_text("Test #1: x_test\nline 3: 9 Killed: 9 FASTag\n")
    assert "no crash report" in run(str(log), "--reports", str(d / "nowhere"), "--wait", "0")

print("OK")
