"""silac-next (v6 development): truth variants on a frozen per-run truth table (v3, v4 or v5 format).

Usage: python3 -I truth_v6.py IN_TSV META_DIR MODE OUT_TSV [PATCH]
MODE:
  asis      the table unchanged (v5 rule for the v5 set)
  v5        older tables brought to the v5 rule where the table can tell: (v5-b) a T1 run whose search names no
            label ('labels seen: none') -> tier no_label_search, every label ambiguous; PATCH (optional) 'pxd' rows:
            every label of those PXDs ambiguous (v5-a TMT+label cases that need the search files to resolve)
  c_meta    v5, then (v6-c) in a T1 run, a label the run's search could not see is 'unseen' (ambiguous, not scored)
            when the project's PRIDE metadata names it (design_labels()); else absent as before.
            A run that needs the metadata (a search-blind label that is truth-absent) while META_DIR has no usable
            <pxd>.json (missing, unreadable, or without title, description and protocols) is INVALID: tier no_meta,
            every label 'invalid' (not scored), design 'invalid'; counted on stderr.
  c_strict  v5, then every label a T1 run's search could not see is 'unseen'
  sentences no truth change: OUT_TSV lists, for every PXD of IN_TSV, each metadata sentence that holds a label form,
            one row per form with the rule's verdict (named, or why not), each label PTM accession, and each
            sentence that holds SILAC words (SILAC, isotope, 13C/15N, lysine/arginine) but no label form (verdict
            'no label form'); a PXD without any of these gets one row. It holds no FASTag result. Review rounds 3-5
            audited the rule with it; the blinded check it was made for was not adopted (owner, 2026-12-17).
The design column is recomputed: light-only (every label absent), labelled designs as before, else unresolved.

Writes OUT_TSV, OUT_TSV.log (every change) and, in c_meta, OUT_TSV.v6c.tsv: one row per v6-c exclusion (run, label,
what the search saw, the matched text, its kind and context, a snippet) and per INVALID run. A preregistration freezes
that table with the truth record, before any held-out FASTag run.

Label names in the metadata (design_labels(): design_matches() on the text fields and PTM names, 1.-4., then the label
PTM accessions, 5.; review round 4, 2026-12-16: one sentence at a time, and every weak form needs a tie; round 5: these
docs state what the code does). Every check looks inside one sentence; no character window crosses a sentence end.
 1. Sentences (sentence_spans()). Each text field and each identified PTM name is split at line breaks, at ';' before
    white space ('Arg10;Lys8' stays one sentence), and at '.', '!' or '?' before white space; never inside matched
    brackets. After a '.' that ends an abbreviation which runs on ('e.g.', 'cat. no.', 'approx.') it does not split.
    After a single letter, 'al.', 'wt.' or 'Inc.' it splits only when the next word starts upper-case as written
    ('solvent B. Histone' and 'Ong et al. The' split, 'E. coli' does not); text given in lower case only never
    splits there.
 2. Strong forms name a label by themselves:
    - isotope names: 13C6 15N2 (Lys8) and 13C6 15N4 (Arg10) anywhere, also with purities between ('13C6, 99%; 15N2,
      99%'), 'U-' prefixes and Unicode digits; 4,4,5,5-D4 and 2H(4) (Lys4); 13C6 with 14N4 (Arg6);
    - an isotope unit tied to an amino acid (_iso_forms()): right after a lysine/arginine word (salts and brackets
      between: 'L-Arginine-HCl, 13C6', 'L-Lysine:2HCl (13C6, 99%; 15N2, 99%)', 'L-lysine-2H4'), right before one
      ('13C6-labelled arginine', 'deuterated (D4) L-lysine', '15N4,13C6-arginine') or before '(K)'/'(R)'
      ('Label:13C(6) (R)'). The label follows from residue and isotopes: lysine + D4 = Lys4, + 13C6 15N2 = Lys8 (+ 13C6
      alone = Lys6, none of the four); arginine + 13C6 (14N4) = Arg6, + 13C6 15N4 = Arg10. A unit belongs to one
      amino acid: 'lysine (13C6), arginine' names nothing; on a word with a number it must name that number's label
      ('13C6-Arg6' names Arg6, '13C6-Arg10' nothing);
    - the exact masses 4.0251, 8.0142 and 10.0083;
    - a mass shift tied to a residue (_mass_forms()): a lysine/arginine word or K/R, then the mass ('lysine (+8)',
      'Lys4 (+4.0251 Da)', 'K+8', 'K +4.0251', 'K (4.025107)'), or the mass, then the residue ('+10 Da Arg', '+4.0251
      Da on K', '8.0142 daltons for lysine', '4.025107 (K)'), or a DIA-NN channel ('KR,4.025107:6.020129': K, then R).
      Residue, then mass: the mass needs '+' or three decimals ('lysine (+8)', 'K (4.025107)'; 'lysine (8 Da)' names
      nothing). Mass, then residue: 'Da' or 'dalton(s)' between them, with any number ('8 Da lysine', '+10 Da Arg';
      'on', 'at', 'for', 'of' and 'heavy' may follow it), or a mass with three decimals right before '(K)'/'(R)'
      ('4.025107 (K)'); '+' does not count here ('+8 lysine', '+8 (K)' and '8.014 lysine' name nothing), nor 'Da'
      before '(K)' ('+8 Da (K)'). A DIA-NN channel: three decimals. 6.0201 on K is Lys6.
 3. Weak forms are K/R tokens (K4, K8, R6, R10; glued K8R10 is two tokens) and lysine/arginine with a number (Lys8,
    Lys-8, lysine 8, Arg10, arginine 10); every one of them is also a residue number, a clone, sample or antibody
    name. A weak form names its label only with (a) label words in its sentence and (b) a tie of its own:
    (a) label words (CTX_V): SILAC (or the name spelled out), isotope(s), 13C/15N, a label state (light, medium,
        intermediate, heavy; not heavy/light chain), label/labelled/labelling (not label-free), incorporation,
        channel(s), multiplicity (not of infection), N-plex, amino acid(s), medium/media, DMEM/RPMI, a mass shift on
        K/R; for a K/R pair also K0/R0 in its list; for a pair or set (not a single token) also a concentration
        anywhere in the sentence ('K8 and R10 were added at 146 and 84 mg/L').
    (b) a tie:
        - a pair: a SILAC token of the other residue in its list ('K8 and R10', 'Arg10;Lys8', 'Lys8 (+8.014 Da) and
          Arg10');
        - a set (glued Lys/Arg words only, both of them): a token of the same residue with another SILAC number in
          its list ('Lys4 and Lys8', 'Lys-4/Lys-8', 'Lys0/Lys8'; not 'lysine 4 and lysine 8', 'Lys 4 and Lys 8' or
          'Lys4 and lysine 8', and bare 'K4 and K8' is not, as keratins K4/K8 are common);
        - an annotation right next to it: a label state before ('heavy R10', 'heavy arginine (R10)', '"heavy" =
          Lysine 8', 'heavy amino acid Lys8'; 'medium' only with a label or amino-acid word, as in 'medium lysine
          (K4)', because 'Medium: R10' is RPMI) or in brackets after ('R10 (heavy)'); a medium or intermediate state
          (before, in brackets after, or 'as medium label') ties Lys4 and Arg6 only, never Lys8 or Arg10 ('SILAC
          intermediate R10 was used.' and 'R10 (medium)' name nothing; 'medium heavy R10' names Arg10 through
          'heavy'); a label word ('labelled with K8',
          'K8R10-labeled', 'Lys8 as heavy label', 'labels Arg10'); a concentration ('146 mg/L Lys8', '100 mg/l K8');
          an isotope unit or mass after it that names the same label ('Lysine 4 [4,4,5,5-D4]', 'Arginine 6 [13C6]',
          'Lys8 (+8.014 Da)').
        A lysine/arginine word alone is no tie: 'H3 lysine K4', 'methylated lysine (K4)' and 'lysine 4 of histone H3'
        are residue numbers.
    Lists: tokens joined by ',', '/', ';', 'and', 'or', brackets, label states, amino-acid words or concentrations
    (at most LIST_GAP characters), skipping bracket groups without a token ('K8 (Cambridge Isotope Laboratories) and
    R10 (Cambridge Isotope Laboratories)'); a list stays at one bracket depth ('K562 (K8R10)' is two lists).
    The mass 10.008 (three decimals, Arg10) needs (a) only.
 4. Negatives veto a form inside its sentence:
    - weak forms: a list with a K/R number no SILAC label has (a residue list: 'K5, K8, K12 and K16', keratins
      K8/K18); a histone, modification or residue-position word (mutation, residue, position, site) before ('H3 K4',
      'H3 at lysine 4', 'H4 lysine K8', 'acetylation at K8', 'methylated lysine (K4)'; also a label list right after
      a histone word: 'histones (Lys8/Arg10)', 'histone H3 (K8/R10)') or after ('lysine 4 of histone H3', 'Lys8
      acetylation', 'Lys4-me3', 'Lys4-trimethylated'); antibody and protein names ('anti-K8', 'keratin K8', 'Fab
      R6', 'R10 heavy chain', 'antibodies R10 and K8'); sample, patient, clone, donor, replicate (and similar) names,
      singular or plural, directly before ('replicate R10', 'Samples K8 and R10'; not 'samples (K8, R10)'); a time
      or unit after ('arginine 6 h', 'R10 min', '10.008 mm'; for the mass 10.008 the only negative); the R6/2 mouse
      line; mTRAQ/dimethyl right before;
    - forms on lysine (Lys4, Lys8; strong or weak): 'and N-termini' (or ',', '/', '&' before N-term, amino terminus,
      α-amine) right after the form is a chemical label ('+4 Da on lysine and N-termini') and vetoes that form
      only: not its list, not a form on arginine ('Lys8 and Arg10 and N-terminal acetylation' names both; 'Arg10 and
      Lys8 and N-terminal acetylation' names Arg10). The text is read from the end of the matched form, so the veto
      misses a form that ends before a closing bracket ('lysine (+4) and N-termini', 'K(+4) and N-termini', 'medium
      lysine (K4) and N-termini') and a second form of the same label that ends earlier: the exact mass 4.0251 in
      '4.025107 (K) and N-termini' and '4.0251 Da on K and N-termini', the isotope name in '13C6 15N2 lysine and
      N-termini'. These name their label (a known limit);
    - strong forms: a time or unit after, and a chemical label reagent anywhere in the sentence (REAGENT: mTRAQ,
      ICPL, dimethyl labels, reductive (di)methylation, Succinyl:, succinic anhydride; 'succinyl labelling' and
      'dimethylation' alone are none), whose Unimod names and mass shifts use the same notation ('mTRAQ D8 (13C6
      15N2)', 'Dimethyl:2H(4)', 'ICPL:2H(4)', '+4 Da on lysine'); also in a sentence that names SILAC labels besides
      the reagent ('SILAC (L-lysine 13C6 15N2, ...) was combined with dimethyl labelling' names nothing).
 5. PTM accessions (ACC_LABEL): PRIDE cuts PSI-MOD names at a comma (MOD:00582, 13C6 15N2 lysine, is stored as
    '6x(13)C'), so a label accession names its label (strong, after the text's names).
 Lys6 (13C6 lysine, K+6.0201) is no label of FASTag's four (v5: other_label); K6/Lys6 only serves as a partner.

PRIDE metadata that is missing, unreadable, not a JSON object, or a JSON without any of title, projectDescription,
sampleProcessingProtocol and dataProcessingProtocol is no metadata: design_labels() returns None (INVALID in c_meta).
"""
import csv, json, os, re, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
TEXT_FIELDS = ("title", "projectDescription", "sampleProcessingProtocol", "dataProcessingProtocol")
TOKEN_LABEL = {("k", 4): "Lys4", ("k", 8): "Lys8", ("r", 6): "Arg6", ("r", 10): "Arg10"}
SILAC_NUM = {"k": (0, 4, 6, 8), "r": (0, 6, 10)}  # numbers a SILAC lysine/arginine carries (K6 = Lys6: partner only)
SHIFT = {"k": (("Lys4", 4.025107), ("Lys6", 6.020129), ("Lys8", 8.014199)),  # Lys6: label words only
         "r": (("Arg6", 6.020129), ("Arg10", 10.008269))}
