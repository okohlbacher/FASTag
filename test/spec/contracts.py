"""Output contracts and invariants of the spec-driven CLI tests (doc/TEST-SPEC.md 4).

A contract checks one output file on its own: that it parses, that its header
is the documented one (columns the run's options add included), and the value
domains of its columns. An invariant checks a relation: between a file and the
run's stdout, between two outputs of the run, or between a file and the
options the run was given. Both return a list of failure messages (empty: it
holds). Standard library only: ctest runs this with whatever python3 the
machine has.
"""

from __future__ import annotations

import json
import math
import os
import re
import xml.etree.ElementTree as ET
from typing import Callable

# ---------------------------------------------------------------- helpers


def read_tsv(path: str) -> tuple[list[str], list[list[str]]]:
    """Header and rows of a TSV, '#' comment lines skipped, CR stripped."""
    header: list[str] | None = None
    rows: list[list[str]] = []
    with open(path, encoding="utf-8", errors="replace", newline="") as f:
        for line in f:
            line = line.rstrip("\n").rstrip("\r")
            if not line or line.startswith("#"):
                continue
            cells = line.split("\t")
            if header is None:
                header = cells
            else:
                rows.append(cells)
    return header or [], rows


def as_float(s: str) -> float | None:
    try:
        v = float(s)
    except ValueError:
        return None
    return v if math.isfinite(v) else None


def longform(path: str) -> dict[tuple[str, str], str]:
    """A section/key/value report as {(section, key): value}."""
    _, rows = read_tsv(path)
    return {(r[0], r[1]): r[2] for r in rows if len(r) >= 3}


def arg_value(args: list[str], name: str) -> str | None:
    """The value after -name (None when absent or a bare switch)."""
    flag = "-" + name
    if flag not in args:
        return None
    i = len(args) - 1 - args[::-1].index(flag)  # the last occurrence wins, as on the CLI
    if i + 1 < len(args) and not re.match(r"^-[a-z_]", args[i + 1]):
        return args[i + 1]
    return ""


def arg_values(args: list[str], name: str) -> list[str]:
    flag = "-" + name
    if flag not in args:
        return []
    i = len(args) - args[::-1].index(flag)
    out = []
    while i < len(args) and not re.match(r"^-[a-z_]", args[i]):
        out.append(args[i])
        i += 1
    return out


def has_column(args: list[str], name: str) -> bool:
    """-columns lists name (1.21; the flags -terminus, -proforma and -res_conf until 1.20)."""
    return name in arg_values(args, "columns")


class Ctx:
    """What a contract may look at besides its file."""

    def __init__(self, case: dict, args: list[str], stdout: str, stderr: str, workdir: str, version: str | None, input_path: str | None):
        self.case = case
        self.args = args
        self.stdout = stdout
        self.stderr = stderr
        self.workdir = workdir
        self.version = version
        self.input_path = input_path

    def path(self, rel: str) -> str:
        return os.path.join(self.workdir, rel)


Contract = Callable[[str, Ctx, dict], list[str]]

# ---------------------------------------------------------------- contracts

TAGS_BASE = ["spectrum", "tag", "length", "charge", "nterm_mass", "cterm_mass", "extended", "gapped", "evalue", "min_conf", "mean_conf", "fasta_hit"]
# The header in FASTag's order (src/FASTagReports.cpp tagHeader_): each
# optional column group after the base columns, when the run's options add it.
def _fp(a: list[str]) -> bool:
    return bool(arg_value(a, "fasta")) and (arg_value(a, "fasta_proteins") or "0") != "0"


def hypotheses_on(a: list[str]) -> bool:
    """PrecursorHypotheses.h HypParam::isDefault() negated."""
    return ((arg_value(a, "unknown_charge") or "assume2") != "assume2"
            or any(v != "0" for v in arg_values(a, "precursor_isotope_errors"))
            or arg_value(a, "check_header_charge") == "both")


def tags_header(a: list[str]) -> tuple[list[str], list[str]]:
    """The expected header, and the columns that may or may not be there
    (-ion_series auto adds ion_series only when the run has c/z spectra)."""
    h = list(TAGS_BASE)
    maybe: list[str] = []
    if has_column(a, "proforma"):
        h.append("proforma")
    if has_column(a, "res_conf"):
        h.append("res_conf")
    if arg_value(a, "usi_collection"):
        h.append("usi")
    if hypotheses_on(a):
        h += ["prec_charge", "charge_src", "iso_offset", "selected"]
    ion = arg_value(a, "ion_series") or "by"
    if ion == "cz":
        h.append("ion_series")
    elif ion in ("auto", "ax") or (arg_value(a, "ion_series_hybrid") or "by") == "both":
        maybe.append("ion_series")
    if has_column(a, "terminus"):
        h += ["series", "terminus"]
    if _fp(a):
        h += ["db_proteins", "db_genes", "db_protein_count"]
    if arg_value(a, "entrapment_fasta"):
        h.append("q_db")  # FASTag.cpp's q_db post-pass appends it last
    return h, maybe


RESIDUES = re.compile(r"^[A-Z]+$")


