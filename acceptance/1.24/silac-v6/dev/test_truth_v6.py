"""Tests of truth_v6.py's v6-c label names (design_matches) and its INVALID state for missing metadata.

Usage: python3 -I test_truth_v6.py      (exit 0: all passed)

1. The review's false matches (2026-12-16): ordinary text that the first v6-c patterns read as a label, alone and
   inside SILAC text.
2. True label names, from the PRIDE metadata of the development PXDs and in common notations.
3. The 34 development PXDs keep their named labels (dev/pride_meta), pinned.
4. truth_v6.py c_meta: a run that needs the metadata of a PXD without a JSON is INVALID (tier no_meta, labels invalid)
   and listed in OUT.v6c.tsv; every v6-c exclusion is listed with its matched text.
"""
import csv, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import truth_v6 as T

failures = 0


def check(ok, what):
    global failures
    if not ok:
        failures += 1
        print("FAIL:", what)


def named(text):
    return set(T.design_matches(text.lower()))


# 1. False matches: no label.
FALSE = [
    "Cells were maintained in R10 medium (RPMI 1640 with 10% FBS).",
    "Antibodies against keratin K8 and K18 were used.",
    "R6/2 transgenic mice and wild-type littermates were sacrificed at 12 weeks.",
    "We mapped trimethylation of lysine 4 of histone H3.",
    "Histone H3 lysine 4 methylation was quantified.",
    "Samples were run in four replicates; replicate R10 was excluded.",
    "Peptides were separated on a 10.008 mm column.",
    "Cytokeratin K8/K18 filaments.",
    "Patient R6 and patient K4 were excluded.",
]
for t in FALSE:
    check(named(t) == set(), f"no label in {t!r}: got {named(t)}")
# ... also inside SILAC text, where a context word is near
IN_SILAC = [
    ("SILAC-labelled cells were maintained in R10 medium (RPMI 1640 with 10% FBS).", set()),
    ("SILAC heavy cells were stained for keratin K8.", set()),
    ("SILAC-labelled R6/2 transgenic mice were analysed.", set()),
    ("In SILAC-labelled cells we mapped lysine 4 of histone H3.", set()),
    ("SILAC heavy cells, replicate R10 was excluded.", set()),
    ("SILAC labelled peptides were separated on a 10.008 mm column.", set()),
    ("SILAC-labelled peptides: mTRAQ:13C(6)15N(2) was not used.", set()),
]
for t, want in IN_SILAC:
    check(named(t) == want, f"{t!r}: want {want}, got {named(t)}")
# a weak token without SILAC context names nothing
for t in ("The R10 condition was compared to R0.5.", "Fraction K8 was pooled.", "Lys8 of the protein was mutated."):
    check(named(t) == set(), f"no context, no label: {t!r}: got {named(t)}")

# 2. True names.
TRUE = [
    ("“silac-2plex (r10, k8)” method was selected", {"Lys8", "Arg10"}),
    ("the arginine r10 and lysine k8 labels including the re-quantify option", {"Lys8", "Arg10"}),
    ("medium (lys4/arg6) and heavy (lys8/arg10) amino acids", {"Lys4", "Arg6", "Lys8", "Arg10"}),
    ("channel 2 (arg6, lys4) and channel 3 (arg10, lys8) were defined", {"Lys4", "Arg6", "Lys8", "Arg10"}),
    ("isotopic labels: 13C(6)15N(2) and 13C(6) 15N(4)", {"Lys8", "Arg10"}),
    ("'medium' (Arg 13C6, Lys 4,4,5,5-D4) or 'heavy' (Arg 13C6 15N4, Lys 13C6 15N2) SILAC media",
     {"Lys4", "Arg6", "Lys8", "Arg10"}),
    ("150 mg of ¹³C₆-¹⁵N₂ L-lysine-2HCl and 85 mg of ¹³C₆-¹⁵N₄ L-arginine-HCl", {"Lys8", "Arg10"}),
    ("differential modifications of 8.0142 daltons for lysine, and 10.00827 daltons for heavy arginine", {"Lys8", "Arg10"}),
    ("lysine (+8.0141) and arginine (+10.0082) as variable modification", {"Lys8", "Arg10"}),
    ("SILAC intermediate (K4, R6) medium for 2 hrs", {"Lys4", "Arg6"}),
    ("treated in Heavy (K8, R10) medium for 2hrs", {"Lys8", "Arg10"}),
    ("arg10 and lys8 were defined as heavy labels", {"Lys8", "Arg10"}),
    ("multiplicity set to 2 (lys0/arg0 and lys8/arg10)", {"Lys8", "Arg10"}),
    ("silac labels (lys4/arg6, lys8/arg10) were specified as variable modifications", {"Lys4", "Arg6", "Lys8", "Arg10"}),
    ("SILAC labelling of arginine (13C6,14N4-Arg)", {"Arg6"}),
    ("silac 13C(6) (R) and silac 2H(4) (K)", {"Arg6", "Lys4"}),
    ("L-lysine-U13C6, U15N2 and L-arginine-U13C6, U15N4", {"Lys8", "Arg10"}),
    ("silac,h,kr,8.014199:10.008269", {"Lys8", "Arg10"}),
    ("Cells were grown in SILAC RPMI with heavy arginine (Arg10) and lysine (Lys8).", {"Lys8", "Arg10"}),
    ("heavy lysine-d4 medium", {"Lys4"}),
    ("medium lysine (K4) and medium arginine (R6)", {"Lys4", "Arg6"}),
    ("a mass shift of +10.008 Da on arginine", {"Arg10"}),
]
for t, want in TRUE:
    check(named(t) == want, f"{t!r}: want {want}, got {named(t)}")

