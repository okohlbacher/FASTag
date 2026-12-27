// The run QC as mzQC (src/MzQC.h, -qc_out <name>.mzQC) on hand-made input
// with a known answer:
//
//   name           .mzQC in any case; nothing else
//   file URI       POSIX and Windows (drive, UNC) paths, percent-encoding
//   input names    base names, made unique by parent folders; the label
//   charges        counts -> fractions of the MS2, the fold of every charge
//                  above CHARGE_TOP into its row, charge 0 apart, median
//                  (odd and even), mean, 3+/2+ ratio, no MS2
//   representation centroid/profile only when every spectrum states it
//   document       required fields (version, creationDate, the PSI-MS CV,
//                  inputFiles, analysisSoftware with version and URI, label,
//                  metrics), JSON escaping of names, paths and values, two
//                  runs of one base name, MGF without metadata, subsampling,
//                  a run without a metric refused; balanced JSON
//   creation date  SOURCE_DATE_EPOCH
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "MzPeakEmbed.h"
#include "MzQC.h"
#include "MzQCRead.h"
#include "Sha512.h"

#include <OpenMS/KERNEL/MSSpectrum.h>
#include <OpenMS/METADATA/Acquisition.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace M = FASTag::MzQC;
using FASTag::Digest::Row;

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL %d: ", __LINE__); \
  std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

namespace
{
  /// Brackets balance outside strings, strings close, escapes are JSON's.
  bool balancedJson(const std::string& s)
  {
    std::vector<char> stack;
    bool in_str = false;
    for (std::size_t i = 0; i < s.size(); ++i)
    {
      const char c = s[i];
      if (in_str)
      {
        if (c == '\\')
        {
          if (i + 1 >= s.size() || std::string("\"\\/bfnrtu").find(s[i + 1]) == std::string::npos) return false;
          ++i;
        }
        else if (c == '"') in_str = false;
        else if (static_cast<unsigned char>(c) < 0x20) return false;
        continue;
      }
      if (c == '"') in_str = true;
      else if (c == '{' || c == '[') stack.push_back(c);
      else if (c == '}' || c == ']')
      {
        if (stack.empty() || stack.back() != (c == '}' ? '{' : '[')) return false;
        stack.pop_back();
      }
    }
    return !in_str && stack.empty();
  }

  bool has(const std::string& doc, const std::string& part) { return doc.find(part) != std::string::npos; }

  /// The file URI of this platform's root, without its last '/': "file://" on POSIX, "file:///C:" (the current
  /// drive) on Windows, where "/data/x" is the path "C:\data\x". Test paths are written POSIX-style.
  std::string rootUri()
  {
    const std::string r = M::fileUriOf("/");
    return r.substr(0, r.size() - 1);
  }

  std::size_t count(const std::string& doc, const std::string& part)
  {
    std::size_t n = 0;
    for (std::size_t p = doc.find(part); p != std::string::npos; p = doc.find(part, p + 1)) ++n;
    return n;
  }

  /// The qc rows of a run with these counts and charges.
  std::vector<Row> qcRows(std::uint64_t ms1, std::uint64_t ms2, const std::map<int, std::uint64_t>& charges,
                          const std::string& model, const std::string& serial, bool subsampled)
  {
    std::vector<Row> r;
    r.push_back({"run", "version", "9.9.9", "-", "-"});
    r.push_back({"qc", "qc_version", "3", "-", "-"});
    r.push_back({"qc", "instrument_model", model, "-", "-"});
    r.push_back({"qc", "instrument_serial_number", serial, "-", "-"});
    r.push_back({"qc", "spectra_input", std::to_string(subsampled ? 2 * (ms1 + ms2) : ms1 + ms2), "-", "-"});
    r.push_back({"qc", "spectra_read", std::to_string(ms1 + ms2), "-", "-"});
    r.push_back({"qc", "subsampled", subsampled ? "1" : "0", "-", "-"});
    r.push_back({"qc", "count_ms1", std::to_string(ms1), "-", "-"});
    r.push_back({"qc", "count_ms2", std::to_string(ms2), "-", "-"});
    for (const auto& [z, n] : charges)
    {
      r.push_back({"qc", "precursor_charge_" + std::to_string(z), std::to_string(n), "-", "-"});
      r.push_back({"qc", "precursor_charge_" + std::to_string(z) + "_share", "0.1234", "-", "-"});
    }
    return r;
  }

  void setEnv(const char* k, const char* v)
  {
#ifdef _WIN32
    _putenv_s(k, v ? v : "");
#else
    if (v) setenv(k, v, 1);
    else unsetenv(k);
#endif
  }

  void testName()
  {
    CHECK(M::isMzQCPath("run.mzQC"), "run.mzQC");
    CHECK(M::isMzQCPath("RUN.MZQC"), "RUN.MZQC");
    CHECK(M::isMzQCPath("/a/b/run.mzqc"), "run.mzqc");
    CHECK(!M::isMzQCPath("run.mzQC.tsv"), "run.mzQC.tsv");
    CHECK(!M::isMzQCPath("run.qc.tsv"), "run.qc.tsv");
    CHECK(!M::isMzQCPath("mzQC"), "mzQC without a dot");
    CHECK(!M::isMzQCPath(""), "empty");
  }

  void testUri()
  {
    CHECK(M::fileUri("/data/run.mzML", false) == "file:///data/run.mzML", "%s", M::fileUri("/data/run.mzML", false).c_str());
    CHECK(M::fileUri("/a b/\xC3\xA9#1?x=%.mzML", false) == "file:///a%20b/%C3%A9%231%3Fx%3D%25.mzML", "%s",
          M::fileUri("/a b/\xC3\xA9#1?x=%.mzML", false).c_str());
    // A backslash is a file name character on POSIX.
    CHECK(M::fileUri("/a\\b.mzML", false) == "file:///a%5Cb.mzML", "%s", M::fileUri("/a\\b.mzML", false).c_str());
    CHECK(M::fileUri("C:\\data\\x y.mzML", true) == "file:///C:/data/x%20y.mzML", "%s",
          M::fileUri("C:\\data\\x y.mzML", true).c_str());
    CHECK(M::fileUri("C:/data/run.raw", true) == "file:///C:/data/run.raw", "%s", M::fileUri("C:/data/run.raw", true).c_str());
    CHECK(M::fileUri("\\\\server\\share\\dir\\run.d", true) == "file://server/share/dir/run.d", "%s",
          M::fileUri("\\\\server\\share\\dir\\run.d", true).c_str());
    CHECK(M::fileUri("//server/share/run.mgf", true) == "file://server/share/run.mgf", "%s",
          M::fileUri("//server/share/run.mgf", true).c_str());
    // The Win32 long-path prefixes name the same file.
    CHECK(M::fileUri("\\\\?\\C:\\long\\run.mzML", true) == "file:///C:/long/run.mzML", "%s",
          M::fileUri("\\\\?\\C:\\long\\run.mzML", true).c_str());
    CHECK(M::fileUri("\\\\?\\UNC\\server\\share\\run.raw", true) == "file://server/share/run.raw", "%s",
          M::fileUri("\\\\?\\UNC\\server\\share\\run.raw", true).c_str());
    const std::string rel = M::fileUriOf("relative.mzML");
    CHECK(rel.rfind("file:///", 0) == 0 && rel.size() > 20 && rel.substr(rel.size() - 14) == "/relative.mzML",
          "fileUriOf(relative) %s", rel.c_str());
  }

  void testNames()
  {
    auto n = M::inputNames({"/a/x.mzML", "/b/x.mzML", "/c/y.mzML"});
    CHECK(n == (std::vector<std::string>{"a/x.mzML", "b/x.mzML", "y.mzML"}), "%s %s %s", n[0].c_str(), n[1].c_str(), n[2].c_str());
    n = M::inputNames({"/p/a/x.mzML", "/q/a/x.mzML"});
    CHECK(n == (std::vector<std::string>{"p/a/x.mzML", "q/a/x.mzML"}), "%s %s", n[0].c_str(), n[1].c_str());
    n = M::inputNames({"/a/x.mzML", "/a/x.mzML"});
    CHECK(n == (std::vector<std::string>{"x.mzML", "x.mzML"}), "same path twice: %s %s", n[0].c_str(), n[1].c_str());
    n = M::inputNames({"/data/run.d/"});
    CHECK(n == (std::vector<std::string>{"run.d"}), "trailing slash: %s", n[0].c_str());
    n = M::inputNames({"C:/d1/run.raw", "C:/d2/run.raw"});
    CHECK(n == (std::vector<std::string>{"d1/run.raw", "d2/run.raw"}), "drive: %s %s", n[0].c_str(), n[1].c_str());
    CHECK(M::labelOf("run.mzML") == "run", "label mzML");
    CHECK(M::labelOf("run.d.zip") == "run", "label d.zip");
    CHECK(M::labelOf("RUN.MGF") == "RUN", "label MGF");
    CHECK(M::labelOf("a/x.raw") == "a/x", "label raw");
    CHECK(M::labelOf("x.mzpeak") == "x", "label mzpeak");
    CHECK(M::labelOf("x.d") == "x", "label d");
    CHECK(M::labelOf("a.b") == "a.b", "label other");
    CHECK(M::labelOf(".mzML") == ".mzML", "label of the extension alone");
  }

