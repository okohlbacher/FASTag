#!/usr/bin/env bash
# macos-local-rpaths.sh DIR PREFIX [ROOT...]
#
# An audit: every Mach-O file under DIR loads its @rpath libraries from this
# job's own directories only. An LC_RPATH that is absolute and lies outside
# PREFIX (the job's conda environment) and every ROOT (the job's workspace, ...)
# belongs to another machine or another runner: each one is named, and the
# script exits 1, as it does when DIR holds no Mach-O file at all. It never
# changes a file.
#
# Why (doc/CI.md "Two runners", 2026-12-08): the macOS OpenMS install is built
# on the Studio's runner mac-studio. Until the pin efc0382897 its
# libOpenMS*.dylib searched
# ~/gh-runners/FASTag.noindex/home/micromamba/envs/fastag/lib FIRST. The test
# runner mac-studio-test is the same macOS user and can read that directory:
# whenever a build job had its environment there, the test job's FASTag loaded
# libxml2, libcurl, ... from the BUILD runner's environment, and a FASTag that
# started while that runner's micromamba was linking (copy, prefix patch, ad-hoc
# re-sign) libxml2.16.dylib was killed by the kernel: "Code Signature Invalid",
# CODESIGNING "Invalid Page" in the patched page of libxml2 (ci.yml 47864155360,
# 47990606208). #340 rewrote such rpaths in the test jobs; since the pin
# efc0382897 build-openms.sh makes the install relocatable (only @loader_path/,
# no absolute LC_RPATH), 1.22.0 shipped with it, and the rewrite is gone
# (2026-12-09). This audit stays: a pinned install that searches another
# runner's directories fails the test job instead of loading from there.
#
# Tool: Apple's otool from /usr/bin (the activated conda environment ships
# cctools, whose behaviour is not this script's contract); RPATHS_OTOOL
# overrides it (tests). Not OTOOL: conda's cctools activation exports it,
# naming its own arm64-apple-darwin20.0.0-otool (the first CI run of #340 met
# exactly that).
set -euo pipefail

[ $# -ge 2 ] || { echo "usage: macos-local-rpaths.sh DIR PREFIX [ROOT...]" >&2; exit 2; }
dir=$1 prefix=${2%/}; shift 2
[ -d "$dir" ] || { echo "::error::macos-local-rpaths: no directory $dir"; exit 1; }
[ -n "$prefix" ] && [ -d "$prefix/lib" ] || { echo "::error::macos-local-rpaths: no $prefix/lib (the conda environment)"; exit 1; }
OT=${RPATHS_OTOOL:-/usr/bin/otool}
[ -x "$OT" ] || { echo "::error::macos-local-rpaths: no $OT"; exit 1; }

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
  # otool's own failure fails the script (never "no rpaths").
  local l
  l=$("$OT" -l "$1") || { echo "::error::otool -l failed on $1" >&2; return 1; }
  printf '%s\n' "$l" | awk '
    $1 == "cmd" { r = ($2 == "LC_RPATH"); next }
    r && $1 == "path" { sub(/^[ \t]*path /, ""); sub(/ \(offset [0-9]+\)$/, ""); print; r = 0 }'
}

is_macho() {
  # Thin Mach-O (feedfacf, cffaedfe, feedface, cefaedfe): 0. A fat file
  # (cafebabe, bebafeca, cafebabf, bfbafeca): 2 -- otool -l shows one slice and
  # the slices' rpaths may differ, so it is refused, never half-checked (the
  # OpenMS install is thin arm64). cafebabe is also a Java class's magic: a fat
  # file's second word (its number of architectures) is below 32, a class
  # file's major version is 45+. Anything else: 1.
  local m
  m=$(od -An -tx1 -N8 "$1" | tr -d ' \n') || { echo "::error::cannot read $1" >&2; exit 1; }
  case "$m" in
    cffaedfe*|feedfacf*|cefaedfe*|feedface*) return 0 ;;
    cafebab[ef]0000000[1-9a-f]|cafebab[ef]0000001[0-9a-f]|bebafeca*|bfbafeca*) return 2 ;;
  esac
  return 1
}

# find's own failure (an unreadable folder) fails the script.
flist=$(mktemp)
trap 'rm -f "$flist"' EXIT
find "$dir" -type f -print0 > "$flist" || { echo "::error::find failed under $dir"; exit 1; }
foreign=0 files=0
while IFS= read -r -d '' f; do
  st=0; is_macho "$f" || st=$?
  [ "$st" = 1 ] && continue
  [ "$st" = 2 ] && { echo "::error::$f is a fat Mach-O: not supported (one slice's rpaths would be checked)"; exit 1; }
  files=$((files + 1))
  rl=$(rpaths "$f") || exit 1
  while IFS= read -r p; do
    [ -n "$p" ] || continue
    own "$p" && continue
    echo "::error::$f searches $p (another runner's or machine's directory)"
    foreign=$((foreign + 1))
  done <<<"$rl"
done < "$flist"

[ "$foreign" = 0 ] || { echo "::error::$foreign foreign LC_RPATH(s) under $dir"; exit 1; }
# Nothing to audit is a broken install or a wrong DIR, never a pass (as build-openms.sh).
[ "$files" -gt 0 ] || { echo "::error::macos-local-rpaths: no Mach-O file under $dir"; exit 1; }
echo "macos-local-rpaths: $files Mach-O file(s) under $dir, every LC_RPATH this job's own"
