#!/bin/bash
# PREREG-census-mirror-check (acceptance/1.22), DRAFT: write the hash list run_lib.sh verifies before any job.
#   make_frozen.sh <FASTag binary> <runs.tsv> <out file>
# At the freeze (PREREG §8, step 4): out = census-mirror/FROZEN.sha256, with the binary and manifest paths exactly
# as they will be passed to run.sh. Lists, by absolute path: the binary and every file of its release tree, the
# manifest, reserves.tsv and draw.log (r3e), the scripts of census-mirror/ and optins-common/, and every RAW, truth
# table and FASTA the manifest names (a reserve's inputs are hashed by the amendment that uses it). Hashes bytes only:
# reads no FASTag output and parses no truth table. A dev rehearsal writes it elsewhere (never commit that).
set -euo pipefail
abspath() { case $1 in /*) echo "$1" ;; *) echo "$PWD/$1" ;; esac; }
BIN=$(abspath "$1"); RUNS=$(abspath "$2"); OUT=$(abspath "$3")
HERE=$(cd "$(dirname "$0")" && pwd)
COMMON=$(cd "$HERE/../optins-common" && pwd)
[ -e "$OUT" ] && { echo "$OUT exists" >&2; exit 1; }
RES=$(dirname "$RUNS")/reserves.tsv
[ -f "$RES" ] || { echo "no $RES beside the manifest" >&2; exit 1; }
LOG=$(dirname "$RUNS")/draw.log  # r3e: run.sh compares the draw after the freeze with it
[ -f "$LOG" ] || { echo "no $LOG beside the manifest" >&2; exit 1; }
{
  echo "$BIN"
  find "$(dirname "$BIN")" \( -type f -o -type l \) | LC_ALL=C sort
  echo "$RUNS"
  echo "$RES"
  echo "$LOG"
  ls "$HERE"/*.sh "$HERE"/*.py "$COMMON"/*.py "$COMMON"/*.sh
  awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; i++) c[$i] = i; next }
              { print $c["raw"]; print $c["truth"]; print $c["fasta"] }' "$RUNS"
} | awk '!seen[$0]++' | while read -r p; do
  case $p in /*) ;; *) echo "not absolute: $p" >&2; exit 1 ;; esac
  [ -f "$p" ] || { echo "missing (or a dangling link): $p" >&2; exit 1; }
  sha256sum "$p"
done > "$OUT.part"
mv "$OUT.part" "$OUT"
echo "$(wc -l < "$OUT") files hashed into $OUT"
