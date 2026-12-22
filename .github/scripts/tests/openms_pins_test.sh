#!/usr/bin/env bash
# shellcheck disable=SC2015,SC2181  # ok/bad never fail: A && ok || bad is the intent
# openms-pins.py against copies of this repository's workflows in a scratch
# git repository: what it must decide for a pull request.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; sed 's/^/     /' "$W/out"; }
mkdir -p "$W/r/.github"
cp -R "$ROOT/.github/workflows" "$ROOT/.github/env" "$ROOT/.github/scripts" "$W/r/.github/"
cd "$W/r" || exit 1
git init -q && git add -A && git -c user.name=t -c user.email=t@t commit -qm base || exit 1
BASE=$(git rev-parse HEAD)
P=.github/env/openms-prebuilt.sha256
run() { python3 .github/scripts/openms-pins.py "$@" > "$W/out" 2>&1; }
reset() { git checkout -q -- .; }
# Pin every key the workflows compute (the repository may be mid-bump).
python3 .github/scripts/openms-pins.py | sed -n 's/^  | [^|]* | [^|]* | \(.*\) |$/\1/p' \
  | while read -r k; do grep -q "  $k\$" "$P" || echo "$(printf '%064d' 0)  $k" >> "$P"; done
git -c user.name=t -c user.email=t@t commit -qam pinned >/dev/null; BASE=$(git rev-parse HEAD)

run --base "$BASE" && ok "every key pinned: passes" || bad "every key pinned: passes"
[ "$(grep -c 'pinned |' "$W/out")" -ge 4 ] && ok "four or more legs (linux-x64, linux-arm64, macos-arm64, windows-x64)" || bad "four or more legs"

grep -v 'windows-x64-openms-' "$P" > "$W/p" && cp "$W/p" "$P"
run --base "$BASE"; [ $? = 1 ] && grep -q '::error title=OpenMS install not pinned (windows-x64)' "$W/out" \
  && ok "a key the base had, unpinned: fails, names the leg" || bad "a key the base had, unpinned: fails"
run; [ $? = 1 ] && ok "no --base: any missing pin fails" || bad "no --base: any missing pin fails"
run --warn; [ $? = 0 ] && grep -q '::warning title=OpenMS install not pinned (windows-x64)' "$W/out" \
  && ok "--warn (main pushes): a missing pin warns, passes" || bad "--warn: a missing pin warns, passes"
run --warn --base "$BASE"; [ $? = 1 ] && ok "--warn with --base: refused" || bad "--warn with --base: refused"
reset

for f in ci windows; do sed -i.bak 's/^  OPENMS_REF: [0-9a-f]\{40\}$/  OPENMS_REF: 1111111111111111111111111111111111111111/' .github/workflows/$f.yml; sed -i.bak "s/inputs.openms_ref || '[0-9a-f]\{40\}'/inputs.openms_ref || '1111111111111111111111111111111111111111'/" .github/workflows/$f.yml; done
run --base "$BASE"; rc=$?
[ $rc = 0 ] && [ "$(grep -c '::warning title=OpenMS install not pinned yet' "$W/out")" -ge 4 ] \
  && ok "a pin bump: new keys warn, pass" || bad "a pin bump: new keys warn, pass (rc $rc)"
reset

echo '# a comment' >> .github/env/openms.yml
run --base "$BASE"; [ $? = 0 ] && grep -q '::warning' "$W/out" \
  && ok "openms.yml changed: every key moves (warning)" || bad "openms.yml changed: every key moves"
reset

# A bump that pins its new keys at once without a dependency release: those digests cannot be main's.
mkdir -p "$W/bin" "$W/f"; cp "$ROOT/.github/scripts/tests/stub-gh" "$W/bin/gh"; chmod +x "$W/bin/gh"
export PATH="$W/bin:$PATH" GH_FIXTURES="$W/f" GITHUB_REPOSITORY=o/r GH_TOKEN=x
for f in ci windows; do sed -i.bak 's/^  OPENMS_REF: [0-9a-f]\{40\}$/  OPENMS_REF: 1111111111111111111111111111111111111111/' .github/workflows/$f.yml; sed -i.bak "s/inputs.openms_ref || '[0-9a-f]\{40\}'/inputs.openms_ref || '1111111111111111111111111111111111111111'/" .github/workflows/$f.yml; done
python3 .github/scripts/openms-pins.py | sed -n 's/^  | [^|]* | [^|]* | \(.*\) |$/\1/p' | while read -r k; do echo "$(printf '%064d' 1)  $k" >> "$P"; done
run --base "$BASE"; [ $? = 1 ] && grep -q '::error title=OpenMS install pinned too early' "$W/out" \
  && ok "a bump that pins its new keys without a dependency release: fails" || bad "a bump that pins its new keys without a dependency release: fails"
