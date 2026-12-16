"""Shared scoring code of the five 1.21 opt-in preregistrations (acceptance/1.22), DRAFT. Standard library only.

Imported by ../<option>/score.py; hashed with them at the freeze. Rules every scorer follows:
- The manifest (runs.tsv) is the frozen contract: required columns, unique (run, role), the exact role counts of
  the preregistration. Anything else is Invalid.
- A truth table is bound to its run (MaxQuant 'Raw file', mzid SpectraData (one or many; Windows paths too), Tabb
  file stem, Ursgal title prefix).
- A run's truth must join the run's MS2: >= JOIN_SHARE of the truth scans appear in the run's census (one row per
  MS2 read). A failed join is Invalid (an invalid execution), never a gate result.
- Identity checks (same_nonempty) need data rows in the reference output, the first argument (the arm without
  the option); an empty reference is Invalid. The second output is compared byte for byte, empty or not: an
  option that empties its output fails the identity check, it does not make the run Invalid.
- Tags and peptides are compared as letters only (fold): bracketed annotations (FASTag's inline X[Name], TPP's
  n[42]) are dropped with their contents, then everything that is not a letter; I = L.
- Analyzer checks read FASTag's -qc_out (count_ms2_<class>): decided before any agreement is computed, from the
  RAW's metadata only (outcome-blind). A run that fails its study's analyzer rule is dropped and recorded, never
  replaced after FASTag ran.
"""
import csv, gzip, math, os, random, re
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict

csv.field_size_limit(1 << 30)
JOIN_SHARE = 0.95
ACC = re.compile(r"\b([OPQ][0-9][A-Z0-9]{3}[0-9]|[A-NR-Z][0-9](?:[A-Z][A-Z0-9]{2}[0-9]){1,2})\b")


class Invalid(Exception):
    pass


def fold(s):
    """Letters only, I = L. Bracketed text (FASTag's inline modification X[Name], nested brackets too) is dropped
    first, with a TPP terminus marker in front of it (n[42], c[17]), so the letters of a modification never enter a
    tag or a peptide."""
    out, depth = [], 0
    for ch in re.sub(r"[nc](?=\[)", "", s).upper():
        if ch == "[":
            depth += 1
        elif ch == "]":
            depth = max(0, depth - 1)
        elif depth == 0 and "A" <= ch <= "Z":
            out.append(ch)
    return "".join(out).replace("I", "L")


def hit(t, p):
    return bool(t) and (t in p or t[::-1] in p)


def opn(p):
    """Text, UTF-8; a byte-order mark is dropped (MaxQuant writes one before 'Raw file': found by the dev dry run)."""
    return gzip.open(p, "rt", encoding="utf-8-sig") if p.endswith(".gz") else open(p, encoding="utf-8-sig")


def acc_of(s):
    m = ACC.search(s or "")
    return m.group(1) if m else None


def scan_of(s):
    """Native ID 'scan=N', or an MGF/TPP title '<run>.N.N.z'."""
    m = re.search(r"scan=(\d+)", s or "") or re.search(r"\.(\d+)\.\d+\.\d+(?:\s|$)", s or "")
    return int(m.group(1)) if m else None


# ---- manifest ----
def load_manifest(path, cols, roles):
    """roles: {role: exact count} (None = any count >= 0). Returns rows; Invalid on any deviation."""
    with open(path) as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    if not rows:
        raise Invalid("empty manifest")
    miss = [c for c in cols if c not in rows[0]]
    if miss:
        raise Invalid(f"manifest lacks columns {miss}")
    keys = Counter((r["run"], r["role"]) for r in rows)
    dup = [k for k, n in keys.items() if n > 1]
    if dup:
        raise Invalid(f"duplicate (run, role): {dup[:5]}")
    have = Counter(r["role"] for r in rows)
    for role in have:
        if role not in roles:
            raise Invalid(f"unknown role {role}")
    for role, n in roles.items():
        if n is not None and have[role] != n:
            raise Invalid(f"role {role}: {have[role]} rows, the preregistration fixes {n}")
    for r in rows:
        if any(r[c] == "" for c in cols):
            raise Invalid(f"empty field in {r['run']}")
    return rows


