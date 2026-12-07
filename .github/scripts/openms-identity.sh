#!/usr/bin/env bash
# openms-identity.sh record LEG ROLE COMPILER | check DIR LEG...
#
#   record  the identity of the build environment for leg LEG in role ROLE
#           (build: the job whose CLI ships; empty or test: the job ctest ran
#           in): sha256 of the tree digest of ./openms-install (det-tar.py
#           digest), the compiler's version line COMPILER, the resolved conda
#           environment (the sha256 of its explicit package list with md5s:
#           "$MAMBA_EXE" list -p "$CONDA_PREFIX" --explicit --md5, its package
#           URL lines only, sorted: the header line names the environment's
#           path, which differs between runners of one machine) and
#           the pinned .NET runtime (DOTNET_RUNTIME_VERSION). Writes openms-identity/LEG-ROLE.txt and
#           identity= to GITHUB_OUTPUT, and prints the install's pin line.
#   check   every LEG has DIR/LEG-build.txt and DIR/LEG-test.txt with the
#           same identity: the shipped CLI was built against the OpenMS and
#           the compiler the tests ran with. Exit 1 otherwise.
set -euo pipefail
PY=
for p in python3 python; do
  "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null && { PY=$p; break; }
done
[ -n "$PY" ] || { echo "::error::no Python 3"; exit 1; }
sha() { "$PY" -c 'import hashlib, sys; print(hashlib.sha256(sys.argv[1].encode()).hexdigest())' "$1"; }
val() { sed -n "s/^$2=//p" "$1" | head -1; }

case "${1:-}" in
record)
  leg=$2 role=${3:-test} cxx=${4:-}
  [[ "$leg" =~ ^[A-Za-z0-9._-]+$ && "$role" =~ ^(build|test)$ ]] || { echo "::error::odd leg/role: $leg $role"; exit 1; }
  [ -n "$cxx" ] || { echo "::error::no compiler version line"; exit 1; }
  tree=$("$PY" "$(dirname "$0")/det-tar.py" digest openms-install)
  MAMBA_EXE=${MAMBA_EXE:-$(command -v micromamba || true)}
  [ -n "$MAMBA_EXE" ] && [ -n "${CONDA_PREFIX:-}" ] || { echo "::error::no micromamba/CONDA_PREFIX: not in the conda environment"; exit 1; }
  envlist=$("$MAMBA_EXE" list -p "$CONDA_PREFIX" --explicit --md5 | tr -d '\r' | grep -E '^[a-z][a-z0-9+.-]*://' | LC_ALL=C sort)
  [ -n "$envlist" ] || { echo "::error::the conda environment lists no packages"; exit 1; }
  envh=$(sha "$envlist")
  dn=${DOTNET_RUNTIME_VERSION:?DOTNET_RUNTIME_VERSION}
  id=$(sha "$tree $cxx $envh $dn")
  mkdir -p openms-identity
  printf 'leg=%s\nrole=%s\nidentity=%s\ntree=%s\ncompiler=%s\nenv=%s\ndotnet=%s\nkey=%s\n' "$leg" "$role" "$id" "$tree" "$cxx" "$envh" "$dn" "${KEY:-}" \
    > "openms-identity/$leg-$role.txt"
  printf '%s\n' "$envlist" > "openms-identity/$leg-$role.env.txt"
  echo "identity=$id" >> "${GITHUB_OUTPUT:-/dev/null}"
  cat "openms-identity/$leg-$role.txt"
  echo "- OpenMS identity $leg/$role: \`$id\` (compiler: $cxx; pin line: \`$tree  ${KEY:-?}\`)" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  ;;
check)
  dir=$2; shift 2
  [ $# -gt 0 ] || { echo "::error::no legs to check"; exit 1; }
  bad=0
  for leg in "$@"; do
    b="$dir/$leg-build.txt" t="$dir/$leg-test.txt"
    if [ ! -s "$b" ] || [ ! -s "$t" ]; then
      echo "::error::$leg: no OpenMS identity of its $([ -s "$b" ] && echo test || echo build) job"; bad=1; continue
    fi
    ib=$(val "$b" identity) it=$(val "$t" identity)
    if [ -z "$ib" ] || [ "$ib" != "$it" ]; then
      echo "::error::$leg: the shipped CLI's build environment ($ib) is not the tested one ($it)"
      for k in tree compiler env dotnet; do
        [ "$(val "$b" $k)" = "$(val "$t" $k)" ] || echo "::error::$leg: $k differs: build '$(val "$b" $k)', test '$(val "$t" $k)'"
      done
      bad=1
    else
      echo "$leg: build and test share OpenMS identity $ib"
    fi
  done
  exit $bad
  ;;
*) echo "usage: openms-identity.sh record LEG ROLE COMPILER | check DIR LEG..." >&2; exit 2 ;;
esac
