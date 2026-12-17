#!/usr/bin/env bash
# The self-hosted studio runner (doc/CI.md, "The studio runner") as a policy
# over the workflow files and its hooks, so that a later edit cannot quietly
# widen it:
#   - only ci.yml, test-matrix.yml and gui-matrix.yml offer macos_runner
#     (default|github|studio), and they are exactly the workflows the
#     runner's job-started hook admits (tools/studio-runner/job-started.sh);
#   - the hook admits only the owner's push, same-repository pull request
#     and dispatch, never a fork's pull request, and both hooks take the
#     job's signing keychains out of the user's search list;
#   - two runners on the Studio: mac-studio (label studio: builds, signing,
#     GUI) and mac-studio-test (label studio-test): only ci.yml's test-macos
#     and promoted-smoke-macos are routed to studio-test (the same decision
#     and legs), the hook admits nothing else there, and neither job holds a
#     secret, signs, or touches a keychain; the smoke works in a clean room
#     that an always() step removes; both
#     hooks remove App Store Connect key material (asc-api-key.*) from the
#     runner's temp (studio_hooks_test.sh runs them);
#   - a job reaches the studio only through the run's decision (ci.yml job
#     version, gui-matrix.yml job plan, test-matrix's owner dispatch), which
#     checks the owner and refuses forks; nothing else names a self-hosted
#     label;
#   - the signing keychain: random password, search list recorded and
#     restored in an always() step, default keychain changed only on
#     GitHub-hosted, notary credentials as a keychain profile; Tauri imports
#     the certificate itself only on GitHub-hosted;
#   - gui-replay waits for its ci.yml build on Linux, not on the studio;
#   - no workflow runs on pull_request_target (none at all: restricted on
#     public repositories, and the owner keeps that policy), workflow_run or
#     issue_comment (base-repository context for outside input), except
#     release-finish.yml (gui-matrix's workflow_run) and post-release.yml
#     (build's workflow_run): GitHub-hosted, scripts only from the default
#     branch, no event value inside run, the PAT only in release-finish's job
#     apply and in post-release's one job (Environment release), whose only
#     other secret is the optional SWH_TOKEN, in its Software Heritage step
#     alone (doc/CI.md "Release finish and post-release"); and
#     release-notify.yml (workflow_run: job comment for dispatches on
#     release/*, no checkout, PR comments only; job tag-run for red v* push
#     runs of ci.yml and windows.yml, the default branch's scripts, comments,
#     issues and the one rerun; doc/CI.md "Release pull requests");
#   - the label in two hops: release-label.yml (pull_request labeled, the
#     owner's release-approved on this repository's release/* PR into main,
#     no permissions, an echo) and release-label-relay.yml (workflow_run of
#     it, the owner's successful run; actions: write only, no checkout, no
#     action, no secret; it only dispatches release-finish.yml on main);
#   - every release-candidate part records its runner (rc-manifest.py
#     --runner, self-hosted with the runner's name).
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
OWN = "(vars.RELEASE_OWNER || github.repository_owner)"
LABEL_IF = ("github.event.label.name == 'release-approved' && github.event.pull_request.state == 'open'"
            " && startsWith(github.event.pull_request.head.ref, 'release/')"
            " && github.event.pull_request.head.repo.full_name == github.repository && github.event.pull_request.base.ref == 'main'"
            " && github.event.sender.login == " + OWN)
RELAY_IF = ("github.event.workflow_run.conclusion == 'success' && github.event.workflow_run.event == 'pull_request'"
            " && github.event.workflow_run.head_repository.full_name == github.repository"
            " && startsWith(github.event.workflow_run.head_branch, 'release/')"
            " && github.event.workflow_run.actor.login == " + OWN +
            " && github.event.workflow_run.triggering_actor.login == " + OWN)
TAG_RUN_IF = ("github.event.workflow_run.event == 'push' && startsWith(github.event.workflow_run.head_branch, 'v')"
              " && github.event.workflow_run.head_repository.full_name == github.repository"
              " && (github.event.workflow_run.path == '.github/workflows/ci.yml' || github.event.workflow_run.path == '.github/workflows/windows.yml')"
              " && (github.event.workflow_run.conclusion == 'failure' || github.event.workflow_run.conclusion == 'timed_out'"
              " || github.event.workflow_run.conclusion == 'startup_failure' || github.event.workflow_run.conclusion == 'cancelled')")
