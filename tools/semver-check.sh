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
#     refs to the last release itself (the pin's version, or every changed BINARY*.txt's "Version:", is that
#     release; no `suspended=`) is no output change and only noted;
# or when CHANGELOG.md's "## VERSION" section has entries under "### Changed default", "### Removed" or
# "### Added". The warning names what changed and suggests the next minor version; --allow-patch-with-changes
# "REASON" turns it into one printed override line. A minor or major bump is not checked.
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

# The newest release tag below VERSION that REF contains (v$V itself, if already tagged, is skipped).
LAST=$(git tag --merged "$SHA" -l 'v[0-9]*.[0-9]*.[0-9]*' | sed 's/^v//' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+$' \
  | awk -F. -v a="$VMAJ" -v b="$VMIN" -v c="$VPAT" '$1 < a || ($1 == a && ($2 < b || ($2 == b && $3 < c)))' \
  | sort -t. -k1,1n -k2,2n -k3,3n | tail -1)
if [ -z "$LAST" ]; then echo "note  semver: no release tag below $V in ${REF}'s history: nothing to compare"; exit 0; fi
IFS=. read -r LMAJ LMIN LPAT <<< "$LAST"
if [ "$VMAJ" != "$LMAJ" ] || [ "$VMIN" != "$LMIN" ]; then
  echo "ok    semver: $V is a minor or major release over v$LAST: changed defaults, options and output are allowed"
  exit 0
fi
MINOR="$LMAJ.$((LMIN + 1)).0"

T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
: > "$T/changes"
chg() { printf '%s\n' "$*" >> "$T/changes"; }
note() { printf 'note  semver: %s\n' "$*"; }
files=$(git diff --name-only "v$LAST" "$SHA" --)

# data/cli/: every change counts.
while IFS= read -r f; do [ -n "$f" ] && chg "$f (an option table)"; done < <(printf '%s\n' "$files" | grep '^data/cli/')

# The option manifest, without the -version default.
P=gui/src/params.generated.json
if printf '%s\n' "$files" | grep -qx "$P"; then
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
if a == b:
    sys.exit(0)
added, removed = sorted(nb - na), sorted(na - nb)
bits = []
if added: bits.append("new: " + ", ".join("-" + n for n in added[:6]) + (" ..." if len(added) > 6 else ""))
if removed: bits.append("gone: " + ", ".join("-" + n for n in removed[:6]) + (" ..." if len(removed) > 6 else ""))
if not bits: bits.append("option metadata (a default, a description or a choice)")
print("; ".join(bits))
sys.exit(1)
PY
  if python3 "$T/manifest.py" "$T/p.old" "$T/p.new" > "$T/pout"; then note "$P changed only in its -version default"
  else chg "$P (the option manifest: $(cat "$T/pout"))"; fi
fi

# Identity baselines and references.
SB=.github/env/score-baseline
if printf '%s\n' "$files" | grep -qx "$SB"; then
  sv=$(git show "$SHA:$SB" 2>/dev/null | sed -n 's/^version=//p' | head -1)
  if git show "$SHA:$SB" 2>/dev/null | grep -q '^suspended='; then chg "$SB (the score baseline is suspended: a deliberate output change no release carries)"
  elif [ "$sv" = "$LAST" ]; then note "$SB moved to v$LAST (the last release: no output change)"
  else chg "$SB (the score baseline now names ${sv:-no version}, not v$LAST)"; fi
fi
gate=$(printf '%s\n' "$files" | grep '^tools/gate-1.12/' || true)
if [ -n "$gate" ]; then
  # Moved to the last release: every BINARY*.txt in a changed refs directory says "Version: $LAST".
  vers=$(for d in $(printf '%s\n' "$gate" | xargs -n1 dirname | sort -u); do
           git ls-tree --name-only "$SHA" "$d/" 2>/dev/null | grep -E '/BINARY[^/]*\.txt$' \
             | while IFS= read -r b; do git show "$SHA:$b" | sed -n 's/^Version: \([0-9.]*\).*/\1/p' | head -1; done
         done | sort -u)
  if [ "$vers" = "$LAST" ]; then note "tools/gate-1.12/ refs moved to v$LAST (the last release: no output change)"
  else chg "tools/gate-1.12/ ($(printf '%s\n' "$gate" | wc -l | tr -d ' ') node-gate reference files; made by: $(echo ${vers:-unknown} | tr '\n' ' '))"; fi
fi
BC=tools/baseline_compat.sh
if printf '%s\n' "$files" | grep -qx "$BC"; then
  tbl() { git show "$1:$BC" 2>/dev/null | awk '/^BC_TABLE=/{p=1} p{print} p && /'"'"'$/{exit}'; }
  if [ "$(tbl "v$LAST")" != "$(tbl "$SHA")" ]; then chg "$BC BC_TABLE (a default change the baseline comparison restores)"
  else note "$BC changed outside BC_TABLE (no default change)"; fi
fi

# The CHANGELOG section of VERSION.
if git show "$SHA:CHANGELOG.md" > "$T/cl" 2>/dev/null; then
  python3 - "$T/cl" "$V" >> "$T/changes" <<'PY'
import re, sys
text, v = open(sys.argv[1]).read(), sys.argv[2]
secs = re.split(r"^## ", text, flags=re.M)[1:]
sec = next((s for s in secs if re.match(re.escape(v) + r"(\s|$)", s)), None)
if sec is None:
    sys.exit(0)
for sub in re.split(r"^### ", sec, flags=re.M)[1:]:
    head, _, body = sub.partition("\n")
    head = head.strip()
    if re.fullmatch(r"(Changed defaults?|Removed|Added)", head, re.I):
        entries = [l for l in body.splitlines() if re.match(r"\s*[-*] ", l)]
        if entries:
            first = re.sub(r"\s+", " ", re.sub(r"^\s*[-*]\s+", "", entries[0]))[:90]
            print('CHANGELOG.md "## %s" has %d "%s" entr%s (%s...)' % (v, len(entries), head, "y" if len(entries) == 1 else "ies", first))
PY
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
