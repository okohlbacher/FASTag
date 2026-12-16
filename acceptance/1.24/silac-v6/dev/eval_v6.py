"""silac-next: score every variant on every used-up set (v3, v4, v5, all) and truth rule (v5, c_meta, c_strict).

Usage: SILAC_MAN=DIR python3 -I eval_v6.py EVROOT TRUTHDIR OUTROOT VARIANT...
EVROOT/<variant>/<pxd>/<file>/{label.tsv,exit}; TRUTHDIR/<set>-<rule>.tsv (truth_v6.py). Scored runs: those every
listed variant has run (an exit file; a failed task counts as a failure). Writes OUTROOT/<set>/<rule>/<variant>/
(score_silac_v6.py output) and OUTROOT/summary.tsv.
"""
import csv, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
MAN = os.environ["SILAC_MAN"] + "/manifest-silac-heldout-v{v}.tsv"  # SILAC_MAN: folder of the frozen v3-v5 manifests
RULES = {"v5": {"v5": "asis", "v4": "v5", "v3": "v5"}, "c_meta": None, "c_strict": None}


def rows(p):
    return list(csv.DictReader(open(p), delimiter="\t"))


def write(p, data):
    with open(p, "w") as f:
        w = csv.DictWriter(f, list(data[0]), delimiter="\t"); w.writeheader(); w.writerows(data)


def main():
    ev, tdir, out, variants = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    os.makedirs(out, exist_ok=True)
    done = lambda v, p, f: os.path.exists(os.path.join(ev, v, p, f, "exit"))
    summary = []
    for rule in RULES:
        truth_all, man_all = [], []
        for s in ("v5", "v4", "v3"):
            name = RULES[rule][s] if RULES[rule] else rule
            t = [r for r in rows(os.path.join(tdir, f"{s}-{name}.tsv")) if all(done(v, r["pxd"], r["file"]) for v in variants)]
            m = rows(MAN.format(v=s[1]))
            truth_all += t; man_all += m
            for setname, T, M in ((s, t, m),) + ((("all", truth_all, man_all),) if s == "v3" else ()):
                if not T: continue
                d = os.path.join(out, setname, rule); os.makedirs(d, exist_ok=True)
                write(os.path.join(d, "truth.tsv"), T); write(os.path.join(d, "manifest.tsv"), M)
                for v in variants:
                    runs = []
                    for r in T:
                        o = os.path.join(ev, v, r["pxd"], r["file"])
                        ok = open(os.path.join(o, "exit")).read().strip() == "0" and os.path.exists(os.path.join(o, "label.tsv"))
                        runs.append(dict(pxd=r["pxd"], file=r["file"], label_tsv=os.path.join(o, "label.tsv") if ok else ""))
                    write(os.path.join(d, f"runs-{v}.tsv"), runs)
                    od = os.path.join(d, v)
                    subprocess.run([sys.executable, "-I", os.path.join(HERE, "score_silac_v6.py"), os.path.join(d, "truth.tsv"),
                                    os.path.join(d, f"runs-{v}.tsv"), os.path.join(d, "manifest.tsv"), od],
                                   check=True, stdout=subprocess.DEVNULL)
                    for e in rows(os.path.join(od, "endpoints.tsv")):
                        summary.append(dict(set=setname, rule=rule, variant=v, runs=len(T), **e))
    write(os.path.join(out, "summary.tsv"), summary)
    # compact view (k/n): E1 recall, E2 false-present, E3 labelled correct (v), light-only false SILAC (v); v1 alongside
    key = {"E1 recall": "E1", "E2 false-present": "E2", "E3 labelled runs v3 correct": "lab", "E3 light-only false SILAC v3": "lo",
           "E3 labelled runs v1 correct": "lab_v1", "E3 light-only false SILAC v1": "lo_v1"}
    cell = {}
    for e in summary:
        if e["endpoint"] in key: cell[(e["set"], e["rule"], e["scope"], e["variant"], key[e["endpoint"]])] = f"{e['k']}/{e['n']}"
    with open(os.path.join(out, "compact.tsv"), "w") as f:
        f.write("set\trule\tscope\tmeasure\t" + "\t".join(variants) + "\n")
        for (st, ru, sc) in dict.fromkeys((k[0], k[1], k[2]) for k in cell):
            if sc == "orbitrap@pooled": continue
            for m in ("E1", "E2", "lab", "lo", "lab_v1", "lo_v1"):
                f.write(f"{st}\t{ru}\t{sc}\t{m}\t" + "\t".join(cell.get((st, ru, sc, v, m), "") for v in variants) + "\n")
    print(f"{out}/summary.tsv: {len(summary)} rows")


if __name__ == "__main__":
    main()