DECIDED = ("needs.version.outputs.macos_runner == 'studio'", "needs.plan.outputs.macos_runner == 'studio'",
           "github.event_name == 'workflow_dispatch' && (inputs.macos_runner == 'studio' || (inputs.macos_runner != 'github' && (vars.MACOS_RUNNER == '' || vars.MACOS_RUNNER == 'studio'))) && github.actor == github.repository_owner && github.triggering_actor == github.repository_owner")
hook = open(os.path.join(root, "tools", "studio-runner", "job-started.sh")).read()
done_hook = open(os.path.join(root, "tools", "studio-runner", "job-completed.sh")).read()
hook_wfs = set(re.findall(r"okohlbacher/FASTag/\.github/workflows/([\w.-]+)@\*\)", hook))
check(hook_wfs == STUDIO, "the runner's hook admits exactly %s (has %s)" % (sorted(STUDIO), sorted(hook_wfs)))
check('case "$EV" in push|pull_request|workflow_dispatch) ;; *) deny' in hook, "the hook admits only push, pull_request and workflow_dispatch")
check('[ "$HREPO" = okohlbacher/FASTag ] || deny' in hook, "the hook refuses a fork's pull request")
check('[ "$PAUTH" = okohlbacher ] || deny' in hook, "the hook refuses a pull request someone else opened")
for x in ('[ "$ACTOR" = okohlbacher ] || deny', '[ "$TRIG" = okohlbacher ] || deny', '[ "$SENDER" = okohlbacher ] || deny',
          '[ "$REPO" = okohlbacher/FASTag ] || deny', '[ "$PREPO" = okohlbacher/FASTag ] || deny'):
    check(x in hook, "the hook checks %s" % x)
check("GITHUB_WORKSPACE" not in re.sub(r"#.*", "", hook), "the hook never takes a path from GITHUB_WORKSPACE")
for nm, h in (("job-started", hook), ("job-completed", done_hook)):
    check('security list-keychains -d user -s' in h and 'grep -v "^$R/"' in h,
          "%s: takes this runner's signing keychains out of the user's search list" % nm)
    check('T="$R/_work/_temp"' in h and h.count("-name 'asc-api-key.*'") >= 3 and "-exec rm -rf {} +" in h,
          "%s: removes asc-api-key.* from the runner's own temp (a fixed path)" % nm)
    check("NAME=$(/usr/bin/jq -r '.agentName // \"\"' \"$R/.runner\"" in h, "%s: knows its runner by the registered name (.runner)" % nm)
    check('[ "$NAME" != mac-studio ] || rm -rf /tmp/ci-bruker.tsv' in h, "%s: only mac-studio removes the build steps' /tmp names" % nm)
role = re.search(r'\n  mac-studio-test\)\n    case "\$\{WF%%@\*\}:\$\{GITHUB_JOB:-\}" in\n(.*?)\n    esac ;;', hook, re.S)
check(role is not None and role.group(1).splitlines() == [
          "      okohlbacher/FASTag/.github/workflows/ci.yml:test-macos) ;;",
          "      okohlbacher/FASTag/.github/workflows/ci.yml:promoted-smoke-macos) ;;",
          "      *) deny \"job '${GITHUB_JOB:-}' of '${WF%%@*}' on the test runner (it takes only ci.yml's test-macos and promoted-smoke-macos)\" ;;"],
      "the hook admits only ci.yml's test-macos and promoted-smoke-macos on mac-studio-test")
for nm, h in (("job-started", hook), ("job-completed", done_hook)):
    check('grep -F "$R/_work/") || mnt=' in h and '/usr/bin/hdiutil detach "$m" -force' in h,
          "%s: detaches disk images left mounted under the runner's work folder (only there)" % nm)
check(re.search(r'\*\) deny "runner', hook) is not None, "the hook refuses an unknown runner")

