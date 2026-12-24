#!/usr/bin/env bash
# Removed option names and values (1.21; data/cli/removed-options.tsv, one declaration):
#   1. the table: its header, six cells per row, an app rule of the documented grammar, no name twice;
#      each removed option is unknown to the build (-write_ini) and each removed value invalid for its option;
#      each row of a release is named in that release's CHANGELOG "Removed" section (the Unreleased one
#      while the version is in development)
#   2. each row on the command line: exit 6 before anything runs, the message names the replacement (or none),
#      no output written; all rows at once: one message each, then the count
#   3. in an -ini file (INI XML, CTD XML, JSON): the same, with "(in <file>)"; an item of another tool's
#      section is not FASTag's (TOPPBase ignores it), so it is not reported
#   4. the build's own -write_ini loads, and has none of the names
#   5. (1.21.3, column ini_at_default "ignore": -alkylation_alias_budget) an XML -ini item at the old default is
#      ignored with one warning line and the run succeeds, the file untouched and no temporary copy left; another
#      value in the INI, a JSON -ini and the command line (any value) still stop with exit 6
#   6. (1.22.0, the same for -gap_groups at its 1.21 default false, a row without a replacement) the 1.21.2 INI
#      loads with its warnings; true in an INI, a JSON -ini (with the pointing error) and -gap_groups (bare, or
#      true, false, on, off) on the command line exit 6
#   7. (1.29.0, the same for -extension_da_stop false and -delta_loc_model strict) four warnings for the 1.21.2 INI;
#      true / unique in an INI exit 6
#
#   removed_options_cli_test.sh <FASTag> <source dir>
set -u
BIN="$1"; SRC="$2"
TSV="$SRC/data/cli/removed-options.tsv"
IN="$SRC/test/fixtures/Ecoli_MS2_small.mzML"
"$BIN" --help >/dev/null 2>&1 || { echo "SKIP: binary cannot initialize" >&2; exit 77; }
PY=""
for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY="$c"; break; }; done
[ -n "$PY" ] || { echo "SKIP: no python3" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-removed.XXXXXX") || exit 1
# Windows: the native CLI prints C:/... where the shell has /tmp/... (the "(in <ini>)" of the messages).
command -v cygpath >/dev/null 2>&1 && TMP=$(cygpath -m "$TMP")
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

# ---- 1. the table
"$BIN" -write_ini "$TMP/cur.ini" > /dev/null 2>&1 || fail "-write_ini"
"$PY" - "$TSV" "$TMP/cur.ini" "$SRC/CHANGELOG.md" "$SRC/CMakeLists.txt" "$SRC/gui/src/fixtures/ini" > "$TMP/rows.txt" <<'PYEOF' || fail "the table (above)"
import glob, os, re, sys
tsv, ini, changelog, cmake, gold_dir = sys.argv[1:6]
# The golden -write_ini of each release (gui/src/fixtures/ini/fastag-<version>-write_ini.ini): a row is checked
# against the newest one older than its removed_in, the last release that had the option (or the value).
def vkey(v): return tuple(int(x) for x in v.split("."))
goldens = []
for f in glob.glob(os.path.join(gold_dir, "fastag-*-write_ini.ini")):
    v = re.match(r"fastag-([0-9.]+)-write_ini\.ini$", os.path.basename(f)).group(1)
    g = {}
    gx = open(f, encoding="iso-8859-1").read()
    for m in re.finditer(r'<ITEM name="([^"]+)" value="([^"]*)"', gx): g[m.group(1)] = m.group(2)
    for m in re.finditer(r'<ITEMLIST name="([^"]+)"[^>]*>(.*?)</ITEMLIST>', gx, re.S):
        g[m.group(1)] = " ".join(re.findall(r'value="([^"]*)"', m.group(2)))
    goldens.append((vkey(v), g))
goldens.sort()
assert goldens and goldens[0][0] <= vkey("1.20"), "no golden INI of 1.20 or older in " + gold_dir
def golden_before(rel):
    older = [g for v, g in goldens if v < vkey(rel)]
    return older[-1] if older else {}
lines = [l.rstrip("\n").rstrip("\r") for l in open(tsv, encoding="utf-8")]
body = [l for l in lines if l and not l.startswith("#")]
assert body and body[0] == "name\tvalue\treplacement\tremoved_in\treason\tapp\told_default\tini_at_default", "header: %r" % (body[:1],)
xml = open(ini, encoding="iso-8859-1").read()
items = {}
for m in re.finditer(r'<ITEM(?:LIST)? name="([^"]+)"([^>]*)>', xml):
    r = re.search(r'restrictions="([^"]*)"', m.group(2))
    items[m.group(1)] = r.group(1) if r else ""
rule = re.compile(r'^(drop|rename:[a-z0-9_]+|replace:[a-z0-9_]+|percent:[a-z0-9_]+|append:[a-z0-9_]+=[a-z0-9_]+|custom:[a-z_]+'
                  r'|set:[a-z0-9_]+=[^\t]*|when:[^:\t]+:[a-z0-9_]+=[^\t]*)$')
seen = set()
bad = []
text = open(changelog, encoding="utf-8").read()
def removed_section(rel):
    # the release's section, "## <rel>.x (date)"; "## Unreleased" while no release of it has a heading yet
    heads = [m for m in re.finditer(r'^## (.+)$', text, re.M)]
    def sec(i):
        h = heads[i]
        body = text[h.end(): heads[i + 1].start() if i + 1 < len(heads) else len(text)]
        m = re.search(r'^### Removed\b(.*?)(?=^### |\Z)', body, re.M | re.S)
        return m.group(1) if m else None
    for i, h in enumerate(heads):
        if re.match(re.escape(rel) + r'(\.0)? ', h.group(1) + " "):
            return sec(i)
    for i, h in enumerate(heads):
        # "## Unreleased" or "## Unreleased (<rel>.x)" (1.21.3: the version in development named)
        if h.group(1) == "Unreleased" or re.match(r'Unreleased \(' + re.escape(rel) + r'(\.\d+)*\)$', h.group(1)):
            return sec(i)
    return None
for l in body[1:]:
    c = l.split("\t")
    if len(c) != 8: bad.append("not 8 cells: " + l); continue
    name, value, repl, rel, reason, app, old_default, ini_at_default = c
    golden = golden_before(rel)
    # 1.21.3: "ignore" tolerates an XML -ini item at old_default (section 5); only for an option row with one
    if ini_at_default not in ("-", "ignore"): bad.append("ini_at_default: " + l)
    if ini_at_default == "ignore" and (value != "-" or old_default == "-"): bad.append("ignore without an option's old_default: " + l)
    # old_default: the default the last release that had the option wrote (its golden -write_ini)
    if value == "-" and name in golden and old_default != (golden[name] or "-"):
        bad.append("old_default of -%s: %r, the INI of the release before %s has %r" % (name, old_default, rel, golden[name]))
    # a value row's old_default is "-", or the value itself when it was the option's default (dropped without a word)
    if value != "-" and old_default not in ("-", value): bad.append("a value row with another old_default: " + l)
    if value != "-" and old_default == value and name in golden and golden[name] != value:
        bad.append("old_default of -%s %s: the INI of the release before %s has %r" % (name, value, rel, golden[name]))
    if not re.fullmatch(r'[a-z][a-z0-9_]*', name): bad.append("name: " + l)
    key = (name, value)
    if key in seen: bad.append("twice: " + l)
    seen.add(key)
    if not rel or not reason or reason == "-": bad.append("removed_in/reason: " + l)
    if not rule.match(app): bad.append("app rule: " + l)
    if value == "-":
        if name in items: bad.append("-%s is still registered" % name)
    else:
        if name not in items: bad.append("-%s (of a removed value) is not registered" % name)
        elif value.startswith("type:"): pass  # the option's type changed (an INI item of the old type)
        elif value in items[name].split(","): bad.append("-%s %s is still a valid value" % (name, value))
    sec = removed_section(rel)
    token = "-" + name + ("" if value == "-" else " " + value)
    if sec is None: bad.append("no CHANGELOG Removed section for %s (%s)" % (rel, token))
    elif ("`" + token + "`") not in sec and ("`-" + name + "`") not in sec: bad.append("CHANGELOG %s Removed lacks `%s`" % (rel, token))
    assert "|" not in l, "a cell with |: " + l
    print("|".join([name, "" if value == "-" else value, "" if repl == "-" else repl, rel, reason]))
if bad:
    print("\n".join(bad), file=sys.stderr); sys.exit(1)
PYEOF
# Python ends its lines with CRLF on Windows: the last cell (the reason) would carry the CR.
tr -d '\r' < "$TMP/rows.txt" > "$TMP/rows.lf" && mv "$TMP/rows.lf" "$TMP/rows.txt"
n=$(wc -l < "$TMP/rows.txt" | tr -d ' ')
[ "$n" -gt 0 ] || fail "the table has no rows"

msg() {  # name value replacement removed_in reason where
  local m="-$1"
  case $2 in '') ;; type:flag) m="$m as a flag" ;; type:*) m="$m as a single ${2#type:}" ;; *) m="$m $2" ;; esac
  [ -n "$6" ] && m="$m (in $6)"
  m="$m was removed in $4 ($5); "
  if [ -n "$3" ]; then m="${m}use $3."; else m="${m}no replacement."; fi
  printf 'Error: %s\n' "$m"
}

