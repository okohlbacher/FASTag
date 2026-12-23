#!/usr/bin/env bash
# release-preflight.sh: the checks a release revision used to fail late,
# run on the laptop in about a minute, before any candidate is dispatched
# (doc/CI.md, "Release preflight").
#
#   tools/release-preflight.sh VERSION [REF]              # before dispatching (REF default HEAD)
#   tools/release-preflight.sh --candidates VERSION [REF] # after: the candidates and the GUI gate of this tree?
#   tools/release-preflight.sh --dispatch VERSION [REF]   # checks, then dispatches the three candidate runs
#   ... --allow-red-main "REASON" ...                     # check (7) warns instead of failing; REASON is printed
#   ... --allow-patch-with-changes "REASON" ...           # check (8) prints REASON instead of its warning
#
# Before: (0) the milestone VERSION has a goal (its description), at least one
# finished item and no open one (tools/release-goal.sh, doc/RELEASING.md);
# (1) REF is pushed (origin/release/VERSION or the branch REF names
# points at it) and contains origin/main, so the release PR's merge commit has
# REF's tree and the tag can promote the candidates instead of rebuilding
# them; (2) the version in every release file (CMakeLists.txt, gui/package.json,
# package-lock.json twice, tauri.conf.json, Cargo.toml, Cargo.lock,
# params.generated.json's -version) and CITATION.cff/codemeta.json against
# CHANGELOG.md's "## VERSION (date)", the first section, with no "Unreleased"
# above it; (3) every OpenMS cache key pinned (openms-pins.py, strict) and its
# prebuilt install downloadable from the deps release; (4) the GUI oracle covers
# every output option (gui/e2e-real/oracle.test.mjs); (5) the last Studio
# preflight of REF passed (tools/studio-preflight.sh; a warning if there is
# none); (6) the Studio reaches Apple through NSURLSession now (studio-preflight.sh
# netprobe: the candidates' codesign timestamp and notarytool; down on
# 2026-12-05 while curl worked; a warning if ssh fails); (7) main is green: the
# newest completed push run on main of ci.yml, windows.yml and ui.yml (a
# cancelled one is passed over) and the newest scheduled test-matrix.yml run
# (the nightly) succeeded; a red one, or an API error, fails naming the run,
# unless --allow-red-main gives the reason (printed); (8) semver (tools/semver-check.sh): a patch release over the
# last tag that touches data/cli/, the option manifest beyond -version, an identity baseline or reference, or has
# "Changed default"/"Removed"/"Added" CHANGELOG entries gets a loud WARNING suggesting the minor version (never a
# failure; --allow-patch-with-changes "REASON" silences it). After: both workflows have a dispatch run of REF's tree whose
# "release candidate" job passed (windows.yml too: dispatched with
# gui_full_payload, or the tag rebuilds Windows, 1.16.x-1.18.1), and
# gui-matrix.yml a candidate run (candidate=true) of that tree whose "gui
# release gate" job passed: without it ci.yml does not publish the tag (the
# GUI release gate, doc/CI.md).
#
# Exit 0 all good, 1 a failure (listed). Needs git, gh, python3 with PyYAML, node,
# curl; ssh to the Studio for (5).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
MODE=check
ALLOW_RED_MAIN=''
ALLOW_PATCH=''
while [ $# -gt 0 ]; do
  case "$1" in
    --candidates|--dispatch) [ "$MODE" = check ] || { echo "one of --candidates and --dispatch"; exit 2; }
      MODE=${1#--}; shift ;;
    --allow-red-main) [ -n "${2:-}" ] && [ "${2#-}" = "$2" ] || { echo "--allow-red-main needs a reason"; exit 2; }
      ALLOW_RED_MAIN=$2; shift 2 ;;
    --allow-patch-with-changes) [ -n "${2:-}" ] && [ "${2#-}" = "$2" ] || { echo "--allow-patch-with-changes needs a reason"; exit 2; }
      ALLOW_PATCH=$2; shift 2 ;;
    --only-semver) MODE=semver; shift ;;  # check (8) alone, no network (.github/scripts/tests/semver_check_test.sh)
    --) shift; break ;;
    -*) echo "unknown option $1"; exit 2 ;;
    *) break ;;
  esac
