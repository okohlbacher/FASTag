"""silac-next (v6 development): truth variants on a frozen per-run truth table (v3, v4 or v5 format).

Usage: python3 -I truth_v6.py IN_TSV META_DIR MODE OUT_TSV [PATCH]
MODE:
  asis      the table unchanged (v5 rule for the v5 set)
  v5        older tables brought to the v5 rule where the table can tell: (v5-b) a T1 run whose search names no
            label ('labels seen: none') -> tier no_label_search, every label ambiguous; PATCH (optional) 'pxd' rows:
            every label of those PXDs ambiguous (v5-a TMT+label cases that need the search files to resolve)
  c_meta    v5, then (v6-c) in a T1 run, a label the run's search could not see is 'unseen' (ambiguous, not scored)
            when the project's PRIDE metadata names it (design_matches()); else absent as before.
            A run that needs the metadata (a search-blind label that is truth-absent) while META_DIR has no usable
            <pxd>.json (missing, unreadable, or without title, description and protocols) is INVALID: tier no_meta,
            every label 'invalid' (not scored), design 'invalid'; counted on stderr.
  c_strict  v5, then every label a T1 run's search could not see is 'unseen'
  sentences no truth change: OUT_TSV lists, for every PXD of IN_TSV, each metadata sentence that holds a label form,
            one row per form with the rule's verdict (named, or why not); a PXD without one gets one row. It holds
            no FASTag result, for the optional blinded check of PREREG-silac-v6 section 3.3.
The design column is recomputed: light-only (every label absent), labelled designs as before, else unresolved.

Writes OUT_TSV, OUT_TSV.log (every change) and, in c_meta, OUT_TSV.v6c.tsv: one row per v6-c exclusion (run, label,
what the search saw, the matched text, its kind and context, a snippet) and per INVALID run. A preregistration freezes
that table with the truth record, before any held-out FASTag run.

Label names in the metadata (design_matches(); review round 3, 2026-12-16: a sentence rule, no character windows)
 1. Sentences. Each text field and each identified PTM name is split into sentences (sentence_spans()): at line
    breaks, at ';' and at '.', '!' or '?' before white space, never inside matched brackets (a parenthesis stays with
    its sentence) and not after an abbreviation or a single letter ('e.g.', 'cat. no.', 'E. coli'). Every check
    below looks only inside one sentence.
 2. Strong forms name a label by themselves: isotope names (13C6 15N2 [lysine], 13C6 15N4 [arginine], arginine 13C6,
    13C6-arginine, Lys-d4, 4,4,5,5-D4, 2H(4), U-13C-15N-lysine, ...), the exact masses 8.0142 and 10.0083, and a mass
    shift on a lysine/arginine word or K/R ("heavy lysine (+8)", "lysine (+8.0141)", "K+8", "+10 Da Arg",
    "+10.008 Da on arginine"; the integer or a value within 0.01 of 4.0251/8.0142 on K, 6.0201/10.0083 on R).
 3. Weak forms need (a) SILAC context in the same sentence and (b) a partner. Weak forms are K/R tokens (K4, K8,
    R6, R10; glued K8R10 is two tokens), lysine/arginine with a number (Lys8, lysine 8, Arg10, arginine 10) and the
    mass 10.008.
    (a) SILAC context: "SILAC" (or the name spelled out); a label state tied to a lysine/arginine word or K/R token
        ("heavy lysine", "heavy (K8, R10)", "light K0R0", '"heavy" = lysine 8') or "(heavy)"/"(medium)"/"(light)";
        13C/15N within 40 characters of a lysine/arginine word or K/R token; "labelled/labeled with|using|by|as" + a
        lysine/arginine word or K/R token; a mass shift on K/R (2.). For a token in a K/R pair (below) also: the
        words label(s), channel(s), multiplicity (not "of infection") or N-plex in the sentence ("the arginine R10
        and lysine K8 labels", "channel 2 (Arg6, Lys4)"), or K0/R0 (Lys0/Arg0) in the pair, which only SILAC
        writes (residue numbers start at 1).
    (b) Partner: tokens joined by ',', '/', 'and', 'or', brackets, label states or amino-acid words form a list; a K/R
        token needs a SILAC token of the other residue in its list ("K8 and R10", "R10/K8", "K0R0 / K8R10",
        "lysine (K8) and arginine (R10)"), or a lysine/arginine word right next to it ("heavy arginine (R10)"), or a
        concentration right next to it ("100 mg/l R10"). Lys8/Arg10/lysine 8/10.008 carry their own amino acid or
        mass and need (a) only. They are not strong: Lys4/Lys8 are also residue numbers ("H3 Lys4", "Lys8 of the
        protein").
    A pair needs (a) as well: "Samples K8 and R10 were pooled" names nothing. A bare R10 or K8 without a partner is
    not named, even in SILAC text: R10 is also RPMI + 10 % FCS ("in R10", "R10 (10% FCS)", "R10 medium"), K8 keratin 8
    and many antibody, clone and sample names. Known limit, as are bare one-residue lists ("K4 and K8").
 4. Negatives veto a form inside the sentence: a list with a K/R number no SILAC label has (a residue list: histone
    marks "K5, K8, K12 and K16", keratins K8/K18); a histone or modification right before ("H3 K4", "H3 lysine 4",
    "acetylation at K8") or after ("lysine 4 of histone H3", "Lys8 acetylation"); antibody and protein names
    ("anti-K8", "keratin K8", "Fab R6", "R10 heavy chain", "antibodies R10 and K8"); sample, patient, clone, donor,
    replicate (and similar) names, singular or plural, directly before ("replicate R10", "Samples K8 and R10"; not
    "samples (K8, R10)"); a time or unit after ("arginine 6 h", "R10 min", "10.008 mm"); the R6/2 mouse line;
    mTRAQ/dimethyl reagent names before an isotope form ("mTRAQ:13C(6)15N(2)", "Dimethyl:2H(4)"). Strong forms are
    vetoed only by the reagent and unit negatives.
 Lys6 (13C6 lysine, K+6.0201) is no label of FASTag's four (v5: other_label); K6/Lys6 only serves as a partner.

PRIDE metadata that is missing, unreadable, not a JSON object, or a JSON without any of title, projectDescription,
sampleProcessingProtocol and dataProcessingProtocol is no metadata: design_labels() returns None (INVALID in c_meta).
"""
import csv, json, os, re, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
TEXT_FIELDS = ("title", "projectDescription", "sampleProcessingProtocol", "dataProcessingProtocol")
TOKEN_LABEL = {("k", 4): "Lys4", ("k", 8): "Lys8", ("r", 6): "Arg6", ("r", 10): "Arg10"}
SILAC_NUM = {"k": (0, 4, 6, 8), "r": (0, 6, 10)}  # numbers a SILAC lysine/arginine carries (K6 = Lys6: partner only)
SHIFT = {"k": (("Lys4", 4.025107), ("Lys6", 6.020129), ("Lys8", 8.014199)),  # Lys6: SILAC context only
         "r": (("Arg6", 6.020129), ("Arg10", 10.008269))}
