// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "FASTagger.h"
#include "TmtPseudoFilter.h"
#include "AveragineDeisotoper.h"
#include "PeakGrid.h"

#include <OpenMS/CHEMISTRY/EmpiricalFormula.h>
#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>
#include <OpenMS/CONCEPT/Constants.h>

#include <boost/math/distributions/hypergeometric.hpp>

#include <algorithm>
#include <iterator>
#include <limits>
#include <string_view>
#include <cassert>
#include <cmath>
#include <numeric>
#include <map>
#include <set>
#include <tuple>
#include <random>
#include <utility>
#include <stdexcept>

using namespace OpenMS;

namespace FASTag
{
  /// Peak ceiling used when max_peak_count is 0. Tables and prepare() must agree:
  /// intensityP() returns 1.0 above the table extent, silently disabling the
  /// intensity subscore rather than erroring.
  static constexpr size_t PEAK_CEILING = 1024;

  /// Width of the selection window in Da. Fixed rather than exposed: it only
  /// sets the granularity at which the quota is applied, and the quota itself is
  /// the knob worth turning.
  static constexpr double PEAK_WINDOW_MZ = 100.0;

  /// Cap on spellings emitted for one gap, admitted in pair-mass order. Up to
  /// ~0.02 Da a window holds at most 7 spellings, so the cap never binds; from
  /// ~0.05 Da (0.3 Da ion-trap settings, high-m/z 2+ fragments) a few windows
  /// (S+R, T+R) hold 10 and lose their heaviest compositions. It stops a wide
  /// tolerance from turning one path into hundreds of rows. Param::gap_groups
  /// lets the last admitted isobaric group exceed it (forGapSpellingsFrom()).
  static constexpr int MAX_GAP_SPELLINGS = 8;

  /// Pairs closer than this (Da) are one isobaric group (AD and GE, SL and VT,
  /// 13 such groups over the base residues). Distinct base compositions are
  /// >= 3.4 mDa apart, so the groups are exact.
  static constexpr double ISOBARIC_DA = 1e-6;

  /// Peaks above precursor mass + proton + this (Da) are dropped.
  static constexpr double PRECURSOR_TOL = 1.5;

  /// c/z only: how far above a charge-reduced precursor species (in Da,
  /// neutral) its isotope and hydrogen-transfer forms reach.
  static constexpr double ETD_REDUCED_ABOVE = 3.0;

  /// Highest fragment charge the deisotoper tries.
  static constexpr int DEISOTOPE_MAX_CHARGE = 3;
  /// The deisotoper's intensity floor (OpenMS ThresholdMower's 0.05), applied
  /// relative to the base peak below DEISOTOPE_MOWER_REF -- see prepare().
  static constexpr double DEISOTOPE_MOWER = 0.05;
  static constexpr double DEISOTOPE_MOWER_REF = 1e6;

  /// The m/z-fidelity null is Monte Carlo: this many samples per peak count,
  /// from a fixed seed so every run scores identically.
  static constexpr unsigned MZ_NULL_SEED = 20080717u;
  static constexpr int MZ_NULL_SAMPLES = 10000;

  // There is deliberately no minimum-flank rule for gaps (ordinary residues
  // required on both sides of one). In development measurements against
  // database-search ground truth at tag_length 6, the number of spectra gaining
  // a correctly placed tag fell monotonically with the flank required, at no
  // better rescue-to-loss ratio, and the contiguous tags an unconstrained gap
  // evicts through the per-spectrum cap were far less often correct than the
  // gapped ones replacing them.
  //
  // The constraint that matters already exists: a gap spends 2 of tag_length's
  // residue budget, so a longer tag necessarily observes more of what it spells.
  // A short tag_length with gaps gives a high inferred fraction; that is the
  // caller's trade.

  /// The residue and pair tables the graph walks, built once per run from the
  /// active modifications. Held by Tables and passed read-only into the tagger.
  ///
  /// With no modifications this is the canonical "Natural19WithoutI" set (I
  /// and L are isobaric, so a spectrum cannot tell them apart and enumerating
  /// both would only double the output), mass-sorted so the DFS emits
  /// deterministically. Fixed mods shift a residue's mass;
  /// variable mods append a modified alternative.
  struct Alphabet
  {
    struct Res { char base; double mass; std::string mod; };  ///< mod "" = unmodified
    struct Pair { double mass; uint8_t a, b; };

    std::vector<Res>  res;    ///< base residues first (mass-sorted), variables after
    std::vector<Pair> pairs;  ///< two-residue sums over the BASE residues only
    uint8_t           n_base = 0;
    /// pairs ascend by mass. The isobaric reordering below can leave a
    /// last-bit inversion, where std::lower_bound's position is the library's
    /// own; buildGraph() then searches as before instead of moving a cursor.
    bool              pairs_sorted = true;

    explicit Alphabet(const std::vector<ModSpec>& mods)
    {
      // Base residues, with fixed-mod mass shifts folded in.
      for (const Residue* r : ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
      {
        char c = r->getOneLetterCode()[0];
        double m = r->getMonoWeight(Residue::Internal);
        for (const ModSpec& mod : mods)
          if (!mod.variable && mod.residue == c) m += mod.delta;
        res.push_back({c, m, ""});
      }
      // Mass-sorted keeps the graph edges ordered (deterministic emission).
      std::sort(res.begin(), res.end(), [](const Res& a, const Res& b) { return a.mass < b.mass; });
      n_base = static_cast<uint8_t>(res.size());

      // Pairs over the base residues only. Gaps already assert a lot; letting a
      // variable-modified residue also be an unobserved gap member would multiply
      // that uncertainty for little gain, so modified residues take ordinary
      // edges only. 190 pairs over 19 residues; three-residue sums are omitted
      // for the same reason DirecTag omits them (they match a random difference
      // 40-60% of the time, asserting almost nothing).
      for (uint8_t i = 0; i < n_base; ++i)
        for (uint8_t j = i; j < n_base; ++j)
          pairs.push_back({res[i].mass + res[j].mass, i, j});
      std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.mass < y.mass; });

      // Isobaric pairs -- AD and GE, AV and GL, SL and VT, 13 such groups over
      // the base residues -- must keep one order wherever this runs: emit()
      // admits pairs in this order under MAX_GAP_SPELLINGS, so the order
      // decides which spelling a full budget drops (unless Param::gap_groups
      // keeps the group whole). Their computed masses tie
      // or differ in the last bit, and which one depends on the process:
      // OpenMS's EmpiricalFormula sums its elements in Element* order, i.e. in
      // heap-address order, which Windows randomises per process. A tie then
      // falls to std::sort's unspecified order. So within each run of pairs
      // closer than ISOBARIC_DA, order by spelling instead of by those bits.
      // Distinct base compositions are >= 3.4 mDa apart, so the runs are exact.
      for (auto first = pairs.begin(); first != pairs.end();)
      {
        auto last = first + 1;
        while (last != pairs.end() && last->mass - (last - 1)->mass < ISOBARIC_DA) ++last;
        std::sort(first, last, [this](const Pair& x, const Pair& y) {
          return std::make_pair(res[x.a].base, res[x.b].base) < std::make_pair(res[y.a].base, res[y.b].base);
        });
        first = last;
      }
      pairs_sorted = std::is_sorted(pairs.begin(), pairs.end(),
                                    [](const Pair& x, const Pair& y) { return x.mass < y.mass; });

