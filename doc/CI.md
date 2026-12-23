# CI: the studio runner (mac-studio), the default for macOS

FASTag's macOS jobs run on the owner's Mac Studio by default: a self-hosted
runner named `mac-studio` with the labels `self-hosted, macOS, ARM64,
studio`. That covers every macOS job
of ci.yml (build with signing, notarization and the release run's
macOS parts; ctest; cargo-warm), gui-matrix.yml (gui-replay, gui-webkit)
and test-matrix.yml (an owner's dispatch). Linux and Windows stay
GitHub-hosted. Since 2026-12-07 a second runner on the same Mac,
`mac-studio-test` (labels `self-hosted, macOS, ARM64, studio-test`), runs
ci.yml's macOS ctest job (`test-macos`) and, since the same day, the release
run's check of its macOS disk images (`promoted-smoke-macos`, in a clean room
of its own), and nothing else ("Two runners", below).

## Switching

- **Repository variable `MACOS_RUNNER`.** Unset or `studio`: the studio.
  `github`: GitHub-hosted `macos-15` for every macOS job, as before 1.18.1.
  `gh variable set MACOS_RUNNER --body github` switches back at once (the
  next run reads it); `gh variable delete MACOS_RUNNER` returns to the
  studio. Use it when the Studio is down: its jobs otherwise wait in the
  queue (GitHub holds a self-hosted job up to 24 h).
- **Dispatch input `macos_runner`** (ci.yml, gui-matrix.yml, test-matrix.yml):
  `default` follows the variable; `github` or `studio` overrides it for that
  run. An explicit `studio` that cannot be honoured (not the owner) fails
  the run.
- **What never runs there**, whatever the switch says: a fork's pull request,
  any run that someone other than the owner started or re-ran (a bot such
  as Dependabot, a collaborator), test-matrix's nightly schedule and
  windows.yml. ci.yml's job `version` (step `mrunner`) and
  gui-matrix.yml's job `plan` decide it and print the reason in the summary.
- **The other way round**, when GitHub has macOS runners but the variable
  says `github` and a run's macOS jobs got none: `tools/macos-fallback.sh`
  (below) re-dispatches it with `macos_runner=studio`.

## What makes it safe enough, and what remains

