#!/usr/bin/env python3
"""Exclusion list of the 1.21 opt-in preregistrations (acceptance/1.22), shared. Standard library only.

usage: exclusions.py --roots DIR [DIR ...] --fixed FILE --mirror TSV --out exclusions.tsv
                     [--allow FILE] [--candidates PXD,PXD,... --report report.tsv]
       exclusions.py --dump-mirror catalog.sqlite > mirror.tsv     (on a node: accession, RAW files present)

A PXD is excluded (never eligible) when any of these holds at the time the list is written (a freeze step; the list
and this script are hashed into FROZEN.sha256):
  1. fixed: it is in the preregistration's fixed list (--fixed: one PXD per line, '#' comments), the development and
     validation sets of the option and the sets the preregistration names;
  2. run record: it occurs in a text file under one of --roots (the repository checkout, output/, work/) that is
     not a selection record (below). Run records are what a use leaves: run manifests and run lists, run and
     staging logs, FASTag outputs and result tables, dry-run outputs, RESULT and LOG files, scripts that ran it.
     Conservative by design: a file that is neither is counted as a run record, so a PXD merely written in an
     unlisted note is excluded too;
  3. mirror: the group mirror holds at least one RAW file of it (pxd catalogue, category RAW, not deleted): someone
     fetched its spectra. Author tables fetched for eligibility (no RAW) do not count. A --mirror file without the
     dump's header or without a row is refused (exit 2; r1i of PREREG-extension-ppm-stop: a failed dump excluded
     nothing).
Owner exceptions (--allow, r4 2026-12-16): a file of 'PXD  # reason' lines (the owner's grant: who, when, why; a line
without a reason is an error). An allowed PXD is not excluded by rule 2 or 3; it is not written to --out, and the
report and the summary line give its reason and what would have excluded it. A malformed line, or a PXD both fixed
and allowed, is an error (exit 2, nothing written). The file is hashed at the freeze with the other exclusion records.
Selection records name a PXD that was screened, proposed or ranked, not used (SELECTION_GLOBS, matched against the
path, '*' crosses '/'; and PRIDE metadata, by content):
  - preregistration drafts, run lists of the 1.21 opt-in preregistrations, their fixed and allow lists, their
    eligibility and draw records (planned.tsv, studies.tsv, eligibility.tsv, drawn.tsv: the freeze checklist's files,
    found by its first scan test), reserve lists and draw logs, review logs of the drafts;
  - draw orders (`*draw_order*`: a ranked candidate list; a PXD at a rank the draw never reached was not used),
    candidate lists and pools (`*candidates*`, `*/pool.tsv`, `*/pool_v*.tsv`), prescreens, PRIDE listings;
  - PRIDE metadata (r3c, 2026-12-16; file records r4): a .json file that is a PRIDE project record, a PRIDE file
    record, or a non-empty list of them, wherever it lies. Project record: an object with a PXD `accession`, a
    `title` and `projectDescription` or `submissionDate` (a project's description, e.g. the alkylation draw's
    inputs/records/PXD*.json or a keyword search listing). File record: an object with `projectAccessions` (a
    non-empty list of PXDs), a `fileName` and a `fileCategory` (a project's file listing, e.g. PSM-v2's
    a5l-search/fcache/<PXD>.files.json: names, sizes and FTP links, no spectra). Fetching spectra leaves its own
    records (the mirror, run logs, manifests);
  - exclusion lists, ours and other harnesses' (`*exclude_pxd*`, `*exclude-pxd*`, `*excl_pxd*`, `*excluded_pxd*`,
    `*/exclude-*.tsv`, `*/exclude.txt`: they list earlier screens and uses; a use has its own record), mirror
    listings, BACKLOG.md and HANDOFF.md and their dated copies (`*.before-*`);
  - the localization preregistration's pre-freeze files that read author tables only (no RAW, no FASTag):
    recon-loc/ny_truth.py, sizing.py, n5_bound.py and the agents' sizing, n5 and ny folders.
In the preregistration agents' trees of a work wave (output/w1216-prereg-*, work/scratch/wave-1216/prereg-*) only the
report, selection, sizing, n5, ny, review, PRIDE-listing, exclusion and mirror files are selection records, and so
are the wave's worker and verifier reports (work/scratch/wave-1216/results); everything else there (dry runs: run
lists, STATUS, result.json, logs, scripts that ran) is a run record, so a PXD used in a development dry run is
excluded.
Text files: the extensions in TEXT_EXT, at most 64 MB; .gz and binaries are skipped (counted in the report).
Skipped directories: .git, node_modules, .to-delete-*, build*, target, __pycache__.
Each file counts once, by its real path (r5, 2026-12-16): roots that overlap (the freeze command's checkout lies
under work/ when it is a worktree in work/FASTag/.worktrees) do not count a file twice; the path reported is the one
the walk met first (roots in the order given). The summary line gives the number of paths met again.
"""
import argparse, fnmatch, json, os, re, sqlite3, sys
from collections import defaultdict

