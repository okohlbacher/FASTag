# CI: the macOS fallback runner (mac-studio)

FASTag's CI runs on GitHub-hosted runners. When GitHub has no macOS runner
for us (jobs sit queued for hours, or a runner label is retired), the macOS
jobs can run on the owner's Mac Studio instead: a self-hosted runner named
`mac-studio` with the labels `self-hosted, macOS, ARM64, studio`. It is a
fallback for CI checks only. Releases, release candidates, signing and
notarization always stay on GitHub-hosted runners.

GitHub Actions has no automatic fallback between runners. You choose it per
run, by hand or from a watch.

## When and how

Use it when a run's macOS jobs have waited 20 minutes or more without a
runner, or were cancelled or failed before a single step ran:

```bash
tools/macos-fallback.sh <run-id>            # checks the run, re-dispatches, prints the new run's URL
tools/macos-fallback.sh -n <run-id>         # only says what it would dispatch
tools/macos-fallback.sh --cancel <run-id>   # also cancels the stuck original
```

The tool reads the run (ci.yml, test-matrix.yml or gui-matrix.yml) and
finds its GitHub-hosted macOS jobs. If one of them got no runner, it
dispatches the same workflow on the same branch with `macos_runner=studio`.
A dispatched run keeps its other inputs, which the run kept as its
`dispatch-inputs` artifact. Add or change inputs with `-f key=value`. Use
`--force` to dispatch when nothing is stuck, and `--min-queued M` to change
the 20 minutes. It refuses:

- forks' code (a pull request from a fork);
- tags;
- `main`: a run there writes artifacts and caches in main's scope, which
  nightly tests and tag builds read. Push a branch at main's head
  (`git push origin <sha>:refs/heads/studio/main`) and dispatch that
  branch instead;
- users other than the owner;
- ci.yml release inputs (`gui_dry_run`, `gui_full_payload`, `tap_dry_run`,
  `promote_to`, `force_rebuild`, `pair`).

A pull request's run tested the merge with main. The dispatch tests the
branch as it is now, and the tool says so when the two differ.

By hand, without the tool:

```bash
gh workflow run ci.yml --ref <branch> -f macos_runner=studio
gh workflow run gui-matrix.yml --ref <branch> -f platforms=macos -f macos_runner=studio
gh workflow run test-matrix.yml --ref <branch> -f macos_runner=studio
```

To trigger it from a watch, run the tool when a run's macOS jobs are still
queued. For example, with the job-watch MCP tool or a loop:

```bash
until tools/macos-fallback.sh <run-id>; do [ $? = 3 ] || break; sleep 300; done
```

Exit status 3 means nothing is stuck yet. Exit status 4 means the run has
finished with nothing to fall back for, and the loop ends there.

## What runs on the Studio

| Workflow | On the Studio with `macos_runner=studio` | Still GitHub-hosted |
|---|---|---|
| ci.yml | `macos-arm64 build (studio)` (job build-macos-studio): build-macos's steps up to and including the portable bundle and its checks; `macos-arm64 (studio)` (job test-macos-studio): ctest | Linux and Windows jobs, every signing, app, release and promotion job |
| test-matrix.yml | `cli (macos-arm64) (studio)` | the other platforms, coverage |
| gui-matrix.yml | `gui-replay (studio)`, with Playwright limited to 2 workers | Linux, Windows, coverage |

A studio build is unsigned and only a CI result. A tag never promotes it,
and a tag's test reuse never counts it.

## Why fork code and secrets never reach it

1. **Workflows.** A job targets the Studio's labels only when
   `github.event_name == 'workflow_dispatch' && inputs.macos_runner == 'studio'`.
   Pull requests, pushes, tags and schedules always get GitHub-hosted macOS.
   ci.yml's `version` job also refuses a studio dispatch in these cases:
   - when someone other than the repository owner starts or re-runs it;
   - on a ref that isn't a branch, or on `main`;
   - together with any release input.
