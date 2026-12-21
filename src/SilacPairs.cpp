// SILAC from MS1 precursor pairs (-label_format 3). See SilacPairs.h.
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
#include <fstream>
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
                                                  {"Arg6", 'R', 6.020129},
                                                  {"Lys8", 'K', 8.014199},
                                                  {"Arg10", 'R', 10.008269}}};
    return l;
  }

  const std::array<double, 6>& y1Masses()
  {
    // y1 = residue + H2O + proton
    static const std::array<double, 6> m = [] {
      const double h2o = 18.0105646863, p = OpenMS::Constants::PROTON_MASS_U, K = 128.09496, R = 156.10111;
      return std::array<double, 6>{K + h2o + p, K + 4.025107 + h2o + p, K + 8.014199 + h2o + p,
                                   R + h2o + p, R + 6.020129 + h2o + p, R + 10.008269 + h2o + p};
    }();
    return m;
  }

  std::uint8_t y1Flags(const double* mz, const float* in, std::size_t n, double ppm, double min_rel)
  {
    if (n == 0) return 0;
    const float base = *std::max_element(in, in + n);
    if (!(base > 0)) return 0;
    std::uint8_t f = 0;
    for (std::size_t i = 0; i < 6; ++i)
    {
      const double c = y1Masses()[i], tol = c * ppm * 1e-6;
      for (const double* p = std::lower_bound(mz, mz + n, c - tol); p != mz + n && *p <= c + tol; ++p)
        if (in[p - mz] > 0 && in[p - mz] >= min_rel * base) { f |= static_cast<std::uint8_t>(1u << i); break; }
    }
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
    e.heavy = q.heavy;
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
    // Enrichment peak (format 4, the MS1 check of a heavy-only call): the precursor's own envelope one spacing below
    // the monoisotopic peak (one light atom in a 13C/15N/2H label) and, as its decoy, two spacings below.
    if (s.heavy_ms1 && r - 2 >= ISO_LO && P0 > 0)
    {
      const std::size_t j0 = static_cast<std::size_t>(r - ISO_LO);
      auto coelute = [&](std::size_t j, double& corr, std::uint32_t& both) {
        double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
        both = 0;
        for (const auto& v : a.x)
        {
          const double x = v[j0], y = v[j];
          sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y;
          if (x > 0 && y > 0) ++both;
        }
        const double n = static_cast<double>(a.x.size());
        const double den = std::sqrt(std::max(0.0, n * sxx - sx * sx) * std::max(0.0, n * syy - sy * sy));
        corr = den > 0 ? (n * sxy - sx * sy) / den : 0.0;
      };
      e.enr = Pm / P0;
      e.enr2 = Y(0, r - 2) / P0;
      coelute(j0 - 1, e.enr_corr, e.enr_both);
      coelute(j0 - 2, e.enr2_corr, e.enr2_both);
    }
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
      if (s.keep_candidates)
      {
        Candidate c;
        c.shift = k;
        c.cos = static_cast<float>(cosv);
        c.corr = static_cast<float>(corr);
        c.both = both;
        c.tail = static_cast<float>(std::min(tail_ratio, 1e9));
        c.pre_heavy = static_cast<float>(std::min(pre_h, 1e9));
        c.pre_light = static_cast<float>(std::min(pre_l, 1e9));
        c.heavy = static_cast<float>(heavy);
        c.light = static_cast<float>(light);
        c.match = match;
        c.peak = static_cast<float>(std::min(peak, 1e9));
        e.candidates.push_back(c);
      }
    }
    return e;
  }

  // ---- Finder ------------------------------------------------------------

  struct Finder::Open
  {
    Query q;
    Accum a;
    std::array<std::array<double, NUM_ISO>, NUM_SHIFTS> pos{};  // m/z of each position
  };

  Finder::Finder(std::vector<Query> queries, const Settings& s) : s_(s), sh_(shifts(s.decoy_offset)), q_(std::move(queries))
  {
    if (s_.infer_charge)
    {
      // Format 4: a precursor without a charge becomes one candidate per charge 2..z_infer_max.
      std::vector<Query> more;
      std::uint32_t g = 0;
      for (const Query& q : q_)
      {
        if (q.z != 0 || !std::isfinite(q.mz) || !std::isfinite(q.rt)) continue;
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
    q_.erase(std::remove_if(q_.begin(), q_.end(), [](const Query& q) { return !std::isfinite(q.rt) || !std::isfinite(q.mz); }),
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
      if (a.group != b.group) return a.group < b.group;
      return a.heavy < b.heavy;
    });
    averagineTable();  // built once, before any parallel use
  }

  Finder::~Finder() = default;

  void Finder::close_(double rt)
  {
    std::size_t k = 0;
    while (k < open_.size() && open_[k]->q.rt + s_.rt_window < rt) ++k;
    for (std::size_t i = 0; i < k; ++i) done_.push_back(evaluate(open_[i]->q, open_[i]->a, s_, sh_));
    open_.erase(open_.begin(), open_.begin() + static_cast<std::ptrdiff_t>(k));
  }

  void Finder::addMs1(double rt, const double* mz, const float* intensity, const float* im, std::size_t n)
  {
    if (!std::isfinite(rt)) return;  // an MS1 without a retention time cannot be placed
    ++ms1_;
    if (im) ++ms1_im_;
    close_(rt);
    while (next_ < q_.size() && q_[next_].rt - s_.rt_window <= rt)
    {
      if (q_[next_].rt + s_.rt_window < rt)
      {
        // Its window passed before this scan (no MS1 in it): evaluated as it is, never opened.
        done_.push_back(evaluate(q_[next_++], Accum{}, s_, sh_));
        continue;
      }
      auto o = std::make_unique<Open>();
      o->q = q_[next_++];
      for (int k = 0; k < NUM_SHIFTS; ++k)
        for (int j = ISO_LO; j <= ISO_HI; ++j)
          o->pos[static_cast<std::size_t>(k)][static_cast<std::size_t>(j - ISO_LO)] =
              o->q.mz + (sh_[static_cast<std::size_t>(k)].da + j * C13_DELTA) / o->q.z;
      open_.push_back(std::move(o));
    }
    // Queries whose window has passed already were closed above; those just
    // opened may still lie ahead (rt < q.rt - w is impossible here, q.rt + w < rt was closed).
    const std::ptrdiff_t m = static_cast<std::ptrdiff_t>(open_.size());
#pragma omp parallel for schedule(dynamic, 8)
    for (std::ptrdiff_t i = 0; i < m; ++i)
    {
      Open& o = *open_[static_cast<std::size_t>(i)];
      if (o.q.rt + s_.rt_window < rt) continue;
      std::array<std::array<double, NUM_ISO>, NUM_SHIFTS> v;
      for (std::size_t k = 0; k < static_cast<std::size_t>(NUM_SHIFTS); ++k)
        for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j)
        {
          const double c = o.pos[k][j];
          const double tol = c * s_.ppm * 1e-6;
          v[k][j] = extract(mz, intensity, im, n, c - tol, c + tol, o.q.im, s_.im_window);
          // the measured position: intensity-weighted m/z within centroid_ppm (only where the narrow window saw signal)
          if (v[k][j] > 0)
          {
            const double wt = c * s_.centroid_ppm * 1e-6;
            const double* b = std::lower_bound(mz, mz + n, c - wt);
            for (const double* p = b; p != mz + n && *p <= c + wt; ++p)
            {
              const std::size_t i = static_cast<std::size_t>(p - mz);
              if (im && o.q.im >= 0 && std::fabs(static_cast<double>(im[i]) - o.q.im) > s_.im_window) continue;
              o.a.wy[k][j] += static_cast<double>(intensity[i]);
              o.a.wmz[k][j] += static_cast<double>(intensity[i]) * *p;
            }
          }
        }
      ++o.a.scans;
      if (o.q.inferred)
      {
        const double c = o.q.mz + C13_DELTA / (2.0 * o.q.z), tol = c * s_.ppm * 1e-6;
        o.a.half += extract(mz, intensity, im, n, c - tol, c + tol, o.q.im, s_.im_window);
      }
      {
        std::array<float, NUM_ISO> xv;
        for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j) xv[j] = static_cast<float>(v[0][j]);
        o.a.x.push_back(xv);
      }
      for (std::size_t k = 0; k < static_cast<std::size_t>(NUM_SHIFTS); ++k)
        for (std::size_t j = 0; j < static_cast<std::size_t>(NUM_ISO); ++j)
        {
          const double x = v[0][j], y = v[k][j];
          o.a.sy[k][j] += y;
          o.a.syy[k][j] += y * y;
          o.a.sxy[k][j] += x * y;
          if (x > 0 && y > 0) ++o.a.both[k][j];
        }
    }
  }

  void Finder::finish()
  {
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

  Call summarise(const std::vector<Evaluated>& ev, const Settings& s, const Digest::Silac2Call* ends)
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
      const char res = labels()[static_cast<std::size_t>(l)].residue;
      double decoy_sum = 0, decoy_sum2 = 0, hsum = 0, tsum = 0;
      std::vector<double> measured, measured_pairs;  // every Arg6-window pair (pro6 included); the pairs of L.pairs only
      for (int n = 1; n <= MAX_N; ++n)
        for (int kind = 0; kind < NUM_KINDS; ++kind)
        {
          std::vector<Item> items, pro_items;
          std::vector<const Match*> ms, pro_ms;
          std::vector<std::uint8_t> ends_of;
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
              ends_of.push_back(ev[i].ends);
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
          std::vector<std::uint8_t> ends_merged(items.size(), 0);
          std::vector<char> heavy_seen(items.size(), 0);
          for (std::size_t i = 0; i < rep.size(); ++i)
          {
            ends_merged[rep[i]] |= ends_of[i];
            if (sign_of[i] < 0) heavy_seen[rep[i]] = 1;
          }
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
            const std::uint8_t e = ends_merged[i];
            const std::uint8_t mine = res == 'K' ? END_K : END_R, other = res == 'K' ? END_R : END_K;
            if (e == mine) ++L.ends_agree;
            else if (e == other) ++L.ends_other;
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
      // y1 of the heavy-form MS2 (every such MS2, not de-duplicated).
      {
        // bit of the light and heavy y1 of label l: K 0, Lys4 1, Lys8 2, R 3, Arg6 4, Arg10 5
        static const int heavy_bit[NUM_LABELS] = {1, 4, 2, 5}, light_bit[NUM_LABELS] = {0, 3, 0, 3};
        const std::uint8_t hb = static_cast<std::uint8_t>(1u << heavy_bit[l]), lb = static_cast<std::uint8_t>(1u << light_bit[l]);
        for (const Evaluated& e : ev)
          for (const Match& m : e.matches)
          {
            const Shift& sf = sh[static_cast<std::size_t>(m.shift)];
            if (sf.label != l || sf.n != 1 || sf.kind != 0 || sf.sign > 0) continue;
            if (s.consistent_arg6_y1 && s.split_pro && l == 1 && proLike(e, m, sf, sh, s)) continue;
            if (s.y1_hires_only && e.lowres)
            {
              ++L.y1_lowres;  // format 5: an ion-trap MS2 does not vote
              continue;
            }
            const bool h = (e.y1 & hb) != 0, lt = (e.y1 & lb) != 0;
            if (h && !lt) ++L.y1_confirm;
            else if (lt && !h) ++L.y1_contradict;
            else if (h && lt) ++L.y1_both;
          }
        const std::size_t conf = L.y1_confirm + (s.y1_both_confirms ? L.y1_both : 0);
        const std::size_t yn = conf + L.y1_contradict;
        L.y1_check = yn < s.y1_min ? "few"
                   : static_cast<double>(conf) >= s.y1_confirm_min * static_cast<double>(yn) ? "pass" : "fail";
      }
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
      // Format 4: the MS1 check of a heavy-only call. The de-duplicated features whose MS2 has a tag ending in the
      // label's heavy residue; per feature (any of its duplicates): a light partner at the label shift (the
      // precursor the heavy form), or at a decoy shift; an enrichment peak one spacing below the monoisotopic peak,
      // or two below (its decoy). Peaks count at enr_min..enr_max of the monoisotopic peak, co-eluting with it.
      bool arg10_enrichment_confirmed = false;
      if (s.heavy_ms1)
      {
        const std::uint8_t bit = static_cast<std::uint8_t>(1u << l);
        auto enr_hit = [&](double r, double corr, std::uint32_t both) {
          return r >= s.enr_min && r <= s.enr_max && corr >= s.corr_min && both >= static_cast<std::uint32_t>(s.scans_min);
        };
        // per kept feature: heavy end, light partner, decoy partner (lower, upper), measured, enrichment, its decoy
        std::vector<std::array<char, 10>> per(feats.size(), std::array<char, 10>{});
        for (std::size_t i = 0; i < feats.size(); ++i)
        {
          const Evaluated& e = ev[feats[i].src];
          auto& f = per[feat_rep[i]];
          if (e.heavy & bit) f[0] = 1;
          for (const Match& m : e.matches)
          {
            const Shift& sf = sh[static_cast<std::size_t>(m.shift)];
            if (sf.label != l || sf.n != 1 || sf.sign > 0) continue;
            if (s.split_pro && l == 1 && proLike(e, m, sf, sh, s)) continue;
            f[static_cast<std::size_t>(1 + sf.kind)] = 1;
          }
          if (e.enr >= 0)
          {
            f[4] = 1;
            if (enr_hit(e.enr, e.enr_corr, e.enr_both)) f[5] = 1;
            if (enr_hit(e.enr2, e.enr2_corr, e.enr2_both)) f[6] = 1;
            // Resolve the AL tag-end alias with Arg10 y1 and MS1 evidence
            // from the same observation. Use the same selection for its decoy.
            if (l == 3 && (e.heavy & bit) && !e.lowres &&
                (e.y1 & (1u << 5)) && !(e.y1 & (1u << 3)))
            {
              f[7] = 1;
              if (enr_hit(e.enr, e.enr_corr, e.enr_both)) f[8] = 1;
              if (enr_hit(e.enr2, e.enr2_corr, e.enr2_both)) f[9] = 1;
            }
          }
        }
        std::size_t d_lo = 0, d_hi = 0;
        std::size_t arg10_n = 0, arg10_hits = 0, arg10_decoys = 0;
        for (std::size_t i = 0; i < feats.size(); ++i)
        {
          if (feat_rep[i] != i || !per[i][0]) continue;
          const auto& f = per[i];
          ++L.he_features;
          L.he_pairs += f[1] ? 1 : 0;
          d_lo += f[2] ? 1 : 0;
          d_hi += f[3] ? 1 : 0;
          L.he_enr_n += f[4] ? 1 : 0;
          L.he_enr += f[5] ? 1 : 0;
          L.he_enr_decoys += f[6] ? 1 : 0;
          arg10_n += f[7] ? 1 : 0;
          arg10_hits += f[8] ? 1 : 0;
          arg10_decoys += f[9] ? 1 : 0;
        }
        L.he_pair_decoys = static_cast<double>(d_lo + d_hi) / 2.0;
        auto beats = [&](std::size_t hits, double decoys) {
          return hits >= s.he_min && static_cast<double>(hits) >= s.decoy_ratio * std::max(1.0, decoys);
        };
        const bool by_pairs = L.shift_check != "fail" && beats(L.he_pairs, L.he_pair_decoys);
        const bool by_enr = beats(L.he_enr, static_cast<double>(L.he_enr_decoys)) &&
                            static_cast<double>(L.he_enr) >= s.enr_share_min * static_cast<double>(L.he_enr_n);
        arg10_enrichment_confirmed = beats(arg10_hits, static_cast<double>(arg10_decoys)) &&
            static_cast<double>(arg10_hits) >= s.enr_share_min * static_cast<double>(arg10_n);
        L.ms1_check = L.he_features < s.he_min ? "few" : (by_pairs || by_enr) ? "pass" : "fail";
      }
      // The call.
      const std::size_t ends_n = L.ends_agree + L.ends_other;
      L.ends_check = ends_n < s.ends_min ? "few"
                   : static_cast<double>(L.ends_agree) >= s.ends_agree_min * static_cast<double>(ends_n) ? "pass" : "fail";
      if (c.features < s.features_min)
      {
        L.call = "not_assessable";
        L.reason = "few_features";
        L.basis = "-";
      }
      // At least one decoy pair in the ratio: with none, pairs >= 3 x 0 would say nothing.
      else if (L.pairs >= s.pairs_min && static_cast<double>(L.pairs) >= s.decoy_ratio * std::max(1.0, L.decoys) &&
               L.rate >= s.rate_min &&
               L.y1_check != "fail" && L.shift_check != "fail")
      {
        L.call = "present";
        L.basis = "ms1_pairs";
      }
      else
      {
        L.call = "not_detected";
        L.basis = "-";
        // format 4: a heavy-only call needs MS1 support (heavy_ms1: ms1_check pass)
        if (ends && L.y1_check != "fail")
        {
          const Digest::Silac2Label& E = ends->labels[static_cast<std::size_t>(l)];
          const bool resolved_arg10 = l == 3 && E.alias == "AL" && E.route == "y" && arg10_enrichment_confirmed;
          const bool by_ends = (E.alias.empty() || resolved_arg10) && E.call == "present" && E.share >= s.ends_share_min && E.ci[0] >= s.ends_ci_low_min;
          if (by_ends && s.heavy_ms1 && L.ms1_check != "pass") L.ends_unsupported = true;
          else if (by_ends)
          {
            L.call = "present";
            L.basis = "tag_ends";
          }
        }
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
      if (a6.call == "present" && a6.basis == "ms1_pairs" && ((!s.split_pro && a10.call == "present") || nearer_pro))
      {
        a6.call = "not_assessable";
        a6.basis = "-";
        a6.reason = "pro_conversion";
      }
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
        if (L.call == "present") c.silac += (c.silac.empty() ? "" : "+") + L.name;
      if (c.silac.empty()) c.silac = "none";
    }
    return c;
  }

  void setV6(Settings& s)
  {
    s.y1_hires_only = true;
    s.y1_both_confirms = true;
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
      L.name = labels()[static_cast<std::size_t>(l)].name;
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
            ? "Label report format 5 (experimental SILAC v7, FASTAG_LABEL_FORMAT=5). For Arg6, the y1 check uses "
              "only the pairs retained after separating heavy proline, with the same resolution filter in both checks."
        : c.format == 5 ? "Label report format 5 (the SILAC v6 candidate, FASTAG_LABEL_FORMAT=5; development, not validated on held-out "
                        "data): as format 4, with the y1 check read on high-resolution MS2 only (a heavy-form MS2 with both y1 ions "
                        "confirms) and an MS1-pair call only when the pairs' median shift lies within " + g(s.shift_tol) +
                        " Da of the label's exact mass."
        : c.format == 4 ? "Label report format 4: as format 3, with charges inferred from the MS1 envelope where the precursor states "
                          "none, Arg6 pairs that look like heavy proline made from Arg10 counted apart, and a heavy-only call by tag ends "
                          "made only with MS1 support (ms1_check; experimental)."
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
    for (const LabelResult& L : c.labels)
    {
      const std::string F = u(c.features);
      const Label& lab = *std::find_if(labels().begin(), labels().end(), [&](const Label& x) { return L.name == x.name; });
      add("ms1pair", L.name + ".pairs", u(L.pairs), F,
          u(L.pairs) + " envelopes have a co-eluting partner of the same shape " + g(lab.delta, 7) + " Da away (one " +
              std::string(1, lab.residue) + ").");
      if (c.format >= 4 && L.name == "Arg6")
        add("ms1pair", "Arg6.pro6", u(L.pro6), F,
            u(L.pro6) + " pairs in the Arg6 window look like heavy proline made from Arg10 (measured shift nearer 6.0138 Da, the "
            "lighter form is itself Arg10-heavy, or the heavy form's MS2 shows the R+10 y1); they are not Arg6 pairs.");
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
      add("ms1pair", L.name + ".ends_agree", u(L.ends_agree), u(L.ends_agree + L.ends_other),
          u(L.ends_agree) + " paired spectra have tag ends of " + std::string(1, lab.residue) + " only, " + u(L.ends_other) +
              " of the other residue only.");
      add("ms1pair", L.name + ".ends_check", L.ends_check.empty() ? "-" : L.ends_check, u(L.ends_agree + L.ends_other),
          L.ends_check == "few"    ? "Fewer than " + u(s.ends_min) + " paired spectra have tag ends of one residue: not checked."
          : L.ends_check == "pass" ? "At least " + g(s.ends_agree_min) + " of the paired spectra with tag ends end in " + std::string(1, lab.residue) + "."
          : L.ends_check == "fail" ? "Fewer than " + g(s.ends_agree_min) + " of the paired spectra with tag ends end in " + std::string(1, lab.residue) +
                                         " (reported only; not part of the call)."
                                   : "Not checked.");
      if (c.format >= 5 && L.name == "Arg6" && s.split_pro)
      {
        // format 5: Arg6's shift_median is the whole window's median, heavy-proline pairs included (the pro_conversion
        // guard reads it); pairs_shift_median below leaves them out (the shift check reads it). n and text say which.
        const std::string W = u(L.pairs + L.pro6);
        add("ms1pair", "Arg6.shift_median", L.shift_median > 0 ? num(L.shift_median) : "-", W,
            L.shift_median > 0 ? "The measured mass difference of the " + W + " pairs in the Arg6 window (the " + u(L.pairs) +
                                     " Arg6 pairs and the " + u(L.pro6) + " heavy-proline pairs) has a median of " +
                                     g(L.shift_median, 7) + " Da (Arg6: " + g(lab.delta, 7) +
                                     ", heavy proline: 6.0138); the pro_conversion guard reads it."
                               : "No pair in the Arg6 window has a measured shift.");
      }
      else
        add("ms1pair", L.name + ".shift_median", L.shift_median > 0 ? num(L.shift_median) : "-", u(L.pairs),
            L.shift_median > 0 ? "The pairs' measured mass difference has a median of " + g(L.shift_median, 7) + " Da (" + L.name + ": " +
                                     g(lab.delta, 7) + ")."
                               : "There is no pair.");
      add("ms1pair", L.name + ".y1_confirm", u(L.y1_confirm), u(L.y1_confirm + L.y1_contradict),
          u(L.y1_confirm) + " MS2 of the heavy form of a pair show the heavy y1 and not the light one; " + u(L.y1_contradict) +
              " show the light y1 and not the heavy one.");
      {
        // the MS2 the check counts: format 5 (y1_both_confirms) adds those with both y1 ions, as confirming
        const std::size_t y1_conf = L.y1_confirm + (s.y1_both_confirms ? L.y1_both : 0), y1_n = y1_conf + L.y1_contradict;
        const std::string of = s.y1_both_confirms ? " (alone or with the light y1: " + u(y1_conf) + " of " + u(y1_n) + ")" : "";
        add("ms1pair", L.name + ".y1_check", L.y1_check.empty() ? "-" : L.y1_check, u(y1_n),
            L.y1_check == "few"    ? "Fewer than " + u(s.y1_min) + " heavy-form MS2 show " +
                                         (s.y1_both_confirms ? "a y1 ion" : "one of the two y1 ions") + ": not checked."
            : L.y1_check == "pass" ? "At least " + g(s.y1_confirm_min) + " of them show the heavy y1" + of + "."
            : L.y1_check == "fail" ? "Fewer than " + g(s.y1_confirm_min) + " of them show the heavy y1" + of + ": the heavy forms are not " +
                                         L.name + "-labelled."
                                   : "Not checked.");
      }
      if (c.format >= 5)
      {
        add("ms1pair", L.name + ".y1_both", u(L.y1_both), u(L.y1_confirm + L.y1_contradict + L.y1_both),
            u(L.y1_both) + " MS2 of the heavy form show both y1 ions" +
                (s.y1_both_confirms ? std::string("; they confirm (a co-isolated light peptide adds the light y1).") : std::string(".")));
        add("ms1pair", L.name + ".y1_low_res", u(L.y1_lowres), "-",
            u(L.y1_lowres) + " MS2 of the heavy form were read in an ion trap" +
                (s.y1_hires_only ? std::string(" and do not vote (a 20 ppm y1 there is chance).") : std::string(".")));
        // Arg6: the heavy-proline pairs are left out here (Arg6.shift_median above counts them in)
        const std::string pro = L.name == "Arg6" && s.split_pro ? " (the " + u(L.pro6) + " heavy-proline pairs left out)" : "";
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
      if (c.format >= 4 && s.heavy_ms1)
      {
        const std::string H = u(L.he_features);
        add("ms1pair", L.name + ".heavy_ends", H, F,
            H + " features were fragmented into MS2 with a tag ending in " + L.name + "'s heavy residue.");
        add("ms1pair", L.name + ".heavy_light_partner", u(L.he_pairs), H,
            u(L.he_pairs) + " of them have a light partner " + g(lab.delta, 7) + " Da lower; the decoy shifts give " +
                g(L.he_pair_decoys, 4) + " on average.");
        add("ms1pair", L.name + ".heavy_light_decoys", num(L.he_pair_decoys), H,
            "The decoy shifts give " + g(L.he_pair_decoys, 4) + " heavy-end features with a partner on average.");
        add("ms1pair", L.name + ".heavy_enrichment", u(L.he_enr), u(L.he_enr_n),
            u(L.he_enr) + " of the " + u(L.he_enr_n) + " heavy-end features measured there show an enrichment peak one isotope spacing below "
            "the monoisotopic peak (" + g(s.enr_min) + "-" + g(s.enr_max) + " of it, co-eluting): a label atom that is not heavy.");
        add("ms1pair", L.name + ".heavy_enrichment_decoys", u(L.he_enr_decoys), u(L.he_enr_n),
            u(L.he_enr_decoys) + " show such a peak two spacings below (the decoy).");
        add("ms1pair", L.name + ".ms1_check", L.ms1_check.empty() ? "-" : L.ms1_check, H,
            L.ms1_check == "few"    ? "Fewer than " + u(s.he_min) + " heavy-end features: a heavy-only call by tag ends is not made."
            : L.ms1_check == "pass" ? "MS1 supports a heavy-only call: at least " + u(s.he_min) + " heavy-end features have a light partner "
                                          "(at least " + g(s.decoy_ratio) + " x the decoy-shift partners), or at least " + u(s.he_min) +
                                          " have an enrichment peak (at least " + g(s.decoy_ratio) + " x the M-2 decoys and on at least " +
                                          g(s.enr_share_min) + " of those measured)."
            : L.ms1_check == "fail" ? "No MS1 support for a heavy-only call: neither " + u(s.he_min) + " heavy-end features with light "
                                          "partners at " + g(s.decoy_ratio) + " x their decoys, nor " + u(s.he_min) +
                                          " with enrichment peaks at " + g(s.decoy_ratio) + " x their decoys and on " + g(s.enr_share_min) +
                                          " of those measured."
                                    : "Not checked.");
      }
      std::string d;
      if (L.call == "present" && L.basis == "ms1_pairs")
        d = L.name + " is present: " + u(L.pairs) + " pairs (at least " + u(s.pairs_min) + "), at least " + g(s.decoy_ratio) +
            " x the decoys, excess rate at least " + g(s.rate_min) + ".";
      else if (L.call == "present")
        d = s.heavy_ms1 ? L.name + " is present by its tag ends (share at least " + g(s.ends_share_min) +
                              ", format 2), with MS1 support (ms1_check): a heavy-only run has no light partners."
                        : L.name + " is present by its tag ends alone (share at least " + g(s.ends_share_min) +
                              ", format 2): a heavy-only run has no light partners.";
      else if (L.call == "not_detected")
        d = L.y1_check == "fail"     ? L.name + " is not detected: the heavy forms' MS2 do not show the heavy y1."
            : L.shift_check == "fail" ? L.name + " is not detected: the pairs' median shift is not " + L.name + "'s mass."
            : L.ends_unsupported     ? L.name + " is not detected: the pairs do not reach the minimum count, decoy ratio or excess rate, and "
                                       "the tag ends' heavy-only call has no MS1 support (ms1_check " + L.ms1_check + ")."
                                   : L.name + " is not detected: the pairs do not reach the minimum count, decoy ratio or excess rate.";
      else if (L.reason == "pro_conversion")
        d = L.name + " is not assessable: Arg10 is present or the pairs' median mass difference is nearer heavy proline (6.0138 Da, made from Arg10) than Arg6.";
      else if (L.reason == "no_ms1")
        d = L.name + " is not assessable: there is no MS1 spectrum to read.";
      else
        d = L.name + " is not assessable: " + u(c.features) + " features are fewer than " + u(s.features_min) + ".";
      add("ms1pair", L.name + ".call", L.call, F, d);
      add("ms1pair", L.name + ".basis", L.basis.empty() ? "-" : L.basis, "-",
          L.basis == "ms1_pairs" ? "The call rests on MS1 pairs." : L.basis == "tag_ends" ? "The call rests on tag ends." : "No basis.");
      add("ms1pair", L.name + ".reason", L.reason.empty() ? "-" : L.reason, "-",
          L.reason.empty() ? L.name + " is assessed." : "The rule that makes " + L.name + " not assessable is " + L.reason + ".");
    }
    if (c.called)
    {
      add(SEC, "status", "call", "-", "A format-" + F3 + " SILAC call is made.");
      add(SEC, "silac", c.silac, "-",
          c.silac == "none" ? "No label is present." : "Present: " + c.silac + ".");
      add(SEC, "reason", "-", "-", "Called.");
    }
    else
    {
      add(SEC, "status", "no_call", "-", "No format-" + F3 + " SILAC call is made.");
      add(SEC, "silac", "-", "-", "No call.");
      add(SEC, "reason", c.reason, "-",
          c.reason == "no_ms1" ? "There is no MS1 spectrum to read (" + c.ms1_source + ")."
                               : u(c.features) + " features are fewer than " + u(s.features_min) + ".");
    }
    return out;
  }

  bool dump(const std::string& path, const std::vector<Evaluated>& ev, const Settings& s)
  {
    std::ofstream o(path);
    if (!o) return false;
    const auto sh = shifts(s.decoy_offset);
    o << "rt\tmono\tz\tim\tends\ty1\tscans\tfeature\tlabel\tn\tsign\tkind\tcos\tcorr\tboth\ttail\tpre_heavy\tpre_light\theavy\tlight\tmatch\tpeak\tinferred\tmeasured\n";
    char b[512];
    for (const Evaluated& e : ev)
    {
      if (e.candidates.empty())
      {
        std::snprintf(b, sizeof b, "%.3f\t%.6f\t%d\t%.4f\t%u\t%u\t%zu\t%d\t-\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t%d\t0\n", e.rt, e.mono,
                      e.z, e.im, static_cast<unsigned>(e.ends), static_cast<unsigned>(e.y1), e.scans, e.feature ? 1 : 0, e.inferred ? 1 : 0);
        o << b;
        continue;
      }
      for (const Candidate& c : e.candidates)
      {
        const Shift& sf = sh[static_cast<std::size_t>(c.shift)];
        std::snprintf(b, sizeof b, "%.3f\t%.6f\t%d\t%.4f\t%u\t%u\t%zu\t%d\t%s\t%d\t%d\t%d\t%.4f\t%.4f\t%u\t%.4g\t%.4g\t%.4g\t%.6g\t%.6g\t%d\t%.4g\t%d\t%.5f\n",
                      e.rt, e.mono, e.z, e.im, static_cast<unsigned>(e.ends), static_cast<unsigned>(e.y1), e.scans, e.feature ? 1 : 0,
                      labels()[static_cast<std::size_t>(sf.label)].name, sf.n, sf.sign, sf.kind, c.cos, c.corr, c.both,
                      c.tail, c.pre_heavy, c.pre_light, c.heavy, c.light, c.match ? 1 : 0, c.peak, e.inferred ? 1 : 0,
                      [&] { for (const Match& m : e.matches) if (m.shift == c.shift) return m.measured; return 0.0; }());
        o << b;
      }
    }
    return static_cast<bool>(o);
  }

  bool dumpFeatures(const std::string& path, const std::vector<Evaluated>& ev, const Settings& s)
  {
    std::ofstream o(path);
    if (!o) return false;
    const auto sh = shifts(s.decoy_offset);
    o << "rt\tmono\tz\tim\tends\theavy\ty1\tinferred\tp0\tp1\tenr\tenr_corr\tenr_both\tenr2\tenr2_corr\tenr2_both\tmatches\n";
    char b[512];
    for (const Evaluated& e : ev)
    {
      if (!e.feature) continue;
      std::string m;
      for (const Match& x : e.matches)
      {
        const Shift& sf = sh[static_cast<std::size_t>(x.shift)];
        if (!m.empty()) m += ',';
        m += std::string(labels()[static_cast<std::size_t>(sf.label)].name) + ':' + std::to_string(sf.n) + ':' +
             (sf.sign > 0 ? '+' : '-') + ':' + std::to_string(sf.kind);
      }
      std::snprintf(b, sizeof b, "%.3f\t%.6f\t%d\t%.4f\t%u\t%u\t%u\t%d\t%.6g\t%.6g\t%.5g\t%.4f\t%u\t%.5g\t%.4f\t%u\t", e.rt, e.mono,
                    e.z, e.im, static_cast<unsigned>(e.ends), static_cast<unsigned>(e.heavy), static_cast<unsigned>(e.y1),
                    e.inferred ? 1 : 0, e.p0, e.p1, e.enr, e.enr_corr, e.enr_both, e.enr2, e.enr2_corr, e.enr2_both);
      o << b << (m.empty() ? "-" : m) << '\n';
    }
    return static_cast<bool>(o);
  }
}
