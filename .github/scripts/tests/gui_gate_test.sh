#!/usr/bin/env bash
# The Windows backend tests in "merge gate (gui)" (owner decision 2026-12-08,
# doc/CI.md "Pull requests and required checks"), read from the workflows as they run:
#   - gui-matrix.yml's gui-windows-backend runs ci.yml's gui-windows steps,
#     step for step, on the same runner with the same time limit, when job
#     plan says code=true; ci.yml's copy does not run on pull requests;
#   - merge-gate needs it, and its verdict step (run here with every result
#     combination) passes only when gui-windows-backend succeeded for
#     code=true and was skipped for code=false, and fails on any other code.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
python3 -c 'import yaml' 2>/dev/null || python3 -m pip install -q --user pyyaml==6.0.2 >/dev/null 2>&1 \
  || python3 -m pip install -q --user --break-system-packages pyyaml==6.0.2 >/dev/null 2>&1 \
  || { echo "gui_gate_test: no PyYAML"; exit 1; }
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; [ -z "${2:-}" ] || sed 's/^/     /' "$2"; }

python3 - "$ROOT/.github/workflows" "$W/verdict.sh" > "$W/structure" <<'EOF'
import sys, yaml
d = sys.argv[1]
ci = yaml.safe_load(open(f"{d}/ci.yml"))["jobs"]
gm = yaml.safe_load(open(f"{d}/gui-matrix.yml"))["jobs"]
a, b = ci["gui-windows"], gm.get("gui-windows-backend") or {}
def say(c, m): print(("ok " if c else "bad ") + m)
say(a["steps"] == b.get("steps"), "gui-windows-backend's steps equal ci.yml's gui-windows")
say(a["runs-on"] == b.get("runs-on") and a.get("timeout-minutes") == b.get("timeout-minutes"), "same runner and time limit")
say(b.get("needs") == "plan" and b.get("if") == "needs.plan.outputs.code == 'true'", "gui-windows-backend runs when plan's code is true")
say("github.event_name != 'pull_request'" in a["if"], "ci.yml's gui-windows does not run on pull requests")
say("code" in gm["plan"]["outputs"], "plan has output code")
g = gm["merge-gate"]
say(g["name"] == "merge gate (gui)" and "gui-windows-backend" in g["needs"] and "always()" in g["if"], "merge gate (gui) needs gui-windows-backend and always reports")
v = [s for s in g["steps"] if "run" in s and "WIN_BACKEND" in (s.get("env") or {})]
say(len(v) == 1, "one verdict step reads gui-windows-backend's result")
open(sys.argv[2], "w").write(v[0]["run"] if v else "exit 99")
EOF
while read -r r m; do [ "$r" = ok ] && ok "$m" || bad "$m"; done < "$W/structure"

# gate PLAN MODE LINUX CODE GUI_LINUX REPLAY_LINUX WIN_BACKEND: the verdict step, exit status.
gate() { env -i PATH=/usr/bin:/bin PLAN="$1" MODE="$2" LINUX="$3" CODE="$4" GUI_LINUX="$5" REPLAY_LINUX="$6" WIN_BACKEND="$7" \
  bash -e "$W/verdict.sh" > "$W/out" 2>&1; }
pass() { if gate "$@"; then ok "passes: $*"; else bad "passes: $*" "$W/out"; fi; }
fail() { if gate "$@"; then bad "fails: $*" "$W/out"; else ok "fails: $*"; fi; }
pass success none false true skipped skipped success      # a code change outside the GUI: the backend required
fail success none false true skipped skipped failure
fail success none false true skipped skipped skipped
fail success none false true skipped skipped cancelled
pass success none false false skipped skipped skipped     # documentation only / the release pull request
fail success none false false skipped skipped success     # ran although plan said no: the plan is wrong
pass success pr true true success success success         # a GUI change
fail success pr true true success success failure
pass success full true true success skipped success       # labelled
fail success none false '' skipped skipped skipped        # no code output
fail success none false yes skipped skipped success
fail failure none false false skipped skipped skipped     # plan failed
echo "gui_gate_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
