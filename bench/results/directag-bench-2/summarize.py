#!/usr/bin/env python3
"""directag-bench-2: per-cell medians, ratios and the headline (PREREG.md section 7). Standard library only.

usage: summarize.py runs.tsv raw.tsv out_dir [--ft-label LABEL]

Writes cells.tsv (one row per arm/tool/input/threads), ratios.tsv (arm A, one row per input/threads),
classes.tsv (per class and thread count) and HEADLINE.md (the frozen wording, filled in).
"""
import csv, statistics as st, sys, os
from collections import defaultdict

CLASS_NAMES = {"orbitrap-hcd": "Orbitrap HCD", "iontrap-cid": "ion-trap CID", "timstof-ddapasef": "timsTOF ddaPASEF",
               "qtof": "Q-TOF", "astral": "Orbitrap Astral"}


def fnum(x):
    try:
        return float(x)
    except (TypeError, ValueError):
        return None


def rnd(r):
    """Ratios are rounded down: one decimal below 10, integers from 10 (PREREG 7.4)."""
    if r is None:
        return "n/a"
    return f"{int(r * 10) / 10:.1f}" if r < 10 else f"{int(r)}"


def main():
    runs_p, raw_p, out = sys.argv[1:4]
    ft_label = sys.argv[sys.argv.index("--ft-label") + 1] if "--ft-label" in sys.argv else None
    os.makedirs(out, exist_ok=True)
    runs = list(csv.DictReader(open(runs_p), delimiter="\t"))
    meta = {r["id"]: r for r in runs}
    raw = [r for r in csv.DictReader(open(raw_p), delimiter="\t") if r["arm"] != "warmup"]
    if ft_label:
        raw = [r for r in raw if r["tool"] != "fastag" or r["build"] == ft_label]

    # cells: a run counts when it exited 0 or was capped (capped runs enter with wall = cap; PREREG 6.5)
    cells = defaultdict(list)
    for r in raw:
        ok = r["exit"] == "0" or r["capped"] == "1"
        cells[(r["arm"], r["tool"], r["id"], int(r["threads"]))].append((ok, r))
    cell = {}
    with open(os.path.join(out, "cells.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["arm", "tool", "id", "class", "threads", "n", "n_ok", "capped", "wall_med_s", "cpu_med_s",
                    "rss_med_mb", "spectra_read", "tag_lines"])
        for k in sorted(cells):
            rs = [r for ok, r in cells[k] if ok]
            if not rs:
                cell[k] = None
                w.writerow([*k[:3], meta[k[2]]["class"], k[3], len(cells[k]), 0, 0, "", "", "", "", ""])
                continue
            wall = st.median(fnum(r["wall_s"]) for r in rs)
            cpu = st.median(fnum(r["user_s"]) + fnum(r["sys_s"]) for r in rs)
            rss = st.median(fnum(r["maxrss_kb"]) for r in rs) / 1024
            capped = sum(r["capped"] == "1" for r in rs)
            cell[k] = dict(wall=wall, cpu=cpu, rss=rss, capped=capped)
            w.writerow([*k[:3], meta[k[2]]["class"], k[3], len(cells[k]), len(rs), capped, f"{wall:.2f}",
                        f"{cpu:.2f}", f"{rss:.1f}", rs[0]["spectra_read"], rs[0]["out_lines"]])

    # readability (PREREG 6.3): DirecTag arm A rep 1 at 128 threads, exit 0 and >= 90 % of the MGF blocks
    blocks = {}
    for row in csv.DictReader(open(os.path.join(os.path.dirname(raw_p), "..", "inputs.tsv")), delimiter="\t"):
        if row["file"].endswith(".mgf"):
            blocks[row["file"][:-4]] = int(row["mgf_blocks"])
    readable = {}
    for r in raw:
        if r["arm"] == "A" and r["tool"] == "directag" and r["threads"] == "128" and r["rep"] == "1":
            sp = fnum(r["spectra_read"]) or 0
            readable[r["id"]] = r["exit"] == "0" and blocks.get(r["id"], 0) > 0 and sp >= 0.9 * blocks[r["id"]]

    # ratios, arm A
    ratios = []
    with open(os.path.join(out, "ratios.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["id", "class", "tier", "threads", "speed", "memory", "cpu", "lower_bound"])
        for rid in meta:
            for t in (1, 8, 32, 128):
                fa, da = cell.get(("A", "fastag", rid, t)), cell.get(("A", "directag", rid, t))
                if not readable.get(rid) or not fa or not da:
                    continue
                s, m, c = da["wall"] / fa["wall"], da["rss"] / fa["rss"], da["cpu"] / fa["cpu"]
                lb = da["capped"] > 0
                ratios.append(dict(id=rid, cls=meta[rid]["class"], t=t, s=s, m=m, c=c, lb=lb))
                w.writerow([rid, meta[rid]["class"], meta[rid]["tier"], t, f"{s:.2f}", f"{m:.2f}", f"{c:.2f}",
                            int(lb)])

    def summ(xs):
        return (st.median(xs), min(xs), max(xs)) if xs else (None, None, None)

    with open(os.path.join(out, "classes.tsv"), "w") as f:
        w = csv.writer(f, delimiter="\t")
        w.writerow(["class", "threads", "n", "speed_med", "speed_min", "speed_max", "mem_med", "mem_min", "mem_max",
                    "cpu_med", "lower_bounds"])
        for cls in list(CLASS_NAMES) + ["ALL"]:
            for t in (1, 8, 32, 128):
                rs = [r for r in ratios if r["t"] == t and (cls == "ALL" or r["cls"] == cls)]
                if not rs:
                    continue
                s, m, c = summ([r["s"] for r in rs]), summ([r["m"] for r in rs]), summ([r["c"] for r in rs])
                w.writerow([cls, t, len(rs), *(f"{v:.2f}" for v in s), *(f"{v:.2f}" for v in m), f"{c[0]:.2f}",
                            sum(r["lb"] for r in rs)])

    # headline (PREREG 7.4)
    n_all = len(meta)
    n_r = sum(1 for rid in meta if readable.get(rid))
    unread = [f"{rid} ({meta[rid]['accession']})" for rid in meta if not readable.get(rid)]
    r128 = [r for r in ratios if r["t"] == 128]
    r1 = [r for r in ratios if r["t"] == 1]
    classes = sorted({r["cls"] for r in r128}, key=list(CLASS_NAMES).index)
    s, m = summ([r["s"] for r in r128]), summ([r["m"] for r in r128])
    s1 = summ([r["s"] for r in r1])
    lines = ["# directag-bench-2 headline (generated by summarize.py)", ""]
    if n_r < 6:
        lines.append(f"Only {n_r} of {n_all} runs are readable by DirecTag: the general wording is not used "
                     "(PREREG 7.5); the page keeps the per-run wording.")
    else:
        sent = (f"On {n_r} public ProteomeXchange runs ({', '.join(CLASS_NAMES[c] for c in classes)}), with "
                f"DirecTag's settings and both tools at 128 threads on the same node, FASTag was {rnd(s[1])}–"
                f"{rnd(s[2])}× faster than DirecTag 1.4.21142 (median {rnd(s[0])}×) and used {rnd(m[1])}–"
                f"{rnd(m[2])}× less peak memory (median {rnd(m[0])}×).")
        if s1[0] is not None:
            sent += f" At 1 thread it was {rnd(s1[1])}–{rnd(s1[2])}× faster (median {rnd(s1[0])}×)."
        if unread:
            sent += f" DirecTag could not read {len(unread)} of the {n_all} runs."
        lines.append(sent)
        for t in (1, 8, 32, 128):
            for cls in classes:
                rs = [r["s"] for r in ratios if r["t"] == t and r["cls"] == cls]
                if rs and st.median(rs) < 2:
                    lines.append(f"Required qualifier (PREREG 7.4c): {CLASS_NAMES[cls]} median speed ratio at {t} "
                                 f"thread(s) is {st.median(rs):.2f}×; the wording must name it.")
            rs = [r["s"] for r in ratios if r["t"] == t]
            if rs and min(rs) < 1:
                lines.append(f"Required qualifier (PREREG 7.4d): at {t} thread(s) FASTag was slower than DirecTag on "
                             f"{sum(x < 1 for x in rs)} run(s); the wording must say so.")
        if any(r["lb"] for r in ratios):
            lines.append("Some DirecTag runs hit the wall cap: their ratios are lower bounds (PREREG 6.5).")
    if unread:
        lines.append("")
        lines.append("Not readable by DirecTag 1.4.21142: " + ", ".join(unread))
    open(os.path.join(out, "HEADLINE.md"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
