#!/usr/bin/env python3
"""PREREG-census-mirror-check scorer (acceptance/1.22), DRAFT. Standard library only.

usage: score.py runs.tsv WORKDIR result.json

Generalises output/wave-2026-12-02/census-palindromes/scripts/eval_kim.py (invariants, over-counts) and
eval_pxd1.py (truth cover by the flank test of tools/pxd000001_truth.py: forward prefix = nterm_mass, reversed prefix
= cterm_mass + H2O, 0.05 Da) to labelled and chymotryptic runs and to the authors' Ursgal tables. Modification
states: Ursgal rows carry their own ('Modifications'); Tabb tables carry none, so the states the search allowed
(README of refs/tabb-pepxml and fragger.params) are tried, the same for both arms. Shared rules:
../optins-common/common.py. Exit 2 = invalid input.

Development dry run (PREREG §2.2): CENSUS_MIRROR_DEV="T=6,C=2,P=2,F=2" replaces the fixed held-out counts by the dev
manifest's (2 no-FASTA runs per stratum stay required) and marks result.json "mode": "development". Refused once
FROZEN.sha256 exists beside this file: a frozen run is always scored with the preregistered counts.
"""
import csv, hashlib, json, math, os, re, sys
from collections import Counter, defaultdict

sys.dont_write_bytecode = True  # no __pycache__ beside the hashed scripts (run_lib.sh hashes optins-common/*)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "optins-common"))
import common as C  # noqa: E402

COLS = ("run", "stratum", "role", "raw", "truth_kind", "truth", "fasta", "label")
STRATA = {"T": 16, "C": 12, "F": 16}
# Validity floors (PREREG §5.1), from the OFF arm: per run with >= RUN_ADJ identified rows with a res_cover, a
# right-tag share >= PLACED_SHARE; per stratum, >= STRATUM_IDS such rows and the same share (the modification model
# and the tag join work), else Invalid. Every run: tags.tsv and the census rows with a res_cover join (>= 90 %).
RUN_ADJ, STRATUM_IDS, PLACED_SHARE = 50, 200, 0.5
# Sparse runs (>= RUN_MIN rows): a broken join places almost nothing; dev runs placed 77-92 %.
RUN_MIN, RUN_MIN_SHARE = 10, 0.25
FLANK_TOL, WATER = 0.05, 18.01056
MASS = dict(G=57.02146, A=71.03711, S=87.03203, P=97.05276, V=99.06841, T=101.04768, C=103.00919, L=113.08406,
            I=113.08406, N=114.04293, D=115.02694, Q=128.05858, K=128.09496, E=129.04259, M=131.04049,
            H=137.05891, F=147.06841, R=156.10111, Y=163.06333, W=186.07931)
LABEL = {"none": 0.0, "TMT": 229.162932, "iTRAQ": 144.102063}
CAM, OX, ACETYL = 57.02146, 15.99491, 42.01057
MAX_VAR, MAX_TMT_S = 3, 1  # fragger.params: max_variable_mods_per_peptide = 3; variable_mod_04 = 229.162932 S 1
UNIMOD = {"Carbamidomethyl": CAM, "Oxidation": OX, "Acetyl": ACETYL, "TMT6plex": LABEL["TMT"],
          "iTRAQ4plex": LABEL["iTRAQ"], "Deamidated": 0.98402}


def ursgal_mods(path, run):
    """scan -> list of (0-based index or -1 for N-term, mass) from 'Modifications' ('Name:pos;...', pos 0 = N-term)."""
    out = {}
    with C.opn(path) as f:
        for r in csv.DictReader(f):
            if not r["Spectrum Title"].startswith(run + "."):
                continue
            mods = []
            for m in filter(None, (r.get("Modifications") or "").split(";")):
                name, _, pos = m.rpartition(":")
                if name not in UNIMOD:
                    mods = None; break
                mods.append((int(pos) - 1, UNIMOD[name]))
            out[C.scan_of(r["Spectrum Title"])] = mods
    return out


