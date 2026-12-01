#!/usr/bin/env bash
# 1.15.5 (PREREG-lowres-defaults): -tolerance_by_analyzer (change B) and the complement window under a Da
# fragment tolerance (change A), on the E. coli fixture (139 MS2; its only instrument configuration names an
# Orbitrap analyzer, but its spectrum-level userParam filter strings say ITMS, and the filter string decides;
# the fast reader reads them since 1.15.7) and copies of it: the filter strings rewritten to FTMS (Orbitrap
# only), the configuration's analyzer rewritten to "ion trap" (ion trap only), and, without filter strings, a
# second ion-trap configuration referenced by every second scan (mixed: the configurations decide).
#   - Orbitrap only: on and off give byte-identical tags (the guard of the held-out test, H3).
#   - ion trap only: on gives the tags of a manual 0.5 Da + complement auto run (same probe, same window).
#   - mixed: both classes counted; the Orbitrap spectra keep the tags they get with the option off; -gaps_da
#     changes only the ion-trap spectra (off = -gaps 0 there, on = gapped rows), never the Orbitrap ones.
#   - #182: -dump_spectrum gives every MS2 of the mixed copy and of its flip (run default ion trap, every second
#     scan Orbitrap by its reference) the tolerance the run tags it at.
#   - change A: 0.5 Da without complement options measures the window (log), 0.5 Da with
#     -complement_tolerance_unit Da does not.
set -uo pipefail
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
BIN="$1"; IN="$2"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { local name=$1 in=$2; shift 2; "$BIN" -in "$in" -out "$TMP/$name.tsv" -threads 2 "$@" > "$TMP/$name.out" 2> "$TMP/$name.err" \
          || { cat "$TMP/$name.err" >&2; fail "FASTag $name exited non-zero"; }; }
sed 's/name="filter string" type="xsd:string" value="ITMS /name="filter string" type="xsd:string" value="FTMS /' "$IN" > "$TMP/ftms.mzML"
grep -q 'value="ITMS ' "$TMP/ftms.mzML" && fail "Orbitrap copy keeps ITMS filter strings"
grep -v '<userParam name="filter string"' "$IN" > "$TMP/nofilter.mzML"
sed 's/accession="MS:1000484" name="orbitrap"/accession="MS:1000264" name="ion trap"/' "$IN" > "$TMP/itms.mzML"
grep -q 'name="ion trap"' "$TMP/itms.mzML" || fail "ion-trap copy"
# mixed: a copy of ic_0 as ic_1 with an ion-trap analyzer; every second <scan > refers to it
awk 'BEGIN { inic = 0 }
     /<instrumentConfigurationList count="1">/ { sub(/count="1"/, "count=\"2\"") }
     /<instrumentConfiguration id="ic_0">/ { inic = 1; buf = "" }
     inic { buf = buf $0 "\n" }
     /<\/instrumentConfiguration>/ && inic { inic = 0; printf "%s", buf; b2 = buf; sub(/id="ic_0"/, "id=\"ic_1\"", b2);
                                             sub(/accession="MS:1000484" name="orbitrap"/, "accession=\"MS:1000264\" name=\"ion trap\"", b2);
                                             printf "%s", b2; next }
     inic { next }
     /<scan >/ { n++; if (n % 2 == 1) sub(/<scan >/, "<scan instrumentConfigurationRef=\"ic_1\">") }
     { print }' "$TMP/nofilter.mzML" > "$TMP/mixed.mzML"
[ "$(grep -c 'instrumentConfigurationRef="ic_1"' "$TMP/mixed.mzML")" -ge 69 ] || fail "mixed copy"

# Orbitrap only: identical with the option on and off.
run ftms_on "$TMP/ftms.mzML"
run ftms_off "$TMP/ftms.mzML" -tolerance_by_analyzer off
cmp -s "$TMP/ftms_on.tsv" "$TMP/ftms_off.tsv" || fail "Orbitrap-only run: tags differ between on and off"
grep -q 'The probe draw found 0 ion-trap MS2' "$TMP/ftms_on.err" || fail "Orbitrap-only run: no probe line"

