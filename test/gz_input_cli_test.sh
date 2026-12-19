#!/usr/bin/env bash
# gzip-compressed spectra (1.24): .mzML.gz and .mgf.gz, gzipped here.
#
#   gz_input_cli_test.sh <FASTag> <fixtures dir> <data/digest>
#
# - every output of a .mzML.gz / .mgf.gz run is byte-identical to the plain
#   file's (tags, digest, label, alkylation, QC TSV, mzQC with the file name
#   masked, recon and delta with a FASTA, census), at 1 and 4 threads; also on
#   ddapasef_empty and census_edge, where FASTag's mzML reader and OpenMS's
#   read some precursors differently; a multi-member gzip (as cat, pigz and
#   bgzip write it) reads the same; -out_spectra writes the plain file's mzML;
# - the run name drops .gz (USI, mzQC label, log line); the log line comes
#   after the index pass, and says the file is streamed through zlib, never
#   held whole;
# - a truncated and a damaged .gz fail with exit 3 and a clear message, and
#   leave no output; bzip2, zip, a misnamed .gz and .mzpeak.gz are refused
#   (exit 6) with the reason;
# - -probe_input and -dump_spectrum read .gz as the plain file, the probe
#   record adding "compression":"gzip"; a probe that needs fewer spectra
#   than the file has stops early: "whole_file":false, the spectra read,
#   ms1/ms2 null, the index "not_checked";
# - 1.24.x: the .mzML.gz is read while its index pass runs, with the plain
#   file's tags (also after the pass, FASTAG_GZ_OVERLAP=0); a spectrumList
#   count that does not match is read again, also with -ini, and stdout has
#   one summary and one "FASTag took" line, the run's read again; a count the
#   file cannot hold, or an output that is a pipe, is read after the pass
#   (see the section below);
# - -recon_fasta with decoys and no hand-off: one WARN with the decoy count
#   and the derived floor with and without them (log text only).
set -u
export LC_ALL=C LANG=C
BIN="$1"
FIX="$2"
export FASTAG_DIGEST_DIR="$3"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-gz.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fail=1; }
ck() { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1: got '$2' want '$3'"; fi; }
has() { if grep -qF -- "$2" "$3"; then ok "$1"; else bad "$1: '$2' not in $3"; sed 's/^/       /' "$3" | head -20; fi; }
command -v gzip > /dev/null || { echo "SKIP: no gzip" >&2; exit 77; }
"$BIN" --help > /dev/null 2>&1 || { echo "SKIP: binary cannot initialize" >&2; exit 77; }

DB="$FIX/Ecoli_MS2_small.fasta"
mkdir -p "$TMP/in"
for f in Ecoli_MS2_small.mzML Ecoli_MS2_small.mgf ddapasef_empty.mzML census_edge.mzML; do
  cp "$FIX/$f" "$TMP/in/$f"
done
# No index, and an index the file no longer matches (gui_cli_test.sh's two):
# the reader finds the spectra by scanning the decompressed text.
grep -v -e '<indexList' -e '<index ' -e '<offset' -e '</index' -e '<indexListOffset' -e '<fileChecksum' \
  -e '<indexedmzML' -e '</indexedmzML' -e '<?xml-stylesheet' "$FIX/Ecoli_MS2_small.mzML" > "$TMP/in/noindex.mzML"
awk 'BEGIN { done = 0 } { print } /<\/instrumentConfigurationList>/ && !done { print "<!-- 0123456789012345678901234567890123456789012345678901 -->"; done = 1 }' \
  "$FIX/Ecoli_MS2_small.mzML" > "$TMP/in/stale.mzML"
for f in "$TMP"/in/*; do gzip -c "$f" > "$f.gz"; done

# ---- byte identity, plain vs gzip
# Masked in the mzQC: the creation time and the input file's name and
# location (the real file, .gz or not); its label is the run name, compared.
mask_mzqc() { sed -E 's/"creationDate": *"[^"]*"//; s/"location": *"[^"]*"//; s/"name": *"[^"]*\.(mzML|mgf)(\.gz)?"/"name": "X"/' "$1"; }
same_dir() {  # same_dir <label> <plain dir> <gz dir>
  local o n=0
  for o in $(cd "$2" && ls); do
    n=$((n + 1))
    [ -f "$3/$o" ] || { bad "$1: $o missing for gzip"; continue; }
    case $o in
      *.mzQC) mask_mzqc "$2/$o" > "$TMP/side.a"; mask_mzqc "$3/$o" > "$TMP/side.b"
              cmp -s "$TMP/side.a" "$TMP/side.b" || bad "$1: $o differs";;
      *) cmp -s "$2/$o" "$3/$o" || bad "$1: $o differs";;
    esac
  done
  ck "$1: the gzip run wrote the same files" "$(cd "$3" && ls | tr '\n' ' ')" "$(cd "$2" && ls | tr '\n' ' ')"
  [ "$n" -gt 0 ] || bad "$1: no outputs"
}
run_pair() {  # run_pair <label> <file> <args...>: plain and gzip, every output compared
  local label="$1" f="$2"; shift 2
  local v d src rc
  for v in plain gz; do
    d="$TMP/o/$label/$v"; mkdir -p "$d"; src="$TMP/in/$f"; [ $v = gz ] && src="$src.gz"
    "$BIN" -in "$src" -out "$d/r.tags.tsv" "${@//@/$d}" < /dev/null > "$d.out" 2> "$d.err"
    echo $? > "$d.rc"
  done
  rc=$(cat "$TMP/o/$label/plain.rc")
  ck "$label: same exit code" "$(cat "$TMP/o/$label/gz.rc")" "$rc"
  [ "$rc" = 0 ] || { bad "$label: plain run exit $rc"; sed 's/^/       /' "$TMP/o/$label/plain.err" | tail -5; }
  same_dir "$label" "$TMP/o/$label/plain" "$TMP/o/$label/gz"
}
REPORTS=(-digest_out @/r.digest.tsv -label_out @/r.label.tsv -qc_out @/r.qc.tsv -alkylation_out @/r.alk.tsv)
PLACE=(-fasta "$DB" -recon_out @/r.recon.tsv -delta_out @/r.delta.tsv -delta_spectra_out @/r.ds.tsv)
for f in Ecoli_MS2_small.mzML Ecoli_MS2_small.mgf; do
  run_pair "$f t1" "$f" -tag_length 4 -threads 1 "${REPORTS[@]}" "${PLACE[@]}"
  run_pair "$f t4" "$f" -tag_length 4 -threads 4 -extension 1 "${REPORTS[@]}" -qc_out @/r.qc.mzQC
  run_pair "$f census" "$f" -tag_length 3 -threads 4 -subsample 50% -census_out @/r.census.tsv
done
for f in ddapasef_empty.mzML census_edge.mzML noindex.mzML stale.mzML; do
  run_pair "$f" "$f" -tag_length 4 -threads 4 "${REPORTS[@]}"
done
for f in noindex stale; do
  has "$f.mzML.gz: found the spectra by scanning" "found its $(grep -c "<spectrum " "$FIX/Ecoli_MS2_small.mzML") spectra by scanning it" "$TMP/o/$f.mzML/gz.err"
  "$BIN" -probe_input "$TMP/in/$f.mzML.gz" < /dev/null > "$TMP/p_$f.gz" 2> /dev/null
  "$BIN" -probe_input "$TMP/in/$f.mzML" < /dev/null > "$TMP/p_$f.plain" 2> /dev/null
  ck "-probe_input $f.mzML.gz: the index state of the plain file" \
     "$(grep -o '"record":"index","state":"[a-z_]*"' "$TMP/p_$f.gz")" "$(grep -o '"record":"index","state":"[a-z_]*"' "$TMP/p_$f.plain")"
done

# A file of several gzip members (as pigz or a concatenation writes) is one
# stream; so is one whose last member is short (its trailer states that
# member's size only) and one with zero bytes after the last member.
M="$TMP/in/Ecoli_MS2_small.mzML"
half=$(( $(wc -c < "$M") / 2 ))
{ head -c "$half" "$M" | gzip -c; tail -c +$((half + 1)) "$M" | gzip -c; } > "$TMP/in/multi.mzML.gz"
{ head -c $(( $(wc -c < "$M") - 1000 )) "$M" | gzip -c; tail -c 1000 "$M" | gzip -c; } > "$TMP/in/short_last.mzML.gz"
{ gzip -c "$M"; head -c 4096 /dev/zero; } > "$TMP/in/padded.mzML.gz"
# bgzip's layout: members of 64 KiB at most, then an empty member.
python3 -I - "$M" "$TMP/in/bgzf.mzML.gz" <<'EOF' 2> /dev/null || cp "$TMP/in/multi.mzML.gz" "$TMP/in/bgzf.mzML.gz"
import gzip, sys
b = open(sys.argv[1], "rb").read()
with open(sys.argv[2], "wb") as o:
    for i in range(0, len(b), 65280):
        o.write(gzip.compress(b[i:i + 65280]))
    o.write(gzip.compress(b""))
EOF
"$BIN" -in "$M" -out "$TMP/multi_plain.tsv" -tag_length 4 -threads 1 < /dev/null > /dev/null 2>&1
for f in multi short_last padded bgzf; do
  "$BIN" -in "$TMP/in/$f.mzML.gz" -out "$TMP/$f.tsv" -tag_length 4 -threads 1 < /dev/null > /dev/null 2>&1
  ck "$f gzip: exit 0" "$?" "0"
  ck "$f gzip: the plain file's tags" "$(cmp -s "$TMP/$f.tsv" "$TMP/multi_plain.tsv" && echo same)" "same"
done

# ---- the run name drops .gz
g="$TMP/o/Ecoli_MS2_small.mzML t1/gz.err"
has "log names the run without .gz" "The run is named 'Ecoli_MS2_small.mzML'." "$g"
has "log line says gzip input once" "gzip input: '" "$g"
ck "gzip input said once" "$(grep -c '^gzip input: ' "$g")" "1"
has "log line: streamed, never held whole" "is streamed through zlib (" "$g"
has "log line: the access points" "access points, one every" "$g"
grep -q "into memory" "$g" && bad "log line: still says into memory"
# -out_spectra: an OnDiscMSExperiment equivalent reads the .mzML.gz through
# the access points; the spectra it writes are the plain file's. Masked:
# what names the input itself (the -in parameter; an MGF's source file name
# and SHA-1, of the .gz), and the index offsets these lengths shift.
mask_mzml() { sed -E -e 's/\.(mzML|mgf)\.gz"/.\1"/g' -e 's/name="SHA-1" value="[0-9a-f]*"/SHA-1/' \
  -e 's/name="completion time" value="[^"]*"/completion time/' \
  -e '/<offset |<indexListOffset>|<fileChecksum>/d' "$1"; }
os_pair() {  # os_pair <label> <file> <threads>
  local v src
  for v in plain gz; do
    mkdir -p "$TMP/os/$1/$v"; src="$TMP/in/$2"; [ $v = gz ] && src="$src.gz"
    (cd "$TMP/os/$1/$v" && "$BIN" -in "$src" -out r.tsv -out_spectra r.mzML -tag_length 4 -threads "$3" \
      < /dev/null > /dev/null 2> r.err)
    ck "-out_spectra $1 $v: exit 0" "$?" "0"
  done
  ck "-out_spectra $1: the plain file's tags" "$(cmp -s "$TMP/os/$1/plain/r.tsv" "$TMP/os/$1/gz/r.tsv" && echo same)" "same"
  mask_mzml "$TMP/os/$1/plain/r.mzML" > "$TMP/side.a"
  mask_mzml "$TMP/os/$1/gz/r.mzML" > "$TMP/side.b"
  ck "-out_spectra $1: the plain file's spectra mzML (input name masked)" \
     "$(cmp -s "$TMP/side.a" "$TMP/side.b" && echo same)" "same"
  sed -n '/<spectrumList/,/<\/spectrumList>/p' "$TMP/os/$1/plain/r.mzML" > "$TMP/side.a"
  sed -n '/<spectrumList/,/<\/spectrumList>/p' "$TMP/os/$1/gz/r.mzML" > "$TMP/side.b"
  ck "-out_spectra $1: the spectrumList byte for byte" \
     "$(cmp -s "$TMP/side.a" "$TMP/side.b" && echo same)" "same"
}
for t in 1 4; do
  os_pair "mzML t$t" Ecoli_MS2_small.mzML $t
  has "-out_spectra .mzML.gz: the log says how" "and read by an OnDiscMSExperiment equivalent (-out_spectra)" \
    "$TMP/os/mzML t$t/gz/r.err"
done
os_pair "MGF t4" Ecoli_MS2_small.mgf 4
grep -q '"label": *"Ecoli_MS2_small"' "$TMP/o/Ecoli_MS2_small.mzML t4/gz/r.qc.mzQC" && ok "mzQC label without .mzML.gz" \
  || bad "mzQC label: $(grep -o '"label": *"[^"]*"' "$TMP/o/Ecoli_MS2_small.mzML t4/gz/r.qc.mzQC" | head -1)"
grep -q '"name": *"Ecoli_MS2_small.mzML.gz"' "$TMP/o/Ecoli_MS2_small.mzML t4/gz/r.qc.mzQC" && ok "mzQC inputFile is the real file" \
  || bad "mzQC inputFile name"
for v in plain gz; do
  src="$TMP/in/Ecoli_MS2_small.mzML"; [ $v = gz ] && src="$src.gz"
  "$BIN" -in "$src" -out "$TMP/usi_$v.tsv" -tag_length 4 -usi_collection PXD000001 < /dev/null > /dev/null 2>&1
done
ck "USI: the run name drops .gz" "$(cmp -s "$TMP/usi_plain.tsv" "$TMP/usi_gz.tsv" && echo same)" "same"
has "USI: mzspec run is Ecoli_MS2_small" "mzspec:PXD000001:Ecoli_MS2_small:" "$TMP/usi_gz.tsv"

# ---- failures: exit code, message, no output
nothing_left() { ck "$1: no output left" "$(ls "$2" | tr '\n' ' ')" ""; }
fails() {  # fails <label> <code> <message> <input> [args]
  local label="$1" code="$2" msg="$3" in="$4"; shift 4
  local d="$TMP/f/$label"; mkdir -p "$d"
  "$BIN" -in "$in" -out "$d/r.tags.tsv" -qc_out "$d/r.qc.tsv" -digest_out "$d/r.digest.tsv" "$@" \
    < /dev/null > "$TMP/f/$label.out" 2> "$TMP/f/$label.err"
  ck "$label: exit $code" "$?" "$code"
  has "$label: message" "$msg" "$TMP/f/$label.err"
  nothing_left "$label" "$d"
}
Z="$TMP/in/Ecoli_MS2_small.mzML.gz"
head -c $(( $(wc -c < "$Z") / 2 )) "$Z" > "$TMP/in/cut.mzML.gz"
fails "truncated .mzML.gz" 3 "the gzip stream ends early: the file is truncated" "$TMP/in/cut.mzML.gz"
has "truncated .mzML.gz: no output written" "No output was written." "$TMP/f/truncated .mzML.gz.err"
fails "truncated .mzML.gz, 4 threads" 3 "the gzip stream ends early" "$TMP/in/cut.mzML.gz" -threads 4
grep -q '^gzip input: ' "$TMP/f/truncated .mzML.gz.err" && bad "truncated .mzML.gz: the read was said before it failed"
fails "truncated .mzML.gz, -out_spectra" 3 "the gzip stream ends early" "$TMP/in/cut.mzML.gz" -out_spectra "$TMP/f/cut.mzML"
grep -q '^gzip input: ' "$TMP/f/truncated .mzML.gz, -out_spectra.err" && bad "truncated .mzML.gz, -out_spectra: the read was said"
G="$TMP/in/Ecoli_MS2_small.mgf.gz"
head -c $(( $(wc -c < "$G") - 100 )) "$G" > "$TMP/in/cut.mgf.gz"
fails "truncated .mgf.gz" 3 "the gzip stream ends early" "$TMP/in/cut.mgf.gz"
# A byte flipped in the deflate data: damaged (or a CRC mismatch).
python3 -I - "$Z" "$TMP/in/bad.mzML.gz" <<'EOF' 2> /dev/null || cp "$Z" "$TMP/in/bad.mzML.gz"
import sys
b = bytearray(open(sys.argv[1], "rb").read())
for i in range(len(b) // 2, len(b) // 2 + 64):
    b[i] ^= 0x5A
open(sys.argv[2], "wb").write(bytes(b))
EOF
fails "damaged .mzML.gz" 3 "Cannot read '" "$TMP/in/bad.mzML.gz"
grep -qE "the gzip data are damaged|the gzip stream ends early" "$TMP/f/damaged .mzML.gz.err" && ok "damaged .mzML.gz: says the gzip data are damaged" \
  || bad "damaged .mzML.gz: $(tail -2 "$TMP/f/damaged .mzML.gz.err")"
cp "$TMP/in/Ecoli_MS2_small.mzML" "$TMP/in/plain.mzML.gz"
fails "misnamed .gz" 6 "ends in .gz but is not gzip-compressed" "$TMP/in/plain.mzML.gz"
for z in bz2:bzip2 zip:zip; do
  cp "$TMP/in/Ecoli_MS2_small.mzML" "$TMP/in/run.mzML.${z%%:*}"
  fails ".mzML.${z%%:*}" 6 "is ${z#*:}-compressed; FASTag reads compressed spectra only as gzip-compressed mzML or MGF" \
    "$TMP/in/run.mzML.${z%%:*}"
done
printf 'x' | gzip -c > "$TMP/in/run.mzpeak.gz"
fails ".mzpeak.gz" 6 "is gzip-compressed; FASTag reads compressed spectra only as gzip-compressed mzML or MGF (.mzML.gz, .mgf.gz). Decompress it first." "$TMP/in/run.mzpeak.gz"
grep -q "Not a zip archive" "$TMP/f/.mzpeak.gz.err" && bad ".mzpeak.gz: read as a zip archive"

# ---- 1.24.x: read while the index pass runs
# The default run reads the .mzML.gz while its pass decompresses it (the log
# says so); FASTAG_GZ_OVERLAP=0 reads it after the pass: the plain file's
# tags either way, at 1 and 4 threads, also with no index or a stale one,
# under -uniform_tolerance (the tolerance probe then comes after the loop)
# and under the default -tolerance_by_analyzer on this ion-trap run (its
# probe runs beside the loop; every MS2 waits for it). A spectrumList count
# one too high or too low: the spectra found do not match it, and the run is
# read again after the pass (a WARN), with -ini too; stdout has the summary and
# the "FASTag took" line of that reading only. A count far too high
# for the file, and -out to a pipe, are read after the pass. A file
# truncated after its last spectrum fails as one truncated earlier: exit 3,
# no output.
has "live: the log says the file was read while decompressed" \
  "read by FASTag's mzML reader while it was decompressed" "$TMP/o/Ecoli_MS2_small.mzML t1/gz.err"
python3 -I - "$TMP/in" <<'EOF'
import os, sys
d = sys.argv[1]
for src in ("Ecoli_MS2_small", "noindex"):
    b = open(os.path.join(d, src + ".mzML")).read()
    i = b.index('count="', b.index("<spectrumList")) + 7
    e = b.index('"', i)
    for tag, count in (("hi", int(b[i:e]) + 1), ("lo", int(b[i:e]) - 1), ("huge", 99999999)):
        if tag == "huge" and src != "Ecoli_MS2_small":
            continue
        open(os.path.join(d, "count_%s_%s.mzML" % (tag, src)), "w").write(b[:i] + str(count) + b[e:])
EOF
for f in "$TMP"/in/count_*.mzML; do gzip -c "$f" > "$f.gz"; done
live3() {  # live3 <label> <file> <args...>: plain, live, and after the pass: the same tags
  local label="$1" f="$2"; shift 2
  local d="$TMP/live/$label"; mkdir -p "$d"
  "$BIN" -in "$TMP/in/$f" -out "$d/plain.tsv" "$@" < /dev/null > /dev/null 2> "$d/plain.err"
  "$BIN" -in "$TMP/in/$f.gz" -out "$d/live.tsv" "$@" < /dev/null > "$d/live.out" 2> "$d/live.err"
  ck "$label: live, exit 0" "$?" "0"
  FASTAG_GZ_OVERLAP=0 "$BIN" -in "$TMP/in/$f.gz" -out "$d/after.tsv" "$@" < /dev/null > /dev/null 2> "$d/after.err"
  ck "$label: after the pass, exit 0" "$?" "0"
  ck "$label: live, the plain file's tags" "$(cmp -s "$d/plain.tsv" "$d/live.tsv" && echo same)" "same"
  ck "$label: after the pass, the plain file's tags" "$(cmp -s "$d/plain.tsv" "$d/after.tsv" && echo same)" "same"
  grep -q "while it was decompressed" "$d/after.err" && bad "$label: FASTAG_GZ_OVERLAP=0 read it live"
}
for t in 1 4; do
  live3 "t$t" Ecoli_MS2_small.mzML -tag_length 4 -threads $t
  has "t$t: live" "while it was decompressed" "$TMP/live/t$t/live.err"
  live3 "uniform t$t" Ecoli_MS2_small.mzML -tag_length 4 -threads $t -uniform_tolerance
  live3 "noindex t$t" noindex.mzML -tag_length 4 -threads $t
  has "noindex t$t: found the spectra by scanning, live" "spectra by scanning it instead, as it was decompressed" \
    "$TMP/live/noindex t$t/live.err"
  live3 "stale t$t" stale.mzML -tag_length 4 -threads $t
done
# TOPPBase's timing line of the discarded reading stays off stdout: one summary, then one timing line.
took_order() {  # took_order <stdout file>: its summary and timing lines in order, e.g. "summary took "
  grep -E ' MS2 spectra, |^FASTag took ' "$1" |
    sed -E 's/^FASTag took .*/took/; s/.* MS2 spectra, .*/summary/' | tr '\n' ' '
}
for f in count_hi_Ecoli_MS2_small count_lo_Ecoli_MS2_small count_hi_noindex count_lo_noindex; do
  live3 "$f" "$f.mzML" -tag_length 4 -threads 4
  has "$f: read again" "it is read again, after decompressing it once more" "$TMP/live/$f/live.err"
  ck "$f: stdout, one summary, then one timing line" "$(took_order "$TMP/live/$f/live.out")" "summary took "
