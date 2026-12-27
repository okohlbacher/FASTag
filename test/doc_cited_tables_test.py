#!/usr/bin/env python3
# Copyright (c) 2026 Oliver Kohlbacher and contributors
# SPDX-License-Identifier: BSD-3-Clause
"""Every table the documentation cites by a repository path is committed.

Usage: doc_cited_tables_test.py <repo root>
       doc_cited_tables_test.py --self-test

.gitignore ignores *.tsv, so a table that is cited but was never added with
`git add -f` exists only in its author's checkout: on 2026-12-16 the label
corrections table doc/ALKYLATION-REPORT.md had cited since 2026-12-02 turned
out to be missing. This reads README.md and every tracked .md file under doc/
and acceptance/, collects the .tsv and .csv paths they cite, and fails when
one is not tracked (git ls-files).

A citation is
  - a Markdown link target ending in .tsv or .csv (a URL is not checked),
    resolved from the citing file's directory;
  - a path in the text that starts at a top-level directory of the repository
    (acceptance/, bench/, data/, doc/, test/, tools/, ...), resolved from the
    root;
  - a path in the text whose first directory is a tracked directory next to
    the citing file (dha/score/x.tsv in acceptance/1.16/), resolved from there.
{a,b} alternatives are expanded; a glob must match a tracked file; a path with
a placeholder (<...>, $VAR) is not checked. A file under acceptance/archive/
is a copy from a test branch and cites that branch's paths: a path the archive
stores (acceptance/archive/MANIFEST.tsv) counts as present.

test/doc_cited_tables_allow.txt lists the cited paths that are not in the
tree, each with the citing files and a reason (written at run time, kept on a
test branch, or a known gap). An entry that excuses no missing citation fails
too (the file was committed, or the citation is gone), so the list cannot go
stale. Skips (77) outside a git work tree or without git.
"""
from __future__ import annotations

import bisect
import fnmatch
import os
import posixpath
import re
import subprocess
import sys
import tempfile

EXT = (".tsv", ".csv")
ALLOW = "test/doc_cited_tables_allow.txt"
ARCHIVE = "acceptance/archive/"
# [text](target "title") and [label]: target
LINK = re.compile(r"\]\(\s*<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\s*\)|^[ \t]*\[[^\]\n]+\]:[ \t]*<?(\S+?)>?(?:[ \t]|$)", re.M)
# A path in the text: not the tail of a longer path ($H/x.tsv, /scratch/x.tsv,
# <dir>/x.tsv), at least one directory, a brace group may hold spaces.
PATH = re.compile(r"(?<![\w./$~<>\\-])((?:\.\./)*[A-Za-z0-9_][\w.+-]*/(?:[\w.+\-/*?]|\{[^{}\n]*\})*?"
                  r"(?:\.(?:tsv|csv)|\{[^{}\n]*\.(?:tsv|csv)[^{}\n]*\}))(?![\w-])")


def tracked(root: str) -> list[str] | str:
    """The tracked files, or why git could not list them."""
    try:
        top = subprocess.run(["git", "-C", root, "rev-parse", "--show-toplevel"], capture_output=True, check=True)
        out = subprocess.run(["git", "-C", root, "ls-files", "-z"], capture_output=True, check=True)
    except OSError as e:
        return str(e)
    except subprocess.CalledProcessError as e:
        return e.stderr.decode("utf-8", "replace").strip()
    # A source tree unpacked inside another repository is not this one's work tree.
    if os.path.realpath(top.stdout.decode("utf-8", "surrogateescape").strip()) != os.path.realpath(root):
        return f"{root} is not the top of its git work tree"
    return [p for p in out.stdout.decode("utf-8", "surrogateescape").split("\0") if p]


def expand(token: str) -> list[str]:
    """{a,b} alternatives ("res/{a.tsv, b.tsv}" -> res/a.tsv, res/b.tsv)."""
    m = re.search(r"\{([^{}]*)\}", token)
    if not m:
        return [token]
    return [p for alt in m.group(1).split(",") for p in expand(token[: m.start()] + alt.strip() + token[m.end():])]


def dirs_of(paths) -> set[str]:
    out: set[str] = set()
    for p in paths:
        while "/" in p:
            p = p.rsplit("/", 1)[0]
            if p in out:
                break
            out.add(p)
    return out


