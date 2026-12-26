// SILAC from MS1 precursor pairs (FASTAG_LABEL_FORMAT=5). See SilacPairs.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "SilacPairs.h"

#include <OpenMS/CHEMISTRY/ISOTOPEDISTRIBUTION/CoarseIsotopePatternGenerator.h>
#include <OpenMS/CONCEPT/Constants.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace FASTag::SilacPairs
{
  namespace
  {
    const double PROTON = OpenMS::Constants::PROTON_MASS_U;
    constexpr int MAX_ISO_TABLE = 25;
    constexpr double TABLE_STEP = 25.0, TABLE_MAX = 15000.0;

    // Averagine I(k)/I(0) by mass, every TABLE_STEP Da, linear in between.
    const std::vector<std::array<double, MAX_ISO_TABLE>>& averagineTable()
    {
      static const std::vector<std::array<double, MAX_ISO_TABLE>> t = [] {
        std::vector<std::array<double, MAX_ISO_TABLE>> out;
        OpenMS::CoarseIsotopePatternGenerator gen(MAX_ISO_TABLE);
        for (double m = 0; m <= TABLE_MAX + 0.5; m += TABLE_STEP)
        {
          std::array<double, MAX_ISO_TABLE> row{};
          if (m < 50) { row[0] = 1.0; out.push_back(row); continue; }
          const OpenMS::IsotopeDistribution d = gen.estimateFromPeptideWeight(m);
          const double i0 = d.size() > 0 ? d[0].getIntensity() : 0.0;
          for (int k = 0; k < MAX_ISO_TABLE && static_cast<std::size_t>(k) < d.size(); ++k)
            row[static_cast<std::size_t>(k)] = i0 > 0 ? d[static_cast<std::size_t>(k)].getIntensity() / i0 : 0.0;
          out.push_back(row);
        }
        return out;
      }();
      return t;
    }

    std::string g(double v, int prec = 3)
    {
      char b[64];
      std::snprintf(b, sizeof b, "%.*g", prec, v);
      return b;
    }
    std::string u(std::uint64_t v) { return std::to_string(v); }

    // Sum of the intensities within [lo, hi] (and |im - q_im| <= w when both are given).
    double extract(const double* mz, const float* in, const float* im, std::size_t n, double lo, double hi,
                   double q_im, double w)
    {
      const double* b = std::lower_bound(mz, mz + n, lo);
      double sum = 0;
      if (im && q_im >= 0)
      {
        for (const double* p = b; p != mz + n && *p <= hi; ++p)
        {
          const std::size_t i = static_cast<std::size_t>(p - mz);
          if (std::fabs(static_cast<double>(im[i]) - q_im) <= w) sum += static_cast<double>(in[i]);
        }
      }
      else
      {
        for (const double* p = b; p != mz + n && *p <= hi; ++p) sum += static_cast<double>(in[p - mz]);
      }
      return sum;
    }
  }

  const std::array<Label, NUM_LABELS>& labels()
  {
    static const std::array<Label, NUM_LABELS> l{{{"Lys4", 'K', 4.025107},
                                                  {"Arg6 or Lys6", 'R', 6.020129},
                                                  {"Lys8", 'K', 8.014199},
                                                  {"Arg10", 'R', 10.008269}}};
    return l;
  }

  const std::array<double, 7>& y1Masses()
  {
    // y1 = residue + H2O + proton
    static const std::array<double, 7> m = [] {
      const double h2o = 18.0105646863, p = OpenMS::Constants::PROTON_MASS_U, K = 128.09496, R = 156.10111;
      return std::array<double, 7>{K + h2o + p, K + 4.025107 + h2o + p, K + 8.014199 + h2o + p,
                                   R + h2o + p, R + 6.020129 + h2o + p, R + 10.008269 + h2o + p, K + 6.020129 + h2o + p};
    }();
    return m;
  }

  std::uint8_t y1Flags(const double* mz, const float* in, std::size_t n, double ppm, double min_rel)
  {
    if (n == 0) return 0;
    const float base = *std::max_element(in, in + n);
    if (!(base > 0)) return 0;
    auto seen = [&](double c) {
      const double tol = c * ppm * 1e-6;
      for (const double* p = std::lower_bound(mz, mz + n, c - tol); p != mz + n && *p <= c + tol; ++p)
        if (in[p - mz] > 0 && in[p - mz] >= min_rel * base) return true;
      return false;
    };
    std::uint8_t f = 0;
    for (std::size_t i = 0; i < y1Masses().size(); ++i)
      if (seen(y1Masses()[i])) f |= static_cast<std::uint8_t>(1u << i);
    // The R+10 y1 (185.1272) is 6.7 ppm from the b2 ion of A+L/I (185.1285); that b2 comes with its a2 (b2 - CO).
    constexpr double A2_AL = 71.03711 + 113.08406 + 1.007276 - 27.994915;
    if (seen(A2_AL)) f = static_cast<std::uint8_t>((f & ~(1u << 5)) | Y1_AL);
    return f;
  }

  std::array<Shift, NUM_SHIFTS> shifts(double decoy_offset)
  {
    std::array<Shift, NUM_SHIFTS> out{};
    std::size_t i = 1;
    for (int l = 0; l < NUM_LABELS; ++l)
      for (int n = 1; n <= MAX_N; ++n)
        for (int sign : {1, -1})
          for (int kind = 0; kind < NUM_KINDS; ++kind)
          {
            const double base = n * labels()[static_cast<std::size_t>(l)].delta;
            const double off = kind == 0 ? 0.0 : (kind == 1 ? -decoy_offset : decoy_offset);
            out[i++] = Shift{l, n, sign, kind, sign * (base + off)};
          }
    return out;
  }

  double averagineRatio(double mass, int k)
  {
    if (k < 0 || k >= MAX_ISO_TABLE) return 0.0;
    if (k == 0) return 1.0;
    const auto& t = averagineTable();
    const double x = std::clamp(mass, 0.0, TABLE_MAX) / TABLE_STEP;
    const std::size_t i = std::min(static_cast<std::size_t>(x), t.size() - 2);
    const double f = x - static_cast<double>(i);
    return (1 - f) * t[i][static_cast<std::size_t>(k)] + f * t[i + 1][static_cast<std::size_t>(k)];
  }

  Evaluated evaluate(const Query& q, const Accum& a, const Settings& s, const std::array<Shift, NUM_SHIFTS>& sh)
  {
    Evaluated e;
    e.z = q.z;
    e.rt = q.rt;
    e.im = q.im;
    e.ends = q.ends;
    e.y1 = q.y1;
    e.lowres = q.lowres;
    e.group = q.group;
    e.inferred = q.inferred;
    e.half = a.half;
    e.scans = a.scans;
    e.mono = q.mz;
    if (q.z < std::max(1, s.z_min) || a.scans == 0) return e;
    const double z = q.z;
    auto Y = [&](int shift, int j) -> double {
      if (j < ISO_LO || j > ISO_HI) return 0.0;
      return a.sy[static_cast<std::size_t>(shift)][static_cast<std::size_t>(j - ISO_LO)];
    };
    // The monoisotopic peak: one or two isotopes below the stated m/z when the
    // peak there is what an envelope starting there would give.
    const double m_stated = (q.mz - PROTON) * z;
    int r = 0;
    for (int step = 0; step < 2; ++step)
    {
      const double here = Y(0, r), below = Y(0, r - 1);
      const double a1 = averagineRatio(m_stated + (r - 1) * C13_DELTA, 1);
      if (here > 0 && below > 0 && a1 > 0 && below >= s.pre_max * here / a1 && r - 2 >= ISO_LO) --r;
      else break;
    }
    const double P0 = Y(0, r), P1 = Y(0, r + 1), P2 = Y(0, r + 2), Pm = Y(0, r - 1);
    e.pmax = std::max(P0, P1);
    e.p0 = P0;
    e.p1 = P1;
    if (!(P0 > 0 && P1 > 0)) return e;
    const int jstar = P1 > P0 ? r + 1 : r;
    const std::size_t js = static_cast<std::size_t>(jstar - ISO_LO);
    // The precursor elutes as a peak: its apex over the lower of the mean of
    // the first two and of the last two scans of the window.
    double peak = 0;
    {
      const std::size_t ns = a.x.size();
      double apex = 0;
      for (const auto& v : a.x) apex = std::max(apex, static_cast<double>(v[js]));
      if (ns >= 5)
      {
        const double left = (a.x[0][js] + a.x[1][js]) / 2.0, right = (a.x[ns - 1][js] + a.x[ns - 2][js]) / 2.0;
        const double edge = std::min(left, right);
        peak = edge > 0 ? apex / edge : 1e9;
      }
    }
    if (peak < s.peak_ratio) return e;
    e.feature = true;
    e.mono = q.mz + r * C13_DELTA / z;
    const double M = (e.mono - PROTON) * z;
    const double n_sc = static_cast<double>(a.scans);
    const double Sx = a.sy[0][js], Sxx = a.syy[0][js];
    const double pn = std::sqrt(P0 * P0 + P1 * P1 + P2 * P2);
    for (int k = 1; k < NUM_SHIFTS; ++k)
    {
      const Shift& sf = sh[static_cast<std::size_t>(k)];
      const double Q0 = Y(k, r), Q1 = Y(k, r + 1), Q2 = Y(k, r + 2), Qm = Y(k, r - 1);
      if (!(Q0 > 0 && Q1 > 0)) continue;
      const double qn = std::sqrt(Q0 * Q0 + Q1 * Q1 + Q2 * Q2);
      const double cosv = (P0 * Q0 + P1 * Q1 + P2 * Q2) / (pn * qn);
      const double Sy = a.sy[static_cast<std::size_t>(k)][js], Syy = a.syy[static_cast<std::size_t>(k)][js],
                   Sxy = a.sxy[static_cast<std::size_t>(k)][js];
      const double num = n_sc * Sxy - Sx * Sy;
      const double den = std::sqrt(std::max(0.0, n_sc * Sxx - Sx * Sx) * std::max(0.0, n_sc * Syy - Sy * Sy));
      const double corr = den > 0 ? num / den : 0.0;
      const std::uint32_t both = a.both[static_cast<std::size_t>(k)][js];
      // Light and heavy forms.
      const bool prec_light = sf.sign > 0;
      const double L0 = prec_light ? P0 : Q0, L1 = prec_light ? P1 : Q1, L2 = prec_light ? P2 : Q2,
                   Lm = prec_light ? Pm : Qm;
      const double H0 = prec_light ? Q0 : P0, H1 = prec_light ? Q1 : P1, H2 = prec_light ? Q2 : P2,
                   Hm = prec_light ? Qm : Pm;
      const double shift_abs = std::fabs(sf.da);
      const double M_light = prec_light ? M : M - shift_abs;
      const double M_heavy = M_light + shift_abs;
      const int kk = static_cast<int>(std::lround(shift_abs / C13_DELTA));
      const double tail0 = L0 * averagineRatio(M_light, kk);
      const double tailm = L0 * averagineRatio(M_light, kk - 1);
      const double tail1 = L0 * averagineRatio(M_light, kk + 1), tail2 = L0 * averagineRatio(M_light, kk + 2);
      const double tail_ratio = tail0 > 0 ? H0 / tail0 : 1e9;
      const double a1h = averagineRatio(M_heavy - C13_DELTA, 1), a1l = averagineRatio(M_light - C13_DELTA, 1);
      const double pre_h = H0 > 0 && a1h > 0 ? std::max(0.0, Hm - tailm) / (H0 / a1h) : 1e9;
      const double pre_l = L0 > 0 && a1l > 0 ? Lm / (L0 / a1l) : 1e9;
      const double heavy = std::max(0.0, H0 - tail0) + std::max(0.0, H1 - tail1) + std::max(0.0, H2 - tail2);
      const double light = L0 + L1 + L2;
      bool match = cosv >= s.cos_min && corr >= s.corr_min && both >= static_cast<std::uint32_t>(s.scans_min) &&
                         tail_ratio >= s.tail_factor && pre_h <= s.pre_max && pre_l <= s.pre_max;
      if (match)
      {
        // Cross-talk: another shift within crosstalk_da in the same direction
        // whose partner is stronger takes it (Lys4 n = 2 is 0.036 Da from Lys8).
        for (int k2 = 1; k2 < NUM_SHIFTS && match; ++k2)
        {
          const Shift& s2 = sh[static_cast<std::size_t>(k2)];
          if (k2 == k || s2.sign != sf.sign || s2.kind != sf.kind || std::fabs(s2.da - sf.da) > s.crosstalk_da) continue;
          if (Y(k2, r) > Q0 && Y(k2, r + 1) > 0) match = false;  // a competitor with its first two isotopes
        }
      }
      if (match)
      {
        Match m;
        m.shift = k;
        m.light_mono = prec_light ? e.mono : e.mono - shift_abs / z;
        m.heavy = heavy;
        m.light = light;
        {
          const std::size_t jr = static_cast<std::size_t>(r - ISO_LO);
          const double wp = a.wy[0][jr], wq = a.wy[static_cast<std::size_t>(k)][jr];
          m.measured = wp > 0 && wq > 0 ? std::fabs(a.wmz[static_cast<std::size_t>(k)][jr] / wq - a.wmz[0][jr] / wp) * z : 0.0;
        }
        e.matches.push_back(m);
      }
    }
    return e;
  }

  // ---- Finder ------------------------------------------------------------

  struct Finder::Open
  {
    struct Sums
    {
      double y = 0, yy = 0, wy = 0, wmz = 0;
    };
    Query q;
    Accum a;                 // its sy, syy, wy and wmz are filled from sums when the query closes
    std::vector<Sums> sums;  // per position (Finder::offsets_)
    std::size_t from = 0, to = 0;  // the scans of the current batch it reads (Finder::flush_())
  };

  /// No retention time: not finite, or below 0 (OpenMS leaves one the file does not state at -1).
  static bool noRt(double rt) { return !std::isfinite(rt) || rt < 0; }

  Finder::Finder(std::vector<Query> queries, const Settings& s) : s_(s), sh_(shifts(s.decoy_offset)), q_(std::move(queries))
  {
    if (s_.infer_charge)
    {
      // Format 4: a precursor without a charge becomes one candidate per charge 2..z_infer_max.
      std::vector<Query> more;
      std::uint32_t g = 0;
      for (const Query& q : q_)
      {
        if (q.z != 0 || !std::isfinite(q.mz) || noRt(q.rt)) continue;
        ++chargeless_;
        ++g;
        for (int z = std::max(2, s_.z_min); z <= s_.z_infer_max; ++z)
        {
          Query c = q;
          c.z = z;
          c.group = g;
          c.inferred = true;
          more.push_back(c);
        }
      }
      q_.erase(std::remove_if(q_.begin(), q_.end(), [](const Query& q) { return q.z == 0; }), q_.end());
      q_.insert(q_.end(), more.begin(), more.end());
    }
    const std::size_t n0 = q_.size();
    q_.erase(std::remove_if(q_.begin(), q_.end(), [&](const Query& q) { return q.z < std::max(1, s_.z_min); }), q_.end());
    const std::size_t n_low = n0 - q_.size();
    // No retention time, no window: such a precursor is not looked up (counted with the low charges).
    const std::size_t n1 = q_.size();
    q_.erase(std::remove_if(q_.begin(), q_.end(), [](const Query& q) { return noRt(q.rt) || !std::isfinite(q.mz); }),
             q_.end());
    bad_rt_ = n1 - q_.size();
    low_charge_ = n_low;
    // A total order, so the result does not depend on the order the threads collected the queries in.
    std::sort(q_.begin(), q_.end(), [](const Query& a, const Query& b) {
      if (a.rt != b.rt) return a.rt < b.rt;
      if (a.mz != b.mz) return a.mz < b.mz;
      if (a.z != b.z) return a.z < b.z;
      if (a.im != b.im) return a.im < b.im;
      if (a.ends != b.ends) return a.ends < b.ends;
      if (a.y1 != b.y1) return a.y1 < b.y1;
      return a.group < b.group;
    });
    averagineTable();  // built once, before any parallel use
    // The positions to read: a label's decoys sit one isotope away from it, so most are shared between shifts.
    std::vector<std::array<double, 3>> all;  // offset (Da), shift, isotope
    for (std::size_t k = 0; k < static_cast<std::size_t>(NUM_SHIFTS); ++k)
      for (int j = ISO_LO; j <= ISO_HI; ++j)
        all.push_back({sh_[k].da + j * C13_DELTA, static_cast<double>(k), static_cast<double>(j - ISO_LO)});
    std::sort(all.begin(), all.end());
    for (const auto& a : all)
    {
      if (offsets_.empty() || a[0] - offsets_.back() > 1e-9) offsets_.push_back(a[0]);
      position_[static_cast<std::size_t>(a[1])][static_cast<std::size_t>(a[2])] = offsets_.size() - 1;
    }
  }

  Finder::~Finder() = default;

  void Finder::close_(double rt)
  {
    std::size_t k = 0;
    while (k < open_.size() && open_[k]->q.rt + s_.rt_window < rt) ++k;
    for (std::size_t i = 0; i < k; ++i)
    {
      Open& o = *open_[i];
      for (std::size_t s = 0; s < static_cast<std::size_t>(NUM_SHIFTS); ++s)
        for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j)
        {
          const Open::Sums& t = o.sums[position_[s][j]];
          o.a.sy[s][j] = t.y;
          o.a.syy[s][j] = t.yy;
          o.a.wy[s][j] = t.wy;
          o.a.wmz[s][j] = t.wmz;
        }
      done_.push_back(evaluate(o.q, o.a, s_, sh_));
    }
    open_.erase(open_.begin(), open_.begin() + static_cast<std::ptrdiff_t>(k));
  }

  /// One buffered MS1 scan: its peaks in m/z order and, with ion mobility, the same peaks in mobility bins.
  struct Finder::Scan
  {
    double rt = 0;
    std::vector<double> mz;
    std::vector<float> in, im;
    std::vector<std::size_t> bin_first;  // with ion mobility: bin b holds bin_*[bin_first[b], bin_first[b + 1])
    std::vector<double> bin_mz;
    std::vector<float> bin_in, bin_im;
  };

  namespace
  {
    // A batch ends at this many scans or peaks (about 16 bytes per peak, twice that with ion mobility).
    constexpr std::size_t BATCH_SCANS = 512, BATCH_PEAKS = std::size_t(1) << 22;
    // Below this many (query, scan) pairs a batch is summed on one thread: a parallel region costs more.
    constexpr std::size_t PARALLEL_MIN_PAIRS = 2048;
    constexpr std::size_t IM_BINS = 256;
  }

  void Finder::addMs1(double rt, const double* mz, const float* intensity, const float* im, std::size_t n)
  {
    if (noRt(rt)) return;  // an MS1 without a retention time cannot be placed
    ++ms1_;
    if (im) ++ms1_im_;
    const std::size_t s = buf_.size();  // this scan's index in the batch, if a query reads it
    // Queries whose window has passed: they read scans [from, s) of the batch and are evaluated at flush_(), in this
    // order (as close_() would).
    std::size_t k = 0;
    while (k < open_.size() && open_[k]->q.rt + s_.rt_window < rt) ++k;
    for (std::size_t i = 0; i < k; ++i)
    {
      open_[i]->to = s;
      events_.push_back({true, closing_.size()});
      closing_.push_back(std::move(open_[i]));
    }
    open_.erase(open_.begin(), open_.begin() + static_cast<std::ptrdiff_t>(k));
    while (next_ < q_.size() && q_[next_].rt - s_.rt_window <= rt)
    {
      if (q_[next_].rt + s_.rt_window < rt)
      {
        // Its window passed before this scan (no MS1 in it): evaluated as it is, never opened.
        events_.push_back({false, next_++});
        continue;
      }
      auto o = std::make_unique<Open>();
      o->q = q_[next_++];
      o->sums.resize(offsets_.size());
      o->from = s;
      open_.push_back(std::move(o));
    }
    // Queries whose window has passed already were closed above; those just
    // opened may still lie ahead (rt < q.rt - w is impossible here, q.rt + w < rt was closed).
    if (open_.empty())
    {
      if (buf_.empty() && events_.size() >= BATCH_SCANS) flush_();  // evaluations only: keep the queue short
      return;  // no query reads this scan
    }
    auto sc = std::make_unique<Scan>();
    sc->rt = rt;
    sc->mz.assign(mz, mz + n);
    sc->in.assign(intensity, intensity + n);
    if (im)
    {
      // With ion mobility: the peaks in bins of im_window, in m/z order within a bin, so that a query reads the few
      // bins its mobility window touches and not every mobility of the frame.
      sc->im.assign(im, im + n);
      const auto bin = [&](double v) -> std::size_t {
        const double t = v / s_.im_window;
        return !(t > 0) ? 0 : t < static_cast<double>(IM_BINS - 1) ? static_cast<std::size_t>(t) : IM_BINS - 1;
      };
      sc->bin_first.assign(IM_BINS + 1, 0);
      for (std::size_t i = 0; i < n; ++i) ++sc->bin_first[bin(static_cast<double>(im[i])) + 1];
      std::partial_sum(sc->bin_first.begin(), sc->bin_first.end(), sc->bin_first.begin());
      std::vector<std::size_t> at = sc->bin_first;
      sc->bin_mz.resize(n);
      sc->bin_in.resize(n);
      sc->bin_im.resize(n);
      for (std::size_t i = 0; i < n; ++i)
      {
        const std::size_t p = at[bin(static_cast<double>(im[i]))]++;
        sc->bin_mz[p] = mz[i];
        sc->bin_in[p] = intensity[i];
        sc->bin_im[p] = im[i];
      }
    }
    buf_.push_back(std::move(sc));
    buf_peaks_ += n;
    if (buf_.size() >= BATCH_SCANS || buf_peaks_ >= BATCH_PEAKS) flush_();
  }

  void Finder::accumulate_(Open& o, const Scan& sc) const
  {
    const double rt = sc.rt;
    const double* const mz = sc.mz.data();
    const float* const intensity = sc.in.data();
    const float* const im = sc.im.empty() ? nullptr : sc.im.data();
    const std::size_t n = sc.mz.size();
    const std::size_t n_pos = offsets_.size();
    const auto bin = [&](double v) -> std::size_t {
      const double t = v / s_.im_window;
      return !(t > 0) ? 0 : t < static_cast<double>(IM_BINS - 1) ? static_cast<std::size_t>(t) : IM_BINS - 1;
    };
    if (o.q.rt + s_.rt_window < rt) return;
    // Per position: the intensity within ppm, and the intensity and intensity x m/z within centroid_ppm.
    std::array<double, NUM_SHIFTS * NUM_ISO> v{}, cy{}, cmz{}, tol_lo, tol_hi, wt_lo, wt_hi;
    for (std::size_t u = 0; u < n_pos; ++u)
    {
      const double c = o.q.mz + offsets_[u] / o.q.z;
      const double tol = c * s_.ppm * 1e-6, wt = c * s_.centroid_ppm * 1e-6;
      tol_lo[u] = c - tol;
      tol_hi[u] = c + tol;
      wt_lo[u] = c - wt;
      wt_hi[u] = c + wt;
    }
    // One pass over peaks in m/z order: the positions ascend too.
    const auto pass = [&](const double* pmz, const float* pin, const float* pim, std::size_t pn) {
      const double* const end = pmz + pn;
      const double* first = nullptr;
      for (std::size_t u = 0; u < n_pos; ++u)
      {
        const double from = std::min(tol_lo[u], wt_lo[u]), to = std::max(tol_hi[u], wt_hi[u]);
        if (!first) first = std::lower_bound(pmz, end, from);
        while (first != end && *first < from) ++first;
        for (const double* p = first; p != end && *p <= to; ++p)
        {
          const std::size_t k = static_cast<std::size_t>(p - pmz);
          if (pim && std::fabs(static_cast<double>(pim[k]) - o.q.im) > s_.im_window) continue;
          const double y = static_cast<double>(pin[k]);
          if (*p >= tol_lo[u] && *p <= tol_hi[u]) v[u] += y;
          if (*p >= wt_lo[u] && *p <= wt_hi[u])
          {
            cy[u] += y;
            cmz[u] += y * *p;
          }
        }
      }
    };
    if (im && o.q.im >= 0)
      for (std::size_t b = bin(o.q.im - s_.im_window - 1e-9), e = bin(o.q.im + s_.im_window + 1e-9); b <= e; ++b)
        pass(sc.bin_mz.data() + sc.bin_first[b], sc.bin_in.data() + sc.bin_first[b], sc.bin_im.data() + sc.bin_first[b],
             sc.bin_first[b + 1] - sc.bin_first[b]);
    else pass(mz, intensity, nullptr, n);
    ++o.a.scans;
    if (o.q.inferred)
    {
      const double c = o.q.mz + C13_DELTA / (2.0 * o.q.z), tol = c * s_.ppm * 1e-6;
      o.a.half += extract(mz, intensity, im, n, c - tol, c + tol, o.q.im, s_.im_window);
    }
    for (std::size_t u = 0; u < n_pos; ++u)
    {
      if (!(v[u] > 0)) continue;  // no signal within ppm: adds nothing, and its centroid does not count
      Open::Sums& t = o.sums[u];
      t.y += v[u];
      t.yy += v[u] * v[u];
      t.wy += cy[u];
      t.wmz += cmz[u];
    }
    std::array<float, NUM_ISO> xv;
    for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j)
    {
      const double x = v[position_[0][j]];
      xv[j] = static_cast<float>(x);
      if (!(x > 0)) continue;
      for (std::size_t k = 0; k < static_cast<std::size_t>(NUM_SHIFTS); ++k)
      {
        const double y = v[position_[k][j]];
        o.a.sxy[k][j] += x * y;
        if (y > 0) ++o.a.both[k][j];
      }
    }
    o.a.x.push_back(xv);
  }

  void Finder::flush_()
  {
    // Every query that reads a scan of this batch: those closed in it ([from, to) set when they closed) and those
    // still open (to the end of the batch). Each sums its scans in scan order, as one addMs1() after the other did.
    std::vector<Open*> work;
    std::size_t pairs = 0;
    for (auto& o : closing_)
      if (o->to > o->from)
      {
        work.push_back(o.get());
        pairs += o->to - o->from;
      }
    for (auto& o : open_)
    {
      o->to = buf_.size();
      if (o->to > o->from)
      {
        work.push_back(o.get());
        pairs += o->to - o->from;
      }
    }
    const std::ptrdiff_t m = static_cast<std::ptrdiff_t>(work.size());
#pragma omp parallel for schedule(dynamic, 1) if (pairs >= PARALLEL_MIN_PAIRS && m > 1)
    for (std::ptrdiff_t i = 0; i < m; ++i)
    {
      Open& o = *work[static_cast<std::size_t>(i)];
      for (std::size_t s = o.from; s < o.to; ++s) accumulate_(o, *buf_[s]);
    }
    for (const Event& e : events_)
    {
      if (!e.closed)
      {
        done_.push_back(evaluate(q_[e.index], Accum{}, s_, sh_));
        continue;
      }
      Open& o = *closing_[e.index];
      for (std::size_t s = 0; s < static_cast<std::size_t>(NUM_SHIFTS); ++s)
        for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j)
        {
          const Open::Sums& t = o.sums[position_[s][j]];
          o.a.sy[s][j] = t.y;
          o.a.syy[s][j] = t.yy;
          o.a.wy[s][j] = t.wy;
          o.a.wmz[s][j] = t.wmz;
        }
      done_.push_back(evaluate(o.q, o.a, s_, sh_));
    }
    events_.clear();
    closing_.clear();
    buf_.clear();
    buf_peaks_ = 0;
    for (auto& o : open_) o->from = o->to = 0;
  }

  void Finder::finish()
  {
    flush_();
    close_(std::numeric_limits<double>::infinity());
    // Queries never opened (no MS1 at or after their window start).
    while (next_ < q_.size()) done_.push_back(evaluate(q_[next_++], Accum{}, s_, sh_));
    if (!s_.infer_charge) return;
    // Format 4: per chargeless MS2 the candidate charge whose envelope holds is kept: first two isotopes, nothing
    // at half spacing, and a +1 isotope of the size averagine predicts at that charge (on raw timsTOF frames every
    // position carries some signal, so a wrong high charge would otherwise pass on noise); of those, the one with
    // the largest +1 isotope. The other candidates are no feature and have no partner.
    std::vector<std::size_t> best;  // per group: index into done_ (+1), 0 = none
    for (std::size_t i = 0; i < done_.size(); ++i)
    {
      const Evaluated& e = done_[i];
      if (!e.inferred) continue;
      if (best.size() <= e.group) best.resize(e.group + 1, 0);
      if (!(e.feature && e.half < s_.half_max * e.pmax && e.p0 > 0)) continue;
      const double a1 = averagineRatio((e.mono - PROTON) * e.z, 1), r1 = e.p1 / e.p0;
      if (!(a1 > 0 && r1 >= s_.iso1_min * a1 && r1 <= s_.iso1_max * a1)) continue;
      const std::size_t b = best[e.group];
      if (b == 0 || done_[b - 1].p1 < e.p1 || (done_[b - 1].p1 == e.p1 && done_[b - 1].z < e.z)) best[e.group] = i + 1;
    }
    for (std::size_t i = 0; i < done_.size(); ++i)
    {
      Evaluated& e = done_[i];
      if (!e.inferred) continue;
      if (e.group < best.size() && best[e.group] == i + 1) continue;
      e.feature = false;
      e.matches.clear();
      e.inferred = false;
    }
  }

  // ---- summary -------------------------------------------------------------

  namespace
  {
    struct Item
    {
      double mz, rt, im;
      int z;
      std::size_t src;
    };

    // Greedy de-duplication: items of one z within ppm, rt_window and im_window
    // of an earlier kept item are its duplicates. Returns per item the kept item it maps to.
    std::vector<std::size_t> dedupe(std::vector<Item> items, const Settings& s)
    {
      std::vector<std::size_t> rep(items.size());
      std::vector<std::size_t> order(items.size());
      std::iota(order.begin(), order.end(), 0);
      std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const Item &x = items[a], &y = items[b];
        if (x.z != y.z) return x.z < y.z;
        if (x.mz != y.mz) return x.mz < y.mz;
        if (x.rt != y.rt) return x.rt < y.rt;
        return a < b;
      });
      std::vector<std::size_t> kept;  // indices into items, in order
      for (std::size_t oi = 0; oi < order.size(); ++oi)
      {
        const std::size_t i = order[oi];
        const Item& it = items[i];
        std::size_t found = items.size();
        for (std::size_t kk = kept.size(); kk-- > 0;)
        {
          const Item& k = items[kept[kk]];
          if (k.z != it.z || it.mz - k.mz > it.mz * s.ppm * 1e-6) break;
          // Two MS2 of one peptide (or of its two forms) are each within rt_window of the
          // elution, so up to 2 x rt_window apart. A missing 1/K0 matches only a missing one.
          if (std::fabs(k.rt - it.rt) <= 2.0 * s.rt_window &&
              ((k.im < 0 && it.im < 0) || (k.im >= 0 && it.im >= 0 && std::fabs(k.im - it.im) <= s.im_window)))
          {
            found = kept[kk];
            break;
          }
        }
        if (found == items.size())
        {
          kept.push_back(i);
          rep[i] = i;
        }
        else rep[i] = found;
      }
      return rep;
    }
  }

  bool proLike(const Evaluated& e, const Match& m, const Shift& sf, const std::array<Shift, NUM_SHIFTS>& sh,
               const Settings& s)
  {
    // Arg6 (13C6, 6.020129 Da) against heavy proline made from Arg10 (13C5 15N1, 6.013809 Da, 0.00632 Da less).
    // The same tests on a decoy shift, offset alike, keep the decoys fair.
    constexpr double ARG6_MINUS_PRO6 = 6.020129 - 6.013809;
    const double nominal = std::fabs(sf.da);
    // (a) the measured mass difference is nearer the proline shift
    if (m.measured > 0 && std::fabs(m.measured - (nominal - ARG6_MINUS_PRO6)) < std::fabs(m.measured - nominal)) return true;
    // (b) the lighter form (the precursor) is itself the heavy form of an Arg10 pair
    if (sf.sign > 0)
      for (const Match& o : e.matches)
      {
        const Shift& so = sh[static_cast<std::size_t>(o.shift)];
        if (so.label == 3 && so.n == 1 && so.kind == 0 && so.sign < 0) return true;
      }
    // (c) the heavier form's MS2 (the precursor) shows the R+10 y1 and not the R+6 one
    if (sf.sign < 0 && (!s.consistent_arg6_y1 || !s.y1_hires_only || !e.lowres) &&
        (e.y1 & (1u << 5)) && !(e.y1 & (1u << 4))) return true;
    return false;
  }

  Call summarise(const std::vector<Evaluated>& ev, const Settings& s)
  {
    Call c;
    std::vector<Item> feats;
    for (std::size_t i = 0; i < ev.size(); ++i)
      if (ev[i].feature) feats.push_back(Item{ev[i].mono, ev[i].rt, ev[i].im, ev[i].z, i});
    const auto feat_rep = dedupe(feats, s);
    {
      const auto& rep = feat_rep;
      for (std::size_t i = 0; i < rep.size(); ++i)
        if (rep[i] == i)
        {
          ++c.features;
          if (ev[feats[i].src].inferred) ++c.inferred;
        }
    }
    const auto sh = shifts(s.decoy_offset);
    for (int l = 0; l < NUM_LABELS; ++l)
    {
      LabelResult& L = c.labels[static_cast<std::size_t>(l)];
      L.name = labels()[static_cast<std::size_t>(l)].name;
      double decoy_sum = 0, decoy_sum2 = 0, hsum = 0, tsum = 0;
      std::vector<double> measured, measured_pairs;  // every Arg6-window pair (pro6 included); the pairs of L.pairs only
      for (int n = 1; n <= MAX_N; ++n)
        for (int kind = 0; kind < NUM_KINDS; ++kind)
        {
          std::vector<Item> items, pro_items;
          std::vector<const Match*> ms, pro_ms;
          std::vector<std::size_t> ev_of;
          std::vector<int> sign_of;
          for (std::size_t i = 0; i < ev.size(); ++i)
            for (const Match& m : ev[i].matches)
            {
              const Shift& sf = sh[static_cast<std::size_t>(m.shift)];
              if (sf.label != l || sf.n != n || sf.kind != kind) continue;
              if (s.split_pro && l == 1 && n == 1 && proLike(ev[i], m, sf, sh, s))
              {
                // format 4: heavy proline made from Arg10 (+6.0138 Da), counted apart, decoys alike
                pro_items.push_back(Item{m.light_mono, ev[i].rt, ev[i].im, ev[i].z, pro_items.size()});
                pro_ms.push_back(&m);
                continue;
              }
              items.push_back(Item{m.light_mono, ev[i].rt, ev[i].im, ev[i].z, items.size()});
              ms.push_back(&m);
              ev_of.push_back(i);
              sign_of.push_back(sf.sign);
            }
          if (kind == 0 && !pro_items.empty())
          {
            const auto prep = dedupe(pro_items, s);
            for (std::size_t i = 0; i < prep.size(); ++i)
              if (prep[i] == i)
              {
                ++L.pro6;
                // shift_median stays the median of every Arg6-window pair (format 3's measure), heavy proline included
                if (pro_ms[i]->measured > 0) measured.push_back(pro_ms[i]->measured);
              }
          }
          const auto rep = dedupe(items, s);
          // The fragment evidence of a pair: its heavy-form MS2 together (one vote per pair, not per MS2).
          std::vector<std::uint8_t> ends_h(items.size(), 0), y1_h(items.size(), 0);
          // The control: the same from the light-form MS2, which cannot show the heavy residue.
          std::vector<std::uint8_t> ends_l(items.size(), 0), y1_l(items.size(), 0);
          std::vector<char> heavy_seen(items.size(), 0), light_seen(items.size(), 0);
          for (std::size_t i = 0; i < rep.size(); ++i)
          {
            const Evaluated& e = ev[ev_of[i]];
            if (sign_of[i] > 0)
            {
              light_seen[rep[i]] = 1;
              ends_l[rep[i]] |= (e.y1 & Y1_AL) ? static_cast<std::uint8_t>(e.ends & ~END_R10) : e.ends;
              if (!(s.y1_hires_only && e.lowres)) y1_l[rep[i]] |= e.y1;
              continue;
            }
            heavy_seen[rep[i]] = 1;
            // An R+10 end is the A+L b2 read backwards when the spectrum shows that b2's a2 ion.
            ends_h[rep[i]] |= (e.y1 & Y1_AL) ? static_cast<std::uint8_t>(e.ends & ~END_R10) : e.ends;
            if (s.y1_hires_only && e.lowres)
            {
              if (kind == 0 && n == 1) ++L.y1_lowres;  // an ion-trap or unknown-analyzer MS2 does not vote
            }
            else y1_h[rep[i]] |= e.y1;
          }
          auto vote = [](Residue& r, std::uint8_t ends, std::uint8_t y1, std::uint8_t end_bit, int heavy, int light) {
            if (ends & end_bit) ++r.ends_agree;
            else if (ends) ++r.ends_other;
            const bool h = (y1 >> heavy) & 1u, lt = (y1 >> light) & 1u;
            if (h && !lt) ++r.y1_confirm;
            else if (lt && !h) ++r.y1_contradict;
            else if (h && lt) ++r.y1_both;
          };
          std::size_t cnt = 0;
          for (std::size_t i = 0; i < rep.size(); ++i)
          {
            if (rep[i] != i) continue;
            ++cnt;
            if (kind != 0 || n != 1) continue;
            if (ms[i]->measured > 0)
            {
              measured.push_back(ms[i]->measured);
              measured_pairs.push_back(ms[i]->measured);
            }
            hsum += ms[i]->heavy;
            tsum += ms[i]->heavy + ms[i]->light;
            if (heavy_seen[i]) ++L.pairs_heavy_prec;
            // heavy end, heavy y1 bit and light y1 bit of label l (y1 bits: K 0, Lys4 1, Lys8 2, R 3, Arg6 4, Arg10 5, Lys6 6)
            static const std::uint8_t end_bit[NUM_LABELS] = {END_K4, END_R6, END_K8, END_R10};
            static const int heavy_bit[NUM_LABELS] = {1, 4, 2, 5}, light_bit[NUM_LABELS] = {0, 3, 0, 3};
            vote(L, ends_h[i], y1_h[i], end_bit[l], heavy_bit[l], light_bit[l]);
            if (l == 1) vote(L.lys6, ends_h[i], y1_h[i], END_K6, 6, 0);
            auto control = [](Residue& r, std::uint8_t ends, std::uint8_t y1, std::uint8_t eb, int heavy, int light) {
              if (ends & eb) ++r.ends_light;
              if (((y1 >> heavy) & 1u) && !((y1 >> light) & 1u)) ++r.y1_light;
            };
            if (light_seen[i]) ++L.pairs_light_prec;
            control(L, ends_l[i], y1_l[i], end_bit[l], heavy_bit[l], light_bit[l]);
            if (l == 1) control(L.lys6, ends_l[i], y1_l[i], END_K6, 6, 0);
          }
          // The call reads n = 1 only (one labelled residue: a tryptic peptide
          // without a missed cleavage). n = 2 is reported: it is where
          // Arg10 + proline conversion (16.0221 Da) meets 2 x Lys8 (16.0284).
          if (n == 1 && kind == 0) L.pairs += cnt;
          if (n == 1 && kind != 0) decoy_sum += static_cast<double>(cnt);
          if (n == 2 && kind == 0) L.pairs_n2 += cnt;
          if (n == 2 && kind != 0) decoy_sum2 += static_cast<double>(cnt);
        }
      L.decoys = decoy_sum / 2.0;
      L.decoys_n2 = decoy_sum2 / 2.0;
      auto median = [](std::vector<double>& v) {
        if (v.empty()) return -1.0;
        std::sort(v.begin(), v.end());
        const std::size_t h = v.size() / 2;
        return v.size() % 2 ? v[h] : (v[h - 1] + v[h]) / 2.0;
      };
      L.shift_median = median(measured);
      L.pairs_shift_median = median(measured_pairs);
      auto judge = [&](Residue& r) {
        const std::size_t yn = r.y1_confirm + r.y1_contradict, en = r.ends_agree + r.ends_other;
        r.y1_check = yn < s.y1_min ? "few"
                   : static_cast<double>(r.y1_confirm) >= s.y1_confirm_min * static_cast<double>(yn) ? "pass" : "fail";
        r.ends_check = en < s.ends_min ? "few"
                     : static_cast<double>(r.ends_agree) >= s.ends_agree_min * static_cast<double>(en) ? "pass" : "fail";
      };
      judge(L);
      if (l == 1) judge(L.lys6);
      // The contrast: a light form cannot end in the heavy residue, so its MS2 measure how often chance shows that
      // end (ion-trap flanks, the A+L and G+P dipeptides). Pooled two-proportion z.
      auto contrast = [&](Residue& r) {
        const double nh = static_cast<double>(L.pairs_heavy_prec), nl = static_cast<double>(L.pairs_light_prec);
        const double a = static_cast<double>(r.ends_agree), b = static_cast<double>(r.ends_light);
        const double p = nh + nl > 0 ? (a + b) / (nh + nl) : 0.0;
        r.ends_z = nh > 0 && nl > 0 && p > 0 && p < 1 ? (a / nh - b / nl) / std::sqrt(p * (1 - p) * (1 / nh + 1 / nl)) : 0.0;
        r.contrast_check = r.ends_agree < s.ends_min || nl <= 0 ? "few" : r.ends_z >= s.contrast_z ? "pass" : "fail";
      };
      contrast(L);
      if (l == 1) contrast(L.lys6);
      if (c.features > 0)
      {
        L.rate = std::max(0.0, (static_cast<double>(L.pairs) - L.decoys) / static_cast<double>(c.features));
        L.ci = Digest::wilson(L.pairs, c.features);
      }
      L.heavy_fraction = tsum > 0 ? hsum / tsum : -1.0;
      // Format 5 (b): the median measured shift of the pairs the call counts (L.pairs; Arg6: heavy-proline pairs left
      // out, so the pro_conversion guard below still reads its own median) against the label's exact mass.
      if (s.shift_tol > 0 && L.pairs_shift_median > 0)
        L.shift_check =
            std::fabs(L.pairs_shift_median - labels()[static_cast<std::size_t>(l)].delta) <= s.shift_tol ? "pass" : "fail";
      // The call.
      // The 6.020129 Da shift is 13C6 on R or on K: named by the residue whose heavy y1 or heavy tag end is shown
      // (both in an Arg6 + Lys6 culture), else it keeps both names.
      L.named = L.name;
      if (l == 1 && L.confirms() && L.lys6.confirms()) L.named = "Arg6+Lys6";
      else if (l == 1 && L.confirms()) L.named = "Arg6";
      else if (l == 1 && L.lys6.confirms()) L.named = "Lys6";
      // The y1 veto: the heavy forms show the light y1, and no reading of the label shows its heavy one.
      // No veto when a check confirms: co-isolated light peptides also give the light y1.
      const bool y1_veto = (L.y1_check == "fail" || L.lys6.y1_check == "fail") && !L.confirms() && !L.lys6.confirms();
      if (c.features < s.features_min)
      {
        L.call = "not_assessable";
        L.reason = "few_features";
        L.basis = "-";
      }
      // At least one decoy pair in the ratio: with none, pairs >= 3 x 0 would say nothing.
      else if (L.pairs >= s.pairs_min && static_cast<double>(L.pairs) >= s.decoy_ratio * std::max(1.0, L.decoys) &&
               L.rate >= s.rate_min &&
               !y1_veto && L.shift_check != "fail")
      {
        L.call = "present";
        L.basis = "ms1_pairs";
      }
      else
      {
        L.call = "not_detected";
        L.basis = "-";
      }
    }
    // Arg6 next to Arg10: heavy arginine is converted to heavy proline
    // (13C5 15N1, +6.0138 Da per Pro, 0.0063 Da from Arg6), so an Arg10
    // culture shows "Arg6" pairs (Arg10 -> Pro6) that MS1 cannot tell apart.
    {
      LabelResult& a6 = c.labels[1];
      const LabelResult& a10 = c.labels[3];
      constexpr double PRO6 = 6.013809;  // 13C5 15N1 proline
      const bool nearer_pro = a6.shift_median > 0 && std::fabs(a6.shift_median - PRO6) < std::fabs(a6.shift_median - labels()[1].delta);
      // Format 3: next to a present Arg10, or the window's median nearer heavy proline. Format 4 sets heavy-proline
      // pairs apart per pair and keeps only the median guard (on timsTOF the per-pair test leaks: PXD033811).
      if (a6.call == "present" && ((!s.split_pro && a10.call == "present") || nearer_pro))
      {
        a6.call = "not_assessable";
        a6.basis = "-";
        a6.reason = "pro_conversion";
      }
    }
    // MS1 pairs are a mass difference: a label they support is present only with fragment evidence for it (the
    // heavy y1, or tag ends in the heavy residue), and unconfirmed otherwise.
    for (LabelResult& L : c.labels)
    {
      if (L.call == "present" && !L.confirms() && !L.lys6.confirms()) L.call = "unconfirmed";
      // A residue is named only for a label that is called.
      if (L.call != "present" && L.call != "unconfirmed") L.named = L.name;
    }
    if (c.features < s.features_min)
    {
      c.called = false;
      c.reason = "few_features";
    }
    else
    {
      c.called = true;
      for (const LabelResult& L : c.labels)
      {
        if (L.call == "present") c.silac += (c.silac.empty() ? "" : "+") + L.named;
        if (L.call == "unconfirmed") c.unconfirmed += (c.unconfirmed.empty() ? "" : "+") + L.named;
      }
      if (c.silac.empty()) c.silac = "none";
      if (c.unconfirmed.empty()) c.unconfirmed = "none";
    }
    return c;
  }

  void setV6(Settings& s)
  {
    s.y1_hires_only = true;
    s.shift_tol = 0.002;
  }

  void setV7(Settings& s)
  {
    setV6(s);
    s.consistent_arg6_y1 = true;
  }

  Call noMs1(const std::string& source)
  {
    Call c;
    c.ms1_source = source;
    c.called = false;
    c.reason = "no_ms1";
    for (int l = 0; l < NUM_LABELS; ++l)
    {
      LabelResult& L = c.labels[static_cast<std::size_t>(l)];
      L.name = L.named = labels()[static_cast<std::size_t>(l)].name;
      L.call = "not_assessable";
      L.reason = "no_ms1";
      L.basis = "-";
    }
    return c;
  }

  std::vector<Digest::Row> rows(const Call& c, const Settings& s)
  {
    std::vector<Digest::Row> out;
    auto add = [&](const std::string& sec, const std::string& key, const std::string& value, const std::string& n,
                   const std::string& d) { out.push_back(Digest::Row{sec, key, value, n, d}); };
    using Digest::num;
    const std::string F3 = std::to_string(c.format), SEC = "silac" + F3;
    add("ms1pair", "format", F3, "-",
        c.format == 5 && s.consistent_arg6_y1
            ? "Label report format 5 (experimental SILAC, FASTAG_LABEL_FORMAT=5; not validated on held-out data): SILAC "
              "pairs of MS1 isotope envelopes at the precursors of the MS2 spectra. A label the pairs support is present "
              "when the heavy forms' MS2 show its heavy y1 ion or tag ends in its heavy residue (one vote per pair), and "
              "unconfirmed otherwise; the 6.020129 Da shift is read as Arg6 and as Lys6, each on its own evidence; a "
              "heavy-only run is not called."
        : c.format == 5 ? "Label report format 5 (the SILAC v6 candidate, FASTAG_LABEL_FORMAT=5; development, not validated on held-out "
                        "data): as format 4, with the y1 check read on high-resolution MS2 only "
                        "and an MS1-pair call only when the pairs' median shift lies within " + g(s.shift_tol) +
                        " Da of the label's exact mass."
        : c.format == 4 ? "Label report format 4: as format 3, with charges inferred from the MS1 envelope where the precursor states "
                          "none, and Arg6 pairs that look like heavy proline made from Arg10 counted apart (experimental)."
                        : "Label report format 3: SILAC pairs of MS1 isotope envelopes at the precursors of the MS2 spectra follow (experimental).");
    add("ms1pair", "ms1_source", c.ms1_source.empty() ? "-" : c.ms1_source, "-", "Where the MS1 spectra were read from.");
    add("ms1pair", "ms1_spectra", u(c.ms1), "-", u(c.ms1) + " MS1 spectra were read.");
    add("ms1pair", "ms1_im", u(c.ms1_im), u(c.ms1),
        u(c.ms1_im) + " of them carry ion mobility; partners there are taken within " + g(s.im_window) +
            " V s/cm2 of the precursor's 1/K0.");
    add("ms1pair", "queries", u(c.queries), "-", u(c.queries) + " MS2 precursors with a charge were looked up in MS1.");
    add("ms1pair", "no_charge", u(c.no_charge), "-",
        u(c.no_charge) + (c.format >= 4 ? " MS2 precursors had no charge; they were looked up at the charges 2.." +
                                              u(static_cast<std::uint64_t>(s.z_infer_max)) + " (format " + F3 + ")."
                                        : " MS2 precursors without a charge or a usable m/z were not."));
    add("ms1pair", "low_charge", u(c.low_charge), "-",
        u(c.low_charge) + " MS2 precursors of a charge below " + u(static_cast<std::uint64_t>(s.z_min)) + " were not.");
    if (c.format >= 4)
      add("ms1pair", "charge_inferred", u(c.inferred), u(c.features),
          u(c.inferred) + " of the features had no stated charge; it was inferred from the MS1 envelope (2.." +
              u(static_cast<std::uint64_t>(s.z_infer_max)) + ", nothing at half spacing).");
    add("ms1pair", "features", u(c.features), u(c.queries),
        u(c.features) + " distinct precursor isotope envelopes were found (first two peaks within " + g(s.ppm) + " ppm, eluting as a peak within +-" +
            g(s.rt_window) + " s).");
    for (std::size_t l = 0; l < c.labels.size(); ++l)
    {
      const LabelResult& L = c.labels[l];
      const std::string F = u(c.features);
      const Label& lab = labels()[l];
      const bool six = l == 1;  // the 6.020129 Da shift: Arg6 or Lys6
      add("ms1pair", L.name + ".pairs", u(L.pairs), F,
          u(L.pairs) + " envelopes have a co-eluting partner of the same shape " + g(lab.delta, 7) + " Da away (one " +
              (six ? "R or K" : std::string(1, lab.residue)) + ").");
      if (c.format >= 4 && six)
        add("ms1pair", L.name + ".pro6", u(L.pro6), F,
            u(L.pro6) + " pairs in the " + L.name + " window look like heavy proline made from Arg10 (measured shift nearer 6.0138 Da, the "
            "lighter form is itself Arg10-heavy, or the heavy form's MS2 shows the R+10 y1); they are not " + L.name + " pairs.");
      add("ms1pair", L.name + ".pairs_n2", u(L.pairs_n2), F,
          u(L.pairs_n2) + " envelopes have a partner two labelled residues apart (reported only; not part of the call).");
      add("ms1pair", L.name + ".decoys_n2", num(L.decoys_n2), F, "The decoys of the n = 2 shifts give " + g(L.decoys_n2, 4) + " pairs on average.");
      add("ms1pair", L.name + ".heavy_precursor", u(L.pairs_heavy_prec), u(L.pairs),
          u(L.pairs_heavy_prec) + " pairs were found from the heavy form's MS2.");
      add("ms1pair", L.name + ".decoys", num(L.decoys), F,
"The decoy shifts (" + g(s.decoy_offset, 6) + " Da below and above) give " + g(L.decoys, 4) + " pairs on average.");
      add("ms1pair", L.name + ".rate", c.features ? num(L.rate) : "-", F,
          c.features ? "(pairs - decoys) / features is " + g(L.rate, 3) + "." : "There are no features.");
      add("ms1pair", L.name + ".ci_low", c.features ? num(L.ci[0]) : "-", F,
          c.features ? "The Wilson 95% interval of pairs / features starts at " + g(L.ci[0], 3) + "." : "There are no features.");
      add("ms1pair", L.name + ".ci_high", c.features ? num(L.ci[1]) : "-", F,
          c.features ? "The Wilson 95% interval of pairs / features ends at " + g(L.ci[1], 3) + "." : "There are no features.");
      add("ms1pair", L.name + ".heavy_fraction", L.heavy_fraction >= 0 ? num(L.heavy_fraction) : "-", u(L.pairs),
          L.heavy_fraction >= 0 ? "The heavy forms carry " + g(L.heavy_fraction, 3) + " of the paired intensity."
                                : "There is no pair.");
      // The heavy residue a reading of the label shows: K+4, R+6, K+8, R+10; the 6.020129 Da shift read as Lys6: K+6.
      const std::string heavy = std::string(1, lab.residue) + "+" + g(std::round(lab.delta));
      auto endRows = [&](const std::string& key, const Residue& r, const std::string& hv) {
        const std::string n = u(r.ends_agree + r.ends_other);
        add("ms1pair", L.name + "." + key + "ends_agree", u(r.ends_agree), n,
            "Of the " + n + " pairs whose heavy-form MS2 have a tag ending in K or R (light or heavy), " + u(r.ends_agree) +
                " have one ending in " + hv + ".");
        add("ms1pair", L.name + "." + key + "ends_check", r.ends_check.empty() ? "-" : r.ends_check, n,
            r.ends_check == "few"    ? "Fewer than " + u(s.ends_min) + " such pairs: not checked."
            : r.ends_check == "pass" ? "At least " + g(s.ends_agree_min) + " of them end in " + hv + "."
            : r.ends_check == "fail" ? "Fewer than " + g(s.ends_agree_min) + " of them end in " + hv +
                                           " (no veto: the tag ends then do not confirm the call)."
                                     : "Not checked.");
      };
      auto lightRows = [&](const std::string& key, const Residue& r, const std::string& hv) {
        add("ms1pair", L.name + "." + key + "ends_light", u(r.ends_light), u(L.pairs_light_prec),
            "The control: of the " + u(L.pairs_light_prec) + " pairs found from the light form's MS2, " + u(r.ends_light) +
                " have a tag ending in " + hv + " there (" + u(r.ends_agree) + " of " + u(L.pairs_heavy_prec) +
                " from the heavy form's MS2).");
        add("ms1pair", L.name + "." + key + "y1_light", u(r.y1_light), u(L.pairs_light_prec),
            "The control: " + u(r.y1_light) + " pairs show the " + hv + " y1 and not the light one in the light form's MS2.");
        add("ms1pair", L.name + "." + key + "contrast_check", r.contrast_check.empty() ? "-" : r.contrast_check, g(r.ends_z, 3),
            r.contrast_check == "few"    ? "Fewer than " + u(s.ends_min) + " pairs end in " + hv + ", or no light form has an MS2: not checked."
            : r.contrast_check == "pass" ? "The heavy forms' MS2 end in " + hv + " more often than the light forms' (z = " + g(r.ends_z, 3) +
                                               ", at least " + g(s.contrast_z) + ")."
            : r.contrast_check == "fail" ? "The heavy forms' MS2 end in " + hv + " no more often than the light forms' (z = " + g(r.ends_z, 3) +
                                               ", below " + g(s.contrast_z) + "): chance ends."
                                         : "Not checked.");
      };
      endRows("", L, heavy);
      lightRows("", L, heavy);
      if (six) lightRows("lys6_", L.lys6, "K+6");
      if (six)
      {
        endRows("lys6_", L.lys6, "K+6");
        add("ms1pair", L.name + ".residue", L.named == L.name ? "-" : L.named, "-",
            L.named == "Arg6+Lys6" ? "The 13C6 label sits on R and on K: the heavy y1 or heavy tag ends of both are shown."
            : L.named == "Arg6"    ? "The 13C6 label sits on R (Arg6): its heavy y1 or heavy tag ends are shown."
            : L.named == "Lys6"    ? "The 13C6 label sits on K (Lys6): its heavy y1 or heavy tag ends are shown."
            : L.call != "present" && L.call != "unconfirmed" ? "No label is called at this shift, so no residue is named."
                                   : "Neither y1 ions nor tag ends say whether the 13C6 label sits on R (Arg6) or on K (Lys6).");
      }
      if (c.format >= 5 && six && s.split_pro)
      {
        // format 5: Arg6's shift_median is the whole window's median, heavy-proline pairs included (the pro_conversion
        // guard reads it); pairs_shift_median below leaves them out (the shift check reads it). n and text say which.
        const std::string W = u(L.pairs + L.pro6);
        add("ms1pair", L.name + ".shift_median", L.shift_median > 0 ? num(L.shift_median) : "-", W,
            L.shift_median > 0 ? "The measured mass difference of the " + W + " pairs in the " + L.name + " window (the " + u(L.pairs) +
                                     " " + L.name + " pairs and the " + u(L.pro6) + " heavy-proline pairs) has a median of " +
                                     g(L.shift_median, 7) + " Da (" + L.name + ": " + g(lab.delta, 7) +
                                     ", heavy proline: 6.0138); the pro_conversion guard reads it."
                               : "No pair in the " + L.name + " window has a measured shift.");
      }
      else
        add("ms1pair", L.name + ".shift_median", L.shift_median > 0 ? num(L.shift_median) : "-", u(L.pairs),
            L.shift_median > 0 ? "The pairs' measured mass difference has a median of " + g(L.shift_median, 7) + " Da (" + L.name + ": " +
                                     g(lab.delta, 7) + ")."
                               : "There is no pair.");
      auto y1Rows = [&](const std::string& key, const Residue& r, const std::string& hv) {
        const std::string n = u(r.y1_confirm + r.y1_contradict);
        add("ms1pair", L.name + "." + key + "y1_confirm", u(r.y1_confirm), n,
            u(r.y1_confirm) + " pairs show the " + hv + " y1 and not the light one in the heavy form's MS2; " + u(r.y1_contradict) +
                " show the light y1 and not the heavy one. A pair has one vote.");
        add("ms1pair", L.name + "." + key + "y1_check", r.y1_check.empty() ? "-" : r.y1_check, n,
            r.y1_check == "few"    ? "Fewer than " + u(s.y1_min) + " pairs show one of the two y1 ions: not checked."
            : r.y1_check == "pass" ? "At least " + g(s.y1_confirm_min) + " of them show the heavy y1."
            : r.y1_check == "fail" ? "Fewer than " + g(s.y1_confirm_min) + " of them show the heavy y1: the heavy forms do not end in " + hv + "."
                                   : "Not checked.");
        if (c.format >= 5)
          add("ms1pair", L.name + "." + key + "y1_both", u(r.y1_both), u(r.y1_confirm + r.y1_contradict + r.y1_both),
              u(r.y1_both) + " pairs show both y1 ions; they do not vote.");
      };
      y1Rows("", L, heavy);
      if (six) y1Rows("lys6_", L.lys6, "K+6");
      if (c.format >= 5)
      {
        add("ms1pair", L.name + ".y1_low_res", u(L.y1_lowres), "-",
            u(L.y1_lowres) + " MS2 of the heavy form were read in an ion trap or by an unknown analyzer" +
                (s.y1_hires_only ? std::string(" and do not vote (a 20 ppm y1 there is chance).") : std::string(".")));
        const std::string pro = six && s.split_pro ? " (the " + u(L.pro6) + " heavy-proline pairs left out)" : "";
        add("ms1pair", L.name + ".pairs_shift_median", L.pairs_shift_median > 0 ? num(L.pairs_shift_median) : "-", u(L.pairs),
            L.pairs_shift_median > 0 ? "The measured mass difference of the " + u(L.pairs) + " pairs" + pro + " has a median of " +
                                           g(L.pairs_shift_median, 7) + " Da; the shift check reads it."
                                     : "No pair has a measured shift.");
        add("ms1pair", L.name + ".shift_check", L.shift_check.empty() ? "-" : L.shift_check, u(L.pairs),
            L.shift_check == "pass"   ? "The pairs' median shift" + pro + " lies within " + g(s.shift_tol) + " Da of " + g(lab.delta, 7) + " Da."
            : L.shift_check == "fail" ? "The pairs' median shift" + pro + " lies further than " + g(s.shift_tol) + " Da from " +
                                            g(lab.delta, 7) + " Da: the pairs are not " + L.name + "."
                                      : "Not checked (no pair with a measured shift).");
      }
      std::string d;
      if (L.call == "present" || L.call == "unconfirmed")
        d = L.named + " is " + L.call + ": " + u(L.pairs) + " pairs (at least " + u(s.pairs_min) + "), at least " + g(s.decoy_ratio) +
            " x the decoys, excess rate at least " + g(s.rate_min) +
            (L.call == "present" ? "; the heavy residue's y1, tag-end or contrast check passes."
                                 : "; neither the y1 check (" + L.y1_check + "), the contrast check (" + L.contrast_check +
                                       ") nor the tag-end check (" + L.ends_check +
                                       ") passes, and MS1 pairs alone are a mass difference, not a label.");
      else if (L.call == "not_detected")
        d = L.y1_check == "fail" || L.lys6.y1_check == "fail" ? L.name + " is not detected: the heavy forms' MS2 do not show the heavy y1."
            : L.shift_check == "fail" ? L.name + " is not detected: the pairs' median shift is not " + L.name + "'s mass."
                                   : L.name + " is not detected: the pairs do not reach the minimum count, decoy ratio or excess rate.";
      else if (L.reason == "pro_conversion")
        d = L.name + " is not assessable: Arg10 is present or the pairs' median mass difference is nearer heavy proline (6.0138 Da, made from Arg10) than " + L.name + ".";
      else if (L.reason == "no_ms1")
        d = L.name + " is not assessable: there is no MS1 spectrum to read.";
      else
        d = L.name + " is not assessable: " + u(c.features) + " features are fewer than " + u(s.features_min) + ".";
      add("ms1pair", L.name + ".call", L.call, F, d);
      add("ms1pair", L.name + ".basis", L.basis.empty() ? "-" : L.basis, "-",
          L.basis == "ms1_pairs" ? "The call rests on MS1 pairs." : "No basis.");
      add("ms1pair", L.name + ".reason", L.reason.empty() ? "-" : L.reason, "-",
          L.reason.empty() ? L.name + " is assessed." : "The rule that makes " + L.name + " not assessable is " + L.reason + ".");
    }
    if (c.called)
    {
      add(SEC, "status", "call", "-", "A format-" + F3 + " SILAC call is made.");
      add(SEC, "silac", c.silac, "-",
          c.silac == "none" ? "No SILAC label was confirmed." : "Present: " + c.silac + ".");
      add(SEC, "unconfirmed", c.unconfirmed, "-",
          c.unconfirmed == "none" ? "No label is unconfirmed."
                                  : "Supported by MS1 pairs, not confirmed by y1 ions or tag ends: " + c.unconfirmed + ".");
      add(SEC, "reason", "-", "-", "Called.");
    }
    else
    {
      add(SEC, "status", "no_call", "-", "No format-" + F3 + " SILAC call is made.");
      add(SEC, "silac", "-", "-", "No call.");
      add(SEC, "unconfirmed", "-", "-", "No call.");
      add(SEC, "reason", c.reason, "-",
          c.reason == "no_ms1" ? "There is no MS1 spectrum to read (" + c.ms1_source + ")."
                               : u(c.features) + " features are fewer than " + u(s.features_min) + ".");
    }
    return out;
  }
}
