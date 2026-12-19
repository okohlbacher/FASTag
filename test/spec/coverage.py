#!/usr/bin/env python3
"""Traceability and coverage report of the test spec (doc/TEST-SPEC.md 8).

Every spec item of test/spec/matrix.yaml lists the tests that cover it. This
checks each reference (the case ids match, the ctest is registered, the spec
file exists and holds the text), merges the results of runs where given, and
writes which IDs are covered, covered only by a manual procedure, or not at
all. It also lists every CLI option no test sets (CLI-X-18) and checks that
each item of the matrix has a row in doc/TEST-SPEC.md and that every ID the
doc names is an item.

  coverage.py [--results specrun-*.json ...] [--pw-json playwright.json ...]
              [--node-json visibility-*.json ...] [--md coverage.md]
              [--json coverage.json] [--check]

--check exits 1 on a broken reference, an item without a row in the doc, an
ID the doc names that the matrix lacks, or a stale matrix.json (ctest
spec_coverage_test). Standard library only (PyYAML optional, as specrun.py).
"""

from __future__ import annotations

import argparse
import glob
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import specrun  # noqa: E402

# Area, group and item at least (CLI-M-01, GUI-W-QC-RESULTS): not GUI-WORKFLOWS.md.
ID_RE = re.compile(r"\b((?:CLI|GUI|PLAT)-[A-Z0-9]+(?:-[A-Za-z0-9]+)+)\b")
# The doc defines an item in the first cell of a table row; prose only names it.
ROW_ID_RE = re.compile(r"^\|\s*`?((?:CLI|GUI|PLAT)-[A-Z0-9]+(?:-[A-Za-z0-9]+)+)`?\s*\|", re.M)


def read(path: str) -> str:
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


class Resolver:
    def __init__(self, cases: list[dict]):
        self.case_ids = [c["id"] for c in cases]
        cm = read(os.path.join(REPO, "CMakeLists.txt"))
        self.ctests = set(re.findall(r"add_test\(NAME\s+([A-Za-z0-9_]+)", cm))
        # Unit tests registered in a foreach over set(FASTAG_UNIT_TESTS* ...) lists.
        for m in re.finditer(r"set\((FASTAG_UNIT_TESTS\w*)\s+([^)]*)\)", cm):
            self.ctests.update(m.group(2).split())
        # charge_cli_test_${_part}
        for m in re.finditer(r"foreach\(_part\s+([^)]*)\)", cm):
            self.ctests.update(f"charge_cli_test_{p}" for p in m.group(1).split())
        self.ctests.add("packed_taxdb_cli_test") if "packed_taxdb_cli_test" in cm else None

    def resolve(self, ref: str) -> tuple[str, str, list[str]]:
        """(kind, state, matched ids): state is ok, broken, manual or pending."""
        kind, _, val = ref.partition(":")
        path, _, text = val.partition("#")
        if kind == "case":
            ids = [i for i in self.case_ids if re.search(val, i)]
            return kind, "ok" if ids else "broken", ids
        if kind == "ctest":
            return kind, "ok" if val in self.ctests else "broken", [val]
        if kind == "manual":
            return kind, "manual" if f'id="{val}"' in read(os.path.join(REPO, "doc", "TEST-SPEC.md")) or f"{{#{val}}}" in read(os.path.join(REPO, "doc", "TEST-SPEC.md")) or f"<a id=\"{val}\"" in read(os.path.join(REPO, "doc", "TEST-SPEC.md")) else "broken", [val]
        if kind == "pending":
            return kind, "pending", []
        base = {
            "pw": os.path.join(REPO, "gui", "e2e-web", "specs"),
            "replay": None,
            "wd": os.path.join(REPO, "gui"),
            "node": os.path.join(REPO, "gui"),
            "vitest": os.path.join(REPO, "gui", "src"),
            "cargo": os.path.join(REPO, "gui", "src-tauri"),
            "workflow": os.path.join(REPO, ".github", "workflows"),
        }
        if kind not in base:
            return kind, "broken", []
        if kind == "replay":
            f = os.path.join(REPO, "gui", "e2e-real", "replay.spec.ts")
            src = read(f)
            titles = re.findall(r"test\((?:'|`|\")(.+?)(?:'|`|\")", src)
            # The per-run titles start with a workflow of WORKFLOWS, or 'extra outputs'.
            wf = re.search(r"const WORKFLOWS = \[([^\]]*)\]", src)
            names = re.findall(r"'([^']+)'", wf.group(1)) if wf else []
            if "'extra outputs'" in src:
                names.append("extra outputs")
            return kind, "ok" if any(val in t for t in titles) or val in names else "broken", [val]
        f = os.path.join(base[kind], path)
        src = read(f)
        if not src:
            return kind, "broken", [path]
        if text and text not in src:
            return kind, "broken", [f"{path}#{text}"]
        # A whole file without a text it must hold says only that the file
        # exists, not that it asserts the item: counted apart (file-level).
        if not text and kind in ("pw", "wd", "vitest", "node", "cargo"):
            return kind, "file", [val]
        return kind, "ok", [val]