# The fixture itself: its ITMS filter strings make every MS2 ion trap, the Orbitrap configuration aside.
run fx_on "$IN"
grep -q 'Tolerance by analyzer: 139 ion-trap MS2 tagged at 0.5 Da, 0 other MS2' "$TMP/fx_on.err" \
  || { grep 'Tolerance by analyzer' "$TMP/fx_on.err" >&2; fail "fixture: its ITMS filter strings are not read"; }

# Ion trap only: on == manual 0.5 Da + complement auto.
run it_on "$TMP/itms.mzML"
run it_manual "$TMP/itms.mzML" -fragment_tolerance 0.5 -fragment_tolerance_unit Da -complement_tolerance_unit auto -tolerance_by_analyzer off
cmp -s "$TMP/it_on.tsv" "$TMP/it_manual.tsv" || fail "ion-trap run: on differs from the manual 0.5 Da + auto run"
grep -q 'Tolerance by analyzer: 139 ion-trap MS2 tagged at 0.5 Da, 0 other MS2' "$TMP/it_on.err" || fail "ion-trap counts"
run it_off "$TMP/itms.mzML" -tolerance_by_analyzer off
[ "$(wc -l < "$TMP/it_on.tsv")" -gt "$(wc -l < "$TMP/it_off.tsv")" ] || fail "ion-trap run: on does not tag more than off at 20 ppm"

# Mixed: both classes counted; FTMS spectra keep their tags.
run mx_on "$TMP/mixed.mzML"
run mx_off "$TMP/mixed.mzML" -tolerance_by_analyzer off
grep -qE 'Tolerance by analyzer: [1-9][0-9]* ion-trap MS2 tagged at 0.5 Da, [1-9][0-9]* other MS2' "$TMP/mx_on.err" || fail "mixed counts"
# Orbitrap spectra of the mixed copy: those whose <scan > kept no reference (the run default ic_0)
ftms_ids=$(awk 'match($0, /<spectrum [^>]*id="[^"]*"/) { t = substr($0, RSTART, RLENGTH); sub(/.*id="/, "", t); sub(/"$/, "", t); id = t }
                /<scan >/ { print id }' "$TMP/mixed.mzML" | sort -u)
n_ft=$(printf '%s\n' "$ftms_ids" | grep -c .)
[ "$n_ft" -ge 60 ] || fail "too few Orbitrap spectra in the mixed copy ($n_ft)"
[ -n "$ftms_ids" ] || fail "no FTMS ids in the mixed copy"
sel() { awk -F'\t' 'NR == FNR { k[$0] = 1; next } FNR == 1 || ($1 in k)' <(printf '%s\n' "$ftms_ids") "$1"; }
cmp -s <(sel "$TMP/mx_on.tsv") <(sel "$TMP/mx_off.tsv") || fail "mixed run: FTMS spectra changed their tags"
# -gaps_da (1.16.6) within the mixed run: the Orbitrap spectra keep their tags whatever it says (gapped rows
# included); the ion-trap spectra get those of -gaps 0 under the default (off) and gapped rows under on.
selnot() { awk -F'\t' 'NR == FNR { k[$0] = 1; next } FNR == 1 || !($1 in k)' <(printf '%s\n' "$ftms_ids") "$1"; }
run mx_gon "$TMP/mixed.mzML" -gaps_da on
run mx_g0 "$TMP/mixed.mzML" -gaps 0 -gaps_da on
cmp -s <(sel "$TMP/mx_on.tsv") <(sel "$TMP/mx_gon.tsv") || fail "mixed run: -gaps_da on changed the FTMS spectra's tags"
sel "$TMP/mx_on.tsv" | awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit !g }' || fail "mixed run: no gapped FTMS row (ppm keeps -gaps)"
cmp -s <(selnot "$TMP/mx_on.tsv") <(selnot "$TMP/mx_g0.tsv") || fail "mixed run: ion-trap spectra under -gaps_da off differ from -gaps 0"
selnot "$TMP/mx_on.tsv" | awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit g }' || fail "mixed run: a gapped ion-trap row under -gaps_da off"
selnot "$TMP/mx_gon.tsv" | awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit !g }' || fail "mixed run: no gapped ion-trap row under -gaps_da on"

