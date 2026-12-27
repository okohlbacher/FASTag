// See SpeciesCall.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "SpeciesCall.h"

#include "TaxStats.h"

#include <OpenMS/DATASTRUCTURES/StringUtils.h>

#include <boost/math/special_functions/gamma.hpp>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <numeric>
#include <utility>

namespace FASTag::SpeciesCall
{
  namespace
  {
    bool parseDouble(const std::string& s, double& v)
    {
      if (s.empty()) return false;
      char* end = nullptr;
      errno = 0;
      v = std::strtod(s.c_str(), &end);
      return errno == 0 && end == s.c_str() + s.size() && std::isfinite(v);
    }
    bool parseUInt(const std::string& s, uint64_t& v)
    {
      if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) return false;
      char* end = nullptr;
      errno = 0;
      v = std::strtoull(s.c_str(), &end, 10);
      return errno == 0 && end == s.c_str() + s.size();
    }
  }

  bool loadParams(const std::string& path, Params& out, std::string* err)
  {
    const auto fail = [&](const std::string& why) {
      if (err) *err = path + ": " + why;
      return false;
    };
    std::ifstream in(path.c_str());
    if (!in) return fail("cannot open the -species_call parameter file");
    std::map<std::string, std::string> kv;
    std::string line;
    int ln = 0;
    while (std::getline(in, line))
    {
      ++ln;
      const std::string t = OpenMS::StringUtils::trimmed(line);
      if (t.empty() || t[0] == '#') continue;
      const auto tab = t.find('\t');
      if (tab == std::string::npos) return fail("line " + std::to_string(ln) + " is not key<TAB>value");
      const std::string key = OpenMS::StringUtils::trimmed(t.substr(0, tab));
      const std::string val = OpenMS::StringUtils::trimmed(t.substr(tab + 1));
      if (key != "alpha" && key != "tau" && key != "n_min" && key != "decoys" && key != "version"
          && key != "training_sha256" && key != "reagent_n_min")
        return fail("unknown key '" + key + "' (line " + std::to_string(ln) + ")");
      if (kv.count(key)) return fail("duplicate key '" + key + "'");
      kv[key] = val;
    }
    Params p;
    for (const char* need : {"alpha", "tau", "n_min"})
      if (!kv.count(need)) return fail(std::string("missing key '") + need + "'");
    if (!parseDouble(kv["alpha"], p.alpha) || !(p.alpha > 0.0 && p.alpha <= 1.0))
      return fail("alpha must be a number in (0, 1], not '" + kv["alpha"] + "'");
    if (!parseDouble(kv["tau"], p.tau) || !(p.tau >= 0.0 && p.tau <= 1.0))
      return fail("tau must be a number in [0, 1], not '" + kv["tau"] + "'");
    if (!parseUInt(kv["n_min"], p.n_min) || p.n_min < 1)
      return fail("n_min must be an integer >= 1, not '" + kv["n_min"] + "'");
    if (kv.count("decoys"))
    {
      uint64_t d = 0;
      if (!parseUInt(kv["decoys"], d) || d > 1000)
        return fail("decoys must be an integer in [0, 1000], not '" + kv["decoys"] + "'");
      p.decoys = static_cast<int>(d);
    }
    // reagent_n_min (-species_reagents, removed in 1.14) is accepted and ignored.
    if (kv.count("version")) p.version = kv["version"];
    if (kv.count("training_sha256")) p.training_sha256 = kv["training_sha256"];
    out = p;
    return true;
  }

  const char* callName(Call c)
  {
    switch (c)
    {
      case Call::PRESENT: return "present";
      case Call::NO_CALL: return "no_call";
      case Call::NOT_DETECTED: return "not_detected";
    }
    return "not_detected";
  }

  double poissonUpperTail(uint64_t o, double lambda)
  {
    if (o == 0) return 1.0;
    if (!(lambda > 0.0)) return 0.0;
    // P(X >= o) = P(o, lambda), the regularised lower incomplete gamma; Boost
    // computes the small tail directly, without 1 - cdf cancellation.
    return boost::math::gamma_p(static_cast<double>(o), lambda);
  }

  double randomExpected(uint64_t decoy_spectra, int decoys, uint64_t n_trials)
  {
    const double D = static_cast<double>(std::max(1, decoys));
    const double N = static_cast<double>(std::max<uint64_t>(1, n_trials));
    const double r = (static_cast<double>(decoy_spectra) + 0.5) / (D * N);
    return r * N;
  }

  std::vector<GenusStat> callGenera(const std::vector<GenusInput>& genera,
                                    const std::vector<Pattern>& patterns,
                                    const RunInput& run, const Params& params)
  {
    const std::size_t n = genera.size();
    std::vector<GenusStat> st(n);
    if (n == 0) return st;

    std::size_t m = 0;  // tested genera: the Bonferroni factor
    for (std::size_t i = 0; i < n; ++i)
    {
      GenusStat& s = st[i];
      s.taxid = genera[i].taxid;
      s.observed = genera[i].observed;
      s.decoy_spectra = genera[i].decoy_spectra;
      s.random_expected = randomExpected(s.decoy_spectra, run.decoys, run.n_trials);
      s.tested = s.observed >= Taxonomy::OBSERVED_FLOOR;
      if (s.tested) ++m;
    }
    const double md = static_cast<double>(std::max<std::size_t>(1, m));
    // Descending observed count, ties by taxid: a genus is tested on what
    // the present genera above it leave over.
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
      if (st[a].observed != st[b].observed) return st[a].observed > st[b].observed;
      return st[a].taxid < st[b].taxid;
    });

    const double units = static_cast<double>(std::max<uint64_t>(1, run.n_units));
    const double trials = static_cast<double>(std::max<uint64_t>(1, run.n_trials));
    std::vector<char> alive(patterns.size(), 1);  // spectra no present genus explains yet
    std::vector<char> present(n, 0);
    uint64_t explained = 0;
    for (std::size_t g : order)
    {
      GenusStat& s = st[g];
      uint64_t e = 0;
      for (std::size_t k = 0; k < patterns.size(); ++k)
        if (alive[k] && std::binary_search(patterns[k].first.begin(), patterns[k].first.end(), g))
          e += patterns[k].second;
      // The random part only acts on the spectra still unexplained.
      const double open = run.n_trials > explained ? static_cast<double>(run.n_trials - explained) : 0.0;
      const double lam = s.random_expected * open / trials;
      s.exclusive = e;
      s.spill = s.observed > e ? static_cast<double>(s.observed - e) : 0.0;
      s.expected = s.spill + lam;
      s.pvalue = poissonUpperTail(e, lam);
      s.qvalue = s.tested ? std::min(1.0, s.pvalue * md) : 1.0;
      s.qvalue_random = s.tested ? std::min(1.0, poissonUpperTail(s.observed, s.random_expected) * md) : 1.0;
      s.share = static_cast<double>(e) / units;
      if (!(s.tested && s.qvalue <= params.alpha && s.share >= params.tau && e >= params.n_min)) continue;
      present[g] = 1;
      explained += e;
      for (std::size_t k = 0; k < patterns.size(); ++k)
        if (alive[k] && std::binary_search(patterns[k].first.begin(), patterns[k].first.end(), g)) alive[k] = 0;
    }

    // A genus called early can lose its support to genera called after it
    // (two present genera that each share other spectra with it). Recheck
    // every present genus against all the others, weakest first, until the
    // set holds; a genus that fails becomes a near_neighbour. Its random
    // part acts on the spectra no other present genus explains.
    for (bool changed = true; changed;)
    {
      changed = false;
      for (auto it = order.rbegin(); it != order.rend() && !changed; ++it)
      {
        const std::size_t g = *it;
        if (!present[g]) continue;
        uint64_t e = 0, others = 0;
        for (const Pattern& pt : patterns)
        {
          bool shared = false;
          for (std::size_t h : pt.first) shared = shared || (h != g && present[h]);
          if (shared) others += pt.second;
          else if (std::binary_search(pt.first.begin(), pt.first.end(), g)) e += pt.second;
        }
        GenusStat& s = st[g];
        if (e == s.exclusive) continue;
        const double lam = s.random_expected * (run.n_trials > others ? static_cast<double>(run.n_trials - others) : 0.0) / trials;
        const double q = std::min(1.0, poissonUpperTail(e, lam) * md);
        if (q <= params.alpha && static_cast<double>(e) / units >= params.tau && e >= params.n_min) continue;
        present[g] = 0;
        changed = true;
        s.exclusive = e;
        s.spill = static_cast<double>(s.observed - e);
        s.expected = s.spill + lam;
        s.pvalue = poissonUpperTail(e, lam);
        s.qvalue = q;
        s.share = static_cast<double>(e) / units;
      }
    }

    for (std::size_t i = 0; i < n; ++i)
    {
      GenusStat& s = st[i];
      s.lod = -1.0;
      if (run.low_resolution) { s.call = Call::NO_CALL; s.reason = "low_resolution"; continue; }
      if (run.n_units < run.min_units) { s.call = Call::NO_CALL; s.reason = "few_spectra"; continue; }
      if (present[i]) { s.call = Call::PRESENT; s.reason = "pass"; continue; }
      // Seen in many spectra, but not enough of its own (too few, too small
      // a share, or not significant): it cannot be told from a present relative.
      if (s.tested && s.spill > 0.0 && s.qvalue_random <= params.alpha)
      {
        s.call = Call::NO_CALL;
        s.reason = "near_neighbour";
        continue;
      }
      s.call = Call::NOT_DETECTED;
      if (!s.tested || s.qvalue > params.alpha) s.reason = "not_significant";
      else if (!(s.share >= params.tau)) s.reason = "low_share";
      else s.reason = "few_genus_spectra";

      // Detection limit: the smallest exclusive count that would have been
      // significant against this genus's random part (Bonferroni over the
      // tested genera), and that also meets the n_min, floor and tau rules,
      // as a share of the run's units. Above 1 means the genus could not
      // have been detected in this run at all.
      const double thr = params.alpha / (md + (s.tested ? 0.0 : 1.0));
      const double lam = s.expected - s.spill;
      uint64_t lo = 0, hi = std::max<uint64_t>(1, static_cast<uint64_t>(std::ceil(lam)));
      while (poissonUpperTail(hi, lam) > thr && hi < (uint64_t(1) << 50)) hi *= 2;
      // invariant: tail(lo) > thr >= tail(hi)
      while (hi - lo > 1)
      {
        const uint64_t mid = lo + (hi - lo) / 2;
        if (poissonUpperTail(mid, lam) > thr) lo = mid; else hi = mid;
      }
      const uint64_t by_tau = static_cast<uint64_t>(std::ceil(params.tau * static_cast<double>(run.n_units) - 1e-9));
      const uint64_t o_lod = std::max<uint64_t>({hi, params.n_min, Taxonomy::OBSERVED_FLOOR, by_tau});
      if (run.n_units > 0) s.lod = static_cast<double>(o_lod) / static_cast<double>(run.n_units);
    }
    return st;
  }
}
