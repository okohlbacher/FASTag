#!/usr/bin/env python3
"""Post-tag step of the 1.21 opt-in preregistrations (acceptance/1.22), shared. Standard library only. Added in r1h of
PREREG-extension-ppm-stop (2026-12-18); r1i the same day after the codex, kimi and integrity reviews.

The owner's PRIDE rule (2026-12-16, extended 2026-12-17): a committed script that reads an author's result or search
files before the freeze spends the PXD. So the reads that pick the runs (eligibility.py on the author tables, then
draw.py and runs_tsv.py) happen after the freeze tag, inside the frozen protocol: this script runs them at the tag,
hashes what they read and wrote into postfreeze.sha256 (committed as a dated amendment), and run_lib.sh makes the run
INVALID unless `check` reproduces every output byte for byte from the committed amendment.

usage: postfreeze.py write <option dir>             (once, on the node, in a clean checkout of the freeze tag)
       postfreeze.py replace <option dir>           (after a RAW failure is appended to raw-failures.tsv)
       postfreeze.py raws <option dir>              (prints study, PRIDE file name, raw path of each held-out run)
       postfreeze.py check <option dir> <new dir>   (run_lib.sh, before any job; by hand too)

An option opts in with two lines of its run.sh, read here literally (run.sh is frozen, so they are too):
  OPTINS_POSTFREEZE_TAG=<tag>                                   e.g. prereg/extension-ppm-stop-1
  OPTINS_POSTFREEZE_ELIGIBILITY="<eligibility.py options>"      e.g. --analyzer FTMS --fragmentation any
Frozen at the tag (listed in FROZEN.sha256): run.sh, studies.tsv, planned.tsv, controls.tsv and sel/author-files.tsv
(fetchlist.py: each study's PRIDE file names, sizes and checksums). At the tag runs.tsv holds its header only; the
outputs eligibility.tsv, drawn.tsv, runs.tsv and draw.log are written here.

Author files (truth_kind msms). studies.tsv's truth is a fixed path <A>/msms.txt (A: the study's author directory;
every A of an option has the same parent, the author root). After the tag exactly the study's 'author' files of
sel/author-files.tsv are fetched into <A>/files/, flat, nothing else and nothing unpacked (§8 step 12). Acquisition:
write and check refuse (exit 2: an acquisition failure, not an ineligible study) unless files/ holds exactly those
names with PRIDE's sizes and checksums (md5, sha1 or sha256 by length) and no symbolic link lies under <A>. Unpacking
(write only): every archive under files/, and every archive found in what it unpacks (to depth 3), is unpacked into
<A>/unpacked/<its path>.d/ by the standard library: .zip, .tar, .tar.gz, .tgz, .tar.bz2, .tar.xz, .gz, .bz2, .xz.
An archive with a member that is absolute, climbs out ('..'), is a link or is named twice, or that the library
cannot read (e.g. Deflate64), is not unpacked; the error goes to <A>/unpacked/<its path>.error. .7z and .rar are not
unpacked (no unpacker in the standard library). Placement, from files/ and unpacked/: every file named msms.txt;
copies with the same bytes count as one, the first in path order is copied to <A>/msms.txt; two different ones, or
none: the study is unreadable (eligibility.py records it; the draw takes the next reserve). parameters.txt from the
folder of any of those copies, and the one mqpar.xml under files/ and unpacked/, are each copied beside it when their
copies agree (different copies: that file is not placed); maxquant_psm_fdr reads parameters.txt, then mqpar.xml
(neither placed, or neither says: rule (c) fails). Other kinds (mzid, tabb) use studies.tsv's truth paths as they
are ('{run}' per run); nothing is fetched, unpacked or placed.

write refuses (exit 2; nothing placed or written) unless HEAD is the tag's commit, no tracked file differs from it,
FROZEN.sha256 is the tag's and every line verifies and lists the five frozen inputs, no output and no
raw-failures.tsv exists (runs.tsv: no rows), no placed file and no unpacked/ exists in an author directory, and the
acquisition holds. From the acquisition check on, each attempt is a dated line in
<author root>/postfreeze-attempts-<option dir name>.log (appended, never rewritten; hashed): a second attempt, after
the outputs were moved away or in a fresh checkout, leaves a line there and so no longer matches the committed
postfreeze.sha256. A copy committed as <option dir>/postfreeze-attempts.log (the record) must equal it. Then unpacking, placement,
eligibility.py (with --raw-list sel/author-files.tsv: rule (e), the run's RAW is in PRIDE's file list), draw.py and
runs_tsv.py (each as `python3 -I -B`), and last postfreeze.sha256: every file under each msms study's author
directory (fetched, unpacked and placed), the attempts log, each existing truth file of the other kinds, and the four
outputs, by absolute path, sorted, written atomically. Exit codes after writing: 3 when fewer than 3 studies are
drawn (not decidable); 4 when eligibility removed 2 or more main studies (§11 Q5: the owner decides before any RAW is
fetched); else 0.

replace (r1i): a RAW of runs.tsv that cannot be fetched or read before any job is appended to <option dir>/
raw-failures.tsv (study, run, date, reason) by hand; then replace, in a checkout that descends from the tag with the
amendment of write committed, applies every row through draw.py --apply (the rule's wrap-around replacement) and
rewrites runs.tsv, draw.log and postfreeze.sha256 (which then lists raw-failures.tsv); eligibility.tsv and drawn.tsv
must come out unchanged. Exit codes as write (3 also when a study falls below 3 runs). Commit the result as a dated
amendment before the RAW hashes.

check: the tag exists, HEAD descends from it, FROZEN.sha256 is byte for byte the tag's and verifies,
postfreeze.sha256 verifies and lists the four outputs and the attempts log, the four outputs, postfreeze.sha256,
raw-failures.tsv, FROZEN-RAW.sha256 and postfreeze-attempts.log (each that exists; the last equal to the log under
the author root) are committed at HEAD byte for byte, the acquisition holds,
the placed files are the rule's copies, the author files are exactly those postfreeze.sha256 lists (none added, none
gone); then eligibility, draw (and raw-failures.tsv) and runs_tsv run again into <new dir>, and each output must
equal the recorded one byte for byte; fewer than 3 studies, or a study below 3 runs, is refused. Exit 0 and one line
'reproduced: ...' (with the §11 Q5 trigger when it fired), else exit 1.
"""
import bz2, csv, gzip, hashlib, lzma, os, re, shutil, socket, subprocess, sys, tarfile, tempfile, time, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUTS = ("eligibility.tsv", "drawn.tsv", "runs.tsv", "draw.log")
FROZEN_IN = ("run.sh", "studies.tsv", "planned.tsv", "controls.tsv", "sel/author-files.tsv")
PLACED = ("msms.txt", "parameters.txt", "mqpar.xml")
FAILURES = "raw-failures.tsv"
ATTEMPTS = "postfreeze-attempts.log"  # the committed copy; the log itself: <author root>/postfreeze-attempts-<opt>.log
MIN_STUDIES, MIN_RUNS, Q5_REMOVED = 3, 3, 2
ARCHIVES = ((".tar.gz", "tar"), (".tgz", "tar"), (".tar.bz2", "tar"), (".tar.xz", "tar"), (".tar", "tar"),
            (".zip", "zip"), (".gz", "gz"), (".bz2", "bz2"), (".xz", "xz"))