# 5. Label PTM accessions: PSI-MOD (DiffMono and Origin of PSI-MOD.obo) and Unimod. Label:13C(6) (UNIMOD:188,
# MOD:00544) is Arg6 or Lys6 and names nothing.
ACC_LABEL = {"MOD:00942": "Lys4", "MOD:01331": "Arg6", "MOD:00582": "Lys8", "MOD:00587": "Arg10",
             "UNIMOD:481": "Lys4", "UNIMOD:259": "Lys8", "UNIMOD:267": "Arg10"}
LIST_GAP = 30     # characters between two tokens of one list, bracket groups left out, 3.
BRACKET_MAX = 60  # a bracket group without a token that a list skips ('(Cambridge Isotope Laboratories)'), 3.
ISO_GAP = 24      # characters between two isotope specs of one unit ('13C6, 99%; 15N2'), 2.

DASH = "\\-–‐‑"
STATE = r"(?:light|medium|intermediate|heavy)"
TIE_STATE = r"(?:medium|intermediate|heavy)"  # a state that ties a label token (light is unlabelled)
NOT_CHAIN = r"(?![\s\-]*(?:(?:and|or|/)[\s\-]*(?:heavy|light)[\s\-]*)?chains?\b)"  # heavy/light chain: antibodies
LR = r"(?<![a-z])(?:l-)?(?:lysines?|arginines?|lys|arg)(?![a-z]|-[cn]\b|\s*-\s*(?:free|deficient|depleted|starv))"
LRW = r"(?:l-)?(?:lysines?|arginines?|lys|arg)"  # an amino-acid word inside a tie
AA_WORD = re.compile(r"(?<![a-z])(?:l-)?(lysines?|arginines?|lys|arg)(?![a-z]|-[cn]\b|\s*-\s*(?:free|deficient|"
                     r"depleted|starv))")
