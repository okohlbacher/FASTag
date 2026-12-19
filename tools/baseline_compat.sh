# Sourced (bash 3.2 and later), never run: what a test or tools/baseline_identity.sh gives a candidate FASTag and
# a baseline FASTag (FASTAG_BASELINE_BIN) so that both make the same run (#178).
#
# A baseline release can predate an option whose default changed what a run writes. A binary without the
# option behaves as the candidate does at the option's legacy value, so:
#   - the candidate's compared runs get the legacy value of every such option they do not give themselves;
#   - the baseline's arguments lose such an option, which the test may give only at its legacy value;
#   - any other option the baseline does not list cannot be compared: an error, not a silent drop.
#
# The default changes since 1.11.0, checked on node kim (2026-11-30) against the 1.11.0, 1.16.0 and 1.16.6
# releases:
#   option (1.21 spelling)       legacy value          release   applies when
#   -complement_window           0.02Da                1.12.0    always (1.11 had the fixed 0.02 Da window only; the
#                                                                complement options of 1.12 to 1.20 count as the option)
#   -uniform_tolerance           given (a flag)        1.15.5    always (-tolerance_by_analyzer off until 1.20)
#   -keep_subsumed_tags          given (a flag)        1.16.0    always (-subsume_tags off until 1.20)
#   -extension_da_stop           not given (a flag)    after 1.19.0  always (changes only -extension runs at a Da
#                                                                tolerance; #151; -extension_da_stop off in 1.20)
#   -alkylation_alias_needs_database  given (a flag)   1.21.3    with -alkylation_out (the alias budget, the default
#                                                                since 1.21.3, changes only that report; until 1.21
#                                                                -alkylation_alias_budget 0, its default; without
#                                                                the report the flag would only add a warning)
#   -extension_ppm_greedy        given (a flag)        1.26.0    unless the run gives -extension_ppm_stop (changes
#                                                                only -extension runs at a ppm tolerance; the ppm
#                                                                stop, opt-in -extension_ppm_stop in 1.25.0, is the
#                                                                default since 1.26.0; a 1.25.0 run with
#                                                                -extension_ppm_stop is the candidate's default run,
#                                                                and the candidate refuses both flags together)
#   The CI score pin and the node gate compare against 1.25.0 since 2026-12-18 (1.22.0 from 2026-12-09, 1.21.3
#   from 2026-12-07): that baseline lists every option above except -extension_ppm_greedy, so until they move to
#   1.26.0 BC_LACK holds that one row and the candidate's compared runs get -extension_ppm_greedy (the extension of
#   1.25.0); every other default is the candidate's own (the alias budget included). No default changed from 1.22.0
#   to 1.25.0 (1.25.0 added -extension_ppm_stop, off by default). The other rows act only for an explicitly older
#   baseline (FASTAG_BASELINE_BIN / FASTAG_SCORE_BASELINE_BIN set to one). So do the appended-columns rules below
#   (bc_appended_file, bc_digest_appended): 1.22.0 and later write 1.21.6's -delta_out columns and -delta_counts_out
#   keys themselves.
# A baseline "lacks" such an option when it lists neither its 1.21 name nor its 1.20 one; a 1.20 baseline gets the
# 1.20 spelling of what the candidate's arguments give (bc_translate).
# plus 1.15.5 change A: under -fragment_tolerance_unit Da with no complement option the window is measured
# (auto); a baseline with -complement_tolerance_unit but without -tolerance_by_analyzer (1.12.0 to 1.15.4) used
# the fixed 0.02 Da window, which "-complement_window 0.02Da" restores. On Ecoli_MS2_small.mzML at
# -tag_length 4 -extension 1 -fragment_tolerance 0.3 Da the 1.16.6 candidate at these legacy values (and
# -gaps_da on) wrote 1.11.0's tags byte for byte; without any one of them it did not.
# 1.21 removed -gaps_da (default off since 1.16.6): a candidate cannot tag gaps at a Da tolerance, and a baseline
# older than 1.16.6 always does, so Da runs (including MS2 tagged at Da by analyzer) can no longer be compared
# against a baseline older than 1.16.6.
# 1.21 removed -shortlist_defaults and the implicit shortlist recipe it switched (default since 1.15.4): a 1.21
# candidate's shortlist run without -preset db_reduction is at the plain defaults, so a baseline of 1.15.4 to 1.20
# gets -shortlist_defaults plain (bc_translate); one older than 1.15.4 had no recipe.
# Changes no option restores (the files are compared as the tests say): -delta_out appended columns from
# 1.15.2 on (compare the baseline's columns: bc_columns), and -glyco_out counts HexNAc fragment ions only with
# HexNAc 204.087 from 1.16.0 on (not comparable against an older baseline).
#
#   bc_init CAND BASE   reads both --helphelp; sets BC_LACK (the rows above whose option CAND lists and BASE does
#                       not, as "option value applies"), BC_NOTE (a one-line summary). Returns 2 when either
#                       binary lists no options (a wrapper that cut its help: no guess).
#   bc_extra ARGS...    the options (one word per line) the candidate's run with ARGS must add
#   bc_base ARGS...     ARGS (one word per line) for the baseline; returns 1, with the reason on stderr, when
#                       ARGS give an option the baseline cannot take. A 1.21 spelling the baseline predates is
#                       written in its 1.20 spelling first (bc_translate: -columns, -tag_length with several
#                       lengths, -subsample, -complement_window, -recon_fasta <shipped name>, the report paths
#                       -glyco_out/-species_out/-census_out/-census_summary_out as switches, -shortlist_gapped
#                       recipe|on|off, -preset <name> from data/cli/presets.tsv, -shortlist_defaults plain
#                       for a shortlist run of a baseline that has the recipe, and the renames and flags of 1.21:
#                       -progress_events, -precursor_isotope_errors, -fasta_min_length, -species_min_length,
#                       -db_orientation, -uniform_tolerance, -keep_subsumed_tags, -extension_da_stop;
#                       BC_RUN_DIR: the folder the candidate runs in, default .)
#   bc_read NAME        reads stdin, one word per line, into the array NAME (bash 3.2 has no mapfile)
#   bc_extra_into NAME ARGS... / bc_base_into NAME ARGS...
#                       the same into the array NAME; bc_base_into returns 1 when bc_base does
#   bc_legacy           0 (true) when the baseline predates 1.16.0 (lacks -subsume_tags and -keep_subsumed_tags):
#                       option descriptions
#                       of 1.15.x changed since by design, so its --help/CTD/INI are not compared, and neither
#                       is -glyco_out
#   bc_columns BASE CAND  0 when BASE has fewer tab-separated columns than CAND and every line of BASE is the
#                       line of CAND cut to BASE's columns (an appended-columns report; line-end CRs ignored);
#                       prints "<base columns> <cand columns>". Callers use it only when bc_legacy holds.
#   bc_delta122 BASE CAND  0 when BASE is a 1.16-1.21 -delta_out (16 columns) and CAND that table with exactly the
#                       five columns 1.21.6 appended (composition, composition_error, family, isotope_of,
#                       isotope_spectra; #314-#316): every line of CAND has 21 fields and cut to 16 is BASE's line
#                       (line-end CRs ignored). Any baseline age; the rest of the file is compared by the caller.
#   bc_delta_counts122 BASE CAND  0 when BASE (a 1.21 -delta_counts_out) is a byte prefix of CAND and the rest
#                       starts with 1.21.6's fixed keys, in order, and ends with its check_* rows, all ok.
#   bc_appended_file NAME BASE CAND  0 when NAME is a -delta_out table (delta.tsv, *.delta.tsv) and bc_delta122
#                       BASE CAND holds, or a -delta_counts_out table (delta_counts.tsv, *.delta_counts.tsv) and
#                       bc_delta_counts122 does; prints what was appended (the PREFIX text of
#                       tools/baseline_identity.sh). The one appended-columns rule of the harness and the node gates.
#   bc_digest_appended REF_DIGEST CAND_DIGEST CAND_DIR REF_OUT_DIR...  the node gates' appended-columns rule
#                       (/ceph fastag-gate/gate.sh since 2026-12-08, tools/gate_new_cases.sh): prints CAND_DIGEST
#                       with each line "file F S" whose S differs from REF_DIGEST's "file F R" written as "file F R"
#                       when bc_appended_file F accepts CAND_DIR/F against the reference's own output: the first
#                       REF_OUT_DIR/F whose sha256 is R (a kept output that is not the digested file is never
#                       used). F must be a basename, CAND_DIR/F's sha256 must be S and it must hold no CR byte; a
#                       digest of masked bytes (gate_new_cases.sh) whose masking changed F matches neither raw
#                       file, so such a line stays different (fails closed). One line "appended F (<reference file>): <what>" per accepted file goes to stderr;
#                       every other line is printed unchanged, so the caller compares the result with REF_DIGEST
#                       as it would the digest itself. Returns 0 (1 when CAND_DIGEST cannot be read).
#   bc_lacked_re        the options of BC_LACK as an ERE alternation (for masking -out_spectra provenance)
#   bc_pre112           0 when the baseline predates 1.12.0 (lacks -complement_tolerance_unit and -complement_window):
#                       no label_call rows
# Arguments pass one word per line: a word with a newline, or a trailing empty word, does not survive (no test
# compares such an argument). -ini is refused against a baseline that lacks a table option.
# BC_TABLE columns: the option (1.21 name), its legacy value ("flag": the flag given; "unset": the flag not given),
# its name until 1.20 ("-": the same), when it applies (always; shortlist: with a shortlist output; alkylation: with
# -alkylation_out; noppmstop: unless the run gives -extension_ppm_stop).
BC_TABLE='complement_window 0.02Da - always
uniform_tolerance flag tolerance_by_analyzer always
keep_subsumed_tags flag subsume_tags always
extension_da_stop unset - always
alkylation_alias_needs_database flag - alkylation
extension_ppm_greedy flag - noppmstop'
BC_LACK=() BC_NOTE="" BC_BASE_HELP=""
# The -preset table (1.21) of the source tree this file belongs to; FASTAG_PRESETS_TSV overrides it.
BC_PRESETS=${FASTAG_PRESETS_TSV:-$(CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)/data/cli/presets.tsv}

