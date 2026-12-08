#!/usr/bin/env python3
"""PREREG-census-mirror-check scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Generalises output/wave-2026-12-02/census-palindromes/scripts/eval_kim.py (invariants, over-counts) and
eval_pxd1.py (truth cover by the flank test of tools/pxd000001_truth.py) to labelled and chymotryptic runs and to
the authors' Ursgal tables. The truth cover is lenient (every admissible variable-modification state), identically
for both arms. Exit 2 = invalid input.
"""
import csv, filecmp, gzip, json, os, random, re, sys
from collections import Counter, defaultdict

csv.field_size_limit(1 << 30)
SEED, BOOT, FLANK_TOL, WATER = 20261208, 2000, 0.05, 18.01056
MASS = dict(G=57.02146, A=71.03711, S=87.03203, P=97.05276, V=99.06841, T=101.04768, C=103.00919, L=113.08406,
            I=113.08406, N=114.04293, D=115.02694, Q=128.05858, K=128.09496, E=129.04259, M=131.04049,
            H=137.05891, F=147.06841, R=156.10111, Y=163.06333, W=186.07931)
LABEL = {"none": 0.0, "TMT": 229.162932, "iTRAQ": 144.102063}
CAM, OX, ACETYL = 57.02146, 15.99491, 42.01057


class Invalid(Exception):
    pass


def opn(p):
    return gzip.open(p, "rt") if p.endswith(".gz") else open(p)


def scan_of(s):
    m = re.search(r"scan=(\d+)", s) or re.search(r"\.(\d+)\.\d+\.\d+(?:\s|$)", s)
    return int(m.group(1)) if m else None


def letters(p):
    return re.sub(r"[^A-Z]", "", p.upper())


def truth_tabb(path, run):
    out = {}
    with opn(path) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            if r["decoy"] == "0" and float(r["q"]) <= 0.01:
                out[int(r["scan"])] = letters(r["peptide"])
    return out


def truth_ursgal(path, run):
    """Authors' accepted CSV (already at their FDR): 'Spectrum Title' (<run>.<scan>.<scan>.<z>), 'Sequence'."""
    out, bad = {}, set()
    with opn(path) as f:
        for r in csv.DictReader(f):
            t = r["Spectrum Title"]
            if not t.startswith(run + "."):
                continue
            s, p = scan_of(t), letters(r["Sequence"])
            if s is None:
                raise Invalid(f"{path}: title without scan: {t}")
            if s in bad:
                continue
            if s in out and out[s] != p:
                del out[s]; bad.add(s); continue
            out[s] = p
    return out


TRUTH = {"tabb": truth_tabb, "ursgal": truth_ursgal}


def prefix_sets(pep, label):
    """Admissible N-terminal prefix masses before each index (lenient variable states)."""
    lab = LABEL[label]
    nterm = {0.0, lab, ACETYL} if lab else {0.0, ACETYL}
    out, base, nm = [], 0.0, 0
    for i in range(len(pep) + 1):
        out.append({n + base + k * OX for n in nterm for k in range(nm + 1)})
        if i < len(pep):
            c = pep[i]
            base += MASS[c] + (CAM if c == "C" else 0.0) + (lab if c == "K" else 0.0)
            nm += c == "M"
    return out


def find_all(h, n):
    out, s = [], 0
    while n:
        i = h.find(n, s)
        if i < 0:
            return out
        out.append(i); s = i + 1
    return out


def truth_cover(tag_rows, pep, label):
    pf = pep.replace("I", "L"); pre = prefix_sets(pep, label); cov = set(); mis = False
    for t, nt, ct, hit in tag_rows:
        n = len(t)
        fwd = [i for i in find_all(pf, t) if any(abs(m - nt) <= FLANK_TOL for m in pre[i])]
        rev = [j for j in find_all(pf, t[::-1]) if any(abs(m - (ct + WATER)) <= FLANK_TOL for m in pre[j])]
        for i in fwd + rev:
            cov |= set(range(i, i + n))
        mis |= bool((hit == "fwd" and rev and not fwd) or (hit == "rev" and fwd and not rev))
    return len(cov), mis


def read_tags(path):
    out = defaultdict(list)
    with open(path) as f:
        for r in csv.DictReader(f, delimiter="\t"):
            s = scan_of(r["spectrum"])
            if s is not None:
                out[s].append((letters(r["tag"]).replace("I", "L"), float(r["nterm_mass"]), float(r["cterm_mass"]),
                               r["fasta_hit"]))
    return out


def census(path):
    with open(path) as f:
        return list(csv.DictReader(f, delimiter="\t"))


def lines(path):
    with open(path) as f:
        return f.readlines()


