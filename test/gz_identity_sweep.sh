#!/usr/bin/env bash
# gzip input (1.24), by hand: every output of a .mzML.gz / .mgf.gz run against
# the plain file's, byte for byte, at several thread counts; with the wall
# time and peak RSS of each run. Not a ctest (it takes minutes on a real run);
# gz_input_cli_test is the ctest on the fixtures.
#
#   gz_identity_sweep.sh <FASTag> <spectra.mzML|.mgf> <fasta> [taxonomy dir] [threads ...]
#
# The spectra file is gzipped once (gzip -6, or pigz when there) into the work
# folder (TMPDIR, or WORK=<dir>). Two sets of outputs per input and thread
# count (default threads: 1 8 32):
#   A  tags, -digest_out, -label_out, -alkylation_out, -glyco_out,
#      -census_out, -census_summary_out, -qc_out (TSV), -recon_out,
#      -delta_out, -delta_spectra_out, -delta_counts_out with -recon_fasta
#      <fasta>, -params_out; with a taxonomy dir (FASTAG_TAXONOMY_DIR: its
#      tax_k7.taxdb, names.dmp, nodes.dmp) also -species_out, and then
#      -extension 2 (k = 7 needs tag 3 + 2 x 2) for every output of the set;
#   B  tags, -qc_out (mzQC), -out_spectra (mzML), -check_header_charge warn
#      with -check_header_out.
# Compared as they are, except what names the input itself: in the mzQC its
# file name, location and creation time; in -params_out the -in value; in the
# -out_spectra mzML the -in parameter, an MGF's source file name and SHA-1
# (of the .gz) and the index offsets these lengths shift (its spectrumList is
# also compared unmasked). Prints one line per run (wall s, peak RSS MiB) and
# one per comparison; exits 1 when an output differs or a run fails.
# FASTAG_DIGEST_DIR must name the shipped digest data (data/digest).
set -u
export LC_ALL=C
BIN="$1"; SRC="$2"; FASTA="$3"; shift 3
TAX=""
if [ $# -gt 0 ] && [ -d "$1" ]; then TAX="$(cd "$1" && pwd)"; shift; fi
THREADS=("$@"); [ ${#THREADS[@]} -gt 0 ] || THREADS=(1 8 32)
WORK="${WORK:-$(mktemp -d "${TMPDIR:-/tmp}/fastag-gz-sweep.XXXXXX")}"
mkdir -p "$WORK"
fail=0
base=$(basename "$SRC")
GZ="$WORK/$base.gz"
if [ ! -s "$GZ" ]; then
  if command -v pigz > /dev/null; then pigz -6 -c "$SRC" > "$GZ"; else gzip -6 -c "$SRC" > "$GZ"; fi
fi
PLAIN="$WORK/$base"
[ -e "$PLAIN" ] || ln -s "$(cd "$(dirname "$SRC")" && pwd)/$base" "$PLAIN"
echo "plain $(wc -c < "$SRC" | tr -d ' ') bytes, gzip $(wc -c < "$GZ" | tr -d ' ') bytes; work $WORK"

timed() {  # timed <dir> <args...>: runs FASTag in <dir>; prints "wall_s rss_mib rc"
  local d="$1"; shift
  local t0 t1 rc rss
  t0=$(python3 -c 'import time; print(time.time())')
  if [ "$(uname -s)" = Darwin ]; then
    (cd "$d" && /usr/bin/time -l "$BIN" "$@" < /dev/null > out.txt 2> err.txt); rc=$?
    rss=$(awk '/maximum resident set size/ {printf "%.0f", $1 / 1048576}' "$d/err.txt")
  else
    (cd "$d" && /usr/bin/time -v "$BIN" "$@" < /dev/null > out.txt 2> err.txt); rc=$?
    rss=$(awk -F': ' '/Maximum resident set size/ {printf "%.0f", $2 / 1024}' "$d/err.txt")
  fi
  t1=$(python3 -c 'import time; print(time.time())')
  echo "$(python3 -c "print(f'{$t1 - $t0:.2f}')") ${rss:-?} $rc"
}
mask_mzqc() { sed -E 's/"creationDate": *"[^"]*"//; s/"location": *"[^"]*"//; s/"name": *"[^"]*\.(mzML|mgf)(\.gz)?"/"name": "X"/' "$1"; }
mask_ini() { sed -E 's/(<ITEM name="in" value=")[^"]*"/\1X"/' "$1"; }
mask_mzml() { sed -E -e 's/\.(mzML|mgf)\.gz"/.\1"/g' -e 's/name="SHA-1" value="[0-9a-f]*"/SHA-1/' \
  -e '/<offset |<indexListOffset>|<fileChecksum>/d' "$1"; }
spectrum_list() { sed -n '/<spectrumList/,/<\/spectrumList>/p' "$1"; }
# cmp_by <filter> <a> <b>: cmp of <filter> <a> and <filter> <b>, written to files in $WORK first
cmp_by() { "$1" "$2" > "$WORK/side.a"; "$1" "$3" > "$WORK/side.b"; cmp -s "$WORK/side.a" "$WORK/side.b"; }
same() {  # same <label> <plain file> <gz file>
  local a="$1" p="$2" g="$3" r
  if [ ! -f "$p" ] || [ ! -f "$g" ]; then echo "  FAIL $a: missing ($( [ -f "$p" ] || echo plain) $( [ -f "$g" ] || echo gz))"; fail=1; return; fi
  case "$p" in
    *.mzQC) cmp_by mask_mzqc "$p" "$g"; r=$?;;
    *.ini) cmp_by mask_ini "$p" "$g"; r=$?;;
    *.mzML) cmp_by mask_mzml "$p" "$g" && cmp_by spectrum_list "$p" "$g"; r=$?;;
    *) cmp -s "$p" "$g"; r=$?;;
  esac
  if [ $r -eq 0 ]; then echo "  same $a ($(wc -c < "$p" | tr -d ' ') bytes)"; else echo "  DIFF $a"; fail=1; fi
}
SET_A=(-digest_out digest.tsv -label_out label.tsv -alkylation_out alk.tsv -glyco_out glyco.tsv
       -census_out census.tsv -census_summary_out census_summary.tsv -qc_out qc.tsv
       -recon_fasta "$FASTA" -recon_out recon.tsv -delta_out delta.tsv -delta_spectra_out delta_spectra.tsv
       -delta_counts_out delta_counts.tsv -params_out params.ini)
