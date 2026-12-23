#!/usr/bin/env bash
# bump-version.sh NEW [DATE]: write the release version NEW (X.Y.Z) into the
# nine version files and head CHANGELOG.md with "## NEW (DATE)" (DATE default:
# today). For the last ordinary pull request of a release (doc/RELEASING.md):
# there is no release branch and no release pull request.
# Every field must change exactly once, or nothing is written. The old version
# is CMakeLists.txt's. CHANGELOG.md: a first section "## Unreleased" is
# renamed; a first section that is already "## NEW (...)" gets the date; else
# a new, empty section is put first (write its goal and entries).
# Check afterwards: cmake's version guard (configure) and
# tools/check_citation_metadata.py NEW .
set -euo pipefail
NEW=${1:?usage: bump-version.sh X.Y.Z [YYYY-MM-DD]}; NEW=${NEW#v}
DATE=${2:-$(date +%F)}
cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
exec python3 - "$NEW" "$DATE" <<'PY'
import re, sys
new, date = sys.argv[1:3]
if not re.fullmatch(r"\d+\.\d+\.\d+", new) or not re.fullmatch(r"\d{4}-\d\d-\d\d", date):
    sys.exit("bump-version: NEW must be X.Y.Z and DATE YYYY-MM-DD")
m = re.search(r"^project\(FASTag VERSION (\d+\.\d+\.\d+) ", open("CMakeLists.txt").read(), re.M)
if not m:
    sys.exit("bump-version: no project(FASTag VERSION X.Y.Z ...) in CMakeLists.txt")
old = re.escape(m.group(1))
if m.group(1) == new:
    sys.exit("bump-version: the tree is already at %s" % new)
D = r"\d{4}-\d\d-\d\d"
# file: [(pattern with the old value in group 2, replacement value)], each exactly once
edits = {
    "CMakeLists.txt": [(r"^(project\(FASTag VERSION )(%s)( )" % old, new)],
    "CITATION.cff": [(r"^(version: )(%s)($)" % old, new), (r"^(date-released: )(%s)($)" % D, date)],
    "codemeta.json": [(r'^(  "version": ")(%s)(",)' % old, new), (r'^(  "softwareVersion": ")(%s)(",)' % old, new),
                      (r'^(  "dateModified": ")(%s)(",)' % D, date), (r'^(  "datePublished": ")(%s)(",)' % D, date),
                      (r'^(  "downloadUrl": ".*/releases/tag/v)(%s)(",)' % old, new),
                      (r'^(  "releaseNotes": ".*/blob/v)(%s)(/CHANGELOG\.md",)' % old, new)],
    "gui/package.json": [(r'^(  "version": ")(%s)(",)' % old, new)],
    "gui/package-lock.json": [(r'\A(\{\n  "name": "fastag-gui",\n  "version": ")(%s)(",)' % old, new),
                              (r'(    "": \{\n      "name": "fastag-gui",\n      "version": ")(%s)(",)' % old, new)],
    "gui/src-tauri/Cargo.toml": [(r'\A(\[package\]\nname = "fastag"\nversion = ")(%s)(")' % old, new)],
    "gui/src-tauri/Cargo.lock": [(r'^(name = "fastag"\nversion = ")(%s)(")' % old, new)],
    "gui/src-tauri/tauri.conf.json": [(r'^(  "version": ")(%s)(",)' % old, new)],
    "gui/src/params.generated.json": [(r'(      "name": "version",\n      "type": "string",\n      "default": ")(%s)(",)' % old, new)],
}
out = {}
for f, es in edits.items():
    s = open(f).read()
    for pat, val in es:
        s, n = re.subn(pat, lambda k: k.group(1) + val + k.group(3), s, flags=re.M)
        if n != 1:
            sys.exit("bump-version: %s: expected one match of %s, found %d; nothing written" % (f, pat, n))
    out[f] = s
c = open("CHANGELOG.md").read()
head = "## %s (%s)" % (new, date)
first = re.search(r"^## .*$", c, re.M)
if first is None:
    sys.exit("bump-version: CHANGELOG.md has no section")
if re.fullmatch(r"## (Unreleased|%s( \(.*\))?)" % re.escape(new), first.group(0)):
    c = c[:first.start()] + head + c[first.end():]
else:
    c = c[:first.start()] + head + "\n\n" + c[first.start():]
out["CHANGELOG.md"] = c
for f, s in out.items():
    open(f, "w").write(s)
print("bump-version: %s -> %s (%s) in %d files" % (m.group(1), new, date, len(out)))
PY