  void testAbsolutePath()
  {
#ifndef _WIN32
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::temp_directory_path()) / ("fastag-mzqc-test-" + std::to_string(::getpid()));
    fs::create_directories(root / "a" / "sub", ec);
    fs::create_directory_symlink(root / "a" / "sub", root / "link", ec);
    if (ec)
    {
      std::printf("note: no symlink test (%s)\n", ec.message().c_str());
      return;
    }
    // link/.. is a/, not root/: the folder is resolved, not collapsed lexically.
    const std::string p = M::absolutePath((root / "link" / ".." / "run.mzML").string());
    CHECK(p == (root / "a" / "run.mzML").generic_string(), "symlink/..: %s", p.c_str());
    // A trailing separator (a .d folder) is dropped; the name is kept.
    const std::string d = M::absolutePath((root / "a" / "run.d").string() + "/");
    CHECK(d == (root / "a" / "run.d").generic_string(), ".d/: %s", d.c_str());
    fs::remove_all(root, ec);
#endif
  }

  void testCharges()
  {
    // 100 MS2: 5 without a charge, 2+ 50, 3+ 30, 4+ 10, 6+ 3, 7+ 2.
    M::Charges c = M::chargesOf({{0, 5}, {2, 50}, {3, 30}, {4, 10}, {6, 3}, {7, 2}}, 100);
    CHECK(c.known_charge == (std::vector<int>{1, 2, 3, 4, 5, 6}), "rows 1..6 (%zu)", c.known_charge.size());
    const std::vector<double> want = {0.0, 0.5, 0.3, 0.1, 0.0, 0.05};
    CHECK(c.known_fraction == want, "fractions, 7+ folded into 6 (6: %g)", c.known_fraction.empty() ? -1 : c.known_fraction.back());
    CHECK(c.unknown_fraction == 0.05, "unknown %g", c.unknown_fraction);
    CHECK(c.known == 95, "known %llu", static_cast<unsigned long long>(c.known));
    CHECK(c.median == 2, "median %g", c.median);
    CHECK(c.mean == (2.0 * 50 + 3.0 * 30 + 4.0 * 10 + 6.0 * 3 + 7.0 * 2) / 95.0, "mean %g", c.mean);
    CHECK(c.has_ratio && c.ratio_3_2 == 0.6, "ratio %g", c.ratio_3_2);
    double sum = c.unknown_fraction;
    for (double f : c.known_fraction) sum += f;
    CHECK(std::abs(sum - 1.0) < 1e-12, "fractions sum to %g", sum);

    c = M::chargesOf({{2, 1}, {3, 1}}, 2);
    CHECK(c.median == 2.5, "even median %g", c.median);
    CHECK(c.known_charge == (std::vector<int>{1, 2, 3}), "rows 1..3");
    c = M::chargesOf({{8, 4}}, 4);
    CHECK(c.known_charge.size() == 6 && c.known_fraction.back() == 1.0, "8+ only: row 6 holds it");
    CHECK(c.median == 8 && c.mean == 8, "8+ only: median/mean are the charges, not the row");
    CHECK(!c.has_ratio, "no 2+: no ratio");
    c = M::chargesOf({{0, 10}}, 10);
    CHECK(c.known_charge.empty() && c.unknown_fraction == 1.0 && c.known == 0, "unknown charges only");
    c = M::chargesOf({{2, 4}}, 4);
    CHECK(c.has_ratio && c.ratio_3_2 == 0, "2+ without 3+: ratio 0");
    c = M::chargesOf({}, 0);
    CHECK(c.known_charge.empty() && c.known == 0 && !c.has_ratio, "no MS2");
  }

  void testRepresentation()
  {
    namespace Q = FASTag::RunQC;
    std::vector<Q::ScanFacts> f(3);
    for (auto& x : f)
    {
      x.valid = true;
      x.type = 1;
    }
    CHECK(M::representationOf(f) == M::Representation::CENTROID, "all centroid");
    f[1].type = 2;
    CHECK(M::representationOf(f) == M::Representation::UNKNOWN, "mixed");
    f[1].valid = false;  // not read
    CHECK(M::representationOf(f) == M::Representation::CENTROID, "a spectrum not read does not count");
    f[2].type = 0;
    CHECK(M::representationOf(f) == M::Representation::UNKNOWN, "one unstated");
    for (auto& x : f) x.type = 2;
    CHECK(M::representationOf(f) == M::Representation::PROFILE, "all profile");
    CHECK(M::representationOf({}) == M::Representation::UNKNOWN, "none read");
  }

  void testDocument()
  {
    M::Run a;
    a.path = "/data/one/run.mzML";
    a.format = M::Format::MZML;
    a.representation = M::Representation::PROFILE;
    a.rows = qcRows(10, 100, {{0, 5}, {2, 50}, {3, 30}, {4, 15}}, "Q \"Exactive\" \\ HF\t", "SN\x01", false);
    M::Run b = a;
    b.path = "/data/two/run.mzML";  // the same base name
    b.location = "file:///data/two/run.mzML";
    std::string err;
    const std::string doc = M::document({a, b}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && !doc.empty(), "document: %s", err.c_str());
    CHECK(balancedJson(doc), "balanced JSON");
    CHECK(doc.rfind("{\n  \"mzQC\": {", 0) == 0, "root mzQC");
    CHECK(has(doc, "\"version\": \"1.0.0\""), "version");
    CHECK(has(doc, "\"creationDate\": \"2026-12-01T00:00:00Z\""), "creationDate");
    CHECK(has(doc, "\"uri\": \"https://github.com/HUPO-PSI/psi-ms-CV/releases/download/v4.2.18/psi-ms.obo\"") &&
              has(doc, "\"version\": \"4.2.18\"") && has(doc, "Proteomics Standards Initiative Mass Spectrometry Ontology"),
          "PSI-MS CV");
    CHECK(!has(doc, "Unit Ontology"), "UO is not listed (its units are in the PSI-MS release)");
    CHECK(count(doc, "\"runQualities\"") == 1 && count(doc, "\"metadata\"") == 2, "two runQualities");
    CHECK(!has(doc, "\"setQualities\""), "no setQualities");
    CHECK(has(doc, "\"name\": \"one/run.mzML\"") && has(doc, "\"name\": \"two/run.mzML\""), "unique names");
    CHECK(has(doc, "\"label\": \"one/run\"") && has(doc, "\"label\": \"two/run\""), "unique labels");
    CHECK(has(doc, "\"location\": \"" + rootUri() + "/data/one/run.mzML\"") &&
              has(doc, "\"location\": \"file:///data/two/run.mzML\""),
          "locations: %s", doc.substr(doc.find("\"location\""), 60).c_str());
    CHECK(count(doc, "\"accession\": \"MS:1000584\"") == 2, "mzML format");
    CHECK(has(doc, "\"value\": \"Q \\\"Exactive\\\" \\\\ HF\\t\""), "model escaped");
    CHECK(has(doc, "\"value\": \"SN\\u0001\""), "serial escaped");
    CHECK(count(doc, "\"accession\": \"MS:1000128\"") == 2 && !has(doc, "MS:1000127"), "profile stated");
    CHECK(count(doc, "\"accession\": \"MS:1003399\"") == 2 && has(doc, "\"value\": \"FASTag\"") &&
              has(doc, "\"version\": \"1.2.3\"") && has(doc, "\"uri\": \"https://github.com/okohlbacher/FASTag\""),
          "analysisSoftware with version and URI");
    CHECK(has(doc, "\"accession\": \"MS:4000059\"") && has(doc, "\"value\": 10,") &&
              has(doc, "\"accession\": \"MS:4000060\"") && has(doc, "\"value\": 100,") && count(doc, "UO:0000189") == 4,
          "counts with the count unit");
    CHECK(has(doc, "\"MS:1000041\": [1, 2, 3, 4]") && has(doc, "\"UO:0000191\": [0, 0.5, 0.3, 0.15]"), "known charges");
    CHECK(has(doc, "\"MS:1000041\": [0]") && has(doc, "\"UO:0000191\": [0.05]"), "unknown charges");
    CHECK(count(doc, "\"accession\": \"MS:4000175\"") == 2 && count(doc, "\"accession\": \"MS:4000173\"") == 2 &&
              count(doc, "\"accession\": \"MS:4000169\"") == 2,
          "charge scalars");
    CHECK(!has(doc, "\"QC:") && !has(doc, "FASTAG:"), "MS: accessions only");
    CHECK(!has(doc, "tag yield") || has(doc, "TSV report"), "tag yield only named as being in the TSV");

    // MGF: no metadata, no representation even when one is passed; a path to escape.
    M::Run m;
#ifdef _WIN32
    m.path = "/data/a \"q\" b.mgf";  // a backslash separates on Windows
#else
    m.path = "/data/a \"q\"\\b.mgf";
#endif
    m.format = M::Format::MGF;
    m.representation = M::Representation::CENTROID;
    m.rows = qcRows(0, 4, {{0, 4}}, "n/a", "n/a", false);
    const std::string mdoc = M::document({m}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && balancedJson(mdoc), "MGF document: %s", err.c_str());
    CHECK(has(mdoc, "\"accession\": \"MS:1001062\""), "MGF format");
    CHECK(!has(mdoc, "fileProperties"), "MGF: no fileProperties");
#ifdef _WIN32
    CHECK(has(mdoc, "\"name\": \"a \\\"q\\\" b.mgf\""), "name escaped: %s", mdoc.substr(mdoc.find("\"name\""), 40).c_str());
    CHECK(has(mdoc, "\"location\": \"" + rootUri() + "/data/a%20%22q%22%20b.mgf\""), "location encoded: %s",
          mdoc.substr(mdoc.find("\"location\""), 60).c_str());
#else
    CHECK(has(mdoc, "\"name\": \"a \\\"q\\\"\\\\b.mgf\""), "name escaped: %s", mdoc.substr(mdoc.find("\"name\""), 40).c_str());
    CHECK(has(mdoc, "\"location\": \"" + rootUri() + "/data/a%20%22q%22%5Cb.mgf\""), "location encoded");
#endif
    CHECK(!has(mdoc, "MS:4000063") && has(mdoc, "MS:4000064") && !has(mdoc, "MS:4000175") && !has(mdoc, "MS:4000169"),
          "unknown charges only: MS:4000064 alone");

    // Subsampled: no counts; the description says why.
    M::Run s = a;
    s.rows = qcRows(10, 100, {{2, 100}}, "n/a", "n/a", true);
    const std::string sdoc = M::document({s}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && !has(sdoc, "MS:4000059") && !has(sdoc, "MS:4000060") && has(sdoc, "MS:4000063"),
          "subsampled: charge metrics without counts");
    CHECK(has(sdoc, "run was subsampled (110 of 220 spectra read)"),
          "subsampled description");

    // Subsampled without MS2: no metric at all, refused.
    s.rows = qcRows(10, 0, {}, "n/a", "n/a", true);
    const std::string edoc = M::document({s}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(edoc.empty() && !err.empty(), "a run without a metric is refused");

    // Not subsampled, no MS2: counts only.
    s.rows = qcRows(10, 0, {}, "n/a", "n/a", false);
    const std::string zdoc = M::document({s}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && has(zdoc, "MS:4000059") && !has(zdoc, "MS:4000064"), "no MS2: counts, no charge metric");

    // Formats.
    for (const auto& [f, acc] : std::vector<std::pair<M::Format, std::string>>{
             {M::Format::THERMO_RAW, "MS:1000563"}, {M::Format::BRUKER_TDF, "MS:1002817"}, {M::Format::MZPEAK, "MS:1003610"}})
    {
      M::Run v = a;
      v.format = f;
      const std::string vdoc = M::document({v}, "1.2.3", "2026-12-01T00:00:00Z", err);
      CHECK(has(vdoc, "\"accession\": \"" + acc + "\"") && !has(vdoc, "MS:1000128"), "format %s, no representation",
            acc.c_str());
    }
  }

  void testEdges()
  {
    std::string err;
    CHECK(M::document({}, "1.2.3", "2026-12-01T00:00:00Z", err).empty() && !err.empty(), "no run is refused");
    // x.mzML and x.mgf: distinct names, so distinct labels; the same path twice: labels made unique.
    M::Run a;
    a.path = "/d/x.mzML";
    a.rows = qcRows(1, 2, {{2, 2}}, "n/a", "n/a", false);
    M::Run b = a;
    b.path = "/d/x.mgf";
    b.format = M::Format::MGF;
    std::string doc = M::document({a, b}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "\"label\": \"x.mzML\"") && has(doc, "\"label\": \"x.mgf\""), "labels by name when the stems clash");
    doc = M::document({a, a}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "\"label\": \"x.mzML\"") && has(doc, "\"label\": \"x.mzML (2)\""), "the same input twice: unique labels");
    // A made label must not take a given one: x.mzML twice and "x.mzML (2).raw".
    M::Run c = a;
    c.path = "/d/x.mzML (2).raw";
    c.format = M::Format::THERMO_RAW;
    doc = M::document({a, a, c}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(count(doc, "\"label\": \"x.mzML (2)\"") == 1 && has(doc, "\"label\": \"x.mzML (3)\""),
          "a made label skips a given one");
    // Two names that differ only in bytes that are not UTF-8 stay two names and two labels.
    M::Run f1 = a, f2 = a;
    f1.path = "/d/a\xFF.mzML";
    f2.path = "/d/a\xFE.mzML";
    doc = M::document({f1, f2}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "\"name\": \"a\xEF\xBF\xBD.mzML\"") && has(doc, "\"name\": \"a\xEF\xBF\xBD.mzML (2)\"") &&
              count(doc, "\"label\": \"a\xEF\xBF\xBD\"") == 1,
          "sanitized names stay unique");