NO_UNPACKER = (".7z", ".rar")
MAX_DEPTH = 3


class Refused(Exception):
    pass


def sha(path, algo="sha256"):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def git(opt, *args, raw=False):
    p = subprocess.run(["git", "-C", opt, *args], capture_output=True)
    if p.returncode:
        err = p.stderr.decode(errors="replace").strip()
        raise Refused(f"git {' '.join(args)}: {err or 'exit ' + str(p.returncode)}")
    return p.stdout if raw else p.stdout.decode().strip()


def tag_commit(opt, tag):
    try:
        return git(opt, "rev-parse", "--verify", "-q", f"refs/tags/{tag}^{{commit}}")
    except Refused:
        raise Refused(f"no tag {tag} in this checkout") from None


def config(opt):
    """The tag and eligibility.py's options, from the option's run.sh."""
    with open(os.path.join(opt, "run.sh")) as f:
        text = f.read()
    tag = re.findall(r"^OPTINS_POSTFREEZE_TAG=(\S+)$", text, re.M)
    elig = re.findall(r'^OPTINS_POSTFREEZE_ELIGIBILITY="([^"$`\\]*)"$', text, re.M)
    if len(tag) != 1 or len(elig) != 1:
        raise Refused(f"{opt}/run.sh must set OPTINS_POSTFREEZE_TAG and OPTINS_POSTFREEZE_ELIGIBILITY once each")
    return tag[0], elig[0].split()


