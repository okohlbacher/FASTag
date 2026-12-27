// Which file an input path names, so that a reader that opens the input again
// can tell whether it is still the file it first opened (1.26).
//
// FASTag reads an input through more than one open: each worker's reader
// copy opens its own handle and reads at the byte offsets its original took
// from the first open (IndexedMzMLReader, MgfReader, the gzip cursors), and
// some reads go by the path again (the run header, -qc_out's run metadata,
// the SHA-1 of an MGF for -out_spectra). On POSIX nothing stops another
// program from renaming a different file onto the input meanwhile (rename(2)
// does not wait for readers), and a copy would then read the other file at
// the first file's offsets. On Windows the readers' handles refuse that
// rename (no FILE_SHARE_DELETE, on purpose: src/ReplaceFile.h), but not a
// write in place.
//
// The identity is the file's device and inode (Windows: volume serial number
// and file index), its size and its modification time: another file renamed
// onto the path has another inode, a file written in place another size or
// time. Only a regular file has one: a pipe's size changes as it is read, and
// a folder's (a Bruker .d) time whenever a file in it comes or goes.
//
// The readers pin the identity of the first handle they open and compare every
// later open with it (IndexedMzMLReader and the gzip cursors through the new
// handle itself; MgfReader, whose streams have no handle to ask, through the
// path right after the open). A run pins the file its input path names before
// it opens it and checks once more when it ends (TOPPFASTag::main_), which
// covers the reads by the path in between, OpenMS's readers included. A handle
// is compared with a handle and a path with a path: some file systems
// (overlayfs before Linux 4.19) give an open file the device and inode of the
// layer below, where the path has the overlay's. A change fails the run with
// INPUT_FILE_NOT_READABLE (exit code 2) and says what changed; no output file
// is written (a device or pipe keeps what it got, and the message names it).
// Not caught: a file swapped away and back between two checks.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/CONCEPT/Exception.h>

#include <cstdint>
#include <string>

namespace FASTag
{
  /// @brief Which regular file a path or an open handle names, and its size and modification time.
  struct FileIdentity
  {
    std::uint64_t device = 0;  ///< st_dev; Windows: the volume serial number
    std::uint64_t inode = 0;   ///< st_ino; Windows: the file index
    std::uint64_t size = 0;    ///< bytes
    std::int64_t mtime_ns = 0; ///< modification time (ns since the epoch; Windows: 100 ns units since 1601)
    bool known = false;        ///< false: not a regular file, or it could not be examined

    /**
      @brief The file @p path names now (following symbolic links, as an open does).
      @return Not known() when there is no such file or it is no regular file.
    */
    static FileIdentity ofPath(const std::string& path);
#ifdef _WIN32
    /// @brief The file an open handle (a HANDLE) reads.
    static FileIdentity ofHandle(void* handle);
#else
    /// @brief The file an open descriptor reads.
    static FileIdentity ofDescriptor(int fd);
#endif

    /// @brief Whether both are known and name the same file, unchanged.
    bool sameAs(const FileIdentity& other) const;
    /**
      @brief What changed since @p first, for a message: "another file has taken its name",
        "its size changed from 10 to 12 bytes", ...
    */
    std::string changeSince(const FileIdentity& first) const;
  };

  /**
    @brief A reader opened its input again and found another file, or the file changed.

    A FileNotReadable (exit code INPUT_FILE_NOT_READABLE) with a message that
    says so.
  */
  class InputChanged : public OpenMS::Exception::FileNotReadable
  {
  public:
    InputChanged(const char* file, int line, const char* function, const std::string& path,
                 const FileIdentity& first, const FileIdentity& now);
    const char* what() const noexcept override;
    /// @brief The message: "'<path>' changed while FASTag was reading it: <what changed>."
    static std::string message(const std::string& path, const FileIdentity& first, const FileIdentity& now);

  private:
    std::string message_;
  };

  /**
    @brief Throws InputChanged when @p first is known and @p now is not the same file.

    @param[in] path The input, for the message.
    @param[in] first The identity pinned at the first open.
    @param[in] now The identity of the file opened, or named by @p path, now.
    @throw InputChanged as said.
  */
  void requireSameFile(const std::string& path, const FileIdentity& first, const FileIdentity& now);

  /**
    @brief Test hook (test/input_identity_test.cpp, test/input_identity_cli_test.sh), live only with
      FASTAG_TEST_HOOKS=1: renames the file FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN names onto @p path, if it
      is still there. The readers call it inside their first open of a file on disk, after they pinned it
      and before their reads by the path.
  */
  void testRenameOntoInputInOpen(const std::string& path);
}
