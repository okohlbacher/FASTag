// Output safety: the input/output path guard and the run's atomic outputs.
// See OutputGuard.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "OutputGuard.h"

#include "Platform.h"
#include "ReplaceFile.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <random>
#include <set>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace FASTag
{
  bool samePath(const std::string& a, const std::string& b)
  {
    std::error_code ea, eb;
#ifdef _WIN32
    // NUL (Git Bash passes /dev/null as nul) has no file status on Windows.
    for (const std::string* x : {&a, &b})
    {
      std::string f = fs::path(*x).stem().string();
      for (char& c : f) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if (f == "nul") return false;
    }
#endif
    // A device (/dev/null, /dev/stdout) or other non-regular file may be
    // named twice: writing it truncates nothing.
    for (const std::string* x : {&a, &b})
    {
      std::error_code e;
      const auto st = fs::status(*x, e);
      if (!e && fs::exists(st) && !fs::is_regular_file(st)) return false;
    }
    if (fs::exists(a, ea) && fs::exists(b, eb))
    {
      std::error_code e;
      if (fs::equivalent(a, b, e)) return true;
    }
    const fs::path ca = fs::weakly_canonical(a, ea), cb = fs::weakly_canonical(b, eb);
    return !ea && !eb && ca == cb;
  }


  namespace
  {
    // `path` with symlinks followed (up to 40 hops, like the kernel), kept
    // relative when the links are relative. A dangling link resolves to the
    // file it would create.
    fs::path resolveTarget(const fs::path& path)
    {
      fs::path p(path);
      for (int hop = 0; hop < 40; ++hop)
      {
        std::error_code e;
        const auto st = fs::symlink_status(p, e);
        if (e || !fs::is_symlink(st)) break;
        const fs::path t = fs::read_symlink(p, e);
        if (e) break;
        p = t.is_absolute() ? t : p.parent_path() / t;
      }
      return p;
    }

    // True when the target exists and is not a regular file (a device, FIFO,
    // directory), or is Windows' NUL: such a target is written directly.
    bool writesDirect(const fs::path& target)
    {
#ifndef _WIN32
      // /dev/stdout, /dev/fd/N, /proc/self/fd/N: a stream of this process,
      // even when it is redirected to a regular file (whose folder is not
      // /dev/fd: no temporary file can sit beside it).
      const std::string t = target.string();
      if (t.rfind("/dev/", 0) == 0 || t.rfind("/proc/", 0) == 0) return true;
#endif
#ifdef _WIN32
      std::wstring f = target.stem().wstring();
      for (wchar_t& c : f) c = static_cast<wchar_t>(std::towlower(c));
      if (f == L"nul") return true;
#endif
      std::error_code e;
      const auto st = fs::status(target, e);
      return !e && fs::exists(st) && !fs::is_regular_file(st);
    }

    std::string randomTag()
    {
      static std::atomic<unsigned> seq{0};
      static std::mutex mu;
      static std::mt19937 gen = [] {
        std::random_device rd;
        std::seed_seq s{rd(), rd(), static_cast<unsigned>(processId())};
        return std::mt19937(s);
      }();
      unsigned v;
      {
        std::lock_guard<std::mutex> lock(mu);
        v = gen() ^ (seq++ * 2654435761u);
      }
      char buf[9];
      std::snprintf(buf, sizeof buf, "%08x", v);
      return buf;
    }

    // The suffix OpenMS's writers read the format off (FileHandler::
    // getTypeByFileName): from the last '.' of the name the caller gave (a
    // dot file such as ".mzid" included), two parts for a compression
    // suffix (".mzML.gz"), any case.
    fs::path::string_type formatSuffix(const fs::path& named)
    {
      const fs::path::string_type n = named.filename().native();
      const auto dot = n.rfind(fs::path::value_type('.'));
      if (dot == fs::path::string_type::npos) return fs::path::string_type();
      // Compression suffixes are stripped one after another, as OpenMS does
      // (".idXML.gz.gz" is idXML).
      auto start = dot;
      for (;;)
      {
        fs::path::string_type low = n.substr(start);
        const auto next = low.find(fs::path::value_type('.'), 1);
        if (next != fs::path::string_type::npos) low.resize(next);
        for (auto& c : low)
          if (c >= 'A' && c <= 'Z') c = static_cast<fs::path::value_type>(c - 'A' + 'a');
        bool packed = false;
        for (const char* z : {".gz", ".bz2", ".xz", ".zst", ".zip"}) packed = packed || low == fs::path(z).native();
        if (!packed || start == 0) break;
        const auto prev = n.rfind(fs::path::value_type('.'), start - 1);
        if (prev == fs::path::string_type::npos) break;
        start = prev;
      }
      return n.substr(start);
    }

    // `.<name>.fastag-<kind>-<pid>-<random><suffix>` beside @p target. The
    // name part is cut to 120 code units (at a character boundary), so that
    // the temporary name stays within the 255 a file name may have; the
    // suffix is formatSuffix(@p named) ("" for a backup).
    fs::path tempBeside(const fs::path& target, const char* kind, const fs::path& named = fs::path())
    {
      fs::path::string_type name = target.filename().native();
      if (name.size() > 120)
      {
        name.resize(120);
#ifdef _WIN32
        if (!name.empty() && name.back() >= 0xD800 && name.back() <= 0xDBFF) name.pop_back();
#else
        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
        if (!name.empty() && static_cast<unsigned char>(name.back()) >= 0xC0) name.pop_back();
#endif
      }
      fs::path n(".");
      n += fs::path(name);
      n += std::string(".fastag-") + kind + "-" + std::to_string(processId()) + "-" + randomTag();
      // A suffix too long to be a format (a dotted name): none.
      if (!named.empty())
      {
        const fs::path::string_type sfx = formatSuffix(named);
        if (sfx.size() <= 40) n += fs::path(sfx);
      }
      return target.parent_path() / n;
    }

    std::string lastError()
    {
#ifdef _WIN32
      return std::system_category().message(static_cast<int>(GetLastError()));
#else
      return std::strerror(errno);
#endif
    }

    // Creates @p p as a new, empty file (never through an existing name or
    // link), with the permission bits of @p like when that is a regular
    // file (POSIX), so the data are never more readable than the file they
    // replace.
    bool createExclusive(const fs::path& p, const fs::path& like, std::string& why)
    {
#ifdef _WIN32
      (void)like;
      HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (h == INVALID_HANDLE_VALUE)
      {
        why = lastError();
        return false;
      }
      CloseHandle(h);
      return true;
#else
      const int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
      if (fd < 0)
      {
        why = std::strerror(errno);
        return false;
      }
      struct stat st;
      if (::stat(like.c_str(), &st) == 0 && S_ISREG(st.st_mode)) ::fchmod(fd, st.st_mode & 07777);
      ::close(fd);
      return true;
#endif
    }

    // Replaces @p to by @p from in one step (an existing @p to included).
    bool replaceFile(const fs::path& from, const fs::path& to, std::string& why)
    {
      if (FASTag::replaceFileAtomic(from, to, true)) return true;
      why = FASTag::replaceFileFailure(to);
      return false;
    }

    // A second name for @p from at @p to: a hard link, or a copy where the
    // file system has none.
    bool linkOrCopy(const fs::path& from, const fs::path& to, std::string& why)
    {
#ifdef _WIN32
      if (CreateHardLinkW(to.c_str(), from.c_str(), nullptr) != 0) return true;
      if (CopyFileW(from.c_str(), to.c_str(), TRUE) != 0) return true;
#else
      if (::link(from.c_str(), to.c_str()) == 0) return true;
      std::error_code e;
      if (fs::copy_file(from, to, fs::copy_options::none, e)) return true;
      if (e)
      {
        why = e.message();
        return false;
      }
#endif
      why = lastError();
      return false;
    }

    // Flushes @p p's data to the disk. An I/O error fails; a file system that
    // cannot sync (EINVAL) does not.
    bool syncFile(const fs::path& p, std::string& why)
    {
#ifdef _WIN32
      HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (h == INVALID_HANDLE_VALUE)
      {
        why = lastError();
        return false;
      }
      const bool ok = FlushFileBuffers(h) != 0;
      if (!ok) why = lastError();
      CloseHandle(h);
      return ok;
#else
      int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
      if (fd < 0 && errno == EACCES) fd = ::open(p.c_str(), O_WRONLY | O_CLOEXEC);  // a write-only (0200) output
      if (fd < 0)
      {
        why = std::strerror(errno);
        return false;
      }
      int rc;
      do rc = ::fsync(fd);
      while (rc != 0 && errno == EINTR);
      const int err = errno;
      ::close(fd);
      if (rc != 0 && err != EINVAL && err != ENOTSUP && err != EROFS)
      {
        why = std::strerror(err);
        return false;
      }
      return true;
#endif
    }

    // The folder's new names on the disk; an I/O error fails (a folder that
    // cannot be opened or synced at all does not).
    bool syncFolder(const fs::path& dir, std::string& why)
    {
#ifndef _WIN32
      const int fd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_CLOEXEC);
      if (fd < 0)
      {
        // A folder this user may write but not read (0333) cannot be
        // synced: best effort, as before 1.16.6. Any other error fails.
        if (errno == EACCES || errno == EPERM) return true;
        why = std::strerror(errno);
        return false;
      }
      int rc;
      do rc = ::fsync(fd);
      while (rc != 0 && errno == EINTR);
      const int err = errno;
      ::close(fd);
      if (rc != 0 && err != EINVAL && err != ENOTSUP && err != EROFS && err != EBADF)
      {
        why = std::strerror(err);
        return false;
      }
#else
      (void)dir;
      (void)why;
#endif
      return true;
    }

    void removeQuiet(const fs::path& p) noexcept
    {
      std::error_code e;
      fs::remove(p, e);
    }

    // Test hooks (test/output_guard_test.cpp, test/atomic_outputs_cli_test.sh),
    // live only with FASTAG_TEST_HOOKS=1 as well: the value of @p name.
    const char* testHook(const char* name)
    {
      const char* on = std::getenv("FASTAG_TEST_HOOKS");
      if (!on || std::strcmp(on, "1") != 0) return nullptr;
      const char* v = std::getenv(name);
      return v && *v ? v : nullptr;
    }

    // ---- the temporary files the signal handlers remove -------------------
    //
    // Fixed storage, so a handler touches no allocator: a slot is claimed
    // under the mutex (never taken in a handler) and published by its atomic
    // state. A file that finds no free slot, or whose path is too long, is
    // still written; it is just not removed on a signal.
    constexpr int SLOTS = 256;
    constexpr std::size_t PATH_BUFFER_MAX = 4096;
    enum SlotKind : int { FREE = 0, FILE_SLOT = 1, FOLDER_SLOT = 2 };
    struct Slot
    {
      std::atomic<int> live{FREE};
      fs::path::value_type path[PATH_BUFFER_MAX];
    };
    std::array<Slot, SLOTS> g_slots;
    std::mutex g_slots_mu;
    static_assert(std::atomic<int>::is_always_lock_free, "the signal handlers need a lock-free flag");

    int registerSlot(const fs::path& p, SlotKind kind)
    {
      const fs::path::string_type& s = p.native();
      if (s.size() >= PATH_BUFFER_MAX) return -1;
      std::lock_guard<std::mutex> lock(g_slots_mu);
      for (int i = 0; i < SLOTS; ++i)
      {
        if (g_slots[i].live.load(std::memory_order_acquire) != FREE) continue;
        std::copy(s.begin(), s.end(), g_slots[i].path);
        g_slots[i].path[s.size()] = 0;
        g_slots[i].live.store(kind, std::memory_order_release);
        return i;
      }
      return -1;
    }

    void releaseSlot(int& slot) noexcept
    {
      if (slot >= 0) g_slots[slot].live.store(FREE, std::memory_order_release);
      slot = -1;
    }

    // ---- the run's outputs --------------------------------------------------

    // IDLE: no transaction (or it ended); OPEN: stage() stages; COMMITTING:
    // commit() renames; ABORTED: a signal handler removed the temporary
    // files. ABORTED still stages (a handler that returned, of an embedding
    // program, lets the run go on): nothing is ever written to a final name,
    // and commit() refuses.
    enum Phase : int { IDLE = 0, OPEN = 1, COMMITTING = 2, ABORTED = 3 };
    std::atomic<int> g_phase{IDLE};
    // Set by a handler that ran while commit() renamed: commit() rolls back.
    std::atomic<bool> g_interrupt{false};
    // Set once commit() has put every output in place: a termination signal
    // from then on (one that arrived during the commit and was blocked, or a
    // later one) is ignored, so the run ends with exit 0 as a success, never
    // as interrupted with all its outputs new (decision 17).
    std::atomic<bool> g_committed{false};
    // Set once commit() has begun to rename (its phase COMMITTING): from then
    // on the commit, not the Windows stop watcher, ends the run (it rolls
    // back or finishes; main() returns 143 or 0).
    std::atomic<bool> g_commit_started{false};
    static_assert(std::atomic<bool>::is_always_lock_free, "the signal handlers need a lock-free flag");

    struct Temp
    {
      fs::path path;
      int slot = -1;
    };
    struct Entry
    {
      std::string key;           ///< the path as the caller named it
      fs::path target;           ///< the file the rename replaces (key with symlinks followed)
      Temp tmp;                  ///< the current data
      std::vector<Temp> extra;   ///< next()'s files not adopted (yet)
      Temp folder;               ///< stageInFolder(): the folder holding tmp
      bool last = false;         ///< committed after the others
    };
    std::mutex g_mu;
    std::vector<Entry> g_entries;

    Entry* find(const std::string& key)
    {
      for (Entry& e : g_entries)
        if (e.key == key) return &e;
      return nullptr;
    }

    // Also files a writer made beside its temporary file and left (OpenMS's
    // mzPeak writer builds `<file>.tmp-…` and renames it): every name in the
    // folder that starts with `<temporary file name>.tmp-`. Not in a handler.
    void removeTemp(Temp& t, bool folder = false) noexcept
    {
      if (!t.path.empty())
      {
        std::error_code e;
        if (folder) fs::remove_all(t.path, e);
        else
        {
          fs::remove(t.path, e);
          try
          {
            fs::path::string_type stem = t.path.filename().native();
            stem += fs::path(".tmp-").native();
            const fs::path dir = t.path.parent_path().empty() ? fs::path(".") : t.path.parent_path();
            std::vector<fs::path> nested;
            for (const auto& de : fs::directory_iterator(dir, e))
            {
              const fs::path::string_type n = de.path().filename().native();
              if (n.size() > stem.size() && n.compare(0, stem.size(), stem) == 0) nested.push_back(de.path());
            }
            for (const fs::path& p : nested) fs::remove(p, e);
          }
          catch (...)
          {
          }
        }
      }
      releaseSlot(t.slot);
      t.path.clear();
    }

    void removeEntryFiles(Entry& e) noexcept
    {
      removeTemp(e.tmp);
      for (Temp& t : e.extra) removeTemp(t);
      e.extra.clear();
      removeTemp(e.folder, true);
    }

    // A new temporary file beside @p target, registered for the handlers.
    bool newTemp(const fs::path& target, const fs::path& named, Temp& out, std::string& why)
    {
      for (int attempt = 0; attempt < 8; ++attempt)
      {
        Temp t;
        t.path = tempBeside(target, "tmp", named);
        // Registered once created (a handler never unlinks a name that was
        // someone else's); a temporary file without a slot is not made.
        if (createExclusive(t.path, target, why))
        {
          t.slot = registerSlot(t.path, FILE_SLOT);
          if (t.slot >= 0)
          {
            out = t;
            return true;
          }
          removeQuiet(t.path);
          why = "too many temporary files";
          return false;
        }
        std::error_code e;
        if (!fs::exists(fs::symlink_status(t.path, e))) break;  // not a name clash: give up
      }
      return false;
    }

    void installHandlers();
    std::once_flag g_install_once;

    enum class Staged { STAGED, DIRECT, FAILED };

    // stage() and PartFile::begin(): the temporary file for @p key in @p out.
    // DIRECT: a device or other non-regular file, written as itself.
    // FAILED: no temporary file can be made beside it (an error is printed
    // when the folder exists; a missing folder is left to the writer's own
    // error): the output is not written, never written in place.
    Staged stageImpl(const std::string& key, bool last, std::string& out)
    {
      out.clear();
      if (key.empty()) return Staged::FAILED;
      std::lock_guard<std::mutex> lock(g_mu);
      // A second writer for one output (the collision guard covers the
      // options; this is for anything else, FASTAG_SPECIES_DUMP): refused.
      bool twice = find(key) != nullptr;
      for (size_t i = 0; !twice && i < g_entries.size(); ++i) twice = samePath(g_entries[i].key, key);
      if (twice)
      {
        std::cerr << "Error: " << key << " is written twice in this run." << std::endl;
        return Staged::FAILED;
      }
      const fs::path target = resolveTarget(fs::path(key));
      if (writesDirect(fs::path(key)) || writesDirect(target))
      {
        out = key;
        return Staged::DIRECT;
      }
      std::call_once(g_install_once, installHandlers);
      g_entries.reserve(g_entries.size() + 1);  // the push_back below cannot throw
      Entry e;
      e.key = key;
      e.target = target;
      e.last = last;
      std::string why;
      if (!newTemp(target, fs::path(key), e.tmp, why))
      {
        std::error_code ec;
        const fs::path dir = target.parent_path().empty() ? fs::path(".") : target.parent_path();
        if (fs::is_directory(dir, ec))
          std::cerr << "Error: cannot create a temporary file in '" << dir.string() << "' (" << why << "): " << key
                    << " is not written (FASTag writes every output to a temporary file beside it and renames it "
                       "when the run has succeeded)." << std::endl;
        return Staged::FAILED;
      }
      g_entries.push_back(std::move(e));
      out = g_entries.back().tmp.path.string();
      return Staged::STAGED;
    }

    // PartFile::commit() without the transaction: this one output, now.
    bool commitOne(const std::string& key, std::string& err)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      Entry* e = find(key);
      if (!e)
      {
        err = "Nothing to commit for " + key + ".";
        return false;
      }
      std::string why;
      bool ok = syncFile(e->tmp.path, why);
      if (ok)
      {
#ifndef _WIN32
        std::error_code es;
        const auto st = fs::status(e->target, es);
        if (!es && fs::is_regular_file(st))
        {
          std::error_code ep;  // best effort: a mode we cannot copy keeps the new file's
          fs::permissions(e->tmp.path, st.permissions(), fs::perm_options::replace, ep);
        }
#endif
        ok = replaceFile(e->tmp.path, e->target, why);
      }
      if (!ok)
      {
        err = "Cannot rename " + e->tmp.path.string() + " to " + e->target.string() + ": " + why;
        removeEntryFiles(*e);
      }
      else
      {
        releaseSlot(e->tmp.slot);
        e->tmp.path.clear();
        removeEntryFiles(*e);
      }
      g_entries.erase(g_entries.begin() + (e - g_entries.data()));
      return ok;
    }

    // ---- signals ---------------------------------------------------------

    // What a handler does before the signal goes on. While no commit runs:
    // the transaction is marked aborted and every temporary file removed.
    // While one runs (on another thread: the committing thread blocks the
    // signals): it is told to roll back (g_interrupt), and waited for, at
    // most 60 s (a stalled file system; the commit itself only renames);
    // then the temporary files left are removed. SIGABRT never waits: it may
    // come from the committing thread itself (abort(): a residual like
    // SIGKILL).
    void settleForSignal(bool may_wait) noexcept
    {
      // Told first, before anything is read: a commit that has not yet made
      // its last check rolls back.
      g_interrupt.store(true);
      int ph = g_phase.load();
      if (ph == OPEN)
      {
        int expect = OPEN;
        ph = g_phase.compare_exchange_strong(expect, ABORTED) ? int(ABORTED) : expect;
      }
      ph = g_phase.load();
      if (ph == COMMITTING)
      {
        for (int ms = 0; may_wait && ms < 60000 && g_phase.load() == COMMITTING; ++ms)
        {
#ifdef _WIN32
          Sleep(1);
#else
          struct timespec ts{0, 1000000};
          nanosleep(&ts, nullptr);
#endif
        }
        if (g_phase.load() == COMMITTING) return;  // still renaming: its temporary files are its own
      }
      // After a commit no slot is live: the renamed files were released.
      Outputs::removeTemporaries();
    }

