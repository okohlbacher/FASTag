// 1.26 (src/FileIdentity.h): a reader that opens its input again opens the file it first opened, or fails.
//
// A reader copy reads at the byte offsets its original took from the first open. Another file renamed onto
// the input meanwhile (POSIX: rename(2) does not wait for readers; Windows refuses it while a reader holds
// the file), or the file written in place, would have the copy read other bytes at those offsets.
//
//  1. FileIdentity: two descriptors of one file agree; a rename onto the path, a write in place and a
//     new modification time each change it; a folder, a missing file and an empty path have none.
//  2. IndexedMzMLReader and MgfReader: a copy made after another file was renamed onto the input (POSIX), or
//     after the file was appended to (everywhere), throws InputChanged (a FileNotReadable: exit code 2)
//     saying what changed. A copy of the unchanged file reads a spectrum as the original did; after the rename
//     the original still reads it (after the append only the copy's refusal is checked).
//  3. Gzip cursors: a cursor of an index whose file was replaced by one of the same size, or only got a new
//     modification time, fails to read ("changed after it was indexed"), where a size check alone let it
//     decompress the file.
//  4. A rename during the first open (POSIX; the test hook FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN, between the
//     reader's first open and its reads by the path): IndexedMzMLReader and MgfReader throw InputChanged
//     instead of pairing the other file's index or blocks with the first file's handle.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "FileIdentity.h"
#include "GzipInput.h"
#include "IndexedMzMLReader.h"
#include "MgfReader.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/KERNEL/MSSpectrum.h>

#include <zlib.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#ifndef FASTAG_TEST_DATA
#error "FASTAG_TEST_DATA must point at test/fixtures"
#endif

