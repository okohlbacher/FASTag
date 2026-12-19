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
      Unpacks, by hand, into an empty staging folder under PARENT; refuses any
      member outside TOP/ (absolute, "..", backslashes, drive letters,
      devices, hard links, duplicates, symlinks that resolve outside TOP,
      a folder that resolves outside the staging folder: checked before
      anything is created), more than DET_TAR_MAX_MEMBERS members or DET_TAR_MAX_BYTES of content
      (200000, 8 GiB) and, given DIGEST, a tree whose digest (below) is not
      DIGEST; only then moves the tree into PARENT/TOP.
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


MAX_MEMBERS = int(os.environ.get("DET_TAR_MAX_MEMBERS", "200000"))
MAX_BYTES = int(os.environ.get("DET_TAR_MAX_BYTES", str(8 << 30)))


def _bad(n):
    """A member name or link target that is not a plain relative POSIX path."""
    return (not n or n.startswith("/") or "\\" in n or ":" in n or "\0" in n
            or any(p in ("", ".", "..") for p in n.split("/")))


def extract(archive, parent, top, want=None):
    """Unpacks by hand (no extractall, no reliance on tarfile's filters, which
    older Pythons lack): every member checked before it is written, at most
    MAX_MEMBERS members and MAX_BYTES of file content, each path resolved
    inside the staging folder."""
    parent = os.path.abspath(parent)
    stage = tempfile.mkdtemp(prefix=".det-tar-", dir=parent)
    real_stage = os.path.realpath(stage)
    try:
        count = total = 0
        with tarfile.open(archive, mode="r:gz") as t:
            for m in t:
                count += 1
                if count > MAX_MEMBERS:
                    sys.exit("det-tar: more than %d members" % MAX_MEMBERS)
                n = m.name.rstrip("/") if m.isdir() else m.name
                parts = n.split("/")
                if _bad(n) or parts[0] != top:
                    sys.exit("det-tar: refusing %r (outside %s/)" % (m.name, top))
                if not (m.isreg() or m.isdir() or m.issym()):
                    sys.exit("det-tar: refusing %r (not a file, folder or symlink)" % n)
                dest = os.path.join(stage, *parts)
                pdir = os.path.dirname(dest)
                # Resolved BEFORE anything is created (review finding 24): a
                # link earlier in the archive can point a folder outside the
                # staging folder, and makedirs would create it there. The
                # missing tail of the path holds no link and no "..", so
                # realpath already says where makedirs would write.
                rp = os.path.realpath(dest if m.isdir() else pdir)
                if rp != real_stage and not rp.startswith(real_stage + os.sep):
                    sys.exit("det-tar: refusing %r (its folder resolves outside the staging folder)" % n)
                if m.isdir():
                    os.makedirs(dest, exist_ok=True)
                    continue
                os.makedirs(pdir, exist_ok=True)
                if os.path.lexists(dest):
                    sys.exit("det-tar: refusing %r (a second member of that name)" % n)
                if m.issym():
                    ln = m.linkname
                    if not ln or ln.startswith("/") or "\\" in ln or ":" in ln:
                        sys.exit("det-tar: refusing link %r -> %r (absolute or not POSIX)" % (n, ln))
                    target = os.path.normpath(os.path.join(os.path.dirname(n), ln)).replace(os.sep, "/")
                    if target != top and not target.startswith(top + "/"):
                        sys.exit("det-tar: refusing link %r -> %r (outside %s/)" % (n, ln, top))
                    os.symlink(ln, dest)
                    continue
                total += m.size
                if total > MAX_BYTES:
                    sys.exit("det-tar: more than %d bytes unpacked" % MAX_BYTES)
                src = t.extractfile(m)
                with open(dest, "xb") as f:
                    shutil.copyfileobj(src, f, 1 << 20)
                if os.name != "nt":
                    os.chmod(dest, 0o755 if m.mode & 0o111 else 0o644)
        if not os.path.isdir(os.path.join(stage, top)):
            sys.exit("det-tar: %s has no %s/" % (archive, top))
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
