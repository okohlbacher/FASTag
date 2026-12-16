"""silac-next (v6 development): truth variants on a frozen per-run truth table (v3, v4 or v5 format).

Usage: python3 -I truth_v6.py IN_TSV META_DIR MODE OUT_TSV [PATCH]
MODE:
  asis     the table unchanged (v5 rule for the v5 set)
  v5       older tables brought to the v5 rule where the table can tell: (v5-b) a T1 run whose search names no
           label ('labels seen: none') -> tier no_label_search, every label ambiguous; PATCH (optional) 'pxd' rows: every
           label of those PXDs ambiguous (v5-a TMT+label cases that need the search files to resolve)
  c_meta   v5, then (v6-c) in a T1 run, a label the run's search could not see is 'unseen' (ambiguous, not scored)
           when the project's PRIDE metadata names it (design_labels()); else absent as before
  c_strict v5, then every label a T1 run's search could not see is 'unseen'
The design column is recomputed: light-only (every label absent), labelled designs as before, else unresolved.
"""
import csv, json, os, re, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")

# Mentions of a label in PRIDE project text (title, description, protocols, PTM names), case-insensitive.
PAT = {
    "Lys4": [r"\blys(?:ine)?[\s-]?(?:\(?d\)?)?4\b", r"\bk\+?4\b", r"4,4,5,5[\s\-–]*d4", r"\blys(?:ine)?[\s-]*d4\b",
             r"\bd4[\s-]*lys", r"2h\(?4\)?", r"\bk4\s*,\s*r6\b"],
    "Arg6": [r"\barg(?:inine)?[\s-]?6\b", r"\br\+?6\b", r"13c\(?6\)?\)?\s*\(r\)",
             r"\barg(?:inine)?\s*[\[(]?\s*13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*1[45]n)",
             r"13c\s*\(?6\)?\s*[\])]?(?![\s,/\-]*15n)[\s,/\-]*(?:14n\s*\(?4\)?)?[\s,/\-]*(?:l-)?arg"],
    "Lys8": [r"\blys(?:ine)?[\s-]?8\b", r"\bk\+?8\b", r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?2\)?", r"¹³c₆[\s\-–]*¹⁵n₂",
             r"8\.0142", r"\bk8\s*r10\b", r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?lys",
             r"lys\w*[\s\-]*u?13c6?[\s,\-]*u?15n2"],
    "Arg10": [r"\barg(?:inine)?[\s-]?10\b", r"\br\+?10\b", r"13c\s*\(?6\)?[\s,/\-]*15\s*n\s*\(?4\)?", r"¹³c₆[\s\-–]*¹⁵n₄",
              r"10\.008", r"\bk8\s*r10\b", r"u-?13c\w*[\s,\-]*u?-?15n\w*[\s,\-]*(?:l-)?arg",
              r"arg\w*[\s\-]*u?13c6?[\s,\-]*u?15n4"],
}


def design_labels(meta_path):
    if not os.path.exists(meta_path): return None
    d = json.load(open(meta_path))
    txt = " ".join(str(d.get(k, "")) for k in ("title", "projectDescription", "sampleProcessingProtocol", "dataProcessingProtocol"))
    txt += " " + " ".join(x.get("name", "") for x in (d.get("identifiedPTMStrings") or []))
    txt = txt.lower()
    return {L for L, ps in PAT.items() if any(re.search(p, txt) for p in ps)}


def seen_of(source):
    m = re.search(r"labels seen: ([^)]*)\)", source or "")
    if not m: return None
    return set() if m.group(1) == "none" else set(m.group(1).split("+"))


def design(row):
    t = [row[f"truth_{L}"] for L in LABELS]
    if row["tier"] in ("no_search", "no_label_search", "other_label"): return row["design"]
    if all(x == "absent" for x in t): return "light-only"
    pres = [L for L in LABELS if row[f"truth_{L}"] == "present"]
    if pres and all(row[f"truth_{L}"] in ("present", "absent") for L in LABELS):
        return "single-label" if len(pres) == 1 else "mixed"
    return "unresolved"


def main():
    inp, meta, mode, out = sys.argv[1:5]
    patch = set(open(sys.argv[5]).read().split()) if len(sys.argv) > 5 else set()
    rows = list(csv.DictReader(open(inp), delimiter="\t"))
    log = []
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
            named = design_labels(os.path.join(meta, r["pxd"] + ".json")) if mode == "c_meta" else set(LABELS)
            for L in LABELS:
                if L not in seen and r[f"truth_{L}"] == "absent" and (named is None or L in named):
                    r[f"truth_{L}"] = "unseen"
                    log.append((r["pxd"], r["file"], f"{L} unseen (search saw {'+'.join(sorted(seen))})"))
        r["design"] = design(r)
    with open(out, "w") as f:
        w = csv.DictWriter(f, list(rows[0]), delimiter="\t"); w.writeheader(); w.writerows(rows)
    with open(out + ".log", "w") as f:
        for x in log: f.write("\t".join(x) + "\n")
    print(f"{out}: {len(rows)} runs, {len(log)} changes")


if __name__ == "__main__":
    main()
