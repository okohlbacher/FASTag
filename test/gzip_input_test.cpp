// gzip input (1.24, src/GzipInput.h) without the binary:
//
//  1. names: hasGzSuffix, plainName, isGzip, classify (read, refused, or no verdict);
//  2. Index, Cursor and Stream on every layout a .gz can have: one member,
//     several (as cat and pigz write them), many small ones ending in an
//     empty one (as bgzip writes them), bytes after the last member (zeros,
//     other bytes), an empty member, content that shrank 1000 times; the
//     content read front to back and at random offsets (forward, backward,
//     across access points and members) equals what was compressed, through
//     a cursor with a large ring and one with a small ring (once the large
//     rings in use reach HISTORY_BUDGET); bytes just read are read again
//     without a jump; more candidate points than MAX_POINTS thin to at most
//     that many;
//  3. a truncated, a damaged and a wrong-CRC file fail when indexed, naming
//     the file and the reason; a file that changed after indexing fails to read;
//  4. a Consumer ends the pass early; readUntil;
//  5. a live pass (Index::start, 1.24.x): cursors on four threads read while
//     it runs and get the content; the sink sees it in order; finished() runs
//     once the pass ended (wait() may return before it); a Pace holds the
//     pass at its window and lets it go when a counted reader waits; a
//     truncated file fails every read past the damage and wait() with
//     build()'s message; destroying a held pass ends it.
//
//   gzip_input_test                    the checks above
//   gzip_input_test --big <dir> <GiB>  by hand only: writes <dir>/big.txt.gz
//                                      of <GiB> GiB of text that shrinks
//                                      about 3 times, indexes it and reads
//                                      it through a Stream, prints the size,
//                                      the access points and the peak
//                                      memory, and removes the file
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "GzipInput.h"

#include <OpenMS/CONCEPT/Exception.h>

