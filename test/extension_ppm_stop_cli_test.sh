#!/usr/bin/env bash
# The ppm extension stop (#151 follow-up): the stop of -extension_da_stop for MS2 tagged at a ppm tolerance, the
# default since 1.26.0 (opt-in -extension_ppm_stop in 1.25.0). -extension_ppm_greedy turns it off: the extension of
# 1.25.0 and earlier (score_identity_test and baseline_identity_test compare that with the pinned release through
# tools/baseline_compat.sh). -extension_ppm_stop has no effect (a warning) and is refused together with
# -extension_ppm_greedy (exit 6). Only -extension runs at a ppm tolerance change. An INI file of 1.25.0 (no
# extension_ppm_greedy item; extension_ppm_stop false, its old default, or true) runs with the stop. The fixture's
# MS2 are ion trap: by analyzer they are tagged at 0.5 Da (nothing changes), with -uniform_tolerance at 20 ppm (the
# stop acts).
#   extension_ppm_stop_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
abs() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
BIN=$(abs "$1"); IN=$(abs "$2")
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ext-ppm-stop.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census_out auto -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
WARN="-extension_ppm_stop has no effect since 1.26.0"
PPM="-uniform_tolerance"
# Without -extension the switches change nothing, by analyzer and at ppm.
run an_def
run an_greedy -extension_ppm_greedy
same an_def an_greedy "by analyzer, no extension: default vs -extension_ppm_greedy"
run ppm0_def $PPM
run ppm0_greedy $PPM -extension_ppm_greedy
same ppm0_def ppm0_greedy "ppm, no extension: default vs -extension_ppm_greedy"
grep -qF -- "$WARN" "$TMP/ppm0_def/log" && fail "a run without -extension_ppm_stop warns about it"
# MS2 tagged at a Da tolerance (ion trap by analyzer) are not affected, with or without -extension_da_stop.
run an6_def -extension 6
run an6_greedy -extension 6 -extension_ppm_greedy
same an6_def an6_greedy "Da (by analyzer) with -extension 6: default vs -extension_ppm_greedy"
run an6_da -extension 6 -extension_da_stop
run an6_da_greedy -extension 6 -extension_da_stop -extension_ppm_greedy
same an6_da an6_da_greedy "Da (by analyzer) with -extension 6 -extension_da_stop: without vs with -extension_ppm_greedy"
# At ppm with -extension 6 the stop acts by default: -extension_ppm_greedy changes the output and the tags are
# longer on average without the stop.
run ppm6_def $PPM -extension 6
run ppm6_greedy $PPM -extension 6 -extension_ppm_greedy
cmp -s "$TMP/ppm6_def/t.tsv" "$TMP/ppm6_greedy/t.tsv" && fail "-extension_ppm_greedy changed nothing at ppm with -extension 6"
mean() { awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next } { s += $c; n++ } END { printf "%.4f", n ? s / n : 0 }' "$1"; }
mstop=$(mean "$TMP/ppm6_def/t.tsv"); mgreedy=$(mean "$TMP/ppm6_greedy/t.tsv")
awk -v a="$mstop" -v b="$mgreedy" 'BEGIN { exit !(a < b) }' || fail "mean tag length with the ppm stop ($mstop) not below without ($mgreedy)"
# -extension_ppm_stop (1.25.0's opt-in) is the default run, with one warning line that says it has no effect.
run ppm6_stop $PPM -extension 6 -extension_ppm_stop
same ppm6_def ppm6_stop "ppm with -extension 6: default vs -extension_ppm_stop"
[ "$(grep -cF -- "$WARN" "$TMP/ppm6_stop/log")" = 1 ] || fail "-extension_ppm_stop: not one '$WARN' line"
grep -qF -- "$WARN" "$TMP/ppm6_def/log" && fail "the default run warns about -extension_ppm_stop"
# -extension_da_stop leaves ppm alone, with and without the stop.
run ppm6_da $PPM -extension 6 -extension_da_stop
same ppm6_def ppm6_da "ppm with -extension 6: without vs with -extension_da_stop"
run ppm6_greedy_da $PPM -extension 6 -extension_ppm_greedy -extension_da_stop
same ppm6_greedy ppm6_greedy_da "ppm with -extension 6 -extension_ppm_greedy: without vs with -extension_da_stop"
# -extension_ppm_greedy false (OpenMS #10116) is the default.
run ppm6_greedy_false $PPM -extension 6 -extension_ppm_greedy false
same ppm6_def ppm6_greedy_false "ppm with -extension 6: default vs -extension_ppm_greedy false"
# Both flags contradict each other: exit 6 before anything is written, naming both.
both() { # label args...
  local l=$1; shift
  rm -f "$TMP/both.tsv"
  "$BIN" -in "$IN" -out "$TMP/both.tsv" -threads 2 -no_progress "$@" > "$TMP/$l.log" 2>&1; local rc=$?
  [ $rc = 6 ] || { cat "$TMP/$l.log" >&2; fail "$l: exit $rc, not 6"; }
  grep -qF -- "-extension_ppm_stop and -extension_ppm_greedy contradict each other" "$TMP/$l.log" || fail "$l: no message naming both"
  [ -e "$TMP/both.tsv" ] && fail "$l: -out written"
  return 0
}
both both_cli $PPM -extension 6 -extension_ppm_stop -extension_ppm_greedy
# INI files. This build's -write_ini holds both items at false; a 1.25.0 INI has no extension_ppm_greedy item and
# holds extension_ppm_stop at false (its default then) or true (given).
"$BIN" -write_ini "$TMP/new.ini" > "$TMP/write_ini.log" 2>&1 || { cat "$TMP/write_ini.log" >&2; fail "-write_ini"; }
for n in extension_ppm_stop extension_ppm_greedy; do
  grep -qE "<ITEM name=\"$n\" value=\"false\" type=\"bool\"" "$TMP/new.ini" || fail "-write_ini: no $n item at false (a flag)"
