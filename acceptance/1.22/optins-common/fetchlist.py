#!/usr/bin/env python3
"""The fetch list of an option whose eligibility runs after the freeze tag (postfreeze.py), shared (acceptance/1.22;
r1i of PREREG-extension-ppm-stop, 2026-12-18). Standard library only. PRIDE metadata only: each study's file list
(names, sizes, checksums), the field the owner's PRIDE rule of 2026-12-16 lets a frozen selection rule read; no file
of a project is fetched or opened.

usage: fetchlist.py <option dir>      (at the freeze, after pick.py, before FROZEN.sha256; network: PRIDE Archive v3)

For every study of <option dir>/studies.tsv (main and reserve), the project's whole PRIDE file list (every page of
/projects/<PXD>/files until an empty one, not only the first page pride_search.py reads) is saved as <option dir>/sel/files/<PXD>.json;
a list saved before is read again instead of fetched (so the script is repeatable offline; the selftest's input).
Then <option dir>/sel/author-files.tsv (columns study, kind, file, bytes, checksum; PRIDE's values) is written:
  kind 'author': every file pride_search.py's MaxQuant rule matches (MQ below: all of them, not its first five) and
                 every file named exactly parameters.txt or mqpar.xml: what is fetched after the tag (§8 step 12);
  kind 'raw':    every file whose name ends in .raw, in any case: the RAWs of eligibility rule (e) (eligibility.py
                 --raw-list) and of the RAW fetch (postfreeze.py raws).
Frozen at the tag (FROZEN.sha256; postfreeze.py's FROZEN_IN). postfreeze.py write and check refuse unless each
study's files/ holds exactly its 'author' files, with PRIDE's sizes and checksums.
Prints one line per study (the checklist keeps it as sel/fetchlist.log). Exit 0; 2 on a PRIDE error or a file list
it cannot represent (a name with a tab, a newline or '/', one name listed twice with different sizes): nothing is
written then; rerun (metadata only).
"""
import csv, json, os, re, sys, time, urllib.parse, urllib.request

API = "https://www.ebi.ac.uk/pride/ws/archive/v3"
PAGE, MAX_PAGES = 1000, 100
# pride_search.py's MaxQuant file rule (extension-ppm-stop/pride_search.py, frozen), character for character.
MQ = re.compile(r"(^|[_/-])(txt|msms|combined)[^/]*\.(zip|txt|gz|7z)$|^msms\.txt$", re.I)
PARAMS = ("parameters.txt", "mqpar.xml")


class Fail(Exception):
    pass


def get(url):
    for i in range(4):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"Accept": "application/json",
                                                                             "User-Agent": "prereg-fetchlist"}),
                                        timeout=120) as r:
                return json.load(r)
        except Exception as e:  # noqa: BLE001
            err = e
            time.sleep(5 * (i + 1))
    raise Fail(f"{url}: {err!r}")


def listing(acc):
    """Every file record of the project, page by page until an empty page (a server that caps the page size below
    PAGE still gives every record)."""
    out = []
    for page in range(MAX_PAGES):
        q = urllib.parse.urlencode({"pageSize": PAGE, "page": page})
        res = get(f"{API}/projects/{acc}/files?{q}")
        if not isinstance(res, list):
            raise Fail(f"{acc}: page {page} is not a list of file records")
        if not res:
            return out
        out += res
        time.sleep(0.3)
    raise Fail(f"{acc}: more than {MAX_PAGES} pages")


def rows_of(study, records):
    files = {}
    for r in records:
        name, size, ck = r.get("fileName"), r.get("fileSizeBytes"), r.get("checksum") or ""
        if not isinstance(name, str) or not name or re.search(r"[\t\n\r/]", name) or not isinstance(size, int):
            raise Fail(f"{study}: a file record that cannot be listed: {name!r}, {size!r}")
        if name in files and files[name] != (size, ck):
            raise Fail(f"{study}: {name} listed twice with different sizes or checksums")
        files[name] = (size, ck)
    out = []
    for name in sorted(files):
        kind = "author" if MQ.search(name) or name in PARAMS else "raw" if name.lower().endswith(".raw") else None
        if kind:
            out.append({"study": study, "kind": kind, "file": name, "bytes": files[name][0],
                        "checksum": files[name][1]})
    return sorted(out, key=lambda r: (r["kind"] != "author", r["file"]))


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    opt = argv[0]
    with open(os.path.join(opt, "studies.tsv"), newline="") as f:
        studies = [r["study"] for r in csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t")]
    sel = os.path.join(opt, "sel", "files")
    os.makedirs(sel, exist_ok=True)
    rows, lines = [], []
    try:
        for acc in studies:
            if not re.fullmatch(r"PXD\d{6}", acc):
                raise Fail(f"studies.tsv: {acc!r} is not a PXD accession")
            path = os.path.join(sel, f"{acc}.json")
            if os.path.exists(path):
                with open(path) as f:
                    records = json.load(f)
                how = "saved list"
            else:
                records = listing(acc)
                tmp = path + ".part"
                with open(tmp, "w") as f:
                    json.dump(records, f, indent=1, sort_keys=True)
                os.replace(tmp, path)
                how = "fetched"
            r = rows_of(acc, records)
            au = [x for x in r if x["kind"] == "author"]
            lines.append(f"{acc}: {len(records)} files listed ({how}); {len(au)} author files, "
                         f"{sum(x['bytes'] for x in au) / 1e9:.2f} GB: {', '.join(x['file'] for x in au) or '-'}; "
                         f"{len(r) - len(au)} RAWs")
            rows += r
    except Fail as e:
        print(f"fetchlist.py: {e}", file=sys.stderr)
        return 2
    out = os.path.join(opt, "sel", "author-files.tsv")
    with open(out + ".part", "w", newline="") as f:
        w = csv.DictWriter(f, ["study", "kind", "file", "bytes", "checksum"], delimiter="\t", lineterminator="\n")
        w.writeheader(); w.writerows(rows)
    os.replace(out + ".part", out)
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