2. **The runner itself.** Its job-started hook
   (`tools/studio-runner/job-started.sh`) fails every job before its first
   step unless all of these hold:
   - the event is `workflow_dispatch` in okohlbacher/FASTag;
   - okohlbacher started it, triggered it and sent it;
   - the workflow is ci.yml, test-matrix.yml or gui-matrix.yml, on a branch
     other than `main`;
   - the payload carries `macos_runner=studio`.

   The workflow YAML that a branch or a fork carries doesn't matter. A fork
   PR that rewrites `runs-on` to the Studio's labels is refused there
   without running a single step.
3. **Secrets.** A runner receives the secrets that its job names. The jobs
   that can reach the Studio name none. build-macos holds the signing and
   notarization steps and always runs on GitHub-hosted legs (`macos_legs`).
   build-macos-studio reuses only the anchored steps that name no secret.
4. **Promotion.** These checks refuse self-hosted builds:
   - `rc-manifest.py` records each part's runner (`--runner`), and merge and
     verify refuse any file that wasn't built on a GitHub-hosted runner;
   - `release-candidate.sh` skips any run with a job on a self-hosted runner
     (from the API, in all attempts);
   - `tested-tree.sh` ignores jobs on self-hosted runners;
   - `RC_CANDIDATE` and the `release candidate` job are off on a studio
     dispatch.
5. **Caches.** A self-hosted job writes no GitHub cache: the micromamba
   environment, the pip cache and the OpenMS install are saved only from
   GitHub-hosted runners. A tag build therefore can't restore anything that
   the Studio wrote.

`.github/scripts/tests/studio_runner_test.sh` holds the workflow files to
points 1 to 4 on every pull request. Examples of what it catches: a secret
added to a shared step that a studio job uses, a new self-hosted label, or a
`pull_request_target` trigger.

What remains, all of it after a job has been admitted:

- **One user.** Jobs run as the Studio's user `oliver`, the same account that
  runs Hermes, Ollama and the Orca server. The redirected HOME doesn't stop
  absolute paths, so an admitted job can read `~/.hermes/.env` and `~/.ssh`.
  It can also rewrite the gate itself (`hooks/`, `.env`), the cached
  actions and the toolchains, which persist between jobs. The only things
  that make this safe are the gate and "only the owner dispatches code the
  owner has read". A compromised dependency in an admitted job breaks it.
- **The remedy** needs sudo: a dedicated runner user with no access to
  oliver's files (see the setup log, output/ci-studio-runner/SETUP.md).
- **Cache writes.** Every job that can run on the Studio has
  `cache-mode: read`. GitHub then gives it a read-only cache token, so even
  its own code can't save a cache that a later GitHub-hosted run of the
  same branch (a release candidate) would restore. A studio run is also
  never on main.
- **Downloads before the gate.** The runner downloads and extracts the
  job's actions before the gate runs, but executes none of them. A refused
  job therefore costs a download and runs nothing.
- **Artifacts.** A studio run's bundle can become "the newest green ci.yml
  run" that a test-matrix or gui-matrix dispatch of that branch tests
  (tools/fetch_test_cli.sh). That run is test-only. Tags and pull requests
  use their own commit's push or pull_request run.

Keep the repository setting **Settings > Actions > Fork pull request
workflows** at "Require approval for all external contributors" as a
second line.

## The runner on the Studio

- **Location.** `~/gh-runners/FASTag.noindex` on the Studio (`ssh oliver@100.94.67.26`;
  see the mac-studio skill). It sits beside the other repositories' runners
  in `~/gh-runners/`. The `.noindex` suffix keeps Spotlight out: without it,
  the first job's conda unpack set `mds_stores` to about 330% CPU at normal
  priority.
- **Version.** actions/runner osx-arm64, with automatic updates on, so that
  an idle fallback doesn't fall below GitHub's minimum version.
