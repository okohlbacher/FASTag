"""Fetch the PREREG-silac-v3 held-out files (frozen manifest) from PRIDE over HTTPS; verify and checksum them.

Usage: python3 -I fetch_v3.py MANIFEST LISTING_DIR DEST [ROLE ...]
MANIFEST     manifest-silac-heldout-v3.tsv (frozen)
LISTING_DIR  the PRIDE files/all JSON read by screen_v3.py (<PXD>.json): gives each file's FTP location
DEST         DEST/<PXD>/<file>; a file already there with the listed size is kept (resumable)
ROLE         run and/or search (default both)
Writes DEST/fetch-log.tsv: pxd, file, role, size, listed size, PRIDE md5, md5 ok, sha256, status. Six transfers at a
time (curl, retries). A size or MD5 mismatch is status 'bad' (the file is kept, renamed *.bad, never used).
"""
import csv, hashlib, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor


def digest(path):
    m, s = hashlib.md5(), hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 24), b""):
            m.update(b); s.update(b)
    return m.hexdigest(), s.hexdigest()


def main():
    man, ld, dest = sys.argv[1:4]
    roles = set(sys.argv[4:]) or {"run", "search"}
    rows = [r for r in csv.DictReader(open(man), delimiter="\t") if r["role"] in roles]
    loc = {}
    for pxd in {r["pxd"] for r in rows}:
        for x in json.load(open(os.path.join(ld, pxd + ".json"))):
            for p in x.get("publicFileLocations") or []:
                if p.get("value", "").startswith("ftp://"):
                    loc[(pxd, x["fileName"])] = p["value"].replace("ftp://", "https://", 1)

    def one(r):
        d = os.path.join(dest, r["pxd"]); os.makedirs(d, exist_ok=True)
        path = os.path.join(d, r["file"]); want = int(r["size"])
        if not (os.path.exists(path) and os.path.getsize(path) == want):
            url = loc.get((r["pxd"], r["file"]))
            if not url:
                return dict(r, got=0, md5_ok="", sha256="", status="no_url")
            tmp = path + ".part"
            subprocess.run(["curl", "-fsSL", "--retry", "8", "--retry-delay", "20", "--retry-all-errors", "-C", "-",
                            "-o", tmp, url], check=False)
            if os.path.exists(tmp) and os.path.getsize(tmp) == want:
                os.replace(tmp, path)
        if not (os.path.exists(path) and os.path.getsize(path) == want):
            return dict(r, got=os.path.getsize(path + ".part") if os.path.exists(path + ".part") else 0, md5_ok="",
                        sha256="", status="incomplete")
        md5, sha = digest(path)
        ok = "" if not r["md5"] else str(md5 == r["md5"].lower())
        status = "ok" if ok in ("", "True") else "bad"
        if status == "bad":
            os.replace(path, path + ".bad")
        return dict(r, got=want, md5_ok=ok, sha256=sha, status=status)

    with ThreadPoolExecutor(6) as ex:
        res = list(ex.map(one, rows))
    with open(os.path.join(dest, "fetch-log.tsv"), "a") as f:
        for r in res:
            f.write("\t".join(str(r[k]) for k in ("pxd", "file", "role", "got", "size", "md5", "md5_ok", "sha256", "status")) + "\n")
    bad = [r for r in res if r["status"] != "ok"]
    print(f"{len(res) - len(bad)} ok, {len(bad)} not ok")
    for r in bad: print(r["pxd"], r["file"], r["status"])


if __name__ == "__main__":
    main()
