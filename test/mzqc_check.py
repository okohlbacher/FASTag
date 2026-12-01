#!/usr/bin/env python3
"""Validate FASTag's mzQC run QC files with pymzqc and read every value back against the TSV report.

    mzqc_check.py <manifest>

The manifest has one line per run: <file.mzQC> TAB <the same run's -qc_out TSV> TAB <the -in path>.
For each file:
  - pymzqc's syntax check against the mzQC schema tagged v1.0.0 (SyntaxCheck("v1.0.0")): success;
  - pymzqc's semantic check (SemanticCheck.validate()): no ERROR and no WARNING (INFO is printed);
  - read back with pymzqc, every value equals the TSV's: MS:4000059/60 = count_ms1/count_ms2 (absent
    when subsampled), the charge tables MS:4000063/64 = precursor_charge_<z> / count_ms2 (the row of
    CHARGE_TOP holding every higher charge) and, rounded as the TSV rounds, its _share values, the
    median, mean and 3+/2+ ratio of the charge histogram, instrument model and serial number
    (absent when n/a); the input's name, file URI and format; FASTag as analysisSoftware.
Run it with the pinned environment of test/mzqc-validator-requirements.txt (uv run --no-project
--with-requirements ...). It needs the network: the schema and the CV are fetched from GitHub (the CV
once, with retries, and checked against its pinned sha256).
Exit 0 when every file passes, 1 otherwise.
"""
import atexit
import functools
import hashlib
import json
import os
import sys
import tempfile
import time
import urllib.parse
import urllib.request

import mzqc.SemanticCheck as sem_mod
from mzqc.MZQCFile import JsonSerialisable
from mzqc.SemanticCheck import SemanticCheck
from mzqc.SyntaxCheck import SyntaxCheck

CHARGE_TOP = 6  # MzQC::CHARGE_TOP
PSI_MS_URI = "https://github.com/HUPO-PSI/psi-ms-CV/releases/download/v4.2.18/psi-ms.obo"
FORMATS = {".mzml": "MS:1000584", ".mgf": "MS:1001062", ".mzpeak": "MS:1003610", ".raw": "MS:1000563",
           ".d": "MS:1002817", ".zip": "MS:1002817"}

# Every file names the same CV. It is downloaded once (with retries and a long timeout; pymzqc's own load has
# neither), checked against the pinned sha256 and handed to pymzqc's check from the local copy. The check
# itself is pymzqc's, unchanged; a CV that cannot be loaded is still reported by it.
CV_SHA256 = {PSI_MS_URI: "dc44e4de316d35f1ad62d018b921647c08ba9c36b5aae8cb970d733cd174a221"}
_Ontology = sem_mod.Ontology


@functools.lru_cache(maxsize=None)
def _cached_ontology(uri, import_depth=0):
    if uri not in CV_SHA256:
        return _Ontology(uri, import_depth=import_depth)
    for attempt in range(5):
        try:
            with urllib.request.urlopen(uri, timeout=60) as r:
                data = r.read()
            break
        except Exception as e:  # network
            if attempt == 4:
                raise
            print(f"mzqc_check: downloading {uri} failed ({e}); retrying", file=sys.stderr)
            time.sleep(5)
    got = hashlib.sha256(data).hexdigest()
    if got != CV_SHA256[uri]:
        raise ValueError(f"{uri} has sha256 {got}, not the pinned {CV_SHA256[uri]}")
    fd, path = tempfile.mkstemp(suffix=".obo")
    atexit.register(os.remove, path)
    with os.fdopen(fd, "wb") as f:
        f.write(data)
    return _Ontology(path, import_depth=import_depth)


sem_mod.Ontology = lambda uri, import_depth=0: _cached_ontology(uri, import_depth)


def syntax_checker():
    # SyntaxCheck fetches the schema with a 2 s timeout: retry before calling it a failure.
    for attempt in range(5):
        try:
            return SyntaxCheck(version="v1.0.0")
        except Exception as e:  # network
            if attempt == 4:
                raise
            print(f"mzqc_check: fetching the v1.0.0 schema failed ({e}); retrying", file=sys.stderr)
            time.sleep(3)


def read_tsv(path):
    qc = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\r\n").split("\t")
            if len(p) == 5 and p[0] == "qc":
                qc[p[1]] = p[2]
    return qc


def spectrum_representations(path):
    """The representation terms (MS:1000127/128) each <spectrum> of an mzML states, with its param groups."""
    import xml.etree.ElementTree as ET
    REP = {"MS:1000127", "MS:1000128"}
    local = lambda tag: tag.rsplit("}", 1)[-1]
    groups, states = {}, []
    for _, el in ET.iterparse(path, events=("end",)):
        t = local(el.tag)
        if t == "referenceableParamGroup":
            groups[el.get("id")] = {c.get("accession") for c in el if local(c.tag) == "cvParam"} & REP
        elif t == "spectrum":
            st = set()
            for c in el:
                if local(c.tag) == "cvParam" and c.get("accession") in REP:
                    st.add(c.get("accession"))
                elif local(c.tag) == "referenceableParamGroupRef":
                    st |= groups.get(c.get("ref"), set())
            states.append(st)
            el.clear()
    return len(states), states


