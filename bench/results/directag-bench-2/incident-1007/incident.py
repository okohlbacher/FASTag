#!/usr/bin/env python3
"""amend3-1007: which timed runs overlapped the Sage incident (2026-12-15 13:18:13Z-13:22:55Z, 14:18:13-14:22:55 CET),
how their values compare with the same cells' other reps and with amend2-0718 and amend1-1218, and what the harness's
own records (gate wait, busy fraction, load per core, contended) show for the whole session. Reads raw.tsv files only.

usage: incident.py SESSION_RAW AMEND2_RAW AMEND1_RAW [VARIANT_DIR]
With VARIANT_DIR, also writes three variant session folders for a non-preregistered sensitivity check (the frozen
analysis is run on them elsewhere): drop = the overlapping counted reps left out; repN = each overlapping counted rep's
measurements replaced by those of rep N of the same cell (the other reps).
"""
import csv, os, shutil, statistics as st, sys
from datetime import datetime, timedelta

W0, W1 = datetime(2026, 12, 15, 13, 18, 13), datetime(2026, 12, 15, 13, 22, 55)
CET = timedelta(hours=1)


def read(p):
    return list(csv.DictReader(open(p), delimiter="\t"))


def ts(s):
    return datetime.strptime(s, "%Y-%m-%dT%H:%M:%SZ")


def span(r):
    s = ts(r["start_utc"])  # taken right after the gate, before the tool starts (1 s resolution)
    return s, s + timedelta(seconds=float(r["wall_s"]))


def cet(d):
    return (d + CET).strftime("%H:%M:%S")


def cellkey(r):
    return (r["arm"], r["tool"], r["id"], r["threads"])


def cells(rows):
    g = {}
    for r in rows:
        if r["arm"] != "warmup":
            g.setdefault(cellkey(r), []).append(r)
    return g


def med_rep(rs):  # PREREG 7.1: reps ordered by wall, the median rep's wall (all ok here)
    return sorted(rs, key=lambda r: float(r["wall_s"]))[1]


def desc(rs):
    o = sorted(rs, key=lambda r: int(r["rep"]))
    return ", ".join(f"r{r['rep']} {float(r['wall_s']):.2f}" for r in o) + f" (median {float(med_rep(rs)['wall_s']):.2f})"