done
grep -v 'name="extension_ppm_greedy"' "$TMP/new.ini" > "$TMP/old_false.ini"
grep -q 'name="extension_ppm_greedy"' "$TMP/old_false.ini" && fail "the 1.25.0-like INI still holds extension_ppm_greedy"
sed 's/\(<ITEM name="extension_ppm_stop" value="\)false"/\1true"/' "$TMP/old_false.ini" > "$TMP/old_true.ini"
grep -q '<ITEM name="extension_ppm_stop" value="true"' "$TMP/old_true.ini" || fail "could not set extension_ppm_stop in the INI"
sed 's/\(<ITEM name="extension_ppm_greedy" value="\)false"/\1true"/' "$TMP/new.ini" > "$TMP/greedy.ini"
grep -q '<ITEM name="extension_ppm_greedy" value="true"' "$TMP/greedy.ini" || fail "could not set extension_ppm_greedy in the INI"
run ini_old_false -ini "$TMP/old_false.ini" $PPM -extension 6
same ppm6_def ini_old_false "a 1.25.0 INI (extension_ppm_stop false): the stop, as the default"
grep -qF -- "$WARN" "$TMP/ini_old_false/log" && fail "a 1.25.0 INI at extension_ppm_stop false warns"
run ini_old_true -ini "$TMP/old_true.ini" $PPM -extension 6
same ppm6_def ini_old_true "a 1.25.0 INI (extension_ppm_stop true): the stop"
grep -qF -- "$WARN" "$TMP/ini_old_true/log" || fail "a 1.25.0 INI at extension_ppm_stop true: no warning"
run ini_greedy -ini "$TMP/greedy.ini" $PPM -extension 6
same ppm6_greedy ini_greedy "an INI with extension_ppm_greedy true: as -extension_ppm_greedy"
both both_ini -ini "$TMP/greedy.ini" $PPM -extension 6 -extension_ppm_stop
# The shortlist recipe (-preset db_reduction, -extension 6): by analyzer (ion trap, Da) the switch changes nothing;
# at ppm the stop acts by default; the shortlist header names neither option.
DB=$(dirname "$IN")/Ecoli_MS2_small.fasta
[ -s "$DB" ] || fail "no $DB beside the input"
sl() { local d=$TMP/$1; shift; mkdir -p "$d"
  ( cd "$d" && FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -recon_fasta "$DB" -out t.tsv -shortlist_out sl.tsv -preset db_reduction -threads 2 -no_progress "$@" \
      > log 2>&1 ) || { cat "$d/log" >&2; fail "shortlist run $*"; }; }
sl sl_def
sl sl_greedy -extension_ppm_greedy
cmp -s "$TMP/sl_def/t.tsv" "$TMP/sl_greedy/t.tsv" || fail "shortlist recipe by analyzer (ion trap): -extension_ppm_greedy changed the tags"
sl slp_def $PPM
sl slp_greedy $PPM -extension_ppm_greedy
cmp -s "$TMP/slp_def/t.tsv" "$TMP/slp_greedy/t.tsv" && fail "shortlist recipe at ppm: -extension_ppm_greedy changed nothing"
grep -qE -- "extension_ppm_(stop|greedy)" "$TMP/sl_def/sl.tsv" "$TMP/slp_def/sl.tsv" && fail "shortlist recipe: the default header names -extension_ppm_stop or -extension_ppm_greedy"
# A flag takes no value other than true or false.
for f in extension_ppm_stop extension_ppm_greedy; do
  "$BIN" -in "$IN" -out "$TMP/x.tsv" -$f maybe -no_progress > "$TMP/bad.log" 2>&1 && fail "-$f maybe accepted"
done
echo "extension_ppm_stop_cli_test: no change without -extension or at Da; at 20 ppm with -extension 6 mean tag length $mgreedy (-extension_ppm_greedy) -> $mstop (default)"