def c_tags(path: str, ctx: Ctx, opt: dict) -> list[str]:
    errs: list[str] = []
    header, rows = read_tsv(path)
    want, maybe = tags_header(ctx.args)
    if header != want and [c for c in header if c not in maybe] == want:
        want = header
    if header != want and sorted(header) == sorted(want):
        errs.append(f"tags columns in another order: {header}")
        return errs
    if header != want:
        errs.append(f"tags header {header} != expected {want}")
        return errs
    col = {c: i for i, c in enumerate(header)}
    if opt.get("min_rows", 1) and len(rows) < opt.get("min_rows", 1):
        errs.append(f"tags: {len(rows)} rows, expected at least {opt.get('min_rows', 1)}")
    max_tags = int(arg_value(ctx.args, "max_tags") or 50)
    # -max_evalue defaults to 20; 0 disables it. A gapped row's printed
    # E-value includes -gap_penalty (default 100), the cutoff does not.
    max_ev = as_float(arg_value(ctx.args, "max_evalue") or "20") or 0.0
    gap_pen = as_float(arg_value(ctx.args, "gap_penalty") or "100") or 1.0
    seeds = [int(x) for x in arg_values(ctx.args, "tag_length")] or [3]
    ext = int(arg_value(ctx.args, "extension") or 0)
    per_spec: dict[str, int] = {}
    bad = 0
    for r in rows:
        if len(r) != len(header):
            errs.append(f"tags: row with {len(r)} cells, header has {len(header)}: {r[:3]}")
            bad += 1
            if bad > 3:
                break
            continue
        per_spec[r[0]] = per_spec.get(r[0], 0) + 1
        tag = r[col["tag"]]
        gaps = r[col["gapped"]] == "1"
        n = int(r[col["length"]]) if r[col["length"]].isdigit() else -1
        if gaps and (n < 1 or not tag or not re.match(r"^[A-Z\[\]()0-9.+\-/]+$", tag)):
            errs.append(f"tags: gapped row tag {tag!r} length {r[col['length']]}")
        if not gaps and (not RESIDUES.match(tag) or n != len(tag)):
            errs.append(f"tags: tag {tag!r} length column {r[col['length']]}")
        if not gaps and not (min(seeds) <= n <= max(seeds) + 2 * ext):
            errs.append(f"tags: length {n} outside [{min(seeds)}, {max(seeds) + 2 * ext}] (seeds {seeds}, extension {ext})")
        ev = as_float(r[col["evalue"]])
        if ev is None or ev < 0:
            errs.append(f"tags: evalue {r[col['evalue']]!r}")
        elif max_ev > 0 and (ev / gap_pen if gaps else ev) > max_ev * (1 + 1e-5):
            errs.append(f"tags: evalue {ev}{' (gapped, penalty ' + str(gap_pen) + ')' if gaps else ''} above -max_evalue {max_ev}")
        for c in ("min_conf", "mean_conf"):
            v = as_float(r[col[c]])
            if v is None or not (0 <= v <= 1):
                errs.append(f"tags: {c} {r[col[c]]!r} not in [0,1]")
        for c, ok in (("charge", lambda v: v >= 1), ("extended", lambda v: v in (0, 1)), ("gapped", lambda v: v in (0, 1))):
            v = r[col[c]]
            if not v.isdigit() or not ok(int(v)):
                errs.append(f"tags: {c} {v!r} out of its domain")
        for c in ("nterm_mass", "cterm_mass"):
            if as_float(r[col[c]]) is None:
                errs.append(f"tags: {c} {r[col[c]]!r} is not a number")
        mn, me = as_float(r[col["min_conf"]]), as_float(r[col["mean_conf"]])
        if mn is not None and me is not None and mn > me + 1e-3:
            errs.append(f"tags: min_conf {mn} above mean_conf {me}")
        # efwd/erev: a match in the entrapment database only (FASTagOptions.cpp -fasta_hit).
        if r[col["fasta_hit"]] not in ("-", "fwd", "rev", "both", "efwd", "erev"):
            errs.append(f"tags: fasta_hit {r[col['fasta_hit']]!r}")
        if arg_value(ctx.args, "fasta") and r[col["fasta_hit"]] == "-":
            errs.append("tags: -fasta given but a row has no fasta_hit")
        if "res_conf" in col and not gaps:
            parts = r[col["res_conf"]].split()
            if len(parts) != len(tag) or not all(p.isdigit() and 0 <= int(p) <= 100 for p in parts):
                errs.append(f"tags: res_conf {r[col['res_conf']]!r} for tag {tag}")
        # ProForma spells I and L as J (isobaric), as FASTag reads them.
        if "proforma" in col and not gaps and re.sub("[IL]", "J", tag) not in re.sub("[IL]", "J", r[col["proforma"]]):
            errs.append(f"tags: proforma {r[col['proforma']]!r} does not hold {tag}")
        if "usi" in col and not re.match(r"^mzspec:" + re.escape(arg_value(ctx.args, "usi_collection") or "") + r":[^:]+:(scan|index|nativeId):\S+", r[col["usi"]]):
            errs.append(f"tags: usi {r[col['usi']]!r}")
        if "db_protein_count" in col and not r[col["db_protein_count"]].isdigit():
            errs.append(f"tags: db_protein_count {r[col['db_protein_count']]!r}")
        if len(errs) > 10:
            errs.append("tags: (more errors cut)")
            break
    if max_tags > 0:
        over = {s: n for s, n in per_spec.items() if n > max_tags * max(1, len(seeds))}
        if over:
            errs.append(f"tags: {len(over)} spectra above -max_tags {max_tags}, e.g. {next(iter(over.items()))}")
    return errs