done
V=${1:?usage: release-preflight.sh [--candidates|--dispatch] [--allow-red-main REASON] [--allow-patch-with-changes REASON] VERSION [REF]}
REF=${2:-HEAD}
[ $# -le 2 ] || { echo "unexpected arguments after REF: ${*:3}"; exit 2; }
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "odd version $V"; exit 2; }
cd "$ROOT" || exit 2
SHA=$(git rev-parse --verify "$REF^{commit}") || exit 2
TREE=$(git rev-parse "$SHA^{tree}")
fails=0
ok() { printf 'ok    %s\n' "$*"; }
bad() { printf 'FAIL  %s\n' "$*"; fails=$((fails + 1)); }
warn() { printf 'warn  %s\n' "$*"; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# (8), defined here for --only-semver
semver() {
  bash "$HERE/semver-check.sh" ${ALLOW_PATCH:+--allow-patch-with-changes "$ALLOW_PATCH"} "$V" "$SHA" \
    || warn "semver check (tools/semver-check.sh) did not run"
}

candidates() {
  local wf job run spec q out list unk id sha c
  # workflow:job; gui-matrix.yml's is the GUI release gate. The runs of REF's commit by head_sha (no recency
  # window), then the 100 newest dispatch runs (another commit of the tree). A GitHub API error is reported as
  # such ("could not be checked"), never as "no candidate".
  for spec in "ci.yml:release candidate" "windows.yml:release candidate" "gui-matrix.yml:gui release gate"; do
    wf=${spec%%:*}; job=${spec#*:}
    list=""; unk=""; run=""
    for q in "head_sha=$SHA&" ""; do
      if out=$(gh api "repos/okohlbacher/FASTag/actions/workflows/$wf/runs?event=workflow_dispatch&${q}per_page=100" \
            --jq '.workflow_runs[] | select(.status == "completed" and .conclusion == "success") | "\(.id) \(.head_sha) \(.head_commit.tree_id // "")"' 2> "$T/err"); then
        list="$list$out"$'\n'
      else unk="listing its runs: $(tr '\n' ' ' < "$T/err")"; fi
    done
    while read -r id sha rtree; do
      [ -n "$id" ] || continue
      # The run's tree from the API (head_commit.tree_id); only without it, the local clone's. A commit missing
      # from this clone is "not known", not another tree.
      if [ -z "$rtree" ]; then
        rtree=$(git rev-parse -q --verify "$sha^{tree}" 2>/dev/null) || { unk="commit ${sha:0:12} of run $id has no tree in the answer and is not in this clone (git fetch)"; continue; }
      fi
      [ "$rtree" = "$TREE" ] || continue
      if c=$(gh api "repos/okohlbacher/FASTag/actions/runs/$id/jobs?per_page=100&filter=latest" \
               --jq ".jobs[] | select(.name == \"$job\") | .conclusion" 2> "$T/err"); then
        [ "$c" = success ] && { run=$id; break; }
      else unk="the jobs of run $id: $(tr '\n' ' ' < "$T/err")"; fi
    done < <(printf '%s' "$list" | grep . | sort -k1,1nr | awk '!seen[$1]++')
    if [ -n "$run" ]; then ok "$wf: \"$job\" of tree ${TREE:0:12} passed in run $run"
    elif [ -n "$unk" ]; then
      bad "$wf: could not be checked (GitHub API, $unk): not known whether a candidate of tree ${TREE:0:12} passed; run this again"
    elif [ "$wf" = gui-matrix.yml ]; then
      bad "$wf: no candidate run of tree ${TREE:0:12} whose \"$job\" passed (gh workflow run gui-matrix.yml --ref <release branch> -f candidate=true, after the two candidates; the tag is not published without it)"
    else bad "$wf: no dispatch run of tree ${TREE:0:12} with a successful \"$job\" job (dispatch with -f gui_dry_run=true -f gui_full_payload=true; git fetch first)"; fi
  done
}

if [ "$MODE" = semver ]; then semver; exit 0; fi
if [ "$MODE" = candidates ]; then
  candidates
  [ "$fails" = 0 ] && echo "RESULT: both candidates and the GUI gate exist: the tag of this tree promotes them and may publish" || echo "RESULT: $fails failure(s)"
  [ "$fails" = 0 ]; exit
fi

# (0) the release is defined: a milestone with a goal, its content finished (doc/RELEASING.md)
if out=$(bash "$(dirname "$0")/release-goal.sh" "$V" 2>&1); then ok "$(echo "$out" | tail -1 | sed 's/^ok *//')"
else bad "release goal: $(echo "$out" | grep '^FAIL' | sed 's/^FAIL *//' | tr '\n' ' ')"; fi

# (1) pushed, and contains main
git fetch -q --prune origin 2>/dev/null || bad "git fetch origin failed: origin/main and the branches would be stale"
# Pushed: a branch of origin points AT it (dispatching that branch builds this tree).
tips=$(git branch -r --points-at "$SHA" 2>/dev/null | grep -v -- '->' | tr -d ' ' | grep '^origin/')
if [ -n "$tips" ]; then ok "$SHA is the tip of $(echo "$tips" | head -1)"
else bad "no branch of origin points at $SHA: push it (or check the newer tip) before dispatching"; fi
if git merge-base --is-ancestor origin/main "$SHA"; then ok "contains origin/main ($(git rev-parse --short origin/main)): the merge commit keeps this tree"
else bad "origin/main ($(git rev-parse --short origin/main)) is not merged into $REF: the tag's tree would differ from the candidates' (no promotion)"; fi

# (2) versions, CHANGELOG, citation metadata
# A detached worktree of REF (openms-pins.py asks git for .gitattributes).
git worktree add -q --detach "$T/wt" "$SHA" || exit 2
trap 'git -C "$ROOT" worktree remove --force "$T/wt" 2>/dev/null; rm -rf "$T"' EXIT
python3 - "$T/wt" "$V" <<'PY' || fails=$((fails + 1))
import json, re, sys
t, v = sys.argv[1], sys.argv[2]
bad = []
def chk(what, got):
    print(("ok    " if got == v else "FAIL  ") + "%s: %s" % (what, got))
    if got != v: bad.append(what)
cm = open(t + "/CMakeLists.txt").read()
chk("CMakeLists.txt project(VERSION)", (re.search(r"^project\(FASTag VERSION ([0-9.]+)", cm, re.M) or [None, None])[1])
chk("gui/package.json", json.load(open(t + "/gui/package.json")).get("version"))
lock = json.load(open(t + "/gui/package-lock.json"))
chk("gui/package-lock.json", lock.get("version"))
chk("gui/package-lock.json packages[\"\"]", lock.get("packages", {}).get("", {}).get("version"))
chk("gui/src-tauri/tauri.conf.json", json.load(open(t + "/gui/src-tauri/tauri.conf.json")).get("version"))
toml = open(t + "/gui/src-tauri/Cargo.toml").read()
chk("gui/src-tauri/Cargo.toml", (re.search(r'^\[package\][^\[]*?^version\s*=\s*"([^"]+)"', toml, re.M | re.S) or [None, None])[1])
cl = open(t + "/gui/src-tauri/Cargo.lock").read()
chk("gui/src-tauri/Cargo.lock (fastag)", (re.search(r'^name = "fastag"\nversion = "([^"]+)"', cl, re.M) or [None, None])[1])
pg = json.load(open(t + "/gui/src/params.generated.json"))
chk("gui/src/params.generated.json -version", next((p.get("default") for p in pg["params"] if p["name"] == "version"), None))
cl = open(t + "/CHANGELOG.md").read()
secs = re.split(r"^## ", cl, flags=re.M)[1:]
first = secs[0].split("\n", 1)[0].strip() if secs else ""
body = secs[0].split("\n", 1)[1].strip() if secs and "\n" in secs[0] else ""
m = re.fullmatch(re.escape(v) + r" \((\d{4}-\d\d-\d\d)\)", first)
print(("ok    " if m else "FAIL  ") + "CHANGELOG.md first section: %r (want \"%s (YYYY-MM-DD)\", no Unreleased above it)" % (first, v))
if not m: bad.append("CHANGELOG")
print(("ok    " if body else "FAIL  ") + "CHANGELOG.md first section has release notes (%d characters)" % len(body))
if not body: bad.append("CHANGELOG body")
sys.exit(1 if bad else 0)
PY
if out=$(cd "$T/wt" && python3 tools/check_citation_metadata.py "$V" . 2>&1); then ok "CITATION.cff and codemeta.json name $V and its CHANGELOG date"
else bad "citation metadata: $(echo "$out" | tail -3 | tr '\n' ' ')"; fi

# (8) semver: a patch release must not change defaults, options or output (a warning, never a failure)
semver

# (3) OpenMS pins, and their prebuilt installs
if out=$(cd "$T/wt" && python3 .github/scripts/openms-pins.py --root . 2>&1); then ok "every OpenMS cache key is pinned (openms-pins.py)"
else bad "OpenMS pins: $(echo "$out" | grep -iE 'error|unpinned|not pinned' | head -4 | tr '\n' ' ')"; fi
REFO=$(sed -n 's/^  OPENMS_REF: *//p' "$T/wt/.github/workflows/ci.yml" | head -1 | tr -d "'\"")
REL="deps-openms-${REFO:0:8}"
while read -r _ key; do
  case "$key" in *"${REFO}"*) ;; *) continue ;; esac
  code=$(curl -s -o /dev/null -w '%{http_code}' -I -L "https://github.com/okohlbacher/FASTag/releases/download/$REL/$key.tar.gz")
  [ "$code" = 200 ] && ok "prebuilt $REL/${key:0:60}... downloadable" \
    || bad "prebuilt $REL/${key:0:60}... not downloadable (HTTP $code): a cold cache builds OpenMS from source, and build and test then differ (wait for main's push to upload it)"
