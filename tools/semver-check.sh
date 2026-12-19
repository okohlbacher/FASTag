#!/usr/bin/env bash
# semver-check.sh: does a patch release really leave the output alone? (owner, 2026-12-07; doc/CI.md "Release
# preflight", check 8; run by tools/release-preflight.sh, or on its own).
#
#   tools/semver-check.sh [--allow-patch-with-changes "REASON"] VERSION [REF]
#
# The versioning rule: a patch release x.y.Z carries fixes, docs and CI only, with identical output; a minor
# release x.Y.0 is due for any changed default, any new or removed option, or any changed output. When VERSION is
# a patch bump over the newest release tag vX.Y.Z merged into REF (REF default HEAD), this looks at
# `git diff <that tag>..REF` and WARNS (never fails) when it touches:
#   - data/cli/ (the option tables: removed options, presets);
#   - gui/src/params.generated.json (the option manifest) beyond the -version default every release bumps;
#   - an identity baseline or reference: .github/env/score-baseline, tools/gate-1.12/ (node-gate refs), the
#     BC_TABLE rows of tools/baseline_compat.sh (one row per changed default). Moving the score pin or the gate
#     refs to the last release itself is no output change and only noted, when that is all the change says:
#     the pin has one version=, the last release, its linux-x64 asset and no `suspended=` or `scope_drop=`; every changed refs
#     file is a BINARY*.txt made by the last release ("Version: X.Y.Z") or a digest whose BINARY file changed
#     with it and says so (a README*.md there is documentation). A pin with `scope_drop=` warns even when it did
#     not change since the last release;
# or when CHANGELOG.md's "## VERSION" section has entries under "### Changed default(s)", "### Removed",
# "### Added", "### New ..." or a heading about options or changed output. The warning names what changed and
# suggests the next minor version; --allow-patch-with-changes "REASON" turns it into one printed override
# line. A minor or major bump is not checked. Renames count as a removal and an addition. A newer release tag
# that REF lacks, no tag at all, or a step that could not run (git, python3) is a warning too, never silence.
#
# Prints "ok", "warn" and "note" lines as release-preflight.sh does. Exit 0 (a warning is not a failure),
# 2 on a usage error or an unknown REF.
set -uo pipefail
ALLOW=''
while [ $# -gt 0 ]; do
  case "$1" in
    --allow-patch-with-changes)
      [ -n "${2:-}" ] && [ "${2#-}" = "$2" ] || { echo "--allow-patch-with-changes needs a reason"; exit 2; }
      ALLOW=$2; shift 2 ;;
    --) shift; break ;;
    -*) echo "unknown option $1"; exit 2 ;;
    *) break ;;
  esac
