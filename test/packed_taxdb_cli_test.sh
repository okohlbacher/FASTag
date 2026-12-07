#!/usr/bin/env bash
# The packed taxonomy index (tax_k7.ftz, what the installers ship) against the
# real binaries, on a toy k=5 index built from the fixture FASTA (k=7 finds
# nothing in its few proteins):
#   - buildtaxdb --pack round-trips (it decodes and compares itself), packs
#     the same bytes twice, --unpack restores the .taxdb byte for byte, and
#     --verify accepts the right sha256 and refuses a wrong one;
#   - FASTag -species -species_call decoy -census writes the same bytes with
#     the .ftz as with the .taxdb: found in FASTAG_TAXONOMY_DIR (the bundled
#     lookup) and given as -taxdb;
#   - the cache: six FASTag processes started at once on an empty cache folder
#     (FASTAG_TAXDB_CACHE) all succeed with the same reports, and leave one
#     unpacked file and no temp file; a later run maps it ("unpacked in the
#     cache"); an unwritable cache folder falls back to decoding in memory,
#     says so, and writes the same reports;
#   - a truncated .ftz is refused (INPUT_FILE_CORRUPT, "Failed to load -taxdb"),
#     as a truncated .taxdb is.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
BUILDTAXDB="$2"
MZML="$3"     # test/fixtures/Ecoli_MS2_small.mzML
DB="$4"       # test/fixtures/Ecoli_MS2_small.fasta
TAXDIR="$5"   # data/taxonomy