done < <(grep -v '^#' "$T/wt/.github/env/openms-prebuilt.sha256" | grep .)

# (4) the GUI oracle
if out=$(cd "$T/wt/gui" && node --test e2e-real/oracle.test.mjs 2>&1); then ok "GUI oracle: every output option has an entry"
else bad "GUI oracle: $(echo "$out" | grep -E 'without an oracle|not ok' | head -3 | tr '\n' ' ')"; fi

# (5) the Studio preflight of this commit
if r=$(ssh -o BatchMode=yes -o ConnectTimeout=15 "${STUDIO:-oliver@100.94.67.26}" \
        "cd ~/gh-runners/FASTag-preflight.noindex/runs 2>/dev/null && d=\$(ls -1t | grep -- '-${SHA:0:8}\$' | head -1) && [ -n \"\$d\" ] && { cat \$d/result 2>/dev/null || echo RUNNING; }" 2>/dev/null) && [ -n "$r" ]; then
  # The newest preflight of this commit only (an older PASS does not count).
  case "$r" in
    PASS) ok "Studio preflight of ${SHA:0:8}: PASS" ;;
    RUNNING) warn "the newest Studio preflight of ${SHA:0:8} is still running (tools/studio-preflight.sh status)" ;;
    *) bad "Studio preflight of ${SHA:0:8}: $r (tools/studio-preflight.sh status)" ;;
  esac
