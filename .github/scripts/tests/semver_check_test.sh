#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# tools/semver-check.sh (release-preflight.sh check 8; owner 2026-12-07: patch = fixes, docs, CI with identical
# output; minor = any changed default, new or removed option, or changed output) on a throwaway repository with
# release tags. Each case states what the check must say: a WARN naming the change and the minor version, a note,
# or a clean ok; never a failing exit.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
SC="$ROOT/tools/semver-check.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && sed 's/^/     /' "$2"; }
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t GIT_CONFIG_NOSYSTEM=1 HOME="$W"
export GIT_CONFIG_GLOBAL=/dev/null XDG_CONFIG_HOME="$W/xdg"  # no developer config (hooks, signing, renames)
R="$W/repo"; mkdir -p "$R"; cd "$R" || exit 1
git init -q -b main . && git config commit.gpgsign false && git config tag.gpgsign false && git config core.hooksPath /dev/null
mkdir -p data/cli gui/src .github/env tools/gate-1.12/refs-dev
manifest() {  # version, then extra option names
  local v=$1; shift
  { printf '{"params": [{"name": "version", "type": "string", "default": "%s"}' "$v"
    for o in in out "$@"; do printf ', {"name": "%s", "type": "string", "default": ""}' "$o"; done
    printf ']}\n'; } > gui/src/params.generated.json
}
manifest 1.0.0
printf 'preset\toption\tvalue\ndb_reduction\tshortlist_gapped\ton\n' > data/cli/presets.tsv
printf 'version=0.9.0\nasset=FASTag-0.9.0-linux-x64.tar.gz\n' > .github/env/score-baseline
printf 'file tags.tsv aaa\n' > tools/gate-1.12/refs-dev/x.digest
printf 'Version: 0.9.0 (OpenMS x)\n' > tools/gate-1.12/refs-dev/BINARY.x.txt
mkdir -p tools/gate-1.12/refs-1.0.0  # a set made by the 1.0.0 release itself
printf 'file tags.tsv ddd\n' > tools/gate-1.12/refs-1.0.0/a.digest
printf 'Version: 1.0.0 (OpenMS x)\n' > tools/gate-1.12/refs-1.0.0/BINARY.txt
printf "# the table\nBC_TABLE='a 1 - always\nb flag - always'\nbc_x() { :; }\n" > tools/baseline_compat.sh
printf '# Changelog\n\n## 1.0.0 (2026-01-01)\n\n### Added\n\n- everything\n' > CHANGELOG.md
git add -A && git commit -qm base && git tag v1.0.0
base=$(git rev-parse HEAD)

# case NAME: a branch from v1.0.0; the caller then edits, commits, and calls check.
case_() { git checkout -q -B "c$1" "$base"; }
commit() { git add -A && git commit -qm "$1"; }
check() {  # out-file args...
  local o=$1; shift
  bash "$SC" "$@" > "$o" 2>&1; echo "rc=$?" >> "$o"
}
changelog() {  # version, then "heading|entry" pairs
  local v=$1; shift
  { printf '# Changelog\n\n## %s (2026-02-01)\n\nSome text.\n' "$v"
    for p in "$@"; do printf '\n### %s\n\n- %s\n' "${p%%|*}" "${p#*|}"; done
    printf '\n## 1.0.0 (2026-01-01)\n\n### Added\n\n- everything\n'; } > CHANGELOG.md
}

# 1. a docs-and-fixes patch, version bumped in the manifest: clean
case_ 1; manifest 1.0.1; changelog 1.0.1 "Fixed|a crash"; echo doc > README.md; commit p1
check "$W/1" 1.0.1
grep -q '^ok    semver: 1.0.1 is a patch release over v1.0.0 and changes no' "$W/1" && ! grep -q '^warn' "$W/1" && grep -q '^rc=0' "$W/1" \
  && grep -q 'changed only in its -version default' "$W/1" \
  && ok "a fixes-only patch (the -version bump in the manifest is not a change)" || bad "a fixes-only patch" "$W/1"

# 2. a patch that touches data/cli/: WARN names the file and the minor version, exit 0
case_ 2; printf 'db_reduction\tmax_tags\t5\n' >> data/cli/presets.tsv; commit p2
check "$W/2" 1.0.1
grep -q '^warn  SEMVER: 1.0.1 is a PATCH release over v1.0.0' "$W/2" && grep -q '^warn    - data/cli/presets.tsv (an option table)' "$W/2" \
  && grep -q 'release it as 1.1.0' "$W/2" && grep -q '^rc=0' "$W/2" \
  && ok "data/cli/ in a patch: a loud warning naming it, 1.1.0 suggested, exit 0" || bad "data/cli/ in a patch" "$W/2"