# ---- 2. the command line, row by row and all at once
ALL=()
na=0
while IFS='|' read -r name value repl rel reason; do
  case $value in type:flag) ;; type:*) continue ;; esac  # an INI item of the old type: section 3
  na=$((na + 1))
  args=("-$name"); case $value in ''|type:flag) ;; *) args+=("$value") ;; esac
  ALL+=("${args[@]}")
  mkdir -p "$TMP/c"; rm -f "$TMP/c/t.tsv"
  "$BIN" -in "$IN" -out "$TMP/c/t.tsv" "${args[@]}" > "$TMP/c/out" 2> "$TMP/c/err" </dev/null
  rc=$?
  [ $rc = 6 ] || { cat "$TMP/c/err" >&2; fail "${args[*]}: exit $rc, not 6"; }
  tr -d '\r' < "$TMP/c/err" > "$TMP/side.a"
  grep -qxF -- "$(msg "$name" "$value" "$repl" "$rel" "$reason" "")" "$TMP/side.a" \
    || { cat "$TMP/c/err" >&2; fail "${args[*]}: no pointing message"; }
  grep -q "Unknown (or deprecated)\|Invalid value\|Trailing arguments" "$TMP/c/err" && fail "${args[*]}: TOPPBase parsed it"
  [ -e "$TMP/c/t.tsv" ] && fail "${args[*]}: an output was written"
  [ -s "$TMP/c/out" ] && fail "${args[*]}: stdout is not empty"