fail() { echo "packed_taxdb_cli_test: FAIL: $*" >&2; exit 1; }
"$BIN" --help > /dev/null 2>&1 || { echo "packed_taxdb_cli_test: $BIN does not start; skipped"; exit 77; }
sha() { if command -v sha256sum > /dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

TMP=$(mktemp -d)
trap 'chmod -R u+w "$TMP" 2> /dev/null; rm -rf "$TMP"' EXIT
# Never the user's real cache folder.
export FASTAG_TAXDB_CACHE="$TMP/cache"

# Two toy taxa: E. coli (the fixture's proteins) and human (the same
# proteins reversed, so it has k-mers of its own).
mkdir -p "$TMP/prot"
cp "$DB" "$TMP/prot/562.fasta"
awk '/^>/ { print; next } { s = ""; for (i = length($0); i > 0; --i) s = s substr($0, i, 1); print s }' "$DB" > "$TMP/prot/9606.fasta"
"$BUILDTAXDB" "$TMP/prot" "$TMP/toy.taxdb" 5 > "$TMP/build.log" 2>&1 || { cat "$TMP/build.log" >&2; fail "buildtaxdb"; }

# ---- buildtaxdb --pack / --unpack / --verify --------------------------------
"$BUILDTAXDB" --pack "$TMP/toy.taxdb" "$TMP/toy.ftz" > "$TMP/pack.log" 2>&1 || { cat "$TMP/pack.log" >&2; fail "--pack"; }
grep -q "round trip ok" "$TMP/pack.log" || { cat "$TMP/pack.log" >&2; fail "--pack did not confirm the round trip"; }
"$BUILDTAXDB" --pack "$TMP/toy.taxdb" "$TMP/toy2.ftz" > /dev/null 2>&1 || fail "second --pack"
cmp -s "$TMP/toy.ftz" "$TMP/toy2.ftz" || fail "two packs of the same index differ"
"$BUILDTAXDB" --pack "$TMP/toy.ftz" "$TMP/toy3.ftz" > /dev/null 2>&1 || fail "--pack of a .ftz"
cmp -s "$TMP/toy.ftz" "$TMP/toy3.ftz" || fail "re-packing a .ftz changes it"
"$BUILDTAXDB" --unpack "$TMP/toy.ftz" "$TMP/back.taxdb" > "$TMP/unpack.log" 2>&1 || { cat "$TMP/unpack.log" >&2; fail "--unpack"; }
cmp -s "$TMP/toy.taxdb" "$TMP/back.taxdb" || fail "--unpack does not restore the .taxdb byte for byte"
want=$(sha "$TMP/toy.taxdb")
got=$("$BUILDTAXDB" --verify "$TMP/toy.ftz" "$want" 2> "$TMP/verify.log") || { cat "$TMP/verify.log" >&2; fail "--verify refused the right sha256"; }
[ "$got" = "$want" ] || fail "--verify printed $got, the .taxdb has $want"
"$BUILDTAXDB" --verify "$TMP/toy.ftz" 0000000000000000000000000000000000000000000000000000000000000000 > /dev/null 2>&1 \
  && fail "--verify accepted a wrong sha256"
[ "$("$BUILDTAXDB" --verify "$TMP/toy.taxdb" 2> /dev/null)" = "$want" ] || fail "--verify of the .taxdb"
[ "$(wc -c < "$TMP/toy.ftz")" -lt "$(wc -c < "$TMP/toy.taxdb")" ] || fail "the .ftz is not smaller than the .taxdb"
# The output may not be the input (the same path, a hard link, a symlink):
# refused, the input intact; and nothing is left at the output on failure.
cp "$TMP/toy.taxdb" "$TMP/alias.taxdb"
ln -f "$TMP/alias.taxdb" "$TMP/alias-hard.ftz"
aliases=("$TMP/alias.taxdb" "$TMP/alias-hard.ftz")
# Git Bash on Windows copies for `ln -s` unless symlinks are enabled: only a
# real symlink is an alias.
ln -sf "$TMP/alias.taxdb" "$TMP/alias-sym.ftz" 2> /dev/null && [ -L "$TMP/alias-sym.ftz" ] && aliases+=("$TMP/alias-sym.ftz")
for out in "${aliases[@]}"; do
  "$BUILDTAXDB" --pack "$TMP/alias.taxdb" "$out" > /dev/null 2>&1 && fail "--pack onto its own input ($out) was not refused"
  cmp -s "$TMP/alias.taxdb" "$TMP/toy.taxdb" || fail "--pack onto $out damaged the input"
done
# The staging file is this run's own: an input named like the old fixed
# staging name stays intact, an existing output is replaced (Windows too),
# and three packs of one output at once all finish with a valid file.
cp "$TMP/toy.taxdb" "$TMP/st.ftz.buildtaxdb-tmp"
"$BUILDTAXDB" --pack "$TMP/st.ftz.buildtaxdb-tmp" "$TMP/st.ftz" > /dev/null 2>&1 || fail "--pack from an input named like a staging file"
cmp -s "$TMP/st.ftz.buildtaxdb-tmp" "$TMP/toy.taxdb" || fail "--pack damaged an input named like its staging file"
"$BUILDTAXDB" --pack "$TMP/toy.taxdb" "$TMP/st.ftz" > /dev/null 2>&1 || fail "--pack onto an existing output"
cmp -s "$TMP/st.ftz" "$TMP/toy.ftz" || fail "--pack onto an existing output did not replace it"
# Five rounds of three packs at once (the Windows flake of 2026-12-07: a pack's
# rename onto two.ftz refused while another pack hashed the file it had just
# published; src/ReplaceFile.h).
for round in 1 2 3 4 5; do
  pids=()
  for j in 1 2 3; do
    "$BUILDTAXDB" --pack "$TMP/toy.taxdb" "$TMP/two.ftz" > "$TMP/two$j.log" 2>&1 & pids+=($!)
  done
  for j in 1 2 3; do
    wait "${pids[$((j - 1))]}" || { cat "$TMP/two$j.log" >&2; fail "concurrent --pack $j (round $round)"; }
  done
  cmp -s "$TMP/two.ftz" "$TMP/toy.ftz" || fail "three concurrent packs left a wrong output (round $round)"
done
[ -z "$(ls "$TMP" | grep 'buildtaxdb-[0-9]')" ] || fail "a staging file was left behind"
# The plain build is staged and renamed into place too (never written into
# the final name, which a running FASTag may have mapped): a rebuild onto an
# existing output gives the same bytes as the first build, and a hard link
# of the old file keeps the old bytes (the name was replaced, the file not
# rewritten).
printf 'not an index\n' > "$TMP/rebuilt.taxdb"
ln -f "$TMP/rebuilt.taxdb" "$TMP/rebuilt-old.taxdb"
"$BUILDTAXDB" "$TMP/prot" "$TMP/rebuilt.taxdb" 5 > "$TMP/rebuild.log" 2>&1 || { cat "$TMP/rebuild.log" >&2; fail "a rebuild onto an existing output"; }
cmp -s "$TMP/rebuilt.taxdb" "$TMP/toy.taxdb" || fail "a rebuild onto an existing output differs from the first build"
[ "$(cat "$TMP/rebuilt-old.taxdb")" = "not an index" ] || fail "the rebuild wrote into the existing file instead of replacing its name"
[ -z "$(ls "$TMP" | grep 'buildtaxdb-[0-9]')" ] || fail "the plain build left a staging file behind"
# An output that is a symlink replaces the file it points to (the link stays),
# and a replaced file keeps its permissions (POSIX), as FASTag's own outputs.
mkdir -p "$TMP/real"
printf 'old\n' > "$TMP/real/linked.taxdb"
if ln -s "real/linked.taxdb" "$TMP/link.taxdb" 2> /dev/null && [ -L "$TMP/link.taxdb" ]; then
  "$BUILDTAXDB" "$TMP/prot" "$TMP/link.taxdb" 5 > "$TMP/link.log" 2>&1 || { cat "$TMP/link.log" >&2; fail "a build onto a symlink"; }
  [ -L "$TMP/link.taxdb" ] || fail "a build onto a symlink replaced the link instead of the file it points to"
  cmp -s "$TMP/real/linked.taxdb" "$TMP/toy.taxdb" || fail "a build onto a symlink did not write the file it points to"
  [ -z "$(ls "$TMP/real" | grep 'buildtaxdb-[0-9]')" ] || fail "a build onto a symlink left a staging file"
fi
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *)
    printf 'old\n' > "$TMP/private.taxdb"
    chmod 0600 "$TMP/private.taxdb"
    "$BUILDTAXDB" "$TMP/prot" "$TMP/private.taxdb" 5 > /dev/null 2>&1 || fail "a build onto a mode-0600 output"
    mode=$(stat -c %a "$TMP/private.taxdb" 2> /dev/null || stat -f %Lp "$TMP/private.taxdb")
    [ "$mode" = 600 ] || fail "a rebuilt output has mode $mode, the file it replaced had 600"
    ;;
