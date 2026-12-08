#!/usr/bin/env bash
# The unsigned Windows build (owner decision 2026-12-08: SignPath dropped),
# read from windows.yml as it runs:
#   - no SignPath action, secret, input or signing step is left;
#   - the release-candidate fields keep their names and their value "none"
#     (job version's step rc and RC_META, the ship step's outputs, the
#     manifest's --meta, the promotion's verify), so a candidate made by the
#     windows.yml before the removal still matches;
#   - the asset names are unchanged;
# and rc-manifest.py, run on a candidate manifest as that earlier
# windows.yml wrote it, accepts it with the metas this one passes and refuses
# it with a signer.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
python3 -c 'import yaml' 2>/dev/null || python3 -m pip install -q --user pyyaml==6.0.2 >/dev/null 2>&1 \
  || python3 -m pip install -q --user --break-system-packages pyyaml==6.0.2 >/dev/null 2>&1 \
  || { echo "windows_unsigned_test: no PyYAML"; exit 1; }
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; [ -z "${2:-}" ] || sed 's/^/     /' "$2"; }

python3 - "$ROOT/.github/workflows/windows.yml" > "$W/structure" <<'EOF'
import json, re, sys, yaml
text = open(sys.argv[1]).read()
wf = yaml.safe_load(text)
jobs = wf["jobs"]
def say(c, m): print(("ok " if c else "bad ") + m)
inputs = (wf.get(True, wf.get("on")) or {})["workflow_dispatch"]["inputs"]
say("signing_policy" not in inputs, "no dispatch input signing_policy")
body = json.dumps(jobs)
say(not re.search(r"signpath/|secrets\.SIGNPATH|SIGNPATH_|inputs\.signing_policy|signpath-gate|WINDOWS_SIGNER", body),
    "no SignPath action, secret, variable, input or gate step")
say("SIGNPATH_PROJECT_SLUG" not in (wf.get("env") or {}), "no SIGNPATH_PROJECT_SLUG")
steps = lambda j: {s.get("id") or s.get("name"): s for s in jobs[j]["steps"]}
rc = steps("version")["rc"]["run"]
say(re.search(r"^\s*policy=none$", rc, re.M) and re.search(r"^\s*signer=none$", rc, re.M)
    and "RC_META=$(printf 'windows_signing_policy=%s\\nwindows_signer=%s' \"$policy\" \"$signer\")" in rc
    and 'echo "signing_policy=$policy"; echo "signer=$signer"' in rc, "job version: policy and signer none, RC_META as before")
out = jobs["windows-x64"]["outputs"]
say(out == {"signing_policy": "${{ steps.ship.outputs.policy }}", "signer": "${{ steps.ship.outputs.signer }}",
            "signer_thumbprint": "${{ steps.ship.outputs.thumbprint }}"}, "windows-x64's outputs: the three fields from the ship step")
ship = steps("windows-x64")["ship"]["run"]
say("$policy = 'none'; $signer = 'none'; $thumb = 'none'" in ship
    and all(f'"{k}=${v}" | Out-File' in ship for k, v in (("policy", "policy"), ("signer", "signer"), ("thumbprint", "thumb"))),
    "the ship step records none for all three")
say('"ship/FASTag-$($env:ASSET_VERSION)-gui-windows-x64-setup.exe"' in ship and 'Copy-Item "FASTag-$($env:ASSET_VERSION)-windows-x64.zip" ship/' in ship,
    "the ship step's asset names as before")
man = [s for j in jobs.values() for s in j.get("steps", []) if "rc-manifest.py merge" in (s.get("run") or "")]
say(len(man) == 1 and all(m in man[0]["run"] for m in ('--meta "windows_signing_policy=$POLICY"', '--meta "windows_signer=$SIGNER"',
    '--meta "windows_signer_thumbprint=$THUMB"', '--require "FASTag-$V-windows-x64.zip"', '--require "FASTag-$V-gui-windows-x64-setup.exe"')),
    "the candidate manifest's metas and required files as before")
ver = [s for j in jobs.values() for s in j.get("steps", []) if "rc-manifest.py verify" in (s.get("run") or "")]
say(len(ver) == 1 and '--meta "windows_signing_policy=$POLICY" --meta "windows_signer=$SIGNER"' in ver[0]["run"]
    and ver[0]["env"]["POLICY"] == "${{ needs.version.outputs.signing_policy }}" and ver[0]["env"]["SIGNER"] == "${{ needs.version.outputs.signer }}",
    "the promotion verifies policy and signer from job version")
say(not any("Get-AuthenticodeSignature" in (s.get("run") or "") for j in jobs.values() for s in j.get("steps", [])), "no signature check is left")
EOF
[ "$?" = 0 ] || bad "the structure check of windows.yml did not run to its end" "$W/structure"
[ "$(grep -c '^ok \|^bad ' "$W/structure")" = 10 ] || bad "the structure check reported $(grep -c '^ok \|^bad ' "$W/structure") of its 10 checks" "$W/structure"
while read -r r m; do [ "$r" = ok ] && ok "$m" || bad "$m"; done < "$W/structure"

# A candidate manifest as the windows.yml before the removal wrote it (unsigned: three times none).
M="$ROOT/.github/scripts/rc-manifest.py"
mkdir -p "$W/ship"; echo zip > "$W/ship/FASTag-9.9.9-windows-x64.zip"; echo exe > "$W/ship/FASTag-9.9.9-gui-windows-x64-setup.exe"
(cd "$W" && python3 "$M" part --job windows-x64 --runner github-hosted --group windows-x64 --artifact FASTag-gui-windows-x64-installer \
   --out part.json "FASTag-9.9.9-windows-x64.zip=ship/FASTag-9.9.9-windows-x64.zip" \
   "FASTag-9.9.9-gui-windows-x64-setup.exe=ship/FASTag-9.9.9-gui-windows-x64-setup.exe" \
 && python3 "$M" merge --out manifest.json --require FASTag-9.9.9-windows-x64.zip --require FASTag-9.9.9-gui-windows-x64-setup.exe --exact \
   --meta tree=t1 --meta version=9.9.9 --meta run_id=7 --meta run_attempt=1 --meta workflow_id=42 --meta workflow=windows \
   --meta commit=c1 --meta ref=refs/heads/release/9.9.9 --meta windows_signing_policy=none --meta windows_signer=none \
   --meta windows_signer_thumbprint=none part.json) > "$W/out" 2>&1 || bad "the earlier manifest could not be made" "$W/out"
python3 "$M" verify "$W/manifest.json" --tree t1 --version 9.9.9 --run-id 7 --workflow-id 42 --meta run_attempt=1 \
  --meta windows_signing_policy=none --meta windows_signer=none > "$W/out" 2>&1 \
  && ok "an earlier unsigned candidate verifies with this workflow's metas" || bad "an earlier unsigned candidate verifies" "$W/out"
if python3 "$M" verify "$W/manifest.json" --tree t1 --version 9.9.9 --run-id 7 --workflow-id 42 --meta run_attempt=1 \
  --meta windows_signing_policy=release-signing --meta "windows_signer=SignPath Foundation" > "$W/out" 2>&1; then
  bad "a signer that differs is refused" "$W/out"; else ok "a signer that differs is refused"; fi
echo "windows_unsigned_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
