#!/usr/bin/env bash
# Baseline-identity harness: every legacy output of a candidate FASTag binary
# against the same run of a baseline binary (the 1.11.0 release, 78390cd, on
# node data), after masking only run-specific values (dates, versions, the
# random mzIdentML ids; see tools/baseline_canon.py). Not compared here: the
# -out_spectra mzPeak export (gate.sh's member digests cover it) and buildtaxdb
# (compared by test/baseline_identity_test.sh and tools/baseline_identity_gate.sh).
#
#   baseline_identity.sh [options] <candidate> <baseline> <workdir>
#
#   --in FILE            spectra (required)
#   --fasta FILE         database for the recon cases (all_mzid, idxml, mztab);
#                        without it those cases are skipped
#   --taxdb F --nodes F --names F
#                        taxonomy for the species case; without them it is skipped
#   --common "ARGS"      options for every tag case (word-split; no spaces in values)
#   --species-args "ARGS" options for the species case instead of --common
#                        (default "-tag_length 7")
#   --threads "N ..."    thread counts; every case runs at each (default "1 8")
#   --cases "C ..."      subset of: plain all_mzid idxml mztab format spectra_mzml species
#                        interface (default: all that the inputs allow)
#   --digest-dir DIR     FASTAG_DIGEST_DIR for both binaries (-digest_out, -massgap_out)
#   --label NAME         prefix for the report lines (default: input file name)
#   --candidate-args "ARGS"  options for the candidate's tag runs only (word-split),
#                        e.g. "-keep_subsumed_tags" to compare a build whose default moved
#                        with the baseline's behaviour; also FASTAG_IDENTITY_CANDIDATE_ARGS.
#                        Default "auto" (tools/baseline_compat.sh, #178): per case, the
#                        legacy value of every option whose default changed since 1.11.0
#                        and that the baseline lacks (-keep_subsumed_tags,
#                        -uniform_tolerance and the fixed complement window),
#                        and the baseline's arguments lose those options (and are written
#                        in its spelling: bc_translate); against the pinned release (1.28.0) that is none.
#                        An empty value gives the candidate no extra options.
#                        The interface case is not compared (INFO) against a baseline
#                        older than 1.16.0: 1.15.x changed option descriptions by design.
#   --full-precision     run both binaries with FASTAG_FULL_PRECISION=1 (every
#                        double of the tag TSV at round-trip precision); also
#                        when FASTAG_IDENTITY_FULL_PRECISION=1 is set
#
# Per case and thread count both binaries run in their own directory with the
# same relative output names. Compared:
#   - exit code and the "N MS2 spectra, M tags" summary line (what gate.sh digests);
#   - the set of files written;
#   - every file, canonicalised, with cmp (the first differing lines are shown);
#     two changes are accepted and reported as PREFIX: a -qc_out report
#     (qc.tsv) of qc_version 3 to 6 against 4 to 7, when the baseline's rows
#     with the version raised are a byte prefix of the candidate's and the
#     rest are the rows the later versions append (6 ion-current rows in 4,
#     7 run-level rows in 5, tag_end_kr_share in 6, the SILAC call in 7; qc_up; the optional PSM
#     estimate rows stay last, byte for byte); and -label_out (label.tsv)
#     may end in the label_call rows FASTag 1.12 appends (#3a), when the
#     baseline's file is a byte prefix of the candidate's and every added
#     line is a label_call row;
#   - interface: `--help`, `--helphelp`, the -write_ctd CTD and the -write_ini
#     INI, raw bytes (versions masked when the two binaries report different
#     versions). Options added after 1.11 may ADD whole option blocks and
#     nothing else (tools/baseline_iface_added.py: a new option is a CTD name
#     the baseline lacks; a line added inside an existing option's block, or a
#     changed or removed line, is DIFF).
# The rest of the log is reported as INFO when it differs, never a failure.
#
# Status vocabulary (column 5 of the report), shared by every 1.12 branch:
#   SAME      equal after canonicalisation                     pass
#   ADDED*    interface file = baseline + whole new options     pass
#   PREFIX*   the baseline file is a byte prefix of the candidate's and the
#             rest is rows a 1.12 item appends (the item adds its own check,
#             e.g. #3a label_call rows in label.tsv; in auto mode only for a
#             baseline older than 1.12, before label_call); or (auto, delta.tsv,
#             a baseline older than 1.16.0) the baseline's columns are the
#             candidate's first ones, line for line (1.15.2 appended the
#             survey columns)                                  pass
#   INFO*     informational (log lines)                         not a comparison
#   anything else (DIFF, MISSING, EMPTY, ERROR)                 fail
# Counting rule: every row that is not INFO* is one comparison; the PASS lines
# (here, tools/baseline_identity_gate.sh, test/baseline_identity_test.sh) give
# their total and the SAME/ADDED/PREFIX split, so the total does not depend on
# which item added an option.
# A case whose baseline tag TSV has no rows FAILS: the comparison would prove nothing.
#
# Exit 0 when every comparison is equal, 1 otherwise, 2 on usage errors.
# Writes <workdir>/report.tsv (case, threads, item, status).
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CANON="$HERE/baseline_canon.py"
IFACE="$HERE/baseline_iface_added.py"
PY=${FASTAG_PYTHON:-}
if [ -z "$PY" ]; then for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY=$c; break; }; done; fi
[ -n "$PY" ] || { echo "baseline_identity: no python3 for $CANON" >&2; exit 2; }

