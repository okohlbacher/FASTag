#!/usr/bin/env python3
"""Post-tag step of the 1.21 opt-in preregistrations (acceptance/1.22), shared. Standard library only. Added in r1h of
PREREG-extension-ppm-stop (2026-12-18).

The owner's PRIDE rule (2026-12-16, extended 2026-12-17): a committed script that reads an author's result or search
files before the freeze spends the PXD. So the reads that pick the runs (eligibility.py on the author tables, then
draw.py and runs_tsv.py) happen after the freeze tag, inside the frozen protocol: this script runs them once at the
tag, hashes what they read and wrote into postfreeze.sha256 (committed as a dated amendment), and run_lib.sh makes the
run INVALID unless `check` reproduces every output byte for byte.

usage: postfreeze.py write <option dir>              (once, on the node, in a checkout of the freeze tag)
       postfreeze.py check <option dir> <new dir>    (run_lib.sh, before any job; by hand too)

An option opts in with two lines of its run.sh, read here literally (run.sh is frozen, so they are too):
  OPTINS_POSTFREEZE_TAG=<tag>                                   e.g. prereg/extension-ppm-stop-1
  OPTINS_POSTFREEZE_ELIGIBILITY="<eligibility.py options>"      e.g. --analyzer FTMS --fragmentation any
Frozen at the tag (listed in FROZEN.sha256): run.sh, studies.tsv, planned.tsv, controls.tsv. At the tag runs.tsv
holds its header only; the outputs eligibility.tsv, drawn.tsv, runs.tsv and draw.log are written by `write`.

Author files. truth_kind msms: studies.tsv's truth is a fixed path <A>/msms.txt (A: the study's author directory),
and the files fetched from PRIDE after the tag (tables; archives unpacked) lie under <A>/files/. `write` places them
by a fixed rule: the one file named msms.txt under <A>/files/ is copied to <A>/msms.txt (none or several: the study
is unreadable, eligibility.py records it, and the draw takes the next reserve); parameters.txt from that file's
folder, else the one mqpar.xml under <A>/files/, is copied beside it (neither: no PSM FDR, rule (c) fails). Other
kinds (mzid, tabb) use studies.tsv's truth paths as they are ('{run}' per run); nothing is placed.

write refuses (exit 2; nothing placed or written) unless HEAD is the tag's commit, no tracked file differs from it,
every line of FROZEN.sha256 verifies and lists the four frozen inputs, no placed file exists yet in an author
directory, and no output exists (runs.tsv: no rows). Then placement, eligibility.py, draw.py and runs_tsv.py (each
as `python3 -I -B`), and last postfreeze.sha256: every file under each msms study's author directory (fetched and
placed), each existing truth file of the other kinds, and the four outputs, by absolute path, sorted, written
atomically. Exit 3, after writing, when fewer than 3 studies are drawn (not decidable: the owner is told before any
RAW is fetched).

check: the tag exists, HEAD descends from it, FROZEN.sha256 is byte for byte the tag's and verifies,
postfreeze.sha256 verifies and lists the four outputs, the placed files are the rule's copies, the author files are
exactly those postfreeze.sha256 lists (none added, none gone); then eligibility, draw and runs_tsv run again into
<new dir>, and each output must equal the recorded one byte for byte. Exit 0 and 'reproduced', else exit 1.
"""
import csv, hashlib, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUTS = ("eligibility.tsv", "drawn.tsv", "runs.tsv", "draw.log")
FROZEN_IN = ("run.sh", "studies.tsv", "planned.tsv", "controls.tsv")
PLACED = ("msms.txt", "parameters.txt", "mqpar.xml")
MIN_STUDIES = 3


class Refused(Exception):
    pass


def sha(path):
    h = hashlib.sha256()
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


def verified(path, what):
    """Every line of a sha256sum file holds. Returns the real paths it lists."""
    if not os.path.isfile(path):
        raise Refused(f"no {path}")
    listed, bad = set(), []
    with open(path) as f:
        for line in f:
            h, _, p = line.rstrip("\n").partition("  ")
            if not os.path.isfile(p) or sha(p) != h:
                bad.append(p)
            listed.add(os.path.realpath(p))
    if bad:
        raise Refused(f"{what}: {len(bad)} file(s) changed or missing, first {bad[0]}")
    return listed


def frozen_ok(opt):
    listed = verified(os.path.join(opt, "FROZEN.sha256"), "FROZEN.sha256")
    miss = [f for f in FROZEN_IN if os.path.realpath(os.path.join(opt, f)) not in listed]
    if miss:
        raise Refused(f"not frozen at the tag (not in FROZEN.sha256): {miss}")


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


