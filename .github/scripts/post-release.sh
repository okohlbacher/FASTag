#!/usr/bin/env bash
# shellcheck disable=SC2016  # jq programs in single quotes
# post-release.sh: what follows a published release (doc/CI.md, "Release
# finish and post-release"; .github/workflows/post-release.yml). Each phase
# writes one line "ok|skip|fail|manual: text" to $RESULTS/<phase> and the job
# summary; only report decides the exit code.
#
#   post-release.sh published TAG  # out published=true|false (a draft or no release: false)
#   post-release.sh tap TAG        # the tap's casks name the release and its assets' sha256
#   post-release.sh pages TAG      # the website cites TAG and its swh:1:rel id; live
#   post-release.sh swh TAG        # a Software Heritage save, at most once per 7 days
#   post-release.sh report TAG     # comment on the release PR; exit 1 if tap or pages failed
#   post-release.sh pages-edit FILE VERSION SWHID YEAR   # the edit of index.html (stdout; exit 3: already current)
#
# tap: okohlbacher/homebrew-fastag (TAP) Casks/fastag.rb must name VERSION and
#   the sha256 of FASTag-VERSION-gui-macos-arm64.dmg, Casks/fastag-cli.rb that
#   of FASTag-VERSION-macos-arm64.dmg (the release assets' digests). The tag
#   run dispatches the tap's update-casks.yml; this waits up to TAP_WAIT_S
#   (1200) for its commit. The right version with another sha256: fail at
#   once. A newer version in the tap (a rehearsal of an old release): skip.
# pages: the gh-pages index.html cites "Version VERSION, YEAR." and
#   swh:1:rel:<the annotated tag object's sha> (the Software Heritage release
#   id; deterministic, resolves after SWH's next visit), as the releases since
#   1.19.0 did by hand. Already so, or the page cites a newer version (a
#   rehearsal of an old release): nothing to change. Otherwise a branch
#   pages/VERSION from gh-pages with the edit, a PR into gh-pages, merged with
#   --match-head-commit, all with RELEASE_TOKEN (GITHUB_TOKEN may not open
#   pull requests here). Without RELEASE_TOKEN: the branch is pushed with
#   GITHUB_TOKEN and the commands to open and merge the PR are reported
#   (manual). Then the live page must show both within PAGES_WAIT_S (600).
# swh: GET the origin's save requests; any request (accepted, rejected or
#   pending) younger than 7 days, or a history that cannot be read -> skip
#   (SWH answered every save with HTTP 400 and an empty body from 2026-12-04
#   on, after about 8 saves in 5 days). Otherwise POST one. Never fails. Also
#   says whether the swh:1:rel id resolves yet. Every SWH request sends
#   Accept: application/json (SWH's bot filter lets API clients through by
#   it), a User-Agent naming this repository and, when SWH_TOKEN (optional, an
#   SWH bearer token) is set, Authorization: Bearer (from a header file, never
#   on the command line). A refusal is reported with its HTTP code and the
#   first words of its body: since 2026-12-15 SWH answers GitHub-hosted
#   runners HTTP 403 on every read, the save list and release lookups alike.
#
# Needs gh, jq, curl, python3, base64; GITHUB_REPOSITORY, GH_TOKEN; RESULTS (a dir).
set -uo pipefail
MODE=${1:?usage: post-release.sh published|tap|pages|swh|report TAG}
HERE=$(cd "$(dirname "$0")" && pwd)

if [ "$MODE" = pages-edit ]; then
  exec python3 - "$2" "$3" "$4" "$5" <<'PY'
import re, sys
path, v, swh, year = sys.argv[1:5]
t = open(path, encoding="utf-8").read()
# Each must occur exactly as often as on the page since 1.19.0, or the
# layout changed and a person decides.
subs = [
    (r"the reference below gives the [0-9][0-9.]*[0-9] release's own identifier",
     "the reference below gives the %s release's own identifier" % v, 1),
    (r"Version [0-9][0-9.]*[0-9], [0-9]{4}\.", "Version %s, %s." % (v, year), 1),
    (r"swh:1:rel:[0-9a-f]{40}", "swh:1:rel:" + swh, 2),
]
new = t
for pat, rep, want in subs:
    n = len(re.findall(pat, new))
    if n != want:
        sys.stderr.write("index.html: %d match(es) of %r, expected %d: the page changed, edit it by hand\n" % (n, pat, want))
        sys.exit(1)
    new = re.sub(pat, rep, new)