LONG_HEADER = ["section", "key", "value", "n", "description"]


def c_longform(path: str, ctx: Ctx, opt: dict) -> list[str]:
    """digest, label, alkylation, alkylation_tags, massgap, qc, census_summary."""
    errs: list[str] = []
    header, rows = read_tsv(path)
    if header != LONG_HEADER:
        return [f"long-form header {header} != {LONG_HEADER}"]
    for r in rows:
        if len(r) != 5:
            errs.append(f"long-form row with {len(r)} cells: {r[:2]}")
            break
    kv = {(r[0], r[1]): r[2] for r in rows if len(r) >= 3}
    if ctx.version and kv.get(("run", "version")) not in (ctx.version,):
        errs.append(f"run/version {kv.get(('run', 'version'))!r} != CLI version {ctx.version!r}")
    if ctx.input_path and kv.get(("run", "input")) != os.path.basename(ctx.input_path.rstrip("/\\")):
        errs.append(f"run/input {kv.get(('run', 'input'))!r} != {os.path.basename(ctx.input_path)!r}")
    for sec in opt.get("sections", []):
        if not any(r[0] == sec for r in rows):
            errs.append(f"long-form: no section {sec!r}")
    for key in opt.get("keys", []):
        s, k = key.split("/", 1)
        if (s, k) not in kv:
            errs.append(f"long-form: no key {key}")
    return errs


def c_table(path: str, ctx: Ctx, opt: dict) -> list[str]:
    """A plain TSV with a fixed leading header (opt.columns) and typed columns."""
    errs: list[str] = []
    header, rows = read_tsv(path)
    want = opt.get("columns", [])
    if header[: len(want)] != want:
        return [f"{opt.get('name', 'table')} header starts {header[:len(want)]} != {want}"]
    if opt.get("exact") and header != want:
        errs.append(f"{opt.get('name', 'table')} header {header} has extra columns beyond {want}")
    if len(rows) < opt.get("min_rows", 0):
        errs.append(f"{opt.get('name', 'table')}: {len(rows)} rows < {opt.get('min_rows')}")
    col = {c: i for i, c in enumerate(header)}
    for r in rows:
        if len(r) != len(header):
            errs.append(f"{opt.get('name', 'table')}: row with {len(r)} cells, header {len(header)}")
            break
    for c, kind in (opt.get("types") or {}).items():
        if c not in col:
            continue
        for r in rows:
            v = r[col[c]] if col[c] < len(r) else ""
            if kind == "int-" and not re.match(r"^(-?\d+|-)$", v):
                errs.append(f"{c}={v!r} not an int or '-'")
                break
            if kind == "int" and not re.match(r"^-?\d+$", v):
                errs.append(f"{c}={v!r} not an int")
                break
            if kind == "num" and v not in ("-", "NA", "nan", "") and as_float(v) is None:
                errs.append(f"{c}={v!r} not a number")
                break
            if kind == "prob" and v not in ("-", "NA") and not (as_float(v) is not None and 0 <= float(v) <= 1):
                errs.append(f"{c}={v!r} not in [0,1]")
                break
            if isinstance(kind, list) and v not in kind:
                errs.append(f"{c}={v!r} not in {kind}")
                break
    return errs


def c_keyvalue(path: str, ctx: Ctx, opt: dict) -> list[str]:
    """-delta_counts_out: key/value rows; every check_* row is 'ok'."""
    header, rows = read_tsv(path)
    if header != ["key", "value"]:
        return [f"key/value header {header}"]
    errs = [f"{r[0]} = {r[1] if len(r) > 1 else '(no value)'}" for r in rows if r[0].startswith("check_") and (len(r) < 2 or r[1] != "ok")]
    if not any(r[0].startswith("check_") for r in rows):
        errs.append("no check_* rows")
    return errs


def c_fasta(path: str, ctx: Ctx, opt: dict) -> list[str]:
    n = 0
    seq_ok = True
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith(">"):
                n += 1
            elif line.strip() and not re.match(r"^[A-Za-z*]+$", line.strip()):
                seq_ok = False
    errs = []
    if n < opt.get("min_entries", 1):
        errs.append(f"FASTA has {n} entries")
    if not seq_ok:
        errs.append("FASTA has a sequence line with non-residue characters")
    return errs


def c_json(path: str, ctx: Ctx, opt: dict) -> list[str]:
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
    except Exception as e:  # noqa: BLE001
        return [f"not JSON: {e}"]
    errs = []
    for k in opt.get("keys", []):
        if k not in doc:
            errs.append(f"JSON has no key {k!r}")
    return errs


def c_jsonl(path: str, ctx: Ctx, opt: dict) -> list[str]:
    errs = []
    records = []
    with open(path, encoding="utf-8") as f:
        for i, line in enumerate(f):
            if not line.strip():
                continue
            try:
                records.append(json.loads(line))
            except Exception as e:  # noqa: BLE001
                errs.append(f"line {i + 1} not JSON: {e}")
                break
    kinds = {r.get("record") for r in records if isinstance(r, dict)}
    for k in opt.get("records", []):
        if k not in kinds:
            errs.append(f"no record {k!r} (have {sorted(x for x in kinds if x)})")
    if opt.get("native_id"):
        # The spectrum's peaks: n m/z values, n intensities, m/z ascending.
        ok = [r for r in records if isinstance(r, dict) and r.get("native_id") == opt["native_id"]
              and isinstance(r.get("mz"), list) and len(r["mz"]) == r.get("n") == len(r.get("int") or []) and r["mz"] == sorted(r["mz"]) and r["n"] > 0]
        if not ok:
            errs.append(f"no record of {opt['native_id']!r} with n peaks (mz, int)")
    if ctx.version and records and isinstance(records[0], dict) and "version" in records[0] and records[0]["version"] != ctx.version:
        errs.append(f"record version {records[0]['version']} != {ctx.version}")
    return errs


