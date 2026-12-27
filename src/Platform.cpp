// See Platform.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "Platform.h"

#include <OpenMS/SYSTEM/PathUtils.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <cerrno>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace FASTag
{
  namespace
  {
    /// ReadFile takes a DWORD, and Darwin's pread fails with EINVAL above INT_MAX bytes (Linux shortens the read).
    constexpr std::size_t MAX_CALL = std::size_t{1} << 30;
  }

  RawFile::~RawFile()
  {
    close();
  }

#ifdef _WIN32
  bool RawFile::open(const std::string& path)
  {
    close();
    handle_ = reinterpret_cast<std::intptr_t>(CreateFileW(OpenMS::to_path(path).c_str(), GENERIC_READ,
                                                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                                          FILE_ATTRIBUTE_NORMAL, nullptr));
    return handle_ != -1;
  }

  void RawFile::close()
  {
    if (handle_ != -1) CloseHandle(reinterpret_cast<HANDLE>(handle_));
    handle_ = -1;
  }

  std::int64_t RawFile::size() const
  {
    LARGE_INTEGER size{};
    return GetFileSizeEx(reinterpret_cast<HANDLE>(handle_), &size) ? static_cast<std::int64_t>(size.QuadPart) : -1;
  }

  std::int64_t RawFile::readAt(std::uint64_t offset, void* dst, std::size_t n)
  {
    OVERLAPPED at{};
    at.Offset = static_cast<DWORD>(offset & 0xffffffffu);
    at.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD got = 0;
    if (ReadFile(reinterpret_cast<HANDLE>(handle_), dst, static_cast<DWORD>(std::min(n, MAX_CALL)), &got, &at))
    {
      return static_cast<std::int64_t>(got);
    }
    const DWORD e = GetLastError();
    if (e == ERROR_HANDLE_EOF) return 0;
    error_ = "Windows error " + std::to_string(e);
    return -1;
  }

  FileIdentity RawFile::identity() const
  {
    return FileIdentity::ofHandle(reinterpret_cast<HANDLE>(handle_));
  }

  unsigned long processId()
  {
    return GetCurrentProcessId();
  }

  void setEnv(const std::string& name, const std::string& value, bool overwrite)
  {
    if (overwrite || std::getenv(name.c_str()) == nullptr) _putenv_s(name.c_str(), value.c_str());
  }
#else
  bool RawFile::open(const std::string& path)
  {
    close();
    handle_ = ::open(path.c_str(), O_RDONLY);
    return handle_ != -1;
  }

  void RawFile::close()
  {
    if (handle_ != -1) ::close(static_cast<int>(handle_));
    handle_ = -1;
  }

  std::int64_t RawFile::size() const
  {
    struct stat st{};
    if (::fstat(static_cast<int>(handle_), &st) != 0 || S_ISDIR(st.st_mode)) return -1;
    return static_cast<std::int64_t>(st.st_size);
  }

  std::int64_t RawFile::readAt(std::uint64_t offset, void* dst, std::size_t n)
  {
    while (true)
    {
      const ssize_t got = ::pread(static_cast<int>(handle_), dst, std::min(n, MAX_CALL), static_cast<off_t>(offset));
      if (got >= 0) return static_cast<std::int64_t>(got);
      if (errno == EINTR) continue;
      error_ = std::strerror(errno);
      return -1;
    }
  }

  FileIdentity RawFile::identity() const
  {
    return FileIdentity::ofDescriptor(static_cast<int>(handle_));
  }

  unsigned long processId()
  {
    return static_cast<unsigned long>(getpid());
  }

  void setEnv(const std::string& name, const std::string& value, bool overwrite)
  {
    ::setenv(name.c_str(), value.c_str(), overwrite ? 1 : 0);
  }
#endif
}