def verified(path, what, skip=()):
    """Every line of a sha256sum file holds (but those of the paths in `skip`). Returns the real paths it lists
    (`skip` left out)."""
    if not os.path.isfile(path):
        raise Refused(f"no {path}")
    listed, bad, skip = set(), [], {os.path.realpath(x) for x in skip}
    with open(path) as f:
        for line in f:
            h, _, p = line.rstrip("\n").partition("  ")
            if os.path.realpath(p) in skip:
                continue
            if not os.path.isfile(p) or sha(p) != h:
                bad.append(p)
            listed.add(os.path.realpath(p))
    if bad:
        raise Refused(f"{what}: {len(bad)} file(s) changed or missing, first {bad[0]}")
    return listed


def blob(opt, rev, name):
    """The bytes of <option dir>/<name> at `rev`, or None."""
    p = subprocess.run(["git", "-C", opt, "cat-file", "blob", f"{rev}:{git(opt, 'rev-parse', '--show-prefix')}{name}"],
                       capture_output=True)
    return p.stdout if p.returncode == 0 else None


def frozen_ok(opt, tagc):
    """FROZEN.sha256 is byte for byte the tag's, verifies and lists the frozen inputs."""
    p = os.path.join(opt, "FROZEN.sha256")
    tags = blob(opt, tagc, "FROZEN.sha256")
    if tags is None:
        raise Refused("the tag holds no FROZEN.sha256 (it must name the commit of §8 step 9)")
    if not os.path.isfile(p) or open(p, "rb").read() != tags:
        raise Refused("FROZEN.sha256 is not the one of the tag")
    listed = verified(os.path.join(opt, "FROZEN.sha256"), "FROZEN.sha256")
    miss = [f for f in FROZEN_IN if os.path.realpath(os.path.join(opt, f)) not in listed]
    if miss:
        raise Refused(f"not frozen at the tag (not in FROZEN.sha256): {miss}")


def committed(opt, names):
    """Each file of `names` exists and is byte for byte its blob at HEAD (the committed amendment)."""
    for f in names:
        p = os.path.join(opt, f)
        if not os.path.isfile(p):
            raise Refused(f"no {p}")
        with open(p, "rb") as fh:
            if fh.read() != blob(opt, "HEAD", f):
                raise Refused(f"{f} is not committed at HEAD as it is (commit the post-tag amendment first)")


