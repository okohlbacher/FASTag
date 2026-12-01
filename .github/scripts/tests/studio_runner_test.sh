#!/usr/bin/env bash
# The self-hosted studio fallback (doc/CI.md) as a policy over the workflow
# files, so that a later edit cannot quietly widen it:
#   - only ci.yml, test-matrix.yml and gui-matrix.yml offer macos_runner
#     (github default, studio), and they are exactly the workflows the
#     runner's job-started hook admits (tools/studio-runner/job-started.sh);
#   - a job can reach the studio runner only through a workflow_dispatch with
#     macos_runner=studio, and no such job names a secret (the runner would
#     receive it), whatever shared (anchored) steps it reuses;
#   - no job that names a secret can reach the studio;
#   - nothing but those jobs names a self-hosted label;
#   - no workflow runs on pull_request_target, workflow_run or issue_comment
#     (base-repository context for outside input);
#   - a release candidate never comes from a studio dispatch, and every
#     release-candidate part records its runner (rc-manifest.py --runner).
# Needs python3 with PyYAML (installed with pip --user when missing).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
python3 -c 'import yaml' 2>/dev/null || python3 -m pip install -q --user pyyaml==6.0.2 >/dev/null 2>&1 \
  || python3 -m pip install -q --user --break-system-packages pyyaml==6.0.2 >/dev/null 2>&1 \
  || { echo "studio_runner_test: no PyYAML"; exit 1; }
exec python3 - "$ROOT" <<'EOF'
import json, os, re, sys, yaml

root = sys.argv[1]
wfdir = os.path.join(root, ".github", "workflows")
passed = failed = 0


def check(cond, what):
    global passed, failed
    if cond:
        passed += 1; print("ok   " + what)
    else:
        failed += 1; print("FAIL " + what)


def load(name):
    with open(os.path.join(wfdir, name)) as f:
        return yaml.safe_load(f)  # resolves the YAML anchors: a job's steps as they run


STUDIO = {"ci.yml", "test-matrix.yml", "gui-matrix.yml"}
DISPATCH_STUDIO = re.compile(r"github\.event_name == 'workflow_dispatch' && inputs\.macos_runner == 'studio'")
hook = open(os.path.join(root, "tools", "studio-runner", "job-started.sh")).read()
hook_wfs = set(re.findall(r"okohlbacher/FASTag/\.github/workflows/([\w.-]+)@refs/heads/\*\)", hook))
check(hook_wfs == STUDIO, "the runner's hook admits exactly %s (has %s)" % (sorted(STUDIO), sorted(hook_wfs)))
check('[ "$EV" = workflow_dispatch ]' in hook and '[ "$IN" = studio ]' in hook,
      "the hook admits only workflow_dispatch with macos_runner=studio")
check(hook.index("*@refs/heads/main) deny") < hook.index("ci.yml@refs/heads/*)"), "the hook refuses main before admitting a branch")
check("GITHUB_WORKSPACE" not in re.sub(r"#.*", "", hook), "the hook never takes a path from GITHUB_WORKSPACE")

for name in sorted(os.listdir(wfdir)):
    if not name.endswith((".yml", ".yaml")):
        continue
    wf = load(name)
    on = wf.get(True, wf.get("on")) or {}
    events = set(on) if isinstance(on, dict) else set([on] if isinstance(on, str) else on)
    check(not events & {"pull_request_target", "workflow_run", "issue_comment"},
          "%s: no pull_request_target / workflow_run / issue_comment trigger" % name)
    inputs = ((on.get("workflow_dispatch") or {}).get("inputs") or {}) if isinstance(on, dict) else {}
    mr = inputs.get("macos_runner")
    if name in STUDIO:
        check(bool(mr) and mr.get("type") == "choice" and mr.get("options") == ["github", "studio"]
              and mr.get("default") == "github", "%s: input macos_runner (choice github|studio, default github)" % name)
    else:
        check(mr is None, "%s: no macos_runner input" % name)
    for jid, job in (wf.get("jobs") or {}).items():
        if name in STUDIO:
            check("uses" not in job, "%s/%s: not a reusable-workflow job (the hook's workflow check sees only the caller)" % (name, jid))
        text = json.dumps(job)
        ro = json.dumps(job.get("runs-on", ""))
        matrix = json.dumps((job.get("strategy") or {}).get("matrix", ""))
        reaches = "studio" in ro or "macos_test_legs" in matrix
        secret = "secrets." in text
        if reaches:
            check(name in STUDIO, "%s/%s: can reach the studio, in a studio workflow" % (name, jid))
            check(not secret, "%s/%s: can reach the studio and names no secret" % (name, jid))
            check(job.get("cache-mode") in ("read", "none"), "%s/%s: can reach the studio and has a read-only cache token (cache-mode)" % (name, jid))
            if "studio" in ro:
                check(bool(DISPATCH_STUDIO.search(ro)), "%s/%s: runs-on picks the studio only on a dispatch with studio" % (name, jid))
        else:
            check("self-hosted" not in ro and "self-hosted" not in matrix,
                  "%s/%s: names no self-hosted label" % (name, jid))
        if secret:
            check(not reaches, "%s/%s: names a secret and never runs on the studio" % (name, jid))
        for st in job.get("steps") or []:
            run = st.get("run") or ""
            for line in re.findall(r"rc-manifest\.py part[^\n]*", run):
                check("--runner" in line, "%s/%s: rc-manifest part records the runner" % (name, jid))

