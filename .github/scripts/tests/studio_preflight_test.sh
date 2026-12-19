#!/usr/bin/env bash
# The Studio preflight (tools/studio-preflight.sh, doc/CI.md "The Studio
# preflight") replays ci.yml's macOS jobs with its own expression evaluator.
# This keeps the two in step: every macOS step's `if:`, `env:`, `with:` and
# `run:` expressions must evaluate (a construct the evaluator lacks fails
# here, on the pull request that adds it, not on the Studio), the plan's
# overrides must name existing steps, and the evaluator's semantics hold on
# GitHub's documented cases. Needs python3 with PyYAML.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
python3 -c 'import yaml' 2>/dev/null || python3 -m pip install -q --user pyyaml==6.0.2 >/dev/null 2>&1 \
  || python3 -m pip install -q --user --break-system-packages pyyaml==6.0.2 >/dev/null 2>&1 \
  || { echo "studio_preflight_test: no PyYAML"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 "$ROOT/tools/studio-preflight/plan.py" "$ROOT/.github/workflows/ci.yml" T0 0000000000000000000000000000000000000000 0.0.0 > "$T/plan.json" \
  || { echo "FAIL: plan.py"; exit 1; }
python3 - "$T/plan.json" "$ROOT" <<'PY'
import json, os, re, sys, tempfile
sys.path.insert(0, os.path.join(sys.argv[2], "tools", "studio-preflight"))
import driver as D
p = json.load(open(sys.argv[1]))
root = tempfile.mkdtemp()
p.update(runner_dir=root, cache_dir=root + "/c", job_path="/usr/bin:/bin", studio_python="/usr/bin/python3",
         runner_env={}, config_checks=[])
d = D.Driver(p, root)
d.secrets = {k: "x" for k in ("MACOS_CERTIFICATE_BASE64", "MACOS_CERTIFICATE_PASSWORD", "MACOS_SIGNING_IDENTITY",
                              "MACOS_APPLE_ID", "MACOS_TEAM_ID", "MACOS_NOTARY_PASSWORD")}
bad, ran, mm = [], set(), []
for job, idx, g in p["sequence"]:
    d.job = job
    s = p["jobs"][job]["steps"][idx]
    d.cur_env = {k: D.as_str(v) for k, v in p["workflow_env"].items()}
    try:
        if d.condition(s):
            ran.add(s.get("name") or s.get("uses"))
        for k, v in list((s.get("env") or {}).items()) + list((s.get("with") or {}).items()):
            D.interpolate(D.as_str(v), d.ctx)
        D.interpolate(s.get("run") or "", d.ctx)
        if str(s.get("uses", "")).startswith("mamba-org/setup-micromamba@"):
            mm.append(D.as_str(D.interpolate(D.as_str((s.get("with") or {}).get("micromamba-version", "")), d.ctx)))
    except D.ExprError as e:
        bad.append("%s/%s: %s" % (job, s.get("name") or s.get("uses"), e))
    if s.get("id") == "mac-signing":
        d.steps_ctx()["mac-signing"] = {"outputs": {"enabled": "true"}}
for b in bad:
    print("FAIL: unsupported expression in", b)
need = ["Build and install OpenMS", "Configure", "Build", "Test", "Bundle runtime dependencies for portability (macOS)",
        "Assert the macOS deployment target (macOS)", "Apple reachable through NSURLSession (studio)",
        "Import Apple Developer ID cert into CI keychain (macOS)",
        "Codesign FASTag with Developer ID + hardened runtime (macOS)", "Build, sign and notarize the desktop app (macOS)",
        "Delete signing keychain (macOS)", "Save OpenMS"]
for n in need:
    if n not in ran:
        print("FAIL: the preflight would not run", repr(n)); bad.append(n)
# The preflight installs ci.yml's pinned micromamba (MICROMAMBA_VERSION through the step's micromamba-version).
pin = D.as_str(p["workflow_env"].get("MICROMAMBA_VERSION", ""))
if not mm or any(v != pin for v in mm) or not re.fullmatch(r"\d+\.\d+\.\d+-\d+", pin):
    print("FAIL: the preflight's setup-micromamba steps install %r, not ci.yml's pin %r" % (mm, pin)); bad.append("micromamba")
R = "https://github.com/mamba-org/micromamba-releases/releases/"
for w, want in (({"micromamba-version": pin}, R + "download/%s/micromamba-osx-arm64" % pin),
                ({"micromamba-version": "2.10.0"}, R + "download/2.10.0-0/micromamba-osx-arm64"),
                ({}, R + "latest/download/micromamba-osx-arm64"),
                ({"micromamba-version": "latest"}, R + "latest/download/micromamba-osx-arm64"),
                ({"micromamba-url": "https://example.org/mm"}, "https://example.org/mm")):
    if D.micromamba_url(w) != want:
        print("FAIL: micromamba_url(%r) = %r, want %r" % (w, D.micromamba_url(w), want)); bad.append("micromamba_url")
# The evaluator against GitHub's documented semantics.
ctx = d.ctx
cases = [("'a' || 'b'", "a"), ("'' || 'b'", "b"), ("'a' && ''", ""), ("!cancelled()", True), ("1 == '1'", True),
         ("'ABC' == 'abc'", True), ("startsWith('refs/tags/v1', 'refs/tags/v')", True), ("null", None),
         ("fromJSON('[\"x\", \"y\"]')[1]", "y"), ("format('{0}-{1}', 'a', 2)", "a-2"),
         ("contains(fromJSON('[\"a\"]'), 'a')", True), ("needs.version.outputs.release != ''", False),
         ("matrix.name", "macos-arm64"), ("runner.environment == 'github-hosted'", False),
         # GitHub's coercion: different types compare as numbers.
         ("null == ''", True), ("null == '0'", True), ("null != ''", False), ("true == 1", True),
         ("'' == 0", True), ("'abc' == 0", False), ("null == null", True), ("!null == true", True),
         ("'abc' > 1", False), ("'3' >= 2", True)]
for expr, want in cases:
    got = D.evaluate(expr, ctx)
    if got != want:
        print("FAIL: %s = %r, want %r" % (expr, got, want)); bad.append(expr)
# /tmp in the steps goes to the run's tmp/, also behind ${X:-...}.
for src, want in (('x > /tmp/a.tsv', 'x > T/a.tsv'), ('"${OUT:-/tmp/f}"', '"${OUT:-T/f}"'),
                  ('cd /tmp && ls', 'cd T && ls'), ('$RUNNER_TEMP/tmp/x', '$RUNNER_TEMP/tmp/x'), ('/private/tmp/x', '/private/tmp/x')):
    got = D.TMP.sub("T", src)
    if got != want:
        print("FAIL: /tmp rewrite %r -> %r, want %r" % (src, got, want)); bad.append(src)
try:
    D.evaluate("someFunction(1)", ctx); print("FAIL: unknown function accepted"); bad.append("fn")
except D.ExprError:
    pass
print("studio_preflight_test: %d step(s) in the plan, %d run, micromamba %s, %s"
      % (len(p["sequence"]), len(ran), ",".join(sorted(set(mm))), "FAIL" if bad else "ok"))
sys.exit(1 if bad else 0)
PY
