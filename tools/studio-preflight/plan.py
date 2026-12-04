#!/usr/bin/env python3
"""plan.py CI_YML STAMP SHA VERSION > plan.json

The Studio preflight's plan (doc/CI.md, "The Studio preflight"): ci.yml's
macOS jobs as JSON for tools/studio-preflight/driver.py, which has no YAML
parser on the Studio. Nothing is copied by hand: the steps, their `run:`
scripts, shells, conditions and environment are read from the workflow, so
the preflight replays what the next CI run will run.

The order: build-macos up to its mzPeak validation, test-macos from its
Configure (the ctest build and run, in the same workspace and env), then
the rest of build-macos (signing, the desktop app, the dmg).
"""
import json
import re
import sys

import yaml

GROUPS = [
    # (first step name of the group, group)
    ("Install the toolchain and dependencies", "conda env"),
    ("OpenMS cache key", "OpenMS"),
    ("Point the build at OpenMS", "FASTag build"),
    ("Install dylibbundler (macOS)", "bundle"),
    ("Assert the macOS deployment target (macOS)", "minos"),
    ("Pack the bundle as an artifact (macOS)", "bundle"),
    ("Detect macOS signing readiness", "signing"),
    ("Embed taxonomy index (tag builds)", "release parts"),
    ("Stage the signed CLI as the app's bundled resources (macOS)", "desktop app"),
    ("Name the desktop app's disk image (macOS)", "release parts"),
    ("Delete signing keychain (macOS)", "signing"),
    ("The unsigned macOS CLI tarball (release runs without signing)", "release parts"),
]

# Where the preflight deliberately differs from CI (each one printed in the
# summary as the step's note or visible as its own result).
OVERRIDES = {
    # The deps release by its public download URL instead of `gh api`
    # (no token on the Studio); the same pin check (det-tar.py extract).
    "Fetch the prebuilt OpenMS (cache miss)": {"run": r"""set -uo pipefail
pin=$(awk -v k="$KEY" '$2 == k { print $1; exit }' .github/env/openms-prebuilt.sha256)
if ! [[ "$pin" =~ ^[0-9a-f]{64}$ ]]; then echo "got=false" >> "$GITHUB_OUTPUT"; echo "::warning::$KEY is not pinned: OpenMS from source"; exit 0; fi
REL="deps-openms-${OPENMS_REF:0:8}"; d="$RUNNER_TEMP/openms-prebuilt"
for n in "$KEY" ${LEGACY:+"$LEGACY"}; do
  rm -rf "$d"; mkdir -p "$d"
  curl -fsSL --retry 3 -o "$d/$n.tar.gz" "https://github.com/okohlbacher/FASTag/releases/download/$REL/$n.tar.gz" || continue
  rm -rf openms-install
  if python3 .github/scripts/det-tar.py extract "$d/$n.tar.gz" . openms-install "$pin"; then
    rm -rf "$d"; echo "got=true" >> "$GITHUB_OUTPUT"; echo "prebuilt OpenMS $n.tar.gz (pinned $pin)"; exit 0
  fi
done
rm -rf "$d"; echo "got=false" >> "$GITHUB_OUTPUT"; echo "::warning::no pinned prebuilt $KEY in $REL: OpenMS from source"
""", "shell": "bash"},
    # An install this preflight built and saved itself (digest recorded at
    # its save) counts as pinned for the preflight only, so a second run
    # does not build an unpinned OpenMS again. A real pin is checked as is.
    "Check the restored OpenMS against its pin": {"trusted_cache": True},
    # A self-signed identity has no Team ID, and the hardened runtime's
    # library validation refuses every dylib of a process without one
    # ("mapping process and mapped file (non-platform) have different Team
    # IDs"). The real Developer ID has one; the preflight signs the CLI
    # without --options runtime (identity lookup in the job keychain, every
    # Mach-O, the entitlements and the signed CLI's .raw read still run).
    "Codesign FASTag with Developer ID + hardened runtime (macOS)": {"sub": [["--options runtime ", ""]]},
    # Unsigned dmg path: signing the dmg is the notarization path (Apple).
    "Recompress the desktop app's dmg as ULMO, sign, notarize, staple (macOS)": {"env": {"SIGNED": "false"}},
}


def group_of(name, current):
    for first, g in GROUPS:
        if name == first:
            return g
    return current


def main():
    ci, stamp, sha, version = sys.argv[1:5]
    d = yaml.safe_load(open(ci))
    on = d.get(True) or d.get("on")
    jobs = {}
    for jn in ("build-macos", "test-macos"):
        j = d["jobs"][jn]
        jobs[jn] = {"env": j.get("env") or {}, "steps": j["steps"],
                    "shell": ((j.get("defaults") or {}).get("run") or {}).get("shell")
                    or ((d.get("defaults") or {}).get("run") or {}).get("shell")}
    # The macOS leg of the build matrix (job version, step legs).
    legs_run = next(s["run"] for s in d["jobs"]["version"]["steps"] if s.get("id") == "legs")
    legs = json.loads(re.search(r"legs='(\[.*?\])'", legs_run, re.S).group(1))
    mac = [l for l in legs if l["name"].startswith("macos")]
    if len(mac) != 1:
        sys.exit("plan.py: %d macOS legs in ci.yml; the preflight replays exactly one (extend it)" % len(mac))
    leg = mac[0]
    leg["runner"] = ["self-hosted", "macOS", "ARM64", "studio"]

    b = [s.get("name") or s.get("uses") for s in jobs["build-macos"]["steps"]]
    t = [s.get("name") or s.get("uses") for s in jobs["test-macos"]["steps"]]
    split = b.index("Validate every mzPeak archive this job wrote") + 2  # and its upload
    seq, g = [], "checkout"
    for i in range(split):
        g = group_of(b[i], g)
        seq.append(["build-macos", i, g])
    for i in range(t.index("Configure"), len(t)):
        seq.append(["test-macos", i, "ctest"])
    for i in range(split, len(b)):
        g = group_of(b[i], g)
        seq.append(["build-macos", i, g])
    missing = [k for k in OVERRIDES if k not in b]
    if missing:
        sys.exit("plan.py: ci.yml has no step %s (update OVERRIDES)" % missing)

    inputs = {}
    for k, v in ((on.get("workflow_dispatch") or {}).get("inputs") or {}).items():
        inputs[k] = v.get("default", "" if v.get("type") != "boolean" else False)
    # A candidate's macOS jobs, without the release payload (no taxonomy
    # download): gui_dry_run builds the desktop app; signing is enabled
    # by the throwaway identity.
    inputs.update({"gui_dry_run": True, "gui_full_payload": False, "macos_runner": "studio"})
    json.dump({"stamp": stamp, "sha": sha, "version": version, "workflow_env": d.get("env") or {},
               "jobs": jobs, "matrix": leg, "sequence": seq, "overrides": OVERRIDES, "inputs": inputs},
              sys.stdout, indent=1, default=str)


if __name__ == "__main__":
    main()
