#!/usr/bin/env python3
"""macos_minos_check.py --min 13.4 [--exact NAME]... [--plist Info.plist] ROOT...

The macOS floor of everything that ships, read off the files themselves: every
Mach-O under each ROOT (symlinks skipped, so the .NET runtime's
gatekeeper-layout link is read once) must target macOS MIN or lower, because
dyld refuses to load a Mach-O whose minos is above the running macOS. A
dependency or toolchain update that raises one library's floor to 14 passes
every build host and fails on 13.4; this is the check that catches it.

--exact NAME  the Mach-Os FASTag builds itself (FASTag.bin, the app's
              executable, the OpenMS libraries) carry exactly MIN, not a lower
              floor either: each NAME must be found, and every Mach-O of that
              name must be MIN.
--plist FILE  an Info.plist whose LSMinimumSystemVersion must be MIN.

The floor is LC_BUILD_VERSION's minos (macOS platform), or the version of an
older linker's LC_VERSION_MIN_MACOSX; a Mach-O with neither fails, as does a
ROOT with no Mach-O at all. Prints one line per floor and GitHub ::error
annotations; exit 1 on any failure. Needs otool (Command Line Tools).
"""
import argparse
import os
import plistlib
import re
import subprocess
import sys

THIN = {b"\xfe\xed\xfa\xce", b"\xce\xfa\xed\xfe", b"\xfe\xed\xfa\xcf", b"\xcf\xfa\xed\xfe"}
FAT = {b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf"}


def is_macho(path):
    try:
        with open(path, "rb") as f:
            head = f.read(8)
    except OSError:
        return False
    if head[:4] in THIN:
        return True
    # A fat header's second word is its slice count; a Java class file shares
    # the magic, but there it is the class version (45 and up).
    return head[:4] in FAT and len(head) == 8 and int.from_bytes(head[4:], "big") < 45


def floors(path):
    """Every macOS floor of the file (one per slice)."""
    out = subprocess.run(["otool", "-l", path], capture_output=True, text=True).stdout
    got = []
    for block in re.split(r"\n(?=Load command \d+)", out):
        cmd = re.search(r"^\s*cmd (\S+)", block, re.M)
        if not cmd:
            continue
        if cmd.group(1) == "LC_BUILD_VERSION":
            plat = re.search(r"^\s*platform (\S+)", block, re.M)
            minos = re.search(r"^\s*minos (\S+)", block, re.M)
            # platform 1 (MACOS); otool prints the number or the name
            if minos and plat and plat.group(1) in ("1", "MACOS", "macos"):
                got.append(minos.group(1))
        elif cmd.group(1) == "LC_VERSION_MIN_MACOSX":
            v = re.search(r"^\s*version (\S+)", block, re.M)
            if v:
                got.append(v.group(1))
    return got


def ver(s):
    return tuple(int(x) for x in s.split("."))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--min", required=True)
    ap.add_argument("--exact", action="append", default=[])
    ap.add_argument("--plist")
    ap.add_argument("roots", nargs="+")
    a = ap.parse_args()
    want = ver(a.min)
    errors = []
    found = {n: 0 for n in a.exact}
    counts = {}
    for root in a.roots:
        n_root = 0
        for d, _, files in os.walk(root):
            for name in files:
                p = os.path.join(d, name)
                if os.path.islink(p) or not os.path.isfile(p) or not is_macho(p):
                    continue
                n_root += 1
                fl = floors(p)
                if not fl:
                    errors.append("%s: no macOS deployment target (LC_BUILD_VERSION minos) at all" % p)
                    continue
                for f in fl:
                    counts[f] = counts.get(f, 0) + 1
                    if name in found:
                        if ver(f) != want:
                            errors.append("%s targets macOS %s -- FASTag builds it for exactly %s" % (p, f, a.min))
                    elif ver(f) > want:
                        errors.append("%s targets macOS %s, above the floor %s: dyld refuses to load it below %s"
                                      % (p, f, a.min, f))
                if name in found:
                    found[name] += 1
        print("%s: %d Mach-O files" % (root, n_root))
        if n_root == 0:
            errors.append("%s: no Mach-O at all (wrong folder?)" % root)
    for name, n in found.items():
        if n == 0:
            errors.append("no Mach-O named %s under %s" % (name, " ".join(a.roots)))
    for f in sorted(counts, key=ver):
        print("  minos %s: %d" % (f, counts[f]))
    if a.plist:
        with open(a.plist, "rb") as fh:
            lsmin = plistlib.load(fh).get("LSMinimumSystemVersion")
        print("%s: LSMinimumSystemVersion %s" % (a.plist, lsmin))
        if lsmin is None or ver(str(lsmin)) != want:
            errors.append("%s: LSMinimumSystemVersion is %s, not %s" % (a.plist, lsmin, a.min))
    for e in errors:
        print("::error title=macOS floor::%s" % e)
    if not errors:
        print("every Mach-O targets macOS %s or lower%s" % (a.min, " (%s: exactly)" % ", ".join(a.exact) if a.exact else ""))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
