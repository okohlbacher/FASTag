#!/usr/bin/env python3
"""PREREG-recon-loc-detail and PREREG-recon-loc-neutral-loss scorer (acceptance/1.22), DRAFT. Standard library.

usage: score.py runs.tsv WORKDIR result.json
       score.py --thresholds        (check thresholds.tsv and print the values in use; run.sh does, before any job)

Unit (development, output/wave-2026-12-02/f5-followups/eval_fu.py): a DET -recon_out row whose gap is a
phosphorylation (|delta_mass - 79.96633| <= 0.01, or, with the run's N-terminal label, |delta_mass - label -
79.96633| <= 0.01) and that has a site; one per (spectrum, peptide, region); a spectrum's first in file order. Its
NL call is the NL row at the same index (N7 asserts the same rows). Site index (0-based in the peptide) =
loc_site position - pep_start; region is inclusive and 0-based.
Truth (independent of FASTag), per (run, scan):
  msms     MaxQuant msms.txt of the run: Reverse != '+', PEP <= 0.01, exactly one phospho in 'Modified sequence',
           site = argmax of 'Phospho (STY) Probabilities' (the string's letters must equal 'Sequence'), confident at
           >= 0.75 (tier 0.99 reported), no other modification inside the region. Conflicting PSMs of one scan drop.
  library  TSV run, scan, peptide, site (0-based)[, other_mods] from the authors' own identification of the
           synthetic runs (prepared by ny_truth.py after the freeze tag since r3e, hashed in the amendment file the
           runner checks); the site is the synthesis site. The development dry run converts Sage PSMs to this
           format (dev_truth_sage.py).
Evaluable: truth peptide = placement peptide (I = L) and truth site inside the region.
Development dry run (PREREG-recon-loc-detail §8.2): RECON_LOC_DRY_RUN=1 relaxes the manifest's role counts and the
two-study rule, and marks result.json "dry_run": true; refused when FROZEN.sha256 sits next to this file.
Gate thresholds: thresholds.tsv beside this file, column `value` (r3e: the owner's answer of 2026-12-17, the r3
proposals accepted, PREREG-recon-loc-detail §8.1-8.3); result.json reports them and the table's
sha256. The r2 values and the r3 proposals are pinned in this file (PINNED, r4): the table's `r2` and `r3_proposal`
columns must equal them, so an edit of the table can only choose, per key, between the two. Exit 2 = invalid input.
"""
import hashlib, json, math, os, re, sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True  # no __pycache__ next to frozen files (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(HERE, "..", "optins-common"))
import common as C  # noqa: E402

DRY = os.environ.get("RECON_LOC_DRY_RUN") == "1"

TARGET, STY = 79.96633, set("STY")
LABEL_NTERM = {"none": 0.0, "TMTpro": 304.207146}
COLS = ("run", "study", "role", "raw", "truth_kind", "truth", "fasta", "label")
ROLES = {"enriched": None, "unenriched": 3, "library": None, "library_pY": 1}
H14 = ["spectrum", "tag", "protein", "peptide", "pos", "reversed", "nterm_match", "cterm_match", "delta_mass",
       "region", "delta_interp", "loc_site", "loc_score", "loc_ties"]
H17 = H14 + ["loc_evidence", "loc_sites", "pep_start"]
TRUTH_FLOOR = 200
THRESHOLDS = os.path.join(HERE, "thresholds.tsv")
# (r2 value, r3 proposal) per key: r2's gate tables (detail §5, neutral-loss §5) and r3's proposals (detail §10,
# neutral-loss §9). Pinned here (r4, 2026-12-16) so that editing thresholds.tsv cannot move r2 silently.
PINNED = {"D1_n_ev2": (250, 250), "D1_n_ev1": (50, 50), "D1_acc_ev2": (0.95, 0.95), "D1_wilson_lo": (0.92, 0.92),
          "D1_lift": (0.03, 0.03), "D1_study_acc": (0.90, 0.90), "D1_study_n": (30, 30), "D2_n": (100, 100),
          "D2_coverage": (0.80, 0.75), "D2_lift": (0.15, 0.15), "N1_n_hard": (300, 300), "N1_pooled": (0.05, 0.05),
          "N1_study": (0.02, 0.02), "N1_study_n": (50, 50), "N2_n": (30, 100), "N2_accuracy": (0.80, 0.70),
          "N3_lost_share": (0.03, 0.05), "N4_ratio": (1.15, 1.15), "N5_units": (60, 60), "N5_moved_share": (0.08, 0.08)}
