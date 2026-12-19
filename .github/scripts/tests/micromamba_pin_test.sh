#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# shellcheck disable=SC2016  # the workflows' ${{ }} expressions, literally
# micromamba is pinned (owner 2026-12-19): every mamba-org/setup-micromamba
# step of every workflow installs `micromamba-version: ${{ env.MICROMAMBA_VERSION }}`,
# and each workflow with such a step sets MICROMAMBA_VERSION at its top to one
# release tag of mamba-org/micromamba-releases (X.Y.Z-N), the same in all of
# them (ci.yml and windows.yml move in lockstep). Without a pin every job
# installed whatever release was the latest that day. The check runs on the
# repository's workflows, then on altered copies that it must refuse.
# Needs python3 with PyYAML.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
cat > "$W/check.py" <<'PY'
import glob, os, re, sys, yaml
want = "${{ env.MICROMAMBA_VERSION }}"
bad, pins = [], {}
for wf in sorted(glob.glob(os.path.join(sys.argv[1], "*.yml"))):
    name = os.path.basename(wf)
    d = yaml.safe_load(open(wf, encoding="utf-8")) or {}
    n = 0
    for jn, j in (d.get("jobs") or {}).items():
        for s in (j or {}).get("steps") or []:
            if str(s.get("uses", "")).split("@")[0] != "mamba-org/setup-micromamba":
                continue
            n += 1
            got = (s.get("with") or {}).get("micromamba-version")
            if got != want:
                bad.append("%s job %s, step %r: micromamba-version is %r, not %r"
                           % (name, jn, s.get("name") or s["uses"], got, want))
            for where, env in (("job", j.get("env")), ("step", s.get("env"))):
                if "MICROMAMBA_VERSION" in (env or {}):
                    bad.append("%s job %s: the %s env sets MICROMAMBA_VERSION (only the workflow's top may)" % (name, jn, where))
    if n:
        v = str((d.get("env") or {}).get("MICROMAMBA_VERSION", ""))
        if not re.fullmatch(r"\d+\.\d+\.\d+-\d+", v):
            bad.append("%s: MICROMAMBA_VERSION %r is not a release tag X.Y.Z-N of mamba-org/micromamba-releases" % (name, v))
        pins[name] = v
        print("%s: %d setup-micromamba step(s), micromamba %s" % (name, n, v))
for need in ("ci.yml", "windows.yml"):
    if need not in pins:
        bad.append("%s has no setup-micromamba step (expected)" % need)
if len(set(pins.values())) > 1:
    bad.append("MICROMAMBA_VERSION differs between the workflows (lockstep): %s" % pins)
for b in bad:
    print("::error::" + b)
sys.exit(1 if bad else 0)
PY
chk() { python3 "$W/check.py" "$1" > "$W/out" 2>&1; }

chk "$ROOT/.github/workflows" && ok "the repository's workflows: every setup-micromamba step pinned, one version" \
  || bad "the repository's workflows" "$W/out"
cat "$W/out"
# Each alteration below must fail.
alter() {  # workflow case-name expression: the workflows, with that file replaced by the expression over its text s
  rm -rf "$W/wf"; cp -R "$ROOT/.github/workflows" "$W/wf"
  python3 - "$W/wf/$1" "$3" <<'PY'
import sys
p, expr = sys.argv[1], sys.argv[2]
s = open(p, encoding="utf-8").read()
t = eval(expr)
assert t != s, "the alteration changed nothing"
open(p, "w", encoding="utf-8").write(t)
PY
  chk "$W/wf" && bad "refused: $2" "$W/out" || ok "refused: $2"
}
alter windows.yml "windows.yml at another micromamba than ci.yml" \
  's.replace("MICROMAMBA_VERSION: \"2.", "MICROMAMBA_VERSION: \"1.", 1)'
alter ci.yml "a setup-micromamba step without micromamba-version (latest)" \
  's.replace("          micromamba-version: ${{ env.MICROMAMBA_VERSION }}\n", "", 1)'
alter ci.yml "a step that pins a literal version instead of the workflow's" \
  's.replace("micromamba-version: ${{ env.MICROMAMBA_VERSION }}", "micromamba-version: 2.10.0-0", 1)'
alter ci.yml "MICROMAMBA_VERSION latest" \
  '__import__("re").sub(r"(?m)^  MICROMAMBA_VERSION: .*$", "  MICROMAMBA_VERSION: latest", s, count=1)'
alter ci.yml "MICROMAMBA_VERSION without the build number" \
  '__import__("re").sub(r"(?m)^(  MICROMAMBA_VERSION: \"\d+\.\d+\.\d+)-\d+\"$", r"\1\"", s, count=1)'

echo "micromamba_pin_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
