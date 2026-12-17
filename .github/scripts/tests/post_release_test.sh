#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# post-release.sh against written API responses (stub-gh) and a stub curl:
# the tap check, the website citation (edit, PR, live), the weekly Software
# Heritage rule and the report. Each case states what must be decided.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/stub-gh"; chmod +x "$W/bin/stub-gh"
cat > "$W/bin/gh" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
case "$1 $2" in
  "pr create") echo "$* token=$GH_TOKEN" >> "$F/prs"; [ -f "$F/prcreate.fail" ] && exit 1; echo "https://github.com/o/r/pull/42"; exit 0;;
  "pr merge") echo "$* token=$GH_TOKEN" >> "$F/merges"; exit 0;;
esac
case " $* " in
  *" -X POST repos/"*"/comments "*) echo "$*" >> "$F/comments"; echo https://c; exit 0;;
  *" -X POST repos/o/r/git/refs "*) echo "$* token=$GH_TOKEN" >> "$F/refs"; echo '{}'; exit 0;;
  *" -X PUT repos/o/r/contents/index.html "*)
    i=""; while [ $# -gt 0 ]; do [ "$1" = --input ] && i=$2; shift; done
    cp "$i" "$F/put.json"; echo "token=$GH_TOKEN" >> "$F/put.json.token"; echo cccc1111; exit 0;;
esac
exec "$(dirname "$0")/stub-gh" "$@"
SH
# curl: the live page is $F/live.html; SWH's list $F/swh-list.json with HTTP
# $F/swh-list.code (default 200; no list file: no connection), a POST answers
# $F/swh-post.code (default 200) with $F/swh-post.body; release lookups 404.
# Each SWH call's headers (-H, a header file's lines for -H @file) go to
# $F/headers, one "== URL" line first.
cat > "$W/bin/fakecurl" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
echo "$*" >> "$F/curls"
o=""; w=""; post=0; url=""; hs=()
while [ $# -gt 0 ]; do case "$1" in -o) o=$2; shift 2;; -w) w=$2; shift 2;; -H) hs+=("$2"); shift 2;; -X) [ "$2" = POST ] && post=1; shift 2;; --max-time) shift 2;; -*) shift;; *) url=$1; shift;; esac; done
emit() { if [ -n "$o" ]; then cat > "$o"; else cat; fi; }
case "$url" in *softwareheritage.org/*)
  echo "== $url" >> "$F/headers"
  for h in ${hs[@]+"${hs[@]}"}; do case "$h" in @*) cat "${h#@}" >> "$F/headers";; *) echo "$h" >> "$F/headers";; esac; done;;
esac
case "$url" in
  *github.io*) [ -f "$F/live.html" ] || exit 22; emit < "$F/live.html";;
  */release/*) echo -n | emit; [ -n "$w" ] && printf 404;;
  */origin/save/*)
    if [ $post = 1 ]; then echo POST >> "$F/swh-posts"; c=$(cat "$F/swh-post.code" 2>/dev/null || echo 200)
      if [ "$c" = 200 ]; then echo '{"save_request_status": "accepted", "save_task_status": "pending"}' | emit
      else cat "$F/swh-post.body" 2>/dev/null | emit; fi
      printf %s "$c"
    else [ -f "$F/swh-list.json" ] || { echo "curl: (7) Failed to connect" >&2; [ -n "$w" ] && printf 000; exit 7; }
      emit < "$F/swh-list.json"; if [ -n "$w" ]; then cat "$F/swh-list.code" 2>/dev/null || printf 200; fi; fi;;
esac
exit 0
SH
chmod +x "$W/bin/gh" "$W/bin/fakecurl"
export PATH="$W/bin:$PATH"
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
V=1.2.3; TAG=v$V
D1=1111111111111111111111111111111111111111111111111111111111111111
D2=2222222222222222222222222222222222222222222222222222222222222222
SWHID=5555555555555555555555555555555555555555
OLD=4444444444444444444444444444444444444444
n=0
key() { echo "$1" | tr '/?=&:' '_____'; }
fx() { echo "$F/$(key "$1").json"; }
b64() { base64 | tr -d '\n'; }
page() {  # version swhid: the citation part of gh-pages index.html
  cat <<HTML
<p>origin <code>swh:1:ori:6ec7356bbacb9bf3110bf84321f3b4b1c65394fd</code>, and each release requests a new save;
the reference below gives the $1 release's own identifier).</p>
<p class="muted">Kohlbacher O. FASTag. Version $1, 2026. https://github.com/okohlbacher/FASTag,
<a href="https://archive.softwareheritage.org/swh:1:rel:$2">swh:1:rel:$2</a></p>
HTML
}
cask() { printf 'cask "%s" do\n  version "%s"\n  sha256 "%s"\n\n  url "x"\nend\n' "$1" "$2" "$3" | b64; }
fixtures() {  # a published 1.2.3 with digests; tap, page and live page at 1.2.2
  F="$W/f$((++n))"; mkdir -p "$F" "$F/res"; export GH_FIXTURES="$F"
  echo "{\"draft\": false, \"published_at\": \"2026-12-07T02:37:28Z\", \"assets\": [
    {\"name\": \"FASTag-$V-gui-macos-arm64.dmg\", \"digest\": \"sha256:$D1\"},
    {\"name\": \"FASTag-$V-macos-arm64.dmg\", \"digest\": \"sha256:$D2\"}]}" > "$(fx repos/o/r/releases/tags/$TAG)"
  tap 1.2.2 "$D1" 1.2.2 "$D2"
  echo "{\"object\": {\"type\": \"tag\", \"sha\": \"$SWHID\"}}" > "$(fx repos/o/r/git/ref/tags/$TAG)"
  printf '{"sha": "blob1", "content": "%s"}' "$(page 1.2.2 $OLD | b64)" > "$(fx "repos/o/r/contents/index.html?ref=gh-pages")"
  echo '{"object": {"sha": "ghp1"}}' > "$(fx repos/o/r/git/ref/heads/gh-pages)"
  echo '{"html_url": "https://o.github.io/r/"}' > "$(fx repos/o/r/pages)"
  page 1.2.2 $OLD > "$F/live.html"
  echo '[{"number": 7}]' > "$(fx "repos/o/r/pulls?head=o:release/$V&state=all&per_page=10")"
  echo '[{"save_request_date": "2026-11-20T10:00:00.123456+00:00", "save_request_status": "accepted"},
         {"save_request_date": "2026-11-19T10:00:00+00:00", "save_request_status": "rejected"}]' > "$F/swh-list.json"
}
tap() {  # fastag-version sha cli-version sha
  printf '{"content": "%s"}' "$(cask fastag "$1" "$2")" > "$(fx repos/okohlbacher/homebrew-fastag/contents/Casks/fastag.rb)"
  printf '{"content": "%s"}' "$(cask fastag-cli "$3" "$4")" > "$(fx repos/okohlbacher/homebrew-fastag/contents/Casks/fastag-cli.rb)"
}
run() {  # phase [env...]
  local p=$1; shift
  : > "$F/out"
  env GITHUB_REPOSITORY=o/r RESULTS="$F/res" GITHUB_OUTPUT="$F/out" GITHUB_STEP_SUMMARY=/dev/null GH_TOKEN=gt CURL=fakecurl \
    RETRY_S=0 TAP_WAIT_S=2 TAP_POLL_S=1 PAGES_WAIT_S=2 PAGES_POLL_S=1 GITHUB_RUN_ID=9 RELEASE_OWNER=owner NOW=2026-12-07T04:00:00Z "$@" \
    bash "$S/post-release.sh" "$p" "$TAG" > "$F/log" 2>&1
}
st() { grep -q "^$2:" "$F/res/$1" 2>/dev/null; }
chk() { if st "$1" "$2"; then ok "$1: $3"; else bad "$1: $3 (want $2)" "$F/log"; fi; }

# published
fixtures; run published; grep -qx published=true "$F/out" && ok "published: a published release" || bad "published" "$F/log"
fixtures; rm "$(fx repos/o/r/releases/tags/$TAG)"; run published; rc=$?
[ $rc = 0 ] && grep -qx published=false "$F/out" && ok "published: a draft (404): false, no failure" || bad "published: draft" "$F/log"
fixtures; touch "$F/$(key repos/o/r/releases/tags/$TAG).fail"; run published && bad "published: API error must fail" || ok "published: API error fails (not read as a draft)"
( mkdir -p "$W/x"; GH_FIXTURES=$W/x GITHUB_REPOSITORY=o/r bash "$S/post-release.sh" tap 'v1.2.3;rm' > /dev/null 2>&1 ) && bad "a non-release tag is refused" || ok "a non-release tag is refused"

# tap
fixtures; tap "$V" "$D1" "$V" "$D2"; run tap; chk tap ok "both casks name 1.2.3 and the assets' sha256"
fixtures; run tap; chk tap fail "the tap stays at 1.2.2 past TAP_WAIT_S: fail"
fixtures; ( sleep 1; tap "$V" "$D1" "$V" "$D2" ) & run tap TAP_WAIT_S=10; wait; chk tap ok "the tap's commit arrives during the wait"
fixtures; tap "$V" "$D1" "$V" "$D1"; run tap TAP_WAIT_S=100; chk tap fail "right version, wrong sha256: fail at once"
grep -q "fastag-cli.rb names $V but sha256 $D1" "$F/res/tap" && ok "tap: names the cask and both digests" || bad "tap: mismatch text" "$F/res/tap"
fixtures; tap 1.3.0 "$D1" 1.3.0 "$D2"; run tap; chk tap skip "the tap is at a newer version (rehearsal): skip"
fixtures; tap 1.2.10 "$D1" 1.2.10 "$D2"; run tap; chk tap skip "1.2.10 is newer than 1.2.3 (version order, not text)"
fixtures; echo "{\"draft\": false, \"assets\": [{\"name\": \"FASTag-$V-gui-macos-arm64.dmg\"}]}" > "$(fx repos/o/r/releases/tags/$TAG)"
run tap; chk tap fail "an asset without a digest: fail"

# pages-edit
page 1.2.2 $OLD > "$W/p.html"
bash "$S/post-release.sh" pages-edit "$W/p.html" "$V" "$SWHID" 2026 > "$W/q.html"
grep -q "Version $V, 2026\." "$W/q.html" && [ "$(grep -c "swh:1:rel:$SWHID" "$W/q.html")" = 1 ] && [ "$(grep -o "swh:1:rel:$SWHID" "$W/q.html" | wc -l | tr -d ' ')" = 2 ] \
  && grep -q "gives the $V release's own" "$W/q.html" && ! grep -q "$OLD" "$W/q.html" && grep -q 'swh:1:ori:6ec7' "$W/q.html" \
  && ok "pages-edit: version, sentence and both swh:1:rel ids; the origin id kept" || bad "pages-edit" "$W/q.html"
bash "$S/post-release.sh" pages-edit "$W/q.html" "$V" "$SWHID" 2026 > /dev/null; [ $? = 3 ] && ok "pages-edit: already current: exit 3" || bad "pages-edit: current"
sed 's/Version 1.2.2, 2026\.//' "$W/p.html" > "$W/r.html"
bash "$S/post-release.sh" pages-edit "$W/r.html" "$V" "$SWHID" 2026 > /dev/null 2>&1; [ $? = 1 ] && ok "pages-edit: a changed page layout is refused" || bad "pages-edit: layout"

# pages
fixtures; echo '{"draft": true}' > "$(fx repos/o/r/releases/tags/$TAG)"; run published
grep -qx published=false "$F/out" && ok "published: a visible draft (200, draft true): false" || bad "published: visible draft" "$F/log"
fixtures; printf '{"sha": "blob1", "content": "%s"}' "$(page 1.3.0 "$OLD" | b64)" > "$(fx "repos/o/r/contents/index.html?ref=gh-pages")"
run pages RELEASE_TOKEN=pat; chk pages skip "the page cites a newer version (rehearsal of an old release): never backwards"
[ ! -e "$F/refs" ] && [ ! -e "$F/prs" ] && ok "pages: no branch, no PR for an older release" || bad "pages: rolled back" "$F/log"
fixtures; touch "$F/$(key repos/o/r/git/ref/heads/pages/$V).fail"; run pages RELEASE_TOKEN=pat; chk pages fail "branch lookup API error: fail, no suffixed branch"
[ ! -e "$F/refs" ] && ok "pages: nothing created on an unknown branch state" || bad "pages: created on unknown" "$F/refs"
fixtures; printf '{"sha": "blob1", "content": "%s"}' "$(page "$V" "$SWHID" | b64)" > "$(fx "repos/o/r/contents/index.html?ref=gh-pages")"; page "$V" "$SWHID" > "$F/live.html"
run pages RELEASE_TOKEN=pat; chk pages ok "already cited: no branch, no PR"
[ ! -e "$F/refs" ] && [ ! -e "$F/prs" ] && ok "pages: idempotent (no branch, no PR)" || bad "pages: wrote although current"
fixtures; ( sleep 1; page "$V" "$SWHID" > "$F/live.html" ) & run pages RELEASE_TOKEN=pat PAGES_WAIT_S=10; wait; chk pages ok "edit, PR, merge, then live"
grep -q "ref=refs/heads/pages/$V -f sha=ghp1 token=pat" "$F/refs" && ok "pages: branch pages/1.2.3 from gh-pages with the PAT" || bad "pages: branch" "$F/refs"
jq -r .content "$F/put.json" | base64 -d 2>/dev/null | grep -q "Version $V, 2026" && jq -e '.branch == "pages/1.2.3" and .sha == "blob1"' "$F/put.json" > /dev/null \
  && grep -q token=pat "$F/put.json.token" && ok "pages: index.html committed to the branch (blob sha checked)" || bad "pages: put" "$F/put.json"
grep -q -- "--base gh-pages --head pages/$V" "$F/prs" && grep -q "pr merge 42 -R o/r --merge --match-head-commit cccc1111 token=pat" "$F/merges" \
  && ok "pages: PR into gh-pages, merged with --match-head-commit" || bad "pages: pr" "$F/prs"
fixtures; echo '{"object": {"sha": "x"}}' > "$(fx repos/o/r/git/ref/heads/pages/$V)"; page "$V" "$SWHID" > "$F/live.html"; run pages RELEASE_TOKEN=pat
grep -q "ref=refs/heads/pages/$V-9 " "$F/refs" && ok "pages: an existing pages/1.2.3 is not reused (pages/1.2.3-<run>)" || bad "pages: branch exists" "$F/refs"
fixtures; run pages RELEASE_TOKEN=; chk pages manual "no RELEASE_TOKEN: branch pushed with GITHUB_TOKEN, PR commands reported"
grep -q "token=gt" "$F/refs" && [ ! -e "$F/prs" ] && grep -q "gh pr create -R o/r --base gh-pages --head pages/$V" "$F/res/pages" && grep -q "match-head-commit cccc1111" "$F/res/pages" \
  && ok "pages: manual: exact commands" || bad "pages: manual" "$F/res/pages"
fixtures; run pages RELEASE_TOKEN=pat; chk pages fail "merged but the live page never shows it: fail"
fixtures; echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$SWHID\"}}" > "$(fx repos/o/r/git/ref/tags/$TAG)"; run pages RELEASE_TOKEN=pat
chk pages fail "a lightweight tag has no release id: fail"
fixtures; touch "$F/prcreate.fail"; run pages RELEASE_TOKEN=pat; chk pages fail "PR creation refused: fail"

# swh
fixtures; run swh; chk swh ok "last save request 17 days ago: save requested"
grep -q POST "$F/swh-posts" && ok "swh: one POST" || bad "swh: no POST"
fixtures; echo '[{"save_request_date": "2026-12-04T07:55:46+00:00", "save_request_status": "accepted"}]' > "$F/swh-list.json"
run swh; chk swh skip "last accepted save 3 days ago: skip"; [ ! -e "$F/swh-posts" ] && ok "swh: no POST within 7 days" || bad "swh: posted"
fixtures; echo '[{"save_request_date": "2026-11-01T07:55:46+00:00", "save_request_status": "accepted"}, {"save_request_date": "2026-12-05T01:00:00+02:00", "save_request_status": "rejected"}]' > "$F/swh-list.json"
run swh; chk swh skip "a rejected request 2 days ago counts too (any request, offsets compared as instants)"
fixtures; echo '<html>busy</html>' > "$F/swh-list.json"; run swh; chk swh skip "a history that is not JSON: no save"; [ ! -e "$F/swh-posts" ] && ok "swh: no POST on an unreadable history" || bad "swh: posted on html"
fixtures; echo '[{"save_request_date": "2026-11-01T07:55:46", "save_request_status": "accepted"}]' > "$F/swh-list.json"; run swh; chk swh skip "a date without a time zone: no save"
fixtures; echo 400 > "$F/swh-post.code"; run swh; rc=$?; chk swh skip "HTTP 400: reported, not a failure"; [ $rc = 0 ] && ok "swh: exit 0 on a refusal" || bad "swh: rc $rc"
fixtures; rm "$F/swh-list.json"; run swh; chk swh skip "list unreadable: no blind POST"; [ ! -e "$F/swh-posts" ] && ok "swh: no POST without the list" || bad "swh: blind post"
fixtures; echo '[]' > "$F/swh-list.json"; run swh; chk swh ok "never saved: save requested"
grep -q 'does not resolve yet' "$F/res/swh" && ok "swh: says whether swh:1:rel resolves" || bad "swh: resolve note" "$F/res/swh"
# Since 2026-12-15 SWH answers GitHub-hosted runners 403 on every read: the code and the body's first words are
# reported, nothing is posted, the job does not fail.
fixtures; echo 403 > "$F/swh-list.code"
printf '<!DOCTYPE html>\n<html><head><title>403 Forbidden access</title><style>p{x:1}</style></head>\n<body><h1>Error 403 Forbidden access</h1></body></html>\n' > "$F/swh-list.json"
run swh; rc=$?; chk swh skip "the list answers HTTP 403: skip"; [ ! -e "$F/swh-posts" ] && [ $rc = 0 ] && ok "swh: no POST and exit 0 on a 403" || bad "swh: 403 posted or failed"
grep -q 'HTTP 403: 403 Forbidden access Error 403 Forbidden access)' "$F/res/swh" && grep -q 'SWH refuses this runner' "$F/res/swh" && ! grep -q '[<>{]' "$F/res/swh" \
  && ok "swh: a 403 names its code and the body's words, without markup" || bad "swh: 403 text" "$F/res/swh"
fixtures; rm "$F/swh-list.json"; run swh; grep -q 'curl: (7) Failed to connect' "$F/res/swh" && ok "swh: no connection names curl's error" || bad "swh: no-connection text" "$F/res/swh"
fixtures; echo 429 > "$F/swh-post.code"; echo '{"exception": "Throttled", "reason": "Request was throttled."}' > "$F/swh-post.body"; echo '[]' > "$F/swh-list.json"
run swh; grep -q 'refused: HTTP 429 .*Request was throttled' "$F/res/swh" && ok "swh: a refused POST names its code and body" || bad "swh: POST refusal text" "$F/res/swh"
# Every SWH request asks for JSON (SWH's bot filter passes API clients by it) and names this repository; the token,
# when set, only in a header file, never on the command line, in the log or in the result.
fixtures; run swh SWH_TOKEN=sekrit-swh-token
n_req=$(grep -c '^== ' "$F/headers"); n_acc=$(grep -cx 'Accept: application/json' "$F/headers"); n_tok=$(grep -cx 'Authorization: Bearer sekrit-swh-token' "$F/headers")
[ "$n_req" = 3 ] && [ "$n_acc" = 3 ] && [ "$n_tok" = 3 ] && [ "$(grep -c '^User-Agent: FASTag-post-release (+https://github.com/o/r)$' "$F/headers")" = 3 ] \
  && ok "swh: lookup, list and POST send Accept, User-Agent and the token" || bad "swh: headers ($n_req $n_acc $n_tok)" "$F/headers"
! grep -q sekrit "$F/curls" "$F/log" "$F/res/swh" && ok "swh: the token is not in curl's arguments, the log or the result" || bad "swh: token leaked"
fixtures; run swh; ! grep -q '^Authorization' "$F/headers" && [ "$(grep -cx 'Accept: application/json' "$F/headers")" = 3 ] \
  && ok "swh: without SWH_TOKEN no Authorization header (anonymous, as before)" || bad "swh: anonymous headers" "$F/headers"

# report
fixtures; echo "ok: t" > "$F/res/tap"; echo "ok: p" > "$F/res/pages"; echo "skip: s" > "$F/res/swh"; run report; rc=$?
[ $rc = 0 ] && grep -q "repos/o/r/issues/7/comments" "$F/comments" && grep -q "post-release $TAG: done" "$F/comments" && ! grep -q '@owner' "$F/comments" \
  && ok "report: success comment on the release PR, no mention" || bad "report: ok" "$F/log"
fixtures; echo "fail: t" > "$F/res/tap"; echo "ok: p" > "$F/res/pages"; run report; rc=$?
[ $rc = 1 ] && grep -q "@owner post-release $TAG: FAILED: tap" "$F/comments" && ok "report: a tap failure fails the job and mentions the owner" || bad "report: fail" "$F/log"
fixtures; echo "ok: t" > "$F/res/tap"; echo "manual: p" > "$F/res/pages"; echo "fail: s" > "$F/res/swh"; run report && ok "report: manual pages and swh never fail the job" || bad "report: manual" "$F/log"
fixtures; echo "ok: t" > "$F/res/tap"; run report && bad "report: a phase that did not finish must fail" || ok "report: a missing pages result fails (not 'done')"
grep -q "pages: fail: did not finish" "$F/comments" && ok "report: says the phase did not finish" || bad "report: missing phase text" "$F/comments"
fixtures; echo '[]' > "$(fx "repos/o/r/pulls?head=o:release/$V&state=all&per_page=10")"; echo "ok: t" > "$F/res/tap"; echo "ok: p" > "$F/res/pages"
run report && [ ! -e "$F/comments" ] && ok "report: no release PR: summary only" || bad "report: no pr" "$F/log"

echo "post_release_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