CONC = r"\d+(?:[.,]\d+)?\s*(?:(?:mg|µg|μg|ug|g|ng)\s*/\s*(?:l|ml|dl)\b|(?:mm|µm|μm|um)\b)"

# 2. Strong forms (pattern order sets the order of the matches a label reports; isotope units rank 10, masses 50).
STRONG = {
    "Lys4": [r"4,4,5,5[\s\-–‐‑]*d4", r"2h\(4\)", r"(?<![\d.])4\.0251"],
    "Arg6": [],
    "Lys8": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?2\)?", r"¹³c₆[\s\-–]*¹⁵n₂", r"(?<![\d.])8\.014[12]"],
    "Arg10": [r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?4\)?", r"¹³c₆[\s\-–]*¹⁵n₄", r"(?<![\d.])10\.008[23]"],
}
STRONG_RE = {L: [re.compile(p) for p in ps] for L, ps in STRONG.items()}
U = r"(?:(?<![a-z0-9])u[" + DASH + r"]?)"
ISO_SPEC = re.compile(  # one isotope spec: 13C6 (c), U-13C (c, no count), 15N2/15N4 (n), 15N without count (n 'u':
    # uniform, 2 on lysine, 4 on arginine), 14N4 (x), D4 (d)
    r"(?P<c6>" + U + r"?(?<![\d.])(?:13|¹³)\s?c\s?(?:\(\s?6\s?\)|6(?!\d)|6(?=1[45]\s?n)|₆))"
    r"|(?P<cu>" + U + r"(?:13|¹³)c(?![\d₀-₉]|\s?\(?\s?\d))"
    r"|(?P<n>" + U + r"?(?:(?<![\d.])|(?<=c6)|(?<=\(6\)))(?:15|¹⁵)\s?n\s?(?:\(\s?(?P<n1>[24])\s?\)|(?P<n2>[24])(?!\d)|"
    r"(?P<n3>[₂₄])))"
    r"|(?P<nu>" + U + r"?(?<![\d.])(?:15|¹⁵)n(?![\d₀-₉a-z]|\s?\(?\s?\d))"
    r"|(?P<x>(?<![\d.])14\s?n\s?(?:\(\s?(?P<x1>[24])\s?\)|(?P<x2>[24])(?!\d)|(?P<x3>[₂₄]))?(?!\d))"
    r"|(?P<d>(?<![a-z0-9])(?:d|2h|²h)\s?(?:\(\s?4\s?\)|4(?!\d)|₄))")
ISO_FILL = re.compile(r"(?:[\s,;/+&·:" + DASH + r"]|\band\b|\(\s*\d{2,3}(?:[.,]\d+)?\s*%\s*\)|\d{2,3}(?:[.,]\d+)?\s*%|"
                      r"\d{2}\s*[\-–]\s*\d{2,3}\s*%)*")  # between the specs of a unit: separators, 'and', purities
SALT = r"(?:[\s" + DASH + r"·:]*(?:mono|di)?(?:2\s?hcl|hcl|hydrochloride))?"
ISO_AFTER_W = re.compile(SALT + r"[\s" + DASH + r",:·(\[]*(?:4,4,5,5[\s" + DASH + r"]*)?")  # word, then its unit
ISO_BEFORE_W = re.compile(r"[\])]?[\s" + DASH + r"]*(?:(?:labell?ed|labeled|deuterated)[\s" + DASH + r"]+)?"
                          r"(?=(?:l-)?(?:lysines?|arginines?|lys|arg)(?![a-z]|-[cn]\b))")  # unit, then its word
