"""Tests of truth_v6.py's v6-c label names (design_matches(), a sentence rule since review round 3) and its INVALID
state for missing metadata.

Usage: python3 -I test_truth_v6.py      (exit 0: all passed)

0. Sentences (sentence_spans()): line breaks, ';' and '.' end one; brackets stay with their sentence; abbreviations.
1. No label (NO_LABEL): every false match of the reviews, alone and inside SILAC text: round 1 (the first patterns),
   round 2 (R10 for RPMI medium, generic context words) and the round-2 recheck (R10 media, 'heavy' chains, plural
   sample names, residue lists, anti-K8, units); the round-3 negatives; sentence ends; and the known limits of the
   rule (a bare K8 or R10 without a partner, R10 (heavy) alone, one-residue lists, Lys6).
2. Label names (NAMED): the true names of rounds 1 and 2, the SILAC-RPMI media that round 2 lost (recheck), pairs,
   amino-acid words, concentrations and the strong forms (mass shifts on K/R).
3. The 34 development PXDs keep their named labels (dev/pride_meta), pinned.
4. truth_v6.py c_meta: a run that needs the metadata of a PXD without a JSON, or with a JSON that has none of title,
   project description and the protocols, is INVALID (tier no_meta, labels invalid) and listed in OUT.v6c.tsv; every
   v6-c exclusion is listed with its matched text. truth_v6.py sentences: one row per label form with its verdict and
   sentence, no FASTag result.
"""
import csv, json, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import truth_v6 as T

N = set()
K8R10, K4R6, ALL4 = {"Lys8", "Arg10"}, {"Lys4", "Arg6"}, {"Lys4", "Arg6", "Lys8", "Arg10"}