[ -n "$TAX" ] && { export FASTAG_TAXONOMY_DIR="$TAX"; SET_A+=(-species_out species.tsv -extension 2); }
SET_B=(-qc_out qc.mzQC -out_spectra spectra.mzML -check_header_charge warn -check_header_out check_header.tsv)
for t in "${THREADS[@]}"; do
  for set in A B; do
    for v in plain gz; do
      d="$WORK/t$t.$set.$v"; rm -rf "$d"; mkdir -p "$d"
      in="$PLAIN"; [ $v = gz ] && in="$GZ"
      if [ $set = A ]; then r=$(timed "$d" -in "$in" -out tags.tsv -threads "$t" "${SET_A[@]}")
      else r=$(timed "$d" -in "$in" -out tags.tsv -threads "$t" "${SET_B[@]}"); fi
      read -r wall rss rc <<< "$r"
      echo "run $base -threads $t set $set $v: exit $rc, wall ${wall} s, peak RSS ${rss} MiB"
      [ "$rc" = 0 ] || { fail=1; tail -3 "$d/err.txt" | sed 's/^/    /'; }
    done
    for f in $(cd "$WORK/t$t.$set.plain" && ls | grep -v -e '^out.txt$' -e '^err.txt$'); do
      same "-threads $t set $set $f" "$WORK/t$t.$set.plain/$f" "$WORK/t$t.$set.gz/$f"
    done
    extra=$(cd "$WORK/t$t.$set.gz" && ls | grep -v -e '^out.txt$' -e '^err.txt$' | while read -r f; do [ -e "$WORK/t$t.$set.plain/$f" ] || echo "$f"; done)
    [ -z "$extra" ] || { echo "  FAIL -threads $t set $set: only the gzip run wrote $extra"; fail=1; }
  done
done
[ $fail -eq 0 ] && echo "PASS: every output of the gzip run is the plain file's" || echo "FAIL"
exit $fail