ISO_RES = re.compile(r"\s*\(\s*([kr])\s*\)")  # unit, then '(K)' / '(R)'
# Mass shift on a residue: lysine (+8), Lys4 (+4.0251), K+8, K (4.025107); +10 Da Arg, 4.025107 (K); KR,a:b.
NUM = r"(\d{1,2}(?:\.\d+)?)(?!\d|\.\d)"
MASS_WORD = re.compile(r"(?<![a-z0-9])(?:l-)?(lysine|lys|arginine|arg)(?:[\s\-]?\d{1,2})?\s*[\(\[]?\s*(\+)?\s*" + NUM)
MASS_LETTER = re.compile(r"(?<![a-z0-9.,])([kr])\s*(?:[\(\[:]\s*)?(\+)?" + NUM)
MASS_BEFORE = re.compile(r"(?<![\d.])(\+)?(\d{1,2}(?:\.\d+)?)(?!\d|\.\d)\s*(?:(da\b|daltons?\b)\s*(?:(?:on|at|for|of)\s+)?"
                         r"(?:heavy\s+)?(?:l-)?(lysine|lys|arginine|arg|[kr])(?![a-z0-9]|-[cn]\b)|\(\s*([kr])\s*\))")
MASS_CHANNEL = re.compile(r"(?<![a-z0-9])(kr|rk|k|r),\s*" + NUM + r"(?::" + NUM + r")?")
WEAK_MASS = re.compile(r"(?<![\d.])10\.008(?!\d)")  # Arg10, 3 decimals

# 3. Tokens, label words and ties.
KRT = r"(?<![a-z0-9])[kr]\d{1,2}(?!\d)"
BARE_RUN = re.compile(r"(?<![a-z0-9])(?:[kr]\d{1,3})+(?![a-z0-9]|[.,]\d)")  # K8, R10, K8R10, K0R0, K18
BARE_ONE = re.compile(r"([kr])(\d{1,3})")
AA_TOK = re.compile(r"(?:(?<![a-z0-9])|(?<=lys\d)|(?<=arg\d)|(?<=lys\d\d)|(?<=arg\d\d))(?:l-)?(lysines?|lys|arginines?|arg)[\s\-]?(?:\(?d\)?)?[\s\-]?(\d{1,3})"
                    r"(?!(?!lys|arg)[a-z0-9]|[.,]\d)")  # Lys8, lysine 8, Lys-8, Arg10, arginine 10 (not 'lys 4,4,5,5-d4')
Q = r"[\s\-–‐‑(\[:=“”\"'‘’]*"
CTX_V = re.compile(  # (a) label words
    r"silac|stable[\s\-]+isotope|amino\s+acids?\s+in\s+cell\s+culture|isotop\w*|(?<!\d)13\s?c(?![a-z])|"
    r"(?<!\d)15\s?n(?![a-z])|¹³c|¹⁵n|\b(?:light|medium|media|intermediate|heavy)\b" + NOT_CHAIN + r"|"
    r"\blabel(?:s|l?ed|l?ing)?\b(?![\s\-]*free)|\bincorporat\w*|\bchannels?\b|\bmultiplicity\b(?!\s+of\s+infection)|"
    r"\b\d+[\s\-]?plex\b|\b(?:duplex|triplex)\b|\b(?:dmem|rpmi)\b|\bamino\s+acids?\b")
CONC_RE = re.compile(CONC)  # (a) for a pair or set only: a concentration in the sentence ('added at 146 and 84 mg/L')
FILLER = r"(?:isotopes?|isotopic(?:ally)?|stable|labell?ed|labeled|labels?|silac|amino\s+acids?|states?|conditions?)"
TIE_BEFORE = [  # (b) annotations right before a token; the string ends where the token starts
    ("state", re.compile(r"\b(?:(?:intermediate|heavy)" + NOT_CHAIN + r"(?:" + Q + FILLER + r"){0,2}(?:" + Q +
                         LRW + r")?|medium(?:(?:" + Q + FILLER + r"){1,2}(?:" + Q + LRW + r")?|(?:" + Q + FILLER +
                         r"){0,2}" + Q + LRW + r"))" + Q + r"$")),
    ("label word", re.compile(r"\blabel(?:l?ed|l?ing)\s+(?:with|using|by)\s+(?:(?:the|a)\s+)?(?:" + TIE_STATE + r"[\s\-]+)?"
                              r"(?:" + FILLER + r"\s+){0,2}(?:" + LRW + r")?" + Q + r"$|\blabels?\s*[:=]?\s*$")),
    ("concentration", re.compile(CONC + r"\s*(?:of\s+)?(?:" + LRW + Q + r")?$")),
]
TIE_AFTER = [  # (b) annotations right after a token
    ("state", re.compile(r"^\s*\(\s*[“”\"'‘’]?" + TIE_STATE + r"[“”\"'‘’]?\s*\)|^\s*as\s+(?:(?:the|a)\s+)?(?:" + TIE_STATE +
                         r"\s+)?(?:silac\s+)?labels?\b")),
    ("label word", re.compile(r"^[\s" + DASH + r"]*(?:labell?(?:ed|ing)|labeled|labels?)\b(?![\s\-]*free)")),
    ("concentration", re.compile(r"^\s*[(\[,:]?\s*(?:at\s+)?" + CONC)),
]
TIE_AFTER_ISO = re.compile(r"^\s*[(\[]?\s*(?:4,4,5,5[\s" + DASH + r"]*)?")  # then an isotope unit of the same label
TIE_AFTER_MASS = re.compile(r"^\s*[(\[]?\s*(\+)?\s*" + NUM + r"\s*(da\b|daltons?\b)?")  # a mass of the same label
GAP_RE = re.compile(r"(?:[\s,/:;&+()\[\]{}'\"“”‘’=\-–]|\band\b|\bor\b|\bvs\b\.?|\bversus\b|\b" + STATE + r"\b|"
                    + LR + r"|" + CONC + r")*")
