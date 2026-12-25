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
import math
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


# ---- phase 2: an independent reading of the input (mzML, MGF) and the metrics FASTag must write ----------

PHASE2_UNITS = {  # accession -> unit accession the CV states (None: no unit)
    "MS:4000100": "UO:0000189", "MS:4000067": "UO:0000010", "MS:4000225": "UO:0000189", "MS:4000224": "MS:1000040",
    "MS:4000062": "UO:0000189", "MS:4000112": None, "MS:4000113": None, "MS:4000114": None, "MS:4000115": None,
    "MS:4000116": "MS:1000043", "MS:4000117": "MS:1000043", "MS:4000118": "MS:1000043", "MS:4000119": "MS:1000043",
    "MS:4000120": "MS:1000043", "MS:4000160": None, "MS:4000126": None, "MS:4000127": None, "MS:4000128": None,
    "MS:4000129": None, "MS:4000130": None, "MS:4000107": "UO:0000106", "MS:4000185": "UO:0000191",
    "MS:4000212": None, "MS:4000030": None, "MS:4000105": None, "MS:4000131": "UO:0000028",
    "MS:4000029": None, "MS:4000155": None, "MS:4000156": None, "MS:4000202": "MS:1000043", "MS:4000203": None,
    "MS:4000068": None,
    "MS:4000132": "UO:0000028", "MS:4000133": "UO:0000028", "MS:4000134": "UO:0000028", "MS:4000135": "UO:0000028",
    "MS:4000136": "UO:0000028", "MS:4000137": "UO:0000028", "MS:4000138": "UO:0000028", "MS:4000139": "UO:0000028",
    "MS:4000140": "UO:0000028", "MS:4000192": "UO:0000010"}
# Left out of a subsampled run: run-wide counts, times, rates and per-scan tables.
PHASE2_RUNWIDE = {"MS:4000100", "MS:4000067", "MS:4000225", "MS:4000107", "MS:4000185", "MS:4000212", "MS:4000030",
                  "MS:4000105", "MS:4000192", "MS:4000029", "MS:4000155", "MS:4000156", "MS:4000202", "MS:4000203",
                  "MS:4000068"}
# qc_version 4: the TSV rows the mzQC ion-current metrics equal.
ION_TSV = {"MS:4000029": "tic_area_ms1", "MS:4000030": "tic_area_ms2", "MS:4000155": "tic_area",
           "MS:4000202": "base_peak_intensity_max"}


def f32(x):
    import numpy as np
    return float(np.float32(x))


