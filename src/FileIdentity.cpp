// Which file an input path names; see FileIdentity.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "FileIdentity.h"

#include <OpenMS/SYSTEM/PathUtils.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace FASTag
{
  namespace
  {
#ifdef _WIN32
    FileIdentity of_info(HANDLE h)
    {
      FileIdentity id;
      BY_HANDLE_FILE_INFORMATION info{};
      if (GetFileType(h) != FILE_TYPE_DISK || !GetFileInformationByHandle(h, &info) ||
          (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return id;
      id.device = info.dwVolumeSerialNumber;
      id.inode = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
      id.size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
      id.mtime_ns = static_cast<std::int64_t>((static_cast<std::uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) |
                                              info.ftLastWriteTime.dwLowDateTime);
      id.known = true;
      return id;
    }
#else
    FileIdentity of_stat(const struct stat& st)
    {
      FileIdentity id;
      if (!S_ISREG(st.st_mode)) return id;
      id.device = static_cast<std::uint64_t>(st.st_dev);
      id.inode = static_cast<std::uint64_t>(st.st_ino);
      id.size = static_cast<std::uint64_t>(st.st_size);
#ifdef __APPLE__
      const struct timespec& t = st.st_mtimespec;
#else
      const struct timespec& t = st.st_mtim;
#endif
      id.mtime_ns = static_cast<std::int64_t>(t.tv_sec) * 1000000000 + static_cast<std::int64_t>(t.tv_nsec);
      id.known = true;
      return id;
    }
#endif
  }

  FileIdentity FileIdentity::ofPath(const std::string& path)
  {
    if (path.empty()) return {};
#ifdef _WIN32
    // Attributes only, every sharing mode: blocks no other open, rename or delete. The path is
    // converted as the readers convert it (RawFile, src/Platform.cpp).
    HANDLE h = CreateFileW(OpenMS::to_path(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    const FileIdentity id = of_info(h);
    CloseHandle(h);
    return id;
#else
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) return {};
    return of_stat(st);
#endif
  }

#ifdef _WIN32
  FileIdentity FileIdentity::ofHandle(void* handle)
  {
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return {};
    return of_info(static_cast<HANDLE>(handle));
  }
#else
  FileIdentity FileIdentity::ofDescriptor(int fd)
  {
    struct stat st{};
    if (fd < 0 || ::fstat(fd, &st) != 0) return {};
    return of_stat(st);
  }
#endif

  bool FileIdentity::sameAs(const FileIdentity& other) const
  {
    return known && other.known && device == other.device && inode == other.inode && size == other.size &&
           mtime_ns == other.mtime_ns;
  }

  std::string FileIdentity::changeSince(const FileIdentity& first) const
  {
    if (!known) return "it is gone or no longer a regular file";
    if (device != first.device || inode != first.inode) return "another file has taken its name";
    if (size != first.size)
      return "its size changed from " + std::to_string(first.size) + " to " + std::to_string(size) + " bytes";
    return "it was written to (its modification time changed)";
  }

  InputChanged::InputChanged(const char* file, int line, const char* function, const std::string& path,
                             const FileIdentity& first, const FileIdentity& now)
    : OpenMS::Exception::FileNotReadable(file, line, function, path), message_(message(path, first, now))
  {
  }

  const char* InputChanged::what() const noexcept { return message_.c_str(); }

  std::string InputChanged::message(const std::string& path, const FileIdentity& first, const FileIdentity& now)
  {
    return "Input '" + path + "' changed while FASTag was reading it: " + now.changeSince(first) +
           ". Run FASTag again on a file that stays unchanged until the run ends.";
  }

  void requireSameFile(const std::string& path, const FileIdentity& first, const FileIdentity& now)
  {
    if (first.known && !now.sameAs(first))
      throw InputChanged(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path, first, now);
  }

  void testRenameOntoInputInOpen(const std::string& path)
  {
    const char* hooks = std::getenv("FASTAG_TEST_HOOKS");
    if (!hooks || std::strcmp(hooks, "1") != 0) return;
    const char* other = std::getenv("FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN");
    std::error_code ec;
    if (!other || !*other || !std::filesystem::exists(other, ec)) return;  // no hook, or its rename was made
    std::filesystem::rename(other, path, ec);
    std::cerr << "FASTAG_TEST renamed onto the input in the reader's open"
              << (ec ? ": failed, " + ec.message() : std::string()) << std::endl;
  }
}