for name in sorted(os.listdir(wfdir)):
    if not name.endswith((".yml", ".yaml")):
        continue
    wf = load(name)
    on = wf.get(True, wf.get("on")) or {}
    events = set(on) if isinstance(on, dict) else set([on] if isinstance(on, str) else on)
    check("pull_request_target" not in events, "%s: no pull_request_target (restricted on public repositories; release-label.yml relays the label)" % name)
    default_ref = "${{ github.ref == format('refs/heads/{0}', github.event.repository.default_branch) && github.sha || github.event.repository.default_branch }}"
    if name == "release-label.yml":
        # Hop 1 of the label (doc/CI.md "Release finish and post-release"):
        # pull_request, not pull_request_target; the PR's own copy of this
        # file runs, so it holds no right and runs nothing but an echo.
        check(events == {"pull_request"} and on["pull_request"] == {"types": ["labeled"]}, "%s: pull_request labeled only" % name)
        check(list(wf["jobs"]) == ["label"], "%s: one job" % name)
        j = wf["jobs"]["label"]
        check(" ".join(str(j.get("if", "")).split()) == LABEL_IF, "%s: the exact label condition (owner, release/*, this repository, into main)" % name)
        check(wf.get("permissions") == {} and j.get("permissions") == {}, "%s: no permissions at all" % name)
        st = j.get("steps") or []
        check(len(st) == 1 and "uses" not in st[0] and "secrets." not in json.dumps(j) and "GH_TOKEN" not in json.dumps(j)
              and re.fullmatch(r'echo "[^"$]*(\$\w+[^"$]*)*"', (st[0].get("run") or "").strip()) is not None,
              "%s: one step, an echo, no token, no action" % name)
        continue
    if name == "release-label-relay.yml":
        # Hop 2: workflow_run (the default branch's file) of release-label,
        # the owner's successful pull_request run on release/*; it dispatches
        # release-finish.yml on main and nothing else.
        check(events == {"workflow_run"} and on["workflow_run"] == {"workflows": ["release-label"], "types": ["completed"]},
              "%s: workflow_run completed of release-label only" % name)
        check(list(wf["jobs"]) == ["relay"], "%s: one job" % name)
        j = wf["jobs"]["relay"]; jt = json.dumps(j)
        check(" ".join(str(j.get("if", "")).split()) == RELAY_IF, "%s: the exact relay condition" % name)
        check(j.get("permissions") == {"actions": "write"} and wf.get("permissions") == {}, "%s: relay has actions: write only" % name)
        check(str(j.get("runs-on", "")).startswith("ubuntu"), "%s: relay is GitHub-hosted" % name)
        steps = j.get("steps") or []
        check(len(steps) == 1 and "uses" not in steps[0] and "secrets." not in jt, "%s: relay is one run step: no checkout, no action, no secret" % name)
        allr = "\n".join(st.get("run") or "" for st in steps)
        check("${{" not in allr, "%s: relay passes event values through env, never ${{ }} in run" % name)
        check(re.findall(r"\bgh\s+\S+(?:\s+\S+)?", allr) == ["gh workflow run"] and "release-finish.yml -R \"$REPO\" --ref main" in allr
              and not re.search(r"\b(curl|wget|git|python3?|node|eval|source)\b", allr),
              "%s: relay only dispatches release-finish.yml on main" % name)
        continue
    if name == "release-notify.yml":
        check(events == {"workflow_run"} and on["workflow_run"] == {"workflows": ["build", "windows", "gui-matrix"], "types": ["completed"]},
              "%s: workflow_run completed of build, windows, gui-matrix only" % name)
        check(set(wf["jobs"]) == {"comment", "tag-run"}, "%s: jobs comment and tag-run" % name)
        for jn, j in wf["jobs"].items():
            cond = str(j.get("if", "")); jt = json.dumps(j)
            check("github.event.workflow_run.head_repository.full_name == github.repository" in cond, "%s: job %s takes only this repository's runs" % (name, jn))
            check(all("${{" not in (st.get("run") or "") for st in j.get("steps") or []), "%s: job %s passes event values through env, never ${{ }} in run" % (name, jn))
            check(str(j.get("runs-on", "")).startswith("ubuntu"), "%s: job %s is GitHub-hosted" % (name, jn))
            check("secrets." not in jt, "%s: job %s names no secret" % (name, jn))
            if jn == "comment":
                # Only a dispatch's run on a release/* branch (collaborators
                # only); no checkout; it may only read runs and comment.
                check("github.event.workflow_run.event == 'workflow_dispatch'" in cond and "startsWith(github.event.workflow_run.head_branch, 'release/')" in cond,
                      "%s: job %s runs only for a dispatch on release/*" % (name, jn))
                check("actions/checkout" not in jt, "%s: job %s checks out nothing" % (name, jn))
                check(j.get("permissions") == {"actions": "read", "pull-requests": "write"}, "%s: job %s may only read runs and comment" % (name, jn))
            else:
                # A red push run of a v* tag of ci.yml or windows.yml: report
                # it, and re-run a download failure once.
                for x in ("github.event.workflow_run.event == 'push'", "startsWith(github.event.workflow_run.head_branch, 'v')",
                          "github.event.workflow_run.path == '.github/workflows/ci.yml' || github.event.workflow_run.path == '.github/workflows/windows.yml'"):
                    check(x in cond, "%s: job %s requires %s" % (name, jn, x))
                check(" ".join(cond.split()) == TAG_RUN_IF, "%s: job %s has the exact tag-run condition" % (name, jn))
                steps = j.get("steps") or []
                check(len(steps) == 2 and str(steps[0].get("uses", "")).startswith("actions/checkout@")
                      and (steps[1].get("run") or "").strip() == "bash .github/scripts/tag-run-alarm.sh",
                      "%s: job %s is the checkout and tag-run-alarm.sh, nothing else" % (name, jn))
                check(j.get("permissions") == {"contents": "read", "actions": "write", "pull-requests": "write", "issues": "write"},
                      "%s: job %s: contents read; actions, pull-requests, issues write" % (name, jn))
                for st in j.get("steps") or []:
                    u = st.get("uses", "")
                    if u:
                        w = st.get("with") or {}
                        check(re.fullmatch(r"actions/checkout@[0-9a-f]{40}", u) is not None and w.get("ref") == default_ref
                              and w.get("persist-credentials") is False and w.get("sparse-checkout") == ".github/scripts",
                              "%s: job %s checks out only the default branch's scripts, no credentials" % (name, jn))
        check(wf.get("permissions") == {}, "%s: no default permissions" % name)
        continue
    if name in ("release-finish.yml", "post-release.yml"):
        # The release finisher and its follow-up (doc/CI.md "Release finish
        # and post-release"): base-repository context on purpose, so they
        # never check out or run pull request code.
        want = {"release-finish.yml": ({"workflow_run", "workflow_dispatch"}, ["gui-matrix"]),
                "post-release.yml": ({"workflow_run", "release", "workflow_dispatch"}, ["build"])}[name]
        check(events == want[0], "%s: triggers %s" % (name, sorted(want[0])))
        check(on["workflow_run"].get("workflows") == want[1] and on["workflow_run"].get("types") == ["completed"],
              "%s: workflow_run only of %s" % (name, want[1]))
        check(wf.get("permissions") == {}, "%s: no default permissions" % name)
        for jn, j in wf["jobs"].items():
            jt = json.dumps(j)
            check(str(j.get("runs-on", "")).startswith("ubuntu"), "%s: job %s is GitHub-hosted" % (name, jn))
            cond = str(j.get("if", ""))
            if "if" in j and "needs" not in j:
                check("github.event.workflow_run.head_repository.full_name == github.repository" in cond,
                      "%s: job %s takes only this repository's runs" % (name, jn))
                if name == "release-finish.yml":
                    for x in ("github.event.workflow_run.event == 'workflow_dispatch'", "startsWith(github.event.workflow_run.head_branch, 'release/')"):
                        check(x in cond, "%s: job %s requires %s" % (name, jn, x))
                else:
                    check("github.event.workflow_run.event == 'push'" in cond, "%s: job %s takes only push (tag) runs" % (name, jn))
            for st in j.get("steps") or []:
                u = st.get("uses", "")
                if u:
                    check(u.startswith("actions/checkout@") and re.fullmatch(r"actions/checkout@[0-9a-f]{40}", u) is not None,
                          "%s: job %s uses only a pinned actions/checkout" % (name, jn))
                    w = st.get("with") or {}
                    check(w.get("ref") == default_ref and w.get("persist-credentials") is False and w.get("sparse-checkout") == ".github/scripts",
                          "%s: job %s checks out only the default branch's scripts, no credentials" % (name, jn))
                check("${{" not in (st.get("run") or ""), "%s: job %s passes event values through env, never ${{ }} in run" % (name, jn))
            if name == "release-finish.yml":
                if jn == "apply":
                    check(j.get("environment") == "release" and j.get("needs") == "decide"
                          and "needs.decide.outputs.result == 'apply'" in cond, "%s: apply runs only after decide said apply, in Environment release" % name)
                else:
                    check("secrets." not in jt, "%s: job %s names no secret (only apply sees RELEASE_TOKEN)" % (name, jn))
            else:
                # The PAT once and, besides it, only the optional SWH bearer
                # token (low privilege: Software Heritage's rate limit), and
                # that only in the env of the step that asks Software Heritage.
                named = re.findall(r"secrets\.(\w*)", jt)
                check(j.get("environment") == "release" and named.count("RELEASE_TOKEN") == 1
                      and set(named) <= {"RELEASE_TOKEN", "SWH_TOKEN"} and named.count("SWH_TOKEN") <= 1,
                      "%s: job %s names RELEASE_TOKEN and, besides it, at most SWH_TOKEN, in Environment release" % (name, jn))
                sw = [st for st in j.get("steps") or [] if "secrets.SWH_TOKEN" in json.dumps(st)]
                check(len(sw) == named.count("SWH_TOKEN") and all(st.get("env") == {"SWH_TOKEN": "${{ secrets.SWH_TOKEN }}"}
                      and (st.get("run") or "").strip() == 'bash .github/scripts/post-release.sh swh "$TAG"' for st in sw),
                      "%s: job %s gives SWH_TOKEN only to its Software Heritage step (post-release.sh swh)" % (name, jn))
        continue
    check(not events & {"pull_request_target", "workflow_run", "issue_comment"},
          "%s: no pull_request_target / workflow_run / issue_comment trigger" % name)
    inputs = ((on.get("workflow_dispatch") or {}).get("inputs") or {}) if isinstance(on, dict) else {}
    mr = inputs.get("macos_runner")
    if name in STUDIO:
        check(bool(mr) and mr.get("type") == "choice" and mr.get("options") == ["default", "github", "studio"]
              and mr.get("default") == "default", "%s: input macos_runner (choice default|github|studio, default default)" % name)
    else:
        check(mr is None, "%s: no macos_runner input" % name)
    for jid, job in (wf.get("jobs") or {}).items():
        if name in STUDIO:
            check("uses" not in job, "%s/%s: not a reusable-workflow job (the hook's workflow check sees only the caller)" % (name, jid))
        ro = json.dumps(job.get("runs-on", ""))
        matrix = json.dumps((job.get("strategy") or {}).get("matrix", ""))
        reaches = "studio" in ro or "macos_legs" in matrix
        if reaches:
            check(name in STUDIO, "%s/%s: can reach the studio, in a studio workflow" % (name, jid))
            if "studio" in ro:
                check(any(d in json.loads(ro) for d in DECIDED),
                      "%s/%s: runs-on picks the studio only by the run's decision (owner, not a fork)" % (name, jid))
        else:
            check("self-hosted" not in ro and "self-hosted" not in matrix,
                  "%s/%s: names no self-hosted label" % (name, jid))
        for st in job.get("steps") or []:
            run = st.get("run") or ""
            for line in re.findall(r"rc-manifest\.py part[^\n]*", run):
                check("--runner" in line, "%s/%s: rc-manifest part records the runner" % (name, jid))
                if name in STUDIO:
                    check("format('self-hosted:{0}', runner.name)" in line, "%s/%s: rc-manifest part names a self-hosted runner" % (name, jid))