done < "$TMP/rows.txt"
"$BIN" -in "$IN" -out "$TMP/all.tsv" "${ALL[@]}" > /dev/null 2> "$TMP/all.err" </dev/null
[ $? = 6 ] || fail "all rows at once: not exit 6"
[ "$(grep -c ' was removed in ' "$TMP/all.err")" = "$na" ] || { cat "$TMP/all.err" >&2; fail "all rows at once: not one message per row"; }
tr -d '\r' < "$TMP/all.err" > "$TMP/side.a"
grep -qx "Error: $na options were removed; see the CHANGELOG, \"Removed\". Nothing was run." "$TMP/side.a" || fail "no count line"
# --name (TOPPBase takes two dashes too)
first=$(head -1 "$TMP/rows.txt" | cut -d'|' -f1)
"$BIN" -in "$IN" -out "$TMP/dd.tsv" "--$first" > /dev/null 2>&1 </dev/null; [ $? = 6 ] || fail "--$first: not exit 6"
# a removed name as the VALUE of another option is a value, not an option
"$BIN" -in "$IN" -out "$TMP/v.tsv" -search_decoy_prefix "$first" -threads 2 > /dev/null 2>&1 </dev/null || fail "a removed name as a value was refused"

# ---- 3. an -ini file: INI XML, CTD XML, JSON
"$PY" - "$TMP/cur.ini" "$TMP/rows.txt" "$TMP/old.ini" "$TMP/other.ini" <<'PYEOF' || fail "INI edit"
import sys
cur, rows, out, other = sys.argv[1:5]
xml = open(cur, encoding="iso-8859-1").read()
add, vals = [], []
for l in open(rows, encoding="utf-8"):
    name, value = l.rstrip("\n").split("|")[:2]
    if value:
        vals.append((name, value))
    else:
        add.append('<ITEM name="%s" value="" type="string" description="" required="false" advanced="true" />' % name)