esac
cp "$TMP/toy.ftz" "$TMP/alias.ftz"
"$BUILDTAXDB" --unpack "$TMP/alias.ftz" "$TMP/alias.ftz" > /dev/null 2>&1 && fail "--unpack onto its own input was not refused"
cmp -s "$TMP/alias.ftz" "$TMP/toy.ftz" || fail "--unpack onto itself damaged the input"
head -c 100 "$TMP/toy.ftz" > "$TMP/broken.ftz"
"$BUILDTAXDB" --unpack "$TMP/broken.ftz" "$TMP/never.taxdb" > /dev/null 2>&1 && fail "--unpack of a broken .ftz succeeded"
[ ! -e "$TMP/never.taxdb" ] && [ ! -e "$TMP/never.taxdb.buildtaxdb-tmp" ] || fail "a failed --unpack left an output"
echo "packed_taxdb_cli_test: --pack, --unpack and --verify round-trip ($(wc -c < "$TMP/toy.taxdb") -> $(wc -c < "$TMP/toy.ftz") bytes)"

# ---- FASTag: same reports from either form ----------------------------------
for v in raw ftz; do
  mkdir -p "$TMP/tax-$v"
  cp "$TAXDIR/nodes.dmp" "$TAXDIR/names.dmp" "$TAXDIR/species_call.tsv" "$TMP/tax-$v/"
done
cp "$TMP/toy.taxdb" "$TMP/tax-raw/tax_k7.taxdb"
cp "$TMP/toy.ftz" "$TMP/tax-ftz/tax_k7.ftz"
RUN=(-in "$MZML" -species_out auto -species_call decoy -census_out auto -tag_length 5
     -fragment_tolerance 0.3 -fragment_tolerance_unit Da -threads 2)
outs="tsv species.tsv census.tsv census_summary.tsv"
for v in raw ftz; do
  FASTAG_TAXONOMY_DIR="$TMP/tax-$v" "$BIN" "${RUN[@]}" -out "$TMP/$v.tsv" > "$TMP/$v.log" 2>&1 \
    || { cat "$TMP/$v.log" >&2; fail "-species with the bundled $v index"; }
done
[ "$(wc -l < "$TMP/raw.species.tsv")" -ge 2 ] || fail "the species report is empty (construct vacuous)"
for o in $outs; do
  cmp -s "$TMP/raw.$o" "$TMP/ftz.$o" || fail "$o differs between tax_k7.taxdb and tax_k7.ftz"
