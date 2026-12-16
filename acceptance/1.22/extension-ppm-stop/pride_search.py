#!/usr/bin/env python3
"""Candidate pool for PREREG-extension-ppm-stop from PRIDE Archive v3 metadata only (titles, instruments,
organisms, protocols, file names and sizes). No result file is downloaded or opened.
usage: python3 -I pride_search.py <out dir> [pages] [exclusions.tsv: skip excluded PXDs before listing files]"""
import json, os, re, sys, time, urllib.parse, urllib.request

OUT = sys.argv[1]
API = "https://www.ebi.ac.uk/pride/ws/archive/v3"
KEYWORDS = ["Q Exactive HF", "Q Exactive Plus", "Orbitrap Exploris 480", "Q Exactive HF-X", "Orbitrap Fusion Lumos",
            "Orbitrap Exploris 240", "Orbitrap Eclipse", "Q Exactive"]
PAGES = int(sys.argv[2]) if len(sys.argv) > 2 else 4
EXCL = {l.split("\t")[0] for l in open(sys.argv[3])} if len(sys.argv) > 3 else set()
INSTR = re.compile(r"^(Q Exactive( HF| HF-X| Plus)?|Orbitrap Exploris (480|240)|Orbitrap Fusion Lumos|Orbitrap Fusion|Orbitrap Eclipse)$")
ORG = {"Homo sapiens (human)": "human", "Mus musculus (mouse)": "mouse",
       "Saccharomyces cerevisiae (baker's yeast)": "yeast", "Rattus norvegicus (rat)": "rat",
       "Arabidopsis thaliana (mouse-ear cress)": "arabidopsis", "Escherichia coli": "ecoli",
       "Drosophila melanogaster (fruit fly)": "fly", "Danio rerio (zebrafish)": "zebrafish"}
BAD = re.compile(r"\b(TMT|TMTpro|iTRAQ|SILAC|label(l)?ing|crosslink|cross-link|DIA|data[- ]independent|SWATH|"
                 r"glyco|phospho|ubiquitin|acetylom|immunopeptid|HLA|MHC|single[- ]cell|DIA-NN|Spectronaut)\b", re.I)


def get(url):
    for i in range(4):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"Accept": "application/json",
                                                                             "User-Agent": "prereg-search"}), timeout=60) as r:
                return json.load(r)
        except Exception as e:  # noqa: BLE001
            time.sleep(5 * (i + 1)); err = e
    raise err


projects = {}
for kw in KEYWORDS:
    for page in range(PAGES):
        q = urllib.parse.urlencode({"keyword": kw, "pageSize": 100, "page": page, "sortDirection": "DESC",
                                    "sortFields": "submissionDate"})
        res = get(f"{API}/search/projects?{q}")
        if not res:
            break
        for p in res:
            projects[p["accession"]] = p
json.dump(projects, open(os.path.join(OUT, "pride-search-raw.json"), "w"))
cands = []
for acc, p in projects.items():
    instr = [i if isinstance(i, str) else i.get("name", "") for i in p.get("instruments", [])]
    orgs = [o if isinstance(o, str) else o.get("name", "") for o in p.get("organisms", [])]
    text = " ".join(str(p.get(k) or "") for k in ("title", "projectDescription", "sampleProcessingProtocol",
                                                   "dataProcessingProtocol", "keywords"))
    if not instr or not all(INSTR.match(i) for i in instr):
        continue
    if len(orgs) != 1 or orgs[0] not in ORG or acc in EXCL:
        continue
    if "maxquant" not in text.lower() or BAD.search(text):
        continue
    cands.append({"accession": acc, "title": (p.get("title") or "")[:100], "instruments": instr,
                  "organism": ORG[orgs[0]], "published": p.get("publicationDate") or p.get("submissionDate") or ""})
print(len(projects), "projects;", len(cands), "pass the metadata rule")
# file lists (names, categories, sizes only)
for c in cands:
    q = urllib.parse.urlencode({"pageSize": 1000, "page": 0})
    try:
        files = get(f"{API}/projects/{c['accession']}/files?{q}")
    except Exception as e:  # noqa: BLE001
        c["error"] = repr(e); continue
    raws = [f for f in files if f["fileName"].lower().endswith(".raw")]
    mq = [f["fileName"] for f in files if re.search(r"(^|[_/-])(txt|msms|combined)[^/]*\.(zip|txt|gz|7z)$|^msms\.txt$",
                                                     f["fileName"], re.I)]
    c["n_raw"] = len(raws)
    c["raw_gb"] = round(sum(f.get("fileSizeBytes", 0) for f in raws) / 1e9, 1)
    c["mq_files"] = mq[:5]
    time.sleep(0.3)
json.dump(cands, open(os.path.join(OUT, "pride-candidates.json"), "w"), indent=1)
ok = [c for c in cands if c.get("mq_files") and 6 <= c.get("n_raw", 0) <= 60 and c.get("raw_gb", 99) <= 60]
ok.sort(key=lambda c: c["published"], reverse=True)
with open(os.path.join(OUT, "pride-candidates.tsv"), "w") as f:
    f.write("accession\tpublished\torganism\tinstruments\tn_raw\traw_gb\tmq_files\ttitle\n")
    for c in ok:
        f.write(f"{c['accession']}\t{c['published']}\t{c['organism']}\t{','.join(c['instruments'])}\t{c['n_raw']}\t"
                f"{c['raw_gb']}\t{','.join(c['mq_files'])}\t{c['title']}\n")
print(len(ok), "with a MaxQuant txt/msms file, 6-60 RAWs, <= 60 GB")