def c_params(path: str, ctx: Ctx, opt: dict) -> list[str]:
    """A Comet or MSFragger .params file: key = value lines, the database named."""
    keys = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.split("#", 1)[0].strip()
            if "=" in s:
                k, v = s.split("=", 1)
                keys[k.strip()] = v.strip()
    errs = [f"no {k} in .params" for k in opt.get("keys", []) if k not in keys]
    return errs


def c_xml(path: str, ctx: Ctx, opt: dict) -> list[str]:
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as e:
        return [f"not well-formed XML: {e}"]
    tag = root.tag.split("}", 1)[-1]
    if opt.get("root") and tag != opt["root"]:
        return [f"XML root {tag} != {opt['root']}"]
    return []


def c_mztab(path: str, ctx: Ctx, opt: dict) -> list[str]:
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    errs = []
    if not any(l.startswith("MTD\tmzTab-version") for l in lines):
        errs.append("no MTD mzTab-version")
    if opt.get("psm") and not any(l.startswith("PSH\t") for l in lines):
        errs.append("no PSH header")
    return errs


def c_mzml(path: str, ctx: Ctx, opt: dict) -> list[str]:
    text = open(path, encoding="utf-8", errors="replace").read()
    errs = []
    if "<mzML" not in text:
        errs.append("no <mzML element")
    m = re.search(r'<spectrumList[^>]*count="(\d+)"', text)
    if not m:
        errs.append("no spectrumList count")
    return errs


def c_ini(path: str, ctx: Ctx, opt: dict) -> list[str]:
    """-write_ini: well-formed, and every option of the GUI manifest is an ITEM."""
    errs = c_xml(path, ctx, {"root": "PARAMETERS"})
    if errs:
        return errs
    names = set(re.findall(r'<ITEM(?:LIST)? name="([^"]+)"', open(path, encoding="utf-8").read()))
    man = opt.get("_manifest") or []
    missing = [n for n in man if n not in names]
    if missing:
        errs.append(f"{len(missing)} manifest options not in -write_ini: {missing[:8]}")
    return errs


def c_nonempty(path: str, ctx: Ctx, opt: dict) -> list[str]:
    return [] if os.path.getsize(path) > 0 else ["empty file"]


CONTRACTS: dict[str, Contract] = {
    "tags": c_tags,
    "longform": c_longform,
    "table": c_table,
    "keyvalue": c_keyvalue,
    "fasta": c_fasta,
    "json": c_json,
    "jsonl": c_jsonl,
    "params": c_params,
    "xml": c_xml,
    "mztab": c_mztab,
    "mzml": c_mzml,
    "ini": c_ini,
    "nonempty": c_nonempty,
}

# Named table contracts (contract: table, table: <name>), the columns as the
# CLI writes them (doc/TEST-SPEC.md 4.3).
TABLES: dict[str, dict] = {
    "census": {"columns": ["index", "spectrum", "rt", "precursor_mz", "charge_given", "charge_used", "n_peaks", "n_peaks_kept", "n_edges", "n_compl", "int_gini", "status"],
               "types": {"index": "int", "n_peaks": "int", "status": ["tagged", "placed", "no_tags", "filtered", "empty", "no_precursor", "no_signal", "bad_precursor", "too_few_peaks"]}},
    "census_sorted": {"columns": ["ident_rank", "index", "spectrum"], "types": {"ident_rank": "int", "index": "int"}},
    "glyco": {"columns": ["spectrum", "n_oxonium", "oxonium_frac", "glyco", "ions"], "exact": True, "types": {"n_oxonium": "int", "oxonium_frac": "num", "glyco": ["0", "1"]}},
    "species": {"columns": ["rank", "taxid", "name", "observed", "adjusted", "expected", "log_pvalue", "qvalue"], "types": {"taxid": "int", "observed": "int", "adjusted": "num", "expected": "num", "qvalue": "prob"}},
    "recon": {"columns": ["spectrum", "tag", "protein", "peptide", "pos", "reversed", "nterm_match", "cterm_match", "delta_mass", "region", "delta_interp"],
              "types": {"pos": "int", "reversed": ["0", "1"], "delta_mass": "num"}},
    "delta": {"columns": ["delta", "spectra", "top_interps", "localized", "residues", "unlocalized", "unimod"], "types": {"delta": "num", "spectra": "int"}},
    "delta_spectra": {"columns": ["spectrum", "delta", "row", "interp", "peptide", "site"], "types": {"delta": "num"}},
    "shortlist": {"columns": ["rank", "accession", "spectra", "peptides", "exact_spectra", "gapped_spectra", "weighted", "nsaf", "best_evalue", "length", "kept", "reason"],
                  "types": {"rank": "int-", "spectra": "int", "kept": ["0", "1"]}},
    "check_header": {"columns": ["index", "native_id", "precursor_mz", "header_charge", "call_charge", "call_src", "basis"], "types": {"index": "int"}},
}

