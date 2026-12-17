#!/usr/bin/env bash
# F5 follow-up: pep_start of -recon_out (-recon_loc_detail) when one peptide
# lies in several proteins at different start positions. One synthetic pT
# spectrum of ALLNSMVIGVTEGFTK (phosphate on T, index 10; Phospho not given,
# so it is a +79.966 gap) against a FASTA that holds the peptide
#   A  at the protein's N-terminus             pep_start 1
#   B  after ten residues                      pep_start 11
#   C  twice in one protein                    pep_start 8 and 34
#   D  as its I/L variant ALLNSMVLGVTEGFTK     pep_start 12 (peptide in D's spelling)
#   E  after "MWQ*HEPR": the '*' is no residue pep_start 8 (letters counted, not 9)
# Pinned, for every tag placement of the exact peptide (a phospho gap): one
# row per occurrence, the six (protein, pep_start) pairs above and nothing
# else; protein = the FASTA header up to its first space; the same
# localization on every occurrence (loc_score, loc_ties, loc_evidence), and
# loc_site - pep_start = 10 (the T) with loc_sites = loc_site. Every row of the
# file (missed-cleavage windows too): the protein, read as its letters, spells
# the peptide at pep_start (I = L). Thread-independent.
# Exits 77 (ctest SKIP) when the binary cannot start or python3 is missing.
set -u
export LC_ALL=C LANG=C
BIN="$1"
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
command -v python3 > /dev/null 2>&1 || { echo "SKIP: python3 not found" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-pep-start.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

python3 - "$TMP/phos.mgf" <<'PY'
import sys
M = {"G": 57.02146372, "A": 71.03711379, "S": 87.03202841, "V": 99.06841391, "T": 101.04767847,
     "L": 113.08406398, "I": 113.08406398, "N": 114.04292744, "E": 129.04259309, "M": 131.04048491,
     "F": 147.06841391, "K": 128.09496302}
W, P, PH = 18.0105646837, 1.00727646677, 79.966331
pep, site = "ALLNSMVIGVTEGFTK", 10
m = [M[c] for c in pep]
peaks = []
for i in range(1, len(pep)):
    peaks += [sum(m[:i]) + P + (PH if site < i else 0.0), sum(m[i:]) + W + P + (PH if site >= i else 0.0)]
mass = sum(m) + W + PH
with open(sys.argv[1], "w", newline="\n") as f:
    f.write("BEGIN IONS\nTITLE=scan=1\nPEPMASS=%.6f\nCHARGE=2+\nSCANS=1\n" % ((mass + 2 * P) / 2))
    for mz in sorted(peaks):
        f.write("%.5f 1000.0\n" % mz)
    f.write("END IONS\n")
PY
[ -s "$TMP/phos.mgf" ] || fail "cannot write the spectrum"
cat > "$TMP/multi.fasta" <<'EOF'
>sp|PSA1|A copy at the protein N-terminus
ALLNSMVIGVTEGFTKRWQDPHEYCNK
>sp|PSB1|B copy after ten residues
MDWQEHPYCRALLNSMVIGVTEGFTKHWPDEQR
>sp|PSC1|C two copies
MQWHEPRALLNSMVIGVTEGFTKDWYHQCPEGRALLNSMVIGVTEGFTKHK
>sp|PSD1|D the I/L variant
MPWQHEYDCGRALLNSMVLGVTEGFTKYR
>sp|PSE1|E a stop sign before the copy
MWQ*HEPRALLNSMVIGVTEGFTKWR
EOF

for t in 1 4; do
  "$BIN" -in "$TMP/phos.mgf" -recon_fasta "$TMP/multi.fasta" -extension 3 -threads $t -out "$TMP/t$t.tsv" \
    -recon_out "$TMP/r$t.tsv" -recon_localize -recon_loc_detail > "$TMP/log$t" 2>&1 \
    || { cat "$TMP/log$t" >&2; fail "FASTag at $t threads"; }
done
tr -d '\r' < "$TMP/r1.tsv" > "$TMP/r1.lf"; tr -d '\r' < "$TMP/r4.tsv" > "$TMP/r4.lf"
cmp -s "$TMP/r1.lf" "$TMP/r4.lf" || fail "-recon_out differs between 1 and 4 threads"

python3 - "$TMP/r1.lf" "$TMP/multi.fasta" <<'PY' || fail "pep_start on a multi-protein peptide"
import sys
from collections import defaultdict
recon, fasta = sys.argv[1:3]
H = ["spectrum", "tag", "protein", "peptide", "pos", "reversed", "nterm_match", "cterm_match", "delta_mass",
     "region", "delta_interp", "loc_site", "loc_score", "loc_ties", "loc_evidence", "loc_sites", "pep_start"]
prot, name = {}, None
for line in open(fasta):
    line = line.rstrip("\n")
    if line.startswith(">"):
        name = line[1:].split(" ")[0]; prot[name] = ""
    else:
        prot[name] += "".join(c for c in line if c.isalpha())  # the index keeps letters only
lines = open(recon).read().splitlines()
bad = []
if lines[0].split("\t") != H:
    sys.exit(f"header {lines[0]}")
rows = [dict(zip(H, l.split("\t"))) for l in lines[1:]]
fold = lambda s: s.replace("I", "L")
for n, r in enumerate(rows, 2):
    if r["protein"] not in prot:
        bad.append(f"row {n}: protein '{r['protein']}' is not a FASTA header's first word")
        continue
    st = int(r["pep_start"])
    if st < 1 or fold(prot[r["protein"]][st - 1:st - 1 + len(r["peptide"])]) != fold(r["peptide"]):
        bad.append(f"row {n}: {r['protein']} does not spell {r['peptide']} at {st}")
PEP = "ALLNSMVLGVTEGFTK"
want = {("sp|PSA1|A", 1, "ALLNSMVIGVTEGFTK"), ("sp|PSB1|B", 11, "ALLNSMVIGVTEGFTK"),
        ("sp|PSC1|C", 8, "ALLNSMVIGVTEGFTK"), ("sp|PSC1|C", 34, "ALLNSMVIGVTEGFTK"),
        ("sp|PSD1|D", 12, "ALLNSMVLGVTEGFTK"), ("sp|PSE1|E", 8, "ALLNSMVIGVTEGFTK")}
groups = defaultdict(list)
for r in rows:
    if fold(r["peptide"]) == PEP and abs(float(r["delta_mass"]) - 79.9663) < 0.001:
        groups[(r["spectrum"], r["tag"], r["reversed"], r["region"])].append(r)
if not groups:
    bad.append("no phospho placement of the peptide")
for key, g in sorted(groups.items()):
    got = sorted((r["protein"], int(r["pep_start"]), r["peptide"]) for r in g)
    if got != sorted(want):
        bad.append(f"tag {key[1]} (reversed {key[2]}): placements {got}")
    loc = {(r["loc_score"], r["loc_ties"], r["loc_evidence"]) for r in g}
    if len(loc) != 1:
        bad.append(f"tag {key[1]}: localization differs between occurrences {sorted(loc)}")
    for r in g:
        st = int(r["pep_start"])
        if r["loc_site"] == "" or r["loc_ties"] != "1" or r["loc_sites"] != r["loc_site"]:
            bad.append(f"tag {key[1]} {r['protein']}@{st}: no unique call ({r['loc_site']}, {r['loc_sites']})")
        elif r["loc_site"][0] != "T" or int(r["loc_site"][1:]) - st != 10:
            bad.append(f"tag {key[1]} {r['protein']}@{st}: loc_site {r['loc_site']} is not index 10")
for b in bad[:20]:
    print(b)
if bad:
    sys.exit(1)
print(f"{len(rows)} rows spell their peptide at pep_start; {len(groups)} phospho placements, each on all 6 occurrences")
PY
echo "recon_pep_start_cli_test: ok"
