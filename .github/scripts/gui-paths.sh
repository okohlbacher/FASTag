#!/usr/bin/env bash
# gui-paths.sh <base sha> <head sha>
#
# Does the change from <base> to <head> touch what the release-only GUI
# checks of gui-matrix.yml test? Prints replay=true when it touches one of
# the replay's own paths (below), then gui=true when any path it adds,
# deletes or modifies (both sides of a rename) matches a glob below, or when
# it changes the OPENMS_REF line of ci.yml or windows.yml; gui=false
# otherwise. A missing revision or a git error prints gui=true (run the
# checks rather than skip them). Both revisions are fetched (shallow) by sha,
# as docs-only.sh does.
#
# Why these paths (release 1.18.0, doc/CI.md "GUI checks on pull requests"):
# a new output option (#217) needed an entry in gui/e2e-real/oracle.mjs, and
# a GUI spec (#210) needed Option-Tab on macOS WebKit; both surfaced only in
# the release candidate's gui-matrix.
set -uo pipefail
BASE="${1:-}"; HEAD="${2:-}"
hit() { echo "gui=true"; echo "gui-paths: $1" >&2; exit 0; }
[[ "$BASE" =~ ^[0-9a-f]{40}$ && "$HEAD" =~ ^[0-9a-f]{40}$ ]] || hit "no base/head revision"
for r in "$BASE" "$HEAD"; do
  git cat-file -e "$r^{commit}" 2>/dev/null || git fetch -q --no-tags --depth=1 origin "$r" 2>/dev/null || hit "cannot fetch $r"
done
pats=(
  # The GUI: its parameter manifest (src/params.generated.json), views, the
  # e2e and real-app specs and their oracle, the Rust backend and argv
  # builder, the toolchain (Playwright's version is in the lock file).
  'gui/src/*'
  'gui/e2e-real/*'
  'gui/e2e-web/*'
  'gui/src-tauri/src/*'
  'gui/src-tauri/examples/*'
  'gui/scripts/gen-params.mjs'
  'gui/package.json'
  'gui/package-lock.json'
  # Where the CLI declares its options (the manifest is generated from them).
  'src/*Options*'
  'src/CliParam.h'
  'src/FASTagTool.h'
  # The OpenMS pin and the libraries it is built with.
  '.github/env/*'
  # The checks themselves.
  '.github/workflows/gui-matrix.yml'
  '.github/scripts/gui-paths.sh'
  'tools/fetch_test_cli.sh'
)
# Paths that run only the Linux real-output replay (gui-matrix.yml mode
# replay; no studio job): the option table (removed and renamed names, 1.21,
# which the app's argv and History's replay must agree with) and the spec
# runner that writes the replay's outputs. Any path above runs it too.
replay_pats=(
  'data/cli/*'
  'test/spec/*'
)
d=$(mktemp); trap 'rm -f "$d"' EXIT
git diff --no-renames --name-only -z "$BASE" "$HEAD" > "$d" || hit "git diff failed"
replay=false
while IFS= read -r -d '' f; do
  for p in "${replay_pats[@]}"; do
    # shellcheck disable=SC2053  # the patterns are globs
    if [[ "$f" == $p ]]; then replay=true; echo "gui-paths: $f (replay)" >&2; fi
  done
done < "$d"
echo "replay=$replay"
while IFS= read -r -d '' f; do
  for p in "${pats[@]}"; do
    # shellcheck disable=SC2053  # the patterns are globs
    if [[ "$f" == $p ]]; then hit "$f"; fi
  done
done < "$d"
# From a file: a failed diff runs the checks, and no pipe can end early.
git diff --no-renames "$BASE" "$HEAD" -- .github/workflows/ci.yml .github/workflows/windows.yml > "$d" \
  || hit "git diff of the workflows failed"
n=$(grep -cE '^[-+][[:space:]]*OPENMS_(REF|PR):' "$d") || n=0
[ "$n" = 0 ] || hit "OPENMS_REF/OPENMS_PR in ci.yml or windows.yml"
echo "gui=false"
echo "gui-paths: no GUI, CLI option or OpenMS pin path" >&2