#ifndef _WIN32
    constexpr int HANDLED[] = {SIGINT,  SIGTERM, SIGHUP,  SIGQUIT,   SIGPIPE, SIGXFSZ, SIGXCPU,
                               SIGUSR1, SIGUSR2, SIGALRM, SIGVTALRM, SIGPROF,
#ifdef SIGPWR
                               SIGPWR,
#endif
                               SIGABRT};
    constexpr int N_HANDLED = sizeof HANDLED / sizeof HANDLED[0];
    struct sigaction g_old[N_HANDLED];
    struct sigaction g_ours;
    std::atomic<bool> g_have_old[N_HANDLED];

    void onSignal(int sig, siginfo_t* info, void* ctx)
    {
      const int saved_errno = errno;
      // Committed: the run has succeeded; it ends on its own with exit 0.
      if (sig != SIGABRT && g_committed.load())
      {
        errno = saved_errno;
        return;
      }
      settleForSignal(sig != SIGABRT);
      // The commit this handler waited for has succeeded: the run ends on
      // its own with exit 0.
      if (sig != SIGABRT && g_committed.load())
      {
        errno = saved_errno;
        return;
      }
      int k = 0;
      while (k < N_HANDLED && HANDLED[k] != sig) ++k;
      if (k == N_HANDLED || !g_have_old[k].load()) { errno = saved_errno; return; }
      // Hand the signal on to what was there before: the default action
      // (terminate, re-raised once this handler returns and unblocks it) or
      // a handler of the embedding program. Should that one return, this
      // handler is put back for the next signal.
      const struct sigaction& old = g_old[k];
      sigaction(sig, &old, nullptr);
      if (old.sa_flags & SA_SIGINFO)
      {
        if (old.sa_sigaction)
        {
          old.sa_sigaction(sig, info, ctx);
          sigaction(sig, &g_ours, nullptr);
        }
      }
      else if (old.sa_handler == SIG_DFL)
        raise(sig);
      else if (old.sa_handler != SIG_IGN)
      {
        old.sa_handler(sig);
        sigaction(sig, &g_ours, nullptr);
      }
      errno = saved_errno;
    }

    void installHandlers()
    {
      std::memset(&g_ours, 0, sizeof g_ours);
      g_ours.sa_sigaction = onSignal;
      sigemptyset(&g_ours.sa_mask);
      g_ours.sa_flags = SA_SIGINFO | SA_RESTART;
      for (int k = 0; k < N_HANDLED; ++k)
      {
        struct sigaction old;
        if (sigaction(HANDLED[k], nullptr, &old) != 0) continue;
        // Ignored by whoever started us (nohup, a background job): stay ignored.
        if (!(old.sa_flags & SA_SIGINFO) && old.sa_handler == SIG_IGN) continue;
        // SIGPIPE and the signals after it only where they would end the
        // process: one a library handles (a profiler's SIGUSR2) is not an end.
        const int sg = HANDLED[k];
        bool fatal_only = sg == SIGPIPE || sg == SIGXFSZ || sg == SIGXCPU || sg == SIGUSR1 || sg == SIGUSR2
                          || sg == SIGALRM || sg == SIGVTALRM || sg == SIGPROF;
#ifdef SIGPWR
        fatal_only = fatal_only || sg == SIGPWR;
#endif
        if (fatal_only && ((old.sa_flags & SA_SIGINFO) || old.sa_handler != SIG_DFL)) continue;
        g_old[k] = old;
        g_have_old[k].store(true);
        sigaction(HANDLED[k], &g_ours, nullptr);
      }
    }

    // Blocks the handled termination signals on this thread while the commit
    // renames; one that arrives meanwhile (pending, or handled on another
    // thread) makes the commit roll back before it goes on.
    struct SignalBlock
    {
      sigset_t old;
      bool set = false;
      SignalBlock()
      {
        sigset_t s;
        sigemptyset(&s);
        for (int sig : HANDLED)
          if (sig != SIGABRT) sigaddset(&s, sig);
        set = pthread_sigmask(SIG_BLOCK, &s, &old) == 0;
      }
      ~SignalBlock()
      {
        if (set) pthread_sigmask(SIG_SETMASK, &old, nullptr);
      }
    };
    bool signalPending()
    {
      // Pending first, then the flag: a signal taken by another thread
      // between the two has set the flag by the time it is read.
      sigset_t p;
      const bool got = sigpending(&p) == 0;
      if (g_interrupt.load()) return true;
      if (!got) return false;
      for (int k = 0; k < N_HANDLED; ++k)
        if (HANDLED[k] != SIGABRT && g_have_old[k].load() && sigismember(&p, HANDLED[k]) == 1) return true;
      return false;
    }
