"""PREREG-silac-v6 blinded sentence check (owner 2026-12-17: Q7 (b) adopted, Q8 (b) its names as the secondary
analysis): the checker's sheet, the record to fill, its validation, and the list of disagreements with the rule.

Usage:
  python3 -I blinded_check.py prepare SENTENCES_TSV OUT_DIR
      SENTENCES_TSV: the output of '../dev/truth_v6.py <truth table> <PRIDE listing> sentences <out>' on the committed
      truth table (columns pxd, field, label, kind, matched, verdict, context, sentence). Writes OUT_DIR/sheet.tsv
      (sid, pxd, field, sentence: each listed sentence once per PXD and field, ids S0001...; the rule's verdicts and
      contexts are left out, and there is no FASTag result) and OUT_DIR/record.tsv (one row per PXD and label to
      fill; rows of a PXD without usable metadata are 'n/a', rows of a PXD with nothing listed are 'no'). Prints the
      sha256 of the three files. Refuses to overwrite.
  python3 -I blinded_check.py validate SHEET RECORD
      Checks the filled record: the checker and the date are filled, sheet_sha256 is the sheet's, every PXD of the
      sheet has one row per label, 'named' is yes or no ('n/a' only where prepare wrote it), a 'yes' cites at least
      one sentence id of that PXD, a 'no' cites '-' or ids of that PXD. Exit 0 and the record's sha256 when it passes.
  python3 -I blinded_check.py compare SENTENCES_TSV SHEET RECORD
      Validates, then lists (TSV on stdout) every PXD and label where the rule's name (a 'named' row in
      SENTENCES_TSV, PTM accessions included: design_labels()) and the checker's differ; counts on stderr. Run it
      only after the truth record and the checker's record are committed (PREREG section 6).
"""
import csv, hashlib, os, re, sys

LABELS = ("Lys4", "Arg6", "Lys8", "Arg10")
SENT_COLS = ["pxd", "field", "label", "kind", "matched", "verdict", "context", "sentence"]
SHEET_COLS = ["sid", "pxd", "field", "sentence"]
REC_COLS = ["pxd", "label", "named", "sentence_ids", "note"]
NO_META = "(no usable PRIDE metadata: v6-c makes such a run INVALID; nothing to check)"
NOTHING = "(no sentence with a label form or SILAC words)"
PLACEHOLDER = "<"  # a header value still to fill starts with '<'


def sha256(path):
    with open(path, "rb") as f: return hashlib.sha256(f.read()).hexdigest()


def read_tsv(path, cols):
    with open(path, newline="") as f:
        lines = [x for x in f if not x.startswith("#")]
    rows = list(csv.DictReader(lines, delimiter="\t"))
    if not lines or lines[0].rstrip("\r\n").split("\t") != cols:
        raise SystemExit(f"{path}: columns must be {cols}")
    return rows


def header(path):
    """The '# key: value' lines at the top of a record."""
    out = {}
    with open(path) as f:
        for x in f:
            if not x.startswith("#"): break
            m = re.match(r"#\s*([a-z_0-9]+):\s*(.*?)\s*$", x)
            if m: out[m.group(1)] = m.group(2)
    return out


def prepare(sent_path, out_dir):
    rows = read_tsv(sent_path, SENT_COLS)
    sheet, kind, seen = [], {}, set()
    for r in rows:
        p = r["pxd"]
        if r["verdict"] == "no usable metadata": field, text, kind[p] = "-", NO_META, "n/a"
        elif r["field"] == "-": field, text, kind[p] = "-", NOTHING, kind.get(p, "no")
        elif r["context"] == "PTM accession":
            field, text = "ptm accession", f"{r['sentence']} [the accession of {r['label']}]"
        else: field, text = r["field"], r["sentence"]
        kind.setdefault(p, "check")
        if (p, field, text) in seen: continue
        seen.add((p, field, text))
        sheet.append(dict(sid=f"S{len(sheet) + 1:04d}", pxd=p, field=field, sentence=text))
    os.makedirs(out_dir, exist_ok=True)
    sp, rp = os.path.join(out_dir, "sheet.tsv"), os.path.join(out_dir, "record.tsv")
    for x in (sp, rp):
        if os.path.exists(x): raise SystemExit(f"{x} exists; not overwritten")
    with open(sp, "w", newline="") as f:
        w = csv.DictWriter(f, SHEET_COLS, delimiter="\t", lineterminator="\n")
        w.writeheader(); w.writerows(sheet)
    with open(rp, "w", newline="") as f:
        f.write("# PREREG-silac-v6 blinded sentence check: record. Fill 'named', 'sentence_ids' and 'note' per row and the\n"
                "# checker and date lines; see INSTRUCTIONS.md. Commit it with its sha256 before unblinding.\n"
                "# checker: <the person the owner names>\n# date: <YYYY-MM-DD>\n"
                f"# sentences_sha256: {sha256(sent_path)}\n# sheet_sha256: {sha256(sp)}\n")
        w = csv.DictWriter(f, REC_COLS, delimiter="\t", lineterminator="\n")
        w.writeheader()
        for p in dict.fromkeys(r["pxd"] for r in sheet):
            pre = {"n/a": ("n/a", "-", "no usable metadata"), "no": ("no", "-", "nothing listed")}.get(kind[p], ("", "", ""))
            for L in LABELS: w.writerow(dict(pxd=p, label=L, named=pre[0], sentence_ids=pre[1], note=pre[2]))
    n = len(dict.fromkeys(r["pxd"] for r in sheet))
    print(f"{sp}: {len(sheet)} sentences of {n} PXDs; {rp}: {4 * n} rows")
    for x in (sent_path, sp, rp): print(f"{sha256(x)}  {x}")
    return 0