anchor = '<ITEM name="in" '
assert anchor in xml
o = xml.replace(anchor, "\n".join(add) + "\n" + anchor, 1)
import re
skip, valued = [], set()
for name, value in vals:
    if value == "type:flag":
        skip.append(name + "|" + value)
        continue  # a former flag in an INI is a string item: its value rows
    if name in valued:
        skip.append(name + "|" + value)
        continue  # one item per option: the option's first removed value only
    valued.add(name)
    if value.startswith("type:"):
        # the old type: an ITEM where the option is an ITEMLIST now
        o, k = re.subn(r'<ITEMLIST name="%s".*?</ITEMLIST>' % name,
                       '<ITEM name="%s" value="4" type="%s" description="" required="false" advanced="false" />'
                       % (name, value[5:]), o, count=1, flags=re.S)
        assert k == 1, name
        continue
    o, k = re.subn(r'(<ITEM name="%s" value=")[^"]*(")' % name, r'\g<1>%s\g<2>' % value, o)
    assert k == 1, name
    o = re.sub(r'(<ITEM name="%s" value="%s"[^>]*?) restrictions="[^"]*"' % (name, value), r'\1', o)
open(out, "w", encoding="iso-8859-1").write(o)
open(out + ".skip", "w").write("".join(x + "\n" for x in skip))
# another tool's section with a removed name: not FASTag's
first = add[0]
o2 = xml.replace('</PARAMETERS>', '<NODE name="OtherTool" description=""><NODE name="1" description="">%s</NODE></NODE>\n</PARAMETERS>' % first, 1)
open(other, "w", encoding="iso-8859-1").write(o2)
PYEOF
tr -d '\r' < "$TMP/old.ini.skip" > "$TMP/skip.lf" && mv "$TMP/skip.lf" "$TMP/old.ini.skip"
"$BIN" -in "$IN" -out "$TMP/i.tsv" -ini "$TMP/old.ini" > /dev/null 2> "$TMP/ini.err" </dev/null
[ $? = 6 ] || { cat "$TMP/ini.err" >&2; fail "-ini with removed names: not exit 6"; }
tr -d '\r' < "$TMP/ini.err" > "$TMP/side.a"
while IFS='|' read -r name value repl rel reason; do
  grep -qxF -- "$name|$value" "$TMP/old.ini.skip" && continue
  grep -qxF -- "$(msg "$name" "$value" "$repl" "$rel" "$reason" "$TMP/old.ini")" "$TMP/side.a" \
    || { cat "$TMP/ini.err" >&2; fail "-ini: no pointing message for -$name $value"; }
done < "$TMP/rows.txt"
[ -e "$TMP/i.tsv" ] && fail "-ini: an output was written"
"$BIN" -in "$IN" -out "$TMP/o.tsv" -ini "$TMP/other.ini" -threads 2 > /dev/null 2> "$TMP/other.err" </dev/null \
  || { cat "$TMP/other.err" >&2; fail "a removed name in another tool's section was refused"; }
# JSON (keys; a key's string value)
jn=$(head -1 "$TMP/rows.txt" | cut -d'|' -f1)
jv=$(awk -F'|' '$2 != "" && $2 !~ /^type:/ { print $1 "|" $2; exit }' "$TMP/rows.txt")
printf '{\n  "%s": "x",\n  "%s": "%s"\n}\n' "$jn" "${jv%%|*}" "${jv#*|}" > "$TMP/old.json"
"$BIN" -in "$IN" -out "$TMP/j.tsv" -ini "$TMP/old.json" > /dev/null 2> "$TMP/json.err" </dev/null
[ $? = 6 ] || { cat "$TMP/json.err" >&2; fail "-ini JSON: not exit 6"; }
[ "$(grep -c ' was removed in ' "$TMP/json.err")" = 2 ] || { cat "$TMP/json.err" >&2; fail "-ini JSON: not 2 messages"; }

