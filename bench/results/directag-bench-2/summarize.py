#!/usr/bin/env python3
"""directag-bench-2 analysis (PREREG.md section 7, frozen). Standard library only.

usage: summarize.py SESSION_DIR OUT_DIR
SESSION_DIR holds raw.tsv, runs.tsv, inputs.tsv and STATUS as written by bench2.sh (one session = one campaign).

Writes cells.tsv, ratios.tsv, classes.tsv, tiers.tsv, b1.tsv, b2.tsv, accounting.tsv and HEADLINE.md. HEADLINE.md is
either the complete publishable paragraph with every triggered qualifier, or a diagnostic saying why there is none.
"""
import csv, os, statistics as st, sys
from decimal import Decimal, ROUND_HALF_UP

CAP = 10800.0
THREADS = (1, 8, 32, 128)
CLASS_NAMES = {"orbitrap-hcd": "Orbitrap HCD", "iontrap-cid": "ion-trap CID", "timstof-ddapasef": "timsTOF ddaPASEF",
               "qtof": "Q-TOF", "astral": "Orbitrap Astral"}
MIN_COHORT, MIN_CLASSES = 8, 4


def read(p):
    return list(csv.DictReader(open(p), delimiter="\t"))


def fmt(x):
    """Displayed ratio: two significant figures, half up, in decimal arithmetic (PREREG 7.6)."""
    d = Decimal(repr(x))
    q = Decimal("0.1") if d < 10 else Decimal("1")
    return str(d.quantize(q, rounding=ROUND_HALF_UP))


def summ(vals):
    """vals: list of (value, id) -> (median, (min, id), (max, id))."""
    if not vals:
        return None
    v = sorted(vals)
    return st.median(x for x, _ in v), v[0], v[-1]


