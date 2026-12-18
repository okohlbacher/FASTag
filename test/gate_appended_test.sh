#!/usr/bin/env bash
# The node gates' appended-columns rule (tools/baseline_compat.sh: bc_appended_file, bc_digest_appended; used by
# the shared /ceph fastag-gate/gate.sh and tools/gate_new_cases.sh since 2026-12-08), on synthetic files:
# a 1.21.6 -delta_out (the reference's 16 columns, then the five of #324) and -delta_counts_out (the reference's
# keys, then 1.21.6's) count as the reference's; a changed old value, a sixth appended column, a reference output
# that is not the digested file, or any other file do not, and every other digest line passes unchanged.
set -u
COMPAT="$1"   # tools/baseline_compat.sh
. "$COMPAT"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-gate-appended.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
nfail=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1" >&2; nfail=$((nfail + 1)); }
T=$(printf '\t')

H16="delta${T}spectra${T}top_interps${T}localized${T}residues${T}unlocalized${T}unimod${T}psimod${T}isotope_error${T}fragment_localized${T}sequence_constrained${T}ambiguous${T}precursor_flank${T}charge_assumed${T}class${T}isobars"
A5="${T}composition${T}composition_error${T}family${T}isotope_of${T}isotope_spectra"
R1="-18.0106${T}3${T}?:3${T}0${T}-${T}3${T}-${T}-${T}-${T}0${T}0${T}0${T}0${T}0${T}unknown:3${T}-"
R2="15.9949${T}7${T}M:7${T}7${T}M${T}0${T}35${T}MOD:00719${T}-${T}7${T}7${T}0${T}0${T}0${T}known:7${T}-"
mkdir -p "$TMP/ref/out/fasta_recon" "$TMP/cand"
printf '%s\n%s\n%s\n' "$H16" "$R1" "$R2" > "$TMP/ref/out/fasta_recon/delta.tsv"
printf 'shifted_samples\t9\ncheck_rows\tok\n' > "$TMP/ref/out/fasta_recon/delta_counts.tsv"
printf 'a\tb\n' > "$TMP/ref/out/fasta_recon/recon.tsv"
sha() { bc_sha256 "$1"; }
ref_digest() {
  { echo "summary 2 MS2 spectra, 5 tags"; echo "exit 0"
    echo "file delta.tsv $(sha "$TMP/ref/out/fasta_recon/delta.tsv")"
    echo "file delta_counts.tsv $(sha "$TMP/ref/out/fasta_recon/delta_counts.tsv")"
    echo "file recon.tsv $(sha "$TMP/ref/out/fasta_recon/recon.tsv")"; } > "$TMP/ref/fasta_recon.digest"
}
ref_digest
cand_digest() {
  { echo "summary 2 MS2 spectra, 5 tags"; echo "exit 0"
    for f in delta.tsv delta_counts.tsv recon.tsv; do echo "file $f $(sha "$TMP/cand/$f")"; done
    echo "info something"; } > "$TMP/cand.digest"
}
good_delta() {
  printf '%s\n%s\n%s\n' "$H16$A5" "$R1${T}-${T}-${T}dehydration${T}-${T}0" "$R2${T}O${T}0.0000${T}oxidation${T}-${T}0" \
    > "$TMP/cand/delta.tsv"
}
good_counts() {
  { printf 'shifted_samples\t9\ncheck_rows\tok\n'
    for k in shifted_samples labels composition_rows composition_spectra composition_ambiguous_rows \
             composition_ambiguous_spectra isotope_variant_rows isotope_variant_spectra isotope_parent_min \
             isotope_chance_spectra; do
      [ $k = labels ] && printf 'labels\tnone\n' || printf '%s\t0\n' "$k"
    done
    printf 'family_oxidation_spectra\t7\n'
    for k in check_isotope_parents_are_roots check_isotope_sum check_family_sum_eq_rows check_family_sum_le_samples \
             check_sited_le_spectra; do printf '%s\tok\n' "$k"; done; } > "$TMP/cand/delta_counts.tsv"
}
# edit FILE CMD...: CMD... FILE, written back to FILE. Fails (a FAIL line, return 1) unless FILE changed, so no case
# compares a file its edit missed.
edit() {
  local f=$1; shift
  cp "$f" "$TMP/edit.before" && "$@" "$f" > "$TMP/x" && mv "$TMP/x" "$f" \
    || { bad "edit of ${f#"$TMP"/} failed: $*"; return 1; }
  cmp -s "$TMP/edit.before" "$f" && { bad "edit of ${f#"$TMP"/} left it unchanged: $*"; return 1; }
  return 0
}
# same_but RE A B N: 0 when A and B without their lines matching RE are byte-identical, 1 when they differ, 2 when
# either does not hold N such lines. Regular files and cmp, not diff on two process substitutions: under Git for
# Windows' bash, `diff -q <(grep ...) <(grep ...)` once returned "same" for two digests that differ in one sha256
# (#398's windows-x64, 2026-12-18; delta_counts.tsv was not accepted, so its edit had taken effect). The line count
# turns a short or empty read into a failure instead of an equal compare.
same_but() {
  local f k
  grep -v "$1" "$2" > "$TMP/same.a"; grep -v "$1" "$3" > "$TMP/same.b"
  for f in "$TMP/same.a" "$TMP/same.b"; do
    k=0; while IFS= read -r _; do k=$((k + 1)); done < "$f"
    [ "$k" = "$4" ] || { echo "same_but: $k lines of ${f##*/} without $1, want $4 ($2, $3)" >&2; return 2; }
  done
  cmp -s "$TMP/same.a" "$TMP/same.b"
}
run() { # want_accepted want_pass label
  cand_digest
  bc_digest_appended "$TMP/ref/fasta_recon.digest" "$TMP/cand.digest" "$TMP/cand" "$TMP/ref/out/fasta_recon" \
    > "$TMP/norm" 2> "$TMP/notes" || { bad "$3: bc_digest_appended returned $?"; return; }
  local n pass=no r
  n=$(grep -c '^appended ' "$TMP/notes")
  same_but '^info ' "$TMP/ref/fasta_recon.digest" "$TMP/norm" 5; r=$?
  case $r in 0) pass=yes ;; 1) ;; *) bad "$3: the digests did not read in full"; return ;; esac
  # every line but an accepted "file" line passes unchanged (info lines included)
  same_but '^file ' "$TMP/cand.digest" "$TMP/norm" 3 || { bad "$3: a non-file line changed"; return; }
  if [ "$n" = "$1" ] && [ "$pass" = "$2" ]; then ok "$3 ($n accepted, compares equal: $pass)"
  else bad "$3: want $1 accepted and equal=$2, got $n and $pass ($(tr '\n' ' ' < "$TMP/notes"))"; fi
}
cp "$TMP/ref/out/fasta_recon/recon.tsv" "$TMP/cand/recon.tsv"

