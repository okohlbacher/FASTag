"""Held-out selection for PREREG-silac-v5 (screen_v4.py of PREREG-silac-v4, unchanged in its rules except:
(1) the 16 PXDs of the v4 test are excluded as well (V4), with v2, v3, the reserved/development PXDs and every PXD in
the group's PRIDE mirror (mirror_pxds.txt, read 2026-12-04: the v4 list plus the mirror's current list);
(2) label-free Orbitrap: LF_ORBITRAP = 20 PXDs (v4: 3), newest first from the PRIDE "Orbitrap" keyword listing, <= 6
runs each, so that about 120 label-free runs decide the light-only endpoint E3b (PREREG-silac-v5 section 3.1);
(3) PXDs whose runs other FASTag studies used are excluded too (other_studies_pxds.txt: the run lists, truth and staging
tables of the alkylation held-out study and the qc-validation study, 2026-12-04).
Everything else is screen_v4.py's (its docstring follows). Metadata only (no data file is fetched).

Usage: python3 -I screen_v5.py OUTDIR  (reads OUTDIR/pride_silac_candidates.tsv, OUTDIR/mirror_pxds.txt; writes
OUTDIR/listing/, OUTDIR/screen-v5.tsv, OUTDIR/manifest-silac-heldout-v5.tsv)

--- screen_v4.py ---
Held-out selection for PREREG-silac-v4 (screen_v3.py of PREREG-silac-v3 with the v3 PXDs excluded, and, by the
owner's decision of 2026-12-02, an Orbitrap SILAC PXD counts only with a READABLE per-run search file by name:
a file whose name contains evidence or msms and ends in .txt, or ends in psm.tsv, PSMs.txt, .msf, .pep.xml,
.pepXML or .mzid(.gz), or an archive whose name says txt, combined, MaxQuant/MQ, search, FragPipe or psm; protein-level
tables (proteinGroups, *protein*, *.xlsx), parameter files (mqpar, parameters) and DIA reports do not count.
Screening goes on newest first through the candidate listing until 10 such Orbitrap PXDs are taken; a PXD passing
every other rule but this one is recorded as "out: no_readable_search". from PRIDE metadata only (no data file is fetched).

Usage: python3 -I screen_v3.py OUTDIR
Reads OUTDIR/pride_silac_candidates.tsv (made by candidates.py) and OUTDIR/mirror_pxds.txt; writes
OUTDIR/listing/ (the PRIDE JSON it read: search pages and per-project files/all), OUTDIR/screen-v4.tsv (one row
per candidate and class with the decision and its reason) and OUTDIR/manifest-silac-heldout-v4.tsv (the run list).

Rules (PREREG-silac-v3 section 3.2, fixed before any data is fetched):
SILAC PXDs, newest first from the candidate listing, not excluded; per instrument class by run format (.raw:
Orbitrap; .d.zip: timsTOF; the PRIDE instruments must include one of the class; an Astral-only project is out):
  - text (title, description, protocols) names SILAC;
  - not DIA-only: a DIA word without a DDA word is out; files with a DIA token are never runs;
  - runs: RAW-category files of the class format, no DIA token, <= 4 GB; at least one;
  - a per-run search deposit: a SEARCH-category file, or a non-RAW file whose name says evidence/msms/psm/
    peptide(s)/txt/MaxQuant/FragPipe/combined/search with a text or archive extension;
  - Orbitrap: taken until 10 PXDs; timsTOF: every eligible PXD (fewer than 10: the class is inconclusive).
Label-free PXDs, 3 per class, newest first from PRIDE keyword listings ("Orbitrap"; "timsTOF"), not excluded and
not in the SILAC listing: instruments of the class only, no label or DIA word in title/description/protocols or
quantification methods, >= 6 runs of the class format, no DIA token, <= 4 GB each.
Runs per PXD: the eligible files sorted by name, those at indices round(i(n-1)/5), i = 0..5 (all when n <= 6).
"""
import json, os, re, sys, time, urllib.request

API = "https://www.ebi.ac.uk/pride/ws/archive/v3"
V2 = set("PXD031924 PXD039806 PXD042191 PXD046238 PXD047063 PXD048421 PXD054505 PXD056725 PXD061306 PXD061384 "
         "PXD064721 PXD065282 PXD065290 PXD066221 PXD066863 PXD079138 PXD079349 PXD079678 PXD079824 PXD086085 "
         "PXD087065 PXD087114".split())
V3 = set("PXD087571 PXD086824 PXD082712 PXD082146 PXD079777 PXD079310 PXD079319 PXD078938 PXD077924 PXD077889 "
         "PXD057266 PXD037501 PXD033811 PXD088101 PXD088142 PXD087980 PXD086659 PXD086072 PXD085661".split())
V4 = set("PXD076071 PXD075274 PXD074990 PXD074631 PXD073558 PXD073555 PXD073468 PXD071779 PXD070854 PXD070694 "
         "PXD087208 PXD086979 PXD086559 PXD084776 PXD084305 PXD084081".split())