# The scanner reads the file as TOPPBase does (kimi on #252): an instance other than FASTag:1, a null JSON value,
# CDATA text and another attribute's value are not FASTag's settings; an entity or a JSON escape is decoded;
# of two -ini only the last is read.
"$PY" - "$TMP/cur.ini" "$TMP" "$jn" <<'PYEOF' || fail "parser fixtures"
import sys
cur, d, name = sys.argv[1:4]
xml = open(cur, encoding="iso-8859-1").read()
item = '<ITEM name="%s" value="" type="string" description="" required="false" advanced="true" />' % name
def w(f, s): open(d + "/" + f, "w", encoding="iso-8859-1").write(s)
# instance 2 beside instance 1
w("inst2.ini", xml.replace('<NODE name="1" ', '<NODE name="2" description=""><ITEM name="%s" value="" type="string" /></NODE><NODE name="1" ' % name, 1))
# CDATA and an attribute value that looks like name="..."
w("cdata.ini", xml.replace('<ITEM name="in" ', '<ITEM x=\' name="%s"\' name="in" ' % name, 1).replace(
    "</PARAMETERS>", '<!-- <NODE name="FASTag"><NODE name="1">%s --></PARAMETERS>' % item, 1))
# a numeric entity in a removed value
import re
w("entity.ini", re.sub(r'(<ITEM name="ion_series" value=")[^"]*"', r'\1a&#120;"', xml, count=1))
open(d + "/null.json", "w").write('{"%s": null, "threads": 2}\n' % name)
open(d + "/esc.json", "w").write('{"ion_series": "a\\u0078"}\n')
# a section (an object): ParamJSONFile reads it as FASTag's subsection; FASTag has none, TOPPBase refuses it itself
open(d + "/sect.json", "w").write('{"OtherTool": {"%s": "x"}, "threads": 2}\n' % name)
PYEOF
for f in inst2.ini cdata.ini null.json; do
  "$BIN" -in "$IN" -out "$TMP/p-$f.tsv" -ini "$TMP/$f" -threads 2 > /dev/null 2> "$TMP/p-$f.err" </dev/null \
    || { cat "$TMP/p-$f.err" >&2; fail "$f: a setting TOPPBase does not read was refused"; }
done
"$BIN" -in "$IN" -out "$TMP/p-sect.tsv" -ini "$TMP/sect.json" > /dev/null 2> "$TMP/p-sect.err" </dev/null
grep -q " was removed in " "$TMP/p-sect.err" && { cat "$TMP/p-sect.err" >&2; fail "sect.json: a key of a JSON section was taken for a FASTag option"; }
for f in entity.ini esc.json; do
  "$BIN" -in "$IN" -out "$TMP/p-$f.tsv" -ini "$TMP/$f" > /dev/null 2> "$TMP/p-$f.err" </dev/null
  [ $? = 6 ] && grep -q -- "-ion_series ax (in $TMP/$f) was removed in" "$TMP/p-$f.err" \
    || { cat "$TMP/p-$f.err" >&2; fail "$f: the encoded removed value is not named"; }
done
"$BIN" -in "$IN" -out "$TMP/two.tsv" -ini "$TMP/old.ini" -ini "$TMP/cur.ini" -threads 2 > /dev/null 2> "$TMP/two.err" </dev/null \
  || { cat "$TMP/two.err" >&2; fail "two -ini: the first (not read) was checked"; }

# ---- 4. the build's own INI and CTD load
"$BIN" -in "$IN" -out "$TMP/c1.tsv" -ini "$TMP/cur.ini" > /dev/null 2> "$TMP/cur.err" </dev/null \
  || { cat "$TMP/cur.err" >&2; fail "the build's own -write_ini does not load"; }