- **Service.** LaunchAgent
  `~/Library/LaunchAgents/actions.runner.okohlbacher-FASTag.mac-studio.plist`,
  from `tools/studio-runner/actions.runner.plist.template`. It runs as
  `oliver` with `ProcessType Background` (as `taskpolicy -b`: efficiency
  cores, throttled I/O), `Nice 10` and low-priority I/O. Every job inherits
  these settings, so Hermes, Ollama and the Orca server keep priority. One
  runner runs one job at a time.
- **Job environment** (`.env`; the runner reads it literally, so the paths
  are absolute, `/Users/oliver/gh-runners/FASTag.noindex/...`):
  - `HOME=<runner>/home`, so tools write their dotfiles and caches there
    and not in the real `~`;
  - `STUDIO_PYTHON=<runner>/_work/_tool/Python/3.12.14/arm64/bin/python`:
    setup-python on macOS always installs into `/Users/runner/hostedtoolcache`
    with `sudo installer`, so on a self-hosted runner the workflows skip it
    and put this Python 3.12 on PATH instead;
  - the two hooks (`ACTIONS_RUNNER_HOOK_JOB_STARTED` and
    `ACTIONS_RUNNER_HOOK_JOB_COMPLETED`, deployed to `hooks/`);
  - `HOMEBREW_NO_AUTO_UPDATE`, `HOMEBREW_NO_INSTALL_UPGRADE` and
    `HOMEBREW_NO_INSTALL_CLEANUP`;
  - `LANG=en_US.UTF-8`.

  `.path`, absolute as well:
  `<runner>/shims:<runner>/home/.cargo/bin:/Users/oliver/gh-runners/bin:/usr/bin:/bin:/usr/sbin:/sbin`.
- **Shims.** `shims/brew` (`tools/studio-runner/brew`) confirms preinstalled
  formulae and refuses any change to the owner's Homebrew; Ollama is a
  Homebrew formula there. `shims/dylibbundler` and `shims/zstd` link to
  Homebrew.
- **Hooks.**
  - Job-started: the gate above, then it empties the workspace and resets the
    job HOME's micromamba environments and shell init files. The workspace
    is the fixed path `_work/FASTag/FASTag`, never `GITHUB_WORKSPACE`, which
    a step can rewrite. It writes the job HOME's `.bash_profile` with
    `STUDIO_PYTHON`'s directory first on PATH: login shells start from
    path_helper, which would give the Command Line Tools' Python 3.9 as
    `python3`. The gate uses `/usr/bin/jq`, which ships with
    macOS 15 and later; without it every job is denied.
  - Job-completed: removes the workspace and the micromamba environment,
    resets the seeded Python, and trims the download caches when the job
    HOME passes 25 GB.
  - Log: `_diag/hooks.log`.
- **Toolchains** (user-level, no sudo):
  - rustup with stable Rust in the job HOME;
  - Homebrew `dylibbundler`;
  - Python 3.12 in `_work/_tool/Python/<version>/arm64` (`STUDIO_PYTHON`), a
    relocatable python-build-standalone from `uv python install 3.12`, with
    a pristine copy in `pristine/` that the job-completed hook restores.

  The jobs fetch the rest themselves:
  - micromamba and the conda environment (`.github/env/openms.yml`);
  - .NET (dotnet-install into `RUNNER_TEMP`, pinned in ci.yml);
  - Node (setup-node);
  - Playwright's browsers (into the job HOME's cache).

  No job needs Xcode.app: Command Line Tools are enough.

Commands on the Studio (`cd ~/gh-runners/FASTag.noindex`):

```bash
./svc.sh status                      # running?
./svc.sh stop                        # stop taking jobs (the runner shows offline)
./svc.sh start
tail -20 _diag/hooks.log             # accepted / DENIED jobs, disk after each job
```

To unregister it for good, get a removal token on the laptop (never store a
PAT on the Studio):

```bash
gh api -X POST repos/okohlbacher/FASTag/actions/runners/remove-token --jq .token
# on the Studio:
cd ~/gh-runners/FASTag.noindex && ./svc.sh stop && ./svc.sh uninstall && ./config.sh remove --token <token>
```

