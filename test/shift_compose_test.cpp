// Mass-shift survey (1.21.6, #314-#316): isotope variants, compositions and
// families of -delta_out rows (ShiftCompose), on synthetic rows built from
// the shipped massgap_mods.tsv masses, and the shown Unimod sites read from
// OpenMS's own unimod.xml.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "ShiftCompose.h"

#include <OpenMS/CHEMISTRY/ModificationsDB.h>
#include <OpenMS/CHEMISTRY/ResidueModification.h>

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace FASTag;
namespace SC = FASTag::ShiftCompose;
namespace FD = FASTag::Digest;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
  }

  // A row on the precursor flank (all gaps), tolerance 10 ppm of 2,000 Da.
  SC::RowIn row(double delta, std::uint64_t n, bool prec = true)
  {
    SC::RowIn r;
    r.delta = delta;
    r.spectra = n;
    r.tol_da = 0.02;
    r.gapped = std::abs(delta) > 1e-6 ? n : 0;
    r.prec_flank = prec ? r.gapped : 0;
    return r;
  }

  int idx(const std::vector<FD::GapMod>& mods, const std::string& name)
  {
    for (size_t i = 0; i < mods.size(); ++i)
      if (mods[i].name == name) return static_cast<int>(i);
    return -1;
  }

  std::string comp(const SC::Result& r, size_t i, const std::vector<FD::GapMod>& mods)
  {
    std::string out;
    for (const SC::Reading& x : r.rows[i].readings)
      out += (out.empty() ? "" : ";") + SC::formatReading(x, r.label, mods);
    return out.empty() ? "-" : out;
  }
}