ci = load("ci.yml")
jobs = ci["jobs"]
v = {s.get("id"): s for s in jobs["version"]["steps"]}
mrun = v["mrunner"]["run"]
for x in ('[ "$EVENT" = pull_request ] && [ "$HEAD_REPO" != "$REPO" ]', '[ "$ACTOR" != "$OWNER" ] || [ "$TRIGGERING" != "$OWNER" ]',
          'push|pull_request|workflow_dispatch) r=studio', 'r=github', 'want=${VAR:-studio}',
          '[ "$EVENT" = pull_request ] && [ "$PR_AUTHOR" != "$OWNER" ]'):
    check(x in mrun, "ci.yml: mrunner has %s" % x)
check("github.event.pull_request.head.repo.full_name" in json.dumps(v["mrunner"]["env"]), "ci.yml: mrunner reads the pull request's head repository")
check("steps.mrunner.outputs.macos_runner" in json.dumps(v["legs"].get("env", {})) and
      'if [ "$MACOS_RUNNER" = studio ]' in v["legs"]["run"], "ci.yml: the studio labels go into the macOS legs only by mrunner")
check(json.dumps(jobs["build-macos"]["strategy"]["matrix"]) == json.dumps({"include": "${{ fromJSON(needs.version.outputs.macos_legs) }}"}),
      "ci.yml: build-macos runs on the macOS legs (label studio on the studio)")
