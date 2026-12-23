#!/usr/bin/env bash
# conda-explicit.sh fetch against a stub gh (the jobs and artifacts API of
# this run as written answers) and export's list check against a stub
# micromamba: the test job takes the build job's list of the build's
# current attempt only, fails at once when the build ended without one,
# checks the zip against the artifact's digest, and refuses a list without
# md5s.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/../conda-explicit.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"
pass=0 fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
LIST='@EXPLICIT
https://conda.anaconda.org/conda-forge/linux-64/zlib-1.3.2-h0_0.conda#0123456789abcdef0123456789abcdef'
( cd "$W" && printf '%s\n' "$LIST" > conda-explicit.txt && python3 -c 'import zipfile; z = zipfile.ZipFile("a.zip", "w"); z.write("conda-explicit.txt")' )
# The zip's digest as the artifacts API gives it.
D="sha256:$({ if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi; } < "$W/a.zip" | cut -d' ' -f1)"
# The stub: jobs -> $W/jobs (status, conclusion, started_at), artifacts ->
# $W/arts (created_at, id, digest); "fail" in $W/api makes every call fail.
# sleep is a no-op (the download back-off).
cat > "$W/bin/gh" <<'EOF'
#!/usr/bin/env bash
[ "$(cat "$W/api" 2>/dev/null)" = fail ] && exit 1
case "$*" in
  *"/jobs?"*) if [ -e "$W/jobs.json" ]; then jq -r "${*: -1}" "$W/jobs.json"; else cat "$W/jobs"; fi ;;
  *"/artifacts?name="*) cat "$W/arts" ;;
  *"/artifacts/"*"/zip"*) echo "${*}" | grep -oE 'artifacts/[0-9]+' >> "$W/got"; cat "$W/a.zip" ;;
esac
EOF
printf '#!/bin/sh\nexit 0\n' > "$W/bin/sleep"
chmod +x "$W/bin/gh" "$W/bin/sleep"
fetch() {  # want_rc name
  rm -rf "$W/out" "$W/got"
  W=$W PATH="$W/bin:$PATH" GITHUB_REPOSITORY=o/r GITHUB_RUN_ID=1 CONDA_LIST_WAIT=0 \
    bash "$S" fetch linux-x64 "$W/out" > "$W/log" 2>&1
  local rc=$?
  [ "$rc" = "$1" ] && ok "$2" || bad "$2 (exit $rc, want $1)" "$W/log"
}
printf 'completed\tsuccess\t2026-12-07T08:00:00Z\n' > "$W/jobs"
printf '2026-12-07T08:01:00Z\t11\t%s\n' "$D" > "$W/arts"
fetch 0 "the build's list is fetched"
grep -qx 'artifacts/11' "$W/got" 2>/dev/null && cmp -s "$W/out/conda-explicit.txt" "$W/conda-explicit.txt" \
  && ok "artifact 11 unpacked as conda-explicit.txt" || bad "artifact 11 unpacked" "$W/log"
grep -qF "zip $D" "$W/log" && ok "... and its digest logged" || bad "digest not logged" "$W/log"
# A zip that does not match the artifact's digest is not unpacked (3 tries).
printf '2026-12-07T08:01:00Z\t11\tsha256:%064d\n' 0 > "$W/arts"
fetch 1 "a zip that does not match the artifact's digest is refused"
[ "$(grep -c 'the artifact.s digest is' "$W/log")" = 3 ] && [ ! -e "$W/out/conda-explicit.txt" ] \
  && ok "... after 3 downloads, nothing unpacked" || bad "digest mismatch" "$W/log"
# An artifact without a digest fails before any download.
printf '2026-12-07T08:01:00Z\t11\t-\n' > "$W/arts"
fetch 1 "an artifact without a sha256 digest is refused"
[ ! -e "$W/got" ] && grep -q 'has no sha256 digest' "$W/log" \
  && ok "... before any download" || bad "no digest" "$W/log"
printf '2026-12-07T08:01:00Z\t11\t%s\n' "$D" > "$W/arts"
# A re-run build (started 09:00): the 08:01 list is the last attempt's.
printf 'in_progress\t-\t2026-12-07T09:00:00Z\n' > "$W/jobs"
fetch 1 "a re-run build's old list is not taken (waits, then the bound)"
printf '2026-12-07T08:01:00Z\t11\t%s\n2026-12-07T09:01:00Z\t12\t%s\n' "$D" "$D" > "$W/arts"
fetch 0 "the re-run build's new list"
grep -qx 'artifacts/12' "$W/got" 2>/dev/null && ok "the newest list of this attempt (12)" || bad "took $(cat "$W/got" 2>/dev/null)"
printf 'completed\tfailure\t2026-12-07T10:00:00Z\n' > "$W/jobs"
fetch 1 "a build that ended without a list fails at once"
grep -q 'completed (failure) without uploading' "$W/log" && ok "... and says so" || bad "message" "$W/log"
# The script's own job filter (jq): in the release run windows.yml is called
# by ci.yml and its build job is listed as "windows / windows-x64 build".
if command -v jq >/dev/null 2>&1; then
  echo '{"jobs":[{"name":"windows / linux-x64 build","status":"completed","conclusion":"success","started_at":"2026-12-07T09:00:00Z"},{"name":"other linux-x64 build","status":"queued"}]}' > "$W/jobs.json"
  fetch 0 "the build job of a called workflow is found"
  rm -f "$W/jobs.json"
fi
echo fail > "$W/api"
fetch 1 "API errors are not 'no list yet' forever (bounded)"
# Five errors in a row fail, before the wait bound (60 min here).
rm -f "$W/out" "$W/got"
W=$W PATH="$W/bin:$PATH" GITHUB_REPOSITORY=o/r GITHUB_RUN_ID=1 CONDA_LIST_WAIT=60 CONDA_LIST_SLEEP=0 \
  bash "$S" fetch linux-x64 "$W/out" > "$W/log" 2>&1
rc=$?
[ "$rc" = 1 ] && grep -q 'failed 5 times in a row' "$W/log" && [ "$(grep -c 'GitHub API error' "$W/log")" = 5 ] \
  && ok "five API errors in a row fail (not the 60 min bound)" || bad "five API errors (exit $rc)" "$W/log"
rm -f "$W/api"
# export: the list micromamba gives, checked for md5s.
cat > "$W/bin/micromamba" <<'EOF'
#!/usr/bin/env bash
cat "$W/mm"
EOF
chmod +x "$W/bin/micromamba"
exp() {  # want_rc name
  W=$W PATH="$W/bin:$PATH" MAMBA_EXE="$W/bin/micromamba" CONDA_PREFIX=/x GITHUB_STEP_SUMMARY=/dev/null \
    bash "$S" export "$W/e/conda-explicit.txt" > "$W/log" 2>&1
  local rc=$?
  [ "$rc" = "$1" ] && ok "$2" || bad "$2 (exit $rc, want $1)" "$W/log"
}
printf '# platform: linux-64\r\n%s\r\n' "$LIST" > "$W/mm"
exp 0 "export writes the list (CRs dropped)"
grep -q $'\r' "$W/e/conda-explicit.txt" && bad "a CR left in the list" || ok "no CR in the list"
printf '@EXPLICIT\nhttps://conda.anaconda.org/conda-forge/linux-64/zlib-1.3.2-h0_0.conda\n' > "$W/mm"
exp 1 "a package without an md5 is refused"
printf '# nothing\n' > "$W/mm"
exp 1 "a list without @EXPLICIT is refused"
echo "conda_explicit_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
