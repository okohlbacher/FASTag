// Output safety: the input/output path guard and the run's atomic outputs.
//
// PathGuard. No output may be an input the run consumes, or another output,
// by any name: the exact path, a symlink, a hard link or a relative spelling.
// The tool registers every consumed input and every output it will write,
// then calls check() once, before the first output is opened.
//
// Outputs (1.16.6). Every file a FASTag run writes goes to a temporary file
// beside it, `.<name>.fastag-tmp-<pid>-<random><ext>` (<ext> is the output's
// own extension, which OpenMS's writers choose the format by), and is renamed
// onto its name only when the whole run has succeeded: main() calls
// Outputs::start() before the tool runs, Outputs::commit() after exit code 0
// and Outputs::discard() after any other. A failed run (any non-zero exit
// code), an exception, or SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGPIPE,
// SIGXFSZ, SIGXCPU, SIGUSR1, SIGUSR2 or SIGABRT (on
// Windows a console Ctrl-C, Ctrl-Break or close) removes the temporary files
// and leaves every file that was there before untouched. The commit:
//   1. flushes every temporary file to the disk (fsync; FlushFileBuffers);
//   2. renames them onto their names in the order they were staged, those
//      staged `last` (the tag table, -out) after all others. An existing
//      output is first hard-linked (where links are not supported: copied) to
//      a backup `.<name>.fastag-bak-<pid>-<random>`, and its permission bits
//      are copied onto the temporary file;
//   3. when a rename fails, puts back every output renamed before it, from
//      its backup (an output that did not exist before is removed again),
//      removes the temporary files and reports the failure: no output of the
//      run is kept, every earlier file is in place again;
//   4. after the last rename, flushes the folders (POSIX) and removes the
//      backups.
// The catchable termination signals are blocked on the committing thread. A
// signal that arrives during the commit (pending there, or handled on another
// thread, which waits up to 60 s) makes it roll back before the next rename
// or once the renamed names are flushed, so a signal leaves the earlier
// files; one after that ends a run whose outputs are all in place. SIGABRT
// (abort() on the committing thread) does not wait: like SIGKILL. A SIGKILL (or
// TerminateProcess) cannot be handled: the temporary files stay (hidden,
// named by the pid), the earlier outputs stay untouched; killed inside the
// commit itself (a few renames, milliseconds), some outputs may be new and
// the backups of the others remain.
//
// The stop request (Windows, 1.16.8, #173). Windows has no SIGTERM another
// process can send, and the app starts the CLI without a console, so a
// console Ctrl-Break cannot reach it either. The app names an event in
// FASTAG_STOP_EVENT instead (a manual-reset named event, `Local\...`): main()
// calls Outputs::watchStopRequest(), which sets the app's event
// `<name>-listening` (if it exists: the app ends a CLI that does not listen,
// an older one, at once) before it returns, and starts a thread that waits. Once the event is set it sets
// `<name>-stopping` (the app then waits longer for a commit in progress) and:
//   - before the commit: does what the SIGTERM handler does (the run is
//     aborted, its temporary files removed) and ends the process at once
//     with exit code 143 (128 + SIGTERM, as a POSIX shell reports a run
//     ended by SIGTERM) and "Stopped on request";
//   - during the commit: tells it to roll back and leaves the end to it: it
//     puts every renamed output back (or, past its last check, finishes)
//     and main() returns 143 with its message (or 0). The process is never
//     ended inside the commit by the watcher;
//   - after the commit: nothing; the run ends with exit code 0.
// Elsewhere watchStopRequest() does nothing: the app sends SIGTERM.
//
// What a staged output does with an existing target:
//   - a regular file is replaced by the rename; its permission bits are
//     copied, its owner and hard links are not kept (the name gets a new
//     file; another link to the old file keeps the old content);
//   - a symlink stays a link: the temporary file sits next to the file it
//     points to, and the rename replaces that file;
//   - a device, FIFO or other non-regular file (/dev/null, /dev/stdout, NUL)
//     is written directly: such an output cannot be atomic;
//   - when no temporary file can be created in the folder (a read-only folder
//     holding a writable file), the output is not written: stage() returns
//     "" (the writer's open fails, exit code 5), never the final path.
//
// Without Outputs::start() (unit tests, buildtaxdb) Outputs::stage() returns
// the path itself, and a PartFile renames its temporary file on commit().
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <fstream>
#include <ios>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace FASTag
{
  /**
    @brief Tests whether two paths name the same regular file.

    The same path after weakly_canonical, or the same file by fs::equivalent
    (hard link, symlink). A device or other non-regular file is never "the
    same": writing it twice truncates nothing. On Windows, NUL never matches.

    @param[in] a First path.
    @param[in] b Second path.
    @return True when @p a and @p b name the same regular file.
  */
  bool samePath(const std::string& a, const std::string& b);

  /**
    @brief The input/output collision guard.

    No output may be an input the run consumes, or another output, by any
    name (see the file comment). The temporary files of Outputs are new files
    of unique names, created exclusively: they cannot be another file.
  */
  class PathGuard
  {
  public:
    /**
      @brief Registers a consumed input.
      @param[in] opt The option name without the dash.
      @param[in] path The input path; an empty path is ignored.
    */
    void input(const char* opt, const std::string& path);
    /**
      @brief Registers an output.
      @param[in] opt The option name without the dash.
      @param[in] path The output path; an empty path is ignored.
    */
    void output(const char* opt, const std::string& path);
    /**
      @brief Checks the registered paths for collisions.

      Outputs are checked in registration order: against every input (in
      registration order), then against every earlier output.

      @return The first collision as an error message, or "" when there is none.
    */
    std::string check() const;

  private:
    struct Entry
    {
      std::string opt, path;
    };
    std::vector<Entry> ins_, outs_;
  };

  /// The run's outputs, written to temporary files and renamed at the end (see the file comment).
  namespace Outputs
  {
    /**
      @brief Starts the run's output transaction: from now on stage() stages.

      FASTag's main() calls it once, before the tool runs. The signal handlers
      are installed by the first stage() (after the input readers, which may
      install their own, so that these run first and hand the signal on).
    */
    void start();
    /// @brief Whether start() was called and neither commit() nor discard() has run.
    /// @return True while the transaction is open (also after a signal aborted it: it still stages).
    bool active();

    /**
      @brief The path to write the output @p path to.

      With the transaction open: a new, empty temporary file beside the
      output (beside a symlink's target), created exclusively and registered
      for commit(). A second call for the same @p path fails ("", an error
      printed): one output, one writer. Without the transaction, and for a device or other non-regular
      file, or when no temporary file can be created there (see the file
      comment): @p path itself.

      @param[in] path The output path as the option names it; "" is returned as is.
      @param[in] last Commit this output after all others (the tag table).
      @return The path to write; "" when no temporary file can be made (an
        error is printed when the folder exists): the open fails.
    */
    std::string stage(const std::string& path, bool last = false);

    /**
      @brief Where the data of the output @p path are now.
      @param[in] path The output path.
      @return Its temporary file while it is staged, else @p path.
    */
    std::string current(const std::string& path);

    /**
      @brief A further temporary file for a pass that rewrites the staged output @p path.

      The pass reads current(@p path), writes the returned file and calls
      adopt(). Removed with the others when the run fails.

      @param[in] path A staged output.
      @return The new temporary file, or "" when @p path is not staged (it is
        written directly) or no file can be created.
    */
    std::string next(const std::string& path);

    /**
      @brief Makes @p tmp (from next()) the data of the staged output @p path; its previous temporary file is removed.
      @param[in] path A staged output.
      @param[in] tmp The file next(@p path) returned.
      @return False when @p path is not staged or @p tmp is not its.
    */
    bool adopt(const std::string& path, const std::string& tmp);

    /**
      @brief The run does not write @p path after all: its temporary file is removed, an existing file stays.
      @param[in] path The output path.
    */
    void drop(const std::string& path) noexcept;

    /**
      @brief Renames every staged output onto its name (see the file comment).
      @param[out] err Why the commit failed; every earlier output is back in place.
      @return True when every output was renamed (and the transaction ends).
    */
    bool commit(std::string& err);

    /// @brief Removes every temporary file; the transaction ends. Earlier outputs stay untouched.
    void discard() noexcept;

    /**
      @brief Stages the file @p name that a writer creates in the folder @p dir (TOPPBase's -write_ctd).
      @param[in] dir The folder the writer is given.
      @param[in] name The file name it writes there.
      @return A new temporary folder beside the target to give the writer
        instead; @p dir when the transaction is not open, the target is a
        device or its folder does not exist (the writer's own error); a path
        inside a folder that does not exist when no temporary folder can be
        made, or the target exists and is not writable (the writer fails if
        it is used, nothing is written in place). A file the writer did not
        write is not committed.
    */
    std::string stageInFolder(const std::string& dir, const std::string& name);

    /**
      @brief Whether @p path names (by any spelling, samePath()) an output staged so far.
      @param[in] path A path.
      @return True when it is one of the run's staged outputs.
    */
    bool isOutput(const std::string& path);

    /**
      @brief Whether stage(@p path) writes @p path itself (with the transaction open): a device, FIFO or other
        non-regular file such as /dev/stdout, also behind a symlink (see the file comment).
      @param[in] path An output path; "" gives false.
      @return True when what the run writes there cannot be taken back.
    */
    bool writtenDirectly(const std::string& path);

    /**
      @brief Whether @p filename is the name of a temporary or backup file of Outputs.
      @param[in] filename A file name (no folder).
      @return True for `.<name>.fastag-tmp-*` and `.<name>.fastag-bak-*`.
    */
    bool isTemporaryName(const std::string& filename);

    /**
      @brief Has a signal that ends the run also remove @p path, a temporary file or folder of the run that is no output.

      Folders are removed when empty, in the order they were registered: the deepest first.
      @param[in] path A file or folder; it need not exist yet.
      @param[in] folder Whether it is a folder.
      @return For releaseTemporary(); -1 when it cannot be registered (the signal then leaves it).
    */
    int guardTemporary(const std::string& path, bool folder);
    /// @brief Ends guardTemporary() for @p slot, once the run has removed the file or folder itself.
    void releaseTemporary(int slot) noexcept;

    /// @brief Removes every temporary file still registered. Async-signal-safe; for the signal handlers and tests.
    void removeTemporaries() noexcept;

    /// The exit code of a run ended by a stop request (128 + SIGTERM).
    constexpr int STOP_EXIT_CODE = 143;

    /**
      @brief Watches the stop request the app names in FASTAG_STOP_EVENT (Windows; see the file comment).

      Call once, after start(). Does nothing elsewhere, without the variable,
      or (with a warning) when the event cannot be opened.
    */
    void watchStopRequest();

    /// @brief Whether a stop request was seen (Windows; always false elsewhere).
    /// @return True once the watcher has seen the event set.
    bool stopRequested();

    /**
      @brief Held for one TOPPBase read of an output option (TOPPFASTag::getStringOption_,
      getStringList_), and for a -write_ini or tool description export.

      On Windows the stop watcher waits until no such read is in progress before
      it ends the process, and none starts after that: TOPPBase's check of an
      output path that does not exist yet creates and removes a hidden probe
      file in its folder (OpenMS File::writable, ".<date>_<time>_<pid>_<n>.omswt"),
      which a stop between the two left behind. Re-entrant on one thread (an
      export holds it around reads that hold it too). @p hold false: nothing
      (an input or plain option: a stalled input check must not hold off a stop).
      Nothing elsewhere (a SIGTERM handler cannot wait for a lock).
    */
    class OptionRead
    {
    public:
#ifdef _WIN32
      explicit OptionRead(const std::string& name, bool hold = true);
      ~OptionRead();
#else
      explicit OptionRead(const std::string&, bool = true) {}
#endif
      OptionRead(const OptionRead&) = delete;
      OptionRead& operator=(const OptionRead&) = delete;
#ifdef _WIN32
    private:
      bool held_ = false;
#endif
    };

    /**
      @brief Writes a staged output back to the disk while it is still being written (Linux).

      The commit flushes every temporary file to the disk before the renames
      (fsync). A tag table of several GB written in a few seconds is then
      written back only at its end: on ext4 at the close() after the loop
      (truncating the staged file at its open makes close() start the
      write-back, auto_da_alloc), on other file systems in the commit's
      fsync; either way the run waited for the whole file (1.3 s for 4.1 GB
      on dax). This starts the write-back of the part already written every
      WRITE_BEHIND_STEP bytes from a thread of its own (sync_file_range,
      SYNC_FILE_RANGE_WRITE: start, do not wait), so it overlaps the run and
      the end waits only for the rest. Best effort: a file it cannot open,
      or a failing call, only stops it; the commit's fsync stays the
      guarantee. The file's bytes are not touched. Elsewhere it does nothing.
    */
    class WriteBehind
    {
    public:
      /// Bytes written between two write-back requests.
      static constexpr long long WRITE_BEHIND_STEP = 64ll << 20;
      /**
        @brief Starts the write-back thread for @p path (a staged temporary file; nothing for "").
        @param[in] path The file another stream is writing.
      */
      explicit WriteBehind(const std::string& path);
      /// @brief Stops the thread (stop()).
      ~WriteBehind();
      /// @brief Stops the thread and closes its handle; the data not yet written back stays to the close and the commit.
      void stop();
      WriteBehind(const WriteBehind&) = delete;
      WriteBehind& operator=(const WriteBehind&) = delete;

    private:
      struct Impl;
      std::unique_ptr<Impl> impl_;
    };
  }

  /**
    @brief One output written to a temporary file and renamed on success.

    With the run's transaction open (Outputs::start()) the output is staged:
    commit() marks it complete and Outputs::commit() renames it with the
    run's other outputs. Without it, commit() renames it at once. See the file
    comment for how an existing target (regular file, symlink, device) is
    handled.
  */
  class PartFile
  {
  public:
    /**
      @brief Creates the writer for an output path; nothing is touched on disk yet.
      @param[in] path The output path the caller named.
    */
    explicit PartFile(std::string path);
    /// @brief Removes the temporary file unless commit() succeeded (see discard()).
    ~PartFile();
    PartFile(const PartFile&) = delete;
    PartFile& operator=(const PartFile&) = delete;

    /**
      @brief Prepares the write: creates the temporary file (writePath()).

      For a writer that opens the file itself: write to writePath() after
      this. Calling it again does nothing.

      @return False (with error() set) when the temporary file cannot be made.
    */
    bool begin();
    /**
      @brief Calls begin(), then opens a stream on writePath().
      @param[out] os The stream to open on writePath().
      @param[in] mode The open mode.
      @return False (with error() set) on failure; true otherwise.
    */
    bool open(std::ofstream& os, std::ios::openmode mode = std::ios::out);
    /**
      @brief The output is complete. Close the stream first.

      With the run's transaction: it stays staged for Outputs::commit().
      Without: renamed onto the target now.

      @return False (with error() set, the temporary file removed) on failure.
    */
    bool commit();
    /// @brief The output is not written: the temporary file is removed, a file already at the path stays.
    void discard() noexcept;

    /**
      @brief A further temporary file for a pass from writePath() to a new version of the output.
      @return The file to write; writePath() itself for a direct write; "" (with error() set) on failure.
    */
    std::string next();
    /**
      @brief Makes @p tmp (from next()) the output's data; the previous temporary file is removed.
      @param[in] tmp The file next() returned.
      @return False (with error() set) on failure.
    */
    bool adopt(const std::string& tmp);

    /// @brief The path the caller named.
    /// @return The output path as given to the constructor.
    const std::string& path() const { return path_; }
    /// @brief Where the data go: the temporary file, or the target for a direct write.
    /// @return The path to write to (set by begin()).
    const std::string& writePath() const { return write_; }
    /// @brief Whether the output is written directly (a device, or no temporary file possible).
    /// @return True for a direct write.
    bool direct() const { return direct_; }
    /// @brief The last error message.
    /// @return The message, or "" when no step failed.
    const std::string& error() const { return error_; }

  private:
    std::string path_, write_, error_;
    bool direct_ = false, begun_ = false, committed_ = false, staged_ = false;
  };
}