#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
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
  /// The value a live pass's finished() stored in @p f (-1 before it ran): it runs after the end wait() sees
  /// (GzipInput.h), so it is waited for (up to a minute) itself.
  int finished_value(const std::atomic<int>& f)
  {
    for (int k = 0; f.load() == -1 && k < 60000; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return f.load();
  }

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

  /// 300 random reads through @p c against @p want, each followed by a step
  /// back and, when it took at most half the ring, the same bytes again
  /// (served from the ring: no jump).
  void random_reads(const std::string& label, G::Cursor& c, const std::string& want)
  {
    std::mt19937_64 rng(want.size());
    std::string buf;
    for (int i = 0; i < 300 && !want.empty(); ++i)
    {
      const std::uint64_t off = rng() % want.size();
      // Mostly short reads, some long ones (across points and members).
      const std::size_t n = static_cast<std::size_t>(
          std::min<std::uint64_t>(want.size() - off, i % 10 == 0 ? rng() % (std::size_t{3} << 20) : rng() % 70000));
      buf.assign(n, '\0');
      if (!c.read(off, buf.data(), n))
      {
        check(false, label + ": read " + std::to_string(n) + " at " + std::to_string(off) + ": " + c.error());
        return;
      }
      if (buf != want.substr(off, n))
      {
        check(false, label + ": read " + std::to_string(n) + " at " + std::to_string(off) + " differs");
        return;
      }
      if (n > 0 && n <= c.history() / 2)
      {
        const std::uint64_t jumps = c.jumps();
        check(c.read(off, buf.data(), n) && buf == want.substr(off, n) && c.jumps() == jumps,
              label + ": bytes just read, again from the ring");
      }
      // A step back within the cursor's history.
      if (off >= 1000 && n > 0)
      {
        buf.assign(10, '\0');
        check(c.read(off - 1000, buf.data(), 10) && buf == want.substr(off - 1000, 10), label + ": a step back");
      }
    }
    char x = 0;
    check(!c.read(want.size(), &x, 1), label + ": a read past the end fails");
  }

  /// The index of @p path against @p want: its size, its members, the
  /// content through a Stream, and random reads through a Cursor with a
  /// large ring and one with a small ring.
  void reads_as(const std::string& label, const std::string& path, const std::string& want, std::size_t want_members,
                std::uint64_t first_span = G::Index::FIRST_SPAN)
  {
    try
    {
      const auto ix = G::Index::build(path, nullptr, first_span);
      check(ix->whole(), label + ": read to the end");
      check(ix->size() == want.size(), label + ": size " + std::to_string(ix->size()) + ", want " + std::to_string(want.size()));
      check(ix->members() == want_members,
            label + ": " + std::to_string(ix->members()) + " member(s), want " + std::to_string(want_members));
      check(ix->pointCount() <= G::Index::MAX_POINTS, label + ": at most MAX_POINTS access points");
      {
        G::Stream in(ix);
        const std::string got{std::istreambuf_iterator<char>(in), {}};
        check(got == want, label + ": the content that was compressed, front to back");
      }
      {
        G::Cursor c(ix);
        random_reads(label, c, want);
        check(want.empty() || c.history() == G::Cursor::HISTORY, label + ": a large ring while the budget allows");
      }
      if (want.empty()) return;
      // Cursors that hold large rings until the budget is used up; the next gets a small ring.
      std::vector<std::unique_ptr<G::Cursor>> large;
      std::unique_ptr<G::Cursor> small;
      char x = 0;
      while (!small && large.size() <= G::Cursor::HISTORY_BUDGET / G::Cursor::HISTORY)
      {
        auto c = std::make_unique<G::Cursor>(ix);
        check(c->read(0, &x, 1), label + ": a first read");
        if (c->history() == G::Cursor::HISTORY_SMALL) small = std::move(c);
        else large.push_back(std::move(c));
      }
      check(small && large.size() == G::Cursor::HISTORY_BUDGET / G::Cursor::HISTORY,
            label + ": " + std::to_string(large.size()) + " large rings before a small one");
      if (small) random_reads(label + " (small ring)", *small, want);
      large.clear();
      G::Cursor again(ix);
      check(again.read(0, &x, 1) && again.history() == G::Cursor::HISTORY, label + ": the budget is given back");
    }
    catch (const std::exception& e)
    {
      check(false, label + ": threw " + e.what());
    }
  }


  /// A live pass over @p path against @p want: four threads read through cursors while it runs.
  void live_reads(const std::string& label, const std::string& path, const std::string& want, std::size_t want_members,
                  std::uint64_t first_span = G::Index::FIRST_SPAN)
  {
    try
    {
      std::string seen;
      bool in_order = true;
      std::atomic<int> finished{-1};
      const auto ix = G::Index::start(
          path,
          [&](std::string_view piece, std::uint64_t pos) {
            in_order = in_order && pos == seen.size();
            seen.append(piece);
          },
          [&](bool ok) { finished.store(ok ? 1 : 0); }, nullptr, first_span);
      check(ix->live(), label + ": live");
      std::atomic<int> bad{0};
      std::vector<std::thread> readers;
      for (int t = 0; t < 4; ++t)
        readers.emplace_back([&, t] {
          G::Cursor c(ix);
          std::mt19937_64 rng(static_cast<unsigned>(t) + 1);
          std::string buf;
          // Forward in steps (as the tagging loop reads), and now and then back.
          for (std::uint64_t off = 0; off < want.size();)
          {
            const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(want.size() - off, 1 + rng() % 90000));
            const std::uint64_t at = (rng() % 8 == 0 && off > 200000) ? off - rng() % 200000 : off;
            buf.assign(n, '\0');
            if (!c.read(at, buf.data(), n) || buf != want.substr(at, n)) ++bad;
            off += n;
          }
        });
      for (auto& r : readers) r.join();
      check(bad == 0, label + ": reads while the pass runs (" + std::to_string(bad.load()) + " wrong)");
      ix->wait();
      check(finished_value(finished) == 1, label + ": finished(true) once the pass ended");
      check(ix->ended() && !ix->failed() && ix->whole() && ix->size() == want.size() && ix->members() == want_members,
            label + ": size " + std::to_string(ix->size()) + ", members " + std::to_string(ix->members()));
      check(in_order && seen == want, label + ": the sink sees the content in order");
      G::Cursor c(ix);
      random_reads(label + " (after the pass)", c, want);
    }
    catch (const std::exception& e)
    {
      check(false, label + ": threw " + e.what());
    }
  }

  /// A Pace whose low water the test sets.
  struct TestPace : G::Pace
  {
    std::atomic<std::uint64_t> low{0};
    std::uint64_t lowWater() const override { return low.load(); }
  };

  /// Waits up to 10 s until @p ix's available bytes stay put for 200 ms; returns them.
  std::uint64_t settled(const G::Index& ix)
  {
    std::uint64_t last = ix.available();
    for (int i = 0; i < 50; ++i)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      const std::uint64_t now = ix.available();
      if (now == last) return now;
      last = now;
    }
    return last;
  }

  std::string read_error(const std::string& path)
  {
    try
    {
      G::Index::build(path);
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
    std::uint64_t size = 0;
    {
      const auto ix = G::Index::build(path);
      std::cout << "indexed: " << ix->size() << " bytes, " << ix->pointCount() << " access points, span "
                << ix->span() << ", windows " << ix->windowBytes() << " bytes; peak " << peak_mib() << " MiB" << std::endl;
      G::Stream in(ix);
      std::vector<char> chunk(std::size_t{1} << 20);
      while (in.read(chunk.data(), static_cast<std::streamsize>(chunk.size())) || in.gcount() > 0)
        size += static_cast<std::uint64_t>(in.gcount());
      std::cout << "read: " << size << " bytes through a Stream; peak " << peak_mib() << " MiB" << std::endl;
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

  // ---- 2. Index, Cursor, Stream: every layout
  const std::string big_text = text(std::size_t{3} << 20, 2);  // shrinks about 3 times
  member(at("one.gz"), big_text, "wb");
  reads_as("one member", at("one.gz"), big_text, 1);
  reads_as("one member, an access point at every block", at("one.gz"), big_text, 1, 1);
  reads_as("small file", at("run.mzML.gz"), small, 1);
  reads_as("gzip content, plain name", at("disguised.mzML"), small, 1);

  member(at("halves.gz"), big_text.substr(0, big_text.size() / 2), "wb");
  member(at("halves.gz"), big_text.substr(big_text.size() / 2));
  reads_as("two members (cat a.gz b.gz)", at("halves.gz"), big_text, 2);
  reads_as("two members, an access point at every block", at("halves.gz"), big_text, 2, 1);

  member(at("tail.gz"), big_text.substr(0, big_text.size() - 1000), "wb");
  member(at("tail.gz"), big_text.substr(big_text.size() - 1000));
  reads_as("two members, a short last one", at("tail.gz"), big_text, 2);

  {
    // bgzip's layout: members of at most 64 KiB, then an empty one.
    const std::string p = at("bgzf.gz");
    std::filesystem::remove(p);
    std::size_t n = 0;
    for (std::size_t i = 0; i < big_text.size(); i += 65280, ++n) member(p, big_text.substr(i, 65280));
    member(p, "");
    reads_as("many members ending in an empty one (bgzip)", p, big_text, n + 1);
    reads_as("bgzip, an access point at every member", p, big_text, n + 1, 1);
  }
  {
    // More candidate points than MAX_POINTS: the span doubles until they fit.
    const std::string p = at("tiny.gz");
    std::filesystem::remove(p);
    const std::string t = big_text.substr(0, 3000 * 700);
    for (std::size_t i = 0; i < t.size(); i += 700) member(p, t.substr(i, 700));
    reads_as("3000 members, span 1 (thinned to MAX_POINTS)", p, t, 3000, 1);
    const auto ix = G::Index::build(p, nullptr, 1);
    check(ix->span() >= 1024 && ix->pointCount() <= G::Index::MAX_POINTS && ix->pointCount() >= 1000,
          "thinned: span " + std::to_string(ix->span()) + ", " + std::to_string(ix->pointCount()) + " points");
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
  reads_as("shrank 1000x, one member", at("z1.gz"), zeros, 1);
  member(at("z2.gz"), zeros.substr(0, zeros.size() / 2), "wb");
  member(at("z2.gz"), zeros.substr(zeros.size() / 2));
  reads_as("shrank 1000x, two members", at("z2.gz"), zeros, 2);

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
    G::Index::build(at("missing.gz"));
    check(false, "a missing file throws");
  }
  catch (const OpenMS::Exception::FileNotReadable&)
  {
  }
  {
    // The file changes after it was indexed: reads fail, they give no other text.
    std::filesystem::copy_file(at("one.gz"), at("moved.gz"));
    const auto ix = G::Index::build(at("moved.gz"));
    raw_append(at("moved.gz"), std::string(100, '\0'));
    G::Cursor c(ix);
    char b[16];
    check(!c.read(0, b, sizeof b) && has(c.error(), "changed after it was indexed"), "a file changed after indexing: " + c.error());
  }

  // ---- 4. a Consumer ends the pass; readUntil
  {
    std::uint64_t seen = 0;
    const std::uint64_t at_cut = 1234567;
    const auto ix = G::Index::build(at("halves.gz"), [&](std::string_view piece, std::uint64_t pos) {
      check(pos == seen, "Consumer: pieces in order");
      seen = pos + piece.size();
      return seen > at_cut ? at_cut : G::Index::NO_CUT;
    });
    check(!ix->whole() && ix->size() == at_cut, "Consumer: the index ends at the cut");
    check(seen < big_text.size(), "Consumer: the pass stopped");
    G::Stream in(ix);
    const std::string got{std::istreambuf_iterator<char>(in), {}};
    check(got == big_text.substr(0, at_cut), "Consumer: the content up to the cut");
    // A cut file is no error when the cut comes before the damage.
    const std::string whole = slurp(at("one.gz"));
    std::ofstream(at("cut3.gz"), std::ios::binary) << whole.substr(0, whole.size() / 2);
    const auto early = G::Index::build(at("cut3.gz"), [](std::string_view, std::uint64_t pos) { return pos > 1000 ? pos : G::Index::NO_CUT; });
    check(!early->whole() && early->size() > 1000, "Consumer: a truncated file read only at its head");
  }
  check(G::readUntil(at("one.gz"), "<binary>", 1u << 20) == big_text.substr(0, big_text.find("<binary>")), "readUntil: up to the text");
  check(G::readUntil(at("one.gz"), "no such text", 5000) == big_text.substr(0, 5000), "readUntil: at most max");
  check(G::readUntil(at("missing.gz"), "x", 100).empty(), "readUntil: an unreadable file gives nothing");

  // ---- 5. a live pass
  live_reads("live, one member", at("one.gz"), big_text, 1);
  live_reads("live, an access point at every block", at("one.gz"), big_text, 1, 1);
  live_reads("live, two members", at("halves.gz"), big_text, 2);
  live_reads("live, many members ending in an empty one", at("bgzf.gz"),
             big_text, (big_text.size() + 65279) / 65280 + 1);
  live_reads("live, shrank 1000x", at("z2.gz"), zeros, 2);
  live_reads("live, an empty member", at("empty.gz"), "", 1);
  {
    // A Pace: the pass stops at its window while the low water stays at 0 and no reader waits.
    const std::string big_zeros(std::size_t{80} << 20, '\0');
    member(at("z80.gz"), big_zeros, "wb");
    TestPace pace;
    auto ix = G::Index::start(at("z80.gz"), nullptr, nullptr, &pace);
    const std::uint64_t held = settled(*ix);
    check(held == G::Index::LIVE_WINDOW && !ix->ended(), "Pace: held at the window (" + std::to_string(held) + ", " + ix->error() + ")");
    // A counted reader that waits for bytes past the window lets the pass go on.
    G::Cursor c(ix);
    c.setPace(&pace);
    char b[16];
    check(c.read(std::uint64_t{50} << 20, b, sizeof b) && b[0] == 0, "Pace: a counted reader is not held");
    check(settled(*ix) >= (std::uint64_t{50} << 20) + sizeof b, "Pace: the pass went on for it");
    // Bytes the pass just passed come from its window.
    G::Cursor near(ix);
    std::string buf(4096, 'x');
    check(near.read(ix->available() - 8192, buf.data(), buf.size()) && buf == std::string(4096, '\0') && near.windowHits() == 1,
          "Pace: bytes just behind the pass come from its window");
    // The low water moves past: the pass ends.
    pace.low = std::numeric_limits<std::uint64_t>::max();
    pace.poke();
    ix->wait();
    check(ix->whole() && ix->size() == big_zeros.size(), "Pace: the pass ends once it is let go");
    // Destroying a held pass ends it (no hang).
    pace.low = 0;
    ix = G::Index::start(at("z80.gz"), nullptr, nullptr, &pace);
    settled(*ix);
    ix.reset();
    check(true, "Pace: a held pass is destroyed");
  }
  {
    // A truncated file: reads before the damage work, reads after it and wait() fail as build() does.
    std::atomic<int> finished{-1};
    const auto ix = G::Index::start(at("cut.gz"), nullptr, [&](bool ok) { finished.store(ok ? 1 : 0); });
    G::Cursor c(ix);
    char b[16];
    check(c.read(0, b, sizeof b) && std::string(b, sizeof b) == big_text.substr(0, sizeof b), "live, truncated: the head reads");
    check(!c.read(big_text.size() - 16, b, sizeof b) && has(c.error(), "the gzip stream ends early: the file is truncated")
              && has(c.error(), "cut.gz"),
          "live, truncated: a read past the damage fails: " + c.error());
    std::string e;
    try
    {
      ix->wait();
    }
    catch (const OpenMS::Exception::BaseException& x)
    {
      e = x.what();
    }
    check(e == read_error(at("cut.gz")) && ix->failed() && finished_value(finished) == 0,
          "live, truncated: wait() throws as build(): " + e);
  }
  try
  {
    G::Index::start(at("missing.gz"));
    check(false, "live: a missing file throws");
  }
  catch (const OpenMS::Exception::FileNotReadable&)
  {
  }

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  if (failures == 0) std::cout << "PASS" << std::endl;
  return failures == 0 ? 0 : 1;
}
