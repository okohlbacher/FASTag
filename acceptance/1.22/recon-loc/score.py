#!/usr/bin/env python3
"""PREREG-recon-loc-detail and PREREG-recon-loc-neutral-loss scorer (acceptance/1.22), DRAFT. Standard library.

usage: score.py runs.tsv WORKDIR result.json

Unit as output/wave-2026-12-02/f5-followups/eval_fu.py (development): a -recon_out row with
|delta_mass - 79.96633| <= 0.01 and a loc_site, deduplicated by (spectrum, peptide, region); a spectrum's first
unit in file order is its call. The site's 0-based peptide index = loc_site position - pep_start (DET/NL rows).
Truth:
  msms     MaxQuant msms.txt of the run (Raw file = run): Reverse != '+'; one sequence per scan; exactly one
           Phospho (STY) in 'Modified sequence'; site = argmax of 'Phospho (STY) Probabilities', confident when the
           maximum >= 0.75 (tier 0.99 reported); no other modification inside the gap's region.
  library  a TSV peptide<TAB>site (0-based) of synthetic peptides with one known site (prepared before the freeze,
           hashed); the placement's peptide must be a library peptide.
Evaluable when the truth peptide equals the placement's (I = L) and the truth site lies in the region.
Exit 2 = invalid input.
"""
import csv, json, math, os, re, sys
from collections import Counter, defaultdict

csv.field_size_limit(1 << 30)
TARGET, STY = 79.96633, set("STY")


class Invalid(Exception):
    pass


def fold(s):
    return s.replace("I", "L")


def wilson_lo(k, n, z=1.96):
    if n == 0:
        return float("nan")
    p = k / n; d = 1 + z * z / n; c = (p + z * z / (2 * n)) / d
    return c - z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d


def mq_mods(modseq):
    """'_(ac)AS(Phospho (STY))M(Oxidation (M))K_' -> (sequence, {0-based index: [mod names]})."""
    s = modseq.strip("_"); seq, mods, i = [], defaultdict(list), 0
    while i < len(s):
        if s[i] == "(":
            depth, j = 1, i + 1
            while depth:
                depth += {"(": 1, ")": -1}.get(s[j], 0); j += 1
            mods[max(len(seq) - 1, 0)].append(s[i + 1:j - 1]); i = j
        else:
            seq.append(s[i]); i += 1
    return "".join(seq), mods


def mq_probs(p):
    """'AS(0.98)T(0.02)K' -> {0-based index: probability}."""
    out, n, i = {}, 0, 0
    while i < len(p):
        if p[i] == "(":
            j = p.index(")", i); out[n - 1] = float(p[i + 1:j]); i = j + 1
        else:
            n += 1; i += 1
    return out


_MSMS = {}


def truth_msms(path, run):
    if path not in _MSMS:
        per = defaultdict(dict); bad = defaultdict(set)
        with open(path) as f:
            for r in csv.DictReader(f, delimiter="\t"):
                if r.get("Reverse", "") == "+":
                    continue
                rf, sc = r["Raw file"], int(r["Scan number"])
                seq, mods = mq_mods(r["Modified sequence"])
                ph = [k for k, v in mods.items() for m in v if m.startswith("Phospho")]
                pr = mq_probs(r.get("Phospho (STY) Probabilities", "") or "")
                site = max(pr, key=pr.get) if len(ph) == 1 and pr else None
                rec = (fold(seq), site, pr.get(site, 0.0) if site is not None else 0.0, len(ph),
                       {k: v for k, v in mods.items() if any(not m.startswith("Phospho") for m in v)})
                if sc in bad[rf]:
                    continue
                if sc in per[rf] and per[rf][sc][0] != rec[0]:
                    del per[rf][sc]; bad[rf].add(sc); continue
                per[rf][sc] = rec
        _MSMS[path] = per
    return _MSMS[path].get(run, {})


def truth_library(path):
    with open(path) as f:
        return {fold(r["peptide"]): int(r["site"]) for r in csv.DictReader(f, delimiter="\t")}


