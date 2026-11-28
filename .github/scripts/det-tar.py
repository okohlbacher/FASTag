#!/usr/bin/env python3
"""Deterministic archives of a dependency tree (the OpenMS install), its safe
extraction, and its digest.

  det-tar.py create DIR OUT.tar.gz
      DIR (its last path component is the archive's single top-level folder)
      as a gzip'd tar whose bytes depend only on the tree: entries sorted,
      owner 0, a fixed mtime, gzip without a time stamp. The same tree gives
      the same sha256 on every run of one platform, so the repository can pin
      it (.github/env/openms-prebuilt.sha256).
  det-tar.py extract ARCHIVE PARENT TOP [DIGEST]
      Unpacks into an empty staging folder under PARENT, refuses any member
      outside TOP/ (absolute, "..", devices, hard links, symlinks that
      resolve outside TOP) and, given DIGEST, a tree whose digest (below) is
      not DIGEST; only then moves the tree into PARENT/TOP.
  det-tar.py digest DIR [EXTRA]
      sha256 over every path, type, mode bit 0o111 and content (or link
      target) under DIR, plus EXTRA (e.g. the compiler's version line). The
      repository pins installs by this digest: it depends on the tree only,
      not on tar's or gzip's bytes.
"""
import gzip
import hashlib
import io
import os
import shutil
import stat
import sys
import tarfile
import tempfile

MTIME = 1767225600  # 2026-01-01T00:00:00Z


def entries(root):
    out = []
    for d, dirs, files in os.walk(root, followlinks=False):
        dirs.sort()
        for n in sorted(dirs + files):
            out.append(os.path.join(d, n))
    return sorted(out, key=lambda p: os.path.relpath(p, root).replace(os.sep, "/"))


def create(src, out):
    src = os.path.abspath(src)
    top = os.path.basename(src.rstrip("/\\"))
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.PAX_FORMAT) as t:
        def add(path, arc):
            st = os.lstat(path)
            ti = tarfile.TarInfo(arc)
            ti.mtime, ti.uid, ti.gid, ti.uname, ti.gname = MTIME, 0, 0, "", ""
            if stat.S_ISLNK(st.st_mode):
                ti.type, ti.linkname, ti.mode = tarfile.SYMTYPE, os.readlink(path), 0o777
                t.addfile(ti)
            elif stat.S_ISDIR(st.st_mode):
                ti.type, ti.mode = tarfile.DIRTYPE, 0o755
                t.addfile(ti)
            elif stat.S_ISREG(st.st_mode):
                ti.size, ti.mode = st.st_size, (0o755 if st.st_mode & 0o111 and os.name != "nt" else 0o644)
                with open(path, "rb") as f:
                    t.addfile(ti, f)
            else:
                sys.exit("det-tar: %s is neither a file, a folder nor a link" % path)
        add(src, top)
        for p in entries(src):
            add(p, top + "/" + os.path.relpath(p, src).replace(os.sep, "/"))
    with open(out, "wb") as f:
        with gzip.GzipFile(fileobj=f, mode="wb", compresslevel=6, mtime=0, filename="") as g:
            g.write(raw.getvalue())
    print("%s  %s" % (hashlib.sha256(open(out, "rb").read()).hexdigest(), os.path.basename(out)))


def extract(archive, parent, top, want=None):
    parent = os.path.abspath(parent)
    stage = tempfile.mkdtemp(prefix=".det-tar-", dir=parent)
    try:
        with tarfile.open(archive, mode="r:gz") as t:
            members = t.getmembers()
            for m in members:
                n = m.name
                parts = n.split("/")
                if os.path.isabs(n) or n.startswith("\\") or ":" in parts[0] or ".." in parts or parts[0] != top:
                    sys.exit("det-tar: refusing %r (outside %s/)" % (n, top))
                if not (m.isreg() or m.isdir() or m.issym()):
                    sys.exit("det-tar: refusing %r (not a file, folder or symlink)" % n)
                if m.issym():
                    if os.path.isabs(m.linkname) or m.linkname.startswith("\\"):
                        sys.exit("det-tar: refusing link %r -> %r (absolute)" % (n, m.linkname))
                    target = os.path.normpath(os.path.join(os.path.dirname(n), m.linkname)).replace(os.sep, "/")
                    if target != top and not target.startswith(top + "/"):
                        sys.exit("det-tar: refusing link %r -> %r (outside %s/)" % (n, m.linkname, top))
            # Python's own guard as well, where it has one (3.12+).
            kw = {"filter": "data"} if hasattr(tarfile, "data_filter") else {}
            t.extractall(stage, members=members, **kw)
        if want is not None:
            got = tree_digest(os.path.join(stage, top))
            if got != want:
                sys.exit("det-tar: %s unpacks to digest %s, not the pinned %s" % (archive, got, want))
        dest = os.path.join(parent, top)
        if os.path.lexists(dest):
            shutil.rmtree(dest)
        os.replace(os.path.join(stage, top), dest)
    finally:
        shutil.rmtree(stage, ignore_errors=True)
    print("det-tar: %s unpacked into %s" % (archive, os.path.join(parent, top)))


def tree_digest(root, extra=""):
    h = hashlib.sha256()
    for p in entries(root):
        rel = os.path.relpath(p, root).replace(os.sep, "/")
        st = os.lstat(p)
        if stat.S_ISLNK(st.st_mode):
            h.update(b"L %s %s\n" % (rel.encode(), os.readlink(p).encode()))
        elif stat.S_ISDIR(st.st_mode):
            h.update(b"D %s\n" % rel.encode())
        else:
            with open(p, "rb") as f:
                c = hashlib.sha256(f.read()).hexdigest()
            x = 1 if (st.st_mode & 0o111 and os.name != "nt") else 0
            h.update(b"F %s %d %s\n" % (rel.encode(), x, c.encode()))
    h.update(b"X %s\n" % extra.encode())
    return h.hexdigest()


def main():
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "create":
        create(a[1], a[2])
    elif len(a) in (4, 5) and a[0] == "extract":
        extract(a[1], a[2], a[3], a[4] if len(a) == 5 else None)
    elif len(a) in (2, 3) and a[0] == "digest":
        print(tree_digest(a[1], a[2] if len(a) == 3 else ""))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
