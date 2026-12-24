#!/usr/bin/env bash
# Golden INIs (1.21 CI gate): the -write_ini of every minor release from 1.11 to 1.21 and the 1.20.0 CTD
# (gui/src/fixtures/ini/) given as -ini either load (1.21.2: with a warning for each ignored item), or stop with
# exit 6 and only the pointing errors of
# data/cli/removed-options.tsv: every name the file holds that this build does not know is in the table, so no
# old INI meets TOPPBase's bare "Unknown (or deprecated) Parameter". Mapped the way the app maps saved settings
# (test/ini_apply_removed.py: the table's app rules), each one loads (exit 0).
# Also the descriptors of this build: -ini with its own -write_ini and with its own -write_ctd (how Galaxy runs
# a tool) gives the tags of the same run without -ini.
#
#   golden_ini_cli_test.sh <FASTag> <source dir>
set -u
BIN="$1"; SRC="$2"
TSV="$SRC/data/cli/removed-options.tsv"
IN="$SRC/test/fixtures/Ecoli_MS2_small.mzML"
GOLD="$SRC/gui/src/fixtures/ini"
"$BIN" --help >/dev/null 2>&1 || { echo "SKIP: binary cannot initialize" >&2; exit 77; }
PY=""
for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY="$c"; break; }; done
[ -n "$PY" ] || { echo "SKIP: no python3" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-golden-ini.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
n=0 refused=0
for f in "$GOLD"/fastag-*-write_ini.ini "$GOLD"/fastag-*.ctd; do
  [ -f "$f" ] || continue
  b=$(basename "$f"); n=$((n + 1))
  "$BIN" -in "$IN" -out "$TMP/$b.tsv" -ini "$f" -threads 2 > "$TMP/$b.out" 2> "$TMP/$b.err" </dev/null
  rc=$?
  if [ $rc = 6 ]; then
    refused=$((refused + 1))
    # every line is a pointing error or the count line; TOPPBase never parsed the file
    bad=$(grep -v -e ' was removed in [0-9.]* (.*); use .*\.$' -e ' was removed in [0-9.]* (.*); no replacement\.$' \
                  -e '^Error: [0-9]* options\{0,1\} w[a-z]* removed; see the CHANGELOG' "$TMP/$b.err")
    [ -z "$bad" ] || { cat "$TMP/$b.err" >&2; fail "$b: exit 6 with an error that is not a pointing one: $bad"; }
    grep -q "(in $f) was removed in" "$TMP/$b.err" || fail "$b: the messages do not name the file"
    [ -e "$TMP/$b.tsv" ] && fail "$b: refused, but an output was written"
  elif [ $rc != 0 ]; then
    cat "$TMP/$b.err" >&2; fail "$b: exit $rc (neither loads nor stops with the pointing errors)"
  fi
  "$PY" "$SRC/test/ini_apply_removed.py" "$TSV" "$f" "$TMP/mapped-$b" || fail "$b: mapping"
  "$BIN" -in "$IN" -out "$TMP/m-$b.tsv" -ini "$TMP/mapped-$b" -threads 2 > /dev/null 2> "$TMP/m-$b.err" </dev/null \
    || { cat "$TMP/m-$b.err" >&2; fail "$b mapped by the table's app rules does not load"; }
done
[ $n -ge 13 ] || fail "only $n golden files in $GOLD"
# 1.21.3 (owner 2026-12-07) and 1.22.0 (owner 2026-12-08): the 1.21.2 INI holds -alkylation_alias_budget at its
# 1.21 default 0.0 and -gap_groups at its 1.21 default false, which an INI may hold (removed-options.tsv ini_at_default
# ignore): it loads as it is, with one warning line each.
b=fastag-1.21.2-write_ini.ini
[ -f "$GOLD/$b" ] || fail "no $b"
"$BIN" -in "$IN" -out "$TMP/w121.tsv" -ini "$GOLD/$b" -threads 2 > /dev/null 2> "$TMP/w121.err" </dev/null \
  || { cat "$TMP/w121.err" >&2; fail "$b does not load as it is"; }
[ "$(tr -d '\r' < "$TMP/w121.err" | grep -c '^Warning: -alkylation_alias_budget is removed in 1.21.3: the alias budget is now the default; use -alkylation_alias_needs_database to turn it off')" = 1 ] \
  || { cat "$TMP/w121.err" >&2; fail "$b: not the one -alkylation_alias_budget warning line"; }
[ "$(tr -d '\r' < "$TMP/w121.err" | grep -c '^Warning: -gap_groups is removed in 1.22.0: never validated, and no effect at the default settings; no replacement')" = 1 ] \
  || { cat "$TMP/w121.err" >&2; fail "$b: not the one -gap_groups warning line"; }
# 1.29.0 (owner 2026-12-24): -extension_da_stop false and -delta_loc_model strict, its 1.21 defaults, too.
[ "$(tr -d '\r' < "$TMP/w121.err" | grep -c '^Warning: -extension_da_stop is removed in 1.29.0: opt-in since 1.20, never tested on held-out data; no replacement')" = 1 ] \
  || { cat "$TMP/w121.err" >&2; fail "$b: not the one -extension_da_stop warning line"; }
[ "$(tr -d '\r' < "$TMP/w121.err" | grep -c '^Warning: -delta_loc_model is removed in 1.29.0: unique was strict without the loss-satellite rule; strict is fixed; no replacement')" = 1 ] \
  || { cat "$TMP/w121.err" >&2; fail "$b: not the one -delta_loc_model warning line"; }
[ "$(tr -d '\r' < "$TMP/w121.err" | grep -c '^Warning: ')" = 4 ] || { cat "$TMP/w121.err" >&2; fail "$b: not four warning lines"; }
# This build's descriptors round-trip.
"$BIN" -in "$IN" -out "$TMP/plain.tsv" -threads 2 > /dev/null 2>&1 </dev/null || fail "plain run"
"$BIN" -write_ini "$TMP/self.ini" > /dev/null 2>&1 || fail "-write_ini"
"$BIN" -in "$IN" -out "$TMP/ini.tsv" -ini "$TMP/self.ini" -threads 2 > /dev/null 2> "$TMP/self.err" </dev/null \
  || { cat "$TMP/self.err" >&2; fail "-ini <own -write_ini>"; }
cmp -s "$TMP/plain.tsv" "$TMP/ini.tsv" || fail "-ini <own -write_ini>: other tags than without it"
mkdir -p "$TMP/ctd"
"$BIN" -write_ctd "$TMP/ctd" > /dev/null 2>&1 && [ -s "$TMP/ctd/FASTag.ctd" ] || fail "-write_ctd"
"$BIN" -in "$IN" -out "$TMP/ctd.tsv" -ini "$TMP/ctd/FASTag.ctd" -threads 2 > /dev/null 2> "$TMP/ctd.err" </dev/null \
  || { cat "$TMP/ctd.err" >&2; fail "-ini <own CTD>"; }
cmp -s "$TMP/plain.tsv" "$TMP/ctd.tsv" || fail "-ini <own CTD>: other tags than without it"
echo "golden_ini_cli_test: passed ($n golden files, $refused stopped with pointing errors only, all load once mapped; own INI and CTD round-trip)"
