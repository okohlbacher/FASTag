// Mass-shift survey (1.21.6): combined shifts, isotope variants, families (see ShiftCompose.h).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "ShiftCompose.h"

#include <OpenMS/SYSTEM/File.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <numeric>
#include <sstream>
#include <tuple>

namespace FASTag
{
  namespace ShiftCompose
  {
    namespace
    {
      /// One candidate: members (list indices, ascending), label units, error.
      struct Cand
      {
        std::vector<int> members;
        int units = 0;
        double error = 0.0;
        double prior = 1.0;
      };

      double massOf(const std::vector<int>& members, int units, int label, const std::vector<Digest::GapMod>& mods)
      {
        // Summed in index order, then the label units: the same bits on every platform.
        double m = 0.0;
        for (int i : members) m += mods[static_cast<std::size_t>(i)].mass;
        for (int u = 0; u < units; ++u) m += mods[static_cast<std::size_t>(label)].mass;
        return m;
      }

      /// explain()'s order with label units after the members, then the indices.
      bool better(const Cand& a, const Cand& b)
      {
        if (a.members.size() != b.members.size()) return a.members.size() < b.members.size();
        if (a.units != b.units) return a.units < b.units;
        if (a.prior != b.prior) return a.prior > b.prior;
        const double ea = std::fabs(a.error), eb = std::fabs(b.error);
        if (ea != eb) return ea < eb;
        return a.members < b.members;
      }
    }

    std::string modName(const Digest::GapMod& m)
    {
      return m.name == "TMTpro" ? std::string("TMTpro/iTRAQ8plex") : m.name;
    }

    std::string formatReading(const Reading& r, int label, const std::vector<Digest::GapMod>& mods)
    {
      std::vector<int> all = r.members;
      for (int u = 0; u < r.label_units; ++u) all.push_back(label);
      std::sort(all.begin(), all.end());
      std::string out;
      for (int i : all) out += (out.empty() ? "" : " + ") + modName(mods[static_cast<std::size_t>(i)]);
      return out;
    }

