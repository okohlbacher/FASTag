#!/usr/bin/env python3
"""Exclusion list of the 1.21 opt-in preregistrations (acceptance/1.22), shared. Standard library only.

usage: exclusions.py --roots DIR [DIR ...] --fixed FILE --mirror TSV --out exclusions.tsv
                     [--candidates PXD,PXD,... --report report.tsv]
       exclusions.py --dump-mirror catalog.sqlite > mirror.tsv     (on a node: accession, RAW files present)

A PXD is excluded (never eligible) when any of these holds at the time the list is written (a freeze step; the list
and this script are hashed into FROZEN.sha256):
  1. fixed: it is in the preregistration's fixed list (--fixed: one PXD per line, '#' comments), the development and
     validation sets of the option and the sets the preregistration names;
  2. run record: it occurs in a text file under one of --roots (the repository checkout, output/, work/) that is
     not a selection record (below). Any such file counts as a record of use: run manifests, run lists, result
     tables, RESULT and LOG files, scripts that ran it. Conservative by design: a PXD merely written in an
     unlisted note is excluded too;
  3. mirror: the group mirror holds at least one RAW file of it (pxd catalogue, category RAW, not deleted): someone
     fetched its spectra. Author tables fetched for eligibility (no RAW) do not count.
Selection records (SELECTION_GLOBS, matched against the path; '*' crosses '/'): preregistration drafts, run lists of
the 1.21 opt-in preregistrations, their eligibility and draw records (planned.tsv, studies.tsv, eligibility.tsv,
drawn.tsv: the freeze checklist's files, found by its first scan test), review logs of the drafts, candidate pools and
PRIDE listings of earlier selections, exclusion lists, mirror listings, BACKLOG.md and HANDOFF.md. A PXD named only
there was screened or proposed, not used. In the preregistration agents' trees of a work wave (output/w1216-prereg-*,
work/scratch/wave-1216/prereg-*) only the report, selection, sizing, review, PRIDE-listing, exclusion and mirror
files are selection records, and so are the wave's worker and verifier reports (work/scratch/wave-1216/results);
everything else there (dry runs: run lists, STATUS, result.json, logs, scripts that ran) is a run record, so a PXD
used in a development dry run is excluded.
Text files: the extensions in TEXT_EXT, at most 64 MB; .gz and binaries are skipped (counted in the report).
Skipped directories: .git, node_modules, .to-delete-*, build*, target, __pycache__.
"""
import argparse, fnmatch, os, re, sqlite3, sys
from collections import defaultdict

PXD = re.compile(rb"PXD\d{6}")
TEXT_EXT = {".md", ".tsv", ".txt", ".csv", ".json", ".py", ".sh", ".log", ".yml", ".yaml", ".html", ".tex", ".r",
            ".mjs", ".ts", ".tsx", ".cpp", ".h", ".cmake", ".ini", ".toml", ".cfg", ".out", ""}
MAX_BYTES = 64 << 20
SKIP_DIRS = {".git", "node_modules", "target", "__pycache__"}
SELECTION_GLOBS = [
    "*/acceptance/1.22/PREREG-*.md", "*/acceptance/1.22/*/runs.tsv", "*/acceptance/1.22/*/sel/*",
    "*/acceptance/1.22/*/exclusions*.tsv", "*/acceptance/1.22/*/fixed-exclusions.txt",
    "*/acceptance/1.22/*/planned.tsv", "*/acceptance/1.22/*/studies.tsv", "*/acceptance/1.22/*/eligibility.tsv",
    "*/acceptance/1.22/*/drawn.tsv",
    "*/output/backlog-2026-12-08/prereg-optins/*",
    "*/output/w1216-prereg-*/REPORT.md", "*/output/w1216-prereg-*/selection/*", "*/output/w1216-prereg-*/sizing/*",
    "*/output/w1216-prereg-*/review*", "*/work/scratch/wave-1216/prereg-*/review*",
    "*/work/scratch/wave-1216/prereg-*/pride*", "*/work/scratch/wave-1216/prereg-*/exclusions*",
    "*/work/scratch/wave-1216/prereg-*/mirror*", "*/work/scratch/wave-1216/results/*",
    "*/work/scratch/wave-1216/results-interim.txt",
    "*/BACKLOG.md", "*/HANDOFF.md", "*candidates*", "*prescreen*", "*/listing/*", "*SELECTION*.md",
    "*exclude_pxd*", "*mirror_*.txt", "*mirror_and_*.txt",
]