def read_mzml(path):
    """Every spectrum of an mzML as FASTag's readers give it: level, rt (s), first precursor's m/z, intensity and
    isolation width, injection time (ms), native id and the peak intensities (float32)."""
    import base64
    import zlib
    import xml.etree.ElementTree as ET
    import numpy as np
    local = lambda t: t.rsplit("}", 1)[-1]
    groups, out = {}, []

    def params(el):
        ps = []
        for c in el:
            if local(c.tag) == "cvParam":
                ps.append(c)
            elif local(c.tag) == "referenceableParamGroupRef":
                ps.extend(groups.get(c.get("ref"), []))
        return ps

    def find(ps, acc):
        for c in ps:
            if c.get("accession") == acc:
                return c
        return None

    for _, el in ET.iterparse(path, events=("end",)):
        t = local(el.tag)
        if t == "referenceableParamGroup":
            groups[el.get("id")] = [c for c in el if local(c.tag) == "cvParam"]
        if t != "spectrum":
            continue
        ps = params(el)
        lv = find(ps, "MS:1000511")
        sp = {"level": int(lv.get("value")) if lv is not None else 0, "id": el.get("id"), "rt": None, "mz": 0.0,
              "pint": None, "width": None, "it": None, "peaks": [], "sel": []}
        scan = next((s for sl in el if local(sl.tag) == "scanList" for s in sl if local(s.tag) == "scan"), None)
        if scan is not None:
            sps = params(scan)
            st = find(sps, "MS:1000016")
            if st is not None:
                sp["rt"] = float(st.get("value")) * (60.0 if st.get("unitName") == "minute" or
                                                     st.get("unitAccession") == "UO:0000031" else 1.0)
            it = find(sps, "MS:1000927")
            if it is not None and float(it.get("value")) > 0:
                v = float(it.get("value"))
                u = it.get("unitAccession")
                sp["it"] = f32(v * 1000.0 if u == "UO:0000010" else v * 60000.0 if u == "UO:0000031" else v)
        # Every stated selected-ion m/z of every precursor (MS:4000225).
        for pl in el:
            if local(pl.tag) == "precursorList":
                for pr in pl:
                    for c in pr:
                        if local(c.tag) == "selectedIonList":
                            for ion in c:
                                mzp = find(params(ion), "MS:1000744")
                                if mzp is not None and math.isfinite(float(mzp.get("value"))) \
                                        and float(mzp.get("value")) > 0:
                                    sp["sel"].append(float(mzp.get("value")))
        # The first selected ion of any precursor, as FASTag's readers give one precursor per selected ion.
        prec = next((p for pl in el if local(pl.tag) == "precursorList" for p in pl if local(p.tag) == "precursor"
                     and any(local(c.tag) == "selectedIonList" and any(local(i.tag) == "selectedIon" for i in c)
                             for c in p)), None)
        if prec is not None:
            target = 0.0
            for c in prec:
                if local(c.tag) == "isolationWindow":
                    ips = params(c)
                    lo, up = find(ips, "MS:1000828"), find(ips, "MS:1000829")
                    lo = float(lo.get("value")) if lo is not None else 0.0
                    up = float(up.get("value")) if up is not None else 0.0
                    w = (lo if lo > 0 else 0.0) + (up if up > 0 else 0.0)
                    if w > 0:
                        sp["width"] = f32(w)
                    tg = find(ips, "MS:1000827")
                    target = float(tg.get("value")) if tg is not None else 0.0
                if local(c.tag) == "selectedIonList":
                    ion = next((i for i in c if local(i.tag) == "selectedIon"), None)
                    if ion is not None:
                        ips = params(ion)
                        mz, pi = find(ips, "MS:1000744"), find(ips, "MS:1000042")
                        sp["mz"] = float(mz.get("value")) if mz is not None else 0.0
                        if pi is not None and float(pi.get("value")) > 0:
                            sp["pint"] = f32(float(pi.get("value")))
            if sp["mz"] == 0.0:
                sp["mz"] = target
        for bl in el:
            if local(bl.tag) != "binaryDataArrayList":
                continue
            for arr in bl:
                aps = params(arr)
                if find(aps, "MS:1000515") is None:
                    continue
                raw = base64.b64decode((next((b for b in arr if local(b.tag) == "binary"), None).text or "").strip())
                if find(aps, "MS:1000574") is not None and raw:
                    raw = zlib.decompress(raw)
                dt = np.float64 if find(aps, "MS:1000523") is not None else np.float32
                sp["peaks"] = [float(x) for x in np.frombuffer(raw, dtype=dt).astype(np.float32)]
        out.append(sp)
        el.clear()
    return out


def read_mgf(path):
    out, sp = [], None
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if line == "BEGIN IONS":
            sp = {"level": 2, "id": "", "rt": None, "mz": 0.0, "pint": None, "width": None, "it": None, "peaks": [],
                  "sel": []}
        elif line == "END IONS":
            sp["id"] = f"index={len(out)}"  # MgfReader's native id (multiple peak list nativeID format)
            out.append(sp)
            sp = None
        elif sp is not None and "=" in line and not line[0].isdigit():
            k, v = line.split("=", 1)
            if k == "PEPMASS":
                f = v.split()
                sp["mz"] = float(f[0])
                if sp["mz"] > 0:
                    sp["sel"].append(sp["mz"])
                if len(f) > 1 and float(f[1]) > 0:
                    sp["pint"] = f32(float(f[1]))
            elif k == "RTINSECONDS":
                sp["rt"] = float(v)
        elif sp is not None and line:
            f = line.split()
            if len(f) >= 2:
                sp["peaks"].append(f32(float(f[1])))
    return out