PXD = re.compile(rb"PXD\d{6}")
PXD_ID = re.compile(r"PXD\d{6}")
TEXT_EXT = {".md", ".tsv", ".txt", ".csv", ".json", ".py", ".sh", ".log", ".yml", ".yaml", ".html", ".tex", ".r",
            ".mjs", ".ts", ".tsx", ".cpp", ".h", ".cmake", ".ini", ".toml", ".cfg", ".out", ""}
MAX_BYTES = 64 << 20
SKIP_DIRS = {".git", "node_modules", "target", "__pycache__"}
SELECTION_GLOBS = [
    "*/acceptance/1.22/PREREG-*.md", "*/acceptance/1.22/*/runs.tsv", "*/acceptance/1.22/*/sel/*",
    "*/acceptance/1.22/*/exclusions*.tsv", "*/acceptance/1.22/*/fixed-exclusions.txt",
    "*/acceptance/1.22/*/allow-exclusions.txt",
    "*/acceptance/1.22/*/planned.tsv", "*/acceptance/1.22/*/studies.tsv", "*/acceptance/1.22/*/eligibility.tsv",
    "*/acceptance/1.22/*/drawn.tsv",
    "*/output/backlog-2026-12-08/prereg-optins/*",
    "*/output/w1216-prereg-*/REPORT.md", "*/output/w1216-prereg-*/selection/*", "*/output/w1216-prereg-*/sizing/*",
    "*/output/w1216-prereg-*/review*", "*/work/scratch/wave-1216/prereg-*/review*",
    "*/work/scratch/wave-1216/prereg-*/pride*", "*/work/scratch/wave-1216/prereg-*/exclusions*",
    "*/work/scratch/wave-1216/prereg-*/mirror*", "*/work/scratch/wave-1216/results/*",
    "*/work/scratch/wave-1216/results-interim.txt",
    "*/output/w1216-prereg-*/n5/*", "*/output/w1216-prereg-*/ny/*",
    "*/acceptance/1.22/*/reserves*.tsv", "*/acceptance/1.22/*/draw*.log",
    "*/acceptance/1.22/recon-loc/ny_truth.py", "*/acceptance/1.22/*/sizing.py", "*/acceptance/1.22/*/n5_bound.py",
    "*/BACKLOG.md", "*/HANDOFF.md", "*/BACKLOG.before-*", "*/HANDOFF.before-*",
    "*candidates*", "*prescreen*", "*/listing/*", "*SELECTION*.md", "*draw_order*", "*/pool.tsv", "*/pool_v*.tsv",
    "*exclude_pxd*", "*exclude-pxd*", "*excl_pxd*", "*excluded_pxd*", "*/exclude-*.tsv", "*/exclude.txt",
    "*mirror_*.txt", "*mirror_and_*.txt",
]


def pride_record(x):
    return (isinstance(x, dict) and isinstance(x.get("accession"), str) and PXD_ID.fullmatch(x["accession"])
            and "title" in x and ("projectDescription" in x or "submissionDate" in x))


def pride_file(x):
    pa = x.get("projectAccessions") if isinstance(x, dict) else None
    return (isinstance(pa, list) and len(pa) > 0 and all(isinstance(a, str) and PXD_ID.fullmatch(a) for a in pa)
            and isinstance(x.get("fileName"), str) and "fileCategory" in x)


def pride_metadata(path, data):
    """A PRIDE project or file record, or a non-empty list of them (a search listing, a project's file listing):
    metadata, not a use."""
    if not path.lower().endswith(".json"):
        return False
    try:
        o = json.loads(data)
    except (ValueError, RecursionError):
        return False
    rec = lambda x: pride_record(x) or pride_file(x)
    return rec(o) or (isinstance(o, list) and len(o) > 0 and all(rec(x) for x in o))


def selection(path, data=b""):
    return any(fnmatch.fnmatch(path, g) for g in SELECTION_GLOBS) or pride_metadata(path, data)