done
# Read again with -ini holding an item TOPPBase no longer knows (-gap_groups at its old default: TOPPBase
# reads a copy without it, which the run removes once read): the second reading has the copy too.
d="$TMP/live/count_hi_Ecoli_MS2_small"
"$BIN" -write_ini "$d/base.ini" < /dev/null > /dev/null 2>&1
awk '{ print } /<ITEM name="peaks_per_window" / && !done { print "      <ITEM name=\"gap_groups\" value=\"false\" type=\"string\" description=\"\" required=\"false\" advanced=\"true\" />"; done = 1 }' \
  "$d/base.ini" > "$d/old.ini"
"$BIN" -ini "$d/old.ini" -in "$TMP/in/count_hi_Ecoli_MS2_small.mzML.gz" -out "$d/ini.tsv" -tag_length 4 -threads 4 \
  < /dev/null > "$d/ini.out" 2> "$d/ini.err"
ck "count_hi with -ini: exit 0" "$?" "0"
ck "count_hi with -ini: stdout, one summary, then one timing line" "$(took_order "$d/ini.out")" "summary took "
has "count_hi with -ini: read from the copy" "-gap_groups is removed" "$d/ini.err"
has "count_hi with -ini: read again" "it is read again, after decompressing it once more" "$d/ini.err"
ck "count_hi with -ini: the plain file's tags" "$(cmp -s "$d/plain.tsv" "$d/ini.tsv" && echo same)" "same"
# An output written directly (a device or pipe; OutputGuard.h) could not be dropped: such a run is not read
# live, and the table reaches it once.
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *) "$BIN" -in "$TMP/in/count_hi_Ecoli_MS2_small.mzML.gz" -out /dev/stdout -tag_length 4 -threads 4 < /dev/null \
       2> "$d/pipe.err" | cat > "$d/pipe.out"
     ck "count_hi to a pipe: exit 0" "${PIPESTATUS[0]}" "0"
     ck "count_hi to a pipe: one table header" "$(grep -c "^spectrum$(printf '\t')tag" "$d/pipe.out")" "1"
     grep -F "$(printf '\t')" "$d/pipe.out" > "$TMP/side.a"
     ck "count_hi to a pipe: the plain file's tags" \
        "$(cmp -s "$TMP/side.a" "$d/plain.tsv" && echo same)" "same"
     grep -q "while it was decompressed" "$d/pipe.err" && bad "count_hi to a pipe: read live" ;;