      // Variable mods: one appended entry per (mod, matching base residue),
      // carrying base_mass + delta and the mod name for inline annotation.
      // Appended after the base set so pair indices (which reference base
      // residues) stay valid. Deterministic order: input mod order, then residue.
      for (const ModSpec& mod : mods)
      {
        if (!mod.variable) continue;
        for (uint8_t i = 0; i < n_base; ++i)
          if (res[i].base == mod.residue)
            res.push_back({mod.residue, res[i].mass + mod.delta, mod.name});
      }
    }
  };

  namespace
  {
    /// One traversal step: an ordinary edge carries one residue, a gap edge
    /// carries a two-residue sum whose split is not observed.
    struct Step
    {
      uint16_t pair = 0;   ///< index into Alphabet::pairs when gap
      uint8_t  res = 0;    ///< index into Alphabet::res otherwise
      bool     gap = false;
      bool     swap = false;  ///< gap only: which arrangement of the pair to spell
    };

    inline double stepMass(const Alphabet& A, const Step& st)
    {
      return st.gap ? A.pairs[st.pair].mass : A.res[st.res].mass;
    }

    inline int stepResidues(const Step& st) { return st.gap ? 2 : 1; }

    /// Append one residue's spelling: base letter, plus [ModName] if modified.
    inline void spellRes(std::string& out, const Alphabet::Res& r)
    {
      out.push_back(r.base);
      if (!r.mod.empty()) { out.push_back('['); out.append(r.mod); out.push_back(']'); }
    }

    /// Spell a path N->C.
    ///
    /// Traversal runs low->high m/z, which is C->N under the y assumption, so the
    /// path is walked backwards. That reversal is real and matters for ordinary
    /// steps. A gap's two residues are never observed separately, so they have no
    /// order to preserve -- emit() spells both arrangements instead of guessing.
    /// Gap members are base residues (pairs are built over base residues only),
    /// so they never carry a bracket.
    std::string spell(const Alphabet& A, const std::vector<Step>& path)
    {
      std::string out;
      for (int i = static_cast<int>(path.size()) - 1; i >= 0; --i)
      {
        const Step& st = path[static_cast<size_t>(i)];
        if (!st.gap) { spellRes(out, A.res[st.res]); continue; }
        const auto& pe = A.pairs[st.pair];
        out.push_back(A.res[st.swap ? pe.a : pe.b].base);
        out.push_back(A.res[st.swap ? pe.b : pe.a].base);
      }
      return out;
    }

    const double WATER = EmpiricalFormula("H2O").getMonoWeight();
    const double PROTON = Constants::PROTON_MASS_U;

    inline double tolAt(const Param& p, double mz)
    {
      return p.tol_ppm ? mz * p.frag_tol * 1e-6 : p.frag_tol;
    }

    /// The m/z windows the ETD precursor filter drops (c/z only): around the
    /// unreacted precursor and each charge-reduced species of a charge-c
    /// precursor of neutral mass M, (M + c*p)/(c - k) for k = 0 .. c-1, from
    /// one hydrogen below to 3 Da above (isotopes and hydrogen transfer), in
    /// neutral mass, each widened by the fragment tolerance.
    void etdPrecursorWindows(double M, int charge, const Param& p, std::vector<std::pair<double, double>>& out)
    {
      out.clear();
      const double H_MASS = EmpiricalFormula("H").getMonoWeight();
      for (int k = 0; k < charge; ++k)
      {
        const int zr = charge - k;
        const double cr = (M + charge * PROTON) / zr;
        out.emplace_back(cr - H_MASS / zr - tolAt(p, cr), cr + ETD_REDUCED_ABOVE / zr + tolAt(p, cr));
      }
    }

    inline bool inWindows(const std::vector<std::pair<double, double>>& w, double mz)
    {
      for (const auto& lo_hi : w)
        if (mz >= lo_hi.first && mz <= lo_hi.second) return true;
      return false;
    }

    inline double safeLog(double v) { return std::log(std::max(v, 1e-300)); }

    /// Combine independent-ish p-values by Fisher's method.
    ///
    /// The three subscores are computed from the same peaks and are therefore not
    /// independent, so the chi-square tail is optimistic. That is inherited from
    /// DirecTag and is why the result is reported as an E-value for ranking rather
    /// than as a calibrated probability.
    ///
    /// The tail is closed-form: for 2k degrees of freedom, integer k, it is
    /// exp(-t) * sum_{i<k} t^i / i! with t = x/2 -- the finite sum Boost's
    /// gamma_q itself evaluates for integer shape once t >= k-1, in the same
    /// operation order, but in double rather than Boost's long double (~25x
    /// slower on x86-64). It differs by at most 4.4e-16 relative, below the
    /// printed precision. exp(-t) underflows only for a p-value product below
    /// ~1e-323, far under what the subscores' floors allow.
    /// fisher()'s tail from x = -2 * (sum of the floored logs).
    double fisherTail(double x, int k)
    {
      if (x <= 0) return 1.0;
      const double t = x / 2;
      double term = std::exp(-t), sum = term;
      for (int i = 1; i < k; ++i) { term /= i; term *= t; sum += term; }
      return std::min(sum, 1.0);
    }

    double fisher(double p1, double p2, double p3, int k)
    {
      return fisherTail(-2.0 * (safeLog(p1) + safeLog(p2) + (k == 3 ? safeLog(p3) : 0.0)), k);
    }
  }

  // ---------------------------------------------------------------- Tables

  // A gap spends one fewer peak than it spells residues, so the realised peak
  // count runs from tag_length + 1 - max_gaps upward. The tables must start
  // there: intensityP() returns 1.0 outside its range and mzFidelityP() clamps
  // to the nearest built k, so a gapped tag below the table would silently lose
  // one subscore and read the wrong null for another.
  Tables::Tables(const Param& p)
    : k_min_(std::max(2, p.tag_length + 1 - std::max(0, effectiveGaps(p)))),
      k_max_(std::max(2, p.tag_length + 1 + 2 * std::max(0, p.max_extension))),
      n_max_(p.max_peak_count > 0 ? p.max_peak_count : PEAK_CEILING),
      alpha_(std::make_shared<const Alphabet>(p.mods)),
      compl_(ComplementSpec::fromParam(p))
  {
    ranksum_.resize(static_cast<size_t>(k_max_ - k_min_ + 1));
    for (int k = k_min_; k <= k_max_; ++k)
      ranksum_[static_cast<size_t>(k - k_min_)] = ranksumCdfs(k, static_cast<int>(n_max_));

    // The m/z-fidelity null has no closed form: it is the distribution of the
    // sum of squared deviations of k uniform errors about their own mean.
    // Sampled, with an explicit seed -- DirecTag leaves this unseeded, so two of
    // its runs disagree with each other.
    //
    // Sampled in UNITS OF THE TOLERANCE, on [-1, 1], and each observed
    // deviation is divided by the tolerance at its own peak before lookup
    // (scorePath), so one null is valid at every m/z and in both tolerance
    // units. (Sampling on [-frag_tol, frag_tol] would, in ppm,
    // span +-20 Da against observed deviations of ~1e-4 Da, pinning every tag
    // to the null's floor.)
    mz_null_.resize(static_cast<size_t>(k_max_ - k_min_ + 1));
    for (int k = k_min_; k <= k_max_; ++k)
    {
      std::mt19937 rng(MZ_NULL_SEED + static_cast<unsigned>(k) * 2654435761u);
      std::uniform_real_distribution<double> err(-1.0, 1.0);
      auto& v = mz_null_[static_cast<size_t>(k - k_min_)];
      v.reserve(static_cast<size_t>(MZ_NULL_SAMPLES));
      std::vector<double> e(static_cast<size_t>(k));
      for (int s = 0; s < MZ_NULL_SAMPLES; ++s)
      {
        double mean = 0;
        for (int i = 0; i < k; ++i) { e[i] = err(rng); mean += e[i]; }
        mean /= k;
        double sse = 0;
        for (int i = 0; i < k; ++i) { const double d = e[i] - mean; sse += d * d; }
        v.push_back(sse);
      }
      std::sort(v.begin(), v.end());
    }

    // The lookup index and the log table of the m/z-fidelity null. The table
    // holds std::log as evaluated here, at construction; scoring takes the
    // same log at the point of use. The two agree under the default
    // round-to-nearest mode, which FASTag never changes; a library caller that
    // tags under another rounding mode than it built Tables under may see the
    // last bit of an E-value differ.
    constexpr size_t MZ_BUCKETS = 4096;
    mz_index_.resize(mz_null_.size());
    mz_logp_.resize(mz_null_.size());
    for (size_t ki = 0; ki < mz_null_.size(); ++ki)
    {
      const auto& v = mz_null_[ki];
      MzIndex& ix = mz_index_[ki];
      ix.lo = v.front();
      const double w = (v.back() - v.front()) / MZ_BUCKETS;
      ix.inv_w = w > 0 ? 1.0 / w : 0.0;
      ix.edge.resize(MZ_BUCKETS + 1);
      ix.start.resize(MZ_BUCKETS + 1);
      ix.edge[0] = v.front();
      for (size_t b = 1; b < MZ_BUCKETS; ++b) ix.edge[b] = std::max(ix.edge[b - 1], v.front() + static_cast<double>(b) * w);
      ix.edge[MZ_BUCKETS] = std::numeric_limits<double>::infinity();
      for (size_t b = 0; b <= MZ_BUCKETS; ++b)
        ix.start[b] = static_cast<uint32_t>(std::lower_bound(v.begin(), v.end(), ix.edge[b]) - v.begin());
      auto& lp = mz_logp_[ki];
      lp.resize(v.size() + 1);
      for (size_t r = 0; r <= v.size(); ++r)
        lp[r] = std::log(std::max(std::max(1.0 / v.size(), static_cast<double>(r) / v.size()), 1e-300));
    }
  }

  size_t Tables::mzRank(size_t ki, double sse) const
  {
    const auto& v = mz_null_[ki];
    const MzIndex& ix = mz_index_[ki];
    // edge[b] <= sse < edge[b + 1]: samples before start[b] are below sse,
    // samples from start[b + 1] on are above it, so std::upper_bound over the
    // bucket alone gives its position in the whole table.
    if (!(sse >= ix.edge[0])) return 0;   // below the smallest sample
    const size_t B = ix.edge.size() - 1;
    const double f = (sse - ix.lo) * ix.inv_w;
    size_t b = f < static_cast<double>(B) ? static_cast<size_t>(f) : B - 1;
    while (b > 0 && sse < ix.edge[b]) --b;
    while (sse >= ix.edge[b + 1]) ++b;
    return static_cast<size_t>(std::upper_bound(v.begin() + ix.start[b], v.begin() + ix.start[b + 1], sse) - v.begin());
  }

  double Tables::mzFidelityLogP(int tag_peaks, double sse) const
  {
    const int k = std::min(std::max(tag_peaks, k_min_), k_max_);
    if (!std::isfinite(sse)) return std::log(std::max(1.0, 1e-300));
    return mz_logp_[static_cast<size_t>(k - k_min_)][mzRank(static_cast<size_t>(k - k_min_), sse)];
  }

  double Tables::intensityP(int tag_peaks, int npeaks, int ranksum) const
  {
    if (tag_peaks < k_min_ || tag_peaks > k_max_) return 1.0;
    if (npeaks < 0 || static_cast<size_t>(npeaks) > n_max_) return 1.0;
    const auto& c = ranksum_[static_cast<size_t>(tag_peaks - k_min_)][static_cast<size_t>(npeaks)];
    if (c.empty()) return 1.0;
    if (ranksum < 0) return 0.0;
    if (static_cast<size_t>(ranksum) >= c.size()) return 1.0;
    return c[static_cast<size_t>(ranksum)];
  }

  double Tables::mzFidelityP(int tag_peaks, double sse) const
  {
    const int k = std::min(std::max(tag_peaks, k_min_), k_max_);
    const auto& v = mz_null_[static_cast<size_t>(k - k_min_)];
    if (!std::isfinite(sse)) return 1.0;   // a non-finite SSE is not evidence
    // upper_bound, not lower_bound: the claim is P(SSE <= observed), and
    // lower_bound counts only the samples strictly below it.
    const size_t r = mzRank(static_cast<size_t>(k - k_min_), sse);
    return std::max(1.0 / v.size(), static_cast<double>(r) / v.size());
  }

  // ------------------------------------------------------------- internals

  namespace
  {
    /// Preprocessed spectrum: peaks sorted by m/z with intensity ranks and
    /// per-charge complement flags.
    struct Prepared
    {
      MSSpectrum spec;                 ///< filtered, m/z sorted
      std::vector<int> rank;           ///< 1 = most intense
      std::vector<uint8_t> has_compl;  ///< bit z-1 set if a complement exists at charge z
      double precursor_mass = 0;
      int prec_charge = 2;             ///< as tagged (<= 0 already defaulted to 2)
      int n_frag_charges = 1;
      std::vector<int> n_with_compl;   ///< indexed by fragment charge
      /// Nearest-peak index over spec, for complements and buildGraph. Points at
      /// prepare()'s per-thread grid, so valid until the next prepare() on this
      /// thread -- tagSpectrum holds one Prepared at a time.
      const PeakGrid* grid = nullptr;
    };

    Prepared prepare(const MSSpectrum& in, double precursor_mz, int charge, const Param& p,
                     const ComplementSpec& cs)
    {
      Prepared s;
      s.precursor_mass = precursor_mz * charge - charge * PROTON;
      s.prec_charge = charge;
      // +2 fragments are only sought from precursors of charge >= 3, as DirecTag
      // (Tabb et al. 2008) specifies.
      // Capped at 8: has_compl is a uint8_t bitmask, so bit z-1 for z > 8 is
      // silently lost, and 1u << (z-1) is undefined well before that. Fragment
      // charges above 8 are not a real regime for peptide MS/MS, so bound it
      // rather than widen the mask.
      s.n_frag_charges = std::min(8, std::max(1, charge - 1));

      // Drop everything above the precursor, then keep the n most intense.
      //
      // NOT OpenMS::NLargest, deliberately: it sorts by intensity with an
      // unstable sort and no secondary key. Peaks carry integer detector
      // counts, so ties at the cut are common (23% of timsTOF spectra at 100
      // peaks), and which one survives would depend on the standard library.
      // The total order below (intensity desc, m/z desc) makes it reproducible.
      MSSpectrum work;
      work.reserve(in.size());
      const double max_mz = s.precursor_mass + PROTON + PRECURSOR_TOL;
      // c/z (electron activation, #15 phase B): the unreacted precursor and
      // its charge-reduced species carry no sequence; they are dropped below.
      const bool etd_filter = p.ion_pair.kind == IonSeries::Series::CZ;
      static thread_local std::vector<std::pair<double, double>> etd_windows;
      if (etd_filter) etdPrecursorWindows(s.precursor_mass, charge, p, etd_windows);
      for (const auto& pk : in)
      {
        if (!std::isfinite(pk.getMZ()) || !std::isfinite(pk.getIntensity())) continue;
        if (pk.getIntensity() <= 0 || pk.getMZ() > max_mz) continue;
        if (etd_filter && inWindows(etd_windows, pk.getMZ())) continue;
        work.push_back(pk);
      }

      // Collapse peaks sharing an m/z, keeping the strongest.
      //
      // diaTracer pseudo-spectra can carry many of them. They are
      // indistinguishable to the graph, but each still consumes a slot in the
      // peak budget and shifts every intensity rank, and they let the same tag
      // be enumerated more than once.
      if (!work.empty())
      {
        work.sortByPosition();
        size_t w = 0;   // in place: work[0, w) is the collapsed prefix
        for (size_t i = 0; i < work.size(); ++i)
        {
          if (w > 0 && work[i].getMZ() == work[w - 1].getMZ())
          {
            if (work[i].getIntensity() > work[w - 1].getIntensity()) work[w - 1] = work[i];
          }
          else work[w++] = work[i];
        }
        work.resize(w);
      }

      // Optional: collapse isotope clusters before anything competes for the
      // peak budget.
      //
      // Dense spectra hit the cap, so every isotope peak spends a slot a
      // monoisotopic peak could have had. Moving +2 and +3 fragments onto the
      // +1 scale also puts a whole series into one coordinate system instead of
      // splitting it across the per-charge graphs. Unclustered peaks are kept:
      // a real fragment whose isotopes fell under the noise floor is exactly
      // what a sensitive prefilter must keep. Peak count is left to the cap.
      if (p.deisotope && work.size() > 2)
      {
        // Clamp to what the deisotoper accepts (it throws above 100 ppm or
        // 0.1 Da; 0.3 Da is a normal ion-trap setting). Clamping is the
        // conservative direction: a tighter tolerance collapses FEWER
        // clusters and never merges peaks that are not isotopes, whereas
        // skipping would silently ignore an option the user asked for.
        const double deiso_tol = p.tol_ppm ? std::min(p.frag_tol, 100.0)
                                           : std::min(p.frag_tol, 0.1);
        // OpenMS's Deisotoper::deisotopeWithAveragineModel, ported and bit-identical
        // (AveragineDeisotoper.h): charges 1..max, no peak cap, unclustered peaks
        // kept, 2..10 isotope peaks, monoisotopic peaks moved to charge 1.
        //
        // Its first step drops peaks below an ABSOLUTE 0.05 (ThresholdMower).
        // Everything else here is rank-based, so the cut is relative to the
        // base peak below 1e6 counts (5e-8 of it) and stays 0.05 above, where
        // instrument counts lie. An absolute 0.05 would make the output depend
        // on the intensity scale: a spectrum normalised to base peak 1 would
        // lose every peak under 5% of it, and one scaled by 1e-2 all of them.
        double base_peak = 0;
        for (const auto& pk : work) base_peak = std::max(base_peak, static_cast<double>(pk.getIntensity()));
        const double mower = std::min(DEISOTOPE_MOWER, DEISOTOPE_MOWER * base_peak / DEISOTOPE_MOWER_REF);

        // m/z of the peaks before deisotoping: a peak not among them afterwards
        // was moved to the 1+ scale.
        static thread_local std::vector<double> before;
        before.clear();
        for (const auto& pk : work) before.push_back(pk.getMZ());   // sorted, unique
        deisotopeAveragine(work, deiso_tol, p.tol_ppm, DEISOTOPE_MAX_CHARGE, mower);
        work.sortByPosition();

        // c/z only (issue T25): the precursor cut above ran on the peaks as
        // measured, but a peak the deisotoper moved to the 1+ scale can land
        // above it (a 2+ cluster at m/z m becomes 2m - proton). Such a peak
        // cannot be a fragment of this precursor, so cut again. Unmoved peaks
        // all passed the cut, so only moved ones go, and before the merge
        // below, so none can displace a real neighbour. The b/y path is left
        // as it was: its output is the 1.12 reference.
        if (etd_filter && !work.empty() && work[work.size() - 1].getMZ() > max_mz)
        {
          const auto first_above = std::upper_bound(work.begin(), work.end(), max_mz,
                                                    [](double v, const Peak1D& pk) { return v < pk.getMZ(); });
          work.erase(first_above, work.end());
        }

        // A fragment seen as 1+ AND 2+ (common for precursors of charge >= 3)
        // is two peaks a few ppm apart once the 2+ copy is moved: each path
        // then exists twice, with flanks ~1e-4 Da apart that no exact key
        // collapses, doubling n_seeds and spending max_tags and peak-budget
        // slots. Merge a moved peak into a neighbour within the
        // deisotoping tolerance, keeping the stronger, as exact duplicates are
        // collapsed above. Two unmoved peaks are never merged.
        // In place: work[0, w) is the merged prefix, last_moved belongs to work[w - 1].
        size_t w = 0;
        bool last_moved = false;
        for (size_t i = 0; i < work.size(); ++i)
        {
          const Peak1D pk = work[i];
          const bool moved = !std::binary_search(before.begin(), before.end(), pk.getMZ());
          if (w > 0)
          {
            Peak1D& last = work[w - 1];
            const double tol = p.tol_ppm ? pk.getMZ() * deiso_tol * 1e-6 : deiso_tol;
            if ((moved || last_moved) && pk.getMZ() - last.getMZ() <= tol)
            {
              if (pk.getIntensity() > last.getIntensity()) last = pk;
              last_moved = last_moved || moved;
              continue;
            }
          }
          work[w++] = pk;
          last_moved = moved;
        }
        work.resize(w);
      }

      // order, keep and kept are scratch reused across spectra (thread_local:
      // each OMP thread prepares its own), so they keep their capacity.
      // 32-bit indices: a spectrum has far fewer than 2^32 peaks.
      static thread_local std::vector<uint32_t> order;
      order.resize(work.size());
      std::iota(order.begin(), order.end(), 0u);
      std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        if (work[a].getIntensity() != work[b].getIntensity())
          return work[a].getIntensity() > work[b].getIntensity();
        return work[a].getMZ() > work[b].getMZ();
      });
      // max_peak_count == 0 means "use the safety ceiling", NOT "unlimited":
      // the rank-sum tables stop at the same ceiling (see PEAK_CEILING).
      const size_t cap = p.max_peak_count > 0 ? p.max_peak_count : PEAK_CEILING;

      // Windowed selection: keep the strongest peaks_per_window peaks in each
      // PEAK_WINDOW_MZ-wide slice, instead of the strongest N overall.
      //
      // A global top-N is a fixed budget, and the right budget is not a constant:
      // it depends on how many real fragments a spectrum has, which scales with
      // the peptide, and one intense region can spend all of it.
      //
      // A per-window quota scales the effective total with the m/z range the
      // spectrum actually covers, which tracks precursor mass, and it spreads
      // selection across the range so a single dominant region cannot crowd out
      // a whole series. Sparse spectra keep everything they have.
      //
      // order is sorted by (intensity desc, m/z desc), so walking it in order and
      // admitting a peak when its window still has room selects exactly the
      // strongest per window while keeping the existing total order for ranks.
      if (p.peaks_per_window > 0)
      {
        std::map<long, int> used;
        static thread_local std::vector<uint32_t> keep;
        keep.clear();
        keep.reserve(std::min(order.size(), cap));
        for (uint32_t i : order)
        {
          const long w = static_cast<long>(work[i].getMZ() / PEAK_WINDOW_MZ);
          int& n = used[w];
          if (n >= p.peaks_per_window) continue;
          ++n;
          keep.push_back(i);
          if (keep.size() >= cap) break;   // cap remains a hard ceiling
        }
        order.swap(keep);
      }
      else if (order.size() > cap) order.resize(cap);

      // Keep the rank alongside the peak, then restore m/z order: the graph and
      // findNearest both need a sorted spectrum.
      static thread_local std::vector<std::pair<Peak1D, int>> kept;
      kept.clear();
      kept.reserve(order.size());
      for (size_t r = 0; r < order.size(); ++r)
        kept.emplace_back(work[order[r]], static_cast<int>(r) + 1);
      std::sort(kept.begin(), kept.end(), [](const auto& a, const auto& b) {
        return a.first.getMZ() < b.first.getMZ();
      });

      s.spec.reserve(kept.size());
      s.rank.reserve(kept.size());
      for (const auto& kv : kept) { s.spec.push_back(kv.first); s.rank.push_back(kv.second); }
      const size_t n = s.spec.size();

      // One index over the kept peaks answers every nearest-peak query below and
      // in buildGraph, for all fragment charges.
      static thread_local PeakGrid grid;
      grid.build(s.spec);
      s.grid = &grid;

      // Complements: b + y = M + 2*proton, so a fragment at m/z m has its partner
      // at M/z + 2*proton - m (same charge), or, carrying the precursor's
      // remaining charges, at (M + c*proton - z*m)/(c - z). complementMz()
      // has both; ComplementSpec picks the rule(s), the window and the
      // ion-pair deltas (b/y: one delta, 0).
      s.has_compl.assign(n, 0);
      const bool same_rule = cs.rule != ComplementRule::PRECURSOR;
      const bool prec_rule = cs.rule != ComplementRule::SAME_CHARGE;
      for (size_t i = 0; i < n; ++i)
        for (int z = 1; z <= s.n_frag_charges; ++z)
        {
          // Two fragments of the same charge z satisfy
          //   m/z(b) + m/z(y) = (Nb + z*proton)/z + (Ny + z*proton)/z
          //                   = M/z + 2*proton,      because Nb + Ny = M.
          // Note the proton term is NOT divided by z.
          const double mz = s.spec[i].getMZ();
          bool found = false;
          for (const double d : cs.pair_deltas)
          {
            // d == 0 leaves M as it is, so the default's doubles are 1.11's.
            const double M = d == 0.0 ? s.precursor_mass : s.precursor_mass + d;
            for (int r = 0; r < 2 && !found; ++r)
            {
              if (r == 0 ? !same_rule : !prec_rule) continue;
              // The Precursor rule shares the charges the pair carries: c
              // for b/y, c - 1 for c/z-dot (ETD/ECD take up one electron);
              // complementMz() gives NaN when z leaves none for the partner.
              const int pair_charge = s.prec_charge - cs.charge_loss;
              const double cmz = complementMz(M, pair_charge, z, mz,
                                              r == 0 ? ComplementRule::SAME_CHARGE
                                                     : ComplementRule::PRECURSOR);
              if (std::isnan(cmz)) continue;
              // j != i: a peak at the midpoint would otherwise be its own partner,
              // manufacturing complement evidence from a single ion and inflating
              // both the population and the observed count.
              const int j = grid.nearest(cmz, cs.tol(mz, cmz));
              found = j >= 0 && static_cast<size_t>(j) != i;
            }
            if (found) break;
          }
          if (found) s.has_compl[i] |= static_cast<uint8_t>(1u << (z - 1));
        }
      // Counted PER CHARGE, not pooled across charges: scorePath draws its
      // observed count from one fragment charge, so the hypergeometric's
      // population must be that same charge. Pooling would inflate K and leave
      // the tail too permissive for precursors of charge >= 3.
      s.n_with_compl.assign(static_cast<size_t>(s.n_frag_charges) + 1, 0);
      for (size_t i = 0; i < n; ++i)
        for (int z = 1; z <= s.n_frag_charges; ++z)
          if (s.has_compl[i] & (1u << (z - 1))) ++s.n_with_compl[static_cast<size_t>(z)];
      return s;
    }

    /// The spellings emit() pushes for a gap step of observed pair mass @p d
    /// (Da, at charge 1) and tolerance @p tol: f(pair, orders) per admitted
    /// composition, in pair-mass order. A composition is admitted only if
    /// BOTH its orders fit MAX_GAP_SPELLINGS (see emit()). One loop for
    /// emit() and for the seed count (Reach), so the two cannot disagree.
    ///
    /// @p whole_groups (Param::gap_groups): the budget never splits an
    /// isobaric group. Without it a full budget can admit AD and drop GE,
    /// although the spectrum cannot tell them apart; with it a group whose
    /// first composition is admitted is admitted whole, so the budget can be
    /// exceeded by the rest of that one group (one composition, two
    /// spellings, over the base residues: every group has two members).
    /// Over budget a pair joins only if it is isobaric with the last pair the
    /// budget admitted (the anchor), not with the one before it, so a chain
    /// of near-equal masses cannot run on; fixed modifications can still make
    /// larger groups, whose count Graph::gspell holds as uint16_t.
    /// @return the number of spellings admitted
    template <class F>
    int forGapSpellingsFrom(const std::vector<Alphabet::Pair>& P, std::vector<Alphabet::Pair>::const_iterator it,
                            double d, double tol, bool whole_groups, F&& f)
    {
      int emitted = 0;
      auto anchor = P.end();   // the last pair the budget admitted
      for (; it != P.end() && it->mass <= d + tol; ++it)
      {
        const int orders = (it->a == it->b) ? 1 : 2;
        if (emitted + orders > MAX_GAP_SPELLINGS)
        {
          // Over budget: only the rest of the anchor's isobaric group, which
          // the budget does not split. std::fabs: the isobaric reordering can
          // leave a last-bit inversion (Alphabet::pairs_sorted).
          if (!(whole_groups && anchor != P.end() && std::fabs(it->mass - anchor->mass) < ISOBARIC_DA)) break;
        }
        else anchor = it;
        f(it, orders);
        emitted += orders;
      }
      return emitted;
    }
    /// forGapSpellingsFrom() from the first pair of mass >= d - tol.
    template <class F>
    int forGapSpellings(const std::vector<Alphabet::Pair>& P, double d, double tol, bool whole_groups, F&& f)
    {
      return forGapSpellingsFrom(P, std::lower_bound(P.begin(), P.end(), d - tol,
                                                     [](const Alphabet::Pair& x, double v) { return x.mass < v; }),
                                 d, tol, whole_groups, std::forward<F>(f));
    }

    /// Residue-gap graph in compressed-sparse-row form, per fragment charge.
    struct Graph
    {
      std::vector<uint32_t> off, dst;   ///< forward edges, toward higher m/z
      std::vector<uint8_t>  res;
      std::vector<uint32_t> roff, rsrc; ///< reverse edges, so C-terminal
      std::vector<uint8_t>  rres;       ///< extension is O(degree) too
      std::vector<uint32_t> goff, gdst; ///< gap edges, empty unless max_gaps > 0
      std::vector<uint16_t> gpair;      ///< matched entry in Alphabet::pairs
      std::vector<uint16_t> gspell;     ///< spellings emit() pushes for the gap edge (Reach);
                                        ///< only with an E-value cutoff, else empty
    };

    Graph buildGraph(const Prepared& s, const Param& p, const Alphabet& A, int charge)
    {
      const size_t n = s.spec.size();
      Graph g;
      g.off.assign(n + 1, 0);
      g.roff.assign(n + 1, 0);
      // Scratch reused across calls (one buildGraph per spectrum x charge inside
      // the parallel loop): the inner vectors keep their capacity, turning ~2n
      // allocations per call into ~zero once warm. thread_local because each OMP
      // thread runs its own spectra.
      static thread_local std::vector<std::vector<std::pair<uint32_t, uint8_t>>> adj, radj;
      if (adj.size() < n) { adj.resize(n); radj.resize(n); }
      for (size_t i = 0; i < n; ++i) { adj[i].clear(); radj[i].clear(); }
      // Residue steps at this charge, divided once per call instead of once per
      // peak -- the same quotients, so the same targets.
      static thread_local std::vector<double> step;
      step.resize(A.res.size());
      for (size_t r = 0; r < step.size(); ++r) step[r] = A.res[r].mass / charge;
      const PeakGrid& grid = *s.grid;
      // One walk per peak through the residue-difference table for this charge,
      // built on a thread's first spectrum and reused. It must cover the largest
      // tolerance any target here can ask for: tolAt() grows with m/z in ppm,
      // and no target lies above the top peak plus the heaviest step. A table
      // that cannot serve (see StepTable::fit) leaves the grid, one lookup per
      // residue. Either way the answer is findNearest's, in (i, r) order.
      static thread_local std::vector<StepTable> tables;
      if (tables.size() <= static_cast<size_t>(charge)) tables.resize(static_cast<size_t>(charge) + 1);
      StepTable& step_table = tables[static_cast<size_t>(charge)];
      const bool walk = n > 0 && !step.empty()
          && step_table.fit(step, tolAt(p, grid.mz.back() + *std::max_element(step.begin(), step.end())));
      static thread_local std::vector<int> hit;
      // Every residue -- base and variable-modified -- is a candidate single
      // edge, so a variable mod simply adds more edges to try.
      for (size_t i = 0; i < n; ++i)
      {
        if (walk) step_table.nearestAbove(grid.mz, i, [&p](double t) { return tolAt(p, t); }, hit);
        for (uint8_t r = 0; r < A.res.size(); ++r)
        {
          int j;
          if (walk) j = hit[r];
          else
          {
            const double target = s.spec[i].getMZ() + step[r];
            j = grid.nearest(target, tolAt(p, target));
          }
          if (j > static_cast<int>(i))
          {
            adj[i].emplace_back(static_cast<uint32_t>(j), r);
            radj[static_cast<size_t>(j)].emplace_back(static_cast<uint32_t>(i), r);
          }
        }
      }
      uint32_t t = 0, rt = 0;
      for (size_t i = 0; i < n; ++i)
      { g.off[i] = t; t += adj[i].size(); g.roff[i] = rt; rt += radj[i].size(); }
      g.off[n] = t; g.roff[n] = rt;
      g.dst.reserve(t); g.res.reserve(t); g.rsrc.reserve(rt); g.rres.reserve(rt);
      for (size_t i = 0; i < n; ++i)
        for (const auto& e : adj[i]) { g.dst.push_back(e.first); g.res.push_back(e.second); }
      for (size_t i = 0; i < n; ++i)
        for (const auto& e : radj[i]) { g.rsrc.push_back(e.first); g.rres.push_back(e.second); }

      // Gap edges: peak pairs separated by a two-residue sum, i.e. a series with
      // one member missing. Built by walking peak pairs and binary-searching the
      // sorted table -- n^2/2 = 5k searches at the library's default 100-peak
      // cap (Param::max_peak_count; the CLI's -max_peaks defaults to 400),
      // against the n * 190 = 19k findNearest calls the per-residue construction above would
      // need. Peaks are m/z sorted, so the inner loop stops as soon as the
      // difference exceeds the heaviest pair.
      if (effectiveGaps(p) > 0 && n > 1)
      {
        const auto& P = A.pairs;
        const double p_lo = P.front().mass, p_hi = P.back().mass;
        // Per gap edge: (target, pair, spellings).
        struct GapEdge { uint32_t to; uint16_t pair; uint16_t spell; };  // spell: <= 2 x 190 pairs
        static thread_local std::vector<std::vector<GapEdge>> gadj;
        if (gadj.size() < n) gadj.resize(n);
        // adj[] (ordinary edges, built above) is sorted by nothing in
        // particular, so scan it: degree is a handful at real tolerances.
        const auto twoStep = [&](uint32_t from, uint32_t to) {
          for (const auto& e1 : adj[from])
          {
            if (e1.first >= to) continue;
            for (const auto& e2 : adj[e1.first])
              if (e2.first == to) return true;
          }
          return false;
        };
        for (size_t i = 0; i < n; ++i) gadj[i].clear();
        for (size_t i = 0; i < n; ++i)
        {
          // The window start, std::lower_bound(P, d - tol) for each j: d - tol
          // grows with j, so a cursor moved to that same position replaces
          // the search (moved back as well, should rounding ever lower it).
          // Only on a mass-sorted P, where the two are one position.
          auto lo = P.begin();
          for (size_t j = i + 1; j < n; ++j)
          {
            const double d = (s.spec[j].getMZ() - s.spec[i].getMZ()) * charge;
            const double tol = tolAt(p, s.spec[j].getMZ()) * charge;
            if (d + tol < p_lo) continue;
            if (d - tol > p_hi) break;
            const double v = d - tol;
            if (A.pairs_sorted)
            {
              while (lo != P.begin() && !((lo - 1)->mass < v)) --lo;
              while (lo != P.end() && lo->mass < v) ++lo;
            }
            else
              lo = std::lower_bound(P.begin(), P.end(), v, [](const Alphabet::Pair& x, double u) { return x.mass < u; });
            int best = -1; double best_err = tol;
            for (auto it = lo; it != P.end() && it->mass <= d + tol; ++it)
            {
              const double err = std::fabs(it->mass - d);
              if (err < best_err) { best_err = err; best = static_cast<int>(it - P.begin()); }
            }
            // A gap stands for ONE MISSING peak. When an ordinary two-step
            // path i -> m -> j exists the peak is there, and the gap edge
            // would only re-read an observed ladder: its spellings (both
            // orders, every isobaric composition) add hypotheses with no new
            // evidence, count in n_seeds -- multiplying every E-value in the
            // spectrum -- and take max_tags slots. A single
            // ordinary step whose residue is itself a pair sum (N = GG, W = AD)
            // keeps its gap edge: the two-residue reading is an alternative.
            if (best >= 0 && !twoStep(static_cast<uint32_t>(i), static_cast<uint32_t>(j)))
            {
              // emit()'s d and tol for this step, so its spelling count (the
              // seed count of the pruning, which needs a cutoff).
              const int k = p.max_evalue > 0 ? forGapSpellingsFrom(P, lo, d, tol, p.gap_groups, [](auto, int) {}) : 0;
              gadj[i].push_back({static_cast<uint32_t>(j), static_cast<uint16_t>(best),
                                 static_cast<uint16_t>(k == 0 ? 1 : k)});   // emit()'s fallback pushes one
            }
          }
        }
        g.goff.assign(n + 1, 0);
        uint32_t gt = 0;
        for (size_t i = 0; i < n; ++i) { g.goff[i] = gt; gt += gadj[i].size(); }
        g.goff[n] = gt;
        g.gdst.reserve(gt); g.gpair.reserve(gt);
        for (size_t i = 0; i < n; ++i)
          for (const auto& e : gadj[i])
          {
            g.gdst.push_back(e.to); g.gpair.push_back(e.pair);
            if (p.max_evalue > 0) g.gspell.push_back(e.spell);
          }
      }
      return g;
    }

    /// The score terms that depend on a path's PEAKS only, not on the masses
    /// its steps are read as: the intensity and complement p-values, each
    /// edge's intensity fit, and the census facts. Every spelling of a gapped
    /// path (emit()) shares them, so they are computed once per path; the
    /// arithmetic is scorePath's own, in its order, so the doubles are equal.
    struct PathTerms
    {
      double p_intensity = 1, p_complement = 1;
      double log_intensity = 0, log_complement = 0;   ///< safeLog() of the two
      bool   use_compl = false;
      std::vector<double> int_fit;   ///< per edge, peaks[i] -> peaks[i + 1]
      double low_mz = 0, high_mz = 0;
      float  peak_tic = 0;
    };

    /// complementPValue() for one spectrum: a handful of distinct arguments
    /// (N and K are fixed per spectrum and charge, n is the peak count, obs
    /// at most n), each evaluated by Boost once instead of once per path.
    /// The cached value is the function's own result, so scores are unchanged.
    struct ComplementCache
    {
      struct Entry { unsigned N, K, n, obs; bool midp; double v; };
      std::vector<Entry> e;
      void clear() { e.clear(); }
      double get(unsigned N, unsigned K, unsigned n, unsigned obs, bool midp)
      {
        for (const Entry& x : e)
          if (x.N == N && x.K == K && x.n == n && x.obs == obs && x.midp == midp) return x.v;
        const double v = complementPValue(N, K, n, obs, midp);
        e.push_back({N, K, n, obs, midp, v});
        return v;
      }
    };
    ComplementCache& complementCache()
    {
      static thread_local ComplementCache c;
      return c;
    }

    void pathTerms(const Prepared& s, const Tables& tab, const std::vector<uint32_t>& peaks, int charge,
                   PathTerms& pt)
    {
      const int k = static_cast<int>(peaks.size());
      int ranksum = 0, n_compl = 0;
      for (int i = 0; i < k; ++i)
      {
        ranksum += s.rank[peaks[static_cast<size_t>(i)]];
        if (s.has_compl[peaks[static_cast<size_t>(i)]] & (1u << (charge - 1))) ++n_compl;
      }
      pt.p_intensity = tab.intensityP(k, static_cast<int>(s.spec.size()), ranksum);

      const double npk = static_cast<double>(std::max<size_t>(1, s.spec.size()));
      pt.int_fit.resize(k > 0 ? static_cast<size_t>(k - 1) : 0u);
      for (int i = 0; i + 1 < k; ++i)
      {
        const double worse_rank = std::max(s.rank[peaks[static_cast<size_t>(i)]],
                                           s.rank[peaks[static_cast<size_t>(i) + 1]]);
        pt.int_fit[static_cast<size_t>(i)] = std::max(0.0, 1.0 - worse_rank / npk);
      }

      // Probability of seeing at least this many complemented peaks among k drawn
      // from the spectrum. Dropped when the spectrum has no complements at all.
      const size_t zi = static_cast<size_t>(charge);
      const int compl_pop = zi < s.n_with_compl.size() ? s.n_with_compl[zi] : 0;
      pt.use_compl = compl_pop > 0;
      pt.p_complement = 1;
      // Mid-p (on) scores counts 0 and 1, 0 included; the plain tail leaves
      // 0 at 1 and scores 2 or more in either mode.
      const bool midp = complementMidpApplies(tab.complement().midp, static_cast<unsigned>(n_compl));
      if (pt.use_compl && (n_compl > 0 || midp))
        pt.p_complement = complementCache().get(static_cast<unsigned>(s.spec.size()),
                                                static_cast<unsigned>(compl_pop),
                                                static_cast<unsigned>(k),
                                                static_cast<unsigned>(n_compl), midp);

      pt.log_intensity = safeLog(pt.p_intensity);
      pt.log_complement = safeLog(pt.p_complement);

      // Census facts, not serialised: the highest path peak and the summed
      // intensity of the path peaks (ScanRanker's BestTagTIC).
      pt.low_mz = s.spec[peaks.front()].getMZ();
      pt.high_mz = pt.low_mz;
      pt.peak_tic = 0;
      for (const uint32_t pk : peaks)
      {
        pt.high_mz = std::max(pt.high_mz, s.spec[pk].getMZ());
        pt.peak_tic += s.spec[pk].getIntensity();
      }
    }

    /// The m/z-fidelity statistic of one reading of a path (what
    /// Tables::mzFidelityP looks up), with the fitted first-peak position (avg)
    /// and the summed step m/z (cum) the flanks use.
    double mzStatistic(const Prepared& s, const Param& p, const Tables& tab,
                      const std::vector<uint32_t>& peaks, const std::vector<Step>& path,
                      int charge, double& avg, double& cum)
    {
      const Alphabet& A = tab.alphabet();
      const int k = static_cast<int>(peaks.size());
      double stat = 0;
      // Back-project every peak onto an estimate of the first peak's position.
      // The spread of those estimates is the m/z-fidelity statistic.
      //
      // A gap step advances by its matched two-residue sum, so the statistic
      // keeps measuring how well the observed peaks fit ideal masses. Every null
      // stays valid because Tables is keyed on PEAK count, not residue count: a
      // gapped tag spends the same number of peaks and draws the same null, it
      // just spells more residues with them.
      static thread_local std::vector<double> est;
      est.assign(static_cast<size_t>(k), 0.0);
      cum = 0;
      est[0] = s.spec[peaks[0]].getMZ();
      for (int i = 0; i < k - 1; ++i)
      {
        cum += stepMass(A, path[static_cast<size_t>(i)]) / charge;
        est[static_cast<size_t>(i) + 1] = s.spec[peaks[static_cast<size_t>(i) + 1]].getMZ() - cum;
      }
      avg = std::accumulate(est.begin(), est.end(), 0.0) / k;
      // Express each deviation in tolerance units, so the null is scale-free and
      // one table serves every m/z and both tolerance modes. In ppm the
      // tolerance is each PEAK's own: a back-projected estimate carries the
      // absolute error of the peak it came from, and a tag spanning 150..600
      // m/z holds peaks whose tolerances differ 4x. Dividing every deviation
      // by the tolerance at the first peak would inflate the SSE up to ~16x
      // for low-m/z tags and push their p_mzfidelity toward 1. In
      // Da the tolerance is one constant, and the arithmetic is unchanged.
      double sse = 0;
      if (p.tol_ppm)
      {
        for (int i = 0; i < k; ++i)
        {
          const double ti = tolAt(p, s.spec[peaks[static_cast<size_t>(i)]].getMZ());
          const double d = (est[static_cast<size_t>(i)] - avg) / (ti > 0 ? ti : 1.0);
          sse += d * d;
        }
        stat = sse;
      }
      else
      {
        for (double e : est) { const double d = e - avg; sse += d * d; }
        const double tol = tolAt(p, avg);
        stat = tol > 0 ? sse / (tol * tol) : sse;
      }
      return stat;
    }

    /// The unmultiplied E-value of one reading: scoreSpelling()'s, computed
    /// alone (the same calls on the same doubles).
    double spellingEvalue(const Prepared& s, const Param& p, const Tables& tab,
                          const std::vector<uint32_t>& peaks, const std::vector<Step>& path,
                          int charge, const PathTerms& pt)
    {
      // fisher() on the same floored logs: those of the path terms are taken
      // once per path, that of the m/z-fidelity p-value comes from its table.
      double avg = 0, cum = 0;
      const double stat = mzStatistic(s, p, tab, peaks, path, charge, avg, cum);
      const int k = static_cast<int>(peaks.size());
      return fisherTail(-2.0 * (pt.log_intensity + tab.mzFidelityLogP(k, stat) + (pt.use_compl ? pt.log_complement : 0.0)),
                        pt.use_compl ? 3 : 2);
    }

    /// Score one reading of a path whose peak terms are already in pt.
    Tag scoreSpelling(const Prepared& s, const Param& p, const Tables& tab,
                      const std::vector<uint32_t>& peaks, const std::vector<Step>& path,
                      int charge, const PathTerms& pt)
    {
      const Alphabet& A = tab.alphabet();
      const int k = static_cast<int>(peaks.size());
      Tag t;
      t.charge = charge;

      double avg = 0, cum = 0;
      t.p_mzfidelity = tab.mzFidelityP(k, mzStatistic(s, p, tab, peaks, path, charge, avg, cum));

      t.p_intensity = pt.p_intensity;

      // Per-edge confidence: how well each residue is actually supported.
      //
      // The E-value scores the whole tag; this localises the weak link. Each edge
      // i (peaks[i]..peaks[i+1]) carries one residue, or two for a gap. Its
      // confidence multiplies two independent things that both have to hold:
      //   mz_fit   -- the observed peak gap matches the residue/pair mass, falling
      //               linearly from 1 at a perfect fit to 0 at the tolerance;
      //   int_fit  -- BOTH endpoint peaks are intense (1 - the worse endpoint's
      //               rank fraction), so a residue resting on a near-noise peak is
      //               marked weak even if its mass fits.
      // min over edges is the residue most likely wrong; mean is the overall.
      {
        double conf_sum = 0.0, conf_min = 1.0;
        if (p.per_residue_conf) t.res_conf.reserve(static_cast<size_t>(k) + 1);
        for (int i = 0; i + 1 < k; ++i)
        {
          const double gap = (s.spec[peaks[static_cast<size_t>(i) + 1]].getMZ()
                              - s.spec[peaks[static_cast<size_t>(i)]].getMZ()) * charge;
          const double expect = stepMass(A, path[static_cast<size_t>(i)]);
          const double etol = tolAt(p, s.spec[peaks[static_cast<size_t>(i) + 1]].getMZ()) * charge;
          const double mz_fit = etol > 0 ? std::max(0.0, 1.0 - std::fabs(gap - expect) / etol) : 0.0;
          const double c = mz_fit * pt.int_fit[static_cast<size_t>(i)];
          conf_sum += c;
          conf_min = std::min(conf_min, c);
          if (p.per_residue_conf)
          {
            const auto v = static_cast<uint8_t>(std::lround(100.0 * c));
            t.res_conf.push_back(v);
            if (path[static_cast<size_t>(i)].gap) t.res_conf.push_back(v);  // pair shares one score
          }
        }
        const int n_edge = k - 1;
        t.min_conf = n_edge > 0 ? static_cast<float>(conf_min) : 1.0f;
        t.mean_conf = n_edge > 0 ? static_cast<float>(conf_sum / n_edge) : 1.0f;
      }

      t.p_complement = pt.p_complement;
      t.evalue = fisher(t.p_intensity, t.p_mzfidelity, t.p_complement, pt.use_compl ? 3 : 2);

      // Flanking masses from the FITTED positions, not the raw ones: they are the
      // only consumer of the fit, and they are what a downstream search matches on.
      // The low peak is assumed to be a y ion, so a b-derived tag reads reversed
      // and its flanks carry a one-water offset.
      if (p.ion_pair.kind == IonSeries::Series::BY)
      {
        t.cterm_mass = std::max(0.0, avg * charge - PROTON * charge - WATER);
        t.nterm_mass = std::max(0.0, s.precursor_mass - ((avg + cum) * charge - PROTON * charge));
      }
      else
      {
        // Another series (#15 phase B, c/z-dot): the low peak is the
        // C-terminal ion, residues + offC, and the residue-sum convention of
        // b/y holds for forward reads: nterm + tag + cterm + H2O = M. A
        // reversed read (the N-terminal series) carries reversedOffset().
        const double offC = p.ion_pair.offC;
        t.cterm_mass = std::max(0.0, avg * charge - PROTON * charge - offC);
        t.nterm_mass = std::max(0.0, s.precursor_mass - ((avg + cum) * charge - PROTON * charge) - (WATER - offC));
      }
      t.ion_series = p.ion_pair.kind;
      t.res_mass = cum * charge;

      t.seq = spell(A, path);
      t.step_res.reserve(path.size());
      for (const Step& st : path)
      {
        t.n_res += stepResidues(st);
        t.gapped = t.gapped || st.gap;
        t.step_res.push_back(static_cast<uint8_t>(stepResidues(st)));  // path[i]: peaks[i] -> peaks[i + 1]
      }
      if (p.per_residue_conf)
      {
        // The path was traversed C->N and seq is stored N->C (see spell()), so
        // the residue confidences must flip too -- a mistake here mirrors
        // every tag's confidences and NO mass or length check would catch it.
        std::reverse(t.res_conf.begin(), t.res_conf.end());
        assert(t.res_conf.size() == t.n_res);
      }
      t.low_mz = pt.low_mz;
      t.high_mz = pt.high_mz;
      t.peak_tic = pt.peak_tic;
      return t;
    }

    /// Greedily extend one terminus. Selection is by smallest |m/z error|, tied
    /// on better intensity rank, then peak index -- all three are needed, since
    /// ties at equal error are common and a partial order leaves the output
    /// dependent on traversal accidents.
    ///
    /// Extension deliberately walks ordinary edges only, even when the seed
    /// carries no gap. A gap here would let one tag rest on two unobserved
    /// splits at opposite ends, and the sequence it spells would be mostly
    /// inference; the seed-level gap already reaches the disjoint runs this is
    /// meant to recover. Measured with gapped extension on three synthetic
    /// profiles of bench/benchmark.cpp at
    /// extension 2 and 4: rank-1 accuracy fell by 4.6 to 13.1 points and total
    /// recall did not move -- it reaches no peptide the seed gap does not, and
    /// only turns contiguous tags into gapped ones (~3.6x less often correct).
    int extendPath(const Prepared& s, const Param& p, const Alphabet& A, const Graph& g,
                   std::vector<uint32_t>& peaks, std::vector<Step>& path,
                   int charge, bool forward)
    {
      const auto& R = A.res;
      int added = 0;
      static thread_local std::vector<bool> used;   // scratch, as in tagSpectrum
      used.assign(s.spec.size(), false);
      for (uint32_t i : peaks) used[i] = true;
      // Param::extension_da_stop: at a Da tolerance a step needs exactly one
      // explanation (one peak, one residue mass; I and L are one) and a peak
      // with a complementary ion (#151).
      const bool da_stop = p.extension_da_stop && !p.tol_ppm;
      const unsigned zbit = 1u << (charge - 1);

      while (added < p.max_extension)
      {
        const uint32_t cur = forward ? peaks.back() : peaks.front();
        const uint32_t e0 = forward ? g.off[cur] : g.roff[cur];
        const uint32_t e1 = forward ? g.off[cur + 1] : g.roff[cur + 1];
        int best = -1; uint8_t best_r = 0; double best_err = 0;
        int first = -1; double first_mass = 0; bool ambiguous = false;
        for (uint32_t e = e0; e < e1; ++e)
        {
          const uint32_t cand = forward ? g.dst[e] : g.rsrc[e];
          const uint8_t rr = forward ? g.res[e] : g.rres[e];
          if (used[cand]) continue;
          if (da_stop)
          {
            if (first < 0) { first = static_cast<int>(cand); first_mass = R[rr].mass; }
            else if (static_cast<int>(cand) != first || std::fabs(R[rr].mass - first_mass) > 1e-6) ambiguous = true;
          }
          const double err = forward
              ? std::fabs(s.spec[cand].getMZ() - (s.spec[cur].getMZ() + R[rr].mass / charge))
              : std::fabs(s.spec[cur].getMZ() - (s.spec[cand].getMZ() + R[rr].mass / charge));
          const bool better = best < 0 || err < best_err - 1e-12 ||
              (std::fabs(err - best_err) <= 1e-12 &&
               (s.rank[cand] < s.rank[static_cast<size_t>(best)] ||
                (s.rank[cand] == s.rank[static_cast<size_t>(best)] &&
                 cand < static_cast<uint32_t>(best))));
          if (better) { best = static_cast<int>(cand); best_r = rr; best_err = err; }
        }
        if (best < 0) break;
        if (da_stop && (ambiguous || !(s.has_compl[static_cast<size_t>(best)] & zbit))) break;
        used[static_cast<size_t>(best)] = true;
        if (forward)
        {
          peaks.push_back(static_cast<uint32_t>(best));
          path.push_back(Step{0, best_r, false});
        }
        else
        {
          peaks.insert(peaks.begin(), static_cast<uint32_t>(best));
          path.insert(path.begin(), Step{0, best_r, false});
        }
        ++added;
      }
      return added;
    }

    /// A scored tag plus the indices (into Prepared::spec) of the peaks that
    /// spelled it, ascending -- the exact, integer signature -diversity needs
    /// to tell a re-read of the same ladder from genuinely different evidence,
    /// and the path peaks a reported tag carries (Tag::path_mz). The indices
    /// live in one flat per-thread buffer (PathPeaks), [off, off + n): a
    /// vector per candidate would be a heap allocation per candidate.
    /// Offsets into the per-spectrum path buffers are 40 bits wide: one
    /// spectrum can hold more than 2^32 path entries (no caps, long seeds, a
    /// dense spectrum), and packing offset and length into one word keeps a
    /// candidate as small as with 32-bit offsets. checkedOffset() refuses a
    /// buffer beyond 2^40 entries (terabytes) instead of wrapping.
    constexpr unsigned OFF_BITS = 40, LEN_BITS = 24;
    /// Tag-buffer capacity a pass with an E-value cutoff keeps between spectra
    /// (its survivors rarely need more); a larger one, left by a pass without a
    /// cutoff, is released.
    constexpr size_t SCORED_KEEP = size_t(1) << 16;
    inline uint64_t checkedOffset(size_t off)
    {
      if (static_cast<uint64_t>(off) >> OFF_BITS)
        throw std::length_error("FASTag: one spectrum's candidate paths exceed 2^40 buffer entries");
      return static_cast<uint64_t>(off);
    }
    struct ScoredTag
    {
      Tag tag;
      uint64_t off : OFF_BITS;   ///< pathPeaks() range [off, off + n)
      uint64_t n : LEN_BITS;
      /// Until built, tag holds only what the ranking and the cutoff read
      /// (evalue, seq, low_mz, gapped, charge); [soff, soff + sn) are its
      /// pathSteps(). A Tag emit() builds directly (no cutoff) is built.
      uint64_t soff : OFF_BITS;
      uint64_t sn : LEN_BITS;
      bool extended = false, built = true;
    };
    /// The flat buffer of ScoredTag's peak indices, reused across spectra.
    std::vector<uint32_t>& pathPeaks()
    {
      static thread_local std::vector<uint32_t> buf;
      return buf;
    }

    /// A candidate tag before its Tag is built: the E-value (unmultiplied
    /// until tagPrepared applies n_seeds), its peaks in pathPeaks() and its
    /// steps in pathSteps(). Most candidates miss the reporting cutoff once
    /// n_seeds is known (at a Da tolerance nearly all of them: the gap
    /// spellings multiply it), so only the survivors are turned into Tags, by
    /// scoreSpelling() on the same peaks and steps -- the same doubles.
    struct Cand
    {
      double evalue = 1;
      uint64_t off : OFF_BITS;     ///< pathPeaks() range [off, off + n)
      uint64_t n : LEN_BITS;
      uint64_t soff : OFF_BITS;    ///< pathSteps() range [soff, soff + sn)
      uint64_t sn : LEN_BITS;
      uint8_t charge = 1;          ///< fragment charge, at most 8 (Prepared::n_frag_charges)
      bool gapped = false, extended = false;
    };
    std::vector<Step>& pathSteps()
    {
      static thread_local std::vector<Step> buf;
      return buf;
    }

    /// Push one scored path as one or more candidate tags.
    ///
    /// A gap edge asserts a two-residue SUM, not a split, so every composition
    /// within tolerance of the observed difference -- in both orders -- is an
    /// equally supported reading, and all of them are emitted. Keeping only the
    /// closest match would be wrong on a systematic class rather than a random
    /// one: AD and GE both weigh 186.064 exactly, so the correct spelling would
    /// be dropped about half the time whenever that gap occurs.
    ///
    /// n_seeds counts emitted TAGS, not paths, so the E-value's multiple-testing
    /// factor stays honest when one path spells several.
    ///
    /// Cost: the spellings differ only in the gap's pair mass, so the terms that
    /// depend on the peaks alone (PathTerms) are computed once per path, a
    /// composition's two orders share one E-value (Step::swap only changes the
    /// spelling), and no Tag is built here (Cand) -- except without an E-value
    /// cutoff (direct, max_evalue 0): every candidate is then reported-eligible,
    /// so it becomes a Tag right away, as before, and no Cand is kept.
    void emit(std::vector<Cand>& out, std::vector<ScoredTag>* direct, size_t& n_seeds, bool extended,
              bool gapped, const Prepared& s, const Param& p, const Tables& tab,
              const std::vector<uint32_t>& peaks, const std::vector<Step>& path, int charge)
    {
      // Every spelling of the path shares its peaks: stored once.
      std::vector<uint32_t>& flat = pathPeaks();
      const uint64_t off = checkedOffset(flat.size());
      const uint64_t n = peaks.size();   // a path is at most MAX_FILTER_LEN peaks, far below 2^24
      flat.insert(flat.end(), peaks.begin(), peaks.end());
      std::vector<Step>& steps = pathSteps();
      const auto push = [&](double e, const std::vector<Step>& st) {
        Cand c;
        c.evalue = e;
        c.off = off; c.n = n;
        c.soff = checkedOffset(steps.size());
        c.sn = st.size();
        steps.insert(steps.end(), st.begin(), st.end());
        c.charge = static_cast<uint8_t>(charge);
        c.gapped = gapped;
        c.extended = extended;
        ++n_seeds;
        out.push_back(c);
      };
      const auto pushTag = [&](Tag&& t) {
        t.extended = extended;
        ++n_seeds;
        direct->push_back(ScoredTag{std::move(t), off, n});
      };
      static thread_local PathTerms pt;
      pathTerms(s, tab, peaks, charge, pt);
      if (!gapped)
      {
        if (direct) pushTag(scoreSpelling(s, p, tab, peaks, path, charge, pt));
        else push(spellingEvalue(s, p, tab, peaks, path, charge, pt), path);
        return;
      }

      size_t gi = 0;   // the gap step; peaks has one entry more than path
      while (!path[gi].gap) ++gi;

      const double d = (s.spec[peaks[gi + 1]].getMZ() - s.spec[peaks[gi]].getMZ()) * charge;
      const double tol = tolAt(p, s.spec[peaks[gi + 1]].getMZ()) * charge;

      // Each spelling is rescored against ITS OWN pair mass rather than
      // inheriting the best match's flanks.
      //
      // Sharing them looks harmless -- alternatives sit within the tolerance --
      // but it breaks the row's internal arithmetic: nterm + mass(seq) + cterm
      // must equal the precursor residue mass, and with another composition's
      // mass it misses by their difference. A consumer that checks that identity,
      // or uses the flank as a precursor constraint, would see rows contradicting
      // their own sequence. The alternative masses are exact numbers, so
      // recomputing asserts no precision the data lacks; it is arithmetic
      // consistency, and it costs one rescore of a path a few peaks long.
      const auto& P = tab.alphabet().pairs;
      static thread_local std::vector<Step> alt;   // scratch, as in tagSpectrum
      alt = path;
      // Admit a composition only if BOTH its orders fit the budget. Stopping
      // part-way through one would emit a single arbitrary order and silently
      // drop the other, which is the one case where the caller could end up
      // with only the wrong spelling of a correct composition.
      const int emitted = forGapSpellings(P, d, tol, p.gap_groups, [&](auto it, int orders) {
        alt[gi].pair = static_cast<uint16_t>(it - P.begin());
        alt[gi].swap = false;
        if (direct)
        {
          Tag v = scoreSpelling(s, p, tab, peaks, alt, charge, pt);
          if (orders == 2)
          {
            Tag w = v;
            alt[gi].swap = true;
            w.seq = spell(tab.alphabet(), alt);
            pushTag(std::move(v));
            pushTag(std::move(w));
          }
          else pushTag(std::move(v));
        }
        else
        {
          const double e = spellingEvalue(s, p, tab, peaks, alt, charge, pt);
          push(e, alt);
          if (orders == 2) { alt[gi].swap = true; push(e, alt); }
        }
      });
      // Unreachable while the gap edge and this window agree (buildGraph
      // matched a pair inside it); kept as the original fallback.
      if (emitted == 0)
      {
        if (direct) pushTag(scoreSpelling(s, p, tab, peaks, path, charge, pt));
        else push(spellingEvalue(s, p, tab, peaks, path, charge, pt), path);
      }
    }

    /// Fewest peaks that can carry a tag of p.tag_length residues. A gap
    /// spends one fewer peak than it spells residues, so a gapped tag of
    /// tag_length residues needs only tag_length peaks.
    size_t minPeaks(const Param& p)
    {
      return static_cast<size_t>(std::max(2, p.tag_length + 1 - std::max(0, effectiveGaps(p))));
    }

    /// One graph per fragment charge, graphs[z - 1] for charge z.
    std::vector<Graph> buildGraphs(const Prepared& s, const Param& p, const Alphabet& A)
    {
      std::vector<Graph> graphs;
      graphs.reserve(static_cast<size_t>(s.n_frag_charges));
      for (int z = 1; z <= s.n_frag_charges; ++z) graphs.push_back(buildGraph(s, p, A, z));
      return graphs;
    }

    /// What the seed walk of one graph can still reach from each peak, for
    /// exact pruning (tagPrepared). Entry [v][r] covers the completions of a
    /// partial path ending at peak v by r more residues, exactly as the DFS
    /// enumerates them: A without a gap step, B with one (only when the graph
    /// has gap edges). Per class: how many seeds the completions emit (a gap
    /// step counts the spellings emit() pushes for it), the least rank sum
    /// and the most complemented peaks among the completion's own peaks
    /// (v excluded). Every edge runs to a higher peak index, so one sweep
    /// from the top peak down fills it.
    inline size_t satAdd(size_t a, size_t b) { return a > SIZE_MAX - b ? SIZE_MAX : a + b; }
    inline size_t satMul(size_t a, size_t b) { return b != 0 && a > SIZE_MAX / b ? SIZE_MAX : a * b; }

    struct Reach
    {
      size_t w = 0;                     ///< entries per peak: tag_length + 1
      std::vector<size_t> cnt_a, cnt_b;
      std::vector<int32_t> rs_a, rs_b;  ///< INT32_MAX where the count is 0
      std::vector<int32_t> cc_a, cc_b;

      std::vector<uint32_t> spell;      ///< per gap edge: its spellings (Graph::gspell, or counted here)

      void build(const Prepared& s, const Param& p, const Alphabet& A, const Graph& g, int charge)
      {
        const size_t n = s.spec.size();
        const int L = p.tag_length;
        w = static_cast<size_t>(L) + 1;
        const bool gaps = !g.goff.empty();
        // Graph::gspell exists with a cutoff; without one (an unpruned check
        // walk) count with emit()'s own d and tol.
        spell.assign(g.gdst.size(), 1);
        if (gaps)
          for (size_t i = 0; i < n; ++i)
            for (uint32_t e = g.goff[i]; e < g.goff[i + 1]; ++e)
            {
              if (!g.gspell.empty()) { spell[e] = g.gspell[e]; continue; }
              const uint32_t j = g.gdst[e];
              const double d = (s.spec[j].getMZ() - s.spec[i].getMZ()) * charge;
              const double tol = tolAt(p, s.spec[j].getMZ()) * charge;
              const int k = forGapSpellings(A.pairs, d, tol, p.gap_groups, [](auto, int) {});
              spell[e] = static_cast<uint32_t>(k == 0 ? 1 : k);
            }
        cnt_a.assign(n * w, 0); rs_a.assign(n * w, INT32_MAX); cc_a.assign(n * w, 0);
        cnt_b.assign(gaps ? n * w : 0, 0); rs_b.assign(gaps ? n * w : 0, INT32_MAX); cc_b.assign(gaps ? n * w : 0, 0);
        const unsigned bit = 1u << (charge - 1);
        // Counts saturate rather than wrap: a wrapped 0 would read as no
        // completion (only where the walk could never finish anyway).
        const auto take = [](size_t c, int32_t rs, int32_t cc, size_t& tc, int32_t& trs, int32_t& tcc) {
          tc = satAdd(tc, c); trs = std::min(trs, rs); tcc = std::max(tcc, cc);
        };
        for (size_t v = n; v-- > 0;)
        {
          const size_t b = v * w;
          cnt_a[b] = 1; rs_a[b] = 0; cc_a[b] = 0;
          for (size_t r = 1; r < w; ++r)
          {
            size_t ca = 0, cb = 0;
            int32_t ra = INT32_MAX, rb = INT32_MAX, xa = 0, xb = 0;
            for (uint32_t e = g.off[v]; e < g.off[v + 1]; ++e)
            {
              const size_t to = g.dst[e];
              const int32_t rk = s.rank[to], cp = (s.has_compl[to] & bit) ? 1 : 0;
              const size_t q = to * w + r - 1;
              if (cnt_a[q]) take(cnt_a[q], rk + rs_a[q], cp + cc_a[q], ca, ra, xa);
              if (gaps && cnt_b[q]) take(cnt_b[q], rk + rs_b[q], cp + cc_b[q], cb, rb, xb);
            }
            if (gaps && r >= 2)
              for (uint32_t e = g.goff[v]; e < g.goff[v + 1]; ++e)
              {
                const size_t to = g.gdst[e];
                const size_t q = to * w + r - 2;
                if (!cnt_a[q]) continue;
                take(satMul(cnt_a[q], spell[e]), s.rank[to] + rs_a[q], ((s.has_compl[to] & bit) ? 1 : 0) + cc_a[q], cb, rb, xb);
              }
            cnt_a[b + r] = ca; rs_a[b + r] = ra; cc_a[b + r] = xa;
            if (gaps) { cnt_b[b + r] = cb; rs_b[b + r] = rb; cc_b[b + r] = xb; }
          }
        }
      }

      /// The seeds the DFS emits over this graph: every start, tag_length residues.
      size_t seeds() const
      {
        size_t t = 0;
        for (size_t i = w - 1; i < cnt_a.size(); i += w) t = satAdd(satAdd(t, cnt_a[i]), cnt_b.empty() ? 0 : cnt_b[i]);
        return t;
      }
    };

    /// A lower bound on mzStatistic() of every path through a partial one.
    ///
    /// The statistic sums w_i (est_i - avg)^2 over the path peaks, est_i the
    /// peak's back-projection onto the first peak, avg their mean and w_i
    /// one over the squared tolerance at the peak (ppm; in Da w = 1 and the
    /// sum is divided by tol^2 at the end). Any centre a gives a sum at least
    /// the minimum over a, which is the weighted spread of the est_i about
    /// their weighted mean; adding peaks never lowers that minimum, and
    /// moving all est_i by one constant does not change it. A gap step's
    /// mass depends on its spelling (emit() scores each), which moves the
    /// est_i after the gap by one constant: so the peaks before and after
    /// the gap are two groups, and the sum of their two minima bounds every
    /// spelling. Extension adds peaks at either end, and a backward one moves
    /// every est_i by one constant. Kept by weighted Welford updates.
    struct MzSpread
    {
      double w = 0, mean = 0, m2 = 0;   ///< the group being extended
      double done = 0;                  ///< the closed group's minimum (before the gap)
      void add(double x, double wt)
      {
        const double nw = w + wt;
        const double d = x - mean;
        mean += d * (wt / nw);
        m2 += wt * d * (x - mean);
        w = nw;
      }
      void restart(double x, double wt) { done += m2; w = 0; mean = 0; m2 = 0; add(x, wt); }
      /// The bound in mzStatistic()'s units, rounded down: by a relative 1e-8
      /// and by @p slack on its square root (Bound::slack, the rounding of the
      /// back-projections in tolerance units; the scored statistic carries
      /// rounding of its own).
      double lower(const Param& p, double slack) const
      {
        double v = done + m2;
        if (!p.tol_ppm && p.frag_tol > 0) v /= p.frag_tol * p.frag_tol;
        if (!std::isfinite(v)) return 0.0;   // the sums overflowed (m/z near DBL_MAX): no bound
        const double r = std::sqrt(std::max(0.0, v * (1.0 - 1e-8))) - slack;
        return r > 0 ? std::max(0.0, r * r - 1e-12) : 0.0;
      }
    };

    /// mzStatistic()'s weight of a peak at @p mz (1 in Da).
    inline double mzWeight(const Param& p, double mz)
    {
      if (!p.tol_ppm) return 1.0;
      const double t = tolAt(p, mz);
      const double u = t > 0 ? t : 1.0;
      return 1.0 / (u * u);
    }

    /// MzSpread of a whole path (steps between its peaks), as the walk keeps it.
    MzSpread mzSpreadOf(const Prepared& s, const Param& p, const Alphabet& A, const std::vector<uint32_t>& peaks,
                        const std::vector<Step>& path, int charge)
    {
      MzSpread m;
      double cum = 0;
      const double mz0 = s.spec[peaks[0]].getMZ();
      m.add(mz0, mzWeight(p, mz0));
      for (size_t i = 0; i + 1 < peaks.size(); ++i)
      {
        cum += stepMass(A, path[i]) / charge;
        const double mz = s.spec[peaks[i + 1]].getMZ();
        if (path[i].gap) m.restart(mz - cum, mzWeight(p, mz));
        else m.add(mz - cum, mzWeight(p, mz));
      }
      return m;
    }

    /// The exact reporting bound of one graph (tagPrepared). With n_seeds
    /// and the multiplicity H known before the walk, a tag is reported only
    /// if its unmultiplied combined p-value e satisfies e * n_seeds * H <=
    /// max_evalue (the raw cutoff; the gap penalty orders, never filters).
    /// e = fisherTail(x, dof), x = -2 (log pI + log pM + log pC) with each
    /// log floored at 1e-300, falls as x grows, and x is at most
    /// -2 log(pI pM pC). So a path is pruned when, at the least pI, pM and
    /// pC any completion can have, pI pM pC >= exp(-x_lo / 2), where x_lo
    /// is the largest x whose fisherTail still misses the cutoff: pI at the
    /// least rank sum the walk can reach (Reach), pC at the most
    /// complemented peaks, pM at the least spread (MzSpread). Each p is the
    /// scorer's own function (intensityP, complementPValue, mzFidelityP) and
    /// rises with its argument. Relative margins (1e-6 on the cutoff, 1e-9
    /// on the product, 1e-8 on the spread) cover the rounding of the
    /// comparison against the doubles the scorer computes.
    struct Bound
    {
      bool on = false;
      int L = 0, ext = 0, N = 0, K = 0;
      bool use_compl = false, midp = false;
      double p_hi = 0;                ///< prune when the bound's p-value product is >= p_hi
      /// MzSpread::lower()'s slack: each deviation in tolerance units carries
      /// rounding of up to about k ulps of the m/z over its tolerance, k the
      /// path's peaks, in the walk's Welford sums and in the scorer's own
      /// centring alike; over k deviations that moves the root of either sum
      /// by at most about k^1.5 such units. Negligible at real tolerances
      /// (~4e-7 tolerance units at 20 ppm over m/z 100-2000, ~1e-10 at 0.5
      /// Da), it switches the spread bound off where the tolerance nears an
      /// ulp of the m/z (ppm far below 1e-6, Da near 1e-9) or the peaks'
      /// tolerances differ by many orders (ppm with m/z near 0), and an
      /// overflowed sum gives no bound (MzSpread::lower()).
      double slack = 0;
      size_t stride = 0;
      std::vector<double> pc;         ///< [(k - L) * stride + c]: pC at c complemented peaks; < 0 unknown
      const Tables* tab = nullptr;

      void setup(const Prepared& s, const Param& p, const Tables& t, int charge, size_t n_seeds, double multiplicity)
      {
        on = false;
        L = p.tag_length;            // open() reads it in either state
        ext = std::max(0, p.max_extension);
        if (!(p.max_evalue > 0)) return;
        const double thr = p.max_evalue / (static_cast<double>(std::max<size_t>(n_seeds, 1)) * multiplicity);
        if (!(thr > 0) || !std::isfinite(thr)) return;
        const double target = thr * (1.0 + 1e-6);
        if (target >= 1.0) return;   // no p-value misses it
        tab = &t;
        N = static_cast<int>(s.spec.size());
        const size_t zi = static_cast<size_t>(charge);
        K = zi < s.n_with_compl.size() ? s.n_with_compl[zi] : 0;
        use_compl = K > 0;
        midp = t.complement().midp;
        const int dof = use_compl ? 3 : 2;
        // Largest x with fisherTail(x) > target: fisherTail falls in x
        // (1 at x <= 0), so bisect on [0, hi].
        double lo = 0, hi = 1;
        while (fisherTail(hi, dof) > target) { lo = hi; hi *= 2; if (hi > 1e6) return; }
        for (int it = 0; it < 200 && hi - lo > 1e-12 * hi; ++it)
        {
          const double mid = 0.5 * (lo + hi);
          (fisherTail(mid, dof) > target ? lo : hi) = mid;
        }
        p_hi = std::exp(-0.5 * lo) * (1.0 + 1e-9);
        const double k_max = L + 2.0 + 2.0 * ext;
        // The scale of the rounding, from the tolerance t_i mzStatistic()
        // measures each peak in (Da: frag_tol; ppm: tolAt, or 1 where that is
        // <= 0): the back-projections and centres round by ulps of the
        // largest |m/z| (a back-projection lies within k tolerances of a
        // peak), read in the smallest t, and a
        // Welford update multiplies a rounded residual by its peak's weight
        // while the deviation it pairs with may be measured in a t up to
        // t_max / t_min wider (one ppm span more). Da: a span of 1.
        double mz_max = 0, t_min = std::numeric_limits<double>::infinity(), t_max = 0;
        for (const auto& pk : s.spec)
        {
          const double mz = pk.getMZ(), t0 = tolAt(p, mz), t = p.tol_ppm ? (t0 > 0 ? t0 : 1.0) : t0;
          mz_max = std::max(mz_max, std::fabs(mz));
          t_min = std::min(t_min, t);
          t_max = std::max(t_max, t);
        }
        const double ratio = !(p.frag_tol > 0) || !(t_min > 0) ? std::numeric_limits<double>::infinity()
                           : ((mz_max + k_max * t_max) / t_min) * (t_max / t_min);
        slack = 8.0 * k_max * std::sqrt(k_max) * std::numeric_limits<double>::epsilon() * ratio;
        if (!std::isfinite(slack)) slack = std::numeric_limits<double>::infinity();
        stride = static_cast<size_t>(L + 2 + 2 * ext);
        pc.assign(static_cast<size_t>(2 + 2 * ext) * stride, -1.0);
        on = true;
      }

      /// pathTerms()'s complement p-value of a k-peak tag with c complemented peaks.
      double complP(int k, int c)
      {
        if (!use_compl) return 1.0;
        double& v = pc[static_cast<size_t>(k - L) * stride + static_cast<size_t>(c)];
        if (v >= 0) return v;
        const bool mp = complementMidpApplies(midp, static_cast<unsigned>(c));
        return v = c > 0 || mp ? complementPValue(static_cast<unsigned>(N), static_cast<unsigned>(K),
                                                  static_cast<unsigned>(k), static_cast<unsigned>(c), mp)
                               : 1.0;
      }

      /// Whether no tag of k peaks with a rank sum of at least rs, at most c
      /// complemented peaks and an m/z statistic of at least sse can be reported.
      bool pruned(int k, int32_t rs, int c, double sse)
      {
        if (k > N) return true;      // no path has more peaks than the spectrum
        const double base = tab->intensityP(k, N, rs) * complP(k, c);
        if (base < p_hi) return false;
        return base * tab->mzFidelityP(k, sse) >= p_hi;
      }

      /// Whether some completion of a partial path (at peak v, r residues to
      /// go, rank sum rs, cc complemented peaks and m/z spread m so far)
      /// might be reported.
      bool open(const Reach& R, const Param& p, uint32_t v, int r, bool gap_used, int32_t rs, int32_t cc,
                const MzSpread& m)
      {
        const size_t i = static_cast<size_t>(v) * R.w + static_cast<size_t>(r);
        const double sse = on ? m.lower(p, slack) : 0.0;
        const auto cls = [&](size_t cnt, int32_t mr, int32_t mc, int k0) {
          if (cnt == 0) return false;
          if (!on) return true;
          // Extension adds up to 2 * ext peaks of distinct ranks >= 1.
          for (int e = 0; e <= 2 * ext; ++e)
          {
            const int k = k0 + e;
            if (!pruned(k, rs + mr + e * (e + 1) / 2, std::min(cc + mc + e, k), sse)) return true;
          }
          return false;
        };
        // A full path has L + 1 peaks, L when one step is a gap.
        if (cls(R.cnt_a[i], R.rs_a[i], R.cc_a[i], gap_used ? L : L + 1)) return true;
        return !gap_used && !R.cnt_b.empty() && cls(R.cnt_b[i], R.rs_b[i], R.cc_b[i], L);
      }
    };
  }

  /// Everything that depends on the seed length -- the walk, extension,
  /// scoring and selection -- over a prepared spectrum and its graphs.
  static std::vector<Tag> tagWalk(const Prepared& s, const std::vector<Graph>& graphs,
                                  const Param& p, const Tables& tables, double multiplicity, bool prune)
  {
    std::vector<Tag> out;
    // scored and the DFS state below are scratch reused across paths, charges
    // and spectra: thread_local, since each OMP thread tags its own spectra, so
    // clear() keeps their capacity instead of allocating per spectrum -- and,
    // for the DFS stack, per start peak.
    static thread_local std::vector<Cand> cands;
    static thread_local std::vector<ScoredTag> scored;
    cands.clear();
    scored.clear();
    pathPeaks().clear();
    pathSteps().clear();
    complementCache().clear();
    size_t n_emitted = 0;   // seeds emit() pushed; all of them unless pruned
    // No E-value cutoff: every candidate can be reported, so emit() builds the
    // Tags directly (the pre-1.16.5 representation, no second scoring).
    const bool direct = !(p.max_evalue > 0);
    // A thread may run passes of both kinds (a no-cutoff main pass beside a
    // probe or the alkylation shadow pass with a cutoff). Each keeps only its
    // own buffers' capacity, so a thread never holds both representations at
    // their peak: the direct pass drops the candidate buffers, a cutoff pass
    // drops a Tag buffer grown far beyond what its survivors need.
    if (direct)
    {
      if (cands.capacity()) std::vector<Cand>().swap(cands);
      if (pathSteps().capacity()) std::vector<Step>().swap(pathSteps());
    }
    else if (scored.capacity() > SCORED_KEEP) std::vector<ScoredTag>().swap(scored);
    const Alphabet& A = tables.alphabet();

    // Exact pruning. n_seeds -- every seed the walk below enumerates, every
    // gap spelling counted -- multiplies every E-value, so it must not depend
    // on what is pruned: it is counted first, without walking or scoring
    // (Reach), and the walk then skips a partial path when no completion can
    // be reported (Bound): no completion at all, or none whose best case
    // meets the raw cutoff. Pruned paths would have been dropped by the cut
    // below; the rest are emitted, scored and ordered as before.
    //
    // Without a cutoff only dead ends could be skipped, which saves less than
    // the count costs: then the walk enumerates everything and emit() counts,
    // as before (unpruned, the count is still taken, to check it).
    // A gap penalty of +inf (library only; the CLI takes finite values) makes
    // the selection's raw E-value inf / inf: no cut, so no pruning either.
    const bool pruning = prune && p.max_evalue > 0 && std::isfinite(p.gap_penalty);
    static thread_local std::vector<Reach> reach;
    static thread_local Bound bound;
    if (reach.size() < static_cast<size_t>(s.n_frag_charges)) reach.resize(static_cast<size_t>(s.n_frag_charges));
    size_t n_seeds = 0;
    if (pruning || !prune)
      for (int z = 1; z <= s.n_frag_charges; ++z)
      {
        Reach& R = reach[static_cast<size_t>(z) - 1];
        R.build(s, p, A, graphs[static_cast<size_t>(z) - 1], z);
        n_seeds = satAdd(n_seeds, R.seeds());
      }

    for (int z = 1; z <= s.n_frag_charges; ++z)
    {
      const Graph& g = graphs[static_cast<size_t>(z) - 1];
      const Reach& R = reach[static_cast<size_t>(z) - 1];
      if (pruning) bound.setup(s, p, tables, z, n_seeds, multiplicity);
      const unsigned bit = 1u << (z - 1);
      const auto compl_at = [&](uint32_t v) { return (s.has_compl[v] & bit) ? 1 : 0; };
      static thread_local std::vector<uint32_t> peaks, ext_peaks;
      static thread_local std::vector<Step> path, ext_path;
      // edge is a relative index over this node's ordinary edges followed by its
      // gap edges, so one counter walks both arrays.
      struct Frame { uint32_t node, edge; };
      static thread_local std::vector<Frame> dfs_stack;
      // When pruning, the bound's inputs for each frame, kept in step with
      // dfs_stack: the path's rank sum, complemented peaks, summed step m/z
      // and m/z spread up to the frame's node. Apart from the walk's own
      // stack so the walk without a cutoff carries none of it.
      struct Partial { int32_t rs, cc; double cum; MzSpread mz; };
      static thread_local std::vector<Partial> partial;
      // The partial path one step further, to peak to over a step of m/z
      // `step`, a gap step restarting the spread's group.
      const auto extend = [&](uint32_t to, double step, bool gap) {
        const Partial& t = partial.back();
        Partial q{t.rs + s.rank[to], t.cc + compl_at(to), t.cum + step, t.mz};
        if (bound.on)
        {
          const double mz = s.spec[to].getMZ();
          if (gap) q.mz.restart(mz - q.cum, mzWeight(p, mz));
          else q.mz.add(mz - q.cum, mzWeight(p, mz));
        }
        return q;
      };

      for (uint32_t start = 0; start < s.spec.size(); ++start)
      {
        if (pruning)
        {
          const double mz0 = s.spec[start].getMZ();
          Partial q0{s.rank[start], compl_at(start), 0.0, MzSpread{}};
          q0.mz.add(mz0, mzWeight(p, mz0));
          if (!bound.open(R, p, start, p.tag_length, false, q0.rs, q0.cc, q0.mz)) continue;
          partial.clear();
          partial.push_back(q0);
        }
        dfs_stack.clear();
        peaks.clear(); path.clear();
        int n_res = 0;
        bool gap_used = false;
        peaks.push_back(start);
        dfs_stack.push_back({start, 0});
        // Pop the deepest step, undoing exactly what pushing it did. At most one
        // gap is ever on the path, so clearing the flag on its pop is sufficient.
        auto pop_step = [&]() {
          if (path.empty()) return;
          const Step sp = path.back();
          path.pop_back(); peaks.pop_back();
          n_res -= stepResidues(sp);
          if (sp.gap) gap_used = false;
        };
        const auto pop_frame = [&]() {
          dfs_stack.pop_back();
          if (pruning) partial.pop_back();
        };

        while (!dfs_stack.empty())
        {
          if (n_res == p.tag_length)
          {
            ext_peaks = peaks;
            ext_path = path;
            int grew = 0;
            if (p.max_extension > 0)
              grew = extendPath(s, p, A, g, ext_peaks, ext_path, z, true)
                   + extendPath(s, p, A, g, ext_peaks, ext_path, z, false);
            // The bound before extension covered every length it can reach;
            // now the extended path's own peaks are known.
            bool keep = true;
            if (pruning && grew > 0 && bound.on)
            {
              int32_t rs = 0, cc = 0;
              for (const uint32_t v : ext_peaks) { rs += s.rank[v]; cc += compl_at(v); }
              const int k = static_cast<int>(ext_peaks.size());
              keep = !bound.pruned(k, rs, cc, mzSpreadOf(s, p, A, ext_peaks, ext_path, z).lower(p, bound.slack));
            }
            // Rescore at the realised length: a seed's statistic does not
            // describe an extended tag, and the per-length nulls are already built.
            // Extension walks ordinary edges only, so gap_used says whether the
            // extended path is gapped.
            if (keep)
              emit(cands, direct ? &scored : nullptr, n_emitted, grew > 0, gap_used, s, p, tables, ext_peaks,
                   ext_path, z);
            pop_step(); pop_frame();
            continue;
          }

          const uint32_t node = dfs_stack.back().node;
          const uint32_t n_edges = g.off[node + 1] - g.off[node];
          const uint32_t n_gap_edges = g.goff.empty() ? 0u : g.goff[node + 1] - g.goff[node];
          if (dfs_stack.back().edge >= n_edges + n_gap_edges)
          {
            pop_frame();
            pop_step();
            continue;
          }
          const uint32_t ei = dfs_stack.back().edge++;

          if (ei < n_edges)
          {
            const uint32_t e = g.off[node] + ei;
            const uint32_t to = g.dst[e];
            if (pruning)
            {
              const Partial q = extend(to, A.res[g.res[e]].mass / z, false);
              if (!bound.open(R, p, to, p.tag_length - n_res - 1, gap_used, q.rs, q.cc, q.mz)) continue;
              partial.push_back(q);
            }
            peaks.push_back(to);
            path.push_back(Step{0, g.res[e], false, false});
            ++n_res;
            dfs_stack.push_back({to, 0});
          }
          else
          {
            // One gap per tag, and it must fit the remaining residue budget --
            // otherwise a gap taken at length-1 would overshoot to length+1 and
            // silently return tags longer than asked for.
            if (gap_used || n_res + 2 > p.tag_length) continue;
            const uint32_t e = g.goff[node] + (ei - n_edges);
            const uint32_t to = g.gdst[e];
            if (pruning)
            {
              const Partial q = extend(to, A.pairs[g.gpair[e]].mass / z, true);
              if (!bound.open(R, p, to, p.tag_length - n_res - 2, true, q.rs, q.cc, q.mz)) continue;
              partial.push_back(q);
            }
            peaks.push_back(to);
            path.push_back(Step{g.gpair[e], 0, true, false});
            n_res += 2;
            gap_used = true;
            dfs_stack.push_back({to, 0});
          }
        }
      }
    }
    // Unpruned, the walk emits exactly the seeds Reach counted.
    if (!prune && n_emitted != n_seeds)
      throw std::logic_error("FASTag: seed count " + std::to_string(n_seeds) + " != " + std::to_string(n_emitted) + " emitted");
    if (!pruning) n_seeds = n_emitted;

    // E-value: the combined p-value times the number of candidates. It would be
    // the expected number of tags this good by chance (by linearity of
    // expectation, whatever the dependence between tags) if each p-value were
    // calibrated; fisher() says why it is not, and on random spectra the count
    // is off in either direction depending on tolerance and gaps. A ranking
    // score, therefore.
    //
    // Gapped tags additionally pay for the larger space their gap searched
    // (Param::gap_penalty). n_seeds cannot do that: it is one factor for every
    // tag of the spectrum, so it never reorders them, and the distortion --
    // gapped tags outranking contiguous ones they should sit below -- is within
    // a spectrum. A tag carries at most one gap (the DFS sets gap_used and
    // extension does not cross gaps), so the penalty applies once.
    const double gap_penalty = std::max(1.0, p.gap_penalty);
    //
    // Only candidates the selection below can report become Tags: under the
    // raw cutoff (it skips the rest) and not past its early exit (sorted by E,
    // the first tag past max_evalue * gap_penalty ends it, so no later one is
    // reported). Both tests are the selection's own expressions on the same
    // doubles. Survivors keep their candidate order, and a stable sort of a
    // subset keeps the relative order the subset has in the stable sort of the
    // whole, so the output is that of scoring and sorting every candidate.
    static thread_local PathTerms pt;
    static thread_local std::vector<uint32_t> mat_peaks;
    static thread_local std::vector<Step> mat_path;
    const std::vector<uint32_t>& flat_peaks = pathPeaks();
    const std::vector<Step>& flat_steps = pathSteps();
    if (direct)
      for (ScoredTag& cand : scored)
      {
        cand.tag.evalue *= static_cast<double>(std::max<size_t>(n_seeds, 1));
        if (multiplicity != 1.0) cand.tag.evalue *= multiplicity;
        if (cand.tag.gapped) cand.tag.evalue *= gap_penalty;
      }
    for (Cand& c : cands)
    {
      c.evalue *= static_cast<double>(std::max<size_t>(n_seeds, 1));
      // 1.12 #6: H precursor hypotheses tagged for this spectrum (Bonferroni),
      // before the cut and the cap below. 1 (the default) is skipped, so the
      // 1.11 doubles are untouched.
      if (multiplicity != 1.0) c.evalue *= multiplicity;
      if (c.gapped) c.evalue *= gap_penalty;
      if (p.max_evalue > 0)
      {
        if (c.evalue > p.max_evalue * gap_penalty) continue;
        const double raw = c.gapped ? c.evalue / gap_penalty : c.evalue;
        if (raw > p.max_evalue) continue;
      }
      // The ranking's keys only (scoreSpelling()'s seq and low_mz are these
      // same values); the Tag is built when the selection below reaches the
      // candidate, and most it never reaches (the cap ends it).
      ScoredTag st;
      mat_path.assign(flat_steps.begin() + c.soff, flat_steps.begin() + c.soff + c.sn);
      st.tag.seq = spell(A, mat_path);
      st.tag.evalue = c.evalue;
      st.tag.low_mz = s.spec[flat_peaks[c.off]].getMZ();
      st.tag.gapped = c.gapped;
      st.tag.charge = c.charge;
      st.off = c.off; st.n = c.n; st.soff = c.soff; st.sn = c.sn;
      st.extended = c.extended;
      st.built = false;
      scored.push_back(std::move(st));
    }
    const auto build = [&](ScoredTag& c) {
      if (c.built) return;
      mat_peaks.assign(flat_peaks.begin() + c.off, flat_peaks.begin() + c.off + c.n);
      mat_path.assign(flat_steps.begin() + c.soff, flat_steps.begin() + c.soff + c.sn);
      pathTerms(s, tables, mat_peaks, c.tag.charge, pt);
      const double e = c.tag.evalue;
      c.tag = scoreSpelling(s, p, tables, mat_peaks, mat_path, c.tag.charge, pt);
      c.tag.extended = c.extended;
      c.tag.evalue = e;
      c.built = true;
    };

    // stable_sort, not sort: the comparator is not total (it ignores charge and
    // the flanks), so only stability makes the survivor among equals
    // well-defined. Sorted as indices, not objects: merging whole ScoredTags
    // moves a string and vectors per step, a measurable share of worker CPU.
    const auto rank_cmp = [](const Tag& a, const Tag& b) {
      if (a.evalue != b.evalue) return a.evalue < b.evalue;
      if (a.seq != b.seq) return a.seq < b.seq;
      return a.low_mz < b.low_mz;
    };
    const auto by_rank_cmp = [&](uint32_t a, uint32_t b) { return rank_cmp(scored[a].tag, scored[b].tag); };
    static thread_local std::vector<uint32_t> by_rank;
    by_rank.resize(scored.size());
    std::iota(by_rank.begin(), by_rank.end(), 0u);
    std::stable_sort(by_rank.begin(), by_rank.end(), by_rank_cmp);

    // Drop tags identical in every reported field, before the output cap so the
    // cap counts distinct results. Extension reaches the same physical tag by
    // different N/C splits (28% of rows at extension 6). Keying on the exact
    // reported values, not rounded ones, keeps the few that genuinely differ.
    std::set<std::tuple<std::string, int, double, double>> seen;

    // -diversity selection state. Near-duplicate = SAME CHARGE, both tags
    // spelled by >= 4 peaks, sharing all but at most one peak -- adjacent-
    // offset re-reads and gap respellings of one ladder, deliberately NOT
    // b-vs-y reads, charge variants, or distal windows. The >=4 floor keeps
    // the rule out of the degenerate short-tag regime (2-peak tags would
    // merge on ANY shared peak). Deferral is demotion, never deletion:
    // deferred tags backfill in rank order, and the kept set is re-sorted by
    // the rank comparator so the header's ordered-by-E-value contract holds.
    // Both hold indices into scored.
    std::vector<uint32_t> div_kept, div_deferred;
    const std::vector<uint32_t>& flat = pathPeaks();
    auto near_dup = [&flat](const ScoredTag& a, const ScoredTag& b) {
      if (a.tag.charge != b.tag.charge) return false;
      if (a.n < 4 || b.n < 4) return false;
      // peaks ascend: every graph edge, and so every path, runs to higher m/z.
      const uint32_t* pa = flat.data() + a.off;   // size_t offsets (ScoredTag)
      const uint32_t* pb = flat.data() + b.off;
      size_t i = 0, j = 0, shared = 0;
      while (i < a.n && j < b.n)
      {
        if (pa[i] == pb[j]) { ++shared; ++i; ++j; }
        else if (pa[i] < pb[j]) ++i;
        else ++j;
      }
      return shared >= std::min<size_t>(a.n, b.n) - 1;
    };
    // A reported tag's path peaks (Tag::path_mz), ascending m/z.
    const auto with_path = [&flat, &s](ScoredTag& c) -> Tag& {
      c.tag.path_mz.resize(c.n);
      for (uint32_t k = 0; k < c.n; ++k) c.tag.path_mz[k] = s.spec[flat[c.off + k]].getMZ();
      return c.tag;
    };

    const TmtPseudo::Filter tmt_filter(p);
    for (const uint32_t i : by_rank)
    {
      ScoredTag& cand = scored[i];
      Tag& t = cand.tag;
      // The gap penalty ORDERS but does not FILTER. Tagging is a sensitive
      // prefilter: the cutoff answers "is this worth reporting at all" on the
      // uncorrected evidence, the corrected E-value "which should be tried
      // first". (Gating on the corrected value cost 19 points of recall on the
      // synthetic astral profile of bench/benchmark.cpp; ordering alone leaves
      // recall unchanged.) A tag carries
      // at most one gap, so dividing once undoes the penalty.
      //
      // The list is sorted by the CORRECTED value, so raw values along it are
      // not monotone: `continue`, not `break`, on the raw cutoff. The early exit
      // uses the looser bound max_evalue * gap_penalty, beyond which no tag can
      // pass either.
      if (p.max_evalue > 0 && t.evalue > p.max_evalue * gap_penalty) break;
      const double raw = t.gapped ? t.evalue / gap_penalty : t.evalue;
      if (p.max_evalue > 0 && raw > p.max_evalue) continue;
      build(cand);
      // After multiplicity/scoring, before deduplication and the output cap:
      // a removed artifact frees a slot without altering surviving E-values.
      if (tmt_filter.rejects(t)) continue;
      if (!seen.emplace(t.seq, t.charge, t.nterm_mass, t.cterm_mass).second) continue;
      if (!p.diversity || p.max_tag_count <= 0)
      {
        out.push_back(std::move(with_path(cand)));
        if (p.max_tag_count > 0 && static_cast<int>(out.size()) >= p.max_tag_count) break;
        continue;
      }
      // Diversity path: fill kept with non-near-duplicates first, park the
      // rest; both bounded at N so the walk still terminates early.
      const size_t N = static_cast<size_t>(p.max_tag_count);
      bool dup = false;
      for (const uint32_t k : div_kept)
        if (near_dup(scored[k], cand)) { dup = true; break; }
      if (!dup && div_kept.size() < N) div_kept.push_back(i);
      else if (div_deferred.size() < N) div_deferred.push_back(i);
      if (div_kept.size() >= N) break;
    }
    if (p.diversity && p.max_tag_count > 0)
    {
      for (const uint32_t d : div_deferred)
      {
        if (div_kept.size() >= static_cast<size_t>(p.max_tag_count)) break;
        div_kept.push_back(d);
      }
      std::stable_sort(div_kept.begin(), div_kept.end(), by_rank_cmp);
      for (const uint32_t k : div_kept) out.push_back(std::move(with_path(scored[k])));
    }
    return out;
  }

  /// tagWalk() with exact pruning. Built with FASTAG_PRUNE_SELFTEST, every
  /// spectrum is also tagged unpruned (whose walk checks the seed count) and
  /// the two tag lists must agree in every field.
  static std::vector<Tag> tagPrepared(const Prepared& s, const std::vector<Graph>& graphs,
                                      const Param& p, const Tables& tables, double multiplicity = 1.0)
  {
#ifndef FASTAG_PRUNE_SELFTEST
    return tagWalk(s, graphs, p, tables, multiplicity, true);
#else
    std::vector<Tag> a = tagWalk(s, graphs, p, tables, multiplicity, true);
    const std::vector<Tag> b = tagWalk(s, graphs, p, tables, multiplicity, false);
    const auto same = [](const Tag& x, const Tag& y) {
      return x.seq == y.seq && x.n_res == y.n_res && x.nterm_mass == y.nterm_mass && x.cterm_mass == y.cterm_mass
          && x.charge == y.charge && x.p_intensity == y.p_intensity && x.p_mzfidelity == y.p_mzfidelity
          && x.p_complement == y.p_complement && x.evalue == y.evalue && x.min_conf == y.min_conf
          && x.mean_conf == y.mean_conf && x.res_conf == y.res_conf && x.extended == y.extended && x.gapped == y.gapped
          && x.low_mz == y.low_mz && x.high_mz == y.high_mz && x.res_mass == y.res_mass && x.peak_tic == y.peak_tic
          && x.path_mz == y.path_mz && x.step_res == y.step_res && x.ion_series == y.ion_series;
    };
    bool ok = a.size() == b.size();
    for (size_t i = 0; ok && i < a.size(); ++i) ok = same(a[i], b[i]);
    if (!ok) throw std::logic_error("FASTag: pruned tags differ from unpruned (" + std::to_string(a.size()) + " vs "
                                    + std::to_string(b.size()) + ")");
    return a;
#endif
  }

  // ------------------------------------------------------------------ API

  double complementPValue(unsigned N, unsigned K, unsigned n, unsigned obs, bool midp)
  {
    // The support is [max(0, n+K-N), min(K, n)], not [0, n]: when most peaks
    // are complemented, a tag CANNOT have few. Boost throws on an argument
    // outside it, so resolve the ends analytically instead of clamping into
    // a distribution that does not cover them.
    const unsigned lo = (n + K > N) ? n + K - N : 0u;
    const unsigned hi = std::min(K, n);
    if (!midp)
    {
      if (obs <= lo) return 1.0;   // cannot do worse; no evidence
      if (obs > hi)  return 0.0;   // impossible under the null
      boost::math::hypergeometric_distribution<double> h(K, n, N);
      return boost::math::cdf(boost::math::complement(h, obs - 1u));
    }
    if (obs < lo) return 1.0;
    if (obs > hi) return 0.0;
    boost::math::hypergeometric_distribution<double> h(K, n, N);
    // P(X > obs) + P(X = obs)/2; at obs == hi the first term is 0.
    const double above = obs < hi ? boost::math::cdf(boost::math::complement(h, obs)) : 0.0;
    return above + 0.5 * boost::math::pdf(h, obs);
  }

  std::vector<int> complementPopulation(const MSSpectrum& in, double precursor_mz, int charge,
                                        const Param& p)
  {
    if (in.empty() || !(precursor_mz > 0) || !std::isfinite(precursor_mz)) return {};
    if (charge <= 0) charge = 2;
    const Prepared s = prepare(in, precursor_mz, charge, p, ComplementSpec::fromParam(p));
    std::vector<int> out = s.n_with_compl;
    out[0] = static_cast<int>(s.spec.size());
    return out;
  }

  MSSpectrum preparedPeaks(const MSSpectrum& in, double precursor_mz, int charge, const Param& p)
  {
    if (in.empty() || !(precursor_mz > 0) || !std::isfinite(precursor_mz)) return {};
    if (charge <= 0) charge = 2;
    return prepare(in, precursor_mz, charge, p, ComplementSpec::fromParam(p)).spec;
  }

  MSSpectrum preparedPeaksHybrid(const MSSpectrum& in, double precursor_mz, int charge, const Param& p_by,
                                 const Param& p_cz)
  {
    const MSSpectrum a = preparedPeaks(in, precursor_mz, charge, p_by);
    const MSSpectrum b = preparedPeaks(in, precursor_mz, charge, p_cz);
    MSSpectrum u;
    u.reserve(a.size() + b.size());
    const auto by_mz = [](const Peak1D& x, const Peak1D& y) { return x.getMZ() < y.getMZ(); };
    std::merge(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(u), by_mz);
    u.erase(std::unique(u.begin(), u.end(), [](const Peak1D& x, const Peak1D& y) { return x.getMZ() == y.getMZ(); }),
            u.end());
    return u;
  }

  namespace
  {
    /// The census facts of a prepared spectrum (SpectrumDiag).
    void fillDiag(SpectrumDiag* diag, const Prepared& s, bool enough)
    {
      if (!diag) return;
      diag->prepared = true;
      diag->n_kept = s.spec.size();
      diag->n_compl = s.n_with_compl.size() > 1 ? static_cast<std::size_t>(s.n_with_compl[1]) : 0;
      diag->enough_peaks = enough;
    }
    void countEdges(SpectrumDiag* diag, const std::vector<Graph>& graphs)
    {
      if (!diag) return;
      for (const Graph& g : graphs) diag->n_edges += g.dst.size();
    }
  }

  std::vector<Tag> tagSpectrum(const MSSpectrum& in, double precursor_mz, int charge,
                               const Param& p, const Tables& tables, SpectrumDiag* diag,
                               double multiplicity)
  {
    if (diag) *diag = SpectrumDiag{};
    // !(x > 0): NaN must not pass. A NaN precursor turned off the precursor
    // cut and the complements and reported nterm_mass max(0, NaN) = 0, a false
    // N-terminal claim; +inf reported nterm_mass inf.
    if (diag) diag->bad_precursor = !(precursor_mz > 0) || !std::isfinite(precursor_mz);
    if (p.tag_length < 1 || in.empty() || !(precursor_mz > 0) || !std::isfinite(precursor_mz)) return {};
    if (charge <= 0) charge = 2;

    const Prepared s = prepare(in, precursor_mz, charge, p, tables.complement());
    const bool enough = s.spec.size() >= minPeaks(p);
    fillDiag(diag, s, enough);
    if (!enough) return {};
    const std::vector<Graph> graphs = buildGraphs(s, p, tables.alphabet());
    countEdges(diag, graphs);
    return tagPrepared(s, graphs, p, tables, multiplicity);
  }

  std::vector<std::vector<Tag>> tagSpectrum(const MSSpectrum& in, double precursor_mz, int charge,
                                            const std::vector<Param>& params,
                                            const std::vector<Tables>& tables,
                                            SpectrumDiag* diag, double multiplicity)
  {
    if (diag) *diag = SpectrumDiag{};
    std::vector<std::vector<Tag>> out(params.size());
    if (diag) diag->bad_precursor = !(precursor_mz > 0) || !std::isfinite(precursor_mz);
    if (params.empty() || in.empty() || !(precursor_mz > 0) || !std::isfinite(precursor_mz)) return out;
    if (charge <= 0) charge = 2;

    // Neither the preprocessing nor the graphs read tag_length, so one of each
    // serves every length; built only once some length has enough peaks.
    const Prepared s = prepare(in, precursor_mz, charge, params[0], tables[0].complement());
    std::vector<Graph> graphs;
    bool enough = false;
    for (size_t i = 0; i < params.size(); ++i)
    {
      if (params[i].tag_length < 1 || s.spec.size() < minPeaks(params[i])) continue;
      enough = true;
      if (graphs.empty())
      {
        graphs = buildGraphs(s, params[0], tables[0].alphabet());
        countEdges(diag, graphs);
      }
      out[i] = tagPrepared(s, graphs, params[i], tables[i], multiplicity);
    }
    fillDiag(diag, s, enough);
    return out;
  }

  std::vector<Tag> mergeLengths(std::vector<std::vector<Tag>> per_length)
  {
    using Key = std::tuple<std::string, int, double, double, bool>;
    const auto key = [](const Tag& t) {
      return Key(t.seq, t.charge, t.nterm_mass, t.cterm_mass, t.gapped);
    };
    std::map<Key, std::pair<double, size_t>> winner;  // best E-value, its length's index
    for (size_t i = 0; i < per_length.size(); ++i)
      for (const Tag& t : per_length[i])
      {
        const auto [it, fresh] = winner.try_emplace(key(t), t.evalue, i);
        if (!fresh && t.evalue < it->second.first) it->second = {t.evalue, i};
      }
    std::vector<Tag> rows;
    for (size_t i = 0; i < per_length.size(); ++i)
      for (Tag& t : per_length[i])
        if (winner.at(key(t)).second == i) rows.push_back(std::move(t));
    return rows;
  }

  std::vector<Tag> mergeSeriesPasses(std::vector<Tag> by, std::vector<Tag> cz, size_t cap)
  {
    std::vector<Tag> rows = std::move(by);
    rows.reserve(rows.size() + cz.size());
    for (Tag& t : cz) rows.push_back(std::move(t));
    std::stable_sort(rows.begin(), rows.end(), [](const Tag& a, const Tag& b) { return a.evalue < b.evalue; });
    if (cap > 0 && rows.size() > cap) rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(cap), rows.end());
    return rows;
  }

  namespace
  {
    /// A read-only run of T: what liesIn() compares, cut from flat buffers.
    template <class T>
    struct Run
    {
      const T* p = nullptr;
      size_t n = 0;
      bool empty() const { return n == 0; }
      size_t size() const { return n; }
      const T* begin() const { return p; }
      const T* end() const { return p + n; }
      const T& operator[](size_t i) const { return p[i]; }
    };

    /// Append the residues of a tag sequence as written, one token each: a
    /// letter and its inline modification ("M[Oxidation]").
    void residueTokens(const std::string& seq, std::vector<std::string_view>& out)
    {
      for (size_t i = 0; i < seq.size();)
      {
        size_t j = i + 1;
        if (j < seq.size() && seq[j] == '[')
        {
          int depth = 0;
          for (; j < seq.size(); ++j)
          {
            if (seq[j] == '[') ++depth;
            else if (seq[j] == ']' && --depth == 0) { ++j; break; }
          }
        }
        out.emplace_back(seq.data() + i, j - i);
        i = j;
      }
    }
    /// Append a tag's residues per path step, ascending m/z (Tag::step_res);
    /// a tag without them reads one residue per step if that fits its @p
    /// n_tok residues. Nothing appended: unknown (fewer than two peaks, or no
    /// fit).
    void stepCounts(const Tag& t, size_t n_tok, std::vector<uint8_t>& out)
    {
      if (t.path_mz.size() < 2) return;
      const size_t steps = t.path_mz.size() - 1;
      if (t.step_res.size() == steps)
      {
        size_t sum = 0;
        for (const uint8_t c : t.step_res) sum += c;
        if (sum == n_tok) out.insert(out.end(), t.step_res.begin(), t.step_res.end());
        return;
      }
      if (n_tok == steps) out.insert(out.end(), steps, uint8_t{1});
    }
    /// Whether row a lies in row b: a's path peaks a contiguous run of b's
    /// and, on those peaks, b reads a's residues step by step. seq runs from
    /// the high m/z end (spell()), so b's residues on its steps k .. k+n-1
    /// start after the residues of its steps above k+n-1.
    bool liesIn(const std::vector<double>& pa, Run<uint8_t> ca, Run<std::string_view> ta,
                const std::vector<double>& pb, Run<uint8_t> cb, Run<std::string_view> tb)
    {
      if (ca.empty() || cb.empty() || pa.size() > pb.size()) return false;
      const auto it = std::search(pb.begin(), pb.end(), pa.begin(), pa.end());
      if (it == pb.end()) return false;  // path_mz ascends strictly: the offset is unique
      const size_t k = static_cast<size_t>(it - pb.begin());
      const size_t n = ca.size();
      if (!std::equal(ca.begin(), ca.end(), cb.begin() + static_cast<std::ptrdiff_t>(k))) return false;
      size_t off = 0;
      for (size_t j = k + n; j < cb.size(); ++j) off += cb[j];
      return off + ta.size() <= tb.size()
          && std::equal(ta.begin(), ta.end(), tb.begin() + static_cast<std::ptrdiff_t>(off));
    }
  }

  std::vector<char> subsumedTags(const std::vector<Tag>& tags, const std::vector<std::uint8_t>& hyp,
                                 const std::vector<char>& eligible)
  {
    // ponytail: O(n^2) pairs per spectrum; n is at most max_tags x seed
    // lengths x precursor hypotheses (x 2 passes of a hybrid spectrum share
    // that cap), a few hundred rows at the most.
    const size_t n = tags.size();
    std::vector<char> out(n, 0);
    if (n < 2) return out;
    // Every row's tokens and step counts, in two flat buffers reused per
    // thread (row i: [tok_off[i], tok_off[i + 1]) and likewise for cnt).
    static thread_local std::vector<std::string_view> tok_buf;
    static thread_local std::vector<uint8_t> cnt_buf;
    static thread_local std::vector<size_t> tok_off, cnt_off;
    tok_buf.clear(); cnt_buf.clear();
    tok_off.assign(1, 0); cnt_off.assign(1, 0);
    for (size_t i = 0; i < n; ++i)
    {
      residueTokens(tags[i].seq, tok_buf);
      stepCounts(tags[i], tok_buf.size() - tok_off.back(), cnt_buf);
      tok_off.push_back(tok_buf.size());
      cnt_off.push_back(cnt_buf.size());
    }
    const auto tok = [&](size_t i) {
      return Run<std::string_view>{tok_buf.data() + tok_off[i], tok_off[i + 1] - tok_off[i]};
    };
    const auto cnt = [&](size_t i) { return Run<uint8_t>{cnt_buf.data() + cnt_off[i], cnt_off[i + 1] - cnt_off[i]}; };
    const auto takes_part = [&](size_t i) { return eligible.empty() || eligible[i]; };
    const auto hyp_of = [&](size_t i) { return hyp.empty() ? 0 : static_cast<int>(hyp[i]); };
    // An unscored row (NaN E-value) counts as +infinity: it licenses no drop
    // of a scored row, and any container licenses its drop. One total order
    // keeps the rule transitive.
    const auto ev = [&](size_t i) {
      const double e = tags[i].evalue;
      return std::isnan(e) ? std::numeric_limits<double>::infinity() : e;
    };
    for (size_t a = 0; a < n; ++a)
    {
      if (!takes_part(a)) continue;
      const Tag& A = tags[a];
      for (size_t b = 0; b < n && !out[a]; ++b)
      {
        if (b == a || !takes_part(b)) continue;
        const Tag& B = tags[b];
        if (A.charge != B.charge || A.ion_series != B.ion_series || hyp_of(a) != hyp_of(b)) continue;
        if (!eligible.empty() && eligible[a] != eligible[b]) continue;  // another hit class
        if (!liesIn(A.path_mz, cnt(a), tok(a), B.path_mz, cnt(b), tok(b))) continue;
        // A lies in B. If B lies in A as well they are duplicates: the
        // better E-value (then the earlier row) is the one kept. Otherwise B
        // is longer, and A gives way only to a B at least as significant:
        // E(B) <= E(A).
        const bool dup = A.path_mz.size() == B.path_mz.size() && tok(a).size() == tok(b).size();
        if (dup && (ev(a) < ev(b) || (!(ev(b) < ev(a)) && a < b))) continue;
        if (!dup && !(ev(b) <= ev(a))) continue;
        out[a] = 1;
      }
    }
    return out;
  }
}
