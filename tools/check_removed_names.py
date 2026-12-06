#!/usr/bin/env python3
"""Docs and bench must not use an option name or value the CLI removed.

    check_removed_names.py [<repo root>]
    check_removed_names.py --self-test     (the check finds a planted hit and passes a note)

Reads data/cli/removed-options.tsv and scans README.md, BUILDING.md, doc/*.md and the
text files under bench/ for "-<name>" (a removed option) or "-<name> <value>" (a removed
value of a kept option). Each hit is printed with its replacement and the check exits 1,
so a future removal fails CI while a doc or a bench script still uses the old name.

Not a hit:
  - a file in ALLOW: for every name ("*": historical on purpose, e.g. frozen results), or for
    the names removed up to a release ("1.21": design and validation records that still
    name the options of that time; a name removed later is a hit there too);
  - in Markdown, a paragraph or table row that says it is about the past (HISTORY: "removed",
    "until 1.20", "1.20 or older", "FAIL", "PASS", ...); in a code block only the line itself
    counts (a quoted "Error: -x was removed" is not a hit, a command with -x is);
  - in Python, anything but a quoted argv item ("-name"); in shell and YAML, comments;
  - a line carrying the marker "removed-name-ok".
Exits 2 when the table cannot be read.
"""
import re
import sys
from pathlib import Path

# Paths relative to the repo root (a trailing "/" allows a whole folder) -> "*" or a release.
ALLOW = {
    "bench/results/": "*",                    # frozen results of earlier releases
    "bench/tmt_pseudo_filter.py": "*",        # TMT pseudo-tag study: FASTag 1.20 or older only
    "bench/report_tmt_pseudo.py": "*",
    "bench/report_tmt_ga.py": "*",
    "doc/GUI-REVIEW-2026-11-11.md": "*",      # dated reviews
    "doc/GUI-REVIEW-2026-11-20.md": "*",
    "doc/HELP-REVIEW-2026-11-11.md": "*",
    # design and validation records: they name the thresholds and experiments 1.21 fixed or removed
    "doc/ALKYLATION-REPORT.md": "1.21",
    "doc/COMPLEMENT-TOLERANCE.md": "1.21",
    "doc/DESIGN-digest.md": "1.21",
    "doc/HEADER-CHARGE-CHECK.md": "1.21",
    "doc/HYBRID-IONS.md": "1.21",             # quotes the CLI's own "left out of -species" line
    "doc/REAL-CHIMERA-BENCHMARK.md": "1.21",
    "doc/SPECIES-DETECTOR.md": "1.21",
    "doc/TEST-SPEC.md": "1.21",
}
MARKER = "removed-name-ok"
HISTORY = re.compile(r"removed|\buntil 1\.\d|\b1\.\d+(\.\d+)? (and|or) (earlier|older)\b|"
                     r"\b(FAIL|PASS|INCONCLUSIVE)\b|^\s*Error:", re.I | re.M)
CODE = {".py", ".sh", ".yaml", ".yml", ".toml", ".ini", ".cfg"}


def load_table(root):
    rows = []
    for line in (root / "data/cli/removed-options.tsv").read_text().splitlines():
        if not line or line.startswith("#") or line.startswith("name\t"):
            continue
        name, value, replacement, removed_in = line.split("\t")[:4]
        if value.startswith("type:"):
            continue  # an INI item's old type: no command-line spelling to look for
        q = "[\"']?"
        pat = r"(?<![\w-])" + q + "-" + re.escape(name) + q
        if value != "-":
            pat += r"(?:\s*,\s*|\s+)" + q + re.escape(value) + q
        rows.append(("-" + name + ("" if value == "-" else " " + value), replacement, removed_in,
                     re.compile(pat + r"(?![\w-])")))
    return rows


