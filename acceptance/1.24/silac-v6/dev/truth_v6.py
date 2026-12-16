"""silac-next (v6 development): truth variants on a frozen per-run truth table (v3, v4 or v5 format).

Usage: python3 -I truth_v6.py IN_TSV META_DIR MODE OUT_TSV [PATCH]
MODE:
  asis     the table unchanged (v5 rule for the v5 set)
  v5       older tables brought to the v5 rule where the table can tell: (v5-b) a T1 run whose search names no
           label ('labels seen: none') -> tier no_label_search, every label ambiguous; PATCH (optional) 'pxd' rows: every
           label of those PXDs ambiguous (v5-a TMT+label cases that need the search files to resolve)
  c_meta   v5, then (v6-c) in a T1 run, a label the run's search could not see is 'unseen' (ambiguous, not scored)
           when the project's PRIDE metadata names it (design_matches()); else absent as before.
           A run that needs the metadata (a search-blind label that is truth-absent) while META_DIR has no usable
           <pxd>.json (missing, unreadable, or without title, description and protocols) is INVALID: tier no_meta,
           every label 'invalid' (not scored), design 'invalid'; counted on stderr.
  c_strict v5, then every label a T1 run's search could not see is 'unseen'
The design column is recomputed: light-only (every label absent), labelled designs as before, else unresolved.

Writes OUT_TSV, OUT_TSV.log (every change) and, in c_meta, OUT_TSV.v6c.tsv: one row per v6-c exclusion (run, label,
what the search saw, the matched text, its kind and context, a snippet) and per INVALID run. A preregistration freezes
that table with the truth record, before any held-out FASTag run.

Label names in the metadata (design_matches()): a 'strong' form names an isotope label by itself (13C6 15N2 lysine,
Lys-d4, 4,4,5,5-d4, 2H(4), 8.0142, 10.0083, K8R10, ...); a 'weak' form (Lys8, K8, R10, arginine 6, 10.008, ...) counts
only with SILAC-specific context near it (ctx_of()): within CTX_WINDOW characters "SILAC" (or "stable isotope labelling
by amino acids in cell culture"), 13C/15N next to lysine/arginine, heavy/medium lysine or arginine ("heavy (K8, R10)",
"medium lysine"), or lysine/arginine next to a mass ("+10.008 Da on arginine"); or a label token of the other residue
within PAIR_WINDOW characters (lys4/arg6, "arg10 and lys8", K0/R0). Generic words alone (heavy, labelled - TMT-labelled
too -, isotope, multiplicity, Da) are not context (review round 2, 2026-12-16). Known other uses next to the token
exclude it, strong or weak: keratin K8, the R6/2 mouse line, H3 lysine 4, replicate/sample names such as
"replicate R10", a unit after the number (10.008 mm), mTRAQ's 13C(6)15N(2), and a bare R10 that names RPMI medium
(r10_medium(): "R10 (RPMI ...)", "R10 medium", "kept in R10", "complete medium (R10)", RPMI shortly before), unless a
lysine/K token or an arginine word is right next to it ("heavy arginine (R10)", "(R10, K8)").

PRIDE metadata that is missing, unreadable, not a JSON object, or a JSON without any of title, projectDescription,
sampleProcessingProtocol and dataProcessingProtocol is no metadata: design_labels() returns None (INVALID in c_meta).
"""
import csv, json, os, re, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
CTX_WINDOW = 60   # characters either side of a weak token in which a context word must lie
PAIR_WINDOW = 15  # characters between a weak token and a label token of the other residue