# ---------------------------------------------------------------- invariants


# '139 MS2 spectra, 5913 tags', with a filter database '... 6615 tags -> 32 after filtering'.
SUMMARY = re.compile(r"^(\d+) MS2 spectra, (\d+) tags(?: -> (\d+) after filtering)?$", re.M)


def ms2_count(ctx: Ctx) -> int | None:
    m = SUMMARY.search(ctx.stdout)
    return int(m.group(1)) if m else None


def i_tags_rows_match_stdout(ctx: Ctx, p: dict) -> list[str]:
    m = SUMMARY.search(ctx.stdout)
    if not m:
        return ["stdout has no 'N MS2 spectra, M tags' line"]
    if m.group(3) is not None:
        _, rows = read_tsv(ctx.path(p["file"]))
        return [] if len(rows) == int(m.group(3)) else [f"tags file has {len(rows)} rows, stdout says {m.group(3)} after filtering"]
    _, rows = read_tsv(ctx.path(p["file"]))
    # 'M tags' counts every tag; the default leaves the subsumed ones out of -out (-keep_subsumed_tags keeps them).
    d = re.search(r"^Subsumed tags dropped: (\d+)", ctx.stdout, re.M)
    want = int(m.group(2)) - (int(d.group(1)) if d else 0)
    return [] if len(rows) == want else [f"tags file has {len(rows)} rows, stdout says {m.group(2)} tags less {d.group(1) if d else 0} subsumed"]


def i_rows_equal_ms2(ctx: Ctx, p: dict) -> list[str]:
    n = ms2_count(ctx)
    _, rows = read_tsv(ctx.path(p["file"]))
    if n is None:
        return ["no MS2 count on stdout"]
    return [] if len(rows) == n else [f"{p['file']}: {len(rows)} rows, {n} MS2 spectra"]


def i_census_consistent(ctx: Ctx, p: dict) -> list[str]:
    """census rows == ms2_processed; status counts == count_* keys; the ranking is a permutation."""
    errs = []
    h, rows = read_tsv(ctx.path(p["census"]))
    kv = longform(ctx.path(p["summary"]))
    # One row per MS/MS spectrum seen, processed or not (ms2_total).
    total = kv.get(("census", "ms2_total"))
    if total is None or not str(total).isdigit() or int(total) != len(rows):
        errs.append(f"census has {len(rows)} rows, summary ms2_total {total}")
    sp = h.index("spectrum")
    if len({r[sp] for r in rows}) != len(rows):
        errs.append("census: a spectrum has more than one row")
    st = h.index("status") if "status" in h else None
    if st is not None:
        counts: dict[str, int] = {}
        for r in rows:
            counts[r[st]] = counts.get(r[st], 0) + 1
        # Every status of the table has its count in the summary, and every
        # count of the summary is the table's (a missing key is a failure).
        keys = {k[1][6:]: v for k, v in kv.items() if k[0] == "census" and k[1].startswith("count_")}
        for status in set(counts) | set(keys):
            want = counts.get(status, 0)
            got = keys.get(status)
            if got is None:
                errs.append(f"summary has no count_{status} ({want} census rows)")
            elif not str(got).isdigit() or int(got) != want:
                errs.append(f"summary count_{status}={got} but {want} census rows")
    if p.get("sorted"):
        hs, srows = read_tsv(ctx.path(p["sorted"]))
        # The ranking holds the census rows themselves (each census column the same), reordered.
        lost = [c for c in h if c not in hs]
        if lost:
            errs.append(f"census_sorted lacks census columns {lost[:5]}")
        shared = [c for c in h if c in hs]
        a = sorted(tuple(r[h.index(c)] for c in shared) for r in rows)
        b = sorted(tuple(r[hs.index(c)] for c in shared) for r in srows)
        if a != b:
            errs.append("census_sorted is not a permutation of the census rows (same columns, same values)")
        ranks = [int(r[0]) if r[0].isdigit() else -1 for r in srows]
        if ranks != list(range(1, len(srows) + 1)):
            errs.append("ident_rank is not 1..N in file order")
        ir = kv.get(("census_score", "ident_rows"))
        if ir is not None and int(ir) != len(srows):
            errs.append(f"summary ident_rows {ir} != {len(srows)} ranked rows")
    return errs


def i_glyco_matches_stdout(ctx: Ctx, p: dict) -> list[str]:
    m = re.search(r"^Glyco: (\d+) of (\d+) processed MS2 spectra", ctx.stdout, re.M)
    if not m:
        return ["no Glyco: line on stdout"]
    h, rows = read_tsv(ctx.path(p["file"]))
    flagged = sum(1 for r in rows if r[h.index("glyco")] == "1")
    errs = []
    if flagged != int(m.group(1)):
        errs.append(f"glyco: {flagged} rows flagged, stdout says {m.group(1)}")
    if len(rows) != int(m.group(2)):
        errs.append(f"glyco: {len(rows)} rows, stdout says {m.group(2)} processed")
    return errs