def scan(roots):
    """Hits per PXD: run-record paths, selection-record count, skipped files, paths met again. A file is identified by
    its real path (the real directory plus the name: a symbolic link to a file stays a link and is skipped, as before);
    only the first path met counts."""
    run_hits, sel_hits, skipped, seen, again = defaultdict(list), defaultdict(int), 0, set(), 0
    for root in roots:
        for d, dirs, files in os.walk(root):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS and not x.startswith(".to-delete")
                             and not x.startswith("build"))
            real_d = os.path.realpath(d)
            for f in sorted(files):
                p = os.path.join(d, f)
                key = os.path.join(real_d, f)
                if key in seen:
                    again += 1; continue
                seen.add(key)
                if os.path.splitext(f)[1].lower() not in TEXT_EXT or os.path.islink(p):
                    skipped += f.endswith(".gz"); continue
                try:
                    if os.path.getsize(p) > MAX_BYTES:
                        skipped += 1; continue
                    with open(p, "rb") as fh:
                        data = fh.read()
                    found = set(PXD.findall(data))
                except OSError:
                    skipped += 1; continue
                sel = bool(found) and selection(p, data)
                for a in found:
                    a = a.decode()
                    if sel:
                        sel_hits[a] += 1
                    else:
                        run_hits[a].append(p)
    return run_hits, sel_hits, skipped, again


def dump_mirror(db):
    c = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    print("accession\traw_files")
    for acc, n in c.execute("select accession, sum(case when upper(category) = 'RAW' and coalesce(deleted, 0) = 0 "
                            "and status = 'ok' then 1 else 0 end) from files group by accession order by accession"):
        print(f"{acc}\t{n or 0}")


def fail(msg):
    print(f"exclusions.py: {msg}", file=sys.stderr)
    sys.exit(2)


def main():
    if sys.argv[1:2] == ["--dump-mirror"]:
        return dump_mirror(sys.argv[2])
    ap = argparse.ArgumentParser()
    ap.add_argument("--roots", nargs="+", required=True)
    ap.add_argument("--fixed", required=True)
    ap.add_argument("--mirror", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--allow")
    ap.add_argument("--candidates", default="")
    ap.add_argument("--report")
    a = ap.parse_args()
    fixed = {l.split("#")[0].strip() for l in open(a.fixed)} - {""}
    allow = {}
    for l in open(a.allow) if a.allow else []:
        x, _, why = l.partition("#")
        x, why = x.strip(), why.strip()
        if not x:
            continue
        if not PXD_ID.fullmatch(x) or not why:
            fail(f"{a.allow}: '{l.strip()}' is not 'PXD  # reason'")
        if x in fixed:
            fail(f"{x} is both fixed and allowed")
        allow[x] = why
    mirror = {}
    lines = list(open(a.mirror))
    # A failed --dump-mirror (ssh down, wrong path) leaves an empty or headerless file, which would exclude nothing by
    # rule 3 (r1i of PREREG-extension-ppm-stop, 2026-12-18): refused.
    if not lines or lines[0].rstrip("\n") != "accession\traw_files" or len(lines) < 2:
        fail(f"{a.mirror}: not a --dump-mirror listing (header 'accession<TAB>raw_files' and at least one row)")
    for l in lines[1:]:
        acc, n = l.rstrip("\n").split("\t")
        mirror[acc] = int(n)
    run_hits, sel_hits, skipped, again = scan([os.path.abspath(r) for r in a.roots])
    excl = {}
    for x in fixed:
        excl[x] = "fixed"
    for x, ps in run_hits.items():
        excl.setdefault(x, f"run record: {ps[0]}")
    for x, n in mirror.items():
        if n > 0:
            excl.setdefault(x, f"mirror: {n} RAW files")
    allowed = {x: excl.pop(x, "") for x in allow}  # x -> what would have excluded it ('' if nothing)
    with open(a.out, "w") as f:
        f.write("pxd\treason\n")
        for x in sorted(excl):
            f.write(f"{x}\t{excl[x]}\n")
    print(f"{len(excl)} excluded ({len(fixed)} fixed, {len(run_hits)} in run records, "
          f"{sum(1 for n in mirror.values() if n)} with RAWs in the mirror); {skipped} files skipped; "
          f"{again} paths met again through overlapping roots (counted once)")
    for x in sorted(allowed):
        print(f"allowed (owner exception): {x}: {allow[x]}; would be: {allowed[x] or 'not excluded'} "
              f"({len(run_hits.get(x, []))} run records, {mirror.get(x, 0)} RAWs in the mirror)")
    if a.report:
        with open(a.report, "w") as f:
            f.write("pxd\texcluded\treason\trun_record_files\tselection_files\tmirror_raw\tfirst_run_records\n")
            for x in [c for c in a.candidates.split(",") if c]:
                why = f"allowed: {allow[x]}; would be: {allowed[x] or 'not excluded'}" if x in allow else excl.get(x, "")
                f.write(f"{x}\t{int(x in excl)}\t{why}\t{len(run_hits.get(x, []))}\t{sel_hits.get(x, 0)}\t"
                        f"{mirror.get(x, 0)}\t{' | '.join(run_hits.get(x, [])[:3])}\n")


if __name__ == "__main__":
    main()
