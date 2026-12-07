// Atomic replace of one file by another: the one rename every writer that
// publishes a finished file uses (OutputGuard's outputs and their rollback,
// the taxonomy cache and its stamp, buildtaxdb's staged outputs).
//
// POSIX: rename(2), atomic for readers; a reader that has the old file open
// keeps reading it.
//
// Windows: MoveFileExW(MOVEFILE_REPLACE_EXISTING) refuses (ERROR_ACCESS_DENIED
// or ERROR_SHARING_VIOLATION) while any other handle has the target open,
// even one opened with FILE_SHARE_DELETE, and transiently while a scanner
// (Defender, the indexer) has the new file open. replaceFileAtomic() therefore
//   1. renames with POSIX semantics first (SetFileInformationByHandle,
//      FileRenameInfoEx, FILE_RENAME_FLAG_POSIX_SEMANTICS | REPLACE_IF_EXISTS,
//      Windows 10 1709 and later, NTFS): the target is replaced although
//      readers that opened it with FILE_SHARE_DELETE still have it open (they
//      keep reading the old file, as on POSIX);
//   2. falls back to MoveFileExW where that is not supported (an older
//      Windows, FAT, some network shares) or failed;
//   3. retries both, at most 10 times over about 1.5 s (50, 100, then 200 ms),
//      only while the error is ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION or
//      ERROR_LOCK_VIOLATION: a reader without FILE_SHARE_DELETE (a C runtime
//      stream, another program) or a scanner that holds the file briefly.
// Either the whole new file is at @p to or the earlier one is (or none, when
// there was none): never a mix, never a missing target in between.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <filesystem>

namespace FASTag
{
  /// Replaces @p to by @p from in one atomic step (an existing @p to
  /// included). @p write_through adds MOVEFILE_WRITE_THROUGH to the Windows
  /// fallback (it has no meaning for a rename within one volume). Allocates
  /// nothing (safe in a rollback). On failure returns false with the reason in
  /// errno (POSIX) or GetLastError() (Windows).
  bool replaceFileAtomic(const std::filesystem::path& from, const std::filesystem::path& to,
                         bool write_through = false) noexcept;
}
