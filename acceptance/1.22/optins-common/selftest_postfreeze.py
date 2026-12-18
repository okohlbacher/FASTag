#!/usr/bin/env python3
"""Self-check of the post-tag step (postfreeze.py) and of run_lib.sh's two opt-ins (acceptance/1.22; r1h of
PREREG-extension-ppm-stop, 2026-12-18). Standard library, git and bash. Synthetic data only: no held-out or
development file is read.

usage: python3 -I -B selftest_postfreeze.py      (exit 0 and 'ok N checks', else each failure and exit 1)

In a temporary directory: a git repository with a copy of optins-common/ and a synthetic option (a stand-in run.sh
with the opt-ins that stops after run_lib.sh's checks, studies.tsv, planned.tsv, controls.tsv, a header-only
runs.tsv), synthetic MaxQuant author files, a fake FASTag bundle with a dotnet/ folder, FROZEN.sha256 (freeze.py
write with controls.tsv as the manifest and --studies), a commit and an annotated tag. Then:
 1. write is refused before the tag, with a modified tracked file, with a changed frozen file and with a msms.txt
    placed by hand;
 2. write at the tag: placement by the rule (a study with two msms.txt is unreadable and the first reserve takes its
    place; one study takes mqpar.xml from another folder), eligibility (a run below 300 scans is out), draw,
    runs.tsv, postfreeze.sha256 (every author file and the four outputs); a second write is refused (runs.tsv
    changed; and with runs.tsv reset, postfreeze.sha256 exists);
 3. after an amendment commit: write is refused (HEAD is not the tag); check reproduces; it fails for a changed
    author file, a file placed outside the rule, a fetched file added, a forged output with its hash updated, and a
    FROZEN.sha256 other than the tag's;
 4. run_lib.sh: the checks pass; INVALID for a changed author file, a manifest other than the post-tag one and an
    unlisted file in the bundle's dotnet/; without the opt-ins (the default, unchanged) a manifest outside
    FROZEN.sha256 is INVALID as before; a development dry run uses the bundle's dotnet/, and is INVALID without one;
 5. fewer than three studies drawn: write exits 3 with everything written.
Without /dev/shm (macOS) the copy of run_lib.sh points OPENMS_TMPDIR into the test directory; nothing else differs.
"""
import csv, hashlib, os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
fails, n = [], 0
ENV = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1", GIT_AUTHOR_NAME="selftest",
           GIT_AUTHOR_EMAIL="selftest@invalid", GIT_COMMITTER_NAME="selftest", GIT_COMMITTER_EMAIL="selftest@invalid")
ELIG = "--analyzer FTMS --fragmentation any"


def check(what, got, want):
    global n
    n += 1
    if got != want:
        fails.append(f"{what}: got {got!r}, want {want!r}")


def put(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


def tsv(path, cols, rows):
    put(path, "\t".join(cols) + "\n" + "".join("\t".join(map(str, r)) + "\n" for r in rows))


def read(path):
    with open(path) as f:
        return list(csv.DictReader(f, delimiter="\t"))


def sh(cmd, cwd, ok=True):
    if cmd[0] == "git":  # no signing, whatever the node's git config says (GIT_CONFIG_GLOBAL needs git 2.32)
        cmd = ["git", "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false", "-c", "core.hooksPath=/dev/null", *cmd[1:]]
    p = subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True, text=True)
    if ok and p.returncode:
        raise SystemExit(f"selftest setup failed: {cmd}: {p.stderr}")
    return p


def msms(path, runs):
    rows = [f"{run}\t{s}\tPEPTIDE{'K' * (s % 5 + 1)}\t\tP12345\tFTMS\tHCD"
            for run, scans in runs.items() for s in range(1, scans + 1)]
    put(path, "Raw file\tScan number\tSequence\tReverse\tProteins\tMass analyzer\tFragmentation\n" +
        "\n".join(rows) + "\n")