def validate(sheet_path, rec_path, quiet=False):
    errs, hd = [], header(rec_path)
    sheet = read_tsv(sheet_path, SHEET_COLS)
    rec = read_tsv(rec_path, REC_COLS)
    for k in ("checker", "date"):
        if not hd.get(k) or hd[k].startswith(PLACEHOLDER): errs.append(f"header '{k}' is not filled")
    if hd.get("date") and not hd["date"].startswith(PLACEHOLDER) and not re.fullmatch(r"\d{4}-\d{2}-\d{2}", hd["date"]):
        errs.append("header 'date' is not YYYY-MM-DD")
    if hd.get("sheet_sha256") != sha256(sheet_path): errs.append("sheet_sha256 is not the sha256 of the sheet")
    sid_pxd = {r["sid"]: r["pxd"] for r in sheet}
    real = {r["sid"] for r in sheet if r["sentence"] not in (NO_META, NOTHING)}
    no_meta = {r["pxd"] for r in sheet if r["sentence"] == NO_META}
    want = {(p, L) for p in sid_pxd.values() for L in LABELS}
    got = {}
    for i, r in enumerate(rec, 1):
        key, where = (r["pxd"], r["label"]), f"row {i} ({r['pxd']} {r['label']})"
        if None in r or any(r[c] is None for c in REC_COLS[:4]):  # a missing empty note (trailing tab cut) is fine
            errs.append(f"{where}: not {len(REC_COLS)} tab-separated columns"); continue
        r["note"] = r["note"] or ""
        if key not in want: errs.append(f"{where}: not a PXD of the sheet or not one of {LABELS}"); continue
        if key in got: errs.append(f"{where}: twice"); continue
        got[key] = r
        named, ids = (r["named"] or "").strip(), (r["sentence_ids"] or "").strip()
        if r["pxd"] in no_meta:
            if named != "n/a": errs.append(f"{where}: a PXD without usable metadata stays 'n/a'")
            continue
        if named not in ("yes", "no"): errs.append(f"{where}: named must be yes or no, not {named!r}"); continue
        sids = [] if ids in ("", "-") else [x.strip() for x in ids.split(",")]
        if named == "yes" and not sids: errs.append(f"{where}: 'yes' needs the id of a sentence that names it")
        if named == "no" and not ids: errs.append(f"{where}: 'no' needs '-' or sentence ids")
        for s in sids:
            if s not in real or sid_pxd.get(s) != r["pxd"]: errs.append(f"{where}: {s} is no sentence of {r['pxd']}")
    for p, L in sorted(want - set(got)): errs.append(f"missing row: {p} {L}")
    if errs:
        for e in errs: print("ERROR:", e, file=sys.stderr)
        return 1, None
    c = {v: sum(1 for r in got.values() if r["named"].strip() == v) for v in ("yes", "no", "n/a")}
    if not quiet:
        print(f"OK: {len(got)} rows ({c['yes']} yes, {c['no']} no, {c['n/a']} n/a), checker {hd['checker']}, {hd['date']}")
        print(f"{sha256(rec_path)}  {rec_path}")
    return 0, got


def compare(sent_path, sheet_path, rec_path):
    rc, got = validate(sheet_path, rec_path, quiet=True)
    if rc: return rc
    if header(rec_path).get("sentences_sha256") != sha256(sent_path):
        print("ERROR: sentences_sha256 of the record is not the sha256 of SENTENCES_TSV", file=sys.stderr)
        return 1
    rule = {}
    for r in read_tsv(sent_path, SENT_COLS):
        rule.setdefault(r["pxd"], set())
        if r["verdict"] == "named": rule[r["pxd"]].add(r["label"])
    w = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    w.writerow(["pxd", "label", "rule", "checker", "sentence_ids", "note"])
    n = dict(agree=0, rule_only=0, checker_only=0, na=0)
    for (p, L), r in sorted(got.items(), key=lambda x: (list(rule).index(x[0][0]), LABELS.index(x[0][1]))):
        if r["named"].strip() == "n/a": n["na"] += 1; continue
        a, b = L in rule.get(p, ()), r["named"].strip() == "yes"
        if a == b: n["agree"] += 1; continue
        n["rule_only" if a else "checker_only"] += 1
        w.writerow([p, L, "named" if a else "-", r["named"], r["sentence_ids"], r["note"]])
    print(f"agree {n['agree']}; rule names, checker does not {n['rule_only']}; checker names, rule does not "
          f"{n['checker_only']}; n/a {n['na']}", file=sys.stderr)
    return 0


def main(argv):
    if len(argv) == 4 and argv[1] == "prepare": return prepare(argv[2], argv[3])
    if len(argv) == 4 and argv[1] == "validate": return validate(argv[2], argv[3])[0]
    if len(argv) == 5 and argv[1] == "compare": return compare(argv[2], argv[3], argv[4])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