done
"$BIN" "${RUN[@]}" -out "$TMP/x.tsv" -taxdb "$TMP/toy.ftz" \
  -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp" > "$TMP/x.log" 2>&1 \
  || { cat "$TMP/x.log" >&2; fail "-species with -taxdb <.ftz>"; }
cmp -s "$TMP/raw.species.tsv" "$TMP/x.species.tsv" || fail "the species report differs with -taxdb <.ftz>"
echo "packed_taxdb_cli_test: tags, species, census and census summary identical from the .taxdb and the .ftz"

# ---- precedence: a .taxdb beside the .ftz is ignored, with a warning ---------
mkdir -p "$TMP/tax-both"
cp "$TMP/tax-ftz/"* "$TMP/tax-both/"
echo "FTX2 an old, broken leftover" > "$TMP/tax-both/tax_k7.taxdb"
FASTAG_TAXONOMY_DIR="$TMP/tax-both" "$BIN" "${RUN[@]}" -out "$TMP/both.tsv" > "$TMP/both.log" 2>&1 \
  || { cat "$TMP/both.log" >&2; fail "-species with a .taxdb beside the .ftz"; }
grep -q "ignores .*tax_k7.taxdb" "$TMP/both.log" || { cat "$TMP/both.log" >&2; fail "no warning naming the ignored .taxdb"; }
cmp -s "$TMP/raw.species.tsv" "$TMP/both.species.tsv" || fail "a .taxdb beside the .ftz changed the species report"
echo "packed_taxdb_cli_test: a .taxdb beside the .ftz is ignored, with a warning"

# ---- the cache: concurrent first runs, a hit, an unwritable folder ----------
export FASTAG_TAXDB_CACHE="$TMP/race-cache"
pids=()
for i in 1 2 3 4 5 6; do
  FASTAG_TAXONOMY_DIR="$TMP/tax-ftz" "$BIN" "${RUN[@]}" -out "$TMP/race$i.tsv" > "$TMP/race$i.log" 2>&1 &
  pids+=($!)
done
for i in 1 2 3 4 5 6; do
  wait "${pids[$((i - 1))]}" || { cat "$TMP/race$i.log" >&2; fail "concurrent run $i failed"; }
  for o in $outs; do cmp -s "$TMP/raw.$o" "$TMP/race$i.$o" || fail "concurrent run $i: $o differs"; done
done
nfiles=$(find "$FASTAG_TAXDB_CACHE" -name 'tax_k7-*.taxdb' | wc -l | tr -d ' ')
ntemps=$(find "$FASTAG_TAXDB_CACHE" -name '*.tmp-*' | wc -l | tr -d ' ')
[ "$nfiles" = 1 ] && [ "$ntemps" = 0 ] || fail "concurrent runs left $nfiles cache files and $ntemps temp files"
cmp -s "$(find "$FASTAG_TAXDB_CACHE" -name 'tax_k7-*.taxdb')" "$TMP/toy.taxdb" || fail "the cache file is not the .taxdb"
nunpack=$(cat "$TMP"/race?.log | grep -c "into the cache")
[ "$nunpack" = 1 ] || fail "$nunpack concurrent runs unpacked, expected exactly one (the lock)"
FASTAG_TAXONOMY_DIR="$TMP/tax-ftz" "$BIN" "${RUN[@]}" -out "$TMP/hit.tsv" > "$TMP/hit.log" 2>&1 || { cat "$TMP/hit.log" >&2; fail "cache-hit run"; }
grep -q "unpacked in the cache" "$TMP/hit.log" || { cat "$TMP/hit.log" >&2; fail "the later run does not map the cache file"; }
cmp -s "$TMP/raw.species.tsv" "$TMP/hit.species.tsv" || fail "cache-hit run: species report differs"
echo "packed_taxdb_cli_test: 6 concurrent first runs: same reports, one cache file, exactly one unpack, later run maps it"
mkdir -p "$TMP/ro"
chmod 555 "$TMP/ro"
export FASTAG_TAXDB_CACHE="$TMP/ro/cache"
FASTAG_TAXONOMY_DIR="$TMP/tax-ftz" "$BIN" "${RUN[@]}" -out "$TMP/ro.tsv" > "$TMP/ro.log" 2>&1 || { cat "$TMP/ro.log" >&2; fail "run with an unwritable cache"; }
if [ ! -d "$TMP/ro/cache" ]; then   # root (or Windows) can write a 555 folder
  grep -q "decoded in memory" "$TMP/ro.log" || { cat "$TMP/ro.log" >&2; fail "no fallback note with an unwritable cache"; }