def main():
    sd, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    runs = read(os.path.join(sd, "runs.tsv"))
    meta = {r["id"]: r for r in runs}
    blocks = {r["file"][:-4]: int(r["mgf_blocks"]) for r in read(os.path.join(sd, "inputs.tsv"))
              if r["file"].endswith(".mgf")}
    raw = read(os.path.join(sd, "raw.tsv"))
    complete = os.path.exists(os.path.join(sd, "COMPLETE"))
    sessions = {r["session"] for r in raw}
    assert len(sessions) == 1, f"raw.tsv mixes sessions {sessions}"
    keys = [(r["arm"], r["tool"], r["id"], r["input"], r["threads"], r["rep"]) for r in raw]
    assert len(keys) == len(set(keys)), "duplicate (arm, tool, id, input, threads, rep) rows"
    ft_label = {r["build"] for r in raw if r["tool"] == "fastag"}
    assert len(ft_label) == 1, f"FASTag builds {ft_label}"
    ft_label = ft_label.pop()

    # readability from DirecTag 1.4.21142's warm-up (PREREG 6.3): confirmed unreadable / unresolved / readable
    read_state = {}
    for r in raw:
        if r["arm"] == "warmup" and r["tool"] == "directag":
            sp = r["spectra_read"]
            if r["status"] == "capped":
                read_state[r["id"]] = "unresolved"
            elif sp in ("NA", "") or int(sp) < int(0.9 * blocks[r["id"]]):
                read_state[r["id"]] = "unreadable"
            else:
                read_state[r["id"]] = "readable"

    # cells (PREREG 7.1): 3 reps; each rep ok or capped; capped reps sort as +inf; the cell is
    #   exact     when the median rep is ok,
    #   censored  when the median rep is capped (value = CAP, a lower bound on the time),
    #   invalid   otherwise (fewer than 3 reps, or any rep failed: tool_fail, short_read, no_output, telemetry_fail)
    def cells_of(rows):
        cells = {}
        groups = {}
        for r in rows:
            groups.setdefault((r["arm"], r["tool"], r["id"], int(r["threads"])), []).append(r)
        for k, rs in groups.items():
            if len(rs) != 3 or any(r["status"] not in ("ok", "capped") for r in rs):
                cells[k] = dict(state="invalid", n=len(rs), statuses=",".join(sorted(r["status"] for r in rs)))
                continue
            order = sorted(rs, key=lambda r: float("inf") if r["status"] == "capped" else float(r["wall_s"]))
            mid = order[1]
            if mid["status"] == "capped":
                cells[k] = dict(state="censored", wall=CAP, n=3, statuses="capped")
                continue
            ok = [r for r in rs if r["status"] == "ok"]
            cells[k] = dict(state="exact", n=3, statuses=",".join(sorted(r["status"] for r in rs)),
                            wall=float(mid["wall_s"]),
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

    # paired cohort (PREREG 7.2): readable inputs whose FASTag cells are exact at all four thread counts and whose
    # DirecTag cells are exact or censored at all four
    def cohort_of(cells):
        co = []
        for rid in meta:
            if read_state.get(rid) == "unreadable":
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
                rs.append(dict(id=rid, cls=meta[rid]["class"], t=t, s=da["wall"] / fa["wall"],
                               m=da["rss"] / fa["rss"] if "rss" in da else None,
                               c=da["cpu"] / fa["cpu"] if "cpu" in da else None, lb=da["state"] == "censored"))
        return rs

    cohort = cohort_of(cells)
    ratios = ratios_of(cells, cohort)
    with open(os.path.join(out, "ratios.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "class", "threads", "speed_D_over_F", "rss_D_over_F", "cpu_D_over_F", "speed_lower_bound"])
        for r in ratios:
            w.writerow([r["id"], r["cls"], r["t"], f"{r['s']:.3f}", "" if r["m"] is None else f"{r['m']:.3f}",
                        "" if r["c"] is None else f"{r['c']:.3f}", int(r["lb"])])

    def group(sel, key):
        vals = [(r[key], r["id"]) for r in ratios if sel(r) and r[key] is not None]
        return summ(vals)

    with open(os.path.join(out, "classes.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["class", "threads", "n", "speed_med", "speed_min", "speed_max", "rss_med", "rss_min", "rss_max",
                    "cpu_med", "cpu_min", "cpu_max"])
        for cls in list(CLASS_NAMES) + ["ALL"]:
            for t in THREADS:
                sel = lambda r: r["t"] == t and (cls == "ALL" or r["cls"] == cls)
                n = sum(1 for r in ratios if sel(r))
                if not n:
                    continue
                row = [cls, t, n]
                for key in ("s", "m", "c"):
                    g = group(sel, key)
                    row += [f"{g[0]:.3f}", f"{g[1][0]:.3f}", f"{g[2][0]:.3f}"] if g else ["", "", ""]
                w.writerow(row)
        # sensitivity to weighting: median of class medians
        for t in THREADS:
            cm = [st.median(r["s"] for r in ratios if r["t"] == t and r["cls"] == c)
                  for c in CLASS_NAMES if any(r["t"] == t and r["cls"] == c for r in ratios)]
            if cm:
                w.writerow(["MEDIAN_OF_CLASS_MEDIANS", t, len(cm), f"{st.median(cm):.3f}"] + [""] * 8)

    # size tiers by MGF blocks (PREREG 7.7): small < 50,000, medium 50,000-150,000, large > 150,000
    def tier(rid):
        b = blocks[rid]
        return "small" if b < 50000 else "medium" if b <= 150000 else "large"
    with open(os.path.join(out, "tiers.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["tier", "threads", "n", "speed_med", "rss_med"])
        for tr in ("small", "medium", "large"):
            for t in THREADS:
                rs = [r for r in ratios if r["t"] == t and tier(r["id"]) == tr]
                if rs:
                    w.writerow([tr, t, len(rs), f"{st.median(r['s'] for r in rs):.3f}",
                                f"{st.median(r['m'] for r in rs if r['m'] is not None):.3f}"])

    # B1: FASTag mzML / MGF wall ratio; B2: DirecTag 5211b18 / 1.4.21142 wall at 128 threads (PREREG 7.8)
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

    # sensitivity (PREREG 7.9): drop reps that ran contended or with load per core after > 0.5; a cell needs its 3 reps
    # to stay a cell, so an affected cell drops out and the cohort is recomputed
    clean = [r for r in counted if r["contended"] == "0" and float(r["load_per_core_after"]) <= 0.5]
    cells_s = cells_of(clean)
    cohort_s = cohort_of(cells_s)
    ratios_s = ratios_of(cells_s, cohort_s)
    med = lambda rs, t: st.median(r["s"] for r in rs if r["t"] == t) if any(r["t"] == t for r in rs) else None
    s128, s128_s = med(ratios, 128), med(ratios_s, 128)

    # accounting: every planned input has one fate
    fates = {}
    for rid in meta:
        if read_state.get(rid) == "unreadable":
            fates[rid] = "DirecTag 1.4.21142 cannot read the MGF"
        elif rid in cohort:
            fates[rid] = "in cohort"
        elif rid not in read_state:
            fates[rid] = "not attempted"
        else:
            bad = [f"{k[1]} t{k[3]} {c['state']} ({c['statuses']})" for k, c in cells.items()
                   if k[0] == "A" and k[2] == rid and c["state"] == "invalid"]
            fates[rid] = "failed measurement: " + ("; ".join(bad) if bad else read_state.get(rid, "?"))
    with open(os.path.join(out, "accounting.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "accession", "class", "mgf_blocks", "fate"])
        for rid in meta:
            w.writerow([rid, meta[rid]["accession"], meta[rid]["class"], blocks.get(rid, ""), fates[rid]])

    # headline (PREREG 7.4-7.5)
    L = ["# directag-bench-2 headline (generated by summarize.py)", ""]
    classes = [c for c in CLASS_NAMES if any(meta[rid]["class"] == c for rid in cohort)]
    problems = []
    if not complete:
        problems.append("the session is not COMPLETE (bench2.sh grid check)")
    if any(f in ("not attempted",) or f.startswith("failed") for f in fates.values()):
        problems.append("not every input is accounted for as 'in cohort' or 'cannot read': " +
                        "; ".join(f"{k}: {v}" for k, v in fates.items() if v not in ("in cohort",) and
                                  not v.startswith("DirecTag")))
    if len(cohort) < MIN_COHORT:
        problems.append(f"cohort {len(cohort)} < {MIN_COHORT}")
    if len(classes) < MIN_CLASSES:
        problems.append(f"cohort covers {len(classes)} classes < {MIN_CLASSES}")
    if problems:
        L.append("NO GENERAL WORDING: " + " | ".join(problems))
    else:
        s = group(lambda r: r["t"] == 128, "s"); m = group(lambda r: r["t"] == 128, "m")
        s1 = group(lambda r: r["t"] == 1, "s")
        lbs = {r["id"] for r in ratios if r["lb"] and r["t"] in (1, 128)}
        def ep(x, rid, lb_ok=True):
            return f"{fmt(x)}{'+' if lb_ok and rid in lbs else ''}× ({rid})"
        unread = [rid for rid, f in fates.items() if f.startswith("DirecTag")]
        sent = (f"On {len(cohort)} public ProteomeXchange runs ({', '.join(CLASS_NAMES[c] for c in classes)}), tagged "
                f"from identical MGF files written before timing (conversion not timed), with DirecTag's settings and "
                f"both tools on the same 128 cores of one node, FASTag ({ft_label}) took {ep(*s[1])} to {ep(*s[2])} "
                f"less wall time than DirecTag 1.4.21142 (median {fmt(s[0])}×), and DirecTag's peak memory was "
                f"{ep(*m[1], lb_ok=False)} to {ep(*m[2], lb_ok=False)} FASTag's (median {fmt(m[0])}×). "
                f"On one core the wall-time ratio was {ep(*s1[1])} to {ep(*s1[2])} (median {fmt(s1[0])}×).")
        quals = []
        if unread:
            named = ", ".join(u + " " + meta[u]["accession"] for u in unread)
            quals.append(f"DirecTag 1.4.21142 could not read the MGF of {len(unread)} of the {len(meta)} runs "
                         f"({named}).")
        for t in THREADS:
            for c in classes:
                rs = [r["s"] for r in ratios if r["t"] == t and r["cls"] == c]
                if rs and st.median(rs) < 2:
                    quals.append(f"For {CLASS_NAMES[c]} at {t} thread{'s' if t > 1 else ''} the median wall-time "
                                 f"ratio was only {fmt(st.median(rs))}×.")
            slow = [r["id"] for r in ratios if r["t"] == t and r["s"] < 1]
            if slow:
                quals.append(f"At {t} thread{'s' if t > 1 else ''} FASTag was slower than DirecTag on "
                             f"{', '.join(slow)}.")
            big = [r["id"] for r in ratios if r["t"] == t and r["m"] is not None and r["m"] < 1]
            if big:
                quals.append(f"At {t} thread{'s' if t > 1 else ''} FASTag used more peak memory than DirecTag on "
                             f"{', '.join(big)}.")
        if lbs:
            quals.append("Ratios marked + are lower bounds: DirecTag reached the 3 h limit.")
        if g_b2 is not None and (g_b2 > 1.5 or g_b2 < 1 / 1.5):
            quals.append(f"A 2024 ProteoWizard build of DirecTag (5211b18) took {fmt(g_b2)}× the wall time of "
                         f"1.4.21142 at 128 threads (median over {len(b2)} runs).")
        if s128 and s128_s and abs(s128_s / s128 - 1) > 0.25:
            quals.append(f"Without runs on a busy node the 128-thread median would be {fmt(s128_s)}× "
                         f"(over {len(cohort_s)} runs).")
        L.append(sent + (" " + " ".join(quals) if quals else ""))
    L += ["", "| id | class | fate |", "|---|---|---|"] + [f"| {k} | {meta[k]['class']} | {v} |" for k, v in fates.items()]
    open(os.path.join(out, "HEADLINE.md"), "w").write("\n".join(L) + "\n")
    print("\n".join(L))


if __name__ == "__main__":
    main()