ISO_NEAR = 40   # characters between 13C/15N and a lysine/arginine word or K/R token, (a)
LIST_GAP = 30   # characters between two tokens of one list, (b)

# 2. Strong forms (pattern order sets the order of the matches a label reports).
STRONG = {
    "Lys4": [r"4,4,5,5[\s\-–]*d4", r"\blys(?:ine)?[\s-]*\(?d4\)?(?![\d.])", r"\bd4[\s-]*(?:l-)?lys", r"2h\(4\)"],
    "Arg6": [r"13c\(?6\)?\)?\s*\(r\)",
             r"\barg(?:inine)?\s*[\[(]?\s*13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*1[45]n)",
             r"13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*15n)[\s,/\-]*(?:14n\s*\(?4\)?)?[\s,/\-]*(?:l-)?arg"],
    "Lys8": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?2\)?", r"¹³c₆[\s\-–]*¹⁵n₂", r"(?<![\d.])8\.014[12]",
             r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?lys", r"lys\w*[\s\-]*u?13c6?[\s,\-]*u?15n2"],
    "Arg10": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?4\)?", r"¹³c₆[\s\-–]*¹⁵n₄", r"(?<![\d.])10\.008[23]",
              r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?arg", r"arg\w*[\s\-]*u?13c6?[\s,\-]*u?15n4"],
}
STRONG_RE = {L: [re.compile(p) for p in ps] for L, ps in STRONG.items()}
# Mass shift on a residue: lysine (+8), lysine (+8.0141), K+8, R(+10); +10 Da Arg, 8.0142 daltons for lysine.
NUM = r"(\d{1,2}(?:\.\d+)?)(?![\d.])"
RES_MASS = re.compile(r"(?<![a-z0-9])(?:l-)?(lysine|lys|arginine|arg)\s*[\(\[]?\s*\+\s*" + NUM)
KR_MASS = re.compile(r"(?<![a-z0-9])([kr])\(?\+" + NUM)
MASS_RES = re.compile(r"(?<![\d.])\+?(\d{1,2}(?:\.\d+)?)\s*(?:da|daltons?)\s+(?:(?:on|at|for|of)\s+)?(?:heavy\s+)?"
                      r"(?:l-)?(lysine|lys|arginine|arg)(?![a-z]|-[cn]\b)")