TH_KEYS = tuple(PINNED)


def thresholds(path=THRESHOLDS):
    """{key: value} from the threshold table, and per key 'r2' or 'r3' (which column the value equals; 'r2' when both
    are the same). Invalid: the table missing, a key missing, repeated or unknown, a number that does not parse or is
    not finite, an `r2` or `r3_proposal` cell that differs from PINNED, or a value that is neither."""
    rows = C.rows(path)
    if not rows or [c for c in ("key", "value", "r2", "r3_proposal") if c not in rows[0]]:
        raise C.Invalid(f"{path}: needs columns key, value, r2, r3_proposal")
    keys = [r["key"] for r in rows]
    if sorted(keys) != sorted(TH_KEYS):
        raise C.Invalid(f"{path}: keys {sorted(set(keys) ^ set(TH_KEYS)) or 'repeated'} do not match the scorer's")
    th, src = {}, {}
    for r in rows:
        try:
            v, a, b = (float(r[c]) for c in ("value", "r2", "r3_proposal"))
        except (TypeError, ValueError):
            raise C.Invalid(f"{path}: {r['key']}: not a number")
        if (a, b) != PINNED[r["key"]]:
            raise C.Invalid(f"{path}: {r['key']}: r2 {r['r2']}, r3_proposal {r['r3_proposal']} differ from the "
                            f"scorer's pinned {PINNED[r['key']]}")
        if not all(math.isfinite(x) for x in (v, a, b)) or v not in (a, b):
            raise C.Invalid(f"{path}: {r['key']} = {r['value']} is neither the r2 value nor the r3 proposal")
        th[r["key"]], src[r["key"]] = v, "r2" if v == a else "r3"
    return th, src


def lfold(s):
    return s.replace("I", "L")


def is_phospho(delta, label, tol=0.01):
    return abs(delta - TARGET) <= tol or (label > 0 and abs(delta - label - TARGET) <= tol)


def mq_mods(modseq):
    """'_(Acetyl (Protein N-term))AS(Phospho (STY))M(Oxidation (M))K_' -> (sequence, {index: [names]}); an N-terminal
    modification goes to index -1."""
    s = modseq.strip("_"); seq, mods, i = [], defaultdict(list), 0
    while i < len(s):
        if s[i] == "(":
            depth, j = 1, i + 1
            while depth:
                depth += {"(": 1, ")": -1}.get(s[j], 0); j += 1
            mods[len(seq) - 1].append(s[i + 1:j - 1]); i = j
        else:
            seq.append(s[i]); i += 1
    return "".join(seq), mods


def mq_probs(p):
    """'AS(0.98)T(0.02)K' -> (letters, {0-based index: probability})."""
    out, letters, i = {}, [], 0
    while i < len(p):
        if p[i] == "(":
            j = p.index(")", i); v = float(p[i + 1:j])
            if not math.isfinite(v) or not 0 <= v <= 1:
                raise C.Invalid(f"probability {p}")
            out[len(letters) - 1] = v; i = j + 1
        else:
            letters.append(p[i]); i += 1
    return "".join(letters), out


_MSMS = {}


def truth_msms(path, run):
    """scan -> (peptide, site, prob, other-mod indices); None for unusable scans (counted)."""
    if path not in _MSMS:
        per, bad = defaultdict(dict), defaultdict(set)
        with C.opn(path) as f:
            import csv
            rd = csv.DictReader(f, delimiter="\t")
            for c in ("Raw file", "Scan number", "Sequence", "Modified sequence", "Phospho (STY) Probabilities",
                      "Reverse", "PEP"):
                if c not in rd.fieldnames:
                    raise C.Invalid(f"{path}: no column {c}")
            for r in rd:
                if r["Reverse"] == "+" or not float(r["PEP"]) <= 0.01:  # NaN PEP never passes
                    continue
                rf, sc = r["Raw file"], int(r["Scan number"])
                seq, mods = mq_mods(r["Modified sequence"])
                if seq != r["Sequence"]:
                    raise C.Invalid(f"{path}: modified sequence {r['Modified sequence']} vs {r['Sequence']}")
                ph = [k for k, v in mods.items() for m in v if m.startswith("Phospho") or m == "ph"]
                rec = None
                if len(ph) == 1 and r["Phospho (STY) Probabilities"]:
                    letters, pr = mq_probs(r["Phospho (STY) Probabilities"])
                    if letters != r["Sequence"]:
                        raise C.Invalid(f"{path}: probability string {letters} vs {r['Sequence']}")
                    site = max(pr, key=pr.get)
                    rec = (lfold(seq), site, pr[site],
                           {k for k, v in mods.items() if any(not (m.startswith("Phospho") or m == "ph") for m in v)})
                if sc in bad[rf]:
                    continue
                if sc in per[rf] and per[rf][sc] != rec:
                    del per[rf][sc]; bad[rf].add(sc); continue
                per[rf][sc] = rec
        _MSMS[path] = per
    if run not in _MSMS[path]:
        raise C.Invalid(f"{path}: no 'Raw file' {run}")
    return _MSMS[path][run]


