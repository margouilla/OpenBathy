// OpenBathy - essais de libs/sonar : mosaïque de sonar latéral au fil des pings (LiveSideScan, T19a)
// Copyright (C) 2026 Marcaurelio Franzetti
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// SPDX-License-Identifier: GPL-2.0-or-later

// Essais (journaux SIMULÉS : synthétiques écrits ici, et journal HydroSim du set aux cibles de T14d) :
//   - journal relu ping par ping (LivePingOf) et poussé dans LiveSideScan avec la navigation du journal ;
//   - fenêtre symétrique (150 pings passés, 150 suivants) : mosaïque identique bit pour bit à celle de
//     BuildSideScanMosaic avec la même navigation, le même repère et le même pas (une seule implémentation) ;
//   - égalisation causale (0 ping suivant) : écart chiffré à la mosaïque de post-traitement dans la zone commune
//     (niveaux 8 bits de l'étirement du post-traitement : moyenne, médiane, 95e centile, biais, corrélation,
//     couverture), pour plusieurs tailles de fenêtre passée ;
//   - blocs réglés (TakeSettled) : chaque bloc rendu garde ensuite son contenu, sauf s'il est rendu de nouveau ;
//     tous les blocs de la mosaïque finale sont rendus ;
//   - temps de calcul par ping (moyenne, 99e centile, maximum) et pings gardés en mémoire ;
//   - pings refusés, ping sans navigation, cap tiré de la route.
// Essais allégés (PD_TEST_LIGHT ou HB_TEST_LIGHT : émulation de la CI) : fenêtres de mesure supplémentaires sautées.
// Usage : test_sonar_live [--dir <dossier temporaire>] [--hydrosim <journal .sl2 du set T14d>]

#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "sonar_synth.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using namespace bathycore::sonar;

namespace {

// Navigation du journal présentée comme une navigation donnée : BuildSideScanMosaic appelle alors At pour chaque
// ping (chemin de la navigation de HydroBridge), comme LiveSideScan
class AsGiven final : public PingNavigation {
 public:
  explicit AsGiven(const PingNavigation& n) : n_(n) {}
  bool At(int64_t t, NavState& o) const override { return n_.At(t, o); }
  const char* Key() const override { return "given"; }

