// OpenBathy - essais de libs/sonar : recherche d'objets sur un sonar latéral (T19k)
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

// 1. pings fabriqués ici : fond bruité, objet avec ombre retrouvé à sa place (deux bords ; voies 3, 4 et 5), écho sans
//    ombre, ombre sans écho, objet d'un seul ping et objet dans la colonne d'eau refusés ; changement de portée ;
//    recherche par tronçons = recherche d'un trait ;
// 2. journaux SIMULÉS de T14d et T19e (HydroSim) contre leur vérité : passages vus et fausses propositions des deux
//    réglages, début et fin de l'ombre proposée comparés à la vérité du même ping ; durée.

#include "bathycore/sonar/Echogram.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/sonar/TargetDetect.h"
#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace bathycore;
using sonar::FindTargets;
using sonar::Target;
using sonar::TargetOptions;
using sonar::TargetPing;

namespace {

struct Swath {  // pings fabriqués : 40 m de chaque bord, 1 000 échantillons par bord, sonar à 10 m du fond
  int chan = 5, n = 2000;
  double range = 40;
  std::vector<std::vector<uint8_t>> px;
  void fill(size_t pings, unsigned seed) {
    std::mt19937 g(seed);
    std::normal_distribution<double> d(90, 12);
    for (size_t i = 0; i < pings; ++i) {
      std::vector<uint8_t> s(static_cast<size_t>(n));
      for (int j = 0; j < n; ++j)
        s[static_cast<size_t>(j)] = static_cast<uint8_t>(std::max(5.0, std::min(250.0, std::fabs(dist(j)) < 10 ? 8.0 + 0.1 * d(g) : d(g))));
      px.push_back(s);
    }
  }
  double dist(int j) const {  // distance oblique signée de l'échantillon
    if (chan == 5) return (j + 0.5 - n / 2) * 2 * range / n;
    return (chan == 3 ? -1 : 1) * (j + 0.5) * range / n;
  }
  void put(size_t p0, size_t p1, double a, double b, int level) {
    for (size_t i = p0; i < p1; ++i)
      for (int j = 0; j < n; ++j)
        if (dist(j) >= std::min(a, b) && dist(j) < std::max(a, b)) px[i][static_cast<size_t>(j)] = static_cast<uint8_t>(level);
  }
  std::vector<TargetPing> pings() const {
    std::vector<TargetPing> v;
    for (const auto& s : px) {
      TargetPing p;
      p.image.chan = static_cast<uint8_t>(chan);
      p.image.samples = s.data();
      p.image.n = n;
      p.image.upperM = chan == 5 ? -range : 0;
      p.image.lowerM = range;
      p.altitudeM = 10;
      v.push_back(p);
    }
    return v;
  }
};

bool Same(const Target& a, const Target& b, size_t shift) {
  return a.first == b.first + shift && a.last == b.last + shift && a.ping == b.ping + shift && a.count == b.count &&
         a.slantM == b.slantM && a.shadowStartM == b.shadowStartM && a.shadowEndM == b.shadowEndM;
}

// Tronçons de `step` pings (comme la recherche demandée par la page)
std::vector<Target> ByParts(const std::vector<TargetPing>& all, const TargetOptions& o, size_t step) {
  std::vector<Target> out;
  for (size_t a = 0; a < all.size(); a += step) {
    const size_t c0 = a > sonar::kTargetContext ? a - sonar::kTargetContext : 0;
    const size_t c1 = std::min(all.size(), a + step + sonar::kTargetContext);
    const std::vector<TargetPing> part(all.begin() + static_cast<std::ptrdiff_t>(c0), all.begin() + static_cast<std::ptrdiff_t>(c1));
    for (Target t : FindTargets(part, o)) {
      t.first += c0, t.last += c0, t.ping += c0;
      if (t.first >= a && t.first < a + step) out.push_back(t);
    }
  }
  return out;
}

int Synthetic() {
  for (const int chan : {5, 3, 4}) {
    Swath s;
    s.chan = chan;
    if (chan != 5) s.n = 1000;
    s.fill(200, 7);
    for (const double side : {-1.0, 1.0}) {
      if ((chan == 3 && side > 0) || (chan == 4 && side < 0)) continue;
      const size_t at = side < 0 ? 60 : 130;
      s.put(at, at + 6, side * 20, side * 21, 230);        // objet et son ombre
      s.put(at, at + 6, side * 21, side * 23.5, 10);
      s.put(at + 20, at + 26, side * 25, side * 26, 230);  // écho sans ombre
      s.put(at + 30, at + 36, side * 25, side * 28, 10);   // ombre sans écho
      s.put(at + 40, at + 41, side * 30, side * 31, 230);  // objet d'un seul ping
      s.put(at + 40, at + 41, side * 31, side * 33, 10);
      s.put(at + 45, at + 50, side * 6, side * 7, 230);    // colonne d'eau
      s.put(at + 45, at + 50, side * 7, side * 9, 1);
    }
    const auto v = s.pings();
    const auto t = FindTargets(v, TargetOptions());
    std::printf("Pings fabriqués, voie %d : %zu objets\n", chan, t.size());
    for (const auto& x : t)
      std::printf("  pings %zu à %zu (%d), %.2f m, ombre %.2f à %.2f m\n", x.first, x.last, x.count, x.slantM, x.shadowStartM, x.shadowEndM);
    CHECK(t.size() == (chan == 5 ? 2u : 1u));
    for (const auto& x : t) {
      const double g = x.slantM < 0 ? -1 : 1;
      CHECK(x.first == (g < 0 ? 60u : 130u) && x.count == 6 && x.last == x.first + 5 && x.ping >= x.first && x.ping <= x.last);
      CHECK(chan == 5 || (chan == 3) == (g < 0));
      CHECK(std::fabs(g * x.slantM - 20.5) < 0.2 && std::fabs(g * x.shadowStartM - 21) < 0.2 && std::fabs(g * x.shadowEndM - 23.5) < 0.2);
    }
    for (const size_t step : {50u, 70u, 100u}) {
      const auto p = ByParts(v, TargetOptions(), step);
      CHECK(p.size() == t.size());
      for (size_t k = 0; k < p.size(); ++k) CHECK(Same(p[k], t[k], 0));
    }
    auto noAlt = v;
    for (auto& p : noAlt) p.altitudeM = std::numeric_limits<double>::quiet_NaN();
    CHECK(FindTargets(noAlt, TargetOptions()).empty());
    auto lost = v;  // échantillons illisibles
    for (auto& p : lost) p.image.samples = nullptr;
    CHECK(FindTargets(lost, TargetOptions()).empty());
  }
  // portée changée au milieu : chaque moitié a son fond
  Swath a, b;
  a.fill(100, 3);
  b.range = 80;
  b.fill(100, 4);
  b.put(50, 56, 40, 42, 230);
  b.put(50, 56, 42, 46, 10);
  auto v = a.pings();
  for (const auto& p : b.pings()) v.push_back(p);
  const auto t = FindTargets(v, TargetOptions());
  CHECK(t.size() == 1 && t[0].first == 150 && std::fabs(t[0].slantM - 41) < 0.3);
  CHECK(FindTargets({}, TargetOptions()).empty());
  return 0;
}

struct Truth {
  double t = 0, slant0 = 0, slant1 = 0, shadowEnd = 0;
  bool port = false;
  std::string target;
};

int Journal(const char* name, const std::string& log, const std::string& truthPath, double t0, int passesWant,
            int carefulMin, int sensitiveMin, int sensitiveFalseMax) {
  std::string text, err;
  CHECK(util::ReadWholeFile(truthPath, text));
  std::istringstream in(text);
  std::map<std::string, size_t> col;
  std::map<std::string, std::vector<Truth>> by;
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const char sep = line.find('\t') != std::string::npos ? '\t' : ',';
    std::vector<std::string> f;
    std::istringstream ls(line);
    for (std::string x; std::getline(ls, x, sep);) f.push_back(x);
    if (col.empty()) {
      if (line.find("slant_min_m") == std::string::npos) continue;
      for (size_t k = 0; k < f.size(); ++k) col[f[k].rfind("# ", 0) == 0 ? f[k].substr(2) : f[k]] = k;
      continue;
    }
    const auto num = [&](const char* n) {  // vide (ombre hors de portée) : NaN
      const std::string& x = f[col[n]];
      return x.empty() ? std::numeric_limits<double>::quiet_NaN() : std::strtod(x.c_str(), nullptr);
    };
    Truth t;
    t.t = num("t_sim") - t0;
    t.slant0 = num("slant_min_m");
    t.slant1 = num("slant_max_m");
    t.shadowEnd = num("shadow_end_m");
    t.port = f[col["side"]] == "port";
    t.target = f[col["target"]];
    by[t.target].push_back(t);
  }
  std::vector<std::vector<Truth>> passes;  // même objet, moins de 2 s entre deux échos
  for (auto& kv : by) {
    std::sort(kv.second.begin(), kv.second.end(), [](const Truth& a, const Truth& b) { return a.t < b.t; });
    for (size_t k = 0; k < kv.second.size(); ++k) {
      if (k == 0 || kv.second[k].t - kv.second[k - 1].t > 2.0) passes.emplace_back();
      passes.back().push_back(kv.second[k]);
    }
  }
  CHECK(static_cast<int>(passes.size()) == passesWant);