def truth_library(path, run):
    """Optional column other_mods: ';'-separated 0-based indices of the PSM's other variable modifications (as the
    msms reader's 'no other modification inside the region')."""
    out = {}
    for r in C.rows(path):
        if r["run"] != run:
            continue
        s = int(r["scan"])
        other = {int(x) for x in (r.get("other_mods") or "").split(";") if x != ""}
        rec = (lfold(r["peptide"]), int(r["site"]), 1.0, other)
        if s in out and out[s] != rec:
            raise C.Invalid(f"{path}: conflicting truth for {run} scan {s}")
        out[s] = rec
    if not out:
        raise C.Invalid(f"{path}: no truth of {run}")
    return out


_FA = {}


def fasta(path):
    """identifier (first word of the header) -> sequence as FASTag indexes it: ASCII letters only, uppercased
    (src/ResidueFold.h normResidue drops every other character, e.g. '*', and pep_start counts letters only)."""
    if path not in _FA:
        out, name, seq = {}, None, []
        with C.opn(path) as f:
            for line in f:
                if line.startswith(">"):
                    if name is not None:
                        if name in out and out[name] != "".join(seq):
                            raise C.Invalid(f"{path}: duplicate identifier {name}")
                        out[name] = "".join(seq)
                    name, seq = line[1:].split()[0], []
                else:
                    seq.append("".join(c for c in line if c.isascii() and c.isalpha()).upper())
        if name is not None:
            out[name] = "".join(seq)
        _FA[path] = out
    return _FA[path]


def table(path, header):
    if not os.path.exists(path):
        raise C.Invalid(f"missing {path}")
    with open(path) as f:
        lines = f.read().splitlines()
    if not lines or lines[0].split("\t") != header:
        raise C.Invalid(f"{path}: header is not the expected {len(header)} columns")
    rows = [l.split("\t") for l in lines[1:]]
    if not rows or any(len(r) != len(header) for r in rows):
        raise C.Invalid(f"{path}: empty or ragged")
    return rows


def units(D, label):
    """DET rows -> spectrum -> unit (first eligible row of the spectrum)."""
    ix = {k: i for i, k in enumerate(H17)}; first, seen = {}, set()
    for n, row in enumerate(D):
        if row[ix["loc_site"]] == "" or not is_phospho(float(row[ix["delta_mass"]]), label):
            continue
        pep = row[ix["peptide"]]; lo, hi = (int(x) for x in row[ix["region"]].split("-"))
        key = (row[0], pep, lo, hi)
        if key in seen:
            continue
        seen.add(key)
        if row[0] in first:
            continue
        ps = int(row[ix["pep_start"]])
        first[row[0]] = dict(row=n, spectrum=row[0], peptide=lfold(pep), raw_peptide=pep, lo=lo, hi=hi,
                             sty=[j for j in range(lo, hi + 1) if pep[j] in STY])
    return first


def call(row, ps):
    """(class input) site index list of a row, ties, evidence."""
    ix = {k: i for i, k in enumerate(H17)}
    if row[ix["loc_site"]] == "":
        return None
    ties = int(row[ix["loc_ties"]])
    sites = [int(s[1:]) - ps for s in row[ix["loc_sites"]].split(";")]
    return dict(idx=int(row[ix["loc_site"]][1:]) - ps, ties=ties, sites=sites, ev=int(row[ix["loc_evidence"]]))


def cls(c, t):
    if c is None:
        return "N"
    if c["ties"] > 1:
        return "T"
    return "CU" if c["idx"] == t else "WU"


