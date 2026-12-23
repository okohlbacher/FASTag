#!/usr/bin/env bash
# The unsigned Windows build (owner decision 2026-12-08: SignPath dropped),
# read from windows.yml as it runs:
#   - no SignPath action, secret, input or signing step is left;
#   - the ship step still records policy, signer and thumbprint as none;
#   - the asset names are unchanged.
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
out = jobs["windows-x64"]["outputs"]
say(out == {"signing_policy": "${{ steps.ship.outputs.policy }}", "signer": "${{ steps.ship.outputs.signer }}",
            "signer_thumbprint": "${{ steps.ship.outputs.thumbprint }}"}, "windows-x64's outputs: the three fields from the ship step")
ship = steps("windows-x64")["ship"]["run"]
say("$policy = 'none'; $signer = 'none'; $thumb = 'none'" in ship
    and all(f'"{k}=${v}" | Out-File' in ship for k, v in (("policy", "policy"), ("signer", "signer"), ("thumbprint", "thumb"))),
    "the ship step records none for all three")
say('"ship/FASTag-$($env:ASSET_VERSION)-gui-windows-x64-setup.exe"' in ship and 'Copy-Item "FASTag-$($env:ASSET_VERSION)-windows-x64.zip" ship/' in ship,
    "the ship step's asset names as before")
say(not any("Get-AuthenticodeSignature" in (s.get("run") or "") for j in jobs.values() for s in j.get("steps", [])), "no signature check is left")
EOF
[ "$?" = 0 ] || bad "the structure check of windows.yml did not run to its end" "$W/structure"
[ "$(grep -c '^ok \|^bad ' "$W/structure")" = 7 ] || bad "the structure check reported $(grep -c '^ok \|^bad ' "$W/structure") of its 7 checks" "$W/structure"
while read -r r m; do [ "$r" = ok ] && ok "$m" || bad "$m"; done < "$W/structure"

echo "windows_unsigned_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