# ---- 5. ini_at_default "ignore" (1.21.3, owner 2026-12-07): -alkylation_alias_budget at its 1.21 default 0.0
G121="$SRC/gui/src/fixtures/ini/fastag-1.21.2-write_ini.ini"
grep -q '<ITEM name="alkylation_alias_budget" value="0.0" ' "$G121" || fail "the 1.21.2 golden INI has no alkylation_alias_budget 0.0"
WARN="Warning: -alkylation_alias_budget is removed in 1.21.3: the alias budget is now the default; use -alkylation_alias_needs_database to turn it off"
mkdir -p "$TMP/t5" "$TMP/tmpdir"
cp "$G121" "$TMP/t5/old121.ini"
# the temporary directory: TMPDIR on POSIX, TMP / TEMP on Windows
TMPDIR="$TMP/tmpdir" TMP="$TMP/tmpdir" TEMP="$TMP/tmpdir" "$BIN" -in "$IN" -out "$TMP/t5/a.tsv" -ini "$TMP/t5/old121.ini" -threads 2 > /dev/null 2> "$TMP/t5/a.err" </dev/null \
  || { cat "$TMP/t5/a.err" >&2; fail "a 1.21.2 INI (alkylation_alias_budget 0.0) does not load"; }
[ "$(tr -d '\r' < "$TMP/t5/a.err" | grep -c '^Warning: -alkylation_alias_budget is removed in 1.21.3')" = 1 ] \
  || { cat "$TMP/t5/a.err" >&2; fail "1.21.2 INI: not one warning line"; }
tr -d '\r' < "$TMP/t5/a.err" | grep -qF -- "$WARN (ignored in $TMP/t5/old121.ini, which holds its old default 0.0)" \
  || { cat "$TMP/t5/a.err" >&2; fail "1.21.2 INI: the warning text"; }
grep -q " was removed in " "$TMP/t5/a.err" && fail "1.21.2 INI: a pointing error"
cmp -s "$G121" "$TMP/t5/old121.ini" || fail "1.21.2 INI: the file was changed"
[ -z "$(ls -A "$TMP/tmpdir")" ] || fail "1.21.2 INI: a temporary copy was left: $(ls -A "$TMP/tmpdir")"
"$BIN" -in "$IN" -out "$TMP/t5/b.tsv" -threads 2 > /dev/null 2>&1 </dev/null || fail "plain run"
cmp -s "$TMP/t5/a.tsv" "$TMP/t5/b.tsv" || fail "1.21.2 INI: other tags than the defaults"
# "0" is the same number: ignored too
sed 's/name="alkylation_alias_budget" value="0.0"/name="alkylation_alias_budget" value="0"/' "$G121" > "$TMP/t5/zero.ini"
"$BIN" -in "$IN" -out "$TMP/t5/z.tsv" -ini "$TMP/t5/zero.ini" -threads 2 > /dev/null 2> "$TMP/t5/z.err" </dev/null \
  || { cat "$TMP/t5/z.err" >&2; fail "alkylation_alias_budget 0 in an INI was refused"; }
# another value in the INI: exit 6, the pointing error, no output
sed 's/name="alkylation_alias_budget" value="0.0"/name="alkylation_alias_budget" value="0.5"/' "$G121" > "$TMP/t5/half.ini"
"$BIN" -in "$IN" -out "$TMP/t5/h.tsv" -ini "$TMP/t5/half.ini" > /dev/null 2> "$TMP/t5/h.err" </dev/null
[ $? = 6 ] || { cat "$TMP/t5/h.err" >&2; fail "alkylation_alias_budget 0.5 in an INI: not exit 6"; }
tr -d '\r' < "$TMP/t5/h.err" > "$TMP/side.a"
grep -qxF -- "Error: -alkylation_alias_budget (in $TMP/t5/half.ini) was removed in 1.21.3 (the alias budget is now the default); use -alkylation_alias_needs_database to turn it off." "$TMP/side.a" \
  || { cat "$TMP/t5/h.err" >&2; fail "alkylation_alias_budget 0.5 in an INI: the pointing error"; }
grep -q "^Warning:" "$TMP/t5/h.err" && fail "alkylation_alias_budget 0.5 in an INI: a warning"
[ -e "$TMP/t5/h.tsv" ] && fail "alkylation_alias_budget 0.5 in an INI: an output was written"
# the 0.0 item beside another removed name: exit 6 for that one only
sed 's#<ITEM name="in" #<ITEM name="label_discovery_out" value="" type="string" description="" required="false" advanced="true" />\n<ITEM name="in" #' "$G121" > "$TMP/t5/mixed.ini"
"$BIN" -in "$IN" -out "$TMP/t5/m.tsv" -ini "$TMP/t5/mixed.ini" > /dev/null 2> "$TMP/t5/m.err" </dev/null
[ $? = 6 ] && [ "$(grep -c ' was removed in ' "$TMP/t5/m.err")" = 1 ] && grep -q -- "-label_discovery_out (in" "$TMP/t5/m.err" \
  || { cat "$TMP/t5/m.err" >&2; fail "0.0 item beside another removed name"; }
