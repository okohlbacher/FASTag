#!/usr/bin/env bash
# release-draft.sh create|find <tag> | is-draft <id>
#
# The one release of <tag>, by id (printed on stdout). Every job that writes
# to a release works on that id (release-upload.sh, gh api .../releases/<id>),
# never on the tag name, which GitHub resolves to any of several drafts.
#
#   create  (ci.yml's job version only: the single creator) the existing
#           release, or a new DRAFT (named <tag>) when there is none; never a
#           second one: a re-run of the tag run reuses its draft;
#   find    every other writer: waits for it (RELEASE_WAIT seconds, default
#           0) and never creates one.
#   is-draft  exit 0 when release <id> is a draft right now (every writer
#           asks before each mutation: release-upload.sh, the notes, the
#           publisher's clean-up).
#
# Refused, before any mutation:
#   - more than one release with this tag or a draft of this name (GitHub
#     allows several drafts with one tag name; nothing is deleted -- an
#     ambiguous state stops the run);
#   - a published release: no run writes to a release the public already
#     sees (there is no repair switch; a published release is fixed by hand);
#   - with RELEASE_DRAFT_ONLY=1 (promote_to, release_tag), no draft yet:
#     those never create one.
#
# Needs GH_TOKEN (contents: write: drafts are invisible otherwise) and
# GH_REPO or GITHUB_REPOSITORY.
set -euo pipefail
MODE="${1:?create|find|is-draft}"; TAG="${2:?tag}"
REPO="${GH_REPO:-${GITHUB_REPOSITORY:?GH_REPO or GITHUB_REPOSITORY}}"
# ghread <check-regex> <gh api args...>: a read, up to three tries (RELEASE_API_SLEEP*i s apart, default 5); the
# whole answer must match <check-regex> (an empty or odd 200 body is no answer). rc 1 with gh's last line on
# stderr. One HTTP 502 used to fail job version of a tag run, or a publish (every writer asks is-draft first).
ghread() {
  local re=$1 i o e; shift
  for i in 1 2 3; do
    if o=$(gh api "$@" 2> "${TMPDIR:-/tmp}/release-draft.$$.err") && [[ "$o" =~ $re ]]; then
      rm -f "${TMPDIR:-/tmp}/release-draft.$$.err"; printf '%s\n' "$o"; return 0
    fi
    e=$(tail -1 "${TMPDIR:-/tmp}/release-draft.$$.err" 2>/dev/null); [ -n "$e" ] || e="odd answer '${o:0:120}'"
    [ "$i" = 3 ] || sleep $((i * ${RELEASE_API_SLEEP:-5}))
  done
  rm -f "${TMPDIR:-/tmp}/release-draft.$$.err"
  echo "gh api $1: $e" >&2
  return 1
}
case "$MODE" in
  create|find) ;;
  is-draft)
    [[ "$TAG" =~ ^[0-9]+$ ]] || { echo "::error::release-draft.sh is-draft: '$TAG' is not a release id" >&2; exit 2; }
    # Exactly true or false: an empty or odd answer is "not readable", never "published".
    d=$(ghread '^(true|false)$' "repos/$REPO/releases/$TAG" --jq .draft) || { echo "::error::release $TAG: not readable (GitHub API, three tries)" >&2; exit 1; }
    [ "$d" = true ] || { echo "::error::release $TAG is not a draft (published): not writing to it" >&2; exit 1; }
    exit 0 ;;
  *) echo "::error::release-draft.sh: unknown mode $MODE" >&2; exit 2 ;;
esac
WAIT=${RELEASE_WAIT:-0}
# id draft assets, one line per release of TAG (the tag compared as a jq
# argument, never spliced into the program): a release whose tag_name is TAG,
# or a DRAFT named TAG whose tag_name reads untagged-<hash> (a draft of another
# tag is never taken by its name). The API may list a draft's tag_name as
# untagged-<hash> (it did for the v1.21.0 drafts within an hour, and for the
# old v1.18.0 one): matched by tag_name alone, a re-run of ci.yml's tag run
# found no draft, created a second one, and windows.yml's receipt named the
# first (v1.21.0 stayed unpublished). Every draft this script creates is named
# TAG, so a re-run finds it again, and windows.yml's find matches the same one.
# Not covered: a second create while the API does not list the first draft yet
# (seconds after its POST); ci.yml's concurrency keeps one tag run at a time,
# and a re-run comes minutes later. ponytail: no lock across runs; record the
# id in an artifact of the run if that window ever bites.
# Every page must be a JSON array of releases: an empty or odd 200 body is "not readable" (three tries, then the
# run fails), never "no release" -- that would POST a second draft.
list() {
  local pages
  pages=$(ghread '^[[:space:]]*\[' "repos/$REPO/releases?per_page=100" --paginate) \
    || { echo "::error::the releases of $REPO could not be listed (GitHub API, three tries): not creating or finding a draft" >&2; return 1; }
  jq -ers --arg t "$TAG" 'if length == 0 or any(.[]; type != "array") then error("not a release list") else
      [.[][] | select(.tag_name == $t or (.draft == true and .name == $t and (.tag_name | startswith("untagged-"))))
             | "\(.id) \(.draft) \(.assets | length)"] | join("\n") end' <<< "$pages" \
    || { echo "::error::the releases of $REPO: not a release list: not creating or finding a draft" >&2; return 1; }
}
check() {  # one acceptable release: its id, rc 0; none: rc 1; refused: rc 3
  local rels=$1 n
  n=$(grep -c . <<< "$rels" || true)
  [ "$n" -le 1 ] || { echo "::error::$TAG has $n releases ($(tr '\n' ' ' <<< "$rels")); resolve by hand -- nothing was changed" >&2; return 3; }
  [ "$n" = 1 ] || return 1
  read -r id draft _ <<< "$rels"
  [ "$draft" = true ] || { echo "::error::$TAG is already published; no run writes to a public release" >&2; return 3; }
  echo "$id"
}
end=$(( $(date +%s) + WAIT ))
while :; do
  rels=$(list)
  rc=0; id=$(check "$rels") || rc=$?
  [ "$rc" = 0 ] && { echo "$id"; exit 0; }
  [ "$rc" = 1 ] || exit 1
  if [ "$MODE" = create ]; then
    [ "${RELEASE_DRAFT_ONLY:-0}" != 1 ] || { echo "::error::$TAG: no draft to write to (promote_to and release_tag need an existing draft)" >&2; exit 1; }
    # The POST's own id: GitHub can list a fresh API draft under a placeholder
    # tag (untagged-...) for minutes (v1.16.5), so the list would miss it.
    id=$(gh api -X POST "repos/$REPO/releases" -f tag_name="$TAG" -f name="$TAG" -F draft=true \
      -f body="Automated binary upload; the release notes follow from CHANGELOG.md (job release-notes)." --jq .id)
    [[ "$id" =~ ^[0-9]+$ ]] || { echo "::error::creating the draft of $TAG returned no id" >&2; exit 1; }
    echo "$id"; exit 0
  fi
  [ "$(date +%s)" -lt "$end" ] || { echo "::error::no release of $TAG after ${WAIT} s (ci.yml's job version creates it)" >&2; exit 1; }
  sleep "${RELEASE_POLL:-15}"
done
