"""Tests of blinded_check.py on a synthetic sentence list (no PRIDE data).

Usage: python3 -I test_blinded_check.py      (exit 0: all passed)
"""
import csv, io, os, subprocess, sys, tempfile
from contextlib import redirect_stderr, redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import blinded_check as B

COLS = B.SENT_COLS
A = 'Cells were grown in SILAC "heavy" medium (Lys8, Arg10).'
LISTING = [  # the shape of 'truth_v6.py ... sentences' output: one row per form, accessions, SILAC words, placeholders
    ("PXD000001", "sampleProcessingProtocol", "Lys8", "weak", "lys8", "named", "silac | pair:arg10", A),
    ("PXD000001", "sampleProcessingProtocol", "Arg10", "weak", "arg10", "named", "silac | pair:lys8", A),
    ("PXD000001", "dataProcessingProtocol", "Lys4", "strong", "4.0251", "veto: reagent", "reagent:mtraq",
     "mTRAQ 4.0251 Da on K was set."),
    ("PXD000001", "projectDescription", "-", "-", "silac", "no label form", "SILAC words", "A SILAC study of HeLa cells."),
    ("PXD000001", "ptm", "Arg10", "strong", "MOD:00587", "named", "PTM accession", "MOD:00587 6x(13)C"),
    ("PXD000002", "-", "-", "-", "-", "no usable metadata", "-", "-"),
    ("PXD000003", "-", "-", "-", "-", "no label form", "-", "-"),
]


def run(*args):
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        try: rc = B.main(["blinded_check.py", *args])
        except SystemExit as e: rc = e.code if isinstance(e.code, int) else 2
    return rc, out.getvalue(), err.getvalue()


def write_record(path, hd, rows):
    with open(path, "w", newline="") as f:
        for k, v in hd.items(): f.write(f"# {k}: {v}\n")
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(B.REC_COLS); w.writerows(rows)