# bc_lists HELP NAME: HELP has the option row of -NAME (NAME taken literally; a name that is not [a-z][a-z0-9_]*
# is never listed).
bc_lists() {
  case $2 in ''|[!a-z]*|*[!a-z0-9_]*) return 1 ;; esac
  printf '%s\n' "$1" | grep -qE -- "^ +-$2 "
}

# bc_takes_value HELP NAME: the option row of -NAME has a value (<...>): not a flag.
bc_takes_value() { bc_lists "$1" "$2" && printf '%s\n' "$1" | grep -qE -- "^ +-$2 +<"; }

bc_init() {
  local hc hb opt val old when
  BC_LACK=() BC_NOTE=""
  hc=$("$1" --helphelp 2>&1 | tr -d '\r') hb=$("$2" --helphelp 2>&1 | tr -d '\r')
  bc_lists "$hc" in && bc_lists "$hb" in || { echo "baseline_compat: --helphelp lists no options" >&2; return 2; }
  BC_BASE_HELP=$hb
  while read -r opt val old when; do
    [ -n "$opt" ] || continue
    # -complement_window (1.21) was -complement_tolerance_unit and its two values from 1.12.0 on (bc_translate).
    [ "$opt" = complement_window ] && bc_lists "$hb" complement_tolerance_unit && continue
    # a 1.20 baseline has the option under its old name (bc_translate writes it so)
    [ "$old" != - ] && bc_lists "$hb" "$old" && continue
    bc_lists "$hc" "$opt" && ! bc_lists "$hb" "$opt" && BC_LACK+=("$opt $val $when")
  done <<EOF
$BC_TABLE
EOF
  local r
  if [ ${#BC_LACK[@]} -gt 0 ]; then
    BC_NOTE="the baseline lacks"
    for r in "${BC_LACK[@]}"; do set -- $r; BC_NOTE="$BC_NOTE -$1 (legacy $2)"; done
  fi
  return 0
}

bc_gives() {  # bc_gives OPT ARGS...: ARGS give -OPT (or --OPT: OpenMS takes both)
  local o=$1 a; shift
  for a in "$@"; do [ "$a" = "-$o" ] || [ "$a" = "--$o" ] && return 0; done
  return 1
}

bc_extra() {
  local r opt val when
  for r in ${BC_LACK[@]+"${BC_LACK[@]}"}; do
    set -f; set -- $r "$@"; set +f
    opt=$1 val=$2 when=$3; shift 3
    bc_gives "$opt" "$@" && continue
    if [ "$when" = shortlist ]; then
      bc_gives shortlist_out "$@" || bc_gives fasta_out "$@" || bc_gives search_config_out "$@" || continue
    fi
    if [ "$when" = alkylation ]; then bc_gives alkylation_out "$@" || continue; fi
    if [ "$when" = noppmstop ]; then bc_gives extension_ppm_stop "$@" && continue; fi
    case $val in
      flag) printf '%s\n' "-$opt" ;;
      unset) ;;
      *) printf '%s\n' "-$opt" "$val" ;;
    esac
  done
  # 1.15.5 change A (above): a baseline with -complement_tolerance_unit and without -tolerance_by_analyzer, a run
  # at -fragment_tolerance_unit Da (the only one the measured window applies to; -tolerance_by_analyzer is off
  # for such a baseline, so no ion-trap spectrum moves to Da by itself). An -ini is not read.
  if bc_lacks uniform_tolerance && ! bc_lacks complement_window && bc_at_da "$@" \
     && ! bc_gives complement_window "$@"; then
    printf '%s\n' -complement_window 0.02Da
  fi
}