check(json.dumps(jobs["test-macos"]["strategy"]["matrix"]) == json.dumps({"include": "${{ fromJSON(needs.version.outputs.macos_legs_test) }}"}),
      "ci.yml: test-macos runs on the macOS test legs (label studio-test on the studio)")
# What runs on mac-studio-test: the hook admits the job id test-macos, so the
# job itself must stay ctest: no secret, no signing, no notarization, no GUI.
tm = json.dumps(jobs["test-macos"]).lower()
for x in ("secrets.", "codesign", "notar", "keychain", "security ", "playwright", "webkit", "tauri", "certificate"):
    check(x not in tm, "ci.yml: test-macos (the test runner's only job) has no '%s'" % x)
# The tag's smoke of the promoted images: the test runner by the same
# decision and legs as test-macos, else macos-15; read access only, the token
# only in its download step, codesign only verifies, nothing of signing or
# keychains, a clean room (HOME, TMPDIR) removed by an always() step.
ps = jobs["promoted-smoke-macos"]
check(ps["runs-on"] == "${{ needs.version.outputs.macos_runner == 'studio' && fromJSON(needs.version.outputs.macos_legs_test)[0].runner || 'macos-15' }}",
      "ci.yml: promoted-smoke-macos runs on the test legs' runner (studio-test on the studio), else macos-15")
