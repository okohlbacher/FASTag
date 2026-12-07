#!/usr/bin/env bash
# codesign-retry.sh <codesign arguments...>
#
# codesign with --timestamp asks Apple's timestamp server over the network;
# when it does not answer ("A timestamp was expected but was not found", the
# 1.21.0 candidate), codesign fails and the whole candidate had to be re-run.
# Here: up to 3 tries, 20 s and then 40 s apart (CODESIGN_RETRY_SLEEP, the
# base, for the tests). codesign --force is idempotent, so a retry signs the
# same file again. The arguments are not printed (they hold the identity);
# the file signed is the last one.
set -uo pipefail
[ $# -gt 0 ] || { echo "codesign-retry.sh: no codesign arguments" >&2; exit 2; }
f=${!#}
for i in 1 2 3; do
  codesign "$@" && exit 0
  rc=$?
  if [ "$i" = 3 ]; then
    echo "::error title=codesign failed::codesign of $f failed 3 times (last exit $rc; Apple's timestamp server, or NSURLSession on this Mac: .github/scripts/apple-netprobe.sh)"
    exit "$rc"
  fi
  w=$((i * ${CODESIGN_RETRY_SLEEP:-20}))
  echo "::warning::codesign of $f: try $i of 3 failed (exit $rc), again in $w s"
  sleep "$w"
done