#ifndef _WIN32
    // A POSIX file name that is not UTF-8: replaced, the URI keeps the bytes. (Windows file names are UTF-16,
    // and FASTag's UTF-8 code page turns them into valid UTF-8: no such name reaches the writer there.)
    a.path = "/d/r\xFFun\xC3.mzML";
    doc = M::document({a}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "\"name\": \"r\xEF\xBF\xBDun\xEF\xBF\xBD.mzML\"") && has(doc, "file:///d/r%FFun%C3.mzML"),
          "invalid UTF-8 replaced in names, kept in the URI");
#endif
    a.rows = qcRows(1, 2, {{2, 2}}, "Q\xC3\xA9xactive \xF0\x9F\x94\xAC", "n/a", false);  // valid UTF-8 stays
    doc = M::document({a}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "Q\xC3\xA9xactive \xF0\x9F\x94\xAC"), "valid UTF-8 kept");
  }

  void testStats()
  {
    namespace S = M::Stats;
    // Nearest rank: ceil(k n / 4) of 1..8 -> ranks 2, 4, 6.
    CHECK(S::quartiles({8, 1, 7, 2, 6, 3, 5, 4}) == (std::vector<double>{2, 4, 6}), "quartiles of 1..8");
    CHECK(S::quartiles({5}) == (std::vector<double>{5, 5, 5}), "quartiles of one value");
    CHECK(S::quartiles({1, 2, 3}) == (std::vector<double>{1, 2, 3}), "quartiles of 1..3");
    CHECK(S::quartiles({}).empty(), "quartiles of none");
    CHECK(S::median({3, 1, 2}) == 2 && S::median({4, 1, 3, 2}) == 2.5 && std::isnan(S::median({})), "median");
    CHECK(S::mean({1, 2, 3, 4}) == 2.5 && std::isnan(S::mean({})), "mean");
    CHECK(std::abs(S::sigma({2, 4, 4, 4, 5, 5, 7, 9}) - std::sqrt(32.0 / 7)) < 1e-12, "sample sigma");
    CHECK(std::isnan(S::sigma({1})), "sigma of one value");
    // 1..8 plus 100 and -50: Q1 2? n = 10 -> ranks 3, 5, 8 of sorted {-50,1..8,100}: 2, 4, 7; IQR 5; fences -5.5, 14.5.
    const auto [lo, hi] = S::outliers({1, 2, 3, 4, 5, 6, 7, 8, 100, -50, 100});
    CHECK(lo == (std::vector<double>{-50}) && hi == (std::vector<double>{100, 100}), "Tukey outliers, ties kept (%zu, %zu)",
          lo.size(), hi.size());
  }

  void testPhase2()
  {
    namespace Q = FASTag::RunQC;
    // MS1 at 0, 10, 20 s (injection 50, 60, 70 ms); MS2 at 2..8 and 12..18 s.
    std::vector<Q::ScanFacts> facts;
    std::vector<Q::Collector::Ms2Extra> extra;
    std::vector<std::string> ids;
    for (int c = 0; c < 3; ++c)
    {
      Q::ScanFacts f;
      f.valid = true;
      f.ms_level = 1;
      f.rt = 10.0 * c;
      f.injection_time = 50.0f + 10.0f * c;
      facts.push_back(f);
      extra.push_back({});
      ids.push_back("scan=" + std::to_string(facts.size()));
      if (c == 2) break;
      for (int k = 1; k <= 4; ++k)
      {
        Q::ScanFacts g;
        g.valid = true;
        g.ms_level = 2;
        g.rt = 10.0 * c + 2 * k;
        g.precursor_mz = 400.004 + (k == 2 ? 0.0 : k);  // 401.004, 400.004, 403.004, 404.004: 4 distinct in both cycles
        g.precursor_intensity = 1000.0f * k;
        g.isolation_width = k == 4 ? 4.0f : 2.0f;
        g.injection_time = 20.0f;
        facts.push_back(g);
        Q::Collector::Ms2Extra e;
        e.read = true;
        e.n_peaks = c == 0 && k == 1 ? 0 : 10u * k;
        e.tic = e.n_peaks == 0 ? 0.0 : 100.0 * k;
        e.empty = e.n_peaks == 0;
        e.sn = e.n_peaks == 0 ? std::numeric_limits<double>::quiet_NaN() : 2.0 * k;
        extra.push_back(e);
        ids.push_back("scan=" + std::to_string(facts.size()));
      }
    }
    M::Run r;
    r.path = "/d/run.mzML";
    r.rows = qcRows(3, 8, {{2, 8}}, "n/a", "n/a", false);
    r.facts = &facts;
    r.ms2 = &extra;
    r.native_ids = &ids;
    const std::vector<long long> keys = {40000, 40100, 40300, 40400};  // as Collector::selectedIonKeys() gives them
    r.selected_ion_keys = &keys;
    std::string err;
    const std::string doc = M::document({r}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && balancedJson(doc), "phase-2 document: %s", err.c_str());
    const auto metric = [&](const std::string& acc) {
      const std::size_t p = doc.find("\"accession\": \"" + acc + "\"");
      if (p == std::string::npos) return std::string();
      const std::size_t v = doc.find("\"value\": ", p);
      return doc.substr(v + 9, doc.find('\n', v) - v - 9);
    };
    CHECK(metric("MS:4000100") == "1,", "empty MS2: %s", metric("MS:4000100").c_str());
    CHECK(metric("MS:4000067") == "20,", "run duration: %s", metric("MS:4000067").c_str());
    CHECK(metric("MS:4000225") == "4,", "distinct precursor m/z: %s", metric("MS:4000225").c_str());
    CHECK(metric("MS:4000224") == "2,", "median isolation width: %s", metric("MS:4000224").c_str());
    CHECK(metric("MS:4000062") == "[10, 20, 30],", "density quartiles: %s", metric("MS:4000062").c_str());
    CHECK(metric("MS:4000116") == "[1000, 2000, 3000],", "precursor intensity quartiles: %s", metric("MS:4000116").c_str());
    CHECK(metric("MS:4000160") == "[1000, 4000]", "precursor intensity range: %s", metric("MS:4000160").c_str());
    // 20 s in quarters of 5 s, two MS2 each: 0.4 Hz.
    CHECK(metric("MS:4000107") == "[0.4, 0.4, 0.4, 0.4],", "MS2 frequency: %s", metric("MS:4000107").c_str());
    // First MS2 at 2 s; the MS2 at ranks 2, 4, 6, 8 of 8 (4, 8, 14, 18 s); each step over 20 s.
    CHECK(metric("MS:4000185") == "[0.1, 0.2, 0.3, 0.2],", "MS2 quantile RT fraction: %s", metric("MS:4000185").c_str());
    CHECK(metric("MS:4000192") == "10,", "MS1 cycle time: %s", metric("MS:4000192").c_str());
    CHECK(metric("MS:4000131") == "[50, 60, 70],", "MS1 injection quartiles: %s", metric("MS:4000131").c_str());
    CHECK(metric("MS:4000136") == "[20, 20, 20],", "MS2 injection quartiles: %s", metric("MS:4000136").c_str());
    CHECK(has(doc, "\"MS:1000767\": [\"scan=1\"") && has(doc, "\"MS:1000511\": [1, 2, 2, 2, 2, 1"), "injection table");
    CHECK(has(doc, "\"MS:1000285\": [0, 200, 300, 400, 100, 200, 300, 400]"), "MS2 TIC table");
    CHECK(!has(doc, "\"accession\": \"MS:4000030\""), "the MS2 TIC area comes from Run::ion (testIonCurrent)");
    CHECK(has(doc, "Tukey") && has(doc, "nearest rank"), "the description defines the statistics");
    // Units as the CV states them.
    const auto unit = [&](const std::string& acc) {
      const std::size_t p = doc.find("\"accession\": \"" + acc + "\"");
      const std::size_t e = doc.find("\n          }", p);
      const std::size_t u = doc.find("\"unit\"", p);
      return u < e ? doc.substr(doc.find("\"accession\"", u) + 14, 10) : std::string("none");
    };
    CHECK(unit("MS:4000062") == "UO:0000189" && unit("MS:4000112") == "none" && unit("MS:4000116") == "MS:1000043" &&
              unit("MS:4000160") == "none" && unit("MS:4000107") == "UO:0000106" && unit("MS:4000224") == "MS:1000040" &&
              unit("MS:4000136") == "UO:0000028",
          "units: %s %s %s %s %s %s %s", unit("MS:4000062").c_str(), unit("MS:4000112").c_str(), unit("MS:4000116").c_str(),
          unit("MS:4000160").c_str(), unit("MS:4000107").c_str(), unit("MS:4000224").c_str(), unit("MS:4000136").c_str());
    // Subsampled: distributions kept, run-wide metrics left out.
    r.rows = qcRows(3, 8, {{2, 8}}, "n/a", "n/a", true);
    const std::string sdoc = M::document({r}, "1.2.3", "2026-12-01T00:00:00Z", err);
    for (const char* acc : {"MS:4000100", "MS:4000067", "MS:4000225", "MS:4000107", "MS:4000185", "MS:4000212",
                            "MS:4000030", "MS:4000105", "MS:4000192"})
      CHECK(!has(sdoc, std::string("\"") + acc + "\""), "subsampled: %s left out", acc);
    CHECK(has(sdoc, "\"MS:4000062\"") && has(sdoc, "\"MS:4000131\"") && has(sdoc, "per-scan tables are left out"),
          "subsampled: distributions kept");
    // Subsampled with no MS2 read: the MS1 injection times are still a metric, so the file is written.
    std::vector<Q::ScanFacts> ms1_only(facts.begin(), facts.begin() + 1);
    r.facts = &ms1_only;
    r.rows = qcRows(1, 0, {}, "n/a", "n/a", true);
    const std::string odoc = M::document({r}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && has(odoc, "\"MS:4000131\""), "subsampled, MS1 only: written (%s)", err.c_str());
  }

  void testCollectorExtras()
  {
    using namespace OpenMS;
    namespace Q = FASTag::RunQC;
    Q::Collector c(4, Q::InstrumentMap{}, 2, 0.02, false);
    c.setExtras(true);
    const auto ms2 = [](double rt, std::vector<double> mzs, std::vector<float> intensities, bool absent_first) {
      MSSpectrum s;
      s.setMSLevel(2);
      s.setRT(rt);
      for (std::size_t k = 0; k < mzs.size(); ++k)
      {
        Precursor p;
        p.setMZ(mzs[k]);
        if (k == 0 && absent_first) p.setMetaValue(FASTag::SELECTED_ION_ABSENT, 1);
        s.getPrecursors().push_back(p);
      }
      for (std::size_t k = 0; k < intensities.size(); ++k) s.push_back(Peak1D(100.0 + k, intensities[k]));
      return s;
    };
    // Two selected ions (500.004, 600.0), one target standing in (700), one m/z 0; intensities 0 / NaN / normal.
    const MSSpectrum a = ms2(1, {500.004, 600.0}, {0, 0}, false);
    const MSSpectrum b = ms2(2, {700.0}, {0, std::numeric_limits<float>::quiet_NaN()}, true);
    const MSSpectrum d = ms2(3, {0.0, 500.0049}, {1, 3, 2}, false);
    MSSpectrum m1;
    m1.setMSLevel(1);
    m1.setRT(0.5);
    Acquisition acq;
    acq.setMetaValue("ion injection time", 12.5);
    m1.getAcquisitionInfo().push_back(acq);
    m1.setNativeID("scan=0");
    c.scan(0, 0, m1);
    c.scan(1, 1, a);
    c.ms2(1, 1, a, 1.0, "");
    c.scan(0, 2, b);
    c.ms2(0, 2, b, 1.0, "");
    c.scan(1, 3, d);
    c.ms2(1, 3, d, 1.0, "");
    c.finish();
    CHECK(c.selectedIonKeys() == (std::vector<long long>{50000, 60000}), "selected ion keys: %zu", c.selectedIonKeys().size());
    const auto& e = c.ms2Extras();
    CHECK(e[1].read && e[1].empty && e[1].tic == 0 && std::isnan(e[1].sn), "all-zero MS2 is empty");
    CHECK(e[2].read && !e[2].empty && e[2].tic == 0 && e[2].n_peaks == 2, "a NaN intensity: not empty, not summed");
    CHECK(!e[3].empty && e[3].tic == 6 && e[3].sn == 1.5 && e[3].n_peaks == 3, "S/N 3 / median 2");
    CHECK(c.facts()[0].injection_time == 12.5f && c.nativeIds()[0] == "scan=0", "Thermo-style injection time and native id");
  }

  /// The TSV-only extras (setExtras(true, false), a -qc_out .tsv run): every report row equals the full
  /// collection's, full read and subsampled; only the mzQC-only fields stay empty. #210 review follow-up.
  void testCollectorTsvMode()
  {
    using namespace OpenMS;
    namespace Q = FASTag::RunQC;
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const auto spectrum = [](int level, double rt, std::vector<float> in, double it) {
      MSSpectrum s;
      s.setMSLevel(level);
      s.setRT(rt);
      s.setNativeID("scan=" + std::to_string(static_cast<int>(rt)));
      if (level == 2)
      {
        Precursor p;
        p.setMZ(500.0 + rt);
        s.getPrecursors().push_back(p);
      }
      if (it >= 0)
      {
        Acquisition acq;
        acq.setMetaValue("ion injection time", it);
        s.getAcquisitionInfo().push_back(acq);
      }
      for (std::size_t k = 0; k < in.size(); ++k) s.push_back(Peak1D(100.0 + k, in[k]));
      return s;
    };
    // MS1 at 0, 10, 20 s; MS2: all zero, zero + NaN, a negative one, an infinite one, no peaks, normal, and one
    // MS2 that is scanned but never read (index 8).
    const std::vector<MSSpectrum> run = {
        spectrum(1, 0, {100, 50}, 20),     spectrum(2, 1, {0, 0}, 30),   spectrum(2, 2, {0, nan}, 35),
        spectrum(2, 3, {-1}, 40),          spectrum(2, 4, {inf, 2}, 45), spectrum(1, 10, {300}, 22),
        spectrum(2, 11, {}, 50),           spectrum(2, 12, {1, 3, 2}, -1), spectrum(2, 13, {5, 6}, 55),
        spectrum(1, 20, {100}, 24)};
    Q::Collector full(run.size(), Q::InstrumentMap{}, 2, 0.02, false), tsv(run.size(), Q::InstrumentMap{}, 2, 0.02, false);
    full.setExtras(true);
    tsv.setExtras(true, false);
    for (Q::Collector* c : {&full, &tsv})
    {
      for (std::size_t i = 0; i < run.size(); ++i)
      {
        c->scan(i % 2, i, run[i]);
        if (run[i].getMSLevel() == 1) c->peaks(i, run[i]);
        else if (i != 8) c->ms2(i % 2, i, run[i], i == 7 ? 1e-5 : 1.0, i == 7 ? "PEP" : "");
      }
      c->finish();
    }
    const auto text = [](const std::vector<Row>& rs) {
      std::string t;
      for (const Row& r : rs) t += r.section + '\t' + r.key + '\t' + r.value + '\t' + r.n + '\t' + r.description + '\n';
      return t;
    };
    CHECK(text(full.rows(false)) == text(tsv.rows(false)), "TSV mode: the full read's rows are the full collection's");
    CHECK(text(full.rows(true)) == text(tsv.rows(true)), "TSV mode: the subsampled rows are the full collection's");
    const auto& ef = full.ms2Extras();
    const auto& et = tsv.ms2Extras();
    bool same = ef.size() == et.size();
    for (std::size_t i = 0; same && i < ef.size(); ++i)
      same = ef[i].read == et[i].read && ef[i].empty == et[i].empty && ef[i].n_peaks == et[i].n_peaks;
    CHECK(same, "TSV mode: read, empty and n_peaks as in the full collection");
    CHECK(et[1].empty && !et[2].empty && !et[3].empty && !et[4].empty && et[6].read && et[6].empty &&
              et[6].n_peaks == 0 && !et[8].read,
          "TSV mode: zero/NaN/negative/infinite/no-peak/unread MS2");
    CHECK(tsv.nativeIds().empty() && tsv.selectedIonKeys().empty() && et[7].tic == 0 && std::isnan(et[7].sn),
          "TSV mode: no native ids, selected ions, TIC or S/N");
    // Selected ions: every MS2 scanned (the unread one too), 501-504 and 511-513.
    CHECK(full.nativeIds().size() == run.size() && full.selectedIonKeys().size() == 7 && ef[7].tic == 6,
          "full mode still collects them");
    // The seven qc_version 5 rows of a subsample: the run-wide four are n/a, the sample's medians stay.
    const auto get = [](const std::vector<Row>& rs, const std::string& k) -> std::string {
      for (const Row& x : rs)
        if (x.key == k) return x.value;
      return "-";
    };
    const std::vector<Row> sub = tsv.rows(true), all = tsv.rows(false);
    for (const char* k : {"run_duration", "ms2_rate", "empty_ms2", "cycle_time_median_ms1"})
      CHECK(get(sub, k) == "n/a" && get(all, k) != "n/a" && get(all, k) != "-", "subsampled %s: n/a (full: %s)", k,
            get(all, k).c_str());
    // Peak counts of the 6 MS2 read: 2 2 1 2 0 3 -> 2; MS2 injection times 30 35 40 45 50 55 (one MS2 states
    // none) -> 42.5; MS1 20 22 24 -> 22.
    CHECK(get(sub, "peak_density_median_ms2") == "2" && get(all, "peak_density_median_ms2") == "2",
          "subsampled peak density: the sample's (%s)", get(sub, "peak_density_median_ms2").c_str());
    CHECK(get(sub, "injection_time_median_ms2") == "42.5" && get(sub, "injection_time_median_ms1") == "22",
          "subsampled injection times: the sample's (%s, %s)", get(sub, "injection_time_median_ms2").c_str(),
          get(sub, "injection_time_median_ms1").c_str());
    CHECK(get(all, "empty_ms2") == "2", "empty MS2: the all-zero and the no-peak one (%s)", get(all, "empty_ms2").c_str());
  }

  void testIonCurrent()
  {
    using namespace OpenMS;
    namespace Q = FASTag::RunQC;
    // MS1 at 0, 10, 20 s (TIC 100, 300, 100); MS2 at 5 and 15 s (TIC 10, 30); one MS2 without a time.
    Q::Collector c(6, Q::InstrumentMap{}, 1, 0.02, false);
    const auto spec = [](int level, double rt, std::vector<float> in) {
      MSSpectrum s;
      s.setMSLevel(level);
      s.setRT(rt);
      if (level == 2)
      {
        Precursor p;
        p.setMZ(500);
        s.getPrecursors().push_back(p);
      }
      for (std::size_t k = 0; k < in.size(); ++k) s.push_back(Peak1D(100.0 + k, in[k]));
      return s;
    };
    const std::vector<MSSpectrum> run = {spec(1, 0, {50, 30, 20}), spec(2, 5, {10}), spec(1, 10, {200, 50, 50}),
                                         spec(2, 15, {10, 10, 10}), spec(1, 20, {100, 0}), spec(2, -1, {7})};
    for (std::size_t i = 0; i < run.size(); ++i)
    {
      c.scan(0, i, run[i]);
      if (run[i].getMSLevel() == 2) c.ms2(0, i, run[i], 1.0, "");
      else c.peaks(i, run[i]);
    }
    c.finish();
    const auto& ps = c.peakStats();
    // Half-TIC: 50 of 100 -> 1 peak of 3; 200 of 300 -> 1 of 3; 10 of 30 -> 2 of 3 (10 + 10 >= 15); 100 -> 1 of 2.
    CHECK(ps[0].half_tic == 1.0 / 3 && ps[2].half_tic == 1.0 / 3 && ps[3].half_tic == 2.0 / 3 && ps[4].half_tic == 0.5,
          "half-TIC %g %g %g %g", ps[0].half_tic, ps[2].half_tic, ps[3].half_tic, ps[4].half_tic);
    CHECK(ps[2].bpi == 200 && ps[4].tic == 100, "base peak and TIC");
    const Q::Collector::IonCurrent ic = c.ionCurrent(false);
    CHECK(ic.area_ms1 == 4000, "MS1 area %g (10 * (100 + 300) / 2 * 2)", ic.area_ms1);
    CHECK(ic.area_ms2 == 200, "MS2 area %g (10 * (10 + 30) / 2)", ic.area_ms2);
    // Both: 0:100, 5:10, 10:300, 15:30, 20:100 -> 5 * (110 + 310 + 330 + 130) / 2 = 2200.
    CHECK(ic.area == 2200, "area of both %g", ic.area);
    CHECK(ic.area_quarters.size() == 4 && ic.area_quarters[0] + ic.area_quarters[1] + ic.area_quarters[2] + ic.area_quarters[3] == 2200 &&
              ic.area_quarters == (std::vector<double>{275, 775, 825, 325}),
          "quarters %g %g", ic.area_quarters.empty() ? -1.0 : ic.area_quarters[0], ic.area_quarters.size() > 1 ? ic.area_quarters[1] : -1.0);
    // 0 s: 50; 5 s: 10; 10 s: 200; 15 s: 10 and 20 s: 100 (the end belongs to the last quarter).
    CHECK(ic.bpi_max == 200 && ic.bpi_quarter_max == (std::vector<double>{50, 10, 200, 100}) &&
              ic.bpi_quarter_start == (std::vector<double>{0, 5, 10, 15}),
          "base peak per quarter");
    // MS2 half-TIC 1, 2/3 and 1 (the MS2 without a time counts here): median 1.
    CHECK(ic.half_tic_median_ms1 == 1.0 / 3 && ic.half_tic_median_ms2 == 1, "half-TIC medians %g %g",
          ic.half_tic_median_ms1, ic.half_tic_median_ms2);
    // The TSV rows: the ion current (qc_version 4), then the run-level rows (5), the tag-end K/R share (6) and the
    // two SILAC rows (7); without the optional PSM estimate rows they end the report.
    const auto rows = c.rows(false);
    CHECK(rows.size() >= 16 && rows[rows.size() - 16].key == "tic_area_ms1" && rows[rows.size() - 16].value == "4000" &&
              rows[rows.size() - 11].key == "half_tic_median_ms2" && rows[rows.size() - 10].key == "run_duration" &&
              rows[rows.size() - 4].key == "cycle_time_median_ms1" && rows[rows.size() - 3].key == "tag_end_kr_share" &&
              rows[rows.size() - 2].key == "silac" && rows[rows.size() - 1].key == "silac_unconfirmed" &&
              rows[0].value == "7",
          "qc_version 7 rows");
    const auto srows = c.rows(true);
    CHECK(srows[srows.size() - 14].value == "n/a" && srows[srows.size() - 14].description.find("subsampled") != std::string::npos,
          "subsampled: n/a");
    {
      const auto get = [](const std::vector<Row>& rs, const std::string& k) -> const Row* {
        for (const Row& x : rs)
          if (x.key == k) return &x;
        return nullptr;
      };
      // MS1 at 0, 10 and 20 s, MS2 at 5 and 15 s and one without a time: 20 s, 2 / 20 s, 10 s.
      const Row* d = get(rows, "run_duration");
      const Row* m = get(rows, "ms2_rate");
      const Row* y = get(rows, "cycle_time_median_ms1");
      CHECK(d && d->value == "20" && m && m->value == "0.1" && m->n == "2" && y && y->value == "10" && y->n == "2",
            "run-level rows %s %s %s", d ? d->value.c_str() : "-", m ? m->value.c_str() : "-", y ? y->value.c_str() : "-");
      const Row* sd = get(srows, "run_duration");
      const Row* sy = get(srows, "cycle_time_median_ms1");
      CHECK(sd && sd->value == "n/a" && sy && sy->value == "n/a", "subsampled: no run-level times");
      const Row* it = get(rows, "injection_time_median_ms1");
      CHECK(it && it->value == "n/a" && it->description.find("states an injection time") != std::string::npos,
            "no injection time: n/a with the reason");
    }
    // kimi #203 r1: MS3 counts for every-spectrum values; an untimed spectrum counts for the base peak
    // maximum; an MS1 whose peaks were not read makes the every-spectrum values n/a, not partial.
    {
      Q::Collector d(4, Q::InstrumentMap{}, 1, 0.02, false);
      const std::vector<MSSpectrum> r2 = {spec(1, 0, {10}), spec(2, 10, {20}), spec(3, 20, {1000}), spec(1, -1, {5000})};
      for (std::size_t i = 0; i < r2.size(); ++i)
      {
        d.scan(0, i, r2[i]);
        if (r2[i].getMSLevel() == 2) d.ms2(0, i, r2[i], 1.0, "");
        else d.peaks(i, r2[i]);
      }
      d.finish();
      const Q::Collector::IonCurrent v = d.ionCurrent(false);
      CHECK(v.area == 10 * (10 + 20) / 2.0 + 10 * (20 + 1000) / 2.0 && v.bpi_max == 5000 && v.all_why.empty(),
            "MSn and untimed spectra: area %g, base peak %g", v.area, v.bpi_max);
      Q::Collector e(2, Q::InstrumentMap{}, 1, 0.02, false);
      e.scan(0, 0, spec(1, 0, {10}));  // its peaks are never recorded: as an unreadable MS1
      e.scan(0, 1, spec(2, 10, {20}));
      e.ms2(0, 1, spec(2, 10, {20}), 1.0, "");
      e.finish();
      const Q::Collector::IonCurrent u = e.ionCurrent(false);
      CHECK(u.all_why == "spectra_unreadable" && std::isnan(u.area) && std::isnan(u.bpi_max) && std::isnan(u.area_ms1),
            "an unread MS1: %s", u.all_why.c_str());
      // An unread MS3 leaves the MS1 rows; a spectrum without a level is no MS2.
      Q::Collector g(4, Q::InstrumentMap{}, 1, 0.02, false);
      const std::vector<MSSpectrum> r3 = {spec(1, 0, {10}), spec(1, 10, {20}), spec(3, 15, {1}), spec(0, 20, {10})};
      for (std::size_t i = 0; i < r3.size(); ++i)
      {
        g.scan(0, i, r3[i]);
        if (i != 2) g.peaks(i, r3[i]);
      }
      g.finish();
      const Q::Collector::IonCurrent w3 = g.ionCurrent(false);
      CHECK(w3.all_why == "spectra_unreadable" && w3.ms1_why.empty() && w3.area_ms1 == 150 && std::isnan(w3.area) &&
                std::isnan(w3.half_tic_median_ms2) && w3.n_half_ms2 == 0,
            "an unread MS3: MS1 rows stand (%g), no MS2 half-TIC from level 0", w3.area_ms1);
    }
    // The mzQC file: the ion-current metrics are written with the TSV's values (Run::ion, Run::peak_stats).
    {
      M::Run r;
      r.path = "/d/ion.mzML";
      r.rows = c.rows(false);
      r.facts = &c.facts();
      r.ms2 = &c.ms2Extras();
      std::vector<std::string> ids;
      for (std::size_t i = 0; i < run.size(); ++i) ids.push_back("scan=" + std::to_string(i));
      r.native_ids = &ids;
      r.ion = &ic;
      r.peak_stats = &c.peakStats();
      std::string err;
      const std::string doc = M::document({r}, "1.2.3", "2026-12-01T00:00:00Z", err);
      CHECK(err.empty() && balancedJson(doc), "ion-current document: %s", err.c_str());
      for (const char* part : {"\"accession\": \"MS:4000029\"", "\"accession\": \"MS:4000030\"",
                               "\"accession\": \"MS:4000155\"", "\"accession\": \"MS:4000156\"",
                               "\"accession\": \"MS:4000202\"", "\"accession\": \"MS:4000203\"",
                               "\"accession\": \"MS:4000068\"", "\"value\": [275, 775, 825, 325]",
                               "\"MS:1000505\": [50, 10, 200, 100]", "\"NCIT:C25330\": [5, 5, 5, 5]",
                               "\"MS:1000767\": [\"scan=0\", \"scan=1\", \"scan=2\", \"scan=3\", \"scan=4\", \"scan=5\"]"})
        CHECK(has(doc, part), "ion-current mzQC: %s", part);
    }
    // An mzPeak input keeps no MS1 peaks: every MS1-dependent value is n/a, the MS2 ones stay.
    c.setMs1PeaksUnavailable("mzpeak_input");
    const Q::Collector::IonCurrent mz = c.ionCurrent(false);
    CHECK(std::isnan(mz.area_ms1) && std::isnan(mz.area) && std::isnan(mz.bpi_max) && mz.area_ms2 == 200, "mzPeak input");
  }

  void testPsmEstimate()
  {
    namespace Q = FASTag::RunQC;
    // A v1 table: the 1.18 development calibration (shipped until -qc_psm_estimate was removed in 1.21; a
    // -qc_psm_calibration table may still be v1), kept as a test fixture.
    const std::string v1_table = std::string(FASTAG_SOURCE_DIR) + "/test/fixtures/psm_calibration_v1.tsv";
    const Q::PsmCalibration cal = Q::loadPsmCalibration(v1_table);
    CHECK(cal.error.empty() && cal.version == "qcval-g3-00c7eeaf" && cal.classes.size() == 3, "v1 table: %s",
          cal.error.c_str());
    for (const auto& k : cal.classes) CHECK(!k.validated, "%s not validated yet", k.name.c_str());
    std::array<std::uint64_t, Q::ANALYZER_COUNT> by{};
    const auto idx = [](Q::Analyzer a) { return static_cast<std::size_t>(a); };
    by[idx(Q::Analyzer::FTMS)] = 1000;
    Q::PsmEstimate e = Q::psmEstimate(by, 1000, 400, "Q Exactive", false, cal);
    // 400 * 0.515478 + 600 * 0.207943 = 206.1912 + 124.7658
    CHECK(e.why.empty() && e.cls == "FTMS" && std::abs(e.estimate - (400 * 0.515478 + 600 * 0.207943)) < 1e-9 &&
              std::abs(e.low - e.estimate / 8.150925) < 1e-9 && std::abs(e.high - e.estimate * 8.150925) < 1e-9 &&
              std::abs(e.fraction - e.estimate / 1000) < 1e-12 && !e.validated,
          "FTMS estimate %g", e.estimate);
    by[idx(Q::Analyzer::ITMS)] = 112;  // 1000 of 1112: under 90 %
    e = Q::psmEstimate(by, 1112, 400, "", false, cal);
    CHECK(e.why == "mixed_ms2_analysers", "mixed: %s", e.why.c_str());
    by[idx(Q::Analyzer::ITMS)] = 111;  // 1000 of 1111: just over 90 %
    e = Q::psmEstimate(by, 1111, 400, "", false, cal);
    CHECK(e.why.empty() && e.cls == "FTMS", "over 90 %%: %s", e.why.c_str());
    {
      // kimi #210 r1: the boundary itself, 900 of 1000 is enough, 899 of 1000 is not.
      std::array<std::uint64_t, Q::ANALYZER_COUNT> b{};
      b[idx(Q::Analyzer::FTMS)] = 900;
      b[idx(Q::Analyzer::ITMS)] = 100;
      CHECK(Q::psmEstimate(b, 1000, 400, "", false, cal).cls == "FTMS", "900 of 1000 is 90 %%");
      b[idx(Q::Analyzer::FTMS)] = 899;
      b[idx(Q::Analyzer::ITMS)] = 101;
      CHECK(Q::psmEstimate(b, 1000, 400, "", false, cal).why == "mixed_ms2_analysers", "899 of 1000 is not");
    }
    std::array<std::uint64_t, Q::ANALYZER_COUNT> tof{};
    tof[idx(Q::Analyzer::TOF)] = 50;
    CHECK(Q::psmEstimate(tof, 50, 10, "", true, cal).cls == "timsTOF", "a Bruker .d is timsTOF");
    CHECK(Q::psmEstimate(tof, 50, 10, "timsTOF Pro 2", false, cal).cls == "timsTOF", "a timsTOF model");
    CHECK(Q::psmEstimate(tof, 50, 10, "Orbitrap Astral", false, cal).why == "no_calibration_Astral", "Astral");
    CHECK(Q::psmEstimate(tof, 50, 10, "TripleTOF 6600", false, cal).why == "no_calibration_TOF", "another TOF");
    std::array<std::uint64_t, Q::ANALYZER_COUNT> unk{};
    unk[idx(Q::Analyzer::UNKNOWN)] = 5;
    CHECK(Q::psmEstimate(unk, 5, 1, "", false, cal).why == "unknown_analyser", "MGF: unknown analyser");
    // A Bruker .d states no MS2 analyser: timsTOF by the input (v2 held-out study, 2026-12-03), or by the model.
    CHECK(Q::psmEstimate(unk, 5, 1, "", true, cal).cls == "timsTOF", "Bruker .d, unknown analyser: timsTOF");
    CHECK(Q::psmEstimate(unk, 5, 1, "timsTOF Pro 2", false, cal).cls == "timsTOF", "unknown analyser, timsTOF model");
    CHECK(Q::psmEstimate(unk, 5, 1, "Orbitrap Astral", true, cal).why == "unknown_analyser", "Astral stays out");
    CHECK(Q::psmEstimate(by, 0, 0, "", false, cal).why == "no_ms2", "no MS2");
    // Tables that are refused.
    const std::string tmp = (std::filesystem::temp_directory_path() / "fastag-psm-cal-test.tsv").string();
    const auto table = [&](const std::string& text) {
      std::ofstream(tmp) << text;
      return Q::loadPsmCalibration(tmp);
    };
    CHECK(!table("class\tp_tagged\tp_untagged\tfactor\tvalidated\nFTMS\t0.5\t0.2\t8\t0\n").error.empty(), "no version");
    CHECK(!table("# version: x\nclass\tp_tagged\tp_untagged\tfactor\nFTMS\t0.5\t0.2\t8\n").error.empty(), "no validated column");
    CHECK(!table("# version: x\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nFTMS\t1.5\t0.2\t8\t0\n").error.empty(), "p > 1");
    CHECK(!table("# version: x\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nFTMS\t0.5\t0.2\t0.5\t0\n").error.empty(), "factor < 1");
    CHECK(!table("# version: x\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nFTMS\t0.5\t0.2\t8\t0\nFTMS\t0.9\t0.8\t8\t1\n")
               .error.empty(), "a class twice (kimi #210 r1)");
    const Q::PsmCalibration ok = table("# version: v1\r\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\textra\r\nITMS\t0.5\t0.1\t2\t1\tx\r\n");
    CHECK(ok.error.empty() && ok.version == "v1" && ok.classes.size() == 1 && ok.classes[0].validated, "CRLF, extra column: %s",
          ok.error.c_str());
    CHECK(!Q::loadPsmCalibration("/no/such/psm_calibration.tsv").error.empty(), "missing file");
    // Owner decision 2026-12-08 (#322): a UTF-8 BOM at the start and lines of only spaces or tabs are skipped; the
    // table is then exactly the one without them (before: refused, "no column class" / "a malformed row").
    const auto same = [](const Q::PsmCalibration& x, const Q::PsmCalibration& y) {
      const auto eq = [](double u, double v) { return u == v || (std::isnan(u) && std::isnan(v)); };
      if (x.version != y.version || x.error != y.error || x.model != y.model || x.classes.size() != y.classes.size())
        return false;
      for (std::size_t i = 0; i < x.classes.size(); ++i)
      {
        const Q::PsmCalibrationClass &u = x.classes[i], &v = y.classes[i];
        if (u.name != v.name || u.p_tagged != v.p_tagged || u.p_untagged != v.p_untagged || u.factor != v.factor ||
            u.validated != v.validated || u.p_sparse != v.p_sparse || u.sparse_peaks != v.sparse_peaks ||
            !eq(u.min_tag_yield, v.min_tag_yield) || !eq(u.min_median_peaks, v.min_median_peaks) ||
            !eq(u.min_ms2_time_span, v.min_ms2_time_span) || !eq(u.min_ms2, v.min_ms2) ||
            !eq(u.max_ms1_ms2, v.max_ms1_ms2))
          return false;
      }
      return true;
    };
    const std::string hdr = "class\tp_tagged\tp_untagged\tfactor\tvalidated\n";
    const std::string body = "# version: v1\n" + hdr + "ITMS\t0.5\t0.1\t2\t1\nFTMS\t0.4\t0.05\t3\t0\n";
    const Q::PsmCalibration clean = table(body);
    CHECK(clean.error.empty() && clean.version == "v1" && clean.classes.size() == 2, "clean table: '%s'",
          clean.error.c_str());
    const Q::PsmCalibration bom = table("\xEF\xBB\xBF" + body);
    CHECK(same(bom, clean), "BOM: '%s', version '%s'", bom.error.c_str(), bom.version.c_str());
    // A BOM before the header (a table without a version line): the same verdict as without the BOM.
    const Q::PsmCalibration nover = table(hdr + "ITMS\t0.5\t0.1\t2\t1\n");
    const Q::PsmCalibration bom_hdr = table("\xEF\xBB\xBF" + hdr + "ITMS\t0.5\t0.1\t2\t1\n");
    CHECK(nover.error.find("no '# version:' line") != std::string::npos && same(bom_hdr, nover),
          "BOM before the header: '%s'", bom_hdr.error.c_str());
    for (const std::string& t :
         {"  \n" + body, "\t\n" + body, "# version: v1\n \t \n" + hdr + "\t\t\t\t\nITMS\t0.5\t0.1\t2\t1\n  \nFTMS\t0.4\t0.05\t3\t0\n",
          body + " \t\r\n", body + "\t\t\t\t\n\n"})
    {
      const Q::PsmCalibration ws = table(t);
      CHECK(same(ws, clean), "whitespace-only lines skipped: '%s'", ws.error.c_str());
    }
    const Q::PsmCalibration all = table("\xEF\xBB\xBF \r\n# version: v1\r\n\t\r\n" + std::string("class\tp_tagged\tp_untagged\tfactor\tvalidated\r\n") +
                                        "ITMS\t0.5\t0.1\t2\t1\r\n \r\nFTMS\t0.4\t0.05\t3\t0\r\n");
    CHECK(same(all, clean), "BOM + CRLF + whitespace lines: '%s'", all.error.c_str());
    // v2: a blank line between two classes, and a VT/FF/CR-only line (codex review: "\r\r\n" leaves a CR).
    const std::string v2h = "# version: v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\t"
                            "min_tag_yield\tmax_ms1_ms2\n";
    const std::string v2a = "ITMS\t0.5\t0.1\t0\t15\t2\t0\t0.01\t-\n", v2b = "FTMS\t0.4\t0.05\t0.01\t20\t3\t1\t-\t5\n";
    const Q::PsmCalibration v2clean = table(v2h + v2a + v2b);
    CHECK(v2clean.error.empty() && v2clean.model == 2 && v2clean.classes.size() == 2, "v2 clean: '%s'",
          v2clean.error.c_str());
    const Q::PsmCalibration v2ws = table("\xEF\xBB\xBF" + v2h + v2a + " \t\n\v\f\n\r\r\n" + v2b);
    CHECK(same(v2ws, v2clean), "v2 with a BOM and blank lines between the classes: '%s'", v2ws.error.c_str());
    // A BOM is skipped only at the start of the file; another failure still fails with its own error, and a valid
    // class before a duplicate is not kept (failed() clears the classes).
    const Q::PsmCalibration dup = table("\xEF\xBB\xBF# version: v1\n" + hdr + "ITMS\t0.5\t0.1\t2\t1\n\nITMS\t0.5\t0.1\t2\t1\n");
    CHECK(dup.classes.empty() && dup.error.find("class ITMS listed twice") != std::string::npos, "duplicate: '%s'",
          dup.error.c_str());
    const Q::PsmCalibration bad = table("\xEF\xBB\xBF# version: v1\n" + hdr + "ITMS\t1.5\t0.1\t2\t1\n");
    CHECK(bad.classes.empty() && bad.error.find("a malformed row: ITMS") != std::string::npos, "p > 1 after a BOM: '%s'",
          bad.error.c_str());
    const Q::PsmCalibration mid = table("# version: v1\n" + hdr + "\xEF\xBB\xBF\n");
    CHECK(!mid.error.empty(), "a BOM line after the start is not skipped");
    // A factor near DBL_MAX passes the loader; the interval's upper end then overflows (the report prints n/a).
    const Q::PsmCalibration huge = table("# version: v1\n" + hdr + "ITMS\t0.5\t0.1\t1.7e308\t0\n");
    CHECK(huge.error.empty(), "factor 1.7e308 loads: '%s'", huge.error.c_str());
    {
      std::array<std::uint64_t, Q::ANALYZER_COUNT> it{};
      it[idx(Q::Analyzer::ITMS)] = 1000;
      const Q::PsmEstimate e = Q::psmEstimate(it, 1000, 400, "", false, huge);
      CHECK(e.why.empty() && std::isfinite(e.estimate) && std::isfinite(e.low) && std::isinf(e.high) &&
                std::isfinite(e.fraction),
            "factor 1.7e308: only the upper end is not finite (%g %g %g)", e.estimate, e.low, e.high);
    }
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    CHECK(Q::psmEstimate(by, 1000, 400, "", false, Q::PsmCalibration{"", {}, "x"}).why == "calibration", "unreadable table");
  }

  // wave 2026-12-02: the v2 estimate (three bins, QC check) and its table.
  void testPsmEstimateV2()
  {
    namespace Q = FASTag::RunQC;
    const std::string dir = std::string(FASTAG_SOURCE_DIR) + "/data/digest/";
    const Q::PsmCalibration cal = Q::loadPsmCalibration(dir + "psm_calibration_v2.tsv");
    CHECK(cal.error.empty() && cal.model == 2 && cal.version == "psmv2-dev-20261202-r3" && cal.classes.size() == 3,
          "shipped v2 table: %s", cal.error.c_str());
    for (const auto& k : cal.classes)
      CHECK(!k.validated && k.sparse_peaks == 15 && k.p_sparse == 0 && std::isfinite(k.min_tag_yield) &&
                std::isnan(k.min_median_peaks) && std::isnan(k.min_ms2_time_span) && std::isnan(k.min_ms2) &&
                std::isnan(k.max_ms1_ms2),
            "%s: v2 row (only the tag-yield limit, owner decision 2026-12-02)", k.name.c_str());
    const std::string v1_table = std::string(FASTAG_SOURCE_DIR) + "/test/fixtures/psm_calibration_v1.tsv";
    CHECK(Q::loadPsmCalibration(v1_table).model == 1, "the v1 table stays model 1");
    // A table of round numbers.
    const std::string tmp = (std::filesystem::temp_directory_path() / "fastag-psm-cal-v2-test.tsv").string();
    const auto table = [&](const std::string& text) {
      std::ofstream(tmp) << text;
      return Q::loadPsmCalibration(tmp);
    };
    const std::string head = "# version: t2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\t"
                             "min_median_peaks\tmin_ms2_time_span\tmin_ms2\tmax_ms1_ms2\n";
    const Q::PsmCalibration t = table(head + "FTMS\t0.5\t0.2\t0.01\t15\t4\t0\t50\t1000\t300\t2\n");
    CHECK(t.error.empty() && t.model == 2, "test table: %s", t.error.c_str());
    std::array<std::uint64_t, Q::ANALYZER_COUNT> by{};
    by[static_cast<std::size_t>(Q::Analyzer::FTMS)] = 1000;
    Q::PsmRunFacts f;
    f.n_sparse = 100;
    f.n_sparse_tagged = 10;
    f.n_ms1 = 200;
    f.median_peaks = 120;
    f.ms2_time_span = 3600;
    Q::PsmEstimate e = Q::psmEstimate(by, 1000, 400, "", false, t, f);
    // 100 near-empty x 0.01 + 390 tagged x 0.5 + 510 untagged x 0.2
    CHECK(e.why.empty() && e.model == 2 && e.n_sparse == 100 && std::abs(e.estimate - (1 + 195 + 102)) < 1e-9 &&
              std::abs(e.low - e.estimate / 4) < 1e-9 && e.qc_failure.empty(),
          "v2 estimate %g", e.estimate);
    // The same facts under the v1 table: the facts are ignored.
    const Q::PsmCalibration v1 = Q::loadPsmCalibration(v1_table);
    CHECK(std::abs(Q::psmEstimate(by, 1000, 400, "", false, v1, f).estimate - (400 * 0.515478 + 600 * 0.207943)) < 1e-9,
          "v1 ignores the v2 facts");
    // Each limit, alone and at its boundary (strictly beyond fails).
    const auto reasons = [&](const Q::PsmRunFacts& g, std::uint64_t n = 1000) {
      std::string r;
      for (const std::string& q : Q::psmEstimate(by, n, std::min<std::uint64_t>(400, n), "", false, t, g).qc_failure)
        r += (r.empty() ? "" : ",") + q;
      return r;
    };
    Q::PsmRunFacts g = f;
    g.median_peaks = 50;
    CHECK(reasons(g).empty(), "median 50 = limit passes");
    g.median_peaks = 49.5;
    CHECK(reasons(g) == "low_peak_density", "median 49.5: %s", reasons(g).c_str());
    g = f;
    g.ms2_time_span = 999;
    CHECK(reasons(g) == "short_ms2_time_span", "span: %s", reasons(g).c_str());
    g = f;
    g.n_ms1 = 2001;
    CHECK(reasons(g) == "high_ms1_ms2_ratio", "ratio: %s", reasons(g).c_str());
    g = f;
    g.n_sparse = 0;
    g.n_sparse_tagged = 0;
    CHECK(reasons(g, 299) == "low_ms2_count", "count: %s", reasons(g, 299).c_str());
    CHECK(reasons(g, 300).empty(), "count 300 = limit passes");
    g.subsampled = true;
    g.n_ms1 = 5000;
    CHECK(reasons(g, 299).empty(), "subsampled: count and ratio not checked: %s", reasons(g, 299).c_str());
    g = f;
    g.median_peaks = 10;
    g.ms2_time_span = 10;
    g.n_ms1 = 5000;
    CHECK(reasons(g, 100) == "low_peak_density,short_ms2_time_span,low_ms2_count,high_ms1_ms2_ratio", "all four: %s",
          reasons(g, 100).c_str());
    g = Q::PsmRunFacts{};  // no peaks or times known: nothing to check
    CHECK(reasons(g).empty(), "unknown facts: %s", reasons(g).c_str());
    // Clamping: more near-empty (tagged) MS2 than MS2 (tagged) cannot make a bin negative.
    g = f;
    g.n_sparse = 5000;
    g.n_sparse_tagged = 5000;
    e = Q::psmEstimate(by, 1000, 400, "", false, t, g);
    CHECK(e.n_sparse == 1000 && std::abs(e.estimate - 1000 * 0.01) < 1e-9, "clamped: %g", e.estimate);
    // kimi #215 r1: every MS2 tagged, every one "near-empty untagged": no untagged MS2 is left to be near-empty.
    g = f;
    g.n_sparse = 1000;
    g.n_sparse_tagged = 0;
    e = Q::psmEstimate(by, 1000, 1000, "", false, t, g);
    CHECK(e.n_sparse == 0 && std::abs(e.estimate - 1000 * 0.5) < 1e-9, "clamped untagged: %g (%llu)", e.estimate,
          static_cast<unsigned long long>(e.n_sparse));
    // The limits checked are listed (pass text); none for a table without limits.
    e = Q::psmEstimate(by, 1000, 400, "", false, t, f);
    CHECK(e.qc_checked.size() == 4 && e.qc_checked[0] == "low_peak_density", "checked: %zu", e.qc_checked.size());
    g = f;
    g.subsampled = true;
    CHECK(Q::psmEstimate(by, 1000, 400, "", false, t, g).qc_checked.size() == 2, "subsampled: 2 checked");
    // The tag yield of the MS2 that are not near-empty: (n_tagged - n_sparse_tagged) / (n - n_sparse).
    {
      const Q::PsmCalibration ty = table("# version: t3\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\t"
                                         "validated\tmin_tag_yield\nFTMS\t0.5\t0.2\t0\t15\t4\t0\t0.05\n");
      CHECK(ty.error.empty() && std::abs(ty.classes[0].min_tag_yield - 0.05) < 1e-12, "tag-yield table: %s", ty.error.c_str());
      // 400 tagged (10 near-empty) of 1000 (100 near-empty): 390 / 900 passes.
      CHECK(Q::psmEstimate(by, 1000, 400, "", false, ty, f).qc_failure.empty(), "tag yield 0.43 passes");
      // 55 tagged, 10 of them near-empty: 45 / 900 = 0.05 is the limit itself, passes; 54 tagged fails.
      CHECK(Q::psmEstimate(by, 1000, 55, "", false, ty, f).qc_failure.empty(), "tag yield 0.05 = limit passes");
      e = Q::psmEstimate(by, 1000, 54, "", false, ty, f);
      CHECK(e.qc_failure.size() == 1 && e.qc_failure[0] == "low_tag_yield" &&
                e.qc_detail.find("0.0488889 < 0.05") != std::string::npos,
            "tag yield 44/900: %s", e.qc_detail.c_str());
      Q::PsmRunFacts all = f;  // every MS2 near-empty (kimi #215 r2): yield 0, an empty acquisition
      all.n_sparse = 1000;
      all.n_sparse_tagged = 54;
      e = Q::psmEstimate(by, 1000, 54, "", false, ty, all);
      CHECK(e.qc_failure.size() == 1 && e.qc_failure[0] == "low_tag_yield" &&
                e.qc_detail.find("every MS2 has fewer than 15 peaks") != std::string::npos,
            "all near-empty: %s", e.qc_detail.c_str());
      // A subsample checks the yield only on 100 or more MS2 that are not near-empty.
      Q::PsmRunFacts sub = f;
      sub.subsampled = true;
      sub.n_sparse = 950;
      sub.n_sparse_tagged = 0;
      CHECK(Q::psmEstimate(by, 1000, 0, "", false, ty, sub).qc_failure.empty(), "subsample of 50: not checked");
      sub.n_sparse = 900;
      CHECK(Q::psmEstimate(by, 1000, 0, "", false, ty, sub).qc_failure.size() == 1, "subsample of 100: checked");
      // Digits enough to tell the values apart (kimi #215 r2): 49,440 / 2,000,001 < 0.02472.
      const Q::PsmCalibration ty2 = table("# version: t4\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\t"
                                          "validated\tmin_tag_yield\nFTMS\t0.5\t0.2\t0\t15\t4\t0\t0.02472\n");
      std::array<std::uint64_t, Q::ANALYZER_COUNT> big{};
      big[static_cast<std::size_t>(Q::Analyzer::FTMS)] = 2000001;
      e = Q::psmEstimate(big, 2000001, 49440, "", false, ty2, Q::PsmRunFacts{});
      CHECK(e.qc_failure.size() == 1 && e.qc_detail.find("0.02471999 < 0.02472") != std::string::npos,
            "digits: %s", e.qc_detail.c_str());
    }
    // Limits "-" are not checked; an absent limit column neither.
    const Q::PsmCalibration dash = table(head + "FTMS\t0.5\t0.2\t0\t15\t4\t0\t-\t-\t-\t-\n");
    CHECK(dash.error.empty() && std::isnan(dash.classes[0].min_median_peaks), "dash: %s", dash.error.c_str());
    g = f;
    g.median_peaks = 1;
    CHECK(Q::psmEstimate(by, 1000, 400, "", false, dash, g).qc_failure.empty() &&
              Q::psmEstimate(by, 1000, 400, "", false, dash, g).qc_checked.empty(),
          "dash: not checked");
    // Refused v2 tables.
    CHECK(!table("# version: x\nclass\tp_tagged\tp_untagged\tp_sparse\tfactor\tvalidated\nFTMS\t0.5\t0.2\t0\t4\t0\n")
               .error.empty(), "p_sparse without sparse_peaks");
    for (const char* row : {"FTMS\t0.5\t0.2\t0\t0\t4\t0\t1\t1\t1\t1\n", "FTMS\t0.5\t0.2\t0\t1.5\t4\t0\t1\t1\t1\t1\n",
                            "FTMS\t0.5\t0.2\t1.2\t15\t4\t0\t1\t1\t1\t1\n", "FTMS\t0.5\t0.2\t0\t15\t4\t0\t-1\t1\t1\t1\n",
                            "FTMS\t0.5\t0.2\t0\t15\t4\t0\t1\tx\t1\t1\n"})
      CHECK(!table(head + row).error.empty(), "refused row: %s", row);
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
  }

  void testDate()
  {
    setEnv("SOURCE_DATE_EPOCH", "0");
    CHECK(M::creationDate() == "1970-01-01T00:00:00Z", "epoch 0: %s", M::creationDate().c_str());
    setEnv("SOURCE_DATE_EPOCH", "1764547200");
    CHECK(M::creationDate() == "2025-12-01T00:00:00Z", "epoch: %s", M::creationDate().c_str());
    // The calendar arithmetic itself (MSVC's gmtime_s stopped at the year 3000).
    CHECK(M::utcDate(951782400) == "2000-02-29T00:00:00Z" && M::utcDate(32503680000LL) == "3000-01-01T00:00:00Z" &&
              M::utcDate(4107542399LL) == "2100-02-28T23:59:59Z" && M::utcDate(-1) == "1969-12-31T23:59:59Z",
          "utcDate: %s %s", M::utcDate(951782400).c_str(), M::utcDate(32503680000LL).c_str());
    setEnv("SOURCE_DATE_EPOCH", "253402300799");
    CHECK(M::creationDate() == "9999-12-31T23:59:59Z", "last date: %s", M::creationDate().c_str());
    setEnv("SOURCE_DATE_EPOCH", "9223372036854775807");  // past 9999: ignored, now
    CHECK(M::creationDate().size() == 20 && M::creationDate() < "9999", "huge epoch: %s", M::creationDate().c_str());
    setEnv("SOURCE_DATE_EPOCH", "junk");
    const std::string now = M::creationDate();
    CHECK(now.size() == 20 && now[10] == 'T' && now.back() == 'Z' && now >= "2026", "now: %s", now.c_str());
    setEnv("SOURCE_DATE_EPOCH", nullptr);
  }
}