IN="" FASTA="" TAXDB="" NODES="" NAMES="" COMMON="" SPECIES_ARGS="-tag_length 7" THREADS="1 8" CASES="" DIGEST_DIR="" LABEL=""
FULLP=${FASTAG_IDENTITY_FULL_PRECISION:-0}
CAND_ARGS=${FASTAG_IDENTITY_CANDIDATE_ARGS-auto}
CAND_RE=""
while [ $# -gt 0 ]; do
  case $1 in
    --in) IN=$2; shift 2 ;;
    --fasta) FASTA=$2; shift 2 ;;
    --taxdb) TAXDB=$2; shift 2 ;;
    --nodes) NODES=$2; shift 2 ;;
    --names) NAMES=$2; shift 2 ;;
    --common) COMMON=$2; shift 2 ;;
    --species-args) SPECIES_ARGS=$2; shift 2 ;;
    --threads) THREADS=$2; shift 2 ;;
    --cases) CASES=$2; shift 2 ;;
    --digest-dir) DIGEST_DIR=$2; shift 2 ;;
    --label) LABEL=$2; shift 2 ;;
    --full-precision) FULLP=1; shift ;;
    --candidate-args) CAND_ARGS=$2; shift 2 ;;
    -h|--help) sed -n 2,67p "$0"; exit 0 ;;
    --*) echo "baseline_identity: unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done