# 1. No label. (source, text); each must name nothing.
NO_LABEL = [
    # round 1: the first patterns' false matches (verifier of 2026-12-16), alone ...
    ("r1", "Cells were maintained in R10 medium (RPMI 1640 with 10% FBS)."),
    ("r1", "Antibodies against keratin K8 and K18 were used."),
    ("r1", "R6/2 transgenic mice and wild-type littermates were sacrificed at 12 weeks."),
    ("r1", "We mapped trimethylation of lysine 4 of histone H3."),
    ("r1", "Histone H3 lysine 4 methylation was quantified."),
    ("r1", "Samples were run in four replicates; replicate R10 was excluded."),
    ("r1", "Peptides were separated on a 10.008 mm column."),
    ("r1", "Cytokeratin K8/K18 filaments."),
    ("r1", "Patient R6 and patient K4 were excluded."),
    # ... and inside SILAC text
    ("r1", "SILAC-labelled cells were maintained in R10 medium (RPMI 1640 with 10% FBS)."),
    ("r1", "SILAC heavy cells were stained for keratin K8."),
    ("r1", "SILAC-labelled R6/2 transgenic mice were analysed."),
    ("r1", "In SILAC-labelled cells we mapped lysine 4 of histone H3."),
    ("r1", "SILAC heavy cells, replicate R10 was excluded."),
    ("r1", "SILAC labelled peptides were separated on a 10.008 mm column."),
    ("r1", "SILAC-labelled peptides: mTRAQ:13C(6)15N(2) was not used."),
    ("r1", "The R10 condition was compared to R0.5."),
    ("r1", "Fraction K8 was pooled."),
    ("r1", "Lys8 of the protein was mutated."),
    # round 2: R10 for RPMI medium in other phrasings, inside SILAC text ...
    ("r2", "SILAC labelled cells in R10 (RPMI with 10% FCS)"),
    ("r2", "PBMCs were kept in R10 (RPMI 1640 with 10% FCS) and labelled with TMT."),
    ("r2", "SILAC-labelled PBMCs were kept in R10 (RPMI 1640 with 10% FCS) overnight."),
    ("r2", "SILAC heavy cells; PBMCs were kept in R10 overnight."),
    ("r2", "SILAC-labelled T cells were cultured in complete medium (R10)."),
    ("r2", "SILAC-labelled cells; PBMCs were grown in RPMI 1640 supplemented with 10% FCS and 2 mM glutamine (R10)."),
    ("r2", "R10 (10% FCS in RPMI) was used for the SILAC-labelled cells."),
    ("r2", "SILAC-labelled cells were washed and resuspended in R10 complete."),
    # ... and generic words that are no SILAC context
    ("r2", "TMT-labelled K8 cells were lysed."),
    ("r2", "TMT-labelled peptides from R10 cultures were pooled."),
    ("r2", "The heavy chain of antibody R10 was sequenced."),
    ("r2", "Mass shifts of 10.008 Da were not assigned."),
    ("r2", "A 6 Da shift was seen for R6 peptides."),
    ("r2", "Isotope-labelled standard peptides were spiked into K4 lysate."),
    ("r2", "Virus R6 was used at a multiplicity of infection of 5."),
    ("r2", "TMTpro reagents carry 13C and 15N; channel K8 was empty."),
    ("r2", "Proteins of 10 kDa; the K8 mutant was labelled."),
    ("r2", "Digested with Lys-C and trypsin; 13C-labelled K8 standard."),
    ("r2", "0.146 g/l arginine was added to the R10 culture."),
    # round-2 recheck, finding 3: R10 medium close variants (SILAC text; the last one crosses a sentence end)
    ("rc2", "SILAC-labelled PBMCs were kept overnight in R10."),
    ("rc2", "SILAC-labelled cells were washed and resuspended in fresh R10."),
    ("rc2", "SILAC-labelled cells were incubated overnight in R10 (10% FCS)."),
    ("rc2", "SILAC-labelled T cells were stimulated with PMA/ionomycin in R10."),
    ("rc2", "SILAC-labelled cells; PBMCs in R10 supplemented with IL-2 (100 U/ml)."),
    ("rc2", "SILAC-labelled cells in 5 ml of R10."),
    ("rc2", "SILAC experiments. Medium: R10."),
    # finding 4: 'heavy' after the token (heavy chains), without and with SILAC text
    ("rc2", "The R10 heavy-chain sequence was determined."),
    ("rc2", "Antibody R10 heavy and light chains were sequenced."),
    ("rc2", "Fab R6, heavy and light chain, was crystallised."),
    ("rc2", "SILAC-labelled cells: the R10 heavy-chain and K8 light-chain sequences were determined."),
    ("rc2", "SILAC heavy cells; antibody R10 heavy and light chains and K8 were sequenced."),
    # finding 5: pairs of sample names, plural, without and with SILAC text
    ("rc2", "Samples K8 and R10 were pooled."),
    ("rc2", "Replicates R10 and K8 failed QC."),
    ("rc2", "Patients R6 and K4 were excluded."),
    ("rc2", "Clones K4 and R6 were picked."),
    ("rc2", "Donors R10 and K8 were excluded."),
    ("rc2", "SILAC-labelled samples K8 and R10 were pooled."),
    ("rc2", "In the SILAC experiment, replicates R10 and K8 failed QC."),
    ("rc2", "SILAC: patients R6 and K4 were excluded."),
    ("rc2", "SILAC-labelled clones K4 and R6 were picked."),
    ("rc2", "SILAC donors R10 and K8 were excluded."),
    # finding 6: residue lists, anti-, units
    ("rc2", "SILAC-based quantification of histone H4 acetylation at K5, K8, K12 and K16."),
    ("rc2", "SILAC-labelled cells were stained with anti-K8 antibody."),
    ("rc2", "SILAC-labelled cells were starved of arginine 6 h before lysis."),
    # round 3: the negatives of the sentence rule
    ("r3", "SILAC-labelled cells; histone H3 K4 and R6 were mapped."),
    ("r3", "In SILAC cells, methylation at Lys4 and Arg6 was mapped."),
    ("r3", "SILAC: lysine 4 of histone H3 was mapped."),
    ("r3", "SILAC heavy cells were stained with antibodies K8 and R10."),
    ("r3", "SILAC heavy cells were stained for keratin K8 and R10."),
    ("r3", "SILAC-labelled cells with K8 and R10 min later lysed."),
    ("r3", "Dimethyl:2H(4) and Dimethyl:2H(6)13C(2) labels."),
    ("r3", "Buffer contained Na+ and K+ 8 mM."),
    ("r3", "Virus R6 and K4 were used at a multiplicity of infection of 5."),
    ("r3", "SILAC-labelled HEK293 and K562 cells."),
    ("r3", "Cells were grown in arginine-free RPMI with R10."),
    ("r3", "SILAC: cells in R10, arginine-free medium."),
    # round 3: the context must be in the same sentence (also for pairs)
    ("r3", "SILAC labelling was used. Then K8 and R10 were pooled."),
    ("r3", "SILAC experiments were done; K8 and R10 were pooled."),
    ("r3", "SILAC labelling\nK8 and R10 were pooled."),
    ("r3", "Cells were kept at 37 °C. Then K8 and R10 were pooled; SILAC was not used."),
    # known limits (by design): a bare K8/R10 without a partner or amino-acid word, also in SILAC text; R10 (heavy)
    # alone; one-residue bare lists; Lys6 is no label of the four
    ("limit", "Stable isotope labeling by amino acids in cell culture with K8 was used."),  # round 2: named Lys8
    ("limit", "SILAC RPMI medium with R10 (heavy)."),
    ("limit", "SILAC-labelled K4 and K8 cells."),
    ("limit", "13C6-lysine was used for pulse labelling."),
    ("limit", "SILAC with light (K+0) and heavy (K+6.020129) labels."),
]

