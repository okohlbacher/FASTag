#!/usr/bin/env bash
# F2: a database above 4 GiB of text is indexed in parts of whole proteins
# (ProteomeIndex). FASTAG_INDEX_PART_LIMIT=<n> splits a small database the
# same way, so this runs the split on the shipped E. coli proteome: every
# output that reads the reconciliation index or the -fasta_proteins indexes
# (-out, -recon_out with -recon_localize -recon_loc_detail, -recon_id_out,
# -delta_out, -massgap_out, -shortlist_out, -fasta_out) is byte-identical
# with a few proteins per part (hundreds of parts; a protein longer than the
# limit stands alone), about a thousand per part and one part; the log names
# the parts only when there are several.
# Exits 77 (ctest SKIP) when the binary cannot start or gzip is missing.
set -u
export LC_ALL=C LANG=C
BIN="$1"
IN="$2"     # test/fixtures/Ecoli_MS2_small.mzML
ALK="$3"    # data/alkylation: the shipped E. coli (database) and yeast (entrapment) proteomes
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
command -v gzip > /dev/null 2>&1 || { echo "SKIP: no gzip" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-index-parts.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
same() {
  tr -d '\r' < "$1" > "$1.lf" && tr -d '\r' < "$2" > "$2.lf" || fail "cannot read $1 or $2"
  cmp -s "$1.lf" "$2.lf" && return
  diff "$1.lf" "$2.lf" | head -8 | sed -n l >&2
  fail "$3"
}
gzip -dc "$ALK/ecoli.fasta.gz" > "$TMP/ecoli.fasta" || fail "cannot read $ALK/ecoli.fasta.gz"
gzip -dc "$ALK/yeast.fasta.gz" > "$TMP/yeast.fasta" || fail "cannot read $ALK/yeast.fasta.gz"
COMMON=(-in "$IN" -threads 2 -extension 3)

# run NAME LIMIT ARGS...: FASTag with FASTAG_INDEX_PART_LIMIT=LIMIT (empty: unset).
run() {
  local name=$1 limit=$2; shift 2
  if [ -n "$limit" ]; then
    FASTAG_INDEX_PART_LIMIT=$limit "$BIN" "$@" > "$TMP/$name.log" 2>&1
  else
    env -u FASTAG_INDEX_PART_LIMIT "$BIN" "$@" > "$TMP/$name.log" 2>&1
  fi || { cat "$TMP/$name.log" >&2; fail "FASTag ($name) $*"; }
}

# 1. Reconciliation on the proteome: placements, identifications, the
# mass-shift survey and the shortlist.
# The database-reduction recipe with a low -recon_min_length and a loose
# shortlist E-value places many tags (chance placements included) and keeps
# many proteins: more to compare.
RECON=(-preset db_reduction -recon_fasta "$TMP/ecoli.fasta" -recon_min_length 4 -shortlist_max_evalue 10000
       -recon_localize -recon_loc_detail)
OUTS() {
  echo -out "$TMP/$1.tsv" -recon_out "$TMP/$1.recon.tsv" -recon_id_out "$TMP/$1.idXML" \
       -delta_out "$TMP/$1.delta.tsv" -massgap_out "$TMP/$1.massgap.tsv" \
       -shortlist_out "$TMP/$1.sl.tsv" -fasta_out "$TMP/$1.reduced.fasta"
}
run one "" "${COMMON[@]}" "${RECON[@]}" $(OUTS one)
[ "$(wc -l < "$TMP/one.recon.tsv")" -gt 200 ] || fail "the proteome placed too little to compare ($(wc -l < "$TMP/one.recon.tsv") lines)"
[ "$(grep -c '^>' "$TMP/one.reduced.fasta")" -gt 50 ] || fail "the shortlist kept too few proteins to compare"
grep -q '^Recon index: 4[0-9]* proteins, [0-9]* residues, ' "$TMP/one.log" || { cat "$TMP/one.log" >&2; fail "no one-part index line"; }
grep -q 'residues in [0-9]* parts' "$TMP/one.log" && fail "one part logged as parts"
# idXML records the run's date: compare without it.
strip_date() { sed -E 's/date="[^"]*"//; s/(DateTime|creationDate|date)[^ >]*="[^"]*"//g' "$1" > "$1.nodate"; }
for split in 2000 300000; do
  run "p$split" "$split" "${COMMON[@]}" "${RECON[@]}" $(OUTS "p$split")
  grep -q "residues in [0-9]* parts," "$TMP/p$split.log" || { cat "$TMP/p$split.log" >&2; fail "part limit $split: no parts logged"; }
  for k in tsv recon.tsv delta.tsv massgap.tsv sl.tsv reduced.fasta; do
    same "$TMP/one.$k" "$TMP/p$split.$k" "part limit $split: $k differs from one part"
  done
  strip_date "$TMP/one.idXML"; strip_date "$TMP/p$split.idXML"
  same "$TMP/one.idXML.nodate" "$TMP/p$split.idXML.nodate" "part limit $split: -recon_id_out differs from one part"
done
parts=$(sed -n 's/.*residues in \([0-9]*\) parts,.*/\1/p' "$TMP/p2000.log" | head -1)
[ -n "$parts" ] && [ "$parts" -gt 300 ] || fail "part limit 2000: $parts parts, expected hundreds"

# 2. -fasta_proteins without the reconciliation index: its own index and the
# entrapment database's.
FP=(-fasta "$TMP/ecoli.fasta" -fasta_proteins 3 -entrapment_fasta "$TMP/yeast.fasta")
run fone "" "${COMMON[@]}" "${FP[@]}" -out "$TMP/fone.tsv"
[ "$(cut -f1 "$TMP/fone.tsv" | grep -vc '^#')" -gt 20 ] || fail "-fasta_proteins: too few rows"
for split in 2000 300000; do
  run "fp$split" "$split" "${COMMON[@]}" "${FP[@]}" -out "$TMP/fp$split.tsv"
  same "$TMP/fone.tsv" "$TMP/fp$split.tsv" "part limit $split: -fasta_proteins rows differ from one part"
done

# A limit that is not a positive number is the default.
run bad "abc" "${COMMON[@]}" "${RECON[@]}" $(OUTS bad)
grep -q 'residues in [0-9]* parts' "$TMP/bad.log" && fail "FASTAG_INDEX_PART_LIMIT=abc split the index"
same "$TMP/one.recon.tsv" "$TMP/bad.recon.tsv" "FASTAG_INDEX_PART_LIMIT=abc changed -recon_out"
echo "index_parts_cli_test: all checks passed"
