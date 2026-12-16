// gzip input (1.24, src/GzipInput.h) without the binary:
//
//  1. names: hasGzSuffix, plainName, isGzip, classify (read, refused, or no verdict);
//  2. readAll on every layout a .gz can have: one member, several (as cat and
//     pigz write them), many small ones ending in an empty one (as bgzip
//     writes them), bytes after the last member (zeros, other bytes), an
//     empty member; the content equals what was compressed, read once (one
//     pass) whenever the content shrank less than 16 times, and twice only
//     when it shrank more and the trailer understates its size;
//  3. a truncated and a damaged file throw, naming the file and the reason;
//  4. readUntil and MemoryStream (seek and read, as a file stream).
//
//   gzip_input_test                    the checks above
//   gzip_input_test --big <dir> <GiB>  by hand only: writes <dir>/big.txt.gz
//                                      of <GiB> GiB of text that shrinks
//                                      about 3 times, reads it with readAll,
//                                      prints its size, the passes and the
//                                      peak memory, and removes the file
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#include "GzipInput.h"
#include "MemoryStream.h"

#include <OpenMS/CONCEPT/Exception.h>

#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace G = FASTag::Gzip;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (ok) return;
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
  bool has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

  std::filesystem::path dir;
  std::string at(const std::string& name) { return (dir / name).string(); }

  /// Text that shrinks about 3 to 4 times under gzip, as mzML does: lines
  /// of a small vocabulary with random numbers.
  std::string text(std::size_t n, unsigned seed)
  {
    std::mt19937 rng(seed);
    static const char* words[] = {"<spectrum index=\"", "<cvParam cvRef=\"MS\" accession=\"MS:1000511\" value=\"",
                                  "<binary>", "</binary>", "<precursor>", "</spectrum>\n"};
    std::string s;
    s.reserve(n + 64);
    while (s.size() < n)
    {
      s += words[rng() % 6];
      for (int i = 0; i < 12; ++i) s += static_cast<char>('A' + rng() % 52 % 26 + (rng() % 2) * 32);
      s += std::to_string(rng() % 100000);
      s += "\">\n";
    }
    s.resize(n);
    return s;
  }

  /// Appends @p s to @p path as one gzip member ("ab": a new member after the others).
  void member(const std::string& path, const std::string& s, const char* mode = "ab")
  {
    gzFile f = gzopen(path.c_str(), mode);
    if (f == nullptr)
    {
      check(false, "gzopen " + path);
      return;
    }
    if (!s.empty()) gzwrite(f, s.data(), static_cast<unsigned>(s.size()));
    gzclose(f);
  }

  void raw_append(const std::string& path, const std::string& bytes)
  {
    std::ofstream f(path, std::ios::binary | std::ios::app);
    f << bytes;
  }

  std::string slurp(const std::string& path)
  {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
  }

  /// readAll(@p path) against @p want, and the passes it took.
  void reads_as(const std::string& label, const std::string& path, const std::string& want, int want_passes)
  {
    try
    {
      int passes = 0;
      const std::shared_ptr<const FASTag::MemoryText> t = G::readAll(path, &passes);
      check(t->size() == want.size(), label + ": size " + std::to_string(t->size()) + ", want " + std::to_string(want.size()));
      check(t->view() == want, label + ": the content that was compressed");
      check(passes == want_passes, label + ": " + std::to_string(passes) + " pass(es), want " + std::to_string(want_passes));
    }
    catch (const std::exception& e)
    {
      check(false, label + ": threw " + e.what());
    }
  }

  std::string read_error(const std::string& path)
  {
    try
    {
      G::readAll(path);
    }
    catch (const OpenMS::Exception::BaseException& e)
    {
      return e.what();
    }
    return {};
  }

  long peak_mib()
  {
#ifndef _WIN32
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
    return static_cast<long>(u.ru_maxrss / (1024 * 1024));
#else
    return static_cast<long>(u.ru_maxrss / 1024);
#endif
#else
    return -1;
#endif
  }

  int big(const std::string& where, double gib)
  {
    const std::string path = (std::filesystem::path(where) / "big.txt.gz").string();
    const auto bytes = static_cast<std::uint64_t>(gib * 1073741824.0);
    {
      gzFile f = gzopen(path.c_str(), "wb1");
      if (f == nullptr) return 2;
      const std::string chunk = text(std::size_t{64} << 20, 7);
      for (std::uint64_t done = 0; done < bytes;)
      {
        const auto n = static_cast<unsigned>(std::min<std::uint64_t>(chunk.size(), bytes - done));
        gzwrite(f, chunk.data(), n);
        done += n;
      }
      gzclose(f);
    }
    std::cout << "written: " << std::filesystem::file_size(path) << " bytes compressed, " << bytes
              << " uncompressed; peak before reading " << peak_mib() << " MiB" << std::endl;
    int passes = 0;
    std::size_t size = 0;
    {
      const auto t = G::readAll(path, &passes);
      size = t->size();
      std::cout << "read: " << size << " bytes, " << passes << " pass(es), peak " << peak_mib() << " MiB" << std::endl;
    }
    std::filesystem::remove(path);
    return size == bytes ? 0 : 1;
  }
}

