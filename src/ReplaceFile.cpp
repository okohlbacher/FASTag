// Atomic replace of one file by another; see ReplaceFile.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "ReplaceFile.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <cstring>
#endif

#include <system_error>

namespace FASTag
{
#ifdef _WIN32
  namespace
  {
    // FILE_RENAME_INFO as SDKs since 10.0.16299 declare it (the Flags member
    // of the union), and the FileRenameInfoEx class: spelled out so that an
    // older SDK compiles it too.
    struct RenameInfoEx
    {
      DWORD Flags;
      HANDLE RootDirectory;
      DWORD FileNameLength;
      WCHAR FileName[1];
    };
    constexpr int kFileRenameInfoEx = 22;
    constexpr DWORD kReplaceIfExists = 0x1;  // FILE_RENAME_FLAG_REPLACE_IF_EXISTS
    constexpr DWORD kPosixSemantics = 0x2;   // FILE_RENAME_FLAG_POSIX_SEMANTICS
    constexpr DWORD kMaxName = 4096;         // longer targets take MoveFileExW

    // The POSIX-semantics rename; 0 or the error.
    DWORD posixReplace(const wchar_t* from, const wchar_t* to) noexcept
    {
      union
      {
        RenameInfoEx info;
        unsigned char bytes[sizeof(RenameInfoEx) + kMaxName * sizeof(WCHAR)];
      } buf;
      const DWORD n = GetFullPathNameW(to, kMaxName, buf.info.FileName, nullptr);
      if (n == 0 || n >= kMaxName) return ERROR_FILENAME_EXCED_RANGE;
      // The source itself, not a link it might be (as MoveFileExW renames it).
      HANDLE h = CreateFileW(from, DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
      if (h == INVALID_HANDLE_VALUE) return GetLastError();
      buf.info.Flags = kReplaceIfExists | kPosixSemantics;
      buf.info.RootDirectory = nullptr;
      buf.info.FileNameLength = n * sizeof(WCHAR);
      const BOOL ok = SetFileInformationByHandle(h, static_cast<FILE_INFO_BY_HANDLE_CLASS>(kFileRenameInfoEx), &buf.info,
                                                 static_cast<DWORD>(sizeof(RenameInfoEx) + n * sizeof(WCHAR)));
      const DWORD e = ok ? 0 : GetLastError();
      CloseHandle(h);
      return e;
    }

    bool transient(DWORD e) noexcept
    {
      return e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION;
    }
  }

  bool replaceFileAtomic(const std::filesystem::path& from, const std::filesystem::path& to, bool write_through) noexcept
  {
    constexpr int kTries = 10;
    const DWORD flags = MOVEFILE_REPLACE_EXISTING | (write_through ? MOVEFILE_WRITE_THROUGH : 0);
    DWORD e = 0;
    for (int attempt = 1;; ++attempt)
    {
      if (posixReplace(from.c_str(), to.c_str()) == 0) return true;
      if (MoveFileExW(from.c_str(), to.c_str(), flags) != 0) return true;
      e = GetLastError();
      if (!transient(e) || attempt == kTries) break;
      Sleep(attempt == 1 ? 50 : attempt == 2 ? 100 : 200);
    }
    SetLastError(e);
    return false;
  }

  std::string replaceFileFailure(const std::filesystem::path& to)
  {
    const DWORD e = GetLastError();
    std::string why = std::system_category().message(static_cast<int>(e));
    if (transient(e))
    {
      // A name the ANSI code page cannot spell (a process without FASTag's
      // UTF-8 manifest) throws: then "the file".
      std::string name = "the file";
      try { name = to.filename().string(); } catch (const std::exception&) {}
      why += " (if another program, such as a spreadsheet, an editor, a sync client or a virus scanner, has " + name +
             " open, close it and run again)";
    }
    return why;
  }
#else
  bool replaceFileAtomic(const std::filesystem::path& from, const std::filesystem::path& to, bool) noexcept
  {
    return std::rename(from.c_str(), to.c_str()) == 0;
  }

  std::string replaceFileFailure(const std::filesystem::path&) { return std::strerror(errno); }
#endif
}
