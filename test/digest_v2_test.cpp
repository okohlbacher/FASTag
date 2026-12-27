// FASTag 1.12 #3c-#3f: the v2 model table (a -digest_models table with the
// v2 marker: detection, reference and specificity rows) and the instrument
// class. The first block checks that at the defaults classify() and
// digestRows() are the 1.11 ones bit for bit. The detection weights, the
// timsTOF call, the two-residue flank model and the calibrated no-call were
// removed in 1.21 with their options (-digest_detection, -digest_flank2,
// -digest_calibration, -digest_min_confidence): a v2 table's report states
// them off.
//
// Synthetic tables only (no MEROPS or Atlas data). No value here is fitted:
// the fits come at the DEV regeneration on the release candidate.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "Digest.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace D = FASTag::Digest;

static int failures = 0;
static void check(bool ok, const std::string& what)
{
  if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
}

static std::string background()
{
  std::string t;
  for (const char* end : {"C", "N"})
    for (int i = 0; i < D::NUM_AA; ++i)
    {
      char b[16];
      std::snprintf(b, sizeof b, "0.%02d", i + 1);
      t += std::string("background\t-\t") + end + "\t" + D::AAS[static_cast<std::size_t>(i)] + "\t" + b + "\n";
    }
  return t;
}
static const char* MODELS =
    "Trypsin\tTrypsin\tC\tK\t0.5\nTrypsin\tTrypsin\tC\tR\t0.5\nTrypsin\tTrypsin\tN\t*\t-\n"
    "Lys-C\tLys-C\tC\tK\t1\nLys-C\tLys-C\tN\t*\t-\n"
    "Arg-C\tArg-C\tC\tR\t1\nArg-C\tArg-C\tN\t*\t-\n"
    "Lys-N\tLys-N\tC\t*\t-\nLys-N\tLys-N\tN\tK\t1\n"
    "LysargiNase\tLysargiNase\tC\t*\t-\nLysargiNase\tLysargiNase\tN\tK\t0.5\nLysargiNase\tLysargiNase\tN\tR\t0.5\n"
    "unspecific\tunspecific cleavage\tC\t*\t-\nunspecific\tunspecific cleavage\tN\t*\t-\n";

