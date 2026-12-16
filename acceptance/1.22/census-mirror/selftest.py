#!/usr/bin/env python3
"""PREREG-census-mirror-check: can the scorer fail? (acceptance/1.22), DRAFT. Standard library only.

usage: CENSUS_MIRROR_DEV=T=6,C=2,P=2,F=2 selftest.py runs-dev.tsv DRYRUN_DIR SCRATCH_DIR

Development data only: DRYRUN_DIR is a finished dev dry run of run.sh (with its result.json). Each case copies the
dry run's outputs to a new SCRATCH_DIR/<n>, damages one thing, scores it with score.py and checks the outcome: the
named gates failing (exactly those, or at least those where marked), or INVALID with the expected reason. The untouched copy must
score exactly as the dry run's own result.json. Exit 1 when any case ends otherwise.
"""
import csv, hashlib, json, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def score(runs, w, here=HERE, env=None):
    p = subprocess.run([sys.executable, "-I", os.path.join(here, "score.py"), runs, w, os.path.join(w, "r.json")],
                       capture_output=True, text=True, env=env)
    if p.returncode == 2:
        return "INVALID", p.stderr
    if p.returncode != 0:
        return "CRASH", p.stderr[-300:]
    d = json.load(open(os.path.join(w, "r.json")))
    return d["verdict"], {k: g["pass"] for k, g in d["gates"].items()}


def read_tsv(path):
    with open(path) as f:
        lines = f.readlines()
    com = [l for l in lines if l.startswith("#")]
    return com, list(csv.DictReader([l for l in lines if not l.startswith("#")], delimiter="\t"))


def write_tsv(path, com, rows):
    cols = list(rows[0])
    with open(path, "w") as f:
        f.writelines(com)
        f.write("\t".join(cols) + "\n")
        for r in rows:
            f.write("\t".join(r[c] for c in cols) + "\n")


def edit_on_census(w, r, fn):
    """fn(off_rows, on_rows) edits on_rows in place; the ON census is rewritten."""
    off = read_tsv(os.path.join(w, "OFF", f"heldout__{r['run']}", "census.tsv"))[1]
    p = os.path.join(w, "ON", f"heldout__{r['run']}", "census.tsv")
    com, on = read_tsv(p)
    fn(off, on)
    write_tsv(p, com, on)


def unchanged(off, on):
    return next(i for i, (x, y) in enumerate(zip(off, on)) if x["res_cover"] and x == y)


def lowered(off, on):
    return next(i for i, (x, y) in enumerate(zip(off, on)) if x["res_cover"] and y["res_cover"]
                and int(y["res_cover"]) < int(x["res_cover"]))