    Result compose(const std::vector<RowIn>& rows, const std::vector<Digest::GapMod>& mods,
                   const std::vector<bool>& is_label, const Settings& s)
    {
      Result res;
      const std::size_t n = rows.size();
      res.rows.assign(n, RowOut());
      for (const RowIn& r : rows)
        if (std::fabs(r.delta) >= s.shift_min) res.shifted += r.spectra;

      // ---- isotope variants (#315) ----
      // The grouping at a step (13C, or a fake step of the chance control) and a parent minimum.
      std::vector<std::size_t> order(n);
      std::iota(order.begin(), order.end(), std::size_t{0});
      std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (rows[a].spectra != rows[b].spectra) return rows[a].spectra > rows[b].spectra;
        if (rows[a].delta != rows[b].delta) return rows[a].delta < rows[b].delta;
        return a < b;
      });
      std::vector<std::size_t> rank(n);
      for (std::size_t k = 0; k < n; ++k) rank[order[k]] = k;
      // Rows by delta, for the parent look-up.
      std::vector<std::size_t> by_delta(n);
      std::iota(by_delta.begin(), by_delta.end(), std::size_t{0});
      std::sort(by_delta.begin(), by_delta.end(), [&](std::size_t a, std::size_t b) {
        return rows[a].delta != rows[b].delta ? rows[a].delta < rows[b].delta : a < b;
      });
      struct Link
      {
        int parent = -1, step = 0;
        double error = 0.0;
      };
      // A fake step's deamidation-type alternative scales with it, so the control asks the same question.
      auto group = [&](double unit, std::uint64_t parent_min) {
        std::vector<Link> link(n);
        const double alt = DEAMIDATION * unit / C13;
        for (std::size_t k = 0; k < n; ++k)
        {
          const std::size_t v = order[k];
          const RowIn& V = rows[v];
          if (V.gapped == 0 || V.prec_flank != V.gapped) continue;
          const double cap = std::min(V.tol_da, s.iso_cap);
          int best = -1, best_step = 0;
          double best_e = 0.0;
          for (int step = 1; step <= 2; ++step)
          {
            const double want = V.delta - step * unit;
            auto lo = std::lower_bound(by_delta.begin(), by_delta.end(), want - cap,
                                       [&](std::size_t i, double x) { return rows[i].delta < x; });
            for (auto it = lo; it != by_delta.end() && rows[*it].delta <= want + cap; ++it)
            {
              const std::size_t p = *it;
              if (p == v || rank[p] >= k || link[p].parent >= 0 || rows[p].spectra < parent_min) continue;
              const double off = V.delta - rows[p].delta;
              const double e = off - step * unit;
              if (std::fabs(e) > cap) continue;
              bool nearer = true;
              for (int d = 1; d <= step; ++d)
                nearer = nearer && std::fabs(e) < std::fabs(off - (step * unit - d * (unit - alt)));
              if (!nearer) continue;
              bool veto = false;
              for (const NameFit& f : V.names)
                veto = veto || (f.support > 0 && 2 * f.support >= V.localized && std::fabs(f.error) < std::fabs(e));
              if (veto) continue;
              const bool take = best < 0 || std::fabs(e) < std::fabs(best_e) ||
                                (std::fabs(e) == std::fabs(best_e) &&
                                 (rows[p].spectra > rows[static_cast<std::size_t>(best)].spectra ||
                                  (rows[p].spectra == rows[static_cast<std::size_t>(best)].spectra &&
                                   rows[p].delta < rows[static_cast<std::size_t>(best)].delta)));
              if (take) { best = static_cast<int>(p); best_step = step; best_e = e; }
            }
          }
          if (best >= 0) link[v] = Link{best, best_step, best_e};
        }
        return link;
      };
      // Grouped spectra, recorded for the control report (Result::control).
      auto grouped = [&](const std::vector<Link>& link, std::uint64_t pm, double unit) {
        std::uint64_t g = 0, r = 0;
        for (std::size_t i = 0; i < n; ++i)
          if (link[i].parent >= 0) { g += rows[i].spectra; ++r; }
        res.control.push_back(ControlRow{pm, unit, r, g});
        return g;
      };
      // The run's own chance control: the smallest parent minimum of the ladder whose fake-step
      // pairing (the most of any fake step) is at most chance_limit of the 13C grouping; none: no grouping.
      res.iso_parent_min = 0;
      for (std::uint64_t pm : s.parent_ladder)
      {
        const std::vector<Link> link = group(C13, pm);
        const std::uint64_t real = grouped(link, pm, C13);
        std::uint64_t chance = 0;
        for (double st : s.fake_steps) chance = std::max(chance, grouped(group(st, pm), pm, st));
        // Extra steps (a proof's own fake steps), recorded only.
        for (double st : s.control_steps) grouped(group(st, pm), pm, st);
        if (real == 0 || static_cast<double>(chance) > s.chance_limit * static_cast<double>(real)) continue;
        res.iso_parent_min = pm;
        res.iso_chance = chance;
        for (std::size_t v = 0; v < n; ++v)
        {
          if (link[v].parent < 0) continue;
          res.rows[v].parent = link[v].parent;
          res.rows[v].step = link[v].step;
          res.rows[v].iso_error = link[v].error;
          res.rows[static_cast<std::size_t>(link[v].parent)].isotope_spectra += rows[v].spectra;
        }
        break;
      }
      auto total = [&](std::size_t i) { return rows[i].spectra + res.rows[i].isotope_spectra; };
      // A parent's spectra (with its variants') less the extension/truncation ones (the label rule).
      std::vector<std::uint64_t> eligible(n, 0);
      for (std::size_t i = 0; i < n; ++i)
      {
        const int p = res.rows[i].parent;
        eligible[p >= 0 ? static_cast<std::size_t>(p) : i] += rows[i].spectra - std::min(rows[i].ext_trunc, rows[i].spectra);
      }

