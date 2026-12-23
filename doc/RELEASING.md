# Releasing FASTag

These rules come first. [CI.md](CI.md) describes the machinery; nothing there is a reason to release.

## When

1. **Only on the owner's order**, and at most once a week. Agents and contributors do not propose, prepare
   or cut a release on their own; they may say that a merged change looks urgent.
2. **A hotfix** between two weekly releases needs one of four reasons: wrong results, data loss, an install
   that does not work, or a security problem. Speed, a new option, documentation, a dependency update and CI
   changes wait for the next release.

## What: every release has a goal and a content list

3. **A release is a GitHub milestone named `X.Y.Z`.** Its description is the goal, in the owner's words: one
   or two sentences on what users get, and, where it helps, what is deliberately left out. Its issues and
   pull requests are the content.
4. **The owner sets the goal and the content.** An item enters a milestone when the owner puts it there (or
   says so). A pull request without a milestone still ships with the next release and gets its CHANGELOG
   line, but it is never a reason to release and never delays one.
5. **A release starts only when its milestone is complete**: a goal, at least one finished item, no open
   item. `tools/release-goal.sh X.Y.Z` checks this and prints goal and content; the release preflight runs
   it. An item that is not ready is moved out of the milestone by the owner, not waited for in silence.
6. **The backlog is not a release plan.** Backlog items carry no version number. Ideas, review findings,
   follow-ups and dependency updates go to the backlog and stay there until the owner moves one into a
   milestone.
7. **The CHANGELOG section of `X.Y.Z` begins with the goal**, then lists the changes.

## Done

8. **A release is finished when its artifacts are published and the Homebrew tap is verified.** The
   milestone is closed then (`tools/release-goal.sh X.Y.Z --close`). A failed tap, page or archive step is
   repaired on its own; it is not a new release.
9. **A release creates no pull requests.** The website citation is committed to `gh-pages` by the
   post-release job. The version bump rides in the last ordinary pull request of the milestone
   (`tools/bump-version.sh X.Y.Z`). The score
   baseline moves only for a deliberate output change or a moved OpenMS identity, in the next ordinary pull
   request that needs it.
10. **Nothing left over authorizes the next release**: not a baseline move, not a pin, not documentation
    that names the version, not a review finding.

## Around it

11. **One pull request per OpenMS pin move**, with the four prebuilt installs built first and pinned in the
    same pull request (CI.md, "One cold build per new pin"). Repin for correctness, a needed feature,
    security or a measured benefit; batch the rest.
12. **A CI change needs a failure that happened or a risk that can be named**, and it removes what it
    replaces. No test may pin the wording of a workflow; tests check behaviour and security invariants.
    CI.md states rules, not incident histories (git has those).
13. **One review round per change.** Wrong results, data loss and security findings are fixed before the
    merge. Everything else becomes one backlog line; a finding does not start a pull request by itself.
14. **Version numbers**: a patch is fixes, documentation and CI with identical output; a changed default, a
    new or removed option or changed output is a minor version.

## How

The owner names the version; the milestone must be complete. Then `tools/release-preflight.sh X.Y.Z` and one
run: `gh workflow run ci.yml --ref main -f release=X.Y.Z`. It builds, tests, packages and uploads to a draft,
creates the tag last and publishes; `post-release.yml` then verifies the publication and closes the milestone
(CI.md, "The release run and post-release"). A rehearsal on any branch publishes nothing:
`-f release=X.Y.Z -f release_rehearsal=true`.