def expected_charges(qc):
    ms2 = int(qc["count_ms2"])
    counts = {}
    for k, v in qc.items():
        if k.startswith("precursor_charge_") and not k.endswith("_share"):
            counts[int(k[len("precursor_charge_"):])] = int(v)
    known_z, known_f = [], []
    top = 0
    for z in sorted(counts):
        if z < 0 and counts[z] > 0:
            known_z.append(z)
            known_f.append(counts[z] / ms2)
        elif z > 0 and counts[z] > 0:
            top = max(top, min(z, CHARGE_TOP))
    for z in range(1, top + 1):
        n = counts.get(z, 0)
        if z == CHARGE_TOP:
            n += sum(c for z2, c in counts.items() if z2 > CHARGE_TOP)
        known_z.append(z)
        known_f.append(n / ms2)
    known = sorted((z, n) for z, n in counts.items() if z != 0 and n > 0)
    k = sum(n for _, n in known)
    median = mean = None
    if k:
        lo, hi = (k - 1) // 2, k // 2
        seen, zlo, zhi, s = 0, None, None, 0.0
        for z, n in known:
            s += float(z) * float(n)
            if zlo is None and lo < seen + n:
                zlo = z
            if seen <= hi < seen + n:
                zhi = z
            seen += n
        median = (float(zlo) + float(zhi)) / 2
        mean = s / float(k)
    ratio = counts.get(3, 0) / counts[2] if counts.get(2, 0) > 0 else None
    return ms2, counts, known_z, known_f, counts.get(0, 0) / ms2 if ms2 else None, median, mean, ratio


