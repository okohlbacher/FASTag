#!/usr/bin/env python3
"""PREREG-extension-da-stop scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Reads WORKDIR/<arm>/<run>/{tags.tsv,species.tsv,shortlist.tsv} written by run.sh and the truth named in runs.tsv.
Unit and agreement as output/ext151/score151.py (tagyield_topn): first 25 tag rows of a truth scan in file order,
I = L, a tag agrees when it occurs in the peptide in either direction; chance = the same rows against the peptide
of the scan half the run's sorted truth list away. Exit 2 = invalid input (run.sh records INVALID).
"""
import csv, filecmp, gzip, json, os, random, re, sys
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict

csv.field_size_limit(1 << 30)
SEED, BOOT = 20261208, 2000
ACC = re.compile(r"\b([OPQ][0-9][A-Z0-9]{3}[0-9]|[A-NR-Z][0-9](?:[A-Z][A-Z0-9]{2}[0-9]){1,2})\b")


class Invalid(Exception):
    pass


def fold(s):
    return re.sub(r"[^A-Z]", "", s.upper()).replace("I", "L")


def hit(t, p):
    return bool(t) and (t in p or t[::-1] in p)


def opn(p):
    return gzip.open(p, "rt") if p.endswith(".gz") else open(p)


def acc_of(s):
    m = ACC.search(s or "")
    return m.group(1) if m else None


# ---- truth: {scan: peptide}, Counter(protein accession -> PSMs) ----
def add(ids, bad, prots, scan, pep, prot):
    if scan in bad:
        return
    if scan in ids and ids[scan] != pep:
        del ids[scan]; bad.add(scan); return
    ids[scan] = pep
    if prot:
        prots[scan] = prot


def finish(ids, prots):
    c = Counter(prots[s] for s in ids if s in prots)
    return ids, c


_MSMS = {}


def truth_msms(path, run):
    if path not in _MSMS:
        per = defaultdict(lambda: ({}, set(), {}))
        with opn(path) as f:
            for r in csv.DictReader(f, delimiter="\t"):
                if r.get("Reverse", "") == "+":
                    continue
                ids, bad, prots = per[r["Raw file"]]
                lead = r.get("Leading razor protein") or (r.get("Proteins") or "").split(";")[0]
                add(ids, bad, prots, int(r["Scan number"]), fold(r["Sequence"]), acc_of(lead))
        _MSMS[path] = per
    ids, _, prots = _MSMS[path].get(run, ({}, set(), {}))
    return finish(dict(ids), prots)


def truth_mzid(path, run):
    def loc(t):
        return t.rsplit("}", 1)[-1]
    peps, ev2db, db2acc = {}, {}, {}
    ids, bad, prots, unmapped = {}, set(), {}, 0
    with opn(path) as f:
        for _, el in ET.iterparse(f):
            tag = loc(el.tag)
            if tag == "DBSequence":
                db2acc[el.get("id")] = acc_of(el.get("accession"))
            elif tag == "Peptide":
                seq = next((c.text for c in el if loc(c.tag) == "PeptideSequence"), "")
                peps[el.get("id")] = fold(seq or "")
            elif tag == "PeptideEvidence":
                ev2db[el.get("id")] = el.get("dBSequence_ref")
            elif tag == "SpectrumIdentificationResult":
                title = "".join(c.get("value", "") for c in el.iter()
                                if loc(c.tag) == "cvParam" and c.get("accession") == "MS:1000796")
                m = re.search(r"scan=(\d+)", title) or re.search(r"\.(\d+)\.\d+\.\d+(?:\s|$)", title)
                items = [c for c in el if loc(c.tag) == "SpectrumIdentificationItem"
                         and c.get("rank") == "1" and c.get("passThreshold") == "true"]
                if items and not m:
                    unmapped += 1
                elif items:
                    it = items[0]
                    ev = next((c.get("peptideEvidence_ref") for c in it if loc(c.tag) == "PeptideEvidenceRef"), None)
                    add(ids, bad, prots, int(m.group(1)), peps.get(it.get("peptide_ref"), ""),
                        db2acc.get(ev2db.get(ev)))
                el.clear()
    if unmapped:
        raise Invalid(f"{run}: {unmapped} mzid results without a scan in their title")
    return finish(ids, prots)


