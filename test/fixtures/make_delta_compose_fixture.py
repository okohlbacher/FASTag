#!/usr/bin/env python3
"""Writes delta_compose.mgf, the 1.21.6 fixture of -delta_out's compositions,
isotope variants and families (#314-#316). Standard library only.

In-silico spectra as make_delta_sites_fixture.py writes them (charge 2,
singly charged b1..b(n-1) and y1..y(n-1), 20 noise peaks between m/z 150 and
the peptide mass, fragment m/z with a Gaussian error of sd 0.001 Da) of
TLTLSGMLAEAIR (Ecoli_MS2_small.fasta) with a TMT6plex label on its
N-terminus that FASTag is not told about:

  scans   1-24  [TMT]TLTLSGMLAEAIR             the label alone (+229.163)
  scans 101-124 [TMT]TLT[+P]LSGMLAEAIR         TMT + Phospho on T3 (+309.129)
  scans 201-206 T[+P]LT[+P]LSGMLAEAIR          2 x Phospho, no label (+159.933)
  scans 301-306 as 101-106, the precursor m/z on the 13C peak (+1.00336 / 2)

Deterministic (random.Random seed 20261207).

usage: make_delta_compose_fixture.py <outfile>
"""
import random
import sys

MONO = {
    "G": 57.02146372, "A": 71.03711379, "S": 87.03202841, "P": 97.05276385,
    "V": 99.06841391, "T": 101.04767847, "C": 103.00918478, "L": 113.08406398,
    "I": 113.08406398, "N": 114.04292744, "D": 115.02694303, "Q": 128.05857751,
    "K": 128.09496302, "E": 129.04259309, "M": 131.04048491, "H": 137.05891186,
    "F": 147.06841391, "R": 156.10111103, "Y": 163.06332853, "W": 186.07931295,
}
WATER = 18.0105646837
PROTON = 1.00727646677
TMT = 229.162932
PHOSPHO = 79.966331
C13 = 1.0033548378
PEP = "TLTLSGMLAEAIR"

# (first scan, copies, TMT label, phospho sites (0-based), precursor 13C picks). A labelled 2 x Phospho
# (+389.096) would lose to the missed-cleavage placement SLPNVR + peptide (-277.286, the smaller |gap|).
SETS = [(1, 24, True, [], 0), (101, 24, True, [2], 0), (201, 6, False, [0, 2], 0), (301, 6, True, [2], 1)]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    rnd = random.Random(20261207)
    out = []
    for first, copies, label, sites, iso in SETS:
        for k in range(copies):
            scan = first + k
            m = [MONO[c] for c in PEP]
            if label:
                m[0] += TMT  # the N-terminal label rides on every b ion, like residue 1
            for s in sites:
                m[s] += PHOSPHO
            mass = sum(m) + WATER
            peaks = []
            for i in range(1, len(PEP)):
                b = sum(m[:i]) + PROTON
                y = sum(m[i:]) + WATER + PROTON
                for mz in (b, y):
                    peaks.append((mz + rnd.gauss(0.0, 0.001), rnd.uniform(1000.0, 10000.0)))
            for _ in range(20):
                peaks.append((rnd.uniform(150.0, mass), rnd.uniform(20.0, 400.0)))
            peaks.sort()
            out.append("BEGIN IONS")
            out.append("TITLE=scan=%d" % scan)
            out.append("PEPMASS=%.6f" % ((mass + iso * C13 + 2 * PROTON) / 2))
            out.append("CHARGE=2+")
            out.append("RTINSECONDS=%.1f" % (10.0 * scan))
            out.append("SCANS=%d" % scan)
            for mz, inten in peaks:
                out.append("%.5f %.1f" % (mz, inten))
            out.append("END IONS")
    with open(sys.argv[1], "w", newline="\n") as f:
        f.write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