if new == t:
    sys.exit(3)
sys.stdout.write(new)
PY
fi

TAG=${2:?tag}
[[ "$TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "::error::not a release tag: '$TAG'"; exit 1; }
V=${TAG#v}
R=${GITHUB_REPOSITORY:?}
RES=${RESULTS:-$(mktemp -d)}; mkdir -p "$RES"
SUM=${GITHUB_STEP_SUMMARY:-/dev/null}
OUT=${GITHUB_OUTPUT:-/dev/null}
TAP=${TAP:-okohlbacher/homebrew-fastag}
CURL=${CURL:-curl}
RETRY_S=${RETRY_S:-5}
SWH=https://archive.softwareheritage.org/api/1
ORIGIN="https://github.com/$R/"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
result() {  # result PHASE STATE TEXT
  echo "$2: $3" > "$RES/$1"
  echo "- **$1** $2: $3" >> "$SUM"
  case "$2" in fail) echo "::error title=post-release $1::$3" ;; manual) echo "::warning title=post-release $1::$3" ;; *) echo "$1 $2: $3" ;; esac
}
api() {  # api ENDPOINT [JQ] -> 0, 4 (404), 1 (unknown after 3 tries)
  local i o
  for i in 1 2 3; do
    # Each try's answer apart: gh prints an error body on stdout too.
    if o=$(gh api "$1" ${2:+--jq "$2"} 2> "$T/err"); then printf '%s\n' "$o"; return 0; fi
    grep -q 'HTTP 404' "$T/err" && return 4
    [ "$i" = 3 ] || sleep $((RETRY_S * i))
  done
  echo "api $1: $(tail -1 "$T/err")" >&2; return 1
}
b64d() { python3 -c 'import base64,sys; sys.stdout.write(base64.b64decode(sys.stdin.read()).decode())'; }

case "$MODE" in
published)
  d=$(api "repos/$R/releases/tags/$TAG" .draft); rc=$?
  if [ $rc = 0 ] && [ "$d" = false ]; then echo "published=true" >> "$OUT"; echo "$TAG is published"
  elif [ $rc = 4 ] || { [ $rc = 0 ] && [ "$d" = true ]; }; then echo "published=false" >> "$OUT"; echo "- $TAG is not published (a draft or no release): nothing to follow up" >> "$SUM"; echo "$TAG not published"
  else echo "::error::cannot read the release $TAG"; exit 1; fi
  ;;