Then move `~/gh-runners/FASTag.noindex` to the Trash. To register it again, take a
registration token (`.../runners/registration-token`), run
`ACTIONS_RUNNER_INPUT_TOKEN=<token> ./config.sh --unattended --url https://github.com/okohlbacher/FASTag --name mac-studio --labels studio --work _work`,
and write back `.env` and `.path`, because config.sh rewrites them. Then run
`GITHUB_ACTIONS_RUNNER_SERVICE_TEMPLATE=$PWD/actions.runner.plist.template ./svc.sh install`
and `./svc.sh start`.

# CI: the OpenMS pin

FASTag builds against one OpenMS commit, `OPENMS_REF` in `ci.yml` and `windows.yml` (the two move in lockstep).
From FASTag 1.18 it is `8024a93964cf63e548227b5d34608bbdd2c60d10`: OpenMS develop `db4a504491` (2026-12-02)
plus the mzQC reader, the head of the open pull request OpenMS/OpenMS#11039 (owner decision 2026-12-02: build
on the pull request's head; do not wait for the upstream merge).

- **Fetching it.** The commit is fetched from OpenMS/OpenMS itself, by SHA (`git fetch --depth 1 origin
  $OPENMS_REF`): GitHub serves a commit by SHA while a ref of the repository reaches it, here
  `refs/pull/11039/head`. If that fetch is refused, the checkout step fetches `refs/pull/$OPENMS_PR/head`
  (`OPENMS_PR: "11039"`) and then checks out the pinned SHA, so a moved pull request head fails loudly instead of
  building other code. The same commit is the branch `feature/mzqc-reader` of okohlbacher/OpenMS. A local or
  cluster build does the same (BUILDING.md, "OpenMS at the pinned commit").
- **Cache and prebuilt installs.** The OpenMS cache key holds `OPENMS_REF`; a new pin builds OpenMS from source
  once per leg (about an hour). Until the new installs are pinned in `.github/env/openms-prebuilt.sha256`, every
  job discards the restored cache and builds OpenMS itself, and source builds are not bit-identical: a release
  candidate then fails "The shipped CLIs were built against the tested OpenMS" (1.18.0). After the first main push
  on a new pin, pin per leg the tree digest of the install main's cache holds: the `tree=` of the job whose step
  "Save OpenMS" says "Cache saved" (the build job's "OpenMS install not pinned" notice is that digest only when
  its own save won). Later cold caches then take the prebuilt install.
