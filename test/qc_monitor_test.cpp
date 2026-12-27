// SPDX-License-Identifier: BSD-3-Clause
#include "QCMonitor.h"
#include "TicDips.h"
#include <sstream>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>

using namespace FASTag::RunQC;
int main()
{
  // Exactly one three-second dropout, an acquisition gap and a censored dip.
  Monitor m(80, 500., 150.);
  std::vector<ScanFacts> facts(80);
  std::vector<Collector::PeakStats> peaks(80);
  for (size_t i = 0; i < 80; ++i)
  {
    auto& f = facts[i];
    f.valid = true;
    f.analyzer = Analyzer::FTMS;
    f.ms_level = 1 + i%2;
    const auto t = i/2;
    f.rt = t + (t >= 20 ? 50 : 0) + (t >= 30 ? 3 : 0);
    peaks[i].read = true;
    peaks[i].tic = i%2 ? 200 : ((t>=10 && t<13) || t==39 ? 0 : 100);
    OpenMS::MSSpectrum s;
    s.setMSLevel(f.ms_level);
    OpenMS::Peak1D p;
    const double ref = i%2 ? 150. : 500.;
    p.setMZ(ref * (1 + (i%2 ? -7 : 5)*1e-6));
    p.setIntensity(50);
    s.push_back(p);
    p.setMZ(ref);
    p.setIntensity(1);
    s.push_back(p);
    p.setMZ(ref*1.0001);
    p.setIntensity(200);
    s.push_back(p);
    m.observe(i,s,t%2==0);
  }
  std::vector<FASTag::Digest::Row> rows;
  auto check = [&](const std::string& key, const std::string& expected) {
    for (const auto& r : rows)
      if (r.key == key)
      {
        if (r.value == expected || (expected != "n/a" && r.value != "n/a" &&
            std::abs(std::stod(r.value)-std::stod(expected)) < 1e-6)) return;
        throw std::runtime_error(key+" got "+r.value);
      }
    throw std::runtime_error("Missing "+key);
  };
  m.append(facts,peaks,rows);
  check("ms1_ref_ppm","5");
  check("ms2_ref_ppm","-7");
  check("ms1_ref_mad_ppm","0");
  check("ms1_long_cycle_count","2");
  check("ms1_gap_count","1");
  check("ms1_gap_max_s","51");
  check("tic_dips_80","2");
  check("tic_dips_80_censored","1");
  check("tic_dips_80_total_s","3");
  check("tic_loss_rt_s","10");
  check("ms2_tic_median","200");
  check("rt_0s_tagged","10");
  check("rt_60s_yield","0.5");
  rows.clear();
  for (auto& f : facts) f.analyzer = Analyzer::ITMS;
  m.append(facts,peaks,rows);
  check("ms2_ref_ppm","n/a");
  check("ms2_ref_hits","0");
  check("rt_0s_ms2_ppm","n/a");
  rows.clear();
  facts.resize(6);
  m.append(facts,peaks,rows);
  check("tic_dips_80","n/a");
  check("ms1_gap_count","n/a");
  check("ms2_ref_ppm","n/a");
  check("rt_0s_ms1_ppm","n/a");
  rows.clear();
  m.append({}, {}, rows);
  check("ms2_tic_median","n/a");
  check("tic_loss_max","n/a");
  check("tic_drop_alert","n/a");
  // Short transient, single-scan rebound, sustained recovery, boundary artifact.
  std::vector<std::pair<double,double>> signal;
  for (int i=0; i<=100; ++i) signal.emplace_back(i,100.);
  for (int t : {15, 30, 31, 33, 34, 96, 97, 98}) signal[t].second = 10;
  signal[35].second = 40;
  auto filtered = detectDips(signal,5,2,5);
  if (filtered.rejected != 1 || filtered.events.size()!=1 ||
      filtered.events[0].start!=30 || filtered.events[0].end!=36 ||
      filtered.events[0].low_scans!=4 || filtered.events[0].censored)
    throw std::runtime_error("duration, hysteresis or gradient boundary");
  if (detectDips(signal,5,2,0).events.size()!=2 || !detectDips(signal,5,7,5).events.empty())
    throw std::runtime_error("configurable duration and trim");
  for (auto& [rt,tic] : signal)
  {
    tic = 100*std::exp(-rt/30.);
    if (rt>=75 && rt<=78) tic *= 0.1;
  }
  filtered = detectDips(signal,5,2,5);
  if (filtered.events.size()!=1 || filtered.events[0].start!=75 ||
      filtered.events[0].baseline >= 20 || filtered.events[0].end!=79)
    throw std::runtime_error("adaptive reference");
  for (size_t i=79; i<signal.size(); ++i) signal[i].first += 20;
  filtered = detectDips(signal,5,2,5);
  if (filtered.events.size()!=1 || !filtered.events[0].censored || filtered.events[0].end!=78)
    throw std::runtime_error("duration crossed acquisition gap");

  // A 12 s dip with known loss of tagged spectra and a sparse comparison.
  Monitor loss(100,0,0);
  facts.assign(100,ScanFacts{});
  peaks.resize(100);
  for (int i=0; i<100; ++i)
  {
    auto& f = facts[i];
    f.valid = true;
    f.ms_level = 1+i%2;
    f.rt = i/2;
    peaks[i].read = true;
    peaks[i].tic = f.rt>=20 && f.rt<32 ? 10 : 100;
    OpenMS::MSSpectrum s;
    s.setMSLevel(f.ms_level);
    loss.observe(i,s,f.rt<20);
  }
  rows.clear();
  std::ostringstream events;
  loss.append(facts,peaks,rows,&events);
  check("dip_events","1");
  check("dip_tag_loss","1");
  check("tic_drop_alert","0");
  check("dip_observed_s","12");
  if (events.str().find("\n20\t32\t12\trecovered\t")==std::string::npos)
    throw std::runtime_error("event output");
  rows.clear();
  for (int i=41; i<53; i+=2) facts[i].valid = false;
  loss.append(facts,peaks,rows);
  check("dip_tag_loss","n/a");
  // Reference runs with zero events count toward the denominator. A repeated path
  // cannot manufacture a majority. A single short dip is always retained.
  Monitor study(400,0,0);
  facts.assign(400, ScanFacts{});
  peaks.resize(400);
  for (int i=0; i<400; ++i)
  {
    facts[i].rt = i;
    facts[i].valid = true;
    facts[i].ms_level = 1;
    peaks[i].read = true;
    peaks[i].tic = (i>=40 && i<50) || (i>=180 && i<330) ? 10 : 100;
  }
  rows.clear();
  std::ostringstream ref;
  study.append(facts,peaks,rows,&ref);
  check("dip_isolated_score_s","9");
  check("dip_sustained_score_s","150");
  check("dip_alerts","2");
  const auto dir = std::filesystem::temp_directory_path() /
    ("fastag-dip-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  if (!std::filesystem::create_directory(dir)) throw std::runtime_error("scratch");
  for (int i=0; i<4; ++i)
  {
    const auto path = dir / (std::to_string(i)+".tsv");
    std::ofstream(path) << (i<2 ? ref.str() : ref.str().substr(0,ref.str().find('\n')+1));
    if (!study.addReference(path.string()) || study.addReference(path.string()))
      throw std::runtime_error("reference files");
    rows.clear();
    study.append(facts,peaks,rows);
    check("tic_drop_alert",i==1 || i==2 ? "0" : "1");
    check("dip_suppressed",i==1 || i==2 ? "1" : "0");
    check("dip_sustained_score_s",i==1 || i==2 ? "0" : "150");
    check("dip_isolated_score_s","9");
  }
  std::filesystem::remove_all(dir);
  // Two short, irregular drops, a single long drop, and the duration boundary.
  for (int length : {0, 119, 120})
  {
    Monitor mixed(400,0,0);
    for (int i=0; i<400; ++i)
    {
      const bool low = length ? i>=40 && i<40+length : (i>=40 && i<44) || (i>=171 && i<180);
      OpenMS::MSSpectrum s;
      s.setMSLevel(1);
      peaks[i].tic = 100;
      if (i%2)
      {
        s.setMetaValue("total ion current", low ? 0. : 100.);
        mixed.observe(i,s);
      }
      else
      {
        if (i%4) s.setMetaValue("total ion current", "12invalid");
        OpenMS::Peak1D peak;
        peak.setIntensity(low ? 1 : 100);
        if (!low || i%4) s.push_back(peak);  // an empty scan counts as TIC 0, not as missing
        mixed.observeMzPeakMs1(i,s);
      }
    }
    rows.clear();
    mixed.append(facts,peaks,rows);
    check("ms1_tic_embedded","200");
    check("ms1_tic_recomputed","200");
    check("dip_alerts",length ? "1" : "2");
    check("tic_drop_alert",length==119 ? "0" : "1");
  }
  std::cout << "qc_monitor_test passed\n";
}