tap)
  rel=$(api "repos/$R/releases/tags/$TAG") || { result tap fail "cannot read the release $TAG"; exit 0; }
  for c in fastag:FASTag-$V-gui-macos-arm64.dmg fastag-cli:FASTag-$V-macos-arm64.dmg; do
    n=${c#*:}
    d=$(jq -r --arg n "$n" '.assets[] | select(.name == $n) | .digest // empty' <<< "$rel")
    [[ "$d" =~ ^sha256:[0-9a-f]{64}$ ]] || { result tap fail "release $TAG: asset $n has no sha256 digest ('$d')"; exit 0; }
    echo "${d#sha256:}" > "$T/want-${c%%:*}"
  done
  WAIT=${TAP_WAIT_S:-1200}; POLL=${TAP_POLL_S:-60}; waited=0
  while :; do
    done_n=0; notes=()
    for c in fastag fastag-cli; do
      if ! rb=$(api "repos/$TAP/contents/Casks/$c.rb" .content 2> "$T/cerr" | b64d); then notes+=("$c: unreadable ($(tail -1 "$T/cerr"))"); continue; fi
      cv=$(sed -n 's/^ *version "\([^"]*\)".*/\1/p' <<< "$rb" | head -1)
      cs=$(sed -n 's/^ *sha256 "\([0-9a-f]*\)".*/\1/p' <<< "$rb" | head -1)
      if [ "$cv" = "$V" ]; then
        w=$(cat "$T/want-$c")
        [ "$cs" = "$w" ] || { result tap fail "$TAP Casks/$c.rb names $V but sha256 $cs, the release asset has $w"; exit 0; }
        done_n=$((done_n + 1)); notes+=("$c $V sha256 ${cs:0:12} = asset")
      elif [ -n "$cv" ] && [ "$(printf '%s\n%s\n' "$cv" "$V" | sort -V | tail -1)" = "$cv" ]; then
        result tap skip "$TAP Casks/$c.rb is at $cv, newer than $V: nothing to verify for $TAG"; exit 0
      else notes+=("$c at ${cv:-?}"); fi
    done
    [ $done_n = 2 ] && { result tap ok "$TAP: ${notes[*]}"; exit 0; }
    [ "$waited" -ge "$WAIT" ] && { result tap fail "after ${waited}s $TAP still has: ${notes[*]} (gh run list -R $TAP --workflow update-casks.yml)"; exit 0; }
    echo "tap not there yet (${notes[*]}); ${waited}s of ${WAIT}s"
    sleep "$POLL"; waited=$((waited + POLL))
  done
  ;;

pages)
  ref=$(api "repos/$R/git/ref/tags/$TAG" '"\(.object.type) \(.object.sha)"') || { result pages fail "cannot read tag $TAG"; exit 0; }
  read -r typ swh <<< "$ref"
  [ "$typ" = tag ] && [[ "$swh" =~ ^[0-9a-f]{40}$ ]] || { result pages fail "$TAG is not an annotated tag ($typ): no swh:1:rel id"; exit 0; }
  pub=$(api "repos/$R/releases/tags/$TAG" .published_at) || { result pages fail "cannot read the release $TAG"; exit 0; }
  year=${pub:0:4}
  [[ "$year" =~ ^[0-9]{4}$ ]] || { result pages fail "release $TAG: odd published_at '$pub'"; exit 0; }
  # The Pages URL; if it cannot be read, the github.io default (said so if the live check then fails: a custom
  # domain would make that check look at the wrong page).
  urlnote=""; url=$(api "repos/$R/pages" .html_url) || url=""
  [ -n "$url" ] || { url="https://${R%%/*}.github.io/${R#*/}/"; urlnote=" (the Pages URL could not be read: checked the default $url)"; }
  idx=$(api "repos/$R/contents/index.html?ref=gh-pages") || { result pages fail "cannot read gh-pages index.html"; exit 0; }
  jq -r .content <<< "$idx" | b64d > "$T/index.html"
  # Never backwards: a rehearsal of an old release leaves a newer citation.
  cur=$(sed -n 's/.*Version \([0-9][0-9.]*[0-9]\), [0-9]\{4\}\..*/\1/p' "$T/index.html" | head -1)
  if [ -n "$cur" ] && [ "$cur" != "$V" ] && [ "$(printf '%s\n%s\n' "$cur" "$V" | sort -V | tail -1)" = "$cur" ]; then
    result pages skip "gh-pages cites $cur, newer than $V: left as it is"; exit 0
  fi
  bash "$HERE/post-release.sh" pages-edit "$T/index.html" "$V" "$swh" "$year" > "$T/new.html" 2> "$T/e"; rc=$?
  what="cites $V, swh:1:rel:$swh"
  if [ $rc = 3 ]; then
    echo "gh-pages index.html already $what"
    changed=""
  elif [ $rc != 0 ]; then
    result pages fail "$(cat "$T/e")"; exit 0
  else
    base=$(api "repos/$R/git/ref/heads/gh-pages" .object.sha) || { result pages fail "cannot read gh-pages"; exit 0; }
    br=pages/$V
    api "repos/$R/git/ref/heads/$br" .object.sha > /dev/null 2>&1; rc=$?
    case $rc in 4) ;; 0) br="pages/$V-${GITHUB_RUN_ID:-$$}" ;; *) result pages fail "cannot tell whether branch $br exists (API error)"; exit 0 ;; esac
    tok=${RELEASE_TOKEN:-$GH_TOKEN}
    GH_TOKEN=$tok gh api -X POST "repos/$R/git/refs" -f "ref=refs/heads/$br" -f "sha=$base" > /dev/null 2> "$T/e" \
      || { result pages fail "cannot create branch $br: $(tail -1 "$T/e")"; exit 0; }
    blob=$(jq -r .sha <<< "$idx")
    b64=$(base64 < "$T/new.html" | tr -d '\n')
    jq -n --arg m "Website: cite $V (swh:1:rel:$swh)" --arg c "$b64" --arg s "$blob" --arg b "$br" \
      '{message: $m, content: $c, sha: $s, branch: $b}' > "$T/put.json"
    head=$(GH_TOKEN=$tok gh api -X PUT "repos/$R/contents/index.html" --input "$T/put.json" --jq .commit.sha 2> "$T/e") \
      || { result pages fail "cannot commit index.html to $br: $(tail -1 "$T/e")"; exit 0; }
    if [ -z "${RELEASE_TOKEN:-}" ]; then
      result pages manual "branch $br ($what) pushed; RELEASE_TOKEN is not set, so open and merge it by hand: gh pr create -R $R --base gh-pages --head $br --title 'Website: cite $V' --body 'post-release.yml' && gh pr merge -R $R $br --merge --match-head-commit $head"
      exit 0
    fi
    prn=$(GH_TOKEN=$tok gh pr create -R "$R" --base gh-pages --head "$br" --title "Website: cite $V" \
      --body "post-release.yml: the citation of $TAG (Version $V, swh:1:rel:$swh, the annotated tag object)." 2> "$T/e" | sed -n 's#.*/pull/\([0-9]*\).*#\1#p')
    [[ "$prn" =~ ^[0-9]+$ ]] || { result pages fail "cannot open the PR from $br: $(tail -1 "$T/e")"; exit 0; }
    GH_TOKEN=$tok gh pr merge "$prn" -R "$R" --merge --match-head-commit "$head" > "$T/e" 2>&1 \
      || { result pages fail "cannot merge #$prn: $(tail -1 "$T/e")"; exit 0; }
    changed="PR #$prn merged; "
  fi
  WAIT=${PAGES_WAIT_S:-600}; POLL=${PAGES_POLL_S:-30}; waited=0
  while :; do
    pg=$("$CURL" -fsSL --max-time 30 "$url?post-release=${GITHUB_RUN_ID:-0}-$waited" 2> /dev/null) || pg=""
    if grep -qF "Version $V, $year." <<< "$pg" && grep -qF "swh:1:rel:$swh" <<< "$pg"; then
      result pages ok "${changed}$url $what"; exit 0
    fi
    [ "$waited" -ge "$WAIT" ] && { result pages fail "${changed}$url does not show Version $V and swh:1:rel:${swh:0:12}… after ${waited}s (gh run list --workflow pages-build-deployment)$urlnote"; exit 0; }
    sleep "$POLL"; waited=$((waited + POLL))
  done
  ;;

