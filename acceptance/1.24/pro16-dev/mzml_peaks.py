#!/usr/bin/env python3
"""Extract the peaks of selected MS2 spectra from an mzML (standard library only).

usage: mzml_peaks.py run.mzML ids.txt out.tsv
ids.txt: one native ID per line ("controllerType=0 controllerNumber=1 scan=N"), or '*' for every MS2.
out.tsv: id <TAB> mz1,mz2,... <TAB> int1,int2,...  (positive intensities only, m/z sorted; as FASTag's loc_peaks)
"""
import base64, struct, sys, zlib
import xml.etree.ElementTree as ET

NS = "{http://psi.hupo.org/ms/mzml}"


def decode(bda):
    cv = {c.get("accession") for c in bda.iter(NS + "cvParam")}
    raw = base64.b64decode(bda.find(NS + "binary").text or b"")
    if "MS:1000574" in cv:  # zlib
        raw = zlib.decompress(raw)
    if any(a in cv for a in ("MS:1002312", "MS:1002313", "MS:1002314")):
        raise SystemExit("numpress not supported")
    fmt = "d" if "MS:1000523" in cv else "f"
    n = len(raw) // struct.calcsize(fmt)
    vals = struct.unpack("<%d%s" % (n, fmt), raw)
    kind = "mz" if "MS:1000514" in cv else "int" if "MS:1000515" in cv else "other"
    return kind, vals


def main():
    mzml, ids_f, out_f = sys.argv[1:4]
    want = {l.rstrip("\n") for l in open(ids_f) if l.strip()}
    every = "*" in want
    n = 0
    with open(out_f, "w") as out:
        for ev, el in ET.iterparse(mzml, events=("end",)):
            if el.tag != NS + "spectrum":
                continue
            sid = el.get("id")
            lvl = None
            for c in el.findall(NS + "cvParam"):
                if c.get("accession") == "MS:1000511":
                    lvl = int(c.get("value"))
            if lvl == 2 and (every or sid in want):
                arr = {}
                for bda in el.iter(NS + "binaryDataArray"):
                    k, v = decode(bda)
                    arr[k] = v
                pk = sorted((m, i) for m, i in zip(arr.get("mz", ()), arr.get("int", ())) if i > 0)
                out.write(sid + "\t" + ",".join(repr(m) for m, _ in pk) + "\t" +
                          ",".join(repr(i) for _, i in pk) + "\n")
                n += 1
            el.clear()
    print(f"{n} spectra written", file=sys.stderr)


if __name__ == "__main__":
    main()