def read_fasta(path, _c={}):
    if path not in _c:
        out, name, seq = {}, None, []
        with open(path) as f:
            for line in f:
                if line.startswith(">"):
                    if name:
                        out[name] = "".join(seq)
                    name, seq = line[1:].split()[0], []
                else:
                    seq.append(line.strip())
        if name:
            out[name] = "".join(seq)
        _c[path] = out
    return _c[path]


def table(path):
    if not os.path.exists(path):
        raise Invalid(f"missing {path}")
    with open(path) as f:
        r = csv.reader(f, delimiter="\t"); h = next(r)
        return h, [row for row in r]


def scan_of(s):
    m = re.search(r"scan=(\d+)", s)
    return int(m.group(1)) if m else None


def units(h, rows):
    ix = {k: i for i, k in enumerate(h)}; first, seen = {}, set()
    for row in rows:
        if row[ix["loc_site"]] == "" or abs(float(row[ix["delta_mass"]]) - TARGET) > 0.01:
            continue
        pep = row[ix["peptide"]]; lo, hi = (int(x) for x in row[ix["region"]].split("-"))
        key = (row[ix["spectrum"]], pep, lo, hi)
        if key in seen:
            continue
        seen.add(key)
        p0, ps = int(row[ix["loc_site"]][1:]), int(row[ix["pep_start"]])
        off = p0 - ps
        tied = [int(s[1:]) - ps for s in row[ix["loc_sites"]].split(";")]
        first.setdefault(row[ix["spectrum"]], dict(
            spectrum=row[ix["spectrum"]], peptide=fold(pep), lo=lo, hi=hi, idx=off, ties=int(row[ix["loc_ties"]]),
            evidence=int(row[ix["loc_evidence"]]), tied=tied, nsty=sum(1 for j in range(lo, hi + 1) if pep[j] in STY)))
    return first


def evaluate(u, t):
    """truth index or None for one unit; t = msms record or library site."""
    if t is None:
        return None
    if isinstance(t, int):
        return t if u["lo"] <= t <= u["hi"] else None
    seq, site, prob, nph, other = t
    if seq != u["peptide"] or nph != 1 or site is None or prob < 0.75 or not (u["lo"] <= site <= u["hi"]):
        return None
    if any(u["lo"] <= k <= u["hi"] for k in other):
        return None
    return site


def auroc(pos, neg):
    if not pos or not neg:
        return float("nan")
    s = sum((p > q) + 0.5 * (p == q) for p in pos for q in neg)
    return s / (len(pos) * len(neg))


