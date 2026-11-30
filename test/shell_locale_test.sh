#!/usr/bin/env bash
# CLI-X-25: every shell test, and every tools/ script a test runs, that calls sort, comm, join or uniq sets the C
# locale itself (export LC_ALL=C), so its order checks do not depend on the caller's locale. Under
# en_US.UTF-8 on node kim, sort and comm disagreed and mgf_cli_test failed (1.16.7); CI's C.UTF-8 cannot
# show it, because there collation is byte order.
#
#   shell_locale_test.sh <source dir>
set -u
export LC_ALL=C LANG=C
SRC=${1:?source dir}
bad=0 n=0
for f in "$SRC"/test/*.sh "$SRC"/tools/baseline_identity.sh "$SRC"/tools/baseline_identity_gate.sh "$SRC"/tools/gate_job.sh; do
  [ -f "$f" ] || continue
  # A command word: at the line start, or after a pipe, ;, (, &, a backtick, white space or $(; then white
  # space, ), ;, <, >, |, & or the end of the line.
  grep -qE '(^|[|;(&`[:space:]]|\$\()(sort|comm|join|uniq)([[:space:]);<>|&]|$)' "$f" || continue
  n=$((n + 1))
  grep -qE '^[[:space:]]*export LC_ALL=C( |$)' "$f" && continue
  echo "FAIL: $f calls sort/comm/join/uniq without 'export LC_ALL=C'" >&2
  bad=1
done
[ "$n" -gt 10 ] || { echo "FAIL: only $n scripts call sort/comm/join/uniq; the pattern is broken" >&2; exit 1; }
[ $bad = 0 ] || exit 1
echo "shell_locale_test: $n scripts that sort or compare lines set the C locale"