def read_tsv(path):
    with open(path, newline="") as f:
        return list(csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"))


def msms_studies(studies):
    out = []
    for st in studies:
        if st["truth_kind"] != "msms":
            continue
        t = st["truth"]
        if not os.path.isabs(t) or os.path.basename(t) != "msms.txt" or "{run}" in t:
            raise Refused(f"{st['study']}: an msms truth must be an absolute <author dir>/msms.txt, not {t}")
        out.append(st)
    return out


def author_root(ms):
    roots = {os.path.dirname(os.path.dirname(st["truth"])) for st in ms}
    if len(roots) != 1:
        raise Refused(f"the author directories do not share one parent: {sorted(roots)}")
    return roots.pop()


def fetch_list(opt):
    """study -> {file: (bytes, checksum)} of the 'author' rows of sel/author-files.tsv."""
    out = {}
    with open(os.path.join(opt, "sel", "author-files.tsv"), newline="") as f:
        for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if r["kind"] == "author":
                out.setdefault(r["study"], {})[r["file"]] = (int(r["bytes"]), r["checksum"])
    return out


def acquired(st, want):
    """files/ holds exactly the study's fetch list, by name, size and PRIDE checksum; no link under <A>."""
    a = os.path.dirname(st["truth"])
    name = st["study"]
    if os.path.islink(a):
        raise Refused(f"acquisition, {name}: {a} is a symbolic link")
    for r, ds, fs in os.walk(a):
        for x in ds + fs:
            if os.path.islink(os.path.join(r, x)):
                raise Refused(f"acquisition, {name}: symbolic link {os.path.join(r, x)}")
    fdir = os.path.join(a, "files")
    have = sorted(os.listdir(fdir)) if os.path.isdir(fdir) else []
    sub = [x for x in have if not os.path.isfile(os.path.join(fdir, x))]
    if sub:
        raise Refused(f"acquisition, {name}: files/ must be flat, as fetched: {sub}")
    miss, extra = sorted(set(want) - set(have)), sorted(set(have) - set(want))
    if miss or extra:
        raise Refused(f"acquisition, {name}: files/ is not the fetch list (missing {miss or '-'}; "
                      f"not in sel/author-files.tsv {extra or '-'})")
    for x in have:
        p = os.path.join(fdir, x)
        size, ck = want[x]
        if os.path.getsize(p) != size:
            raise Refused(f"acquisition, {name}: {x} has {os.path.getsize(p)} bytes, PRIDE lists {size}")
        algo = {32: "md5", 40: "sha1", 64: "sha256"}.get(len(ck))
        if algo and sha(p, algo) != ck.lower():
            raise Refused(f"acquisition, {name}: {x} does not match PRIDE's {algo} checksum")


# ---- unpacking (write) and its record (write, check) ----
def archive(name):
    low = name.lower()
    for ext, kind in ARCHIVES:
        if low.endswith(ext):
            return kind, ext
    for ext in NO_UNPACKER:
        if low.endswith(ext):
            return None, ext
    return None, None


def depth(key):
    return key.count(".d/") + 1


def member_parts(name):
    parts = [x for x in re.split(r"[/\\]", name) if x not in ("", ".")]
    if not parts or name.startswith(("/", "\\")) or re.match(r"^[A-Za-z]:", name) or ".." in parts:
        raise ValueError(f"unsafe member {name!r}")
    return parts


def unpack_one(src, dst, kind, ext):
    os.makedirs(dst)
    seen = set()

    def out(name):
        p = os.path.join(dst, *member_parts(name))
        if p in seen:
            raise ValueError(f"member named twice: {name!r}")
        seen.add(p)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        return p

    if kind == "zip":
        with zipfile.ZipFile(src) as z:
            for i in z.infolist():
                if (i.external_attr >> 16) & 0o170000 == 0o120000:
                    raise ValueError(f"link member {i.filename!r}")
                if i.is_dir():
                    continue
                with z.open(i) as s, open(out(i.filename), "wb") as d:
                    shutil.copyfileobj(s, d)
    elif kind == "tar":
        with tarfile.open(src, "r:*") as t:
            for m in t.getmembers():
                if m.isdir():
                    continue
                if not m.isfile():
                    raise ValueError(f"member that is not a regular file: {m.name!r}")
                with t.extractfile(m) as s, open(out(m.name), "wb") as d:
                    shutil.copyfileobj(s, d)
    else:
        opener = {"gz": gzip.open, "bz2": bz2.open, "xz": lzma.open}[kind]
        with opener(src, "rb") as s, open(out(os.path.basename(src)[:-len(ext)]), "wb") as d:
            shutil.copyfileobj(s, d)


def archives_of(a):
    """(key, path) of every archive under files/ and unpacked/, in order: files/<n> -> n; unpacked/<x> -> x."""
    out = []
    for top in ("files", "unpacked"):
        base = os.path.join(a, top)
        for r, ds, fs in os.walk(base):
            ds.sort()
            for f in sorted(fs):
                if archive(f)[1]:
                    p = os.path.join(r, f)
                    out.append((os.path.relpath(p, base), p))
    return out


def unpack_all(a):
    """Unpack every archive of the study (write only), outermost first; nested ones to MAX_DEPTH."""
    u = os.path.join(a, "unpacked")
    os.makedirs(u)
    done = set()
    while True:
        todo = [(k, p) for k, p in archives_of(a) if k not in done]
        if not todo:
            return
        for key, p in todo:
            done.add(key)
            kind, ext = archive(os.path.basename(p))
            if kind is None or depth(key) > MAX_DEPTH:
                continue
            dst = os.path.join(u, key + ".d")
            try:
                unpack_one(p, dst, kind, ext)
            except Exception as e:  # noqa: BLE001  (any failure of the archive: recorded, the study goes on)
                shutil.rmtree(dst, ignore_errors=True)
                with open(os.path.join(u, key + ".error"), "w") as f:
                    f.write(f"{type(e).__name__}: {e}\n")


def archive_notes(st):
    """The unpacking record of one study, from what lies on disk (so check derives the same lines)."""
    a = os.path.dirname(st["truth"])
    u = os.path.join(a, "unpacked")
    out = []
    for key, p in archives_of(a):
        kind, ext = archive(os.path.basename(p))
        dst, err = os.path.join(u, key + ".d"), os.path.join(u, key + ".error")
        if kind is None:
            what = f"not unpacked (no unpacker for {ext})"
        elif depth(key) > MAX_DEPTH:
            what = f"not unpacked (nested deeper than {MAX_DEPTH})"
        elif os.path.isfile(err):
            what = f"not unpacked: {open(err).read().strip()}"
        elif os.path.isdir(dst):
            k = sum(len(fs) for _, _, fs in os.walk(dst))
            what = f"unpacked, {k} file{'' if k == 1 else 's'}"
        else:
            what = "not unpacked (no record)"
        out.append(f"{st['study']}: archive {key}: {what}")
    return out


def plan(st):
    """The placement rule for one msms study: ({placed path: source}, notes)."""
    a = os.path.dirname(st["truth"])
    name = st["study"]
    rel = lambda p: os.path.relpath(p, a)

    def found(fname):
        return sorted((os.path.join(r, f) for top in ("files", "unpacked")
                       for r, _, fs in os.walk(os.path.join(a, top)) for f in fs if f == fname), key=rel)

    def agree(paths):
        return len({sha(p) for p in paths})

    notes = archive_notes(st)
    ms = found("msms.txt")
    if agree(ms) != 1:
        notes.append(f"{name}: {len(ms)} msms.txt, {agree(ms)} different ({', '.join(map(rel, ms)) or '-'}): "
                     "unreadable")
        return {}, notes
    want = {os.path.join(a, "msms.txt"): ms[0]}
    line = f"{name}: msms.txt <- {rel(ms[0])}" + (f" ({len(ms)} identical copies)" if len(ms) > 1 else "")
    pars = [os.path.join(os.path.dirname(m), "parameters.txt") for m in ms]
    pars = [p for p in pars if os.path.isfile(p)]
    mq = found("mqpar.xml")
    for fname, cands, where in (("parameters.txt", pars, "beside msms.txt"), ("mqpar.xml", mq, "")):
        k = agree(cands)
        if k == 1:
            want[os.path.join(a, fname)] = cands[0]
            line += f"; {fname} <- {rel(cands[0])}"
        else:
            line += f"; {fname}: " + (f"none {where}".rstrip() if k == 0 else f"{k} different, none placed")
    if len(want) == 1:
        line += "; no parameter file: no PSM FDR (rule c fails)"
    notes.append(line)
    return want, notes


def author_files(studies):
    """Every file under each msms study's author directory; each existing truth file (an MGF after '|' too) of the
    runs of the other kinds."""
    out = set()
    for st in studies:
        if st["truth_kind"] == "msms":
            a = os.path.dirname(st["truth"])
            out |= {os.path.join(r, f) for r, _, fs in os.walk(a) for f in fs}
        else:
            for run in st["runs"].split(","):
                out |= {p for p in st["truth"].replace("{run}", run).split("|") if os.path.isfile(p)}
    return out


def derive(opt, elig_args, out, notes, failures=None):
    """eligibility.py, draw.py (and draw.py --apply with raw-failures.tsv) and runs_tsv.py into `out`; draw.log holds
    the placement notes and the scripts' messages. Returns (exit code 0/3/4, summary)."""
    def run(script, *args):
        p = subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, script), *args], capture_output=True,
                           text=True, cwd=out)
        if p.returncode:
            raise Refused(f"{script} exited {p.returncode}: {p.stderr.strip()[-600:]}")
        return p.stdout.rstrip("\n")

    o = lambda f: os.path.join(out, f)
    studies, planned, controls, fetch = (os.path.join(opt, f) for f in
                                         ("studies.tsv", "planned.tsv", "controls.tsv", "sel/author-files.tsv"))
    elig = [*elig_args, "--raw-list", fetch]
    log = ["# placement (postfreeze.py)", *notes, f"# eligibility.py {' '.join(elig_args)} --raw-list sel/author-files.tsv",
           run("eligibility.py", studies, o("eligibility.tsv"), *elig),
           "# draw.py", run("draw.py", o("eligibility.tsv"), planned, o("drawn.tsv"))]
    final = o("drawn.tsv")
    if failures:
        final = o(".final.tsv")
        log += [f"# draw.py --apply {FAILURES}", run("draw.py", "--apply", o("eligibility.tsv"), o("drawn.tsv"),
                                                      failures, final)]
    run("runs_tsv.py", studies, final, controls, o("runs.tsv"))
    rows = read_tsv(final)
    if failures:
        os.unlink(final)
    per = {}
    for r in rows:
        per[r["study"]] = per.get(r["study"], 0) + 1
    thin = sorted(s for s, k in per.items() if k < MIN_RUNS)
    drawn = {r["study"] for r in read_tsv(o("drawn.tsv"))}
    removed = [p["study"] for p in read_tsv(planned) if p["kind"] == "main" and p["study"] not in drawn]
    summary = f"{len(per)} studies drawn"
    log += ["# runs_tsv.py", f"runs.tsv: {len(rows)} held-out runs of {len(per)} studies, {len(read_tsv(controls))} "
            "controls"]
    if len(per) < MIN_STUDIES or thin:
        code = 3
        why = f"{len(per)} studies drawn, fewer than {MIN_STUDIES}" if len(per) < MIN_STUDIES else \
            f"below {MIN_RUNS} runs after RAW failures: {', '.join(thin)}"
        log.append(f"NOT DECIDABLE: {why}: report to the owner before any RAW is fetched")
        summary += f"; not decidable ({why})"
    elif len(removed) >= Q5_REMOVED:
        code = 4
        log.append(f"Q5 TRIGGER: eligibility removed {len(removed)} main studies ({', '.join(removed)}): stop; the "
                   "owner decides (section 11 Q5) before any RAW is fetched")
        summary += f"; Q5 trigger: {len(removed)} main studies removed ({', '.join(removed)})"
    else:
        code = 0
    with open(o("draw.log"), "w") as f:
        f.write("\n".join(log) + "\n")
    return code, summary