def main():
    runs, dry, scratch = sys.argv[1:4]
    man = list(csv.DictReader(open(runs), delimiter="\t"))
    held = [r for r in man if r["role"] == "heldout"]
    nc = [r for r in man if r["role"] == "nofasta"][0]
    r0 = next((r for r in held if r["stratum"] == "T"), held[0])
    d = lambda w, arm, r: os.path.join(w, arm, f"{r['role']}__{r['run']}")
    saved = json.load(open(os.path.join(dry, "result.json")))
    base = (saved["verdict"], {k: g["pass"] for k, g in saved["gates"].items()})

    def up(off, on):
        i = unchanged(off, on); on[i]["res_cover"] = str(int(off[i]["res_cover"]) + 1)

    def exact1(off, on):
        i = lowered(off, on); on[i]["res_cover_exact"] = "1"

    def other(off, on):
        i = unchanged(off, on); on[i]["status"] = on[i]["status"] + "x"

    def blank(off, on):
        i = unchanged(off, on); on[i]["res_cover"] = ""

    def drop(off, on):
        del on[len(on) // 2]

    def summary(w, r, fn):
        p = os.path.join(d(w, "ON", r), "census_summary.tsv")
        ls = open(p).readlines()
        open(p, "w").writelines(fn(l) if l.startswith("census\tmirror_folded\t") else l for l in ls)

    def on_file(w, r, f, how):
        """An ON output of a job that exited 0: removed (moved aside), truncated to 0 bytes, or comments only."""
        p = os.path.join(d(w, "ON", r), f)
        if how == "missing":
            shutil.move(p, os.path.join(w, f"moved-{r['role']}-{f}"))
        else:
            open(p, "w").write("" if how == "empty" else "# FASTag census (comment only)\n")

    def not_utf8(w, r, f):
        """An ON output of a job that exited 0 that is not UTF-8: a 0xFF byte at the end of its last line (r3d)."""
        p = os.path.join(d(w, "ON", r), f)
        b = open(p, "rb").read().rstrip(b"\n")
        open(p, "wb").write(b + b"\xff\n")

    def raw_row(w, r, fn):
        """fn(fields) edits the raw tab-separated fields of an unchanged ON census row with a res_cover."""
        off = read_tsv(os.path.join(d(w, "OFF", r), "census.tsv"))[1]
        p = os.path.join(d(w, "ON", r), "census.tsv")
        ls = open(p).readlines()
        on = read_tsv(p)[1]
        key = on[unchanged(off, on)]["spectrum"]
        i = next(k for k, l in enumerate(ls) if not l.startswith("#") and l.split("\t")[1:2] == [key])
        ls[i] = "\t".join(fn(ls[i].rstrip("\n").split("\t"))) + "\n"
        open(p, "w").writelines(ls)

    # the stratum of the first held-out run of the manifest (C in the dev manifest): every ON count blanked
    st0 = held[0]["stratum"]

    def blank_stratum(w):
        for r in held:
            if r["stratum"] == st0:
                def fn(off, on):
                    for y in on:
                        y["res_cover"] = ""
                edit_on_census(w, r, fn)

    def nc_row(w):
        for arm in ("OFF", "ON"):  # both arms: byte identity holds, only the explicit check can see it
            open(os.path.join(d(w, arm, nc), "census_summary.tsv"), "a").write("census\tmirror_folded\t0\t1\tx\n")

    def shift_tags(w):
        for arm in ("OFF", "ON"):
            p = os.path.join(d(w, arm, r0), "tags.tsv")
            com, rows = read_tsv(p)
            for x in rows:
                x["spectrum"] = x["spectrum"].replace("scan=", "scan=9")
            write_tsv(p, com, rows)

    E2 = {"E2"}
    cases = [  # name, action, expected: "same" | set of failing gates (exactly) | ("INVALID", reason substring)
        ("untouched", None, "same"),
        ("ON res_cover above OFF on an unchanged row", lambda w: edit_on_census(w, r0, up), E2),
        ("ON exact 1 on a lowered row", lambda w: edit_on_census(w, r0, exact1), E2),
        ("another census column changed", lambda w: edit_on_census(w, r0, other), E2),
        ("ON res_cover emptied on a row", lambda w: edit_on_census(w, r0, blank), E2),
        ("a census row missing in ON", lambda w: edit_on_census(w, r0, drop), ("atleast", E2)),
        ("ON tags differ", lambda w: open(os.path.join(d(w, "ON", r0), "tags.tsv"), "a").write("x\n"), E2),
        ("ON tags empty (FASTag exit 0)", lambda w: open(os.path.join(d(w, "ON", r0), "tags.tsv"), "w").close(), E2),
        ("mirror_folded row with 4 fields", lambda w: summary(w, r0, lambda l: "\t".join(l.split("\t")[:4]) + "\n"),
         E2),
        ("mirror_folded count below the changed rows",
         lambda w: summary(w, r0, lambda l: "\t".join(l.split("\t")[:2] + ["0"] + l.split("\t")[3:])), E2),
        ("mirror_folded row in both no-FASTA arms", nc_row, {"NC1"}),
        # an ON output that FASTag left missing, empty or comments only with exit 0: E2 (NC1), never INVALID
        ("ON census 0 bytes (exit 0)", lambda w: on_file(w, r0, "census.tsv", "empty"), ("atleast", E2)),
        ("ON census comments only (exit 0)", lambda w: on_file(w, r0, "census.tsv", "comment"), ("atleast", E2)),
        ("ON census missing (exit 0)", lambda w: on_file(w, r0, "census.tsv", "missing"), ("atleast", E2)),
        ("ON recon, shortlist, summary missing (exit 0)",
         lambda w: [on_file(w, r0, f, "missing") for f in ("recon.tsv", "shortlist.tsv", "census_summary.tsv")], E2),
        ("no-FASTA ON census missing (exit 0)", lambda w: on_file(w, nc, "census.tsv", "missing"), {"NC1"}),
        ("ON census not UTF-8 (exit 0)", lambda w: not_utf8(w, r0, "census.tsv"), ("atleast", E2)),
        ("ON summary not UTF-8 (exit 0)", lambda w: not_utf8(w, r0, "census_summary.tsv"), E2),
        ("no-FASTA ON summary not UTF-8 (exit 0)", lambda w: not_utf8(w, nc, "census_summary.tsv"), {"NC1"}),
        ("ON census row short by one field", lambda w: raw_row(w, r0, lambda x: x[:-1]), E2),
        ("ON census row with an extra field", lambda w: raw_row(w, r0, lambda x: x + ["x"]), E2),
        ("ON counts blanked in a whole stratum", blank_stratum, ("atleast", {"E2", "E3"})),
        ("arms swapped", "swap", ("atleast", {"E1", "E2", "E4"})),
        ("OFF tags empty", lambda w: open(os.path.join(d(w, "OFF", r0), "tags.tsv"), "w").close(),
         ("INVALID", "empty")),
        ("tags do not join the census", shift_tags, ("INVALID", "do not join")),
        ("a job directory missing", lambda w: shutil.move(d(w, "ON", held[-1]), w + "/moved"),
         ("INVALID", "missing")),
        ("manifest one run short", "short", ("INVALID", "preregistration fixes")),
        ("truth of another run", "truth", ("INVALID", "is not the table of")),
        ("development mode beside FROZEN.sha256", "frozen", ("INVALID", "refused once FROZEN")),
        ("preregistered mode without the freeze", "prereg", ("INVALID", "no FROZEN.sha256")),
        ("a copied scorer with the original freeze list", "copied", ("INVALID", "not in FROZEN.sha256")),
    ]
    bad = 0
    for n, (name, act, want) in enumerate(cases):
        w = os.path.join(scratch, f"{n:02d}")
        shutil.copytree(dry, w, ignore=shutil.ignore_patterns("*.json"))
        rr, here, env = runs, HERE, None
        if act == "swap":
            os.rename(os.path.join(w, "ON"), os.path.join(w, "TMP"))
            os.rename(os.path.join(w, "OFF"), os.path.join(w, "ON"))
            os.rename(os.path.join(w, "TMP"), os.path.join(w, "OFF"))
        elif act == "short":
            rr = os.path.join(w, "runs.tsv")
            ls = open(runs).readlines()
            open(rr, "w").writelines(ls[:1] + [l for l in ls[1:] if not l.startswith(held[-1]["run"] + "\t")
                                               or "\tnofasta\t" in l])
        elif act == "truth":
            rr = os.path.join(w, "runs.tsv")
            t0, t1 = held[0]["truth"], held[1]["truth"]
            open(rr, "w").writelines(l.replace(t0, "@").replace(t1, t0).replace("@", t1) for l in open(runs))
        elif act == "frozen":
            code = os.path.join(w, "code")
            shutil.copytree(HERE, os.path.join(code, "census-mirror"), ignore=shutil.ignore_patterns("__pycache__"))
            shutil.copytree(os.path.join(HERE, "..", "optins-common"), os.path.join(code, "optins-common"),
                            ignore=shutil.ignore_patterns("__pycache__"))
            open(os.path.join(code, "census-mirror", "FROZEN.sha256"), "w").close()
            here = os.path.join(code, "census-mirror")
        elif act == "prereg":
            env = {k: v for k, v in os.environ.items() if k != "CENSUS_MIRROR_DEV"}
        elif act == "copied":  # the freeze list names the original scripts; the copies run
            code = os.path.join(w, "code")
            shutil.copytree(HERE, os.path.join(code, "census-mirror"), ignore=shutil.ignore_patterns("__pycache__"))
            shutil.copytree(os.path.join(HERE, "..", "optins-common"), os.path.join(code, "optins-common"),
                            ignore=shutil.ignore_patterns("__pycache__"))
            orig = [os.path.join(dd, f) for dd in (HERE, os.path.normpath(os.path.join(HERE, "..", "optins-common")))
                    for f in sorted(os.listdir(dd)) if f.endswith((".py", ".sh"))] + [os.path.abspath(runs)]
            with open(os.path.join(code, "census-mirror", "FROZEN.sha256"), "w") as f:
                for q in orig:
                    f.write(f"{hashlib.sha256(open(q, 'rb').read()).hexdigest()}  {q}\n")
            here = os.path.join(code, "census-mirror")
            env = {k: v for k, v in os.environ.items() if k != "CENSUS_MIRROR_DEV"}
        elif act:
            act(w)
        v, g = score(rr, w, here, env)
        if want == "same":
            ok = (v, g) == base
        elif isinstance(want, tuple) and want[0] == "atleast":
            ok = v == "FAIL" and want[1] <= {k for k, p in g.items() if not p}
        elif isinstance(want, tuple):
            ok = v == "INVALID" and want[1] in g
            g = g.strip().splitlines()[-1][:120] if isinstance(g, str) and g.strip() else g
        else:
            ok = v == "FAIL" and {k for k, p in g.items() if not p} == want
        bad += not ok
        print(f"{'ok ' if ok else 'BAD'}\t{name}\t{v}\t{g}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