def option_report(cases: list[dict]) -> tuple[list[str], dict[str, list[str]]]:
    """'spec': a spec case sets the option (its argv runs); 'ctest': only a
    ctest script names it (text, which may be a comment or a default)."""
    """The manifest options no test sets, and where each is set."""
    man = [p["name"] for p in json.load(open(os.path.join(REPO, "gui", "src", "params.generated.json")))["params"]]
    where: dict[str, list[str]] = {n: [] for n in man}
    for c in cases:
        args = [str(a) for a in c.get("args", [])] + (["-in"] if c.get("in") else [])
        for n in man:
            if f"-{n}" in args:
                where[n].append("spec")
    srcs = glob.glob(os.path.join(REPO, "test", "*.sh")) + glob.glob(os.path.join(REPO, "test", "*.py"))
    blob = "\n".join(read(f) for f in srcs)
    for n in man:
        if re.search(rf"(?<![\w-])-{re.escape(n)}(?![\w])", blob):
            where[n].append("ctest")
    missing = [n for n in man if not where[n] and n not in ("in", "out")]
    return missing, where


def load_results(paths: list[str]) -> dict[str, list[tuple[str, str]]]:
    """case id -> [(platform, status)] from specrun --json files."""
    out: dict[str, list[tuple[str, str]]] = {}
    for p in paths:
        for f in glob.glob(p, recursive=True):
            d = json.load(open(f))
            for c in d.get("cases", []):
                out.setdefault(c["id"], []).append((d.get("platform", "?"), c["status"]))
    return out


def load_pw(paths: list[str]) -> dict[str, list[str]]:
    """Playwright JSON reporter -> {title: [status...]} (with the spec file)."""
    out: dict[str, list[str]] = {}

    def walk(suite: dict, file: str) -> None:
        file = suite.get("file", file)
        for s in suite.get("specs", []):
            for t in s.get("tests", []):
                # Playwright's verdict: expected (a pass, or the failure a test.fail()
                # marks as a known defect), unexpected, flaky or skipped.
                v = t.get("status")
                st = [r.get("status") for r in t.get("results", [])]
                notes = list(t.get("annotations", [])) + [a for r in t.get("results", []) for a in r.get("annotations", [])]
                known = any(a.get("type") == "known defect" or (a.get("type") == "pending decision" and "not yet" in (a.get("description") or "")) for a in notes)
                if v in ("expected",) and known:
                    status = "xfail"
                elif v == "skipped":
                    status = "skip"
                elif v == "expected":
                    status = "xfail" if t.get("expectedStatus") == "failed" else "pass"
                elif v == "flaky":
                    status = "flaky"  # passed on its retry: reported apart, not a pass
                elif v == "unexpected":
                    status = "fail"
                else:
                    status = "pass" if st and all(x == "passed" for x in st) else "fail"
                out.setdefault(f"{os.path.basename(file)}::{s['title']}", []).append(status)
        for child in suite.get("suites", []):
            walk(child, file)

    for p in paths:
        for f in glob.glob(p, recursive=True):
            d = json.load(open(f))
            for s in d.get("suites", []):
                walk(s, s.get("file", ""))
    return out