WEAK_MASS = re.compile(r"(?<![\d.])10\.008(?!\d)")  # Arg10, 3 decimals

# 3. Tokens and the SILAC context. LR: a lysine/arginine word (not Lys-C, Arg-C, Lys-N, lysate, lysis, arginine-free).
STATE = r"(?:light|medium|intermediate|heavy)"
LR = r"(?<![a-z])(?:l-)?(?:lysines?|arginines?|lys|arg)(?![a-z]|-[cn]\b|\s*-\s*(?:free|deficient|depleted|starv))"
LYS = r"(?<![a-z])(?:l-)?(?:lysines?|lys)(?![a-z]|-[cn]\b|\s*-\s*(?:free|deficient|depleted|starv))"
ARG = r"(?<![a-z])(?:l-)?(?:arginines?|arg)(?![a-z]|-[cn]\b|\s*-\s*(?:free|deficient|depleted|starv))"
KRT = r"(?<![a-z0-9])[kr]\d{1,2}(?!\d)"  # a K/R token inside a context pattern (K8, the k8 of k8r10)
BARE_RUN = re.compile(r"(?<![a-z0-9])(?:[kr]\d{1,3})+(?![a-z0-9]|[.,]\d)")  # K8, R10, K8R10, K0R0, K18
BARE_ONE = re.compile(r"([kr])(\d{1,3})")
AA_TOK = re.compile(r"(?<![a-z0-9])(?:l-)?(lysines?|lys|arginines?|arg)[\s\-]?(?:\(?d\)?)?[\s\-]?(\d{1,3})"
                    r"(?![a-z0-9]|[.,]\d)")  # Lys8, lysine 8, Lys-8, Arg10, arginine 10 (not 'lys 4,4,5,5-d4')
Q = r"[\s\-–(\[:=“”\"'‘’]*"
ISO = r"(?:(?<!\d)13c(?![a-z])|(?<!\d)15\s?n(?![a-z])|¹³c|¹⁵n)"
CTX = [  # (a), the sentence: (name, pattern)
    ("silac", re.compile(r"silac|stable[\s-]+isotope[\s-]+label\w*\s+(?:by|with|of|using)\s+amino\s+acids|"
                         r"amino\s+acids\s+in\s+cell\s+culture")),
    ("state", re.compile(r"\b" + STATE + r"\b" + Q + r"(?:(?:isotopes?|isotopic|stable|labell?ed|labeled|silac|"
                         r"amino\s+acids?|media|medium)" + Q + r"){0,2}(?:" + LR + "|" + KRT + ")")),
    ("state", re.compile(r"\(\s*[“”\"'‘’]?" + STATE + r"[“”\"'‘’]?\s*\)")),
    ("13c/15n", re.compile(ISO + ".{0,%d}?(?:" % ISO_NEAR + LR + "|" + KRT + ")|(?:" + LR + "|" + KRT + ").{0,%d}?"
                           % ISO_NEAR + ISO)),
    ("labelled with", re.compile(r"label(?:l?ed|l?ing|s)?\s+(?:with|using|by|as)\b.{0,40}?(?:" + LR + "|" + KRT + ")")),
]
LABELSET = re.compile(r"\b(?:labels?|channels?|multiplicity(?!\s+of\s+infection)|\d+-?plex)\b")  # (a) for a K/R pair
GAP_RE = re.compile(r"(?:[\s,/:;&+()\[\]{}'\"“”‘’=\-–]|\band\b|\bor\b|\bvs\b\.?|\bversus\b|\b" + STATE + r"\b|"
                    + LR + r")*")