def main():
    sess, a2, a1 = read(sys.argv[1]), read(sys.argv[2]), read(sys.argv[3])
    c3, c2, c1 = cells(sess), cells(a2), cells(a1)
    print(f"incident window {W0:%H:%M:%S}Z-{W1:%H:%M:%S}Z ({cet(W0)}-{cet(W1)} CET)\n")

    print("== runs whose time on the CPU overlapped the window (start_utc .. start_utc + wall_s)")
    over = []
    for r in sess:
        s, e = span(r)
        if s <= W1 and e >= W0:
            ov = (min(e, W1) - max(s, W0)).total_seconds()
            over.append(r)
            print(f"{r['arm']} {r['tool']} {r['id']} t{r['threads']} rep {r['rep']}: {cet(s)}-{cet(e)} CET, "
                  f"wall {r['wall_s']} s, CPU {float(r['user_s']) + float(r['sys_s']):.2f} s, RSS {r['maxrss_kb']} kB, "
                  f"overlap about {ov:.0f} s ({100 * ov / float(r['wall_s']):.0f} % of its wall time); gate wait "
                  f"{r['gate_wait_s']} s, busy before {r['busy_before']}, load/core before {r['load_per_core_before']} "
                  f"after {r['load_per_core_after']}, contended {r['contended']}, status {r['status']}")
    print()
    print("== runs whose gate wait overlapped the window (held back by the gate)")
    for r in sess:
        s = ts(r["start_utc"])
        g0 = s - timedelta(seconds=float(r["gate_wait_s"]))
        if g0 <= W1 and s >= W0 and float(r["gate_wait_s"]) > 10:
            print(f"{r['arm']} {r['tool']} {r['id']} t{r['threads']} rep {r['rep']}: gate {cet(g0)}-{cet(s)} CET "
                  f"({r['gate_wait_s']} s), then busy {r['busy_before']}, load/core {r['load_per_core_before']}; "
                  f"wall {r['wall_s']} s, contended {r['contended']}")
    print()
    print("== the overlapping counted runs' cells: reps (wall s) here, in amend2-0718 and in amend1-1218")
    for r in over:
        if r["arm"] == "warmup":
            continue
        k = cellkey(r)
        print(f"{' '.join(k)}: amend3-1007 {desc(c3[k])}; amend2-0718 {desc(c2[k])}; amend1-1218 {desc(c1[k])}")
        m = med_rep(c3[k])
        print(f"  the overlapping rep {r['rep']} is {'the median rep' if m is r else 'not the median rep'}; rank by "
              f"wall: {[x['rep'] for x in sorted(c3[k], key=lambda x: float(x['wall_s']))]} (fastest first)")
        for tool in ("fastag", "directag"):
            kk = (k[0], tool, k[2], k[3])
            if kk in c3 and kk != k:
                print(f"  same input and threads, {tool}: amend3-1007 {desc(c3[kk])}; amend2-0718 {desc(c2[kk])}")
    print()

    print("== the whole session: the harness's own records")
    gw = [float(r["gate_wait_s"]) for r in sess]
    print(f"rows {len(sess)}; status {sorted({r['status'] for r in sess})}; shell_rc {sorted({r['shell_rc'] for r in sess})}")
    print(f"gate wait: total {sum(gw) / 3600:.2f} h; median {st.median(gw):.0f} s; rows with > 10 s: "
          f"{sum(1 for x in gw if x > 10)}")
    print(f"busy before: max {max(float(r['busy_before']) for r in sess):.4f}; load/core before max "
          f"{max(float(r['load_per_core_before']) for r in sess):.4f}, after max "
          f"{max(float(r['load_per_core_after']) for r in sess):.4f}; rows with load/core after > 0.5: "
          f"{sum(1 for r in sess if float(r['load_per_core_after']) > 0.5)}")
    for lab, rows in (("amend2-0718", a2), ("amend1-1218", a1)):
        g = [float(r["gate_wait_s"]) for r in rows]
        print(f"  {lab}: gate wait total {sum(g) / 3600:.2f} h, rows with > 10 s {sum(1 for x in g if x > 10)}, "
              f"contended {sum(1 for r in rows if r['contended'] != '0')}, load/core after max "
              f"{max(float(r['load_per_core_after']) for r in rows):.4f}")
    print("rows with a gate wait > 10 s, or contended, or load/core > 0.1 before or after:")
    for r in sess:
        if float(r["gate_wait_s"]) > 10 or r["contended"] != "0" or float(r["load_per_core_before"]) > 0.1 \
                or float(r["load_per_core_after"]) > 0.1:
            s, e = span(r)
            print(f"  {r['arm']} {r['tool']} {r['id']} t{r['threads']} rep {r['rep']}: start {cet(s)} CET, gate "
                  f"{r['gate_wait_s']} s, busy {r['busy_before']}, load/core {r['load_per_core_before']} -> "
                  f"{r['load_per_core_after']}, contended {r['contended']}, wall {r['wall_s']} s")
    print("contended reps (PREREG 6.6; dropped by the frozen sensitivity check 7.9):")
    for r in sess:
        if r["contended"] != "0":
            k = cellkey(r)
            m = med_rep(c3[k])
            print(f"  {' '.join(k)} rep {r['rep']}: amend3-1007 {desc(c3[k])}; amend2-0718 {desc(c2[k])}; "
                  f"the contended rep is {'the median rep' if m is r else 'not the median rep'}")

    if len(sys.argv) > 4:
        vd = sys.argv[4]
        sd = os.path.dirname(os.path.abspath(sys.argv[1]))
        hdr = list(sess[0].keys())
        ov_keys = {(cellkey(r), r["rep"]) for r in over if r["arm"] != "warmup"}
        variants = {"drop": None, "rep1": "1", "rep2": "2", "rep3": "3"}
        for name, src in variants.items():
            out = os.path.join(vd, name)
            os.makedirs(out, exist_ok=False)
            for f in ("runs.tsv", "inputs.tsv", "readability.tsv", "COMPLETE"):
                shutil.copy(os.path.join(sd, f), out)
            rows, skip = [], False
            for r in sess:
                key = (cellkey(r), r["rep"]) if r["arm"] != "warmup" else None
                if key in ov_keys:
                    if src is None:
                        continue
                    if src == r["rep"]:
                        skip = True  # replacing a rep by itself: no variant
                    d = dict(r)
                    rep = next(x for x in c3[cellkey(r)] if x["rep"] == src)
                    for c in ("wall_s", "user_s", "sys_s", "maxrss_kb"):
                        d[c] = rep[c]
                    rows.append(d)
                else:
                    rows.append(r)
            if skip:
                shutil.rmtree(out)
                continue
            with open(os.path.join(out, "raw.tsv"), "w", newline="") as f:
                w = csv.DictWriter(f, fieldnames=hdr, delimiter="\t", lineterminator="\n")
                w.writeheader()
                w.writerows(rows)
            print(f"variant {name}: {len(rows)} rows")


if __name__ == "__main__":
    main()
