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
// SPDX-License-Identifier: MIT
#include "MzQC.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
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
    CHECK(has(doc, "\"location\": \"file:///data/one/run.mzML\"") && has(doc, "\"location\": \"file:///data/two/run.mzML\""),
          "locations");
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
    m.path = "/data/a \"q\"\\b.mgf";
    m.format = M::Format::MGF;
    m.representation = M::Representation::CENTROID;
    m.rows = qcRows(0, 4, {{0, 4}}, "n/a", "n/a", false);
    const std::string mdoc = M::document({m}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(err.empty() && balancedJson(mdoc), "MGF document: %s", err.c_str());
    CHECK(has(mdoc, "\"accession\": \"MS:1001062\""), "MGF format");
    CHECK(!has(mdoc, "fileProperties"), "MGF: no fileProperties");
    CHECK(has(mdoc, "\"name\": \"a \\\"q\\\"\\\\b.mgf\""), "name escaped: %s", mdoc.substr(mdoc.find("\"name\""), 40).c_str());
    CHECK(has(mdoc, "\"location\": \"file:///data/a%20%22q%22%5Cb.mgf\""), "location encoded");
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
    // A POSIX file name that is not UTF-8: replaced, the URI keeps the bytes.
    a.path = "/d/r\xFFun\xC3.mzML";
    doc = M::document({a}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "\"name\": \"r\xEF\xBF\xBDun\xEF\xBF\xBD.mzML\"") && has(doc, "file:///d/r%FFun%C3.mzML"),
          "invalid UTF-8 replaced in names, kept in the URI");
    a.rows = qcRows(1, 2, {{2, 2}}, "Q\xC3\xA9xactive \xF0\x9F\x94\xAC", "n/a", false);  // valid UTF-8 stays
    doc = M::document({a}, "1.2.3", "2026-12-01T00:00:00Z", err);
    CHECK(has(doc, "Q\xC3\xA9xactive \xF0\x9F\x94\xAC"), "valid UTF-8 kept");
  }

  void testDate()
  {
    setEnv("SOURCE_DATE_EPOCH", "0");
    CHECK(M::creationDate() == "1970-01-01T00:00:00Z", "epoch 0: %s", M::creationDate().c_str());
    setEnv("SOURCE_DATE_EPOCH", "1764547200");
    CHECK(M::creationDate() == "2025-12-01T00:00:00Z", "epoch: %s", M::creationDate().c_str());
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

int main()
{
  testName();
  testUri();
  testNames();
  testAbsolutePath();
  testCharges();
  testRepresentation();
  testDocument();
  testEdges();
  testDate();
  if (failures)
  {
    std::printf("mzqc_test: %d failures\n", failures);
    return 1;
  }
  std::printf("mzqc_test: all passed\n");
  return 0;
}