# Strong forms: an isotope label by itself.
STRONG = {
    "Lys4": [r"4,4,5,5[\s\-–]*d4", r"\blys(?:ine)?[\s-]*\(?d4\)?(?![\d.])", r"\bd4[\s-]*(?:l-)?lys", r"2h\(4\)",
             r"\bk4\s*[,/]?\s*r6\b"],
    "Arg6": [r"13c\(?6\)?\)?\s*\(r\)",
             r"\barg(?:inine)?\s*[\[(]?\s*13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*1[45]n)",
             r"13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*15n)[\s,/\-]*(?:14n\s*\(?4\)?)?[\s,/\-]*(?:l-)?arg",
             r"\bk4\s*[,/]?\s*r6\b"],
    "Lys8": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?2\)?", r"¹³c₆[\s\-–]*¹⁵n₂", r"(?<![\d.])8\.014[12]",
             r"\bk8\s*[,/]?\s*r10\b", r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?lys", r"lys\w*[\s\-]*u?13c6?[\s,\-]*u?15n2"],
    "Arg10": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?4\)?", r"¹³c₆[\s\-–]*¹⁵n₄", r"(?<![\d.])10\.008[23]",
              r"\bk8\s*[,/]?\s*r10\b", r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?arg", r"arg\w*[\s\-]*u?13c6?[\s,\-]*u?15n4"],
}
# Weak forms: need SILAC context (ctx_of()).
WEAK = {
    "Lys4": [r"\blys(?:ine)?[\s-]?(?:\(?d\)?)?4\b", r"\bk\+?4\b"],
    "Arg6": [r"\barg(?:inine)?[\s-]?6\b", r"\br\+?6\b"],
    "Lys8": [r"\blys(?:ine)?[\s-]?8\b", r"\bk\+?8\b"],
    "Arg10": [r"\barg(?:inine)?[\s-]?10\b", r"\br\+?10\b", r"(?<![\d.])10\.008(?!\d)"],
}
# SILAC-specific context near a weak token (ctx_of()). LR: a lysine/arginine word (not Lys-C, Arg-C, lysate, lysis);
# KR: a K/R label token; ISO: 13C or 15N; MASS: a mass shift (3+ decimals, a signed decimal, or a number in Da), not a
# concentration or a length.
LR = r"(?:\b(?:l-)?(?:lysines?|arginines?|lys|arg)(?![a-z]|-[cn]\b))"
KR = r"(?:\b[kr]\+?\d{1,2}\b)"
ISO = r"(?:(?<!\d)13c|(?<!\d)15n|¹³c|¹⁵n)"
MASS = (r"(?:(?<![\d.])\+?\d{1,2}\.\d{3,}(?!\d)|\+\d{1,2}\.\d{2,}(?!\d)|(?<![\d.])\+?\d{1,2}(?:\.\d+)?\s*(?:da|daltons?)\b)"
        r"(?!\s*(?:mm|µm|μm|um|cm|nm|ml|µl|μl|ul|mg|µg|μg|ng|g\b|g/|l\b|min|°|%|ppm|mol|m\b))")
GAP = r"(?:[^.;]|\.\d)"  # within a sentence
CTX = re.compile("|".join([
    r"silac|stable[\s-]+isotope[\s-]+label\w*\s+(?:by|with|of|using)\s+amino\s+acids|amino\s+acids\s+in\s+cell\s+culture",
    ISO + GAP + "{0,25}?" + LR, LR + GAP + "{0,25}?" + ISO,                       # 13C/15N with lysine/arginine
    r"\b(?:heavy|intermediate)\b[\s\-–(\[:]*(?:(?:isotopes?|isotopic|stable|labell?ed|labeled|silac|amino\s+acids?)"
    r"[\s\-–(\[:]*){0,2}(?:" + LR + "|" + KR + ")",                                # heavy lysine, heavy (K8, R10)
    r"\bmedium\b[\s\-–(\[:]*(?:(?:isotopes?|isotopic|stable|labell?ed|labeled|silac)[\s\-–(\[:]*){0,2}" + LR,  # medium lysine
    "(?:" + LR + "|" + KR + r")[\s,\-–(:]{1,3}(?:heavy|intermediate)\b(?!\s+chains?)",   # Lys8 (heavy)
    LR + GAP + "{0,20}?" + MASS, MASS + GAP + "{0,20}?" + LR,                     # lysine (+8.0141), 10.008 Da on arginine
]))
K_TOKEN = re.compile(r"\blys(?:ine)?[\s-]?(?:0|4|8)\b|\bk\+?(?:0|4|8)\b")
R_TOKEN = re.compile(r"\barg(?:inine)?[\s-]?(?:0|6|10)\b|\br\+?(?:0|6|10)\b")
# Other uses next to a token (before: the text up to the match; after: the text from its end).
NEG_BEFORE = re.compile(r"(?:keratin|krt|histone\b[^.;]{0,12}|\bh[1-4]\b[^.;]{0,6}|\bh2[ab]\b[^.;]{0,6}|mtraq|"
                        r"replicate|\brep|sample|\brun|fraction|patient|donor|batch|plate|\bwell|clone|\bline|mouse|mice|"
                        r"\bday|\bweek|subject|tube|lane|slide|rpmi[^.;]{0,15})\W{0,3}$")