esac
# A count far above what the file can hold (more than one spectrum per 8 compressed bytes): read after the
# pass, not live and then again.
live3 "count_huge" count_huge_Ecoli_MS2_small.mzML -tag_length 4 -threads 4
grep -q "while it was decompressed" "$TMP/live/count_huge/live.err" && bad "count_huge: read live"
grep -q "it is read again" "$TMP/live/count_huge/live.err" && bad "count_huge: read again"
head -c $(( $(wc -c < "$Z") - 40 )) "$Z" > "$TMP/in/cut_tail.mzML.gz"
fails "truncated after the spectra" 3 "the gzip stream ends early: the file is truncated" "$TMP/in/cut_tail.mzML.gz" -threads 4
has "truncated after the spectra: no output written" "No output was written." "$TMP/f/truncated after the spectra.err"
grep -q '^gzip input: ' "$TMP/f/truncated after the spectra.err" && bad "truncated after the spectra: the read was said"

# ---- -probe_input and -dump_spectrum
for f in Ecoli_MS2_small.mzML Ecoli_MS2_small.mgf; do
  "$BIN" -probe_input "$TMP/in/$f" < /dev/null > "$TMP/p_$f.plain" 2> /dev/null
  "$BIN" -probe_input "$TMP/in/$f.gz" < /dev/null > "$TMP/p_$f.gz" 2> "$TMP/p_$f.gz.err"
  ck "-probe_input $f.gz: exit 0" "$?" "0"
  has "-probe_input $f.gz: compression" '"compression":"gzip"' "$TMP/p_$f.gz"
  sed -E 's/"input":"[^"]*"//; s/,"compression":"gzip"//' "$TMP/p_$f.plain" > "$TMP/side.a"
  sed -E 's/"input":"[^"]*"//; s/,"compression":"gzip"//' "$TMP/p_$f.gz" > "$TMP/side.b"
  ck "-probe_input $f.gz: the plain file's records" \
     "$(cmp -s "$TMP/side.a" "$TMP/side.b" && echo same)" "same"