def main():
    runs_tsv, W, out = sys.argv[1:4]
    with open(runs_tsv) as f:
        runs = list(csv.DictReader(f, delimiter="\t"))
    P = lambda arm, run, f="recon.tsv": os.path.join(W, arm, run, f)
    integ = defaultdict(list)
    ev = {"DET": [], "NL": []}         # (study, role, unit, truth)
    changed = Counter()                # role -> (changed rows, rows) NL vs DET
    cons = Counter()
    for r in runs:
        run, role, study = r["run"], r["role"], r["study"]
        hO, O = table(P("OFF", run)); hD, D = table(P("DET", run)); hN, N = table(P("NL", run))
        hX, X = table(P("NLX", run))
        # D0: DET = OFF + 3 columns, same rows
        if hD[:len(hO)] != hO or hD[len(hO):] != ["loc_evidence", "loc_sites", "pep_start"] or len(D) != len(O) \
                or any(d[:len(hO)] != o for d, o in zip(D, O)):
            integ["D0"].append(run)
        # N7: NL vs DET columns 1-11 identical, same rows; changed rows are phospho gaps; delta_out identical
        if hN != hD or len(N) != len(D) or any(n[:11] != d[:11] for n, d in zip(N, D)):
            integ["N7"].append(f"{run}: rows/columns 1-11")
        ixd = hD.index("delta_mass")
        ch = [(n, d) for n, d in zip(N, D) if n != d]
        if any(abs(float(d[ixd]) - TARGET) > 0.05 for _, d in ch):
            integ["N7"].append(f"{run}: a changed row is not a phospho gap")
        if open(P("DET", run, "delta.tsv"), "rb").read() != open(P("NL", run, "delta.tsv"), "rb").read():
            integ["N7"].append(f"{run}: -delta_out differs")
        if hX != hO or len(X) != len(O) or any(x[:11] != o[:11] for x, o in zip(X, O)):
            integ["N7"].append(f"{run}: NL without detail changed columns 1-11")
        changed[(role, "changed")] += len(ch); changed[(role, "rows")] += len(D)
        # D0b: internal consistency of the detail columns, pep_start against the FASTA
        prot = read_fasta(r["fasta"]); ix = {k: i for i, k in enumerate(hD)}
        for d in D:
            if d[ix["loc_site"]] == "":
                continue
            cons["rows"] += 1
            sites = d[ix["loc_sites"]].split(";"); ps = int(d[ix["pep_start"]]); pep = d[ix["peptide"]]
            p0 = int(d[ix["loc_site"]][1:]); seqp = prot.get(d[ix["protein"]].split()[0], "")
            ok = (sites[0] == d[ix["loc_site"]] and len(sites) == int(d[ix["loc_ties"]])
                  and (int(d[ix["loc_ties"]]) == 1 or int(d[ix["loc_evidence"]]) == 0)
                  and int(d[ix["loc_evidence"]]) >= 0
                  and 0 <= p0 - ps < len(pep) and pep[p0 - ps] == d[ix["loc_site"]][0]
                  and fold(seqp[ps - 1:ps - 1 + len(pep)]) == fold(pep))
            cons["bad"] += not ok
        # evaluable units
        if role in ("enriched", "library", "library_pY"):
            T = truth_msms(r["truth"], run) if r["truth_kind"] == "msms" else truth_library(r["truth"])
            for arm, h, rows in (("DET", hD, D), ("NL", hN, N)):
                for u in units(h, rows).values():
                    t = T.get(scan_of(u["spectrum"])) if r["truth_kind"] == "msms" else T.get(u["peptide"])
                    ti = evaluate(u, t)
                    if ti is not None:
                        ev[arm].append((study, role, u, ti))
    if cons["bad"]:
        integ["D0b"].append(f"{cons['bad']} of {cons['rows']} rows")

    def sel(arm, f=lambda s, ro, u, t: True):
        return [(s, ro, u, t) for s, ro, u, t in ev[arm] if f(s, ro, u, t)]

    def acc(x):
        k = sum(u["idx"] == t for _, _, u, t in x); return k, len(x)

    uniq = lambda s, ro, u, t: u["ties"] == 1 and ro != "library_pY"
    multi = lambda s, ro, u, t: uniq(s, ro, u, t) and u["nsty"] > 1
    studies = sorted({s for s, ro, _, _ in ev["DET"] if ro in ("enriched", "library")})
    # ---- -recon_loc_detail gates (DET) ----
    U = sel("DET", lambda s, ro, u, t: uniq(s, ro, u, t) and u["lo"] < u["hi"])
    e2 = [x for x in U if x[2]["evidence"] >= 2]; e1 = [x for x in U if x[2]["evidence"] == 1]
    k2, n2 = acc(e2); k1, n1 = acc(e1)
    TIED = sel("DET", lambda s, ro, u, t: u["ties"] > 1 and ro != "library_pY")
    cov = sum(t in u["tied"] for _, _, u, t in TIED)
    rnd = sum(u["ties"] / max(1, u["nsty"]) for _, _, u, _ in TIED)
    M = sel("DET", multi)
    au = auroc([x[2]["evidence"] for x in M if x[2]["idx"] == x[3]], [x[2]["evidence"] for x in M if x[2]["idx"] != x[3]])
    det = {
        "D0": {"failures": integ["D0"], "pass": not integ["D0"]},
        "D0b": {"rows": cons["rows"], "failures": integ["D0b"], "pass": cons["rows"] > 0 and not integ["D0b"]},
        "D1": {"ev2": [k2, n2], "ev1": [k1, n1], "wilson_lo_ev2": wilson_lo(k2, n2),
               "pass": n2 >= 100 and n1 >= 50 and k2 / n2 >= 0.95 and wilson_lo(k2, n2) >= 0.92
               and k2 / n2 - k1 / n1 >= 0.03},
        "D2": {"tied": len(TIED), "covered": cov, "random_expectation": rnd,
               "pass": len(TIED) >= 100 and cov / len(TIED) >= 0.85 and cov >= 1.5 * rnd},
        "D3": {"auroc": au, "n": len(M), "pass": len(M) >= 200 and au >= 0.60},
    }
    # ---- -recon_loc_neutral_loss gates (NL vs DET, same evaluable spectra) ----
    def ratio(f, study=None):
        a = sel("NL", lambda s, ro, u, t: f(s, ro, u, t) and (study is None or s == study))
        b = sel("DET", lambda s, ro, u, t: f(s, ro, u, t) and (study is None or s == study))
        return a, b

    def accd(f, study=None):
        a, b = ratio(f, study); ka, na = acc(a); kb, nb = acc(b)
        return (ka / na if na else float("nan")) - (kb / nb if nb else float("nan")), na, nb, ka, kb

    a, b = ratio(multi)
    n1r = len(a) / max(1, len(b))
    n1s = {s: len(ratio(multi, s)[0]) / max(1, len(ratio(multi, s)[1])) for s in studies}
    n2 = accd(multi); n2s = {s: accd(multi, s)[0] for s in studies}
    n3 = accd(uniq)
    n4 = n3[3] / max(1, n3[4])
    # N5: truth-Y spectra correct under DET and moved to S/T under NL
    yd = {(x[0], x[2]["spectrum"]): x for x in sel("DET", lambda s, ro, u, t: u["peptide"][t] == "Y" and u["ties"] == 1)}
    yn = {(x[0], x[2]["spectrum"]): x for x in sel("NL", lambda s, ro, u, t: u["peptide"][t] == "Y")}
    moved = sum(1 for k, x in yd.items() if x[2]["idx"] == x[3] and k in yn
                and yn[k][2]["peptide"][yn[k][2]["idx"]] in "ST")
    lib = accd(lambda s, ro, u, t: ro == "library" and u["ties"] == 1)
    ce, re_ = changed[("enriched", "changed")], changed[("enriched", "rows")]
    cu, ru = changed[("unenriched", "changed")], changed[("unenriched", "rows")]
    nl = {
        "N1": {"pooled": n1r, "per_study": n1s, "pass": n1r >= 1.10 and all(v >= 1.05 for v in n1s.values())},
        "N2": {"pooled": n2[0], "per_study": n2s,
               "pass": n2[0] >= -0.02 and all(v >= -0.04 for v in n2s.values())},
        "N3": {"pooled": n3[0], "pass": n3[0] >= -0.01},
        "N4": {"ratio_correct": n4, "pass": n4 >= 1.15},
        "N5": {"truth_Y": len(yd), "moved_to_ST": moved,
               "pass": len(yd) >= 30 and moved <= 0.05 * len(yd)},
        "N6": {"library": lib[1:], "d_acc": lib[0], "included": lib[1] > 0,
               "pass": lib[1] == 0 or (lib[0] >= -0.02 and lib[3] >= lib[4])},
        "N7": {"failures": integ["N7"], "pass": not integ["N7"]},
        "N8": {"unenriched": [cu, ru], "enriched": [ce, re_],
               "pass": ru > 0 and cu / ru <= 0.002 and cu / ru <= 0.2 * (ce / max(1, re_))},
    }
    v = lambda g: "PASS" if all(x["pass"] for x in g.values()) else "FAIL"
    res = {"recon_loc_detail": {"verdict": v(det), "gates": det},
           "recon_loc_neutral_loss": {"verdict": v(nl), "gates": nl},
           "evaluable": {a: len(x) for a, x in ev.items()}, "studies": studies}
    json.dump(res, open(out, "w"), indent=1, sort_keys=True)
    print("detail", res["recon_loc_detail"]["verdict"], "neutral_loss", res["recon_loc_neutral_loss"]["verdict"])


if __name__ == "__main__":
    try:
        main()
    except (Invalid, KeyError, ValueError, IndexError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
