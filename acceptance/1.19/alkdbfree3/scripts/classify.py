#!/usr/bin/env python3
"""Mechanical truth prescreen of the held-out pool from the PRIDE record text only (sample and data processing
protocols). One class per project: CAM, PROP, NEM, MMTS, IAC, NONE; MIXED when two reagent classes are stated;
OUT for DIA / targeted / top-down / crosslink-only / no statement; d0/d5 NEM and NEM used only as an enzyme
inhibitor are OUT. Writes candidates.tsv with the class, the rule that fired and a verbatim quote (<= 30 words).
usage: classify.py <pool.tsv> <records dir> <out.tsv>"""
import csv, json, re, sys
from pathlib import Path

R = {
    "CAM": re.compile(r"iodoacetamide|chloroacetamide|\bIAA\b|\bCAA\b|\bIAM\b", re.I),
    "PROP": re.compile(r"(alkylat\w*|block\w*|cap\w*)[^.;]{0,60}\bacrylamide\b|\bacrylamide\b[^.;]{0,40}(alkylat\w*|cysteine)|propionamide \(c\)|propionamide[^.;]{0,30}(fixed|static)", re.I),
    "NEM": re.compile(r"(alkylat\w*|block\w*)[^.;]{0,60}(n-ethylmaleimide|\bNEM\b)|(n-ethylmaleimide|\bNEM\b)[^.;]{0,60}(alkylat\w*|fixed modification|static modification)", re.I),
    "MMTS": re.compile(r"methyl[ -]?methane ?thiosulfonate|\bMMTS\b", re.I),
    "IAC": re.compile(r"iodoacetic acid|\biodoacetate\b", re.I),
    "NONE": re.compile(r"(without|no|not)( any)? (reduction (and|or) alkylation|alkylation)|not (been )?(reduced (and|or) )?alkylated|were not alkylated|non-?alkylated|no cysteine alkylation", re.I),
}
OUTPAT = re.compile(r"\bDIA\b|data[- ]independent|SWATH|\bPRM\b|\bSRM\b|\bMRM\b|top[- ]down|intact protein|d5[- ]?NEM|d\(5\)", re.I)
NOFIX = re.compile(r"no fixed modifications?|fixed modifications?:? *(none|were not|was not)|without (any )?fixed modification|fixed modification[^.;]{0,20}\bnone\b", re.I)
DIGEST = re.compile(r"trypsin|digest|elut\w* (peptides|from)|immunoprecipitat|HLA|MHC", re.I)
HLA = re.compile(r"HLA|MHC|immunopeptid|ligandom", re.I)
REDALK = re.compile(r"alkylat|reduc|carbamidomethyl|iodoacet|chloroacet|\bDTT\b|\bTCEP\b|dithiothreitol|mercaptoethanol", re.I)
MODSENT = re.compile(r"(variable|dynamic|static|fixed)[^.;]{0,40}modification|modifications?[^.;]{0,60}(oxidation|oxidized|deamidat|phospho)", re.I)
CALK = re.compile(r"carbamidomethyl|propionamide|ethylmaleimide|\bNEM\b|methylthio|carboxymethyl|alkylat", re.I)
NEM_INHIB = re.compile(r"(\d+\s*m?M\s*(N-ethylmaleimide|NEM)\b[^.;]{0,40}(inhibitor|protease|lysis|buffer))|(lysis|buffer)[^.;]{0,80}(N-ethylmaleimide|\bNEM\b)", re.I)


def quote(text, m):
    a = text.rfind(".", 0, m.start()) + 1
    b = text.find(".", m.end())
    words = text[a:b if b > 0 else len(text)].split()
    return " ".join(words[:30])


def main():
    pool = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
    rec = Path(sys.argv[2])
    out = open(sys.argv[3], "w")
    out.write("pxd\tclass\trule\tquote\tinstruments\ttitle\n")
    for p in pool:
        f = rec / f"{p['pxd']}.json"
        if not f.exists():
            continue
        try:
            d = json.loads(f.read_text())
        except Exception:
            continue
        sp = (d.get("sampleProcessingProtocol") or "")
        dp = (d.get("dataProcessingProtocol") or "")
        text = sp + " " + dp
        cls, rule, q = None, "", ""
        hits = {}
        for c, rx in R.items():
            m = rx.search(text)
            if m:
                hits[c] = m
        if "NEM" in hits and NEM_INHIB.search(text) and not re.search(r"alkylat\w*[^.;]{0,60}(N-ethylmaleimide|\bNEM\b)", text, re.I):
            hits.pop("NEM")
        reag = [c for c in hits if c != "NONE"]
        if OUTPAT.search(text):
            cls, rule = "OUT", "dia_targeted_topdown_or_d5"
        elif "NONE" in hits and not reag:
            cls, rule, q = "NONE", "explicit_none", quote(text, hits["NONE"])
        elif len(reag) == 1:
            cls = reag[0]
            rule = "single_reagent"
            q = quote(text, hits[cls])
        elif len(reag) > 1:
            # acrylamide gel + IAA in-gel is CAM by protocol, but propionamide artefacts: OUT of PROP and CAM
            cls, rule = "MIXED", "+".join(sorted(reag))
            q = " | ".join(quote(text, hits[c]) for c in sorted(reag))
        elif NOFIX.search(dp) and DIGEST.search(sp) and not re.search(r"alkylat|carbamidomethyl|reduc", text, re.I):
            # grade B (as PREREG-alknodb): a complete preparation without any reduction / alkylation step and a
            # search stated to use no fixed modification
            m = NOFIX.search(dp)
            cls, rule, q = "NONE", "grade_B_no_step_no_fixed_mod", quote(dp, m)
        elif (HLA.search(text + " " + (d.get("title") or "")) and not REDALK.search(text)
              and MODSENT.search(dp) and not CALK.search(dp)):
            # grade C: an immunopeptidome (HLA / MHC peptides eluted, not digested) whose protocol has no reduction
            # or alkylation step and whose search names its modifications without any cysteine alkylation
            m = MODSENT.search(dp)
            cls, rule, q = "NONE", "grade_C_immunopeptidome_no_step", quote(dp, m)
        else:
            cls, rule = "OUT", "no_statement"
        out.write("\t".join([p["pxd"], cls, rule, q.replace("\t", " "), p["instruments"], p["title"]]) + "\n")


if __name__ == "__main__":
    main()