# 3. the manifest gains and loses an option
case_ 3; manifest 1.0.1 newopt; commit p3
check "$W/3" 1.0.1
grep -q 'params.generated.json (the option manifest: new: -newopt)' "$W/3" && ok "a new option in the manifest is named" || bad "a new option in the manifest" "$W/3"
case_ 3b; manifest 1.0.1; sed -i.bak 's/, {"name": "out"[^}]*}//' gui/src/params.generated.json; rm -f gui/src/params.generated.json.bak; commit p3b
check "$W/3b" 1.0.1
grep -q 'the option manifest: gone: -out' "$W/3b" && ok "a removed option in the manifest is named" || bad "a removed option in the manifest" "$W/3b"
case_ 3c; sed -i.bak 's/"name": "in", "type": "string", "default": ""/"name": "in", "type": "string", "default": "x"/' gui/src/params.generated.json; rm -f gui/src/params.generated.json.bak; commit p3c
check "$W/3c" 1.0.1
grep -q 'the option manifest: option metadata' "$W/3c" && ok "a changed default in the manifest warns" || bad "a changed default in the manifest" "$W/3c"

# 4. CHANGELOG entries: Changed default, Removed and Added warn; Fixed and Changed alone do not
case_ 4; changelog 1.0.1 "Changed default|-x is now on" "Removed|-y" "Added|-z" "Fixed|a crash"; commit p4
check "$W/4" 1.0.1
grep -q '"## 1.0.1" has 1 "Changed default" entry (-x is now on' "$W/4" && grep -q '"## 1.0.1" has 1 "Removed" entry' "$W/4" \
  && grep -q '"## 1.0.1" has 1 "Added" entry' "$W/4" && ! grep -q '"Fixed"' "$W/4" \
  && ok "CHANGELOG Changed default/Removed/Added entries warn, Fixed does not" || bad "CHANGELOG entries" "$W/4"
case_ 4b; changelog 1.0.1 "Changed|CI only" "Fixed|a crash"; commit p4b
check "$W/4b" 1.0.1
grep -q '^ok    semver: 1.0.1 is a patch release over v1.0.0 and changes no' "$W/4b" && ! grep -q '^warn' "$W/4b" && ok "CHANGELOG Changed/Fixed only: no warning" || bad "CHANGELOG Changed/Fixed only" "$W/4b"

case_ 4c; changelog 1.0.1 "Added options|-new_option" "New opt-in options|-other" "Changed output when an option is given|tags" "Fixed|x"; commit p4c
check "$W/4c" 1.0.1
grep -q '"Added options" entry' "$W/4c" && grep -q '"New opt-in options" entry' "$W/4c" && grep -q '"Changed output when an option is given" entry' "$W/4c" \
  && ok "CHANGELOG heading variants about options and output warn" || bad "CHANGELOG heading variants" "$W/4c"

# 5. the score baseline: moved to the last release = a note; suspended, a scope_drop, another version, another
#    asset or a second version= line (score-baseline.sh reads the last one) = a warning
case_ 5; printf 'version=1.0.0\nasset=FASTag-1.0.0-linux-x64.tar.gz\n' > .github/env/score-baseline; commit p5
check "$W/5" 1.0.1
grep -q 'note  semver: .github/env/score-baseline moved to v1.0.0' "$W/5" && ! grep -q '^warn' "$W/5" \
  && ok "the score pin moved to the last release: a note, no warning" || bad "score pin moved to the last release" "$W/5"
case_ 5b; printf 'version=1.0.0\nasset=a.tar.gz\nsuspended=PR 9: deliberate output change\n' > .github/env/score-baseline; commit p5b
check "$W/5b" 1.0.1
grep -q '^warn    - .github/env/score-baseline (the score baseline is suspended' "$W/5b" && ok "a suspended score pin warns" || bad "a suspended score pin" "$W/5b"
case_ 5e; printf 'version=1.0.0\nasset=FASTag-1.0.0-linux-x64.tar.gz\nscope_drop=PR 9: OpenMS re-pin\n' > .github/env/score-baseline; commit p5e
check "$W/5e" 1.0.1
grep -q '^warn    - .github/env/score-baseline (scope_drop: CI compares only' "$W/5e" && grep -q '^rc=0' "$W/5e" \
  && ok "a score pin with scope_drop warns" || bad "a score pin with scope_drop" "$W/5e"
# ... also when the pin already had scope_drop at the last release and only something else changed since
git tag v1.0.1 && echo doc > README.md && commit p5f
check "$W/5f" 1.0.2
grep -q '^warn    - .github/env/score-baseline (scope_drop, unchanged since v1.0.1: CI compares only' "$W/5f" && grep -q '^rc=0' "$W/5f" \
  && ok "a score pin with scope_drop warns when unchanged since the last release" || bad "an unchanged score pin with scope_drop" "$W/5f"