BRACKET_GROUP = re.compile(r"[(\[][^()\[\]]{0,%d}[)\]]" % BRACKET_MAX)

# 4. Negatives: before (the sentence up to the form or list) and after (from its end); REAGENT: the whole sentence.
PTM = (r"(?:mono|di|tri)?(?:acetyl|methyl|ubiquit|ubiquityl|sumoyl|phosphoryl|crotonyl|succinyl|lactyl|hydroxyl)"
       r"(?!\w*om(?:es?|ics)\b)\w*")  # not an -ome word ('K8/R10 ubiquitylome')
HIST = r"(?:histones?\s+)?(?:h[1-4]|h2[ab]|h1\.\d|h3\.[1-3]|histones?)"
SAMPLE = (r"samples?|replicates?|reps?|runs?|fractions?|patients?|donors?|subjects?|individuals?|participants?|"
          r"clones?|lines?|strains?|isolates?|mice|mouse|animals?|batch(?:es)?|plates?|wells?|tubes?|lanes?|slides?|"
          r"days?|weeks?|biops(?:y|ies)|specimens?")
NEG_BEFORE = [
    ("antibody/protein name", re.compile(r"\b(?:anti|keratins?|cytokeratins?|krt|antibod(?:y|ies)|mabs?|fabs?|scfvs?|"
                                         r"nanobod(?:y|ies)|igg\d?|hybridomas?|clones?)\W{0,3}$")),
    ("sample name", re.compile(r"\b(?:" + SAMPLE + r")\s*(?:#|no\.?|nr\.?|:)?\s*$")),
    ("histone/residue position", re.compile(r"(?:\b" + HIST + r"\W{0,3}(?:(?:at|on|of)\s+)?|\b" + PTM +
                                            r"\s+(?:(?:at|of|on)\s+)?|\b(?:mutat\w*|mutants?|residues?|positions?|"
                                            r"sites?|substitut\w*)\s+(?:(?:at|of|on)\s+)?)(?:" + LRW +
                                            r"[\s(\[]{0,3})?$")),
    ("reagent", re.compile(r"\b(?:mtraq|dimethyl)\W{0,3}$")),
]
NEG_AFTER = [
    ("chemical label", re.compile(r"^\s*(?:and|,|/|&)\s*(?:the\s+|free\s+)?(?:peptide\s+|protein\s+)?(?:n[\s\-]?term|"
                                  r"amino[\s\-]?termin|α-amin)")),  # '+4 Da on lysine and N-termini'
    ("time/unit", re.compile(r"^\s*(?:h|hrs?|hours?|min|mins|minutes?|secs?|seconds?|d|days?|wks?|weeks?|months?|"
                             r"s|mm|µm|μm|um|cm|nm|ml|µl|μl|ul|mg|µg|μg|ug|ng|g|kda|°c?|%|percent|ppm|[mµμn]?mol)(?![a-z0-9\-])")),
    ("antibody/protein name", re.compile(r"^[\s,\-]*(?:(?:heavy|light)[\s\-]*(?:(?:and|or|/)[\s\-]*(?:heavy|light)"
                                         r"[\s\-]*)?chains?\b|chains?\b|antibod|mabs?\b|fabs?\b|igg)")),
    ("mouse line", re.compile(r"^(?:/2\b|\s*(?:mice|mouse|transgenic)\b)")),
    ("histone/residue position", re.compile(r"^(?:\s*(?:of|on|in)\s+(?:the\s+)?(?:histones?|h[1-4]|h2[ab])\b|"
                                            r"[\s\-]*(?:(?:were|was|are|is|being)\s+)?(?:" + PTM +
                                            r"|(?:me[1-3]|ac|ph|ub|cr)\b|sites?\b|residues?\b))")),
]
NOT_CHEM = tuple(n for n, _ in NEG_AFTER if n != "chemical label")  # 'chemical label' vetoes a form on lysine only,
# right after that form; never a list or a form on arginine ('Lys8 and Arg10 and N-terminal acetylation' is named)
REAGENT = re.compile(r"\bmtraq|\bicpl|\bdimethyl(?=\s*[:(]|[\s\-]*label|[\s\-]*tag)|" + STATE + r"[\s\-]+dimethyl|"
                     r"reductive\s+(?:di)?methyl|\bsuccinyl\s*:|succinic\s+anhydride")
CAND = re.compile(r"silac|isotop|(?<!\d)13\s?c(?![a-z])|(?<!\d)15\s?n(?![a-z])|¹³c|¹⁵n|" + LR)  # sentences mode

ABBREV = {"e.g", "i.e", "cf", "ca", "approx", "appr", "vs", "fig", "figs", "no", "nos", "nr", "cat", "ref", "refs",
          "resp", "conc", "vol", "sp", "spp", "var", "subsp", "suppl", "eq", "ver", "st", "pp", "dr", "prof"}
ABBREV_CASE = {"al", "wt", "inc", "ltd", "co", "corp"}  # end a sentence before an upper-case word, like one letter
OPEN, CLOSE = "([{", ")]}"


def _lower(t):
    """t in lower case, one character for one (positions stay valid)."""
    low = t.lower()
    return low if len(low) == len(t) else "".join(c.lower() if len(c.lower()) == 1 else c for c in t)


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