def truth_tabb(path, run):
    ids = {}
    with opn(path) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["decoy"] == "0" and float(r["q"]) <= 0.01:
                ids[int(r["scan"])] = fold(r["peptide"])
    return ids, Counter()


TRUTH = {"msms": truth_msms, "mzid": truth_mzid, "tabb": truth_tabb}


# ---- FASTag outputs ----
def tags(path, keep=25):
    """scan -> [(tag, evalue, length)] first `keep` rows; scan -> longest length over all rows."""
    rows, longest = {}, {}
    if not os.path.exists(path):
        raise Invalid(f"missing {path}")
    with open(path) as f:
        h = f.readline().rstrip("\n").split("\t")
        ix = {c: i for i, c in enumerate(h)}
        for k in ("tag", "evalue", "length"):
            if k not in ix:
                raise Invalid(f"{path}: no column {k}")
        for line in f:
            c = line.rstrip("\n").split("\t")
            m = re.search(r"scan=(\d+)", c[0])
            if not m:
                continue
            s, L = int(m.group(1)), int(c[ix["length"]])
            longest[s] = max(longest.get(s, 0), L)
            lst = rows.setdefault(s, [])
            if len(lst) < keep:
                lst.append((fold(c[ix["tag"]]), float(c[ix["evalue"]]), L))
    return rows, longest


def agree(T, ids):
    sc = sorted(ids); k = len(sc) // 2; o = Counter()
    for i, s in enumerate(sc):
        r = T.get(s, []); pep = ids[s]; other = ids[sc[(i + k) % len(sc)]] if len(sc) > 1 else ""
        o["n"] += 1; o["tagged"] += bool(r)
        o["a1"] += any(hit(x[0], pep) for x in r[:1])
        o["a5"] += any(hit(x[0], pep) for x in r[:5])
        o["c1"] += any(hit(x[0], other) for x in r[:1])
        if r and r[0][1] <= 0.01:
            o["e"] += 1; o["e1"] += hit(r[0][0], pep)
    return o


def species_call(path, taxids):
    with open(path) as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    if not rows or float(rows[0]["qvalue"]) > 0.01:
        return "none"
    return "right" if rows[0]["taxid"] in taxids else "wrong"


def shortlist(path):
    with open(path) as f:
        return {acc_of(r["accession"]) for r in csv.DictReader(f, delimiter="\t")} - {None}


def fasta_accs(path, _c={}):
    if path not in _c:
        with opn(path) as f:
            _c[path] = {acc_of(l) for l in f if l.startswith(">")} - {None}
    return _c[path]


def frac(c, k):
    return c[k] / c["n"] if c["n"] else float("nan")