class Attempts:
    """<author root>/postfreeze-attempts.log: one dated line per attempt and per outcome, appended."""
    def __init__(self, path, cmd, head):
        self.path, self.cmd, self.head = path, cmd, head

    def note(self, what):
        if not self.path:
            return
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        with open(self.path, "a") as f:
            f.write(f"{time.strftime('%Y-%m-%d %H:%M:%S %z')} {socket.gethostname()} {self.cmd} HEAD {self.head[:12]}: "
                    f"{what}\n")
            f.flush()
            os.fsync(f.fileno())


def write_hashes(opt, paths):
    pf = os.path.join(opt, "postfreeze.sha256")
    text = [f"{sha(p)}  {p}\n" for p in sorted(set(paths))]
    fd, part = tempfile.mkstemp(prefix=".postfreeze-", suffix=".tmp", dir=opt)
    with os.fdopen(fd, "w") as f:
        f.writelines(text)
        f.flush()
        os.fsync(f.fileno())
    os.chmod(part, 0o644)
    os.replace(part, pf)
    return pf, len(text)


def setup(opt):
    """The tag, eligibility options, studies, msms studies and the attempts log path."""
    tag, elig = config(opt)
    tagc = tag_commit(opt, tag)
    studies = read_tsv(os.path.join(opt, "studies.tsv"))
    ms = msms_studies(studies)
    log = os.path.join(author_root(ms), f"postfreeze-attempts-{os.path.basename(opt)}.log") if ms else ""
    return tag, tagc, elig, studies, ms, log


