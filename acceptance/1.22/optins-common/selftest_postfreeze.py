#!/usr/bin/env python3
"""Self-check of the post-tag step (postfreeze.py, fetchlist.py's output, eligibility.py, draw.py --apply) and of
run_lib.sh's two opt-ins (acceptance/1.22; r1h of PREREG-extension-ppm-stop, 2026-12-18; r1i the same day after the
codex, kimi and integrity reviews). Standard library, git and bash. Synthetic data only: no held-out or development
file is read (study names are placeholders such as SA).

usage: python3 -I -B selftest_postfreeze.py      (exit 0 and 'ok N checks', else each failure and exit 1)

In a temporary directory: a git repository with a copy of optins-common/ and synthetic options (a stand-in run.sh
with the opt-ins that stops after run_lib.sh's checks, studies.tsv, planned.tsv, controls.tsv, a header-only
runs.tsv, sel/author-files.tsv as fetchlist.py writes it), synthetic PRIDE files (zip, tar.gz, gz, a .7z), a fake
FASTag bundle with a dotnet/ folder, FROZEN.sha256 (freeze.py write with controls.tsv as the manifest and --studies),
commits and annotated tags. Then:
 1. write is refused before the tag, with a modified tracked file, with a changed frozen file, with a msms.txt or an
    unpacked/ made by hand (none of these is logged), and, logged as attempts, when files/ is not the fetch list (a
    file missing, a file added, a wrong size, a wrong checksum, a symbolic link); refusals leave nothing behind;
 2. write at the tag: unpacking (zip, tar.gz; .7z recorded, not unpacked), placement (identical copies count as
    one; two different msms.txt make a study unreadable and the first reserve takes its place; parameters.txt and
    mqpar.xml both placed, mqpar.xml read when parameters.txt has no PSM FDR), eligibility (rule e: a run whose RAW
    PRIDE does not list is out; a run below 300 scans is out), draw, runs.tsv, postfreeze.sha256 (every author file,
    the attempts log, the four outputs); a second write is refused;
 3. check is refused before the amendment is committed, then reproduces; it fails for a changed author file, a file
    placed outside the rule, a fetched or unpacked file added, a later attempt in the log, a forged output committed
    with its hash, and a FROZEN.sha256 other than the tag's; raws lists PRIDE's names (any case of .raw);
 4. replace: refused without raw-failures.tsv; one failure, then the replacement failing too (wrap-around, no failed
    run comes back), each reproduced by check after its commit; refused when a committed row changed; a study below
    3 runs: exit 3 and check refuses;
 5. run_lib.sh: the checks pass (STATUS: HEAD and tag, the post-tag line, the environment); INVALID for a changed
    author file, another manifest, an author file as the manifest, an unlisted file in dotnet/, no FROZEN-RAW.sha256,
    a FROZEN-RAW.sha256 that misses a RAW, an unlisted module in optins-common, a committed change after the tag
    that is not an amendment file; the bundle's environment is cleared of FASTAG_*, MALLOC_* and other DOTNET_*;
    without the opt-ins (the default, unchanged) a manifest outside FROZEN.sha256 is INVALID as before; a
    development dry run uses the bundle's dotnet/, and is INVALID without one;
 6. exit 4 when eligibility removes two main studies (§11 Q5; check passes and names the trigger); exit 3 with fewer
    than three studies drawn; write refused when the tag holds no FROZEN.sha256;
 7. eligibility.py on unreadable author tables (empty, a blank 'Scan number', a truncated row) writes ineligible
    rows instead of stopping; without --raw-list it writes no column e;
 8. fetchlist.py from saved PRIDE file lists (offline; accessions PXD9999nn, which PRIDE has not issued): every
    MaxQuant file (more than five), parameters.txt and mqpar.xml are 'author' rows, .raw in any case 'raw' rows,
    other files none; a name listed twice with different sizes is refused (exit 2, nothing written).
Without /dev/shm (macOS) the copy of run_lib.sh points OPENMS_TMPDIR into the test directory; nothing else differs.
"""
import csv, gzip, hashlib, io, json, os, shutil, subprocess, sys, tarfile, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
fails, n = [], 0
ENV = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1", GIT_AUTHOR_NAME="selftest",
           GIT_AUTHOR_EMAIL="selftest@invalid", GIT_COMMITTER_NAME="selftest", GIT_COMMITTER_EMAIL="selftest@invalid")
ELIG = "--analyzer FTMS --fragmentation any"
COLS = ["run", "study", "role", "raw", "truth_kind", "truth", "taxids", "proteome"]


def check(what, got, want):
    global n
    n += 1
    if got != want:
        fails.append(f"{what}: got {got!r}, want {want!r}")


def put(path, data, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data.encode() if isinstance(data, str) else data)
    os.chmod(path, mode)


def tsv(path, cols, rows):
    put(path, "\t".join(cols) + "\n" + "".join("\t".join(map(str, r)) + "\n" for r in rows))


def read(path):
    with open(path) as f:
        return list(csv.DictReader(f, delimiter="\t"))


def slurp(path, mode="r"):
    return open(path, mode).read() if os.path.exists(path) else ("" if mode == "r" else b"")