def selection(path):
    return any(fnmatch.fnmatch(path, g) for g in SELECTION_GLOBS)


def scan(roots):
    run_hits, sel_hits, skipped = defaultdict(list), defaultdict(int), 0
    for root in roots:
        for d, dirs, files in os.walk(root):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS and not x.startswith(".to-delete")
                             and not x.startswith("build"))
            for f in sorted(files):
                p = os.path.join(d, f)
                if os.path.splitext(f)[1].lower() not in TEXT_EXT or os.path.islink(p):
                    skipped += f.endswith(".gz"); continue
                try:
                    if os.path.getsize(p) > MAX_BYTES:
                        skipped += 1; continue
                    with open(p, "rb") as fh:
                        found = set(PXD.findall(fh.read()))
                except OSError:
                    skipped += 1; continue
                for a in found:
                    a = a.decode()
                    if selection(p):
                        sel_hits[a] += 1
                    else:
                        run_hits[a].append(p)
    return run_hits, sel_hits, skipped


def dump_mirror(db):
    c = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    print("accession\traw_files")
    for acc, n in c.execute("select accession, sum(case when upper(category) = 'RAW' and coalesce(deleted, 0) = 0 "
                            "and status = 'ok' then 1 else 0 end) from files group by accession order by accession"):
        print(f"{acc}\t{n or 0}")


def main():
    if sys.argv[1:2] == ["--dump-mirror"]:
        return dump_mirror(sys.argv[2])
    ap = argparse.ArgumentParser()
    ap.add_argument("--roots", nargs="+", required=True)
    ap.add_argument("--fixed", required=True)
    ap.add_argument("--mirror", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--candidates", default="")
    ap.add_argument("--report")
    a = ap.parse_args()
    fixed = {l.split("#")[0].strip() for l in open(a.fixed)} - {""}
    mirror = {}
    for l in list(open(a.mirror))[1:]:
        acc, n = l.rstrip("\n").split("\t")
        mirror[acc] = int(n)
    run_hits, sel_hits, skipped = scan([os.path.abspath(r) for r in a.roots])
    excl = {}
    for x in fixed:
        excl[x] = "fixed"
    for x, ps in run_hits.items():
        excl.setdefault(x, f"run record: {ps[0]}")
    for x, n in mirror.items():
        if n > 0:
            excl.setdefault(x, f"mirror: {n} RAW files")
    with open(a.out, "w") as f:
        f.write("pxd\treason\n")
        for x in sorted(excl):
            f.write(f"{x}\t{excl[x]}\n")
    print(f"{len(excl)} excluded ({len(fixed)} fixed, {len(run_hits)} in run records, "
          f"{sum(1 for n in mirror.values() if n)} with RAWs in the mirror); {skipped} files skipped")
    if a.report:
        with open(a.report, "w") as f:
            f.write("pxd\texcluded\treason\trun_record_files\tselection_files\tmirror_raw\tfirst_run_records\n")
            for x in [c for c in a.candidates.split(",") if c]:
                f.write(f"{x}\t{int(x in excl)}\t{excl.get(x, '')}\t{len(run_hits.get(x, []))}\t{sel_hits.get(x, 0)}\t"
                        f"{mirror.get(x, 0)}\t{' | '.join(run_hits.get(x, [])[:3])}\n")


if __name__ == "__main__":
    main()
