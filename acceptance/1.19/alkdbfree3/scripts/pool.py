#!/usr/bin/env python3
"""Held-out pool for PREREG-alkdbfree3 (as alkdbfree2; CAM: first 1,500 hits per keyword; NEM: three more keywords): PRIDE v3 keyword search per reagent class, Thermo high-resolution
instruments only, minus every excluded PXD. Writes inputs/pool.tsv (accession, class keyword hit, instruments,
submission date) and caches each project record (JSON) under inputs/records/. Record text only; no data file is
fetched and no FASTag output exists for these projects.
usage: pool.py <exclude.txt> <outdir>"""
import json, re, sys, time, urllib.request, urllib.parse
from pathlib import Path

API = "https://www.ebi.ac.uk/pride/ws/archive/v3"
QUERIES = {
    "PROP": ["acrylamide", "propionamide"],
    "NEM": ["N-ethylmaleimide", "ethylmaleimide", "N-ethyl maleimide", "NEM alkylation", "NEM-alkylated"],
    "MMTS": ["methyl methanethiosulfonate", "MMTS"],
    "IAC": ["iodoacetic acid", "iodoacetate"],
    "NONE": ["without reduction and alkylation", "no reduction and alkylation", "not reduced or alkylated",
             "no alkylation", "without alkylation", "were not alkylated", "non-alkylated",
             "immunopeptidome", "HLA ligandome", "MHC class I peptides", "HLA class I peptides", "HLA peptidome"],
    "CAM": ["iodoacetamide", "chloroacetamide"],
}
THERMO_HR = re.compile(r"Q Exactive|Exploris|Orbitrap Fusion|Lumos|Eclipse|Astral|Ascend|Orbitrap Elite", re.I)


def get(url, tries=4):
    for i in range(tries):
        try:
            with urllib.request.urlopen(url, timeout=90) as r:
                return r.read().decode("utf-8"), dict(r.headers)
        except Exception:
            time.sleep(5 * (i + 1))
    return None, {}


def main():
    excl = {l.strip() for l in open(sys.argv[1]) if l.strip().startswith("PXD")}
    out = Path(sys.argv[2])
    rec = out / "records"
    rec.mkdir(parents=True, exist_ok=True)
    hits = {}
    for cls, kws in QUERIES.items():
        for kw in kws:
            page, pages = 0, None
            while True:
                q = urllib.parse.urlencode({"keyword": kw, "pageSize": 100, "page": page})
                body, hdr = get(f"{API}/search/projects?{q}")
                if body is None:
                    break
                if pages is None:
                    total = int(hdr.get("total_records", hdr.get("Total_records", "0")) or 0)
                    pages = (total + 99) // 100
                    if cls == "CAM":
                        pages = min(pages, 15)  # CAM is plentiful: the first 1,500 hits per keyword
                for p in json.loads(body):
                    acc = p.get("accession", "")
                    if not acc.startswith("PXD") or acc in excl:
                        continue
                    insts = ",".join(i if isinstance(i, str) else i.get("name", "") for i in (p.get("instruments") or []))
                    hits.setdefault(acc, {"classes": set(), "kw": set(), "inst": insts,
                                          "date": p.get("submissionDate", ""), "title": p.get("title", "")})
                    hits[acc]["classes"].add(cls)
                    hits[acc]["kw"].add(kw)
                page += 1
                if page >= pages:
                    break
    rows = []
    for acc, h in sorted(hits.items()):
        if not THERMO_HR.search(h["inst"] or ""):
            continue
        rows.append(acc)
        f = rec / f"{acc}.json"
        if not f.exists():
            body, _ = get(f"{API}/projects/{acc}")
            if body:
                f.write_text(body)
    with open(out / "pool.tsv", "w") as fh:
        fh.write("pxd\tclasses\tkeywords\tinstruments\tsubmission\ttitle\n")
        for acc in rows:
            h = hits[acc]
            fh.write("\t".join([acc, ",".join(sorted(h["classes"])), ";".join(sorted(h["kw"])), h["inst"],
                                str(h["date"])[:10], h["title"].replace("\t", " ")[:150]]) + "\n")
    print(len(hits), "hits,", len(rows), "Thermo high-res, records cached")


if __name__ == "__main__":
    main()