def main():
    runs_tsv, W, out = sys.argv[1:4]
    with open(runs_tsv) as f:
        runs = list(csv.DictReader(f, delimiter="\t"))
    P = lambda arm, run, f: os.path.join(W, arm, run, f)
    inv = defaultdict(list); per = {}; strata = defaultdict(list); changed = Counter()
    for r in runs:
        run, role, st = r["run"], r["role"], r["stratum"]
        if role == "nofasta":
            for f in ("tags.tsv", "census.tsv", "census_summary.tsv"):
                if not filecmp.cmp(P("OFF", run, f), P("ON", run, f), shallow=False):
                    inv["NC1"].append(f"{run} {f}")
            if any(l.startswith("census\tmirror_folded\t") for l in lines(P("ON", run, "census_summary.tsv"))):
                inv["NC1"].append(f"{run}: mirror_folded row")
            continue
        for f in ("tags.tsv", "recon.tsv", "shortlist.tsv"):
            if not filecmp.cmp(P("OFF", run, f), P("ON", run, f), shallow=False):
                inv["E2"].append(f"{run} {f}")
        A, B = census(P("OFF", run, "census.tsv")), census(P("ON", run, "census.tsv"))
        if len(A) != len(B) or any(x["spectrum"] != y["spectrum"] for x, y in zip(A, B)):
            inv["E2"].append(f"{run}: census rows"); continue
        cols = set(); up = 0
        for x, y in zip(A, B):
            d = {c for c in x if x[c] != y[c]}
            if d:
                changed[st] += 1
            cols |= d
            if x["res_cover"] and y["res_cover"] and int(y["res_cover"]) > int(x["res_cover"]):
                up += 1
        if cols - {"res_cover", "res_cover_exact"} or up:
            inv["E2"].append(f"{run}: columns {sorted(cols)}, up {up}")
        SA, SB = lines(P("OFF", run, "census_summary.tsv")), lines(P("ON", run, "census_summary.tsv"))
        mf = [l for l in SB if l.startswith("census\tmirror_folded\t")]
        if [l for l in SB if l not in mf] != SA or len(mf) != 1:
            inv["E2"].append(f"{run}: summary")
        T = TRUTH[r["truth_kind"]](r["truth"], run)
        tg = read_tags(P("OFF", run, "tags.tsv"))
        o = Counter()
        for x, y in zip(A, B):
            s = scan_of(x["spectrum"])
            if s not in T or not x["res_cover"]:
                continue
            L = len(T[s]); tc, mis = truth_cover(tg.get(s, []), T[s], r["label"])
            a, b = int(x["res_cover"]), int(y["res_cover"])
            o["ids"] += 1; o["over_off"] += a > L; o["over_on"] += b > L; o["new"] += b > L >= a
            o["err_off"] += abs(a - tc); o["err_on"] += abs(b - tc)
            fold = a != b or x["res_cover_exact"] != y["res_cover_exact"]
            o["folded"] += fold; o["mis"] += mis; o["folded_mis"] += fold and mis
        if o["new"]:
            inv["E2"].append(f"{run}: {o['new']} new over-counts")
        if o["ids"] < 200:
            inv["I1"].append(f"{run}: {o['ids']} identified with res_cover")
        per[run] = dict(o); strata[st].append(run)

    def pooled(rs):
        c = Counter()
        for x in rs:
            c.update(per[x])
        return c

    allr = [x for v in strata.values() for x in v]
    if not allr:
        raise Invalid("no held-out runs")
    c = pooled(allr)
    ratio = c["over_on"] / c["over_off"] if c["over_off"] else float("inf")
    rng = random.Random(SEED); bs = []
    for _ in range(BOOT):
        b = pooled([rng.choice(v) for v in strata.values() for _ in v])
        bs.append(b["over_on"] / b["over_off"] if b["over_off"] else float("inf"))
    bs.sort(); ub = bs[int(0.975 * BOOT) - 1]
    e3 = (c["err_on"] - c["err_off"]) / c["ids"]
    e3s = {s: (pooled(v)["err_on"] - pooled(v)["err_off"]) / max(1, pooled(v)["ids"]) for s, v in strata.items()}
    gates = {
        "E1": {"over_off": c["over_off"], "over_on": c["over_on"], "ratio": ratio, "boot_ub": ub,
               "decidable": c["over_off"] >= 100, "pass": c["over_off"] >= 100 and ratio <= 0.75 and ub < 1},
        "E2": {"failures": inv["E2"], "pass": not inv["E2"]},
        "E3": {"pooled": e3, "per_stratum": e3s, "pass": e3 <= 0.05 and all(v <= 0.10 for v in e3s.values())},
        "NC1": {"failures": inv["NC1"], "pass": not inv["NC1"]},
        "I1": {"failures": inv["I1"], "pass": not inv["I1"]},
    }
    verdict = "PASS" if all(g["pass"] for g in gates.values()) else (
        "NOT_DECIDABLE" if not gates["E1"]["decidable"] else "FAIL")
    rep = {"rows_changed": dict(changed), "detector": {"folded": c["folded"], "mis_oriented": c["mis"],
                                                       "both": c["folded_mis"]}}
    json.dump({"verdict": verdict, "gates": gates, "reported": rep, "per_run": per}, open(out, "w"), indent=1,
              sort_keys=True)
    print(verdict, json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (Invalid, KeyError, ValueError, FileNotFoundError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