git tag -d v1.0.1 > /dev/null
case_ 5c; printf 'version=1.0.0\nversion=1.0.1\nasset=FASTag-1.0.0-linux-x64.tar.gz\n' > .github/env/score-baseline; commit p5c
check "$W/5c" 1.0.1
grep -q '^warn    - .github/env/score-baseline (the score baseline now names 1.0.1' "$W/5c" && ok "a second version= line in the score pin warns" || bad "a second version= line" "$W/5c"
case_ 5d; printf 'version=1.0.0\nasset=other.tar.gz\n' > .github/env/score-baseline; commit p5d
check "$W/5d" 1.0.1
grep -q '^warn    - .github/env/score-baseline' "$W/5d" && ok "a score pin at the last version with another asset warns" || bad "score pin with another asset" "$W/5d"

# 6. node-gate refs: regenerated by the last release (digest and its BINARY file) = a note; a digest changed
#    alone, or refs of anything else = a warning
case_ 6; printf '# how these were made\n' > tools/gate-1.12/refs-dev/README.md; printf 'file tags.tsv bbb\n' > tools/gate-1.12/refs-dev/x.digest; printf 'Version: 1.0.0 (OpenMS y)\n' > tools/gate-1.12/refs-dev/BINARY.x.txt; commit p6
check "$W/6" 1.0.1
grep -q 'note  semver: tools/gate-1.12/ refs regenerated by v1.0.0' "$W/6" && ! grep -q '^warn' "$W/6" \
  && ok "gate refs regenerated by the last release: a note" || bad "gate refs by the last release" "$W/6"
case_ 6b; printf 'file tags.tsv ccc\n' > tools/gate-1.12/refs-dev/x.digest; printf 'Version: 1.0.1-dev (OpenMS y)\n' > tools/gate-1.12/refs-dev/BINARY.x.txt; commit p6b
check "$W/6b" 1.0.1
grep -q '^warn    - tools/gate-1.12/ (2 node-gate reference files' "$W/6b" && ok "gate refs of a development build warn" || bad "gate refs of a development build" "$W/6b"
case_ 6c; printf 'file tags.tsv HAND-EDITED\n' > tools/gate-1.12/refs-1.0.0/a.digest; commit p6c
check "$W/6c" 1.0.1
grep -q '^warn    - tools/gate-1.12/' "$W/6c" && ok "a digest changed without its BINARY file warns" || bad "a digest changed alone" "$W/6c"

# 7. tools/baseline_compat.sh: a BC_TABLE row warns (also in a second assignment), other edits are a note
case_ 7; printf "# the table\nBC_TABLE='a 1 - always\nb flag - always\nc flag - always'\nbc_x() { :; }\n" > tools/baseline_compat.sh; commit p7
check "$W/7" 1.0.1
grep -q '^warn    - tools/baseline_compat.sh BC_TABLE' "$W/7" && ok "a new BC_TABLE row warns" || bad "a new BC_TABLE row" "$W/7"
case_ 7c; printf "# the table\nBC_TABLE='a 1 - always\nb flag - always'\nBC_TABLE='z flag - always'\nbc_x() { :; }\n" > tools/baseline_compat.sh; commit p7c
check "$W/7c" 1.0.1
grep -q '^warn    - tools/baseline_compat.sh BC_TABLE' "$W/7c" && ok "a second BC_TABLE assignment warns" || bad "a second BC_TABLE assignment" "$W/7c"
case_ 7b; printf "# the table, explained\nBC_TABLE='a 1 - always\nb flag - always'\nbc_x() { true; }\n" > tools/baseline_compat.sh; commit p7b
check "$W/7b" 1.0.1
grep -q 'note  semver: tools/baseline_compat.sh changed outside BC_TABLE' "$W/7b" && ! grep -q '^warn' "$W/7b" \
  && ok "baseline_compat.sh outside BC_TABLE: a note" || bad "baseline_compat.sh outside BC_TABLE" "$W/7b"

# 2b. a file moved out of data/cli/ counts as removed there (no rename detection)
case_ 2b; mkdir -p data/new; git mv data/cli/presets.tsv data/new/presets.tsv; commit p2b
git config diff.renames true; check "$W/2b" 1.0.1; git config --unset diff.renames
grep -q '^warn    - data/cli/presets.tsv (an option table)' "$W/2b" && ok "a rename out of data/cli/ warns" || bad "a rename out of data/cli/" "$W/2b"

# 3d. the manifest is compared as JSON text: a default 1 -> true differs (equal in Python)
case_ 3d0; sed -i.bak 's/"name": "in", "type": "string", "default": ""/"name": "in", "type": "int", "default": 1/' gui/src/params.generated.json; rm -f gui/src/params.generated.json.bak; commit p3d0
sed -i.bak 's/"default": 1}/"default": true}/' gui/src/params.generated.json; rm -f gui/src/params.generated.json.bak; commit p3d
check "$W/3d" 1.0.1
grep -q 'the option manifest: option metadata' "$W/3d" && ok "a default 1 -> true in the manifest warns" || bad "a default 1 -> true" "$W/3d"

