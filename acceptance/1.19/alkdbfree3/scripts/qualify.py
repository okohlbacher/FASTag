#!/usr/bin/env python3
"""Does an mzML qualify as the held-out run? At least 5,000 MS2 spectra, and at least 90 % of the MS2 filter strings
(MS:1000512) name a high-resolution analyzer (FTMS or ASTMS) and a data-dependent scan (' d '). Prints
'qualifies' or the reason, with the counts. Streaming parse; no FASTag.
usage: qualify.py <mzML>"""
import sys
import xml.etree.ElementTree as ET
n2 = hr = dd = 0
lvl = None
filt = None
for ev, el in ET.iterparse(sys.argv[1], events=("start", "end")):
    tag = el.tag.rsplit("}", 1)[-1]
    if ev == "start" and tag == "spectrum":
        lvl, filt = None, None
    elif ev == "end" and tag == "cvParam":
        acc = el.get("accession")
        if acc == "MS:1000511":
            lvl = el.get("value")
        elif acc == "MS:1000512":
            filt = el.get("value") or ""
    elif ev == "end" and tag == "spectrum":
        if lvl == "2":
            n2 += 1
            f = filt or ""
            if f.startswith("FTMS") or f.startswith("ASTMS"):
                hr += 1
            if " d " in f:
                dd += 1
        el.clear()
    elif ev == "end" and tag in ("binaryDataArrayList",):
        el.clear()
ok = n2 >= 5000 and hr >= 0.9 * n2 and dd >= 0.9 * n2
print(("qualifies" if ok else "fails") + f"\tms2={n2}\thighres={hr}\tdd={dd}")