check(ps.get("permissions") == {"contents": "read", "actions": "read"}, "ci.yml: promoted-smoke-macos has read access only")
pj = json.dumps(ps).lower()
for x in ("secrets.", "keychain", "security ", "notarytool", "certificate", "playwright", "tauri build", "npm ", "--sign", "codesign -s", "sudo"):
    check(x not in pj, "ci.yml: promoted-smoke-macos has no '%s'" % x)
psteps = ps["steps"]
check([st.get("name") for st in psteps if "GH_TOKEN" in json.dumps(st)] == ["Fetch the promoted images"],
      "ci.yml: promoted-smoke-macos has the token only in its download step")
runs = "\n".join(st.get("run") or "" for st in psteps)
check(all(o == "--verify" for o in re.findall(r"\bcodesign\s+(-\S*)", runs))
      and runs.count("codesign --verify ") == 2,
      "ci.yml: promoted-smoke-macos's codesign only verifies (wherever it is called, also through a wrapper)")
names = [st.get("name") for st in psteps]
# Disk images only through dmg.sh (bounded: 1.23.2's tag run hung in hdiutil attach), leftovers detached by device.
check(not re.search(r"hdiutil\s+(attach|mount)\b", runs) and runs.count('bash "$DMG" attach ') == 2 and runs.count('bash "$DMG" detach ') == 2
      and "dmg.sh devices" in psteps[-1]["run"] and ps["timeout-minutes"] >= 45,
      "ci.yml: promoted-smoke-macos attaches and detaches its images through dmg.sh, the last step detaches by device")