good_delta; good_counts
run 2 yes "1.21.6 -delta_out and -delta_counts_out"
grep -q "^appended delta.tsv ($TMP/ref/out/fasta_recon/delta.tsv): columns: the baseline's 16 are the candidate's first of 21" "$TMP/notes" \
  && ok "the note names the reference file and the rule" || bad "note text: $(cat "$TMP/notes")"

cp "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv"; cp "$TMP/ref/out/fasta_recon/delta_counts.tsv" "$TMP/cand/delta_counts.tsv"
run 0 yes "identical files: nothing to accept"

good_delta; good_counts
edit "$TMP/cand/delta.tsv" sed "3s/^15.9949/15.9950/" \
  && run 1 no "a changed value in an old -delta_out column"

good_delta
edit "$TMP/cand/delta.tsv" sed "2s/${T}3${T}?:3/${T}4${T}?:3/" \
  && run 1 no "a changed spectra count in an old -delta_out column"

good_delta
edit "$TMP/cand/delta.tsv" awk -v t="$T" '{ print $0 t (NR == 1 ? "extra" : "x") }' \
  && run 1 no "a sixth appended -delta_out column"

good_delta
edit "$TMP/cand/delta.tsv" sed '$d' \
  && run 1 no "a -delta_out row dropped"

good_delta; good_counts
edit "$TMP/cand/delta_counts.tsv" sed "1s/^shifted_samples${T}9/shifted_samples${T}8/" \
  && run 1 no "a changed old -delta_counts_out key"

good_counts
edit "$TMP/cand/delta_counts.tsv" sed "s/^check_isotope_sum${T}ok/check_isotope_sum${T}FAIL/" \
  && run 1 no "a failing appended -delta_counts_out check"

good_counts; good_delta
printf 'a\tc\n' > "$TMP/cand/recon.tsv"
run 2 no "another file differs (recon.tsv): never accepted"
cp "$TMP/ref/out/fasta_recon/recon.tsv" "$TMP/cand/recon.tsv"

# The kept reference output must be the digested file: one that is not is never used.
cp "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/delta.keep"
printf '%s\n%s\n' "$H16" "$R1" > "$TMP/ref/out/fasta_recon/delta.tsv"
good_delta; good_counts
run 1 no "a kept reference output that is not the digested one"
cp "$TMP/delta.keep" "$TMP/ref/out/fasta_recon/delta.tsv"

# No kept reference output: nothing is accepted.
mv "$TMP/ref/out" "$TMP/ref/out.away"
run 0 no "no reference output kept"
mv "$TMP/ref/out.away" "$TMP/ref/out"