def load_node(paths: list[str]) -> dict[str, list[str]]:
    """The visibility specs' own JSON ({tests: [{name, status}]}) -> {name: [status]}."""
    out: dict[str, list[str]] = {}
    for p in paths:
        for f in glob.glob(p, recursive=True):
            d = json.load(open(f))
            for t in d.get("tests", []):
                st = t["status"]
                if st == "pass" and t.get("known"):
                    st = "xfail"  # passed only with KNOWN_GAPS
                out.setdefault(t["name"], []).append((d.get("platform", "?"), st))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--results", nargs="*", default=[])
    ap.add_argument("--pw-json", nargs="*", default=[])
    ap.add_argument("--node-json", nargs="*", default=[])
    ap.add_argument("--md")
    ap.add_argument("--json")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--expect-platforms", default="", help="comma list: a case reference without a result on one of them is 'incomplete'")
    ap.add_argument("--expect-gui-platforms", default="", help="comma list: the same for the real-app (wd:) references")
    a = ap.parse_args()

    matrix = specrun.load_matrix()
    cases = specrun.expand(matrix)
    items = matrix["items"]
    res = Resolver(cases)
    results = load_results(a.results)
    pw = load_pw(a.pw_json)
    node = load_node(a.node_json)
    problems: list[str] = []

    ids = [i["id"] for i in items]
    dup = sorted({i for i in ids if ids.count(i) > 1})
    if dup:
        problems.append(f"duplicate item ids: {dup}")
    doc = read(os.path.join(REPO, "doc", "TEST-SPEC.md"))
    doc_ids = set(ID_RE.findall(doc))
    # Prefix mentions in the doc (CLI-OUT-*, GUI-W-<WF>-<STEP>) are not IDs.
    doc_ids = {i for i in doc_ids if not i.endswith("-") and "<" not in i}
    # Every item has its row (a mention in prose is not one); every ID the doc names is an item.
    missing_in_doc = sorted(set(ids) - set(ROW_ID_RE.findall(doc)))
    missing_in_matrix = sorted(i for i in doc_ids - set(ids) if not re.search(r"-(XX|NN|N)$", i))
    if doc and missing_in_doc:
        problems.append(f"IDs in the matrix without a row in doc/TEST-SPEC.md: {missing_in_doc}")
    if doc and missing_in_matrix:
        problems.append(f"IDs in doc/TEST-SPEC.md but not in the matrix: {missing_in_matrix}")
    # Every case covers known IDs.
    for c in cases:
        for cov in c.get("covers", []):
            if cov not in ids:
                problems.append(f"case {c['id']} covers unknown ID {cov}")

    rows = []
    for it in items:
        refs = []
        for r in it.get("tests", []):
            kind, state, matched = res.resolve(r)
            ref = {"ref": r, "kind": kind, "state": state}
            if kind == "case" and matched:
                sts = [s for cid in matched for _, s in results.get(cid, [])]
                ref["cases"] = len(matched)
                plats = {}
                for cid in matched:
                    for plat, st in results.get(cid, []):
                        plats.setdefault(plat, set()).add(st)
                if plats:
                    ref["platforms"] = {pl: ("fail" if {"fail", "xpass"} & v else "xfail" if "xfail" in v else "pass" if v == {"pass"} else "skip" if "pass" not in v else "partial") for pl, v in sorted(plats.items())}

                if sts:
                    # A known defect on any platform keeps the reference from passing.
                    ref["result"] = "fail" if any(s in ("fail", "xpass") for s in sts) else ("xfail" if any(s == "xfail" for s in sts) else ("pass" if any(s == "pass" for s in sts) else "skip"))
                    want = [x for x in a.expect_platforms.split(",") if x]
                    gone = [x for x in want if ref.get("platforms", {}).get(x) != "pass"]
                    if gone and ref["result"] == "pass":
                        ref["result"] = "incomplete"
                        ref["missing_platforms"] = gone
            # A whole-file reference (no #text) pins no test: it takes no result.
            if kind == "pw" and pw and "#" in r:
                f, _, text = r[3:].partition("#")
                sts = [s for k, v in pw.items() if k.startswith(f + "::") and (not text or text in k) for s in v]
                if sts:
                    ref["result"] = "fail" if "fail" in sts else ("xfail" if "xfail" in sts else ("flaky" if "flaky" in sts else ("pass" if "pass" in sts else "skip")))
            if kind == "replay" and pw:
                sts = [s for k, v in pw.items() if k.startswith("replay.spec.ts::") and r[7:] in k for s in v]
                if sts:
                    ref["result"] = "fail" if "fail" in sts else ("xfail" if "xfail" in sts else ("flaky" if "flaky" in sts else ("pass" if "pass" in sts else "skip")))
            # The JSON results are those of the visibility specs only.
            if kind == "wd" and "#" in r and node and r.split("#", 1)[0].endswith("e2e-real/visibility.test.mjs"):
                text = r.split("#", 1)[1]
                got = [(pl, st) for k, v in node.items() if text in k for pl, st in v]
                if got:
                    sts = [st for _, st in got]
                    ref["result"] = "fail" if "fail" in sts else ("xfail" if "xfail" in sts else ("flaky" if "flaky" in sts else ("pass" if "pass" in sts else "skip")))
                    ref["platforms"] = {pl: st for pl, st in sorted(got)}
                    want = [x for x in a.expect_gui_platforms.split(",") if x]
                    gone = [x for x in want if ref["platforms"].get(x) != "pass"]
                    if gone and ref["result"] == "pass":
                        ref["result"] = "incomplete"
                        ref["missing_platforms"] = gone
            if state == "broken" and kind not in ("pending",):
                problems.append(f"{it['id']}: broken reference {r}")
            refs.append(ref)
        auto = [x for x in refs if x["state"] == "ok"]
        weak = [x for x in refs if x["state"] == "file"]
        manual = [x for x in refs if x["state"] == "manual"]
        status = "covered" if auto else ("file-level" if weak else ("manual" if manual else "uncovered"))
        ran = [x["result"] for x in refs if "result" in x]
        # A known defect or a pending decision in any of its tests keeps an item
        # from reading as verified, as does a platform that did not pass it.
        verdict = ("fail" if "fail" in ran else "xfail" if "xfail" in ran else "incomplete" if "incomplete" in ran
                   else "flaky" if "flaky" in ran else "pass" if "pass" in ran else "skip" if ran else "not-run")
        rows.append({"id": it["id"], "title": it.get("title", ""), "status": status, "run": verdict, "refs": refs,
                     "pending": [x["ref"][8:] for x in refs if x["kind"] == "pending"]})

    missing_opts, where = option_report(cases)
    area = lambda i: i.split("-")[0] + ("-" + i.split("-")[1] if i.startswith("GUI") or i.startswith("CLI") else "")
    summary: dict[str, dict[str, int]] = {}
    for r in rows:
        g = r["id"].split("-")[0]
        s = summary.setdefault(g, {"items": 0, "covered": 0, "file-level": 0, "manual": 0, "uncovered": 0, "pass": 0, "fail": 0, "xfail": 0, "incomplete": 0, "flaky": 0, "not-run": 0})
        s["items"] += 1
        s[r["status"]] += 1
        s[r["run"] if r["run"] in ("pass", "fail", "xfail", "incomplete", "flaky") else "not-run"] += 1
    total = {k: sum(v[k] for v in summary.values()) for k in ("items", "covered", "file-level", "manual", "uncovered", "pass", "fail", "xfail", "incomplete", "flaky", "not-run")}

    out = {"summary": summary, "total": total, "items": rows, "options_unset": missing_opts,
           "options_set": sum(1 for n, w in where.items() if w), "options_total": len(where), "problems": problems,
           "cases": len(cases)}
    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(out, f, indent=1)
    md = []
    md.append("# FASTag test coverage\n")
    md.append(f"{total['items']} spec items: {total['covered']} covered by an automated test that targets them, "
              f"{total['file-level']} only by a whole-file reference (the file exists; no text pins the assertion), "
              f"{total['manual']} by a manual procedure only, {total['uncovered']} uncovered. {len(cases)} spec-driven CLI cases.")
    if any(r["run"] != "not-run" for r in rows):
        md.append(f"With the results given: {total['pass']} items verified by a passing run, {total['fail']} with a failing run, "
                  f"{total['xfail']} with a known defect or a pending decision, {total['incomplete']} not passed on every expected platform, "
                  f"{total['flaky']} passed only on a retry (flaky), "
                  f"{total['not-run']} not run here.\n")
    md.append("| area | items | covered | file-level only | manual | uncovered | verified (pass) | failing | known defect / pending | incomplete |\n|---|---|---|---|---|---|---|---|---|---|")
    for g, s in summary.items():
        md.append(f"| {g} | {s['items']} | {s['covered']} | {s['file-level']} | {s['manual']} | {s['uncovered']} | {s['pass']} | {s['fail']} | {s['xfail']} | {s['incomplete']} |")
    by_spec = sum(1 for w in where.values() if "spec" in w)
    md.append(f"\nCLI options set by at least one test: {out['options_set']} of {out['options_total']} "
              f"({by_spec} by a spec case that runs; the rest only named in a ctest script).")
    if missing_opts:
        md.append(f"Not set by any test ({len(missing_opts)}): " + ", ".join(f"`{n}`" for n in missing_opts))
    unc = [r for r in rows if r["status"] != "covered"]
    if unc:
        md.append("\n## Not covered by an automated test\n")
        for r in unc:
            md.append(f"- **{r['id']}** {r['title']} ({r['status']}{'; planned: ' + '; '.join(r['pending']) if r['pending'] else ''})")
    fails = [r for r in rows if r["run"] == "fail"]
    if fails:
        md.append("\n## Items with a failing run\n")
        for r in fails:
            md.append(f"- **{r['id']}** {r['title']}: " + ", ".join(x["ref"] for x in r["refs"] if x.get("result") == "fail"))
    if problems:
        md.append("\n## Spec problems\n")
        md += [f"- {p}" for p in problems]
    md.append("\n## All items\n\n| ID | status | run | tests (result; per platform) |\n|---|---|---|---|")
    for r in rows:
        cell = []
        for x in r["refs"]:
            t = f"`{x['ref']}`"
            if "result" in x:
                t += f" ({x['result']})"
            if x.get("platforms"):
                t += " " + ", ".join(f"{p}: {v}" for p, v in x["platforms"].items())
            if x["state"] == "broken":
                t += " **broken**"
            if x["state"] == "file":
                t += " (file-level)"
            cell.append(t)
        md.append(f"| {r['id']} | {r['status']} | {r['run']} | " + "<br>".join(cell) + " |")
    text = "\n".join(md) + "\n"
    if a.md:
        with open(a.md, "w", encoding="utf-8") as f:
            f.write(text)
    print(f"{total['items']} items: {total['covered']} covered, {total['file-level']} file-level only, {total['manual']} manual, {total['uncovered']} uncovered; "
          f"options set {out['options_set']}/{out['options_total']}; {len(problems)} problems")
    for p in problems[:30]:
        print("  problem:", p)
    if a.check:
        try:
            stale = specrun.export_json() != read(specrun.MATRIX_JSON)
        except ImportError:
            stale = False
        if stale:
            print("  problem: test/spec/matrix.json is stale (specrun.py --export-json)")
            return 1
        return 1 if problems else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