int main(int argc, char** argv)
{
  const std::string fixtures = argc > 1 ? argv[1] : "test/fixtures";
  const std::string digest = argc > 2 ? argv[2] : "data/digest";
  std::vector<FD::GapMod> mods;
  {
    std::ifstream in(digest + "/massgap_mods.tsv");
    std::string err;
    if (!in || !FD::parseGapMods(in, mods, &err))
    {
      std::cerr << "cannot read " << digest << "/massgap_mods.tsv: " << err << "\n";
      return 1;
    }
    const OpenMS::ModificationsDB* mdb = OpenMS::ModificationsDB::getInstance();
    for (FD::GapMod& m : mods) m.mass = mdb->getModification(m.site)->getDiffMonoMass();
  }
  std::vector<bool> is_label;
  for (const FD::GapMod& m : mods) is_label.push_back(m.name == "TMT6plex" || m.name == "TMTpro" || m.name == "iTRAQ4plex");
  const int P = idx(mods, "Phospho"), T = idx(mods, "TMT6plex"), S = idx(mods, "Sulfo");
  check(P >= 0 && T >= 0 && S >= 0, "massgap_mods.tsv lists Phospho, TMT6plex and Sulfo");
  const double mP = mods[static_cast<size_t>(P)].mass, mT = mods[static_cast<size_t>(T)].mass;
  const double mS = mods[static_cast<size_t>(S)].mass;
  SC::Settings s;
  const double C13 = SC::C13;

  // ------------------------------------------------ the motivating run (C05)
  // TMT alone (73), TMT + P (39) and its 13C (15), TMT + 2P (13) and its 13C
  // (10), TMT + 3P (5), a deamidation-side row next to TMT + P (5), an
  // unrelated row.
  std::vector<SC::RowIn> rows = {row(0.0, 6),
                                 row(mT + 0.0019, 73, false),
                                 row(mT + mP + 0.0027, 39),
                                 row(mT + mP + 0.0027 + C13 - 0.0039, 15),
                                 row(mT + 2 * mP - 0.0004, 13),
                                 row(mT + 2 * mP - 0.0004 + C13 - 0.0009, 10),
                                 row(mT + 3 * mP + 0.0061, 5),
                                 row(mT + mP + 0.0027 + SC::DEAMIDATION + 0.0005, 5),
                                 row(-9.0615, 11)};
  rows[1].prec_flank = 6;  // the TMT row: mostly fragment-flank gaps
  SC::Result r = SC::compose(rows, mods, is_label, s);
  check(r.label == T, "TMT6plex is the run's label");
  check(r.shifted == 73 + 39 + 15 + 13 + 10 + 5 + 5 + 11, "shifted samples: every row but the zero row");
  check(r.rows[3].parent == 2 && r.rows[3].step == 1, "310.13 is 309.13's 13C+1 variant");
  check(r.rows[5].parent == 4 && r.rows[5].step == 1, "390.10 is 389.10's 13C+1 variant");
  check(r.rows[2].isotope_spectra == 15 && r.rows[4].isotope_spectra == 10, "parents carry their variants' spectra");
  check(r.rows[7].parent < 0, "a row 0.9845 above the parent (deamidation side) is not an isotope variant");
  check(comp(r, 1, mods) == "TMT6plex", "229.16: TMT6plex");
  check(comp(r, 2, mods) == "Phospho + TMT6plex", "309.13: Phospho + TMT6plex, in list order");
  check(comp(r, 4, mods) == "Phospho + Phospho + TMT6plex", "389.10: 2 x Phospho + TMT6plex (Phospho seen)");
  check(comp(r, 6, mods) == "Phospho + Phospho + Phospho + TMT6plex", "469.07: 3 x Phospho + TMT6plex");
  check(comp(r, 3, mods) == "-", "an isotope variant gets no composition of its own");
  check(r.rows[2].family == P && r.rows[2].family_units == 1, "309.13 in the Phospho family, 1 unit");
  check(r.rows[4].family == P && r.rows[4].family_units == 2, "389.10 in the Phospho family, 2 units");
  check(r.rows[3].family == P, "the variant row shows its parent's family");
  check(r.rows[1].family == T && r.rows[1].family_units == 1, "a label-only row is the label's family");
  check(r.rows[0].readings.empty() && r.rows[0].family < 0, "the zero row has no composition");
  check(std::abs(r.rows[2].readings[0].error - 0.0027) < 1e-9, "error = delta - composition mass");

  // --------------------------------------------------- no false Phospho
  // An exact Sulfo row: Phospho's prior (0.7 > 0.2) must not win over a closer fit.
  {
    std::vector<SC::RowIn> rr = {row(mS, 30)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[0].readings.size() == 2, "an exact Sulfo row is ambiguous between Sulfo and Phospho");
    check(x.rows[0].family < 0, "an ambiguous row is in no family");
    check(comp(x, 0, mods) == "Phospho;Sulfo", "the ambiguous cell: the prior's reading, then the better fit");
  }
  {
    // A row on Phospho's mass is named Phospho (Sulfo fits worse).
    std::vector<SC::RowIn> rr = {row(mP + 0.0005, 30)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(comp(x, 0, mods) == "Phospho" && x.rows[0].family == P, "a row at Phospho's mass is Phospho");
  }
  {
    // Label-free: a 20-spectrum cluster at TMT's mass among 5,000 shifted
    // samples is under 2 %: no label; 309.13 then needs Phospho and TMT6plex
    // both seen to be named.
    std::vector<SC::RowIn> rr = {row(mT, 20), row(mT + mP, 20), row(500.0, 4960)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.label < 0, "a small TMT-mass cluster does not make TMT6plex the run's label");
    check(x.rows[1].family != P, "without the label and an unseen Phospho, 309.13 is not credited to Phospho");
  }
  {
    // Extension-classed spectra do not activate a label.
    std::vector<SC::RowIn> rr = {row(mT, 40), row(mT + mP, 25)};
    rr[0].ext_trunc = 40;
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.label < 0, "extension spectra at TMT's mass do not make it the label");
  }
  {
    // Repeated members need the member seen; split rows of one shift add up.
    std::vector<SC::RowIn> rr = {row(mT, 100, false), row(mT + mP + 0.002, 12, false), row(mT + mP - 0.004, 11, false),
                                 row(mT + 2 * mP, 8, false)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[3].family == P && x.rows[3].family_units == 2, "split TMT+P rows (12 + 11) make Phospho seen");
    std::vector<SC::RowIn> r2 = {row(mT, 100, false), row(mT + mP + 0.002, 12, false), row(mT + 2 * mP, 8, false)};
    const SC::Result y = SC::compose(r2, mods, is_label, s);
    check(y.rows[2].family != P, "TMT+2P is not named while Phospho is unseen (12 < 20)");
  }

  // ------------------------------------------------------ isotope rules
  {
    // A mixed-flank row is never a variant; a parent needs >= 3 spectra and
    // at least the variant's spectra; the cap holds against the tolerance.
    std::vector<SC::RowIn> rr = {row(100.0, 10), row(100.0 + C13, 4, false), row(200.0, 2), row(200.0 + C13, 2),
                                 row(300.0, 3), row(300.0 + C13, 8), row(400.0, 10), row(400.0 + C13 + 0.012, 3),
                                 row(500.0, 10), row(500.0 + 2 * C13 + 0.002, 3)};
    rr[1].prec_flank = 3;
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[1].parent < 0, "a row with a fragment-flank gap is not a variant");
    check(x.rows[3].parent < 0, "a 2-spectrum row is no parent");
    check(x.rows[5].parent < 0, "a row is never absorbed by a smaller one");
    check(x.rows[7].parent < 0, "12 mDa off 13C is beyond the 9.67 mDa cap");
    check(x.rows[9].parent == 8 && x.rows[9].step == 2, "+2 x 13C groups with the parent directly");
  }
  {
    // A better residue-specific name covering half the localized spectra vetoes the variant.
    std::vector<SC::RowIn> rr = {row(100.0, 10), row(100.0 + C13 + 0.004, 4)};
    rr[1].localized = 4;
    rr[1].names.push_back({0.001, 3});
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[1].parent < 0, "a better-fitting localized name keeps the row its own");
  }
  {
    // Parent choice: the smallest error, not the most spectra.
    std::vector<SC::RowIn> rr = {row(309.1295, 81), row(309.1340, 19), row(310.1370 + 0.0, 6)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[2].parent == 1, "the closer parent (0.4 mDa) wins over the larger one (4.1 mDa)");
  }
  {
    // Deterministic: the same rows in another order give the same readings.
    std::vector<SC::RowIn> rev(rows.rbegin(), rows.rend());
    const SC::Result x = SC::compose(rev, mods, is_label, s);
    const size_t n = rows.size();
    bool same = x.label == r.label;
    for (size_t i = 0; i < n; ++i)
    {
      const SC::RowOut &a = r.rows[i], &b = x.rows[n - 1 - i];
      same = same && comp(r, i, mods) == comp(x, n - 1 - i, mods) && a.family == b.family &&
             a.isotope_spectra == b.isotope_spectra &&
             ((a.parent < 0 && b.parent < 0) || (a.parent >= 0 && b.parent == static_cast<int>(n - 1) - a.parent));
    }
    check(same, "compose() does not depend on the row order");
  }
  {
    // Variants' extension spectra do not count for the label either (kimi diff review #4).
    std::vector<SC::RowIn> rr = {row(500.0, 1000), row(mT, 15, false), row(mT + C13, 10)};
    rr[2].ext_trunc = 10;
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[2].parent == 1, "the 13C row is TMT's variant");
    check(x.label < 0, "15 eligible spectra (10 extension ones in the variant) do not make TMT6plex the label");
  }
  {
    // A row nearer 13C+1 than its best composition is an isotope pick, not Deamidated (19.5 mDa off).
    std::vector<SC::RowIn> rr = {row(1.0035, 30, false)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.rows[0].readings.empty(), "a +1.0035 row gets no Deamidated composition");
    std::vector<SC::RowIn> r2 = {row(0.9842, 30, false)};
    check(comp(SC::compose(r2, mods, is_label, s), 0, mods) == "Deamidated", "a +0.9842 row is Deamidated");
  }
  {
    // The run's chance control (prereg delta-shifts-2): a fake-step pair (200 / 200.95, 0.95 Da apart) as large
    // as a tenth of the 13C grouping moves the parent minimum up the ladder until it is gone.
    std::vector<SC::RowIn> rr = {row(100.0, 30), row(100.0 + C13, 10), row(200.0, 5), row(200.95, 3)};
    const SC::Result x = SC::compose(rr, mods, is_label, s);
    check(x.iso_parent_min == 10 && x.iso_chance == 0, "a 3-spectrum fake pair moves the parent minimum to 10");
    check(x.rows[1].parent == 0, "the 13C variant of the 30-spectrum parent is still grouped");
    check(x.rows[3].parent < 0, "the fake pair is never grouped");
    std::vector<SC::RowIn> r2 = {row(100.0, 4), row(100.0 + C13, 3), row(200.0, 25), row(200.95, 3)};
    const SC::Result y = SC::compose(r2, mods, is_label, s);
    check(y.iso_parent_min == 0, "no parent minimum passes the chance control: grouping off");
    check(y.rows[1].parent < 0 && y.rows[0].isotope_spectra == 0, "with grouping off no row is a variant");
    check(r.iso_parent_min == 3 && r.iso_chance == 0, "the C05-like rows: parent minimum 3, no fake pairing");
    // The control report: the ladder rungs tried (13C first, then the fake steps), and the proof's extra steps.
    check(x.control.size() == 3 * 5 && x.control[0].step == C13 && x.control[0].parent_min == 3 &&
              x.control[10].parent_min == 10 && x.control[10].spectra == 10,
          "the control report lists every grouping tried, the chosen rung's 13C grouping 10 spectra");
    SC::Settings s2 = s;
    s2.control_steps = {0.85, 1.15};
    const SC::Result z = SC::compose(rr, mods, is_label, s2);
    check(z.control.size() == 3 * 7 && z.iso_parent_min == x.iso_parent_min && z.rows[1].parent == x.rows[1].parent,
          "control steps are recorded and change nothing");
  }
  check(SC::modName(FD::GapMod{"TMTpro", "TMTpro (K)", 0.5, 304.207146}) == "TMTpro/iTRAQ8plex",
        "TMTpro is written with iTRAQ8plex (1.8 mDa apart)");

  // ------------------------------------------------------ shown sites, carries
  std::string err;
  const SC::SiteTable sites = SC::shownSites("CHEMISTRY/unimod.xml", &err);
  check(err.empty(), "unimod.xml read: " + err);
  auto has = [&](const std::string& name, char origin, char term) {
    const auto it = sites.find(name);
    if (it == sites.end()) return false;
    for (const SC::SiteSpec& sp : it->second)
      if (sp.origin == origin && sp.term == term) return true;
    return false;
  };
  check(has("Phospho", 'S', 'A') && has("Phospho", 'T', 'A') && has("Phospho", 'Y', 'A'), "Phospho shown on S, T, Y");
  check(!has("Phospho", 'H', 'A') && !has("Phospho", 'K', 'A'), "Phospho's hidden sites (H, K) are left out");
  check(has("TMT6plex", 'K', 'A') && has("TMT6plex", 'X', 'N'), "TMT6plex shown on K and the N-terminus");
  const std::vector<SC::SiteSpec>& ph = sites.at("Phospho");
  const std::vector<SC::SiteSpec>& tmt = sites.at("TMT6plex");
  SC::Region reg;
  reg.residues = "GPAS";
  reg.nterm = true;
  check(SC::carries(reg, {&ph, &tmt}), "GPAS at the N-terminus carries TMT (N-term) + Phospho (S)");
  check(!SC::carries(reg, {&ph, &ph, &tmt}), "GPAS cannot carry two Phospho");
  reg.residues = "GPA";
  check(!SC::carries(reg, {&ph, &tmt}), "GPA carries no Phospho");
  reg.residues = "SAK";
  reg.nterm = false;
  check(SC::carries(reg, {&ph, &tmt}), "SAK inside the peptide: Phospho on S, TMT on K");
  reg.residues = "SAM";
  check(!SC::carries(reg, {&ph, &tmt}), "SAM inside the peptide: no site for TMT");
  reg.residues = "S";
  reg.nterm = true;
  check(SC::carries(reg, {&ph, &tmt}), "an N-terminal S takes TMT on its amine and Phospho on its side chain");
  check(!SC::carries(reg, {nullptr}), "a member without shown sites is carried nowhere");
  // Entity-encoded titles (Gln-&gt;pyro-Glu) are read as the list names them.
  check(has("Gln->pyro-Glu", 'Q', 'N') && has("Glu->pyro-Glu", 'E', 'N'), "pyro-Glu titles decoded, on N-terminal Q / E");
  {
    // Fail first: a unit with no site in the region stops the search at once (not 100^4 placements).
    const std::vector<SC::SiteSpec> konly = {SC::SiteSpec{'K', 'A'}};
    SC::Region big;
    big.residues = std::string(100, 'K');
    check(!SC::carries(big, {&konly, &konly, &konly, &konly, &ph}), "100 K and a Phospho: not carried, at once");
    check(SC::carries(big, {&konly, &konly, &konly, &konly}), "100 K carry four K units");
    big.residues = "KKK";
    check(!SC::carries(big, {&konly, &konly, &konly, &konly}), "three K cannot carry four K units");
  }

  if (failures) std::cerr << failures << " failure(s)\n";
  else std::cout << "shift_compose_test: all checks passed\n";
  return failures ? 1 : 0;
}