# 3. The development PXDs (dev/pride_meta, frozen with the draft): their named labels, pinned.
DEV = {
    "PXD029481": "Arg10+Lys8", "PXD033811": "Arg10+Lys8", "PXD037501": "", "PXD057266": "", "PXD065857": "Arg10+Lys8",
    "PXD066402": "Arg10+Arg6+Lys4+Lys8", "PXD066753": "Arg6", "PXD066763": "Arg10+Arg6+Lys4+Lys8", "PXD067012": "",
    "PXD067091": "", "PXD067415": "Arg10+Arg6+Lys4+Lys8", "PXD068486": "Arg10+Lys8", "PXD068487": "Arg10+Lys8",
    "PXD070694": "", "PXD070854": "Arg10+Arg6+Lys4+Lys8", "PXD071779": "Arg10+Arg6+Lys8",
    "PXD073468": "Arg10+Arg6+Lys4+Lys8", "PXD073555": "Arg10+Lys8", "PXD073558": "Arg10+Lys8", "PXD074631": "Arg10+Lys8",
    "PXD074990": "Arg10+Lys8", "PXD075274": "Arg10+Lys8", "PXD076071": "", "PXD077889": "", "PXD077924": "",
    "PXD078938": "Arg10+Arg6+Lys4+Lys8", "PXD079310": "", "PXD079319": "", "PXD079777": "Arg10+Arg6+Lys4+Lys8",
    "PXD079779": "", "PXD082146": "Arg10+Lys8", "PXD082712": "Arg10+Lys8", "PXD086824": "Arg10+Lys8",
    # 1 change against the first patterns: "lysine (+8.0141)" names Lys8 (8.014199 Da truncated)
    "PXD087571": "Arg10+Lys8",
}
meta = os.path.join(HERE, "pride_meta")
check(sorted(DEV) == sorted(f[:-5] for f in os.listdir(meta) if f.endswith(".json")), "34 development PXDs")
for p, want in DEV.items():
    got = "+".join(sorted(T.design_labels(os.path.join(meta, p + ".json")) or {}))
    check(got == want, f"{p}: want {want or '-'}, got {got or '-'}")
check(T.design_labels(os.path.join(meta, "PXD000000.json")) is None, "missing metadata: None")

# 4. truth_v6.py c_meta on a small table: one run of a named PXD, one of a PXD without metadata, one T2 run.
LAB = T.LABELS
hdr = ["pxd", "file", "instrument_class", "tier", "design", "source"] + [f"truth_{L}" for L in LAB]
rows = [
    ["PXD066402", "a.raw", "orbitrap", "T1", "x", "search (labels seen: Lys4+Arg6)", "present", "present", "absent", "absent"],
    ["PXD999999", "b.raw", "orbitrap", "T1", "x", "search (labels seen: Lys8)", "absent", "absent", "present", "absent"],
    ["PXD999999", "c.raw", "orbitrap", "T1", "x", "search (labels seen: Lys4+Arg6+Lys8+Arg10)", "absent", "absent", "present", "absent"],
    ["PXD077889", "d.raw", "orbitrap", "T2", "light-only", "label-free", "absent", "absent", "absent", "absent"],
]
with tempfile.TemporaryDirectory() as d:
    inp, out = os.path.join(d, "in.tsv"), os.path.join(d, "out.tsv")
    with open(inp, "w") as f:
        f.write("\t".join(hdr) + "\n" + "".join("\t".join(r) + "\n" for r in rows))
    p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "truth_v6.py"), inp, meta, "c_meta", out],
                       capture_output=True, text=True)
    check(p.returncode == 0, "truth_v6.py c_meta runs: " + p.stderr)
    check("1 runs INVALID" in p.stderr, "the INVALID run is reported on stderr")
    res = {r["file"]: r for r in csv.DictReader(open(out), delimiter="\t")}
    a, b, c, dd = res["a.raw"], res["b.raw"], res["c.raw"], res["d.raw"]
    check(a["truth_Lys8"] == "unseen" and a["truth_Arg10"] == "unseen" and a["design"] == "unresolved",
          "PXD066402: Lys8 and Arg10, named and search-blind, are unseen")
    check(b["tier"] == "no_meta" and all(b[f"truth_{L}"] == "invalid" for L in LAB) and b["design"] == "invalid",
          "no metadata, needed: the run is INVALID")
    check(c["tier"] == "T1" and c["truth_Lys8"] == "present", "no metadata, not needed (the search saw every label): scored")
    check(dd["design"] == "light-only", "T2 unchanged")
    x = list(csv.DictReader(open(out + ".v6c.tsv"), delimiter="\t"))
    check([(r["file"], r["label"], r["rule"]) for r in x] ==
          [("a.raw", "Lys8", "v6-c"), ("a.raw", "Arg10", "v6-c"), ("b.raw", "*", "invalid_no_metadata")],
          f"v6c.tsv lists every exclusion and the invalid run: {[(r['file'], r['label'], r['rule']) for r in x]}")
    check(x[0]["matched"] != "-" and x[0]["snippet"] != "-" and x[0]["kind"] in ("strong", "weak"), "v6c.tsv: matched text")

print("all checks passed" if not failures else f"{failures} checks failed")
sys.exit(1 if failures else 0)
