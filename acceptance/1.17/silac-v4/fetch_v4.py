"""Fetch the PREREG-silac-v4 held-out files from PRIDE over HTTPS; verify and checksum them
(fetch_v3_d2.py of PREREG-silac-v3, unchanged otherwise).

Usage: python3 -I fetch_v4.py MANIFEST LISTING_DIR DEST [ROLE ...]
MANIFEST     manifest-silac-heldout-v4.tsv (frozen)
LISTING_DIR  the PRIDE files/all JSON read by screen_v3.py (<PXD>.json): gives each file's FTP location
DEST         DEST/<PXD>/<file>; a file already there with the listed size is kept (resumable)
ROLE         run and/or search (default both)
Writes DEST/fetch-log.tsv: pxd, file, role, size, listed size, PRIDE checksum, checksum ok, sha256, status. Six
transfers at a time (curl, retries). A size or checksum mismatch is status 'bad' (the file is kept, renamed *.bad,
never used). Deviation D2 (after the freeze, before any run): PRIDE's checksum field is SHA-1 (40 hex digits),
not MD5; the frozen version compared MD5 and marked good files bad. A checksum is now compared by its length
(32: MD5, 40: SHA-1), and a *.bad file from the frozen version is re-checked before anything is fetched again.
"""
import csv, hashlib, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor


def digest(path):
    m, s, h1 = hashlib.md5(), hashlib.sha256(), hashlib.sha1()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 24), b""):
            m.update(b); s.update(b); h1.update(b)
    return m.hexdigest(), h1.hexdigest(), s.hexdigest()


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
        if os.path.exists(path + ".bad") and not os.path.exists(path):
            os.replace(path + ".bad", path)   # re-checked below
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
        md5, sha1, sha = digest(path)
        ck = (r["md5"] or "").lower()
        ok = "" if not ck else str((md5 if len(ck) == 32 else sha1) == ck)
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