bc_at_da() {  # ARGS give -fragment_tolerance_unit Da (the last one counts)
  local a u="" next=0
  for a in "$@"; do [ $next = 1 ] && u=$a; next=0; [ "$a" = -fragment_tolerance_unit ] && next=1; done
  [ "$u" = Da ]
}

bc_lacks() { local r; for r in ${BC_LACK[@]+"${BC_LACK[@]}"}; do [ "${r%% *}" = "$1" ] && return 0; done; return 1; }

bc_pre112() {
  [ -n "$BC_BASE_HELP" ] && ! bc_lists "$BC_BASE_HELP" complement_tolerance_unit && ! bc_lists "$BC_BASE_HELP" complement_window
}

bc_legacy() {
  [ -n "$BC_BASE_HELP" ] && ! bc_lists "$BC_BASE_HELP" subsume_tags && ! bc_lists "$BC_BASE_HELP" keep_subsumed_tags
}

bc_base_raw() {
  local a r v o
  while [ $# -gt 0 ]; do
    a=$1; shift
    case $a in
      -ini)
        # An INI can set what the table restores; it is not read, so it cannot be compared against such a baseline.
        [ ${#BC_LACK[@]} = 0 ] || { echo "baseline_compat: -ini cannot be compared against a baseline that lacks options of the table" >&2; return 1; }
        ;;
      -[A-Za-z-]*)
        o=${a#-}; o=${o#-}  # -name and --name (OpenMS takes both)
        if bc_lacks "$o"; then
          for r in "${BC_LACK[@]}"; do [ "${r%% *}" = "$o" ] && v=${r#* } && v=${v%% *}; done
          case $v in
            flag) continue ;;  # the flag given is the legacy behaviour
            unset) echo "baseline_compat: $a cannot be compared: the baseline lacks $a (legacy: not given)" >&2; return 1 ;;
          esac
          [ "${1-}" = "$v" ] || { echo "baseline_compat: $a ${1-} cannot be compared: the baseline lacks $a (legacy $v)" >&2; return 1; }
          shift; continue
        fi
        [ -z "$BC_BASE_HELP" ] || bc_lists "$BC_BASE_HELP" "$o" \
          || { echo "baseline_compat: the baseline does not know $a; this comparison cannot run against it" >&2; return 1; } ;;
    esac
    printf '%s\n' "$a"
  done
}

# bc_preset_expand ARGS...: ARGS with -preset <name> replaced by the preset's options (data/cli/presets.tsv) that
# ARGS do not give, as 1.21 applies them (-shortlist_gapped recipe counts as not given: it follows the preset), when
# the baseline does not list -preset. One word per line on stdout.
bc_preset_expand() {
  local a p name opt val out=() given=" " prev=""
  for a in "$@"; do
    case $a in -[a-z]*) given="$given${a#-} " ;; esac
    [ "$prev" = -shortlist_gapped ] && [ "$a" = recipe ] && given=${given/ shortlist_gapped / }
    prev=$a
  done
  while [ $# -gt 0 ]; do
    a=$1; shift
    if [ "$a" = -preset ] && ! bc_lists "$BC_BASE_HELP" preset; then
      name=${1-}; shift
      [ -r "$BC_PRESETS" ] || { echo "baseline_compat: -preset $name: cannot read $BC_PRESETS" >&2; return 1; }
      while IFS="$(printf '\t')" read -r p opt val; do
        [ "$p" = "$name" ] || continue
        case "$given" in *" $opt "*) continue ;; esac
        set -f; out+=("-$opt" $val); set +f
      done < "$BC_PRESETS"
      continue
    fi
    out+=("$a")
  done
  [ ${#out[@]} -eq 0 ] || printf '%s\n' "${out[@]}"
}

# bc_translate: the candidate's 1.21 spelling of an option as the baseline's, when the baseline predates it.
# Reads ARGS (one word per line on stdout, as bc_base). Each rule applies only when the baseline does not list the
# new option (bc_lists "$BC_BASE_HELP" new) and lists the old one(s).
bc_translate() {
  local a v out=() vals census="" sl_out="" __bc_e
  __bc_e=$(bc_preset_expand "$@") || return 1
  bc_into_ __bc_pe "$__bc_e"
  set -- ${__bc_pe[@]+"${__bc_pe[@]}"}
  while [ $# -gt 0 ]; do
    a=$1; shift
    case $a in
      -columns)
        if bc_lists "$BC_BASE_HELP" columns; then out+=("$a"); continue; fi
        while [ $# -gt 0 ] && [ "${1#-}" = "$1" ]; do out+=("-$1"); shift; done ;;
      -tag_length)
        vals=()
        while [ $# -gt 0 ] && { [ "${1#-}" = "$1" ] || case $1 in -[0-9]*) true ;; *) false ;; esac; }; do vals+=("$1"); shift; done
        if [ ${#vals[@]} -gt 1 ] && bc_lists "$BC_BASE_HELP" tag_lengths; then out+=(-tag_lengths "${vals[@]}")
        else out+=(-tag_length "${vals[@]}"); fi ;;
      -subsample)
        v=${1-}; shift
        if bc_lists "$BC_BASE_HELP" subsample; then out+=("$a" "$v"); continue; fi
        case $v in
          ''|0) ;;
          # the decimal point moved two places as text, as the CLI reads a share (src/CliValues.h)
          *%) out+=(-subsample_fraction "$(awk -v n="${v%\%}" 'BEGIN { i = n; f = ""; p = index(n, ".");
                if (p) { i = substr(n, 1, p - 1); f = substr(n, p + 1) } while (length(i) < 2) i = "0" i;
                printf "0%s.%s%s", substr(i, 1, length(i) - 2), substr(i, length(i) - 1), f }')") ;;
          *) out+=(-subsample_spectra "$v") ;;
        esac ;;
      -complement_window)
        v=${1-}; shift
        # a baseline before 1.12.0 had no complement option: bc_base_raw strips the legacy value (BC_TABLE)
        if bc_lists "$BC_BASE_HELP" complement_window || bc_lacks complement_window; then out+=("$a" "$v"); continue; fi
        case $v in
          '') ;;
          auto) out+=(-complement_tolerance_unit auto) ;;
          auto:*Da) v=${v#auto:}; out+=(-complement_tolerance_unit auto -complement_tolerance "${v%Da}") ;;
          *fragment) out+=(-complement_tolerance_unit fragment -complement_tol_factor "${v%fragment}") ;;
          *Da) out+=(-complement_tolerance_unit Da -complement_tolerance "${v%Da}") ;;
        esac ;;
      -recon_fasta)
        v=${1-}; shift
        case $v in
          # The candidate reads a shipped name relative to the folder it runs in (BC_RUN_DIR, default .); a file of
          # that name there makes it refuse the value as ambiguous (exit 6), so it is left as given and the
          # comparison fails loudly.
          human|mouse|yeast|ecoli) bc_lists "$BC_BASE_HELP" recon_proteome && ! [ -e "${BC_RUN_DIR:-.}/$v" ] && { out+=(-recon_proteome "$v"); continue; } ;;
        esac
        out+=("$a" "$v") ;;
      # 1.21 (C1): the path switches its report on ("auto": derived from -out); until 1.20 the flag did.
      -glyco_out|-species_out)
        v=${1-}; shift
        vals=${a#-}; vals=${vals%_out}  # the flag: glyco or species
        if ! bc_lists "$BC_BASE_HELP" "$vals"; then out+=("$a" "$v"); continue; fi
        out+=("-$vals")
        [ "$v" = auto ] || out+=("$a" "$v") ;;
      -census_out|-census_summary_out)
        v=${1-}; shift
        if ! bc_lists "$BC_BASE_HELP" census; then out+=("$a" "$v"); continue; fi
        [ -n "$census" ] || out+=(-census); census=1
        [ "$v" = auto ] || out+=("$a" "$v") ;;
      # 1.21 (Q12): -shortlist_gapped recipe|on|off; a flag until 1.20 (recipe: on under -preset db_reduction,
      # which bc_preset_expand already wrote as on).
      -shortlist_gapped)
        if bc_lists "$BC_BASE_HELP" preset; then out+=("$a"); continue; fi
        v=${1-}
        case $v in on) shift; out+=("$a") ;; off|recipe) shift ;; *) out+=("$a") ;; esac ;;
      # 1.21 (Q22): renames; the values follow unchanged.
      -progress_events|-precursor_isotope_errors|-fasta_min_length|-species_min_length|-db_orientation)
        case $a in
          -progress_events) v=progress ;; -precursor_isotope_errors) v=isotope_error ;;
          -fasta_min_length) v=min_filter_length ;; -species_min_length) v=species_min_len ;; *) v=orientation ;;
        esac
        if ! bc_lists "$BC_BASE_HELP" "${a#-}" && bc_lists "$BC_BASE_HELP" "$v"; then out+=("-$v"); else out+=("$a"); fi ;;
      # 1.21 (Q21): flags for -tolerance_by_analyzer off and -subsume_tags off
      -uniform_tolerance|-keep_subsumed_tags)
        [ "$a" = -uniform_tolerance ] && v=tolerance_by_analyzer || v=subsume_tags
        if ! bc_lists "$BC_BASE_HELP" "${a#-}" && bc_lists "$BC_BASE_HELP" "$v"; then out+=("-$v" off); else out+=("$a"); fi ;;
      # 1.21 (Q21): -extension_da_stop is a flag (on|off until 1.20; -gap_groups was one too, removed in 1.22.0)
      -extension_da_stop)
        if bc_takes_value "$BC_BASE_HELP" "${a#-}"; then
          case ${1-} in on|off) out+=("$a" "$1"); shift ;; *) out+=("$a" on) ;; esac
        else out+=("$a"); fi ;;
      *) out+=("$a") ;;
    esac
    case $a in -shortlist_out|-fasta_out|-search_config_out) sl_out=1 ;; esac
  done
  # 1.21 (Q20): no implicit shortlist recipe; a baseline with -shortlist_defaults (1.15.4 to 1.20) applied it.
  if [ -n "$sl_out" ] && ! bc_lists "$BC_BASE_HELP" preset && bc_lists "$BC_BASE_HELP" shortlist_defaults \
     && ! bc_gives shortlist_defaults ${out[@]+"${out[@]}"}; then
    out+=(-shortlist_defaults plain)
  fi
  [ ${#out[@]} -eq 0 ] || printf '%s\n' "${out[@]}"
}

# bc_base: ARGS in the baseline's spelling (bc_translate), then as bc_base_raw.
bc_base() {
  local __bc_t
  __bc_t=$(bc_translate "$@")
  bc_into_ __bc_tr "$__bc_t"
  bc_base_raw ${__bc_tr[@]+"${__bc_tr[@]}"}
}

bc_read() {
  local __bc_l
  eval "$1=()"
  while IFS= read -r __bc_l; do eval "$1+=(\"\$__bc_l\")"; done
}

bc_into_() {  # NAME TEXT: TEXT's lines into the array NAME; an empty TEXT is an empty array
  eval "$1=()"
  [ -n "$2" ] || return 0
  bc_read "$1" <<EOF
$2
EOF
}
bc_extra_into() { local __bc_n=$1 __bc_o; shift; __bc_o=$(bc_extra "$@"); bc_into_ "$__bc_n" "$__bc_o"; }
bc_base_into() { local __bc_n=$1 __bc_o; shift; __bc_o=$(bc_base "$@") || return 1; bc_into_ "$__bc_n" "$__bc_o"; }

# bc_cut_eq_ NB BASE CAND [NF]: 0 when CAND's first NB tab-separated columns are BASE (a CR at a line end dropped
# on both sides) and, with NF, every CAND line has NF fields. Every step reads and writes regular files and must
# succeed, and neither side may be empty: no pipe feeds cmp or awk. Two pipes into cmp (`sed .. | cut .. | cmp -s -
# <(sed ..)`) compare equal when neither delivers anything, and awk passes an empty read; both would accept
# (fail-open). Under Git for Windows' bash the same kind of compare, `diff -q <(grep ..) <(grep ..)`, once
# returned "same" for two digests that differ (gate_appended_test, #398's windows-x64 on 2026-12-18; #406).
bc_cut_eq_() {
  local t r=1
  t=$(mktemp -d "${TMPDIR:-/tmp}/fastag-bc.XXXXXX") && [ -d "$t" ] || return 1
  if sed 's/\r$//' "$2" > "$t/base" && sed 's/\r$//' "$3" > "$t/cand" && cut -f1-"$1" "$t/cand" > "$t/cut" \
     && [ -s "$t/base" ] && [ -s "$t/cut" ] \
     && { [ -z "${4-}" ] || awk -F'\t' -v n="$4" 'NF != n + 0 { bad = 1 } END { exit bad || NR == 0 }' "$t/cand"; } \
     && cmp -s "$t/base" "$t/cut"; then
    r=0
  fi
  rm -rf "$t"
  return $r
}

bc_columns() {
  local nb nc
  nb=$(head -1 "$1" | sed 's/\r$//' | awk -F'\t' '{ print NF }') nc=$(head -1 "$2" | sed 's/\r$//' | awk -F'\t' '{ print NF }')
  [ -n "$nb" ] && [ -n "$nc" ] && [ "$nb" -lt "$nc" ] || return 1
  [ "$(wc -l < "$1")" = "$(wc -l < "$2")" ] || return 1
  bc_cut_eq_ "$nb" "$1" "$2" || return 1
  echo "$nb $nc"
}

bc_delta122() {
  local h
  h=$(head -1 "$1" | sed 's/\r$//')
  [ "$h" = "$(printf 'delta\tspectra\ttop_interps\tlocalized\tresidues\tunlocalized\tunimod\tpsimod\tisotope_error\tfragment_localized\tsequence_constrained\tambiguous\tprecursor_flank\tcharge_assumed\tclass\tisobars')" ] || return 1
  [ "$(head -1 "$2" | sed 's/\r$//')" = "$h$(printf '\tcomposition\tcomposition_error\tfamily\tisotope_of\tisotope_spectra')" ] || return 1
  [ "$(wc -l < "$1")" = "$(wc -l < "$2")" ] || return 1
  bc_cut_eq_ 16 "$1" "$2" 21
}

bc_delta_counts122() {
  local nb
  nb=$(wc -c < "$1" | tr -d ' ')
  head -c "$nb" "$2" | cmp -s - "$1" || return 1
  tail -c +"$((nb + 1))" "$2" | sed 's/\r$//' | awk -F'\t' '
    BEGIN { n = split("shifted_samples labels composition_rows composition_spectra composition_ambiguous_rows composition_ambiguous_spectra isotope_variant_rows isotope_variant_spectra isotope_parent_min isotope_chance_spectra", k, " ")
            split("check_isotope_parents_are_roots check_isotope_sum check_family_sum_eq_rows check_family_sum_le_samples check_sited_le_spectra", c, " ") }
    NF != 2 { bad = 1 }
    seen[$1]++ { bad = 1 }
    $1 != "labels" && $1 !~ /^check_/ && $2 !~ /^[0-9]+$/ { bad = 1 }
    $1 ~ /_n[0-9]+$/ && $1 ~ /_n0$/ { bad = 1 }
    NR <= n && $1 != k[NR] { bad = 1 }
    NR > n && $1 !~ /^(family|credit)_.+_(spectra|sited|n[0-9]+)$/ && $1 !~ /^check_/ { bad = 1 }
    $1 ~ /^check_/ { ++nc; if ($1 != c[nc] || $2 != "ok") bad = 1 }
    END { exit bad || nc != 5 }'
}

bc_appended_file() {
  case $1 in
    delta.tsv|*.delta.tsv) bc_delta122 "$2" "$3" || return 1
      echo "columns: the baseline's 16 are the candidate's first of 21, 1.21.6 appended composition, composition_error, family, isotope_of, isotope_spectra" ;;
    delta_counts.tsv|*.delta_counts.tsv) bc_delta_counts122 "$2" "$3" || return 1
      echo "the baseline's keys, then 1.21.6's composition, isotope, family and credit keys" ;;
    *) return 1 ;;
  esac
}