#else
    // The console's Ctrl-C, Ctrl-Break and close run this on a thread of
    // their own; FALSE hands the event on (the default ends the process).
    BOOL WINAPI onConsoleEvent(DWORD)
    {
      if (g_committed.load()) return TRUE;  // committed: the run ends with exit 0
      settleForSignal(true);
      return g_committed.load() ? TRUE : FALSE;
    }
    using Handler = void (*)(int);
    Handler g_old_term = SIG_DFL, g_old_abrt = SIG_DFL;
    void onCrtSignal(int sig)
    {
      if (sig != SIGABRT && g_committed.load())
      {
        std::signal(sig, onCrtSignal);  // committed: the run ends with exit 0
        return;
      }
      settleForSignal(sig != SIGABRT);
      if (sig != SIGABRT && g_committed.load())
      {
        std::signal(sig, onCrtSignal);  // the commit it waited for succeeded
        return;
      }
      const Handler old = sig == SIGTERM ? g_old_term : g_old_abrt;
      std::signal(sig, old == SIG_ERR ? SIG_DFL : old);
      if (old == SIG_DFL || old == SIG_ERR) std::raise(sig);
      else if (old != SIG_IGN)
      {
        old(sig);
        std::signal(sig, onCrtSignal);
      }
    }
    void installHandlers()
    {
      SetConsoleCtrlHandler(onConsoleEvent, TRUE);
      // SIGTERM only comes from raise() on Windows; SIGABRT from abort().
      const Handler t = std::signal(SIGTERM, onCrtSignal);
      if (t == SIG_IGN) std::signal(SIGTERM, SIG_IGN);
      else g_old_term = t;
      const Handler a = std::signal(SIGABRT, onCrtSignal);
      if (a == SIG_IGN) std::signal(SIGABRT, SIG_IGN);
      else g_old_abrt = a;
    }
    struct SignalBlock
    {
    };
    bool signalPending() { return g_interrupt.load(); }

    // The stop request (OutputGuard.h): the event FASTAG_STOP_EVENT names,
    // and what its watcher has seen.
    HANDLE g_stop_event = nullptr;
    // The app's `<name>-listening` and `<name>-stopping` events (null when
    // the app made none): set once the watcher runs, and once it has seen
    // the request (the app then gives a commit in progress longer).
    HANDLE g_stop_listening = nullptr;
    HANDLE g_stop_stopping = nullptr;
    std::atomic<bool> g_stop_requested{false};
    // Set when the watcher left the run to the commit (in progress, or done).
    std::atomic<bool> g_stop_left_to_commit{false};
    // Held shared by every TOPPBase option read (Outputs::OptionRead), and
    // exclusive by the watcher before it ends the process, until its end. A
    // read of an output path that does not exist yet makes OpenMS's
    // File::writable() create and remove a hidden probe file in its folder
    // (".<date>_<time>_<pid>_<n>.omswt"); a TerminateProcess between the two
    // left the probe behind (1.21.0 candidate, stop_request_cli_test (d)).
    SRWLOCK g_option_lock = SRWLOCK_INIT;
    // This thread's OptionRead depth: the lock is taken at the outermost one
    // only (an SRW lock is not re-entrant).
    thread_local int t_option_depth = 0;
    // Set by the watcher right before it waits for the lock (the test hook
    // waits for it).
    std::atomic<bool> g_watcher_at_option_lock{false};

    // The watcher thread. Outside a commit: as the SIGTERM handler, then the
    // end of the process. A commit in progress (or done) is told to roll
    // back and left to end the run itself: it puts the earlier files back
    // (or, past its last check, finishes) and main() returns 143 (or 0),
    // with its own message, also when a rollback step fails; the watcher
    // never ends the process in the middle of it (no time limit: the app's
    // kill is the backstop).
    DWORD WINAPI watchStop(LPVOID)
    {
      if (WaitForSingleObject(g_stop_event, INFINITE) != WAIT_OBJECT_0) return 0;
      g_stop_requested.store(true);
      if (g_stop_stopping) SetEvent(g_stop_stopping);
      // Told first, before the phase is read: a commit that has not made
      // its last check rolls back.
      g_interrupt.store(true);
      int ph = OPEN;
      g_phase.compare_exchange_strong(ph, ABORTED);  // ph: the phase before
      if (ph == COMMITTING || g_commit_started.load() || g_committed.load())
      {
        g_stop_left_to_commit.store(true);
        return 0;
      }
      // OPEN (now ABORTED), ABORTED or IDLE (a run that failed): nothing of
      // this run was renamed onto an output. An option read in progress (its
      // writable probe) ends first, and none starts after it: the lock is
      // never released, the process ends holding it. Option reads take
      // milliseconds; the app's kill after its grace stays the backstop.
      g_watcher_at_option_lock.store(true);
      AcquireSRWLockExclusive(&g_option_lock);
      // Unlike a signal handler this
      // thread may wait for the slot registry: no slot is re-registered (its
      // path rewritten) while its file is being removed.
      {
        std::lock_guard<std::mutex> slots(g_slots_mu);
        Outputs::removeTemporaries();
      }
      static const char msg[] = "Stopped on request: no output of this run was kept; the earlier files are unchanged.\r\n";
      DWORD n = 0;
      WriteFile(GetStdHandle(STD_ERROR_HANDLE), msg, static_cast<DWORD>(sizeof msg - 1), &n, nullptr);
      // As SIGTERM's default action: no atexit handlers, no static
      // destructors, nothing of the run's thread runs on.
      TerminateProcess(GetCurrentProcess(), Outputs::STOP_EXIT_CODE);
      return 0;
    }