def placed_ok(ms):
    """Each placed file is the rule's copy; returns the placement notes."""
    notes = []
    for st in ms:
        want, n = plan(st)
        notes += n
        for f in PLACED:
            p = os.path.join(os.path.dirname(st["truth"]), f)
            if p in want:
                if not os.path.isfile(p) or sha(p) != sha(want[p]):
                    raise Refused(f"{p} is not the copy of {want[p]}")
            elif os.path.lexists(p):
                raise Refused(f"{p} was not placed by the rule")
    return notes


def write(opt):
    tag, tagc, elig, studies, ms, logp = setup(opt)
    head = git(opt, "rev-parse", "HEAD")
    if head != tagc:
        raise Refused(f"HEAD {head[:12]} is not the tag {tag} ({tagc[:12]}): check out the tag")
    if git(opt, "status", "--porcelain", "--untracked-files=no"):
        raise Refused("tracked files differ from the tag (git status)")
    frozen_ok(opt, tagc)
    for f in ("postfreeze.sha256", FAILURES) + OUTS:
        p = os.path.join(opt, f)
        if f == "runs.tsv":
            if os.path.exists(p) and read_tsv(p):
                raise Refused(f"{p} has rows: the post-tag step writes it")
        elif os.path.lexists(p):
            raise Refused(f"{p} exists: the post-tag step runs once (a repeat is an amendment, §8 step 13)")
    for st in ms:
        a = os.path.dirname(st["truth"])
        for f in PLACED + ("unpacked",):
            if os.path.lexists(os.path.join(a, f)):
                raise Refused(f"{os.path.join(a, f)} exists: fetched files go under files/, the rule unpacks and "
                              "places them")
    log = Attempts(logp, "write", head)
    log.note("start")
    made, tmp = [], None
    try:
        want = fetch_list(opt)
        for st in ms:
            acquired(st, want.get(st["study"], {}))
        notes = []
        for st in ms:
            a = os.path.dirname(st["truth"])
            made.append(os.path.join(a, "unpacked"))
            unpack_all(a)
            targets, n = plan(st)
            notes += n
            for dst, src in targets.items():
                shutil.copyfile(src, dst)
                made.append(dst)
        tmp = tempfile.mkdtemp(prefix=".postfreeze-", dir=opt)
        code, summary = derive(opt, elig, tmp, notes)
    except BaseException as e:
        for p in made:
            if os.path.isdir(p):
                shutil.rmtree(p)
            elif os.path.lexists(p):
                os.unlink(p)
        if tmp:
            shutil.rmtree(tmp)
        log.note(f"refused, nothing kept: {e}")
        raise
    outs = [os.path.join(opt, f) for f in OUTS]
    for f, p in zip(OUTS, outs):
        os.replace(os.path.join(tmp, f), p)
    os.rmdir(tmp)
    log.note(f"done, exit {code}: {summary}")
    pf, n = write_hashes(opt, author_files(studies) | set(outs) | ({logp} if logp else set()))
    print(f"{pf}: {n} hashes; {summary} (draw.log)", file=sys.stderr)
    return code