1. **Who reaches it.** The workflows send a job there only for the owner's
   own push to main, own pull request from this repository (the
   pull request's author too, so an owner's label or reopen on someone
   else's pull request does not bring its code here) or dispatch (actor and
   triggering actor are the owner). The runner checks the same
   again before the first step: its job-started hook
   (`tools/studio-runner/job-started.sh`) refuses every other job (repository,
   event push/pull_request/workflow_dispatch, actor, triggering actor,
   sender, ci.yml/test-matrix.yml/gui-matrix.yml, the pull request's head
   repository, `macos_runner` not `github`) and kills its Runner.Worker
   (SIGKILL), so that no step of it runs, whatever YAML a branch or a fork
   carries. Failing the hook alone is not a refusal: the probe run
   47277854571 (2026-12-04, a workflow outside the allow-list) was DENIED
   by the hook, and its `if: always()` and `if: failure()` steps then ran on
   the studio. A TERM would be a cancel, and a cancelled job runs its
   `always()` steps too.
   **What remains:** the job reaches the runner before it is refused, so
   GitHub assigns it there at all. On this public repository that takes the
   owner's approval of a fork's run ("Require approval for all external
   contributors", below), or a collaborator (there is none). An admission
   boundary before assignment needs the owner: a runner group restricted to
   selected workflows (organizations only, so the repository would move to
   one), or just-in-time runners that a service on the studio registers
   only for jobs it has checked (`workflow_job` webhook, `generate-jitconfig`).
   Until the killing hook is deployed on the studio, approve no fork's run
   whose pull request touches `.github/`.
2. **Signing material** (ci.yml build-macos, steps "Import Apple Developer ID
   cert ..." and "Delete signing keychain"):
   - the certificate goes into a keychain in the job's `RUNNER_TEMP`, with a
     random password generated in the step; the `.p12` is written with umask
     077 and removed at once (also on failure);
   - a job's keychain search list is not the account's: the runner's `.env`
     sets `HOME=<runner>/home`, and with `Library/Preferences` there (the
     job-started hook makes it) `security` keeps the "user" search list and
     default keychain of every job in `<runner>/home`. The account's own list
     (`login.keychain-db`, `System.keychain`), which Hermes uses, never sees
     a job's keychain (checked on the Studio 2026-12-03 with a scratch HOME);
   - that list and the default keychain are recorded before; the job
     keychain and the System keychain go in front for the job; the default
     keychain is changed only on a GitHub-hosted runner;
   - the notarization credentials become a notarytool keychain profile in
     that keychain (`NOTARY_PROFILE`, `NOTARY_KEYCHAIN`), so notarize.sh
     passes no password on a command line (it has no such fallback; the
     profile is made three times at most, then the job fails);
   - no password is on any command line of the signing steps (every process
     of the machine can read those with `ps`): `security` gets the keychain
     and `.p12` passwords as commands on stdin (`security -i`), and
     notarytool's prompt gets the app-specific password from `expect`, which
     reads it from the environment. Left: Tauri's own notarization of the
     app reads `APPLE_PASSWORD` from its environment and passes it on; an App
     Store Connect API key (`APPLE_API_KEY`, `APPLE_API_ISSUER`,
     `APPLE_API_KEY_PATH`, and `notarytool --key`) would remove the password
     altogether (owner: a new key and secrets);
   - Tauri gets no certificate on the studio (it would make a keychain of its
     own in the user's account) and signs with the identity already in the
     job keychain;
   - the cleanup (`always()`) deletes the keychain and the notary files,
     fails the job if the keychain file or the `.p12` is still there,
     restores the search list and default keychain, and fails the job if
     they differ from before;
   - both hooks also take any keychain under the runner's folder out of the
     runner's search list and away from its default keychain, and delete it,
     so a cancelled job leaves nothing either.
   - **One-time setup on the Studio:** Apple's
     public Developer ID G2 intermediate (`.github/certs/DeveloperIDG2CA.cer`,
     SHA-256 `f16cd3c54c7f83cea4bf1a3e6a0819c8aaa8e4a1528fd144715f350643d2df3a`)
     is in `oliver`'s login keychain. codesign's trust evaluation takes
     intermediates only from the account's own keychains (and the System
     ones), never from the job keychain in `RUNNER_TEMP`, whatever the
     search list or default keychain says: without it every signing fails
     with "unable to build chain to self-signed root" and
     errSecInternalComponent (`Trust evaluate failure: [leaf
     MissingIntermediate]` in `log show`). GitHub's images carry it in the
     System keychain. Check:
     `security find-certificate -c "Developer ID Certification Authority" -Z ~/Library/Keychains/login.keychain-db`
     (SHA-1 `5B45F61068B29FCC8FFFF1A7E99B78DA9E9C4635`). Remove (signing on
     the Studio then fails): `security delete-certificate -Z 5B45F61068B29FCC8FFFF1A7E99B78DA9E9C4635 ~/Library/Keychains/login.keychain-db`.
     With a dedicated runner user (point 7), import it into that user's
     login keychain or, with sudo, into `/Library/Keychains/System.keychain`.
   Check after a run, over ssh (the account's HOME): `security list-keychains`
   still shows `login.keychain-db` and `System.keychain`, and
   `ls ~/gh-runners/FASTag.noindex/_work/_temp/*.keychain-db` finds nothing.
3. **Release scripts.** A release's macOS files are studio builds (unless
   the run's macOS jobs were GitHub-hosted).
   The macOS deployment target is checked however new the Studio's macOS is
   (`tools/macos_minos_check.py`, in "Assert the macOS deployment target" for
   the CLI bundle and in the dmg step for the shipped app): every Mach-O, the
   .NET runtime's included, targets `MACOS_MIN_VERSION` (13.4) or lower;
   FASTag's own (`FASTag.bin`, the app's executable, the OpenMS libraries)
   exactly 13.4; and the app's `LSMinimumSystemVersion` is 13.4.
   **The SDK differs.** Studio builds link the CLI (`FASTag.bin`) and the app
   executable (`fastag`) against the SDK of the Studio's Command Line Tools,
   macOS 27.2, where GitHub's macos-15 image used 15.5 (`vtool -show-build`:
   1.18.0 sdk 15.5; the studio dry run of #223, run 47106087569, sdk 27.2;
   both minos 13.4, `LSMinimumSystemVersion` 13.4). The OpenMS libraries
   keep 15.5: they are the pinned prebuilt install. The deployment target
   still decides which macOS runs the binaries, but behaviour that Apple
   keys on the linked SDK ("linked on or after") follows 27.2. A pinned SDK
   needs the owner: install an Xcode or Command Line Tools package with the
   wanted SDK (Xcode 16.4 ships macOS 15.5; `sudo xcode-select -s` or
   `DEVELOPER_DIR=/Applications/Xcode_16.4.app/Contents/Developer` for the
   runner's `.env`), or point the builds at an extracted
   `MacOSX15.5.sdk` with `SDKROOT` (CMake `CMAKE_OSX_SYSROOT`, cargo's
   `SDKROOT`); either is a deliberate change of the release toolchain.
4. **Caches.** The studio restores GitHub caches and saves the OpenMS
   install like a GitHub-hosted runner ("Save OpenMS": `runner.name ==
   'mac-studio'`), so that after a pin move main's studio build is the macOS
   install to pin ("OpenMS install not pinned" on the main push, as for the
   other legs; the tree= of the job whose save won; build-macos saves, the
   test job on `mac-studio-test` never does). A restored install is
   still used only when its digest is pinned. The micromamba environment is
   not cached from the studio (`runner.environment == 'github-hosted'`). A
   cache miss of a pinned install fetches the pinned prebuilt OpenMS
   (`.github/env/openms-prebuilt.sha256`), so build and test jobs on the
   studio use the same pinned install and the release run's check
   "The shipped CLIs were built against the tested OpenMS" holds. Cargo's
   cache key carries `ImageOS`, unset on the studio, so the studio's cargo
   caches and GitHub-hosted ones never mix.
   **Building OpenMS on the studio.** The studio has a stale
   `/Library/Frameworks/libcurl.framework` (curl 7.61.1). CMake looks in
   framework folders FIRST by default and found it before the conda env's
   curl; OpenMS 685e0290 needs curl >= 7.66 and its configure failed (main
   push 47198530851). The macOS OpenMS build loads
   `.github/scripts/macos-find-framework-last.cmake` (`CMAKE_FIND_FRAMEWORK
   LAST`) through `CMAKE_TOOLCHAIN_FILE`, and FASTag's Configure passes the
   same; the recipe (`build-openms.sh`) and so the cache keys and pins stay
   unchanged. /Library/Frameworks on the studio is left as it is.
5. **Two runners.** `mac-studio` (label `studio`) runs every macOS job but
   one, one after another: the builds with signing and notarization, the
   release run's macOS parts, cargo-warm, gui-matrix's WebKit GUI
   replay and test-matrix's owner dispatches. Signing stays there because
   the signing keychain lives in that runner's job HOME and Apple's
   intermediate in the account's login keychain; the GUI replay because two
   WebKit/Playwright sessions at once overload the WindowServer. The second
   runner `mac-studio-test` (label `studio-test`, folder
   `~/gh-runners/FASTag-test.noindex`) runs only ci.yml's `test-macos`
   (ctest) and `promoted-smoke-macos` (the release run's check of its macOS images),
   beside whatever `mac-studio` runs: the workflows send nothing
   else there (`macos_legs_test` of job `version`), and its job-started hook
   refuses any other job (the runner's registered name in `.runner` decides
   the role, never the job). Its hooks leave the fixed `/tmp` names of the
   build steps alone, which a build beside it uses. test-macos still waits
   for build-macos (`needs`): it installs the build's conda list, and its
   wait for that list (45 minutes) can run out while build-macos queues
   behind other jobs of `mac-studio`. The gain: a run's ctest no longer
   holds `mac-studio`, so the next run's build or a GUI replay starts at
   once. No job on `mac-studio`
   waits for another run while holding the runner: gui-matrix.yml's
   gui-replay waits for its ci.yml build in job `cli-ready` on Linux first
   (`CLI_FIND_ONLY` in `tools/fetch_test_cli.sh`) and then tests exactly the
   run cli-ready named (`CLI_RUN_ID`, checked again). ci.yml's
   cancel-in-progress still cancels a superseded run's queued jobs.
   **What a test job executes.** test-matrix.yml and gui-matrix.yml run a CLI
   that `tools/fetch_test_cli.sh` downloads from an earlier run. It takes only
   trusted producers: a run of this repository's own branches that the owner
   started and (re-)ran, of a push, a dispatch or the owner's pull request; or
   the run of exactly the commit `CLI_SHA` (on the studio also from this
   repository). A contributor's or a fork's green artifact of the same branch
   name is skipped, and the dispatched ref reaches the shell only as data.
   With `CLI_SHA`, a pinned run (`CLI_RUN_ID`) must be a run of that commit
   too.
6. **Residual risk: one user account.** Jobs run as the Studio's user
   `oliver`, the account that also runs Hermes (with its WhatsApp gateway),
   Ollama and the Orca server. Every process of that account can read
   another's environment (`ps -E`), memory and files while a job runs: the
   signing certificate's private key in the unlocked job keychain, the
   notarization password (Tauri still passes `APPLE_PASSWORD` to notarytool
   on its command line while it notarizes the app), and the job's
   `GITHUB_TOKEN`. In the other direction an admitted job can read
   `~/.hermes/.env` and `~/.ssh` and can rewrite the hooks and toolchains.
   Other repositories' runners on the Studio run as the same user too, and a
   concurrent change of the keychain search list by one of them can be
   undone by FASTag's restore. The gate and "only the owner's own code"
   are what make this acceptable (the repository has no other
   collaborator; with one, a commit they push to the owner's pull request
   branch would run here at the owner's next push or label, and a dispatch
   runs whatever the chosen ref holds); a compromised dependency in an admitted
   job, or a prompt injection that makes Hermes read a job's process, breaks
   it.
7. **The upgrade path** (needs sudo, so the owner): a dedicated macOS user
   for the runner (`sudo sysadminctl -addUser ghrunner ...`), the runner
   folder owned by it and moved out of `~oliver`, the service as a
   LaunchDaemon with `UserName ghrunner` (`sudo ./svc.sh install ghrunner`
   from a fresh `config.sh`), no read access to `/Users/oliver`
   (`chmod 700`), and the hooks and `.env` re-deployed there. A LaunchDaemon
   also starts after a reboot without a login (see below). Then signing
   material and Hermes no longer share an account.

Keep the repository setting **Settings > Actions > Fork pull request
workflows** at "Require approval for all external contributors" as a
second line.

## When the Studio is down

The runner is a LaunchAgent of `oliver` (`RunAtLoad`): it starts when that
user logs in. FileVault is on and there is no automatic login, so after a
reboot or power cut (`autorestart` is 0) nothing runs until someone logs in
at the console, the same as Hermes (mac-studio skill). Switch to GitHub
(`gh variable set MACOS_RUNNER --body github`) and re-run the waiting runs;
switch back when the runner shows online (`./svc.sh status` on the Studio,
or Settings > Actions > Runners).

**Apple unreachable while the Studio is up.** On 2026-12-05 (about 20:05 to
22:30 CET) every NSURLSession request on the Studio timed out (-1001):
notarytool, codesign's timestamp, `nscurl`, while `curl` to the same hosts
answered in 0.2 s. The 1.21.0 candidate failed three times, each after a slow
timeout. `.github/scripts/apple-netprobe.sh` checks that path in seconds:
`nscurl https://www.apple.com` (whose exit status is 0 even on a failed
load: the output decides) and `notarytool history` with made-up credentials
(a 401 from Apple means reachable; no secret anywhere, no keychain profile),
both by absolute path (`/usr/bin/nscurl`, `/usr/bin/xcrun`: the preflight's
replay has an xcrun shim in PATH that answers notarytool without Apple).
It runs as the step "Apple reachable through NSURLSession (studio)" right
after "Detect macOS signing readiness" in ci.yml's macOS build on the studio,
so a release run fails there at once with the cause named; as
`tools/studio-preflight.sh netprobe` (also the first thing `start` does;
`--skip-netprobe`); and as check (6) of `tools/release-preflight.sh`. When it
fails: wait and re-run (it recovered by itself on 2026-12-05), or switch the
run to GitHub's runners. Tests: `.github/scripts/tests/apple_netprobe_test.sh`.

## tools/macos-fallback.sh (with MACOS_RUNNER=github)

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
the 20 minutes. It still refuses, as it did while the studio was only a fallback (stricter
than the workflows now are):

- forks' code (a pull request from a fork);
- tags;
- `main` (push a branch at main's head,
  `git push origin <sha>:refs/heads/studio/main`, and dispatch that branch);
- users other than the owner;
- ci.yml's dry-run inputs (`gui_dry_run`, `gui_full_payload`, `tap_dry_run`) and a release or its rehearsal
  (`release`, `release_rehearsal`); dispatch those by hand with `-f macos_runner=studio`.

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
  `oliver` with `ProcessType Standard`, `Nice 10` and low-priority I/O.
  Every job inherits these settings: it may use every core, and Hermes,
  Ollama and the Orca server (nice 0) still get the CPU first whenever they
  want it. Until 2026-12-04 it was `ProcessType Background` (as
  `taskpolicy -b`), which confines every job to the M3 Ultra's 8 efficiency
  cores: a single-threaded loop took 3.5 s there against 0.69 s at Standard,
  nice 10 (with the studio's load at 36), and the studio's macOS build and
  test jobs ran 2.5 to 3 times longer than on a GitHub-hosted macos-15. One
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
  Homebrew formula there. `shims/dylibbundler`, `shims/zstd`,
  `shims/zstdmt` and `shims/unzstd` link to Homebrew. actions/cache on macOS
  compresses with `zstdmt` whenever `zstd` is on PATH and restores with
  `unzstd`: without `zstdmt` every cache save fails, which actions/cache
  reports only as a warning (a main push now fails on it, step "OpenMS cache
  saved"); without `unzstd` every restore fails and the job builds OpenMS
  again.
- **`.path` drifts.** The listener reads `.path` when it starts; `env.sh`
  (run by `config.sh`, or by hand from an ssh shell) rewrites it with the
  calling shell's PATH. On 2026-12-04 the file held an ssh login PATH
  (`~/.local/bin:/opt/homebrew/bin:...`: no shims, no cargo) while the
  running listener still had the documented one, so the next restart would
  have dropped cargo (the desktop app's build) and the brew shim. Restored
  that day; the Studio preflight (below) compares both with the documented
  value.
- **Hooks** (the same two files on both runners).
  - Both: the runner's role from its registered name (`.runner`,
    `agentName`: `mac-studio` or `mac-studio-test`; any other name, or none,
    refuses every job); they delete App Store Connect key material,
    `_work/_temp/asc-api-key.*` (ci.yml's import step writes the .p8 there and
    its always() cleanup removes it; a hard-killed job never gets that far),
    and log the names they removed, never contents. The runner itself also
    empties `_temp` when the next job starts; the hooks do not rely on it.
  - Both: disk images mounted under the runner's `_work/` (the clean-room
    check mounts the release's macOS images in its `RUNNER_TEMP`; a job killed
    hard never reaches its always() step) are detached and logged by mount
    point; no other mount is touched.
  - Job-started: the gate above (on `mac-studio-test` only ci.yml's
    `test-macos` and `promoted-smoke-macos`), then it empties the workspace and resets the
    job HOME's micromamba environments and shell init files. The workspace
    is the fixed path `_work/FASTag/FASTag`, never `GITHUB_WORKSPACE`, which
    a step can rewrite. It writes the job HOME's `.bash_profile` with
    `STUDIO_PYTHON`'s directory first on PATH: login shells start from
    path_helper, which would give the Command Line Tools' Python 3.9 as
    `python3`. The gate uses `/usr/bin/jq`, which ships with
    macOS 15 and later; without it every job is denied.
  - Job-completed: first stops the processes the job left running from the
    workspace (owner decision 2026-12-08; a cancelled step's child outlives
    the step's shell: ci.yml 47905755644's bundled FASTag, cwd `/tmp`, was
    still in dyld when the workspace went, and macOS wrote a harmless crash
    report). Every process of the account whose executable or working
    directory is inside `_work/FASTag/FASTag` (physical paths, from libproc,
    never argv), except the hook, its ancestors (Runner.Worker, the listener)
    and its own children: SIGTERM, up to 5 s (one that appeared meanwhile
    gets its SIGTERM and 2 s too), then SIGKILL to those a fresh scan still
    finds there, each checked again right before its signal; a
    failing process listing signals nothing ("NOT CHECKED"). Logged by name
    and pid only (`leftover processes stopped: FASTag[41816]`). Anything
    outside the workspace (Hermes, Ollama, Orca, the other runner) is never
    signalled; the residual race (a pid that exits and is reused within
    microseconds between the check and the signal) is accepted. Then it
    removes the workspace and the micromamba environment, resets the seeded
    Python, and trims the download caches when the job HOME passes 25 GB.
    Every command is best effort (`set +e`): a failed clean-up never fails
    the job.
  - Log: `_diag/hooks.log`.
- **Toolchains** (user-level, no sudo):
  - rustup with stable Rust in the job HOME;
  - Homebrew `dylibbundler`;
  - Python 3.12 in `_work/_tool/Python/<version>/arm64` (`STUDIO_PYTHON`), a
    relocatable python-build-standalone from `uv python install 3.12`, with
    a pristine copy in `pristine/` that the job-completed hook restores.

  The jobs fetch the rest themselves:
  - micromamba, the release pinned as `MICROMAMBA_VERSION` in ci.yml and
    windows.yml (owner 2026-12-19; every setup-micromamba step installs it,
    checked by `.github/scripts/tests/micromamba_pin_test.sh` in job
    `OpenMS pins`), and the conda environment (`.github/env/openms.yml`);
  - .NET (Microsoft's SDK/runtime archive into `RUNNER_TEMP`, the version in
    ci.yml and windows.yml, the archive's SHA-512 in `.github/env/dotnet.sha512`:
    `.github/scripts/dotnet-fetch.sh`; job `OpenMS pins` checks that every
    archive the workflows install is pinned);
  - Node (setup-node);
  - Playwright's browsers (into the job HOME's cache).

  No job needs Xcode.app: Command Line Tools are enough.

### Runner inventory (review finding 17, checked 2026-12-19)

Which runners can take this repository's jobs. Re-check after any runner
change with `gh api repos/okohlbacher/FASTag/actions/runners` and, on the
Studio, `~/gh-runners/*/.runner` and the running `Runner.Listener` processes.

- **This repository's self-hosted runners: two, both on the Studio.**
  `mac-studio` (id 21, labels `self-hosted, macOS, ARM64, studio`) and
  `mac-studio-test` (id 22, `self-hosted, macOS, ARM64, studio-test`), both in
  the default pool. The repository is owned by a user, not an organisation:
  no organisation or enterprise runners and no runner groups. Every job sent
  there asks for `studio` or `studio-test`, a label only one of the two
  carries.
- **The Studio's other runners: 16**, one per other repository of the owner
  (`OpenMS4-*` and `mzPeakConverter` in `~/gh-runners/`), each registered to
  its own repository, so none can take a FASTag job. All 18 listeners run as
  `oliver` (residual risk 6 above). `~/gh-runners/FASTag-preflight.noindex`
  is the Studio preflight's scratch folder, not a runner.
- **Everything else is GitHub-hosted**: the Linux and Windows jobs, and the
  macOS jobs when `MACOS_RUNNER=github` (the `runs-on` of each job).

### Two runners: the test runner mac-studio-test

Set up like the first, in its own folder, as its own LaunchAgent, same user
`oliver` (2026-12-07):

- **Folder** `~/gh-runners/FASTag-test.noindex` (the same runner package,
  `actions-runner-osx-arm64-<version>.tar.gz` in `~/gh-runners/`), its own
  `home/`, `shims/` (the same brew shim and Homebrew links), Python 3.12 in
  `_work/_tool/Python/<version>/arm64` with its own `pristine/` copy, and the
  same two hooks in `hooks/`.
- **`.env`** as the first runner's with every path in this folder
  (`HOME`, `STUDIO_PYTHON`, the two hooks); **`.path`**
  `<test runner>/shims:<test runner>/home/.cargo/bin:/Users/oliver/gh-runners/bin:/usr/bin:/bin:/usr/sbin:/sbin`.
- **Service** `~/Library/LaunchAgents/actions.runner.okohlbacher-FASTag.mac-studio-test.plist`
  from the same template (Standard, Nice 10, low-priority I/O).
- **Registration** (the token from the laptop, never stored on the Studio).
  The runner keeps its default labels `self-hosted, macOS, ARM64` and gets
  `studio-test`, never `studio`:

  ```bash
  gh api -X POST repos/okohlbacher/FASTag/actions/runners/registration-token --jq .token
  # on the Studio, in ~/gh-runners/FASTag-test.noindex:
  ACTIONS_RUNNER_INPUT_TOKEN=<token> ./config.sh --unattended --url https://github.com/okohlbacher/FASTag \
    --name mac-studio-test --labels studio-test --work _work
  # config.sh rewrites .env and .path: write both back, then
  GITHUB_ACTIONS_RUNNER_SERVICE_TEMPLATE=$PWD/actions.runner.plist.template ./svc.sh install && ./svc.sh start
  ```
- **Down or missing:** test-macos and the release run's promoted-smoke-macos wait in
  the queue. `gh variable set MACOS_RUNNER --body github` moves every macOS
  job back to GitHub, as for the first runner; set it before dispatching a
  release when the Studio is down. A job already waiting keeps the Studio (job
  `version` decided its runner) until the Studio is back.
- **One user, two runners: nothing may reach into the other runner's
  folder.** Both runners are the macOS user `oliver`, so each can read the
  other's `home/` and `_work/`. The pinned macOS OpenMS install is built on
  `mac-studio`; before the OpenMS pin efc0382897, libOpenMS*.dylib carried
  that build's absolute LC_RPATHs, the first one
  `~/gh-runners/FASTag.noindex/home/micromamba/envs/fastag/lib`.
  dyld resolves libOpenMS's `@rpath/` libraries through libOpenMS's own
  rpaths first, so until 2026-12-08 a test job on `mac-studio-test` loaded
  libxml2, libcurl, ... from the BUILD runner's conda environment whenever a
  `mac-studio` job had one (its hooks remove the micromamba root at job start
  and end). A FASTag started while that runner's micromamba was linking
  libxml2-16 (copy, prefix patch, ad-hoc re-sign of
  `libxml2.16.dylib`) was killed: `SIGKILL (Code Signature Invalid)`,
  CODESIGNING "Invalid Page" at libxml2 `__TEXT` offset 0xE1772, the 16 KiB
  page holding the prefix-patched bytes. Evidence: ci.yml 47864155360 a1 (1
  test; the build job 146786217781 logged "Linking libxml2-16" at
  16:19:54.418Z, the killed FASTag started 16:19:54.420Z) and 47990606208 (5
  tests started 05:12:04.946-.964Z, build job 147227275375 "Linking
  libxml2-16" at 05:12:04.953Z). The fix is the install itself: since the
  OpenMS pin efc0382897 it is relocatable. `build-openms.sh` configures
  `CMAKE_INSTALL_RPATH=@loader_path/` and
  `CMAKE_INSTALL_RPATH_USE_LINK_PATH=OFF` on macOS, drops conda's
  `-Wl,-rpath,...` from LDFLAGS and fails if any Mach-O of the install keeps
  an absolute LC_RPATH, so libOpenMS finds its conda libraries through
  FASTag's own rpaths. Two checks stay in the test jobs: the step "OpenMS
  searches only this job's directories (macOS)"
  (`.github/scripts/macos-local-rpaths.sh`, ctest `macos_local_rpaths_test`)
  audits the restored install and fails on any absolute LC_RPATH outside the
  job's conda environment and workspace (it changes no file), and "FASTag
  loads only this job's libraries (macOS)" checks dyld's list of loaded images
  after the build. The build job is left as it is: its paths are its own and
  its bundle step rewrites them. From 2026-12-08 (#340) until 2026-12-09 the
  first step also rewrote such rpaths (another environment's lib became the
  job's own, any other foreign path was removed, re-signed ad hoc). It was
  kept until one release had shipped with the relocatable prebuild: 1.22.0
  did, and in its candidate run 48121006840 (job "macos-arm64" on
  `mac-studio-test`) it changed 0 of the 4 Mach-O files, so the rewrite was
  removed and the audit kept (2026-12-09).
- **The same for OpenMS's shared data (2026-12-18).** libOpenMS carries the
  build workspace's paths compiled in and looks for `share/OpenMS` at
  `<mac-studio's workspace>/openms-install/share/OpenMS`, then
  `.../openms-src/share/OpenMS`, then next to the executable, and only then at
  `OPENMS_DATA_PATH` (OpenMS's last resort since the pin's
  `File::getOpenMSDataPath`). So while a `mac-studio` job had OpenMS
  restored, ctest on `mac-studio-test` read THAT runner's `share/OpenMS`, and
  failed when that job's hook emptied its workspace mid-test (ci.yml
  49922126003, presets_cli_test: "'/MAPPING/ms-mapping.xml' could not be
  found ... via OPENMS_INSTALL_DATA_PATH (compiled-in install)"); setting
  `OPENMS_DATA_PATH` cannot change that. The test jobs' step "OpenMS reads
  only this job's share/OpenMS (macOS)" (`.github/scripts/macos-local-share.sh`,
  ctest `macos_local_share_test`) overwrites the build workspace in the
  restored Mach-O files with a path of the same length under `/nonexistent`
  and re-signs them ad hoc (after the identity and the cache save, like
  #340's rewrite), and "FASTag reads share/OpenMS only through
  OPENMS_DATA_PATH (macOS)" checks that the built FASTag cannot start without
  it. The rewrite can go once a prebuild compiles in paths that exist nowhere
  (at the next OpenMS pin); the check stays. The shipped CLI has the same
  compiled-in paths: on the Studio itself (also in `promoted-smoke-macos`) it
  can read `mac-studio`'s `share/OpenMS` while that exists.

### The clean-room check of the macOS images on mac-studio-test (owner 2026-12-07)

The release run's `promoted-smoke-macos` ("macOS images (clean room)") checks
the run's own signed, notarized disk images, the ones `macos-release` attaches
to the draft: it fetches the artifacts `FASTag-gui-macos-arm64-dmg` and
`FASTag-macos-arm64-cli-dmg` of the same run (`fetch-artifact.sh`), which
build-macos made. Until 2026-12-07 it
ran on GitHub-hosted `macos-15`, and on the 1.21.4 tag run (47885946617)
GitHub assigned no runner to it in attempts 1 and 2 (each cancelled after
15 minutes; attempt 3 got one at once; no GitHub incident). Now it runs on
`mac-studio-test` by the same decision and legs as test-macos
(`needs.version.outputs.macos_runner == 'studio'`: the label of
`macos_legs_test`), else on `macos-15` (`MACOS_RUNNER=github`,
`macos_runner=github`, a run that is not the owner's). A self-hosted job
waits for its runner instead of being cancelled; the job's 90 minutes count
from its start (resumed downloads may take up to 62 of them: fetch-artifact.sh's
budget of 4 x (900 + 30) s).

The hosted runner was a clean machine; the Studio has the Command Line
Tools, the account's signing identities, older FASTag installs and a second
runner beside it. So the job builds a clean room on either runner and
checks the images as a user gets them:

1. **Clean room** (step "The clean room", before anything is fetched):
   `RUNNER_TEMP/cleanroom` (symlink-free: the app does not find its bundled
   CLI through a symlinked path, as `/tmp` is one), with an empty `home/` and
   `tmp/` written to `HOME` and `TMPDIR` for every later step. It prints
   where each tool comes from (gh, jq, python3, xcrun, stapler, hdiutil,
   spctl, ditto, xattr, codesign, perl, uuidgen, dscl) and requires Python
   3.12: on the Studio `STUDIO_PYTHON` (its `python3` is the Command Line
   Tools' 3.9), on GitHub setup-python; `gh` is the Studio's
   `~/gh-runners/bin/gh`.
2. **As downloaded**: copies of both disk images get the quarantine
   attribute as Safari writes it (`0083;<time>;Safari;<uuid>`); on these
   copies `stapler validate`, `spctl --assess --type open --context
   context:primary-signature` and `spctl --assess --type install`. The app
   is copied out of its mounted image with `ditto` (the copy inherits the
   quarantine of the quarantined image, as a drag to Applications does;
   checked on the app and its CLI); on the copy `codesign --verify --deep
   --strict`, `spctl --assess --type execute`, `stapler validate`, the
   notices and the pinned taxonomy index. The CLI image's folder is copied
   out the same way: quarantine, `codesign --verify` of `FASTag.bin`, the
   index, `--help` reporting this version. (`--type execute` applies to the
   app only: for a disk image or a bare binary spctl answers "does not seem
   to be an app".) `--help` goes to a file before it is searched: `grep -q`
   on a pipe ends the pipe early, and under `pipefail` the CLI's SIGPIPE
   failed the check (found replaying the steps on the laptop).
3. **Started from the copy** with `env -i` (HOME and TMPDIR of the clean
   room, PATH only the system's, no `FASTAG_BIN`): the app's self-test must
   report `ok`, `source: bundled` and the CLI path inside the copy, so an
   older FASTag on the machine cannot stand in for it. A quarantined,
   notarized app started this way runs at once (on the Studio in 2 s). It
   is started by its executable, not through LaunchServices: a user's first
   double-click (Gatekeeper's "downloaded from the Internet" dialog, App
   Translocation when the app was not moved by Finder) is not exercised; that
   dialog needs a click, which a headless runner cannot give.
4. **Nothing of it left** (step "Remove the clean room, nothing left",
   `always()`, with `set +e`: every command runs): processes started from
   the clean room are killed (its path as a literal pattern), every image
   mounted under it detached, the app copy unregistered from LaunchServices,
   the clean room removed. Then the step fails if the clean room, a mount or
   attached image from it, a process from it, or a file of the app
   (`de.openms.fastag*`, `FASTag*`) under the account's or the runner's
   `Library` written since the clean room was made is still there, and also
   when one of these probes itself fails (never read as "nothing left"). The
   clean room is named before anything is made, so a failed first step is
   cleaned up too. The job never calls `security` and signs nothing
   (`codesign --verify` only); `studio_runner_test.sh` holds it to that,
   with read access; the token is passed (`GH_TOKEN`) only to the download
   step (checkout gets the default read-only token, `persist-credentials:
   false`). The hooks detach an image a hard-killed job left mounted.

**Bounded disk images** (`.github/scripts/dmg.sh`, tested by `dmg_test.sh`
against a stand-in hdiutil and, on macOS, a real 2 MB image). On 1.23.2's
tag run (49640078303, attempt 1) `hdiutil attach` of the CLI image never
returned on mac-studio-test: the job's then 30-minute timeout cancelled it,
the release stayed a draft, and the image was left attached without a mount
point, which step 4 (detaching by mount point) did not remove; a rerun of the
failed jobs passed. Now an attach gets two tries of 180 s, between them the
image's devices are detached by force; a detach that fails or exceeds 120 s
is followed by a forced one, each logged with the devices it found; `ditto`
and each `--help` get 600 s (a quarantined CLI's first launch is assessed by
Gatekeeper: ~20 s for the CLI image's on the Studio); `dmg.sh run` sends TERM,
then KILL up to 10 s later, gives up 5 s after that (a process stuck in the
kernel cannot hold the step), and names a timeout or a kill by a signal.
Step 4 also detaches by device every image whose file is under the clean
room, and its own hdiutil calls are bounded (60 s).

**What remains outside the clean room.** WebKit keeps an app's website data
under the account's home whatever `HOME` says (its networking process is
started by launchd, not by the job): `~/Library/WebKit/de.openms.fastag` and
`~/Library/Caches/de.openms.fastag/WebKit`. Found while testing this job on
the laptop; the build job's own self-test of the app writes the same store
on the Studio, under the same user. It is reported as a notice and left in
place, never removed: on the Studio a store that appears during the smoke
may be the sibling runner's (review finding), and restoring one under a
live WebKit process could corrupt its database. syspolicyd's record of the
Gatekeeper verdict for the app's code is the system's, out of reach without
root, and harmless.

Commands on the Studio (`cd ~/gh-runners/FASTag.noindex`, or
`FASTag-test.noindex` for the test runner):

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

## The Studio preflight (tools/studio-preflight.sh)

Fix a Studio problem over ssh in minutes instead of a CI round trip (owner,
2026-12-04: "use remote ssh access to the Studio to fix issues before you do
a full CI runner build"). From the laptop:

```bash
tools/studio-preflight.sh start [--ref REF] [--keep-going] [--skip-netprobe]   # prints the run's id
tools/studio-preflight.sh netprobe      # Apple through NSURLSession, seconds (exit 0 reachable, 1 not)
tools/studio-preflight.sh status [ID]   # exit 0 PASS, 1 FAIL, 3 running (for a job-watch)
tools/studio-preflight.sh wait [ID]
tools/studio-preflight.sh fetch ID DIR  # summary.tsv, logs/, driver.log
tools/studio-preflight.sh clean ID      # moves the run to the to-delete folder
```

It replays ci.yml's macOS jobs at REF (default HEAD, a committed tree) on
the Studio, outside the runner, in `~/gh-runners/FASTag-preflight.noindex/runs/<id>`
(and `cache/`: conda packages and the OpenMS installs it saved). Nothing is
copied by hand: `tools/studio-preflight/plan.py` reads build-macos and
test-macos from the workflow, and `driver.py` runs their `run:` scripts with
the same shells, `if:` conditions and environment (its own evaluator of
GitHub's expressions; `.github/scripts/tests/studio_preflight_test.sh` fails
a pull request whose macOS steps use an expression it lacks). What a job of
the runner would see: HOME a scratch `home/` with `Library/Preferences`,
the running listener's PATH, the runner's `.env`, a copy of its pristine
Python as `STUDIO_PYTHON`, its rustup and node read only, `/tmp` paths of
the steps redirected into the run's `tmp/`. Steps and their results
(PASS/FAIL/skip, seconds) go to `summary.tsv`, grouped:

1. **runner config**: listener running; `.path` and the listener's PATH as
   documented; zstd, zstdmt, unzstd, dylibbundler, the brew shim, cargo and
   rustc on the job PATH; `/usr/bin/jq`; hooks deployed equal to the tree's;
   `.env` HOME; STUDIO_PYTHON 3.12; the LaunchAgent's ProcessType; Apple's
   Developer ID G2 intermediate in the account's login keychain and its
   chain to Apple's root (read only); free disk; and the test runner
   `mac-studio-test`: its folder, listener, registered name, `.path` and
   listener PATH, the shims, its hooks equal to the tree's, its `.env`
   (HOME, hooks, its own STUDIO_PYTHON 3.12) and its LaunchAgent;
2. **conda env**: setup-micromamba's create from `.github/env/openms.yml`
   with the leg's compilers and ci.yml's pinned micromamba;
3. **OpenMS**: the cache key, a restore from the preflight's cache, the pin
   check, the pinned prebuilt (by its public download URL; `gh api` needs a
   token), else the source build with `build-openms.sh` and the
   `macos-find-framework-last.cmake` toolchain file (the curl framework
   problem), the install check and identity record; "Save OpenMS" runs
   actions/cache's own command lines (`tar --posix ... --use-compress-program
   zstdmt --long=30`, restore with `unzstd --long=30`) with the job PATH and
   compares the tree digests (the zstdmt problem). An install the preflight
   saved itself counts as pinned for the next preflight only, so a second
   run skips the hour of OpenMS while its key is not pinned yet;
4. **FASTag build** and **ctest**: configure, the OpenMP check, build, the
   vendor reads and mzPeak smoke, then test-macos's configure, build and
   `ctest` with the required-test checks;
5. **bundle** and **minos**: dylibbundler, the `--gatekeeper-layout` vendor
   bundle, the deployment-target and architecture asserts, the portability
   guard and the mzPeak validator;
6. **signing**: a throwaway self-signed code-signing identity (made at the
   start, never in a keychain of the account) through the workflow's own
   import step into a job keychain, the codesign of the bundle (without
   `--options runtime`: a self-signed identity has no Team ID, and the
   hardened runtime's library validation then refuses every dylib) and the
   signed CLI's .raw read, the keychain clean-up step; then the account's
   search list and default keychain must equal what they were before, and
   no job keychain may be left;
7. **desktop app**: npm ci, the notices, `npm run tauri build` signed with
   the throwaway identity and `APPLE_CERTIFICATE` empty (the Tauri
   "failed to import keychain certificate" problem), the ULMO dmg, its
   licence, mounting it and the app's self-test.

Not covered, because they need Apple or the real secrets: notarization,
stapling (`xcrun notarytool`/`stapler` print "skipped"), the Developer ID
signature itself and Gatekeeper's assessment of it, the taxonomy embed of a
release or full-payload build, and the upload of anything. The preflight never
touches the runner's folder (it reads it), its keychains, Hermes or the
other runners, and refuses to start while either FASTag runner has a job (the
runners API, else the hook logs); a job that starts meanwhile is noted in
`driver.log`. It runs at nice 10 like the runner, at the standard process
type.

**Policy.** A pull request that changes the macOS build steps of ci.yml or
gui-matrix.yml, the OpenMS pin or recipe (`OPENMS_REF`, `.github/env/`,
`.github/scripts/build-openms*.sh`, `macos-find-framework-last.cmake`) or
the Studio runner's set-up (`tools/studio-runner/`, the runner's folder,
its LaunchAgent) runs the Studio preflight on its head first and pastes its
summary (`tools/studio-preflight.sh status ID`) into the pull request. Before
a release it is run on main's head: the release preflight warns when that
commit has none. A runner change on the Studio itself (the hooks, `.env`,
`.path`, shims, the LaunchAgent) is made only while the runner is idle, and
followed by a preflight.

## Release preflight (tools/release-preflight.sh)

What failed releases late is checked on the laptop in about a minute, before the release run is dispatched:

```bash
tools/release-preflight.sh 1.29.0        # origin/main
```

- the milestone has a goal, at least one finished item and no open one (`tools/release-goal.sh`);
- the commit is the tip of `origin/main` (the release run builds main);
- the version in every release file (the files of cmake/version-guard.cmake,
  and params.generated.json's `-version`), CHANGELOG.md's first section
  `## VERSION (date)` (no `Unreleased` above it) and the citation metadata
  (`tools/check_citation_metadata.py`);
- every OpenMS cache key pinned (`openms-pins.py` without `--base`, the
  strict mode) and its prebuilt install downloadable from
  `deps-openms-<8 hex>`;
- the GUI oracle (`node --test gui/e2e-real/oracle.test.mjs`);
- the last Studio preflight of this commit passed (a warning when there is
  none);
- the Studio reaches Apple through NSURLSession now
  (`tools/studio-preflight.sh netprobe`; a warning when ssh fails);
- main is green: the newest completed push run on main of ci.yml, windows.yml
  and ui.yml (a cancelled one is passed over) and the newest scheduled
  test-matrix.yml run (the nightly) succeeded. A red run, or a GitHub API
  error, fails naming the run; a newer push run still going is a warning (the
  check reads the completed one before it: wait for it when it tests code). A
  green documentation-only push after a red one passes too (its build was
  skipped): read the list. `--allow-red-main "REASON"` (before VERSION)
  turns these into warnings and prints the reason; use it only for a known,
  unrelated red (say which run and why in the release log).
- **semver** (`tools/semver-check.sh`, owner 2026-12-07): a patch release
  x.y.Z carries fixes, docs and CI only, with identical output; a minor
  release x.Y.0 is due for any changed default, any new or removed option, or
  any changed output. When VERSION is a patch bump over the newest release
  tag in REF's history, the check reads `git diff v<last>..REF` and prints a
  loud `SEMVER` **warning** (never a failure) naming what changed and the
  minor version to use instead, when the diff touches `data/cli/` (removed
  options, presets), `gui/src/params.generated.json` beyond its `-version`
  default, an identity baseline or reference (`.github/env/score-baseline`,
  `tools/gate-1.12/`, a `BC_TABLE` row of `tools/baseline_compat.sh`), or
  when CHANGELOG.md's `## VERSION` section has entries under
  `### Changed default(s)`, `### Removed`, `### Added`, `### New ...` or a
  heading about options or changed output. Renames count as a removal from
  the watched path. Moving the score pin or the gate refs to the last release
  itself is only a note, when that is all the change says: the pin has one
  `version=`, the last release, its linux-x64 asset and no `suspended=`;
  every changed refs file is a `BINARY*.txt` made by that release or a
  digest whose `BINARY` file changed with it. A newer release tag that the
  release head lacks, no tag at all, or a step that could not run is a
  warning too. `release-preflight.sh --only-semver VERSION REF` runs this
  check alone.
  `--allow-patch-with-changes "REASON"` (before VERSION) replaces the warning
  with one line naming the reason and the changes; use it only when the
  output really stays the same, and say why in the release log. 1.21.3 (a
  changed default in a patch) is the case it would have caught. Stub tests:
  `.github/scripts/tests/semver_check_test.sh` (ci.yml "Release scripts").

# CI: API errors, timeouts and retries

- **A GitHub API error is "not known", never "absent".** `release-draft.sh` (the list and is-draft are read 3
  times; every page must be a release array, so an empty 200 body can never make a second draft; is-draft must
  read `true` or `false`), `release-upload.sh` (the asset list), `fetch-artifact.sh` (every page must be an
  artifact list: never "0 artifacts" on a 502; it keeps the listing's digest and refuses a zip whose sha256
  differs, or an artifact without one, before unpacking), `openms-prebuilt.sh` (404 = no prebuilt; any other
  error fails the job instead of an hour's source build; the deps release is created only on a 404),
  `tools/fetch_test_cli.sh` (run lists and artifact pages validated; an API error never selects an older run or
  the release; five failed lists in a row are unknown; downloads bounded by `FETCH_CLI_DL_TIMEOUT`, 300 s, three
  tries). Kept as it is, because it fails toward the safe side: `docs-only.sh` (full CI). A failed publish PATCH
  is read back: published with the tag counts (the answer was lost), anything else fails.
- **Timeouts.** Both version jobs have `timeout-minutes: 30`; gui-matrix's 120-minute jobs that wait for a pull
  request's build use `CLI_RUN_WAIT: 75`.
- **apt steps.** Each step that only installs Ubuntu packages has `timeout-minutes: 15`, and ci.yml's `gui` job
  has 45. Such a step takes 25-125 s. A step that hits the limit is a mirror flake: rerun the failed job once.
- **codesign retries.** Every `codesign ... --timestamp` in ci.yml goes through
  `.github/scripts/codesign-retry.sh`: 3 tries, 20 and 40 s apart (Apple's timestamp server). It prints no
  arguments. `notarize.sh` submits up to 3 times and waits by submission ID.
- **Tests.** `release_scripts_test.sh` (cases "U": every API-error answer above) and `notarize_test.sh`
  ("codesign-retry").

# CI: the OpenMS pin

## One cold build per new pin

Build a new OpenMS commit once on main before opening the repin PR:

```bash
gh workflow run ci.yml --ref main -f openms_only=true -f openms_ref=<full-40-hex-commit>
gh workflow run windows.yml --ref main -f openms_only=true -f openms_ref=<full-40-hex-commit>
```

These runs use the trusted build recipe from main. They skip FASTag and release jobs, build and verify
OpenMS on every platform, and publish the installs to `deps-openms-<commit,8>` with per-key digest files
in their workflow artifacts. `PREBUILT_ALLOW_UNPINNED=1` is set only by these jobs and their uploaders.
The public bytes are not an authorization: ordinary staging and uploading still refuse unpinned installs,
and CI uses an archive only after its digest is pinned in `.github/env/openms-prebuilt.sha256`. First-pin
acceptance calls `openms-prebuilt.sh fetch` for each new key, so a missing asset or a digest mismatch fails
before the pin job can pass. Existing complete assets are never replaced. A source build remains the
fallback for a missing or changed dependency archive.

Copy the four digest lines into that pin file in the repin PR. PR CI then downloads the verified installs;
main reuses the same archives after merge, rather than building OpenMS a second and third time. Both
recipes set `SOURCE_DATE_EPOCH` (default 0) for GCC and Clang and patch the expression in `VersionInfo.cpp` for
MSVC, because OpenMS otherwise embeds `__DATE__` and `__TIME__` and every cold build gets a different tree digest. Linux
The dependency producer runs only for `openms_only` on main. Ordinary PR, main and release jobs keep
their existing build and test dependencies; there is no extra producer job or cross-platform wait. First-pin
publication remains restricted to that dispatch.

Repin for a FASTag correctness fix, a required feature, security or build compatibility, or a measured
FASTag performance benefit. Batch small upstream performance changes when none of these needs is urgent.

The following history records the pin itself.

FASTag builds against one OpenMS commit, `OPENMS_REF` in `ci.yml` and `windows.yml` (the two move in lockstep).
It is `191469db779830d6ec31cf2193b81c5e85c60687` on OpenMS develop, which includes the mzPeak reader changes
from OpenMS/OpenMS#11233 and the bounded forward-reader cache from OpenMS/OpenMS#11311. FASTag 1.23.1 through 1.26.1 used `cabcbfec42` from that pull request. Before it,
`efc0382897d4f8c3af48f6cf02cc29228392c656` (FASTag 1.22.0 to 1.23.0): OpenMS develop at the merge of the mzPeak CV terms
(OpenMS/OpenMS#11069, squash-merged 2026-12-08: `MzPeakFile::store()` writes the data file content, MS:1000524,
and OpenMS's software term, so mzPeakValidator's `filecontent_must` and `software_must` warnings are gone). FASTag 1.19.0 to 1.21.6 were built on
`685e02901ade751836c3ea899c12a2268be579fe`, the merge of the mzQC reader (OpenMS/OpenMS#11039, squash-merged
2026-12-03). FASTag 1.18.0 and 1.18.1 were built on
`8024a93964`, that pull request's head before its last commit (an MSVC C4100 build fix) plus develop `db4a504491`
(built on the pull request's head rather than waiting for the upstream merge).

- **Fetching it.** The commit is fetched from OpenMS/OpenMS itself, by SHA (`git fetch --depth 1 origin
  $OPENMS_REF`). If that fetch is refused, the checkout step fetches develop shallow and deepens it until the commit
  is there. `OPENMS_PR` is "" for a develop commit; for a pin on an open pull request (as 8024a93964 was and
  cabcbfec42 is) it holds the pull request's number and the fallback fetches `refs/pull/$OPENMS_PR/head` instead.
  That ref still holds the pin after the head moves, unless a force-push drops it; then the checkout by SHA fails
  loudly instead of building other code. A local or cluster build does the same (BUILDING.md, "OpenMS at the
  pinned commit").
- **Cache and prebuilt installs.** The OpenMS cache key holds `OPENMS_REF`. The recipes pin build-time date
  macros for reproducible installs. The main-only dependency dispatch builds once and supplies the archive;
  PR CI and main then reuse it. If no archive is available or its digest differs, the job builds from source,
  as before. The pin file remains the trust anchor.
- **The pin check.** On every pull request, ci.yml's job `OpenMS pins` (`.github/scripts/openms-pins.py`) computes
  each OpenMS cache key the way the workflows do (each step "OpenMS cache key", ci.yml's build legs, `hashFiles`
  over CRLF line endings for Windows unless `.gitattributes` keeps the file LF) and looks for its line in
  `.github/env/openms-prebuilt.sha256`. A key that is new in the pull request (it moves `OPENMS_REF`,
  `.github/env/openms.yml` or a recipe) and has no line gets a warning: it cannot be pinned before main has built
  it. It fails when:
  - a key the base already had is still unpinned, so a forgotten follow-up shows on the next pull request instead
    of in a release run;
  - the pull request adds or changes a pin for a key that is new in it, unless the dependency prerelease already
    has that archive and `openms-prebuilt.sh fetch` verifies its tree digest;
  - a key has two lines (openms-prebuilt.sh takes the first);
  - `OPENMS_REF` differs between ci.yml and windows.yml. Tests: `.github/scripts/tests/openms_pins_test.sh`.

  A release checks strictly, before anything is built: job `version` of ci.yml runs
  `openms-pins.py` without `--base` in the release run and its rehearsal, and any unpinned key
  stops the run there (1.18.0 failed at its candidate instead). On a main push, where the new pins are made,
  job `OpenMS pins` runs the same check with `--warn`: warnings only. The pins belong in the pull request that moves the
  key ("One cold build per new pin"): one pull request per pin move.
  A main push fails when its own OpenMS cache save did not land (step "OpenMS cache saved": the key must be in
  main's cache within 20 minutes, then the runner's cache action must find it, lookup only): actions/cache only
  warns on a failed save, and a green main run without the cache entry leaves the pin step above nothing to
  read.
  The next main push then uploads the pinned installs to the deps release (`deps-openms-<8 hex>`), and every later
  job restores or fetches them instead of compiling OpenMS (about an hour; 90 minutes on Windows).
- **Moving the pin.** Change `OPENMS_REF` in both workflows, BUILDING.md, README and BOM.md. The comment of
  `.github/env/openms.yml` names the OpenMS builds its library set was used for; it changes only with the file's
  dependencies, because the file's hash is part of the cache key. Rebuild the cluster install
  (`/ceph/ibmi/abi/oliver/opt/openms-develop-<sha>-vendor`, recipe `.github/scripts/build-openms.sh` with the env
  `fastag-omsdev`) and run the identity gate (`tools/gate_job.sh`, and `tools/baseline_identity_gate.sh` against the
  same FASTag source on the old pin). The move from 8024a93964 to 685e029019 (#11039 merged; the cluster was
  unreachable) ran the gate on a Mac: FASTag main on OpenMS 8024a93964 against the same source on 685e029019, both
  OpenMS built alike, the full ctest with `FASTAG_BASELINE_REQUIRED=1`. Outputs were identical except the OpenMS
  version in an mzPeak archive's `mzpeak_index.json`, which every pin move changes. Its pins are in the follow-up
  pull request after main's first push on 685e029019. The move from 685e029019 to efc0382897 (19 develop
  commits; output/openms-pin-efc0/ in the project folder) ran the identity proof on node spock: FASTag main on
  both pins, plus the 1.21.3 and 1.21.6 release bundles as baselines; it changes `-out_spectra` mzPeak archives
  (`mzpeak_index.json`: file content and software terms, OpenMS version) by design, and non-ASCII text in INI and
  mzML files (OpenMS/OpenMS#11046; CHANGELOG 1.22.0). The same move made the
  macOS install relocatable (see "Two runners"), which changes the macOS recipe and so every non-Windows key.

# CI: The bundle checks

Step "Verify the bundle is portable (regression guard)" runs the bundle that ships the way a download runs it:
in ci.yml on every build leg (linux-x64, linux-arm64, macos-arm64; `dist/FASTag/FASTag` without the conda
environment, the first two runs from `/tmp`, the rest under `env -i` with `PATH=/usr/bin:/bin`), in windows.yml in
job `windows-x64 build` (`dist/FASTag/FASTag.bat`, the build's DLL directories removed from PATH). ci.yml's step
runs in every run that builds, pull requests included; it does not run where job `version` skips the build jobs
(`code=false`: documentation only). `windows-x64 build` does not run on a pull
request ("Windows ctest and the Linux replay on pull requests"): a change to its step is proven by a dispatch of
windows.yml on the branch, else by main's push run.

The step fails unless the bundle:

- reaches OpenMS's "File not found" on `-in nonexistent.mzML` (every library and OpenMS's shared data resolve from
  the bundle);
- reads OpenMS's `small.mzpeak` (34 MS2 spectra; step "Fetch the mzPeak test archive") at `-threads 2`;
- writes an mzPeak archive from the shipped example (`-out_spectra`) and reads it back, with tags byte-identical to
  the mzML's (mzPeakValidator checks the archive in step "Validate every mzPeak archive this job wrote");
- reads `small.mzpeak` by index at `-threads 16`: run with `FASTAG_TIMING=1`, its log must hold
  `FASTAG_MZPEAK_PATH random`. Above 8 threads without `-subsample`, FASTag reads mzPeak by index through OpenMS's
  `OnDiscMzPeakExperiment`; a build whose OpenMS lacks it streams instead, with the same tags and no message, so
  only this line tells the two apart. The test job fails such a build (it requires `mzpeak_random_test` to pass,
  and that test skips there); this check fails the bundle that ships, for example after a move of the OpenMS pin.
  It fails on the 1.22.0 release bundle (OpenMS `efc0382897`, without `OnDiscMzPeakExperiment`: no such line) and on
  a bundle run with `FASTAG_MZPEAK_PATH=stream` (`FASTAG_MZPEAK_PATH stream`). It takes about a second;
- finds its shipped data: `-digest_out` reports the shipped background, `-alkylation_out` the tag-only call and
  the shipped human and E. coli proteomes;
- on Windows, redirects the CRT heap to mimalloc (`FASTAG_ALLOC ... redirected=1` and mimalloc's own report);
- reads a Thermo .raw (through its own .NET runtime) and a Bruker .d; in ci.yml `--version` also carries the
  RawFileReader notice, and `lib/` holds the OpenMS, Arrow and Parquet libraries.

# CI: Pull requests and required checks

- **Required checks on main** (branch protection; admins may override, `enforce_admins` off;
  not strict, no review rule): one always-reporting gate job per workflow, on pull requests only:
  `merge gate (linux-x64)` (ci.yml: job `release version` succeeded, and the linux-x64 build and its test passed, or
  `code=false` skipped them: documentation only), `merge gate (windows-x64)` (windows.yml:
  `release version` succeeded, and the ctest job passed, or was skipped because it decided `code=false`) and
  `merge gate (gui)` (gui-matrix.yml: `plan` succeeded, and gui-linux and gui-replay-linux passed when it chose
  them and were skipped when it did not; gui-windows-backend passed when `plan` said `code=true` and was skipped
  when it said `code=false`, any other value fails; the macOS and Windows app jobs of a labelled run are not
  required). **gui-windows-backend** (owner decision 2026-12-08) is ci.yml's job gui-windows (the Windows backend
  tests: `cargo test --lib`, the named reveal:: and browser:: tests, the job object lifetime), step for step, run
  by gui-matrix.yml on every pull request with code, labelled or not: a job cannot need a job of another
  workflow, and a lookup of ci.yml's run by head commit cannot tell two pull requests of one commit apart. ci.yml
  runs its copy on pushes and dispatches only. `plan`'s `code` is false exactly where ci.yml's job version
  says `code=false` (documentation only).
  `.github/scripts/tests/gui_gate_test.sh` keeps the two jobs' steps equal and runs the gate's verdict with every
  result. Each gate
  compares a skip with its planner's decision, so a chosen job that never ran fails it. Why gates and not the jobs
  themselves: a job
  skipped because its planner failed counts as passed; a skipped matrix job reports as `${{ matrix.name }} build`
  and leaves the real name pending; and a workflow with a workflow-level `paths:` filter does not report at all.
  So no required check may come from either. Renaming a gate means updating the protection (`gh api
  repos/okohlbacher/FASTag/branches/main/protection`). A labelled (`gui-full-test`) run (mode full) runs no Linux
  replay (gui-replay on macOS replaces it); a labelled documentation-only pull request runs nothing (plan reads
  `docs-only.sh` too).
- **The version bump rides in an ordinary pull request.** `tools/bump-version.sh X.Y.Z` writes the nine version
  files and heads CHANGELOG.md; it goes into the last pull request of the release's milestone
  ([RELEASING.md](RELEASING.md)), which runs every check like any pull request. There is no skip for a
  `release/*` head any more (the release-commit.sh rule and its re-check in the merge gates are gone since
  2026-12-23). What remains of the pull request model: a `pull_request` workflow runs the pull request's own copy
  of its YAML, gates included, so a pull request that edits the workflows can make any required check pass (a
  ruleset's required workflow from a protected ref would close it; owner's decision). Review workflow changes as
  code. Step rc of job version (the token with contents: write, in windows.yml also the signing secrets) never
  runs on a pull request, and every planner runs `docs-only.sh` (gui-matrix also `gui-paths.sh`) from the base's
  copies (step "The base's path checks"), so a pull request cannot call its own change documentation.
- **Local waits get a deadline and wake when GitHub is unreachable.** A wait script for a job-watch (the release
  logs' `wait-*.sh`) exits 0 when the runs completed (any conclusion, or at once when one fails), and also when (a) a
  deadline passed (`DEADLINE=$(date -v+90M +%s)` when the watch starts, about twice the happy path; `[ "$(date +%s)"
  -ge "$DEADLINE" ] && { echo "deadline passed"; exit 0; }`) or (b) GitHub did not answer three polls in a row
  (count the failed `gh` calls in a file beside the script; reset it on an answer). The waking session then looks
  at the runs itself (`gh run view <id>`), never assumes green; with eduVPN set the SOCKS proxy (HANDOFF) inside
  the check.
- **Flake proofs.** A fix of a flaky test is shown with `ctest --repeat until-fail:N`, not with one green run.
  Locally: `ctest --test-dir build -R '^stop_request' --repeat until-fail:200 --output-on-failure`. On Windows:
  `gh workflow run windows.yml --ref <branch> -f ctest_repeat='^stop_request_cli_test$' -f ctest_repeat_count=200`
  builds as the ctest job does and runs only those tests (step "Repeat one test (flake proof, ctest_repeat)";
  the build job does not run, and no other dispatch input may be set). A selected test that skips (exit 77) fails the proof.
  Playwright (WebKit flakes run only in CI): `gh workflow run ui.yml --ref <branch> -f
  e2e_repeat='mass-shift-zoom.spec.ts:54 help-navigation.spec.ts:141' -f e2e_repeat_count=100` runs only those
  tests, each 100 times (`--repeat-each`, no retries), in both browsers' jobs; the review screenshots are skipped.
  A `file:line` filter is the line the test starts on at the dispatched ref (check with `npx playwright test -c
  e2e-web <filter> --list` in `gui/`). Playwright passes a run in which one of several filters selects nothing, so
  the job lists each filter first and fails on one that selects no test (PR 408's first proofs named `:53` after
  the test had moved to line 54 and ran 120 tests, not 180); the log's "Running N tests" must be the number of
  tests times the repeats. Each such dispatch has a concurrency group of its own, so several run side by side and
  none cancels the branch's own run. At most 100 repeats: the 10-minute globalTimeout still applies.
- **A test killed by macOS ("Killed: 9").** When ctest fails on macOS, the Test step itself
  (`.github/scripts/macos_kill_reasons.py`) prints a warning per `<pid> Killed: 9` of ctest.log
  with the crash report macOS wrote of that pid (read from the job account's own
  `~/Library/Logs/DiagnosticReports`, not `$HOME`): signal, termination namespace and indicator, and the file
  name of the faulting image, or that there is none (out of memory, a timeout or a kill by hand leave none).
  **Once re-run of code-signing kills** (owner decision 2026-12-08): when every failed test was killed for an
  invalid code signature and nothing else failed, exactly those tests run once more (`ctest -R '^(a|b)$'`, into
  ctest-rerun.log; ctest adds the fixture set-ups they need, which must pass too), with a warning naming them; passed there, the step passes with a second warning; a failed
  re-run fails the step (its kills reported too); never a second re-run. Eligible only when (`--rerun-list`, fails
  closed): the log is complete (ctest's summary line and its list of failed tests, equal to the failed result
  lines); every failed test's result is a plain `***Failed` (never Timeout, Exception, Not Run); its output has at
  least one `Killed: 9` and no failed check (`FAIL`, a Python traceback or assertion) before the first one; every
  such pid has a crash report with `SIGKILL` and "Code Signature Invalid" or namespace CODESIGNING; every name is a
  plain test name. Limits: failed checks printed after a kill are taken as its consequences (counted in the
  log line "re-run once: ... (N failed check(s) printed after the kills)"); only a check that is independent of
  the kill AND flaky could therefore pass unseen, the re-run must pass in full. A compiled test killed directly
  (ctest's `***Exception`, no `Killed: 9` line) is not re-run. After a re-run, a required test (the Passed-line list) counts as passed only by its own line:
  in ctest-rerun.log if it was re-run, else in ctest.log (a skip, or a fixture the re-run pulled in, still fails).
  Tests:
  `test/macos_kill_reasons_test.py` (the rule) and `.github/scripts/tests/ctest_rerun_test.sh` (the step itself,
  from ci.yml, with a stub ctest). First case (mac-studio-test, 2026-12-07, ci.yml 47864155360 attempt 1):
  nontryptic_cli_test's FASTag, `SIGKILL (Code Signature Invalid)`, `CODESIGNING "Invalid Page"` in `__TEXT`
  of the job's conda `libxml2.16.dylib` at start-up, while dozens of FASTag starts before and after in the
  same job loaded it fine. Cause found 2026-12-08 after five such kills in one job (47990606208): the
  killed processes had loaded libxml2 from the OTHER Studio runner's environment while that runner was
  re-linking it (see "Two runners"); fixed by the relocatable OpenMS install (the test jobs audit its
  rpaths), so a kill like this is now a new case to investigate, not a known flake. A kill during a script's first `--help` makes the test
  SKIP (77): no warning and no re-run then.
- **The nightly (test-matrix.yml) runs a release CLI on its own tag's spec.** Its Windows leg (always a release:
  ci.yml keeps no runnable Windows bundle) ran main's cases against the latest release and failed every night on
  options and manifests main has and the release has not (1.16.10-1.21.0); with every other leg it also XPASSed
  `cli.x.unbounded` (D-03, fixed long since; the marker is gone). A release now runs the `test/spec` of its tag; an
  XPASS of a defect main no longer marks counts as passed (its JSON says `pass`, `reconciled_from: xpass`). The
  preflight's main-green check reads this nightly.

# CI: Score baseline (score_identity_test)

ctest's `score_identity_test` compares every output of the build with a reference FASTag at full precision, at 1
and 8 threads, over the scoring paths (`test/score_identity_test.sh`). Without a reference it skips, and until #156
it skipped in every CI run. Now the linux-x64 test job gives it one:

- **The pin.** `.github/env/score-baseline` names the release (`version`, `asset`: its linux-x64 portable tarball),
  the tarball's `sha256` (the release asset's) and `openms_identity`: the OpenMS identity of the job
  that built it (`.github/scripts/openms-identity.sh`; artifact `openms-identity-linux-x64-build` of the run that
  built the release). Now: 1.28.0, candidate run 50894704656 (OpenMS develop 3f5f455274), which streams mzPeak export.
  The pin moves only for a deliberate output change or a moved OpenMS identity, in the next ordinary pull request
  that needs it after the release that carries the change; it is never a reason to release
  ([RELEASING.md](RELEASING.md)). Earlier pins: `git log -- .github/env/score-baseline`.
- **The step.** "Score baseline (pinned release)", linux-x64 only (`.github/scripts/score-baseline.sh`), downloads
  the tarball, refuses a wrong digest or a `--version` that is not the pinned release, unpacks it and sets
  `FASTAG_SCORE_BASELINE_BIN`. The Test step then requires `score_identity_test` to pass, like the mzPeak and vendor
  reader tests: a skip there fails the job. linux-arm64 and macOS run the test as before (it skips).
- **OpenMS differences.** The step compares the job's own OpenMS identity (the install's tree digest, the compiler,
  the conda environment and the .NET runtime) with the pin's:
  - equal (for example, main and 1.26.0 shared `8b308fc7...`; on 2026-12-19 conda-forge's packages moved under the same
    OpenMS tree, gcc 14.4.0 build 7 to 8 among them, and main ran at scope `scoring` against 1.25.0's `b8a3525b...`
    until the pin moved to 1.26.0; from the OpenMS move to cabcbfec42 in 1.23.1 until #400 suspended the pin, it ran
    at scope `scoring` against 1.22.0): `FASTAG_SCORE_SCOPE=all`, every output is compared,
    including the mzPeak case and the delegated default cases of `baseline_identity_test` (mzIdentML, idXML, mzTab,
    the spectra export, the interface, species);
  - different (a moved `OPENMS_REF`, a changed `.github/env/openms.yml`, recipe or compiler):
    `FASTAG_SCORE_SCOPE=scoring` (the scope guard below decides whether the job goes on), and only FASTag's own
    scoring outputs are compared: the tag, census and alkylation tables of the test's cases. Left out: the files
    OpenMS writes (mzPeak, mzML, mzIdentML, idXML, mzTab), the interface, the `-qc_out` reports (their instrument
    and acquisition fields are metadata OpenMS reads) and the optional real inputs (`FASTAG_SCORE_HYBRID_IN`,
    `FASTAG_SCORE_ORBITRAP_IN`). A FASTag scoring change still fails; an OpenMS writer change does not.
  - **What remains:** both binaries still read the fixtures' peaks and analyzer through their own OpenMS (mzML,
    MGF). A pin move that changes how OpenMS reads a peak list or an analyzer term can still fail it. That is a real
    output change of the build, not a false alarm, but it is not FASTag's. The pull request that moves the pin then
    suspends the score pin with that reason (below) until a release on the new pin exists, and says so.
- **The scope guard.** On 2026-12-19 a conda-forge rebuild (gcc 14.4.0 build 7 to 8) moved main's identity, and
  main ran at scope `scoring` for most of a day behind a notice nobody saw. Now a drop to scope `scoring` is a
  warning on a pull request (its author sees it there) and fails the step on any other run (`GITHUB_EVENT_NAME`
  push, `workflow_dispatch` or unset: main, a dispatch such as the release run). The step fails before the
  Test step, so linux-x64 then runs none of its ctest suite (pull requests still run all of it, at scope
  `scoring`) until the drop is fixed or acknowledged. The error names the remedies: restore the identity (pin the
  moved conda package back in ci.yml's `compilers` entry or `.github/env/openms.yml`), or acknowledge a deliberate
  drop (an OpenMS re-pin) with `scope_drop=<reason, the pull request>` in the pin, which turns the failure into a
  warning naming the reason. Moving to the new identity takes `scope_drop` first, since no release run
  passes without it: add `scope_drop`, cut the release, then one pull request moves the pin to that release and
  removes `scope_drop`. A `scope_drop` the job does not need (scope `all`) warns on a pull request and fails
  elsewhere, since it would let the next drop through; one without a reason is a malformed pin. For a
  release the guard acts on main and in the release run, whose linux-x64 test job `release-complete` needs.
  `tools/semver-check.sh` warns before a patch release whenever the pin has `scope_drop` (changed since the last
  release or not): the files OpenMS writes were not compared with the baseline.
- **Moving the pin** changes `version`, `asset`, `sha256` and `openms_identity` together and removes `scope_drop`;
  `openms_identity` comes from the artifact `openms-identity-linux-x64-build` of that release's run (kept
  30 days: record it at release time). A stale identity would select scope `all` against a baseline of another
  OpenMS.
- **The interface is reported, not failed on.** The delegated case `interface` (`--help`, `--helphelp`, the CTD,
  the INI) is option metadata, which the GUI oracle (`gui/src/params.generated.json`) and the
  `gui-cli-consistency` job already pin to the built CLI. A pull request that changes an existing option's text on
  purpose (a new choice such as `-label_format 4`, #218) would otherwise fail every run until the pin moves. With
  `FASTAG_IDENTITY_INTERFACE=report` (set by `score_identity_test`) such rows are printed and turned into INFO
  (`tools/baseline_interface_report.sh`); any other failing row still fails, and the node gate
  (`baseline_identity_test` on its own) still compares the interface.
- **A deliberate output change** fails the test, as it should. The pull request that makes it either moves the pin
  to a release that already carries the change, or, when none does yet, adds `suspended=<reason, the pull request>`
  to the pin: the step then warns with the reason and the test is not required. Remove `suspended` and move
  `version`, `asset`, `sha256` and `openms_identity` to the next release once it is out (as the node gate's
  pinned release, `tools/gate_job.sh`).
- **Cost.** One 361 MB download per linux-x64 test job and about four minutes of the parallel ctest (measured on
  a cluster node: 192 comparisons plus the 126 of the delegated default cases, all SAME against 1.19.0).
- **Tests.** `.github/scripts/tests/score_baseline_test.sh` (job `gui`, with the other script suites): the scope
  from the identity, the scope guard per event (with and without `scope_drop`, a stale and an empty one), the digest
  and version checks, a suspended pin, malformed pins, a failed download, and the test's scope argument.

# CI: GUI checks on pull requests

gui-matrix.yml's full matrix (real-output replay on macOS, the real app on Linux and Windows, the coverage report)
runs in the release run (ci.yml calls it as job `gui-matrix`, "The release run and post-release"), on a pull request labelled
`gui-full-test`, and on dispatch. In 1.18.0 two failures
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
  no CLI and no replay (#210's failure). One macOS job of about 15 minutes, on the studio for the owner's own pull
  requests, on GitHub-hosted macos-15 for a fork's.

- **gui-replay (Linux, pull request)**: the real-output replay, as gui-replay runs it on macOS, in Chromium on a
  GitHub-hosted Linux runner: `test/spec/specrun.py --tier fast --replay-out` with the pull request's own linux-x64
  CLI (`CLI_WAIT=artifact`), the shipped Rust `build_args`, `npx playwright test -c e2e-real --project chromium
  --workers 2`. About 4 minutes once the build job has uploaded the CLI (#273: 33 spec cases, 25 replay tests), no studio time. 1.21.0's macOS candidate replay was the first to see History open
  a run's `auto` report paths as files named `auto`; this job sees that on the pull request.

No Windows GUI job, no macOS replay (WebKit), no coverage report: the release run's full matrix keeps them.
A pull request that touches, of these checks' paths, only the option table (`data/cli/`) or the spec runner
(`test/spec/`) runs **mode replay**: gui-replay (Linux) alone, no studio job. As with a labelled pull
request, adding or removing any label starts a new gui-matrix run that cancels the one in flight (one concurrency
group per pull request), so label a GUI pull request before its checks start, or expect them to restart. A label `gui-full-test` on the pull
request runs the full matrix instead.

macOS capacity: gui-webkit is the pull request's only macOS job in gui-matrix. When it has found no runner after
30 minutes it is not a merge blocker: merge on ci.yml's build and gui-linux, and look at gui-webkit's result when it
runs (it is never cancelled by the merge). A test failure in it is a real failure, though, as in #210. It runs on the
studio like the other macOS jobs (doc/CI.md, first section); a fork's pull request runs it on macos-15.

# CI: The manual's screenshots

The pictures of doc/MANUAL.md (doc/images/manual-*.png) are taken in CI, never on a laptop (owner decision
2026-12-07; Playwright once took down a Mac's WindowServer). Dispatch gui-matrix.yml with `screenshots=true`
(`gh workflow run gui-matrix.yml --ref <branch> -f screenshots=true`; `platforms` linux or macos runs one of the
two jobs). Job plan then sets mode `screens`: no matrix job, no coverage, no gate.

- `screens-linux` (manual screenshots (Linux, Chromium), GitHub-hosted) and `screens-macos` (manual screenshots
  (macOS, WebKit), on the studio by job plan's runner decision, like gui-replay; cache-mode read) run
  `gui/e2e-real/manual-shots.spec.ts` on the e2e build with the newest green ci.yml CLI of `cli_ref`.
- The spec drives Setup as a user does. The input check (`-probe_input`), every Run and the Spectrum tab's dumps
  are the real CLI: a run is the request the app sends, built by the shipped Rust build_args, and its log and
  outputs are the run's events and files. The example run and PXD000001 (TUTORIAL.md Part 2;
  `tools/manual-shots-data.sh` downloads it from PRIDE, checks its sha256; the Linux job caches it) are its inputs,
  shown under /Users/Shared/FASTag-example and /Users/Shared/FASTag-demo/PXD000001.
- The artifact (`manual-shots-linux-chromium`, `manual-shots-macos-webkit`) holds the nine PNGs at 2400x1600
  (1200x800 at 2x, the app's default window), each run's argv and log (run-*.json) and the Playwright report.
  The macOS WebKit set is the shipped look and is the one committed to doc/images; the Linux set is a check
  (other fonts). A pull request commits them and shows old and new side by side; then check MANUAL.md's text
  against them (quoted numbers, control names).

# CI: Windows ctest and the Linux replay on pull requests

Three kinds of defect surfaced only in 1.21.0's release
candidates, because nothing ran them earlier: windows.yml's ctest (CRLF in captured stderr and in Python's stdout
broke `removed_options_cli_test` and `presets_cli_test`; the `stop_request_cli_test` flake), and gui-matrix's
real-output replay (History's `auto` report paths). Both now run on the pull requests that can break them, at a
cost the one studio runner does not feel:

| What | Runs on a pull request that touches | Where, how long |
|---|---|---|
| windows.yml job **windows-x64** (the Windows ctest) | what the ctest builds and reads: `src/`, `include/`, `test/`, `data/` (the option table `data/cli/` included), `tools/`, `CMakeLists.txt`, `cmake/`, `.gitattributes`; what builds the Windows OpenMS and .NET: `.github/env/`, `.github/scripts/build-openms-windows.sh`, `dotnet-fetch.sh`, `openms-*.sh`; and `.github/workflows/windows.yml` (`WIN_CTEST_PATHS` in job `release version`; no workflow-level `paths:`, so the run always reports) | GitHub-hosted `windows-2022`, about 20 minutes with main's OpenMS cache |
| gui-matrix.yml job **gui-replay (Linux, pull request)** (the real-output replay, Chromium) | mode pr's paths (`.github/scripts/gui-paths.sh`): `gui/src/`, `gui/e2e-real/`, `gui/e2e-web/`, `gui/src-tauri/src/`, the GUI's package files, `src/*Options*`, `src/CliParam.h`, `src/FASTagTool.h`, `.github/env/`, the OpenMS pin, the checks themselves; and mode replay's: `data/cli/` (the option table), `test/spec/` | GitHub-hosted `ubuntu-24.04`, about 4 minutes after the CLI build |

- **Windows on a pull request runs the ctest job only.** The release build (`windows-x64 build`: the bundle, the
  installer, signing) is skipped by `github.event_name != 'pull_request'`; the installer checks, the release and cache
  jobs were already limited to the release run, dispatches or main. The documentation-only rule applies as on main
  (job `release version`, `docs-only.sh`). A file outside the paths (ci.yml, README.md, the GUI's tauri.conf.json,
  which some tests read) is caught by main's push run of windows.yml, still before a release run. Since
  2026-12-07 its result is required on main through `merge gate (windows-x64)` (see "Pull requests and required checks"): a
  pull request outside the paths skips the ctest, and the gate passes.
- **Fast enough for every such pull request.** The suite takes about 16 minutes; with main's OpenMS cache (a pull
  request reads its base branch's caches) the job takes about 20. Nightly on main was the fallback had it been
  slower; it is not needed.
- **The replay on macOS (WebKit) stays release-only**: gui-replay in the release run's full matrix, on the studio.
  The option table alone (mode replay) starts no studio job; mode pr's gui-webkit was there before.
- Pull requests that touch neither list run neither job.

# CI: The release run and post-release

When and what is released: [RELEASING.md](RELEASING.md). How: one run.

```bash
tools/release-preflight.sh X.Y.Z                                               # laptop, about a minute
gh workflow run ci.yml --ref main -f release=X.Y.Z                             # the release
gh workflow run ci.yml --ref <branch> -f release=X.Y.Z -f release_rehearsal=true   # a rehearsal, any branch
```

**The release run** (ci.yml with the input `release`, on main) builds, tests and publishes in one run:

1. **Job `release version`** checks that `release` is the version of CMakeLists.txt, that every OpenMS install
   is pinned, that the milestone X.Y.Z is complete (`tools/release-goal.sh`) and that the tag `vX.Y.Z` does not
   exist on another commit. Then it creates the draft release. Every later job writes to the draft by its id.
2. **Builds and tests**, all in this run: Linux x64 and arm64, macOS (signed, notarized, on the studio), and
   Windows (windows.yml, called as job `windows`: build, ctest, the installed app). Each platform's test job
   compiles and tests the same tree; no result is taken from another run.
3. **Packages and their checks**: the Linux .deb, tarball and AppImage with their smoke jobs, the clean-room check
   of the two macOS disk images (job `promoted-smoke-macos` on mac-studio-test), the taxonomy asset.
4. **Five uploaders** attach the files to the draft (`gui-linux-release`, `gui-linux-arm64-release`,
   `macos-release`, `taxonomy-asset`, windows.yml's `release-assets`). Each leaves a part: its files' names, sizes
   and sha256 (`rc-manifest.py part`).
5. **The GUI matrix** (gui-matrix.yml, called as job `gui-matrix`) tests this run's own builds on all three
   platforms: the oracle, the real-output replay and the e2e suite on macOS, the real app on Linux and Windows,
   coverage. The call needs the Linux and macOS builds. The Windows leg takes the installer as soon as
   windows.yml's build has uploaded it (`tools/fetch_test_cli.sh` waits for the artifact, up to 60 minutes) and
   does not wait for windows.yml's tests.
6. **Job `release-complete`**, the one gate: every job it needs succeeded (none skipped); every shipped CLI was
   built against the OpenMS its tests ran with; the parts are exactly the 16 release files
   (`tools/release_assets.sh expected`); the draft holds exactly those files with those digests (an asset left by
   an earlier attempt is removed). Then it creates the annotated tag on the run's commit, last, and publishes the
   draft.
7. **Job `homebrew-tap`** dispatches the tap's update-casks.yml; **job `release-done`** starts post-release.yml.

The tag and the release are made with GITHUB_TOKEN, so they start no workflow: nothing runs on a tag any more,
and ci.yml and windows.yml have no tag trigger. A failed run changes nothing public: fix on main and dispatch
again, or re-run the whole run (the draft is found again by its tag or name; a tag already on this commit is
kept). Re-run the whole run, not single jobs, when two unexpired artifacts of one name would result.

**The rehearsal** (`release_rehearsal=true`, any branch) does the same into a draft `ci-release-test-<run id>`
and publishes nothing. It reports the milestone check without requiring it, makes the tag the way a release
does and removes it again, and checks that the tap token reaches the tap. Not rehearsed: the publication itself
(one PATCH), the tap dispatch and the start of post-release.yml. Delete the draft afterwards
(`gh release delete ci-release-test-<run id>`).

**Studio runner.** `tools/studio-runner/job-started.sh` accepts only push, pull_request and workflow_dispatch
runs whose actor, triggering actor and sender are okohlbacher. The release run is the owner's dispatch of
ci.yml, so its macOS jobs are admitted; the hook sees only the calling workflow, and the called gui-matrix.yml is
a Studio workflow itself. No token of another identity is involved, so there is no PAT.

**post-release.yml** (`.github/scripts/post-release.sh`), started by `release-done`, or by hand
(`gh workflow run post-release.yml -f tag=vX.Y.Z`; idempotent; a draft is skipped):

1. **Tap**: `okohlbacher/homebrew-fastag` Casks/fastag.rb and fastag-cli.rb name X.Y.Z and the sha256 digests of
   `FASTag-X.Y.Z-gui-macos-arm64.dmg` and `FASTag-X.Y.Z-macos-arm64.dmg`; waits up to 20 min for update-casks'
   commit; a wrong sha256 fails at once; a newer version in the tap (a rehearsal on an old release) is skipped.
   The tap commits from an ubuntu-latest job (sha256 of the downloaded images against the assets' digests, only
   the `version` and `sha256` lines rewritten); its macOS audit and install smoke run after the commit. A failed
   macOS check opens (or comments on) the issue "cask check failed for X.Y.Z" in okohlbacher/homebrew-fastag;
   post-release does not see it.
2. **Website**: gh-pages index.html cites "Version X.Y.Z, YEAR." and `swh:1:rel:<annotated tag object sha>`. A
   page that cites a newer version is left alone (never backwards). If not, the edit is committed straight to
   gh-pages with GITHUB_TOKEN (the branch is not protected: no branch, no pull request). Then the live page must
   show both within 10 min.
3. **Software Heritage**: a save request only if no request (any status) is younger than 7 days and the history
   is readable. Never fails the job; says whether the swh:1:rel id resolves yet. Every request sends
   `Accept: application/json`, a User-Agent naming this repository and, if the optional secret `SWH_TOKEN`
   exists, `Authorization: Bearer` from a header file; a refusal is reported with its HTTP code. Since 2026-12-15
   SWH answers GitHub-hosted runners HTTP 403 on every read; SWH's own GitHub webhook
   (`https://archive.softwareheritage.org/api/1/origin/save/webhook/github/`, push events) asks for the save
   instead, and its saves count for the 7-day rule. Only this step's env holds `SWH_TOKEN`.
4. **Report**: the job summary. Tap or website failed or did not finish: the job fails and opens an issue
   "post-release vX.Y.Z failed", mentioning `RELEASE_OWNER`.
5. **The milestone is closed**, only when the steps before passed: the release is done
   ([RELEASING.md](RELEASING.md), rule 8).

**By hand, after it**: the Windows installer smoke, `gh workflow run windows-installer-smoke.yml -f
release_tag=vX.Y.Z` (about 6.5-9 minutes; "CI: The published Windows installer on a desktop"). It changes no
release.

**Owner's setup.** `gh variable set RELEASE_OWNER -R okohlbacher/FASTag --body okohlbacher` (the workflows fall
back to the repository owner). The Environment `release` (post-release.yml) is restricted to `main`. The secret
`HOMEBREW_TAP_TOKEN` (a fine-grained PAT for okohlbacher/homebrew-fastag only, Actions: Read and write)
dispatches the tap. The secret `RELEASE_TOKEN` and the label `release-approved` are no longer used.

**Tests.** `release_scripts_test.sh` (the parts and the inventory, one draft per release, the artifact
fetchers), `release_goal_test.sh`, `bump_version_test.sh`, `post_release_test.sh` (tap match, wait, mismatch,
newer; page edit, push, idempotence, live check; the 7-day SWH rule and refusals; the report and its issue) and
`studio_runner_test.sh` (no `pull_request_target`, `workflow_run` or `issue_comment` trigger anywhere;
post-release.yml dispatched only, its one optional secret; what may run on the Studio).

# CI: One conda solve per run

The release run's identity check
(`.github/scripts/openms-identity.sh check`, in ci.yml's job `release-complete`, for all four legs)
requires, per leg, that the job whose CLI ships (`<leg> build`) and the job ctest ran in (`<leg>`) had the
same OpenMS install, compiler and conda environment (the sha256 of `micromamba list --explicit --md5`). Until
1.21.3 each job solved `.github/env/openms.yml` itself (on the Studio without an environment cache), and a
conda-forge upload between the two solves failed the check (glog, 1.20.0). Now each run solves once per leg:

- **The build job** solves as before (step "Install the toolchain and dependencies") and exports what it got:
  step "Export the conda environment" (`.github/scripts/conda-explicit.sh export`, `micromamba env export
  --explicit --md5`: one `URL#md5` per package, every line checked for its md5), artifact
  `conda-explicit-<leg>` (30 days).
- **The test job** of that leg waits for that artifact (`conda-explicit.sh fetch <leg>`: an upload of the build
  job's current attempt, never an earlier attempt's; at most `CONDA_LIST_WAIT` = 45 min while the build is queued
  or running; at once an error when the build ended without one; API errors 5 times in a row are an error; since
  2026-12-19 the zip must match the artifact's sha256 digest, as in `fetch-artifact.sh`, and an artifact without
  one is an error) and installs exactly that list with setup-micromamba (`environment-file` = the list, `environment-name: fastag`):
  no solve, and micromamba checks every package's md5. On GitHub-hosted runners the environment cache is keyed
  on the list itself.
- **macOS**: `test-macos` `needs: build-macos`. Since 2026-12-07 the test job has its own runner on the Studio
  (`mac-studio-test`, "Two runners"), but `needs` stays: build-macos can queue behind other jobs of `mac-studio`
  (a second run, a release run, the GUI replay) for longer than the 45-minute wait, and the test job would fail
  after holding the test runner that long.
- **Linux** (`test`, linux-x64 and linux-arm64): the wait (about a minute into the build job), no `needs`, so the
  merge gate's linux-x64 test does not wait for the whole build.
- **Windows** (windows.yml): the ctest job `windows-x64` installs the list of `windows-x64 build` whenever the run
  has that job (not on a pull request, not for a `ctest_repeat` flake proof: there it solves, as before).
- **No lock file** is committed: the solve still follows `.github/env/openms.yml` on every run. The identity check
  is unchanged and still runs: it now compares two installs of one list.
- **Re-runs.** A test job re-run alone installs the list of the build's latest attempt (GitHub keeps every
  attempt's artifact under the same name; the test takes the newest one made at or after that build attempt's
  start). A Linux or Windows build re-run alone (`gh run rerun --failed` when only the build failed) solves again;
  if that solve differs (cache miss and a conda-forge upload in between) the identity check rejects it against the
  earlier test. Then re-run the leg's test job too (`gh run rerun <run> --job <test job id>`), or the whole run.
  On macOS the test job needs the build, so a build re-run re-runs the test anyway.
- **Tests**: `.github/scripts/tests/conda_explicit_test.sh` (stub gh and micromamba: the list of the current
  attempt only, a build that ended without one, API errors, md5-less lists).
# CI: Notarization with an App Store Connect API key

`notarytool` authenticates with an App Store Connect API key; the Apple ID with its
app-specific password stays as the fallback (for one release, then it goes).

**Selection** (ci.yml, step "Import Apple Developer ID cert into CI keychain (macOS)"): when the three secrets
`ASC_KEY_ID`, `ASC_ISSUER_ID` and `ASC_KEY_P8` all exist, the step checks the IDs (key ID: letters and
digits; issuer: a UUID), writes the .p8 into `$RUNNER_TEMP/asc-api-key.<random>/AuthKey.p8` (a fresh `mktemp -d`
folder 0700, file 0600, written by a shell builtin so the key reaches no command line, never printed), requires
it to parse (`openssl pkey -in <file> -noout`; a truncated or non-PEM secret fails the step) and sets
`NOTARY_KEY_PATH`, `NOTARY_KEY_ID` and `NOTARY_ISSUER` for the job. Then:

- `.github/scripts/notarize.sh` (the CLI and app disk images) calls `notarytool ... --key <path> --key-id <id>
  --issuer <uuid>`; only the file's path is on the command line. A partial set of the three variables, or a
  missing or empty key file, fails before any notarytool call (no silent fallback).
- Tauri's own notarization of the .app gets `APPLE_API_KEY`, `APPLE_API_ISSUER` and `APPLE_API_KEY_PATH`;
  `APPLE_ID`, `APPLE_PASSWORD` and `APPLE_TEAM_ID` are unset for it (Tauri takes the Apple ID whenever those
  exist, even empty).
- "Delete signing keychain (macOS)" (always) removes the key folder and fails if it is still there.

**Exposure (accepted):** from the import to the cleanup, every later step of the macOS build
job runs as the same user and could read the key file, as it can already use the unlocked signing keychain (the
Developer ID private key and the Apple ID notary profile). The key's role is Developer (notarization only),
revocable in App Store Connect. A runner killed hard between import and cleanup leaves the folder until the
next job: the Studio's hooks (`tools/studio-runner/job-started.sh` and `job-completed.sh`, on both runners)
delete `_work/_temp/asc-api-key.*` at every job's start and end and log the names in `_diag/hooks.log`
(deployed 2026-12-07, before the secrets were set; `.github/scripts/tests/studio_hooks_test.sh`).

Without the three secrets nothing changes: `notarytool store-credentials` makes the keychain profile from
`MACOS_APPLE_ID`, `MACOS_TEAM_ID` and `MACOS_NOTARY_PASSWORD`, and notarize.sh and Tauri use the Apple ID as
before. One or two of the three secrets set: a warning, and the Apple ID path; neither credential: a warning
(notarization then fails). The job summary names the path
taken ("notarization: App Store Connect API key" or "Apple ID"). Stub tests: `notarize_test.sh` (the key wins over
the profile on every notarytool call, the key's content is on no command line and in no log, the profile without
a key, a partial set and a missing file refused).

**One-time owner setup:**

1. App Store Connect, Users and Access, Integrations, App Store Connect API, Team Keys: generate a key with the
   **Developer** role (enough for notarization; not Admin). Download `AuthKey_<KEYID>.p8` (only once possible) and
   note the Key ID and the Issuer ID shown above the list.
2. Store the three secrets (the .p8 as it is, from the file; nothing on a command line):

   ```bash
   gh secret set ASC_KEY_ID    -R okohlbacher/FASTag --body <KEYID>
   gh secret set ASC_ISSUER_ID -R okohlbacher/FASTag --body <issuer-uuid>
   gh secret set ASC_KEY_P8    -R okohlbacher/FASTag < AuthKey_<KEYID>.p8
   ```

   Then delete the downloaded .p8 or keep it in the password manager only.
3. Check with a full-payload dry run (`gh workflow run ci.yml --ref <branch> -f gui_dry_run=true -f
   gui_full_payload=true`): the macOS build's summary says "notarization: App Store Connect API key" and the
   notarize steps pass. After one release on the key, delete `MACOS_NOTARY_PASSWORD` (and revoke the
   app-specific password at appleid.apple.com); the Apple ID branch then no longer runs.
4. Revoking: App Store Connect, revoke the key, then `gh secret delete ASC_KEY_P8` (and the two IDs): the next
   run falls back to the Apple ID while `MACOS_NOTARY_PASSWORD` exists.

# CI: The published Windows installer on a desktop (windows-installer-smoke.yml)

windows.yml's installed-app jobs test the release run's installer before it ships: they install it silently and
drive the installed app's window through tauri-driver (`gui/e2e-tauri/windows.test.mjs`, with screenshots) on x64
and ARM64, but tauri-driver starts the app itself, never the Start-menu shortcut. **windows-installer-smoke.yml**
takes the installer a release has published (checked against the release's sha256 digest) and does what a user
does, on GitHub-hosted `windows-2025` (x64) and `windows-11-arm` (Windows 11, the x64 app emulated), whose desktops
are interactive: install per user (`/S /CurrentUser`), check the files, the Start-menu shortcut, the Apps entry, the
bundled CLI's `--version` and WebView2, open the shortcut through the desktop shell, wait for the window and for
"FASTag ready" in its UI Automation tree, take desktop and window screenshots, close the window, run the bundled CLI
once, read a Thermo .raw without the machine's .NET (below), check share locks
(`tools/windows_share_lock_check.ps1`: readers holding an output while FASTag commits to it; FASTag holding its
input while others rename, delete, replace or write it), uninstall and list what stays. The phases are
`tools/windows_desktop_smoke.ps1 -Phase ...`. They run in Windows PowerShell 5.1, the only PowerShell a stock
Windows PC has, on the two 1024x768 legs, and in PowerShell 7 on the 1920x1080 leg (launch and close always in 5.1;
the share-lock script needs 7).

- Started by hand after each published release ("The release run and post-release", "By hand, after it"): `gh workflow run
  windows-installer-smoke.yml -f release_tag=vX.Y.Z` (empty: the latest release); a run takes about 6.5-9 minutes.
  It changes no release. A window larger than the work area (the screen less the taskbar) is a warning, not a
  failure.
- **A Thermo .raw on a machine without .NET** (`-Phase raw -HideMachineDotnet`): the runners have .NET, so the step
  renames the machine's .NET folders (`%ProgramFiles%\dotnet` and any other folder with a hostfxr or
  Microsoft.NETCore.App at a registered install location, on PATH or in the per-user folders) to
  `<folder>.hidden-by-smoke` and back afterwards (each folder, also when another cannot be moved back), and fails if
  one is still there before the runs or still renamed after them. The CLI runs as typed in a
  terminal, with no `DOTNET_ROOT`, `DOTNET_ROOT_X64` or `DOTNET_ROOT_ARM64`, on the .raw of windows.yml's
  installed-app checks (OpenMS test data, pinned by sha256 in the workflow). As installed, it must read the .raw
  through the install's own runtime (`resources\fastag\bin\dotnet`): exit 0 and "Thermo .raw input: N scans
  indexed". With that folder renamed too (no .NET anywhere), it must refuse before opening any output: exit 6
  (ILLEGAL_PARAMETERS) and "this build cannot read Thermo .raw files: no .NET 8 (or newer) runtime was found
  (looked in C:\Program Files\dotnet). ..." (`FASTag::Thermo::readerMissing()`). The logs are in the artifact
  (`raw/*.log`). By hand without `-HideMachineDotnet`, the phase names the PC's .NET and reads the .raw as
  installed; it skips the refusal case only when `%ProgramFiles%\dotnet` has a .NET 8 (or newer), the one place the
  CLI looks with no `DOTNET_ROOT` set (a per-user or other .NET does not stop the refusal).
- What a runner cannot show (SmartScreen and Smart App Control, Defender as shipped, OneDrive, scaling, a second
  monitor, a standard user) is in `doc/WINDOWS-DESKTOP-CHECK.md`, a ten-minute check by hand.