#endif

    // Test hooks FASTAG_TEST_STOP_AT_RENAME and FASTAG_TEST_STOP_AFTER_COMMIT:
    // the stop request the app sends. Elsewhere a SIGTERM (pending: the
    // commit blocks it); on Windows the event set, then waited for until the
    // watcher has left the run to the commit, at most 10 s.
    void requestStopForTest(bool after_commit)
    {
#ifndef _WIN32
      (void)after_commit;
      raise(SIGTERM);
#else
      if (!g_stop_event || !SetEvent(g_stop_event))
      {
        std::cerr << "FASTAG_TEST no stop event to set (FASTAG_STOP_EVENT)" << std::endl;
        return;
      }
      for (int ms = 0; ms < 10000 && !g_stop_left_to_commit.load(); ++ms) Sleep(1);
      if (after_commit && g_stop_left_to_commit.load())
        std::cerr << "FASTAG_TEST stop_after_commit left the committed run" << std::endl;
#endif
    }

    // Why the commit rolled back when a signal (or, on Windows, the stop
    // request) arrived during it.
    const char* interruptedText()
    {
#ifdef _WIN32
      if (g_stop_requested.load()) return "Interrupted by a stop request while renaming the outputs";
#endif
      return "Interrupted by a signal while renaming the outputs";
    }
  }

  // ---- Outputs ---------------------------------------------------------------

  namespace Outputs
  {
    void start()
    {
      std::lock_guard<std::mutex> lock(g_mu);
      g_interrupt.store(false);
      g_committed.store(false);
      g_commit_started.store(false);
      g_phase.store(OPEN);
    }

    bool active()
    {
      const int ph = g_phase.load();
      return ph == OPEN || ph == ABORTED;
    }

    std::string stage(const std::string& path, bool last)
    {
      if (!active() || path.empty()) return path;
      std::string out;
      stageImpl(path, last, out);
      return out;
    }

    std::string current(const std::string& path)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      const Entry* e = find(path);
      return e ? e->tmp.path.string() : path;
    }

    std::string next(const std::string& path)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      Entry* e = find(path);
      if (!e || !e->folder.path.empty()) return std::string();
      e->extra.reserve(e->extra.size() + 1);  // the push_back below cannot throw
      Temp t;
      std::string why;
      if (!newTemp(e->target, fs::path(e->key), t, why)) return std::string();
      std::string out = t.path.string();
      e->extra.push_back(std::move(t));
      return out;
    }

    bool adopt(const std::string& path, const std::string& tmp)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      Entry* e = find(path);
      if (!e) return false;
      for (auto it = e->extra.begin(); it != e->extra.end(); ++it)
        if (it->path.string() == tmp)
        {
          Temp now = std::move(*it);
          e->extra.erase(it);
          removeTemp(e->tmp);
          e->tmp = std::move(now);
          return true;
        }
      return false;
    }

    void drop(const std::string& path) noexcept
    {
      try
      {
        std::lock_guard<std::mutex> lock(g_mu);
        Entry* e = find(path);
        if (!e) return;
        removeEntryFiles(*e);
        g_entries.erase(g_entries.begin() + (e - g_entries.data()));
      }
      catch (...)
      {
      }
    }

    bool commit(std::string& err)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      SignalBlock block;
      int expect = OPEN;
      if (!g_phase.compare_exchange_strong(expect, COMMITTING))
      {
        err = expect == ABORTED ? "the run was interrupted before its outputs were renamed"
                                : "no output transaction is open";
        for (Entry& e : g_entries) removeEntryFiles(e);
        g_entries.clear();
        return false;
      }
      g_commit_started.store(true);
      // Whatever happens below, the phase leaves COMMITTING.
      struct PhaseEnd
      {
        ~PhaseEnd()
        {
          int c = COMMITTING;
          g_phase.compare_exchange_strong(c, IDLE);
        }
      } phase_end;

      struct Done
      {
        size_t i;
        fs::path bak;  ///< the earlier file, or empty when there was none
      };
      std::vector<Done> done;
      std::vector<size_t> stuck;  // rollback steps that failed (indexes from the newest)
      std::string failure;
      bool failed = false;  // set without allocating; failure is the text when it could be made
      try
      {
        std::vector<size_t> order;
        order.reserve(g_entries.size());
        done.reserve(g_entries.size());
        stuck.reserve(g_entries.size());
        for (size_t i = 0; i < g_entries.size(); ++i)
          if (!g_entries[i].last) order.push_back(i);
        for (size_t i = 0; i < g_entries.size(); ++i)
          if (g_entries[i].last) order.push_back(i);
        // A writer that wrote nothing into its stageInFolder() folder (an
        // option TOPPBase did not act on, --help): nothing to commit.
        const auto written = [](const Entry& e) {
          std::error_code ec;
          return e.folder.path.empty() || fs::exists(e.tmp.path, ec);
        };
        // 1. The data on the disk before any name changes.
        for (size_t i : order)
        {
          const Entry& e = g_entries[i];
          if (!written(e)) continue;
          std::string why;
          if (!syncFile(e.tmp.path, why))
          {
            failure = "Cannot flush " + e.tmp.path.string() + " to the disk: " + why;
            break;
          }
        }
        // 2. The renames, in order; each earlier file kept as a backup.
        const char* fail_at = testHook("FASTAG_TEST_FAIL_RENAME");
        const char* signal_at = testHook("FASTAG_TEST_SIGNAL_AT_RENAME");
        const char* took_at = testHook("FASTAG_TEST_RENAME_TOOK_EFFECT");
        const char* stop_at = testHook("FASTAG_TEST_STOP_AT_RENAME");
        if (failure.empty())
          for (size_t i : order)
          {
            Entry& e = g_entries[i];
            if (!written(e)) continue;
#ifndef _WIN32
            if (signal_at && e.target.filename() == fs::path(signal_at)) raise(SIGTERM);  // pending: blocked here
#endif
            if (stop_at && e.target.filename() == fs::path(stop_at)) requestStopForTest(false);
            if (signalPending())
            {
              failure = interruptedText();
              break;
            }
            std::error_code ec;
            const auto st = fs::symlink_status(e.target, ec);
            if (ec && ec != std::errc::no_such_file_or_directory)
            {
              failed = true;
              failure = "Cannot check " + e.key + ": " + ec.message();
              break;
            }
            const bool exists = !ec && fs::exists(st);
            if (exists && !fs::is_regular_file(st))
            {
              failure = "Cannot replace " + e.key + ": it is no longer a regular file";
              break;
            }
            Done d{i, fs::path()};
            std::string why;
            if (exists)
            {
              bool kept = false;
              for (int attempt = 0; attempt < 8 && !kept; ++attempt)
              {
                d.bak = tempBeside(e.target, "bak");
                std::error_code eb;
                if (fs::exists(fs::symlink_status(d.bak, eb))) continue;  // taken: never touch it
                kept = linkOrCopy(e.target, d.bak, why);
                if (!kept && fs::exists(fs::symlink_status(d.bak, eb))) removeQuiet(d.bak);  // a partial copy of ours
              }
              if (!kept)
              {
                failure = "Cannot keep the earlier " + e.key + " as a backup while replacing it: " + why;
                break;
              }
#ifndef _WIN32
              std::error_code ep;  // best effort: a mode we cannot copy keeps the new file's
              fs::permissions(e.tmp.path, st.permissions(), fs::perm_options::replace, ep);
#endif
            }
            if (fail_at && e.target.filename() == fs::path(fail_at))
              why = "failure injected by FASTAG_TEST_FAIL_RENAME";
            // An NFS client that renamed but reported a failure (test hook).
            if (why.empty() && took_at && e.target.filename() == fs::path(took_at) && replaceFile(e.tmp.path, e.target, why))
              why = "the rename took effect but reported an error (injected)";
            if (!why.empty() || !replaceFile(e.tmp.path, e.target, why))
            {
              // A rename reported as failed that took place (an NFS retry):
              // the temporary file is gone, so it is undone like the others.
              // symlink_status reports a missing file as not_found and,
              // in libstdc++ and libc++, also sets ENOENT: that is "gone",
              // any other error is not known to be (decision 17).
              std::error_code et;
              // A lookup that fails otherwise (EIO, ESTALE) leaves it open:
              // the rename may have happened, so it is undone too (putting
              // the backup back over an untouched earlier file is harmless;
              // dropping it could lose that file).
              const auto ts = fs::symlink_status(e.tmp.path, et);
              const bool present = !et && ts.type() != fs::file_type::not_found;
              const bool gone = ts.type() == fs::file_type::not_found && (!et || et == std::errc::no_such_file_or_directory);
              // Not known, and no earlier file to put back: undoing would
              // unlink whatever is at the name now, possibly another
              // writer's file, so it is left as it is (review round 2).
              if (why.find("FASTAG_TEST") == std::string::npos && !present && (gone || !d.bak.empty()))
              {
                done.push_back(std::move(d));
                // Known gone: no temporary left. Not known: the cleanup
                // removes it if it is still there.
                if (gone)
                {
                  releaseSlot(e.tmp.slot);
                  e.tmp.path.clear();
                }
                failed = true;
                failure = "Cannot rename the outputs: the rename onto " + e.key + " reported an error";
                break;
              }
              if (!d.bak.empty()) removeQuiet(d.bak);
              failed = true;
              failure = "Cannot rename " + e.tmp.path.string() + " to " + e.target.string() + ": " + why;
              break;
            }
            done.push_back(std::move(d));  // capacity reserved: a move, no allocation
            releaseSlot(e.tmp.slot);
            e.tmp.path.clear();
          }
        // 3. The new names on the disk; a signal until here, or an I/O error,
        // still goes back to the earlier files.
        if (failure.empty())
        {
          std::vector<fs::path> dirs;
          for (const Done& d : done)
          {
            fs::path dir = g_entries[d.i].target.parent_path();
            if (dir.empty()) dir = ".";
            if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) dirs.push_back(dir);
          }
#ifndef _WIN32
          if (testHook("FASTAG_TEST_SIGNAL_AT_SYNC")) raise(SIGTERM);  // pending: blocked here
#endif
          for (const fs::path& d : dirs)
          {
            std::string why;
            if (!syncFolder(d, why))
            {
              failure = "Cannot flush the folder " + d.string() + " to the disk: " + why;
              break;
            }
          }
        }
        if (failure.empty() && signalPending()) failure = interruptedText();
      }
      catch (...)
      {
        failed = true;
      }
      failed = failed || !failure.empty();

      if (failed)
      {
        // Back to the earlier files, newest rename first. Nothing here
        // allocates: the entries that could not be put back are noted in
        // stuck (reserved up front) and described afterwards.
        for (auto it = done.rbegin(); it != done.rend(); ++it)
        {
          const Entry& e = g_entries[it->i];
          bool ok;
#ifdef _WIN32
          if (!it->bak.empty()) ok = FASTag::replaceFileAtomic(it->bak, e.target, true);
          else ok = DeleteFileW(e.target.c_str()) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
#else
          if (!it->bak.empty())
          {
            ok = ::rename(it->bak.c_str(), e.target.c_str()) == 0;
            // A backup that is a hard link of the target (a rename that never
            // happened): rename() leaves both names; the backup's goes.
            if (ok) ::unlink(it->bak.c_str());
          }
          else ok = ::unlink(e.target.c_str()) == 0 || errno == ENOENT;
#endif
          if (!ok && stuck.size() < stuck.capacity()) stuck.push_back(static_cast<size_t>(it - done.rbegin()));
        }
        std::string stranded;
        try
        {
          for (size_t k : stuck)
          {
            const Done& d = done[done.size() - 1 - k];
            const Entry& e = g_entries[d.i];
            stranded += d.bak.empty() ? "; this run's " + e.key + " could not be removed again"
                                      : "; the earlier " + e.key + " could not be put back and is kept as " + d.bak.string();
          }
        }
        catch (...)
        {
        }
        for (Entry& e : g_entries) removeEntryFiles(e);
        g_entries.clear();
        g_phase.store(IDLE);
        try
        {
          if (failure.empty()) failure = "Cannot rename the outputs (out of memory?)";
          err = failure + (stranded.empty()
                             ? std::string(". No output of this run was kept; the earlier files are back in place.")
                             : ". The commit was rolled back except" + stranded + ".");
        }
        catch (...)
        {
        }
        return false;
      }
      // 4. Committed: every output is in place. From here on a termination
      // signal, also one a handler on another thread is waiting with, leaves
      // the run's success (exit 0). Then the backups go.
      g_committed.store(true);
      for (const Done& d : done)
        if (!d.bak.empty()) removeQuiet(d.bak);
      for (Entry& e : g_entries) removeEntryFiles(e);
      g_entries.clear();
      g_phase.store(IDLE);