NEG_AFTER = re.compile(r"^(?:/2\b|\s*/\s*k?18\b|\s+and\s+k18\b|\s+(?:of|on|in)\s+(?:histone|h[1-4]\b)|"
                       r"\s*(?:mm|µm|μm|um|cm|nm|ml|µl|μl|ul|mg|µg|μg|min|°|%)|"
                       r"\s*(?:complete\s+)?medi(?:um|a)\W{0,3}(?:\(\s*)?rpmi|\s*(?:mice|mouse|transgenic))")


TEXT_FIELDS = ("title", "projectDescription", "sampleProcessingProtocol", "dataProcessingProtocol")


def text_of(d):
    txt = " ".join(str(d.get(k, "")) for k in TEXT_FIELDS)
    txt += " " + " ".join(x.get("name", "") for x in (d.get("identifiedPTMStrings") or []))
    return txt.lower()


# A bare R10 token that names RPMI medium (R10 = RPMI 1640 + 10 % serum), unless a lysine/K token or an arginine word
# is right next to it.
R10_BARE = re.compile(r"r\+?10")
R10_LABEL_BEFORE = re.compile(r"(?:\bk\+?[048]|" + LR + r"|\bheavy|\bintermediate)\W{0,4}$")
R10_LABEL_AFTER = re.compile(r"^\W{0,4}(?:\bk\+?[048]\b|" + LR + ")")
R10_MEDIUM_BEFORE = re.compile(r"(?:(?:rpmi|roswell)" + GAP + r"{0,80}|(?:kept|cultured|cultivated|grown|maintained|incubated|"
                               r"rested|resuspended|stimulated|plated|seeded|diluted|expanded)\s+in\s+(?:complete\s+)?|"
                               r"(?:complete|culture|growth)\s+medi(?:um|a)\W{0,3})$")
R10_MEDIUM_AFTER = re.compile(r"^(?:\W{0,3}(?:(?:complete|culture|cell\s+culture|growth)\s+)?medi(?:um|a)\b|"
                              r"\W{0,3}complete\b|[^.;)]{0,40}?\b(?:rpmi|roswell))")


def r10_medium(txt, s, e):
    """True when txt[s:e] is a bare R10 token that names RPMI medium."""
    if not R10_BARE.fullmatch(txt[s:e]): return False
    if R10_LABEL_BEFORE.search(txt[max(0, s - 15):s]) or R10_LABEL_AFTER.search(txt[e:e + 15]): return False
    return bool(R10_MEDIUM_BEFORE.search(txt[max(0, s - 100):s]) or R10_MEDIUM_AFTER.search(txt[e:e + 50]))


def _negative(txt, s, e):
    return bool(NEG_BEFORE.search(txt[max(0, s - 30):s]) or NEG_AFTER.search(txt[e:e + 30]) or r10_medium(txt, s, e))


def ctx_of(txt, s, e, label):
    """The SILAC-specific context of the weak token txt[s:e] (its text, or 'pair:<token>'); None without one."""
    m = CTX.search(txt[max(0, s - CTX_WINDOW):e + CTX_WINDOW])
    if m: return m.group(0)
    other = R_TOKEN if label in ("Lys4", "Lys8") else K_TOKEN
    for o in other.finditer(txt[max(0, s - PAIR_WINDOW - 12):e + PAIR_WINDOW + 12]):
        os_, oe = o.start() + max(0, s - PAIR_WINDOW - 12), o.end() + max(0, s - PAIR_WINDOW - 12)
        if (0 <= s - oe <= PAIR_WINDOW or 0 <= os_ - e <= PAIR_WINDOW) and not _negative(txt, os_, oe):
            return "pair:" + o.group(0)
    return None


def design_matches(txt):
    """Every label name in lower-case metadata text: {label: [dict(kind, matched, context, snippet)]} (named labels only)."""
    out = {}
    for L in LABELS:
        for kind, pats in (("strong", STRONG[L]), ("weak", WEAK[L])):
            for p in pats:
                for m in re.finditer(p, txt):
                    s, e = m.span()
                    if _negative(txt, s, e): continue
                    ctx = "-" if kind == "strong" else ctx_of(txt, s, e, L)
                    if ctx is None: continue
                    out.setdefault(L, []).append(dict(kind=kind, matched=m.group(0), context=ctx,
                                                      snippet=re.sub(r"\s+", " ", txt[max(0, s - 40):e + 40])))
    return out


