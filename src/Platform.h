// The operating-system calls several FASTag sources need, in one place: a file
// read at explicit offsets, the process id and setting an environment variable.
//
// Platform code elsewhere is what cannot be shared: OutputGuard (stop signals
// and staged outputs), TaxIndex (the memory map and the cache's access check),
// ReplaceFile and FileIdentity. Before adding an #ifdef, look here and in
// OpenMS (PathUtils, File, StringUtils); test/platform_code_test.sh holds the
// list of sources that may have one.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "FileIdentity.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace FASTag
{
  /**
    @brief A file opened for reading at explicit offsets.

    One call per read (pread, or ReadFile with an offset), where a stream needs
    a seek and a read and copies through its own buffer. One RawFile is for
    one thread: a failed read stores its error text.
  */
  class RawFile
  {
  public:
    RawFile() = default;
    RawFile(const RawFile&) = delete;
    RawFile& operator=(const RawFile&) = delete;
    ~RawFile();

    /**
      @brief Opens a file, after closing the one this object had open.

      On Windows it is shared for reading and writing, as std::ifstream shares
      it, and not for deletion (see ReplaceFile.h). No FILE_FLAG_RANDOM_ACCESS:
      the readers walk forward, so the sequential read-ahead helps.

      @param[in] path file name (UTF-8)
      @return false when it cannot be opened
    */
    bool open(const std::string& path);

    /// @brief Closes the file, if one is open.
    void close();

    /// @brief The file's size in bytes, or -1 when it has none (a folder) or it cannot be read.
    std::int64_t size() const;

    /**
      @brief Reads at an offset, in one call of at most 1 GiB.

      @param[in] offset where to read
      @param[out] dst receives the bytes
      @param[in] n the most bytes to read
      @return the number of bytes read, 0 at the end of the file, -1 on an error (see error())
    */
    std::int64_t readAt(std::uint64_t offset, void* dst, std::size_t n);

    /// @brief The system's text for the last error of readAt().
    const std::string& error() const { return error_; }

    /// @brief The file the handle reads.
    FileIdentity identity() const;

  private:
    std::intptr_t handle_ = -1;  ///< the descriptor; Windows: the HANDLE (INVALID_HANDLE_VALUE is -1)
    std::string error_;
  };

  /// @brief The id of this process.
  unsigned long processId();

  /**
    @brief Sets an environment variable of this process.

    @param[in] name the variable
    @param[in] value its value
    @param[in] overwrite false: a variable that is set keeps its value
  */
  void setEnv(const std::string& name, const std::string& value, bool overwrite);
}