def i_recon_subset_of_tags(ctx: Ctx, p: dict) -> list[str]:
    """Every spectrum of -recon_out carries a reported tag. Placements count
    every tag, -out leaves subsumed ones out (the default), so the tag
    itself must be in -out only with -keep_subsumed_tags (strict)."""
    ht, tags = read_tsv(ctx.path(p["tags"]))
    hr, rec = read_tsv(ctx.path(p["recon"]))
    spectra = {r[0] for r in tags}
    miss = [r[0] for r in rec if r[0] not in spectra]
    errs = [f"{len(miss)} recon rows of spectra without a reported tag, e.g. {miss[0]}"] if miss else []
    if p.get("strict"):
        have = {(r[0], r[1]) for r in tags} | {(r[0], r[1][::-1]) for r in tags}
        bad = [(r[0], r[1]) for r in rec if (r[0], r[1]) not in have]
        if bad:
            errs.append(f"{len(bad)} placed tags not in the tags table (subsume off), e.g. {bad[0]}")
    return errs


def i_delta_counts_consistent(ctx: Ctx, p: dict) -> list[str]:
    """-delta_counts_out against the files it counts (not only its own check_* rows):
    rows = the mass-shift table's rows, rows_spectra_sum = its spectra column,
    ms2_placed = the placed spectra of -recon_out, read >= tagged >= placed."""
    _, rows = read_tsv(ctx.path(p["counts"]))
    kv = {r[0]: r[1] for r in rows if len(r) >= 2}
    hd, drows = read_tsv(ctx.path(p["delta"]))
    errs = []
    num = lambda k: int(kv[k]) if kv.get(k, "").isdigit() else None
    if num("rows") != len(drows):
        errs.append(f"delta_counts rows={kv.get('rows')} but the mass-shift table has {len(drows)} rows")
    spec_sum = sum(int(r[hd.index("spectra")]) for r in drows)
    if num("rows_spectra_sum") != spec_sum:
        errs.append(f"delta_counts rows_spectra_sum={kv.get('rows_spectra_sum')} but the table's spectra sum to {spec_sum}")
    if p.get("recon"):
        hr, rrows = read_tsv(ctx.path(p["recon"]))
        placed = len({r[0] for r in rrows})
        # Exact for one precursor hypothesis per spectrum. With several
        # (-unknown_charge infer/enumerate, -precursor_isotope_errors), -recon_out lists
        # placements of every hypothesis and the accounting counts the
        # selected one: at most.
        multi = hypotheses_on(ctx.args)
        if num("ms2_placed") is None or (num("ms2_placed") > placed if multi else num("ms2_placed") != placed):
            errs.append(f"delta_counts ms2_placed={kv.get('ms2_placed')} but -recon_out places {placed} spectra")
    a, b, c = num("ms2_read"), num("ms2_tagged"), num("ms2_placed")
    if None in (a, b, c) or not (a >= b >= c):
        errs.append(f"delta_counts: ms2_read {a} >= ms2_tagged {b} >= ms2_placed {c} does not hold")
    if ms2_count(ctx) is not None and a != ms2_count(ctx):
        errs.append(f"delta_counts ms2_read={a}, stdout {ms2_count(ctx)} MS2 spectra")
    # 1.21.6 (#314-#316): the families and the isotope variants against the table's own columns.
    if "family" in hd and "isotope_of" in hd:
        fi, si, oi = hd.index("family"), hd.index("spectra"), hd.index("isotope_of")
        fam: dict[str, int] = {}
        for r in drows:
            if r[fi] != "-":
                fam[r[fi]] = fam.get(r[fi], 0) + int(r[si])
        got = {k[len("family_"):-len("_spectra")]: int(v) for k, v in kv.items()
               if k.startswith("family_") and k.endswith("_spectra") and v.isdigit()}
        if fam != got:
            errs.append(f"delta_counts families {got} but the table's family column sums to {fam}")
        # Credits: each parent row's spectra and its variants', once per modification of its single composition.
        if "composition" in hd and "isotope_spectra" in hd:
            ci, ii = hd.index("composition"), hd.index("isotope_spectra")
            cred: dict[str, int] = {}
            for r in drows:
                if r[ci] != "-" and ";" not in r[ci]:
                    for m in set(r[ci].split(" + ")):
                        cred[m] = cred.get(m, 0) + int(r[si]) + int(r[ii])
            gotc = {k[len("credit_"):-len("_spectra")]: int(v) for k, v in kv.items()
                    if k.startswith("credit_") and k.endswith("_spectra") and v.isdigit()}
            if cred != gotc:
                errs.append(f"delta_counts credits {gotc} but the table's compositions give {cred}")
        variants = sum(int(r[si]) for r in drows if r[oi] != "-")
        if num("isotope_variant_spectra") != variants:
            errs.append(f"delta_counts isotope_variant_spectra={kv.get('isotope_variant_spectra')} but the table's "
                        f"isotope variants hold {variants}")
    return errs