def prefix_sets(pep, label, prot_nterm, fixed_mods=None):
    """Admissible N-terminal prefix masses before each index. fixed_mods (Ursgal): exact; else the Tabb search's
    states (fragger.params of every Tabb set used: max_variable_mods_per_peptide = 3): peptide N-term label (TMT,
    iTRAQ) variable, acetyl only on a peptide that starts a -fasta protein (prot_nterm; the search's protein N-term
    acetyl) and never with the label (an acetylated amine takes no label), M oxidation, TMT on S variable (at most
    one per peptide), K label fixed; at most MAX_VAR of these variable modifications per peptide. A prefix holds a
    state of the whole peptide when it is within the limits (the rest of the peptide unmodified)."""
    if fixed_mods is not None:
        add = defaultdict(float)
        for i, m in fixed_mods:
            add[i] += m
        base, out = add[-1], []
        for i in range(len(pep) + 1):
            out.append({base})
            if i < len(pep):
                base += MASS[pep[i]] + add[i] + (CAM if pep[i] == "C" and not any(j == i for j, _ in fixed_mods) else 0)
        return out
    lab = LABEL[label]
    # states: (added mass, variable modifications, TMT-labelled S)
    st = {(0.0, 0, 0)} | ({(ACETYL, 1, 0)} if prot_nterm else set()) | ({(lab, 1, 0)} if lab else set())
    out, base = [], 0.0
    for i in range(len(pep) + 1):
        out.append({base + m for m, _, _ in st})
        if i < len(pep):
            c = pep[i]
            base += MASS[c] + (CAM if c == "C" else 0.0) + (lab if c == "K" else 0.0)
            if c == "M":
                st |= {(m + OX, v + 1, s) for m, v, s in st if v < MAX_VAR}
            if c == "S" and label == "TMT":
                st |= {(m + lab, v + 1, s + 1) for m, v, s in st if v < MAX_VAR and s < MAX_TMT_S}
    return out


_NT = {}


def protein_starts(path, k=5):
    """Peptide-start index of the -fasta proteins (I = L): the sequence from residue 1, and from residue 2 when the
    first is M (initiator removal); keyed by the first k residues."""
    if path not in _NT:
        idx, cur, seqs = defaultdict(list), [], []
        with C.opn(path) as f:
            for line in f:
                if line.startswith(">"):
                    seqs.append("".join(cur)); cur = []
                else:
                    cur.append(line.strip().upper().replace("I", "L"))
        seqs.append("".join(cur))
        for q in filter(None, seqs):
            for st in ([q, q[1:]] if q.startswith("M") else [q]):
                idx[st[:k]].append(st[:100])
        _NT[path] = idx
    return _NT[path]


def at_protein_nterm(pep, idx, k=5):
    return any(x.startswith(pep) for x in idx.get(pep[:k], ())) if len(pep) >= k else \
        any(x.startswith(pep) for key, v in idx.items() if key.startswith(pep) for x in v)


def find_all(h, n):
    out, s = [], 0
    while n:
        i = h.find(n, s)
        if i < 0:
            return out
        out.append(i); s = i + 1
    return out


def truth_cover(tag_rows, pep, pre):
    """Residues of pep under tags placed right by the flank test (either orientation)."""
    pf = pep.replace("I", "L"); cov = set()
    for t, nt, ct, fh in tag_rows:
        n = len(t)
        fwd = [i for i in find_all(pf, t) if any(abs(m - nt) <= FLANK_TOL for m in pre[i])]
        rev = [j for j in find_all(pf, t[::-1]) if any(abs(m - (ct + WATER)) <= FLANK_TOL for m in pre[j])]
        for i in fwd + rev:
            cov |= set(range(i, i + n))
    return len(cov)


def near_palindrome(pep, k=7, d=2):
    r = pep[::-1]
    return any(sum(a != b for a, b in zip(pep[i:i + k], r[len(pep) - i - k:len(pep) - i])) <= d
               for i in range(len(pep) - k + 1))


def base(tag):
    """FASTag's baseSequence (inline X[Name] annotations dropped), I folded to L."""
    return C.fold(re.sub(r"\[[^\]]*\]", "", tag))


def read_tags(path):
    out = defaultdict(list)
    for r in C.rows(path):
        s = C.scan_of(r["spectrum"])
        if s is None:
            raise C.Invalid(f"{path}: spectrum without scan")
        out[s].append((base(r["tag"]), float(r["nterm_mass"]), float(r["cterm_mass"]), r["fasta_hit"]))
    return out


