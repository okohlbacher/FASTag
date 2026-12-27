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
// Who can still hold a target too long on Windows (audit 2026-12-07; the
// replace fails after the retries, with replaceFileFailure()'s message, and
// nothing is damaged):
//   - FASTag's own input readers: std::ifstream and IndexedMzMLReader's
//     positioned reads open without FILE_SHARE_DELETE, ON PURPOSE for the
//     spectrum readers. They open the input several times (the index, then
//     one handle per worker clone, MgfReader likewise, the late checksum), and
//     every open trusts offsets taken from the first: while one handle blocks
//     a replace, all of them read the same file. With share-delete a replace
//     between two opens would mix two files. (POSIX has that gap: rename(2)
//     never waits for readers. Since 1.26 the readers pin the file's identity
//     at the first open and a run fails when its input changed:
//     src/FileIdentity.h.) The other readers of a
//     file FASTag replaces (taxonomy header probes, the -ini scan) read for
//     milliseconds, within the retry.
//   - OpenMS and its libraries: Xerces (mzML, idXML, -ini; FILE_SHARE_READ
//     only), std::ifstream (FASTA, mzQC, the SHA-1 of an MGF input), libzip
//     (mzPeak members), the vendor readers. Upstream; documented, not fixable
//     here.
//   - Other programs (a spreadsheet, an editor, a sync client).
// Not a holder: a mapped .taxdb/.ftz (TaxIndex maps with FILE_SHARE_DELETE).
// The POSIX-semantics rename replaces a mapped target and the mapping keeps
// the old bytes (replace_file_test "mapped target: replaced" on the hosted
// Windows Server 2022 runner, PR #320; windows.yml's "Windows replace
// probes" step prints it on every run). The MoveFileExW fallback (FAT, some
// shares) would refuse it.
// The GUI is no such holder: Rust's std opens with READ | WRITE | DELETE
// sharing, the results browser with READ | DELETE (browser.rs open_read), the
// WebView reads no files, and the CLI's log reaches the GUI through pipes.
//
// One retry budget (~1.5 s) for every target, outputs and caches alike
// (decided 2026-12-07): the holders a retry can wait out (a scanner, the
// indexer, a concurrent FASTag's short read) have stayed below it in CI;
// those it cannot (the above) hold for minutes, where a longer wait only
// delays the same failure, and during OutputGuard's commit every second per
// output also delays the app's Cancel. A failed cache publish costs nothing
// lasting (the run decodes in memory; the next run tries again). Revisit if
// replaceFileFailure()'s hint shows up for a large output.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <filesystem>
#include <string>

namespace FASTag
{
  /// Replaces @p to by @p from in one atomic step (an existing @p to
  /// included). @p write_through adds MOVEFILE_WRITE_THROUGH to the Windows
  /// fallback (it has no meaning for a rename within one volume). Allocates
  /// nothing (safe in a rollback). On failure returns false with the reason in
  /// errno (POSIX) or GetLastError() (Windows).
  bool replaceFileAtomic(const std::filesystem::path& from, const std::filesystem::path& to,
                         bool write_through = false) noexcept;

  /// Why the replaceFileAtomic() that just failed failed, for a message: the
  /// OS reason (read at once: call it before anything else can change errno
  /// or GetLastError()). On Windows, after the errors it retried (access
  /// denied, sharing or lock violation), also the likely cause and the cure:
  /// another program holding @p to open. Allocates: never in a rollback.
  std::string replaceFileFailure(const std::filesystem::path& to);
}