def i_ids_match_recon(ctx: Ctx, p: dict) -> list[str]:
    """-recon_id_out holds identifications for the placed spectra: at least one
    when -recon_out has rows, and no spectrum that -recon_out did not place."""
    import html
    _, rrows = read_tsv(ctx.path(p["recon"]))
    path = ctx.path(p["ids"])
    text = open(path, encoding="utf-8", errors="replace").read()
    # The spectrum each identification names: mzTab spectra_ref, idXML
    # spectrum_reference, mzIdentML spectrumID.
    if path.lower().endswith(".mztab"):
        lines = text.splitlines()
        head = next((l.split("\t") for l in lines if l.startswith("PSH\t")), [])
        col = head.index("spectra_ref") if "spectra_ref" in head else -1
        refs = [re.sub(r"^ms_run\[\d+\]:", "", l.split("\t")[col]) for l in lines if l.startswith("PSM\t") and col >= 0]
    elif path.lower().endswith(".idxml"):
        refs = [html.unescape(x) for x in re.findall(r'<PeptideIdentification\b[^>]*\bspectrum_reference="([^"]*)"', text)]
        # Each identification carries its hit (the placed peptide).
        blocks = re.findall(r"<PeptideIdentification\b.*?</PeptideIdentification>", text, re.S)
        if any("<PeptideHit" not in b for b in blocks):
            return [f"{p['ids']}: an identification without a PeptideHit"]
    else:
        refs = [html.unescape(x) for x in re.findall(r'<SpectrumIdentificationResult\b[^>]*\bspectrumID="([^"]*)"', text)]
    placed = {r[0] for r in rrows}
    errs = []
    if placed and not refs:
        errs.append(f"{p['ids']} holds no identification, -recon_out places {len(placed)} spectra")
    stray = sorted(set(refs) - placed)
    if stray:
        errs.append(f"{p['ids']} identifies {len(stray)} spectra -recon_out did not place, e.g. {stray[0]!r}")
    missing = sorted(placed - set(refs))
    if missing:
        errs.append(f"{len(missing)} placed spectra have no identification in {p['ids']}, e.g. {missing[0]!r}")
    return errs


def i_shortlist_fasta(ctx: Ctx, p: dict) -> list[str]:
    """Every kept shortlist accession is in the reduced FASTA."""
    h, rows = read_tsv(ctx.path(p["shortlist"]))
    kept = {r[1] for r in rows if r[h.index("kept")] == "1"}
    text = open(ctx.path(p["fasta"]), encoding="utf-8", errors="replace").read()
    heads = {l[1:].split()[0] for l in text.splitlines() if l.startswith(">")}
    # An accession is the header's first word, or its UniProt middle field (sp|P12345|NAME).
    ids = heads | {h.split("|")[1] for h in heads if h.count("|") >= 2}
    miss = sorted(a for a in kept if a not in ids)
    return [f"kept accessions not in the reduced FASTA: {miss[:5]}"] if miss else []


def i_config_names_fasta(ctx: Ctx, p: dict) -> list[str]:
    """The engine configuration's database is the reduced FASTA: Sage's
    database.fasta, Comet's and MSFragger's database_name (not a comment)."""
    path = ctx.path(p["config"])
    name = os.path.basename(p["fasta"])
    if path.endswith(".json"):
        doc = json.load(open(path, encoding="utf-8"))
        db = (doc.get("database") or {}).get("fasta", "")
    else:
        db = ""
        for line in open(path, encoding="utf-8", errors="replace"):
            s = line.split("#", 1)[0]
            if re.match(r"^\s*database_name\s*=", s):
                db = s.split("=", 1)[1].strip()
    want = os.path.realpath(ctx.path(p["fasta"]))
    got = os.path.realpath(db if os.path.isabs(db) else ctx.path(db))
    return [] if got == want else [f"{p['config']} names the database {db!r}, not {p['fasta']} of this run"]


def i_spectra_out_count(ctx: Ctx, p: dict) -> list[str]:
    """-out_spectra holds exactly the spectra that carry a reported tag."""
    _, rows = read_tsv(ctx.path(p["tags"]))
    want = {r[0] for r in rows}
    text = open(ctx.path(p["mzml"]), encoding="utf-8", errors="replace").read()
    m = re.search(r'<spectrumList[^>]*count="(\d+)"', text)
    got = int(m.group(1)) if m else -1
    import html
    ids = {html.unescape(x) for x in re.findall(r'<spectrum [^>]*\bid="([^"]+)"', text)}
    try:
        ET.fromstring(text.encode("utf-8"))  # a complete, well-formed document
    except ET.ParseError as e:
        return [f"out_spectra is not well-formed XML: {e}"]
    elems = re.findall(r'<spectrum [^>]*\bid="([^"]+)"', text)
    errs = [] if got == len(want) == len(elems) else [f"out_spectra: spectrumList count {got}, {len(elems)} <spectrum> elements, the tags table names {len(want)} spectra"]
    if len(set(elems)) != len(elems):
        errs.append("out_spectra holds a spectrum id twice")
    if ids != want:
        errs.append(f"out_spectra holds other spectra than the tags table: {len(ids - want)} extra, {len(want - ids)} missing")
    return errs


def i_stdout_outputs_exist(ctx: Ctx, p: dict) -> list[str]:
    """Every '-> file' the CLI names on stdout exists and is not empty."""
    errs = []
    for m in re.finditer(r"-> ([^\s,()]+)", ctx.stdout):
        f = m.group(1).rstrip(".")
        path = f if os.path.isabs(f) else ctx.path(f)
        if not os.path.exists(path):
            errs.append(f"stdout names {f}, which does not exist")
    return errs


def i_no_files(ctx: Ctx, p: dict) -> list[str]:
    """A refused or failed run leaves no output behind (no partial files)."""
    left = [f for f in os.listdir(ctx.workdir) if not f.startswith("_") and f not in p.get("allow", [])]
    return [f"files left after a failed run: {left}"] if left else []


