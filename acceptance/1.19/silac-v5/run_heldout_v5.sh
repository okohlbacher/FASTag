#!/bin/bash
# PREREG-silac-v5 (= run_heldout_v4.sh, names changed): run the frozen binary once on every held-out run of the frozen manifest.
#   run_heldout_v5.sh MANIFEST DATA_DIR BIN_DIR OUT_DIR [PARALLEL]
# DATA_DIR/<PXD>/<file> (fetch_v5.sh); BIN_DIR = the installed frozen CI artifact (BIN_DIR/FASTag/FASTag);
# OUT_DIR/<PXD>/<file>/{label.tsv,tags.tsv,log.txt,err.txt,exit}; OUT_DIR/runs-v5.tsv (pxd, file, label_tsv)
# for the scorer (label_tsv empty when the task failed). Niced; 16 threads per run; PARALLEL runs at a time (6).
# The frozen command: FASTag -in <run> -out tags.tsv -label_out label.tsv -label_format 4 -threads 16 -no_progress
set -u
MAN=$1; DATA=$2; BIN=$3; OUT=$4; PAR=${5:-6}
unset FASTAG_SILAC3_SET FASTAG_SILAC3_DUMP FASTAG_DIGEST_DIR
mkdir -p "$OUT"
export OPENMS_TMPDIR=${OPENMS_TMPDIR:-$OUT/.tmp}; mkdir -p "$OPENMS_TMPDIR"
awk -F'\t' 'NR > 1 && $4 == "run" { print $1 "\t" $5 }' "$MAN" > "$OUT/tasks.tsv"
one() {
  pxd=$1; f=$2; o="$OUT/$pxd/$f"
  [ -f "$o/exit" ] && return 0   # run once: a finished task is never repeated
  mkdir -p "$o"
  nice -n 10 /usr/bin/time -v "$BIN/FASTag/FASTag" -in "$DATA/$pxd/$f" -out "$o/tags.tsv" -label_out "$o/label.tsv" \
    -label_format 4 -threads 16 -no_progress > "$o/log.txt" 2> "$o/err.txt"
  echo $? > "$o/exit"
}
export -f one; export OUT DATA BIN
tr '\t' ' ' < "$OUT/tasks.tsv" | xargs -P "$PAR" -L 1 bash -c 'one "$0" "$1"'
{ printf 'pxd\tfile\tlabel_tsv\n'
  while IFS=$'\t' read -r pxd f; do
    o="$OUT/$pxd/$f"
    if [ "$(cat "$o/exit" 2>/dev/null)" = 0 ] && [ -s "$o/label.tsv" ]; then printf '%s\t%s\t%s\n' "$pxd" "$f" "$o/label.tsv"
    else printf '%s\t%s\t\n' "$pxd" "$f"; fi
  done < "$OUT/tasks.tsv"; } > "$OUT/runs-v5.tsv"
touch "$OUT/DONE"
