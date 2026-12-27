// OutputGuard: the input/output path guard (exact path, relative spelling,
// symlink, hard link, devices), the PartFile helper without the run's
// transaction (commit, discard, failure, mode kept, symlink kept, device
// written directly, next/adopt), and the run's atomic outputs (Outputs):
// nothing replaced before commit(), commit order, -out last, discard,
// removeAtCommit, stageInFolder, rename over an existing file (Windows:
// replaceFileAtomic), hard links of an earlier file keep it, a failed rename rolling
// back every output renamed before it, no temporary or backup file left, and
// SIGTERM/SIGINT removing the temporary files and still ending the process.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "OutputGuard.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
namespace Outputs = FASTag::Outputs;
using FASTag::PartFile;
using FASTag::PathGuard;
using FASTag::samePath;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok)
    {
      ++failures;
      std::cerr << "FAIL: " << what << "\n";
    }
  }
  // Text mode, as FASTag writes its outputs (and 1.11 did): on Windows a
  // stream writes CRLF, which reads back as "\n" here.
  std::string slurp(const fs::path& p)
  {
    std::ifstream f(p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
  }
  void put(const fs::path& p, const std::string& text)
  {
    std::ofstream f(p, std::ios::binary);
    f << text;
  }
  bool contains(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
  // The temporary and backup files of Outputs in @p dir.
  std::vector<std::string> leftovers(const fs::path& dir)
  {
    std::vector<std::string> v;
    std::error_code e;
    for (const auto& de : fs::directory_iterator(dir, e))
      if (Outputs::isTemporaryName(de.path().filename().string())) v.push_back(de.path().filename().string());
    return v;
  }
  std::string joined(const std::vector<std::string>& v)
  {
    std::string s;
    for (const auto& x : v) s += (s.empty() ? "" : ", ") + x;
    return s;
  }
}

#ifndef _WIN32
// The ignored-SIGTERM case runs in a fresh image of this binary (fork+exec),
// so the handlers' once-flag is still unused when its first output is staged:
// a forked child would inherit the parent's used flag and never reach the
// SIG_IGN check.
static int ignoredSigtermMode(const std::string& target)
{
  Outputs::start();
  const std::string w = Outputs::stage(target);
  if (w == target) return 3;
  std::ofstream os(w);
  struct sigaction now;
  if (sigaction(SIGTERM, nullptr, &now) != 0) return 6;
  if ((now.sa_flags & SA_SIGINFO) || now.sa_handler != SIG_IGN) return 7;
  raise(SIGTERM);
  os << "still here\n";
  os.close();
  std::string err;
  return Outputs::commit(err) ? 0 : 5;
}
#endif

int main(int argc, char** argv)
{
#ifndef _WIN32
  if (argc == 3 && std::string(argv[1]) == "--ignored-sigterm") return ignoredSigtermMode(argv[2]);
#else
  (void)argc;
  (void)argv;
#endif
#ifndef _WIN32
  // A background job may start with SIGINT ignored, which the handlers keep
  // ignored; the SIGINT case below needs it live. Before the first output is
  // staged, when the handlers are installed.
  signal(SIGINT, SIG_DFL);
#endif
  const char* tmp_env = std::getenv("TMPDIR");
  fs::path root = fs::path(tmp_env && *tmp_env ? tmp_env : fs::temp_directory_path().string())
                  / ("fastag-output-guard-" + std::to_string(
#ifndef _WIN32
                                                 static_cast<long>(getpid())
#else
                                                 0L
#endif
                                                     ));
  fs::remove_all(root);
  fs::create_directories(root);
  const std::string dir = root.string();
  const std::string in = dir + "/run.mzML", db = dir + "/db.fasta";
  put(in, "spectra\n");
  put(db, ">P1\nPEPTIDE\n");

  // ---- samePath --------------------------------------------------------------
  check(samePath(in, in), "exact path");
  check(samePath(in, dir + "/./sub/../run.mzML"), "relative spelling");
  check(!samePath(in, db), "two different files");
  check(!samePath(dir + "/none1.tsv", dir + "/none2.tsv"), "two absent files");
  check(samePath(dir + "/none.tsv", dir + "/./none.tsv"), "one absent file, two spellings");
#ifndef _WIN32
  fs::create_symlink(in, dir + "/link.mzML");
  check(samePath(dir + "/link.mzML", in), "symlink");
  fs::create_hard_link(in, dir + "/hard.mzML");
  check(samePath(dir + "/hard.mzML", in), "hard link");
  check(!samePath("/dev/null", "/dev/null"), "/dev/null twice is not a collision");
#endif

  // ---- PathGuard -------------------------------------------------------------
  {
    PathGuard g;
    g.input("in", in);
    g.input("fasta", db);
    g.input("recon_fasta", "");
    g.output("out", dir + "/tags.tsv");
    g.output("recon_out", "");
    check(g.check().empty(), "no collision: " + g.check());
  }
  {
    PathGuard g;
    g.input("in", in);
    g.output("out", dir + "/tags.tsv");
    g.output("out_spectra", in);
    check(g.check() == "-out_spectra (" + in + ") is the input file; writing it would destroy the input.",
          "output = -in message: " + g.check());
  }
  {
    PathGuard g;
    g.input("in", in);
    g.output("out", dir + "/s.tsv");
    g.output("recon_out", dir + "/s.tsv");
    check(g.check() == "-recon_out and -out name the same file (" + dir + "/s.tsv).",
          "two outputs message: " + g.check());
  }
  for (const std::string& alias : {db
#ifndef _WIN32
                                   , dir + "/dblink.fasta", dir + "/dbhard.fasta"
#endif
       })
  {
#ifndef _WIN32
    if (!fs::exists(dir + "/dblink.fasta")) fs::create_symlink(db, dir + "/dblink.fasta");
    if (!fs::exists(dir + "/dbhard.fasta")) fs::create_hard_link(db, dir + "/dbhard.fasta");
#endif
    PathGuard g;
    g.input("in", in);
    g.input("fasta", db);
    g.output("out", dir + "/t.tsv");
    g.output("recon_out", alias);
    check(g.check() == "-recon_out (" + alias + ") is the -fasta file; writing it would destroy that input.",
          "output = -fasta via " + alias + ": " + g.check());
  }
  {
    // Inputs are checked before earlier outputs, -in first.
    PathGuard g;
    g.input("in", in);
    g.input("fasta", db);
    g.output("out", db);
    check(contains(g.check(), "is the -fasta file"), "first output against -fasta: " + g.check());
  }
  // ---- PartFile without the transaction (unit use) --------------------------
  check(!Outputs::active(), "no transaction before start()");
  check(Outputs::stage(dir + "/plain.tsv") == dir + "/plain.tsv", "without the transaction stage() is the path");
  {
    const std::string fin = dir + "/new.tsv";
    {
      PartFile pf(fin);
      std::ofstream os;
      check(pf.open(os), "open: " + pf.error());
      const fs::path w(pf.writePath());
      check(w.parent_path() == fs::path(dir), "the temporary file is beside the target");
      check(Outputs::isTemporaryName(w.filename().string()), "a temporary file name: " + w.filename().string());
      check(contains(w.filename().string(), ".new.tsv.fastag-tmp-") && w.extension() == ".tsv",
            "hidden, names the output, keeps its extension: " + w.filename().string());
      os << "row\n";
      os.close();
      check(!fs::exists(fin), "the target does not exist before commit");
      check(fs::exists(w), "the temporary file exists while writing");
      check(pf.commit(), "commit: " + pf.error());
    }
    check(slurp(fin) == "row\n", "committed content");
    check(leftovers(dir).empty(), "no temporary file after commit: " + joined(leftovers(dir)));
  }
  {
    const std::string fin = dir + "/old.tsv";
    put(fin, "old\n");
    {
      PartFile pf(fin);
      std::ofstream os;
      check(pf.open(os), "open over an existing file");
      os << "half";
      os.close();
      // destroyed without commit
    }
    check(slurp(fin) == "old\n", "an uncommitted write leaves the old file");
    check(leftovers(dir).empty(), "an uncommitted write leaves no temporary file");
  }
  {
    // Path-based writer: begin(), write writePath(), commit().
    const std::string fin = dir + "/bypath.tsv";
    PartFile pf(fin);
    check(pf.begin(), "begin");
    put(pf.writePath(), "by path\n");
    check(pf.commit(), "commit by path");
    check(slurp(fin) == "by path\n", "path-based content");
  }
  {
    // A pass that rewrites the output: next() and adopt().
    const std::string fin = dir + "/rewrite.tsv";
    PartFile pf(fin);
    std::ofstream os;
    check(pf.open(os), "open rewrite");
    os << "first\n";
    os.close();
    const std::string first = pf.writePath();
    const std::string nx = pf.next();
    check(!nx.empty() && nx != first, "next() is another temporary file");
    put(nx, slurp(first) + "second\n");
    check(pf.adopt(nx), "adopt: " + pf.error());
    check(!fs::exists(first) && pf.writePath() == nx, "adopt removes the previous temporary file");
    check(pf.commit(), "commit rewrite");
    check(slurp(fin) == "first\nsecond\n", "rewritten content");
    check(leftovers(dir).empty(), "no temporary file after a rewrite: " + joined(leftovers(dir)));
  }
  {
    const std::string fin = dir + "/nodir/x.tsv";
    PartFile pf(fin);
    std::ofstream os;
    check(!pf.open(os), "open in a missing directory fails");
    check(!pf.error().empty(), "with an error message");
  }
#ifndef _WIN32
  {
    // Mode of an existing target kept; a symlink stays a link.
    const std::string fin = dir + "/mode.tsv";
    put(fin, "old\n");
    chmod(fin.c_str(), 0640);
    PartFile pf(fin);
    std::ofstream os;
    check(pf.open(os), "open mode");
    os << "new\n";
    os.close();
    check(pf.commit(), "commit mode");
    struct stat st;
    stat(fin.c_str(), &st);
    check((st.st_mode & 0777) == 0640, "mode 0640 kept");

    const std::string real = dir + "/real.tsv", link = dir + "/lnk.tsv";
    put(real, "old\n");
    fs::create_symlink(real, link);
    PartFile pl(link);
    std::ofstream ol;
    check(pl.open(ol), "open through a symlink");
    check(fs::path(pl.writePath()).parent_path() == fs::path(real).parent_path()
              && contains(pl.writePath(), ".real.tsv.fastag-tmp-"),
          "the temporary file sits next to the link's target: " + pl.writePath());
    ol << "via link\n";
    ol.close();
    check(pl.commit(), "commit through a symlink");
    check(fs::is_symlink(link), "the symlink stays a link");
    check(slurp(real) == "via link\n", "the link's target got the data");

    PartFile pn("/dev/null");
    std::ofstream on;
    check(pn.open(on), "open /dev/null");
    check(pn.direct() && pn.writePath() == "/dev/null", "/dev/null is written directly");
    on << "x";
    on.close();
    check(pn.commit(), "commit /dev/null");
    check(fs::exists("/dev/null") && !fs::is_regular_file("/dev/null"), "/dev/null left alone");
  }
#endif

  // ---- the run's transaction ---------------------------------------------------
  const fs::path tdir = root / "tx";
  fs::create_directories(tdir);
  const std::string A = (tdir / "a.tsv").string(), B = (tdir / "b.tsv").string(), C = (tdir / "c.tsv").string();
  const auto reset = [&] {
    for (const auto& de : fs::directory_iterator(tdir))
    {
      std::error_code e;
      fs::permissions(de.path(), fs::perms::owner_all, fs::perm_options::add, e);
      fs::remove_all(de.path(), e);
    }
    put(A, "old a\n");
    put(B, "old b\n");
  };
  {
    // Commit: nothing replaced before it; then every output, no file left over.
    reset();
    Outputs::start();
    check(Outputs::active(), "start() opens the transaction");
    const std::string wa = Outputs::stage(A), wb = Outputs::stage(B), wc = Outputs::stage(C, /*last=*/true);
    check(wa != A && wb != B && wc != C, "staged outputs write temporary files");
    check(Outputs::stage(A).empty(), "staging one output twice is refused");
    check(Outputs::current(A) == wa && Outputs::current(dir + "/none") == dir + "/none", "current()");
    put(wa, "new a\n");
    put(wb, "new b\n");
    put(wc, "new c\n");
    check(slurp(A) == "old a\n" && slurp(B) == "old b\n" && !fs::exists(C), "nothing replaced before commit()");
#ifndef _WIN32
    chmod(A.c_str(), 0604);
    fs::create_hard_link(B, tdir / "b-hardlink.tsv");
#else
    fs::create_hard_link(B, tdir / "b-hardlink.tsv");
#endif
    std::string err;
    check(Outputs::commit(err), "commit: " + err);
    check(!Outputs::active(), "the transaction ends with commit()");
    check(slurp(A) == "new a\n" && slurp(B) == "new b\n" && slurp(C) == "new c\n",
          "every output replaced (rename over an existing file)");
    check(slurp(tdir / "b-hardlink.tsv") == "old b\n", "another hard link keeps the earlier file");
#ifndef _WIN32
    struct stat st;
    stat(A.c_str(), &st);
    check((st.st_mode & 0777) == 0604, "the earlier file's mode kept");
#endif
    check(leftovers(tdir).empty(), "no temporary or backup file after commit: " + joined(leftovers(tdir)));
  }
  {
    // Discard: every temporary file goes, the earlier files stay.
    reset();
    Outputs::start();
    put(Outputs::stage(A), "new a\n");
    put(Outputs::stage(C), "new c\n");
    Outputs::discard();
    check(!Outputs::active(), "the transaction ends with discard()");
    check(slurp(A) == "old a\n" && slurp(B) == "old b\n" && !fs::exists(C), "discard leaves the earlier files");
    check(leftovers(tdir).empty(), "no temporary file after discard: " + joined(leftovers(tdir)));
  }
  {
    // drop, next/adopt and stageInFolder in one commit; a stageInFolder
    // file the writer did not write is not committed.
    reset();
    Outputs::start();
    const std::string wa = Outputs::stage(A);
    put(wa, "1\n");
    const std::string nx = Outputs::next(A);
    put(nx, "1\n2\n");
    check(Outputs::adopt(A, nx) && !fs::exists(wa), "adopt within the transaction");
    put(Outputs::stage(C), "dropped\n");
    Outputs::drop(C);
    const std::string folder = Outputs::stageInFolder(tdir.string(), "FASTag.ctd");
    check(folder != tdir.string() && fs::is_directory(folder), "stageInFolder makes a temporary folder");
    put(fs::path(folder) / "FASTag.ctd", "ctd\n");
    const std::string unwritten = Outputs::stageInFolder(tdir.string(), "b.tsv");
    check(fs::is_directory(unwritten), "a second stageInFolder folder");
    std::string err;
    check(Outputs::commit(err), "commit: " + err);
    check(slurp(A) == "1\n2\n", "the adopted file committed");
    check(slurp(B) == "old b\n" && !fs::exists(unwritten), "a file the writer did not write is not committed");
    check(!fs::exists(C), "a dropped output is not written");
    check(slurp(tdir / "FASTag.ctd") == "ctd\n" && !fs::exists(folder), "stageInFolder committed, folder gone");
    check(leftovers(tdir).empty(), "no temporary file: " + joined(leftovers(tdir)));
  }
  {
    // A failed commit: the entry that is no longer a regular file stops it;
    // every output renamed before it is put back (one that did not exist is
    // removed again).
    reset();
    Outputs::start();
    put(Outputs::stage(A), "new a\n");
    put(Outputs::stage(C), "new c\n");  // new: did not exist
    put(Outputs::stage(B), "new b\n");
    fs::remove(B);
    fs::create_directories(fs::path(B) / "sub");
    std::string err;
    check(!Outputs::commit(err), "a commit onto a folder fails");
    check(contains(err, "no longer a regular file") && contains(err, "No output of this run was kept"),
          "the failure message: " + err);
    check(slurp(A) == "old a\n", "an output renamed before the failure is put back");
    check(!fs::exists(C), "an output that did not exist is removed again");
    check(leftovers(tdir).empty(), "no temporary or backup file after a failed commit: " + joined(leftovers(tdir)));
  }
  {
    // A failed rename itself (not a pre-check) of the last output, after
    // two have been renamed: the injected failure (FASTAG_TEST_FAIL_RENAME,
    // every platform) and, on Windows, a target held open without
    // FILE_SHARE_DELETE for the whole commit (no rename can replace it;
    // replaceFileAtomic gives up after its ~1.5 s of retries).
    for (int variant = 0; variant < 2; ++variant)
    {
#ifndef _WIN32
      if (variant == 1) break;
#endif
      reset();
      const std::string D = (tdir / "d.tsv").string();
      put(D, "old d\n");
      Outputs::start();
      put(Outputs::stage(A), "new a\n");
      put(Outputs::stage(B), "new b\n");
      put(Outputs::stage(D, /*last=*/true), "new d\n");
      put(Outputs::stage(C), "new c\n");  // staged after D, renamed before it (D is last)
      std::string err;
      bool ok;
      if (variant == 0)
      {
#ifdef _WIN32
        _putenv_s("FASTAG_TEST_HOOKS", "1");
        _putenv_s("FASTAG_TEST_FAIL_RENAME", "d.tsv");
#else
        setenv("FASTAG_TEST_HOOKS", "1", 1);
        setenv("FASTAG_TEST_FAIL_RENAME", "d.tsv", 1);
#endif
        ok = Outputs::commit(err);
#ifdef _WIN32
        _putenv_s("FASTAG_TEST_FAIL_RENAME", "");
#else
        unsetenv("FASTAG_TEST_FAIL_RENAME");
#endif
      }
      else
      {
        std::ifstream hold(D);
        ok = Outputs::commit(err);
      }
      check(!ok, "a rename that fails fails the commit (variant " + std::to_string(variant) + ")");
      check(contains(err, "Cannot rename") && contains(err, "No output of this run was kept"),
            "the rename failure message: " + err);
      // The reader that held D through the retries: the OS reason, then who
      // may hold it and what to do (ReplaceFile.h replaceFileFailure).
      if (variant == 1)
        check(contains(err, "has d.tsv open, close it and run again"), "the held-target hint: " + err);
      check(slurp(A) == "old a\n" && slurp(B) == "old b\n" && slurp(D) == "old d\n" && !fs::exists(C),
            "every earlier file is back after a failed rename (variant " + std::to_string(variant) + ")");
      check(leftovers(tdir).empty(), "no temporary or backup file after a failed rename: " + joined(leftovers(tdir)));
    }
  }
  {
    // The format suffix comes from the name given: a dot file (".mzid"), a
    // compression suffix in any case, a symlink to a file without one.
    reset();
    Outputs::start();
    const std::string dotfile = (tdir / ".mzid").string(), packed = (tdir / "x.mzML.GZ").string();
    const std::string ds = Outputs::stage(dotfile);
    check(fs::path(ds).filename().string().size() > 5 && ds.substr(ds.size() - 5) == ".mzid",
          "a dot file keeps its suffix: " + ds);
    const std::string ps = Outputs::stage(packed);
    check(ps.size() > 8 && ps.substr(ps.size() - 8) == ".mzML.GZ", "a compression suffix keeps two parts: " + ps);
#ifndef _WIN32
    put(tdir / "plainfile", "x\n");
    fs::create_symlink(tdir / "plainfile", tdir / "ids.idXML");
    const std::string ls = Outputs::stage((tdir / "ids.idXML").string());
    check(ls.size() > 6 && ls.substr(ls.size() - 6) == ".idXML", "a link's own suffix is kept: " + ls);
#endif
    Outputs::discard();
    check(leftovers(tdir).empty(), "no temporary file after the suffix cases: " + joined(leftovers(tdir)));
  }
#ifndef _WIN32
  if (geteuid() != 0)
  {
    // No temporary file possible (a read-only folder holding a writable
    // file): the output is not written at all, never in place.
    reset();
    const fs::path ro = tdir / "ro";
    fs::create_directories(ro);
    put(ro / "t.tsv", "old\n");
    chmod(ro.c_str(), 0555);
    Outputs::start();
    check(Outputs::stage((ro / "t.tsv").string()).empty(), "stage() in a read-only folder returns \"\"");
    PartFile pf((ro / "t.tsv").string());
    std::ofstream os;
    check(!pf.open(os), "a PartFile in a read-only folder does not open");
    std::string err;
    check(Outputs::commit(err), "commit with nothing staged: " + err);
    chmod(ro.c_str(), 0755);
    check(slurp(ro / "t.tsv") == "old\n", "the file in the read-only folder is untouched");
  }
  for (const char* hook : {"FASTAG_TEST_SIGNAL_AT_RENAME", "FASTAG_TEST_SIGNAL_AT_SYNC"})
  {
    // A signal pending during the commit (FASTAG_TEST_SIGNAL_AT_RENAME
    // raises SIGTERM on the committing thread, where it is blocked, before
    // the second rename): the commit rolls back, then the signal ends the
    // process. The earlier files are as they were.
    reset();
    const pid_t pid = fork();
    if (pid == 0)
    {
      setenv("FASTAG_TEST_HOOKS", "1", 1);
      setenv(hook, "b.tsv", 1);  // at the second rename, or once every rename is done
      Outputs::start();
      put(Outputs::stage(A), "new a\n");
      put(Outputs::stage(B), "new b\n");
      put(Outputs::stage(C), "new c\n");
      std::string err;
      const bool ok = Outputs::commit(err);
      _exit(ok ? 10 : 11);  // not reached: SIGTERM ends the process on unblocking
    }
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM,
          std::string(hook) + ": a signal during the commit ends the process (status " + std::to_string(status) + ")");
    check(slurp(A) == "old a\n" && slurp(B) == "old b\n" && !fs::exists(C),
          "a signal during the commit leaves the earlier files");
    check(leftovers(tdir).empty(), "no temporary or backup file after a signal in the commit: " + joined(leftovers(tdir)));
  }
#endif
#ifndef _WIN32  // MAX_PATH: the runner's temp folder plus 200 characters is already too long
  {
    // A name that does not fit beside its temporary suffix is cut, the
    // extension kept.
    reset();
    const std::string long_name = (tdir / (std::string(200, 'x') + ".mzid")).string();
    Outputs::start();
    const std::string w = Outputs::stage(long_name);
    check(w != long_name && fs::path(w).extension() == ".mzid" && fs::path(w).filename().string().size() < 200,
          "a long name's temporary file: " + fs::path(w).filename().string());
    put(w, "x\n");
    std::string err;
    check(Outputs::commit(err) && slurp(long_name) == "x\n", "long name committed: " + err);
  }
#endif
#ifndef _WIN32
  for (const int sig : {SIGTERM, SIGINT})
  {
    // A signal while outputs are staged: the temporary files go, the earlier
    // file stays, and the process still dies of the signal.
    reset();
    int pipefd[2];
    check(pipe(pipefd) == 0, "pipe");
    const pid_t pid = fork();
    if (pid == 0)
    {
      close(pipefd[0]);
      Outputs::start();
      std::ofstream os(Outputs::stage(A));
      std::ofstream oc(Outputs::stage(C, true));
      os << "partial" << std::flush;
      oc << "partial" << std::flush;
      const char c = 'r';
      if (write(pipefd[1], &c, 1) != 1) _exit(4);
      for (;;) pause();
    }
    close(pipefd[1]);
    char c = 0;
    check(read(pipefd[0], &c, 1) == 1 && c == 'r', "child ready");
    close(pipefd[0]);
    check(leftovers(tdir).size() == 2, "the child's temporary files exist before the signal");
    kill(pid, sig);
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFSIGNALED(status) && WTERMSIG(status) == sig,
          "the child died of signal " + std::to_string(sig) + " (status " + std::to_string(status) + ")");
    check(leftovers(tdir).empty(), "the signal removed the temporary files: " + joined(leftovers(tdir)));
    check(slurp(A) == "old a\n" && !fs::exists(C), "the signal left the earlier files as they were");
  }
  {
    // SIGTERM ignored by the parent stays ignored. SIG_IGN survives exec; the
    // re-executed test binary stages its first output under it.
    const std::string target = dir + "/ign.tsv";
    const pid_t pid = fork();
    if (pid == 0)
    {
      signal(SIGTERM, SIG_IGN);
      char mode[] = "--ignored-sigterm";
      char* args[] = {argv[0], mode, const_cast<char*>(target.c_str()), nullptr};
      execv(argv[0], args);
      _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    check(WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "an ignored SIGTERM stays ignored (child status " + std::to_string(status) + ")");
    check(slurp(dir + "/ign.tsv") == "still here\n", "ignored-SIGTERM content");
  }
#endif

  // ---- Outputs::WriteBehind --------------------------------------------------
  // The bytes of a file written while its write-back runs are the bytes
  // written (a step and a part, so the thread starts the write-back of a
  // whole step; each 1000-byte chunk carries its own letter, so a lost or
  // moved chunk shows); an empty path, a missing file and a second stop()
  // do nothing.
  {
    const std::string wb = dir + "/write-behind.tsv";
    const long long total = Outputs::WriteBehind::WRITE_BEHIND_STEP + 12345;
    const auto letter = [](long long n) { return static_cast<char>('a' + (n / 1000) % 26); };
    {
      std::ofstream o(wb, std::ios::binary);
      Outputs::WriteBehind behind(wb);
      for (long long n = 0; n < total; n += 1000)
      {
        const std::string chunk(static_cast<size_t>(std::min<long long>(1000, total - n)), letter(n));
        o.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        if (n % (8ll << 20) == 0) o.flush();
      }
      o.flush();
      std::this_thread::sleep_for(std::chrono::milliseconds(200));  // a few of the thread's rounds
      behind.stop();
      behind.stop();
    }
    std::ifstream r(wb, std::ios::binary);
    std::vector<char> buf(1000);
    long long n = 0;
    bool same = true;
    while (same && (r.read(buf.data(), 1000), r.gcount() > 0))
    {
      for (std::streamsize i = 0; i < r.gcount(); ++i) same = same && buf[static_cast<size_t>(i)] == letter(n);
      n += r.gcount();
    }
    check(same && n == total, "WriteBehind: the file holds exactly the bytes written");
    r.close();
    { Outputs::WriteBehind none(""); }
    { Outputs::WriteBehind missing(dir + "/no-such-file.tsv"); }
    fs::remove(wb);
  }

  fs::remove_all(root);
  if (failures)
  {
    std::cerr << failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "output_guard_test: all checks passed\n";
  return 0;
}