fi
for o in $outs; do cmp -s "$TMP/raw.$o" "$TMP/ro.$o" || fail "unwritable cache: $o differs"; done
chmod 755 "$TMP/ro"
echo "packed_taxdb_cli_test: an unwritable cache folder decodes in memory, same reports"
export FASTAG_TAXDB_CACHE="$TMP/cache"

# ---- the release gate (tools/check_taxonomy_manifest.py) ---------------------
CHECK="$(dirname "$(dirname "$TAXDIR")")/tools/check_taxonomy_manifest.py"
PY=$(command -v python3 || command -v python || true)
if [ -n "$PY" ] && [ -f "$CHECK" ]; then
  M="$TMP/toy-manifest.json"
  "$PY" - "$TMP/toy.taxdb" "$TAXDIR/nodes.dmp" "$TAXDIR/names.dmp" > "$M" <<'PYEOF'
import hashlib, json, os, sys
rec = lambda p: {"sha256": hashlib.sha256(open(p, "rb").read()).hexdigest(), "bytes": os.path.getsize(p)}
print(json.dumps({"files": {"tax_k7.taxdb": rec(sys.argv[1]), "nodes.dmp": rec(sys.argv[2]), "names.dmp": rec(sys.argv[3])}}))
PYEOF
  zpin=$(sha "$TMP/toy.ftz")
  G="$TMP/gate"; rm -rf "$G"; mkdir -p "$G"
  cp "$TAXDIR/nodes.dmp" "$TAXDIR/names.dmp" "$G/"
  cp "$TMP/toy.taxdb" "$G/tax_k7.taxdb"
  "$PY" "$CHECK" --pinned "$M" "$G" > /dev/null 2>&1 || fail "gate: a raw-only folder with the pinned .taxdb fails"
  cp "$TMP/toy.ftz" "$G/tax_k7.ftz"
  TAXDB_FTZ_SHA256="$zpin" "$PY" "$CHECK" --pinned "$M" "$G" > /dev/null 2>&1 && fail "gate: a folder with both the .ftz and the .taxdb passes"
  rm "$G/tax_k7.taxdb"
  TAXDB_FTZ_SHA256="$zpin" "$PY" "$CHECK" --pinned "$M" "$G" > /dev/null 2>&1 || fail "gate: the pinned .ftz alone fails"
  env -u TAXDB_FTZ_SHA256 "$PY" "$CHECK" --pinned "$M" "$G" > /dev/null 2>&1 && fail "gate: a .ftz passes without a pin of its bytes"
  "$PY" "$CHECK" --pinned "$M" "$G" --ftz-sha256 0000000000000000000000000000000000000000000000000000000000000000 > /dev/null 2>&1 \
    && fail "gate: a .ftz passes with another pin"
  echo "packed_taxdb_cli_test: the release gate wants the pinned .ftz alone"
else
  echo "packed_taxdb_cli_test: no python; the release-gate checks are skipped"
fi

# ---- a damaged .ftz is refused -----------------------------------------------
n=$(wc -c < "$TMP/toy.ftz")
head -c $((n - 7)) "$TMP/toy.ftz" > "$TMP/tax-ftz/tax_k7.ftz"
FASTAG_TAXONOMY_DIR="$TMP/tax-ftz" "$BIN" "${RUN[@]}" -out "$TMP/bad.tsv" > "$TMP/bad.log" 2>&1
rc=$?
[ "$rc" = 3 ] || { cat "$TMP/bad.log" >&2; fail "a truncated .ftz gave exit $rc, expected 3 (INPUT_FILE_CORRUPT)"; }
grep -q "Failed to load -taxdb" "$TMP/bad.log" || { cat "$TMP/bad.log" >&2; fail "no load error for a truncated .ftz"; }
echo "packed_taxdb_cli_test: a truncated .ftz is refused"
echo "packed_taxdb_cli_test: all checks passed"