def main():
    if sys.argv[1:] == ["--thresholds"]:
        th, src = thresholds()
        print(" ".join(f"{k}={th[k]:g}({src[k]})" for k in TH_KEYS))
        return
    runs_tsv, W, out = sys.argv[1:4]
    th, th_src = thresholds()
    if DRY and os.path.exists(os.path.join(HERE, "FROZEN.sha256")):
        raise C.Invalid("RECON_LOC_DRY_RUN is refused once FROZEN.sha256 exists")
    runs = C.load_manifest(runs_tsv, COLS, {k: None for k in ROLES} if DRY else ROLES)
    enr = {r["study"] for r in runs if r["role"] == "enriched"}
    if len(enr) < (1 if DRY else 2):
        raise C.Invalid(f"enriched studies {sorted(enr)}: the preregistration needs L1 and L2")
    P = lambda arm, r, f="recon.tsv": os.path.join(C.job_dir(W, arm, r), f)
    integ = defaultdict(list); cons = Counter(); ev = []; changed = Counter(); excl = Counter()
    for r in runs:
        run, role, label = r["run"], r["role"], LABEL_NTERM[r["label"]]
        O, D, N = table(P("OFF", r), H14), table(P("DET", r), H17), table(P("NL", r), H17)
        X = table(P("NLX", r), H14)
        # D0: DET = OFF + 3 columns; tags and -delta_out unchanged
        if len(D) != len(O) or any(d[:14] != o for d, o in zip(D, O)):
            integ["D0"].append(f"{run}: rows or columns 1-14")
        for f in ("tags.tsv", "delta.tsv"):
            if not C.same_nonempty(P("OFF", r, f), P("DET", r, f)):
                integ["D0"].append(f"{run}: {f}")
        # N7: NL vs DET same rows, columns 1-11 and pep_start; changed rows are phospho gaps (label-aware)
        if len(N) != len(D) or any(n[:11] != d[:11] or n[16] != d[16] for n, d in zip(N, D)):
            integ["N7"].append(f"{run}: rows, columns 1-11 or pep_start")
        ch = [d for n, d in zip(N, D) if n != d]
        if any(not is_phospho(float(d[8]), label, 0.1) for d in ch):
            integ["N7"].append(f"{run}: a changed row is not a phospho gap")
        for f in ("tags.tsv", "delta.tsv"):
            if not C.same_nonempty(P("DET", r, f), P("NL", r, f)):
                integ["N7"].append(f"{run}: {f}")
        if len(X) != len(O) or any(x[:11] != o[:11] for x, o in zip(X, O)):
            integ["N7"].append(f"{run}: NL without detail changed columns 1-11")
        changed[(role, "changed")] += len(ch); changed[(role, "sited")] += sum(1 for d in D if d[11])
        # D0b: every placement row
        prot = fasta(r["fasta"])
        for d in D:
            cons["rows"] += 1
            pep, ps = d[3], int(d[16]); seqp = prot.get(d[2].split()[0], "")
            ok = lfold(seqp[ps - 1:ps - 1 + len(pep)]) == lfold(pep)
            if d[11]:
                lo, hi = (int(x) for x in d[9].split("-"))
                sites = d[15].split(";")
                offs = [int(s[1:]) - ps for s in sites]
                evd = int(d[14])
                ok &= (sites[0] == d[11] and len(sites) == int(d[13]) and len(set(sites)) == len(sites)
                       and offs == sorted(offs)
                       and all(lo <= o <= hi and pep[o] == s[0] for o, s in zip(offs, sites))
                       and 0 <= evd <= int(d[12]) and (int(d[13]) == 1 or evd == 0) and (lo < hi or evd == 0))
            else:
                ok &= d[14] == "" and d[15] == ""  # no detail without a site
            cons["bad"] += not ok
        if role == "unenriched":
            continue
        # evaluable units, paired DET / NL
        T = truth_msms(r["truth"], run) if r["truth_kind"] == "msms" else truth_library(r["truth"], run)
        C.join_check(run, {s: v for s, v in T.items()}, C.census_scans(P("OFF", r, "census.tsv")),
                     TRUTH_FLOOR if role == "enriched" else 30)
        for u in units(D, label).values():
            t = T.get(C.scan_of(u["spectrum"]))
            if t is None:
                excl["no_truth"] += 1; continue
            seq, site, prob, other = t
            if seq != u["peptide"]:
                excl["other_peptide"] += 1; continue
            if prob < 0.75:
                excl["prob_below_0.75"] += 1; continue
            if not u["lo"] <= site <= u["hi"]:
                excl["site_outside_region"] += 1; continue
            if any(u["lo"] <= k <= u["hi"] for k in other):
                excl["other_mod_in_region"] += 1; continue
            ps = int(D[u["row"]][16])
            cd, cn = call(D[u["row"]], ps), call(N[u["row"]], ps)
            ev.append(dict(run=run, study=r["study"], role=role, u=u, t=site, prob=prob, det=cd, nl=cn,
                           cd=cls(cd, site), cn=cls(cn, site), hard=len(u["sty"]) > 1))
    if cons["bad"]:
        integ["D0b"].append(f"{cons['bad']} of {cons['rows']} rows")
    main_ev = [e for e in ev if e["role"] in ("enriched", "library")]
    # Studies come from the manifest: a study without one evaluable spectrum stays visible (n = 0).
    studies = sorted({r["study"] for r in runs if r["role"] in ("enriched", "library")})
    acc = lambda xs: (sum(e["cd"] == "CU" for e in xs), len(xs))
    # ---- -recon_loc_detail (DET) ----
    U = [e for e in main_ev if e["det"] and e["det"]["ties"] == 1 and e["u"]["lo"] < e["u"]["hi"]]
    e2 = [e for e in U if e["det"]["ev"] >= 2]; e1 = [e for e in U if e["det"]["ev"] == 1]
    k2, n2 = acc(e2); k1, n1 = acc(e1)
    per_study_d1 = {s: acc([e for e in e2 if e["study"] == s]) for s in studies}
    TI = []
    for e in main_ev:
        if e["det"] and e["det"]["ties"] > 1:
            tied_sty = {o for o in e["det"]["sites"] if o in e["u"]["sty"]}
            if tied_sty and len(tied_sty) < len(e["u"]["sty"]):
                TI.append((e["t"] in e["det"]["sites"], len(tied_sty) / len(e["u"]["sty"])))
    cov = sum(c for c, _ in TI) / len(TI) if TI else float("nan")
    expc = sum(x for _, x in TI) / len(TI) if TI else float("nan")
    M = [e for e in U if e["hard"]]
    pos = [e["det"]["ev"] for e in M if e["cd"] == "CU"]; neg = [e["det"]["ev"] for e in M if e["cd"] == "WU"]
    auroc = (sum((p > q) + 0.5 * (p == q) for p in pos for q in neg) / (len(pos) * len(neg))) if pos and neg else None
    det = {
        "D0": {"failures": integ["D0"], "pass": not integ["D0"]},
        "D0b": {"rows": cons["rows"], "failures": integ["D0b"], "pass": cons["rows"] > 0 and not integ["D0b"]},
        "D1": {"ev2": [k2, n2], "ev1": [k1, n1], "wilson_lo_ev2": C.wilson_lo(k2, n2), "per_study_ev2": per_study_d1,
               "pass": n2 >= th["D1_n_ev2"] and n1 >= th["D1_n_ev1"] and k2 / n2 >= th["D1_acc_ev2"]
               and C.wilson_lo(k2, n2) >= th["D1_wilson_lo"] and k2 / n2 - k1 / n1 >= th["D1_lift"]
               and all(k / n >= th["D1_study_acc"] for k, n in per_study_d1.values() if n >= th["D1_study_n"])},
        "D2": {"tied": len(TI), "coverage": cov, "expectation": expc,
               "pass": len(TI) >= th["D2_n"] and cov >= th["D2_coverage"] and cov - expc >= th["D2_lift"]},
    }
    per_study = {s: {"evaluable": sum(e["study"] == s for e in main_ev),
                     "unique_multi": acc([e for e in U if e["study"] == s]),
                     "ev1": acc([e for e in e1 if e["study"] == s]),
                     "ev2": acc([e for e in e2 if e["study"] == s]),
                     "hard_evaluable": sum(e["study"] == s and e["hard"] for e in main_ev)} for s in studies}
    det_rep = {"D3_auroc_hard": auroc, "D3_counts": [len(pos), len(neg)], "per_study": per_study,
               "tier_0.99_ev2": acc([e for e in e2 if e["prob"] >= 0.99]),
               "ev3": acc([e for e in U if e["det"]["ev"] >= 3]), "unique_all": acc(U), "excluded": dict(excl)}
    # ---- -recon_loc_neutral_loss (NL vs DET, paired per unit) ----
    def trans(xs):
        c = Counter((e["cd"], e["cn"]) for e in xs); return c

    hard = [e for e in main_ev if e["hard"]]
    cu = lambda xs, k: sum(e[k] == "CU" for e in xs)
    n1 = (cu(hard, "cn") - cu(hard, "cd")) / len(hard) if hard else float("nan")
    n1s = {s: [(cu(x, "cn") - cu(x, "cd")) / len(x), len(x)] for s in studies
           for x in [[e for e in hard if e["study"] == s]] if x}
    res_ = [e for e in hard if e["cd"] == "T" and e["cn"] in ("CU", "WU")]
    n2acc = sum(e["cn"] == "CU" for e in res_) / len(res_) if res_ else float("nan")
    dcu = [e for e in main_ev if e["cd"] == "CU"]
    flips = sum(e["cn"] != "CU" for e in dcu)
    n4 = cu(main_ev, "cn") / cu(main_ev, "cd") if cu(main_ev, "cd") else float("nan")
    py = [e for e in ev if e["u"]["raw_peptide"][e["t"]] == "Y" and e["cd"] == "CU"
          and any(e["u"]["raw_peptide"][j] in "ST" for j in e["u"]["sty"])]
    mv = lambda e: bool(e["nl"]) and e["nl"]["ties"] == 1 and e["u"]["raw_peptide"][e["nl"]["idx"]] in "ST"
    # r3: one N5 unit per (run, peptide, site), its first such spectrum in file order: a synthetic pool repeats
    # each peptide (NY: 30,653 truth scans of 157 peptides), so spectra are not independent.
    pyp, seen = [], set()
    for e in py:
        k = (e["run"], e["u"]["peptide"], e["t"])
        if k not in seen:
            seen.add(k); pyp.append(e)
    moved = sum(mv(e) for e in pyp)
    lib_in = any(r["role"] == "library" for r in runs)
    lib = [e for e in main_ev if e["role"] == "library"]
    lib_ok = (not lib_in) or (lib and cu(lib, "cn") >= cu(lib, "cd"))
    nl = {
        "N1": {"pooled": n1, "per_study": n1s,
               "pass": len(hard) >= th["N1_n_hard"] and n1 >= th["N1_pooled"]
               and all(v >= th["N1_study"] for v, n in n1s.values() if n >= th["N1_study_n"])},
        # N2, N3 (and D2): r2 values unless the owner accepted the r3 proposal (thresholds.tsv)
        "N2": {"resolved": len(res_), "accuracy": n2acc,
               "pass": len(res_) >= th["N2_n"] and n2acc >= th["N2_accuracy"]},
        "N3": {"det_correct_unique": len(dcu), "lost": flips,
               "pass": bool(dcu) and flips <= th["N3_lost_share"] * len(dcu)},
        "N4": {"ratio_correct_unique": n4, "pass": n4 >= th["N4_ratio"]},
        # units = (run, peptide, site); one peptide seen in several runs gives several units. floor_met tells a FAIL
        # for too few units (< 60) from a FAIL on moves; both FAIL the gate.
        "N5": {"units": len(pyp), "distinct_peptides": len({e["u"]["peptide"] for e in pyp}), "moved_to_ST": moved,
               "spectra": len(py), "moved_spectra": sum(mv(e) for e in py), "floor_met": len(pyp) >= th["N5_units"],
               "pass": len(pyp) >= th["N5_units"] and moved <= th["N5_moved_share"] * len(pyp)},
        "N6": {"included": lib_in, "units": len(lib), "pass": bool(lib_ok)},
        "N7": {"failures": integ["N7"], "pass": not integ["N7"]},
    }
    nl_rep = {"transitions": {f"{a}->{b}": n for (a, b), n in trans(main_ev).items()},
              "transitions_hard": {f"{a}->{b}": n for (a, b), n in trans(hard).items()},
              "changed_rows": {f"{a}_{b}": n for (a, b), n in changed.items()}}
    v = lambda g: "PASS" if all(x["pass"] for x in g.values()) else "FAIL"
    res = {"recon_loc_detail": {"verdict": v(det), "gates": det, "reported": det_rep},
           "recon_loc_neutral_loss": {"verdict": v(nl), "gates": nl, "reported": nl_rep},
           "evaluable": len(ev), "studies": studies, "dry_run": DRY,
           "thresholds": {"values": th, "source": th_src,
                          "sha256": hashlib.sha256(open(THRESHOLDS, "rb").read()).hexdigest()}}
    json.dump(res, open(out, "w"), indent=1, sort_keys=True, default=list)
    print("DRY RUN (development data, not a preregistered result): " if DRY else "", end="")
    print("detail", res["recon_loc_detail"]["verdict"], "neutral_loss", res["recon_loc_neutral_loss"]["verdict"])


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, IndexError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