def descends(opt, tag, tagc):
    try:
        git(opt, "merge-base", "--is-ancestor", tagc, "HEAD")
    except Refused:
        raise Refused(f"HEAD does not descend from the tag {tag}") from None


def recorded(opt, studies, ms, logp, failures, grown=None):
    """postfreeze.sha256 verifies, lists the outputs and the log (and raw-failures.tsv when it exists), the acquisition
    holds, the placed files are the rule's, and the author files are exactly the rest. `grown` (replace): the path of
    raw-failures.tsv, which may be new or longer than the hashes say. Returns the placement notes."""
    pf = os.path.join(opt, "postfreeze.sha256")
    listed = verified(pf, "postfreeze.sha256", skip=(grown,) if grown else ())
    outs = {os.path.realpath(os.path.join(opt, f)) for f in OUTS}
    extra = {os.path.realpath(logp)} if logp else set()
    if failures:
        extra.add(os.path.realpath(failures))
    if (outs | extra) - listed:
        raise Refused(f"postfreeze.sha256 does not list {sorted((outs | extra) - listed)}")
    want = fetch_list(opt)
    for st in ms:
        acquired(st, want.get(st["study"], {}))
    notes = placed_ok(ms)
    have = {os.path.realpath(p) for p in author_files(studies)}
    rest = listed - outs - extra
    if have != rest:
        raise Refused(f"author files differ from postfreeze.sha256: {len(have - rest)} not listed, "
                      f"{len(rest - have)} gone")
    return notes