# the command line, whatever the value: exit 6
for v in 0 0.0 0.5; do
  "$BIN" -in "$IN" -out "$TMP/t5/c$v.tsv" -alkylation_alias_budget $v > /dev/null 2> "$TMP/t5/c.err" </dev/null
  [ $? = 6 ] || { cat "$TMP/t5/c.err" >&2; fail "-alkylation_alias_budget $v on the command line: not exit 6"; }
  tr -d '\r' < "$TMP/t5/c.err" > "$TMP/side.a"
  grep -qxF -- "Error: -alkylation_alias_budget was removed in 1.21.3 (the alias budget is now the default); use -alkylation_alias_needs_database to turn it off." "$TMP/side.a" \
    || { cat "$TMP/t5/c.err" >&2; fail "-alkylation_alias_budget $v: the pointing error"; }
done
# a JSON -ini: not tolerated (no copy of a JSON file is written)
printf '{\n  "alkylation_alias_budget": 0.0\n}\n' > "$TMP/t5/old.json"
"$BIN" -in "$IN" -out "$TMP/t5/j.tsv" -ini "$TMP/t5/old.json" > /dev/null 2> "$TMP/t5/j.err" </dev/null
[ $? = 6 ] || { cat "$TMP/t5/j.err" >&2; fail "alkylation_alias_budget 0.0 in a JSON -ini: not exit 6"; }
# ---- 6. ini_at_default "ignore" without a replacement (1.22.0, owner 2026-12-08): -gap_groups at its 1.21 default false
grep -q '<ITEM name="gap_groups" value="false" ' "$G121" || fail "the 1.21.2 golden INI has no gap_groups false"
GWARN="Warning: -gap_groups is removed in 1.22.0: never validated, and no effect at the default settings; no replacement"
tr -d '\r' < "$TMP/t5/a.err" | grep -qxF -- "$GWARN (ignored in $TMP/t5/old121.ini, which holds its old default false)" \
  || { cat "$TMP/t5/a.err" >&2; fail "1.21.2 INI: the -gap_groups warning text"; }
# 1.29.0 (owner 2026-12-24): -extension_da_stop false and -delta_loc_model strict of the 1.21.2 INI are ignored too
for w in "-extension_da_stop is removed in 1.29.0: opt-in since 1.20, never tested on held-out data; no replacement (ignored in $TMP/t5/old121.ini, which holds its old default false)" \
         "-delta_loc_model is removed in 1.29.0: unique was strict without the loss-satellite rule; strict is fixed; no replacement (ignored in $TMP/t5/old121.ini, which holds its old default strict)"; do
  tr -d '\r' < "$TMP/t5/a.err" | grep -qxF -- "Warning: $w" || { cat "$TMP/t5/a.err" >&2; fail "1.21.2 INI: no warning $w"; }
done
[ "$(tr -d '\r' < "$TMP/t5/a.err" | grep -c '^Warning: ')" = 4 ] || { cat "$TMP/t5/a.err" >&2; fail "1.21.2 INI: not four warning lines"; }
# another value in an INI stops: -delta_loc_model unique, -extension_da_stop true
mkdir -p "$TMP/t7"
sed 's/name="delta_loc_model" value="strict"/name="delta_loc_model" value="unique"/' "$G121" > "$TMP/t7/u.ini"
sed 's/name="extension_da_stop" value="false"/name="extension_da_stop" value="true"/' "$G121" > "$TMP/t7/s.ini"
for f in u s; do
  cmp -s "$G121" "$TMP/t7/$f.ini" && fail "1.21.2 INI: $f.ini was not changed"
  "$BIN" -in "$IN" -out "$TMP/t7/$f.tsv" -ini "$TMP/t7/$f.ini" > /dev/null 2> "$TMP/t7/$f.err" </dev/null
  [ $? = 6 ] && [ "$(grep -c ' was removed in 1.29.0 ' "$TMP/t7/$f.err")" = 1 ] || { cat "$TMP/t7/$f.err" >&2; fail "$f.ini: not exit 6 with one pointing error"; }
  [ -e "$TMP/t7/$f.tsv" ] && fail "$f.ini: an output was written"