def plan(st):
    """The placement rule for one msms study: (msms.txt source or None, parameter file source or None, message)."""
    a = os.path.dirname(st["truth"])
    fdir = os.path.join(a, "files")

    def find(name):
        return sorted(os.path.join(r, f) for r, _, fs in os.walk(fdir) for f in fs if f == name)

    rel = lambda p: os.path.relpath(p, a)
    ms = find("msms.txt")
    if len(ms) != 1:
        return None, None, f"{st['study']}: {len(ms)} msms.txt under files/ ({', '.join(map(rel, ms)) or '-'}): unreadable"
    par = os.path.join(os.path.dirname(ms[0]), "parameters.txt")
    if os.path.isfile(par):
        return ms[0], par, f"{st['study']}: {rel(ms[0])}, {rel(par)}"
    mq = find("mqpar.xml")
    if len(mq) == 1:
        return ms[0], mq[0], f"{st['study']}: {rel(ms[0])}, {rel(mq[0])} (no parameters.txt beside msms.txt)"
    return ms[0], None, f"{st['study']}: {rel(ms[0])}; no parameters.txt beside it, {len(mq)} mqpar.xml: no PSM FDR"


def targets(st, src, par):
    """{placed path: its source} of one msms study."""
    a = os.path.dirname(st["truth"])
    out = {st["truth"]: src} if src else {}
    if par:
        out[os.path.join(a, os.path.basename(par))] = par
    return out


def author_files(studies):
    """Every file under each msms study's author directory (fetched and placed); each existing truth file (an MGF
    after '|' too) of the runs of the other kinds."""
    out = set()
    for st in studies:
        if st["truth_kind"] == "msms":
            a = os.path.dirname(st["truth"])
            out |= {os.path.join(r, f) for r, _, fs in os.walk(a) for f in fs}
        else:
            for run in st["runs"].split(","):
                out |= {p for p in st["truth"].replace("{run}", run).split("|") if os.path.isfile(p)}
    return sorted(out)


def derive(opt, elig_args, out, notes):
    """eligibility.py, draw.py and runs_tsv.py into `out`, as the checklist ran them by hand before r1h; draw.log holds
    the placement notes and the scripts' messages. Returns the number of studies drawn."""
    def run(script, *args):
        p = subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, script), *args], capture_output=True,
                           text=True, cwd=out)
        if p.returncode:
            raise Refused(f"{script} exited {p.returncode}: {p.stderr.strip()[-600:]}")
        return p.stdout.rstrip("\n")

    o = lambda f: os.path.join(out, f)
    studies, planned, controls = (os.path.join(opt, f) for f in ("studies.tsv", "planned.tsv", "controls.tsv"))
    log = ["# placement (postfreeze.py)", *notes, f"# eligibility.py {' '.join(elig_args)}",
           run("eligibility.py", studies, o("eligibility.tsv"), *elig_args),
           "# draw.py", run("draw.py", o("eligibility.tsv"), planned, o("drawn.tsv"))]
    run("runs_tsv.py", studies, o("drawn.tsv"), controls, o("runs.tsv"))
    drawn = read_tsv(o("drawn.tsv"))
    n = len({r["study"] for r in drawn})
    log += ["# runs_tsv.py", f"runs.tsv: {len(drawn)} drawn runs of {n} studies, {len(read_tsv(controls))} controls"]
    if n < MIN_STUDIES:
        log.append(f"NOT DECIDABLE: {n} studies drawn, fewer than {MIN_STUDIES}: report to the owner before any RAW "
                   "is fetched")
    with open(o("draw.log"), "w") as f:
        f.write("\n".join(log) + "\n")
    return n