done
grep -q '"compression"' "$TMP/p_Ecoli_MS2_small.mzML.plain" && bad "-probe_input: a plain file has a compression field"
id=$(grep -o '<spectrum [^>]*' "$TMP/in/Ecoli_MS2_small.mzML" | grep -o ' id="[^"]*"' | sed -n '3s/ id="\(.*\)"/\1/p')
"$BIN" -in "$TMP/in/Ecoli_MS2_small.mzML" -dump_spectrum "$id" < /dev/null > "$TMP/d.plain" 2> /dev/null
"$BIN" -in "$TMP/in/Ecoli_MS2_small.mzML.gz" -dump_spectrum "$id" < /dev/null > "$TMP/d.gz" 2> /dev/null
ck "-dump_spectrum .mzML.gz: exit 0" "$?" "0"
ck "-dump_spectrum .mzML.gz: the plain file's spectrum" "$(cmp -s "$TMP/d.plain" "$TMP/d.gz" && echo same)" "same"
"$BIN" -probe_input "$TMP/in/cut.mzML.gz" < /dev/null > "$TMP/p_cut.out" 2> "$TMP/p_cut.err"
ck "-probe_input truncated .gz: nonzero exit" "$([ $? -ne 0 ] && echo nonzero)" "nonzero"
ck "-probe_input truncated .gz: no records" "$(wc -c < "$TMP/p_cut.out" | tr -d ' ')" "0"
has "-probe_input truncated .gz: message" "the gzip stream ends early" "$TMP/p_cut.err"
# A probe that needs fewer spectra than the file has stops early. MGF: 10 x
# -acquisition_probe_spectra blocks; mzML: at least 5000 spectra (the
# fixture's spectra 40 times over, without an index).
probe_partial() {  # probe_partial <label> <plain> <gz> <spectra read>
  "$BIN" -probe_input "$2" -acquisition_probe_spectra 1 < /dev/null > "$TMP/pp.plain" 2> /dev/null
  "$BIN" -probe_input "$3" -acquisition_probe_spectra 1 < /dev/null > "$TMP/pp.gz" 2> "$TMP/pp.err"
  ck "$1: exit 0" "$?" "0"
  has "$1: stopped early" "\"whole_file\":false,\"spectra_read\":$4" "$TMP/pp.gz"
  has "$1: no spectrum counts" '"ms1":null,"ms2":null' "$TMP/pp.gz"
  # The records the probed spectra give are the plain file's.
  for r in instrument activation acquisition; do
    ck "$1: record $r as the plain file's" \
       "$(grep "\"record\":\"$r\"" "$TMP/pp.gz")" "$(grep "\"record\":\"$r\"" "$TMP/pp.plain")"
  done
}
probe_partial "-probe_input .mgf.gz, early stop" "$TMP/in/Ecoli_MS2_small.mgf" "$TMP/in/Ecoli_MS2_small.mgf.gz" 10
python3 -I - "$TMP/in/noindex.mzML" "$TMP/in/many.mzML" <<'EOF'
import re, sys
t = open(sys.argv[1], encoding="utf-8").read()
a = t.index("<spectrum ", t.index("<spectrumList"))
b = t.index("</spectrumList>")
body, k = [], 0
for rep in range(40):
    for m in re.finditer(r"<spectrum .*?</spectrum>\s*", t[a:b], re.S):
        s = re.sub(r' index="\d+"', f' index="{k}"', m.group(0), count=1)
        s = re.sub(r' id="([^"]*)"', lambda x: f' id="{x.group(1)} rep={rep}"', s, count=1)
        body.append(s)
        k += 1