# 2. Label names: (source, text, labels).
NAMED = [
    # rounds 1 and 2: from the development PXDs and common notations
    ("r1", "“silac-2plex (r10, k8)” method was selected", K8R10),
    ("r1", "the arginine r10 and lysine k8 labels including the re-quantify option", K8R10),
    ("r1", "medium (lys4/arg6) and heavy (lys8/arg10) amino acids", ALL4),
    ("r1", "channel 2 (arg6, lys4) and channel 3 (arg10, lys8) were defined", ALL4),
    ("r1", "isotopic labels: 13C(6)15N(2) and 13C(6) 15N(4)", K8R10),
    ("r1", "'medium' (Arg 13C6, Lys 4,4,5,5-D4) or 'heavy' (Arg 13C6 15N4, Lys 13C6 15N2) SILAC media", ALL4),
    ("r1", "150 mg of ¹³C₆-¹⁵N₂ L-lysine-2HCl and 85 mg of ¹³C₆-¹⁵N₄ L-arginine-HCl", K8R10),
    ("r1", "differential modifications of 8.0142 daltons for lysine, and 10.00827 daltons for heavy arginine", K8R10),
    ("r1", "lysine (+8.0141) and arginine (+10.0082) as variable modification", K8R10),
    ("r1", "SILAC intermediate (K4, R6) medium for 2 hrs", K4R6),
    ("r1", "treated in Heavy (K8, R10) medium for 2hrs", K8R10),
    ("r1", "arg10 and lys8 were defined as heavy labels", K8R10),
    ("r1", "multiplicity set to 2 (lys0/arg0 and lys8/arg10)", K8R10),
    ("r1", "silac labels (lys4/arg6, lys8/arg10) were specified as variable modifications", ALL4),
    ("r1", "SILAC labelling of arginine (13C6,14N4-Arg)", {"Arg6"}),
    ("r1", "silac 13C(6) (R) and silac 2H(4) (K)", K4R6),
    ("r1", "L-lysine-U13C6, U15N2 and L-arginine-U13C6, U15N4", K8R10),
    ("r1", "silac,h,kr,8.014199:10.008269", K8R10),
    ("r1", "Cells were grown in SILAC RPMI with heavy arginine (Arg10) and lysine (Lys8).", K8R10),
    ("r1", "heavy lysine-d4 medium", {"Lys4"}),
    ("r1", "medium lysine (K4) and medium arginine (R6)", K4R6),
    ("r1", "a mass shift of +10.008 Da on arginine", {"Arg10"}),
    ("r2", "SILAC: R10 and K8 as heavy labels", K8R10),
    ("r2", "Cells were labelled with heavy lysine (K8) and heavy arginine (R10).", K8R10),
    ("r2", "Cells were grown in SILAC RPMI with 10% dialyzed FBS and heavy arginine (R10) and lysine (K8).", K8R10),
    ("r2", "heavy (R10, K8) RPMI medium", K8R10),
    ("r2", "lysine 8 (heavy) and arginine 10 (heavy)", K8R10),
    ("r2", "arginine (+10.008 Da)", {"Arg10"}),
    ("r2", "arginine 6 [13C6] was added", {"Arg6"}),
    # round-2 recheck, findings 1 and 2: SILAC-RPMI media that round 2 lost (round 1 named them)
    ("rc2", "Cells were cultured in SILAC RPMI 1640 supplemented with 10% dialyzed FBS, K8 and R10.", K8R10),
    ("rc2", "Heavy cells were labelled with R10 and K8 in SILAC RPMI.", K8R10),
    ("rc2", "Cells were SILAC-labelled in RPMI 1640 containing either K0 and R0 (light) or K8 and R10 (heavy).", K8R10),
    ("rc2", "RPMI 1640 SILAC medium was supplemented with R10 and K8 (Silantes).", K8R10),
    ("rc2", "SILAC RPMI 1640 (Thermo) supplemented with 10% dialyzed FBS, 100 mg/l K8 and 100 mg/l R10.", K8R10),
    ("rc2", "Heavy SILAC medium: RPMI without lysine and arginine, supplemented with K8 and R10.", K8R10),
    ("rc2", "SILAC RPMI medium with K8 (heavy) and R10 (heavy).", K8R10),
    ("rc2", "SILAC RPMI 1640 with 84 mg/l R10.", {"Arg10"}),
    # round 3: pairs, amino-acid words, the strong forms
    ("r3", "K0R0 / K8R10 SILAC", K8R10),
    ("r3", "SILAC heavy R10/K8", K8R10),
    ("r3", "SILAC-labelled samples (K8, R10) were mixed 1:1.", K8R10),
    ("r3", "SILAC heavy (K4, R6) cells: H3K4 and H3 K4 methylation was mapped.", K4R6),
    ("r3", "SILAC medium with K8 and R10 was used for 6 h.", K8R10),
    ("r3", "SILAC-labelled K562 cells were grown with K8 and R10.", K8R10),
    ("r3", "The SILAC heavy amino acid Lys8 was added.", {"Lys8"}),
    ("r3", "SILAC with Lys4 and Lys8.", {"Lys4", "Lys8"}),
    ("r3", "Cells were grown with heavy lysine (+8) and arginine (+10).", K8R10),
    ("r3", "Labels K+8 and R+10 were set.", K8R10),
    ("r3", "Heavy SILAC RPMI with +10 Da Arg and +8 Da Lys.", K8R10),
    # round 3: a bracket stays with its sentence; abbreviations do not end one
    ("r3", "SILAC media (light: K0/R0; heavy: K8/R10) were used.", K8R10),
    ("r3", "SILAC-labelled cells (approx. 10 million) were grown with K8 and R10.", K8R10),
    ("r3", "SILAC labelling, i.e. growth in medium with K8 and R10.", K8R10),
    ("r3", "Cells were kept at 37 °C. Samples were SILAC-labelled (K8 and R10).", K8R10),
]