class Tree:
    def __init__(self, root: str, files: list[str]):
        self.files = set(files)
        self.dirs = dirs_of(files)
        self.tops = {f.split("/", 1)[0] for f in files if "/" in f and not f.startswith(".")}
        # The archive: branch paths it stores, and each archived file's branch path.
        self.arch: set[str] = set()
        self.branch_path: dict[str, str] = {}
        try:
            with open(os.path.join(root, ARCHIVE, "MANIFEST.tsv"), encoding="utf-8") as f:
                head = f.readline().rstrip("\n").split("\t")
                ip, ia = head.index("path"), head.index("archived_as")
                for line in f:
                    cols = line.rstrip("\n").split("\t")
                    if len(cols) > max(ip, ia):
                        self.arch.add(cols[ip])
                        self.branch_path.setdefault(ARCHIVE + cols[ia], cols[ip])
        except (OSError, ValueError):
            pass
        self.arch_dirs = dirs_of(self.arch)

    def present(self, p: str, doc: str) -> bool:
        """Tracked; for an archived copy, also stored by the archive."""
        have = [self.files, self.arch] if doc.startswith(ARCHIVE) else [self.files]
        if any(c in p for c in "*?["):
            return any(fnmatch.fnmatchcase(f, p) for h in have for f in h)
        return any(p in h for h in have)


def citations(doc: str, text: str, tree: Tree) -> list[tuple[int, str]]:
    """(line, repo-relative path) of each .tsv/.csv path the file cites, once."""
    nl = [i for i, c in enumerate(text) if c == "\n"]
    line_of = lambda pos: bisect.bisect_left(nl, pos) + 1
    base = posixpath.dirname(doc)
    # An archived copy's own paths are its test branch's.
    bbase = posixpath.dirname(tree.branch_path.get(doc, doc))
    out: dict[str, int] = {}

    def add(pos: int, p: str) -> None:
        p = posixpath.normpath(p)
        if p not in out and not p.startswith("../"):
            out[p] = line_of(pos)

    spans = []
    for m in LINK.finditer(text):
        spans.append(m.span())
        target = (m.group(1) or m.group(2) or "").split("#", 1)[0].split("?", 1)[0]
        if target.lower().endswith(EXT) and not re.match(r"[a-z][a-z0-9+.-]*:", target, re.I):
            add(m.start(), target.lstrip("/") if target.startswith("/") else posixpath.join(base, target))
    archived_copy = doc in tree.branch_path
    for m in PATH.finditer(text):
        if any(s <= m.start() < e for s, e in spans):
            continue
        for p in expand(m.group(1)):
            p = p.strip()
            if not p.lower().endswith(EXT) or re.search(r"[<>$]", p):
                continue
            lead = re.match(r"(?:\.\./)*[^/]+", p).group(0)
            if lead in tree.tops:
                add(m.start(), p)
                continue
            # Relative to the citing file, when that directory exists there; an
            # archived copy's, on its test branch (as the archive stores it).
            here = posixpath.join(base, p)
            there = posixpath.join(bbase, p)
            if archived_copy and posixpath.normpath(posixpath.join(bbase, lead)) in tree.arch_dirs:
                add(m.start(), here if posixpath.normpath(here) in tree.files else there)
            elif posixpath.normpath(posixpath.join(base, lead)) in tree.dirs:
                add(m.start(), here)
    return sorted(((n, p) for p, n in out.items()), key=lambda x: (x[0], x[1]))