done
mkdir -p "$TMP/t6"
sed 's/name="gap_groups" value="false"/name="gap_groups" value="true"/' "$G121" > "$TMP/t6/on.ini"
"$BIN" -in "$IN" -out "$TMP/t6/o.tsv" -ini "$TMP/t6/on.ini" > /dev/null 2> "$TMP/t6/o.err" </dev/null
[ $? = 6 ] || { cat "$TMP/t6/o.err" >&2; fail "gap_groups true in an INI: not exit 6"; }
tr -d '\r' < "$TMP/t6/o.err" > "$TMP/side.a"
grep -qxF -- "Error: -gap_groups (in $TMP/t6/on.ini) was removed in 1.22.0 (never validated, and no effect at the default settings); no replacement." "$TMP/side.a" \
  || { cat "$TMP/t6/o.err" >&2; fail "gap_groups true in an INI: the pointing error"; }
[ "$(grep -c ' was removed in ' "$TMP/t6/o.err")" = 1 ] || { cat "$TMP/t6/o.err" >&2; fail "gap_groups true in an INI: not one message"; }
[ -e "$TMP/t6/o.tsv" ] && fail "gap_groups true in an INI: an output was written"
# a 1.20 INI's string value: not the 1.21 default, so it stops (as in 1.21, where -gap_groups off was a removed value)
sed 's/name="gap_groups" value="false" type="bool"/name="gap_groups" value="off" type="string"/' "$G121" > "$TMP/t6/off.ini"
"$BIN" -in "$IN" -out "$TMP/t6/f.tsv" -ini "$TMP/t6/off.ini" > /dev/null 2> "$TMP/t6/f.err" </dev/null
[ $? = 6 ] && [ "$(grep -c ' was removed in ' "$TMP/t6/f.err")" = 1 ] || { cat "$TMP/t6/f.err" >&2; fail "gap_groups off in an INI"; }
for a in "-gap_groups" "-gap_groups true" "-gap_groups false" "-gap_groups on" "-gap_groups off"; do
  # shellcheck disable=SC2086
  "$BIN" -in "$IN" -out "$TMP/t6/c.tsv" $a > /dev/null 2> "$TMP/t6/c.err" </dev/null
  [ $? = 6 ] || { cat "$TMP/t6/c.err" >&2; fail "$a on the command line: not exit 6"; }
  [ "$(tr -d '\r' < "$TMP/t6/c.err" | grep -cxF -- "Error: -gap_groups was removed in 1.22.0 (never validated, and no effect at the default settings); no replacement.")" = 1 ] \
    && [ "$(grep -c ' was removed in ' "$TMP/t6/c.err")" = 1 ] || { cat "$TMP/t6/c.err" >&2; fail "$a: not the one pointing error"; }
done
printf '{\n  "gap_groups": false\n}\n' > "$TMP/t6/old.json"
"$BIN" -in "$IN" -out "$TMP/t6/j.tsv" -ini "$TMP/t6/old.json" > /dev/null 2> "$TMP/t6/j.err" </dev/null
[ $? = 6 ] || { cat "$TMP/t6/j.err" >&2; fail "gap_groups false in a JSON -ini: not exit 6"; }
# the pointing error, not TOPPBase's own refusal (also exit 6)
tr -d '\r' < "$TMP/t6/j.err" > "$TMP/side.a"
grep -qxF -- "Error: -gap_groups (in $TMP/t6/old.json) was removed in 1.22.0 (never validated, and no effect at the default settings); no replacement." "$TMP/side.a" \
  || { cat "$TMP/t6/j.err" >&2; fail "gap_groups false in a JSON -ini: the pointing error"; }
grep -q "Unknown (or deprecated)" "$TMP/t6/j.err" && fail "gap_groups false in a JSON -ini: TOPPBase parsed it"
echo "removed_options_cli_test: passed ($n rows: command line, INI, JSON, another tool's section, the build's INI; the ignored 1.21 defaults in an INI)"
