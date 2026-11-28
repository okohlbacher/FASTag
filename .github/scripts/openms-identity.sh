#!/usr/bin/env bash
# openms-identity.sh record LEG ROLE COMPILER | check DIR LEG...
#
#   record  the identity of ./openms-install for leg LEG in role ROLE (build:
#           the job whose CLI ships; empty or test: the job ctest ran in):
#           sha256 of its tree digest (det-tar.py digest) and the compiler's
#           version line COMPILER. Writes openms-identity/LEG-ROLE.txt and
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
  id=$(sha "$tree $cxx")
  mkdir -p openms-identity
  printf 'leg=%s\nrole=%s\nidentity=%s\ntree=%s\ncompiler=%s\nkey=%s\n' "$leg" "$role" "$id" "$tree" "$cxx" "${KEY:-}" \
    > "openms-identity/$leg-$role.txt"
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
      echo "::error::$leg: the shipped CLI's OpenMS/compiler ($ib: $(val "$b" compiler)) is not the tested one ($it: $(val "$t" compiler))"; bad=1
    else
      echo "$leg: build and test share OpenMS identity $ib"
    fi
  done
  exit $bad
  ;;
*) echo "usage: openms-identity.sh record LEG ROLE COMPILER | check DIR LEG..." >&2; exit 2 ;;
esac