def write(opt):
    tag, elig = config(opt)
    head, tagc = git(opt, "rev-parse", "HEAD"), tag_commit(opt, tag)
    if head != tagc:
        raise Refused(f"HEAD {head[:12]} is not the tag {tag} ({tagc[:12]}): check out the tag")
    if git(opt, "status", "--porcelain", "--untracked-files=no"):
        raise Refused("tracked files differ from the tag (git status)")
    frozen_ok(opt)
    pf = os.path.join(opt, "postfreeze.sha256")
    for f in ("postfreeze.sha256",) + OUTS:
        p = os.path.join(opt, f)
        if f == "runs.tsv":
            if os.path.exists(p) and read_tsv(p):
                raise Refused(f"{p} has rows: the post-tag step writes it")
        elif os.path.lexists(p):
            raise Refused(f"{p} exists: the post-tag step runs once (move it away to redo a failed attempt)")
    studies = read_tsv(os.path.join(opt, "studies.tsv"))
    ms = msms_studies(studies)
    for st in ms:
        for f in PLACED:
            p = os.path.join(os.path.dirname(st["truth"]), f)
            if os.path.lexists(p):
                raise Refused(f"{p} exists: fetched files go under files/, the rule places them")
    placed, notes, tmp = [], [], None
    try:
        for st in ms:
            src, par, note = plan(st)
            notes.append(note)
            for dst, s in targets(st, src, par).items():
                shutil.copyfile(s, dst)
                placed.append(dst)
        tmp = tempfile.mkdtemp(prefix=".postfreeze-", dir=opt)
        n = derive(opt, elig, tmp, notes)
    except BaseException:
        for p in placed:
            os.unlink(p)
        if tmp:
            shutil.rmtree(tmp)
        raise
    outs = [os.path.join(opt, f) for f in OUTS]
    for f, p in zip(OUTS, outs):
        os.replace(os.path.join(tmp, f), p)
    os.rmdir(tmp)
    text = [f"{sha(p)}  {p}\n" for p in sorted(set(author_files(studies)) | set(outs))]
    fd, part = tempfile.mkstemp(prefix=".postfreeze-", suffix=".tmp", dir=opt)
    with os.fdopen(fd, "w") as f:
        f.writelines(text)
        f.flush()
        os.fsync(f.fileno())
    os.chmod(part, 0o644)
    os.rename(part, pf)
    print(f"{pf}: {len(text)} hashes; {n} studies drawn (draw.log)", file=sys.stderr)
    return 0 if n >= MIN_STUDIES else 3


def check(opt, out):
    if os.path.lexists(out):
        raise Refused(f"{out} exists: give a new directory")
    tag, elig = config(opt)
    tagc = tag_commit(opt, tag)
    try:
        git(opt, "merge-base", "--is-ancestor", tagc, "HEAD")
    except Refused:
        raise Refused(f"HEAD does not descend from the tag {tag}") from None
    with open(os.path.join(opt, "FROZEN.sha256"), "rb") as f:
        if f.read() != git(opt, "cat-file", "blob", f"{tagc}:{git(opt, 'rev-parse', '--show-prefix')}FROZEN.sha256",
                           raw=True):
            raise Refused(f"FROZEN.sha256 is not the one of the tag {tag}")
    frozen_ok(opt)
    listed = verified(os.path.join(opt, "postfreeze.sha256"), "postfreeze.sha256")
    outs = {os.path.realpath(os.path.join(opt, f)) for f in OUTS}
    if outs - listed:
        raise Refused(f"postfreeze.sha256 does not list {sorted(outs - listed)}")
    studies = read_tsv(os.path.join(opt, "studies.tsv"))
    notes = []
    for st in msms_studies(studies):
        src, par, note = plan(st)
        notes.append(note)
        want = targets(st, src, par)
        for f in PLACED:
            p = os.path.join(os.path.dirname(st["truth"]), f)
            if p in want:
                if not os.path.isfile(p) or sha(p) != sha(want[p]):
                    raise Refused(f"{p} is not the copy of {want[p]}")
            elif os.path.lexists(p):
                raise Refused(f"{p} was not placed by the rule")
    have = {os.path.realpath(p) for p in author_files(studies)}
    if have != listed - outs:
        raise Refused(f"author files differ from postfreeze.sha256: {len(have - listed)} not listed, "
                      f"{len(listed - outs - have)} gone")
    os.makedirs(out)
    derive(opt, elig, out, notes)
    diff = []
    for f in OUTS:
        with open(os.path.join(out, f), "rb") as a, open(os.path.join(opt, f), "rb") as b:
            if a.read() != b.read():
                diff.append(f)
    if diff:
        raise Refused(f"not reproduced: {diff} (the new ones are in {out})")
    print(f"reproduced: {', '.join(OUTS)} (tag {tag})")
    return 0


def main(argv):
    try:
        if len(argv) == 2 and argv[0] == "write":
            return write(os.path.abspath(argv[1]))
        if len(argv) == 3 and argv[0] == "check":
            return check(os.path.abspath(argv[1]), os.path.abspath(argv[2]))
    except Refused as e:
        print(f"postfreeze.py {argv[0]}: {e}", file=sys.stderr)
        return 2 if argv[0] == "write" else 1
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