# A summary line that differs stays a difference.
good_delta; good_counts
cand_digest
if edit "$TMP/cand.digest" sed 's/^summary 2 MS2 spectra, 5 tags/summary 2 MS2 spectra, 6 tags/'; then
  if bc_digest_appended "$TMP/ref/fasta_recon.digest" "$TMP/cand.digest" "$TMP/cand" "$TMP/ref/out/fasta_recon" \
       > "$TMP/norm" 2>/dev/null && grep -q '^summary 2 MS2 spectra, 6 tags$' "$TMP/norm" && grep -q '^file delta.tsv ' "$TMP/norm"; then
    same_but '^info ' "$TMP/ref/fasta_recon.digest" "$TMP/norm" 5
    case $? in 0) bad "a changed summary line compared equal" ;; 1) ok "a changed summary line stays a difference" ;;
               *) bad "a changed summary line: the digests did not read in full" ;; esac
  else bad "a changed summary line: bc_digest_appended failed or dropped lines"; fi
fi

# The digest's sha256 must be the candidate file's: a digest line that is not is never rewritten.
good_delta; good_counts; cand_digest
if edit "$TMP/cand.digest" sed 's/^file delta.tsv .*/file delta.tsv 0000/'; then
  bc_digest_appended "$TMP/ref/fasta_recon.digest" "$TMP/cand.digest" "$TMP/cand" "$TMP/ref/out/fasta_recon" > "$TMP/norm" 2> "$TMP/notes"
  grep -q '^file delta.tsv 0000$' "$TMP/norm" && ! grep -q '^appended delta.tsv' "$TMP/notes" \
    && ok "a digest sha256 that is not the file's is not rewritten" || bad "a stale digest sha256 was rewritten"
fi

# A CRLF candidate (bc_delta122 is CR-blind) and a name with a slash are refused.
good_delta
if edit "$TMP/cand/delta.tsv" awk '{ printf "%s\r\n", $0 }'; then
  [ "$(bc_crs "$TMP/cand/delta.tsv")" = 3 ] && ok "the CRLF file holds 3 CRs (bc_crs)" \
    || bad "the CRLF file: bc_crs counts $(bc_crs "$TMP/cand/delta.tsv") CRs, want 3"
  bc_delta122 "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv" && ok "(bc_delta122 alone ignores CRs)" || ok "(bc_delta122 refuses CRs)"
  run 1 no "a CRLF -delta_out"
fi
good_delta; mkdir -p "$TMP/cand/sub" "$TMP/ref/out/fasta_recon/sub"
cp "$TMP/cand/delta.tsv" "$TMP/cand/sub/x.delta.tsv"; cp "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/ref/out/fasta_recon/sub/x.delta.tsv"
{ echo "file sub/x.delta.tsv $(sha "$TMP/ref/out/fasta_recon/sub/x.delta.tsv")"; } > "$TMP/ref/slash.digest"
{ echo "file sub/x.delta.tsv $(sha "$TMP/cand/sub/x.delta.tsv")"; } > "$TMP/slash.digest"
bc_digest_appended "$TMP/ref/slash.digest" "$TMP/slash.digest" "$TMP/cand" "$TMP/ref/out/fasta_recon" > "$TMP/norm" 2> "$TMP/notes"
[ -s "$TMP/notes" ] && bad "a name with a slash was accepted" || ok "a name with a slash is refused"

# bc_appended_file names only the two tables.
good_delta
bc_appended_file delta.tsv "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv" > /dev/null \
  && ok "bc_appended_file takes delta.tsv" || bad "bc_appended_file refused a good delta.tsv"
bc_appended_file recon.tsv "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv" > /dev/null \
  && bad "bc_appended_file accepted recon.tsv" || ok "bc_appended_file refuses other names (the same files as delta.tsv)"
bc_appended_file run.delta.tsv "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv" > /dev/null \
  && ok "bc_appended_file takes *.delta.tsv" || bad "bc_appended_file refused run.delta.tsv"

# bc_columns (tools/baseline_identity.sh, older baselines; it shares bc_delta122's compare, bc_cut_eq_): the
# baseline's columns first, then more.
good_delta
r=$(bc_columns "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv")
[ "$r" = "16 21" ] && ok "bc_columns takes the baseline's 16 columns, then 5" || bad "bc_columns on a good delta.tsv: '$r'"
bc_columns "$TMP/cand/delta.tsv" "$TMP/cand/delta.tsv" > /dev/null \
  && bad "bc_columns accepted the same column count" || ok "bc_columns refuses the same column count"
if edit "$TMP/cand/delta.tsv" sed "3s/^15.9949/15.9950/"; then
  bc_columns "$TMP/ref/out/fasta_recon/delta.tsv" "$TMP/cand/delta.tsv" > /dev/null \
    && bad "bc_columns accepted a changed old value" || ok "bc_columns refuses a changed old value"
fi

[ $nfail = 0 ] && { echo "gate_appended_test: all passed"; exit 0; }
echo "gate_appended_test: $nfail failed" >&2; exit 1
