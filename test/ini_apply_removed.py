#!/usr/bin/env python3
"""Applies data/cli/removed-options.tsv to an old INI or CTD the way the app maps saved settings (the column app).

A test helper (golden_ini_cli_test.sh), not a user tool: FASTag refuses removed names with a message that says what
to use instead, and does not rewrite files (owner decision Q1, 2026-12-05).

    ini_apply_removed.py <removed-options.tsv> <old.ini> <out.ini>

Rules: drop removes the item (the option's default applies); rename:<new> renames it; set:<new>=<v> replaces it by
<new> = <v>; when:<old>:<new>=<v> does that only when the saved value is <old> and otherwise removes the item. A row
for a value applies only when the item holds that value. Every item is mapped, in any section (the golden files
hold FASTag's sections only).
"""
import re
import sys


def load(tsv):
    rows = []
    header = False
    for line in open(tsv, encoding="utf-8"):
        line = line.rstrip("\n").rstrip("\r")
        if not line or line.startswith("#"):
            continue
        if not header:
            header = True
            continue
        name, value, _repl, _rel, _reason, app, _old_default = line.split("\t")
        rows.append((name, "" if value == "-" else value, app))
    return rows


def item_value(tag):
    m = re.search(r'\svalue="([^"]*)"', tag)
    return m.group(1) if m else None


def new_item(name, value):
    return '<ITEM name="%s" value="%s" type="string" description="" required="false" advanced="false" />' % (name, value)


def apply(rows, xml):
    by_name = {}
    for name, value, app in rows:
        by_name.setdefault(name, []).append((value, app))

    def repl(tag, name):
        if name not in by_name:
            return tag
        saved = item_value(tag) if tag.startswith("<ITEM ") else None
        for value, app in by_name[name]:
            if value and saved != value:
                continue
            if app == "drop":
                return ""
            if app.startswith("rename:"):
                return tag.replace('name="%s"' % name, 'name="%s"' % app[7:], 1)
            if app.startswith("set:"):
                new, v = app[4:].split("=", 1)
                return new_item(new, v)
            if app.startswith("when:"):
                old, rest = app[5:].split(":", 1)
                new, v = rest.split("=", 1)
                return new_item(new, v) if saved == old else ""
            raise SystemExit("unknown app rule %r" % app)
        return tag

    pattern = re.compile(r'<ITEMLIST name="([^"]+)"[^>]*>.*?</ITEMLIST>|<ITEM name="([^"]+)"[^>]*/>', re.S)

    return pattern.sub(lambda m: repl(m.group(0), m.group(1) or m.group(2)), xml)


def main():
    tsv, src, dst = sys.argv[1:4]
    xml = open(src, encoding="iso-8859-1").read()
    out = apply(load(tsv), xml)
    open(dst, "w", encoding="iso-8859-1").write(out)


if __name__ == "__main__":
    main()