static D::ModelTable parse(const std::string& text, bool want_ok = true, std::string* err_out = nullptr)
{
  D::ModelTable t;
  std::istringstream in(text);
  std::string err;
  const bool ok = D::parseModelTable(in, t, &err);
  if (err_out) *err_out = err;
  check(ok == want_ok, std::string("table parses ") + (want_ok ? "" : "not ") + "as expected: " + err);
  return t;
}
static std::string v1Text() { return "# synthetic v1\nmodel\tclass\tend\tresidue\tfreq\n" + background() + MODELS; }
/// A v2 table: detection weights for all three classes (orbitrap_hcd R 0.4,
/// timstof K 1.5), a reference and a specificity.
static std::string v2Text(const std::string& extra = "", bool all_classes = true)
{
  std::string t = "# fastag_digest_models v2\n# synthetic\nmodel\tclass\tend\tresidue\tfreq\n" + background() + MODELS;
  t += "detection\torbitrap_hcd\tC\tR\t0.4\n";
  if (all_classes) t += "detection\ttimstof\tC\tK\t1.5\ndetection\tother\tC\tK\t1\n";
  t += "reference\t-\tC\tK\t0.55\nreference\t-\tC\tR\t0.45\n";
  t += "specificity\ttrypsin\t-\t-\t0.05\nspecificity\tnontryptic\t-\t-\t0.05\n";
  return t + extra;
}
static std::array<std::uint64_t, D::NUM_AA> counts(const std::map<char, std::uint64_t>& m)
{
  std::array<std::uint64_t, D::NUM_AA> a{};
  for (const auto& [c, v] : m) a[static_cast<std::size_t>(D::aaIndex(c))] = v;
  return a;
}
/// Counts drawn as n * norm(e * ((1 - s) p + s bg)), rounded: what a model
/// with detection weights e would show.
static std::array<std::uint64_t, D::NUM_AA> generate(const D::ModelTable& t, const std::string& model, const D::Dist* e,
                                                     double s, double n, bool cend = true)
{
  const D::Model* m = nullptr;
  for (const D::Model& x : t.models)
    if (x.name == model) m = &x;
  std::array<double, D::NUM_AA> q{};
  double z = 0;
  for (int a = 0; a < D::NUM_AA; ++a)
  {
    const D::Dist& p = cend ? (m->c_bg ? t.bg_c : m->c) : (m->n_bg ? t.bg_n : m->n);
    const D::Dist& bg = cend ? t.bg_c : t.bg_n;
    double zp = 0, zb = 0;
    for (int b = 0; b < D::NUM_AA; ++b) { zp += p[b]; zb += bg[b]; }
    q[a] = (e ? (*e)[a] : 1.0) * ((1 - s) * p[a] / zp + s * bg[a] / zb);
    z += q[a];
  }
  std::array<std::uint64_t, D::NUM_AA> c{};
  for (int a = 0; a < D::NUM_AA; ++a) c[a] = static_cast<std::uint64_t>(std::llround(n * q[a] / z));
  return c;
}
/// A table's detection weights of instrument class @p cls (as read; no longer applied), or null.
static const D::Detection* detectionOf(const D::ModelTable& t, std::string_view cls)
{
  for (const D::Detection& d : t.detection)
    if (d.cls == cls) return &d;
  return nullptr;
}
static std::string top(const D::Classification& c)
{
  return c.scored && c.top >= 0 ? c.scores[static_cast<std::size_t>(c.top)].name : "<unscored>";
}
static std::string value(const std::vector<D::Row>& rows, const std::string& section, const std::string& key)
{
  for (const D::Row& r : rows)
    if (r.section == section && r.key == key) return r.value;
  return "<missing " + section + " " + key + ">";
}
static bool has(const std::vector<D::Row>& rows, const std::string& section, const std::string& key)
{
  for (const D::Row& r : rows)
    if (r.section == section && r.key == key) return true;
  return false;
}
static bool sameRows(const std::vector<D::Row>& a, const std::vector<D::Row>& b)
{
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (a[i].section != b[i].section || a[i].key != b[i].key || a[i].value != b[i].value || a[i].n != b[i].n ||
        a[i].description != b[i].description)
      return false;
  return true;
}
static bool sameClassification(const D::Classification& a, const D::Classification& b)
{
  if (a.scored != b.scored || a.uses_nterm != b.uses_nterm || a.top != b.top || a.runner_up != b.runner_up ||
      a.n_c != b.n_c || a.n_n != b.n_n || a.nonfinite != b.nonfinite || a.tied != b.tied ||
      a.scores.size() != b.scores.size())
    return false;
  if (std::memcmp(&a.margin, &b.margin, sizeof(double)) != 0) return false;
  for (std::size_t i = 0; i < a.scores.size(); ++i)
    if (a.scores[i].name != b.scores[i].name || std::memcmp(&a.scores[i].loglik, &b.scores[i].loglik, sizeof(double)) != 0)
      return false;
  return true;
}
/// A counter whose C-terminal P1 counts are @p c (each count one y-tag end).
static D::TerminusCounter counterOf(const std::array<std::uint64_t, D::NUM_AA>& c)
{
  D::TerminusCounter tc;
  const auto& keys = D::residueKeys();
  for (int a = 0; a < D::NUM_AA; ++a)
    for (std::uint64_t i = 0; i < c[a]; ++i) tc.add(500.0, keys[static_cast<std::size_t>(a)].mass, "PEPT");
  return tc;
}