LF_N = {"orbitrap": 20, "timstof": 3}
RESERVED = set("PXD067551 PXD045734 PXD042192 PXD051488 PXD082747 PXD046777 PXD070104 PXD050961 PXD047397 PXD057350 "
               "PXD066866 PXD059885".split())
DIA_W = re.compile(r"\bDIA\b|data[- ]independent|\bSWATH\b|dia-?PASEF", re.I)
DDA_W = re.compile(r"\bDDA\b|data[- ]dependent|dda-?PASEF|top[- ]?\d+|\bTop ?N\b", re.I)
DIA_TOKEN = re.compile(r"(^|[_\-.])DIA([_\-.]|$)", re.I)
SILAC_W = re.compile(r"SILAC|stable isotope label(l)?ing (by|with) amino acids", re.I)
LABEL_W = re.compile(r"SILAC|\bTMT|iTRAQ|tandem mass tag|isotop|label(l)?ed|label(l)?ing|heavy|dimethyl|\b18O\b|"
                     r"\bPRM\b|\bSRM\b|\bMRM\b|cross-?link", re.I)
READABLE = re.compile(r"(evidence|msms)[^/]*\.txt$|psm\.tsv$|psms\.txt$|\.msf$|\.pep\.xml$|\.pepxml$|\.mzid(\.gz)?$|"
                      r"(txt|combined|maxquant|(^|[_\-.])mq|search|fragpipe|psm)[^/]*\.(zip|tar|tar\.gz|tgz|7z)$", re.I)
NOT_READABLE = re.compile(r"proteingroups|protein|\.xlsx?$|mqpar|parameters|report.*\.tsv$", re.I)
SEARCH_NAME = re.compile(r"(evidence|msms|psm|peptides?|txt|maxquant|fragpipe|combined|search)[^/]*"
                         r"\.(txt|tsv|csv|zip|tar|tar\.gz|tgz|7z|gz|mzid|pep\.xml|pepxml)$", re.I)
MAXB = 4_000_000_000
FMT = {"orbitrap": re.compile(r"\.raw$", re.I), "timstof": re.compile(r"\.d\.zip$", re.I)}


def get(url, cache):
    if os.path.exists(cache):
        return json.load(open(cache))
    for attempt in range(4):
        try:
            d = json.load(urllib.request.urlopen(url, timeout=120))
            json.dump(d, open(cache, "w"))
            return d
        except Exception:
            time.sleep(5 * (attempt + 1))
    raise RuntimeError("cannot read " + url)


def text(p):
    return " ".join(str(p.get(k) or "") for k in ("title", "projectDescription", "sampleProcessingProtocol",
                                                     "dataProcessingProtocol"))


def pick(names):
    n = len(names)
    if n <= 6: return list(names)
    return [names[i] for i in sorted({round(i * (n - 1) / 5) for i in range(6)})]


def cat(x): return (x.get("fileCategory") or {}).get("value", "")


def runs_of(files, cls):
    return sorted((x for x in files if cat(x) == "RAW" and FMT[cls].search(x["fileName"])
                   and not DIA_TOKEN.search(x["fileName"]) and 0 < (x.get("fileSizeBytes") or 0) <= MAXB),
                  key=lambda x: x["fileName"])