ADJ = r"[\s()\[\]{}\-–,:'\"“”‘’=]*(?:(?:" + STATE + r"|labell?ed|labeled)[\s()\[\]{}\-–,:'\"“”‘’=]*)?"
CONC = r"\d+(?:[.,]\d+)?\s*(?:(?:mg|µg|μg|ug|g|ng)\s*/\s*(?:l|ml|dl)\b|(?:mm|µm|μm|um)\b)"
ADJ_AA = {"k": (re.compile(LYS + ADJ + "$"), re.compile("^" + ADJ + LYS)),
          "r": (re.compile(ARG + ADJ + "$"), re.compile("^" + ADJ + ARG))}
ADJ_CONC = (re.compile(CONC + r"\s*(?:of\s+)?$"), re.compile(r"^\s*[(\[,:]?\s*(?:at\s+)?" + CONC))

# 4. Negatives: before (the sentence up to the form or list) and after (from its end).
PTM = r"(?:mono|di|tri)?(?:acetyl|methyl|ubiquit|ubiquityl|sumoyl|phosphoryl|crotonyl|succinyl|lactyl|hydroxyl)\w*"
SAMPLE = (r"samples?|replicates?|reps?|runs?|fractions?|patients?|donors?|subjects?|individuals?|participants?|"
          r"clones?|lines?|strains?|isolates?|mice|mouse|animals?|batch(?:es)?|plates?|wells?|tubes?|lanes?|slides?|"
          r"days?|weeks?|biops(?:y|ies)|specimens?")
NEG_BEFORE = [
    ("antibody/protein name", re.compile(r"\b(?:anti|keratins?|cytokeratins?|krt|antibod(?:y|ies)|mabs?|fabs?|scfvs?|"
                                         r"nanobod(?:y|ies)|igg\d?|hybridomas?|clones?)\W{0,3}$")),
    ("sample name", re.compile(r"\b(?:" + SAMPLE + r")\s*(?:#|no\.?|nr\.?|:)?\s*$")),
    ("histone/residue position", re.compile(r"(?:\b(?:histones?|h[1-4]|h2[ab]|h1\.\d)\W{0,3}|\b" + PTM +
                                            r"\s+(?:(?:at|of|on)\s+)?|\b(?:mutat\w*|mutants?|residues?|positions?|"
                                            r"sites?|substitut\w*)\s+(?:(?:at|of|on)\s+)?)$")),
    ("reagent", re.compile(r"\b(?:mtraq|dimethyl)\W{0,3}$")),
]
NEG_AFTER = [
    ("time/unit", re.compile(r"^\s*(?:h|hrs?|hours?|min|mins|minutes?|secs?|seconds?|d|days?|wks?|weeks?|months?|"
                             r"mm|µm|μm|um|cm|nm|ml|µl|μl|ul|mg|µg|μg|ug|ng|g|kda|°c?|%|ppm|mol)(?![a-z0-9\-])")),
    ("antibody/protein name", re.compile(r"^[\s,\-]*(?:(?:heavy|light)[\s\-]*(?:(?:and|or|/)[\s\-]*(?:heavy|light)"
                                         r"[\s\-]*)?chains?\b|chains?\b|antibod|mabs?\b|fabs?\b|igg)")),
    ("mouse line", re.compile(r"^(?:/2\b|\s*(?:mice|mouse|transgenic)\b)")),
    ("histone/residue position", re.compile(r"^\s*(?:(?:of|on|in)\s+(?:the\s+)?(?:histones?|h[1-4]|h2[ab])\b|" + PTM +
                                            r"|sites?\b|residues?\b)")),
]
STRONG_NEG = ("reagent", "time/unit")