def sh(cmd, cwd, ok=True):
    if cmd[0] == "git":  # no signing, whatever the node's git config says (GIT_CONFIG_GLOBAL needs git 2.32)
        cmd = ["git", "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false", "-c", "core.hooksPath=/dev/null", *cmd[1:]]
    p = subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True, text=True)
    if ok and p.returncode:
        raise SystemExit(f"selftest setup failed: {cmd}: {p.stderr}")
    return p


def msms(runs):
    rows = [f"{run}\t{s}\tPEPTIDE{'K' * (s % 5 + 1)}\t\tP12345\tFTMS\tHCD"
            for run, scans in runs.items() for s in range(1, scans + 1)]
    return "Raw file\tScan number\tSequence\tReverse\tProteins\tMass analyzer\tFragmentation\n" + "\n".join(rows) + "\n"


def zbytes(members):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        for name, text in members.items():
            z.writestr(name, text)
    return b.getvalue()


def tgz(members):
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode="w:gz") as t:
        for name, text in members.items():
            data = text.encode()
            info = tarfile.TarInfo(name)
            info.size = len(data)
            t.addfile(info, io.BytesIO(data))
    return b.getvalue()


def gz(text):
    return gzip.compress(text.encode(), mtime=0)


def pride(root, study, files, raws, algo=None):
    """The study's synthetic PRIDE files (under root/pride/) and its author-files.tsv rows (PRIDE's sizes and
    checksums: sha1 unless `algo` names another for a file, '' for none)."""
    algo = algo or {}
    rows = []
    for name, data in sorted(files.items()):
        data = data.encode() if isinstance(data, str) else data
        put(os.path.join(root, "pride", study, name), data)
        a = algo.get(name, "sha1")
        rows.append((study, "author", name, len(data), hashlib.new(a, data).hexdigest() if a else ""))
    rows += [(study, "raw", r, 1000, "") for r in sorted(raws)]
    return rows


def fetch(root, P, study):
    src, dst = os.path.join(root, "pride", study), os.path.join(P, "author", study, "files")
    os.makedirs(dst, exist_ok=True)
    for f in os.listdir(src) if os.path.isdir(src) else []:
        shutil.copyfile(os.path.join(src, f), os.path.join(dst, f))


