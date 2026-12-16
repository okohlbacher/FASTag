#!/usr/bin/env python3
"""PREREG-census-mirror-check: can the scorer fail? (acceptance/1.22), DRAFT. Standard library only.

usage: CENSUS_MIRROR_DEV=T=6,C=2,P=2 selftest.py runs-dev.tsv DRYRUN_DIR SCRATCH_DIR

Development data only (a finished dev dry run of run.sh). Each case copies the dry run's outputs to a new
SCRATCH_DIR/<case>, damages one thing, scores it with score.py and checks the outcome: INVALID (exit 2) or the
named gate failing. The untouched copy must score as the dry run did. Exit 1 when any case ends otherwise.
"""
import csv, json, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def score(runs, w, here=HERE):
    p = subprocess.run([sys.executable, "-I", os.path.join(here, "score.py"), runs, w, os.path.join(w, "r.json")],
                       capture_output=True, text=True)
    if p.returncode == 2:
        return "INVALID", {}
    if p.returncode != 0:
        return f"CRASH {p.stderr[-300:]}", {}
    d = json.load(open(os.path.join(w, "r.json")))
    return d["verdict"], {k: g["pass"] for k, g in d["gates"].items()}


def edit_tsv(path, fn):
    with open(path) as f:
        lines = f.readlines()
    com = [l for l in lines if l.startswith("#")]
    rows = list(csv.DictReader([l for l in lines if not l.startswith("#")], delimiter="\t"))
    cols = list(rows[0])
    fn(rows)
    with open(path, "w") as f:
        f.writelines(com)
        f.write("\t".join(cols) + "\n")
        for r in rows:
            f.write("\t".join(r[c] for c in cols) + "\n")


def main():
    runs, dry, scratch = sys.argv[1:4]
    man = list(csv.DictReader(open(runs), delimiter="\t"))
    held = [r for r in man if r["role"] == "heldout"]
    nc = [r for r in man if r["role"] == "nofasta"][0]
    r0 = held[0]
    d = lambda w, arm, r: os.path.join(w, arm, f"{r['role']}__{r['run']}")

    def changed_row(rows):  # first row the check lowered, else first row with a res_cover
        for x in rows:
            if x["res_cover"] and x["res_cover_exact"] == "0":
                return x
        return next(x for x in rows if x["res_cover"])

    def up_one(rows):
        x = changed_row(rows); x["res_cover"] = str(int(x["res_cover"]) + 1)

    def exact_one(rows):
        x = changed_row(rows); x["res_cover"] = str(max(0, int(x["res_cover"]) - 1)); x["res_cover_exact"] = "1"

    def other_col(rows):
        x = changed_row(rows); x["status"] = x["status"] + "x"

    def drop_row(rows):
        del rows[len(rows) // 2]

    cases = [
        ("untouched", None, "same as dry run"),
        ("E2: ON res_cover above OFF", lambda w: edit_tsv(os.path.join(d(w, "ON", r0), "census.tsv"), up_one), "E2"),
        ("E2: ON exact 1 on a changed row", lambda w: edit_tsv(os.path.join(d(w, "ON", r0), "census.tsv"),
                                                               exact_one), "E2"),
        ("E2: another census column changed", lambda w: edit_tsv(os.path.join(d(w, "ON", r0), "census.tsv"),
                                                                 other_col), "E2"),
        ("E2: a census row missing in ON", lambda w: edit_tsv(os.path.join(d(w, "ON", r0), "census.tsv"),
                                                              drop_row), "E2"),
        ("E2: tags differ", lambda w: open(os.path.join(d(w, "ON", r0), "tags.tsv"), "a").write("x\n"), "E2"),
        ("E2: malformed mirror_folded row", lambda w: summary_edit(os.path.join(d(w, "ON", r0), "census_summary.tsv"),
                                                                   "garbage"), "E2"),
        ("NC1: mirror_folded row without -fasta", lambda w: open(os.path.join(d(w, "ON", nc), "census_summary.tsv"),
                                                                 "a").write("census\tmirror_folded\t0\t1\tx\n"), "NC1"),
        ("E1/E4: arms swapped", "swap", "E1"),
        ("INVALID: empty tags", lambda w: open(os.path.join(d(w, "OFF", r0), "tags.tsv"), "w").close(), "INVALID"),
        ("INVALID: a job directory missing", lambda w: shutil.move(d(w, "ON", held[-1]), w + "/moved"), "INVALID"),
        ("INVALID: manifest one run short", "short", "INVALID"),
        ("INVALID: truth of another run", "truth", "INVALID"),
        ("INVALID: development mode after the freeze", "frozen", "INVALID"),
    ]
    base_v, base_g = score(runs, dry)
    bad = 0
    for name, act, want in cases:
        w = os.path.join(scratch, name.split(":")[0].replace("/", "") + "_" + str(cases.index((name, act, want))))
        shutil.copytree(dry, w, ignore=shutil.ignore_patterns("*.json"))
        rr = runs
        if act == "swap":
            os.rename(os.path.join(w, "ON"), os.path.join(w, "TMP"))
            os.rename(os.path.join(w, "OFF"), os.path.join(w, "ON"))
            os.rename(os.path.join(w, "TMP"), os.path.join(w, "OFF"))
        elif act == "short":
            rr = os.path.join(w, "runs.tsv")
            with open(runs) as f, open(rr, "w") as g:
                ls = f.readlines()
                g.writelines(ls[:1] + [l for l in ls[1:] if not l.startswith(held[-1]["run"] + "\t")
                                         or "\tnofasta\t" in l])
        elif act == "truth":
            rr = os.path.join(w, "runs.tsv")
            with open(runs) as f, open(rr, "w") as g:
                ls = f.readlines()
                t0, t1 = held[0]["truth"], held[1]["truth"]
                g.writelines([l.replace(t0, "@").replace(t1, t0).replace("@", t1) for l in ls])
        elif act == "frozen":
            code = os.path.join(w, "code")
            shutil.copytree(HERE, os.path.join(code, "census-mirror"), ignore=shutil.ignore_patterns("__pycache__"))
            shutil.copytree(os.path.join(HERE, "..", "optins-common"), os.path.join(code, "optins-common"),
                            ignore=shutil.ignore_patterns("__pycache__"))
            open(os.path.join(code, "census-mirror", "FROZEN.sha256"), "w").close()
        elif act:
            act(w)
        v, g = score(rr, w, os.path.join(w, "code", "census-mirror") if act == "frozen" else HERE)
        if want == "same as dry run":
            ok = (v, g) == (base_v, base_g)
        elif want == "INVALID":
            ok = v == "INVALID"
        else:
            ok = v == "FAIL" and g.get(want) is False
        bad += not ok
        print(f"{'ok ' if ok else 'BAD'}\t{name}\t{v}\t{g}")
    sys.exit(1 if bad else 0)


def summary_edit(path, value):
    with open(path) as f:
        ls = f.readlines()
    with open(path, "w") as f:
        f.writelines(l if not l.startswith("census\tmirror_folded\t") else f"census\tmirror_folded\t{value}\n"
                     for l in ls)


if __name__ == "__main__":
    main()
