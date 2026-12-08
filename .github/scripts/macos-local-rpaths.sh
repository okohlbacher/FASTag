#!/usr/bin/env bash
# macos-local-rpaths.sh [--check] DIR PREFIX [ROOT...]
#
# Every Mach-O file under DIR loads its @rpath libraries from this job's own
# directories only. An LC_RPATH that is absolute and lies outside PREFIX (the
# job's conda environment) and every ROOT (the job's workspace, ...) belongs to
# another machine or another runner:
#   - a conda environment's lib directory (.../envs/<name>/lib) is replaced, at
#     its place in the search order, by PREFIX/lib (removed when PREFIX/lib is
#     already in the list);
#   - any other is removed.
# A changed file is re-signed ad hoc (install_name_tool voids the signature;
# arm64 runs nothing unsigned) and verified. Afterwards no Mach-O under DIR may
# keep a foreign absolute LC_RPATH (exit 1 otherwise). --check only verifies.
#
# Why (doc/CI.md "Two runners", 2026-12-08): the pinned macOS OpenMS install is
# built on the Studio's runner mac-studio, so libOpenMS*.dylib search
# ~/gh-runners/FASTag.noindex/home/micromamba/envs/fastag/lib FIRST. The test
# runner mac-studio-test is the same macOS user and can read that directory:
# whenever a build job had its environment there, the test job's FASTag loaded
# libxml2, libcurl, ... from the BUILD runner's environment, and a FASTag that
# started while that runner's micromamba was linking (copy, prefix patch, ad-hoc
# re-sign) libxml2.16.dylib was killed by the kernel: "Code Signature Invalid",
# CODESIGNING "Invalid Page" in the patched page of libxml2 (ci.yml 47864155360,
# 47990606208).
#
# Tools: Apple's, from /usr/bin (the activated conda environment ships cctools
# and sigtool's codesign, whose behaviour is not this script's contract);
# INSTALL_NAME_TOOL, OTOOL, CODESIGN override them. Each change is printed and
# listed in the job summary: the OpenMS identity (recorded before this runs)
# describes the pinned bytes, this step changes only LC_RPATHs and the ad-hoc
# signature of the files it names.
set -euo pipefail

check_only=0
if [ "${1:-}" = --check ]; then check_only=1; shift; fi
[ $# -ge 2 ] || { echo "usage: macos-local-rpaths.sh [--check] DIR PREFIX [ROOT...]" >&2; exit 2; }
dir=$1 prefix=${2%/}; shift 2
[ -d "$dir" ] || { echo "::error::macos-local-rpaths: no directory $dir"; exit 1; }
[ -n "$prefix" ] && [ -d "$prefix/lib" ] || { echo "::error::macos-local-rpaths: no $prefix/lib (the conda environment)"; exit 1; }
INT=${INSTALL_NAME_TOOL:-/usr/bin/install_name_tool}
OT=${OTOOL:-/usr/bin/otool}
CS=${CODESIGN:-/usr/bin/codesign}
for t in "$INT" "$OT" "$CS"; do
  [ -x "$t" ] || { echo "::error::macos-local-rpaths: no $t"; exit 1; }
done

# The roots this job owns, as given and physically resolved (/var vs /private/var).
roots=()
for r in "$prefix" "$@"; do
  r=${r%/}
  [ -n "$r" ] || continue
  roots+=("$r")
  [ -d "$r" ] && roots+=("$(cd "$r" && pwd -P)")
done

own() {
  local p=$1 r
  case "$p" in
    @*) return 0 ;;   # @loader_path, @executable_path, @rpath: relative to the image
    */../*|*/..|*/./*|*/.) return 1 ;;   # not normalized: never taken as inside a root
    /*) ;;
    *) return 0 ;;    # relative to the process's working directory: not another runner's
  esac
  for r in "${roots[@]}"; do
    [ "$p" = "$r" ] && return 0
    case "$p" in "$r"/*) return 0 ;; esac
  done
  return 1
}

rpaths() {
  # "path <p> (offset N)" after each "cmd LC_RPATH"; <p> may hold spaces.
  "$OT" -l "$1" | awk '
    $1 == "cmd" { r = ($2 == "LC_RPATH"); next }
    r && $1 == "path" { sub(/^[ \t]*path /, ""); sub(/ \(offset [0-9]+\)$/, ""); print; r = 0 }'
}

is_macho() {
  # 64-bit Mach-O (feedfacf, cffaedfe) or a fat file (cafebabe, bebafeca);
  # cafebabe is also a Java class's magic: a fat file's second word (its
  # number of architectures) is below 32, a class file's major version is 45+.
  local m
  m=$(od -An -tx1 -N8 "$1" 2>/dev/null | tr -d ' \n')
  case "$m" in
    cffaedfe*|feedfacf*|cefaedfe*|feedface*) return 0 ;;
    cafebabe0000000[1-9a-f]|cafebabe0000001[0-9a-f]|bebafeca*) return 0 ;;
  esac
  return 1
}

changed=0 files=0
while IFS= read -r -d '' f; do
  is_macho "$f" || continue
  files=$((files + 1))
  list=()
  while IFS= read -r p; do list+=("$p"); done < <(rpaths "$f")
  [ ${#list[@]} -gt 0 ] || continue
  args=() have_lib=0 notes=()
  for p in "${list[@]}"; do [ "${p%/}" = "$prefix/lib" ] && have_lib=1; done
  for p in "${list[@]}"; do
    own "$p" && continue
    if [ "$check_only" = 1 ]; then
      echo "::error::$f searches $p (another runner's or machine's directory)"
      changed=$((changed + 1)); continue
    fi
    case "${p%/}" in
      */envs/*/lib)
        if [ "$have_lib" = 0 ]; then
          args+=(-rpath "$p" "$prefix/lib"); have_lib=1; notes+=("$p -> $prefix/lib")
        else
          args+=(-delete_rpath "$p"); notes+=("$p removed")
        fi ;;
      *) args+=(-delete_rpath "$p"); notes+=("$p removed") ;;
    esac
  done
  [ ${#args[@]} -gt 0 ] || continue
  # install_name_tool warns that the edit voids the signature; it is re-signed below.
  if ! out=$("$INT" "${args[@]}" "$f" 2>&1); then
    printf '%s\n' "$out"; echo "::error::install_name_tool failed on $f"; exit 1
  fi
  printf '%s\n' "$out" | grep -v -e 'invalidate the code signature' -e '^$' || true
  "$CS" --force --sign - "$f"
  "$CS" --verify "$f"
  changed=$((changed + 1))
  for n in "${notes[@]}"; do
    echo "${f#"$dir"/}: $n"
    echo "- \`${f#"$dir"/}\`: \`$n\`" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  done
done < <(find "$dir" -type f -print0)

if [ "$check_only" = 1 ]; then
  [ "$changed" = 0 ] || { echo "::error::$changed foreign LC_RPATH(s) under $dir"; exit 1; }
  echo "macos-local-rpaths: $files Mach-O file(s) under $dir, every LC_RPATH this job's own"
  exit 0
fi
echo "macos-local-rpaths: $changed of $files Mach-O file(s) under $dir changed"
# Nothing foreign may remain.
bash "$0" --check "$dir" "$prefix" "$@"
