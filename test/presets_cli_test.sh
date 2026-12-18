#!/usr/bin/env bash
# -preset (1.21, C8; owner decision Q20) against the real binary, for EVERY preset of data/cli/presets.tsv:
#   a. the -preset names of the build (its INI restrictions) are the table's;
#   b. a preset sets only numeric and enumerated options (int, double, or a string or string list with valid
#      values), never a flag and never an input or output path (each option's type in the build's -write_ini);
#   c. -preset <name> equals the same run with the preset's options given one by one: the tags and every output
#      byte for byte (the shortlist header aside from its "# preset" line), and stdout aside from the "Preset" log
#      line (and the recon length's "(preset <name>)" note, "(set)" when given); the log line lists each option of
#      the preset with its value, in the table's order;
#   d. an option given on the command line wins: -preset <name> -<option> <other value> equals the explicit run
#      with that value, and the log line leaves the option out (each row of the table);
#   e. -params_out of a preset run holds the preset's values and no preset: -ini <it> repeats the run (every output
#      equals the explicit run's, byte for byte);
#   f. an unknown preset name stops with exit 6;
#   g. the 1.20 switches -glyco, -species, -census, -shortlist_defaults and a bare -shortlist_gapped stop with
#      exit 6 (removed_options_cli_test checks every row of data/cli/removed-options.tsv and its message).
# The runs ask for every report the presets shape: tags, recon, delta, shortlist, reduced FASTA, Sage
# configuration, census and glyco (a background protein keeps the reduced FASTA from being empty at any preset).
#   presets_cli_test.sh <FASTag> <source dir>
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C
BIN="$1"
SRC="$2"
FIX="$SRC/test/fixtures"
TSV="$SRC/data/cli/presets.tsv"
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
PY="${FASTAG_PYTHON:-python3}"
"$PY" -c 'import sys; sys.exit(sys.version_info < (3, 6))' 2>/dev/null || { echo "SKIP: no python3" >&2; exit 77; }
export FASTAG_DIGEST_DIR="${FASTAG_DIGEST_DIR:-$SRC/data/digest}"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-presets-cli.XXXXXX") || exit 1
command -v cygpath >/dev/null 2>&1 && TMP=$(cygpath -m "$TMP")
trap 'rm -rf "$TMP"' EXIT
nfail=0
fail() { echo "FAIL: $*" >&2; nfail=$((nfail + 1)); }
die() { echo "FAIL: $*" >&2; exit 1; }

# The table: "preset option value" (value: a space-separated list), in file order.
# (CRs dropped: a Windows checkout and Python's stdout there end lines with CRLF.)
tr -d '\r' < "$TSV" | awk -F'\t' '/^#/ || NF == 0 { next } !h { h = 1; next } { print $1 "\t" $2 "\t" $3 }' > "$TMP/rows.tsv"
[ -s "$TMP/rows.tsv" ] || die "no rows in $TSV"
NAMES=$(cut -f1 "$TMP/rows.tsv" | awk '!s[$0]++')

# ---- a/b: names and option types from the build's INI
"$BIN" -write_ini "$TMP/all.ini" > /dev/null 2>&1 || die "-write_ini failed"
"$PY" - "$TMP/all.ini" "$TMP/rows.tsv" > "$TMP/types.txt" <<'PYEOF' || fail "a/b: the presets' options"
import re, sys
xml = open(sys.argv[1], encoding="iso-8859-1").read()
rows = [l.rstrip("\n").split("\t") for l in open(sys.argv[2])]
items = {}
for m in re.finditer(r'<ITEM(LIST)? name="([^"]+)"([^>]*)>', xml):
    attrs = dict(re.findall(r'(\w+)="([^"]*)"', m.group(3)))
    items[m.group(2)] = (bool(m.group(1)), attrs.get("type", ""), attrs.get("restrictions", ""), attrs.get("value", ""))
bad = 0
_lt, _t, pr, _v = items.get("preset", (False, "", "", ""))
names = list(dict.fromkeys(r[0] for r in rows))
if sorted(x for x in pr.split(",") if x) != sorted(names):
    print("FAIL: -preset valid values %r are not the table's names %r" % (pr, names), file=sys.stderr); bad = 1