[ $# -eq 3 ] || { sed -n 2,67p "$0" >&2; exit 2; }
CAND=$1 BASE=$2 WORK=$3
[ -n "$IN" ] && [ -f "$IN" ] || { echo "baseline_identity: --in file missing" >&2; exit 2; }
for b in "$CAND" "$BASE"; do [ -x "$b" ] || { echo "baseline_identity: not executable: $b" >&2; exit 2; }; done
# Every run starts in its own directory: make the paths absolute.
abspath() { [ -z "$1" ] && return; case $1 in /*) echo "$1" ;; *) echo "$(CDPATH= cd -- "$(dirname -- "$1")" && pwd)/$(basename -- "$1")" ;; esac; }
CAND=$(abspath "$CAND") BASE=$(abspath "$BASE") IN=$(abspath "$IN") FASTA=$(abspath "$FASTA")
TAXDB=$(abspath "$TAXDB") NODES=$(abspath "$NODES") NAMES=$(abspath "$NAMES") DIGEST_DIR=$(abspath "$DIGEST_DIR")
[ -n "$LABEL" ] || LABEL=$(basename "$IN")
[ -z "$DIGEST_DIR" ] || export FASTAG_DIGEST_DIR="$DIGEST_DIR"
if [ "$FULLP" = 1 ]; then export FASTAG_FULL_PRECISION=1; else unset FASTAG_FULL_PRECISION; fi
# auto: tools/baseline_compat.sh decides per case (run_case) what the candidate adds and the baseline loses.
# A binary whose --helphelp lists no options (no "-in" row) cannot be told apart: a usage error, not a guess.
. "$HERE/baseline_compat.sh"
bc_init "$CAND" "$BASE" || { echo "baseline_identity: set FASTAG_IDENTITY_CANDIDATE_ARGS" >&2; [ "$CAND_ARGS" = auto ] && exit 2; }
if [ "$CAND_ARGS" = auto ]; then
  [ -z "$BC_NOTE" ] || echo "baseline_identity: $BC_NOTE; the candidate runs at those values" >&2
else
  BC_LACK=()
  [ -z "$CAND_ARGS" ] || echo "baseline_identity: candidate runs with: $CAND_ARGS" >&2
  # Option names of --candidate-args (tokens starting with '-'), for masking them in spectra exports.
  for a in $CAND_ARGS; do case $a in -*) CAND_RE="${CAND_RE:+$CAND_RE|}${a#-}" ;; esac; done
fi
export OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p "$WORK" || exit 2
WORK=$(CDPATH= cd -- "$WORK" && pwd)

if [ -z "$CASES" ]; then
  CASES="plain format spectra_mzml interface"
  [ -n "$FASTA" ] && CASES="all_mzid idxml mztab $CASES"
  [ -n "$TAXDB" ] && CASES="$CASES species"
fi

# "Version: 1.11.0 (OpenMS 3.7.0-pre-HEAD-2026-11-02)" -> 1.11.0 / 3.7.0-pre-HEAD-2026-11-02
version_of() { "$1" --help 2>&1 | tr -d '\r' | sed -n 's/^Version: \([^ ]*\).*/\1/p' | head -1; }
openms_of() { "$1" --help 2>&1 | tr -d '\r' | sed -n 's/^Version: [^ ]* (OpenMS \([^)]*\)).*/\1/p' | head -1; }
CV=$(version_of "$CAND") BV=$(version_of "$BASE")
CO=$(openms_of "$CAND") BO=$(openms_of "$BASE")
[ -n "$CV" ] && [ -n "$BV" ] || { echo "baseline_identity: cannot read the version from --help" >&2; exit 2; }

REPORT="$WORK/report.tsv"
[ -f "$REPORT" ] || printf 'label\tcase\tthreads\titem\tstatus\n' > "$REPORT"
nfail=0 nsame=0 nadded=0 nprefix=0
rec() { printf '%s\t%s\t%s\t%s\t%s\n' "$LABEL" "$1" "$2" "$3" "$4" >> "$REPORT"
        case $4 in SAME) nsame=$((nsame + 1)) ;; ADDED*) nadded=$((nadded + 1)) ;; PREFIX*) nprefix=$((nprefix + 1)) ;;
                   INFO*) ;; *) nfail=$((nfail + 1)); echo "  FAIL $1 t$2 $3: $4" ;; esac; }
# iface_rec <item> <kind help|ctd> <baseline file> <candidate file>: SAME, ADDED
# (whole new option blocks only) or DIFF; new options are read from the CTDs.
iface_rec() {
  local st
  if cmp -s "$3" "$4"; then rec interface - "$1" SAME; return; fi
  st=$("$PY" "$IFACE" "$2" "$3" "$4" "$WORK/interface/b/FASTag.ctd" "$WORK/interface/c/FASTag.ctd") \
    || { rec interface - "$1" "${st:-DIFF}"; showdiff "$3" "$4"; return; }
  rec interface - "$1" "$st"
}
showdiff() { diff "$1" "$2" | head -8 | cut -c1-200 | sed 's/^/      /'; }
# label_prefix BASE CAND: BASE is a byte prefix of CAND and every further line
# of CAND is a label_call row (FASTag 1.12 #3a); prints the number of them.
label_prefix() {
  local nb; nb=$(wc -c < "$1" | tr -d ' ')
  # head -c + cmp, not cmp -n: BSD cmp -n N reports "EOF on" a file of exactly
  # N bytes and fails, so on macOS every label_call prefix read as DIFF.
  head -c "$nb" "$2" | cmp -s - "$1" || return 1
  tail -c +"$((nb + 1))" "$2" | awk -F'\t' '$1 != "label_call" { bad = 1 } END { if (bad || NR == 0) exit 1; print NR }'
}