#ifndef _WIN32
      // A SIGTERM that arrives now, while blocked: delivered when the block
      // ends below, and ignored (test hook).
      if (testHook("FASTAG_TEST_SIGNAL_AFTER_COMMIT")) raise(SIGTERM);
#endif
      // A stop request now (test hook): ignored as that SIGTERM is.
      if (testHook("FASTAG_TEST_STOP_AFTER_COMMIT")) requestStopForTest(true);
      return true;
    }

    void discard() noexcept
    {
      try
      {
        std::lock_guard<std::mutex> lock(g_mu);
        g_phase.store(IDLE);
        for (Entry& e : g_entries) removeEntryFiles(e);
        g_entries.clear();
      }
      catch (...)
      {
        removeTemporaries();
      }
    }

    std::string stageInFolder(const std::string& dir, const std::string& name)
    {
      if (!active() || dir.empty()) return dir;
      // When nothing can be staged: a folder that does not exist (and never
      // will: a unique name inside a hidden one), so the writer fails if it
      // is used and nothing is written in place; an unused option still
      // lets the run go on (-write_ini outranks -write_ctd in TOPPBase).
      const auto unusable = [&] {
        return (fs::path(dir) / (".fastag-no-temporary-folder-" + std::to_string(processId()) + "-" + randomTag()) /
                "unavailable").string();
      };
      std::lock_guard<std::mutex> lock(g_mu);
      std::call_once(g_install_once, installHandlers);
      Entry e;
      e.key = (fs::path(dir) / name).string();
      if (const Entry* had = find(e.key))
        return had->folder.path.empty() ? unusable() : had->folder.path.string();  // a plain output already
      for (const Entry& other : g_entries)
        if (samePath(other.key, e.key)) return unusable();  // another spelling of a staged output
      e.target = resolveTarget(fs::path(dir) / name);
      if (writesDirect(fs::path(dir) / name) || writesDirect(e.target)) return dir;
#ifndef _WIN32
      // A file the writer could not replace in place (0444) is not replaced
      // by a rename either.
      if (::access(e.target.c_str(), F_OK) == 0 && ::access(e.target.c_str(), W_OK) != 0) return unusable();
#endif
      const fs::path in = e.target.parent_path().empty() ? fs::path(".") : e.target.parent_path();
      for (int attempt = 0; attempt < 8 && e.folder.path.empty(); ++attempt)
      {
        Temp f;
        f.path = in / (".fastag-tmp-" + std::to_string(processId()) + "-" + randomTag());
        std::error_code ec;
        if (fs::create_directory(f.path, ec) && !ec)
        {
          f.slot = registerSlot(f.path, FOLDER_SLOT);
          if (f.slot < 0)
          {
            fs::remove(f.path, ec);
            break;
          }
          e.folder = f;
        }
        else if (!fs::exists(fs::symlink_status(f.path, ec)))
          break;
      }
      if (e.folder.path.empty())
      {
        std::error_code ec;
        if (!fs::is_directory(in, ec)) return dir;  // the writer's own error: nothing there to keep
        return unusable();
      }
      e.tmp.path = e.folder.path / name;
      e.tmp.slot = registerSlot(e.tmp.path, FILE_SLOT);
      if (e.tmp.slot < 0)
      {
        removeTemp(e.folder, true);
        return unusable();
      }
      const std::string out = e.folder.path.string();
      try
      {
        g_entries.push_back(std::move(e));
      }
      catch (...)
      {
        removeTemp(e.tmp);
        removeTemp(e.folder, true);
        throw;
      }
      return out;
    }

    bool isOutput(const std::string& path)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      for (const Entry& e : g_entries)
        if (e.key == path || samePath(e.key, path)) return true;
      return false;
    }

    bool writtenDirectly(const std::string& path)
    {
      return !path.empty() && (writesDirect(fs::path(path)) || writesDirect(resolveTarget(fs::path(path))));
    }

    bool isTemporaryName(const std::string& filename)
    {
      return !filename.empty() && filename[0] == '.' &&
             (filename.find(".fastag-tmp-") != std::string::npos || filename.find(".fastag-bak-") != std::string::npos);
    }

    int guardTemporary(const std::string& path, bool folder)
    {
      std::call_once(g_install_once, installHandlers);
      return registerSlot(fs::path(path), folder ? FOLDER_SLOT : FILE_SLOT);
    }

    void releaseTemporary(int slot) noexcept { releaseSlot(slot); }

    void removeTemporaries() noexcept
    {
      // Files first, then the folders that held them.
      for (int pass = 0; pass < 2; ++pass)
        for (Slot& s : g_slots)
        {
          const int kind = s.live.load(std::memory_order_acquire);
          if (kind != (pass == 0 ? FILE_SLOT : FOLDER_SLOT)) continue;
#ifndef _WIN32
          if (kind == FILE_SLOT) unlink(s.path);
          else rmdir(s.path);
#else
          if (kind == FILE_SLOT) DeleteFileW(s.path);
          else RemoveDirectoryW(s.path);
#endif
        }
    }

    void watchStopRequest()
    {
#ifdef _WIN32
      if (g_stop_event) return;
      wchar_t name[512];
      const DWORD len = GetEnvironmentVariableW(L"FASTAG_STOP_EVENT", name, 512);
      if (len == 0) return;
      if (len >= 512)
      {
        std::cerr << "Warning: cannot watch the stop request (FASTAG_STOP_EVENT is too long): a Cancel ends this run at once."
                  << std::endl;
        return;
      }
      // Opened, or created when the app has not (a test that sets it from
      // outside); manual reset, so a request made before this stays set.
      HANDLE ev = CreateEventExW(nullptr, name, CREATE_EVENT_MANUAL_RESET, SYNCHRONIZE | EVENT_MODIFY_STATE);
      if (!ev)
      {
        std::cerr << "Warning: cannot watch the stop request (FASTAG_STOP_EVENT, Windows error " << GetLastError()
                  << "): a Cancel ends this run at once." << std::endl;
        return;
      }
      g_stop_event = ev;
      // The app's, when it made them (not in a test that sets the event
      // from outside). Kept open for the life of the process.
      g_stop_listening = OpenEventW(EVENT_MODIFY_STATE, FALSE, (std::wstring(name) + L"-listening").c_str());
      g_stop_stopping = OpenEventW(EVENT_MODIFY_STATE, FALSE, (std::wstring(name) + L"-stopping").c_str());
      // The watcher exists (suspended) before -listening is said, and
      // -listening is said before this run can stage or commit anything: the
      // app ends a CLI that has not said it at once (as an older one), which
      // must never land inside a commit, and waits for one that has, which
      // needs a watcher to act on the request.
      HANDLE t = CreateThread(nullptr, 64 * 1024, watchStop, nullptr, CREATE_SUSPENDED | STACK_SIZE_PARAM_IS_A_RESERVATION,
                              nullptr);
      if (!t)
      {
        std::cerr << "Warning: cannot watch the stop request (Windows error " << GetLastError()
                  << "): a Cancel ends this run at once." << std::endl;
        return;
      }
      if (g_stop_listening) SetEvent(g_stop_listening);
      if (ResumeThread(t) == static_cast<DWORD>(-1))
      {
        // Cannot happen to a thread of our own; should it, say so and stop
        // claiming to listen (the app then ends the run at once).
        if (g_stop_listening) ResetEvent(g_stop_listening);
        std::cerr << "Warning: cannot watch the stop request (Windows error " << GetLastError()
                  << "): a Cancel ends this run at once." << std::endl;
      }
      CloseHandle(t);
#endif
    }

    bool stopRequested()
    {
#ifdef _WIN32
      // Also a request the watcher has not woken up for yet.
      return g_stop_requested.load() || (g_stop_event && WaitForSingleObject(g_stop_event, 0) == WAIT_OBJECT_0);
#else
      return false;
#endif
    }