swh)
  # Never fails: the archive's queue or refusal must not fail a release.
  # The headers from a file: the token never shows in the process list or the log.
  { echo "Accept: application/json"; echo "User-Agent: FASTag-post-release (+https://github.com/$R)"
    if [ -n "${SWH_TOKEN:-}" ]; then echo "Authorization: Bearer $SWH_TOKEN"; fi; } > "$T/swh.h"
  swh_curl() { "$CURL" -sS -H "@$T/swh.h" "$@"; }
  snippet() {  # FILE: the first words of a response body, one line, without markup
    python3 -c 'import html, re, sys
t = open(sys.argv[1], errors="replace").read(20000)
t = html.unescape(re.sub(r"<[^>]*>", " ", re.sub(r"(?is)<(script|style)\b.*?</\1>", " ", t)))
print(" ".join(t.split())[:160])' "$1" 2> /dev/null
  }
  ref=$(api "repos/$R/git/ref/tags/$TAG" .object.sha 2> /dev/null) || ref=""
  res=""
  if [[ "$ref" =~ ^[0-9a-f]{40}$ ]]; then
    code=$(swh_curl -o /dev/null -w '%{http_code}' --max-time 30 "$SWH/release/$ref/" 2> /dev/null) || code=000
    case "$code" in 200) res="swh:1:rel:${ref:0:12}… resolves" ;; 404) res="swh:1:rel:${ref:0:12}… does not resolve yet (after the next visit)" ;; *) res="swh:1:rel lookup: HTTP $code" ;; esac
  fi
  code=$(swh_curl -o "$T/list.json" -w '%{http_code}' --max-time 60 "$SWH/origin/save/git/url/$ORIGIN" 2> "$T/e") || code=000
  if [ "$code" != 200 ]; then
    if [ "$code" = 000 ]; then why=$(tail -1 "$T/e"); why=${why:-no answer}; else why="HTTP $code"; b=$(snippet "$T/list.json"); [ -n "$b" ] && why="$why: $b"; fi
    hint=""; [ "$code" = 403 ] && hint=" (SWH refuses this runner, reads included; doc/CI.md, post-release)"
    result swh skip "cannot read the save requests ($why)$hint: no save requested; $res"; exit 0
  fi
  # Any request in the last 7 days (accepted, rejected or pending) counts;
  # a history that cannot be read means no save.
  why=$(python3 - "$T/list.json" "${NOW:-}" <<'PY'
import datetime as dt, json, sys
try:
    reqs = json.load(open(sys.argv[1]))
    now = dt.datetime.fromisoformat(sys.argv[2].replace("Z", "+00:00")) if sys.argv[2] else dt.datetime.now(dt.timezone.utc)
    dates = [dt.datetime.fromisoformat(r["save_request_date"].replace("Z", "+00:00")) for r in reqs]
    if any(d.tzinfo is None for d in dates): raise ValueError("a date without a time zone")
except Exception as e:
    print("skip the save request history is unreadable (%s)" % e); sys.exit()
if not dates:
    print("post no save request so far"); sys.exit()
last = max(dates); age = now - last
if age < dt.timedelta(days=7):
    print("skip last save request %s (%s), %.1f d ago: at most one per 7 days" % (last.strftime("%Y-%m-%dT%H:%MZ"), next(r["save_request_status"] for r in reqs if dt.datetime.fromisoformat(r["save_request_date"].replace("Z", "+00:00")) == last), age.total_seconds() / 86400))
else:
    print("post last save request %s, %d d ago" % (last.strftime("%Y-%m-%dT%H:%MZ"), age.days))
PY
) || why="skip the history check failed"
  case "$why" in
    post*) echo "${why#post }" ;;
    *) result swh skip "${why#skip }; $res"; exit 0 ;;
  esac
  code=$(swh_curl -o "$T/save.json" -w '%{http_code}' --max-time 60 -X POST "$SWH/origin/save/git/url/$ORIGIN" 2> /dev/null) || code=000
  if [ "$code" = 200 ]; then
    result swh ok "save requested: $(jq -r '"\(.save_request_status) \(.save_task_status)"' "$T/save.json" 2> /dev/null); $res"
  else
    result swh skip "save request refused: HTTP $code $(snippet "$T/save.json") (not a failure); $res"
  fi
  ;;