ci = load("ci.yml")
jobs = ci["jobs"]
v = {s.get("id"): s for s in jobs["version"]["steps"]}
mrun = v["mrunner"]["run"]
check('[ "$EVENT" = workflow_dispatch ] && [ "$WANT" = studio ]' in mrun and "r=github" in mrun,
      "ci.yml: the studio is chosen only for a workflow_dispatch with macos_runner=studio")
for x in ('"$ACTOR" = "$OWNER"', '"$TRIGGERING" = "$OWNER"', "refs/heads/main) no", "refs/heads/*", '"$DRY" != true', '"$FULL" != true',
          '"$TAP" != true', '"$FORCE" != true', '-z "$PROMOTE_TO"', '-z "$PAIR"'):
    check(x in mrun, "ci.yml: a studio dispatch is refused unless %s" % x)
check("steps.mrunner.outputs.macos_runner" in json.dumps(v["legs"].get("env", {})) and
      'if [ "$MACOS_RUNNER" = studio ]' in v["legs"]["run"], "ci.yml: the studio labels go only into macos_test_legs, by mrunner")
check("macos_legs" in json.dumps(jobs["build-macos"]["strategy"]) and "macos_test_legs" not in json.dumps(jobs["build-macos"]),
      "ci.yml: build-macos (signing) always runs on the GitHub-hosted legs")
check("needs.version.outputs.macos_runner != 'studio'" in jobs["build-macos"]["if"], "ci.yml: build-macos skips on a studio dispatch")
check("needs.version.outputs.macos_runner != 'studio'" in jobs["test-macos"]["if"] and "macos_legs" in json.dumps(jobs["test-macos"]["strategy"])
      and "macos_test_legs" not in json.dumps(jobs["test-macos"]), "ci.yml: test-macos (cache writer) always GitHub-hosted, skipped on a studio dispatch")
tms = jobs["test-macos-studio"]
check(bool(DISPATCH_STUDIO.search(tms["if"])) and "needs.version.outputs.macos_runner == 'studio'" in tms["if"],
      "ci.yml: test-macos-studio runs only on an accepted studio dispatch")
bms = jobs["build-macos-studio"]
check(bool(DISPATCH_STUDIO.search(bms["if"])) and "needs.version.outputs.macos_runner == 'studio'" in bms["if"],
      "ci.yml: build-macos-studio runs only on an accepted studio dispatch")
names = [s.get("name") or s.get("uses", "") for s in bms["steps"]]
check(not any(re.search(r"sign|notar|keychain|release-candidate|desktop app|taxonomy", n or "", re.I) for n in names),
      "ci.yml: build-macos-studio has no signing, notarization, app or release step")
check("inputs.macos_runner != 'studio'" in jobs["release-candidate"]["if"], "ci.yml: no release candidate from a studio dispatch")
check("inputs.macos_runner != 'studio'" in ci["env"]["RC_CANDIDATE"], "ci.yml: RC_CANDIDATE is false on a studio dispatch")
print("studio_runner_test: %d passed, %d failed" % (passed, failed))
sys.exit(1 if failed else 0)
EOF