head = re.sub(r'<spectrumList count="\d+"', f'<spectrumList count="{k}"', t[:a], count=1)
open(sys.argv[2], "w", encoding="utf-8").write(head + "".join(body) + t[b:])
EOF
gzip -c "$TMP/in/many.mzML" > "$TMP/in/many.mzML.gz"
probe_partial "-probe_input .mzML.gz, early stop" "$TMP/in/many.mzML" "$TMP/in/many.mzML.gz" 5000
has "-probe_input .mzML.gz, early stop: index not checked" '"record":"index","state":"not_checked"' "$TMP/pp.gz"

# ---- -recon_fasta with decoys: a WARN, nothing else
# The fixture FASTA and its reversed sequences as REV_ decoys.
awk '/^>/ {if (h != "") print h "\t" s; h = substr($0, 2); s = ""; next} {s = s $0} END {if (h != "") print h "\t" s}' "$DB" \
  > "$TMP/db.tab"
{ awk -F'\t' '{print ">" $1; print $2}' "$TMP/db.tab"
  awk -F'\t' '{r = ""; for (i = length($2); i > 0; i--) r = r substr($2, i, 1); print ">REV_" $1; print r}' "$TMP/db.tab"
} > "$TMP/td.fasta"
n_dec=$(grep -c '^>REV_' "$TMP/td.fasta")
"$BIN" -in "$TMP/in/Ecoli_MS2_small.mzML" -out "$TMP/td.tsv" -tag_length 4 -recon_fasta "$TMP/td.fasta" \
  -recon_out "$TMP/td.recon.tsv" < /dev/null > "$TMP/td.out" 2> "$TMP/td.err"
ck "decoy FASTA: exit 0" "$?" "0"
has "decoy FASTA: WARN with the count" "holds $n_dec decoy entries (by -shortlist_decoy_affix); tags place on them as on targets" "$TMP/td.err"
has "decoy FASTA: floor with and without" "residues with the decoys and" "$TMP/td.err"
ck "decoy FASTA: one WARN" "$(grep -c 'decoy entries (by -shortlist_decoy_affix)' "$TMP/td.err")" "1"
grep -q "decoy entries" "$TMP/td.out" && bad "decoy FASTA: the WARN is on stdout"
"$BIN" -in "$TMP/in/Ecoli_MS2_small.mzML" -out "$TMP/t.tsv" -tag_length 4 -recon_fasta "$DB" \
  -recon_out "$TMP/t.recon.tsv" < /dev/null > /dev/null 2> "$TMP/t.err"
grep -q "decoy entries" "$TMP/t.err" && bad "target-only FASTA: a decoy WARN"
grep -q "so the shortest placed tag is derived as" "$TMP/t.err" && bad "small FASTA: a floor WARN"

[ $fail -eq 0 ] && echo "PASS"
exit $fail