def sentence_spans(txt, pieces=None, case=None):
    """Sentences of the lower-case txt as (start, end): each piece (start, end) apart (default: all of txt); within one,
    a sentence ends at a line break, or at ';', '.', '!' or '?' followed by white space, unless inside matched
    brackets. A '.' after an ABBREV word ends none; after a single letter or an ABBREV_CASE word it ends one only when
    case (txt as written, same length) shows an upper-case letter next. A sentence that starts lower-case is still a
    sentence (PRIDE text often does): when in doubt the rule splits, which can lose context but never lends it."""
    if case is not None and len(case) != len(txt): case = None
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
                if k + 1 < lb and not txt[k + 1].isspace(): continue
                if ch == ".":
                    before = txt[s:k]
                    word = re.search(r"(?<![a-z])([a-z]+(?:\.[a-z]+)*)$", before)
                    w = word.group(1) if word else None
                    if w in ABBREV: continue
                    if w in ABBREV_CASE or re.search(r"(?:^|(?<=[\s(\[\"'“‘]))[a-z]$", before):  # E. coli, not °C.
                        nxt = re.match(r"\s*(\S)", case[k + 1:lb]) if case else None
                        if not (nxt and nxt.group(1).isupper()): continue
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


def _exact(num):
    return re.fullmatch(r"\d+\.\d{3,}", num) is not None


def _mass_forms(sent):
    """Mass shifts tied to a residue: [(start, end, label or 'Lys6', matched)] (2.). Residue, then mass (MASS_WORD,
    MASS_LETTER): '+' or three decimals. Mass, then residue (MASS_BEFORE): 'Da'/'dalton(s)' before a residue word or
    K/R, any number; or three decimals right before '(K)'/'(R)'; '+' (group 1) does not count. A DIA-NN channel
    (MASS_CHANNEL): three decimals."""
    out = []

    def add(m, res, num, ok):
        L = _shift_label(res, num) if ok else None
        if L: out.append((m.start(), m.end(), L, m.group(0)))

    for m in MASS_WORD.finditer(sent): add(m, m.group(1), m.group(3), m.group(2) or _exact(m.group(3)))
    for m in MASS_LETTER.finditer(sent): add(m, m.group(1), m.group(3), m.group(2) or _exact(m.group(3)))
    for m in MASS_BEFORE.finditer(sent): add(m, m.group(4) or m.group(5), m.group(2), m.group(3) or _exact(m.group(2)))
    for m in MASS_CHANNEL.finditer(sent):
        for res, num in zip(m.group(1), (m.group(2), m.group(3))):
            if num: add(m, res, num, _exact(num))
    return out


def _count(ch):
    return {"₂": 2, "₄": 4}.get(ch) or int(ch)


def _iso_units(sent):
    """Isotope units of a sentence: [dict(s, e, run, c, n, x, d)] (2.). Specs at most ISO_GAP apart with ISO_FILL
    between form a run (run: its start); a run splits into units where an element (C; N, 15N or 14N; D) comes again
    ('13C6 15N2 and 13C6 15N4' is two units). Values: c 6; n 2, 4 or 'u' (U-15N); x 2, 4 or 0; d 4."""
    units, cur, last, run = [], None, None, None
    for m in ISO_SPEC.finditer(sent):
        g = m.lastgroup
        if g in ("c6", "cu"): el, val = "c", 6
        elif g == "nu": el, val = "n", "u"
        elif g == "n": el, val = "n", _count(m.group("n1") or m.group("n2") or m.group("n3"))
        elif g == "x": el, val = "x", _count(m.group("x1") or m.group("x2") or m.group("x3") or "0")
        else: el, val = "d", 4
        joined = last is not None and m.start() - last <= ISO_GAP and ISO_FILL.fullmatch(sent, last, m.start())
        if not joined: run = m.start()
        if not joined or el in cur or (el in "nx" and ("n" in cur or "x" in cur)):
            cur = dict(s=m.start(), run=run); units.append(cur)
        cur[el] = val; cur["e"] = last = m.end()
    return units


def _unit_label(u, res):
    """The label of an isotope unit on residue res ('k', 'r', or None without an amino acid): one of LABELS or None."""
    c, n, x, d = u.get("c"), u.get("n"), u.get("x"), u.get("d")
    if d: return "Lys4" if res == "k" and not c and not n else None
    if not c: return None
    if n:
        n = {"k": 2, "r": 4}.get(res) if n == "u" else n
        L = {2: "Lys8", 4: "Arg10"}.get(n)
        return L if L and res in (None, "k" if L == "Lys8" else "r") else None
    if res == "r" or (res is None and x == 4): return "Arg6"
    return None  # 13C6 alone on lysine: Lys6, no label of the four


def _iso_forms(sent):
    """Isotope units that name a label (2.): [(start, end, label, matched, rank)]; rank 10 when tied to an amino acid,
    11 alone. A unit right after a lysine/arginine word belongs to it; else to the word right after it (a closing
    bracket between only when the run opened with one), else to a following '(K)'/'(R)'."""
    # 'Arg10', 'lysine 8': the number says the label, and a unit on it must agree ('13C6-Arg10' names nothing)
    numbered = {m.start(): ("Lys" if m.group(1)[0] == "l" else "Arg") + m.group(2) for m in AA_TOK.finditer(sent)}
    words = [(m.start(), m.end(), "k" if m.group(1)[0] == "l" else "r") for m in AA_WORD.finditer(sent)]
    out = []
    for u in _iso_units(sent):
        res, a, b, at = None, u["s"], u["e"], None
        for ws, we, r in words:
            m = ISO_AFTER_W.match(sent, we)
            if m and m.end() == u["s"]:
                res, a, at = r, ws, ws
                break
        if res is None:
            m = ISO_BEFORE_W.match(sent, u["e"])
            if m and (sent[u["e"]:m.end()].strip()[:1] not in (")", "]") or sent[u["run"] - 1:u["run"]] in ("(", "[")):
                w = next((x for x in words if x[0] == m.end()), None)
                if w: res, b, at = w[2], w[1], w[0]
        if res is None:
            m = ISO_RES.match(sent, u["e"])
            if m: res, b = m.group(1), m.end()
        L = _unit_label(u, res)
        if L and numbered.get(at, L) == L:
            out.append((a, b, L, sent[a:b], 10 if res else 11))
    return out


