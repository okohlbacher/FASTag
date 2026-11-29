// Output safety: the input/output path guard and the run's atomic outputs.
// See OutputGuard.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "OutputGuard.h"

#include <algorithm>
#include <array>
#include <atomic>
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
    fs::path resolveTarget(const std::string& path)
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
#ifdef _WIN32
      std::wstring f = target.stem().wstring();
      for (wchar_t& c : f) c = static_cast<wchar_t>(std::towlower(c));
      if (f == L"nul") return true;
#endif
      std::error_code e;
      const auto st = fs::status(target, e);
      return !e && fs::exists(st) && !fs::is_regular_file(st);
    }

    unsigned long processId()
    {
#ifdef _WIN32
      return static_cast<unsigned long>(GetCurrentProcessId());
#else
      return static_cast<unsigned long>(getpid());
#endif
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

    // `.<name>.fastag-<kind>-<pid>-<random><ext>` beside @p target. The name
    // part is cut to 120 code units (at a character boundary), so that the
    // temporary name stays within the 255 a file name may have; <ext> keeps
    // the format OpenMS's writers read off the name (two parts for .gz and
    // the like).
    fs::path tempBeside(const fs::path& target, const char* kind, bool with_ext = true)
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
      if (with_ext)
      {
        const fs::path fname = target.filename();
        fs::path ext = fname.extension();
        if (ext == fs::path(".gz") || ext == fs::path(".bz2") || ext == fs::path(".xz") || ext == fs::path(".zst")
            || ext == fs::path(".zip"))
        {
          fs::path two = fname.stem().extension();
          two += ext;
          ext = two;
        }
        n += ext;
      }
      return target.parent_path() / n;
    }

    // Creates @p p as a new, empty file (never through an existing name or link).
    bool createExclusive(const fs::path& p, std::string& why)
    {
#ifdef _WIN32
      HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (h == INVALID_HANDLE_VALUE)
      {
        why = std::system_category().message(static_cast<int>(GetLastError()));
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
      ::close(fd);
      return true;
#endif
    }

    std::string lastError()
    {
#ifdef _WIN32
      return std::system_category().message(static_cast<int>(GetLastError()));
#else
      return std::strerror(errno);
#endif
    }

    // Replaces @p to by @p from in one step (an existing @p to included).
    bool replaceFile(const fs::path& from, const fs::path& to, std::string& why)
    {
#ifdef _WIN32
      if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) return true;
#else
      if (::rename(from.c_str(), to.c_str()) == 0) return true;
#endif
      why = lastError();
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
      FlushFileBuffers(h);  // best effort: MOVEFILE_WRITE_THROUGH flushes the rename
      CloseHandle(h);
      return true;
#else
      const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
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

    void syncFolder(const fs::path& dir)
    {
#ifndef _WIN32
      const int fd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_CLOEXEC);
      if (fd < 0) return;
      ::fsync(fd);
      ::close(fd);
#else
      (void)dir;
#endif
    }

    void removeQuiet(const fs::path& p) noexcept
    {
      std::error_code e;
      fs::remove(p, e);
    }

    // ---- the temporary files the signal handlers remove -------------------
    //
    // Fixed storage, so a handler touches no allocator: a slot is claimed
    // under the mutex (never taken in a handler) and published by its atomic
    // state. A file that finds no free slot, or whose path is too long, is
    // still written; it is just not removed on a signal.
    constexpr int SLOTS = 128;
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
    // files, the process is ending.
    enum Phase : int { IDLE = 0, OPEN = 1, COMMITTING = 2, ABORTED = 3 };
    std::atomic<int> g_phase{IDLE};
    std::atomic<bool> g_complete{false};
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
      bool removal = false;      ///< removeAtCommit(): no data, the target is removed
    };
    std::mutex g_mu;
    std::vector<Entry> g_entries;

    Entry* find(const std::string& key)
    {
      for (Entry& e : g_entries)
        if (e.key == key) return &e;
      return nullptr;
    }

    void removeTemp(Temp& t, bool folder = false) noexcept
    {
      if (!t.path.empty())
      {
        std::error_code e;
        if (folder) fs::remove_all(t.path, e);
        else fs::remove(t.path, e);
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
    // Registered before it is created, so a handler that runs in between
    // removes it if it was created.
    bool newTemp(const fs::path& target, Temp& out, std::string& why)
    {
      for (int attempt = 0; attempt < 8; ++attempt)
      {
        Temp t;
        t.path = tempBeside(target, "tmp");
        t.slot = registerSlot(t.path, FILE_SLOT);
        if (createExclusive(t.path, why))
        {
          out = t;
          return true;
        }
        releaseSlot(t.slot);
        std::error_code e;
          if (!fs::exists(fs::symlink_status(t.path, e))) break;  // not a name clash: give up
      }
      return false;
    }

    void installHandlers();
    std::once_flag g_install_once;

    // Test hook: FASTAG_TEST_FAIL_RENAME=<file name> fails the commit's
    // rename onto that name (test/output_guard_test.cpp,
    // test/atomic_outputs_cli_test.sh), to show the rollback.
    bool failRename(const fs::path& target, std::string& why)
    {
      const char* v = std::getenv("FASTAG_TEST_FAIL_RENAME");
      if (!v || !*v || target.filename() != fs::path(v)) return false;
      why = "failure injected by FASTAG_TEST_FAIL_RENAME";
      return true;
    }

    // stage() and PartFile::begin(): the temporary file for @p key, or "" for
    // a direct write (warned about when the folder exists but takes no new file).
    std::string stageImpl(const std::string& key, bool last)
    {
      if (key.empty()) return std::string();
      std::lock_guard<std::mutex> lock(g_mu);
      if (Entry* e = find(key))
      {
        if (!e->removal) return e->tmp.path.string();
        g_entries.erase(g_entries.begin() + (e - g_entries.data()));
      }
      const fs::path target = resolveTarget(key);
      if (writesDirect(target)) return std::string();
      std::call_once(g_install_once, installHandlers);
      Entry e;
      e.key = key;
      e.target = target;
      e.last = last;
      std::string why;
      if (!newTemp(target, e.tmp, why))
      {
        std::error_code ec;
        const fs::path dir = target.parent_path().empty() ? fs::path(".") : target.parent_path();
        if (fs::is_directory(dir, ec))
          std::cerr << "Warning: cannot create a temporary file in '" << dir.string() << "' (" << why << "); "
                    << key << " is written in place, so a failed or cancelled run leaves it incomplete." << std::endl;
        return std::string();
      }
      // A handler that ran meanwhile (another thread) found the slot already.
      if (g_phase.load() == ABORTED)
      {
        removeTemp(e.tmp);
        return std::string();
      }
      g_entries.push_back(std::move(e));
      return g_entries.back().tmp.path.string();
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

    // What a handler does before the signal goes on: a commit under way on
    // another thread is waited for (the committing thread blocks the
    // signals, so it is never this one); then, unless the outputs were
    // committed, every temporary file is removed.
    // Set on the thread that commits: a SIGABRT there (abort() is never
    // blocked) must not wait for its own commit.
    thread_local bool t_committing = false;

    void settleForSignal() noexcept
    {
      if (t_committing) return;
      int ph = g_phase.load();
      if (ph == OPEN)
      {
        int expect = OPEN;
        if (!g_phase.compare_exchange_strong(expect, ABORTED)) ph = expect;
        else ph = ABORTED;
      }
      while (ph == COMMITTING)
      {
#ifdef _WIN32
        Sleep(1);
#else
        struct timespec ts{0, 1000000};
        nanosleep(&ts, nullptr);
#endif
        ph = g_phase.load();
      }
      // After a commit no slot is live: the renamed files were released.
      Outputs::removeTemporaries();
    }

#ifndef _WIN32
    constexpr int HANDLED[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGABRT};
    constexpr int N_HANDLED = sizeof HANDLED / sizeof HANDLED[0];
    struct sigaction g_old[N_HANDLED];
    std::atomic<bool> g_have_old[N_HANDLED];

    void onSignal(int sig, siginfo_t* info, void* ctx)
    {
      const int saved_errno = errno;
      settleForSignal();
      int k = 0;
      while (k < N_HANDLED && HANDLED[k] != sig) ++k;
      if (k == N_HANDLED || !g_have_old[k].load()) { errno = saved_errno; return; }
      // Hand the signal on to what was there before: the default action
      // (terminate, re-raised once this handler returns and unblocks it) or
      // a handler of the embedding program.
      const struct sigaction& old = g_old[k];
      sigaction(sig, &old, nullptr);
      if (old.sa_flags & SA_SIGINFO)
      {
        if (old.sa_sigaction) old.sa_sigaction(sig, info, ctx);
      }
      else if (old.sa_handler == SIG_DFL)
        raise(sig);
      else if (old.sa_handler != SIG_IGN)
        old.sa_handler(sig);
      errno = saved_errno;
    }

    void installHandlers()
    {
      for (int k = 0; k < N_HANDLED; ++k)
      {
        struct sigaction old;
        if (sigaction(HANDLED[k], nullptr, &old) != 0) continue;
        // Ignored by whoever started us (nohup, a background job): stay ignored.
        if (!(old.sa_flags & SA_SIGINFO) && old.sa_handler == SIG_IGN) continue;
        g_old[k] = old;
        g_have_old[k].store(true);
        struct sigaction sa;
        std::memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = onSignal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(HANDLED[k], &sa, nullptr);
      }
    }

    // Blocks the handled signals on this thread while the commit renames.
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
#else
    // The console's Ctrl-C, Ctrl-Break and close run this on a thread of
    // their own; FALSE hands the event on (the default ends the process).
    BOOL WINAPI onConsoleEvent(DWORD)
    {
      settleForSignal();
      return FALSE;
    }
    using Handler = void (*)(int);
    Handler g_old_term = SIG_DFL, g_old_abrt = SIG_DFL;
    void onCrtSignal(int sig)
    {
      settleForSignal();
      const Handler old = sig == SIGTERM ? g_old_term : g_old_abrt;
      std::signal(sig, old == SIG_ERR ? SIG_DFL : old);
      if (old == SIG_DFL || old == SIG_ERR) std::raise(sig);
      else if (old != SIG_IGN) old(sig);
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
#endif
  }

  // ---- Outputs ---------------------------------------------------------------

  namespace Outputs
  {
    void start()
    {
      std::lock_guard<std::mutex> lock(g_mu);
      g_complete.store(false);
      g_phase.store(OPEN);
    }

    bool active() { return g_phase.load() == OPEN; }

    std::string stage(const std::string& path, bool last)
    {
      if (!active()) return path;
      const std::string t = stageImpl(path, last);
      return t.empty() ? path : t;
    }

    std::string current(const std::string& path)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      const Entry* e = find(path);
      return e && !e->removal ? e->tmp.path.string() : path;
    }

    std::string next(const std::string& path)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      Entry* e = find(path);
      if (!e || e->removal || !e->folder.path.empty()) return std::string();
      Temp t;
      std::string why;
      if (!newTemp(e->target, t, why)) return std::string();
      e->extra.push_back(t);
      return t.path.string();
    }

    bool adopt(const std::string& path, const std::string& tmp)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      Entry* e = find(path);
      if (!e) return false;
      for (auto it = e->extra.begin(); it != e->extra.end(); ++it)
        if (it->path.string() == tmp)
        {
          Temp now = *it;
          e->extra.erase(it);
          removeTemp(e->tmp);
          e->tmp = now;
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

    bool removeAtCommit(const std::string& path)
    {
      std::error_code ec;
      if (path.empty() || !fs::is_regular_file(path, ec)) return false;
      if (!active()) return fs::remove(path, ec);
      std::lock_guard<std::mutex> lock(g_mu);
      if (Entry* e = find(path))
      {
        removeEntryFiles(*e);
        g_entries.erase(g_entries.begin() + (e - g_entries.data()));
      }
      Entry e;
      e.key = path;
      e.target = fs::path(path);
      e.removal = true;
      g_entries.push_back(std::move(e));
      return true;
    }

    void setComplete() { g_complete.store(true); }
    bool complete() { return g_complete.load(); }

    bool commit(std::string& err)
    {
      std::lock_guard<std::mutex> lock(g_mu);
      SignalBlock block;
      struct Mark
      {
        Mark() { t_committing = true; }
        ~Mark() { t_committing = false; }
      } mark;
      int expect = OPEN;
      if (!g_phase.compare_exchange_strong(expect, COMMITTING))
      {
        err = expect == ABORTED ? "the run was interrupted before its outputs were renamed"
                                : "no output transaction is open";
        return false;
      }
      std::vector<size_t> order;
      for (size_t i = 0; i < g_entries.size(); ++i)
        if (!g_entries[i].last) order.push_back(i);
      for (size_t i = 0; i < g_entries.size(); ++i)
        if (g_entries[i].last) order.push_back(i);

      struct Done
      {
        size_t i;
        fs::path bak;  ///< the earlier file, or empty when there was none
      };
      std::vector<Done> done;
      std::string failure;
      // 1. The data on the disk before any name changes.
      for (size_t i : order)
      {
        Entry& e = g_entries[i];
        if (e.removal) continue;
        std::error_code ec;
        if (!e.folder.path.empty() && !fs::exists(e.tmp.path, ec)) continue;  // the writer wrote nothing
        std::string why;
        if (!syncFile(e.tmp.path, why))
        {
          failure = "Cannot flush " + e.tmp.path.string() + " to the disk: " + why;
          break;
        }
      }
      // 2. The renames, in order; each earlier file kept as a backup.
      if (failure.empty())
        for (size_t i : order)
        {
          Entry& e = g_entries[i];
          std::error_code ec;
          if (!e.folder.path.empty() && !fs::exists(e.tmp.path, ec)) continue;
          const auto st = fs::symlink_status(e.target, ec);
          const bool exists = !ec && fs::exists(st);
          if (exists && !fs::is_regular_file(st) && !(e.removal && fs::is_symlink(st)))
          {
            failure = "Cannot replace " + e.key + ": it is no longer a regular file";
            break;
          }
          if (e.removal && !exists) continue;
          Done d{i, fs::path()};
          std::string why;
          if (exists)
          {
            d.bak = tempBeside(e.target, "bak", false);
            const bool kept = e.removal ? replaceFile(e.target, d.bak, why) : linkOrCopy(e.target, d.bak, why);
            if (!kept)
            {
              failure = "Cannot keep the earlier " + e.key + " as " + d.bak.string() + " while replacing it: " + why;
              removeQuiet(d.bak);
              break;
            }
#ifndef _WIN32
            if (!e.removal)
            {
              std::error_code ep;  // best effort: a mode we cannot copy keeps the new file's
              fs::permissions(e.tmp.path, st.permissions(), fs::perm_options::replace, ep);
            }
#endif
          }
          if (e.removal)
          {
            done.push_back(d);
            continue;
          }
          if (failRename(e.target, why) || !replaceFile(e.tmp.path, e.target, why))
          {
            failure = "Cannot rename " + e.tmp.path.string() + " to " + e.target.string() + ": " + why;
            if (!d.bak.empty()) removeQuiet(d.bak);
            break;
          }
          releaseSlot(e.tmp.slot);
          e.tmp.path.clear();
          done.push_back(d);
        }

      if (!failure.empty())
      {
        // 3. Back to the earlier files, newest rename first.
        std::string stranded;
        for (auto it = done.rbegin(); it != done.rend(); ++it)
        {
          const Entry& e = g_entries[it->i];
          std::string why;
          if (!it->bak.empty())
          {
            if (!replaceFile(it->bak, e.target, why))
              stranded += "; the earlier " + e.key + " is kept as " + it->bak.string() + " (" + why + ")";
          }
          else
          {
            std::error_code ec;
            fs::remove(e.target, ec);
            if (ec) stranded += "; this run's " + e.key + " could not be removed again (" + ec.message() + ")";
          }
        }
        for (Entry& e : g_entries) removeEntryFiles(e);
        g_entries.clear();
        g_phase.store(IDLE);
        err = failure + ". No output of this run was kept" +
              (stranded.empty() ? std::string("; the earlier files are back in place.") : stranded + ".");
        return false;
      }
      // 4. The new names on the disk, then the backups go.
      std::set<fs::path> dirs;
      for (const Done& d : done)
      {
        const fs::path dir = g_entries[d.i].target.parent_path();
        dirs.insert(dir.empty() ? fs::path(".") : dir);
      }
      for (const fs::path& d : dirs) syncFolder(d);
      for (const Done& d : done)
        if (!d.bak.empty()) removeQuiet(d.bak);
      for (Entry& e : g_entries) removeEntryFiles(e);
      g_entries.clear();
      g_phase.store(IDLE);
      return true;
    }

    void discard() noexcept
    {
      try
      {
        std::lock_guard<std::mutex> lock(g_mu);
        int expect = OPEN;
        g_phase.compare_exchange_strong(expect, IDLE);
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
      std::lock_guard<std::mutex> lock(g_mu);
      std::call_once(g_install_once, installHandlers);
      Entry e;
      e.target = fs::path(dir) / name;
      e.key = e.target.string();
      for (int attempt = 0; attempt < 8 && e.folder.path.empty(); ++attempt)
      {
        Temp f;
        f.path = fs::path(dir) / (".fastag-tmp-" + std::to_string(processId()) + "-" + randomTag());
        f.slot = registerSlot(f.path, FOLDER_SLOT);
        std::error_code ec;
        if (fs::create_directory(f.path, ec) && !ec) e.folder = f;
        else
        {
          releaseSlot(f.slot);
          if (!fs::exists(fs::symlink_status(f.path, ec))) break;
        }
      }
      if (e.folder.path.empty()) return dir;
      e.tmp.path = e.folder.path / name;
      e.tmp.slot = registerSlot(e.tmp.path, FILE_SLOT);
      const std::string out = e.folder.path.string();
      g_entries.push_back(std::move(e));
      return out;
    }

    bool isTemporaryName(const std::string& filename)
    {
      return !filename.empty() && filename[0] == '.' &&
             (filename.find(".fastag-tmp-") != std::string::npos || filename.find(".fastag-bak-") != std::string::npos);
    }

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
    const std::string t = stageImpl(path_, false);
    staged_ = !t.empty();
    direct_ = !staged_;
    write_ = staged_ ? t : path_;
    begun_ = true;
    committed_ = false;
    return true;
  }

  bool PartFile::open(std::ofstream& os, std::ios::openmode mode)
  {
    if (!begin()) return false;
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
}