ABBREV = {"e.g", "i.e", "cf", "ca", "approx", "appr", "vs", "fig", "figs", "no", "nos", "nr", "cat", "ref", "refs",
          "al", "resp", "conc", "vol", "wt", "sp", "spp", "var", "subsp", "suppl", "eq", "ver", "st", "pp", "dr", "prof"}
OPEN, CLOSE = "([{", ")]}"


def _inside_brackets(txt, a, b):
    """For txt[a:b], a list of flags: the position lies inside a matched bracket pair (unmatched ones are ignored)."""
    stack, diff = [], [0] * (b - a + 1)
    for i in range(a, b):
        ch = txt[i]
        if ch in OPEN:
            stack.append((ch, i))
        elif ch in CLOSE:
            want = OPEN[CLOSE.index(ch)]
            for j in range(len(stack) - 1, -1, -1):
                if stack[j][0] == want:
                    diff[stack[j][1] - a + 1] += 1; diff[i - a] -= 1
                    del stack[j:]
                    break
    out, depth = [], 0
    for k in range(b - a):
        depth += diff[k]; out.append(depth > 0)
    return out


def sentence_spans(txt, pieces=None):
    """Sentences of txt as (start, end): each piece (start, end) apart (default: all of txt); within one, a sentence
    ends at a line break, at ';', or at '.', '!' or '?' followed by white space, unless inside matched brackets or,
    for '.', after an abbreviation or a single letter. A sentence that starts lower-case is still a sentence (PRIDE
    text often does): when in doubt the rule splits, which can lose context but never lends it."""
    out = []

    def add(s, e):
        while s < e and txt[s].isspace(): s += 1
        while e > s and txt[e - 1].isspace(): e -= 1
        if e > s: out.append((s, e))

    for a, b in (pieces or [(0, len(txt))]):
        a, b = max(0, a), min(b, len(txt))
        lines, p = [], a
        for m in re.finditer(r"[\r\n]+", txt[a:b]):
            lines.append((p, a + m.start())); p = a + m.end()
        lines.append((p, b))
        for la, lb in lines:
            inside, s = _inside_brackets(txt, la, lb), la
            for k in range(la, lb):
                ch = txt[k]
                if inside[k - la] or ch not in ".;!?": continue
                if ch != ";":
                    if k + 1 < lb and not txt[k + 1].isspace(): continue
                    before = txt[s:k]
                    word = re.search(r"(?<![a-z])([a-z]+(?:\.[a-z]+)*)$", before)
                    if ch == "." and (re.search(r"(?:^|(?<=[\s(\[\"'“‘]))[a-z]$", before) or  # E. coli, not °C.
                                      (word and word.group(1) in ABBREV)):
                        continue
                add(s, k + 1); s = k + 1
            add(s, lb)
    return out


def _neg(rules, text, only=None):
    for name, rx in rules:
        if (only is None or name in only) and rx.search(text): return name
    return None


def _shift_label(res, num):
    """The label of a mass shift num on residue res (a lysine/arginine word or k/r): one of LABELS, Lys6, or None."""
    key = "k" if res[0] in "lk" else "r"
    x = float(num)
    for L, s in SHIFT[key]:
        if ("." in num and abs(x - s) <= 0.01) or ("." not in num and int(num) == round(s)): return L
    return None


def _tokens(sent):
    """K/R tokens of a sentence in text order: [start, end, residue, number, form ('bare' K8 / 'aa' Lys8)]."""
    toks = []
    for m in BARE_RUN.finditer(sent):
        for t in BARE_ONE.finditer(m.group(0)):
            toks.append((m.start() + t.start(), m.start() + t.end(), t.group(1), int(t.group(2)), "bare"))
    for m in AA_TOK.finditer(sent):
        toks.append((m.start(), m.end(), "k" if m.group(1).startswith("l") else "r", int(m.group(2)), "aa"))
    return sorted(toks)


def _lists(sent, toks):
    """Groups of token indices joined by list separators (GAP_RE, at most LIST_GAP characters)."""
    groups = []
    for i, t in enumerate(toks):
        gap = sent[toks[i - 1][1]:t[0]] if i else None
        if i and toks[i - 1][1] <= t[0] and len(gap) <= LIST_GAP and GAP_RE.fullmatch(gap): groups[-1].append(i)
        else: groups.append([i])
    return groups