def _tokens(sent):
    """K/R tokens of a sentence in text order: [start, end, residue, number, form ('bare' K8, 'glued' Lys8 or Lys-8,
    'spelled' lysine 8)]."""
    toks = []
    for m in BARE_RUN.finditer(sent):
        for t in BARE_ONE.finditer(m.group(0)):
            toks.append((m.start() + t.start(), m.start() + t.end(), t.group(1), int(t.group(2)), "bare"))
    for m in AA_TOK.finditer(sent):
        glued = m.group(1) in ("lys", "arg") and not re.search(r"\s", m.group(0))
        toks.append((m.start(), m.end(), "k" if m.group(1).startswith("l") else "r", int(m.group(2)),
                     "glued" if glued else "spelled"))
    return sorted(toks)


def _gap_ok(gap):
    """Two tokens with this text between are one list (3.): bracket groups without a token are left out; the rest
    keeps the bracket depth (closes, then opens: ') and arginine ('), is at most LIST_GAP long and is GAP_RE."""
    g = BRACKET_GROUP.sub(" ", gap)
    opens = [i for i, ch in enumerate(g) if ch in "(["]
    closes = [i for i, ch in enumerate(g) if ch in ")]"]
    if len(opens) != len(closes) or (opens and min(opens) < max(closes)): return False
    return len(g) <= LIST_GAP and GAP_RE.fullmatch(g) is not None


def _lists(sent, toks):
    """Groups of token indices joined by list separators (_gap_ok())."""
    groups = []
    for i, t in enumerate(toks):
        if i and toks[i - 1][1] <= t[0] and _gap_ok(sent[toks[i - 1][1]:t[0]]): groups[-1].append(i)
        else: groups.append([i])
    return groups


def _tie(sent, t, silac):
    """(b) for token t ([start, end, residue, number, form]) among the SILAC tokens of its list: a text, or None."""
    s, e, res, num, form = t
    o = min((x for x in silac if x[2] != res), key=lambda x: abs(x[0] - s), default=None)
    if o: return "pair:" + sent[o[0]:o[1]]  # a K/R pair
    if form == "glued":
        o = next((x for x in silac if x[2] == res and x[3] != num and x[4] == "glued"), None)
        if o: return "set:" + sent[o[0]:o[1]]
    L, before, after = TOKEN_LABEL[(res, num)], sent[max(0, s - 60):s], sent[e:e + 60]
    for (name, rx), is_after in [(x, False) for x in TIE_BEFORE] + [(x, True) for x in TIE_AFTER]:
        m = rx.match(after) if is_after else rx.search(before)
        if not m: continue
        if name == "state" and re.search(r"medium|intermediate", m.group(0)) and L in ("Lys8", "Arg10"):
            continue  # a medium state names Lys4/Arg6
        if name == "label word" and is_after and form == "bare" and not re.match(r"[" + DASH + "]", after):
            continue  # 'K8-labelled' ties, 'K8 labelling' (keratin 8 immunolabelling) does not
        return f"{name}:{m.group(0).strip()}"
    m = TIE_AFTER_ISO.match(after)
    u = next((u for u in _iso_units(after) if u["s"] == m.end()), None)
    if u and _unit_label(u, res) == L: return "isotope:" + after[u["s"]:u["e"]]
    m = TIE_AFTER_MASS.match(after)
    if m and (m.group(1) or m.group(3) or _exact(m.group(2))) and _shift_label(res, m.group(2)) == L:
        return "mass:" + m.group(0).strip()
    return None


def sentence_forms(sent):
    """Every label form of one lower-case sentence with the rule's verdict: dicts s, e (in sent), label, kind
    ('strong'/'weak'), rank (strong pattern index, 10/11 isotope unit, 50 mass shift, 100 weak), matched, context,
    verdict ('named', 'veto: <negative>', 'no label words' or 'no tie')."""
    out = []
    reagent = REAGENT.search(sent)

    def strong(s, e, L, rank, matched):
        after = ("time/unit", "chemical label") if L in ("Lys4", "Lys8") else ("time/unit",)
        v = ("reagent" if reagent else None) or _neg(NEG_AFTER, sent[e:], after)
        out.append(dict(s=s, e=e, label=L, kind="strong", rank=rank, matched=matched,
                        context=("reagent:" + reagent.group(0)) if reagent else "-",
                        verdict="veto: " + v if v else "named"))

    for L in LABELS:
        for i, rx in enumerate(STRONG_RE[L]):
            for m in rx.finditer(sent): strong(m.start(), m.end(), L, i, m.group(0))
    for s, e, L, matched, rank in _iso_forms(sent): strong(s, e, L, rank, matched)
    masses = _mass_forms(sent)
    for s, e, L, matched in masses:
        if L in LABELS: strong(s, e, L, 50, matched)
    cm = CTX_V.search(sent)
    ctx = cm.group(0) if cm else (masses[0][3] if masses else None)
    conc = CONC_RE.search(sent)
    toks = _tokens(sent)
    for grp in _lists(sent, toks):
        mem = [toks[i] for i in grp]
        ls, le = mem[0][0], mem[-1][1]
        silac = [t for t in mem if t[3] in SILAC_NUM[t[2]]]
        if len(silac) < len(mem): lveto = "residue list"
        else: lveto = _neg(NEG_BEFORE, sent[:ls]) or _neg(NEG_AFTER, sent[le:], NOT_CHEM)
        k0 = ("light K0/R0" if {t[2] for t in silac} == {"k", "r"} and any(t[3] == 0 for t in silac) else None)
        for t in mem:
            L = TOKEN_LABEL.get((t[2], t[3]))
            if not L: continue
            s, e = t[0], t[1]
            v = lveto or _neg(NEG_BEFORE, sent[:s]) or _neg(NEG_AFTER, sent[e:], None if t[2] == "k" else NOT_CHEM)
            b = None if v else _tie(sent, t, silac)
            a = ctx or k0 or (conc.group(0) if conc and b and b.startswith(("pair:", "set:")) else None)
            verdict = ("veto: " + v if v else "no label words" if not a else "no tie" if not b else "named")
            out.append(dict(s=s, e=e, label=L, kind="weak", rank=100, matched=sent[s:e],
                            context=f"{a or '-'} | {b or '-'}", verdict=verdict))
    for m in WEAK_MASS.finditer(sent):
        v = _neg(NEG_AFTER, sent[m.end():], ("time/unit",))
        out.append(dict(s=m.start(), e=m.end(), label="Arg10", kind="weak", rank=100, matched=m.group(0),
                        context=f"{ctx or '-'} | mass", verdict="veto: " + v if v else "named" if ctx
                        else "no label words"))
    seen = set()  # one form per label and span (an isotope pattern and its unit can match the same text)
    return [f for f in out if not ((f["label"], f["s"], f["e"]) in seen or seen.add((f["label"], f["s"], f["e"])))]