- **The pin check.** On every pull request, ci.yml's job `OpenMS pins` (`.github/scripts/openms-pins.py`) computes
  each OpenMS cache key the way the workflows do (each step "OpenMS cache key", ci.yml's build legs, `hashFiles`
  over CRLF line endings for Windows unless `.gitattributes` keeps the file LF) and looks for its line in
  `.github/env/openms-prebuilt.sha256`. A key that is new in the pull request (it moves `OPENMS_REF`,
  `.github/env/openms.yml` or a recipe) and has no line gets a warning: it cannot be pinned before main has built
  it. It fails when:
  - a key the base already had is still unpinned, so a forgotten follow-up shows on the next pull request instead
    of in a release candidate;
  - the pull request adds a pin for a key that is new in it (that digest cannot be main's);
  - a key has two lines (openms-prebuilt.sh takes the first);
  - `OPENMS_REF` differs between ci.yml and windows.yml. Tests: `.github/scripts/tests/openms_pins_test.sh`.
- **Filling the pins after the first main run.** The pull request that moves the key merges with warnings. Then,
  once main's push runs of ci.yml (linux-x64, linux-arm64, macos-arm64) and windows.yml (windows-x64) have built
  OpenMS:
  1. For each leg, open main's push run and find the job whose step "Save OpenMS" logged `Cache saved with key:
     <key>`. Where two jobs of a leg built OpenMS (a test and a build job), only one save wins; the other logs
     "Unable to reserve cache ... another job may be creating this cache". Never take the digest of the loser.
  2. In that job, step "Record the OpenMS identity" logged `tree=<64 hex>`. The pin line is `<tree>  <key>`
     (two spaces). When the winner is the build job, its "OpenMS install not pinned" notice prints the same line.
     For example: `gh run view <run> --job <job> --log | grep -E 'tree=|Cache saved|Unable to reserve'`.
  3. Add the four lines in one pull request; its `OpenMS pins` job passes when every key is pinned. 1.18.0's
     pins: commit 7b48404e (main run 46987422299) and, for Windows, main run 46987422230, job "windows-x64 build".
  The next main push then uploads the pinned installs to the deps release (`deps-openms-<8 hex>`), and every later
  job restores or fetches them instead of compiling OpenMS (about an hour; 90 minutes on Windows).
- **Moving the pin.** Change `OPENMS_REF` in both workflows, BUILDING.md, README, BOM.md and the comment of
  `.github/env/openms.yml`; rebuild the cluster install (`/ceph/ibmi/abi/oliver/opt/openms-develop-<sha>-vendor`,
  recipe `.github/scripts/build-openms.sh` with the env `fastag-omsdev`) and run the identity gate
  (`tools/gate_job.sh`, and `tools/baseline_identity_gate.sh` against the same FASTag source on the old pin).
  When #11039 is merged upstream, the pin moves to a develop commit that contains it and `OPENMS_PR` becomes "".

# CI: GUI checks on pull requests

gui-matrix.yml's full matrix (real-output replay on macOS, the real app on Linux and Windows, the coverage report)
runs on a feature-release tag, on a pull request labelled `gui-full-test`, and on dispatch. In 1.18.0 two failures
surfaced only in the release candidate's matrix: a new output option (#217) without an entry in
`gui/e2e-real/oracle.mjs`, and a keyboard spec (#210) that needs Option-Tab in WebKit on macOS.

So an unlabelled pull request runs gui-matrix's **mode pr** when it touches the GUI's parameter manifest, views or
specs (`gui/src/`, `gui/e2e-real/`, `gui/e2e-web/`, `gui/src-tauri/src/`, the lock file), where the CLI declares its
options (`src/*Options*`, `src/CliParam.h`, `src/FASTagTool.h`), the OpenMS pin (`.github/env/`, `OPENMS_REF` or
`OPENMS_PR` in ci.yml or windows.yml) or the checks themselves (`.github/scripts/gui-paths.sh` has the list). Job
`plan` decides it in seconds from the git diff; other pull requests run nothing else, and their merge gate stays
one green build. Mode pr runs:

- **gui-linux**, as in the full matrix: the debug app with the pull request's own portable linux-x64 CLI, taken as
  soon as ci.yml's build job has uploaded it (`CLI_WAIT=artifact` in `tools/fetch_test_cli.sh`), not after the
  whole run, plus the oracle test (#217's failure).
- **gui-webkit (macOS, pull request)**: the oracle test and the e2e suite in WebKit only, on the e2e build, with
  no CLI and no replay (#210's failure). One GitHub-hosted macos-15 job of about 15 minutes.

No Windows job, no replay, no coverage report: the tag's full matrix keeps them. As with a labelled pull
request, adding or removing any label starts a new gui-matrix run that cancels the one in flight (one concurrency
group per pull request), so label a GUI pull request before its checks start, or expect them to restart. A label `gui-full-test` on the pull
request runs the full matrix instead.

macOS capacity: gui-webkit is the pull request's only macOS job in gui-matrix. When it has found no runner after
30 minutes it is not a merge blocker: merge on ci.yml's build and gui-linux, and look at gui-webkit's result when it
runs (it is never cancelled by the merge). A test failure in it is a real failure, though, as in #210. The studio
fallback is not offered for it: a pull request never runs on the self-hosted runner.
