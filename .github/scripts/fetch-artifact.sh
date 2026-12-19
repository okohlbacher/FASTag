#!/usr/bin/env bash
# fetch-artifact.sh <run id> <artifact name> <dir> [attempts] [seconds per attempt]
#
# Downloads one workflow artifact BY ID, bounded: the name must resolve to
# exactly one unexpired artifact of the run (two of one name, e.g. from
# re-run attempts, fail rather than pick one), whose zip is then fetched
# through the artifacts API, checked against the artifact's digest (the
# listing's "digest", sha256 of the zip that upload-artifact recorded; an
# artifact without one fails) and only then unpacked. Each attempt
# gets a time limit and a fresh, empty directory, and the next attempt starts
# over. The v1.16.4 Windows release-assets job sat 53 minutes in a stalled
# actions/download-artifact; its rerun took a minute. Exits non-zero after the
# last failed attempt; on success <dir> holds the artifact's files and
# nothing of an earlier attempt.
#
# FETCH_BUDGET (seconds, default: attempts x limit + back-off) caps all
# attempts together, so the retries fit inside the calling job's timeout:
# an attempt gets at most what is left of it. A timed-out download is sent
# TERM, then KILL 10 s later, and reaped before its directory is reused.
#
# Needs GH_TOKEN (actions: read) and GH_REPO or GITHUB_REPOSITORY.
set -uo pipefail
RUN="${1:?run id}"; NAME="${2:?artifact name}"; DIR="${3:?directory}"
ATTEMPTS="${4:-3}"; LIMIT="${5:-300}"
REPO="${GH_REPO:-${GITHUB_REPOSITORY:?GH_REPO or GITHUB_REPOSITORY}}"
END=$(( $(date +%s) + ${FETCH_BUDGET:-$(( ATTEMPTS * (LIMIT + 30) ))} ))

# A time limit without coreutils' timeout (macOS runners have none): TERM,
# then KILL after 10 s, and the child always reaped.
bounded() {
  local s=$1; shift
  if command -v timeout >/dev/null 2>&1 && timeout --version >/dev/null 2>&1; then
    timeout -k 10 "$s" "$@"
  else
    perl -e '
      my $s = shift; my $pid = fork // die "fork: $!";
      if (!$pid) { setpgrp(0, 0); exec @ARGV or exit 127 }
      local $SIG{ALRM} = sub { kill "TERM", -$pid; sleep 10; kill "KILL", -$pid; waitpid $pid, 0; exit 124 };
      alarm $s; waitpid $pid, 0; alarm 0;
      # A child killed by a signal fails too (128 + the signal), as in a shell.
      exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$s" "$@"
  fi
}

PY=
for p in python3 python; do
  "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null && { PY=$p; break; }
done
# The artifact's id and digest: exactly one unexpired artifact of that name in the run. The child shell runs with pipefail
# and every page must carry an artifact list: a failed or odd listing fails (unreadable: asked again), never reads
# as "0 artifacts" or as a first page's match.
# shellcheck disable=SC2329  # runs in the bounded child (declare -f)
resolve() {
  gh api "repos/$REPO/actions/runs/$RUN/artifacts?per_page=100" --paginate \
    | jq -ers --arg n "$NAME" 'if length == 0 or any(.[]; (.artifacts | type) != "array") then error("no artifact list")
        else [.[].artifacts[] | select(.name == $n and .expired == false)]
          | if length == 1 then "\(.[0].id) \(.[0].digest)" else "n=\(length)" end end'
}
# sha256 of a file, read from stdin (GNU sha256sum escapes a path holding a backslash, as Windows' RUNNER_TEMP does).
# shellcheck disable=SC2329  # runs in the bounded child (declare -f)
sha256_of() { { if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi; } < "$1" | cut -d' ' -f1; }
# shellcheck disable=SC2329  # runs in the bounded child (declare -f)
fetch() {  # the zip of artifact $AID, checked against its digest $DIGEST, unpacked into $DIR
  gh api "repos/$REPO/actions/artifacts/$AID/zip" > "$DIR.zip" || return 1
  local got; got="sha256:$(sha256_of "$DIR.zip")"
  [ "$got" = "$DIGEST" ] || { echo "::warning::artifact $NAME ($AID) of run $RUN: the zip has $got, the artifact's digest is $DIGEST"; return 1; }
  if [ -n "$PY" ]; then "$PY" -m zipfile -e "$DIR.zip" "$DIR"; else unzip -q -o "$DIR.zip" -d "$DIR"; fi
}
AID=
DIGEST=
export REPO RUN NAME DIR PY
for ((i = 1; i <= ATTEMPTS; i++)); do
  if [ -z "$AID" ]; then
    # Inside the budget too: a stalled listing is cut off like a download.
    left=$(( END - $(date +%s) )); lim=$LIMIT; [ "$left" -lt "$lim" ] && lim=$left
    [ "$lim" -gt 5 ] || { echo "::warning::artifact $NAME of run $RUN: no time left to look it up"; break; }
    r=$(bounded "$lim" bash -o pipefail -c "$(declare -f resolve); resolve") || r="unreadable"
    if [[ "$r" =~ ^([0-9]+)\ (sha256:[0-9a-f]{64})$ ]]; then AID=${BASH_REMATCH[1]} DIGEST=${BASH_REMATCH[2]}
    elif [[ "$r" =~ ^[0-9]+\  ]]; then echo "::error::artifact $NAME (${r%% *}) of run $RUN has no sha256 digest (${r#* }): nothing to check its zip against"; exit 1
    elif [ "$r" != unreadable ]; then echo "::error::run $RUN has ${r#n=} unexpired artifacts named $NAME (one expected)"; exit 1
    fi
  fi
  left=$(( END - $(date +%s) ))
  [ "$left" -gt 5 ] || { echo "::warning::artifact $NAME of run $RUN: no time left for attempt $i"; break; }
  lim=$LIMIT; [ "$left" -lt "$lim" ] && lim=$left
  rm -rf "$DIR" "$DIR.zip"; mkdir -p "$DIR"
  start=$(date +%s)
  export AID DIGEST
  if [ -n "$AID" ] && bounded "$lim" bash -c "$(declare -f sha256_of fetch); fetch" && rm -f "$DIR.zip"; then
    if [ -n "$(find "$DIR" -type f | head -1)" ]; then
      echo "artifact $NAME ($AID) of run $RUN: attempt $i, $(( $(date +%s) - start )) s, $(find "$DIR" -type f | wc -l | tr -d ' ') file(s), zip $DIGEST"
      exit 0
    fi
    echo "::warning::artifact $NAME of run $RUN: attempt $i gave no file"
  else
    echo "::warning::artifact $NAME of run $RUN: attempt $i failed or exceeded ${lim} s"
  fi
  # The back-off never outlasts the budget.
  if [ "$i" -lt "$ATTEMPTS" ]; then
    w=$((i * ${FETCH_SLEEP:-10})); left=$(( END - $(date +%s) - 5 ))
    [ "$left" -lt "$w" ] && w=$left
    [ "$w" -gt 0 ] && sleep "$w"
  fi
done
rm -rf "$DIR" "$DIR.zip"
echo "::error::could not download artifact $NAME of run $RUN in $ATTEMPTS attempts"
exit 1