def design_labels(meta_path):
    """The labels a project's PRIDE metadata names, with their matches; None when there is no usable metadata: the file
    is missing or unreadable, is not a JSON object, or has none of TEXT_FIELDS filled (e.g. a PRIDE error reply)."""
    try:
        with open(meta_path) as f: d = json.load(f)
    except (OSError, ValueError):
        return None
    if not isinstance(d, dict) or not any(isinstance(d.get(k), str) and d[k].strip() for k in TEXT_FIELDS):
        return None
    return design_matches(text_of(d))


def seen_of(source):
    m = re.search(r"labels seen: ([^)]*)\)", source or "")
    if not m: return None
    return set() if m.group(1) == "none" else set(m.group(1).split("+"))


def design(row):
    t = [row[f"truth_{L}"] for L in LABELS]
    if row["tier"] in ("no_search", "no_label_search", "other_label"): return row["design"]
    if row["tier"] == "no_meta": return "invalid"
    if all(x == "absent" for x in t): return "light-only"
    pres = [L for L in LABELS if row[f"truth_{L}"] == "present"]
    if pres and all(row[f"truth_{L}"] in ("present", "absent") for L in LABELS):
        return "single-label" if len(pres) == 1 else "mixed"
    return "unresolved"


def main():
    inp, meta, mode, out = sys.argv[1:5]
    patch = set(open(sys.argv[5]).read().split()) if len(sys.argv) > 5 else set()
    rows = list(csv.DictReader(open(inp), delimiter="\t"))
    log, excl, invalid, cache = [], [], 0, {}
    for r in rows:
        seen = seen_of(r.get("source", ""))
        if mode != "asis":
            if r["tier"] == "T1" and seen is not None and not seen:
                r["tier"] = "no_label_search"
                for L in LABELS: r[f"truth_{L}"] = "ambiguous"
                log.append((r["pxd"], r["file"], "v5-b no_label_search"))
            if r["pxd"] in patch:
                for L in LABELS: r[f"truth_{L}"] = "ambiguous"
                log.append((r["pxd"], r["file"], "patch: all ambiguous"))
        if mode in ("c_meta", "c_strict") and r["tier"] == "T1" and seen:
            blind = [L for L in LABELS if L not in seen and r[f"truth_{L}"] == "absent"]
            saw = "+".join(L for L in LABELS if L in seen)
            if mode == "c_strict":
                named = {L: [dict(kind="strict", matched="-", context="-", snippet="-")] for L in LABELS}
            else:
                if r["pxd"] not in cache: cache[r["pxd"]] = design_labels(os.path.join(meta, r["pxd"] + ".json"))
                named = cache[r["pxd"]]
            if blind and named is None:  # c_meta needs the metadata and has none usable: the run is invalid, not scored
                r["tier"] = "no_meta"
                for L in LABELS: r[f"truth_{L}"] = "invalid"
                invalid += 1
                log.append((r["pxd"], r["file"], "no_meta: no usable PRIDE metadata; run invalid (not scored)"))
                excl.append(dict(pxd=r["pxd"], file=r["file"], label="*", search_saw=saw, rule="invalid_no_metadata",
                                 kind="-", matched="-", context="-", snippet="-"))
            else:
                for L in blind:
                    if L in named:
                        r[f"truth_{L}"] = "unseen"
                        log.append((r["pxd"], r["file"], f"{L} unseen (search saw {'+'.join(sorted(seen))})"))
                        m0 = named[L][0]
                        excl.append(dict(pxd=r["pxd"], file=r["file"], label=L, search_saw=saw,
                                         rule="v6-c" if mode == "c_meta" else "v6-c-strict", **m0))
        r["design"] = design(r)
    with open(out, "w") as f:
        w = csv.DictWriter(f, list(rows[0]), delimiter="\t"); w.writeheader(); w.writerows(rows)
    with open(out + ".log", "w") as f:
        for x in log: f.write("\t".join(x) + "\n")
    if mode == "c_meta":
        cols = ["pxd", "file", "label", "search_saw", "rule", "kind", "matched", "context", "snippet"]
        with open(out + ".v6c.tsv", "w") as f:
            w = csv.DictWriter(f, cols, delimiter="\t", lineterminator="\n"); w.writeheader(); w.writerows(excl)
    if invalid:
        print(f"WARNING: {invalid} runs INVALID (no usable PRIDE metadata in {meta}); not scored", file=sys.stderr)
    print(f"{out}: {len(rows)} runs, {len(log)} changes" + (f", {len(excl)} v6-c rows" if mode == "c_meta" else ""))


if __name__ == "__main__":
    main()
