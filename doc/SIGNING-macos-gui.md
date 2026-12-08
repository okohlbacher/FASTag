# Signing the FASTag desktop app — macOS and Windows

`ci.yml` builds, signs, notarizes and staples the macOS `.app`/`.dmg`;
`windows.yml` builds the app and the NSIS installer **unsigned**
([below](#windows-unsigned)). The macOS desktop app is gated on the signing
credentials below, so a secret-less tag build skips it rather than burning ~90
minutes to produce something unshippable. Windows builds the installer on every
tag and ships it unsigned, with a warning in the run log.

**Before tagging a release meant to be signed, do a dry run**: Actions → the
workflow → Run workflow → tick `gui_dry_run`. That builds the app off a branch,
uploads it as a workflow artifact, and uploads nothing to any release. On macOS
a dry run also signs and notarizes when the secrets are present.

The self-contained `.app` (see `gui/scripts/bundle-macos.sh`) is one bundle
carrying the CLI, its full dylib closure with **one** `libomp` (which fixes
`OMP: Error #15`), `share/OpenMS`, the taxonomy (the k-mer index packed as
`tax_k7.ftz`, 219 MB, from the release that packs it; the ~1.1 GB `tax_k7.taxdb`
before), and the icon. It runs
species detection standalone with no `KMP_DUPLICATE_LIB_OK`.

## What the workflows actually do

`ci.yml`, macOS legs, after the CLI is signed and notarized:

1. Restage the finished `dist/FASTag/` tree into
   `gui/src-tauri/resources/fastag/` as `bin/FASTag`, `bin/lib/`,
   `share/OpenMS`, `share/FASTag/taxonomy` — the layout `resolve_binary()` in
   `gui/src-tauri/src/fastag.rs` searches. **`lib/` sits next to the binary**,
   not one level up, because `dist/` was bundled with
   `-p @executable_path/lib/`; a tidier `bin/../lib` breaks every dylib
   reference and only shows up at first launch on someone else's Mac.
   Everything is copied with `-L`: Tauri's resource bundler silently skips
   symlinked directories.
2. `npm ci && npm run tauri build` with the `APPLE_*` env vars — Tauri does the
   outer signing, notarization and stapling in one shot. The nested Mach-Os are
   already Developer ID-signed by the CLI step, which is what notarization
   requires.
3. `xcrun stapler validate` the `.dmg` before upload, then attach it as
   `FASTag-<version>-gui-<platform>.dmg` (the version from ci.yml's job
   `version`: the tag without its `v`).

`windows.yml`, after `dist/` is assembled: the same restage (but **flat** —
Windows has no RPATH, so every DLL must sit beside the `.exe`) and
`npm run tauri build`; the NSIS installer is attached, unsigned, as
`FASTag-<version>-gui-windows-x64-setup.exe`.

## Secrets (add in GitHub → Settings → Secrets and variables → Actions)

Same set BALL/BALLView uses (see the `software-signing` runbook):

| secret | what |
|---|---|
| `MACOS_CERTIFICATE_BASE64` | Developer ID Application cert + key, `.p12`, base64 |
| `MACOS_CERTIFICATE_PASSWORD` | the `.p12` password |
| `MACOS_KEYCHAIN_PASSWORD` | password for the throwaway CI keychain |
| `MACOS_SIGNING_IDENTITY` | `Developer ID Application: Name (TEAMID)` |
| `MACOS_APPLE_ID` | Apple ID for notarytool |
| `MACOS_TEAM_ID` | Apple Developer Team ID |
| `MACOS_NOTARY_PASSWORD` | app-specific password for notarization |

Windows needs none: its build is unsigned ([below](#windows-unsigned)).

`MACOS_SIGNING_IDENTITY` and `MACOS_TEAM_ID` follow from the issued
certificate: `Developer ID Application: Oliver Kohlbacher (9WF4NVY9MY)` and
`9WF4NVY9MY`, valid to 22 May 2031.

**Getting the `.p12`.** The certificate alone is only the public half; the
`.p12` needs the private key generated with the original CSR. Check with
`security find-identity -p codesigning -v` — if it lists the Developer ID
identity, `security export -k ~/Library/Keychains/login.keychain-db -t
identities -f pkcs12 -o cert.p12` produces the file, and
`base64 -i cert.p12 | pbcopy` its secret value. If it reports `0 valid
identities`, the key is gone and the certificate must be revoked and reissued
from a fresh CSR — there is no recovery. Add every secret through the GitHub
web UI, never a command line, and delete the local `.p12` afterwards.

## Windows: unsigned

The owner dropped Windows code signing through SignPath on 2026-12-08 (the
SignPath Foundation application of 2026-09-09 was still pending, and the
wiring had stayed inert since). `windows.yml` signs nothing: the CLI
(`FASTag.exe`, which still carries ProductName and ProductVersion from
`src/FASTag.rc.in`) and the NSIS installer ship unsigned, so SmartScreen warns
on first run, and job release-assets logs "Unsigned Windows installer". A
release candidate's manifest keeps `windows_signing_policy`, `windows_signer`
and `windows_signer_thumbprint`, all `none`, as before, so candidates made
before the removal still match. Signing Windows again later means a new
decision and a new signing path, not reviving the removed one (it is in git
history before that date).

## Gotchas (these bite on the first run)

- **`secrets.*` is illegal in `if:`** — it makes the whole workflow fail with a
  0-job `startup_failure`. ci.yml maps the secret into a step `env:` and
  gates on a step OUTPUT instead; keep it that way.
- **Notarization is iterate-to-green.** The first submissions usually fail on a
  missed nested binary; `xcrun notarytool log <id>` names the exact file. That
  is why the CLI step signs *every* dylib rather than a hand-listed set.
- **One arch.** `macos-arm64` (macos-15) signs, notarizes and staples its CLI
  and app `.dmg`s, each carrying the taxonomy index (up to 1.16 the 1.14 GB
  `tax_k7.taxdb`, about 340 MB per ULMO image; packed, `tax_k7.ftz`, about
  300 MB), so the uploads are slow -- hence the 120-minute step timeout. `macos-x64` (Intel)
  was built up to 1.16.1 with the same Developer ID identity; nothing is
  universal (conda-forge ships no universal2 dylibs).
- **A brand-new bundle ID's first notarization can take 8–12 hours.** Prime it
  out of band before the first signed release; no job timeout here covers that.
- Ad-hoc signatures from `bundle-macos.sh` (`codesign --sign -`) are placeholders
  the Developer ID pass overwrites.