# qc_up BASE CAND: a -qc_out report of an older qc_version (BASE: 3 to 6)
# against a newer one (CAND: 4 to 7): BASE with its qc_version row raised to
# CAND's is a byte prefix of CAND, and the further lines of CAND are the rows
# each later version appends (src/RunQC.h), five fields each, in that order:
# 4 the ion current, 5 the run-level times and rates, 6 tag_end_kr_share, 7 the SILAC call.
# The optional PSM estimate rows (-qc_psm_calibration) end a report, after the
# version rows: when BASE has them, the prefix is BASE up to them, and CAND
# must end in the same rows, byte for byte, after the new ones. When only CAND
# has them (a BASE before 1.18), they may follow the new rows.
# Prints the number of new rows, BASE's and CAND's version.
QC4_KEYS="tic_area_ms1 tic_area_ms2 tic_area base_peak_intensity_max half_tic_median_ms1 half_tic_median_ms2"
QC5_KEYS="run_duration ms2_rate empty_ms2 peak_density_median_ms2 injection_time_median_ms1 injection_time_median_ms2 cycle_time_median_ms1"
QC6_KEYS="tag_end_kr_share"
QC7_KEYS="silac silac_unconfirmed"
# The PSM estimate's optional rows (1.18; -qc_psm_calibration since 1.21), allowed after the version rows when
# the candidate wrote them.
PSM_KEYS="psm_estimate_class psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction psm_estimate_calibration psm_estimate_validated"
# A v2 calibration table (wave 2026-12-02) adds these five after them.
PSM2_KEYS="psm_estimate_model psm_estimate_sparse_ms2 psm_estimate_qc psm_estimate_qc_reasons psm_estimate_unflagged"
qc_up() {
  local up="$1.up" nb nh nk vb vc keys=""
  vb=$(awk -F'\t' '$1 == "qc" && $2 == "qc_version" { print $3; exit }' "$1")
  vc=$(awk -F'\t' '$1 == "qc" && $2 == "qc_version" { print $3; exit }' "$2")
  case "$vb>$vc" in
    "3>4") keys="$QC4_KEYS" ;;
    "3>5") keys="$QC4_KEYS $QC5_KEYS" ;;
    "4>5") keys="$QC5_KEYS" ;;
    "3>6") keys="$QC4_KEYS $QC5_KEYS $QC6_KEYS" ;;
    "4>6") keys="$QC5_KEYS $QC6_KEYS" ;;
    "5>6") keys="$QC6_KEYS" ;;
    "3>7") keys="$QC4_KEYS $QC5_KEYS $QC6_KEYS $QC7_KEYS" ;;
    "4>7") keys="$QC5_KEYS $QC6_KEYS $QC7_KEYS" ;;
    "5>7") keys="$QC6_KEYS $QC7_KEYS" ;;
    "6>7") keys="$QC7_KEYS" ;;
    *) return 1 ;;
  esac
  awk -F'\t' -v vb="$vb" -v vc="$vc" 'BEGIN { OFS = "\t" }
    $1 == "qc" && $2 == "qc_version" && $3 == vb { $3 = vc; sub("format " vb "\\.", "format " vc ".", $5); v = 1 }
    { print } END { exit !v }' "$1" > "$up" || return 1
  # BASE's version rows (up to its first PSM estimate row) and its PSM estimate rows (from there to the end).
  nh=$(awk -F'\t' '$1 == "qc" && $2 ~ /^psm_estimate/ { print NR - 1; f = 1; exit } END { if (!f) print NR }' "$up")
  head -n "$nh" "$up" > "$up.head"
  tail -n +"$((nh + 1))" "$up" > "$up.tail"
  nb=$(wc -c < "$up.head" | tr -d ' ')
  head -c "$nb" "$2" | cmp -s - "$up.head" || return 1
  if [ -s "$up.tail" ]; then
    # CAND: the new rows, then BASE's PSM estimate rows unchanged.
    nk=$(echo $keys | wc -w | tr -d ' ')
    tail -c +"$((nb + 1))" "$2" | head -n "$nk" | awk -F'\t' -v keys="$keys" '
      BEGIN { n = split(keys, k, " ") }
      { sub(/\r$/, ""); if (NF != 5 || $1 != "qc" || $2 != k[NR]) bad = 1 }
      END { exit (bad || NR != n) }' || return 1
    tail -c +"$((nb + 1))" "$2" | tail -n +"$((nk + 1))" | cmp -s - "$up.tail" || return 1
    echo "$nk $vb $vc"
    return 0
  fi
  tail -c +"$((nb + 1))" "$2" | awk -F'\t' -v keys="$keys" -v psm="$PSM_KEYS" -v psm2="$PSM2_KEYS" -v vb="$vb" -v vc="$vc" '
    BEGIN { n = split(keys, k, " "); m = split(psm, p, " "); for (j = 1; j <= m; ++j) k[n + j] = p[j]
            m2 = split(psm2, p2, " "); for (j = 1; j <= m2; ++j) k[n + m + j] = p2[j] }
    { sub(/\r$/, ""); if (NF != 5 || $1 != "qc" || $2 != k[NR]) bad = 1 }
    END { if (bad || (NR != n && !(vc >= 5 && (NR == n + m || NR == n + m + m2)))) exit 1; print NR " " vb " " vc }'
}