report)
  lines=""; failed=""
  for p in tap pages swh; do
    l=$(cat "$RES/$p" 2> /dev/null) || l="fail: did not finish (see the run)"
    [ "$p" = swh ] && [[ "$l" == fail:* ]] && l="skip: ${l#fail: }"
    lines="$lines"$'\n'"- $p: $l"
    case "$l" in fail:*) failed="$failed $p" ;; esac
  done
  url="${GITHUB_SERVER_URL:-https://github.com}/$R/actions/runs/${GITHUB_RUN_ID:-0}"
  pr=$(api "repos/$R/pulls?head=${R%%/*}:release/$V&state=all&per_page=10" '.[0].number // empty') || pr=unknown
  at=""; [ -n "$failed" ] && at="${RELEASE_OWNER:+@$RELEASE_OWNER }"
  body="${at}post-release $TAG: $([ -n "$failed" ] && echo "FAILED:$failed" || echo "done")$lines"$'\n'"$url"
  { echo "### post-release $TAG"; echo "$lines"; } >> "$SUM"
  if [[ "$pr" =~ ^[0-9]+$ ]]; then
    gh api -X POST "repos/$R/issues/$pr/comments" -f "body=$body" --jq .html_url 2> "$T/e" || echo "::warning::cannot comment on #$pr: $(tail -1 "$T/e")"
  elif [ "$pr" = unknown ]; then echo "::warning::could not look up the release PR (API error): the outcome is in the job summary only"
  else echo "no release PR for release/$V: the outcome is in the job summary only"; fi
  echo "$body"
  [ -z "$failed" ]
  ;;
*) echo "usage: post-release.sh published|tap|pages|swh|report TAG" >&2; exit 2 ;;
esac