done
[ $# -ge 1 ] || { echo "usage: semver-check.sh [--allow-patch-with-changes REASON] VERSION [REF]"; exit 2; }
V=$1
REF=${2:-HEAD}
[ $# -le 2 ] || { echo "unexpected arguments after REF: ${*:3}"; exit 2; }
[[ "$V" =~ ^([0-9]+)\.([0-9]+)\.([0-9]+)$ ]] || { echo "odd version $V"; exit 2; }
VMAJ=${BASH_REMATCH[1]} VMIN=${BASH_REMATCH[2]} VPAT=${BASH_REMATCH[3]}
SHA=$(git rev-parse --verify -q "$REF^{commit}") || { echo "unknown REF $REF"; exit 2; }

T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
: > "$T/changes"
chg() { printf '%s\n' "$*" >> "$T/changes"; }
note() { printf 'note  semver: %s\n' "$*"; }
below() {  # release versions (no v) below VERSION, from stdin, in version order
  sed 's/^v//' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+$' \
    | awk -F. -v a="$VMAJ" -v b="$VMIN" -v c="$VPAT" '$1 < a || ($1 == a && ($2 < b || ($2 == b && $3 < c)))' \
    | sort -t. -k1,1n -k2,2n -k3,3n
}

# The newest release tag below VERSION that REF contains (v$V itself, if already tagged, is skipped).
LAST=$(git tag --merged "$SHA" -l 'v[0-9]*.[0-9]*.[0-9]*' | below | tail -1)
# A newer release below VERSION that REF lacks (a missing tag, a shallow clone, a wrong REF) would make the
# comparison wrong in either direction: say so loudly.
NEWEST=$(git tag -l 'v[0-9]*.[0-9]*.[0-9]*' | below | tail -1)
if [ -z "$LAST" ]; then
  echo "warn  SEMVER: no release tag below $V in ${REF}'s history (git fetch --tags?): the patch rule was not checked"
  exit 0
fi
if [ "$NEWEST" != "$LAST" ]; then
  echo "warn  SEMVER: $REF does not contain v$NEWEST (the newest release below $V); compared with v$LAST instead"
fi
IFS=. read -r LMAJ LMIN LPAT <<< "$LAST"
if [ "$VMAJ" != "$LMAJ" ] || [ "$VMIN" != "$LMIN" ]; then
  echo "ok    semver: $V is a minor or major release over v$LAST: changed defaults, options and output are allowed"
  exit 0
fi
MINOR="$LMAJ.$((LMIN + 1)).0"
git rev-parse -q --verify "refs/tags/v$MINOR" > /dev/null && MINOR="$MINOR (taken: v$MINOR exists, so a changed backport is the owner's call)"
# --no-renames: a file moved out of a watched path shows as removed there, whatever diff.renames says.
files=$(git diff --no-renames --name-only "v$LAST" "$SHA" --) || { chg "git diff v$LAST..$REF failed: nothing could be checked"; files=""; }
changed() { printf '%s\n' "$files" | grep -qx "$1"; }

# data/cli/: every change counts.
while IFS= read -r f; do [ -n "$f" ] && chg "$f (an option table)"; done < <(printf '%s\n' "$files" | grep '^data/cli/')

# The option manifest, without the -version default.
P=gui/src/params.generated.json
if changed "$P"; then
  git show "v$LAST:$P" > "$T/p.old" 2>/dev/null || : > "$T/p.old"
  git show "$SHA:$P" > "$T/p.new" 2>/dev/null || : > "$T/p.new"
  # (no heredoc inside $(...): bash 3.2 misparses one)
  cat > "$T/manifest.py" <<'PY'
import json, sys
def load(p):
    try:
        d = json.load(open(p))
    except Exception:
        return None, set()
    for q in d.get("params", []) if isinstance(d, dict) else []:
        if q.get("name") == "version":
            q.pop("default", None)
    names = {q.get("name") for q in d.get("params", [])} if isinstance(d, dict) else set()
    return d, names
a, na = load(sys.argv[1]); b, nb = load(sys.argv[2])
# serialised, so 1 and true (equal in Python) still differ
if a is not None and json.dumps(a, sort_keys=True) == json.dumps(b, sort_keys=True):
    sys.exit(0)
added, removed = sorted(nb - na), sorted(na - nb)
bits = []
if a is None or b is None: bits.append("unreadable JSON")
if added: bits.append("new: " + ", ".join("-" + n for n in added[:6]) + (" ..." if len(added) > 6 else ""))
if removed: bits.append("gone: " + ", ".join("-" + n for n in removed[:6]) + (" ..." if len(removed) > 6 else ""))
if not bits: bits.append("option metadata (a default, a description or a choice)")
print("; ".join(bits))
sys.exit(1)
PY
  python3 "$T/manifest.py" "$T/p.old" "$T/p.new" > "$T/pout" 2>&1; rc=$?
  case $rc in
    0) note "$P changed only in its -version default" ;;
    1) chg "$P (the option manifest: $(cat "$T/pout"))" ;;
    *) chg "$P (changed; not compared: python3 failed: $(tail -1 "$T/pout"))" ;;
  esac
fi

# Identity baselines and references. Moving one to the last release itself is no output change, but only when
# that is all the change says: anything else counts.
SB=.github/env/score-baseline
git show "$SHA:$SB" > "$T/sb" 2>/dev/null || : > "$T/sb"
if changed "$SB"; then
  # score-baseline.sh reads the last value of a key
  sv=$(sed -n 's/^version=//p' "$T/sb" | tail -1) sa=$(sed -n 's/^asset=//p' "$T/sb" | tail -1)
  if grep -q '^suspended=' "$T/sb"; then chg "$SB (the score baseline is suspended: a deliberate output change no release carries)"
  elif grep -q '^scope_drop=' "$T/sb"; then
    chg "$SB (scope_drop: CI compares only FASTag's scoring outputs with the score baseline, not the files OpenMS writes)"
  elif [ "$sv" = "$LAST" ] && [ "$(grep -c '^version=' "$T/sb")" = 1 ] && [ "$sa" = "FASTag-$LAST-linux-x64.tar.gz" ]; then
    note "$SB moved to v$LAST (the last release: no output change; its sha256 and openms_identity are the release's, check them)"
  else chg "$SB (the score baseline now names ${sv:-no version} / ${sa:-no asset}, not v$LAST alone)"; fi
elif grep -q '^scope_drop=' "$T/sb"; then
  # unchanged since v$LAST, but still acknowledging a drop: this release is not compared in full either
  chg "$SB (scope_drop, unchanged since v$LAST: CI compares only FASTag's scoring outputs with the score baseline, not the files OpenMS writes)"