namespace
{
  /// 1.18: SHA-512 (FIPS 180-2 vectors) and the mzPeak index entry for an embedded mzQC.
  void testMzPeakEmbed()
  {
    CHECK(FASTag::sha512Hex("") == "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
                                   "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e", "empty");
    CHECK(FASTag::sha512Hex("abc") == "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                                      "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", "abc");
    const std::string two = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    CHECK(FASTag::sha512Hex(two) == "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
                                    "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909", "two blocks");
    // Incremental over odd splits = one shot; one million 'a' (FIPS 180-2 C.3).
    {
      FASTag::Sha512 h;
      for (std::size_t k = 0; k < two.size(); k += 7) h.update(two.data() + k, std::min<std::size_t>(7, two.size() - k));
      CHECK(h.hexDigest() == FASTag::sha512Hex(two), "incremental");
      FASTag::Sha512 m;
      const std::string a(1000, 'a');
      for (int k = 0; k < 1000; ++k) m.update(a.data(), a.size());
      CHECK(m.hexDigest() == "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973eb"
                             "de0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b", "million a");
    }
    namespace E = FASTag::MzPeakEmbed;
    const std::string entry = E::indexEntry("run.mzQC", "abc", "MS:1003160", "mzQC format");
    CHECK(entry == "{\"name\":\"run.mzQC\",\"entity_type\":\"other\",\"data_kind\":\"other\",\"column_mapping\":[],"
                   "\"parameters\":[{\"accession\":\"MS:1003160\",\"name\":\"mzQC format\"}],\"checksum\":\"" +
                   FASTag::sha512Hex("abc") + "\"}", "entry: %s", entry.c_str());
    std::string err;
    const std::string idx = "{\"files\":[{\"name\":\"spectra_data.parquet\"}],\"metadata\":{}}";
    CHECK(E::addToIndex(idx, entry, "run.mzQC", err) == "{\"files\":[" + entry + ",{\"name\":\"spectra_data.parquet\"}],\"metadata\":{}}" &&
          err.empty(), "added: %s", err.c_str());
    CHECK(E::addToIndex("{\"files\":[],\"metadata\":{}}", entry, "run.mzQC", err) == "{\"files\":[" + entry + "],\"metadata\":{}}",
          "into an empty list");
    // A nested "name" (an entry's parameter) is no member of that name (kimi #210 r1); duplicates are addMember's.
    CHECK(!E::addToIndex("{\"files\":[{\"name\":\"s.parquet\",\"parameters\":[{\"name\":\"run.mzQC\"}]}]}", entry,
                         "run.mzQC", err).empty() && err.empty(), "nested name");
    // Refused: an index of another shape.
    CHECK(E::addToIndex("{ \"files\": []}", entry, "run.mzQC", err).empty() && !err.empty(), "other shape");
    CHECK(E::addToIndex("", entry, "run.mzQC", err).empty() && !err.empty(), "empty index");
  }
}

namespace
{
  // -qc_merge's five-number summary (src/MzQCRead.h): R type 7 quantiles (numpy's default).
  void testFiveNumbers()
  {
    namespace R = FASTag::MzQCRead;
    CHECK(R::fiveNumbers({}).empty(), "empty");
    const auto eq = [](const std::vector<double>& a, const std::vector<double>& b) {
      if (a.size() != b.size()) return false;
      for (std::size_t i = 0; i < a.size(); ++i)
        if (std::fabs(a[i] - b[i]) > 1e-12 * std::max(1.0, std::fabs(b[i]))) return false;
      return true;
    };
    CHECK(eq(R::fiveNumbers({7}), {7, 7, 7, 7, 7}), "one value");
    CHECK(eq(R::fiveNumbers({12, 0}), {0, 3, 6, 9, 12}), "two values");
    CHECK(eq(R::fiveNumbers({1, 2, 3, 4}), {1, 1.75, 2.5, 3.25, 4}), "four values");  // numpy.quantile
    CHECK(eq(R::fiveNumbers({5, 1, 4, 2, 3}), {1, 2, 3, 4, 5}), "five values, any order");
    CHECK(eq(R::fiveNumbers({-1, 10, 2.5, 2.5, 7, 0.5}), {-1, 1, 2.5, 5.875, 10}), "six values");
  }
}

int main()
{
  testFiveNumbers();
  testName();
  testUri();
  testNames();
  testAbsolutePath();
  testCharges();
  testRepresentation();
  testDocument();
  testEdges();
  testStats();
  testPhase2();
  testCollectorExtras();
  testCollectorTsvMode();
  testIonCurrent();
  testPsmEstimate();
  testPsmEstimateV2();
  testMzPeakEmbed();
  testDate();
  if (failures)
  {
    std::printf("mzqc_test: %d failures\n", failures);
    return 1;
  }
  std::printf("mzqc_test: all passed\n");
  return 0;
}