def expected_phase2(spectra, subsampled):
    """The phase-2 metrics, computed as src/MzQC.cpp documents them, from an independent reading."""
    import numpy as np

    def quart(v):
        v = sorted(v)
        return [v[max((k * len(v) + 3) // 4, 1) - 1] for k in (1, 2, 3)]

    def med(v):
        v = sorted(v)
        h = len(v) // 2
        return v[h] if len(v) % 2 else (v[h - 1] + v[h]) / 2

    def mean(v):
        s = 0.0
        for x in v:
            s += x
        return s / len(v)

    def sigma(v):
        m = mean(v)
        s = 0.0
        for x in v:
            s += (x - m) * (x - m)
        return math.sqrt(s / (len(v) - 1))

    def outl(v):
        q = quart(v)
        iqr = q[2] - q[0]
        lo, hi = q[0] - 1.5 * iqr, q[2] + 1.5 * iqr
        v = sorted(v)
        return [x for x in v if x < lo], [x for x in v if x > hi]

    e = {}

    def dist(v, acc_q, acc_mean, acc_sigma, acc_lo, acc_hi):
        if not v:
            return
        e[acc_q] = quart(v)
        e[acc_mean] = mean(v)
        if len(v) >= 2:
            e[acc_sigma] = sigma(v)
        e[acc_lo], e[acc_hi] = outl(v)

    timed_s = lambda s: s["rt"] is not None and math.isfinite(s["rt"]) and s["rt"] >= 0
    rts = [s["rt"] for s in spectra if timed_s(s)]
    t0, t1 = (min(rts), max(rts)) if rts else (0.0, 0.0)
    dur = t1 - t0
    ms2 = [s for s in spectra if s["level"] == 2]
    ms1 = [s for s in spectra if s["level"] == 1]
    peaks, sn, tic, empty = [], [], [], 0
    for s in ms2:
        pk = s["peaks"]
        peaks.append(float(len(pk)))
        if all(x == 0 for x in pk):  # NaN != 0: not empty
            empty += 1
        t = 0.0
        for x in pk:
            if math.isfinite(x):
                t += x
        if timed_s(s):
            tic.append((s["rt"], t))
        pos = [x for x in pk if x > 0]
        if pos:
            sn.append(max(pos) / med(pos))
    timed = not subsampled and len(rts) >= 2 and dur > 0
    if not subsampled and ms2:
        e["MS:4000100"] = empty
        e["MS:4000225"] = len({math.floor(x * 100.0 + 0.5) for s in ms2 for x in s["sel"]})
    if not subsampled and len(rts) >= 2:
        e["MS:4000067"] = dur
    widths = [s["width"] for s in ms2 if s["width"] is not None]
    if widths:
        e["MS:4000224"] = med(widths)
    dist(peaks, "MS:4000062", "MS:4000112", "MS:4000113", "MS:4000114", "MS:4000115")
    pint = [s["pint"] for s in ms2 if s["pint"] is not None]
    dist(pint, "MS:4000116", "MS:4000117", "MS:4000118", "MS:4000119", "MS:4000120")
    if pint:
        e["MS:4000160"] = [min(pint), max(pint)]
    dist(sn, "MS:4000126", "MS:4000127", "MS:4000128", "MS:4000129", "MS:4000130")
    if timed and any(timed_s(s) for s in ms2):
        n = [0.0] * 4
        for s in ms2:
            if timed_s(s):
                n[min(3, int((s["rt"] - t0) / (dur / 4)))] += 1
        e["MS:4000107"] = [x / (dur / 4) for x in n]
        r = sorted(s["rt"] for s in ms2 if timed_s(s))
        prev, fr = r[0], []
        for k in (1, 2, 3, 4):
            b = r[(k * len(r) + 3) // 4 - 1]
            fr.append((b - prev) / dur)
            prev = b
        e["MS:4000185"] = fr
    if not subsampled and tic:
        e["MS:4000212"] = {"MS:1000285": [t for _, t in tic], "UO:0000010": [r for r, _ in tic]}
    if not subsampled:
        ion, tsv = expected_ion(spectra, t0, dur, len(rts))
        e.update(ion)
        e["_tsv"] = tsv
    inj = [s for s in spectra if s["it"] is not None]
    if not subsampled and inj:
        e["MS:4000105"] = {"MS:1000767": [s["id"] for s in inj], "MS:1000927": [s["it"] for s in inj],
                           "MS:1000511": [s["level"] for s in inj]}
    dist([s["it"] for s in ms1 if s["it"] is not None], "MS:4000131", "MS:4000132", "MS:4000133", "MS:4000134",
         "MS:4000135")
    dist([s["it"] for s in ms2 if s["it"] is not None], "MS:4000136", "MS:4000137", "MS:4000138", "MS:4000139",
         "MS:4000140")
    m1 = [s["rt"] for s in ms1 if timed_s(s)]
    if not subsampled and len(m1) >= 2:
        e["MS:4000192"] = med([m1[k] - m1[k - 1] for k in range(1, len(m1))])
    if not subsampled:
        # qc_version 5: the TSV's run-level rows, from the same reading (None = n/a).
        it1 = [s["it"] for s in ms1 if s["it"] is not None]
        it2 = [s["it"] for s in ms2 if s["it"] is not None]
        m2t = sum(1 for s in ms2 if timed_s(s))
        e["_tsv"].update({
            "run_duration": dur if len(rts) >= 2 else None,
            "ms2_rate": m2t / dur if len(rts) >= 2 and dur > 0 and m2t > 0 else None,
            "empty_ms2": float(empty) if ms2 else None,
            "peak_density_median_ms2": med(peaks) if peaks else None,
            "injection_time_median_ms1": med(it1) if it1 else None,
            "injection_time_median_ms2": med(it2) if it2 else None,
            "cycle_time_median_ms1": e.get("MS:4000192"),
        })
    return e


def peak_stats(pk):
    """(tic, base peak, half-TIC) of a peak list (float32 intensities) as RunQC::Collector::peaks() defines them."""
    fin = [x for x in pk if math.isfinite(x)]
    tic = 0.0
    for x in fin:
        tic += x
    bpi = max(fin) if fin else None
    half = None
    if tic > 0:
        srt, acc, k = sorted(fin, reverse=True), 0.0, 0
        while k < len(srt) and acc < tic / 2:
            acc += srt[k]
            k += 1
        half = k / len(pk)
    return tic, bpi, half


def expected_ion(spectra, t0, dur, n_timed):
    """The ion-current metrics (qc_version 4) of a run that was not subsampled, and the TSV medians."""
    timed = lambda s: s["rt"] is not None and math.isfinite(s["rt"]) and s["rt"] >= 0
    e = {}
    st = [(s, peak_stats(s["peaks"])) for s in spectra]  # every level: the reader here reads them all

    def area(pts):
        pts = sorted(pts, key=lambda x: x[0])  # stable
        a = 0.0
        for k in range(1, len(pts)):
            a += (pts[k][0] - pts[k - 1][0]) * (pts[k][1] + pts[k - 1][1]) / 2
        return a

    def med(v):
        v = sorted(v)
        h = len(v) // 2
        return v[h] if len(v) % 2 else (v[h - 1] + v[h]) / 2

    p1 = [(s["rt"], t[0]) for s, t in st if s["level"] == 1 and timed(s)]
    p2 = [(s["rt"], t[0]) for s, t in st if s["level"] == 2 and timed(s)]
    pa = [(s["rt"], t[0]) for s, t in st if timed(s)]
    h1 = [t[2] for s, t in st if s["level"] == 1 and t[2] is not None]
    h2 = [t[2] for s, t in st if s["level"] == 2 and t[2] is not None]
    tsv = {"half_tic_median_ms1": med(h1) if h1 else None, "half_tic_median_ms2": med(h2) if h2 else None}
    if len(p2) >= 2:
        e["MS:4000030"] = area(p2)
    if len(p1) >= 2:
        e["MS:4000029"] = area(p1)
    if len(pa) >= 2:
        e["MS:4000155"] = area(pa)
    bpis = [t[1] for s, t in st if t[1] is not None]  # with or without a time
    if bpis:
        e["MS:4000202"] = max(bpis)
    bp = [(s["rt"], t[1]) for s, t in st if timed(s) and t[1] is not None]
    q = dur / 4 if n_timed >= 2 else 0.0
    if q > 0 and "MS:4000155" in e:
        v = sorted(pa, key=lambda x: x[0])
        t_last = t0 + dur
        quarters = [0.0] * 4
        for k in range(1, len(v)):
            (ta, ya), (tb, yb) = v[k - 1], v[k]
            if not tb > ta:
                continue
            for j in range(4):
                lo, hi = max(ta, t0 + j * q), min(tb, t_last if j == 3 else t0 + (j + 1) * q)
                if hi > lo:
                    ylo, yhi = ya + (yb - ya) * (lo - ta) / (tb - ta), ya + (yb - ya) * (hi - ta) / (tb - ta)
                    quarters[j] += (hi - lo) * (ylo + yhi) / 2
        e["MS:4000156"] = quarters
    if q > 0 and bp:
        mx = [None] * 4
        for t, b in bp:
            j = min(3, int((t - t0) / q))
            mx[j] = b if mx[j] is None else max(mx[j], b)
        rows = [(t0 + j * q, mx[j]) for j in range(4) if mx[j] is not None]
        e["MS:4000203"] = {"MS:1000505": [b for _, b in rows], "UO:0000010": [t for t, _ in rows],
                           "NCIT:C25330": [q] * len(rows)}
    half = [(s["id"], t[2]) for s, t in st if t[2] is not None]
    if half:
        e["MS:4000068"] = {"UO:0000191": [h for _, h in half], "MS:1000767": [i for i, _ in half]}
    return e, tsv


def close(a, b, rel=1e-12):
    """Equal values: strings and integers exactly, numbers to @p rel, lists and tables element by element."""
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(close(a[k], b[k], rel) for k in a)
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(close(x, y, rel) for x, y in zip(a, b))
    if isinstance(a, str) or isinstance(b, str):
        return a == b
    if isinstance(a, int) and isinstance(b, int):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b or abs(a - b) <= rel * max(abs(a), abs(b))
    return a == b


def check_phase2(m, units, in_path, subsampled, bad, qc=None):
    got = {a: v for a, v in m.items() if a in PHASE2_UNITS}
    for a in got:
        want = PHASE2_UNITS[a]
        u = units.get(a)
        if getattr(u, "accession", None) != want and not (want is None and not u):
            bad(f"{a} unit {getattr(u, 'accession', u)!r}, the CV states {want}")
        if subsampled and a in PHASE2_RUNWIDE:
            bad(f"{a} written for a subsampled run")
    ext = os.path.splitext(in_path)[1].lower()
    if ext not in (".mzml", ".mgf"):
        return  # no independent reader (vendor files, mzPeak): units and the subsampling rule only
    spectra = read_mzml(in_path) if ext == ".mzml" else read_mgf(in_path)
    want = expected_phase2(spectra, subsampled)
    if subsampled:
        # Which spectra were read is FASTag's draw: every nearest-rank quartile and range value must still be a
        # value of the whole input's population, and no distribution may appear that the input cannot give.
        full = expected_phase2(spectra, False)
        pops = {"MS:4000062": [float(len(s["peaks"])) for s in spectra if s["level"] == 2],
                "MS:4000116": [s["pint"] for s in spectra if s["level"] == 2 and s["pint"] is not None],
                "MS:4000131": [s["it"] for s in spectra if s["level"] == 1 and s["it"] is not None],
                "MS:4000136": [s["it"] for s in spectra if s["level"] == 2 and s["it"] is not None]}
        pops["MS:4000160"] = pops["MS:4000116"]
        for a, v in got.items():
            if a not in full:
                bad(f"{a} written for a subsampled run, but the whole input does not give it")
            elif a in pops and not all(any(close(x, y) for y in pops[a]) for x in v):
                bad(f"{a} {v} has a value the input does not hold (subsampled)")
        return
    # The TSV's half-TIC medians (qc_version 4) and run-level rows (5) against the same independent reading.
    tsv = want.pop("_tsv", {})
    if qc and qc.get("qc_version") in ("4", "5", "6", "7"):
        for key, v in tsv.items():
            if key not in ("half_tic_median_ms1", "half_tic_median_ms2") and qc.get("qc_version") == "4":
                continue
            tv = qc.get(key)
            if v is None and tv != "n/a":
                bad(f"TSV {key} {tv}, but the input gives no value")
            elif v is not None and (tv in (None, "n/a") or not close(float(tv), v)):
                bad(f"TSV {key} {tv} != {v} (independent reading)")
    for a in sorted(set(want) | set(got)):
        if a not in got:
            bad(f"{a} missing (expected {str(want[a])[:80]})")
        elif a not in want:
            bad(f"{a} written ({str(got[a])[:80]}), but the input does not give it")
        elif not close(got[a], want[a]):
            bad(f"{a} {str(got[a])[:120]} != {str(want[a])[:120]} (independent reading)")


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
    allowed = {"MS:4000059", "MS:4000060", "MS:4000063", "MS:4000064", "MS:4000175", "MS:4000173",
               "MS:4000169"} | PHASE2_UNITS.keys()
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
    check_phase2(m, {q.accession: q.unit for q in rq.qualityMetrics}, in_path, qc.get("subsampled") == "1", bad, qc)
    # qc_version 4: the ion-current values are the TSV's, exactly; a TSV n/a means the metric is left out.
    if qc.get("qc_version") in ("4", "5", "6", "7"):
        for acc, key in ION_TSV.items():
            tv = qc.get(key)
            if tv is None:
                bad(f"the TSV has no {key} (qc_version 4)")
            elif tv == "n/a":
                if acc in m:
                    bad(f"{acc} {m[acc]!r} written, but the TSV's {key} is n/a")
            elif acc not in m or float(tv) != m[acc]:
                bad(f"{acc} {m.get(acc)!r} != TSV {key} {tv}")
    # qc_version 5 (6 and 7 add TSV-only rows, tag_end_kr_share and the SILAC call): the run-level rows the mzQC file holds
    # as single values are the same numbers.
    if qc.get("qc_version") in ("5", "6", "7"):
        for acc, key in (("MS:4000067", "run_duration"), ("MS:4000100", "empty_ms2"),
                         ("MS:4000192", "cycle_time_median_ms1")):
            tv = qc.get(key)
            if tv is None:
                bad(f"the TSV has no {key} (qc_version 5)")
            elif tv == "n/a":
                if acc in m:
                    bad(f"{acc} {m[acc]!r} written, but the TSV's {key} is n/a")
            elif acc not in m or float(tv) != m[acc]:
                bad(f"{acc} {m.get(acc)!r} != TSV {key} {tv}")
        q = m.get("MS:4000107")
        tv = qc.get("ms2_rate")
        if tv is None:
            bad("the TSV has no ms2_rate (qc_version 5)")
        elif (q is None) != (tv == "n/a"):
            bad(f"TSV ms2_rate {tv} but MS:4000107 {q!r}: one is given without the other")
        elif q and not close(float(tv), sum(q) / 4, 1e-9):
            bad(f"TSV ms2_rate {tv} != the mean of MS:4000107 {q}")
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


def add_injection(src, dst):
    """Write @p src (mzML) as a plain mzML whose every scan states an ion injection time (MS:1000927; every fifth
    one in seconds, UO:0000010, the rest in ms) and whose every selected ion states a peak intensity (MS:1000042)
    when it has none: the test input for the injection-time and precursor-intensity metrics."""
    import re
    text = open(src, encoding="utf-8").read()
    body = text[text.find("<mzML"):text.rfind("</mzML>") + len("</mzML>")]  # no indexedmzML wrapper
    k = [0]

    def scan(m):
        k[0] += 1
        ms = 5 + (k[0] % 17) * 1.25 + (7.5 if k[0] % 3 == 0 else 0.0)
        if k[0] % 4 == 0:  # through a referenceable param group (33.25 ms)
            p = '<referenceableParamGroupRef ref="fastag_it"/>'
        elif k[0] % 7 == 0:
            p = (f'<cvParam cvRef="MS" accession="MS:1000927" name="ion injection time" value="{ms / 60000.0!r}" '
                 f'unitCvRef="UO" unitAccession="UO:0000031" unitName="minute"/>')
        elif k[0] % 5 == 0:
            p = (f'<cvParam cvRef="MS" accession="MS:1000927" name="ion injection time" value="{ms / 1000.0!r}" '
                 f'unitCvRef="UO" unitAccession="UO:0000010" unitName="second"/>')
        else:
            p = (f'<cvParam cvRef="MS" accession="MS:1000927" name="ion injection time" value="{ms!r}" '
                 f'unitCvRef="UO" unitAccession="UO:0000028" unitName="millisecond"/>')
        attrs = m.group(1) or ""
        return f"<scan{attrs}>{p}</scan>" if m.group(2) else f"<scan{attrs}>{p}"

    body = re.sub(r"<scan((?:\s[^>]*?)?)(/?)>", scan, body)
    group = ('<referenceableParamGroup id="fastag_it"><cvParam cvRef="MS" accession="MS:1000927" '
             'name="ion injection time" value="33.25" unitCvRef="UO" unitAccession="UO:0000028" '
             'unitName="millisecond"/></referenceableParamGroup>')
    if "<referenceableParamGroupList" in body:
        body = re.sub(r"(<referenceableParamGroupList[^>]*>)", lambda m: m.group(1) + group, body, count=1)
    else:
        body = body.replace("</fileDescription>", "</fileDescription><referenceableParamGroupList count=\"1\">" +
                            group + "</referenceableParamGroupList>", 1)
    n = [0]

    def ion(m):
        if "MS:1000042" in m.group(0):
            return m.group(0)
        n[0] += 1
        return m.group(0).replace("<selectedIon>", '<selectedIon><cvParam cvRef="MS" accession="MS:1000042" '
                                  f'name="peak intensity" value="{1000.0 * n[0] + (n[0] % 7) * 37.5!r}"/>', 1)

    body = re.sub(r"<selectedIon>.*?</selectedIon>", ion, body, flags=re.S)
    with open(dst, "w", encoding="utf-8") as f:
        f.write('<?xml version="1.0" encoding="utf-8"?>\n' + body + "\n")
    print(f"mzqc_check: {dst}: {k[0]} scans with an injection time, {n[0]} precursor intensities added")


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--add-injection":
        add_injection(sys.argv[2], sys.argv[3])
        return 0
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