def i_manifest_matches_cli(ctx: Ctx, p: dict) -> list[str]:
    """The GUI manifest (params.generated.json) and the CLI's -write_ini list the same options."""
    names = set(re.findall(r'<ITEM(?:LIST)? name="([^"]+)"', open(ctx.path(p["ini"]), encoding="utf-8").read()))
    man = set(p.get("_manifest") or [])
    skip = {"in", "out", "log", "debug", "threads", "no_progress", "force", "test", "ini", "write_ini", "write_ctd", "helphelp", "help", "version", "1", "type", "write_nested_ctd"}
    extra = sorted(n for n in names - man - skip if not n.startswith("_"))
    missing = sorted(man - names - skip)
    errs = []
    if missing:
        errs.append(f"manifest options the CLI lacks: {missing[:10]}")
    if extra:
        errs.append(f"CLI options missing from the GUI manifest (regenerate gui/src/params.generated.json?): {extra[:10]}")
    return errs


def i_longform_value(ctx: Ctx, p: dict) -> list[str]:
    kv = longform(ctx.path(p["file"]))
    s, k = p["key"].split("/", 1)
    v = kv.get((s, k))
    if "equals" in p and v != str(p["equals"]):
        return [f"{p['key']} = {v!r}, expected {p['equals']!r}"]
    if "equals_ms2" in p and (v is None or int(v) != ms2_count(ctx)):
        return [f"{p['key']} = {v!r}, stdout MS2 {ms2_count(ctx)}"]
    if "one_of" in p and v not in p["one_of"]:
        return [f"{p['key']} = {v!r}, expected one of {p['one_of']}"]
    return []


def i_seeds_unchanged(ctx: Ctx, p: dict) -> list[str]:
    """CLI-X-21: every earlier output the case put there (seed) keeps its bytes."""
    errs = []
    for rel, text in (ctx.case.get("seed") or {}).items():
        path = ctx.path(rel)
        if not os.path.exists(path):
            errs.append(f"the earlier {rel} is gone")
        elif open(path, "rb").read() != text.encode("utf-8"):
            errs.append(f"the earlier {rel} changed")
    return errs


TEMP_NAME = re.compile(r"\.fastag-(tmp|bak)-|\.part$|\.qtmp$|\.incomplete$")


def i_no_temporaries(ctx: Ctx, p: dict) -> list[str]:
    """CLI-X-22: no temporary file or folder is left anywhere in the case folder."""
    left = []
    for root, dirs, files in os.walk(ctx.workdir):
        for n in dirs + files:
            if TEMP_NAME.search(n):
                left.append(os.path.relpath(os.path.join(root, n), ctx.workdir))
    return [f"temporary files left: {sorted(left)[:10]}"] if left else []


def i_no_temp_names(ctx: Ctx, p: dict) -> list[str]:
    """CLI-X-23: no output (configurations and reports included) names a
    temporary path; every path it names is a final one."""
    errs = []
    for root, _dirs, files in os.walk(ctx.workdir):
        for n in files:
            if n.startswith("_"):
                continue
            path = os.path.join(root, n)
            with open(path, "rb") as f:
                if b"fastag-tmp-" in f.read():
                    errs.append(f"{os.path.relpath(path, ctx.workdir)} names a temporary file")
    return errs


INVARIANTS = {
    "tags_rows_match_stdout": i_tags_rows_match_stdout,
    "rows_equal_ms2": i_rows_equal_ms2,
    "census_consistent": i_census_consistent,
    "glyco_matches_stdout": i_glyco_matches_stdout,
    "recon_subset_of_tags": i_recon_subset_of_tags,
    "shortlist_fasta": i_shortlist_fasta,
    "config_names_fasta": i_config_names_fasta,
    "spectra_out_count": i_spectra_out_count,
    "delta_counts_consistent": i_delta_counts_consistent,
    "ids_match_recon": i_ids_match_recon,
    "stdout_outputs_exist": i_stdout_outputs_exist,
    "no_files": i_no_files,
    "seeds_unchanged": i_seeds_unchanged,
    "no_temporaries": i_no_temporaries,
    "no_temp_names": i_no_temp_names,
    "manifest_matches_cli": i_manifest_matches_cli,
    "longform_value": i_longform_value,
}

# ---------------------------------------------------------------- comparison

# Lines that legitimately differ between two runs of the same inputs: the
# CLI's version and timing, absolute paths, the thread count it reports.
MASK_KEYS = re.compile(r"^(run|qc|census|census_score)\t(threads|threads_used|wall|cpu|elapsed|seconds|time|date|started|finished|host)\b")


def canon(path: str, mask: bool = True) -> list[str]:
    out = []
    with open(path, encoding="utf-8", errors="replace", newline="") as f:
        for line in f:
            line = line.rstrip("\n").rstrip("\r")
            if mask and MASK_KEYS.match(line):
                continue
            out.append(line)
    return out


def compare(a: str, b: str, columns: str | None = None, drop_first_column: bool = False) -> list[str]:
    """Equality of two outputs after masking; @p drop_first_column compares
    tags of two input formats whose spectrum identifiers differ."""
    la, lb = canon(a), canon(b)
    if drop_first_column:
        la = ["\t".join(l.split("\t")[1:]) for l in la]
        lb = ["\t".join(l.split("\t")[1:]) for l in lb]
    if la == lb:
        return []
    for i, (x, y) in enumerate(zip(la, lb)):
        if x != y:
            return [f"{os.path.basename(a)} differs from {os.path.basename(b)} at line {i + 1}: {x[:120]!r} vs {y[:120]!r}"]
    return [f"{os.path.basename(a)} has {len(la)} lines, {os.path.basename(b)} {len(lb)}"]