def all_forms(txt, pieces=None, case=None):
    """sentence_forms() over every sentence of the lower-case txt (case: txt as written, for sentence ends); s/e are
    made absolute and 'sent' holds the sentence span."""
    out = []
    for a, b in sentence_spans(txt, pieces, case):
        for f in sentence_forms(txt[a:b]):
            f["s"] += a; f["e"] += a; f["sent"] = (a, b); out.append(f)
    return out


def design_matches(txt, pieces=None):
    """Every label name in metadata text (as written or lower-case): {label: [dict(kind, matched, context, snippet)]}
    (named labels only; strong forms first, in pattern order, then isotope units, mass shifts and weak forms, each in
    text order). pieces: (start, end) of the fields, which sentences never cross (default: txt is one field)."""
    low = _lower(txt)
    named = [f for f in all_forms(low, pieces, txt) if f["verdict"] == "named"]
    out = {}
    for L in LABELS:
        for f in sorted((f for f in named if f["label"] == L), key=lambda f: (f["rank"], f["s"])):
            out.setdefault(L, []).append(dict(kind=f["kind"], matched=f["matched"], context=f["context"],
                                              snippet=re.sub(r"\s+", " ", low[max(0, f["s"] - 40):f["e"] + 40])))
    return out


def _pieces(d):
    """The metadata text as fields: (name, text), the four text fields, then each identified PTM name."""
    ptm = [(str(x.get("name") or "") if isinstance(x, dict) else "") for x in (d.get("identifiedPTMStrings") or [])]
    return [(k, str(d.get(k, ""))) for k in TEXT_FIELDS] + [("ptm", x) for x in (ptm or [""])]


def _accessions(d):
    """The label PTM accessions (5.): [(label, accession, name)]."""
    out = []
    for x in d.get("identifiedPTMStrings") or []:
        if isinstance(x, dict):
            acc = str(x.get("accession") or "").strip().upper()
            if acc in ACC_LABEL: out.append((ACC_LABEL[acc], acc, str(x.get("name") or "")))
    return out


def text_of(d):
    return " ".join(t for _, t in _pieces(d)).lower()


def _load(meta_path):
    """The metadata as (txt, orig, pieces, names, accessions), or None when there is no usable metadata."""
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
    return _lower(orig), orig, spans, names, _accessions(d)


def design_labels(meta_path):
    """The labels a project's PRIDE metadata names, with their matches; None when there is no usable metadata: the file
    is missing or unreadable, is not a JSON object, or has none of TEXT_FIELDS filled (e.g. a PRIDE error reply).
    Label PTM accessions (5.) come after the text's matches."""
    m = _load(meta_path)
    if m is None: return None
    out = design_matches(m[1], m[2])
    for L, acc, name in m[4]:
        out.setdefault(L, []).append(dict(kind="strong", matched=acc, context="PTM accession", snippet=f"{acc} {name}"))
    return {L: out[L] for L in LABELS if L in out}


def sentence_rows(pxd, meta_path):
    """Rows of the 'sentences' mode for one PXD: every label form with its verdict and its sentence, every label PTM
    accession, and every sentence with SILAC words (CAND) but no label form."""
    m = _load(meta_path)
    if m is None:
        return [dict(pxd=pxd, field="-", label="-", kind="-", matched="-", verdict="no usable metadata", context="-",
                     sentence="-")]
    txt, orig, spans, names, accs = m

    def field(pos):
        return next(n for (a, b), n in zip(spans, names) if a <= pos < b + 1)

    def show(a, b):
        return re.sub(r"\s+", " ", orig[a:b])

    keyed, has_form = [], set()
    for f in all_forms(txt, spans, orig):
        has_form.add(f["sent"])
        keyed.append(((f["s"], f["rank"]), dict(pxd=pxd, field=field(f["s"]), label=f["label"], kind=f["kind"],
                                                  matched=f["matched"], verdict=f["verdict"], context=f["context"],
                                                  sentence=show(*f["sent"]))))
    for a, b in sentence_spans(txt, spans, orig):
        c = None if (a, b) in has_form else CAND.search(txt, a, b)
        if c:
            keyed.append(((a, -1), dict(pxd=pxd, field=field(a), label="-", kind="-", matched=c.group(0),
                                        verdict="no label form", context="SILAC words", sentence=show(a, b))))
    rows = [r for _, r in sorted(keyed, key=lambda x: x[0])]
    for L, acc, name in accs:
        rows.append(dict(pxd=pxd, field="ptm", label=L, kind="strong", matched=acc, verdict="named",
                         context="PTM accession", sentence=f"{acc} {name}"))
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