def option(A, P, name, tag, studies, planned):
    """A synthetic option: run.sh (stand-in), score.py, studies.tsv, planned.tsv, controls.tsv, runs.tsv."""
    o = os.path.join(A, name)
    put(os.path.join(o, "run.sh"), f"""#!/bin/bash
# selftest stand-in: the opt-ins, run_lib.sh's checks, then stop (no job).
HERE=$(cd "$(dirname "$0")" && pwd)
OPTINS_POSTFREEZE_TAG={tag}
OPTINS_POSTFREEZE_ELIGIBILITY="{ELIG}"
OPTINS_DOTNET_BUNDLED=1
if [ "${{SELFTEST_DEFAULT:-}}" = 1 ]; then unset OPTINS_POSTFREEZE_TAG OPTINS_DOTNET_BUNDLED; fi
. "$HERE/../optins-common/run_lib.sh"
echo "checks passed; DOTNET_ROOT=$DOTNET_ROOT" >> "$ST"
""", 0o755)
    put(os.path.join(o, "score.py"), "print('stand-in')\n")
    prot = f"{P}/proteomes/UP000005640_9606.fasta"
    tsv(os.path.join(o, "studies.tsv"), ["study", "truth_kind", "truth", "runs", "raw", "taxids", "proteome"],
        [(s, "msms", f"{P}/author/{s}/msms.txt", "*", f"{P}/raw/{s}/{{run}}.raw", 9605, prot) for s in studies])
    tsv(os.path.join(o, "planned.tsv"), ["study", "planned", "kind", "order"], planned)
    tsv(os.path.join(o, "controls.tsv"), ["run", "study", "raw", "truth_kind", "truth", "taxids", "proteome"],
        [("CT1", "C2", f"{P}/raw/CT/CT1.raw", "tabb", f"{os.path.dirname(P)}/mirror/CT1.psms.tsv.gz", 9605, prot)])
    tsv(os.path.join(o, "runs.tsv"), ["run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome"], [])
    return o


def freeze_and_tag(A, bundle, name, tag):
    sh([sys.executable, "-I", "-B", "optins-common/freeze.py", "write", name, f"{name}/controls.tsv", bundle,
        "--studies", f"{name}/studies.tsv", "--out", f"{name}/FROZEN.sha256", "--extra", f"{name}/planned.tsv"], A)
    sh(["git", "add", "-A"], A)
    sh(["git", "commit", "-q", "-m", f"freeze {name}"], A)
    sh(["git", "tag", "-a", tag, "-m", tag], A)


def pf(A, *args):
    return sh([sys.executable, "-I", "-B", "optins-common/postfreeze.py", *args], A, ok=False)


def run_lib(A, root, case, runs="optx/runs.tsv", script="optx/run.sh", binary=None, **env):
    w = os.path.join(root, "w", case)
    os.makedirs(os.path.dirname(w), exist_ok=True)
    binary = binary or os.path.join(root, "bundle", "FASTag", "FASTag")
    p = subprocess.run(["bash", script, binary, runs, w], cwd=A,
                       env=dict(ENV, **env), capture_output=True, text=True)
    st = open(os.path.join(w, "STATUS")).read() if os.path.exists(os.path.join(w, "STATUS")) else p.stderr
    return p.returncode, st


def slurp(path):
    return open(path).read() if os.path.exists(path) else ""


def invalid(st):
    return [l for l in st.splitlines() if l.startswith("INVALID")]


def restore(path, data):
    with open(path, "wb") as f:
        f.write(data)


