#!/usr/bin/env python3
"""Run draw of the 1.21 opt-in preregistrations (acceptance/1.22), shared. Standard library only; no randomness.

usage: draw.py eligibility.tsv planned.tsv drawn.tsv
       draw.py --replace eligibility.tsv drawn.tsv <study> <run>   (an unreadable RAW: prints its replacement)
       draw.py --apply eligibility.tsv drawn.tsv raw-failures.tsv final.tsv   (every recorded failure, in order)

eligibility.tsv: study, run, eligible (1|0), reason (free text). planned.tsv: study, planned (runs to draw), kind
(main|reserve), order (reserves: the order in which they replace an unusable main study).
Rules (frozen with the preregistration):
- Per study, the eligible runs sorted by run name as UTF-8 bytes (Python's bytes order; no locale, no case folding).
- n = min(planned, N). n < MIN_RUNS: the study is not usable; the next reserve in `order` takes its place (the draw
  prints it; the replacement is decided before any RAW is fetched).
- Positions round(k * (N - 1) / (n - 1)) for k = 0 .. n - 1, rounding halves up, computed in integers:
  (2 k (N - 1) + (n - 1)) // (2 (n - 1)); n = 1 gives position 0. Distinct because (N - 1) / (n - 1) >= 1.
- Replacement of a drawn run whose RAW turns out unreadable: the next eligible run after it in name order that is
  not drawn, wrapping round; none left: the study keeps n - 1 runs (recorded). Every replacement is a line in the
  RESULT.
- --apply (r1i of PREREG-extension-ppm-stop, 2026-12-18; postfreeze.py's post-tag step): raw-failures.tsv (study,
  run, date, reason; one row per RAW that could not be fetched or read before any job, appended in the order they
  happened) is applied row by row: the failed run must be drawn at that point; its replacement is the rule's, with
  every run drawn so far and every run failed so far counted as drawn, so a replacement that fails in turn is
  replaced again and no failed run comes back. final.tsv is drawn.tsv with each replaced row in its place (column
  `replaces`: the run it replaced, transitively the drawn one; '' for an unchanged row; a run with none left is
  dropped). Prints one line per failure.
"""
import csv, sys

MIN_RUNS = 3


def read(path):
    with open(path, newline="") as f:
        return list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))


def key(run):
    return run.encode("utf-8")


def eligible(rows):
    by = {}
    for r in rows:
        if r["eligible"] not in ("0", "1"):
            raise SystemExit(f"eligible must be 0 or 1: {r}")
        if r["eligible"] == "1":
            by.setdefault(r["study"], []).append(r["run"])
    for s in by:
        if len(set(by[s])) != len(by[s]):
            raise SystemExit(f"duplicate run in study {s}")
        by[s].sort(key=key)
    return by


def positions(N, n):
    if n < 1 or n > N:
        raise ValueError((N, n))
    if n == 1:
        return [0]
    return [(2 * k * (N - 1) + (n - 1)) // (2 * (n - 1)) for k in range(n)]


def draw(elig, planned):
    """planned: rows (study, planned, kind, order). Main studies in file order; an unusable one is replaced by the
    next usable reserve in `order`. Returns (drawn rows, log lines)."""
    out, log = [], []
    main = [p for p in planned if p[2] == "main"]
    reserves = sorted((p for p in planned if p[2] == "reserve"), key=lambda p: p[3])
    if len(main) + len(reserves) != len(planned):
        raise SystemExit("kind must be main or reserve")

    def one(study, want, tag):
        runs = elig.get(study, [])
        N = len(runs); n = min(want, N)
        if n < MIN_RUNS:
            log.append(f"{study} ({tag}): {N} eligible runs, n = {n} < {MIN_RUNS}: not usable")
            return False
        pos = positions(N, n)
        assert len(set(pos)) == n
        for k, p in enumerate(pos):
            out.append({"study": study, "run": runs[p], "position": p, "N": N, "n": n, "k": k})
        log.append(f"{study} ({tag}): N = {N}, n = {n}, positions {pos}")
        return True

    for study, want, _, _ in main:
        if one(study, want, "main"):
            continue
        while reserves:
            r = reserves.pop(0)
            if one(r[0], r[1], f"reserve for {study}"):
                break
        else:
            log.append(f"{study}: no usable reserve left")
    return out, log


def replacement(runs, drawn, run):
    """Next eligible run after `run` in name order that is not drawn, wrapping; None when none is left."""
    i = runs.index(run)
    for j in range(1, len(runs)):
        c = runs[(i + j) % len(runs)]
        if c not in drawn:
            return c
    return None


def apply_failures(elig, drawn, failures):
    """drawn: draw()'s rows; failures: (study, run) in order. Returns (final rows, log lines)."""
    rows = [dict(r, replaces="") for r in drawn]
    gone, log = set(), []
    for study, run in failures:
        i = next((k for k, r in enumerate(rows) if r["study"] == study and r["run"] == run), None)
        if i is None:
            raise SystemExit(f"raw-failures.tsv: {study} {run} is not drawn at that point")
        gone.add((study, run))
        taken = {r["run"] for r in rows if r["study"] == study} | {x for s, x in gone if s == study}
        new = replacement(elig.get(study, []), taken, run)
        orig = rows[i]["replaces"] or run
        if new is None:
            log.append(f"{study} {run}: RAW failed; no eligible run left: the study keeps "
                       f"{sum(r['study'] == study for r in rows) - 1} runs")
            del rows[i]
        else:
            log.append(f"{study} {run}: RAW failed; replaced by {new}")
            rows[i] = dict(rows[i], run=new, position=elig[study].index(new), replaces=orig)
    return rows, log


def main(argv):
    if argv[:1] == ["--apply"]:
        elig = eligible(read(argv[1]))
        drawn = read(argv[2])
        failures = [(r["study"], r["run"]) for r in read(argv[3])]
        rows, log = apply_failures(elig, drawn, failures)
        with open(argv[4], "w", newline="") as f:
            w = csv.DictWriter(f, ["study", "run", "position", "N", "n", "k", "replaces"], delimiter="\t",
                               lineterminator="\n")
            w.writeheader(); w.writerows(rows)
        print("\n".join(log))
        return
    if argv[:1] == ["--replace"]:
        elig = eligible(read(argv[1]))
        drawn = {r["run"] for r in read(argv[2])}
        study, run = argv[3], argv[4]
        print(replacement(elig[study], drawn, run) or "NONE")
        return
    elig = eligible(read(argv[0]))
    planned = [(r["study"], int(r["planned"]), r["kind"], int(r["order"])) for r in read(argv[1])]
    out, log = draw(elig, planned)
    with open(argv[2], "w", newline="") as f:
        w = csv.DictWriter(f, ["study", "run", "position", "N", "n", "k"], delimiter="\t", lineterminator="\n")
        w.writeheader(); w.writerows(out)
    print("\n".join(log))


if __name__ == "__main__":
    main(sys.argv[1:])