def job_dir(W, arm, r):
    """One directory per (arm, role, run): a RAW used in two roles never shares an output directory."""
    return os.path.join(W, arm, f"{r['role']}__{r['run']}")


# ---- truth: dict scan -> (peptide (I = L), frozenset of protein accessions) ----
def _put(out, bad, scan, pep, prots):
    if scan in bad:
        return
    if scan in out and out[scan][0] != pep:
        del out[scan]; bad.add(scan); return
    out[scan] = (pep, frozenset(prots) | (out[scan][1] if scan in out else frozenset()))


_MSMS = {}


def truth_msms(path, run):
    """MaxQuant msms.txt (PSMs that passed the search's PSM FDR, mqpar psmFdr checked at eligibility): rows of the
    run, Reverse != '+'; a scan with two different sequences is dropped."""
    if path not in _MSMS:
        per, bad = defaultdict(dict), defaultdict(set)
        with opn(path) as f:
            rd = csv.DictReader(f, delimiter="\t")
            for c in ("Raw file", "Scan number", "Sequence", "Reverse", "Proteins"):
                if c not in rd.fieldnames:
                    raise Invalid(f"{path}: no column {c}")
            for r in rd:
                if r["Reverse"] == "+":
                    continue
                _put(per[r["Raw file"]], bad[r["Raw file"]], int(r["Scan number"]), fold(r["Sequence"]),
                     {a for a in map(acc_of, r["Proteins"].split(";")) if a})
        _MSMS[path] = per
    if run not in _MSMS[path]:
        raise Invalid(f"{path}: no 'Raw file' {run}")
    return dict(_MSMS[path][run])


def _mgf_scans(path):
    """0-based MGF index -> scan (from SCANS= or the TITLE)."""
    out, i, cur = {}, -1, None
    with opn(path) as f:
        for line in f:
            if line.startswith("BEGIN IONS"):
                i += 1; cur = None
            elif line.startswith("SCANS="):
                cur = int(line[6:].split("-")[0])
            elif line.startswith("TITLE=") and cur is None:
                cur = scan_of(line[6:])
            elif line.startswith("END IONS") and cur is not None:
                out[i] = cur
    return out


# Extensions a SpectraData location can carry after the run name (case-insensitive): open and vendor spectrum
# formats, peak lists, then compression and archive suffixes. Checked by selftest_sd_stem.py (r4; r5 added the vendor
# and peak-list ones .lcd (Shimadzu), .baf, .yep, .fid, .tdf (Bruker), .t2d (AB SCIEX TOF/TOF), .cdf (ANDI/netCDF) and
# .cms2). Any other extension stays part of the run name, so such an mzid does not bind (Invalid, not a wrong run).
SPECTRA_EXT = (".mzml", ".mzmlb", ".mzxml", ".mzdata", ".mz5", ".mzdb", ".mzpeak", ".mgf", ".ms1", ".ms2", ".cms2",
               ".dta", ".pkl", ".apl", ".raw", ".d", ".wiff", ".wiff2", ".wiff.scan", ".lcd", ".baf", ".yep", ".fid",
               ".tdf", ".t2d", ".cdf", ".gz", ".bz2", ".xz", ".zst", ".zip", ".7z", ".rar", ".tar", ".tgz")


def sd_stem(loc):
    """File stem of an mzid SpectraData location or name: the last path component ('/' or '\\') with known spectrum
    and compression extensions (SPECTRA_EXT) stripped from the end, repeatedly; any other '.' is part of the run name
    ('C:\\data\\C-H1_Eide.MGF', 'run.raw.mzML', 'a.wiff.scan' and 'x_1.5ug.raw' give 'C-H1_Eide', 'run', 'a' and
    'x_1.5ug')."""
    stem = re.split(r"[\\/]", loc)[-1]
    while True:
        low = stem.lower()
        ext = next((e for e in SPECTRA_EXT if low.endswith(e) and len(stem) > len(e)), None)
        if ext is None:
            return stem
        stem = stem[: -len(ext)]