check("The clean room" in names and names.index("The clean room") < names.index("Fetch the promoted images"),
      "ci.yml: promoted-smoke-macos makes its clean room before anything is fetched")
cr = psteps[names.index("The clean room")]["run"]
check('echo "HOME=$C/home"' in cr and 'echo "TMPDIR=$C/tmp/"' in cr, "ci.yml: the clean room gives the later steps an empty HOME and TMPDIR")
last = psteps[-1]
check(last.get("if") == "always()" and 'rm -rf "$C"' in last["run"] and "hdiutil detach" in last["run"] and "set +e" in last["run"]
      and 'exit 1' in last["run"], "ci.yml: promoted-smoke-macos's last step removes the clean room always() and fails on leftovers")
lr = v["legs"]["run"]
check(lr.count('"studio-test"') == 1 and 'mact=$(jq -c \'map(select(.name | startswith("macos")) | .runner = ["self-hosted", "macOS", "ARM64", "studio-test"])\'' in lr
      and "mact=$mac" in lr and 'echo "macos_legs_test=$mact"' in lr,
      "ci.yml: the legs step puts studio-test only into macos_legs_test, else the GitHub-hosted legs")
for wn in sorted(os.listdir(wfdir)):
    if wn.endswith((".yml", ".yaml")):
        txt = open(os.path.join(wfdir, wn)).read()
        n = txt.count("studio-test")
        check(n == 0 or (wn == "ci.yml" and "studio-test" not in json.dumps({k: j for k, j in jobs.items() if k != "version"})),
              "%s: only ci.yml's job version names studio-test" % wn)
steps = {st.get("name"): st for st in jobs["build-macos"]["steps"]}
imp = steps["Import Apple Developer ID cert into CI keychain (macOS)"]
check("openssl rand" in imp["run"] and "MACOS_KEYCHAIN_PASSWORD" not in json.dumps(imp),
      "ci.yml: the signing keychain has a random password")
check("keychains-before.txt" in imp["run"] and 'if [ "$RUNNER_ENVIRONMENT" = github-hosted ]; then\n  security default-keychain' in imp["run"],
      "ci.yml: the import records the search list and changes the default keychain only on GitHub-hosted")
check("store-credentials" in imp["run"] and "NOTARY_PROFILE" in imp["run"], "ci.yml: the notary credentials go into the job keychain")
dele = steps["Delete signing keychain (macOS)"]
check(dele["if"].startswith("always()") and "keychains-before.txt" in dele["run"] and "security list-keychains -d user -s" in dele["run"],
      "ci.yml: the cleanup runs always() and restores the search list")
tauri = steps["Build, sign and notarize the desktop app (macOS)"]
check("runner.environment == 'github-hosted' && secrets.MACOS_CERTIFICATE_BASE64" in tauri["env"]["APPLE_CERTIFICATE"],
      "ci.yml: Tauri imports the certificate itself only on GitHub-hosted")
gm = load("gui-matrix.yml")["jobs"]
prun = [st for st in gm["plan"]["steps"] if st.get("id") == "p"][0]["run"]
check('[ "$PR_AUTHOR" = "$OWNER" ]' in prun, "gui-matrix.yml: plan picks the studio only for the owner's own pull request")
check('[ "$HEAD_REPO" = "$REPO" ]' in prun and '[ "$ACTOR" = "$OWNER" ]' in prun and '[ "$TRIGGERING" = "$OWNER" ]' in prun,
      "gui-matrix.yml: plan picks the studio only for the owner's own runs, never a fork's pull request")
check("cli-ready" in json.dumps(gm["gui-replay"]["needs"]), "gui-matrix.yml: gui-replay waits for its build on Linux (cli-ready), not on the studio")
check("ubuntu" in json.dumps(gm["cli-ready"]["runs-on"]), "gui-matrix.yml: cli-ready runs on GitHub-hosted Linux")
print("studio_runner_test: %d passed, %d failed" % (passed, failed))
sys.exit(1 if failed else 0)
EOF