def check(mzqc_path, tsv_path, in_path, syn, errs):
    def bad(msg):
        errs.append(f"{os.path.basename(os.path.normpath(in_path))} ({mzqc_path}): {msg}")

    text = open(mzqc_path, encoding="utf-8").read()
    res = syn.validate(text)["schema validation"]
    if not (isinstance(res, list) and res[-1] == "success" and len(res) == 2):
        bad(f"schema v1.0.0: {res}")
    obj = JsonSerialisable.from_json(text)
    sc = SemanticCheck(mzqc_obj=obj, file_path=mzqc_path)
    sc.validate()
    for cat, issues in sc.items():
        for i in issues:
            if i.severity in ("ERROR", "WARNING"):
                bad(f"semantic {cat}: {i._to_string()}")
            else:
                print(f"  {os.path.basename(mzqc_path)}: {i._to_string()}")

    raw = json.loads(text)["mzQC"]
    if raw.get("version") != "1.0.0":
        bad(f"version {raw.get('version')}")
    cvs = raw.get("controlledVocabularies", [])
    if [(c.get("uri"), c.get("version")) for c in cvs] != [(PSI_MS_URI, "4.2.18")]:
        bad(f"controlledVocabularies {cvs}")
    if len(obj.runQualities) != 1:
        bad(f"{len(obj.runQualities)} runQualities")
        return
    rq = obj.runQualities[0]
    md = rq.metadata
    qc = read_tsv(tsv_path)

    # ---- metadata ----
    f = md.inputFiles[0]
    base = os.path.basename(os.path.normpath(in_path))
    if f.name != base:
        bad(f"inputFile name {f.name} != {base}")
    u = urllib.parse.urlparse(f.location)
    loc = urllib.parse.unquote(u.path)
    if u.netloc:  # file://server/share/... (UNC)
        loc = "//" + urllib.parse.unquote(u.netloc) + loc
    elif len(loc) > 2 and loc[0] == "/" and loc[2] == ":":  # file:///C:/...
        loc = loc[1:]
    # MzQC::absolutePath: the folder resolved, the file name as given.
    p = in_path.rstrip("/\\") or in_path
    want = os.path.join(os.path.realpath(os.path.dirname(p) or "."), os.path.basename(p))
    if u.scheme != "file" or os.path.normcase(os.path.normpath(loc)) != os.path.normcase(os.path.normpath(want)):
        bad(f"location {f.location} is not the file URI of {want}")
    ext = os.path.splitext(base)[1].lower()
    if f.fileFormat.accession != FORMATS.get(ext):
        bad(f"fileFormat {f.fileFormat.accession} for {base}")
    props = {p.accession: p.value for p in f.fileProperties}
    for acc, key in (("MS:1000031", "instrument_model"), ("MS:1000529", "instrument_serial_number")):
        want = qc.get(key, "n/a")
        if want == "n/a":
            if acc in props:
                bad(f"{acc} {props[acc]!r}, but the TSV says n/a")
        elif props.get(acc) != want:
            bad(f"{acc} {props.get(acc)!r} != TSV {key} {want!r}")
    extra = props.keys() - {"MS:1000031", "MS:1000529", "MS:1000127", "MS:1000128"}
    if extra:
        bad(f"unexpected fileProperties {sorted(extra)}")
    rep = {"MS:1000127", "MS:1000128"} & props.keys()
    if rep and (ext != ".mzml" or qc.get("subsampled") == "1" or len(rep) > 1):
        bad(f"representation {sorted(rep)} stated for a non-mzML, subsampled or mixed input")
    elif rep:
        # Stated only when every spectrum states it (directly or through a referenced param group).
        acc = rep.pop()
        n, states = spectrum_representations(in_path)
        if n == 0 or any(r != {acc} for r in states):
            bad(f"{acc} stated, but not every one of the mzML's {n} spectra states only it")
    sw = md.analysisSoftware
    if len(sw) != 1 or sw[0].accession != "MS:1003399" or sw[0].value != "FASTag" or \
            sw[0].uri != "https://github.com/okohlbacher/FASTag" or not sw[0].version:
        bad(f"analysisSoftware {[vars(s) for s in sw]}")

    # ---- metrics ----
    m = {q.accession: q.value for q in rq.qualityMetrics}
    if len(m) != len(rq.qualityMetrics):
        bad("a metric twice")
    allowed = {"MS:4000059", "MS:4000060", "MS:4000063", "MS:4000064", "MS:4000175", "MS:4000173", "MS:4000169"}
    if not m.keys() <= allowed:
        bad(f"unexpected metrics {sorted(m.keys() - allowed)}")
    if qc.get("subsampled") == "1":
        if "MS:4000059" in m or "MS:4000060" in m:
            bad("spectrum counts written for a subsampled run")
    else:
        units = {q.accession: q.unit for q in rq.qualityMetrics}
        for acc, key in (("MS:4000059", "count_ms1"), ("MS:4000060", "count_ms2")):
            if m.get(acc) != int(qc[key]) or not isinstance(m.get(acc), int):
                bad(f"{acc} {m.get(acc)!r} != TSV {key} {qc[key]}")
            unit = units.get(acc)
            if getattr(unit, "accession", None) != "UO:0000189" or getattr(unit, "name", None) != "count unit":
                bad(f"{acc} unit {unit!r} is not UO:0000189 count unit")
    ms2, counts, kz, kf, unknown, median, mean, ratio = expected_charges(qc)
    if ms2 == 0:
        for acc in ("MS:4000063", "MS:4000064", "MS:4000175", "MS:4000173", "MS:4000169"):
            if acc in m:
                bad(f"{acc} written without MS2")
        return
    t = m.get("MS:4000063")
    if kz:
        if not t or t.get("MS:1000041") != kz or t.get("UO:0000191") != kf:
            bad(f"MS:4000063 {t} != {kz} {kf}")
        else:
            for z, frac in zip(kz, kf):
                share = qc.get(f"precursor_charge_{z}_share")
                if z < CHARGE_TOP and (share or "0.0000") != f"{frac:.4f}":
                    bad(f"MS:4000063 charge {z}: {frac:.4f} != TSV share {share}")
    elif t is not None:
        bad(f"MS:4000063 {t} without a known charge")
    t = m.get("MS:4000064")
    if not t or t.get("MS:1000041") != [0] or t.get("UO:0000191") != [unknown]:
        bad(f"MS:4000064 {t} != [0] [{unknown}]")
    elif f"{unknown:.4f}" != qc.get("precursor_charge_0_share"):
        bad(f"MS:4000064 {unknown:.4f} != TSV precursor_charge_0_share {qc.get('precursor_charge_0_share')}")
    for acc, want in (("MS:4000175", median), ("MS:4000173", mean), ("MS:4000169", ratio)):
        if m.get(acc) != want:
            bad(f"{acc} {m.get(acc)!r} != {want!r} (from the TSV's charge histogram)")


def main():
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    runs = [line.rstrip("\r\n").split("\t") for line in open(sys.argv[1], encoding="utf-8") if line.strip()]
    if not runs:
        print("mzqc_check: the manifest names no file", file=sys.stderr)
        return 1
    syn = syntax_checker()
    errs = []
    for mzqc_path, tsv_path, in_path in runs:
        n = len(errs)
        check(mzqc_path, tsv_path, in_path, syn, errs)
        print(f"mzqc_check: {os.path.basename(os.path.normpath(in_path))}: {'ok' if len(errs) == n else 'FAILED'}")
    for e in errs:
        print("FAIL: " + e, file=sys.stderr)
    print(f"mzqc_check: {len(runs)} files, {len(errs)} problems")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