  sonar::SonarLog sl;
  CHECK(sl.Open(log, err) && sl.BuildIndex(err));
  std::vector<uint32_t> idx;  // voie latérale réunie
  for (uint32_t k = 0; k < sl.Frames().size(); ++k)
    if (sl.Frames()[k].chan == sonar::kChanSideComposite) idx.push_back(k);
  CHECK(!idx.empty());
  std::vector<std::vector<uint8_t>> px;
  std::vector<TargetPing> pings;
  std::vector<double> tm;
  for (uint32_t k : idx) {
    const auto& f = sl.Frames()[k];
    const uint8_t* s = sl.Samples(f);
    CHECK(s != nullptr);
    px.emplace_back(s, s + f.samples);
    TargetPing p;
    p.image.chan = 5;
    p.image.n = static_cast<int>(f.samples);
    p.image.upperM = f.UpperM();
    p.image.lowerM = f.LowerM();
    p.altitudeM = f.DepthM();
    pings.push_back(p);
    tm.push_back(double(sonar::EchoTimeUs(sl, f)) / 1e6);
  }
  for (size_t k = 0; k < px.size(); ++k) pings[k].image.samples = px[k].data();
  for (const bool sensitive : {false, true}) {
    const TargetOptions o = sensitive ? sonar::SensitiveTargets() : TargetOptions();
    const auto c0 = std::chrono::steady_clock::now();
    const auto t = FindTargets(pings, o);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c0).count();
    std::set<size_t> seen;
    int wrong = 0;
    double worstStart = 0, worstEnd = 0;
    std::string names;
    for (const auto& x : t) {
      bool hit = false;
      for (size_t p = 0; p < passes.size(); ++p)
        for (const Truth& y : passes[p]) {
          if ((x.slantM < 0) != y.port || y.t < tm[x.first] - tm[0] - 0.3 || y.t > tm[x.last] - tm[0] + 0.3 ||
              std::fabs(x.slantM) < y.slant0 - 3 || std::fabs(x.slantM) > y.slant1 + 3)
            continue;
          hit = true;
          if (seen.insert(p).second) names += " " + y.target;
          if (std::isfinite(y.shadowEnd) && std::fabs(y.t - (tm[x.ping] - tm[0])) < 0.05) {
            std::printf("  %s à %.1f s : ombre jusqu'à %.1f m (vraie : %.1f m)\n", y.target.c_str(), y.t, std::fabs(x.shadowEndM), y.shadowEnd);
            worstEnd = std::max(worstEnd, std::fabs(std::fabs(x.shadowEndM) - y.shadowEnd));
            worstStart = std::max(worstStart, y.slant0 - std::fabs(x.shadowStartM));
          }
        }
      if (!hit) {
        ++wrong;
        std::printf("  fausse : %.1f s, %.1f m, %d pings\n", tm[x.ping] - tm[0], x.slantM, x.count);
      }
    }
    std::printf("%s (%zu pings SIMULÉS), réglage %s : %zu passages vus sur %zu (%s ), %d fausse(s), fin de l'ombre à "
                "%.2f m au plus de la vérité, %.0f ms\n", name, pings.size(), sensitive ? "sensible" : "prudent",
                seen.size(), passes.size(), names.c_str(), wrong, worstEnd, ms);
    CHECK(static_cast<int>(seen.size()) >= (sensitive ? sensitiveMin : carefulMin));
    CHECK(wrong <= (sensitive ? sensitiveFalseMax : 0));
    CHECK(worstEnd < 0.6 && worstStart < 0.5);
    const auto p = ByParts(pings, o, 1000);
    CHECK(p.size() == t.size());
    for (size_t k = 0; k < p.size(); ++k) CHECK(Same(p[k], t[k], 0));
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::string t19e, t14d;
  for (int k = 1; k + 1 < argc; k += 2) {
    const std::string a = argv[k];
    if (a == "--t19e") t19e = argv[k + 1];
    if (a == "--t14d") t14d = argv[k + 1];
  }
  if (int r = Synthetic()) return r;
  // passages vus : 5 et 6 sur 10, 0 et 2 fausses au plus (A-VALIDER Q72)
  if (int r = Journal("T19e", t19e + "/simule_hds_t19e.sl2", t19e + "/truth_sidescan_t19e.csv", 160.054468, 3, 2, 2, 1)) return r;
  if (int r = Journal("T14d", t14d + "/simule_hds_t14d.sl2", t14d + "/hydrosim_lateral_t14d.tsv", 85.194573, 7, 3, 4, 1)) return r;
  std::printf("Tous les essais de la recherche d'objets réussis\n");
  return 0;
}