# 0. Sentences.
SENTENCES = [
    ("SILAC experiments. Medium: R10.", ["SILAC experiments.", "Medium: R10."]),
    ("A; bb. C", ["A;", "bb.", "C"]),
    ("A b. C", ["A b. C"]),  # a single letter before '.' (E. coli, initials) ends no sentence
    ("Media (light: K0; heavy: K8. R10) were used. Next", ["Media (light: K0; heavy: K8. R10) were used.", "Next"]),
    ("Use e.g. HeLa, cat. no. 5, E. coli and approx. 10 cells. Then x", ["Use e.g. HeLa, cat. no. 5, E. coli and approx. "
                                                                        "10 cells.", "Then x"]),
    ("Kept at 37 °C. Then x", ["Kept at 37 °C.", "Then x"]),
    ("one\ntwo\r\nthree", ["one", "two", "three"]),
    ("Unclosed (bracket. Next", ["Unclosed (bracket.", "Next"]),
]

DEV = {  # 3. The development PXDs (dev/pride_meta, frozen with the draft): their named labels, pinned
    "PXD029481": "Arg10+Lys8", "PXD033811": "Arg10+Lys8", "PXD037501": "", "PXD057266": "", "PXD065857": "Arg10+Lys8",
    "PXD066402": "Arg10+Arg6+Lys4+Lys8", "PXD066753": "Arg6", "PXD066763": "Arg10+Arg6+Lys4+Lys8", "PXD067012": "",
    "PXD067091": "", "PXD067415": "Arg10+Arg6+Lys4+Lys8", "PXD068486": "Arg10+Lys8", "PXD068487": "Arg10+Lys8",
    "PXD070694": "", "PXD070854": "Arg10+Arg6+Lys4+Lys8", "PXD071779": "Arg10+Arg6+Lys8",
    "PXD073468": "Arg10+Arg6+Lys4+Lys8", "PXD073555": "Arg10+Lys8", "PXD073558": "Arg10+Lys8", "PXD074631": "Arg10+Lys8",
    "PXD074990": "Arg10+Lys8", "PXD075274": "Arg10+Lys8", "PXD076071": "", "PXD077889": "", "PXD077924": "",
    "PXD078938": "Arg10+Arg6+Lys4+Lys8", "PXD079310": "", "PXD079319": "", "PXD079777": "Arg10+Arg6+Lys4+Lys8",
    "PXD079779": "", "PXD082146": "Arg10+Lys8", "PXD082712": "Arg10+Lys8", "PXD086824": "Arg10+Lys8",
    # 1 change against the first patterns: "lysine (+8.0141)" names Lys8 (8.014199 Da truncated); rounds 2 and 3: none
    "PXD087571": "Arg10+Lys8",
}