def main():
    runs_tsv, W, out = sys.argv[1:4]
    with open(runs_tsv) as f:
        runs = list(csv.DictReader(f, delimiter="\t"))
    held = [r for r in runs if r["role"] == "heldout"]
    ctrl = [r for r in runs if r["role"] == "control"]
    if len({r["study"] for r in held}) < 3 or len(ctrl) < 1:
        raise Invalid("fewer than 3 held-out studies or no control run")
    P = lambda arm, run, f="tags.tsv": os.path.join(W, arm, run, f)
    per = {}          # run -> arm -> Counter
    integ = defaultdict(list)
    d1, d2 = Counter(), []
    for r in held:
        run = r["run"]
        ids, prots = TRUTH[r["truth_kind"]](r["truth"], run)
        res = {}
        T = {}
        for arm in ("e6off", "e6on", "e3off", "e3on", "e2off", "e2on", "e0"):
            T[arm] = tags(P(arm, run))
            res[arm] = agree(T[arm][0], ids)
        per[run] = res
        # integrity
        if not filecmp.cmp(P("e0", run), P("e0on", run), shallow=False):
            integ["I1"].append(run)
        lo, ln = T["e6off"][1], T["e6on"][1]
        if any(ln[s] > lo.get(s, 0) for s in ln):
            integ["I3"].append(run)
        if len(ids) < 300 or res["e6off"]["tagged"] < 0.5 * len(ids):
            integ["I4"].append(f"{run}: {len(ids)} truth scans, {res['e6off']['tagged']} tagged")
        # default conditions
        tx = set(r["taxids"].split(","))
        for arm in ("spoff", "spon"):
            d1[(arm, species_call(P(arm, run, "species.tsv"), tx))] += 1
        A = {a for a, n in prots.items() if n >= 2} & fasta_accs(r["proteome"])
        if A:
            rec = [len(A & shortlist(P(a, run, "shortlist.tsv"))) / len(A) for a in ("sloff", "slon")]
            d2.append((run, rec[0], rec[1], len(A)))
    cres = {}
    for r in ctrl:
        run = r["run"]
        if not filecmp.cmp(P("p6off", run), P("p6on", run), shallow=False):
            integ["I2"].append(run)
        ids, _ = TRUTH[r["truth_kind"]](r["truth"], run)
        cres[run] = {a: agree(tags(P(a, run))[0], ids) for a in ("d6off", "d6on")}

    def pool(rs, arm, src=per):
        c = Counter()
        for run in rs:
            c.update(src[run][arm])
        return c

    def diff(rs, a, b, k, src=per):
        x, y = pool(rs, a, src), pool(rs, b, src)
        return frac(x, k) - frac(y, k)

    allr = [r["run"] for r in held]
    studies = defaultdict(list)
    for r in held:
        studies[r["study"]].append(r["run"])
    rng = random.Random(SEED); boots = []
    for _ in range(BOOT):
        rs = [rng.choice(v) for v in studies.values() for _ in v]
        boots.append(diff(rs, "e6on", "e6off", "a1"))
    boots.sort()
    lb = boots[int(0.025 * BOOT)]
    g1 = diff(allr, "e6on", "e6off", "a1")
    g1s = {s: diff(v, "e6on", "e6off", "a1") for s, v in studies.items()}
    g2 = frac(pool(allr, "e6on"), "c1")
    g3 = diff(allr, "e6on", "e6off", "a5")
    g4 = {"e2": diff(allr, "e2on", "e2off", "a1"), "e3": diff(allr, "e3on", "e3off", "a1")}
    g5 = diff(list(cres), "d6on", "d6off", "a1", cres)
    gates = {
        "G1": {"pooled": g1, "boot_lo": lb, "per_study": g1s,
               "pass": g1 >= 0.20 and lb >= 0.10 and all(v >= 0.10 for v in g1s.values())},
        "G2": {"chance1_on": g2, "pass": g2 <= 0.02},
        "G3": {"pooled": g3, "pass": g3 >= 0.20},
        "G4": dict(g4, **{"pass": all(v >= 0 for v in g4.values())}),
        "G5": {"pooled": g5, "pass": g5 >= -0.02},
    }
    for k in ("I1", "I2", "I3", "I4"):
        gates[k] = {"failures": integ[k], "pass": not integ[k]}
    keep = all(g["pass"] for g in gates.values())
    sp_ok = d1[("spon", "right")] >= d1[("spoff", "right")] and d1[("spon", "wrong")] <= d1[("spoff", "wrong")]
    sl = sorted(b - a for _, a, b, _ in d2)
    sl_med = sl[len(sl) // 2] if sl else float("nan")
    result = {
        "verdict": "PASS" if keep else "FAIL",
        "gates": gates,
        "default_conditions": {"D1_species": {k[0] + "_" + k[1]: v for k, v in d1.items()}, "D1_pass": sp_ok,
                               "D2_shortlist": d2, "D2_median_delta": sl_med,
                               "D2_pass": bool(sl) and sl_med >= -0.05},
        "reported": {"e0_best1": frac(pool(allr, "e0"), "a1"), "e6on_best1": frac(pool(allr, "e6on"), "a1"),
                     "e6off_best1": frac(pool(allr, "e6off"), "a1"),
                     "e6on_e01": pool(allr, "e6on")["e1"] / max(1, pool(allr, "e6on")["e"])},
        "per_run": {run: {a: dict(c) for a, c in v.items()} for run, v in per.items()},
        "controls": {run: {a: dict(c) for a, c in v.items()} for run, v in cres.items()},
    }
    with open(out, "w") as f:
        json.dump(result, f, indent=1, sort_keys=True)
    print(result["verdict"], json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