 private:
  const PingNavigation& n_;
};

// Mosaïques identiques bit pour bit ; là où le calcul en virgule flottante garde une précision étendue (x87, i686 :
// FLT_EVAL_METHOD != 0), écarts d'arrondi tolérés (valeur moyenne à 1e-3 près, poids à 1 près sur 16 bits)
bool SameBlocks(const SideScanMosaic& a, const SideScanMosaic& b) {
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
  const bool exact = false;
#else
  const bool exact = true;
#endif
  if (a.blocks.size() != b.blocks.size()) return false;
  double maxDv = 0;
  int maxDw = 0;
  for (const auto& kv : a.blocks) {
    auto it = b.blocks.find(kv.first);
    if (it == b.blocks.end()) return false;
    if (exact) {
      if (kv.second.w != it->second.w) return false;
      if (std::memcmp(kv.second.sum.data(), it->second.sum.data(), kv.second.sum.size() * sizeof(float)) != 0)
        return false;
      continue;
    }
    for (size_t k = 0; k < kv.second.w.size(); ++k) {
      const int wa = kv.second.w[k], wb = it->second.w[k];
      if ((wa == 0) != (wb == 0)) return false;
      maxDw = std::max(maxDw, std::abs(wa - wb));
      if (wa) maxDv = std::max(maxDv, (double)std::fabs(kv.second.sum[k] / wa - it->second.sum[k] / wb));
    }
  }
  if (!exact) std::printf("  (précision étendue : écart de valeur %.2g, de poids %d)\n", maxDv, maxDw);
  return exact || (maxDv < 1e-3 && maxDw <= 1);
}

struct LiveRun {
  long long pushes = 0;
  double meanUs = 0, p99Us = 0, maxUs = 0, finishUs = 0;
  long long maxKept = 0;
  long long settledEarly = 0, settledAgain = 0, settledLate = 0;
  bool settleOk = true;
};

// Journal relu ping par ping dans `live` ; blocs réglés relevés au fil de l'eau et comparés à la fin
bool Replay(const std::string& path, const PingNavigation& nav, LiveSideScan& live, LiveRun& r) {
  SonarLog log;
  std::string err;
  if (!log.Open(path, err)) return false;
  std::vector<double> us;
  std::map<int64_t, SideScanMosaic::Block> snap;
  std::map<int64_t, int> reports;
  auto take = [&](bool all) {
    for (int64_t k : live.TakeSettled(all)) {
      snap[k] = live.Mosaic().blocks.at(k);
      if (++reports[k] > 1) ++r.settledAgain;
      if (all) ++r.settledLate; else ++r.settledEarly;
    }
  };
  SonarFrame fr;
  while (log.Next(fr)) {
    if (fr.truncated) break;
    LivePing lp;
    if (!LivePingOf(log, fr, lp)) continue;
    lp.navOk = nav.At(lp.tUs, lp.nav);
    const auto t0 = std::chrono::steady_clock::now();
    live.Push(lp);
    const auto t1 = std::chrono::steady_clock::now();
    us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    r.maxKept = std::max(r.maxKept, live.Stats().kept);
    if (us.size() % 10 == 0) take(false);
  }
  const auto t0 = std::chrono::steady_clock::now();
  live.Finish();
  r.finishUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
  take(true);
  // chaque bloc de la mosaïque finale a été rendu, et son dernier relevé est son contenu final
  for (const auto& kv : live.Mosaic().blocks) {
    auto it = snap.find(kv.first);
    if (it == snap.end() || it->second.w != kv.second.w ||
        std::memcmp(it->second.sum.data(), kv.second.sum.data(), kv.second.sum.size() * sizeof(float)) != 0)
      r.settleOk = false;
  }
  r.pushes = (long long)us.size();
  if (!us.empty()) {
    double s = 0;
    for (double v : us) s += v;
    r.meanUs = s / us.size();
    std::sort(us.begin(), us.end());
    r.p99Us = us[std::min(us.size() - 1, (size_t)(0.99 * us.size()))];
    r.maxUs = us.back();
  }
  return true;
}

// Écart à la mosaïque de post-traitement dans la zone commune, en niveaux 8 bits de son étirement
struct Diff {
  long long post = 0, live = 0, common = 0;
  double meanAbs = 0, median = 0, p95 = 0, bias = 0, corr = 0;
};

Diff Compare(const SideScanMosaic& post, const SideScanInfo& info, const SideScanMosaic& live) {
  Diff d;
  const double lo = info.lo, span = info.hi > info.lo ? info.hi - info.lo : 1.0;
  auto level = [&](double v) { return std::min(255.0, std::max(1.0, std::round(1.0 + 254.0 * (v - lo) / span))); };
  std::vector<double> ad;
  double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, sd = 0;
  for (const auto& kv : live.blocks)
    for (uint16_t w : kv.second.w) d.live += w ? 1 : 0;
  for (const auto& kv : post.blocks) {
    auto it = live.blocks.find(kv.first);
    for (size_t k = 0; k < kv.second.w.size(); ++k) {
      if (!kv.second.w[k]) continue;
      ++d.post;
      if (it == live.blocks.end() || !it->second.w[k]) continue;
      const double a = kv.second.sum[k] / (float)kv.second.w[k], b = it->second.sum[k] / (float)it->second.w[k];
      const double la = level(a), lb = level(b);
      ad.push_back(std::fabs(lb - la));
      sd += lb - la;
      sa += a; sb += b; saa += a * a; sbb += b * b; sab += a * b;
      ++d.common;
    }
  }
  if (d.common > 1) {
    const double n = (double)d.common;
    double s = 0;
    for (double v : ad) s += v;
    d.meanAbs = s / n;
    d.bias = sd / n;
    std::sort(ad.begin(), ad.end());
    d.median = ad[ad.size() / 2];
    d.p95 = ad[std::min(ad.size() - 1, (size_t)(0.95 * ad.size()))];
    const double cov = sab / n - (sa / n) * (sb / n);
    const double va = saa / n - (sa / n) * (sa / n), vb = sbb / n - (sb / n) * (sb / n);
    d.corr = va > 0 && vb > 0 ? cov / std::sqrt(va * vb) : 0;
  }
  return d;
}

void PrintDiff(const char* what, const Diff& d) {
  std::printf("  %-34s couverture %5.1f %% (%lld / %lld px), écart |Δ| moyen %.2f, médian %.0f, 95 %% %.0f niveaux, "
              "biais %+.2f, corrélation %.4f\n",
              what, d.post ? 100.0 * d.common / d.post : 0.0, d.common, d.post, d.meanAbs, d.median, d.p95, d.bias,
              d.corr);
}

// Un journal : post-traitement (référence), fenêtre symétrique (identique), égalisation causale (écarts)
int TestLog(const std::string& path, const char* name, double pixel, const double lever[3], bool measure,
            Diff* causal, LiveRun* timing) {
  LogNavigation logNav;
  std::string err;
  CHECK(logNav.Build(path, true, err));
  const AsGiven nav(logNav);
  SideScanOptions po;
  po.nav = &nav;
  po.autoOffset = false;
  po.pixel = pixel;
  for (int k = 0; k < 3; ++k) po.lever[k] = lever[k];
  SideScanMosaic post;
  SideScanInfo info;
  CHECK(BuildSideScanMosaic(path, po, post, info, err));
  std::printf("%s : %lld pings du latéral, %lld placés, pas %.2f m, %lld pixels, étirement %.1f – %.1f\n", name,
              info.pings, info.used, info.pixel, info.pixels, info.lo, info.hi);

  auto options = [&](int past, int ahead) {
    LiveSideScanOptions lo;
    lo.pixel = pixel;
    lo.pastPings = past;
    lo.aheadPings = ahead;
    lo.hasOrigin = true;
    lo.lon0 = post.lon0;
    lo.lat0 = post.lat0;
    for (int k = 0; k < 3; ++k) lo.lever[k] = lever[k];
    return lo;
  };
  {  // fenêtre symétrique ± 150 : même calcul que le post-traitement
    LiveSideScan live(options(150, 150));
    LiveRun r;
    CHECK(Replay(path, nav, live, r));
    CHECK(live.Stats().placed == info.used && live.Stats().pings == info.pings);
    CHECK(SameBlocks(post, live.Mosaic()));
    SideScanInfo li;
    live.Stretch(li);
    CHECK(li.pixels == info.pixels && std::fabs(li.lo - info.lo) <= 0.125 && std::fabs(li.hi - info.hi) <= 0.125);
    CHECK(r.settleOk);
    std::printf("  fenêtre ± 150 pings (retard %d pings) : mosaïque identique bit pour bit au post-traitement, "
                "%lld blocs\n", live.Stats().delayPings, (long long)post.blocks.size());
  }
  // (pings passés, pings suivants) ; réglage par défaut : (150, 0)
  const std::vector<std::pair<int, int>> runs =
      measure ? std::vector<std::pair<int, int>>{{50, 0}, {150, 0}, {300, 0}, {600, 0}, {150, 10}, {150, 25}, {150, 50}}
              : std::vector<std::pair<int, int>>{{150, 0}};
  for (const auto& pa : runs) {
    const int past = pa.first, ahead = pa.second;
    LiveSideScan live(options(past, ahead));
    LiveRun r;
    CHECK(Replay(path, nav, live, r));
    CHECK(live.Stats().placed == info.used && r.settleOk);
    const Diff d = Compare(post, info, live.Mosaic());
    char what[80];
    std::snprintf(what, sizeof what, "%s, %d passés, %d suivants :", ahead ? "avance" : "causale", past, ahead);
    PrintDiff(what, d);
    if (past == 150 && ahead == 0) {
      if (causal) *causal = d;
      if (timing) *timing = r;
      std::printf("  par ping : %.0f µs en moyenne, %.0f µs au 99e centile, %.0f µs au plus ; fin %.0f µs ; "
                  "%lld pings gardés au plus (retard %d) ; blocs réglés en route %lld, repris %lld, à la fin %lld\n",
                  r.meanUs, r.p99Us, r.maxUs, r.finishUs, r.maxKept, live.Stats().delayPings, r.settledEarly,
                  r.settledAgain, r.settledLate);
      CHECK(r.maxKept <= 150 + 14 + 2000);
    }
  }
  return 0;
}

int Run(const fs::path& dir, const std::string& hydrosim) {
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  const double noLever[3] = {0, 0, 0}, lever[3] = {1.5, -0.4, 0.6};

  // ---- journaux synthétiques (SIMULÉS) : une ligne avec cible, allers-retours (blocs repris au passage suivant)
  const std::string track = (dir / "lateral_ligne.sl3").u8string(), lines = (dir / "lateral_lignes.sl3").u8string();
  CHECK(sonar_synth::WriteSideScanTrack(track));
  CHECK(sonar_synth::WriteSideScanLines(lines));
  Diff d;
  LiveRun r;
  if (TestLog(track, "Synthétique, une ligne", 0.2, noLever, false, &d, &r)) return 1;
  CHECK(d.corr > 0.9 && d.common > 0.95 * d.post);
  if (TestLog(lines, "Synthétique, allers-retours", 0.25, lever, false, &d, &r)) return 1;
  CHECK(d.corr > 0.9 && d.common > 0.95 * d.post && r.settledAgain > 0 && r.settledEarly > 0);

  {  // refus, ping sans navigation, cap tiré de la route
    LiveSideScan live;
    std::vector<uint8_t> data(400, 50);
    LivePing p;
    p.data = data.data();
    p.samples = 399;
    p.rangeM = 30;
    CHECK(!live.Push(p));
    p.samples = 400;
    p.rangeM = 0.2;
    CHECK(!live.Push(p));
    p.rangeM = 30;
    p.depthM = 5;
    CHECK(live.Push(p));  // sans navigation
    for (int k = 0; k < 40; ++k) {
      p.tUs = 100000LL * k;
      p.navOk = true;
      p.nav = NavState();
      p.nav.lat = 48.3 + k * 1e-5;  // vers le nord, 1,1 m par ping, cap inconnu
      p.nav.lon = -4.5;
      CHECK(live.Push(p));
    }
    live.Finish();
    const LiveSideScanStats& s = live.Stats();
    std::printf("  refus %lld, pings %lld, sans navigation %lld, cap de la route %lld, placés %lld\n", s.rejected,
                s.pings, s.navMissing, s.headingFromTrack, s.placed);
    CHECK(s.rejected == 2 && s.pings == 41 && s.navMissing == 1 && s.headingFromTrack >= 30);
    CHECK(s.placed >= 30 && s.placed <= 39 && s.delayPings == 13 && std::fabs(s.pixel - 0.1) < 1e-12);
    std::printf("Refus, ping sans navigation, cap tiré de la route : OK (%lld placés sur 41)\n", s.placed);
  }

  // ---- journal HydroSim (SIMULÉ) du set aux cibles de T14d, navigation du journal
  if (!hydrosim.empty()) {
    // essais allégés (émulation qemu de la CI) : identité et fenêtre par défaut seulement
    const bool light = std::getenv("PD_TEST_LIGHT") || std::getenv("HB_TEST_LIGHT");
    if (TestLog(hydrosim, "HydroSim (set T14d, simule_hds_t14d.sl2)", 0, noLever, !light, &d, &r)) return 1;
    CHECK(d.corr > 0.9 && d.common > 0.95 * d.post);
  } else {
    std::printf("Journal HydroSim non donné (--hydrosim) : essai sauté\n");
  }
  fs::remove_all(dir, ec);
  std::printf("libs/sonar : mosaïque au fil des pings, tous les essais réussis\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  fs::path dir = fs::temp_directory_path() / "openbathy_test_sonar_live";
  std::string hydrosim;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
      dir = fs::u8path(argv[++i]);
    } else if (std::strcmp(argv[i], "--hydrosim") == 0 && i + 1 < argc) {
      hydrosim = argv[++i];
    } else {
      std::printf("usage : test_sonar_live [--dir <dossier temporaire>] [--hydrosim <journal .sl2>]\n");
      return 2;
    }
  }
  return Run(dir, hydrosim);
}