# 8. --allow-patch-with-changes: one ok line with the reason and the changes, no warning; a missing reason (or
# VERSION taken as the reason) is a usage error
git checkout -q c2
check "$W/8" --allow-patch-with-changes "owner: presets only reorder" 1.0.1
grep -q '^ok    semver: 1.0.1 is a patch release with changes (OVERRIDE --allow-patch-with-changes: owner: presets only reorder): data/cli/presets.tsv' "$W/8" \
  && ! grep -q '^warn' "$W/8" && ok "--allow-patch-with-changes silences the warning, printing the reason" || bad "--allow-patch-with-changes" "$W/8"
check "$W/8b" --allow-patch-with-changes 1.0.1
grep -q '^rc=2' "$W/8b" && ok "--allow-patch-with-changes without a reason: usage error" || bad "--allow-patch-with-changes without a reason" "$W/8b"

# 9. a minor release is not checked; the last tag is the newest one below VERSION that REF contains
check "$W/9" 1.1.0
grep -q '^ok    semver: 1.1.0 is a minor or major release over v1.0.0' "$W/9" && ! grep -q '^warn' "$W/9" \
  && ok "a minor release with changes: no warning" || bad "a minor release" "$W/9"
git checkout -q c1; git tag v1.0.1; git checkout -q -B c9 v1.0.1; printf 'db_reduction\tmax_tags\t7\n' >> data/cli/presets.tsv; commit p9
git tag v1.5.0 "$base"  # not below 1.0.2's minor: ignored; v1.0.1 is the last tag
check "$W/9b" 1.0.2
grep -q 'SEMVER: 1.0.2 is a PATCH release over v1.0.1' "$W/9b" && ok "the last tag is the newest one below VERSION" || bad "the last tag" "$W/9b"
check "$W/9c" 1.0.1 v1.0.1
grep -q 'over v1.0.0 and changes no' "$W/9c" && ok "VERSION already tagged: compared with the tag before it" || bad "VERSION already tagged" "$W/9c"

# 9d. REF lacks a newer release below VERSION (here v1.0.1, on another branch): a warning, not silence
check "$W/9d" 1.0.2 c2
grep -q '^warn  SEMVER: c2 does not contain v1.0.1' "$W/9d" && ok "a newer release tag REF lacks warns" || bad "a newer release tag REF lacks" "$W/9d"
# 9e. no release tag at all: a warning
R2="$W/notags"; mkdir -p "$R2"; (cd "$R2" && git init -q -b main . && git config core.hooksPath /dev/null && echo x > f && git add f && git commit -qm x)
(cd "$R2" && bash "$SC" 1.0.1) > "$W/9e" 2>&1
grep -q '^warn  SEMVER: no release tag below 1.0.1' "$W/9e" && ok "no release tag: a warning" || bad "no release tag" "$W/9e"

# 10. release-preflight.sh: check (8) runs semver-check.sh and forwards the override (--only-semver: that check
#     alone, no network), and refuses the option without a reason. The scripts run from this repository's tools/.
cp "$ROOT/tools/release-preflight.sh" "$ROOT/tools/semver-check.sh" tools/
out=$(bash tools/release-preflight.sh --allow-patch-with-changes 2>&1); rc=$?
[ $rc = 2 ] && echo "$out" | grep -q 'needs a reason' && ok "release-preflight.sh: --allow-patch-with-changes needs a reason" \
  || { echo "$out" > "$W/10"; bad "release-preflight.sh --allow-patch-with-changes" "$W/10"; }
bash tools/release-preflight.sh --only-semver 1.0.1 c2 > "$W/10b" 2>&1; echo "rc=$?" >> "$W/10b"
grep -q '^warn  SEMVER: 1.0.1 is a PATCH release over v1.0.0' "$W/10b" && grep -q '^warn    - data/cli/presets.tsv' "$W/10b" && grep -q '^rc=0' "$W/10b" \
  && ok "release-preflight.sh check (8): the warning, exit 0" || bad "release-preflight.sh check (8)" "$W/10b"
bash tools/release-preflight.sh --only-semver --allow-patch-with-changes "owner: reason with spaces" 1.0.1 c2 > "$W/10c" 2>&1
grep -q '^ok    semver: 1.0.1 is a patch release with changes (OVERRIDE --allow-patch-with-changes: owner: reason with spaces)' "$W/10c" \
  && ! grep -q '^warn' "$W/10c" && ok "release-preflight.sh forwards --allow-patch-with-changes" || bad "release-preflight.sh forwards the override" "$W/10c"

echo "semver_check_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