def read_allow(path: str) -> tuple[list[tuple[str, str, str, int]], list[str]]:
    """(cited glob, citing glob, reason, line) entries, and format problems."""
    allow, problems = [], []
    try:
        lines = open(path, encoding="utf-8").read().splitlines()
    except OSError:
        return allow, problems
    for n, line in enumerate(lines, 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        cols = line.split("\t")
        if len(cols) != 3 or not all(c.strip() for c in cols):
            problems.append(f"{ALLOW}:{n}: '<cited path>\\t<citing file>\\t<reason>' expected (globs allowed), got {line!r}")
            continue
        allow.append((cols[0].strip(), cols[1].strip(), cols[2].strip(), n))
    return allow, problems


def check(root: str, files: list[str]) -> tuple[list[str], int, int]:
    """(problems, citations, files read)."""
    tree = Tree(root, files)
    allow, problems = read_allow(os.path.join(root, ALLOW))
    used = set()
    docs = sorted(f for f in files if f == "README.md" or (f.endswith(".md") and f.startswith(("doc/", "acceptance/"))))
    n = 0
    for doc in docs:
        try:
            text = open(os.path.join(root, doc), encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        for line, p in citations(doc, text, tree):
            n += 1
            if tree.present(p, doc):
                continue
            hit = [a for a in allow if fnmatch.fnmatchcase(p, a[0]) and fnmatch.fnmatchcase(doc, a[1])]
            used.update(a[3] for a in hit)
            if not hit:
                problems.append(f"{doc}:{line}: {p} is cited but not tracked (git add -f it, or list it in {ALLOW} with a reason)")
    for cited, citing, _, line in allow:
        if line not in used:
            problems.append(f"{ALLOW}:{line}: {cited} cited in {citing} excuses no missing citation; drop the entry")
    return problems, n, len(docs)


def self_test() -> int:
    """Planted citations: the untracked ones are reported, the tracked, allowed,
    archived, URL and placeholder ones are not; a stale entry is reported."""
    with tempfile.TemporaryDirectory() as d:
        def w(rel: str, s: str) -> None:
            os.makedirs(os.path.join(d, os.path.dirname(rel)), exist_ok=True)
            with open(os.path.join(d, rel), "w", encoding="utf-8") as f:
                f.write(s)
        w("acceptance/x/README.md",
          "See acceptance/x/kept.tsv, acceptance/x/lost.tsv and [rel](sub/kept.csv), [gone](sub/gone.csv),\n"
          "`acceptance/x/res/{kept.tsv, braced.tsv}`, acceptance/x/<run>/a.tsv, $H/acceptance/x/h.tsv,\n"
          "[url](https://example.org/acceptance/x/u.tsv), acceptance/x/run.tsv, acceptance/x/k*.tsv,\n"
          "res/kept.tsv, res/rel-lost.tsv, nodir/free.tsv and /scratch/acceptance/x/far.tsv.\n")
        w("acceptance/archive/MANIFEST.tsv",
          "branch\tbranch_head\tpath\tblob\tarchived_as\n"
          "b\t0\tacceptance/1.0/r.tsv\t0\tb/1.0/r.tsv\nb\t0\tacceptance/1.0/R.md\t0\tb/1.0/R.md\n")
        w("acceptance/archive/b/1.0/R.md", "acceptance/1.0/r.tsv acceptance/1.0/q.tsv r.tsv sub/s.tsv\n")
        w("doc/A.md", "acceptance/x/kept.tsv and acceptance/1.0/r.tsv\n")
        w("README.md", "doc/README.md only\n")
        files = ["README.md", ALLOW, "doc/A.md", "acceptance/x/README.md", "acceptance/x/kept.tsv",
                 "acceptance/x/sub/kept.csv", "acceptance/x/res/kept.tsv", "acceptance/archive/MANIFEST.tsv",
                 "acceptance/archive/b/1.0/R.md", "acceptance/archive/b/1.0/r.tsv"]
        w(ALLOW, "# comment\nacceptance/x/run.tsv\tacceptance/x/README.md\twritten by run.sh\n")
        problems, n, _ = check(d, files)
        got = sorted(p.split(": ", 1)[1].split(" ", 1)[0] for p in problems)
        want = sorted(["acceptance/x/lost.tsv", "acceptance/x/sub/gone.csv", "acceptance/x/res/braced.tsv",
                       "acceptance/x/res/rel-lost.tsv", "acceptance/1.0/q.tsv", "acceptance/1.0/r.tsv"])
        if got != want:
            print(f"self-test FAILED: reported {got}, expected {want}\n  " + "\n  ".join(problems))
            return 1
        # Stale: the file is tracked now; the citing file does not match; malformed.
        w(ALLOW, "acceptance/x/run.tsv\tacceptance/x/README.md\twritten by run.sh\n"
                 "acceptance/x/kept.tsv\t*\tstale\nacceptance/x/lost.tsv\tdoc/*\tother file\nbad line\n")
        problems, _, _ = check(d, files)
        bad = [p for p in problems if p.startswith(ALLOW)]
        if len(bad) != 3:
            print("self-test FAILED: stale or malformed entries not all reported:\n  " + "\n  ".join(bad))
            return 1
        # The case the test is for: both tables are on disk, .gitignore keeps one out of the index.
        g = os.path.join(d, "git")
        w("git/.gitignore", "*.tsv\n")
        w("git/README.md", "acceptance/y/ignored.tsv and acceptance/y/forced.tsv\n")
        w("git/acceptance/y/ignored.tsv", "a\n")
        w("git/acceptance/y/forced.tsv", "a\n")
        try:
            for cmd in (["init", "-q"], ["add", "-A"], ["add", "-f", "acceptance/y/forced.tsv"]):
                subprocess.run(["git", "-C", g] + cmd, capture_output=True, check=True)
        except (OSError, subprocess.CalledProcessError) as e:
            print(f"SKIP: git is needed: {e}")
            return 77
        files = tracked(g)
        problems, _, _ = check(g, files if isinstance(files, list) else [])
        if [p.split(": ", 1)[1].split(" ", 1)[0] for p in problems] != ["acceptance/y/ignored.tsv"]:
            print(f"self-test FAILED: git ls-files {files}; reported:\n  " + "\n  ".join(problems))
            return 1
    print(f"self-test passed ({n} citations in the planted files; an ignored table in a git tree)")
    return 0


def main(argv: list[str]) -> int:
    if argv[1:] == ["--self-test"]:
        return self_test()
    if len(argv) != 2:
        sys.exit(__doc__)
    root = os.path.abspath(argv[1])
    files = tracked(root)
    if isinstance(files, str):
        print(f"SKIP: git cannot list the tracked files of {root}: {files}")
        return 77
    problems, n, ndocs = check(root, files)
    for p in problems:
        print(p)
    if problems:
        print(f"FAIL: {len(problems)} problem(s); {n} cited .tsv/.csv paths in {ndocs} files")
        return 1
    print(f"ok: {n} cited .tsv/.csv paths in {ndocs} files are tracked, archived or listed in {ALLOW}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
