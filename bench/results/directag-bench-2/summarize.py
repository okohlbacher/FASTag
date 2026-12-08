#!/usr/bin/env python3
"""directag-bench-2 analysis (PREREG.md section 7, frozen). Standard library only.

usage: summarize.py SESSION_DIR OUT_DIR [--release-label fastag-1.21.6]
SESSION_DIR is one session written by bench2.sh (raw.tsv, runs.tsv, inputs.tsv, readability.tsv, COMPLETE).

Writes cells.tsv, ratios.tsv, classes.tsv (classes, size tiers, all), b1.tsv, b2.tsv, accounting.tsv and HEADLINE.md. HEADLINE.md is
either the complete paragraph with every triggered qualifier, or a diagnostic saying why there is none.
"""
import csv, os, statistics as st, sys
from decimal import Decimal, ROUND_HALF_UP

CAP = 10800.0
THREADS = (1, 8, 32, 128)
CLASS_NAMES = {"orbitrap-hcd": "Orbitrap HCD", "iontrap-cid": "ion-trap CID", "timstof-ddapasef": "timsTOF ddaPASEF",
               "qtof": "Q-TOF", "astral": "Orbitrap Astral"}
MIN_COHORT, MIN_CLASSES = 8, 4
TIERS = (("small",), ("medium",), ("large",))  # by MGF blocks, see tier()


def read(p):
    return list(csv.DictReader(open(p), delimiter="\t"))


def fmt(x):
    """Two significant figures, half up, decimal arithmetic (PREREG 7.6): 0.84 -> 0.84, 146 -> 150, 31.25 -> 31."""
    d = Decimal(repr(float(x)))
    if d == 0:
        return "0"
    q = Decimal(1).scaleb(d.adjusted() - 1)
    return format(d.quantize(q, rounding=ROUND_HALF_UP).normalize(), "f")


def tier(b):
    return "small" if b < 50000 else "medium" if b <= 150000 else "large"


class Agg:
    """Median and range of per-run ratios, some of which are lower bounds (censored DirecTag cells).
    A lower bound can only rise, so: the median is a lower bound if any member is; the max is a lower bound if any
    member is; the min is a lower bound if the run attaining it is (PREREG 7.3)."""

    def __init__(self, items):  # items: list of (value, run_id, is_lower_bound)
        self.items = sorted(items)
        self.n = len(items)

    def __bool__(self):
        return self.n > 0

    def med(self):
        return st.median(v for v, _, _ in self.items)

    def any_lb(self):
        return any(lb for _, _, lb in self.items)

    def text(self, word="ratio"):
        lo, hi = self.items[0], self.items[-1]
        ge = lambda b: "≥" if b else ""
        return (f"{ge(lo[2])}{fmt(lo[0])}× ({lo[1]}) to {ge(self.any_lb())}{fmt(hi[0])}× ({hi[1]}) "
                f"(median {ge(self.any_lb())}{fmt(self.med())}×)")

    def cols(self):
        lo, hi = self.items[0], self.items[-1]
        return [self.n, f"{self.med():.3f}", int(self.any_lb()), f"{lo[0]:.3f}", lo[1], f"{hi[0]:.3f}", hi[1]]


