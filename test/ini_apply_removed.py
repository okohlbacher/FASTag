#!/usr/bin/env python3
"""Applies data/cli/removed-options.tsv to an old INI or CTD the way the app maps saved settings (the column app).

A test helper (golden_ini_cli_test.sh), not a user tool: FASTag refuses removed names with a message that says what
to use instead, and does not rewrite files (owner decision Q1, 2026-12-05).

    ini_apply_removed.py <removed-options.tsv> <old.ini> <out.ini>

Rules (the table's header describes them): drop removes the item (the option's default applies); rename:<new>
renames it, unless its value is the old default (then it goes); set:<new>=<v> and when:<old>:<new>=<v> replace it
by <new> = <v>; percent:<new> turns a share f > 0 into <new> = 100f%; append:<new>=<item> adds <item> to the list
<new> when the value is true; custom:complement_window merges -complement_tolerance, -complement_tol_factor and
-complement_tolerance_unit. A value row applies only when the item holds that value; a "type:<t>" row turns an
item of type <t> into a one-item list. Every item is mapped, in any section (the golden files hold FASTag's
sections only).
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
        name, value, _repl, _rel, _reason, app, old_default = line.split("\t")[:7]  # 1.21.3: + ini_at_default
        rows.append((name, "" if value == "-" else value, app, "" if old_default == "-" else old_default))
    return rows


def attr(tag, key):
    m = re.search(r'\s%s="([^"]*)"' % key, tag)
    return m.group(1) if m else None


def item(name, value, typ="string"):
    return '<ITEM name="%s" value="%s" type="%s" description="" required="false" advanced="false" />' % (name, value, typ)


def itemlist(name, values, typ="string"):
    return ('<ITEMLIST name="%s" type="%s" description="" required="false" advanced="false">' % (name, typ)
            + "".join('<LISTITEM value="%s"/>' % v for v in values) + "</ITEMLIST>")


def same(a, b):
    if a == b:
        return True
    try:
        return float(a) == float(b)
    except (TypeError, ValueError):
        return False


def percent_text(t):
    """A share as a percentage by moving its decimal point two places as text ("0.1" -> "10%")."""
    m = re.match(r"^\+?(\d*)(?:\.(\d*))?(?:[eE]([+-]?\d+))?$", t.strip())
    digits = m.group(1) + (m.group(2) or "")
    point = len(m.group(1)) + int(m.group(3) or 0) + 2
    if point <= 0:
        s = "0." + "0" * -point + digits
    elif point >= len(digits):
        s = digits + "0" * (point - len(digits))
    else:
        s = digits[:point] + "." + digits[point:]
    s = re.sub(r"^0+(?=\d)", "", s)
    if "." in s:
        s = s.rstrip("0").rstrip(".")
    return s + "%"


def complement_window(saved):
    """-complement_window from the three old values (each its 1.20 default when absent)."""
    unit = saved.get("complement_tolerance_unit", "Da")
    tol = saved.get("complement_tolerance", "0.02")
    k = saved.get("complement_tol_factor", "0.5")
    if unit == "auto":
        return "auto" if same(tol, "0.02") else "auto:%sDa" % tol
    if unit == "fragment":
        return "%sfragment" % k
    # 1.20 read a given -complement_tol_factor as a chosen window: fixed, not measured (auto by unit)
    return "" if same(tol, "0.02") and same(k, "0.5") else "%sDa" % tol


def apply(rows, xml):
    by_name = {}
    for name, value, app, old_default in rows:
        by_name.setdefault(name, []).append((value, app, old_default))
    pattern = re.compile(r'<ITEMLIST name="([^"]+)"[^>]*>.*?</ITEMLIST>|<ITEM name="([^"]+)"[^>]*/>', re.S)
    saved = {}
    for m in pattern.finditer(xml):
        if m.group(2):
            saved[m.group(2)] = attr(m.group(0), "value")
    extra = []          # items to add at the end of the section
    appended = {}       # list name -> items
    done_custom = set()
    replaced = set()
    # custom:glyco/species/census (1.21): the flag's meaning moved to the path. True: <x>_out auto unless a path
    # is set; false: a path 1.20 ignored is cleared (the species report of -taxdb with -species_out excepted).
    outputs = {}
    for flag, paths in (("glyco", ["glyco_out"]), ("species", ["species_out"]),
                        ("census", ["census_out", "census_summary_out"])):
        if flag not in saved or not any(app == "custom:" + flag for _v, app, _d in by_name.get(flag, [])):
            continue
        on = saved.get(flag) == "true"
        if flag == "species" and saved.get("taxdb") and saved.get("species_out"):
            on = True
        if on:
            if not any(saved.get(p) for p in paths):
                outputs[paths[0]] = "auto"
            for p in paths:
                if saved.get(p) == "auto":
                    outputs[p] = "./auto"  # a file literally named auto (auto names the derived path since 1.21)
        else:
            for p in paths:
                if saved.get(p):
                    outputs[p] = ""

    # The implicit shortlist recipe of 1.15.4 to 1.20 (removedOptions.ts shortlistRecipe; an INI of 1.14 to 1.20
    # always has -shortlist_defaults): a tryptic shortlist run took each recipe value not given, and an INI value
    # equal to the default is not given.
    if "shortlist_defaults" in saved and any(saved.get(n) for n in ("shortlist_out", "fasta_out", "search_config_out")) \
            and (saved.get("shortlist_protease") or "trypsin") == "trypsin" \
            and (saved.get("shortlist_defaults") or "recipe") == "recipe":
        defaults = {"tag_length": "3", "extension": "0", "shortlist_min_spectra": "2", "recon_min_length": "0",
                    "recon_missed_cleavages": "1", "shortlist_max_evalue": "0.1"}
        recipe = {"extension": "6", "shortlist_min_spectra": "1", "recon_min_length": "6",
                  "recon_missed_cleavages": "2", "shortlist_max_evalue": "10"}
        for n, v in recipe.items():
            if same(saved.get(n, defaults[n]), defaults[n]):
                outputs[n] = v
        if same(saved.get("tag_length", "3"), "3") and not saved.get("tag_lengths"):
            outputs["tag_length"] = "4"
        if saved.get("shortlist_gapped") != "true":
            outputs["shortlist_gapped"] = "on"

    def mapped_item(name, v):
        if name == "tag_length":
            return itemlist(name, [v], "int")
        kind = "output-file" if name.endswith("_out") else "string" if name == "shortlist_gapped" else "double" \
            if name == "shortlist_max_evalue" else "int"
        return item(name, v, kind)

    def repl(tag, name):
        if name in outputs:
            return mapped_item(name, outputs.pop(name))
        if name not in by_name:
            return tag
        is_item = tag.startswith("<ITEM ")
        value_now = attr(tag, "value") if is_item else None
        for value, app, old_default in by_name[name]:
            if value.startswith("type:"):
                if is_item and attr(tag, "type") == value[5:]:
                    return itemlist(name, [value_now], value[5:])
                continue
            if value and value_now != value:
                continue
            if app == "drop":
                return ""
            if app.startswith("replace:"):  # a non-default value wins over the new name's item
                if value_now is not None and same(value_now, old_default):
                    return ""
                if not is_item and "<LISTITEM" not in tag:
                    return ""
                new = app[8:]
                replaced.add(new)
                return tag.replace('name="%s"' % name, 'name="%s" data-replacing="1"' % new, 1)
            if app.startswith("rename:"):
                if value_now is not None and same(value_now, old_default):
                    return ""
                if not is_item and "<LISTITEM" not in tag:
                    return ""  # an empty list: the default
                if saved.get(app[7:]) and not same(saved[app[7:]], old_default):
                    return ""  # the new name holds a value (1.20: -recon_fasta won over -recon_proteome)
                return tag.replace('name="%s"' % name, 'name="%s"' % app[7:], 1)
            if app.startswith("set:"):
                new, v = app[4:].split("=", 1)
                return item(new, v) if value_now not in ("", "false", None) else ""
            if app.startswith("when:"):
                old, rest = app[5:].split(":", 1)
                new, v = rest.split("=", 1)
                return item(new, v) if value_now == old else ""
            if app.startswith("percent:"):
                try:
                    f = float(value_now)
                except (TypeError, ValueError):
                    f = 0.0
                # a share in (0, 1] when no count is given (a count of 0, 00 or +0 is none: 1.20's count won)
                count = saved.get("subsample_spectra", "0")
                if 0 < f <= 1 and (count == "" or same(count, "0")):
                    extra.append(item(app[8:], percent_text(value_now)))
                return ""
            if app.startswith("append:"):
                new, it = app[7:].split("=", 1)
                if value_now == "true":
                    appended.setdefault(new, []).append(it)
                return ""
            if app in ("custom:glyco", "custom:species", "custom:census"):
                return ""  # its <x>_out items carry its meaning (outputs, above)
            if app == "custom:complement_window":
                if "complement_window" not in done_custom:
                    done_custom.add("complement_window")
                    w = complement_window(saved)
                    if w:
                        extra.append(item("complement_window", w))
                return ""
            raise SystemExit("unknown app rule %r" % app)
        return tag

    out = pattern.sub(lambda m: repl(m.group(0), m.group(1) or m.group(2)), xml)
    # a replace: rule's target: the replacing item (marked) wins over any other item of that name, in any order
    for new in replaced:
        items = list(re.finditer(r'<ITEMLIST name="%s"[^>]*>.*?</ITEMLIST>|<ITEM name="%s"[^>]*/>' % (new, new), out, re.S))
        marked = [it for it in items if 'data-replacing="1"' in it.group(0)]
        same_node = lambda a, b: re.search(r"</?NODE\b", out[min(a.end(), b.end()):max(a.start(), b.start())]) is None
        for it in reversed(items):
            # only in the section the replacing item is in (another instance keeps its own)
            if it not in marked and any(same_node(it, m) for m in marked):
                out = out[:it.start()] + out[it.end():]
        out = out.replace(' data-replacing="1"', '')
    extra += [itemlist(n, v) for n, v in appended.items()]
    # what a sparse INI did not list (no item to replace above)
    extra += [mapped_item(n, v) for n, v in outputs.items() if v]
    if extra:
        # in FASTag's instance section, before its -in item
        anchor = re.search(r'<ITEM name="in" ', out)
        if not anchor:
            raise SystemExit("no -in item to anchor the mapped items")
        out = out[:anchor.start()] + "\n".join(extra) + "\n" + out[anchor.start():]
    return out


def main():
    tsv, src, dst = sys.argv[1:4]
    xml = open(src, encoding="iso-8859-1").read()
    out = apply(load(tsv), xml)
    open(dst, "w", encoding="iso-8859-1").write(out)


if __name__ == "__main__":
    main()