reset
# The same new pins are allowed when the main-built dependency prerelease already has every new install.
for f in ci windows; do sed -i.bak 's/^  OPENMS_REF: [0-9a-f]\{40\}$/  OPENMS_REF: 1111111111111111111111111111111111111111/' .github/workflows/$f.yml; sed -i.bak "s/inputs.openms_ref || '[0-9a-f]\{40\}'/inputs.openms_ref || '1111111111111111111111111111111111111111'/" .github/workflows/$f.yml; done
python3 .github/scripts/openms-pins.py | sed -n 's/^  | [^|]* | [^|]* | \(.*\) |$/\1/p' | while read -r k; do echo "$(printf '%064d' 1)  $k" >> "$P"; done
mkdir -p "$W/repro/openms-install/lib"; echo lib > "$W/repro/openms-install/lib/libOpenMS.so"
python3 .github/scripts/det-tar.py create "$W/repro/openms-install" "$W/repro.tar.gz" > /dev/null
DG=$(python3 .github/scripts/det-tar.py digest "$W/repro/openms-install")
for k in $(python3 .github/scripts/openms-pins.py | sed -n 's/^  | [^|]* | [^|]* | \(.*\) |$/\1/p'); do
  mkdir -p "$GH_FIXTURES/release-assets/deps-openms-11111111"
  cp "$W/repro.tar.gz" "$GH_FIXTURES/release-assets/deps-openms-11111111/$k.tar.gz"
  sed -i.bak "s/^[0-9a-f]\{64\}  $k/$DG  $k/" "$P"
done
python3 - <<'PY'
import json, re, subprocess
out = subprocess.check_output(['python3', '.github/scripts/openms-pins.py'], text=True)
keys = re.findall(r'\| ([^|]+) \|$', out, re.M)
assets = [{'id': i + 1, 'name': k + '.tar.gz', 'size': 1, 'state': 'uploaded'} for i, k in enumerate(keys)]
json.dump({'id': 77, 'prerelease': True, 'draft': False, 'tag_name': 'deps-openms-11111111'}, open('/tmp/openms-pins-release.json', 'w'))
json.dump(assets, open('/tmp/openms-pins-assets.json', 'w'))
json.dump([{'id': 77, 'tag_name': 'deps-openms-11111111', 'draft': False, 'prerelease': True, 'assets': assets}], open('/tmp/openms-pins-release-state.json', 'w'))
PY
cp /tmp/openms-pins-release.json "$GH_FIXTURES/repos_o_r_releases_tags_deps-openms-11111111.json"
cp /tmp/openms-pins-assets.json "$GH_FIXTURES/repos_o_r_releases_77_assets_per_page_100.json"
cp /tmp/openms-pins-release-state.json "$GH_FIXTURES/releases.state.json"
mkdir -p openms-install; echo keep > openms-install/existing
run --base "$BASE"; [ $? = 0 ] && grep -q 'contains and verifies every new install' "$W/out" \
  && ok "a first pin with every dependency asset already published: passes" || bad "a first pin with every dependency asset already published: passes"
[ -f openms-install/existing ] && ok "first-pin verification leaves an existing local install alone" || bad "first-pin verification deleted the local install"
sed -i.bak "s/$DG/0000000000000000000000000000000000000000000000000000000000000000/g" "$P"
run --base "$BASE"; [ $? = 1 ] && grep -q '::error title=OpenMS install pinned too early' "$W/out" \
  && ok "a first pin whose archive digest differs from the pin: fails" || bad "a first pin whose archive digest differs from the pin: fails"
reset

# A key that is new but had a (stale) line in the base: changing its digest
# in the same change is still too early.
setref() { for f in ci windows; do sed -i.bak "s/^  OPENMS_REF: [0-9a-f]\{40\}\$/  OPENMS_REF: $1/" .github/workflows/$f.yml; sed -i.bak "s/inputs.openms_ref || '[0-9a-f]\{40\}'/inputs.openms_ref || '$1'/" .github/workflows/$f.yml; done; }
setref 3333333333333333333333333333333333333333
nk=$(python3 .github/scripts/openms-pins.py | sed -n 's/^  | windows-x64 | [^|]* | \(.*\) |$/\1/p')
setref 4444444444444444444444444444444444444444
echo "$(printf '%064d' 4)  $nk" >> "$P"
git -c user.name=t -c user.email=t@t commit -qam stale-line >/dev/null; B3=$(git rev-parse HEAD)
setref 3333333333333333333333333333333333333333
sed -i.bak "s/^$(printf '%064d' 4)  /$(printf '%064d' 5)  /" "$P"
run --base "$B3"; [ $? = 1 ] && grep -q 'pinned too early (windows-x64)' "$W/out" \
  && ok "a stale base line for a new key, digest changed: fails" || bad "a stale base line for a new key, digest changed: fails"