def replace(opt):
    tag, tagc, elig, studies, ms, logp = setup(opt)
    head = git(opt, "rev-parse", "HEAD")
    descends(opt, tag, tagc)
    frozen_ok(opt, tagc)
    fp = os.path.join(opt, FAILURES)
    if not os.path.isfile(fp):
        raise Refused(f"no {fp}: append the failed RAW (study, run, date, reason) first")
    committed(opt, OUTS + ("postfreeze.sha256",))
    old = blob(opt, "HEAD", FAILURES)
    if old is not None and not open(fp, "rb").read().startswith(old):
        raise Refused(f"{FAILURES} is append-only: its committed rows changed")
    notes = recorded(opt, studies, ms, logp, None, grown=fp)
    log = Attempts(logp, "replace", head)
    log.note(f"start ({len(read_tsv(fp))} rows in {FAILURES})")
    tmp = tempfile.mkdtemp(prefix=".postfreeze-", dir=opt)
    try:
        code, summary = derive(opt, elig, tmp, notes, fp)
        for f in ("eligibility.tsv", "drawn.tsv"):
            with open(os.path.join(tmp, f), "rb") as a, open(os.path.join(opt, f), "rb") as b:
                if a.read() != b.read():
                    raise Refused(f"{f} does not reproduce: the post-tag step's inputs changed")
    except BaseException as e:
        shutil.rmtree(tmp)
        log.note(f"refused, nothing kept: {e}")
        raise
    for f in ("runs.tsv", "draw.log"):
        os.replace(os.path.join(tmp, f), os.path.join(opt, f))
    shutil.rmtree(tmp)
    log.note(f"done, exit {code}: {summary}")
    outs = {os.path.join(opt, f) for f in OUTS}
    pf, n = write_hashes(opt, author_files(studies) | outs | {fp} | ({logp} if logp else set()))
    print(f"{pf}: {n} hashes; {summary} (draw.log)", file=sys.stderr)
    return code


def raws(opt):
    """study, PRIDE file name and raw path of every held-out run of runs.tsv (§8 step 15)."""
    names = {}
    with open(os.path.join(opt, "sel", "author-files.tsv"), newline="") as f:
        for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
            if r["kind"] == "raw" and r["file"].lower().endswith(".raw"):
                names[(r["study"], r["file"][:-4])] = r["file"]
    print("study\tfile\traw")
    for r in read_tsv(os.path.join(opt, "runs.tsv")):
        if r["role"] != "heldout":
            continue
        n = names.get((r["study"], r["run"]))
        if not n:
            raise Refused(f"{r['study']} {r['run']}: no RAW of that name in sel/author-files.tsv")
        print(f"{r['study']}\t{n}\t{r['raw']}")
    return 0


def check(opt, out):
    if os.path.lexists(out):
        raise Refused(f"{out} exists: give a new directory")
    tag, tagc, elig, studies, ms, logp = setup(opt)
    descends(opt, tag, tagc)
    frozen_ok(opt, tagc)
    fp = os.path.join(opt, FAILURES)
    failures = fp if os.path.exists(fp) else None
    committed(opt, OUTS + ("postfreeze.sha256",) + ((FAILURES,) if failures else ()) +
              tuple(f for f in ("FROZEN-RAW.sha256", ATTEMPTS) if os.path.exists(os.path.join(opt, f))))
    copy = os.path.join(opt, ATTEMPTS)
    if os.path.exists(copy) and (not logp or not os.path.isfile(logp) or
                                 open(copy, "rb").read() != open(logp, "rb").read()):
        raise Refused(f"{ATTEMPTS} is not the copy of {logp or 'the attempts log'}")
    notes = recorded(opt, studies, ms, logp, failures)
    os.makedirs(out)
    code, summary = derive(opt, elig, out, notes, failures)
    diff = []
    for f in OUTS:
        with open(os.path.join(out, f), "rb") as a, open(os.path.join(opt, f), "rb") as b:
            if a.read() != b.read():
                diff.append(f)
    if diff:
        raise Refused(f"not reproduced: {diff} (the new ones are in {out})")
    if code == 3:
        raise Refused(f"reproduced, but not decidable: {summary}")
    print(f"reproduced: {', '.join(OUTS)} (tag {tag}; HEAD {git(opt, 'rev-parse', 'HEAD')[:12]}); {summary}")
    return 0


def main(argv):
    cmds = {"write": (2, write), "replace": (2, replace), "raws": (2, raws), "check": (3, check)}
    if argv and argv[0] in cmds and len(argv) == cmds[argv[0]][0]:
        try:
            return cmds[argv[0]][1](*(os.path.abspath(a) for a in argv[1:]))
        except Refused as e:
            print(f"postfreeze.py {argv[0]}: {e}", file=sys.stderr)
            return 1 if argv[0] == "check" else 2
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