# args for case $1 into CASE_ARGS
case_args() {
  local c=$1
  read -r -a C <<< "$COMMON"
  read -r -a S <<< "$SPECIES_ARGS"
  CASE_ARGS=()
  case $c in
    all_mzid) CASE_ARGS=(${C[@]+"${C[@]}"} -fasta "$FASTA" -out tags.tsv -recon_out recon.tsv -delta_out delta.tsv
                         -digest_out digest.tsv -label_out label.tsv -massgap_out massgap.tsv
                         -glyco_out glyco.tsv -recon_id_out ids.mzid) ;;
    idxml)    CASE_ARGS=(${C[@]+"${C[@]}"} -fasta "$FASTA" -out tags.tsv -recon_out recon.tsv -recon_id_out ids.idXML) ;;
    mztab)    CASE_ARGS=(${C[@]+"${C[@]}"} -fasta "$FASTA" -out tags.tsv -recon_out recon.tsv -recon_id_out ids.mzTab) ;;
    plain)    CASE_ARGS=(${C[@]+"${C[@]}"} -out tags.tsv) ;;
    format)   CASE_ARGS=(${C[@]+"${C[@]}"} -columns proforma res_conf -out tags.tsv) ;;
    spectra_mzml) CASE_ARGS=(${C[@]+"${C[@]}"} -out tags.tsv -out_spectra spectra.mzML) ;;
    species)  CASE_ARGS=(${S[@]+"${S[@]}"} -taxdb "$TAXDB" -taxonomy_nodes "$NODES" -taxonomy_names "$NAMES"
                         -out tags.tsv -species_out species.tsv) ;;
    *) return 1 ;;
  esac
}

summary() { tr -d '\r' < "$1" | grep -m1 -E '^[0-9]+ MS2 spectra, [0-9]+ tags' || echo MISSING; }
# The log without the lines that legitimately differ between runs.
loglines() { tr -d '\r' < "$1" | grep -v -E '^FASTag took |^-threads 0: using ' \
               | sed -E -e "s#$WORK/[^/ ]*/[^/ ]*/##g" -e 's/\([0-9.]+ s\)/(@TIME@ s)/g'; }