def truth_mzid(path, run, mgf=None):
    """mzIdentML: SpectrumIdentificationResults of the run's SpectraData, whether the file has one or many: the
    SpectraData's file stem (location, else name; '/' and '\\' both separate directories, known spectrum and
    compression extensions are dropped from the end: sd_stem) must equal the run, else the result is skipped; a file
    with no SpectraData of the run is Invalid (a truth table bound to another run). Scan from spectrumID 'scan=N',
    else 'index=N' through the run's MGF, else the spectrum title. Rank-1 items with passThreshold='true'; a scan
    whose passing rank-1 items name different peptides, or any decoy evidence, is dropped. Unmappable results or
    unresolved references are Invalid."""
    loc = lambda t: t.rsplit("}", 1)[-1]
    peps, ev, db2acc, sdata = {}, {}, {}, {}
    out, bad, bound = {}, set(), False
    mgfmap = _mgf_scans(mgf) if mgf else None
    with opn(path) as f:
        for _, el in ET.iterparse(f):
            t = loc(el.tag)
            if t == "DBSequence":
                db2acc[el.get("id")] = acc_of(el.get("accession"))
            elif t == "Peptide":
                peps[el.get("id")] = fold(next((c.text or "" for c in el if loc(c.tag) == "PeptideSequence"), ""))
            elif t == "PeptideEvidence":
                ev[el.get("id")] = (el.get("dBSequence_ref"), el.get("isDecoy") == "true")
            elif t == "SpectraData":
                sdata[el.get("id")] = sd_stem(el.get("location") or el.get("name") or "")
            elif t == "SpectrumIdentificationResult":
                if not bound:
                    if run not in sdata.values():
                        raise Invalid(f"{path}: no SpectraData of run {run} (stems {sorted(set(sdata.values()))[:5]})")
                    bound = True
                if sdata.get(el.get("spectraData_ref")) != run:
                    el.clear(); continue
                sid = el.get("spectrumID") or ""
                title = "".join(c.get("value", "") for c in el.iter()
                                if loc(c.tag) == "cvParam" and c.get("accession") == "MS:1000796")
                s = scan_of(sid)
                if s is None and sid.startswith("index=") and mgfmap is not None:
                    s = mgfmap.get(int(sid[6:]))
                if s is None:
                    s = scan_of(title)
                items = [c for c in el if loc(c.tag) == "SpectrumIdentificationItem"
                         and c.get("rank") == "1" and c.get("passThreshold") == "true"]
                if items and s is None:
                    raise Invalid(f"{path}: result {sid} has no scan")
                seqs, prots, decoy = set(), set(), False
                for it in items:
                    if it.get("peptide_ref") not in peps:
                        raise Invalid(f"{path}: unresolved peptide_ref {it.get('peptide_ref')}")
                    seqs.add(peps[it.get("peptide_ref")])
                    for c in it:
                        if loc(c.tag) == "PeptideEvidenceRef":
                            dbr, dec = ev.get(c.get("peptideEvidence_ref"), (None, False))
                            decoy |= dec
                            if db2acc.get(dbr):
                                prots.add(db2acc[dbr])
                if items:
                    if decoy or len(seqs) > 1:
                        bad.add(s); out.pop(s, None)
                    else:
                        _put(out, bad, s, seqs.pop(), prots)
                el.clear()
    if not bound:
        raise Invalid(f"{path}: no SpectrumIdentificationResult")
    return out


def truth_tabb(path, run):
    """D. Tabb's per-RAW PSM table <run>.psms.tsv.gz: target, q <= 0.01."""
    if os.path.basename(path).split(".psms.")[0] != run:
        raise Invalid(f"{path} is not the table of {run}")
    out, bad = {}, set()
    with opn(path) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["decoy"] == "0" and float(r["q"]) <= 0.01:
                _put(out, bad, int(r["scan"]), fold(r["peptide"]), ())
    return out