def same_bytes(a, b):
    """Byte identity of two outputs that may legitimately hold no data row (the shortlist of a sparse
    non-tryptic run); the OFF one must exist with its header line (FASTag writes one, src/Shortlist.h)."""
    if not os.path.exists(a):
        raise C.Invalid(f"missing {a}")
    da = open(a, "rb").read()
    if not any(l and not l.startswith(b"#") for l in da.splitlines()):
        raise C.Invalid(f"{a} has no header line")
    return os.path.exists(b) and da == open(b, "rb").read()


def same_on(off, on, same=C.same_nonempty):
    """Identity of an ON output with its OFF one. The OFF one is checked as `same` checks it (missing or empty:
    Invalid); an ON one that is missing although its job exited 0 is a difference (E2, NC1), never Invalid."""
    if not os.path.exists(on):
        same(off, off)
        return False
    return same(off, on)


def lines(path, arm="OFF"):
    """Lines of an output; a missing OFF output is Invalid, a missing ON output (exit 0) has none, and an ON output
    that does not decode (not UTF-8) gives None: an E2 (NC1) failure, never Invalid (r3d)."""
    if not os.path.exists(path):
        if arm == "ON":
            return []
        raise C.Invalid(f"missing {path}")
    try:
        with open(path) as f:
            return f.readlines()
    except UnicodeDecodeError:
        if arm == "ON":
            return None
        raise


def on_rows(path):
    """Data rows of an ON census: none when it is missing, empty or comments only, None when it does not decode
    (not UTF-8, r3d). FASTag exited 0, so each is an E2 failure; the OFF census goes through C.rows, which makes
    these Invalid."""
    if not os.path.exists(path):
        return []
    try:
        with open(path) as f:
            ls = [l for l in f if not l.startswith("#")]
    except UnicodeDecodeError:
        return None
    return list(csv.DictReader(ls, delimiter="\t")) if ls else []


def count(v):
    """A res_cover value as a count; None when empty, missing (a short row) or not a non-negative integer."""
    return int(v) if v is not None and re.fullmatch(r"[0-9]+", v) else None


def finished(W, arm, r):
    """Every job the scorer reads ran to the end: its directory holds rc 0 (run_lib.sh writes it; the runner is
    INVALID before scoring otherwise). Outputs missing from a finished ON job are the option's behaviour."""
    p = os.path.join(C.job_dir(W, arm, r), "rc")
    if not os.path.exists(p) or open(p).read().strip() != "0":
        raise C.Invalid(f"{arm} job {r['role']}__{r['run']} did not finish with exit 0 (missing {p} or rc != 0)")


def frozen_check(runs_tsv):
    """A preregistered run is scored only by the frozen scripts at the paths that run: FROZEN.sha256 beside this
    file must list, by absolute path and with the current sha256, every script of census-mirror/ and
    optins-common/ as they lie here, and the manifest given."""
    here = os.path.dirname(os.path.abspath(__file__))
    fz = os.path.join(here, "FROZEN.sha256")
    if not os.path.exists(fz):
        raise C.Invalid("no FROZEN.sha256 beside score.py: a preregistered run needs the freeze "
                        "(development dry runs set CENSUS_MIRROR_DEV)")
    listed = {}
    for line in open(fz):
        h, _, path = line.rstrip("\n").partition("  ")
        listed[path] = h
    common = os.path.normpath(os.path.join(here, "..", "optins-common"))
    need = [os.path.join(d, f) for d in (here, common) for f in sorted(os.listdir(d)) if f.endswith((".py", ".sh"))]
    need.append(os.path.abspath(runs_tsv))
    for path in need:
        if listed.get(path) != hashlib.sha256(open(path, "rb").read()).hexdigest():
            raise C.Invalid(f"{path} is not in FROZEN.sha256 or changed since the freeze")


def expected_strata(runs_tsv):
    """The preregistered held-out counts (frozen scripts only), or the dev manifest's (CENSUS_MIRROR_DEV) before
    the freeze."""
    dev = os.environ.get("CENSUS_MIRROR_DEV")
    if not dev:
        frozen_check(runs_tsv)
        return STRATA, "preregistered"
    if os.path.exists(os.path.join(os.path.dirname(os.path.abspath(__file__)), "FROZEN.sha256")):
        raise C.Invalid("CENSUS_MIRROR_DEV is refused once FROZEN.sha256 exists")
    try:
        return {k: int(v) for k, v in (x.split("=") for x in dev.split(","))}, "development"
    except ValueError:
        raise C.Invalid(f"CENSUS_MIRROR_DEV={dev!r}: expected e.g. T=6,C=2,P=2,F=2")