else
  warn "no Studio preflight result for ${SHA:0:8} (tools/studio-preflight.sh start --ref $REF)"
fi

# (6) Apple through NSURLSession on the Studio (seconds, no secrets)
if np=$(bash "$HERE/studio-preflight.sh" netprobe 2>&1); then ok "the Studio reaches Apple through NSURLSession (nscurl, notarytool)"
elif echo "$np" | grep -q 'apple-netprobe:'; then bad "the Studio cannot reach Apple through NSURLSession: $(echo "$np" | grep -m1 -E 'apple-netprobe: .*(fail|not|did)')"
else warn "the Studio network probe did not run (ssh?): $(echo "$np" | tail -1)"; fi

# (7) main green on every platform, and the last nightly
red_main() {
  if [ -n "$ALLOW_RED_MAIN" ]; then warn "$* (OVERRIDE --allow-red-main: $ALLOW_RED_MAIN)"; else bad "$* (fix main first, or --allow-red-main \"<reason>\")"; fi
}
for spec in ci.yml:push windows.yml:push ui.yml:push test-matrix.yml:schedule; do
  wf=${spec%%:*}; ev=${spec#*:}
  # Three states: a run (with its conclusion), none, unknown (the API failed).
  if ! runs=$(gh run list -R okohlbacher/FASTag --workflow "$wf" --branch main --event "$ev" --status completed -L 30 \
        --json databaseId,conclusion,headSha,url -q '.[] | "\(.databaseId) \(.conclusion) \(.headSha) \(.url)"' 2>&1); then
    red_main "main: the $ev runs of $wf could not be listed: $(echo "$runs" | tail -1)"; continue
  fi
  # A newer run still going: its verdict is not known yet (warn; wait for it if it tests code).
  if [ "$ev" = push ] && newer=$(gh run list -R okohlbacher/FASTag --workflow "$wf" --branch main --event push -L 1 \
        --json databaseId,status,headSha -q '.[0] | select(.status != "completed") | "\(.databaseId) \(.headSha[0:8])"' 2>/dev/null) && [ -n "$newer" ]; then
    warn "main: the newest push run of $wf ($newer) is still running; the check below reads the one before it"
  fi
  # A run cancelled by a newer push (concurrency) says nothing about main.
  line=$(printf '%s\n' "$runs" | awk '$2 != "cancelled" && $2 != "skipped" && NF' | head -1)
  if [ -z "$line" ]; then red_main "main: no completed $ev run of $wf"; continue; fi
  read -r id c sha url <<< "$line"
  if [ "$c" = success ]; then ok "main: newest $ev run of $wf ($id, ${sha:0:8}) succeeded"
  else red_main "main: newest $ev run of $wf is $c: $url"; fi
done

if [ "$fails" != 0 ]; then echo "RESULT: $fails failure(s): fix before dispatching"; exit 1; fi
[ -z "$ALLOW_RED_MAIN" ] || echo "OVERRIDE: main-green check (7) passed over: $ALLOW_RED_MAIN"
echo "RESULT: ready to dispatch the candidates of ${SHA:0:12} (tree ${TREE:0:12})"
if [ "$MODE" = dispatch ]; then
  # The release branch, never main (both point at the commit once main is merged in).
  BR=$(git branch -r --points-at "$SHA" | grep -v -- '->' | tr -d ' ' | grep -x "origin/release/$V" | sed 's#^origin/##')
  [ -n "$BR" ] || { echo "origin/release/$V does not point at $SHA: push it first (candidates are dispatched on the release branch)"; exit 1; }
  # Both with the full payload: windows.yml too, so the tag promotes its
  # installer and zip instead of building them again.
  gh workflow run ci.yml --ref "$BR" -f gui_dry_run=true -f gui_full_payload=true \
    || { echo "FAIL: dispatching ci.yml on $BR"; exit 1; }
  gh workflow run windows.yml --ref "$BR" -f gui_dry_run=true -f gui_full_payload=true \
    || { echo "FAIL: dispatching windows.yml on $BR (ci.yml was dispatched)"; exit 1; }
  # The GUI release gate: the matrix on these two candidates' builds (it waits
  # for them on Linux runners; the studio is taken only once they are done).
  gh workflow run gui-matrix.yml --ref "$BR" -f candidate=true \
    || { echo "FAIL: dispatching gui-matrix.yml on $BR (ci.yml and windows.yml were dispatched)"; exit 1; }
  echo "dispatched ci.yml, windows.yml and gui-matrix.yml (candidate) on $BR; afterwards: tools/release-preflight.sh --candidates $V $BR"
fi