def truth_ursgal(path, run):
    """Authors' Ursgal accepted CSV (already at their FDR): 'Spectrum Title' <run>.<scan>.<scan>.<z>, 'Sequence';
    rows marked decoy are skipped."""
    out, bad, seen = {}, set(), 0
    with opn(path) as f:
        rd = csv.DictReader(f)
        for c in ("Spectrum Title", "Sequence"):
            if c not in rd.fieldnames:
                raise Invalid(f"{path}: no column {c}")
        for r in rd:
            if not r["Spectrum Title"].startswith(run + "."):
                continue
            seen += 1
            if str(r.get("Is decoy", "false")).lower() in ("true", "1"):
                continue
            s = scan_of(r["Spectrum Title"])
            if s is None:
                raise Invalid(f"{path}: title without scan {r['Spectrum Title']}")
            _put(out, bad, s, fold(r["Sequence"]), ())
    if not seen:
        raise Invalid(f"{path}: no row of {run}")
    return out


def truth(r):
    k, p = r["truth_kind"], r["truth"]
    if k == "msms":
        return truth_msms(p, r["run"])
    if k == "mzid":
        mz, _, mgf = p.partition("|")
        return truth_mzid(mz, r["run"], mgf or None)
    if k == "tabb":
        return truth_tabb(p, r["run"])
    if k == "ursgal":
        return truth_ursgal(p, r["run"])
    raise Invalid(f"unknown truth_kind {k}")


# ---- FASTag outputs ----
def rows(path):
    """Data rows of a TSV, skipping '#' comment lines; Invalid when missing."""
    if not os.path.exists(path):
        raise Invalid(f"missing {path}")
    with open(path) as f:
        lines = [l for l in f if not l.startswith("#")]
    if not lines:
        raise Invalid(f"empty {path}")
    return list(csv.DictReader(lines, delimiter="\t"))


def census_scans(path):
    return {scan_of(r["spectrum"]) for r in rows(path)} - {None}


def join_check(run, T, ms2, floor):
    """Truth of the run joins its MS2 (census): >= floor truth scans, >= JOIN_SHARE of them read as MS2."""
    if len(T) < floor:
        raise Invalid(f"{run}: {len(T)} truth scans < {floor} (the run should not have been eligible)")
    share = len(set(T) & ms2) / len(T)
    if share < JOIN_SHARE:
        raise Invalid(f"{run}: only {share:.3f} of the truth scans are MS2 of the run (scan mapping)")


def qc_values(path):
    """FASTag -qc_out: section 'qc' rows key -> value (float)."""
    out = {}
    for r in rows(path):
        if r.get("section") == "qc":
            try:
                out[r["key"]] = float(r["value"])
            except ValueError:
                pass
    return out


def ms2_analyzers(path):
    """MS2 counts by analyser class (ITMS, FTMS, ...) from -qc_out's count_ms2_<class> rows."""
    q = qc_values(path)
    return {k[len("count_ms2_"):]: int(v) for k, v in q.items() if k.startswith("count_ms2_")}


def analyzer_share(path, cls):
    a = ms2_analyzers(path)
    n = sum(a.values())
    if n == 0:
        raise Invalid(f"{path}: no MS2 counted by analyser")
    return a.get(cls, 0) / n


def study_floor(studies, min_runs):
    """Every study keeps >= min_runs scored runs (the draw fixes >= 3; an analyzer drop can lower it)."""
    thin = {s: len(v) for s, v in studies.items() if len(v) < min_runs}
    if thin:
        raise Invalid(f"studies below {min_runs} scored runs: {thin}")


def maxquant_psm_fdr(txt_dir):
    """PSM FDR of a MaxQuant search: parameters.txt ('PSM FDR') or mqpar.xml (<psmFdr>); None when neither says."""
    p = os.path.join(txt_dir, "parameters.txt")
    if os.path.exists(p):
        with open(p, encoding="utf-8", errors="replace") as f:
            for line in f:
                k, _, v = line.rstrip("\n").partition("\t")
                if k.strip().lower() == "psm fdr":
                    return float(v)
    p = os.path.join(txt_dir, "mqpar.xml")
    if os.path.exists(p):
        m = re.search(r"<psmFdr>\s*([0-9.eE+-]+)\s*</psmFdr>", open(p, encoding="utf-8", errors="replace").read())
        if m:
            return float(m.group(1))
    return None