# bc_crs FILE: the number of CR bytes in FILE (tr, not grep: Git for Windows' grep drops a CR before a newline)
bc_crs() { LC_ALL=C tr -dc '\r' < "$1" | wc -c | tr -d ' '; }

bc_sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

bc_digest_appended() {
  local ref=$1 cand=$2 dir=$3 l kind name sha rest want o note
  shift 3
  [ -r "$cand" ] || return 1
  while IFS= read -r l || [ -n "$l" ]; do
    read -r kind name sha rest <<< "$l"
    # A basename only; the candidate file must be the digested one and hold no CR (the gates compare bytes: the
    # CR-blind bc_delta122 alone would let a line-ending change through).
    if [ "$kind" = file ] && [ -n "$sha" ] && [ -z "$rest" ] && [ "${name#*/}" = "$name" ] && [ -f "$dir/$name" ] \
       && [ "$(bc_sha256 "$dir/$name")" = "$sha" ] && [ "$(bc_crs "$dir/$name")" = 0 ]; then
      want=$(awk -v f="$name" '$1 == "file" && $2 == f && NF == 3 { print $3; exit }' "$ref" 2>/dev/null)
      if [ -n "$want" ] && [ "$want" != "$sha" ]; then
        for o in "$@"; do
          [ -f "$o/$name" ] && [ "$(bc_sha256 "$o/$name")" = "$want" ] || continue
          if note=$(bc_appended_file "$name" "$o/$name" "$dir/$name"); then
            echo "file $name $want"; echo "appended $name ($o/$name): $note" >&2; continue 2
          fi
          break
        done
      fi
    fi
    printf '%s\n' "$l"
  done < "$cand"
}

bc_lacked_re() { local r o=""; for r in ${BC_LACK[@]+"${BC_LACK[@]}"}; do o="${o:+$o|}${r%% *}"; done; printf '%s' "$o"; }