root = os.path.realpath(tempfile.mkdtemp(prefix="selftest-postfreeze-"))
try:
    repo, P = os.path.join(root, "repo"), os.path.join(root, "P")
    A = os.path.join(repo, "acceptance", "1.22")
    common = os.path.join(A, "optins-common")
    os.makedirs(common)
    for f in os.listdir(HERE):
        if f.endswith((".py", ".sh")):
            shutil.copy(os.path.join(HERE, f), common)
    if not os.path.isdir("/dev/shm"):
        lib = os.path.join(common, "run_lib.sh")
        text = open(lib).read()
        assert text.count("/dev/shm/$USER-tmp") == 1
        put(lib, text.replace("/dev/shm/$USER-tmp", f"{root}/shm/$USER-tmp"))
    # The fake bundle: launcher, binary, a library link, a dotnet/ runtime.
    B = os.path.join(root, "bundle", "FASTag")
    put(os.path.join(B, "FASTag"), "#!/bin/sh\necho 'FASTag 0.0.0-selftest'\n", 0o755)
    put(os.path.join(B, "FASTag.bin"), "binary\n")
    put(os.path.join(B, "lib", "libx.so.1"), "lib\n")
    os.symlink("libx.so.1", os.path.join(B, "lib", "libx.so"))
    put(os.path.join(B, "dotnet", "host", "fxr", "8.0.34", "libhostfxr.so"), "hostfxr\n")
    put(os.path.join(B, "dotnet", "shared", "Microsoft.NETCore.App", "8.0.34", "System.Private.CoreLib.dll"), "clr\n")
    put(os.path.join(P, "proteomes", "UP000005640_9606.fasta"), ">sp|P12345|X\nPEPTIDEK\n")
    put(os.path.join(root, "mirror", "CT1.psms.tsv.gz"), "stand-in\n")
    # Author files (as fetched, under files/): SA readable; SB two msms.txt; SC mqpar.xml elsewhere and one run below
    # 300 scans; RA readable (reserve 1); RB nothing fetched (reserve 2).
    au = lambda s, *p: os.path.join(P, "author", s, "files", *p)
    msms(au("SA", "txt", "msms.txt"), {f"SA_r{i}": 320 for i in range(1, 6)})
    put(au("SA", "txt", "parameters.txt"), "Version\t2.4\nPSM FDR\t0.01\n")
    msms(au("SB", "a", "msms.txt"), {"SB_r1": 320}); msms(au("SB", "b", "msms.txt"), {"SB_r1": 320})
    msms(au("SC", "combined", "txt", "msms.txt"), {"SC_r1": 320, "SC_r2": 320, "SC_r3": 320, "SC_r4": 200})
    put(au("SC", "mqpar.xml"), "<MaxQuantParams><psmFdr>0.01</psmFdr></MaxQuantParams>\n")
    msms(au("RA", "msms.txt"), {f"RA_r{i}": 330 for i in range(1, 5)})
    put(au("RA", "parameters.txt"), "PSM FDR\t0.01\n")
    sh(["git", "init", "-q"], repo)
    T = "prereg/selftest-x-1"
    o = option(A, P, "optx", T, ["SA", "SB", "SC", "RA", "RB"],
               [("SA", 4, "main", 0), ("SB", 4, "main", 0), ("SC", 4, "main", 0), ("RA", 4, "reserve", 1),
                ("RB", 4, "reserve", 2)])
    sh([sys.executable, "-I", "-B", "optins-common/freeze.py", "write", "optx", "optx/controls.tsv", B, "--studies",
        "optx/studies.tsv", "--out", "optx/FROZEN.sha256", "--extra", "optx/planned.tsv"], A)
    fz = {l[66:] for l in open(os.path.join(o, "FROZEN.sha256")).read().splitlines()}
    check("FROZEN.sha256 holds studies.tsv, its proteome, controls' truth, dotnet",
          all(p in fz for p in (f"{o}/studies.tsv", f"{P}/proteomes/UP000005640_9606.fasta",
                                f"{root}/mirror/CT1.psms.tsv.gz", f"{B}/dotnet/host/fxr/8.0.34/libhostfxr.so",
                                f"{o}/run.sh", f"{common}/postfreeze.py")), True)
    check("FROZEN.sha256 holds no author file and no runs.tsv",
          [p for p in fz if "/author/" in p or p.endswith("runs.tsv")], [])
    sh(["git", "add", "-A"], A)
    sh(["git", "commit", "-q", "-m", "freeze optx"], A)

    # 1. Refusals.
    p = pf(A, "write", "optx")
    check("write before the tag", (p.returncode, f"no tag {T}" in p.stderr), (2, True))
    sh(["git", "tag", "-a", T, "-m", T], A)
    with open(os.path.join(o, "planned.tsv"), "a") as f:
        f.write("# edit\n")
    p = pf(A, "write", "optx")
    check("write with a modified tracked file", (p.returncode, "tracked files differ" in p.stderr), (2, True))
    sh(["git", "checkout", "-q", "--", "optx/planned.tsv"], A)
    binp = os.path.join(B, "FASTag.bin")
    restore(binp, b"binary changed\n")
    p = pf(A, "write", "optx")
    check("write with a changed frozen file", (p.returncode, "FROZEN.sha256: 1 file(s) changed" in p.stderr), (2, True))
    restore(binp, b"binary\n")
    put(os.path.join(P, "author", "SA", "msms.txt"), "by hand\n")
    p = pf(A, "write", "optx")
    check("write with a hand-placed msms.txt", (p.returncode, "the rule places them" in p.stderr), (2, True))
    os.unlink(os.path.join(P, "author", "SA", "msms.txt"))
    check("refusals leave no output", [f for f in ("eligibility.tsv", "drawn.tsv", "draw.log", "postfreeze.sha256")
                                       if os.path.exists(os.path.join(o, f))], [])

    # 2. The post-tag step at the tag.
    p = pf(A, "write", "optx")
    check("write at the tag", (p.returncode, p.stderr.strip().endswith("3 studies drawn (draw.log)")), (0, True))
    log = slurp(os.path.join(o, "draw.log"))
    check("placement notes", [l for l in log.splitlines() if l.startswith(("SA:", "SB:", "SC:", "RA:", "RB:"))][:5],
          ["SA: files/txt/msms.txt, files/txt/parameters.txt",
           "SB: 2 msms.txt under files/ (files/a/msms.txt, files/b/msms.txt): unreadable",
           "SC: files/combined/txt/msms.txt, files/mqpar.xml (no parameters.txt beside msms.txt)",
           "RA: files/msms.txt, files/parameters.txt",
           "RB: 0 msms.txt under files/ (-): unreadable"])
    if p.returncode:
        raise SystemExit(f"FAIL write at the tag: {p.stderr}")
    el = {(r["study"], r["run"]): r for r in read(os.path.join(o, "eligibility.tsv"))}
    check("unreadable study: one ineligible row", (el[("SB", "*")]["eligible"], el[("SB", "*")]["reason"],
                                                    el[("SB", "*")]["error"].startswith("study unreadable")),
          ("0", "a,b,c,d", True))
    check("run below 300 scans", (el[("SC", "SC_r4")]["eligible"], el[("SC", "SC_r4")]["reason"]), ("0", "b"))
    check("mqpar.xml read", el[("SC", "SC_r1")]["psm_fdr"], "0.01")
    check("drawn", [(r["study"], r["run"]) for r in read(os.path.join(o, "drawn.tsv"))],
          [("SA", "SA_r1"), ("SA", "SA_r2"), ("SA", "SA_r4"), ("SA", "SA_r5"), ("RA", "RA_r1"), ("RA", "RA_r2"),
           ("RA", "RA_r3"), ("RA", "RA_r4"), ("SC", "SC_r1"), ("SC", "SC_r2"), ("SC", "SC_r3")])
    runs = read(os.path.join(o, "runs.tsv"))
    check("runs.tsv", (len(runs), runs[0]["raw"], runs[0]["truth"], runs[-1]["role"]),
          (12, f"{P}/raw/SA/SA_r1.raw", f"{P}/author/SA/msms.txt", "control"))
    pl = [l[66:] for l in open(os.path.join(o, "postfreeze.sha256")).read().splitlines()]
    check("postfreeze.sha256: sorted author files and outputs", pl, sorted(
        [f"{o}/{f}" for f in ("eligibility.tsv", "drawn.tsv", "runs.tsv", "draw.log")] +
        [f"{P}/author/{s}" for s in ("SA/files/txt/msms.txt", "SA/files/txt/parameters.txt", "SA/msms.txt",
                                     "SA/parameters.txt", "SB/files/a/msms.txt", "SB/files/b/msms.txt",
                                     "SC/files/combined/txt/msms.txt", "SC/files/mqpar.xml", "SC/msms.txt",
                                     "SC/mqpar.xml", "RA/files/msms.txt", "RA/files/parameters.txt", "RA/msms.txt",
                                     "RA/parameters.txt")]))
    check("no temporary file left", [f for f in os.listdir(o) if f.startswith(".postfreeze-")], [])
    p = pf(A, "write", "optx")
    check("second write", (p.returncode, "tracked files differ" in p.stderr), (2, True))
    rt = os.path.join(o, "runs.tsv")
    keep_rt = open(rt, "rb").read()
    sh(["git", "checkout", "-q", "--", "optx/runs.tsv"], A)
    p = pf(A, "write", "optx")
    check("second write, runs.tsv reset", (p.returncode, "postfreeze.sha256 exists" in p.stderr), (2, True))
    restore(rt, keep_rt)

    # 3. check after the amendment commit.
    sh(["git", "add", "-A"], A)
    sh(["git", "commit", "-q", "-m", "post-tag step (amendment)"], A)
    p = pf(A, "write", "optx")
    check("write after the tag", (p.returncode, f"is not the tag {T}" in p.stderr), (2, True))
    p = pf(A, "check", "optx", os.path.join(root, "chk", "1"))
    check("check reproduces", (p.returncode, p.stdout.startswith("reproduced")), (0, True))
    sa = os.path.join(P, "author", "SA", "files", "txt", "msms.txt")
    keep = open(sa, "rb").read()
    restore(sa, keep + b"SA_r1\t999\tPEPTIDER\t\tP12345\tFTMS\tHCD\n")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "2"))
    check("check: changed author file", (p.returncode, "postfreeze.sha256: 1 file(s) changed" in p.stderr), (1, True))
    restore(sa, keep)
    extra = os.path.join(P, "author", "SC", "parameters.txt")
    put(extra, "PSM FDR\t0.05\n")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "3"))
    check("check: author file added", (p.returncode, "was not placed by the rule" in p.stderr), (1, True))
    os.unlink(extra)
    extra = os.path.join(P, "author", "SA", "files", "txt", "summary.txt")
    put(extra, "fetched later\n")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "3b"))
    check("check: fetched file added", (p.returncode, "1 not listed, 0 gone" in p.stderr), (1, True))
    os.unlink(extra)
    dr, pfs = os.path.join(o, "drawn.tsv"), os.path.join(o, "postfreeze.sha256")
    keep_dr, keep_pf = open(dr, "rb").read(), open(pfs, "rb").read()
    forged = b"".join(keep_dr.splitlines(keepends=True)[:-1])
    restore(dr, forged)
    h_old, h_new = hashlib.sha256(keep_dr).hexdigest(), hashlib.sha256(forged).hexdigest()
    restore(pfs, keep_pf.replace(h_old.encode(), h_new.encode()))
    p = pf(A, "check", "optx", os.path.join(root, "chk", "4"))
    check("check: forged output, hash updated", (p.returncode, "not reproduced: ['drawn.tsv']" in p.stderr), (1, True))
    restore(dr, keep_dr); restore(pfs, keep_pf)
    fzp = os.path.join(o, "FROZEN.sha256")
    keep_fz = open(fzp, "rb").read()
    restore(fzp, keep_fz + keep_fz.splitlines(keepends=True)[0])
    p = pf(A, "check", "optx", os.path.join(root, "chk", "5"))
    check("check: FROZEN.sha256 not the tag's", (p.returncode, "is not the one of the tag" in p.stderr), (1, True))
    restore(fzp, keep_fz)

    # 4. run_lib.sh.
    rc, st = run_lib(A, root, "good")
    check("run_lib: checks pass", (rc, invalid(st), "post-tag step reproduced" in st, "freeze verified" in st,
                                   f"checks passed; DOTNET_ROOT={B}/dotnet" in st, "dotnet: all 2 files" in st),
          (0, [], True, True, True, True))
    restore(sa, keep + b"x")
    rc, st = run_lib(A, root, "author")
    check("run_lib: changed author file", invalid(st), ["INVALID: post-tag files changed (postfreeze.sha256)"])
    restore(sa, keep)
    other = os.path.join(root, "other-runs.tsv")
    shutil.copy(os.path.join(o, "runs.tsv"), other)
    rc, st = run_lib(A, root, "manifest", runs=other)
    check("run_lib: another manifest", invalid(st), [f"INVALID: {other} is not the post-tag manifest"])
    stray = os.path.join(B, "dotnet", "shared", "Microsoft.NETCore.App", "8.0.34", "stray.so")
    put(stray, "stray\n")
    rc, st = run_lib(A, root, "dotnet")
    check("run_lib: unlisted dotnet file", invalid(st), [f"INVALID: files of {B}/dotnet not in FROZEN.sha256: {stray}"])
    os.unlink(stray)
    rc, st = run_lib(A, root, "default", SELFTEST_DEFAULT="1")
    check("run_lib default: manifest outside FROZEN.sha256", invalid(st),
          [f"INVALID: {o}/runs.tsv is not the frozen manifest"])
    rc, st = run_lib(A, root, "good2")
    check("run_lib: checks pass again", (rc, invalid(st)), (0, []))
    # A development dry run (no FROZEN.sha256 beside run.sh): the bundle's .NET is used; none beside the binary: INVALID.
    oz = os.path.join(A, "optz")
    os.makedirs(oz)
    for f in ("run.sh", "score.py"):
        shutil.copy(os.path.join(o, f), oz)
    rc, st = run_lib(A, root, "dry", script="optz/run.sh", OPTINS_DRY_RUN="1")
    check("run_lib dry run: bundled .NET", (rc, invalid(st), f"dotnet: the bundle's, {B}/dotnet" in st,
                                            "a development dry run" in st), (0, [], True, True))
    nodot = os.path.join(root, "nodot", "FASTag")
    os.makedirs(os.path.dirname(nodot))
    shutil.copy(os.path.join(B, "FASTag"), nodot)
    rc, st = run_lib(A, root, "nodot", script="optz/run.sh", binary=nodot, OPTINS_DRY_RUN="1")
    check("run_lib dry run: no bundled .NET", invalid(st),
          [f"INVALID: OPTINS_DOTNET_BUNDLED: no {os.path.dirname(nodot)}/dotnet beside the binary"])

    # 5. Fewer than three studies drawn.
    msms(au("YA", "msms.txt"), {f"YA_r{i}": 310 for i in range(1, 4)}); put(au("YA", "parameters.txt"), "PSM FDR\t0.01\n")
    msms(au("YB", "msms.txt"), {f"YB_r{i}": 310 for i in range(1, 4)}); put(au("YB", "parameters.txt"), "PSM FDR\t0.01\n")
    option(A, P, "opty", "prereg/selftest-y-1", ["YA", "YB", "YC", "YR"],
           [("YA", 3, "main", 0), ("YB", 3, "main", 0), ("YC", 3, "main", 0), ("YR", 3, "reserve", 1)])
    freeze_and_tag(A, B, "opty", "prereg/selftest-y-1")
    p = pf(A, "write", "opty")
    oy = os.path.join(A, "opty")
    check("two studies drawn: exit 3, written", (p.returncode, os.path.exists(os.path.join(oy, "postfreeze.sha256")),
                                                 "NOT DECIDABLE: 2 studies drawn" in open(os.path.join(oy, "draw.log")).read()),
          (3, True, True))
finally:
    shutil.rmtree(root, ignore_errors=True)

for f in fails:
    print("FAIL", f)
print(f"{'FAILED' if fails else 'ok'} {n} checks")
sys.exit(1 if fails else 0)