      // ---- the run's label ----
      if (mods.size() == is_label.size())
      {
        std::uint64_t best_n = 0;
        const double need = std::max(static_cast<double>(s.seen_min), s.label_share * static_cast<double>(res.shifted));
        for (std::size_t L = 0; L < mods.size(); ++L)
        {
          if (!is_label[L]) continue;
          std::uint64_t got = 0;
          for (std::size_t i = 0; i < n; ++i)
            if (res.rows[i].parent < 0 && std::fabs(rows[i].delta - mods[L].mass) <= rows[i].tol_da)
              got += eligible[i];
          if (static_cast<double>(got) >= need && got > best_n) { best_n = got; res.label = static_cast<int>(L); }
        }
      }

      // ---- compositions (#314) ----
      std::vector<Digest::GapMod> pool;
      std::vector<int> pool_index;  // pool -> mods
      for (std::size_t i = 0; i < mods.size(); ++i)
        if (static_cast<int>(i) != res.label) { pool.push_back(mods[i]); pool_index.push_back(static_cast<int>(i)); }
      const std::vector<Digest::Combo> combos = Digest::combinations(pool, s.max_members);
      const int max_units = res.label >= 0 ? s.max_label_units : 0;
      std::vector<std::vector<Cand>> cands(n);
      for (std::size_t i = 0; i < n; ++i)
      {
        if (res.rows[i].parent >= 0 || std::fabs(rows[i].delta) < s.shift_min) continue;
        const double tol = rows[i].tol_da;
        for (int u = 0; u <= max_units; ++u)
        {
          const double target = rows[i].delta - (u ? u * mods[static_cast<std::size_t>(res.label)].mass : 0.0);
          if (u > 0)
          {
            const double e = rows[i].delta - massOf({}, u, res.label, mods);
            if (std::fabs(e) <= tol) cands[i].push_back(Cand{{}, u, e, 1.0});
          }
          for (const std::vector<int>& c : Digest::explain(combos, pool, target, tol))
          {
            Cand x;
            for (int m : c) x.members.push_back(pool_index[static_cast<std::size_t>(m)]);
            std::sort(x.members.begin(), x.members.end());
            x.units = u;
            x.error = rows[i].delta - massOf(x.members, u, res.label, mods);
            if (std::fabs(x.error) > tol) continue;  // explain()'s window is on its own sum
            for (int m : x.members) x.prior *= mods[static_cast<std::size_t>(m)].prior;
            cands[i].push_back(std::move(x));
          }
        }
      }
      auto distinct = [](const std::vector<int>& m) {
        std::vector<int> d = m;
        d.erase(std::unique(d.begin(), d.end()), d.end());
        return d;
      };
      // The best admissible reading and its better-fitting rivals.
      auto choose = [&](const std::vector<Cand>& cs, const std::vector<char>* seen, std::vector<const Cand*>& out) {
        out.clear();
        const Cand* best = nullptr;
        std::vector<const Cand*> ok;
        for (const Cand& c : cs)
        {
          bool admissible = c.members.size() <= 1;
          if (!admissible && seen)
          {
            admissible = true;
            for (int m : distinct(c.members)) admissible = admissible && (*seen)[static_cast<std::size_t>(m)];
          }
          if (!admissible) continue;
          ok.push_back(&c);
          if (!best || better(c, *best)) best = &c;
        }
        if (!best) return;
        out.push_back(best);
        std::vector<const Cand*> rivals;
        for (const Cand* c : ok)
          if (c != best && c->members.size() == best->members.size() && c->units == best->units &&
              c->members != best->members && std::fabs(c->error) < std::fabs(best->error))
            rivals.push_back(c);
        std::sort(rivals.begin(), rivals.end(), [](const Cand* a, const Cand* b) {
          const double ea = std::fabs(a->error), eb = std::fabs(b->error);
          return ea != eb ? ea < eb : a->members < b->members;
        });
        for (const Cand* c : rivals)
          if (out.size() < 3) out.push_back(c);
      };
      // Seen: the sole once-taken member of unambiguous single-member best readings, summed over parents.
      std::vector<std::uint64_t> seen_n(mods.size(), 0);
      std::vector<const Cand*> pick;
      for (std::size_t i = 0; i < n; ++i)
      {
        choose(cands[i], nullptr, pick);
        if (pick.size() == 1 && pick[0]->members.size() == 1)
          seen_n[static_cast<std::size_t>(pick[0]->members[0])] += total(i);
      }
      std::vector<char> seen(mods.size(), 0);
      for (std::size_t m = 0; m < mods.size(); ++m)
        if (seen_n[m] >= s.seen_min)
        {
          seen[m] = 1;
          res.seen.push_back(static_cast<int>(m));
        }
      for (std::size_t i = 0; i < n; ++i)
      {
        choose(cands[i], &seen, pick);
        // A row nearer k x 13C (k = 1, 2) than its best composition is an
        // isotope pick of an unmodified peptide, not that composition (a
        // +1.0035 row is not Deamidated, 19.5 mDa off).
        if (!pick.empty())
        {
          const double iso = std::min(std::fabs(rows[i].delta - C13), std::fabs(rows[i].delta - 2 * C13));
          if (iso < std::fabs(pick[0]->error)) pick.clear();
        }
        for (const Cand* c : pick) res.rows[i].readings.push_back(Reading{c->members, c->units, c->error});
        if (pick.size() != 1) continue;
        const std::vector<int> d = distinct(pick[0]->members);
        if (d.size() == 1)
        {
          res.rows[i].family = d[0];
          res.rows[i].family_units = static_cast<int>(pick[0]->members.size());
        }
        else if (d.empty() && pick[0]->units > 0)
        {
          res.rows[i].family = res.label;
          res.rows[i].family_units = pick[0]->units;
        }
      }
      // ---- families of the variants: their parent's ----
      for (std::size_t i = 0; i < n; ++i)
      {
        const int p = res.rows[i].parent;
        if (p < 0) continue;
        res.rows[i].family = res.rows[static_cast<std::size_t>(p)].family;
        res.rows[i].family_units = res.rows[static_cast<std::size_t>(p)].family_units;
      }
      return res;
    }

    SiteTable shownSites(const std::string& path, std::string* error)
    {
      SiteTable out;
      std::string resolved = path;
      try
      {
        if (!OpenMS::File::exists(resolved)) resolved = OpenMS::File::find(path);
      }
      catch (const std::exception& e)
      {
        if (error) *error = "cannot find '" + path + "': " + e.what();
        return out;
      }
      std::ifstream in(resolved, std::ios::binary);
      if (!in)
      {
        if (error) *error = "cannot read '" + resolved + "'";
        return out;
      }
      std::stringstream ss;
      ss << in.rdbuf();
      const std::string x = ss.str();
      // attr(tag, name): the value of name="..." inside one tag's text.
      auto attr = [](const std::string& tag, const char* name) {
        const std::string key = std::string(" ") + name + "=\"";
        const std::size_t a = tag.find(key);
        if (a == std::string::npos) return std::string();
        const std::size_t b = tag.find('"', a + key.size());
        std::string v = b == std::string::npos ? std::string() : tag.substr(a + key.size(), b - a - key.size());
        // The five XML entities (titles hold "Gln-&gt;pyro-Glu").
        static const std::pair<const char*, char> ent[] = {{"&gt;", '>'}, {"&lt;", '<'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&amp;", '&'}};
        for (const auto& [e, c] : ent)
          for (std::size_t at2 = v.find(e); at2 != std::string::npos; at2 = v.find(e, at2 + 1))
            v.replace(at2, std::strlen(e), 1, c);
        return v;
      };
      std::string title;
      std::size_t at = 0;
      while ((at = x.find('<', at)) != std::string::npos)
      {
        const std::size_t end = x.find('>', at);
        if (end == std::string::npos) break;
        const std::string tag = x.substr(at, end - at + 1);
        at = end + 1;
        if (tag.compare(0, 10, "<umod:mod ") == 0) title = attr(tag, "title");
        else if (tag.compare(0, 18, "<umod:specificity ") == 0 && !title.empty())
        {
          if (attr(tag, "hidden") != "0") continue;
          const std::string site = attr(tag, "site"), pos = attr(tag, "position");
          SiteSpec sp;
          if (site.size() == 1 && site[0] >= 'A' && site[0] <= 'Z') sp.origin = site[0];
          else if (site == "N-term" || site == "C-term") sp.origin = 'X';
          else continue;
          if (pos == "Anywhere") sp.term = 'A';
          else if (pos == "Any N-term") sp.term = 'N';
          else if (pos == "Any C-term") sp.term = 'C';
          else if (pos == "Protein N-term") sp.term = 'n';
          else if (pos == "Protein C-term") sp.term = 'c';
          else continue;
          if (sp.term == 'A' && sp.origin == 'X') continue;
          out[title].push_back(sp);
        }
      }
      if (out.empty() && error) *error = "no shown specificity in '" + resolved + "'";
      return out;
    }

    bool carries(const Region& r, const std::vector<const std::vector<SiteSpec>*>& units)
    {
      // Sites: the region's side chains (0..L-1), then its N- and C-terminus (L, L+1).
      const std::size_t L = r.residues.size();
      std::vector<char> used(L + 2, 0);
      auto fits = [&](const SiteSpec& sp, std::size_t site) {
        if (site < L) return sp.term == 'A' && sp.origin == r.residues[site];
        if (site == L)
          return L > 0 && r.nterm && (sp.term == 'N' || (sp.term == 'n' && r.prot_nterm)) &&
                 (sp.origin == 'X' || sp.origin == r.residues.front());
        return L > 0 && r.cterm && (sp.term == 'C' || (sp.term == 'c' && r.prot_cterm)) &&
               (sp.origin == 'X' || sp.origin == r.residues.back());
      };
      // Depth-first: the units are few (at most 5), the sites a region's length.
      std::vector<std::size_t> idx(units.size());
      std::iota(idx.begin(), idx.end(), std::size_t{0});
      // Fail first: the units with the fewest viable sites in this region first (one with none: false at once).
      std::vector<std::size_t> viable(units.size(), 0);
      for (std::size_t u = 0; u < units.size(); ++u)
      {
        if (!units[u]) return false;
        for (std::size_t site = 0; site < L + 2; ++site)
        {
          bool ok = false;
          for (const SiteSpec& one : *units[u]) ok = ok || fits(one, site);
          viable[u] += ok;
        }
        if (!viable[u]) return false;
      }
      // Pigeonhole: units that share one candidate list need that many sites (2 x Phospho on one S).
      std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) { return viable[a] < viable[b]; });
      for (std::size_t k = 0; k < idx.size(); ++k)
        if (viable[idx[k]] < k + 1 && std::all_of(idx.begin(), idx.begin() + static_cast<std::ptrdiff_t>(k) + 1,
                                                  [&](std::size_t u) { return units[u] == units[idx[k]]; }))
          return false;
      std::function<bool(std::size_t)> place = [&](std::size_t k) -> bool {
        if (k == idx.size()) return true;
        const std::vector<SiteSpec>* sp = units[idx[k]];
        if (!sp) return false;
        for (std::size_t site = 0; site < L + 2; ++site)
        {
          if (used[site]) continue;
          bool ok = false;
          for (const SiteSpec& one : *sp) ok = ok || fits(one, site);
          if (!ok) continue;
          used[site] = 1;
          if (place(k + 1)) return true;
          used[site] = 0;
        }
        return false;
      };
      return place(0);
    }
  }
}