# #182: -dump_spectrum (the Spectrum view) classes each MS2 as the run tags it (RunQC::isIonTrap on the map
# Probe::analyzerMap builds, the scan's instrumentConfigurationRef read). The mixed copy marks its ion-trap scans
# only through that reference; its flip makes ion trap the run default and refers every second scan to the
# Orbitrap configuration. Every MS2 of both is dumped: ion trap at 0.5 Da, Orbitrap at 20 ppm.
sed -e 's/defaultInstrumentConfigurationRef="ic_0"/defaultInstrumentConfigurationRef="ic_1"/' \
    -e 's/<scan instrumentConfigurationRef="ic_1">/<scan instrumentConfigurationRef="ic_0">/' "$TMP/mixed.mzML" > "$TMP/flip.mzML"
grep -q 'defaultInstrumentConfigurationRef="ic_1"' "$TMP/flip.mzML" || fail "flipped copy"
all_ids=$(awk 'match($0, /<spectrum [^>]*id="[^"]*"/) { t = substr($0, RSTART, RLENGTH); sub(/.*id="/, "", t); sub(/"$/, "", t); print t }' \
            "$TMP/mixed.mzML" | sort -u)
n_all=$(printf '%s\n' "$all_ids" | grep -c .)
[ "$n_all" -eq 139 ] || fail "expected 139 spectra in the mixed copy, got $n_all"
run fl_on "$TMP/flip.mzML"
grep -q "Tolerance by analyzer: $n_ft ion-trap MS2 tagged at 0.5 Da, $((139 - n_ft)) other MS2" "$TMP/fl_on.err" \
  || { grep 'Tolerance by analyzer' "$TMP/fl_on.err" >&2; fail "flipped run: the run default does not class the unreferenced scans as ion trap"; }
grep -q "Tolerance by analyzer: $((139 - n_ft)) ion-trap MS2 tagged at 0.5 Da, $n_ft other MS2" "$TMP/mx_on.err" \
  || { grep 'Tolerance by analyzer' "$TMP/mx_on.err" >&2; fail "mixed run: unexpected class counts"; }
dump_unit() { "$BIN" -in "$1" -dump_spectrum "$2" 2> "$TMP/dump.err" | grep -o '"tolerance":[^,]*,"tolerance_unit":"[^"]*"' \
                || { cat "$TMP/dump.err" >&2; fail "-dump_spectrum '$2' of $1"; }; }
while IFS= read -r id; do
  # A here-string, not printf | grep -q: under pipefail grep -q's early exit
  # made printf die of SIGPIPE, which read as "no match" (flaky on macOS).
  if grep -qxF -- "$id" <<< "$ftms_ids"; then plain=1; else plain=0; fi
  got_mx=$(dump_unit "$TMP/mixed.mzML" "$id"); got_fl=$(dump_unit "$TMP/flip.mzML" "$id")
  if [ $plain = 1 ]; then want_mx='"tolerance":20,"tolerance_unit":"ppm"'; want_fl='"tolerance":0.5,"tolerance_unit":"Da"'
  else want_mx='"tolerance":0.5,"tolerance_unit":"Da"'; want_fl='"tolerance":20,"tolerance_unit":"ppm"'; fi
  [ "$got_mx" = "$want_mx" ] || fail "mixed copy: -dump_spectrum '$id' gives $got_mx, the run tags it at $want_mx"
  [ "$got_fl" = "$want_fl" ] || fail "flipped copy: -dump_spectrum '$id' gives $got_fl, the run tags it at $want_fl"
done <<< "$all_ids"
# Off: every MS2 at the run's tolerance.
[ "$("$BIN" -in "$TMP/mixed.mzML" -dump_spectrum "${all_ids%%$'\n'*}" -tolerance_by_analyzer off \
     | grep -o '"tolerance_unit":"[^"]*"')" = '"tolerance_unit":"ppm"' ] || fail "-dump_spectrum with the option off"

# Change A.
run a_auto "$TMP/itms.mzML" -fragment_tolerance 0.5 -fragment_tolerance_unit Da -tolerance_by_analyzer off
grep -q '^Complement tolerance (auto)' "$TMP/a_auto.err" || fail "A: no complement probe under Da"
run a_da "$TMP/itms.mzML" -fragment_tolerance 0.5 -fragment_tolerance_unit Da -complement_tolerance_unit Da -tolerance_by_analyzer off
grep -q '^Complement tolerance (auto)' "$TMP/a_da.err" && fail "A: complement probe although -complement_tolerance_unit Da was given"
echo "tolerance_by_analyzer_cli_test: all checks passed"