git reset -q --hard "$BASE"; rm -f .github/workflows/*.bak .github/env/*.bak

# The same key twice: openms-prebuilt.sh would take the first line.
k=$(grep -m1 'windows-x64-openms-' "$P" | awk '{print $2}')
{ echo "$(printf '%064d' 2)  $k"; cat "$P"; } > "$W/p" && cp "$W/p" "$P"
run --base "$BASE"; [ $? = 1 ] && grep -q 'twice' "$W/out" && ok "a key pinned twice: fails" || bad "a key pinned twice: fails"
reset

# .gitattributes keeps openms.yml LF on Windows: the Windows key moves (warning).
echo '.github/env/openms.yml -text' > .gitattributes
run --base "$BASE"; rc=$?
[ $rc = 0 ] && grep -q '::warning title=OpenMS install not pinned yet (windows-x64)' "$W/out" \
  && ! grep -q '::warning title=OpenMS install not pinned yet (linux-x64)' "$W/out" \
  && ok "openms.yml -text: only the Windows key moves" || bad "openms.yml -text: only the Windows key moves (rc $rc)"
rm -f .gitattributes; reset

sed -i.bak 's/^  OPENMS_REF: [0-9a-f]\{40\}$/  OPENMS_REF: 2222222222222222222222222222222222222222/' .github/workflows/windows.yml
sed -i.bak "s/inputs.openms_ref || '[0-9a-f]\{40\}'/inputs.openms_ref || '2222222222222222222222222222222222222222'/" .github/workflows/windows.yml
run --base "$BASE"; [ $? = 1 ] && grep -q 'lockstep' "$W/out" \
  && ok "OPENMS_REF differs between ci.yml and windows.yml: fails" || bad "OPENMS_REF lockstep"
reset; rm -f .github/workflows/*.bak

# A renamed key step: the platform must not drop out of the check silently.
sed -i.bak 's/name: OpenMS cache key$/name: OpenMS key (renamed)/' .github/workflows/windows.yml
run --base "$BASE"; [ $? = 1 ] && grep -q "caches openms-install without a step named 'OpenMS cache key'" "$W/out" \
  && ok "a renamed Windows key step: fails" || bad "a renamed Windows key step: fails"
reset; rm -f .github/workflows/*.bak

# The keys, computed here without the checker: actions' hashFiles() of one
# file is sha256 over the file's raw sha256; Windows checks openms.yml out
# with CRLF; the recipe suffix is the sha256 of the recipe without CRs.
sha() { if command -v sha256sum >/dev/null; then sha256sum | cut -d' ' -f1; else shasum -a 256 | cut -d' ' -f1; fi; }
hf() { sha | xxd -r -p | sha; }
envv() { sed -n "s/^  $1: \"\{0,1\}\([^\"]*\)\"\{0,1\}\$/\1/p" "$2"; }
REF=$(envv OPENMS_REF .github/workflows/ci.yml); SDK=$(envv DOTNET_SDK_VERSION .github/workflows/ci.yml)
MIN=$(envv MACOS_MIN_VERSION .github/workflows/ci.yml); WSDK=$(envv DOTNET_SDK_VERSION .github/workflows/windows.yml)
H_LF=$(hf < .github/env/openms.yml)
H_CRLF=$(perl -pe 's/(?<!\r)\n/\r\n/' .github/env/openms.yml | hf)
R_UNIX=$(tr -d '\r' < .github/scripts/build-openms.sh | sha | cut -c1-16)
R_WIN=$(tr -d '\r' < .github/scripts/build-openms-windows.sh | sha | cut -c1-16)
{ python3 -c 'import json,re,sys; s=open(".github/workflows/ci.yml").read(); [print(l["name"], l["toolchain"]) for l in json.loads(re.search(r"legs=\x27(\[.*?\])\x27", s, re.S).group(1))]' \
    | while read -r name tc; do echo "openms-$REF-$name-$tc-$H_LF-osx$MIN-vendor-dotnet$SDK-recipe$R_UNIX-v2"; done
  echo "windows-x64-openms-$REF-msvc2022-$H_CRLF-vendor-dotnet$WSDK-recipe$R_WIN-v2"; } | sort > "$W/want"
python3 .github/scripts/openms-pins.py --warn | sed -n 's/^  | [^|]* | [^|]* | \(.*\) |$/\1/p' | sort > "$W/got"
if [ -s "$W/want" ] && [ "$(wc -l < "$W/want")" -ge 4 ] && cmp -s "$W/want" "$W/got"; then
  ok "the checker's keys equal the keys computed independently ($(wc -l < "$W/want" | tr -d ' '))"
else
  { echo "want:"; cat "$W/want"; echo "got:"; cat "$W/got"; } > "$W/out"; bad "the checker's keys equal the keys computed independently"
fi

echo "openms_pins_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
