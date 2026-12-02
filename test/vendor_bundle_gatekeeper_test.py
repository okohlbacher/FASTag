#!/usr/bin/env python3
"""tools/vendor_bundle.py --gatekeeper-layout on a synthetic bundle.

    vendor_bundle_gatekeeper_test.py <tools/vendor_bundle.py>

The macOS CLI bundle keeps the .NET framework's files in dotnet/netcore-app,
behind a relative symlink dotnet/shared/Microsoft.NETCore.App, so that no
real directory on the path of a quarantined dylib ends in ".App" (macOS
would assess it as an unsigned app bundle and refuse the load). Checks that
add makes that layout, that check accepts it and refuses the plain layout
under the flag, and that a copy with the symlink resolved and without
netcore-app (the desktop app's staging) passes the plain check. Skips (77)
where symlinks cannot be made (Windows without the privilege).
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "tools", "vendor_bundle.py")


def touch(p: Path, text: str = "x") -> None:
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text)


def run(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True)


def bundle_args(b: Path) -> list:
    return ["--root", str(b), "--exe-dir", str(b), "--share", str(b / "share-OpenMS")]


with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    try:
        os.symlink("x", d / "probe")
    except (OSError, NotImplementedError):
        print("SKIP: no symlinks here")
        sys.exit(77)

    rt = d / "dotnet-rt"
    touch(rt / "dotnet")
    touch(rt / "LICENSE.txt")
    touch(rt / "host" / "fxr" / "8.0.34" / "libhostfxr.dylib")
    touch(rt / "shared" / "Microsoft.NETCore.App" / "8.0.34" / "System.Private.CoreLib.dll")
    touch(rt / "shared" / "Microsoft.NETCore.App" / "8.0.34" / "libhostpolicy.dylib")

    b = d / "FASTag"
    managed = b / "share-OpenMS" / "openms_thermo_bridge" / "managed"
    for f in ["ThermoWrapperManaged.dll", "ThermoWrapperManaged.runtimeconfig.json",
              "ThermoFisher.CommonCore.RawFileReader.dll", "ThermoFisher.CommonCore.Data.dll"]:
        touch(managed / f)
    touch(b / "share-OpenMS" / "LICENSES" / "ThermoRawFileReader-License.doc")
    touch(b / "THIRD-PARTY-NOTICES.txt", "notices\n")

    r = run("add", *bundle_args(b), "--runtime", str(rt), "--gatekeeper-layout")
    assert r.returncode == 0, r.stdout + r.stderr
    fx = b / "dotnet" / "shared" / "Microsoft.NETCore.App"
    assert fx.is_symlink() and os.readlink(fx) == os.path.join("..", "netcore-app"), os.readlink(fx)
    assert (b / "dotnet" / "netcore-app" / "8.0.34" / "libhostpolicy.dylib").is_file()
    assert not (b / "dotnet" / "dotnet").exists(), "the muxer must not be copied"

    r = run("check", *bundle_args(b), "--gatekeeper-layout")
    assert r.returncode == 0, r.stdout + r.stderr
    # Without the flag, the CLI bundle's netcore-app is an error: a copy that
    # kept both would carry the runtime twice.
    r = run("check", *bundle_args(b))
    assert r.returncode == 1 and "netcore-app" in r.stdout, r.stdout

    # The desktop app's staging: the symlink resolved, netcore-app left out.
    app = d / "app"
    shutil.copytree(b, app, symlinks=False, ignore=shutil.ignore_patterns("netcore-app"))
    assert not (app / "dotnet" / "shared" / "Microsoft.NETCore.App").is_symlink()
    r = run("check", *bundle_args(app))
    assert r.returncode == 0, r.stdout + r.stderr
    r = run("check", *bundle_args(app), "--gatekeeper-layout")
    assert r.returncode == 1 and "is not a symlink" in r.stdout, r.stdout
    # A dangling netcore-app symlink is a stray netcore-app too.
    os.symlink("missing", app / "dotnet" / "netcore-app")
    r = run("check", *bundle_args(app))
    assert r.returncode == 1 and "netcore-app" in r.stdout, r.stdout

    # Any other real directory with a bundle extension, in any case.
    touch(b / "lib" / "Something.Framework" / "x.dylib")
    r = run("check", *bundle_args(b), "--gatekeeper-layout")
    assert r.returncode == 1 and "Something.Framework" in r.stdout, r.stdout

print("OK")