def main():
    failures = 0

    def check(ok, what):
        nonlocal failures
        if not ok:
            failures += 1
            print("FAIL:", what)

    with tempfile.TemporaryDirectory() as d:
        sent = os.path.join(d, "sentences.tsv")
        with open(sent, "w", newline="") as f:  # written as truth_v6.py writes it (csv, minimal quoting)
            w = csv.writer(f, delimiter="\t", lineterminator="\n"); w.writerow(COLS); w.writerows(LISTING)
        out = os.path.join(d, "check")
        rc, o, e = run("prepare", sent, out)
        check(rc == 0, f"prepare runs: {e}")
        sheet, rec = os.path.join(out, "sheet.tsv"), os.path.join(out, "record.tsv")
        s = B.read_tsv(sheet, B.SHEET_COLS)
        check([r["sid"] for r in s] == ["S0001", "S0002", "S0003", "S0004", "S0005", "S0006"], f"sheet ids: {s}")
        check(s[0]["sentence"] == A, "a sentence with quotes survives the TSV round trip; two forms, one sheet row")
        check(s[3]["field"] == "ptm accession" and "[the accession of Arg10]" in s[3]["sentence"], "accession row")
        check(s[4]["sentence"] == B.NO_META and s[5]["sentence"] == B.NOTHING, "placeholder rows")
        raw = open(sheet).read()
        check("named" not in raw and "veto" not in raw and "pair:" not in raw, "the sheet holds no verdict of the rule")
        hd, r0 = B.header(rec), B.read_tsv(rec, B.REC_COLS)
        check(hd["sheet_sha256"] == B.sha256(sheet) and hd["sentences_sha256"] == B.sha256(sent), "record header sha256")
        check(hd["checker"].startswith("<") and hd["date"].startswith("<"), "checker and date are placeholders")
        check([(r["pxd"], r["label"]) for r in r0] == [(p, L) for p in ("PXD000001", "PXD000002", "PXD000003")
                                                       for L in B.LABELS], "one record row per PXD and label")
        check(all(r["named"] == "" for r in r0[:4]) and all(r["named"] == "n/a" for r in r0[4:8])
              and all(r["named"] == "no" and r["sentence_ids"] == "-" for r in r0[8:]), "prefilled rows")
        check(run("prepare", sent, out)[0] != 0, "prepare does not overwrite")
        check(run("validate", sheet, rec)[0] == 1, "the blank record does not validate")

        good_hd = dict(checker="A. Person", date="2027-01-15", sentences_sha256=B.sha256(sent),
                       sheet_sha256=B.sha256(sheet))
        rows = [["PXD000001", "Lys4", "yes", "S0002", "names Lys4, but it is the mTRAQ setting"],
                ["PXD000001", "Arg6", "no", "-", ""],
                ["PXD000001", "Lys8", "yes", "S0001", ""],
                ["PXD000001", "Arg10", "yes", "S0001, S0004", ""]] + \
               [["PXD000002", L, "n/a", "-", "no usable metadata"] for L in B.LABELS] + \
               [["PXD000003", L, "no", "-", "nothing listed"] for L in B.LABELS]
        filled = os.path.join(d, "filled.tsv")
        write_record(filled, good_hd, rows)
        rc, o, e = run("validate", sheet, filled)
        check(rc == 0 and "OK: 12 rows (3 yes, 5 no, 4 n/a)" in o and B.sha256(filled) in o, f"validate: {o} {e}")
        rc, o, e = run("compare", sent, sheet, filled)
        lines = o.strip().split("\n")
        check(rc == 0 and lines[1:] == ["PXD000001\tLys4\t-\tyes\tS0002\tnames Lys4, but it is the mTRAQ setting"],
              f"compare lists the one disagreement: {o}")
        check("agree 7; rule names, checker does not 0; checker names, rule does not 1; n/a 4" in e, f"counts: {e}")

        def bad(mod, hd=None, what=""):
            rr = [list(r) for r in rows]
            mod(rr)
            p = os.path.join(d, "bad.tsv")
            write_record(p, hd or good_hd, rr)
            rc, _, err = run("validate", sheet, p)
            check(rc == 1, f"validate refuses: {what} ({err.strip()})")

        bad(lambda rr: rr[0].__setitem__(2, "maybe"), what="named not yes/no")
        bad(lambda rr: rr[0].__setitem__(3, "-"), what="yes without a sentence id")
        bad(lambda rr: rr[0].__setitem__(3, "S0006"), what="a sentence id of another PXD")
        bad(lambda rr: rr[0].__setitem__(3, "S0099"), what="an unknown sentence id")
        bad(lambda rr: rr[4].__setitem__(2, "no"), what="a PXD without usable metadata not n/a")
        bad(lambda rr: rr.pop(1), what="a missing row")
        bad(lambda rr: rr.append(list(rr[0])), what="a row twice")
        bad(lambda rr: rr[1].__setitem__(3, ""), what="no without '-'")
        bad(lambda rr: rr[1].append("extra"), what="an extra column")
        bad(lambda rr: rr[1].__delitem__(slice(3, 5)), what="a row without sentence_ids")
        cut = os.path.join(d, "cut.tsv")  # an editor that cuts trailing tabs leaves an empty note out: still valid
        write_record(cut, good_hd, rows)
        with open(cut) as f: txt = f.read()
        with open(cut, "w") as f: f.write("".join(x.rstrip("\t\n") + "\n" for x in txt.splitlines(True)))
        check(run("validate", sheet, cut)[0] == 0, "a record without trailing tabs validates")
        bad(lambda rr: None, dict(good_hd, checker="<the person the owner names>"), "checker not named")
        bad(lambda rr: None, dict(good_hd, date="15.01.2027"), "date not YYYY-MM-DD")
        bad(lambda rr: None, dict(good_hd, sheet_sha256="0" * 64), "sheet sha256 differs")
        write_record(os.path.join(d, "x.tsv"), dict(good_hd, sentences_sha256="0" * 64), rows)
        check(run("compare", sent, sheet, os.path.join(d, "x.tsv"))[0] == 1, "compare refuses another sentence list")
        p = subprocess.run([sys.executable, "-I", os.path.join(HERE, "blinded_check.py"), "validate", sheet, filled],
                           capture_output=True, text=True)
        check(p.returncode == 0, "runs as a script: " + p.stderr)

    print("all checks passed" if not failures else f"{failures} checks failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