for p, opt, val in rows:
    if opt not in items:
        print("FAIL: %s sets -%s, which the build does not have" % (p, opt), file=sys.stderr); bad = 1; continue
    is_list, t, r, _ = items[opt]
    if t == "bool" or r in ("true,false", "false,true"):
        why = "a flag"
    elif t in ("input-file", "output-file", "input-prefix", "output-prefix") or "file" in t:
        why = "a path (%s)" % t
    elif t in ("int", "double"):
        why = ""
    elif t == "string" and r:
        why = "" if all(v in r.split(",") for v in val.split()) else "a value outside %s" % r
    else:
        why = "a free string (%s without valid values)" % t
    if why:
        print("FAIL: preset %s sets -%s %s: %s" % (p, opt, val, why), file=sys.stderr); bad = 1
    # an alternative value for d: another valid one (not recipe, which follows the preset)
    if t in ("int", "double"):
        alt = "3" if val != "3" else "2"
    else:
        alt = next((v for v in r.split(",") if v not in val.split() and v != "recipe"), "")
    print("%s\t%s\t%s" % (p, opt, alt))
sys.exit(bad)
PYEOF
tr -d '\r' < "$TMP/types.txt" > "$TMP/types.lf" && mv "$TMP/types.lf" "$TMP/types.txt"

# ---- the runs
IN="$FIX/Ecoli_MS2_small.mzML"
BASE=(-in "$IN" -recon_fasta "$FIX/Ecoli_shortlist.fasta" -shortlist_background "$FIX/Ecoli_MS2_small.fasta"
      -fragment_tolerance 0.5 -fragment_tolerance_unit Da -threads 2 -no_progress
      -out t.tsv -recon_out r.tsv -delta_out d.tsv -shortlist_out sl.tsv -fasta_out red.fasta
      -search_config_out sage.json -census_out auto -glyco_out auto -out_spectra s.mzML)
go() {  # dir args...: one run in dir (relative output names); exit code in dir/rc
  local d=$1; shift; mkdir -p "$d"
  ( cd "$d" && "$BIN" "$@" > stdout 2> stderr < /dev/null ); echo $? > "$d/rc"
}
outs() { ls "$1" | grep -vxE 'stdout|stderr|rc|p\.ini'; }
# canon_out FILE: stdout without the preset line, timings, the -params_out note and the recon length's source note
canon_out() {
  tr -d '\r' < "$1" | grep -v '^Preset ' | grep -vE 'took |Peak Memory|^-threads 0|^Wrote the parameters in force to ' \
    | sed -E -e 's/\([0-9.]+ s\)/(T s)/g' -e 's/ \(preset [a-z_]+\)/ (set)/'
}
mzml_masked() { tr -d '\r' < "$1" | sed -E 's/completionTime="[^"]*"//; s/(name="completion time" value=")[^"]*"/\1"/; s/<fileChecksum>[^<]*</<fileChecksum></'; }
# same A B LABEL [loose]: every output of A equals B's (loose: the shortlist without its "# preset" line), and stdout
same() {
  local a=$1 b=$2 l=$3 loose=${4-} f
  [ "$(cat "$a/rc")" = 0 ] || { cat "$a/stderr" >&2; fail "$l: $(basename "$a") exit $(cat "$a/rc")"; return; }
  [ "$(cat "$b/rc")" = 0 ] || { cat "$b/stderr" >&2; fail "$l: $(basename "$b") exit $(cat "$b/rc")"; return; }
  [ "$(outs "$a")" = "$(outs "$b")" ] || { fail "$l: other files ($(outs "$a" | tr '\n' ' ') vs $(outs "$b" | tr '\n' ' '))"; return; }
  # Filtered copies go to files in $TMP, never to <(...): on the Studio's test runner diff once read the
  # process substitution's /dev/fd/63 as "Bad file descriptor" (ci.yml 49845054687).
  for f in $(outs "$a"); do
    if [ "$f" = s.mzML ]; then
      # the -out_spectra provenance lists the preset's values as given (its 1.20 spelling), never -preset
      # (-params_out, which only the preset run gives, is listed apart and moves the index offsets)
      mzml_masked "$a/$f" | grep -v -e 'parameter: params_out' -e '<offset ' -e '<indexListOffset>' > "$TMP/same.a"
      mzml_masked "$b/$f" | grep -v -e 'parameter: params_out' -e '<offset ' -e '<indexListOffset>' > "$TMP/same.b"
      cmp -s "$TMP/same.a" "$TMP/same.b" || fail "$l: $f differs (provenance)"
    elif [ -n "$loose" ] && [ "$f" = sl.tsv ]; then
      grep -v '^# preset ' "$a/$f" > "$TMP/same.a"
      cmp -s "$TMP/same.a" "$b/$f" || fail "$l: $f differs (beyond its # preset line)"
    else
      cmp -s "$a/$f" "$b/$f" || fail "$l: $f differs"
    fi
  done
  canon_out "$a/stdout" > "$TMP/same.a"
  canon_out "$b/stdout" > "$TMP/same.b"
  diff "$TMP/same.a" "$TMP/same.b" > "$TMP/stdout.diff" \
    || { head -20 "$TMP/stdout.diff" >&2; fail "$l: stdout differs beyond the Preset line"; }
}
# explicit NAME [OPT VALUE]: the preset's options as arguments, OPT at VALUE instead of the table's
explicit() {
  local p o v
  while IFS="$(printf '\t')" read -r p o v; do
    [ "$p" = "$1" ] || continue
    if [ "$o" = "${2-}" ]; then printf '%s\n' "-$o" "$3"; else printf '%s\n' "-$o"; printf '%s\n' $v; fi
  done < "$TMP/rows.tsv"
}
into() { local __n=$1 __l; eval "$__n=()"; while IFS= read -r __l; do eval "$__n+=(\"\$__l\")"; done; }