def same_nonempty(ref, other):
    """Byte identity of `other` with the reference output `ref`; asymmetric by design. `ref` (the arm without the
    option) must hold a header and at least one data line ('#' lines not counted), else Invalid: an identity check on
    an empty reference would be vacuous. `other` (the arm with the option) is only compared: empty or missing rows
    make it differ (the option's own behaviour, a failed identity check), not Invalid. Both files must exist (a
    missing file is an execution failure: Invalid)."""
    for p in (ref, other):
        if not os.path.exists(p):
            raise Invalid(f"missing {p}")
    dr, do = open(ref, "rb").read(), open(other, "rb").read()
    if sum(1 for l in dr.splitlines() if l and not l.startswith(b"#")) < 2:
        raise Invalid(f"{ref} has no data rows: an identity check on it would be vacuous")
    return dr == do


# ---- agreement, species, shortlist (as output/ext151/score151.py; shared by the extension preregistrations) ----
def tags(path, keep=25):
    """scan -> first `keep` rows (tag, evalue, length); scan -> longest length over all rows."""
    first, longest = {}, {}
    for r in rows(path):
        s = scan_of(r["spectrum"])
        if s is None:
            raise Invalid(f"{path}: spectrum without scan {r['spectrum']}")
        L = int(r["length"])
        longest[s] = max(longest.get(s, 0), L)
        lst = first.setdefault(s, [])
        if len(lst) < keep:
            lst.append((fold(r["tag"]), float(r["evalue"]), L))
    return first, longest


def agree(T, ids):
    sc = sorted(ids); k = len(sc) // 2; o = Counter()
    for i, s in enumerate(sc):
        r = T.get(s, []); pep = ids[s][0]; other = ids[sc[(i + k) % len(sc)]][0] if len(sc) > 1 else ""
        o["n"] += 1; o["tagged"] += bool(r)
        o["a1"] += any(hit(x[0], pep) for x in r[:1])
        o["a5"] += any(hit(x[0], pep) for x in r[:5])
        o["c1"] += any(hit(x[0], other) for x in r[:1])
        if r:
            o["len1"] += r[0][2]
        if r and r[0][1] <= 0.01:
            o["e"] += 1; o["e1"] += hit(r[0][0], pep)
    return o


def species_call(path, taxids):
    """Top call = the report's first row (FASTag orders the rows by observed tags), when its qvalue <= 0.01; right
    when its taxid is one of the study's (genus level: the report's default rank)."""
    rs = rows(path) if os.path.getsize(path) else []
    if not rs or float(rs[0]["qvalue"]) > 0.01:
        return "none"
    return "right" if rs[0]["taxid"] in taxids else "wrong"


def shortlist_kept(path):
    out = set()
    for r in rows(path):
        if r.get("kept", "1") == "1":
            out.add(acc_of(r["accession"]))
    return out - {None}


_FA = {}


def fasta_accs(path):
    if path not in _FA:
        with opn(path) as f:
            _FA[path] = {acc_of(l) for l in f if l.startswith(">")} - {None}
    return _FA[path]


def frac(c, k):
    return c[k] / c["n"] if c["n"] else float("nan")


# ---- statistics ----
def wilson_lo(k, n, z=1.96):
    if n == 0:
        return float("nan")
    p = k / n; d = 1 + z * z / n; c = (p + z * z / (2 * n)) / d
    return c - z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d


def sign_p(g, l):
    n = g + l
    return sum(math.comb(n, k) for k in range(g, n + 1)) / 2 ** n if n else 1.0


def median(xs):
    xs = sorted(xs); n = len(xs)
    return float("nan") if not n else (xs[n // 2] if n % 2 else (xs[n // 2 - 1] + xs[n // 2]) / 2)


def boot(strata, stat, reps=2000, seed=20261208):
    """Resample runs with replacement within each stratum; returns the sorted statistics."""
    rng = random.Random(seed); out = []
    for _ in range(reps):
        out.append(stat([rng.choice(v) for v in strata.values() for _ in v]))
    return sorted(out)
