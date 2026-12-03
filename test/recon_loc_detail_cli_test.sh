#!/usr/bin/env bash
# F5: -recon_loc_detail against the real binary. It needs -recon_localize;
# with it, -recon_out gains loc_evidence, loc_sites and pep_start after
# loc_ties and its first 14 columns and the tag TSV are those of
# -recon_localize alone. Per row: loc_evidence and loc_sites empty exactly
# when loc_site is; loc_evidence an integer, 0 on a tie and on a one-residue
# region, never above loc_score; loc_sites lists loc_ties distinct sites in
# ascending order, the first loc_site, each the residue the FASTA protein
# holds at that position, inside the gap's region of the peptide; pep_start
# (every row) the 1-based protein position where the FASTA protein holds the
# peptide, so loc_site - pep_start is the site's index in the region.
# Thread-independent. On test/fixtures/delta_sites.mgf (see
# make_delta_sites_fixture.py) the Oxidation gap is a unique M call with
# positive evidence.
# F5 follow-up: -recon_loc_neutral_loss needs -recon_localize; it changes no
# placement (columns 1-11) and no row whose gap is not a phosphorylation.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C
BIN="$1"
IN="$2"     # test/fixtures/Ecoli_MS2_small.mzML
DB="$3"     # test/fixtures/Ecoli_MS2_small.fasta
SYN="$4"    # test/fixtures/delta_sites.mgf
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-loc-detail.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
same() {
  tr -d '\r' < "$1" > "$1.lf" && tr -d '\r' < "$2" > "$2.lf" || fail "cannot read $1 or $2"
  cmp -s "$1.lf" "$2.lf" && return
  diff "$1.lf" "$2.lf" | head -8 | sed -n l >&2
  fail "$3"
}
run() { "$BIN" "$@" > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag $*"; }; }

# Without -recon_localize the option is refused.
if "$BIN" -in "$SYN" -recon_fasta "$DB" -out "$TMP/x.tsv" -recon_out "$TMP/x.r.tsv" -recon_loc_detail \
     > "$TMP/refuse.log" 2>&1; then
  fail "-recon_loc_detail without -recon_localize was accepted"
fi
grep -q 'recon_loc_detail requires -recon_localize' "$TMP/refuse.log" || { cat "$TMP/refuse.log" >&2; fail "no refusal message"; }
if "$BIN" -in "$SYN" -recon_fasta "$DB" -out "$TMP/x.tsv" -recon_out "$TMP/x.r.tsv" -recon_loc_neutral_loss \
     > "$TMP/refuse2.log" 2>&1; then
  fail "-recon_loc_neutral_loss without -recon_localize was accepted"
fi
grep -q 'recon_loc_neutral_loss requires -recon_localize' "$TMP/refuse2.log" || { cat "$TMP/refuse2.log" >&2; fail "no refusal message (neutral loss)"; }

# rows FILE NAME: the per-row invariants of the two new columns. The FASTA
# gives each site's absolute position: the protein must hold the named residue
# there, inside the gap's region of one occurrence of the peptide.
rows() {
  head -1 "$1" | tr -d '\r' | grep -qx $'spectrum\ttag\tprotein\tpeptide\tpos\treversed\tnterm_match\tcterm_match\tdelta_mass\tregion\tdelta_interp\tloc_site\tloc_score\tloc_ties\tloc_evidence\tloc_sites\tpep_start' \
    || fail "$2: header $(head -1 "$1")"
  tr -d '\r' < "$1" | awk -F'\t' -v fasta="$DB" '
    BEGIN {
      while ((getline line < fasta) > 0) {
        sub(/\r$/, "", line)
        if (line ~ /^>/) { split(substr(line, 2), hw, /[ \t]/); name = hw[1]; seq[name] = "" }
        else seq[name] = seq[name] line
      }
    }
    NR == 1 { next }
    NF != 17 { print "row " NR ": " NF " fields"; bad = 1; next }
    {
      # pep_start: the protein holds the peptide there (I/L folded).
      split($3, pw, /[ \t]/); prot = seq[pw[1]]
      if (prot == "") { print "row " NR ": protein " $3 " not in the FASTA"; bad = 1; next }
      st = $17 + 0
      fp = $4; gsub(/I/, "L", fp); fseg = substr(prot, st, length($4)); gsub(/I/, "L", fseg)
      if ($17 !~ /^[0-9]+$/ || st < 1 || fseg != fp) { print "row " NR ": pep_start " $17 " does not hold " $4; bad = 1; next }
      ++rows_ok
    }
    $12 == "" { if ($15 != "" || $16 != "") { print "row " NR ": detail without a site"; bad = 1 } next }
    {
      ++loc
      if ($15 !~ /^[0-9]+$/) { print "row " NR ": loc_evidence \"" $15 "\""; bad = 1 }
      n = split($16, s, ";")
      if (n != $14) { print "row " NR ": " n " sites, loc_ties " $14; bad = 1 }
      if (s[1] != $12) { print "row " NR ": first site " s[1] " != loc_site " $12; bad = 1 }
      if ($14 > 1 && $15 != 0) { print "row " NR ": a tie with evidence " $15; bad = 1 }
      if ($15 + 0 > $13 + 0) { print "row " NR ": evidence " $15 " above loc_score " $13; bad = 1 }
      split($10, rg, "-"); lo = rg[1] + 0; hi = rg[2] + 0
      if (lo == hi && $15 != 0) { print "row " NR ": one-residue region with evidence " $15; bad = 1 }
      for (k = 1; k <= n; ++k) {
        if (s[k] !~ /^[A-Z][0-9]+$/) { print "row " NR ": site " s[k]; bad = 1 }
        if (k > 1 && substr(s[k], 2) + 0 <= substr(s[k - 1], 2) + 0) { print "row " NR ": sites not ascending " $16; bad = 1 }
      }
      if ($14 > 1) ++ties
      if ($15 > 0) ++evid
      # Every site, through pep_start: a region index holding the residue.
      fit = 1
      for (k = 1; k <= n && fit; ++k) {
        pp = substr(s[k], 2) + 0; j = pp - st
        if (j < lo || j > hi || substr(prot, pp, 1) != substr(s[k], 1, 1)) fit = 0
      }
      if (!fit) { print "row " NR ": sites " $16 " are not region residues of " $4 " at " st " in " pw[1]; bad = 1 }
    }
    END { if (!bad) printf "%d rows with pep_start, %d localized rows, %d ties, %d with evidence\n", rows_ok, loc, ties, evid; exit bad }' \
    > "$TMP/rows.txt" || { cat "$TMP/rows.txt" >&2; fail "$2: row invariants"; }
  cat "$TMP/rows.txt"
}

# check NAME ARGS...: the first 14 columns and the tags as -recon_localize
# alone, the invariants, the same at 1 and 4 threads.
check() {
  local name="$1"; shift
  run "$@" -threads 2 -out "$TMP/$name.a.tsv" -recon_out "$TMP/$name.r0.tsv" -recon_localize
  run "$@" -threads 2 -out "$TMP/$name.b.tsv" -recon_out "$TMP/$name.r1.tsv" -recon_localize -recon_loc_detail
  same "$TMP/$name.a.tsv" "$TMP/$name.b.tsv" "$name: -recon_loc_detail changed the tag TSV"
  tr -d '\r' < "$TMP/$name.r1.tsv" | cut -f1-14 > "$TMP/$name.r1.c14"
  same "$TMP/$name.r0.tsv" "$TMP/$name.r1.c14" "$name: -recon_loc_detail changed the first 14 columns"
  rows "$TMP/$name.r1.tsv" "$name"
  for t in 1 4; do
    run "$@" -threads $t -out "$TMP/$name.t$t.tsv" -recon_out "$TMP/$name.rt$t.tsv" -recon_localize -recon_loc_detail
    same "$TMP/$name.r1.tsv" "$TMP/$name.rt$t.tsv" "$name: -recon_out differs between 2 and $t threads"
  done
  # -recon_loc_neutral_loss: the same tags and placements; a row changes only
  # when its gap is within 1 Da of +79.966 (a phosphorylation).
  run "$@" -threads 2 -out "$TMP/$name.n.tsv" -recon_out "$TMP/$name.rn.tsv" -recon_localize -recon_loc_detail \
    -recon_loc_neutral_loss
  same "$TMP/$name.a.tsv" "$TMP/$name.n.tsv" "$name: -recon_loc_neutral_loss changed the tag TSV"
  tr -d '\r' < "$TMP/$name.r1.tsv" | cut -f1-11 > "$TMP/$name.r1.c11"
  tr -d '\r' < "$TMP/$name.rn.tsv" | cut -f1-11 > "$TMP/$name.rn.c11"
  same "$TMP/$name.r1.c11" "$TMP/$name.rn.c11" "$name: -recon_loc_neutral_loss changed a placement"
  for f in r1 rn; do
    tr -d '\r' < "$TMP/$name.$f.tsv" | awk -F'\t' 'NR == 1 || $9 + 0 < 78.966 || $9 + 0 > 80.966' > "$TMP/$name.$f.nophos"
  done
  same "$TMP/$name.r1.nophos" "$TMP/$name.rn.nophos" "$name: -recon_loc_neutral_loss changed a non-phospho row"
  rows "$TMP/$name.rn.tsv" "$name (neutral loss)"
}

check syn -in "$SYN" -recon_fasta "$DB" -extension 3
# The Oxidation spectrum: a +15.995 gap called on its M, uniquely, with evidence.
tr -d '\r' < "$TMP/syn.r1.tsv" | awk -F'\t' '
  NR > 1 && $9 + 0 > 15.99 && $9 + 0 < 16.00 && $14 == 1 && $16 ~ /^M[0-9]+$/ && $15 > 0 { ok = 1 }
  END { exit !ok }' || fail "syn: no unique M call with evidence for the +15.995 gap"

check ecoli -in "$IN" -tag_length 4 -fragment_tolerance 0.5 -fragment_tolerance_unit Da -recon_fasta "$DB"
echo "recon_loc_detail_cli_test: ok"