MASS_FORMS = ((RES_MASS, 1, 2), (KR_MASS, 1, 2), (MASS_RES, 2, 1))  # (pattern, residue group, number group)


def _mass_ctx(sent):
    """A mass shift on a lysine/arginine word or K/R in the sentence (any SILAC shift, Lys6 too), or None."""
    return next((m.group(0) for rx, ri, ni in MASS_FORMS for m in rx.finditer(sent)
                 if _shift_label(m.group(ri), m.group(ni))), None)


def sentence_forms(sent):
    """Every label form of one lower-case sentence with the rule's verdict: dicts s, e (in sent), label, kind
    ('strong'/'weak'), rank (strong pattern index, 50 mass shift, 100 weak), matched, context, verdict ('named',
    'veto: <negative>', 'no SILAC context' or 'no partner')."""
    out = []

    def strong(s, e, L, rank, matched):
        v = _neg(NEG_BEFORE, sent[:s], STRONG_NEG) or _neg(NEG_AFTER, sent[e:], STRONG_NEG)
        out.append(dict(s=s, e=e, label=L, kind="strong", rank=rank, matched=matched, context="-",
                        verdict="veto: " + v if v else "named"))

    for L in LABELS:
        for i, rx in enumerate(STRONG_RE[L]):
            for m in rx.finditer(sent): strong(m.start(), m.end(), L, i, m.group(0))
    for rx, ri, ni in MASS_FORMS:
        for m in rx.finditer(sent):
            L = _shift_label(m.group(ri), m.group(ni))
            if L in LABELS: strong(m.start(), m.end(), L, 50, m.group(0))
    ctx = next((m.group(0) for _, rx in CTX for m in [rx.search(sent)] if m), None) or _mass_ctx(sent)
    toks = _tokens(sent)
    for grp in _lists(sent, toks):
        mem = [toks[i] for i in grp]
        ls, le = mem[0][0], mem[-1][1]
        silac = [t for t in mem if t[3] in SILAC_NUM[t[2]]]
        both = {t[2] for t in silac} == {"k", "r"}
        if len(silac) < len(mem): lveto = "residue list"
        else: lveto = _neg(NEG_BEFORE, sent[:ls]) or _neg(NEG_AFTER, sent[le:])
        pctx = None
        if both:
            m = LABELSET.search(sent)
            pctx = m.group(0) if m else ("light K0/R0" if any(t[3] == 0 for t in silac) else None)
        for t in mem:
            L = TOKEN_LABEL.get((t[2], t[3]))
            if not L: continue
            s, e = t[0], t[1]
            v = lveto or _neg(NEG_BEFORE, sent[:s]) or _neg(NEG_AFTER, sent[e:])
            a = ctx or pctx
            if t[4] == "aa":
                b = "amino-acid word"
            else:
                o = min((x for x in silac if x[2] != t[2]), key=lambda x: abs(x[0] - s), default=None)
                b = (("pair:" + sent[o[0]:o[1]]) if o else
                     "amino-acid word" if ADJ_AA[t[2]][0].search(sent[max(0, s - 30):s]) or
                                          ADJ_AA[t[2]][1].search(sent[e:e + 30]) else
                     "concentration" if ADJ_CONC[0].search(sent[max(0, s - 30):s]) or
                                        ADJ_CONC[1].search(sent[e:e + 30]) else None)
            verdict = ("veto: " + v if v else "no SILAC context" if not a else "no partner" if not b else "named")
            out.append(dict(s=s, e=e, label=L, kind="weak", rank=100, matched=sent[s:e],
                            context=f"{a or '-'} | {b or '-'}", verdict=verdict))
    for m in WEAK_MASS.finditer(sent):
        v = _neg(NEG_AFTER, sent[m.end():], ("time/unit",))
        out.append(dict(s=m.start(), e=m.end(), label="Arg10", kind="weak", rank=100, matched=m.group(0),
                        context=f"{ctx or '-'} | mass", verdict="veto: " + v if v else "named" if ctx
                        else "no SILAC context"))
    return out