run_interface() {
  local d="$WORK/interface" ok=1
  if [ "$CAND_ARGS" = auto ] && bc_legacy; then
    rec interface - all "INFO (not compared: baseline $BV predates 1.16.0, whose option descriptions differ by design)"
    return
  fi
  rm -rf "$d"; mkdir -p "$d/c" "$d/b"
  "$CAND" --help > "$d/c/help.txt" 2>&1; local rc_c=$?
  "$BASE" --help > "$d/b/help.txt" 2>&1; local rc_b=$?
  [ $rc_c = $rc_b ] || rec interface - help.exit "DIFF (exit $rc_c vs $rc_b)"
  "$CAND" --helphelp > "$d/c/helphelp.txt" 2>&1
  "$BASE" --helphelp > "$d/b/helphelp.txt" 2>&1
  "$CAND" -write_ctd "$d/c" > "$d/c/ctd.log" 2>&1 || rec interface - ctd "ERROR (candidate -write_ctd exit $?)"
  "$BASE" -write_ctd "$d/b" > "$d/b/ctd.log" 2>&1 || rec interface - ctd "ERROR (baseline -write_ctd exit $?)"
  "$CAND" -write_ini "$d/c/tool.ini" > "$d/c/ini.log" 2>&1 || rec interface - ini "ERROR (candidate -write_ini exit $?)"
  "$BASE" -write_ini "$d/b/tool.ini" > "$d/b/ini.log" 2>&1 || rec interface - ini "ERROR (baseline -write_ini exit $?)"
  local f kind
  for f in help.txt helphelp.txt FASTag.ctd tool.ini; do
    kind=help; case $f in *.ctd|*.ini) kind=ctd ;; esac
    [ -f "$d/c/$f" ] && [ -f "$d/b/$f" ] || { rec interface - "$f" MISSING; continue; }
    if cmp -s "$d/c/$f" "$d/b/$f"; then rec interface - "$f" SAME
    elif [ "$CV" != "$BV" ] || [ "$CO" != "$BO" ]; then
      "$PY" "$CANON" "$d/c/$f" "$CV" "$CO" > "$d/c/$f.canon"; "$PY" "$CANON" "$d/b/$f" "$BV" "$BO" > "$d/b/$f.canon"
      iface_rec "$f" $kind "$d/b/$f.canon" "$d/c/$f.canon"
    else iface_rec "$f" $kind "$d/b/$f" "$d/c/$f"; fi
  done
}