def option(A, P, name, tag, studies, planned, fetch_rows):
    """A synthetic option: run.sh (stand-in), score.py, studies.tsv, planned.tsv, controls.tsv, runs.tsv,
    sel/author-files.tsv."""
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
echo "env-after: ${{FASTAG_TAXONOMY_DIR:-unset}} ${{MALLOC_ARENA_MAX:-unset}} ${{DOTNET_gcServer:-unset}}" >> "$ST"
""", 0o755)
    put(os.path.join(o, "score.py"), "print('stand-in')\n")
    prot = f"{P}/proteomes/UP000005640_9606.fasta"
    put(prot, ">sp|P12345|X\nPEPTIDEK\n")
    tsv(os.path.join(o, "studies.tsv"), ["study", "truth_kind", "truth", "runs", "raw", "taxids", "proteome"],
        [(s, "msms", f"{P}/author/{s}/msms.txt", "*", f"{P}/raw/{s}/{{run}}.raw", 9605, prot) for s in studies])
    tsv(os.path.join(o, "planned.tsv"), ["study", "planned", "kind", "order"], planned)
    tsv(os.path.join(o, "controls.tsv"), ["run", "study", "raw", "truth_kind", "truth", "taxids", "proteome"],
        [("CT1", "C2", f"{P}/raw/CT/CT1.raw", "tabb", f"{os.path.dirname(P)}/mirror/CT1.psms.tsv.gz", 9605, prot)])
    tsv(os.path.join(o, "runs.tsv"), COLS, [])
    tsv(os.path.join(o, "sel", "author-files.tsv"), ["study", "kind", "file", "bytes", "checksum"], fetch_rows)
    return o


def freeze(A, bundle, name):
    sh([sys.executable, "-I", "-B", "optins-common/freeze.py", "write", name, f"{name}/controls.tsv", bundle,
        "--studies", f"{name}/studies.tsv", "--out", f"{name}/FROZEN.sha256", "--extra", f"{name}/planned.tsv",
        f"{name}/sel/author-files.tsv"], A)


def commit(A, msg, *paths):
    sh(["git", "add", "-f", *(paths or ["-A"])], A)
    sh(["git", "commit", "-q", "-m", msg], A)


def pf(A, *args):
    return sh([sys.executable, "-I", "-B", "optins-common/postfreeze.py", *args], A, ok=False)


def run_lib(A, root, case, runs="optx/runs.tsv", script="optx/run.sh", binary=None, **env):
    w = os.path.join(root, "w", case)
    os.makedirs(os.path.dirname(w), exist_ok=True)
    binary = binary or os.path.join(root, "bundle", "FASTag", "FASTag")
    p = subprocess.run(["bash", script, binary, runs, w], cwd=A, env=dict(ENV, **env), capture_output=True, text=True)
    st = slurp(os.path.join(w, "STATUS")) or p.stderr
    return p.returncode, st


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
    put(os.path.join(root, "mirror", "CT1.psms.tsv.gz"), "stand-in\n")
    # PRIDE (synthetic): SA a txt.zip and a loose copy of its msms.txt, RAW SA_r3 not deposited; SB two different
    # msms.txt and a zip whose member climbs out; SC a tar.gz, a loose mqpar.xml, a .7z, RAWs named .RAW, one run below 300 scans; RA a txt.zip whose
    # parameters.txt has no PSM FDR, a loose mqpar.xml; RB nothing.
    M_SA = msms({f"SA_r{i}": 320 for i in range(1, 9)})
    PAR = "Version\t2.4\nPSM FDR\t0.01\n"
    MQPAR = "<MaxQuantParams><psmFdr>0.01</psmFdr></MaxQuantParams>\n"
    rows = pride(root, "SA", {"txt.zip": zbytes({"txt/msms.txt": M_SA, "txt/parameters.txt": PAR}), "msms.txt": M_SA},
                 [f"SA_r{i}.raw" for i in (1, 2, 4, 5, 6, 7, 8)])
    rows += pride(root, "SB", {"msms.txt": msms({"SB_r1": 320}), "txt.zip": zbytes({"msms.txt": msms({"SB_r1": 330})}),
                               "bad.zip": zbytes({"../evil.txt": "x"})}, ["SB_r1.raw"])
    rows += pride(root, "SC", {"combined.tar.gz": tgz({"combined/txt/msms.txt": msms(
        {"SC_r1": 320, "SC_r2": 320, "SC_r3": 320, "SC_r4": 200})}), "mqpar.xml": MQPAR, "extra.7z": b"7z\xbc\xaf'\x1c"},
                  [f"SC_r{i}.RAW" for i in range(1, 5)])
    rows += pride(root, "RA", {"txt.zip": zbytes({"txt/msms.txt": msms({f"RA_r{i}": 330 for i in range(1, 5)}),
                                                  "txt/parameters.txt": "Version\t1.6\n"}), "mqpar.xml": MQPAR},
                  [f"RA_r{i}.raw" for i in range(1, 5)], algo={"mqpar.xml": "md5", "txt.zip": ""})
    rows += pride(root, "RB", {}, [])
    for s in ("SA", "SB", "SC", "RA", "RB"):
        fetch(root, P, s)
    sh(["git", "init", "-q"], repo)
    T = "prereg/selftest-x-1"
    o = option(A, P, "optx", T, ["SA", "SB", "SC", "RA", "RB"],
               [("SA", 4, "main", 0), ("SB", 4, "main", 0), ("SC", 4, "main", 0), ("RA", 4, "reserve", 1),
                ("RB", 4, "reserve", 2)], rows)
    freeze(A, B, "optx")
    fz = {l[66:] for l in open(os.path.join(o, "FROZEN.sha256")).read().splitlines()}
    check("FROZEN.sha256 holds studies.tsv, the fetch list, its proteome, controls' truth, dotnet",
          all(p in fz for p in (f"{o}/studies.tsv", f"{o}/sel/author-files.tsv", f"{P}/proteomes/UP000005640_9606.fasta",
                                f"{root}/mirror/CT1.psms.tsv.gz", f"{B}/dotnet/host/fxr/8.0.34/libhostfxr.so",
                                f"{o}/run.sh", f"{common}/postfreeze.py", f"{common}/fetchlist.py")), True)
    check("FROZEN.sha256 holds no author file and no runs.tsv",
          [p for p in fz if "/author/" in p or p.endswith("runs.tsv")], [])
    commit(A, "freeze optx")
    logp = os.path.join(P, "author", "postfreeze-attempts-optx.log")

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
    for made in ("msms.txt", "unpacked/x.txt"):
        put(os.path.join(P, "author", "SA", made), "by hand\n")
        p = pf(A, "write", "optx")
        check(f"write with {made} made by hand", (p.returncode, "the rule unpacks and places them" in p.stderr),
              (2, True))
        shutil.rmtree(os.path.join(P, "author", "SA", "unpacked"), ignore_errors=True)
        if os.path.exists(os.path.join(P, "author", "SA", "msms.txt")):
            os.unlink(os.path.join(P, "author", "SA", "msms.txt"))
    check("refusals before the acquisition are not logged", os.path.exists(logp), False)
    fs = lambda s, f: os.path.join(P, "author", s, "files", f)
    keep_mq = slurp(fs("SC", "mqpar.xml"), "rb")
    acq = [("a listed file missing", lambda: os.rename(fs("SA", "msms.txt"), os.path.join(root, "away")),
            lambda: os.rename(os.path.join(root, "away"), fs("SA", "msms.txt")), "missing ['msms.txt']"),
           ("a file not listed", lambda: put(fs("SA", "summary.txt"), "x\n"), lambda: os.unlink(fs("SA", "summary.txt")),
            "not in sel/author-files.tsv ['summary.txt']"),
           ("a wrong size", lambda: restore(fs("SC", "mqpar.xml"), keep_mq + b" "),
            lambda: restore(fs("SC", "mqpar.xml"), keep_mq), f"mqpar.xml has {len(keep_mq) + 1} bytes"),
           ("a wrong checksum", lambda: restore(fs("SC", "mqpar.xml"), keep_mq.replace(b"0.01", b"0.05")),
            lambda: restore(fs("SC", "mqpar.xml"), keep_mq), "does not match PRIDE's sha1 checksum"),
           ("a symbolic link", lambda: os.symlink("msms.txt", fs("SA", "alias")), lambda: os.unlink(fs("SA", "alias")),
            "symbolic link")]
    for what, do, undo, msg in acq:
        do()
        p = pf(A, "write", "optx")
        check(f"write refused: {what}", (p.returncode, "acquisition" in p.stderr and msg in p.stderr), (2, True))
        undo()
    check("refusals leave no output, no unpacked/, no placed file",
          [f for f in ("eligibility.tsv", "drawn.tsv", "draw.log", "postfreeze.sha256") if os.path.exists(f"{o}/{f}")] +
          [s for s in ("SA", "SB", "SC", "RA") for f in ("unpacked", "msms.txt", "mqpar.xml", "parameters.txt")
           if os.path.lexists(os.path.join(P, "author", s, f))], [])
    check("each acquisition refusal is two lines of the attempts log",
          [l.split(": ")[1].split(" ")[0] for l in slurp(logp).splitlines()], ["start", "refused,"] * 5)

    # 2. The post-tag step at the tag.
    p = pf(A, "write", "optx")
    check("write at the tag", (p.returncode, p.stderr.strip().endswith("3 studies drawn (draw.log)")), (0, True))
    if p.returncode:
        raise SystemExit(f"FAIL write at the tag: {p.stderr}")
    log = slurp(os.path.join(o, "draw.log"))
    check("placement notes", log.split("# eligibility.py")[0].splitlines()[1:], [
        "SA: archive txt.zip: unpacked, 2 files",
        "SA: msms.txt <- files/msms.txt (2 identical copies); parameters.txt <- unpacked/txt.zip.d/txt/parameters.txt; "
        "mqpar.xml: none",
        "SB: archive bad.zip: not unpacked: ValueError: unsafe member '../evil.txt'",
        "SB: archive txt.zip: unpacked, 1 file",
        "SB: 2 msms.txt, 2 different (files/msms.txt, unpacked/txt.zip.d/msms.txt): unreadable",
        "SC: archive combined.tar.gz: unpacked, 1 file",
        "SC: archive extra.7z: not unpacked (no unpacker for .7z)",
        "SC: msms.txt <- unpacked/combined.tar.gz.d/combined/txt/msms.txt; parameters.txt: none beside msms.txt; "
        "mqpar.xml <- files/mqpar.xml",
        "RA: archive txt.zip: unpacked, 2 files",
        "RA: msms.txt <- unpacked/txt.zip.d/txt/msms.txt; parameters.txt <- unpacked/txt.zip.d/txt/parameters.txt; "
        "mqpar.xml <- files/mqpar.xml",
        "RB: 0 msms.txt, 0 different (-): unreadable"])
    el = {(r["study"], r["run"]): r for r in read(os.path.join(o, "eligibility.tsv"))}
    check("eligibility.tsv columns", list(next(iter(el.values()))),
          ["study", "run", "eligible", "reason", "kind", "truth_scans", "share_a", "psm_fdr", "a", "b", "c", "d", "e",
           "error"])
    check("unreadable study: one ineligible row", (el[("SB", "*")]["eligible"], el[("SB", "*")]["reason"],
                                                    el[("SB", "*")]["error"].startswith("study unreadable")),
          ("0", "a,b,c,d,e", True))
    check("rule e: RAW not in PRIDE's list", (el[("SA", "SA_r3")]["eligible"], el[("SA", "SA_r3")]["reason"]), ("0", "e"))
    check("rule e: .RAW in any case", el[("SC", "SC_r1")]["eligible"], "1")
    check("run below 300 scans", (el[("SC", "SC_r4")]["eligible"], el[("SC", "SC_r4")]["reason"]), ("0", "b"))
    check("mqpar.xml read (SC); parameters.txt without PSM FDR falls back to mqpar.xml (RA)",
          (el[("SC", "SC_r1")]["psm_fdr"], el[("RA", "RA_r1")]["psm_fdr"], el[("RA", "RA_r1")]["c"]), ("0.01", "0.01", "1"))
    drawn = [(r["study"], r["run"]) for r in read(os.path.join(o, "drawn.tsv"))]
    check("drawn", drawn, [("SA", "SA_r1"), ("SA", "SA_r4"), ("SA", "SA_r6"), ("SA", "SA_r8"), ("RA", "RA_r1"),
                           ("RA", "RA_r2"), ("RA", "RA_r3"), ("RA", "RA_r4"), ("SC", "SC_r1"), ("SC", "SC_r2"),
                           ("SC", "SC_r3")])
    runs = read(os.path.join(o, "runs.tsv"))
    check("runs.tsv", (len(runs), runs[0]["raw"], runs[0]["truth"], runs[-1]["role"]),
          (12, f"{P}/raw/SA/SA_r1.raw", f"{P}/author/SA/msms.txt", "control"))
    pl = [l[66:] for l in open(os.path.join(o, "postfreeze.sha256")).read().splitlines()]
    walked = sorted(os.path.join(r, f) for s in ("SA", "SB", "SC", "RA", "RB")
                    for r, _, fl in os.walk(os.path.join(P, "author", s)) for f in fl)
    check("postfreeze.sha256: every author file, the attempts log, the outputs", pl,
          sorted(walked + [logp] + [f"{o}/{f}" for f in ("eligibility.tsv", "drawn.tsv", "runs.tsv", "draw.log")]))
    check("placed files", sorted(os.path.relpath(p, os.path.join(P, "author")) for p in walked
                                 if os.path.dirname(os.path.dirname(p)) == os.path.join(P, "author")),
          ["RA/mqpar.xml", "RA/msms.txt", "RA/parameters.txt", "SA/msms.txt", "SA/parameters.txt", "SC/mqpar.xml",
           "SC/msms.txt"])
    check("attempts log: the done line last", slurp(logp).splitlines()[-1].split(": ", 1)[1],
          "done, exit 0: 3 studies drawn")
    check("an unsafe member is not written", [x for x in walked if x.endswith("evil.txt")], [])
    check("no temporary file left", [f for f in os.listdir(o) if f.startswith(".postfreeze-")], [])
    p = pf(A, "write", "optx")
    check("second write", (p.returncode, "tracked files differ" in p.stderr), (2, True))
    rt = os.path.join(o, "runs.tsv")
    keep_rt = slurp(rt, "rb")
    sh(["git", "checkout", "-q", "--", "optx/runs.tsv"], A)
    p = pf(A, "write", "optx")
    check("second write, runs.tsv reset", (p.returncode, "postfreeze.sha256 exists" in p.stderr), (2, True))
    restore(rt, keep_rt)

    # 3. check, before and after the amendment commit.
    p = pf(A, "check", "optx", os.path.join(root, "chk", "0"))
    check("check before the amendment is committed", (p.returncode, "is not committed at HEAD" in p.stderr), (1, True))
    shutil.copyfile(logp, os.path.join(o, "postfreeze-attempts.log"))
    commit(A, "post-tag step (amendment)")
    p = pf(A, "write", "optx")
    check("write after the tag", (p.returncode, f"is not the tag {T}" in p.stderr), (2, True))
    p = pf(A, "check", "optx", os.path.join(root, "chk", "1"))
    check("check reproduces", (p.returncode, p.stdout.startswith("reproduced:"), "3 studies drawn" in p.stdout),
          (0, True, True))
    sa = os.path.join(P, "author", "SA", "msms.txt")
    keep = slurp(sa, "rb")
    restore(sa, keep + b"SA_r1\t999\tPEPTIDER\t\tP12345\tFTMS\tHCD\n")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "2"))
    check("check: changed author file", (p.returncode, "postfreeze.sha256: 1 file(s) changed" in p.stderr), (1, True))
    restore(sa, keep)
    for k, (path, msg) in enumerate(((os.path.join(P, "author", "SC", "parameters.txt"), "was not placed by the rule"),
                                     (fs("SA", "summary.txt"), "not in sel/author-files.tsv"),
                                     (os.path.join(P, "author", "SA", "unpacked", "txt.zip.d", "x.txt"),
                                      "1 not listed, 0 gone"))):
        put(path, "added later\n")
        p = pf(A, "check", "optx", os.path.join(root, "chk", f"3{k}"))
        check(f"check: {msg}", (p.returncode, msg in p.stderr), (1, True))
        os.unlink(path)
    keep_log = slurp(logp, "rb")
    restore(logp, keep_log + b"a later attempt\n")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "4"))
    check("check: a later attempt in the log", (p.returncode, "is not the copy of" in p.stderr), (1, True))
    restore(logp, keep_log)
    dr, pfs = os.path.join(o, "drawn.tsv"), os.path.join(o, "postfreeze.sha256")
    keep_dr, keep_pf = slurp(dr, "rb"), slurp(pfs, "rb")
    forged = b"".join(keep_dr.splitlines(keepends=True)[:-1])
    restore(dr, forged)
    restore(pfs, keep_pf.replace(hashlib.sha256(keep_dr).hexdigest().encode(), hashlib.sha256(forged).hexdigest().encode()))
    commit(A, "forged")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "5"))
    check("check: forged output committed with its hash", (p.returncode, "not reproduced: ['drawn.tsv']" in p.stderr),
          (1, True))
    sh(["git", "reset", "-q", "--hard", "HEAD~1"], A)
    restore(pfs, b"".join(l for l in keep_pf.splitlines(keepends=True) if not l.rstrip().endswith(b"/draw.log")))
    commit(A, "draw.log not hashed")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "5b"))
    check("check: an output not in postfreeze.sha256", (p.returncode, "postfreeze.sha256 does not list" in p.stderr),
          (1, True))
    sh(["git", "reset", "-q", "--hard", "HEAD~1"], A)
    fzp = os.path.join(o, "FROZEN.sha256")
    keep_fz = slurp(fzp, "rb")
    restore(fzp, keep_fz + keep_fz.splitlines(keepends=True)[0])
    p = pf(A, "check", "optx", os.path.join(root, "chk", "6"))
    check("check: FROZEN.sha256 not the tag's", (p.returncode, "is not the one of the tag" in p.stderr), (1, True))
    restore(fzp, keep_fz)
    p = pf(A, "raws", "optx")
    out = [l.split("\t") for l in p.stdout.splitlines()]
    check("raws: PRIDE names and raw paths", (p.returncode, out[1], out[-1]),
          (0, ["SA", "SA_r1.raw", f"{P}/raw/SA/SA_r1.raw"], ["SC", "SC_r3.RAW", f"{P}/raw/SC/SC_r3.raw"]))

    # 4. replace (RAW failures).
    p = pf(A, "replace", "optx")
    check("replace without raw-failures.tsv", (p.returncode, "raw-failures.tsv: append" in p.stderr), (2, True))
    fp = os.path.join(o, "raw-failures.tsv")
    tsv(fp, ["study", "run", "date", "reason"], [("SA", "SA_r4", "2026-12-19", "pxd get failed")])
    p = pf(A, "replace", "optx")
    sa_runs = lambda: [r["run"] for r in read(rt) if r["study"] == "SA"]
    check("replace: one failure", (p.returncode, sa_runs(), "SA SA_r4: RAW failed; replaced by SA_r5" in
                                   slurp(os.path.join(o, "draw.log")),
                                   slurp(dr, "rb") == keep_dr, fp in slurp(pfs)),
          (0, ["SA_r1", "SA_r5", "SA_r6", "SA_r8"], True, True, True))
    p = pf(A, "check", "optx", os.path.join(root, "chk", "7"))
    check("check after replace, not committed", (p.returncode, "is not committed at HEAD" in p.stderr), (1, True))
    shutil.copyfile(logp, os.path.join(o, "postfreeze-attempts.log"))
    commit(A, "RAW failure 1 (amendment)")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "8"))
    check("check after replace, committed", p.returncode, 0)
    with open(fp, "a") as f:
        f.write("SA\tSA_r5\t2026-12-19\tchecksum failed\n")
    p = pf(A, "replace", "optx")
    fin = {r["run"]: r for r in read(os.path.join(o, "runs.tsv"))}
    check("replace: the replacement fails too", (p.returncode, sa_runs(),
                                                 "SA SA_r5: RAW failed; replaced by SA_r7" in slurp(os.path.join(o, "draw.log"))),
          (0, ["SA_r1", "SA_r7", "SA_r6", "SA_r8"], True))
    shutil.copyfile(logp, os.path.join(o, "postfreeze-attempts.log"))
    commit(A, "RAW failure 2 (amendment)")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "9"))
    check("check after two failures", (p.returncode, p.stderr), (0, ""))
    keep_fp = slurp(fp, "rb")
    restore(fp, keep_fp.replace(b"pxd get failed", b"other reason"))
    p = pf(A, "replace", "optx")
    check("replace: a committed row changed", (p.returncode, "append-only" in p.stderr), (2, True))
    restore(fp, keep_fp)
    keep_log = slurp(logp, "rb")
    with open(fp, "a") as f:
        f.write("RA\tRA_r1\t2026-12-19\tx\nRA\tRA_r2\t2026-12-19\tx\n")
    p = pf(A, "replace", "optx")
    check("replace: a study below 3 runs", (p.returncode, "below 3 runs after RAW failures: RA" in
                                            slurp(os.path.join(o, "draw.log"))), (3, True))
    shutil.copyfile(logp, os.path.join(o, "postfreeze-attempts.log"))
    commit(A, "below 3")
    p = pf(A, "check", "optx", os.path.join(root, "chk", "10"))
    check("check refuses a study below 3 runs", (p.returncode, "not decidable" in p.stderr), (1, True))
    sh(["git", "reset", "-q", "--hard", "HEAD~1"], A)
    restore(logp, keep_log)
    p = pf(A, "check", "optx", os.path.join(root, "chk", "11"))
    check("check after the reset", p.returncode, 0)

    # 5. run_lib.sh, after the RAW fetch.
    for r in read(rt):
        put(r["raw"], f"raw {r['run']}\n")
    sh([sys.executable, "-I", "-B", "optins-common/freeze.py", "raws", "optx/runs.tsv", "--out",
        "optx/FROZEN-RAW.sha256"], A)
    commit(A, "RAW hashes (amendment)")
    rc, st = run_lib(A, root, "good", FASTAG_TAXONOMY_DIR="/elsewhere", MALLOC_ARENA_MAX="2", DOTNET_gcServer="1")
    check("run_lib: checks pass", (rc, invalid(st), "post-tag step reproduced" in st, "freeze verified" in st,
                                   f"checks passed; DOTNET_ROOT={B}/dotnet" in st, "dotnet: all 2 files" in st,
                                   f"git: HEAD {sh(['git', 'rev-parse', 'HEAD'], A).stdout.strip()}" in st,
                                   "post-tag: reproduced:" in st),
          (0, [], True, True, True, True, True, True))
    check("run_lib: environment cleared", ("env-after: unset unset unset" in st,
                                           "FASTAG_TAXONOMY_DIR" in st.split("environment:")[1].splitlines()[0]),
          (True, False))
    def drop_first_raw():
        shutil.copy(f"{o}/FROZEN-RAW.sha256", f"{root}/fr")
        restore(f"{o}/FROZEN-RAW.sha256", b"".join(slurp(f"{root}/fr", "rb").splitlines(keepends=True)[1:]))

    def note_commit():
        put(os.path.join(o, "notes.txt"), "x\n")
        commit(A, "note", "optx/notes.txt")

    cases = [
        ("a changed author file", lambda: restore(sa, keep + b"x"), lambda: restore(sa, keep), {},
         "INVALID: post-tag files changed (postfreeze.sha256)"),
        ("another manifest", lambda: shutil.copy(rt, os.path.join(root, "other-runs.tsv")), lambda: None,
         {"runs": os.path.join(root, "other-runs.tsv")},
         f"INVALID: {root}/other-runs.tsv is not {o}/runs.tsv, the post-tag manifest"),
        ("an author file as the manifest", lambda: None, lambda: None, {"runs": sa},
         f"INVALID: {sa} is not {o}/runs.tsv, the post-tag manifest"),
        ("an unlisted dotnet file", lambda: put(os.path.join(B, "dotnet", "stray.so"), "x"),
         lambda: os.unlink(os.path.join(B, "dotnet", "stray.so")), {},
         f"INVALID: files of {B}/dotnet not in FROZEN.sha256: {B}/dotnet/stray.so"),
        ("no FROZEN-RAW.sha256", lambda: os.rename(f"{o}/FROZEN-RAW.sha256", f"{root}/fr"),
         lambda: os.rename(f"{root}/fr", f"{o}/FROZEN-RAW.sha256"), {},
         "INVALID: no FROZEN-RAW.sha256: the RAW hashes (freeze.py raws) are missing"),
        ("FROZEN-RAW.sha256 misses a RAW", drop_first_raw, lambda: os.rename(f"{root}/fr", f"{o}/FROZEN-RAW.sha256"), {},
         f"INVALID: FROZEN-RAW.sha256 does not list exactly the RAWs of {o}/runs.tsv"),
        ("an unlisted module", lambda: put(os.path.join(common, "random.py"), "x = 1\n"),
         lambda: os.unlink(os.path.join(common, "random.py")), {},
         f"INVALID: code not in FROZEN.sha256: {common}/random.py"),
        ("a committed change after the tag", note_commit, lambda: sh(["git", "reset", "-q", "--hard", "HEAD~1"], A), {},
         "INVALID: changed since the tag, not an amendment file: acceptance/1.22/optx/notes.txt")]
    for k, (what, do, undo, kw, want) in enumerate(cases):
        do()
        rc, st = run_lib(A, root, f"bad{k}", **kw)
        check(f"run_lib: {what}", invalid(st), [want])
        undo()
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
    shutil.rmtree(oz)

    # 6. Exit 4 (two main studies removed), exit 3 (two studies drawn), a tag without FROZEN.sha256.
    def small(name, P2, usable, unusable, planned):
        rows = []
        for s in usable:
            M = msms({f"{s}_r{i}": 310 for i in range(1, 4)})
            files = {"msms.txt.gz": gz(M), "mqpar.xml": MQPAR} if s == usable[0] else {"msms.txt": M, "parameters.txt": PAR}
            rows += pride(os.path.join(root, name), s, files, [f"{s}_r{i}.raw" for i in range(1, 4)])
            fetch(os.path.join(root, name), P2, s)
        for s in unusable:
            os.makedirs(os.path.join(P2, "author", s, "files"))
        tag = f"prereg/selftest-{name}-1"
        option(A, P2, name, tag, usable + unusable, planned, rows)
        freeze(A, B, name)
        return tag

    tq = small("optq", os.path.join(root, "Pq"), ["QA", "QR1", "QR2"], ["QB", "QC"],
               [("QA", 3, "main", 0), ("QB", 3, "main", 0), ("QC", 3, "main", 0), ("QR1", 3, "reserve", 1),
                ("QR2", 3, "reserve", 2)])
    commit(A, "freeze optq")
    sh(["git", "tag", "-a", tq, "-m", tq], A)
    p = pf(A, "write", "optq")
    oq = os.path.join(A, "optq")
    check("two main studies removed: exit 4, written", (
        p.returncode, os.path.exists(os.path.join(oq, "postfreeze.sha256")),
        "Q5 TRIGGER: eligibility removed 2 main studies (QB, QC)" in slurp(os.path.join(oq, "draw.log")),
        "QA: archive msms.txt.gz: unpacked, 1 file" in slurp(os.path.join(oq, "draw.log"))), (4, True, True, True))
    commit(A, "optq amendment")
    p = pf(A, "check", "optq", os.path.join(root, "chk", "q"))
    check("check passes and names the Q5 trigger", (p.returncode, "Q5 trigger: 2 main studies removed (QB, QC)" in p.stdout),
          (0, True))
    ty = small("opty", os.path.join(root, "Py"), ["YA", "YB"], ["YC", "YR"],
               [("YA", 3, "main", 0), ("YB", 3, "main", 0), ("YC", 3, "main", 0), ("YR", 3, "reserve", 1)])
    commit(A, "freeze opty")
    sh(["git", "tag", "-a", ty, "-m", ty], A)
    p = pf(A, "write", "opty")
    oy = os.path.join(A, "opty")
    check("two studies drawn: exit 3, written", (p.returncode, os.path.exists(os.path.join(oy, "postfreeze.sha256")),
                                                 "NOT DECIDABLE: 2 studies drawn" in slurp(os.path.join(oy, "draw.log"))),
          (3, True, True))
    commit(A, "opty amendment")
    tw = small("optw", os.path.join(root, "Pw"), ["WA", "WB", "WC"], [],
               [("WA", 3, "main", 0), ("WB", 3, "main", 0), ("WC", 3, "main", 0)])
    sh(["git", "add", "-A"], A)
    sh(["git", "rm", "-q", "--cached", "optw/FROZEN.sha256"], A)
    sh(["git", "commit", "-q", "-m", "optw without FROZEN.sha256"], A)
    sh(["git", "tag", "-a", tw, "-m", tw], A)
    p = pf(A, "write", "optw")
    check("write: the tag holds no FROZEN.sha256", (p.returncode, "the tag holds no FROZEN.sha256" in p.stderr), (2, True))

    # 7. eligibility.py on unreadable author tables.
    E = os.path.join(root, "E")
    put(os.path.join(E, "E1", "msms.txt"), "")
    good = msms({"E2_a": 320, "E2_b": 320})
    put(os.path.join(E, "E2", "msms.txt"), good + "E2_b\t\tPEPTIDEK\t\tP12345\tFTMS\tHCD\n")
    put(os.path.join(E, "E2", "parameters.txt"), PAR)
    put(os.path.join(E, "E3", "msms.txt"), good.replace("E2_", "E3_") + "E3_a\t7\n")
    tsv(os.path.join(E, "studies.tsv"), ["study", "truth_kind", "truth", "runs"],
        [(s, "msms", os.path.join(E, s, "msms.txt"), "*") for s in ("E1", "E2", "E3")])
    p = subprocess.run([sys.executable, "-I", "-B", os.path.join(common, "eligibility.py"), os.path.join(E, "studies.tsv"),
                        os.path.join(E, "el.tsv"), "--analyzer", "FTMS", "--fragmentation", "any"],
                       capture_output=True, text=True)
    el = {(r["study"], r["run"]): r for r in read(os.path.join(E, "el.tsv"))} if not p.returncode else {}
    check("eligibility: unreadable tables give rows, not a traceback", (
        p.returncode, el.get(("E1", "*"), {}).get("error", "")[:27],
        [(r["eligible"], r["reason"], r["error"][:28]) for k, r in sorted(el.items()) if k[0] == "E2"],
        el.get(("E3", "*"), {}).get("error", "")[:33]),
        (0, "study unreadable: TypeError", [("0", "b,d", "unreadable rows: ValueError(")] * 2,
         "study unreadable: AttributeError("))
    check("eligibility without --raw-list: no column e", "e" in read(os.path.join(E, "el.tsv"))[0], False)

    # 8. fetchlist.py, offline.
    F = os.path.join(root, "F")
    tsv(os.path.join(F, "studies.tsv"), ["study", "truth_kind", "truth"], [("PXD999911", "msms", "/x/msms.txt")])
    rec = lambda name, size=10, ck="ab" * 20: {"fileName": name, "fileSizeBytes": size, "checksum": ck,
                                               "fileCategory": {"value": "OTHER"}}
    names = ["txt.zip", "combined_A.zip", "txt-B.zip", "msms.txt", "msmsScans.txt", "S1_txt.7z", "parameters.txt",
             "mqpar.xml", "mqpar_old.xml", "README.txt", "run1.raw", "run2.RAW", "run1.mzML"]
    put(os.path.join(F, "sel", "files", "PXD999911.json"), json.dumps([rec(x) for x in names] + [rec("txt.zip")]))
    p = subprocess.run([sys.executable, "-I", "-B", os.path.join(common, "fetchlist.py"), F], capture_output=True,
                       text=True)
    got = [(r["kind"], r["file"]) for r in read(os.path.join(F, "sel", "author-files.tsv"))] if not p.returncode else []
    check("fetchlist: author and raw rows", (p.returncode, got), (0, [
        ("author", x) for x in sorted(["txt.zip", "combined_A.zip", "txt-B.zip", "msms.txt", "msmsScans.txt",
                                       "S1_txt.7z", "parameters.txt", "mqpar.xml"])] + [("raw", "run1.raw"),
                                                                                       ("raw", "run2.RAW")]))
    put(os.path.join(F, "sel", "files", "PXD999911.json"), json.dumps([rec("msms.txt"), rec("msms.txt", 11)]))
    os.unlink(os.path.join(F, "sel", "author-files.tsv"))
    p = subprocess.run([sys.executable, "-I", "-B", os.path.join(common, "fetchlist.py"), F], capture_output=True,
                       text=True)
    sys.path.insert(0, common)
    import fetchlist  # noqa: E402
    pages = [[{"fileName": f"f{i}"} for i in range(k, min(k + 2, 5))] for k in (0, 2, 4, 6)]
    fetchlist.get = lambda url: pages[int(url.rsplit("page=", 1)[1])]
    fetchlist.time.sleep = lambda s: None
    check("fetchlist: every page until an empty one (a server that caps the page size)",
          len(fetchlist.listing("PXD999912")), 5)
    check("fetchlist: a name listed twice with different sizes", (p.returncode, "listed twice" in p.stderr,
                                                                  os.path.exists(os.path.join(F, "sel", "author-files.tsv"))),
          (2, True, False))
finally:
    shutil.rmtree(root, ignore_errors=True)

for f in fails:
    print("FAIL", f)
print(f"{'FAILED' if fails else 'ok'} {n} checks")
sys.exit(1 if fails else 0)
