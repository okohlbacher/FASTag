#!/usr/bin/env python3
""".github/scripts/macos_kill_reasons.py on a synthetic ctest.log and synthetic crash reports.

    macos_kill_reasons_test.py <.github/scripts/macos_kill_reasons.py>

The case of 2026-12-07 (mac-studio-test): nontryptic_cli_test's FASTag pid 31393 "Killed: 9", its
report a CODESIGNING "Invalid Page" kill in libxml2.16.dylib. Checks: that pid's warning names the
test, the signal, the namespace, the indicator and the image's file name only (never its path); a
second killed pid without a report says so; a report older than --since, one of another pid and a
malformed one are ignored; workflow-command characters are escaped; a log without kills prints
nothing; a missing log and a missing reports folder still exit 0.

--rerun-list (owner 2026-12-08): the failed tests are listed only when every failed test was killed for
an invalid code signature and nothing else failed; any other failure, a kill without a report, a
kill of another kind, a Timeout or Not Run, a failure without a kill, an odd name: an empty list.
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

    # --rerun-list.
    def rerun(text, reports=rep):
        log.write_text(text)
        lst = d / "rerun.txt"
        lst.write_text("stale\n")
        out = run(str(log), "--since", str(since), "--reports", str(reports), "--wait", "0", "--rerun-list", str(lst))
        return lst.read_text().split(), out

    def res(i, k, name, result):
        return f"{i:3d}/145 Test #{k}: {name} {'.' * max(3, 40 - len(name))}{result}    1.00 sec\n"

    def kill(pid):
        return f"/x/_work/FASTag/FASTag/test/t.sh: line 70: {pid} Killed: 9               \"$BIN\" \"$@\" > run.log 2>&1\n"

    for i, pid in enumerate((6001, 6002, 6003, 6004)):
        ips(rep / f"FASTag-cs{i}.ips", pid, **CODESIGNING)
    ips(rep / "FASTag-cs-ns.ips", 6005, exception={"type": "EXC_BAD_ACCESS", "signal": "SIGKILL"},
        termination={"namespace": "CODESIGNING", "indicator": "Invalid Page"})
    ips(rep / "FASTag-jetsam.ips", 6100, exception={"type": "EXC_RESOURCE", "signal": "SIGKILL"},
        termination={"namespace": "JETSAM"})
    ips(rep / "FASTag-segv.ips", 6101, exception={"type": "EXC_BAD_ACCESS", "signal": "SIGSEGV (Code Signature Invalid)"},
        termination={"namespace": "CODESIGNING"})
    def ctest(*entries, summary=True, rows=None):
        """A ctest.log: (name, result, output lines) per test, then ctest's summary of the failed ones."""
        text, failed = "", []
        for i, (name, result, out) in enumerate(entries, 1):
            text += res(i, i + 100, name, result) + "".join(out)
            if not (result.strip().startswith("Passed") or result.startswith("***Skipped")):
                failed.append((i + 100, name, result.strip("* ").split(":")[0]))
        if summary:
            text += f"\n{100 - len(failed)}% tests passed, {len(failed)} tests failed out of 145\n\nTotal Test time (real) = 9.0 sec\n"
            text += "\nThe following tests FAILED:\n" + "".join(f"\t{k:3d} - {n} ({r})\n" for k, n, r in (rows if rows is not None else failed))
            text += "Errors while running CTest\n"
        return text

    P = ("a_test", "   Passed", [])
    KILLED_CS = ("nontryptic_cli_test", "***Failed", [kill(6001), "FAIL: unspecific: exit non-zero\n"])
    names, out = rerun(ctest(P, KILLED_CS))
    assert names == ["nontryptic_cli_test"], (names, out)
    assert "re-run once" in out and "nontryptic_cli_test" in out, out
    # Two failed tests, both codesign kills (one by namespace only); a kill printed in a passed test's
    # output and a "Test #" inside a test's output do not move the attribution.
    names, out = rerun(ctest(P, KILLED_CS, ("b_test", "***Failed", ["echo Test #3: c_test\n", kill(6005)]),
                             ("c_test", "   Passed", [kill(6100)])))
    assert names == ["nontryptic_cli_test", "b_test"], (names, out)
    # Each of these must give an empty list.
    cases = {
        "another failure without a kill": ctest(P, KILLED_CS, ("b_test", "***Failed", ["FAIL: b\n"])),
        "a failure only in ctest's list": ctest(P, KILLED_CS, rows=[(105, "nontryptic_cli_test", "Failed"), (9, "d_test", "Failed")]),
        "no list of failed tests (an incomplete log)": ctest(P, KILLED_CS, summary=False),
        "a check failed before the kill": ctest(("bruker_cli_test", "***Failed", ["  FAIL 1 thread same tags\n", kill(6002)])),
        "a Python assertion before the kill": ctest(("py_test", "***Failed", ["Traceback (most recent call last):\n", kill(6003)])),
        "a second kill without a report": ctest(("nontryptic_cli_test", "***Failed", [kill(6001), kill(6999)])),
        "a kill of another kind": ctest(("nontryptic_cli_test", "***Failed", [kill(6100)])),
        "a SIGSEGV": ctest(("nontryptic_cli_test", "***Failed", [kill(6101)])),
        "a codesign kill and a jetsam kill in one test": ctest(("nontryptic_cli_test", "***Failed", [kill(6002), kill(6100)])),
        "a timeout": ctest(P, KILLED_CS, ("b_test", "***Timeout", [kill(6003)])),
        "not run": ctest(P, KILLED_CS, ("b_test", "***Not Run", [])),
        "an exception": ctest(("b_test", "***Exception: SegFault", [kill(6004)])),
        "an odd name": ctest(("b.x", "***Failed", [kill(6004)])),
        "nothing failed": ctest(P, ("s_test", "***Skipped", [kill(6004)])),
        "no kill at all": ctest(("nontryptic_cli_test", "***Failed", ["FAIL: x\n"])),
    }
    for why, text in cases.items():
        names, out = rerun(text)
        assert names == [], (why, names, out)
        assert "no re-run" in out, (why, out)
    # The reports folder missing: no report, no re-run.
    names, _ = rerun(ctest(KILLED_CS), reports=d / "nowhere")
    assert names == [], names
    # A missing log: the list is emptied, not left stale.
    lst = d / "rerun.txt"
    lst.write_text("stale\n")
    run(str(d / "missing.log"), "--wait", "0", "--rerun-list", str(lst))
    assert lst.read_text() == "", lst.read_text()

print("OK")