def all_forms(txt, pieces=None):
    """sentence_forms() over every sentence of txt; s/e are made absolute and 'sent' holds the sentence span."""
    out = []
    for a, b in sentence_spans(txt, pieces):
        for f in sentence_forms(txt[a:b]):
            f["s"] += a; f["e"] += a; f["sent"] = (a, b); out.append(f)
    return out


def design_matches(txt, pieces=None):
    """Every label name in lower-case metadata text: {label: [dict(kind, matched, context, snippet)]} (named labels
    only; strong forms first, in pattern order, then mass shifts and weak forms, each in text order). pieces: (start,
    end) of the fields, which sentences never cross (default: txt is one field)."""
    named = [f for f in all_forms(txt, pieces) if f["verdict"] == "named"]
    out = {}
    for L in LABELS:
        for f in sorted((f for f in named if f["label"] == L), key=lambda f: (f["rank"], f["s"])):
            out.setdefault(L, []).append(dict(kind=f["kind"], matched=f["matched"], context=f["context"],
                                              snippet=re.sub(r"\s+", " ", txt[max(0, f["s"] - 40):f["e"] + 40])))
    return out


def _pieces(d):
    """The metadata text as fields: (name, text), the four text fields, then each identified PTM name."""
    ptm = [(str(x.get("name") or "") if isinstance(x, dict) else "") for x in (d.get("identifiedPTMStrings") or [])]
    return [(k, str(d.get(k, ""))) for k in TEXT_FIELDS] + [("ptm", x) for x in (ptm or [""])]


def text_of(d):
    return " ".join(t for _, t in _pieces(d)).lower()


def _load(meta_path):
    """The metadata as (txt, orig, pieces, names), or None when there is no usable metadata."""
    try:
        with open(meta_path) as f: d = json.load(f)
    except (OSError, ValueError):
        return None
    if not isinstance(d, dict) or not any(isinstance(d.get(k), str) and d[k].strip() for k in TEXT_FIELDS):
        return None
    ps, spans, names, p = _pieces(d), [], [], 0
    for name, t in ps:
        spans.append((p, p + len(t))); names.append(name); p += len(t) + 1
    orig = " ".join(t for _, t in ps)
    return orig.lower(), orig, spans, names


def design_labels(meta_path):
    """The labels a project's PRIDE metadata names, with their matches; None when there is no usable metadata: the file
    is missing or unreadable, is not a JSON object, or has none of TEXT_FIELDS filled (e.g. a PRIDE error reply)."""
    m = _load(meta_path)
    return None if m is None else design_matches(m[0], m[2])


def sentence_rows(pxd, meta_path):
    """Rows of the 'sentences' mode for one PXD: every label form with its verdict and its sentence."""
    m = _load(meta_path)
    if m is None:
        return [dict(pxd=pxd, field="-", label="-", kind="-", matched="-", verdict="no usable metadata", context="-",
                     sentence="-")]
    txt, orig, spans, names = m
    show = orig if len(orig) == len(txt) else txt  # the sentence as written, unless lower-casing changed its length
    rows = []
    for f in sorted(all_forms(txt, spans), key=lambda f: (f["s"], f["rank"])):
        field = next(n for (a, b), n in zip(spans, names) if a <= f["s"] < b + 1)
        rows.append(dict(pxd=pxd, field=field, label=f["label"], kind=f["kind"], matched=f["matched"],
                         verdict=f["verdict"], context=f["context"],
                         sentence=re.sub(r"\s+", " ", show[f["sent"][0]:f["sent"][1]])))
    return rows or [dict(pxd=pxd, field="-", label="-", kind="-", matched="-", verdict="no label form", context="-",
                         sentence="-")]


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
    if mode == "sentences":
        pxds = list(dict.fromkeys(r["pxd"] for r in rows))
        cols = ["pxd", "field", "label", "kind", "matched", "verdict", "context", "sentence"]
        with open(out, "w") as f:
            w = csv.DictWriter(f, cols, delimiter="\t", lineterminator="\n"); w.writeheader()
            for p in pxds: w.writerows(sentence_rows(p, os.path.join(meta, p + ".json")))
        print(f"{out}: {len(pxds)} PXDs")
        return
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