fi
gate=$(printf '%s\n' "$files" | grep '^tools/gate-1.12/' || true)
if [ -n "$gate" ]; then
  # Moved to the last release: every changed file is a BINARY*.txt saying "Version: $LAST", or a <case>.digest
  # whose BINARY.<case>.txt (or the directory's BINARY.txt) changed too and says so.
  bad=""
  while IFS= read -r f; do
    d=$(dirname "$f") b=$(basename "$f")
    case $b in *.md) continue ;; esac  # a README of the refs is documentation
    case $b in
      BINARY*.txt) bin=$f ;;
      *.digest) bin="$d/BINARY.${b%.digest}.txt"; changed "$bin" || bin="$d/BINARY.txt" ;;
      *) bin="" ;;
    esac
    v=""; [ -n "$bin" ] && changed "$bin" && v=$(git show "$SHA:$bin" 2>/dev/null | sed -n 's/^Version: \([0-9.]*\)\([ ;(].*\)\{0,1\}$/\1/p' | head -1)
    [ "$v" = "$LAST" ] || bad="$bad $f"
  done <<< "$gate"
  if [ -z "$bad" ]; then note "tools/gate-1.12/ refs regenerated by v$LAST (the last release: no output change)"
  else chg "tools/gate-1.12/ ($(printf '%s\n' "$gate" | wc -l | tr -d ' ') node-gate reference files; not made by v$LAST:$(echo $bad | cut -c1-120))"; fi
fi
BC=tools/baseline_compat.sh
if changed "$BC"; then
  # every BC_TABLE assignment (bash uses the last one)
  tbl() { git show "$1:$BC" 2>/dev/null | awk '/^BC_TABLE=/{p=1} p{print} p && /'"'"'$/{p=0}'; }
  if [ "$(tbl "v$LAST")" != "$(tbl "$SHA")" ]; then chg "$BC BC_TABLE (a default change the baseline comparison restores)"
  else note "$BC changed outside BC_TABLE (no default change)"; fi
fi

# The CHANGELOG section of VERSION: Changed default(s), Removed, Added, and any heading about options or output.
if git show "$SHA:CHANGELOG.md" > "$T/cl" 2>/dev/null; then
  cat > "$T/cl.py" <<'PY'
import re, sys
text, v = open(sys.argv[1]).read(), sys.argv[2]
secs = re.split(r"^## ", text, flags=re.M)[1:]
sec = next((s for s in secs if re.match(re.escape(v) + r"(\s|$)", s)), None)
if sec is None:
    sys.exit(0)
for sub in re.split(r"^### ", sec, flags=re.M)[1:]:
    head, _, body = sub.partition("\n")
    head = head.strip()
    if re.match(r"(changed defaults?|removed|added|new\b)", head, re.I) or re.search(r"\boptions?\b|changed output|output change", head, re.I):
        entries = [l for l in body.splitlines() if re.match(r"\s*[-*] ", l)]
        if entries:
            first = re.sub(r"\s+", " ", re.sub(r"^\s*[-*]\s+", "", entries[0]))[:90]
            print('CHANGELOG.md "## %s" has %d "%s" entr%s (%s...)' % (v, len(entries), head, "y" if len(entries) == 1 else "ies", first))
PY
  python3 "$T/cl.py" "$T/cl" "$V" > "$T/clout" 2>&1 || { echo "CHANGELOG.md not checked: python3 failed: $(tail -1 "$T/clout")" > "$T/clout"; }
  cat "$T/clout" >> "$T/changes"
fi

if [ ! -s "$T/changes" ]; then
  echo "ok    semver: $V is a patch release over v$LAST and changes no option table, option manifest, identity baseline or CHANGELOG default/option entry"
  exit 0
fi
if [ -n "$ALLOW" ]; then
  echo "ok    semver: $V is a patch release with changes (OVERRIDE --allow-patch-with-changes: $ALLOW): $(awk 'NR > 1 { printf " | " } { printf "%s", $0 }' "$T/changes")"
  exit 0
fi
echo "warn  ======================================================================"
echo "warn  SEMVER: $V is a PATCH release over v$LAST, but it changes:"
sed 's/^/warn    - /' "$T/changes"
echo "warn  A patch release carries fixes, docs and CI only, with identical output; a changed default, a new or"
echo "warn  removed option, or changed output makes it a MINOR release: release it as $MINOR, or pass"
echo "warn  --allow-patch-with-changes \"<reason>\" if the output really stays the same."
echo "warn  ======================================================================"
exit 0