namespace fs = std::filesystem;
using FASTag::FileIdentity;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok)
    {
      std::cerr << "FAIL: " << what << "\n";
      ++failures;
    }
  }
  bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

  fs::path dir;
  std::string at(const std::string& name) { return (dir / name).string(); }
  std::string fixture(const std::string& name) { return std::string(FASTAG_TEST_DATA) + "/" + name; }

  void copy(const std::string& from, const std::string& to)
  {
    fs::copy_file(from, to, fs::copy_options::overwrite_existing);
  }
  void append(const std::string& path, const std::string& bytes)
  {
    std::ofstream(path, std::ios::binary | std::ios::app) << bytes;
  }
  /// Moves the file's modification time by @p seconds, nothing else.
  void touch(const std::string& path, int seconds)
  {
    fs::last_write_time(path, fs::last_write_time(path) + std::chrono::seconds(seconds));
  }

  /// The message of the InputChanged @p make throws: "" when it throws none, "OTHER: ..." for any other exception.
  std::string changed_error(const std::function<void()>& make)
  {
    try
    {
      make();
    }
    catch (const FASTag::InputChanged& e)
    {
      return e.what();
    }
    catch (const std::exception& e)
    {
      return std::string("OTHER: ") + e.what();
    }
    return {};
  }

  bool same_peaks(const OpenMS::MSSpectrum& a, const OpenMS::MSSpectrum& b)
  {
    if (a.size() != b.size() || a.getNativeID() != b.getNativeID()) return false;
    for (std::size_t k = 0; k < a.size(); ++k)
      if (a[k].getMZ() != b[k].getMZ() || a[k].getIntensity() != b[k].getIntensity()) return false;
    return true;
  }

  void gzip_file(const std::string& from, const std::string& to)
  {
    std::ifstream in(from, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    gzFile out = gzopen(to.c_str(), "wb6");
    gzwrite(out, text.data(), static_cast<unsigned>(text.size()));
    gzclose(out);
  }

  // ---- 1. FileIdentity -------------------------------------------------------
  void identity()
  {
    copy(fixture("Ecoli_MS2_small.mgf"), at("id.mgf"));
    const FileIdentity first = FileIdentity::ofPath(at("id.mgf"));
    check(first.known && first.size == fs::file_size(at("id.mgf")), "a regular file has an identity");
    check(FileIdentity::ofPath(at("id.mgf")).sameAs(first), "the same file, asked twice");
#ifndef _WIN32
    {
      // (Handles are compared with handles and paths with paths: overlayfs before Linux 4.19 gives an open
      // file the device and inode of the layer below.)
      const int a = ::open(at("id.mgf").c_str(), O_RDONLY), b = ::open(at("id.mgf").c_str(), O_RDONLY);
      check(FileIdentity::ofDescriptor(a).known && FileIdentity::ofDescriptor(a).sameAs(FileIdentity::ofDescriptor(b)),
            "two descriptors of one file agree");
      ::close(a);
      ::close(b);
    }
#endif
    check(!FileIdentity::ofPath(at("missing.mgf")).known, "a missing file has none");
    check(!FileIdentity::ofPath(dir.string()).known, "a folder has none");
    check(!FileIdentity::ofPath("").known, "an empty path has none");
    check(!FileIdentity().sameAs(FileIdentity()), "two unknown identities are not the same file");

    // Another file renamed onto the path: the name stays, the file is another.
    copy(fixture("Ecoli_MS2_small.mgf"), at("other.mgf"));
    fs::rename(at("other.mgf"), at("id.mgf"));
    const FileIdentity renamed = FileIdentity::ofPath(at("id.mgf"));
    check(!renamed.sameAs(first) && renamed.changeSince(first) == "another file has taken its name",
          "a copy renamed onto the path is another file: " + renamed.changeSince(first));
    // Written in place: the size, or only the time.
    append(at("id.mgf"), "\n");
    const FileIdentity grown = FileIdentity::ofPath(at("id.mgf"));
    check(!grown.sameAs(renamed) && has(grown.changeSince(renamed), "size changed from"),
          "an append changes the size: " + grown.changeSince(renamed));
    touch(at("id.mgf"), 5);
    const FileIdentity touched = FileIdentity::ofPath(at("id.mgf"));
    check(!touched.sameAs(grown) && has(touched.changeSince(grown), "modification time"),
          "a new modification time: " + touched.changeSince(grown));
    check(has(FASTag::InputChanged::message("x.mzML", first, FileIdentity()), "is gone"), "a vanished file");
  }

  // ---- 2. reader copies --------------------------------------------------------
  void indexed_mzml()
  {
    const std::string in = at("run.mzML");
    copy(fixture("Ecoli_MS2_small.mzML"), in);
    FASTag::IndexedMzMLReader r(in);
    check(r.ok() && r.getNrSpectra() > 10, "the fixture opens");
    const OpenMS::Size k = r.getNrSpectra() / 2;
    const OpenMS::MSSpectrum before = r.getSpectrumAnyLevel(k);
    check(changed_error([&] {
            FASTag::IndexedMzMLReader c(r);
            check(c.ok() && same_peaks(c.getSpectrumAnyLevel(k), before), "a copy of the unchanged file reads it");
          }).empty(),
          "a copy of the unchanged file is made");
#ifndef _WIN32
    // Another mzML renamed onto the input (Windows refuses the rename while r holds the file).
    copy(fixture("dia_like.mzML"), at("next.mzML"));
    fs::rename(at("next.mzML"), in);
    const std::string e = changed_error([&] { FASTag::IndexedMzMLReader c(r); });
    check(has(e, "Input '" + in + "' changed while FASTag was reading it: another file has taken its name"),
          "mzML: a copy after a rename onto the input: " + (e.empty() ? "no error" : e));
    check(same_peaks(r.getSpectrumAnyLevel(k), before), "mzML: the original still reads its own file");
    copy(fixture("Ecoli_MS2_small.mzML"), in);
    FASTag::IndexedMzMLReader again(in);
    check(again.ok(), "the fixture opens again");
    append(in, "<!-- appended -->\n");
    const std::string g = changed_error([&] { FASTag::IndexedMzMLReader c(again); });
#else
    append(in, "<!-- appended -->\n");
    const std::string g = changed_error([&] { FASTag::IndexedMzMLReader c(r); });
#endif
    check(has(g, "changed while FASTag was reading it: its size changed from"),
          "mzML: a copy after an append: " + (g.empty() ? "no error" : g));
  }

  void mgf()
  {
    const std::string in = at("run.mgf");
    copy(fixture("Ecoli_MS2_small.mgf"), in);
    FASTag::MgfReader r(in);
    const OpenMS::Size k = r.getNrSpectra() / 2;
    const OpenMS::MSSpectrum before = r.getSpectrum(k);
    check(changed_error([&] {
            FASTag::MgfReader c(r);
            check(same_peaks(c.getSpectrum(k), before), "a copy of the unchanged MGF reads it");
          }).empty(),
          "a copy of the unchanged MGF is made");
#ifndef _WIN32
    copy(fixture("chymo_insilico.mgf"), at("next.mgf"));
    fs::rename(at("next.mgf"), in);
    const std::string e = changed_error([&] { FASTag::MgfReader c(r); });
    check(has(e, "changed while FASTag was reading it: another file has taken its name"),
          "MGF: a copy after a rename onto the input: " + (e.empty() ? "no error" : e));
    check(same_peaks(r.getSpectrum(k), before), "MGF: the original still reads its own file");
    copy(fixture("Ecoli_MS2_small.mgf"), in);
    FASTag::MgfReader again(in);
    append(in, "\n");
    const std::string g = changed_error([&] { FASTag::MgfReader c(again); });
#else
    append(in, "\n");
    const std::string g = changed_error([&] { FASTag::MgfReader c(r); });
#endif
    check(has(g, "its size changed from"), "MGF: a copy after an append: " + (g.empty() ? "no error" : g));
  }

  // ---- 3. gzip cursors -----------------------------------------------------------
  void gzip()
  {
    namespace G = FASTag::Gzip;
    const std::string in = at("run.mzML.gz");
    gzip_file(fixture("Ecoli_MS2_small.mzML"), in);
    char b[64];
    {
      const auto ix = G::Index::build(in);
      check(ix->identity().known, "the index keeps the identity of its file");
      G::Cursor c(ix);
      check(c.read(1000, b, sizeof b), "a cursor of the unchanged file reads it: " + c.error());
    }
    {
      // Another file of the same size renamed onto it (a byte-identical copy: the file decides, not its bytes).
      const auto ix = G::Index::build(in);
      copy(in, at("same-size.gz"));
      fs::rename(at("same-size.gz"), in);
      G::Cursor c(ix);
      check(!c.read(1000, b, sizeof b) && has(c.error(), "changed after it was indexed"),
            "a same-size file renamed onto the index's file: " + (c.error().empty() ? "read" : c.error()));
    }
    {
      // Only the modification time changed: written in place.
      const auto ix = G::Index::build(in);
      touch(in, 5);
      G::Cursor c(ix);
      check(!c.read(1000, b, sizeof b) && has(c.error(), "changed after it was indexed"),
            "a new modification time: " + (c.error().empty() ? "read" : c.error()));
    }
  }

  // ---- 4. a rename during the first open --------------------------------------
#ifndef _WIN32
  /// The InputChanged message of @p make, run with the test hook renaming a copy of @p other onto @p in.
  std::string renamed_in_open(const std::string& in, const std::string& other, const std::function<void()>& make)
  {
    copy(other, at("hook-other"));
    ::setenv("FASTAG_TEST_HOOKS", "1", 1);
    ::setenv("FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN", at("hook-other").c_str(), 1);
    const std::string e = changed_error(make);
    ::unsetenv("FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN");
    ::unsetenv("FASTAG_TEST_HOOKS");
    check(!fs::exists(at("hook-other")), "the hook renamed the other file onto " + in);
    return e;
  }

  void renamed_while_opened()
  {
    const std::string mz = at("open.mzML");
    copy(fixture("Ecoli_MS2_small.mzML"), mz);
    const std::string e = renamed_in_open(mz, fixture("dia_like.mzML"), [&] { FASTag::IndexedMzMLReader r(mz); });
    check(has(e, "Input '" + mz + "' changed while FASTag was reading it: another file has taken its name"),
          "mzML: a rename during the first open: " + (e.empty() ? "no error" : e));
    const std::string mg = at("open.mgf");
    copy(fixture("Ecoli_MS2_small.mgf"), mg);
    const std::string g = renamed_in_open(mg, fixture("chymo_insilico.mgf"), [&] { FASTag::MgfReader r(mg); });
    check(has(g, "Input '" + mg + "' changed while FASTag was reading it: another file has taken its name"),
          "MGF: a rename during the first open: " + (g.empty() ? "no error" : g));
    // Without the hook the same opens succeed.
    check(changed_error([&] { FASTag::IndexedMzMLReader r(mz); }).empty() &&
              changed_error([&] { FASTag::MgfReader r(mg); }).empty(),
          "the opens without the hook");
  }
#endif
}

int main()
{
  dir = fs::temp_directory_path() / ("fastag-input-identity-" + std::to_string(std::random_device{}()));
  fs::create_directories(dir);
  try
  {
    identity();
    indexed_mzml();
    mgf();
    gzip();
#ifndef _WIN32
    renamed_while_opened();
#endif
  }
  catch (const std::exception& e)
  {
    check(false, std::string("unexpected exception: ") + e.what());
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (failures == 0) std::cout << "input_identity_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