int main(int argc, char** argv)
{
  if (argc == 4 && std::string(argv[1]) == "--big") return big(argv[2], std::atof(argv[3]));

  dir = std::filesystem::temp_directory_path() / ("fastag_gzip_test_" + std::to_string(std::random_device{}()));
  std::filesystem::create_directories(dir);

  // ---- 1. names
  check(G::hasGzSuffix("a.mzML.gz") && G::hasGzSuffix("A.MGF.GZ") && !G::hasGzSuffix("a.mzML") && !G::hasGzSuffix("gz"),
        "hasGzSuffix");
  check(G::plainName("dir/run.mzML.gz") == "dir/run.mzML" && G::plainName("run.mgf") == "run.mgf"
            && G::plainName("RUN.MGF.GZ") == "RUN.MGF",
        "plainName");
  const std::string small = text(100000, 1);
  member(at("run.mzML.gz"), small, "wb");
  {
    std::ofstream(at("plain.mzML"), std::ios::binary) << small;
    std::ofstream(at("plain.mzML.gz"), std::ios::binary) << small;  // named .gz, not gzip
  }
  std::filesystem::copy_file(at("run.mzML.gz"), at("disguised.mzML"));
  std::filesystem::copy_file(at("run.mzML.gz"), at("run.mzpeak.gz"));
  std::filesystem::copy_file(at("plain.mzML"), at("run.mzML.bz2"));
  std::filesystem::copy_file(at("plain.mzML"), at("run.mgf.zip"));
  check(G::isGzip(at("run.mzML.gz")) && !G::isGzip(at("plain.mzML")) && !G::isGzip(at("missing.gz"))
            && !G::isGzip(dir.string()),
        "isGzip");
  {
    const G::Verdict v = G::classify(at("run.mzML.gz"), false);
    check(v.gzip && v.refusal.empty(), "classify .mzML.gz: read");
  }
  {
    const G::Verdict v = G::classify(at("plain.mzML.gz"), false);
    check(!v.gzip && has(v.refusal, "ends in .gz but is not gzip-compressed"), "classify: a .gz name that is not gzip");
  }
  {
    const G::Verdict v = G::classify(at("disguised.mzML"), false);
    check(v.gzip && v.refusal.empty(), "classify: gzip content under a plain .mzML name is read");
  }
  {
    const G::Verdict v = G::classify(at("missing.mzML.gz"), false);
    check(v.gzip && v.refusal.empty(), "classify: a missing .mzML.gz goes to the reader, which says it cannot be read");
  }
  {
    const G::Verdict v = G::classify(at("plain.mzML"), false);
    check(!v.gzip && v.refusal.empty(), "classify: a plain mzML has no verdict");
  }
  for (const char* name : {"run.mzpeak.gz", "run.mzML.bz2", "run.mgf.zip"})
  {
    const G::Verdict v = G::classify(at(name), false);
    check(!v.gzip && has(v.refusal, "Decompress it first"), std::string("classify ") + name + ": refused");
  }
  {
    const G::Verdict v = G::classify(at("run.mzpeak.zip"), true);
    check(!v.gzip && v.refusal.empty(), "classify: an mzPeak archive (a zip) is no compressed input");
  }

  // ---- 2. readAll, every layout
  const std::string big_text = text(std::size_t{3} << 20, 2);  // shrinks about 3 times
  member(at("one.gz"), big_text, "wb");
  reads_as("one member", at("one.gz"), big_text, 1);
  reads_as("small file", at("run.mzML.gz"), small, 1);
  reads_as("gzip content, plain name", at("disguised.mzML"), small, 1);

  member(at("halves.gz"), big_text.substr(0, big_text.size() / 2), "wb");
  member(at("halves.gz"), big_text.substr(big_text.size() / 2));
  reads_as("two members (cat a.gz b.gz)", at("halves.gz"), big_text, 1);

  member(at("tail.gz"), big_text.substr(0, big_text.size() - 1000), "wb");
  member(at("tail.gz"), big_text.substr(big_text.size() - 1000));
  reads_as("two members, a short last one", at("tail.gz"), big_text, 1);

  {
    // bgzip's layout: members of at most 64 KiB, then an empty one.
    const std::string p = at("bgzf.gz");
    std::filesystem::remove(p);
    for (std::size_t i = 0; i < big_text.size(); i += 65280) member(p, big_text.substr(i, 65280));
    member(p, "");
    reads_as("many members ending in an empty one (bgzip)", p, big_text, 1);
  }

  std::filesystem::copy_file(at("one.gz"), at("zeros.gz"));
  raw_append(at("zeros.gz"), std::string(4096, '\0'));
  reads_as("zero bytes after the last member", at("zeros.gz"), big_text, 1);
  std::filesystem::copy_file(at("one.gz"), at("junk.gz"));
  raw_append(at("junk.gz"), std::string("\x01\x02\x03\x04 not a gzip member \xff\xfe\xfd\xfc", 28));
  reads_as("other bytes after the last member", at("junk.gz"), big_text, 1);

  member(at("empty.gz"), "", "wb");
  reads_as("an empty member", at("empty.gz"), "", 1);

  // Content that shrinks far more than 16 times (zeros, about 1000 times).
  const std::string zeros(std::size_t{8} << 20, '\0');
  member(at("z1.gz"), zeros, "wb");
  reads_as("shrank > 16x, one member (the trailer states the size)", at("z1.gz"), zeros, 1);
  member(at("z2.gz"), zeros.substr(0, zeros.size() / 2), "wb");
  member(at("z2.gz"), zeros.substr(zeros.size() / 2));
  reads_as("shrank > 16x, two members (the trailer understates it): measured, read again", at("z2.gz"), zeros, 2);

  // ---- 3. errors
  {
    const std::string whole = slurp(at("one.gz"));
    std::ofstream(at("cut.gz"), std::ios::binary) << whole.substr(0, whole.size() / 2);
    const std::string e = read_error(at("cut.gz"));
    check(has(e, "cut.gz") && has(e, "the gzip stream ends early: the file is truncated"), "truncated: " + e);
    std::ofstream(at("cut2.gz"), std::ios::binary) << whole.substr(0, whole.size() - 3);  // in the trailer
    check(has(read_error(at("cut2.gz")), "ends early"), "truncated in the trailer");
    std::string bad = whole;
    for (std::size_t i = bad.size() / 2; i < bad.size() / 2 + 64; ++i) bad[i] = static_cast<char>(bad[i] ^ 0x5A);
    std::ofstream(at("bad.gz"), std::ios::binary) << bad;
    const std::string d = read_error(at("bad.gz"));
    check(has(d, "bad.gz") && (has(d, "the gzip data are damaged") || has(d, "ends early")), "damaged: " + d);
    std::string crc = whole;
    crc[crc.size() - 8] = static_cast<char>(crc[crc.size() - 8] ^ 0x01);  // the CRC-32 of the trailer
    std::ofstream(at("crc.gz"), std::ios::binary) << crc;
    check(has(read_error(at("crc.gz")), "the gzip data are damaged"), "a wrong CRC");
  }
  try
  {
    G::readAll(at("missing.gz"));
    check(false, "a missing file throws");
  }
  catch (const OpenMS::Exception::FileNotReadable&)
  {
  }

  // ---- 4. readUntil and MemoryStream
  check(G::readUntil(at("one.gz"), "<binary>", 1u << 20) == big_text.substr(0, big_text.find("<binary>")), "readUntil: up to the text");
  check(G::readUntil(at("one.gz"), "no such text", 5000) == big_text.substr(0, 5000), "readUntil: at most max");
  check(G::readUntil(at("missing.gz"), "x", 100).empty(), "readUntil: an unreadable file gives nothing");
  {
    const auto t = FASTag::MemoryText::of("0123456789");
    FASTag::MemoryStream m(t->data(), t->size());
    char c[4] = {};
    m.seekg(3);
    m.read(c, 3);
    check(m.gcount() == 3 && std::string(c, 3) == "345", "MemoryStream: seek and read");
    m.seekg(-2, std::ios::end);
    m.read(c, 4);
    check(m.gcount() == 2 && std::string(c, 2) == "89", "MemoryStream: a short read at the end");
    m.clear();
    m.seekg(0, std::ios::end);
    check(static_cast<long long>(m.tellg()) == 10, "MemoryStream: the size by seeking to the end");
  }

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  if (failures == 0) std::cout << "PASS" << std::endl;
  return failures == 0 ? 0 : 1;
}