for name in $NAMES; do
  explicit "$name" > "$TMP/args"
  into EXP < "$TMP/args"
  go "$TMP/$name/preset" "${BASE[@]}" -preset "$name" -params_out p.ini
  go "$TMP/$name/explicit" "${BASE[@]}" "${EXP[@]}"
  # c: the log line names every option of the preset, in the table's order
  want="Preset $name: $(awk -F'\t' -v p="$name" '$1 == p { printf "%s-%s %s", (n++ ? ", " : ""), $2, $3 }' "$TMP/rows.tsv"); "
  grep -qF -- "$want" "$TMP/$name/preset/stdout" || { grep '^Preset' "$TMP/$name/preset/stdout" >&2; fail "c: $name: the log line is not '$want...'"; }
  grep -q '^Preset ' "$TMP/$name/explicit/stdout" && fail "c: $name: a preset line without -preset"
  same "$TMP/$name/preset" "$TMP/$name/explicit" "c: -preset $name vs its options given" loose
  # e: -params_out holds the values and no preset, and repeats the run (equal to the explicit run, byte for byte)
  P="$TMP/$name/preset/p.ini"
  if [ -s "$P" ]; then
    grep '<ITEM name="preset"' "$P" | grep -q 'value=""' || fail "e: $name: -params_out names a preset"
    go "$TMP/$name/repeat" -ini "$P" -no_progress
    grep -q '^Preset ' "$TMP/$name/repeat/stdout" && fail "e: $name: the -ini repeat logged a preset"
    same "$TMP/$name/repeat" "$TMP/$name/explicit" "e: -ini <-params_out of -preset $name>"
  else
    fail "e: $name: no -params_out"
  fi
  # d: each option given on the command line wins
  while IFS="$(printf '\t')" read -r p opt alt; do
    [ "$p" = "$name" ] || continue
    [ -n "$alt" ] || { fail "d: $name: no other value for -$opt"; continue; }
    explicit "$name" "$opt" "$alt" > "$TMP/args"
    into EXP2 < "$TMP/args"
    go "$TMP/$name/win_$opt" "${BASE[@]}" -preset "$name" -"$opt" "$alt"
    go "$TMP/$name/exp_$opt" "${BASE[@]}" "${EXP2[@]}"
    grep '^Preset ' "$TMP/$name/win_$opt/stdout" | grep -q -- "-$opt " \
      && fail "d: $name: the log line lists -$opt although -$opt $alt was given"
    same "$TMP/$name/win_$opt" "$TMP/$name/exp_$opt" "d: -preset $name -$opt $alt" loose
  done < "$TMP/types.txt"
  echo "preset $name: equals its options given; -params_out repeats it; each given option wins"
done

# ---- f: an unknown name
go "$TMP/unknown" "${BASE[@]}" -preset no_such_preset
[ "$(cat "$TMP/unknown/rc")" = 6 ] || fail "f: -preset no_such_preset: exit $(cat "$TMP/unknown/rc"), not 6"
[ ! -e "$TMP/unknown/t.tsv" ] || fail "f: -preset no_such_preset wrote -out"

# ---- g: the 1.20 switches stop the run (the messages: removed_options_cli_test)
for old in "-glyco" "-species" "-census" "-shortlist_defaults plain" "-shortlist_gapped"; do
  # shellcheck disable=SC2086
  go "$TMP/old" -in "$IN" -out t.tsv -no_progress $old
  [ "$(cat "$TMP/old/rc")" = 6 ] || fail "g: $old: exit $(cat "$TMP/old/rc"), not 6"
done

[ "$nfail" = 0 ] || { echo "presets_cli_test: $nfail failures" >&2; exit 1; }
echo "presets_cli_test: all checks passed ($(echo $NAMES | wc -w | tr -d ' ') presets)"