def main():
    sd, out = sys.argv[1], sys.argv[2]
    release = sys.argv[sys.argv.index("--release-label") + 1] if "--release-label" in sys.argv else "fastag-1.21.6"
    os.makedirs(out, exist_ok=True)
    runs = read(os.path.join(sd, "runs.tsv"))
    meta = {r["id"]: r for r in runs}
    blocks = {r["file"][:-4]: int(r["mgf_blocks"]) for r in read(os.path.join(sd, "inputs.tsv"))
              if r["file"].endswith(".mgf")}
    raw = read(os.path.join(sd, "raw.tsv"))
    complete = os.path.exists(os.path.join(sd, "COMPLETE"))
    rdp = os.path.join(sd, "readability.tsv")
    readab = {(r[0], r[1]): r[2] for r in csv.reader(open(rdp), delimiter="\t")} if os.path.exists(rdp) else {}
    sessions = {r["session"] for r in raw}
    assert len(sessions) == 1, f"raw.tsv mixes sessions {sessions}"
    keys = [(r["arm"], r["tool"], r["id"], r["input"], r["threads"], r["rep"]) for r in raw]
    assert len(keys) == len(set(keys)), "duplicate (arm, tool, id, input, threads, rep) rows"
    ft_label = {r["build"] for r in raw if r["tool"] == "fastag"}
    assert len(ft_label) == 1, f"FASTag builds {ft_label}"
    ft_label = ft_label.pop()

    # cells (PREREG 7.1)
    def cells_of(rows):
        cells, groups = {}, {}
        for r in rows:
            groups.setdefault((r["arm"], r["tool"], r["id"], int(r["threads"])), []).append(r)
        for k, rs in groups.items():
            statuses = ",".join(sorted(r["status"] for r in rs))
            if len(rs) != 3 or any(r["status"] not in ("ok", "capped") for r in rs):
                cells[k] = dict(state="invalid", statuses=f"n={len(rs)}:{statuses}")
                continue
            order = sorted(rs, key=lambda r: float("inf") if r["status"] == "capped" else float(r["wall_s"]))
            if order[1]["status"] == "capped":
                cells[k] = dict(state="censored", wall=CAP, statuses=statuses)
                continue
            ok = [r for r in rs if r["status"] == "ok"]
            cells[k] = dict(state="exact", statuses=statuses, wall=float(order[1]["wall_s"]),
                            cpu=st.median(float(r["user_s"]) + float(r["sys_s"]) for r in ok),
                            rss=st.median(float(r["maxrss_kb"]) for r in ok) / 1024.0)
        return cells

    counted = [r for r in raw if r["arm"] != "warmup"]
    cells = cells_of(counted)
    with open(os.path.join(out, "cells.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["arm", "tool", "id", "class", "threads", "state", "statuses", "wall_med_s", "cpu_med_s",
                    "rss_med_mib"])
        for k in sorted(cells):
            c = cells[k]
            w.writerow([*k[:3], meta[k[2]]["class"], k[3], c["state"], c["statuses"],
                        f"{c['wall']:.2f}" if "wall" in c else "", f"{c['cpu']:.2f}" if "cpu" in c else "",
                        f"{c['rss']:.1f}" if "rss" in c else ""])

    # cohort (PREREG 7.2): DirecTag warm-up readable or unresolved, FASTag exact at all four thread counts, DirecTag
    # exact or censored at all four
    def cohort_of(cells):
        co = []
        for rid in meta:
            if readab.get((rid, "directag")) not in ("readable", "unresolved"):
                continue
            fa = [cells.get(("A", "fastag", rid, t)) for t in THREADS]
            da = [cells.get(("A", "directag", rid, t)) for t in THREADS]
            if all(c and c["state"] == "exact" for c in fa) and all(c and c["state"] in ("exact", "censored") for c in da):
                co.append(rid)
        return co

    def ratios_of(cells, co):
        rs = []
        for rid in co:
            for t in THREADS:
                fa, da = cells[("A", "fastag", rid, t)], cells[("A", "directag", rid, t)]
                exact = da["state"] == "exact"
                rs.append(dict(id=rid, cls=meta[rid]["class"], t=t, s=da["wall"] / fa["wall"], lb=not exact,
                               m=da["rss"] / fa["rss"] if exact else None,
                               c=da["cpu"] / fa["cpu"] if exact else None))
        return rs

    cohort = cohort_of(cells)
    ratios = ratios_of(cells, cohort)
    with open(os.path.join(out, "ratios.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "class", "threads", "wall_D_over_F", "wall_lower_bound", "rss_D_over_F", "cpu_D_over_F"])
        for r in ratios:
            w.writerow([r["id"], r["cls"], r["t"], f"{r['s']:.3f}", int(r["lb"]),
                        "" if r["m"] is None else f"{r['m']:.3f}", "" if r["c"] is None else f"{r['c']:.3f}"])

    def agg(sel, key, rs=None):
        rs = ratios if rs is None else rs
        return Agg([(r[key], r["id"], r["lb"] if key == "s" else False) for r in rs if sel(r) and r[key] is not None])

    head = ["n", "med", "med_is_lower_bound", "min", "min_run", "max", "max_run"]
    with open(os.path.join(out, "classes.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["group", "threads"] + [f"wall_{h}" for h in head] + [f"rss_{h}" for h in head]
                   + [f"cpu_{h}" for h in head])
        groups = [(CLASS_NAMES[c], lambda r, c=c: r["cls"] == c) for c in CLASS_NAMES]
        groups += [(f"tier {name}", lambda r, name=name: tier(blocks[r["id"]]) == name) for (name,) in TIERS]
        groups += [("ALL", lambda r: True)]
        for name, g in groups:
            for t in THREADS:
                sel = lambda r, g=g, t=t: g(r) and r["t"] == t
                if not any(sel(r) for r in ratios):
                    continue
                row = [name, t]
                for key in ("s", "m", "c"):
                    a = agg(sel, key)
                    row += a.cols() if a else [0] + [""] * 6
                w.writerow(row)
        for t in THREADS:  # weighting check: median of class medians
            for key in ("s", "m"):
                cm = [agg(lambda r, c=c: r["cls"] == c and r["t"] == t, key) for c in CLASS_NAMES]
                cm = [a.med() for a in cm if a]
                if cm:
                    w.writerow([f"MEDIAN_OF_CLASS_MEDIANS_{'wall' if key == 's' else 'rss'}", t, len(cm),
                                f"{st.median(cm):.3f}"])

    # B1 and B2 (PREREG 7.8)
    with open(os.path.join(out, "b1.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "threads", "fastag_mzml_over_mgf_wall"])
        for rid in meta:
            for t in THREADS:
                a, b = cells.get(("A", "fastag", rid, t)), cells.get(("B1", "fastag", rid, t))
                if a and b and a["state"] == b["state"] == "exact":
                    w.writerow([rid, t, f"{b['wall'] / a['wall']:.3f}"])
    b2 = []
    for rid in cohort:
        a, b = cells.get(("A", "directag", rid, 128)), cells.get(("B2", "directag2", rid, 128))
        if a and b and a["state"] == b["state"] == "exact":
            b2.append((b["wall"] / a["wall"], rid))
    with open(os.path.join(out, "b2.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "directag_5211b18_over_21142_wall_128t"])
        for v, rid in b2:
            w.writerow([rid, f"{v:.3f}"])
    g_b2 = st.median(v for v, _ in b2) if b2 else None

    # sensitivity (PREREG 7.9)
    clean = [r for r in counted if r["contended"] == "0" and float(r["load_per_core_after"]) <= 0.5]
    cohort_s = cohort_of(cells_of(clean))
    ratios_s = ratios_of(cells_of(clean), cohort_s)
    s128 = agg(lambda r: r["t"] == 128, "s")
    s128_s = agg(lambda r: r["t"] == 128, "s", ratios_s)

    # accounting (PREREG 7.2)
    fates = {}
    for rid in meta:
        rd = readab.get((rid, "directag"))
        if rd == "unreadable":
            fates[rid] = "DirecTag 1.4.21142 cannot read the MGF"
        elif rid in cohort:
            fates[rid] = "in cohort"
        elif rd is None:
            fates[rid] = "not attempted"
        else:
            bad = []
            for tool in ("fastag", "directag"):
                for t in THREADS:
                    c = cells.get(("A", tool, rid, t))
                    if c is None:
                        bad.append(f"{tool} t{t} missing")
                    elif c["state"] == "invalid" or (tool == "fastag" and c["state"] != "exact"):
                        bad.append(f"{tool} t{t} {c['state']} ({c['statuses']})")
            fates[rid] = "failed measurement: " + "; ".join(bad)
    with open(os.path.join(out, "accounting.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "accession", "class", "mgf_blocks", "directag_warmup", "directag2_warmup", "fate"])
        for rid in meta:
            w.writerow([rid, meta[rid]["accession"], meta[rid]["class"], blocks.get(rid, ""),
                        readab.get((rid, "directag"), ""), readab.get((rid, "directag2"), ""), fates[rid]])

    # headline (PREREG 7.5-7.6)
    L = ["# directag-bench-2 headline (generated by summarize.py)", ""]
    if ft_label != release:
        L += [f"PROVISIONAL: FASTag build {ft_label}, not the release {release}; this session's wording is not for "
              "publication (PREREG 2).", ""]
    classes = [c for c in CLASS_NAMES if any(meta[rid]["class"] == c for rid in cohort)]
    problems = []
    if not complete:
        problems.append("the session is not COMPLETE (bench2.sh grid check)")
    open_fates = {k: v for k, v in fates.items() if v != "in cohort" and not v.startswith("DirecTag")}
    if open_fates:
        problems.append("inputs neither in the cohort nor unreadable: " +
                        "; ".join(f"{k}: {v}" for k, v in open_fates.items()))
    if len(cohort) < MIN_COHORT:
        problems.append(f"cohort {len(cohort)} < {MIN_COHORT}")
    if len(classes) < MIN_CLASSES:
        problems.append(f"cohort covers {len(classes)} classes < {MIN_CLASSES}")
    if problems:
        L.append("NO GENERAL WORDING: " + " | ".join(problems))
    else:
        s, s1 = agg(lambda r: r["t"] == 128, "s"), agg(lambda r: r["t"] == 1, "s")
        m = agg(lambda r: r["t"] == 128, "m")
        mtxt = (f"the DirecTag/FASTag peak-memory ratio {m.text()}" + (f" over the {m.n} runs where DirecTag finished"
                if m.n < len(cohort) else "")) if m else "no peak-memory ratio (every DirecTag cell reached the limit)"
        sent = (f"On these {len(cohort)} selected public ProteomeXchange runs "
                f"({', '.join(CLASS_NAMES[c] for c in classes)}), tagged from identical MGF files written before "
                f"timing (conversion not timed), with DirecTag's settings and both tools on the same 128 cores of one "
                f"node, the DirecTag 1.4.21142/FASTag ({ft_label}) wall-time ratio was {s.text()}, and {mtxt}. "
                f"On one core the wall-time ratio was {s1.text()}.")
        quals = []
        unread = [rid for rid, f in fates.items() if f.startswith("DirecTag")]
        if unread:
            named = ", ".join(u + " " + meta[u]["accession"] for u in unread)
            quals.append(f"DirecTag 1.4.21142 could not read the MGF of {len(unread)} of the {len(meta)} runs "
                         f"({named}).")
        for t in THREADS:
            for c in classes:
                a = agg(lambda r, c=c, t=t: r["cls"] == c and r["t"] == t, "s")
                if a and a.med() < 2:
                    quals.append(f"For {CLASS_NAMES[c]} at {t} thread{'s' if t > 1 else ''} the median wall-time "
                                 f"ratio was {'at least ' if a.any_lb() else 'only '}{fmt(a.med())}×.")
        for key, what in (("s", "took longer than DirecTag"), ("m", "used more peak memory than DirecTag")):
            hits = {}
            for r in ratios:
                if r[key] is not None and r[key] < 1 and not (key == "s" and r["lb"]):
                    hits.setdefault(r["id"], []).append(str(r["t"]))
            if hits:
                quals.append(f"FASTag {what} on " + ", ".join(f"{k} (threads {', '.join(v)})" for k, v in hits.items())
                             + ".")
        if any(r["lb"] for r in ratios):
            quals.append("Values marked ≥ are lower bounds: DirecTag reached the 3 h limit on " +
                         ", ".join(sorted({f"{r['id']} ({r['t']} thread{'s' if r['t'] > 1 else ''})" for r in ratios
                                           if r["lb"]})) + ".")
        if g_b2 is None:
            quals.append("No run had a complete comparison with the 2024 ProteoWizard build of DirecTag (5211b18).")
        elif g_b2 > 1.5 or g_b2 < 1 / 1.5:
            quals.append(f"A 2024 ProteoWizard build of DirecTag (5211b18) took {fmt(g_b2)}× the wall time of "
                         f"1.4.21142 at 128 threads (median over {len(b2)} runs).")
        if not s128_s:
            quals.append("The load sensitivity check had no runs left (every run had a busy-node repetition).")
        elif abs(s128_s.med() / s128.med() - 1) > 0.25:
            quals.append(f"Without repetitions on a busy node the 128-thread median would be {fmt(s128_s.med())}× "
                         f"(over {s128_s.n} runs).")
        L.append(sent + (" " + " ".join(quals) if quals else ""))
    L += ["", f"B2 comparisons: {len(b2)}; sensitivity cohort: {len(cohort_s)}", "",
          "| id | class | fate |", "|---|---|---|"] + [f"| {k} | {meta[k]['class']} | {v} |" for k, v in fates.items()]
    open(os.path.join(out, "HEADLINE.md"), "w").write("\n".join(L) + "\n")
    print("\n".join(L))


if __name__ == "__main__":
    main()