def main():
    od = sys.argv[1]
    ld = os.path.join(od, "listing"); os.makedirs(ld, exist_ok=True)
    mirror = set(open(os.path.join(od, "mirror_pxds.txt")).read().split())
    mirror |= set(open(os.path.join(od, "other_studies_pxds.txt")).read().split())
    excluded = lambda a: a in V2 or a in V3 or a in V4 or a in RESERVED or a in mirror
    # the SILAC listing (candidates.py order) with full project records from the search pages
    recs = {}
    for page in range(10):
        for p in get(f"{API}/search/projects?keyword=SILAC&pageSize=100&page={page}&sortDirection=DESC&sortFields=submissionDate",
                     os.path.join(ld, f"silac-page{page}.json")):
            recs.setdefault(p["accession"], p)
    order = [l.split("\t")[0] for l in open(os.path.join(od, "pride_silac_candidates.tsv")).read().splitlines()[1:]]
    screen, manifest = [], []
    taken = {"orbitrap": 0, "timstof": 0}
    for acc in order:
        p = recs.get(acc)
        if p is None or excluded(acc): continue
        ins = ";".join(p.get("instruments") or [])
        if taken["orbitrap"] >= 10 and "tims" not in ins.lower(): continue  # only timsTOF still wanted
        t = text(p)
        files = get(f"{API}/projects/{acc}/files/all", os.path.join(ld, acc + ".json"))
        srch = [x for x in files if cat(x) not in ("RAW", "FASTA") and (cat(x) == "SEARCH" or SEARCH_NAME.search(x["fileName"]))]
        for cls in ("orbitrap", "timstof"):
            if taken[cls] >= 10: continue
            runs = runs_of(files, cls)
            if not any(FMT[cls].search(x["fileName"]) for x in files if cat(x) == "RAW"): continue
            why = None
            cls_ins = ("tims" in ins.lower()) if cls == "timstof" else bool(re.search(r"exactive|orbitrap|exploris|lumos|fusion|eclipse|ascend", ins, re.I))
            if not cls_ins: why = "instrument_not_of_class"
            elif cls == "orbitrap" and "astral" in ins.lower() and not re.search(r"exactive|orbitrap (fusion|eclipse|ascend|exploris)|exploris|lumos", ins, re.I):
                why = "astral"
            elif not SILAC_W.search(t): why = "no_silac_word"
            elif DIA_W.search(t) and not DDA_W.search(t): why = "dia_only"
            elif not runs: why = "no_eligible_runs"
            elif not srch: why = "no_search_files"
            elif cls == "orbitrap" and not any(READABLE.search(x["fileName"]) and not NOT_READABLE.search(x["fileName"])
                                               for x in srch):
                why = "no_readable_search"
            screen.append(dict(pxd=acc, group="silac", cls=cls, decision="take" if why is None else "out", reason=why or "-",
                               runs=len(runs), search=len(srch), instruments=ins))
            if why is None:
                taken[cls] += 1
                by = {x["fileName"]: x for x in runs}
                for nm in pick([x["fileName"] for x in runs]):
                    manifest.append(dict(pxd=acc, group="silac", instrument_class=cls, role="run", file=nm,
                                         size=by[nm]["fileSizeBytes"], md5=by[nm].get("checksum") or "", eligible=len(runs)))
                for x in sorted(srch, key=lambda x: x["fileName"]):
                    manifest.append(dict(pxd=acc, group="silac", instrument_class=cls, role="search", file=x["fileName"],
                                         size=x.get("fileSizeBytes") or 0, md5=x.get("checksum") or "", eligible=""))
    # label-free: LF_N per class
    silac_set = set(order)
    for cls, kw in (("orbitrap", "Orbitrap"), ("timstof", "timsTOF")):
        got = 0
        for page in range(20):
            if got >= LF_N[cls]: break
            for p in get(f"{API}/search/projects?keyword={kw}&pageSize=100&page={page}&sortDirection=DESC&sortFields=submissionDate",
                         os.path.join(ld, f"lf-{cls}-page{page}.json")):
                if got >= LF_N[cls]: break
                acc = p["accession"]
                if excluded(acc) or acc in silac_set: continue
                ins = ";".join(p.get("instruments") or [])
                own = ("tims" in ins.lower()) if cls == "timstof" else (bool(re.search(r"exactive|orbitrap|exploris|lumos|fusion|eclipse|ascend", ins, re.I))
                                                                        and not re.search(r"tims|astral|tof", ins, re.I))
                if not own or (cls == "timstof" and re.search(r"exactive|orbitrap|exploris|astral", ins, re.I)): continue
                quant = " ".join((q.get("name") or "") if isinstance(q, dict) else str(q) for q in (p.get("quantificationMethods") or []))
                t = text(p) + " " + quant
                why = None
                if LABEL_W.search(t): why = "label_word"
                elif DIA_W.search(t): why = "dia_word"
                files = None
                if why is None:
                    files = get(f"{API}/projects/{acc}/files/all", os.path.join(ld, acc + ".json"))
                    runs = runs_of(files, cls)
                    if len(runs) < 6: why = "fewer_than_6_runs"
                screen.append(dict(pxd=acc, group="label-free", cls=cls, decision="take" if why is None else "out",
                                   reason=why or "-", runs=len(runs_of(files, cls)) if files else "", search="", instruments=ins))
                if why is None:
                    got += 1
                    runs = runs_of(files, cls)
                    by = {x["fileName"]: x for x in runs}
                    for nm in pick([x["fileName"] for x in runs]):
                        manifest.append(dict(pxd=acc, group="label-free", instrument_class=cls, role="run", file=nm,
                                             size=by[nm]["fileSizeBytes"], md5=by[nm].get("checksum") or "", eligible=len(runs)))
    with open(os.path.join(od, "screen-v5.tsv"), "w") as f:
        keys = ["pxd", "group", "cls", "decision", "reason", "runs", "search", "instruments"]
        f.write("\t".join(keys) + "\n")
        for r in screen: f.write("\t".join(str(r[k]) for k in keys) + "\n")
    with open(os.path.join(od, "manifest-silac-heldout-v5.tsv"), "w") as f:
        keys = ["pxd", "group", "instrument_class", "role", "file", "size", "md5", "eligible"]
        f.write("\t".join(keys) + "\n")
        for r in manifest: f.write("\t".join(str(r[k]) for k in keys) + "\n")
    runs = [r for r in manifest if r["role"] == "run"]
    print(f"{len(runs)} runs, {sum(int(r['size']) for r in runs) / 1e9:.1f} GB; search files "
          f"{sum(1 for r in manifest if r['role'] == 'search')}, {sum(int(r['size']) for r in manifest if r['role'] == 'search') / 1e9:.1f} GB")
    for c in ("orbitrap", "timstof"):
        for g in ("silac", "label-free"):
            print(c, g, "PXDs", len({r['pxd'] for r in runs if r['instrument_class'] == c and r['group'] == g}),
                  "runs", sum(1 for r in runs if r['instrument_class'] == c and r['group'] == g))


if __name__ == "__main__":
    main()