def units(path, lines):
    """Yield (line number, text, context) where context decides whether a hit counts."""
    suffix = path.suffix
    if suffix == ".py":
        for n, line in enumerate(lines, 1):
            yield n, " ".join(m.group(0) for m in re.finditer(r"[\"']-[\w.]+[\"'](?:\s*,\s*[\"'][^\"']*[\"'])?", line)), ""
        return
    if suffix in CODE or suffix == "":
        for n, line in enumerate(lines, 1):
            yield n, re.sub(r"(^|\s)#.*", "", line), ""
        return
    # Markdown / text: paragraphs and table rows; code-fence lines are checked on their own
    fence, para = False, []

    def flush():
        ctx = "\n".join(t for _, t in para)
        for n, t in para:
            yield n, t, ctx
        para.clear()

    for n, line in enumerate(lines, 1):
        if line.lstrip().startswith("```"):
            yield from flush()
            fence = not fence
            continue
        if fence:
            yield n, line, line  # a command is checked; a quoted error message is not
        elif line.lstrip().startswith("|"):
            yield from flush()
            yield n, line, line
        elif not line.strip():
            yield from flush()
        else:
            para.append((n, line))
    yield from flush()


def files(root):
    for p in [root / "README.md", root / "BUILDING.md", *sorted((root / "doc").glob("*.md"))]:
        if p.is_file():
            yield p
    for p in sorted((root / "bench").rglob("*")):
        if (p.is_file() and (p.suffix in CODE or p.suffix in {".md", ".txt"})
                and not {".venv", "__pycache__", "node_modules"} & set(p.parts)):
            yield p


def version(v):
    return tuple(int(x) for x in v.split("."))


def allowed(rel, removed_in):
    for path, upto in ALLOW.items():
        if rel == path or (path.endswith("/") and rel.startswith(path)):
            return upto == "*" or version(removed_in) <= version(upto)
    return False


def self_test():
    import shutil
    import subprocess
    import tempfile
    real = Path(__file__).resolve().parent.parent / "data/cli/removed-options.tsv"
    with tempfile.TemporaryDirectory() as d:
        root = Path(d)
        (root / "data/cli").mkdir(parents=True)
        shutil.copy(real, root / "data/cli/removed-options.tsv")
        (root / "doc").mkdir()
        (root / "doc/A.md").write_text("The flag `-species` was removed in 1.21.\n\n"
                                       "```\nError: -census was removed in 1.21\nFASTag -in x -census\n```\n")
        (root / "bench").mkdir()
        (root / "bench/b.py").write_text('cmd = ["FASTag", "-species_out", "s.tsv", "-subsample_fraction", "0.25"]\n'
                                         '# -diversity in a comment\n')
        r = subprocess.run([sys.executable, __file__, str(root)], capture_output=True, text=True)
        hits = [l.split(": ")[0] for l in r.stdout.splitlines() if not l.startswith("check_removed_names:")]
        want = ["doc/A.md:5", "bench/b.py:1"]
        if r.returncode != 1 or hits != want:
            print(f"self-test FAILED: exit {r.returncode}, hits {hits}, want {want}\n{r.stdout}{r.stderr}")
            return 1
    print("check_removed_names self-test: ok")
    return 0


def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent)
    try:
        rows = load_table(root)
    except (OSError, ValueError) as e:
        print(f"check_removed_names: cannot read the removed-name table: {e}", file=sys.stderr)
        return 2
    hits = scanned = 0
    for p in files(root):
        rel = p.relative_to(root).as_posix()
        try:
            lines = p.read_text(encoding="utf-8").splitlines()
        except (UnicodeDecodeError, OSError):
            continue
        scanned += 1
        for n, text, ctx in units(p, lines):
            if MARKER in lines[n - 1] or (ctx and HISTORY.search(ctx)):
                continue
            for name, replacement, removed_in, pat in rows:
                if pat.search(text) and not allowed(rel, removed_in):
                    hits += 1
                    use = "no replacement" if replacement == "-" else "use " + replacement
                    print(f"{rel}:{n}: {name} was removed ({use}): {lines[n - 1].strip()[:110]}")
    print(f"check_removed_names: {scanned} files, {len(rows)} removed names and values, {hits} hit(s)")
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