def named(text):
    return set(T.design_matches(text.lower()))


def main():
    failures = 0

    def check(ok, what):
        nonlocal failures
        if not ok:
            failures += 1
            print("FAIL:", what)

    for text, want in SENTENCES:
        got = [text[a:b] for a, b in T.sentence_spans(text.lower())]
        check(got == want, f"sentences of {text!r}: want {want}, got {got}")
    for src, t in NO_LABEL:
        check(named(t) == N, f"[{src}] no label in {t!r}: got {named(t)}")
    for src, t, want in NAMED:
        check(named(t) == want, f"[{src}] {t!r}: want {want}, got {named(t)}")
    # fields are apart: a PTM name or the next field never lends context
    two = "silac heavy medium k8 and r10 were pooled"
    check(set(T.design_matches(two)) == K8R10 and set(T.design_matches(two, [(0, 18), (19, 41)])) == N,
          "context does not cross a field")

    meta = os.path.join(HERE, "pride_meta")
    check(sorted(DEV) == sorted(f[:-5] for f in os.listdir(meta) if f.endswith(".json")), "34 development PXDs")
    for p, want in DEV.items():
        got = "+".join(sorted(T.design_labels(os.path.join(meta, p + ".json")) or {}))
        check(got == want, f"{p}: want {want or '-'}, got {got or '-'}")
    check(T.design_labels(os.path.join(meta, "PXD000000.json")) is None, "missing metadata: None")
    # a JSON that parses but holds none of title, project description and the protocols is no metadata either
    # (a PRIDE error reply, an empty object, empty strings, not an object), even when it lists a label PTM
    BAD = {
        "PXD999991": {"status": 404, "error": "Not Found", "identifiedPTMStrings": [{"name": "Label:13C(6)15N(2)"}]},
        "PXD999992": {},
        "PXD999993": {"title": " ", "projectDescription": "", "sampleProcessingProtocol": None},
        "PXD999994": [{"title": "SILAC heavy (Lys8, Arg10)"}],
    }
    _badmeta = tempfile.TemporaryDirectory()  # removed at exit
    badmeta = _badmeta.name
    for p, d in BAD.items():
        with open(os.path.join(badmeta, p + ".json"), "w") as f: json.dump(d, f)
        check(T.design_labels(os.path.join(badmeta, p + ".json")) is None, f"{p}: a JSON without text fields is no metadata")
    with open(os.path.join(badmeta, "PXD999995.json"), "w") as f: json.dump({"dataProcessingProtocol": "SILAC Lys8 and Arg10"}, f)
    check(set(T.design_labels(os.path.join(badmeta, "PXD999995.json")) or {}) == K8R10, "one text field is enough")
    with open(os.path.join(badmeta, "PXD999996.json"), "w") as f:
        json.dump({"title": "SILAC heavy cells", "identifiedPTMStrings": [{"name": "Label:13C(6)15N(2)"},
                                                                          {"name": "K8"}, {"name": "Dimethyl:2H(4)"}]}, f)
    check(set(T.design_labels(os.path.join(badmeta, "PXD999996.json")) or {}) == {"Lys8"},
          "PTM names: each its own sentence (Label:13C(6)15N(2) names Lys8; K8 alone and Dimethyl:2H(4) nothing)")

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
        # a JSON without text fields is INVALID like a missing one; one text field is enough
        rows2 = [["PXD999991", "e.raw", "orbitrap", "T1", "x", "search (labels seen: Lys8)", "absent", "absent", "present", "absent"],
                 ["PXD999992", "f.raw", "orbitrap", "T1", "x", "search (labels seen: Lys8)", "absent", "absent", "present", "absent"],
                 ["PXD999995", "g.raw", "orbitrap", "T1", "x", "search (labels seen: Lys8)", "absent", "absent", "present", "absent"]]
        inp2, out2 = os.path.join(d, "in2.tsv"), os.path.join(d, "out2.tsv")
        with open(inp2, "w") as f:
            f.write("\t".join(hdr) + "\n" + "".join("\t".join(r) + "\n" for r in rows2))
        p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "truth_v6.py"), inp2, badmeta, "c_meta", out2],
                           capture_output=True, text=True)
        check(p.returncode == 0 and "2 runs INVALID" in p.stderr, "two runs with an empty PRIDE JSON are INVALID: " + p.stderr)
        res = {r["file"]: r for r in csv.DictReader(open(out2), delimiter="\t")}
        for f_ in ("e.raw", "f.raw"):
            check(res[f_]["tier"] == "no_meta" and all(res[f_][f"truth_{L}"] == "invalid" for L in LAB) and res[f_]["design"] == "invalid",
                  f"{f_}: a JSON without text fields: the run is INVALID")
        check(res["g.raw"]["tier"] == "T1" and res["g.raw"]["truth_Arg10"] == "unseen", "g.raw: Arg10 named in the protocol: unseen")
        x = list(csv.DictReader(open(out2 + ".v6c.tsv"), delimiter="\t"))
        check([(r["file"], r["label"], r["rule"]) for r in x] ==
              [("e.raw", "*", "invalid_no_metadata"), ("f.raw", "*", "invalid_no_metadata"), ("g.raw", "Arg10", "v6-c")],
              f"v6c.tsv lists the two INVALID runs: {[(r['file'], r['label'], r['rule']) for r in x]}")
        # sentences mode: every PXD of the table, one row per label form with its verdict and sentence; no FASTag result
        out3 = os.path.join(d, "sent.tsv")
        p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "truth_v6.py"), inp, meta, "sentences", out3],
                           capture_output=True, text=True)
        check(p.returncode == 0 and not os.path.exists(out3 + ".log"), "truth_v6.py sentences runs, no log: " + p.stderr)
        s = list(csv.DictReader(open(out3), delimiter="\t"))
        check(list(s[0]) == ["pxd", "field", "label", "kind", "matched", "verdict", "context", "sentence"], "sentences: columns")
        check(list(dict.fromkeys(r["pxd"] for r in s)) == ["PXD066402", "PXD999999", "PXD077889"], "sentences: every PXD, in order")
        n66 = {(r["label"], r["verdict"]) for r in s if r["pxd"] == "PXD066402"}
        check({("Lys8", "named"), ("Arg10", "named"), ("Lys4", "named"), ("Arg6", "named")} <= n66, f"sentences: PXD066402 {n66}")
        check(any(r["pxd"] == "PXD066402" and "(Arg 13C6 15N4, Lys 13C6 15N2) SILAC media" in r["sentence"] for r in s),
              "sentences: the sentence as written")
        check([r["verdict"] for r in s if r["pxd"] != "PXD066402"] == ["no usable metadata", "no label form"],
              "sentences: no metadata / no label form")

    print("all checks passed" if not failures else f"{failures} checks failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
