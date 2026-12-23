#!/usr/bin/env bash
# tools/bump-version.sh on a copy of this tree's version files: every file
# names the new version, the citation metadata agrees, and a second run or a
# file that lost its field writes nothing.
set -u
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
F="CMakeLists.txt CITATION.cff codemeta.json CHANGELOG.md gui/package.json gui/package-lock.json gui/src-tauri/Cargo.toml gui/src-tauri/Cargo.lock gui/src-tauri/tauri.conf.json gui/src/params.generated.json"
# shellcheck disable=SC2086
(cd "$ROOT" && tar cf - $F tools/bump-version.sh tools/check_citation_metadata.py) | tar xf - -C "$W"
git -C "$W" init -q
pass=0; fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }
bash "$W/tools/bump-version.sh" 98.7.6 2031-02-03 > "$W/log" 2>&1 && ok "bump runs" || bad "bump failed: $(cat "$W/log")"
n=0; for f in $F; do grep -q '98\.7\.6' "$W/$f" && n=$((n + 1)); done
[ "$n" = 10 ] && ok "all ten files name the new version" || bad "$n of 10 files name the new version"
[ "$(grep -c '98\.7\.6' "$W/codemeta.json")" = 4 ] && [ "$(grep -c '2031-02-03' "$W/codemeta.json")" = 2 ] && grep -q '^date-released: 2031-02-03$' "$W/CITATION.cff" \
  && ok "codemeta's four version fields and the dates" || bad "codemeta/CITATION fields"
[ "$(grep -m1 '^## ' "$W/CHANGELOG.md")" = "## 98.7.6 (2031-02-03)" ] && ok "CHANGELOG is headed by the new section" || bad "CHANGELOG heading"
if python3 -c 'import yaml' 2>/dev/null; then
  python3 "$W/tools/check_citation_metadata.py" 98.7.6 "$W" > /dev/null 2>&1 && ok "citation metadata check agrees" || bad "check_citation_metadata.py"
fi
bash "$W/tools/bump-version.sh" 98.7.6 > /dev/null 2>&1 && bad "a second run to the same version must fail" || ok "already at the version: refused"
sed -i.bak 's/^version: .*/version: 0.0.0/' "$W/CITATION.cff"; cp "$W/CMakeLists.txt" "$W/before"
bash "$W/tools/bump-version.sh" 98.7.7 > /dev/null 2>&1 && bad "a missing field must fail" || { cmp -s "$W/CMakeLists.txt" "$W/before" && ok "a file without its field: nothing written" || bad "partial write"; }
echo "bump_version_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