run_case() { # case threads
  local c=$1 t=$2 d="$WORK/$1/t$2" side rc_c rc_b f
  case_args "$c" || { rec "$c" "$t" case "ERROR (unknown case)"; return; }
  rm -rf "$d"; mkdir -p "$d/c" "$d/b"
  local extra=() bargs=() re="$CAND_RE" a
  local BC_RUN_DIR="$d/c"  # where the candidate resolves -recon_fasta <shipped name> (bc_translate)
  if [ "$CAND_ARGS" = auto ]; then
    bc_extra_into extra "${CASE_ARGS[@]}"
    bc_base_into bargs "${CASE_ARGS[@]}" || { rec "$c" "$t" case "ERROR (the baseline cannot take this case's options)"; return; }
    # The spectra export lists every option given: mask those the candidate added and those the baseline lost.
    for a in ${extra[@]+"${extra[@]}"}; do case $a in -[a-z]*) re="${re:+$re|}${a#-}" ;; esac; done
    a=$(bc_lacked_re); [ -z "$a" ] || re="${re:+$re|}$a"
  else
    [ -z "$CAND_ARGS" ] || read -r -a extra <<< "$CAND_ARGS"
    bargs=("${CASE_ARGS[@]}")
  fi
  ( cd "$d/c" && "$CAND" -in "$IN" "${CASE_ARGS[@]}" ${extra[@]+"${extra[@]}"} -threads "$t" > run.log 2>&1 ); echo $? > "$d/c.rc"
  ( cd "$d/b" && "$BASE" -in "$IN" "${bargs[@]}" -threads "$t" > run.log 2>&1 ); echo $? > "$d/b.rc"
  rc_c=$(cat "$d/c.rc") rc_b=$(cat "$d/b.rc")
  if [ "$rc_c" = "$rc_b" ]; then rec "$c" "$t" exit SAME; else rec "$c" "$t" exit "DIFF ($rc_c vs baseline $rc_b)"; fi
  [ "$rc_b" = 0 ] || rec "$c" "$t" baseline_run "ERROR (exit $rc_b; see $d/b/run.log)"
  if [ "$(summary "$d/c/run.log")" = "$(summary "$d/b/run.log")" ]; then rec "$c" "$t" summary SAME
  else rec "$c" "$t" summary "DIFF ('$(summary "$d/c/run.log")' vs '$(summary "$d/b/run.log")')"; fi
  if ! diff -q <(loglines "$d/c/run.log") <(loglines "$d/b/run.log") > /dev/null; then
    rec "$c" "$t" log "INFO (log lines differ)"
  fi
  local files_c files_b
  files_c=$(cd "$d/c" && ls | grep -v -x -e run.log -e '.*\.canon' | sort | tr '\n' ' ')
  files_b=$(cd "$d/b" && ls | grep -v -x -e run.log -e '.*\.canon' | sort | tr '\n' ' ')
  if [ "$files_c" = "$files_b" ]; then rec "$c" "$t" files SAME
  else rec "$c" "$t" files "DIFF (candidate: $files_c; baseline: $files_b)"; fi
  if [ "$rc_b" = 0 ] && [ "$(wc -l < "$d/b/tags.tsv" 2>/dev/null || echo 0)" -le 1 ]; then
    rec "$c" "$t" tags.tsv "EMPTY (the baseline wrote no tag rows; the comparison would prove nothing)"
  fi
  for f in $files_b; do
    [ -f "$d/c/$f" ] || continue
    "$PY" "$CANON" "$d/c/$f" "$CV" "$CO" > "$d/c/$f.canon" || { rec "$c" "$t" "$f" "ERROR (canon failed on candidate)"; continue; }
    "$PY" "$CANON" "$d/b/$f" "$BV" "$BO" > "$d/b/$f.canon" || { rec "$c" "$t" "$f" "ERROR (canon failed on baseline)"; continue; }
    # A spectra export records every option given; drop those --candidate-args added (and only those).
    # Both sides go through the same filter, so line endings stay comparable.
    if [ -n "$re" ]; then
      case $f in *.mzML) for sd in c b; do
                           grep -v -E "<userParam name=\"parameter: ($re)\"" "$d/$sd/$f.canon" > "$d/$sd/$f.canon2"
                           mv "$d/$sd/$f.canon2" "$d/$sd/$f.canon"
                         done ;; esac
    fi
    if cmp -s "$d/c/$f.canon" "$d/b/$f.canon"; then rec "$c" "$t" "$f" SAME
    elif [ "$f" = label.tsv ] && { [ "$CAND_ARGS" != auto ] || bc_pre112; } \
         && n=$(label_prefix "$d/b/$f.canon" "$d/c/$f.canon"); then
      rec "$c" "$t" "$f" "PREFIX (the baseline's rows, then $n label_call rows)"
    elif [ "$f" = qc.tsv ] && n=$(qc_up "$d/b/$f.canon" "$d/c/$f.canon"); then
      read -r qn qb qcv <<< "$n"
      rec "$c" "$t" "$f" "PREFIX (the baseline's qc_version $qb rows as $qcv, then the $qn rows of the later versions)"
    elif n=$(bc_appended_file "$f" "$d/b/$f.canon" "$d/c/$f.canon"); then
      rec "$c" "$t" "$f" "PREFIX ($n)"
    elif [ "$f" = delta.tsv ] && [ "$CAND_ARGS" = auto ] && bc_legacy && n=$(bc_columns "$d/b/$f.canon" "$d/c/$f.canon"); then
      rec "$c" "$t" "$f" "PREFIX (columns: the baseline's ${n% *} are the candidate's first of ${n#* }, 1.15.2 appended the rest)"
    elif [ "$f" = glyco.tsv ] && [ "$CAND_ARGS" = auto ] && bc_legacy; then
      rec "$c" "$t" "$f" "INFO (not compared: baseline $BV predates 1.16.0's HexNAc rule for -glyco_out)"
    else rec "$c" "$t" "$f" DIFF; showdiff "$d/b/$f.canon" "$d/c/$f.canon"; fi
  done
}

echo "baseline_identity: $LABEL; candidate $CV ($CAND), baseline $BV ($BASE); cases: $CASES; threads: $THREADS"
for c in $CASES; do
  if [ "$c" = interface ]; then run_interface; continue; fi
  for t in $THREADS; do run_case "$c" "$t"; done
done
echo "baseline_identity: $LABEL: $((nsame + nadded + nprefix)) comparisons passed ($nsame SAME, $nadded ADDED, $nprefix PREFIX), $nfail different (report $REPORT)"
# Nothing compared (an empty --threads or --cases) proves nothing.
[ $((nsame + nadded + nprefix + nfail)) -gt 0 ] || { echo "baseline_identity: $LABEL: no comparison ran" >&2; exit 1; }
[ $nfail = 0 ]
