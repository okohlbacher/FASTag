#!/usr/bin/env bash
# -digest_out, -label_out and -massgap_out against the real binary on the
# vendored fixture: the existing outputs are byte-identical with and without
# them, every report row has five fields, the counts agree with a recount of
# the tag TSV, a synthetic -digest_models table is used as given, the
# -massgap_out histogram is the -delta_out one, FASTAG_FULL_PRECISION only
# widens the masses, and the refusals hold.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
IN="$2"
DB="$3"
DATA="$4"   # data/digest
BUILDTAXDB="${5:-}"  # optional: buildtaxdb, for the species-independence check (1.12 D #3c)
TAXDIR="${6:-}"      # optional: data/taxonomy (nodes.dmp, names.dmp)
FIX="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)/fixtures"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
export FASTAG_DIGEST_DIR="$DATA"
unset FASTAG_FULL_PRECISION

TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-digest-test.XXXXXX") || exit 1
# Windows (MSYS): the native binary sees C:/..., not /tmp/... (MSYS converts a
# path in the environment on the way in): the messages that echo a folder are
# compared in that form.
command -v cygpath >/dev/null 2>&1 && TMP=$(cygpath -m "$TMP")
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
# same EXPECTED ACTUAL MESSAGE, line endings aside (Windows writes CRLF)
same() {
  tr -d '\r' < "$1" > "$1.lf" && tr -d '\r' < "$2" > "$2.lf" || fail "cannot read $1 or $2"
  cmp -s "$1.lf" "$2.lf" && return
  diff "$1.lf" "$2.lf" | head -8 | sed -n l >&2
  fail "$3"
}
run() { "$BIN" -threads 2 "$@" > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag $*"; }; }
# val FILE SECTION KEY
val() { tr -d '\r' < "$1" | awk -F'\t' -v s="$2" -v k="$3" '$1 == s && $2 == k { print $3; exit }'; }

# The fixture's MS2 is ion trap: at 20 ppm almost no tag passes E <= 1.
# 1.15.5: these checks pin the 1.15.4 tolerance defaults (PREREG-lowres-defaults changes A and B; tolerance_by_analyzer_cli_test tests them)
COMMON=(-in "$IN" -tag_length 4 -fragment_tolerance 0.5 -fragment_tolerance_unit Da -complement_window 0.02Da -uniform_tolerance)

# ---- existing outputs unchanged, report structure
run "${COMMON[@]}" -out "$TMP/base.tsv"

# Experimental SILAC (FASTAG_LABEL_FORMAT=5 with -label_out; development only). The tags and every 1.16 label row stay
# as they are; the MS1-pair rows follow label_call. The 2026-12-24 redesign: no tag-end (route, silac2) rows and no
# heavy-only call, the 6.0201 Da shift is "Arg6 or Lys6", the run section names the unconfirmed labels, and the
# development variables (FASTAG_SILAC3_SET, FASTAG_SILAC3_DUMP, FASTAG_SILAC4_FEATURES) are gone: set, they do nothing.
run "${COMMON[@]}" -out "$TMP/off-tags.tsv" -label_out "$TMP/off-label.tsv"
FASTAG_LABEL_FORMAT=5 run "${COMMON[@]}" -out "$TMP/on-tags.tsv" -label_out "$TMP/on-label.tsv"
same "$TMP/base.tsv" "$TMP/on-tags.tsv" "experimental SILAC affected tags"
[ "$(val "$TMP/on-label.tsv" ms1pair format)" = 5 ] || fail "FASTAG_LABEL_FORMAT=5 did not produce format 5"
head -n "$(wc -l < "$TMP/off-label.tsv" | tr -d ' ')" "$TMP/on-label.tsv" > "$TMP/on-label.head"
same "$TMP/off-label.tsv" "$TMP/on-label.head" "format 5 changed a 1.16 label row"
tr -d '\r' < "$TMP/on-label.tsv" | awk -F'\t' '$1 == "route" || $1 == "silac2" || $3 == "tag_ends" || $2 ~ /ms1_check|heavy_ends|heavy_light|heavy_enrichment/ { bad = 1 }
  END { exit bad }' || fail "format 5 still writes tag-end SILAC rows"
[ -n "$(val "$TMP/on-label.tsv" ms1pair 'Arg6 or Lys6.call')" ] || fail "no 'Arg6 or Lys6.call' row"
[ -n "$(val "$TMP/on-label.tsv" ms1pair 'Arg6 or Lys6.residue')" ] || fail "no 'Arg6 or Lys6.residue' row"
[ -z "$(val "$TMP/on-label.tsv" ms1pair Arg6.call)" ] || fail "the 6.0201 Da shift is still keyed Arg6"
[ -n "$(val "$TMP/on-label.tsv" silac5 unconfirmed)" ] || fail "no silac5 unconfirmed row"
tr -d '\r' < "$TMP/on-label.tsv" | awk -F'\t' '$1 == "ms1pair" && $2 ~ /\.call$/ &&
  $3 != "present" && $3 != "unconfirmed" && $3 != "not_detected" && $3 != "not_assessable" { bad = 1 } END { exit bad }' \
  || fail "a label call outside present, unconfirmed, not_detected, not_assessable"
FASTAG_LABEL_FORMAT=5 FASTAG_SILAC3_SET='shift_tol=NaN' FASTAG_SILAC3_DUMP="$TMP/dump.tsv" FASTAG_SILAC4_FEATURES="$TMP/feat.tsv" \
  run "${COMMON[@]}" -out "$TMP/old-tags.tsv" -label_out "$TMP/old-label.tsv"
same "$TMP/on-label.tsv" "$TMP/old-label.tsv" "a removed SILAC development variable changed the label report"
[ ! -e "$TMP/dump.tsv" ] && [ ! -e "$TMP/feat.tsv" ] || fail "a removed SILAC dump variable wrote a file"

run "${COMMON[@]}" -out "$TMP/d.tsv" -digest_out "$TMP/digest.tsv" -label_out "$TMP/label.tsv"
same "$TMP/base.tsv" "$TMP/d.tsv" "-digest_out/-label_out changed the tag TSV"
for f in digest label; do
  head -1 "$TMP/$f.tsv" | tr -d '\r' | grep -qx $'section\tkey\tvalue\tn\tdescription' || fail "$f header"
  tr -d '\r' < "$TMP/$f.tsv" | awk -F'\t' 'NF != 5 || $5 == "" { bad = 1 } END { exit bad }' \
    || fail "$f: a row without five fields or a description"
done
for s in run meta count residue pos share nocall call; do
  tr -d '\r' < "$TMP/digest.tsv" | cut -f1 | grep -qx "$s" || fail "digest: no $s section"
done
merged=0
for k in K K+TMT K+TMTpro K+iTRAQ4 K+8; do merged=$((merged + $(val "$TMP/digest.tsv" residue "C.$k"))); done
[ "$(val "$TMP/digest.tsv" pos C.P1.K)" = "$merged" ] || fail "C.P1.K is not the merged K"
# A Da run is written, as no_call.
[ "$(val "$TMP/digest.tsv" call status) $(val "$TMP/digest.tsv" call reason)" = "no_call low_resolution" ] \
  || fail "a Da run is not no_call low_resolution"
[ "$(val "$TMP/digest.tsv" count tags_filtered)" -gt 100 ] || fail "fewer than 100 filtered tags on the fixture"
[ "$(val "$TMP/digest.tsv" run background)" = shipped_human ] || fail "default background is not the shipped one"

# ---- counts against a recount of the full-precision tag TSV
FASTAG_FULL_PRECISION=1 run "${COMMON[@]}" -out "$TMP/full.tsv"
[ "$(wc -l < "$TMP/full.tsv")" = "$(wc -l < "$TMP/base.tsv")" ] || fail "FASTAG_FULL_PRECISION changed the row count"
# full-precision masses round to the default 4 decimals
tr -d '\r' < "$TMP/full.tsv" | awk -F'\t' 'NR > 1 { printf "%.4f\t%.4f\n", $5, $6 }' > "$TMP/full46"
tr -d '\r' < "$TMP/base.tsv" | awk -F'\t' 'NR > 1 { print $5 "\t" $6 }' > "$TMP/base46"
same "$TMP/base46" "$TMP/full46" "full-precision masses do not round to the default ones"
tr -d '\r' < "$TMP/full.tsv" | cut -f1-4,7,8,10- > "$TMP/full.rest"
tr -d '\r' < "$TMP/base.tsv" | cut -f1-4,7,8,10- > "$TMP/base.rest"
same "$TMP/base.rest" "$TMP/full.rest" "FASTAG_FULL_PRECISION changed a column other than the masses and evalue"
recount=$(tr -d '\r' < "$TMP/full.tsv" | awk -F'\t' -v w=0.008 '
  NR > 1 && $8 == "0" && $9 + 0 <= 1 {
    n++; m = 156.10111; mh = m + 18.010565
    if ($6 >= m - w && $6 <= m + w) r++
    if ($5 >= mh - w && $5 <= mh + w) r++
  } END { print n + 0, r + 0 }')
[ "$recount" = "$(val "$TMP/digest.tsv" count tags_filtered) $(val "$TMP/digest.tsv" residue C.R)" ] \
  || fail "recount (tags, C-terminal R) $recount differs from the report"

# ---- a synthetic model table is read as given, its background wins over a FASTA
{
  printf '# synthetic\nmodel\tclass\tend\tresidue\tfreq\n'
  for e in C N; do for a in G A S P V T C L N D Q K E M H F R Y W; do printf 'background\t-\t%s\t%s\t1\n' $e $a; done; done
  printf 'KR\tKR\tC\tK\t1\nKR\tKR\tC\tR\t1\nflat\tnone\tC\t*\t-\n'
} > "$TMP/models.tsv"
# The models are scored from 100 C-terminal tag ends (a constant since 1.21; it was -digest_tag_min):
# the in-silico tryptic spectra of compltol_hires.mgf (from the fixture FASTA) at 20 ppm have about 500.
run -in "$FIX/compltol_hires.mgf" -tag_length 4 -out "$TMP/m.tsv" -digest_models "$TMP/models.tsv" -digest_out "$TMP/digest2.tsv" -fasta "$DB"
[ "$(val "$TMP/digest2.tsv" run background)" = models_table ] || fail "the table's background did not win over -fasta"
[ "$(val "$TMP/digest2.tsv" model KR.class)" = KR ] || fail "model KR not scored"
[ -n "$(val "$TMP/digest2.tsv" model flat.loglik)" ] || fail "model flat not scored"
# the distributions behind the scores: the table's background, KR normalised, flat's C end the background
[ "$(val "$TMP/digest2.tsv" background C.K)" = "$(val "$TMP/digest2.tsv" background N.W)" ] || fail "uniform background not reported"
[ "$(val "$TMP/digest2.tsv" model KR.C.K) $(val "$TMP/digest2.tsv" model KR.C.G)" = "0.5 0" ] || fail "KR's C end is not K, R at 0.5"
[ "$(val "$TMP/digest2.tsv" model flat.C.A)" = "$(val "$TMP/digest2.tsv" background C.A)" ] || fail "flat's C end is not the background"
[ "$(tr -d '\r' < "$TMP/digest2.tsv" | awk -F'\t' '$1 == "background"' | wc -l | tr -d ' ')" = 38 ] || fail "background rows are not 2 x 19"
printf 'model\tclass\tend\tresidue\tfreq\nKR\tKR\tC\tK\t1\n' > "$TMP/nobg.tsv"
run "${COMMON[@]}" -out "$TMP/m.tsv" -digest_models "$TMP/nobg.tsv" -digest_out "$TMP/digest3.tsv" -fasta "$DB"
[ "$(val "$TMP/digest3.tsv" run background)" = "fasta:$DB" ] || fail "a table without background does not take the FASTA's"
printf 'model\tclass\tend\tresidue\tfreq\nKR\tKR\tC\tI\t1\n' > "$TMP/bad.tsv"
"$BIN" "${COMMON[@]}" -out "$TMP/m.tsv" -digest_models "$TMP/bad.tsv" -digest_out "$TMP/x.tsv" > "$TMP/log" 2>&1 \
  && fail "a malformed -digest_models was accepted"

# ---- mass gaps: the -delta_out histogram, other outputs unchanged
R=(-recon_fasta "$DB" -recon_out "$TMP/recon.tsv" -fixed_modifications)
run "${COMMON[@]}" -out "$TMP/g0.tsv" "${R[@]}" -delta_out "$TMP/delta0.tsv"
cp "$TMP/recon.tsv" "$TMP/recon0.tsv"
run "${COMMON[@]}" -out "$TMP/g1.tsv" "${R[@]}" -delta_out "$TMP/delta1.tsv" -massgap_out "$TMP/gap1.tsv"
same "$TMP/g0.tsv" "$TMP/g1.tsv" "-massgap_out changed the tag TSV"
same "$TMP/recon0.tsv" "$TMP/recon.tsv" "-massgap_out changed -recon_out"
same "$TMP/delta0.tsv" "$TMP/delta1.tsv" "-massgap_out changed -delta_out"
run "${COMMON[@]}" -out "$TMP/g2.tsv" "${R[@]}" -massgap_out "$TMP/gap2.tsv"
tr -d '\r' < "$TMP/delta0.tsv" | awk -F'\t' 'NR > 1 { print $1 "\t" $2 }' > "$TMP/hist.want"
for g in gap1 gap2; do
  tr -d '\r' < "$TMP/$g.tsv" | awk -F'\t' '$1 == "hist" { print $2 "\t" $3 }' > "$TMP/$g.hist"
  same "$TMP/hist.want" "$TMP/$g.hist" "$g: the hist rows are not the -delta_out rows"
  tr -d '\r' < "$TMP/$g.tsv" | awk -F'\t' 'NF != 5 || $5 == "" { bad = 1 } END { exit bad }' || fail "$g: a malformed row"
done
[ "$(val "$TMP/gap2.tsv" cys spectra)" = "$(awk -F'\t' 'NR > 1 { s += $2 } END { print s + 0 }' "$TMP/delta0.tsv")" ] \
  || fail "cys spectra is not the histogram total"

# ---- label_call (1.12 #3a): five rows appended after the 1.11 rows
# (1.21: the Da run no longer equals the 1.11.0 reference, which was tagged with gaps at Da; -gaps_da was removed.)
tr -d '\r' < "$TMP/label.tsv" | awk -F'\t' -v n="$(tr -d '\r' < "$TMP/label.tsv" | wc -l)" '
  $1 == "label_call" { keys = keys (keys == "" ? "" : ",") $2; if (NR <= n - 5) early = 1 }
  END { if (early || keys != "status,label,basis,silac,reason") { print keys; exit 1 } }' \
  || fail "-label_out: label_call is not the last five rows status, label, basis, silac, reason"
[ "$(val "$TMP/label.tsv" label_call status) $(val "$TMP/label.tsv" label_call reason)" = "no_call low_resolution" ] \
  || fail "label_call: a Da run is not no_call low_resolution"
# a ppm run: few_tags below 175 C-terminal tag ends (the 1.12 rule; -label_call_min_tags was removed in 1.14)
# 20 ppm for every spectrum, as in 1.12.0 (the Ecoli MS2 are ion trap: -uniform_tolerance)
run -in "$IN" -tag_length 4 -uniform_tolerance -out "$TMP/p.tsv" -digest_out "$TMP/pdigest.tsv" -label_out "$TMP/plabel.tsv"
ptot=$(val "$TMP/pdigest.tsv" count tot)
case "$ptot" in ''|*[!0-9]*) fail "label_call: no count tot in the digest report ('$ptot')" ;; esac
# The fixture must stay below 175 ends (it has 0 at 20 ppm), so that it sees the minimum.
[ "$ptot" -lt 175 ] || fail "label_call: the ppm fixture now has $ptot >= 175 tag ends; the few_tags test would be vacuous"
lcall() { echo "$(val "$1" label_call status) $(val "$1" label_call reason)"; }
pcall=$(lcall "$TMP/plabel.tsv")
[ "$pcall" = "no_call few_tags" ] || fail "label_call: $ptot tag ends at 20 ppm and the default minimum 175 gave '$pcall'"
# the default writes the 1.12.0 -label_out byte for byte, descriptions included
# (test/fixtures/label_1.12.0_Ecoli_MS2_small_ppm.tsv: the 1.12.0 RC a117801 on the same command), the
# run version row aside
nover_label() { tr -d '\r' < "$1" | awk -F'\t' '!($1 == "run" && $2 == "version")'; }
nover_label "$FIX/label_1.12.0_Ecoli_MS2_small_ppm.tsv" > "$TMP/plabel_112.cmp"
nover_label "$TMP/plabel.tsv" > "$TMP/plabel_def.cmp"
same "$TMP/plabel_112.cmp" "$TMP/plabel_def.cmp" "the default -label_out is not the 1.12.0 -label_out"
# 1.16.3: the defaults (the per-analyser tolerance) tag the fixture's ion-trap MS2 at 0.5 Da on a 20 ppm run:
# every filtered tag is Da-tagged, so -label_out and -digest_out make no call (low_resolution), as on a Da run,
# and say why; the tags and every count row are those of the same run without the reports
run -in "$IN" -tag_length 4 -out "$TMP/it0.tsv"
run -in "$IN" -tag_length 4 -out "$TMP/it.tsv" -digest_out "$TMP/itdigest.tsv" -label_out "$TMP/itlabel.tsv"
same "$TMP/it0.tsv" "$TMP/it.tsv" "-digest_out/-label_out changed the tags of the ion-trap run"
grep -q "ion-trap MS2 tagged at 0.5 Da" "$TMP/log" || fail "the default run did not tag the ion-trap MS2 at 0.5 Da"
[ "$(lcall "$TMP/itlabel.tsv")" = "no_call low_resolution" ] \
  || fail "label_call: a ppm run of Da-tagged ion-trap MS2 gave '$(lcall "$TMP/itlabel.tsv")', not no_call low_resolution"
itags=$(val "$TMP/itlabel.tsv" count tags_filtered)
[ "$(val "$TMP/itlabel.tsv" run low_resolution)" = yes ] || fail "-label_out: low_resolution is not yes on the Da-tagged run"
tr -d '\r' < "$TMP/itlabel.tsv" | awk -F'\t' -v t="$itags" '$1 == "run" && $2 == "low_resolution" && $4 == t' | grep -q . \
  || fail "-label_out: the low_resolution row's n is not the $itags Da-tagged tags"
tr -d '\r' < "$TMP/itlabel.tsv" | grep -q "^label_call	status	no_call	.*$itags of $itags filtered tags come from MS2 tagged at a Da tolerance" \
  || fail "-label_out: the no call does not say that the tags were Da-tagged"
[ "$(val "$TMP/itdigest.tsv" call status) $(val "$TMP/itdigest.tsv" call reason)" = "no_call low_resolution" ] \
  || fail "-digest_out: a ppm run of Da-tagged ion-trap MS2 is not no_call low_resolution"
[ "$(val "$TMP/itdigest.tsv" nocall low_resolution)" = yes ] || fail "-digest_out: nocall low_resolution is not yes on the Da-tagged run"
# -uniform_tolerance (every MS2 at 20 ppm) keeps the 1.12.0 rows above (plabel.tsv)
[ "$(val "$TMP/plabel.tsv" run low_resolution)" = no ] || fail "-label_out: low_resolution is not no at 20 ppm for every MS2"
# label_call reads the tag ends only: the same with and without -recon_out/-massgap_out, at 1, 2 and 3
# threads (all with R's empty -fixed_modifications, which changes the tags themselves)
run "${COMMON[@]}" -out "$TMP/l0.tsv" -fixed_modifications -label_out "$TMP/label0.tsv"
run "${COMMON[@]}" -out "$TMP/l1.tsv" "${R[@]}" -delta_out "$TMP/delta2.tsv" -label_out "$TMP/label1.tsv"
run "${COMMON[@]}" -out "$TMP/l2.tsv" "${R[@]}" -delta_out "$TMP/delta3.tsv" -massgap_out "$TMP/gap3.tsv" -label_out "$TMP/label2.tsv"
same "$TMP/label1.tsv" "$TMP/label2.tsv" "-massgap_out changed -label_out"
same "$TMP/label0.tsv" "$TMP/label1.tsv" "-recon_out changed -label_out"
"$BIN" "${COMMON[@]}" -threads 1 -out "$TMP/l3.tsv" -fixed_modifications -label_out "$TMP/label3.tsv" > "$TMP/log" 2>&1 \
  || fail "FASTag -threads 1"
"$BIN" "${COMMON[@]}" -threads 3 -out "$TMP/l4.tsv" -fixed_modifications -label_out "$TMP/label4.tsv" > "$TMP/log" 2>&1 \
  || fail "FASTag -threads 3"
same "$TMP/label3.tsv" "$TMP/label4.tsv" "-label_out differs between 1 and 3 threads"
same "$TMP/label0.tsv" "$TMP/label3.tsv" "-label_out differs between 2 and 1 threads"

# (1.21: -label_call_min_tags, -search_shifts and its options, removed in 1.14, stop a run with exit 6:
# removed_options_cli_test.)
# an unknown modification in the shipped mass-gap table is refused
mkdir -p "$TMP/baddig"; cp "$DATA"/* "$TMP/baddig/"
printf 'Bogus\tBogusmod (X)\t1.0\n' >> "$TMP/baddig/massgap_mods.tsv"
FASTAG_DIGEST_DIR="$TMP/baddig" "$BIN" "${COMMON[@]}" -out "$TMP/n.tsv" "${R[@]}" -massgap_out "$TMP/n.gap.tsv" > "$TMP/log" 2>&1
rc=$?
[ "$rc" = 3 ] || { cat "$TMP/log" >&2; fail "unknown mod id: exit $rc (want 3)"; }
grep -q -- "-massgap_out: OpenMS does not know the modification 'Bogusmod (X)'" "$TMP/log" || fail "unknown mod id: message"

# ---- refusals
"$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -massgap_out "$TMP/x2.tsv" > "$TMP/log" 2>&1 \
  && fail "-massgap_out without -recon_out was accepted"
printf '' | "$BIN" -stream -digest_out "$TMP/x3.tsv" > "$TMP/log" 2>&1 && fail "-stream with -digest_out was accepted"
# A FASTAG_DIGEST_DIR that names no folder finds no models: the data linked
# beside the build-tree binary does not stand in for it, and the error says so.
FASTAG_DIGEST_DIR="$TMP/none" "$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -digest_out "$TMP/x4.tsv" > "$TMP/log" 2>&1 \
  && fail "no shipped models and no -digest_models, but no error"
grep -q "FASTAG_DIGEST_DIR is set to '$TMP/none', which is not a folder" "$TMP/log" \
  || { cat "$TMP/log" >&2; fail "no message for a FASTAG_DIGEST_DIR that is no folder"; }
# A folder without the file the option needs: named, with the fix.
mkdir -p "$TMP/nogap"; cp "$DATA/digest_models.tsv" "$TMP/nogap/"
FASTAG_DIGEST_DIR="$TMP/nogap" "$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" "${R[@]}" -massgap_out "$TMP/x5.tsv" > "$TMP/log" 2>&1
rc=$?
[ "$rc" = 6 ] || { cat "$TMP/log" >&2; fail "massgap_mods.tsv missing: exit $rc (want 6)"; }
grep -q -- "-massgap_out needs massgap_mods.tsv from FASTag's shipped digest data, and it was not found (it is not in '$TMP/nogap', the folder FASTAG_DIGEST_DIR names)" "$TMP/log" \
  || { cat "$TMP/log" >&2; fail "massgap_mods.tsv missing: message"; }
[ ! -e "$TMP/x5.tsv" ] || fail "massgap_mods.tsv missing: -massgap_out written"

# ---- an option without its report: warned about, not refused
# (1.21: -digest_tag_min, -digest_window and -digest_silac_min, whose warnings were checked here, are constants.)
"$BIN" "${COMMON[@]}" -out "$TMP/w.tsv" -glyco_min_fraction 0.2 > "$TMP/log" 2>&1 \
  || fail "-glyco_min_fraction without -glyco_out was refused"
grep -q -- "-glyco_min_fraction is only read for -glyco_out" "$TMP/log" || fail "no warning for -glyco_min_fraction"
# 1.21 (C1): the path switches the report on (1.20 warned that -glyco_out without -glyco was ignored):
# -glyco_out <path> writes that file, -glyco_out auto <out> with .glyco.tsv; the same rows.
"$BIN" "${COMMON[@]}" -out "$TMP/w.tsv" -glyco_out "$TMP/w3.tsv" > "$TMP/log" 2>&1 || fail "-glyco_out <path> failed"
grep -q -- "-glyco_out is only read" "$TMP/log" && fail "-glyco_out <path> is still warned about"
[ -s "$TMP/w3.tsv" ] && [ ! -e "$TMP/w.glyco.tsv" ] || fail "-glyco_out <path> did not write it (alone)"
"$BIN" "${COMMON[@]}" -out "$TMP/wa.tsv" -glyco_out auto > "$TMP/log" 2>&1 || fail "-glyco_out auto failed"
[ -s "$TMP/wa.glyco.tsv" ] || fail "-glyco_out auto did not write <out>.glyco.tsv"
cmp -s "$TMP/w3.tsv" "$TMP/wa.glyco.tsv" || fail "-glyco_out <path> and auto wrote other rows"
[ ! -e "$TMP/auto" ] || fail "-glyco_out auto wrote a file named auto"

# ---- 1.12 D
# (1.21: the Da run no longer equals the 1.11.0 -digest_out reference, which was tagged with gaps at Da.)
# -alkylation_proteome at its default equals the option absent
run "${COMMON[@]}" -out "$TMP/v0.tsv" -digest_out "$TMP/vdigest0.tsv" -label_out "$TMP/vlabel0.tsv" -alkylation_proteome auto
same "$TMP/digest.tsv" "$TMP/vdigest0.tsv" "-digest_out changed with -alkylation_proteome auto"
same "$TMP/label.tsv" "$TMP/vlabel0.tsv" "-label_out changed with -alkylation_proteome auto"
same "$TMP/base.tsv" "$TMP/v0.tsv" "the tag TSV changed with -alkylation_proteome auto"
# A wide ppm tolerance gives filtered tags; the fixture's first MS2 peak is
# above y1 (ms2_first_peak), so the 1.11 call is withheld there.
# 1.16.3: -uniform_tolerance keeps every MS2 at this ppm tolerance (on, the ion-trap MS2 are
# tagged at 0.5 Da and the reports make no call, low_resolution; checked above).
PPM=(-in "$IN" -tag_length 4 -fragment_tolerance 300 -fragment_tolerance_unit ppm -uniform_tolerance)
run "${PPM[@]}" -out "$TMP/v1.tsv" -digest_out "$TMP/vdigest1.tsv"
[ "$(val "$TMP/vdigest1.tsv" call status) $(val "$TMP/vdigest1.tsv" call reason)" = "no_call ms2_first_peak" ] \
  || fail "the ppm fixture run is not no_call ms2_first_peak at the defaults"
[ "$(val "$TMP/vdigest1.tsv" count tags_filtered)" -ge 100 ] || fail "the ppm fixture run has fewer than 100 filtered tags"
# (1.21: -digest_models_version, -digest_detection, -digest_flank2, -digest_min_confidence and
# -digest_calibration were removed; removed_options_cli_test checks the refusal.)
# the protease call never reads the run's species: -digest_out is the same
# with and without -species_out on a toy index of the fixture proteome
if [ -n "$BUILDTAXDB" ] && [ -n "$TAXDIR" ]; then
  mkdir -p "$TMP/prot"
  cp "$DB" "$TMP/prot/562.fasta"
  "$BUILDTAXDB" "$TMP/prot" "$TMP/toy.taxdb" 4 > "$TMP/btx.log" 2>&1 || { cat "$TMP/btx.log" >&2; fail "buildtaxdb"; }
  run "${PPM[@]}" -out "$TMP/s0.tsv" -digest_out "$TMP/sdigest0.tsv"
  run "${PPM[@]}" -out "$TMP/s1.tsv" -digest_out "$TMP/sdigest1.tsv" -taxdb "$TMP/toy.taxdb" \
    -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp" -species_out "$TMP/s1.species.tsv"
  [ -s "$TMP/s1.species.tsv" ] || fail "-species_out wrote no species report"
  same "$TMP/sdigest0.tsv" "$TMP/sdigest1.tsv" "-digest_out changed with -species_out auto"
fi

# ---- 1.12 D: -alkylation_out (#3g)
alk_check() {  # FILE [tags]: sections, five fields, the call rows (format 4; "tags": no database)
  tr -d '\r' < "$1" | awk -F'\t' 'NF != 5 || $5 == "" { bad = 1 } END { exit bad }' || fail "$1: a malformed row"
  local want="run alk_run alk_cys alkylation_placement_call alkt_run alkt_form alkylation_tags_call alkylation_call"
  [ "${2:-}" = tags ] && want="run alk_run alkt_run alkt_form alkylation_tags_call alkylation_call"
  [ "$(tr -d '\r' < "$1" | awk -F'\t' 'NR > 1 && $1 != last { s = s (s == "" ? "" : " ") $1; last = $1 } END { print s }')" = "$want" ] \
    || fail "$1: sections, in this order: $want"
  tr -d '\r' < "$1" | cut -f1 | grep -qx -e cys -e call && fail "$1: a cys or call section (the mass-gap or digest names)"
  [ "$(tr -d '\r' < "$1" | awk -F'\t' '$1 == "alkylation_call" { k = k (k == "" ? "" : ",") $2 } END { print k }')" \
    = "status,reagent,mass,share,voted,reason,source" ] || fail "$1: alkylation_call rows"
  [ "$(val "$1" alk_run format)" = 4 ] || fail "$1: alk_run format"
}
counts_of() { tr -d '\r' < "$1" | awk -F'\t' '$1 == "alk_cys" || $1 == "alkylation_placement_call" || $1 == "alkylation_call" || ($1 == "alk_run" && ($2 == "tags" || $2 == "spectra"))'; }
run "${COMMON[@]}" -out "$TMP/a0.tsv" -alkylation_out "$TMP/alk0.tsv" -alkylation_proteome "$DB"
same "$TMP/base.tsv" "$TMP/a0.tsv" "-alkylation_out changed the tag TSV"
alk_check "$TMP/alk0.tsv"
[ "$(val "$TMP/alk0.tsv" alk_run database_source)" = proteome ] || fail "alk0: database_source"
[ "$(val "$TMP/alk0.tsv" alk_run window)" = 0.5 ] || fail "alk0: a Da run's window is not 0.5"
# the run rows are the versioned RunMeta rows (their own format number, src/RunMeta.h)
case "$(val "$TMP/alk0.tsv" run run_report_version)" in ''|*[!0-9]*) fail "alk0: no versioned run rows";; esac
[ "$(val "$TMP/alk0.tsv" alk_run tags)" -gt 0 ] || fail "alk0: no tag looked at"
# every placement of the looked-at tags is evaluated (the fixture proteome's
# placed peptides have no C: all of them are excluded.no_cys, n = all placements)
[ "$(tr -d '\r' < "$TMP/alk0.tsv" | awk -F'\t' '$1 == "alk_cys" && $2 == "excluded.no_cys" { print $4 }')" -gt 0 ] \
  || fail "alk0: no placement evaluated"
# -recon_out is byte-identical with and without -alkylation_out; the counts are those on the same database
run "${COMMON[@]}" -out "$TMP/a1.tsv" -recon_fasta "$DB" -recon_out "$TMP/ar1.tsv"
run "${COMMON[@]}" -out "$TMP/a2.tsv" -recon_fasta "$DB" -recon_out "$TMP/ar2.tsv" -alkylation_out "$TMP/alk2.tsv"
same "$TMP/ar1.tsv" "$TMP/ar2.tsv" "-alkylation_out changed -recon_out"
same "$TMP/a1.tsv" "$TMP/a2.tsv" "-alkylation_out changed the tag TSV (with -recon_out)"
alk_check "$TMP/alk2.tsv"
[ "$(val "$TMP/alk2.tsv" alk_run database_source)" = recon_fasta ] || fail "alk2: database_source"
counts_of "$TMP/alk0.tsv" > "$TMP/alk0.counts"; counts_of "$TMP/alk2.tsv" > "$TMP/alk2.counts"
same "$TMP/alk0.counts" "$TMP/alk2.counts" "-alkylation_out counts differ with and without -recon_out on one database"
# threads 1 and 3
"$BIN" "${COMMON[@]}" -threads 1 -out "$TMP/a3.tsv" -alkylation_out "$TMP/alk3.tsv" -alkylation_proteome "$DB" > "$TMP/log" 2>&1 \
  || fail "FASTag -threads 1 -alkylation_out"
"$BIN" "${COMMON[@]}" -threads 3 -out "$TMP/a4.tsv" -alkylation_out "$TMP/alk4.tsv" -alkylation_proteome "$DB" > "$TMP/log" 2>&1 \
  || fail "FASTag -threads 3 -alkylation_out"
same "$TMP/alk3.tsv" "$TMP/alk4.tsv" "-alkylation_out differs between 1 and 3 threads"
"$BIN" "${COMMON[@]}" -threads 8 -out "$TMP/a8.tsv" -alkylation_out "$TMP/alk8.tsv" -alkylation_proteome "$DB" > "$TMP/log" 2>&1 \
  || fail "FASTag -threads 8 -alkylation_out"
same "$TMP/alk3.tsv" "$TMP/alk8.tsv" "-alkylation_out differs between 1 and 8 threads"
same "$TMP/alk0.tsv" "$TMP/alk3.tsv" "-alkylation_out differs between 2 and 1 threads"
# a ppm run: window 0.02; no fixed C modification: fixed_c_delta 0
run -in "$IN" -tag_length 4 -out "$TMP/a5.tsv" -alkylation_out "$TMP/alk5.tsv" -alkylation_proteome "$DB" -fixed_modifications
alk_check "$TMP/alk5.tsv"
[ "$(val "$TMP/alk5.tsv" alk_run window) $(val "$TMP/alk5.tsv" alk_run fixed_c_delta)" = "0.02 0" ] || fail "alk5: window/fixed_c_delta"
[ "$(val "$TMP/alk0.tsv" alk_run fixed_nterm_delta) $(val "$TMP/alk0.tsv" alk_run fixed_cterm_delta) $(val "$TMP/alk0.tsv" alk_cys excluded.non_by)" = "0 0 0" ] \
  || fail "alk0: an unlabelled run has no terminal label and no excluded c/z tag"
# a fixed N-terminal label (TMT) reaches the alkylation settings, and -recon_out stays byte-identical with -alkylation_out
TMTRUN=("${COMMON[@]}" -fixed_modifications 'Carbamidomethyl (C)' 'TMT6plex (K)' 'TMT6plex (N-term)' -recon_fasta "$DB")
run "${TMTRUN[@]}" -out "$TMP/t1.tsv" -recon_out "$TMP/tr1.tsv"
run "${TMTRUN[@]}" -out "$TMP/t2.tsv" -recon_out "$TMP/tr2.tsv" -alkylation_out "$TMP/talk.tsv"
same "$TMP/tr1.tsv" "$TMP/tr2.tsv" "-alkylation_out changed -recon_out on a labelled run"
alk_check "$TMP/talk.tsv"
case "$(val "$TMP/talk.tsv" alk_run fixed_nterm_delta)" in 229.16*) ;; *) fail "talk: fixed_nterm_delta is not the TMT6plex mass";; esac
[ "$(val "$TMP/talk.tsv" alk_run fixed_cterm_delta)" = 0 ] || fail "talk: fixed_cterm_delta"
# the shipped proteomes beside the digest data (a gzip-compressed FASTA), found through FASTAG_DIGEST_DIR
if command -v gzip > /dev/null 2>&1; then
  mkdir -p "$TMP/share/digest" "$TMP/share/alkylation"
  cp "$DATA"/*.tsv "$TMP/share/digest/"
  gzip -c "$DB" > "$TMP/share/alkylation/ecoli.fasta.gz"
  FASTAG_DIGEST_DIR="$TMP/share/digest" run "${COMMON[@]}" -out "$TMP/a6.tsv" -alkylation_out "$TMP/alk6.tsv" \
    -alkylation_proteome ecoli
  [ "$(val "$TMP/alk6.tsv" alk_run database_source)" = bundled:ecoli ] || fail "alk6: database_source"
  counts_of "$TMP/alk6.tsv" > "$TMP/alk6.counts"
  same "$TMP/alk0.counts" "$TMP/alk6.counts" "the gzip-compressed shipped proteome gives other counts than the plain FASTA"
  FASTAG_DIGEST_DIR="$TMP/share/digest" "$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -alkylation_out "$TMP/x8.tsv" \
    -alkylation_proteome human > "$TMP/log" 2>&1 && fail "-alkylation_proteome human without a shipped human proteome was accepted"
  grep -q "no shipped human proteome" "$TMP/log" || fail "no message for the missing human proteome"
else
  echo "note: gzip not found; the shipped-proteome check is skipped" >&2
fi
# refusals and warnings
"$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -alkylation_out "$TMP/x.tsv" -alkylation_proteome "$DB" > "$TMP/log" 2>&1 \
  && fail "-alkylation_out equal to -out was accepted"
# placing for -alkylation_out alone does not stand in for -recon_out (1.11 refusals kept)
for extra in "-delta_out $TMP/x11.tsv" "-massgap_out $TMP/x12.tsv" "-recon_localize"; do
  # shellcheck disable=SC2086
  "$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -alkylation_out "$TMP/x13.tsv" -alkylation_proteome "$DB" $extra \
    > "$TMP/log" 2>&1 && fail "$extra with -alkylation_out but without -recon_out was accepted"
  grep -q "requires -recon_out" "$TMP/log" || fail "no -recon_out message for $extra with -alkylation_out"
  [ ! -e "$TMP/x13.tsv" ] || fail "$extra: -alkylation_out written although the run was refused"
done
"$BIN" "${COMMON[@]}" -out "$TMP/x.tsv" -alkylation_out "$TMP/x9.tsv" -alkylation_proteome zebrafish > "$TMP/log" 2>&1 \
  && fail "an unknown -alkylation_proteome was accepted"
grep -q "is neither auto" "$TMP/log" || fail "no message for an unknown -alkylation_proteome"
# Without a shipped proteome (a build or copy without share/FASTag/alkylation):
# every name stops with ILLEGAL_PARAMETERS (exit 6) before any output opens. An
# empty FASTAG_ALKYLATION_DIR stands for such an install, so the check holds in
# any tree. The default auto needs no proteome (feedback 202dbcf4): it is
# checked below.
mkdir -p "$TMP/alk_empty" "$TMP/noprot"
for prot in human mouse yeast ecoli zebrafish; do
  printf 'sentinel\n' > "$TMP/noprot/tags.tsv"
  FASTAG_ALKYLATION_DIR="$TMP/alk_empty" "$BIN" "${COMMON[@]}" -out "$TMP/noprot/tags.tsv" \
    -alkylation_out "$TMP/noprot/alk.tsv" -alkylation_proteome "$prot" > "$TMP/log" 2>&1
  rc=$?
  [ "$rc" = 6 ] || { cat "$TMP/log" >&2; fail "-alkylation_proteome $prot without a proteome: exit $rc, not 6 (ILLEGAL_PARAMETERS)"; }
  case $prot in
    zebrafish) grep -q "is neither auto" "$TMP/log" || fail "no message for -alkylation_proteome zebrafish" ;;
    *) grep -q "no shipped $prot proteome found" "$TMP/log" || fail "no 'no shipped $prot proteome' message for $prot"
       grep -q -- "Give -alkylation_proteome <fasta> or -recon_fasta" "$TMP/log" || fail "no advice for $prot" ;;
  esac
  { [ ! -e "$TMP/noprot/alk.tsv" ] && ! ls -A "$TMP/noprot" | grep -q 'fastag-tmp'; } \
    || fail "$prot: -alkylation_out written although the run was refused"
  [ "$(tr -d '\r' < "$TMP/noprot/tags.tsv")" = sentinel ] || fail "$prot: -out written although the run was refused"
done
# feedback 202dbcf4: the default (and auto) needs no database and no shipped
# proteome: the call is read off the tags, the report says database_source
# none, nothing is placed, and the tag TSV is unchanged.
for prot in default auto; do
  extra=()
  [ "$prot" = auto ] && extra=(-alkylation_proteome auto)
  FASTAG_ALKYLATION_DIR="$TMP/alk_empty" run "${COMMON[@]}" -out "$TMP/noprot/$prot.tsv" \
    -alkylation_out "$TMP/noprot/$prot.alk.tsv" ${extra[@]+"${extra[@]}"}
  same "$TMP/base.tsv" "$TMP/noprot/$prot.tsv" "-alkylation_out ($prot, no database) changed the tag TSV"
  alk_check "$TMP/noprot/$prot.alk.tsv" tags
  [ "$(val "$TMP/noprot/$prot.alk.tsv" alk_run database_source) $(val "$TMP/noprot/$prot.alk.tsv" alk_run method)" = "none tags" ] \
    || fail "$prot: not a tag-only report"
  [ "$(val "$TMP/noprot/$prot.alk.tsv" alkylation_call source)" = tags ] || fail "$prot: source is not tags"
  grep -q "Recon index" "$TMP/log" && fail "$prot: an index was built without a database"
done
# (1.21: -alkylation_window, whose warning was checked here, is a constant.)
# auto with -fasta places on -fasta (the run's own database) and refines the tag call
run "${COMMON[@]}" -out "$TMP/af.tsv" -fasta "$DB" -alkylation_out "$TMP/alkf.tsv"
alk_check "$TMP/alkf.tsv"
[ "$(val "$TMP/alkf.tsv" alk_run database_source)" = fasta ] || fail "alkf: database_source is not fasta"
printf '' | "$BIN" -stream -alkylation_out "$TMP/x10.tsv" > "$TMP/log" 2>&1 && fail "-stream with -alkylation_out was accepted"
grep -q -- "-stream cannot be combined with -alkylation_out" "$TMP/log" || fail "no -stream refusal message for -alkylation_out"
# (1.21: -alkylation_min_spectra, whose warning was checked here, is a constant.)
run "${COMMON[@]}" -out "$TMP/a7.tsv" -recon_fasta "$DB" -alkylation_out "$TMP/alk7.tsv" -alkylation_proteome human
grep -q -- "-alkylation_proteome is ignored" "$TMP/log" || fail "no warning for -alkylation_proteome with -recon_fasta"
! ls -A "$TMP" | grep -q '^\.alk7\.tsv\.fastag-' || fail "a temporary file is left behind"

echo "digest_cli_test: all checks passed"