int main()
{
  // ---- defaults: 1.11 bit for bit
  const D::ModelTable v1 = parse(v1Text());
  check(v1.version == 1 && v1.detection.empty() && !v1.has_specificity && !v1.has_reference, "v1 table: no v2 rows");
  {
    const std::vector<std::array<std::uint64_t, D::NUM_AA>> sets = {
        counts({{'K', 150}, {'R', 60}, {'L', 9}}), counts({{'R', 400}, {'K', 5}, {'A', 20}}),
        counts({{'K', 40}}), counts({{'D', 300}, {'E', 10}, {'K', 33}})};
    for (const auto& c : sets)
      for (const auto& n : sets)
        check(sameClassification(D::classify(c, n, v1, 0.05, 30), D::classify(c, n, v1, 0.05, 30, D::ClassifyOptions())),
              "classify with default options is the 1.11 classify bit for bit");
    const D::TerminusCounter tc = counterOf(counts({{'K', 150}, {'R', 60}}));
    D::DigestSettings s;
    const auto rows = D::digestRows(tc, v1, D::RunMeta(), s);
    for (const char* k : {"models_version", "detection", "flank2", "min_confidence", "calibration", "specificity"})
      check(!has(rows, "run", k), std::string("default settings: no run.") + k + " row");
    for (const char* k : {"p_correct", "flank2_used", "timstof_call"})
      check(!has(rows, "call", k), std::string("default settings: no call.") + k + " row");
    check(!has(rows, "nocall", "low_confidence") && !has(rows, "meta", "instrument_class") && !has(rows, "count", "flank2_n"),
          "default settings: no low_confidence, instrument_class or flank2_n row");
    // a v2 table changes nothing in a v1 reading: reserved names are ordinary models without the marker
    const D::ModelTable plain = parse("model\tclass\tend\tresidue\tfreq\n" + background() +
                                      "detection\tdetection\tC\tK\t1\nTrypsin\tTrypsin\tC\tK\t0.5\nTrypsin\tTrypsin\tC\tR\t0.5\n");
    check(plain.version == 1 && plain.models.size() == 2 && plain.models[0].name == "detection",
          "without the v2 marker 'detection' is an ordinary model, as in 1.11");
  }

  // ---- the v2 table
  const D::ModelTable v2 = parse(v2Text());
  {
    check(v2.version == 2, "v2 marker read");
    check(v2.detection.size() == 3 && detectionOf(v2, "orbitrap_hcd") && detectionOf(v2, "timstof") && detectionOf(v2, "other"),
          "v2: three detection classes");
    const D::Detection* o = detectionOf(v2, "orbitrap_hcd");
    check(o->c[static_cast<std::size_t>(D::aaIndex('R'))] == 0.4 && o->c[static_cast<std::size_t>(D::aaIndex('K'))] == 1.0 &&
              o->n[0] == 1.0,
          "v2: detection weight R 0.4, other residues 1");
    check(v2.has_reference && v2.ref_k == 0.55 && v2.ref_r == 0.45, "v2: reference K:R");
    check(v2.has_specificity && v2.s_trypsin == 0.05 && v2.s_nontryptic == 0.05, "v2: specificity");
    check(v2.models.size() == v1.models.size(), "v2: reserved rows are not models");
    // the marker alone makes a v2 table (version 2 without detection, reference or specificity rows)
    const D::ModelTable bare = parse("# fastag_digest_models v2\nmodel\tclass\tend\tresidue\tfreq\n" + background() + MODELS);
    check(bare.version == 2 && bare.detection.empty() && !bare.has_specificity, "v2: the marker line alone gives version 2");
    std::string err;
    parse(v2Text("detection\tqtof\tC\tK\t1\n"), false, &err);
    check(err.find("detection class") != std::string::npos, "v2: an unknown detection class is refused (" + err + ")");
    parse(v2Text("detection\tother\tC\tK\t1\n"), false, &err);
    check(err.find("given twice") != std::string::npos, "v2: a repeated detection row is refused");
    parse(v2Text("detection\tother\tC\tR\t-1\n"), false, &err);
    parse("# fastag_digest_models v2\nmodel\tclass\tend\tresidue\tfreq\n" + background() + MODELS +
              "specificity\ttrypsin\t-\t-\t0.05\n", false, &err);
    check(err.find("nontryptic") != std::string::npos, "v2: a specificity needs both rows");
    parse(v2Text("specificity\ttrypsin\t-\t-\t0.1\n"), false, &err);
    parse("# fastag_digest_models v2\nmodel\tclass\tend\tresidue\tfreq\n" + background() + MODELS +
              "reference\t-\tC\tK\t0.5\n", false, &err);
    check(err.find("reference") != std::string::npos, "v2: a reference needs K and R");
    // the shipped table stays a v1 table (the shipped v2 table was removed in 1.21 with -digest_models_version)
#ifdef FASTAG_DIGEST_DATA
    D::ModelTable shipped_v1;
    check(D::loadModelTable(std::string(FASTAG_DIGEST_DATA) + "/digest_models.tsv", shipped_v1, &err) && shipped_v1.version == 1,
          "shipped digest_models.tsv stays a v1 table");
#endif
  }

  // ---- #3e specificity: s per class replaces the global share
  {
    // counts of an Arg-C run seen through e(R) = 0.4 (the table's orbitrap_hcd row; data only)
    const auto argc = generate(v2, "Arg-C", &detectionOf(v2, "orbitrap_hcd")->c, 0.05, 2000);
    D::ClassifyOptions sp;
    sp.specificity = true;
    sp.s_trypsin = 0.05;
    sp.s_nontryptic = 0.4;
    const D::Classification s1 = D::classify(argc, {}, v2, 0.05, 100, sp);
    check(s1.scores[0].loglik == D::classify(argc, {}, v2, 0.05, 100).scores[0].loglik &&
              s1.scores[2].loglik != D::classify(argc, {}, v2, 0.05, 100).scores[2].loglik,
          "specificity: Trypsin keeps s_trypsin, Arg-C takes s_nontryptic");
  }

  // ---- #3e LysargiNase (rule-only, N-end K/R) against Lys-N (N-end K)
  {
    const auto bgc = generate(v2, "unspecific", nullptr, 0.05, 1000);
    const auto nkr = generate(v2, "LysargiNase", nullptr, 0.05, 1000, false);
    check(top(D::classify(bgc, nkr, v2, 0.05, 100)) == "LysargiNase", "LysargiNase wins on N-end K/R");
    const auto nk = generate(v2, "Lys-N", nullptr, 0.05, 1000, false);
    check(nk[static_cast<std::size_t>(D::aaIndex('R'))] < 10, "Lys-N sample: R near 0");
    const D::Classification c = D::classify(bgc, nk, v2, 0.05, 100);
    check(top(c) == "Lys-N", "with R = 0 at the N end, Lys-N and not LysargiNase is called");
  }

  // ---- a v2 table's report: the timsTOF rule withholds the call (no timsTOF call since 1.21), and the rows of
  // the removed detection, flank2 and calibration state them off
  {
    const D::TerminusCounter tc = counterOf(generate(v2, "Trypsin", &detectionOf(v2, "timstof")->c, 0.05, 1500));
    D::RunMeta meta;
    meta.instrument_name = "timsTOF Pro";
    check(D::instrumentClass(meta) == "timstof", "instrument class: timsTOF");
    D::DigestSettings s;
    const auto rows = D::digestRows(tc, v2, meta, s);
    check(value(rows, "call", "reason") == "timstof" && value(rows, "nocall", "timstof") == "yes", "timsTOF: withheld");
    check(value(rows, "meta", "instrument_class") == "timstof" && value(rows, "run", "models_version") == "v2" &&
              value(rows, "run", "detection") == "none" && value(rows, "run", "flank2") == "off" &&
              value(rows, "run", "min_confidence") == "0" && value(rows, "run", "calibration") == "-" &&
              value(rows, "call", "flank2_used") == "no" && value(rows, "call", "timstof_call") == "no",
          "v2 table: meta.instrument_class, the v2 run rows and the call rows (detection, flank2, calibration off)");
    check(!has(rows, "count", "flank2_n") && !has(rows, "call", "p_correct") && !has(rows, "nocall", "low_confidence"),
          "v2 table: no flank2_n, p_correct or low_confidence row");
    D::RunMeta orbi;
    orbi.instrument_model = "Orbitrap Exploris 480";
    check(D::instrumentClass(orbi) == "orbitrap_hcd", "instrument class: Orbitrap");
    check(D::instrumentClass(D::RunMeta()) == "other", "instrument class: nothing known is other");
    // The class follows the MS2 analyzer and fragmentation, not the name.
    D::RunMeta ltq;  // the LTQ Orbitrap XL fixture: ion-trap CID MS2
    ltq.instrument_model = "LTQ Orbitrap XL";
    for (int i = 0; i < 10; ++i) D::addFragmentation(ltq, D::Fragmentation::RESONANCE, "ITMS + c NSI d Full ms2 445.12@cid35.00 [110.00-905.00]");
    check(ltq.ms2_resonance == 10 && ltq.ms2_itms == 10 && D::instrumentClass(ltq) == "other",
          "instrument class: LTQ Orbitrap XL with ion-trap CID MS2 is other");
    D::RunMeta ltq_cid_nofilter;
    ltq_cid_nofilter.instrument_model = "LTQ Orbitrap XL";
    for (int i = 0; i < 10; ++i) D::addFragmentation(ltq_cid_nofilter, D::Fragmentation::RESONANCE, "");
    check(D::instrumentClass(ltq_cid_nofilter) == "other", "instrument class: Orbitrap-family name, resonance CID: other");
    D::RunMeta ltq_hcd;
    ltq_hcd.instrument_model = "LTQ Orbitrap Velos";
    for (int i = 0; i < 10; ++i) D::addFragmentation(ltq_hcd, D::Fragmentation::UNKNOWN, "FTMS + p NSI d Full ms2 445.12@hcd35.00 [110.00-905.00]");
    check(ltq_hcd.ms2_beam == 10 && ltq_hcd.ms2_ftms == 10 && D::instrumentClass(ltq_hcd) == "orbitrap_hcd",
          "instrument class: Velos HCD read in the Orbitrap (from the filter string) is orbitrap_hcd");
    D::RunMeta fusion_it;
    fusion_it.instrument_model = "Orbitrap Fusion Lumos";
    for (int i = 0; i < 10; ++i) D::addFragmentation(fusion_it, D::Fragmentation::BEAM, "ITMS + c NSI r d Full ms2 445.12@hcd30.00 [110.00-905.00]");
    check(D::instrumentClass(fusion_it) == "other", "instrument class: HCD read in the ion trap is other");
    D::RunMeta velos_none;
    velos_none.instrument_model = "LTQ Orbitrap Velos";
    check(D::instrumentClass(velos_none) == "other", "instrument class: a hybrid name without activation is other");
    D::RunMeta qe_none;
    qe_none.instrument_model = "Q Exactive HF";
    check(D::instrumentClass(qe_none) == "orbitrap_hcd", "instrument class: an HCD-only family without activation");
    D::RunMeta an;
    an.analyzer_orbitrap = true;
    check(D::instrumentClass(an) == "orbitrap_hcd", "instrument class: an Orbitrap-only header");
    an.analyzer_iontrap = true;
    check(D::instrumentClass(an) == "other", "instrument class: Orbitrap and ion trap, no activation: other");
    D::RunMeta mixed;
    mixed.instrument_model = "Orbitrap Elite";
    for (int i = 0; i < 6; ++i) D::addFragmentation(mixed, D::Fragmentation::BEAM, "");
    for (int i = 0; i < 4; ++i) D::addFragmentation(mixed, D::Fragmentation::RESONANCE, "");
    check(D::instrumentClass(mixed) == "orbitrap_hcd", "instrument class: mostly HCD is orbitrap_hcd");
    check(D::fragmentationFromFilter("FTMS + p NSI sa Full ms2 600.0@etd50.00@hcd20.00 [..]") == D::Fragmentation::BEAM &&
              D::fragmentationFromFilter("ITMS + c ESI d w Full ms2 600.0@pqd35.00 [..]") == D::Fragmentation::RESONANCE &&
              D::fragmentationFromFilter("FTMS + p NSI Full ms [350.0-1800.0]") == D::Fragmentation::UNKNOWN,
          "fragmentation from filter strings");
  }

  if (failures) std::cerr << failures << " failure(s)\n";
  else std::cout << "digest_v2_test: all checks passed\n";
  return failures ? 1 : 0;
}
