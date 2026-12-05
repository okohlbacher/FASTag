#!/usr/bin/env python3
"""CTD diff against the previous release (1.21 CI gate; openms-cli-optimizer G2).

    ctd_diff.py <baseline.ctd> <candidate.ctd> <removed-options.tsv> <CHANGELOG.md> [--report]

Compares the options of two -write_ctd files: name, type, default, valid values or range, advanced, formats
(and descriptions, which are reported but never fail). Every difference must be declared:
  - an option the baseline has and the candidate lacks: a row of removed-options.tsv;
  - a valid value the candidate lost: a row of removed-options.tsv for that value, or the option named in the
    CHANGELOG since the baseline's release;
  - any other difference (a new option, a changed type, default, range, valid values, advanced flag or formats):
    the option named (as `-name`) in the CHANGELOG sections above the baseline's release heading.
Exit 0 when all are declared, 1 otherwise (each undeclared one printed), 2 on usage errors. --report prints every
difference with how it is declared.
"""
import re
import sys
import xml.etree.ElementTree as ET


def options(path):
    root = ET.parse(path).getroot()
    version = root.get("version", "")
    out = {}

    def walk(node, prefix):
        for child in node:
            tag = child.tag
            if tag == "NODE":
                name = child.get("name")
                walk(child, prefix + [name])
            elif tag in ("ITEM", "ITEMLIST"):
                # FASTag's own options: FASTag:1:<name>
                if prefix[:2] != ["FASTag", "1"]:
                    continue
                name = ":".join(prefix[2:] + [child.get("name")])
                value = child.get("value")
                if tag == "ITEMLIST":
                    value = [li.get("value") for li in child.findall("LISTITEM")]
                out[name] = {
                    "kind": tag,
                    "type": child.get("type", ""),
                    "default": value,
                    "restrictions": child.get("restrictions", ""),
                    "advanced": child.get("advanced", "false"),
                    "formats": child.get("supported_formats", ""),
                    "description": child.get("description", ""),
                }

    params = root.find("PARAMETERS")
    walk(params if params is not None else root, [])
    return version, out


def removed_rows(tsv):
    rows = set()
    header = False
    for line in open(tsv, encoding="utf-8"):
        line = line.rstrip("\n").rstrip("\r")
        if not line or line.startswith("#"):
            continue
        if not header:
            header = True
            continue
        c = line.split("\t")
        rows.add((c[0], "" if c[1] == "-" else c[1]))
    return rows


def changelog_since(path, base_version):
    """The CHANGELOG text above the heading of the baseline's release ("## <version> (" ...)."""
    text = open(path, encoding="utf-8").read()
    m = re.search(r"^## %s(?: |$)" % re.escape(base_version), text, re.M)
    if not m:
        raise SystemExit("ctd_diff: the CHANGELOG has no heading for the baseline's release %s" % base_version)
    return text[: m.start()]


def main(argv):
    if len(argv) < 5:
        print(__doc__, file=sys.stderr)
        return 2
    base_ctd, cand_ctd, tsv, changelog = argv[1:5]
    report = "--report" in argv[5:]
    base_v, base = options(base_ctd)
    _cand_v, cand = options(cand_ctd)
    removed = removed_rows(tsv)
    since = changelog_since(changelog, base_v)

    def named(n):
        return ("`-%s`" % n) in since or ("`-%s " % n) in since

    undeclared, lines = [], []

    def note(ok, what, how):
        lines.append("%s\t%s\t%s" % ("ok" if ok else "UNDECLARED", what, how))
        if not ok:
            undeclared.append(what)

    for n in sorted(set(base) - set(cand)):
        note((n, "") in removed, "-%s removed" % n, "removed-options.tsv" if (n, "") in removed else "no row")
    for n in sorted(set(cand) - set(base)):
        note(named(n), "-%s added" % n, "CHANGELOG" if named(n) else "not in the CHANGELOG since %s" % base_v)
    for n in sorted(set(base) & set(cand)):
        b, c = base[n], cand[n]
        for key in ("kind", "type", "default", "restrictions", "advanced", "formats"):
            if b[key] == c[key]:
                continue
            what = "-%s %s: %r -> %r" % (n, key, b[key], c[key])
            if key == "restrictions" and b["type"] == "string" and c["type"] == "string" and b["restrictions"]:
                lost = [v for v in b["restrictions"].split(",") if v not in c["restrictions"].split(",")]
                if lost and all((n, v) in removed for v in lost) and \
                        all(v in b["restrictions"].split(",") for v in c["restrictions"].split(",") if v):
                    note(True, what, "removed-options.tsv (values %s)" % ",".join(lost))
                    continue
            note(named(n), what, "CHANGELOG" if named(n) else "not in the CHANGELOG since %s" % base_v)
        if b["description"] != c["description"]:
            lines.append("info\t-%s description changed\t(not gated)" % n)

    if report:
        print("\n".join(lines))
    for u in undeclared:
        print("UNDECLARED: %s" % u, file=sys.stderr)
    print("ctd_diff: %d differences against %s, %d undeclared" %
          (sum(1 for l in lines if not l.startswith("info")), base_v, len(undeclared)))
    return 1 if undeclared else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