#ifdef _WIN32
    OptionRead::OptionRead(const std::string& name, bool hold) : held_(hold)
    {
      if (!held_) return;
      if (t_option_depth++ == 0) AcquireSRWLockShared(&g_option_lock);
      // Test hook FASTAG_TEST_STOP_IN_OPTION_READ=<option> (stop_request_cli_test (f)): the stop request made
      // inside the first read of that option, before TOPPBase's check of it, once the watcher is about to take
      // the lock; the read then goes on. The watcher must wait for it: the line below is written only if the
      // process is still there 1.5 s later.
      static std::atomic<bool> once{false};
      const char* at = testHook("FASTAG_TEST_STOP_IN_OPTION_READ");
      if (at && name == at && !once.exchange(true) && g_stop_event && SetEvent(g_stop_event))
      {
        for (int ms = 0; ms < 10000 && !g_watcher_at_option_lock.load(); ++ms) Sleep(1);
        Sleep(1500);  // time the watcher would have to end the process inside the read
        std::cerr << "FASTAG_TEST stop_in_option_read held" << std::endl;
      }
    }

    OptionRead::~OptionRead()
    {
      if (held_ && --t_option_depth == 0) ReleaseSRWLockShared(&g_option_lock);
    }
#endif
  }

  // ---- PathGuard -----------------------------------------------------------

  void PathGuard::input(const char* opt, const std::string& path)
  {
    if (!path.empty()) ins_.push_back({opt, path});
  }

  void PathGuard::output(const char* opt, const std::string& path)
  {
    if (!path.empty()) outs_.push_back({opt, path});
  }

  std::string PathGuard::check() const
  {
    for (size_t i = 0; i < outs_.size(); ++i)
    {
      const Entry& o = outs_[i];
      for (const Entry& in : ins_)
      {
        if (!samePath(o.path, in.path)) continue;
        const std::string what = "-" + o.opt + " (" + o.path + ")";
        if (in.opt == "in") return what + " is the input file; writing it would destroy the input.";
        return what + " is the -" + in.opt + " file; writing it would destroy that input.";
      }
      for (size_t j = 0; j < i; ++j)
        if (samePath(o.path, outs_[j].path))
          return "-" + o.opt + " and -" + outs_[j].opt + " name the same file (" + o.path + ").";
    }
    return std::string();
  }

  // ---- PartFile ------------------------------------------------------------

  PartFile::PartFile(std::string path) : path_(std::move(path)) {}

  PartFile::~PartFile()
  {
    if (!committed_) discard();
  }

  bool PartFile::begin()
  {
    if (begun_) return true;
    error_.clear();
    std::string t;
    const Staged s = stageImpl(path_, false, t);
    if (s == Staged::FAILED)
    {
      error_ = "Cannot create a temporary file beside " + path_ + ".";
      return false;
    }
    staged_ = s == Staged::STAGED;
    direct_ = !staged_;
    write_ = t;
    begun_ = true;
    committed_ = false;
    return true;
  }

  bool PartFile::open(std::ofstream& os, std::ios::openmode mode)
  {
    if (!begin())
    {
      error_ = "Cannot open output file " + path_ + " for writing.";
      return false;
    }
    os.open(write_, mode | std::ios::out);
    if (!os)
    {
      error_ = "Cannot open output file " + path_ + " for writing.";
      discard();
      return false;
    }
    return true;
  }

  bool PartFile::commit()
  {
    if (!begun_)
    {
      error_ = "Nothing to commit for " + path_ + ".";
      return false;
    }
    if (committed_) return true;
    if (staged_ && !Outputs::active())
    {
      if (!commitOne(path_, error_))
      {
        staged_ = false;
        begun_ = false;
        return false;
      }
    }
    committed_ = true;
    return true;
  }

  void PartFile::discard() noexcept
  {
    if (begun_ && !committed_ && staged_) Outputs::drop(path_);
    begun_ = false;
    staged_ = false;
  }

  std::string PartFile::next()
  {
    if (!begin()) return std::string();
    if (direct_) return write_;
    const std::string t = Outputs::next(path_);
    if (t.empty()) error_ = "Cannot create a temporary file beside " + path_ + ".";
    return t;
  }

  bool PartFile::adopt(const std::string& tmp)
  {
    if (direct_) return tmp == write_;
    if (!Outputs::adopt(path_, tmp))
    {
      error_ = "Cannot use " + tmp + " for " + path_ + ".";
      return false;
    }
    write_ = tmp;
    return true;
  }

  // ---- Outputs::WriteBehind ------------------------------------------------

  struct Outputs::WriteBehind::Impl
  {
#ifdef __linux__
    int fd = -1;
    std::thread thread;
    std::mutex mu;
    std::condition_variable cv;
    bool stopping = false;
#endif
  };

  Outputs::WriteBehind::WriteBehind(const std::string& path) : impl_(std::make_unique<Impl>())
  {
#ifdef __linux__
    if (path.empty()) return;
    impl_->fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (impl_->fd < 0) return;
    struct stat st;
    if (::fstat(impl_->fd, &st) != 0 || !S_ISREG(st.st_mode))
    {
      ::close(impl_->fd);
      impl_->fd = -1;
      return;
    }
    Impl* const im = impl_.get();
    try
    {
      im->thread = std::thread([im] {
        off_t done = 0;
        std::unique_lock<std::mutex> lock(im->mu);
        while (!im->cv.wait_for(lock, std::chrono::milliseconds(50), [im] { return im->stopping; }))
        {
          struct stat now;
          if (::fstat(im->fd, &now) != 0) return;
          // Whole steps only, behind the end being written.
          const off_t upto = now.st_size - now.st_size % static_cast<off_t>(WRITE_BEHIND_STEP);
          if (upto <= done) continue;
          lock.unlock();
          const int rc = ::sync_file_range(im->fd, done, upto - done, SYNC_FILE_RANGE_WRITE);
          lock.lock();
          if (rc != 0) return;
          done = upto;
        }
      });
    }
    catch (...)
    {
      ::close(impl_->fd);  // no thread: nothing written back early
      impl_->fd = -1;
    }
#else
    static_cast<void>(path);
#endif
  }

  Outputs::WriteBehind::~WriteBehind() { stop(); }

  void Outputs::WriteBehind::stop()
  {
#ifdef __linux__
    if (!impl_) return;
    {
      std::lock_guard<std::mutex> lock(impl_->mu);
      impl_->stopping = true;
    }
    impl_->cv.notify_all();
    if (impl_->thread.joinable()) impl_->thread.join();
    if (impl_->fd >= 0) ::close(impl_->fd);
    impl_->fd = -1;
#endif
  }
}