def finite(x):
    """JSON without Infinity/NaN: undefined ratios and shares are null."""
    if isinstance(x, float) and not math.isfinite(x):
        return None
    if isinstance(x, dict):
        return {k: finite(v) for k, v in x.items()}
    if isinstance(x, list):
        return [finite(v) for v in x]
    return x


def main():
    runs_tsv, W, out = sys.argv[1:4]
    strata_n, mode = expected_strata(runs_tsv)
    runs = C.load_manifest(runs_tsv, COLS, {"heldout": sum(strata_n.values()), "nofasta": 2 * len(strata_n)})
    have = Counter(r["stratum"] for r in runs if r["role"] == "heldout")
    if dict(have) != strata_n or Counter(r["stratum"] for r in runs if r["role"] == "nofasta") != Counter(
            {s: 2 for s in strata_n}):
        raise C.Invalid(f"strata {dict(have)}: the preregistration fixes {strata_n} and 2 no-FASTA runs each")
    held = {r["run"] for r in runs if r["role"] == "heldout"}
    if any(r["run"] not in held for r in runs if r["role"] == "nofasta"):
        raise C.Invalid("a no-FASTA control is not one of the held-out runs")
    P = lambda arm, r, f: os.path.join(C.job_dir(W, arm, r), f)
    inv = defaultdict(list); per = {}; strata = defaultdict(list); rep = defaultdict(Counter)
    valid = defaultdict(Counter)  # per stratum, OFF arm only: identified rows with a res_cover, with a right tag
    for r in runs:
        run, st = r["run"], r["stratum"]
        finished(W, "OFF", r); finished(W, "ON", r)
        if r["role"] == "nofasta":
            for f in ("tags.tsv", "census.tsv", "census_summary.tsv"):
                if not same_on(P("OFF", r, f), P("ON", r, f)):
                    inv["NC1"].append(f"{run} {f}")
            SB = lines(P("ON", r, "census_summary.tsv"), "ON")
            if SB is None:
                inv["NC1"].append(f"{run}: ON census_summary.tsv is not UTF-8")
            elif any(l.startswith("census\tmirror_folded\t") for l in SB):
                inv["NC1"].append(f"{run}: mirror_folded row")
            continue
        # -- validity, from the OFF arm alone (an ON arm that misbehaves is an E2 failure, never INVALID) --
        A = C.rows(P("OFF", r, "census.tsv"))
        if not A:
            raise C.Invalid(f"{run}: OFF census without data rows")
        for c in ("spectrum", "res_cover", "res_cover_exact"):
            if c not in A[0]:
                raise C.Invalid(f"{run}: census has no column {c}")
        if any(x["res_cover"] and count(x["res_cover"]) is None for x in A):
            raise C.Invalid(f"{run}: OFF census res_cover that is not a count")
        T = C.truth(r)
        C.join_check(run, T, {C.scan_of(x["spectrum"]) for x in A}, 300)
        tg = read_tags(P("OFF", r, "tags.tsv"))
        rc = {C.scan_of(x["spectrum"]) for x in A if x["res_cover"]}
        if len(set(tg) & rc) < 0.9 * len(rc) or len(set(tg) & rc) < 0.9 * len(tg):
            raise C.Invalid(f"{run}: tags.tsv and the census rows with a res_cover do not join "
                            f"({len(tg)} tag spectra, {len(rc)} rows, {len(set(tg) & rc)} shared)")
        um = ursgal_mods(r["truth"], run) if r["truth_kind"] == "ursgal" else {}
        nt = protein_starts(r["fasta"]) if r["truth_kind"] != "ursgal" else None
        tcs = {}; o = Counter()
        for x in A:
            s = C.scan_of(x["spectrum"])
            if s not in T or not x["res_cover"]:
                continue
            pep = T[s][0]
            if any(c not in MASS for c in pep) or (r["truth_kind"] == "ursgal" and um.get(s, 0) is None):
                o["unscored"] += 1; continue
            pre = prefix_sets(pep, r["label"], nt is not None and at_protein_nterm(pep, nt),
                              um.get(s) if r["truth_kind"] == "ursgal" else None)
            tcs[s] = (truth_cover(tg.get(s, []), pep, pre), len(pep))
        n_id, n_pl = len(tcs), sum(1 for tc, _ in tcs.values() if tc > 0)
        if o["unscored"] > 0.05 * (n_id + o["unscored"]):
            raise C.Invalid(f"{run}: {o['unscored']} identified rows without a usable modification model")
        if (n_id >= RUN_ADJ and n_pl < PLACED_SHARE * n_id) or (n_id >= RUN_MIN and n_pl < RUN_MIN_SHARE * n_id):
            raise C.Invalid(f"{run}: {n_id} identified rows, {n_pl} with a right tag (join or mod model)")
        valid[st]["ids"] += n_id; valid[st]["placed"] += n_pl
        # -- E2 invariants, then the paired measures --
        # an ON output that is missing, empty or comments only although FASTag exited 0 fails E2 (PREREG §5.1)
        for f in ("tags.tsv", "recon.tsv"):
            if not same_on(P("OFF", r, f), P("ON", r, f)):
                inv["E2"].append(f"{run} {f}")
        if not same_on(P("OFF", r, "shortlist.tsv"), P("ON", r, "shortlist.tsv"), same_bytes):
            inv["E2"].append(f"{run} shortlist.tsv")
        B = on_rows(P("ON", r, "census.tsv"))
        if B is None:
            inv["E2"].append(f"{run}: ON census.tsv is not UTF-8")
            continue
        if not B or list(A[0]) != list(B[0]) or len(A) != len(B) or any(
                x["spectrum"] != y["spectrum"] for x, y in zip(A, B)):
            # the option changed more than it says: an E2 failure, not an invalid execution (a rerun repeats it)
            inv["E2"].append(f"{run}: census missing, empty, or header or rows differ between arms")
            continue
        cols, bad, nch = set(), 0, 0
        for x, y in zip(A, B):
            # a short ON row reads None, a long one adds the key None: both are differences
            d = {c for c in set(x) | set(y) if x.get(c) != y.get(c)}
            if d:
                cols |= d; nch += 1
                a, b = count(x["res_cover"]), count(y["res_cover"])
                bad += a is None or b is None or y["res_cover_exact"] != "0" or b > a
        if cols - {"res_cover", "res_cover_exact"} or bad:
            inv["E2"].append(f"{run}: columns {sorted(map(str, cols))}, {bad} changed rows not folded down")
        SA, SB = lines(P("OFF", r, "census_summary.tsv")), lines(P("ON", r, "census_summary.tsv"), "ON") or []
        # an ON summary that does not decode (None) reads as no lines: it differs from the OFF one, so E2 fails
        mf = [l for l in SB if l.startswith("census\tmirror_folded\t")]
        f5 = mf[0].rstrip("\n").split("\t") if len(mf) == 1 else []
        if [l for l in SB if l not in mf] != SA or len(f5) != 5 or not f5[2].isdigit() \
                or int(f5[2]) < nch:
            inv["E2"].append(f"{run}: summary")
        else:
            rep[st]["mirror_folded"] += int(f5[2])
        rep[st]["rows_changed"] += nch
        o = Counter(unscored=o["unscored"])
        for x, y in zip(A, B):
            s = C.scan_of(x["spectrum"])
            if s not in tcs:
                continue
            if count(y["res_cover"]) is None:
                continue  # an ON row without a count: recorded under E2 above
            tc, L = tcs[s]
            a, b = count(x["res_cover"]), count(y["res_cover"])
            o["ids"] += 1; o["placed"] += tc > 0; o["over_off"] += a > L; o["over_on"] += b > L
            o["new"] += b > L >= a; o["err_off"] += abs(a - tc); o["err_on"] += abs(b - tc)
            o["palin"] += near_palindrome(T[s][0])
            chg = a != b or x["res_cover_exact"] != y["res_cover_exact"]
            o["changed"] += chg
            if chg:
                o["err_chg_off"] += abs(a - tc); o["err_chg_on"] += abs(b - tc)
            if b < a:  # a lowered count (E4)
                if tc == 0:
                    o["lowered_unadjudicable"] += 1
                    continue
                d = abs(b - tc) - abs(a - tc)
                o["fold_closer" if d < 0 else "fold_further" if d > 0 else "fold_tie"] += 1
                o["lowered_off_above_tc"] += a > tc
        if o["new"]:
            inv["E2"].append(f"{run}: {o['new']} new over-counts")
        per[run] = dict(o); strata[st].append(run)

    for st in strata_n:
        v = valid[st]
        if v["ids"] < STRATUM_IDS or v["placed"] < PLACED_SHARE * v["ids"]:
            raise C.Invalid(f"stratum {st}: {v['ids']} identified rows, {v['placed']} with a right tag")

    def pooled(rs):
        c = Counter()
        for x in rs:
            c.update(per[x])
        return c

    if set(strata) != set(strata_n):
        # every run of a stratum left out by E2 failures: FAIL whatever the other gates say
        gates = {"E2": {"failures": inv["E2"], "pass": False}, "NC1": {"failures": inv["NC1"], "pass": not inv["NC1"]}}
        json.dump(finite({"verdict": "FAIL", "mode": mode, "gates": gates, "per_run": per}), open(out, "w"),
                  indent=1, sort_keys=True)
        print(("DEV_" if mode == "development" else "") + "FAIL", json.dumps({k: v["pass"] for k, v in gates.items()}))
        return
    allr = [x for v in strata.values() for x in v]
    c = pooled(allr)
    ratio = c["over_on"] / c["over_off"] if c["over_off"] else float("inf")
    bs = C.boot(strata, lambda rs: (lambda b: b["over_on"] / b["over_off"] if b["over_off"] else float("inf"))(
        pooled(rs)))
    ub = bs[int(0.975 * len(bs)) - 1]  # 1,950th of 2,000 sorted replicates
    # E3 over the rows both arms count; none left (ON blanked every count of a stratum): undefined, so E3 fails
    e3m = lambda b: (b["err_on"] - b["err_off"]) / b["ids"] if b["ids"] else float("inf")
    e3 = e3m(c)
    e3s = {s: e3m(pooled(v)) for s, v in strata.items()}
    n4 = lambda b: b["fold_closer"] + b["fold_further"] + b["fold_tie"]
    share = lambda b: b["fold_closer"] / n4(b) if n4(b) else float("-inf")
    prec = share(c)
    bs4 = C.boot(strata, lambda rs: share(pooled(rs)))
    lb = bs4[int(0.025 * len(bs4))]  # 51st of 2,000 sorted replicates
    gates = {
        "E1": {"over_off": c["over_off"], "over_on": c["over_on"], "ratio": ratio, "boot_ub": ub,
               "decidable": c["over_off"] >= 100, "pass": c["over_off"] >= 100 and ratio <= 0.75 and ub < 1},
        "E2": {"failures": inv["E2"], "pass": not inv["E2"]},
        "E3": {"pooled": e3, "per_stratum": e3s, "pass": e3 <= 0.05 and all(v <= 0.10 for v in e3s.values())},
        "E4": {"closer": c["fold_closer"], "further": c["fold_further"], "tie": c["fold_tie"], "share": prec,
               "boot_lb": lb, "decidable": n4(c) >= 50, "pass": n4(c) >= 50 and prec > 0.5 and lb > 0.5},
        "NC1": {"failures": inv["NC1"], "pass": not inv["NC1"]},
    }
    failed = [k for k, g in gates.items() if not g["pass"] and g.get("decidable", True)]
    verdict = "PASS" if all(g["pass"] for g in gates.values()) else "FAIL" if failed else "NOT_DECIDABLE"
    reported = {"per_stratum": {s: dict(pooled(v)) for s, v in strata.items()},
                "validity_off": {s: dict(v) for s, v in valid.items()},
                "summary": {s: dict(x) for s, x in rep.items()},
                "e4_per_stratum": {s: share(pooled(v)) for s, v in strata.items()},
                "lowered": {"adjudicable": n4(c), "unadjudicable": c["lowered_unadjudicable"],
                            "adjudicable_with_off_above_truth_cover": c["lowered_off_above_tc"]},
                "near_palindrome_share": c["palin"] / c["ids"] if c["ids"] else None,
                "error_on_changed_rows": {"rows": c["changed"], "off": c["err_chg_off"], "on": c["err_chg_on"]}}
    json.dump(finite({"verdict": verdict, "mode": mode, "gates": gates, "reported": reported, "per_run": per}),
              open(out, "w"), indent=1, sort_keys=True)
    print(("DEV_" if mode == "development" else "") + verdict, json.dumps({k: v["pass"] for k, v in gates.items()}))


if __name__ == "__main__":
    try:
        main()
    except (C.Invalid, KeyError, ValueError, FileNotFoundError, IndexError) as e:
        print(f"INVALID input: {e!r}", file=sys.stderr)
        sys.exit(2)
