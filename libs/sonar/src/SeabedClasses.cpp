// OpenBathy - libs/sonar : classes de fond non supervisées d'après la force de l'écho, tâche T19i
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
//
#include "bathycore/sonar/SeabedClasses.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "SideScanCore.h"
#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;
using detail::kDegM;

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr size_t kMinGroupPings = 60;    // portée passagère du latéral : laissée
constexpr double kMinGround = 0.7;       // latéral : distance au sol minimale, en hauteurs (lobe vertical)
constexpr double kNoiseRatio = 1.5;      // latéral : niveau moyen minimal, en niveaux de colonne d'eau
constexpr double kStretchM = 10.0;        // latéral : tronçon de route au même niveau propre
constexpr int kAngles = 91;              // angles depuis la verticale (1°)
constexpr long long kMaxCells = 40000000;
// texture du latéral
constexpr double kTexStepM = 0.125;      // pas au sol
constexpr int kTexFine = 2, kTexMid = 4, kTexWide = 20;  // demi-fenêtres (pas) : 0,6 m, 1,1 m, 5,1 m
constexpr double kTexRouteM = 2.75;      // demi-fenêtre le long de la route
constexpr size_t kTexRoutePings = 5, kTexMaxPings = 40;  // pings par fenêtre : au moins, au plus de chaque côté
constexpr double kTexTurnRad = 0.175;    // virage : cap changé de plus de 10° dans la fenêtre
constexpr long long kNoiseLag = 3;      // mailles : au-delà du lissage de la texture
constexpr float kTexMinBins = 12;        // tranches de 1 m par maille

double Db(double a) { return 20.0 * std::log10(std::max(a, 0.05)); }

double MedianOf(const std::vector<double>& v, size_t a, size_t b, std::vector<double>& w) {
  w.clear();
  for (size_t i = a; i < b; ++i)
    if (std::isfinite(v[i])) w.push_back(v[i]);
  if (w.size() * 2 < b - a) return kNaN;
  std::nth_element(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(w.size() / 2), w.end());
  return w[w.size() / 2];
}

// Niveau changé d'un coup : colonne d'eau et fond montent (ou descendent) ensemble entre deux pings voisins ; une
// limite entre deux fonds ne change que le fond
void FindJumps(SeabedLevels& l, double jumpDb) {
  const size_t n = l.pings.size(), kW = 20, kN = 5;
  if (n < 2 * kW + 2) return;
  std::vector<double> water(n), level(n), w;
  for (size_t i = 0; i < n; ++i) {
    water[i] = Db(l.pings[i].water);
    level[i] = l.source == SeabedSource::kSideScan ? Db(l.pings[i].level) : l.pings[i].level;
  }
  // plus petit des deux sauts (dB signés), 0 si de sens contraires
  auto step = [&](size_t i, size_t k) {
    const double a = MedianOf(water, i + 1, i + 1 + k, w) - MedianOf(water, i - k, i, w);
    const double b = MedianOf(level, i + 1, i + 1 + k, w) - MedianOf(level, i - k, i, w);
    if (!std::isfinite(a) || !std::isfinite(b) || a * b <= 0) return 0.0;
    return std::min(std::fabs(a), std::fabs(b));
  };
  for (size_t i = kW; i + kW + 1 < n; ++i) {
    if (std::fabs(step(i, kN)) < jumpDb || step(i, kW) < jumpDb) continue;
    size_t best = i;
    double sb = 0;
    const size_t end = std::min(n - kW - 1, i + kW);
    for (size_t k = i; k < end; ++k) {
      const double s = step(k, kN);
      if (s > sb) { sb = s; best = k; }
    }
    l.jumpsUs.push_back(l.pings[best].logUs);
    i = end;
  }
}

// Moyenne glissante centrée, valeurs NaN ignorées
void Smooth(const std::vector<float>& v, int half, std::vector<float>& out) {
  const int n = static_cast<int>(v.size());
  out.assign(v.size(), std::numeric_limits<float>::quiet_NaN());
  double s = 0;
  int c = 0, a = 0, b = 0;  // fenêtre [a, b[
  for (int i = 0; i < n; ++i) {
    for (; b < std::min(n, i + half + 1); ++b)
      if (std::isfinite(v[static_cast<size_t>(b)])) { s += v[static_cast<size_t>(b)]; ++c; }
    for (; a < i - half; ++a)
      if (std::isfinite(v[static_cast<size_t>(a)])) { s -= v[static_cast<size_t>(a)]; --c; }
    if (c > 0) out[static_cast<size_t>(i)] = static_cast<float>(s / c);
  }
}

// Texture le long de la route : chaque ping comparé à la moyenne des pings à moins de kTexRouteM
class RouteTexture {
 public:
  struct Strip {
    double lat = 0, lon = 0, headingRad = 0;
    size_t first = 0;         // 1re tranche du ping dans `along`
    int count = 0;            // tranches par bord
    std::vector<float> side[2];  // amplitude moyenne sur 1,1 m, tous les kTexStepM
  };
  void add(Strip s, std::vector<uint16_t>& along) {
    strips_.push_back(std::move(s));
    while (at_ < strips_.size() && (Far(strips_[at_], strips_.back()) || strips_.size() - at_ > kTexMaxPings)) next(along);
  }
  void finish(std::vector<uint16_t>& along) {
    while (at_ < strips_.size()) next(along);
    strips_.clear();
    at_ = 0;
  }

 private:
  static bool Far(const Strip& a, const Strip& b) {
    return std::hypot((a.lat - b.lat) * kDegM, (a.lon - b.lon) * kDegM * std::cos(a.lat * M_PI / 180.0)) > kTexRouteM;
  }
  void next(std::vector<uint16_t>& along) {
    const Strip& c = strips_[at_];
    size_t a = at_, b = at_ + 1;
    while (a > 0 && at_ - a < kTexMaxPings && !Far(strips_[a - 1], c)) --a;
    while (b < strips_.size() && b - at_ <= kTexMaxPings && !Far(strips_[b], c)) ++b;
    bool turn = false;
    for (size_t i = a; i < b; ++i) turn = turn || std::cos(strips_[i].headingRad - c.headingRad) < std::cos(kTexTurnRad);
    if (!turn && b - a >= kTexRoutePings) {
      const int per = static_cast<int>(std::lround(1.0 / kTexStepM));
      for (int sd = 0; sd < 2; ++sd)
        for (int k = 0; k < c.count; ++k) {
          double s2 = 0;
          int n = 0;
          for (size_t x = static_cast<size_t>(k * per); x < std::min(c.side[sd].size(), static_cast<size_t>((k + 1) * per)); ++x) {
            if (!std::isfinite(c.side[sd][x])) continue;
            double s = 0;
            size_t m = 0;
            for (size_t i = a; i < b; ++i)
              if (x < strips_[i].side[sd].size() && std::isfinite(strips_[i].side[sd][x])) { s += strips_[i].side[sd][x]; ++m; }
            if (m < kTexRoutePings) continue;
            const double d = c.side[sd][x] - s / static_cast<double>(m);
            s2 += d * d;
            ++n;
          }
          if (n > 0) along[c.first + static_cast<size_t>(sd * c.count + k)] = Rms(s2 / n);
        }
    }
    ++at_;
    if (a > 256) {  // pings trop loin derrière : oubliés
      strips_.erase(strips_.begin(), strips_.begin() + static_cast<std::ptrdiff_t>(a));
      at_ -= a;
    }
  }

 public:
  static uint16_t Rms(double s2) { return static_cast<uint16_t>(std::min(65535.0, std::max(1.0, std::round(256.0 * std::sqrt(s2))))); }

 private:
  std::vector<Strip> strips_;
  size_t at_ = 0;  // prochain ping à mesurer
};

std::string DeviceOf(const SonarLog& log) {
  return log.Variant().empty() ? std::string(log.Kind()) : std::string(log.Kind()) + " " + log.Variant();
}

SeabedReadStatus ReadSide(const std::string& path, const SeabedReadOptions& o, std::vector<SeabedLevels>& out,
                          std::string& err, const std::function<void(float)>& progress,
                          const std::atomic<bool>* cancel) {
  SideScanOptions so = o.side;
  so.estimateOnly = true;
  so.keepTrack = true;
  SideScanMosaic m;
  SideScanInfo info;
  auto half = [&](float f, const std::string&) { if (progress) progress(0.5f * f); };
  if (!BuildSideScanMosaic(path, so, m, info, err, half, cancel)) return SeabedReadStatus::kError;
  SonarLog log;
  if (!log.Open(path, err)) return SeabedReadStatus::kError;
  SonarFrame fr;
  size_t k = 0;
  std::vector<SeabedLevels> groups;
  std::vector<double> bs, bn, cum;
  std::vector<RouteTexture> route;  // un par groupe
  std::vector<float> ground, fine, wide;
  while (log.Next(fr) && !fr.truncated) {
    detail::Ping p;
    double range = 0;
    if (!detail::SideScanPingOf(log, fr, p, range)) continue;
    if (k >= info.track.size()) break;
    const SideScanPingTrack& t = info.track[k++];
    if ((k & 1023) == 0) {
      if (progress) progress(0.5f + 0.5f * static_cast<float>(k) / static_cast<float>(info.track.size()));
      if (cancel && *cancel) { err = "Annulé"; return SeabedReadStatus::kError; }
    }
    if (!t.ok || !(t.altitudeM > 0) || t.altitudeM >= range) continue;
    const uint8_t* dd = log.Samples(fr);
    if (!dd) continue;
    SeabedLevels one;
    one.device = DeviceOf(log);
    one.fKHz = std::isfinite(fr.FreqKHz()) ? fr.FreqKHz() : 0.0;
    one.rangeM = range;
    auto g = std::find_if(groups.begin(), groups.end(), [&](const SeabedLevels& x) { return SameSeabedGroup(x, one); });
    if (g == groups.end()) {
      g = groups.insert(groups.end(), std::move(one));
      route.emplace_back();
    }
    const int n = p.samples / 2;
    const double dr = range / n, h = t.altitudeM;
    const int nb = static_cast<int>(std::sqrt(range * range - h * h)) + 1;
    bs.assign(2 * static_cast<size_t>(nb), 0.0);
    bn.assign(2 * static_cast<size_t>(nb), 0.0);
    double ws = 0, wn = 0, ls = 0, ln = 0;
    for (int side = 0; side < 2; ++side)
      for (int j = 0; j < n; ++j) {
        const double r = (j + 0.5) * dr, v = side == 0 ? dd[n - 1 - j] : dd[n + j];
        if (r > 0.3 * h && r < 0.8 * h) { ws += v; ++wn; }
        if (r <= h * 1.02) continue;
        const double x = std::sqrt(r * r - h * h);
        const size_t b = static_cast<size_t>(side * nb + std::min(nb - 1, static_cast<int>(x)));
        bs[b] += v;
        ++bn[b];
        if (x > kMinGround * h && x < 3 * h) { ls += v; ++ln; }
      }
    SeabedLevels::Ping q;
    q.logUs = t.logUs;
    q.lat = t.lat;
    q.lon = t.lon;
    q.headingRad = t.headingRad;
    q.altitudeM = static_cast<float>(h);
    q.water = wn > 0 ? static_cast<float>(ws / wn) : std::numeric_limits<float>::quiet_NaN();
    q.level = ln > 0 ? static_cast<float>(ls / ln) : std::numeric_limits<float>::quiet_NaN();
    q.first = static_cast<uint32_t>(g->bins.size());
    q.count = static_cast<uint16_t>(nb);
    for (size_t b = 0; b < bs.size(); ++b)
      g->bins.push_back(bn[b] > 0 ? static_cast<uint16_t>(std::max(1.0, std::round(256.0 * bs[b] / bn[b]))) : uint16_t{0});
    g->pings.push_back(q);
    // texture : amplitude ramenée au sol tous les kTexStepM, hors du lobe vertical
    g->across.resize(g->bins.size(), 0);
    g->along.resize(g->bins.size(), 0);
    RouteTexture::Strip st;
    st.lat = t.lat;
    st.lon = t.lon;
    st.headingRad = t.headingRad;
    st.first = q.first;
    st.count = nb;
    const int per = static_cast<int>(std::lround(1.0 / kTexStepM));
    for (int side = 0; side < 2; ++side) {
      cum.assign(static_cast<size_t>(n) + 1, 0.0);
      for (int j = 0; j < n; ++j) cum[static_cast<size_t>(j) + 1] = cum[static_cast<size_t>(j)] + (side == 0 ? dd[n - 1 - j] : dd[n + j]);
      ground.assign(static_cast<size_t>(nb * per), std::numeric_limits<float>::quiet_NaN());
      for (size_t i = 0; i < ground.size(); ++i) {
        const double x = (static_cast<double>(i) + 0.5) * kTexStepM;
        if (x <= kMinGround * h || std::hypot(x, h) >= range - 1.0) continue;
        const int j0 = std::min(n - 1, static_cast<int>(std::hypot(x - 0.5 * kTexStepM, h) / dr));
        const int j1 = std::min(n, std::max(j0 + 1, static_cast<int>(std::hypot(x + 0.5 * kTexStepM, h) / dr)));
        ground[i] = static_cast<float>((cum[static_cast<size_t>(j1)] - cum[static_cast<size_t>(j0)]) / (j1 - j0));
      }
      Smooth(ground, kTexFine, fine);
      Smooth(ground, kTexWide, wide);
      Smooth(ground, kTexMid, st.side[side]);
      for (int b = 0; b < nb; ++b) {
        double s2 = 0;
        int c = 0;
        for (size_t i = static_cast<size_t>(b * per); i < static_cast<size_t>((b + 1) * per); ++i) {
          if (!std::isfinite(ground[i])) {
            st.side[side][i] = std::numeric_limits<float>::quiet_NaN();
            continue;
          }
          const double d = fine[i] - wide[i];
          s2 += d * d;
          ++c;
        }
        if (c > 0) g->across[q.first + static_cast<size_t>(side * nb + b)] = RouteTexture::Rms(s2 / c);
      }
    }
    route[static_cast<size_t>(g - groups.begin())].add(std::move(st), g->along);
  }
  for (size_t i = 0; i < groups.size(); ++i) route[i].finish(groups[i].along);
  for (auto& g : groups) {
    if (g.pings.size() < kMinGroupPings) continue;
    FindJumps(g, o.jumpDb);
    out.push_back(std::move(g));
  }
  return out.empty() ? SeabedReadStatus::kNoData : SeabedReadStatus::kOk;
}

SeabedReadStatus ReadSounder(SonarLog& log, const SeabedReadOptions& o, std::vector<SeabedLevels>& out,
                             double& sampleM) {
  BottomOptions bo;
  bo.normalize = false;  // pente estimée journal par journal : les journaux ne seraient plus comparables
  BottomResult br;
  if (!ReadBottomAttributes(log, bo, br)) return SeabedReadStatus::kNoData;
  SeabedLevels l;
  l.source = SeabedSource::kSounder;
  l.device = DeviceOf(log);
  std::vector<double> steps;
  bool any = false;
  for (const BottomPing& p : br.pings) {
    if (p.chan != kChanPrimary) continue;
    const SonarFrame& fr = log.Frames()[p.frame];
    if (fr.samples > 0 && fr.LowerM() > fr.UpperM()) steps.push_back((fr.LowerM() - fr.UpperM()) / fr.samples);
    if (p.status != BottomStatus::kOk || !std::isfinite(p.biRaw) || !std::isfinite(p.e1Raw) || p.e1Raw <= 0) continue;
    any = true;
    SeabedLevels::Ping q;
    q.logUs = p.logUs;
    if (o.side.nav && !o.side.nav->IsLogNavigation()) {
      NavState s;
      if (!o.side.nav->At(p.logUs, s) || !std::isfinite(s.lat) || !std::isfinite(s.lon)) continue;
      double dn = 0, de = 0;
      if (std::isfinite(s.headingRad)) LeverArmNE(o.side.lever, s.headingRad, s.rollRad, s.pitchRad, dn, de);
      q.lat = s.lat + dn / kDegM;
      q.lon = s.lon + de / (kDegM * std::cos(s.lat * M_PI / 180.0));
    } else {
      if (!fr.HasPosition()) continue;
      q.lat = fr.Lat();
      q.lon = fr.Lon();
    }
    if (l.fKHz == 0 && std::isfinite(p.fKHz)) l.fKHz = p.fKHz;
    q.altitudeM = static_cast<float>(p.pickM);
    q.level = static_cast<float>(0.5 * (p.biRaw + 10.0 * std::log10(p.e1Raw)));
    q.water = std::numeric_limits<float>::quiet_NaN();
    if (const uint8_t* s = log.Samples(fr)) {
      double ws = 0, wn = 0;
      const double dr = (fr.LowerM() - fr.UpperM()) / fr.samples;
      for (int j = 0; j < fr.samples; ++j) {
        const double r = fr.UpperM() + (j + 0.5) * dr;
        if (r > 0.3 * p.pickM && r < 0.8 * p.pickM) { ws += s[j]; ++wn; }
      }
      if (wn > 0) q.water = static_cast<float>(ws / wn);
    }
    l.pings.push_back(q);
  }
  if (steps.empty()) return SeabedReadStatus::kNoData;
  std::nth_element(steps.begin(), steps.begin() + static_cast<std::ptrdiff_t>(steps.size() / 2), steps.end());
  sampleM = l.sampleM = steps[steps.size() / 2];
  if (sampleM > o.maxSampleM) return SeabedReadStatus::kCoarse;
  if (!any || l.pings.empty()) return SeabedReadStatus::kNoData;
  FindJumps(l, o.jumpDb);
  out.push_back(std::move(l));
  return SeabedReadStatus::kOk;
}

// Niveaux d'une maille à un angle et une distance oblique
struct Sample {
  uint64_t key;  // maille (32 bits hauts), angle (8), distance oblique (24)
  double sum;    // amplitudes (latéral) ou dB (sondeur)
  double n;
};
size_t AngleOf(const Sample& s) { return static_cast<size_t>(s.key >> 24 & 0xff); }
size_t SlantOf(const Sample& s) { return static_cast<size_t>(s.key & 0xffffff); }
void Merge(std::vector<Sample>& v) {
  std::sort(v.begin(), v.end(), [](const Sample& a, const Sample& b) { return a.key < b.key; });
  size_t o = 0;
  for (size_t i = 0; i < v.size(); ++i) {
    if (o && v[o - 1].key == v[i].key) {
      v[o - 1].sum += v[i].sum;
      v[o - 1].n += v[i].n;
    } else {
      v[o++] = v[i];
    }
  }
  v.resize(o);
}

// Texture d'une maille à une distance oblique : sommes sur les tranches de 1 m
struct TexSample {
  uint64_t key;  // maille (32 bits hauts), distance oblique
  float amp, across2, along2, n;
};
void Merge(std::vector<TexSample>& v) {
  std::sort(v.begin(), v.end(), [](const TexSample& a, const TexSample& b) { return a.key < b.key; });
  size_t o = 0;
  for (size_t i = 0; i < v.size(); ++i) {
    if (o && v[o - 1].key == v[i].key) {
      v[o - 1].amp += v[i].amp;
      v[o - 1].across2 += v[i].across2;
      v[o - 1].along2 += v[i].along2;
      v[o - 1].n += v[i].n;
    } else {
      v[o++] = v[i];
    }
  }
  v.resize(o);
}

using Point = std::array<double, 3>;  // niveau, texture en travers, texture le long de la route
double Dist2(const Point& a, const Point& b) {
  double s = 0;
  for (size_t i = 0; i < a.size(); ++i) s += (a[i] - b[i]) * (a[i] - b[i]);
  return s;
}
size_t Nearest(const Point& p, const std::vector<Point>& c) {
  size_t q = 0;
  for (size_t i = 1; i < c.size(); ++i)
    if (Dist2(p, c[i]) < Dist2(p, c[q])) q = i;
  return q;
}
// Affine les centres sur les points ; rend la somme des carrés
double Refine(const std::vector<Point>& v, std::vector<Point>& c, int rounds) {
  double cost = 0;
  for (int it = 0; it < rounds; ++it) {
    std::vector<Point> s(c.size(), Point{});
    std::vector<double> n(c.size(), 0);
    cost = 0;
    for (const Point& p : v) {
      const size_t q = Nearest(p, c);
      cost += Dist2(p, c[q]);
      for (size_t i = 0; i < p.size(); ++i) s[q][i] += p[i];
      ++n[q];
    }
    double move = 0;
    for (size_t q = 0; q < c.size(); ++q) {
      if (n[q] <= 0) continue;
      for (double& x : s[q]) x /= n[q];
      move = std::max(move, Dist2(s[q], c[q]));
      c[q] = s[q];
    }
    if (move < 1e-12) break;
  }
  return cost;
}
// k-moyennes à trois dimensions : départ des classes du niveau seul (`start`), puis 30 départs espacés (« k-means++ »)
// tirés d'une suite fixe ; essais sur 6 000 points au plus, meilleur résultat affiné sur tous
std::vector<Point> KMeans(const std::vector<Point>& v, std::vector<Point> start) {
  std::vector<Point> w;
  const size_t step = v.size() / 6000 + 1;
  for (size_t i = 0; i < v.size(); i += step) w.push_back(v[i]);
  uint64_t seed = 0x9e3779b97f4a7c15ull;
  auto draw = [&seed] {  // splitmix64 : même suite sur toutes les plateformes ; [0, 1[
    uint64_t z = (seed += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return static_cast<double>((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
  };
  std::vector<Point> best = start;
  double least = Refine(w, best, 80);
  for (int t = 0; t < 30; ++t) {
    std::vector<Point> c{w[static_cast<size_t>(draw() * static_cast<double>(w.size()))]};
    std::vector<double> d(w.size());
    while (c.size() < start.size()) {
      double sum = 0;
      for (size_t i = 0; i < w.size(); ++i) sum += d[i] = Dist2(w[i], c[Nearest(w[i], c)]);
      double at = draw() * sum;
      size_t i = 0;
      while (i + 1 < w.size() && (at -= d[i]) > 0) ++i;
      c.push_back(w[i]);
    }
    const double cost = Refine(w, c, 80);
    if (cost < least * (1 - 1e-9)) { least = cost; best = c; }
  }
  Refine(v, best, 80);
  return best;
}
}  // namespace

const char* SeabedSourceKey(SeabedSource s) { return s == SeabedSource::kSideScan ? "sidescan" : "sounder"; }

const char* SeabedTextureKey(double t) {
  constexpr double kMarked = 2.0;  // écarts-types du bruit : sans texture vraie, les classes restent presque toujours dedans
  return !std::isfinite(t) ? "" : t < -kMarked ? "smooth" : t > kMarked ? "strong" : "medium";
}

bool SameSeabedGroup(const SeabedLevels& a, const SeabedLevels& b) {
  return a.source == b.source && a.device == b.device && std::fabs(a.fKHz - b.fKHz) < 1.0 &&
         std::fabs(a.rangeM - b.rangeM) <= 0.05 * std::max(a.rangeM, b.rangeM);
}

SeabedReadStatus ReadSeabedLevels(const std::string& path, const SeabedReadOptions& o, std::vector<SeabedLevels>& out,
                                  double& sampleM, std::string& err, const std::function<void(float)>& progress,
                                  const std::atomic<bool>* cancel) {
  out.clear();
  sampleM = 0;
  SonarLog log;
  if (!log.Open(path, err) || !log.BuildIndex(err, nullptr, cancel)) return SeabedReadStatus::kError;
  if (!log.ChannelFrames(detail::kSideScanChannel).empty()) {
    log.Close();
    return ReadSide(path, o, out, err, progress, cancel);
  }
  return ReadSounder(log, o, out, sampleM);
}

std::vector<double> KMeans1D(const std::vector<double>& v, int k) {
  std::vector<double> s;
  for (double x : v)
    if (std::isfinite(x)) s.push_back(x);
  if (s.empty() || k < 1) return {};
  std::sort(s.begin(), s.end());
  // partition optimale des valeurs rangées dans un histogramme fin (programmation dynamique), puis affinée sur les
  // valeurs elles-mêmes ; extrêmes (0,2 %) ramenés aux bords : quelques mailles ne font pas une classe
  const size_t cut = s.size() / 500;
  const double lo = s[cut], hi = s[s.size() - 1 - cut];
  constexpr int kH = 400;
  std::vector<double> n(kH + 1, 0), m1(kH + 1, 0), m2(kH + 1, 0);
  for (double& x : s) {
    x = std::min(hi, std::max(lo, x));
    const size_t b = hi > lo ? static_cast<size_t>(std::min(kH - 1.0, (x - lo) / (hi - lo) * kH)) : 0;
    n[b + 1] += 1;
    m1[b + 1] += x;
    m2[b + 1] += x * x;
  }
  int distinct = 0;
  for (int b = 1; b <= kH; ++b) distinct += n[static_cast<size_t>(b)] > 0;
  k = std::min(k, distinct);
  for (size_t b = 1; b <= kH; ++b) { n[b] += n[b - 1]; m1[b] += m1[b - 1]; m2[b] += m2[b - 1]; }
  auto cost = [&](size_t a, size_t b) {  // tranches ]a, b]
    const double c = n[b] - n[a], q = m1[b] - m1[a];
    return c > 0 ? std::max(0.0, m2[b] - m2[a] - q * q / c) : 0.0;
  };
  const size_t K = static_cast<size_t>(k);
  std::vector<std::vector<double>> D(K + 1, std::vector<double>(kH + 1, 1e300));
  std::vector<std::vector<size_t>> B(K + 1, std::vector<size_t>(kH + 1, 0));
  D[0][0] = 0;
  for (size_t c = 1; c <= K; ++c)
    for (size_t b = 1; b <= kH; ++b)
      for (size_t a = 0; a < b; ++a) {
        if (D[c - 1][a] >= 1e300 || n[b] - n[a] <= 0) continue;
        const double d = D[c - 1][a] + cost(a, b);
        if (d < D[c][b]) { D[c][b] = d; B[c][b] = a; }
      }
  std::vector<double> centers(K);
  for (size_t c = K, b = kH; c >= 1; --c) {
    const size_t a = B[c][b];
    centers[c - 1] = (m1[b] - m1[a]) / std::max(1.0, n[b] - n[a]);
    b = a;
  }
  for (int it = 0; it < 50; ++it) {
    std::vector<double> sum(K, 0), cnt(K, 0);
    size_t c = 0;
    for (double x : s) {
      while (c + 1 < K && x > 0.5 * (centers[c] + centers[c + 1])) ++c;
      sum[c] += x;
      ++cnt[c];
    }
    double move = 0;
    for (c = 0; c < K; ++c) {
      if (cnt[c] <= 0) continue;
      move = std::max(move, std::fabs(sum[c] / cnt[c] - centers[c]));
      centers[c] = sum[c] / cnt[c];
    }
    if (move < 1e-6) break;
  }
  return centers;
}

bool ClassifySeabed(const std::vector<const SeabedLevels*>& logs, const SeabedMapOptions& o, SeabedMap& m,
                    std::string& err, const std::atomic<bool>* cancel) {
  m = SeabedMap();
  const int k = std::min(kSeabedMaxClasses, std::max(kSeabedMinClasses, o.classes));
  double la0 = 90, la1 = -90, lo0 = 180, lo1 = -180, reach = 0;
  for (const SeabedLevels* l : logs) {
    for (const auto& p : l->pings) {
      la0 = std::min(la0, p.lat); la1 = std::max(la1, p.lat);
      lo0 = std::min(lo0, p.lon); lo1 = std::max(lo1, p.lon);
    }
    reach = std::max(reach, l->rangeM);
  }
  const std::string few = Tr("trop peu de mesures pour classer le fond");
  if (la0 > la1) { err = few; return false; }
  const double kx = kDegM * std::cos(0.5 * (la0 + la1) * M_PI / 180.0);
  const double dLat = o.cellM / kDegM, dLon = o.cellM / kx;
  const double west = lo0 - (reach + o.cellM) / kx, north = la1 + (reach + o.cellM) / kDegM;
  const long long W = static_cast<long long>((lo1 - lo0) / dLon + 2 * reach / o.cellM) + 3;
  const long long H = static_cast<long long>((la1 - la0) / dLat + 2 * reach / o.cellM) + 3;
  if (W > kMaxCells || H > kMaxCells || W * H > kMaxCells) {
    err = Tr("journaux trop éloignés les uns des autres pour être classés ensemble");
    return false;
  }
  const bool side = !logs.empty() && logs[0]->source == SeabedSource::kSideScan;
  auto cellOf = [&](double lat, double lon) -> uint64_t {
    const long long i = static_cast<long long>((lon - west) / dLon), j = static_cast<long long>((north - lat) / dLat);
    return static_cast<uint64_t>(std::min(H - 1, std::max(0LL, j)) * W + std::min(W - 1, std::max(0LL, i)));
  };

  // 1) niveaux par maille, angle et distance oblique
  // … et, pour la loi du niveau, par tronçon de route de 10 m et par bord (`T`)
  std::vector<Sample> S, T;
  std::vector<TexSample> X;
  const bool textured = side && o.textureWeight > 0;
  uint64_t stretch = 0;
  size_t mergeAt = 4000000;
  const size_t slants = static_cast<size_t>(reach) + 3;
  std::vector<double> lev(slants, 0), levN(slants, 0), wat(slants, 0);
  for (const SeabedLevels* l : logs) {
    ++stretch;
    const SeabedLevels::Ping* from = nullptr;
    for (const auto& p : l->pings) {
      if (!from || std::hypot((p.lat - from->lat) * kDegM, (p.lon - from->lon) * kx) > kStretchM) {
        from = &p;
        ++stretch;
      }
      if (!side) {
        S.push_back({cellOf(p.lat, p.lon) << 32, p.level, 1.0});
        continue;
      }
      const double sn = std::sin(p.headingRad + M_PI / 2), cs = std::cos(p.headingRad + M_PI / 2);
      for (int sd = 0; sd < 2; ++sd)
        for (int b = 0; b < p.count; ++b) {
          const uint16_t v = l->bins[p.first + static_cast<size_t>(sd * p.count + b)];
          const double x = b + 0.5, h = p.altitudeM;
          if (!v || x < kMinGround * h) continue;
          const double r = std::hypot(x, h), g = sd == 0 ? -x : x;
          const size_t rb = std::min(slants - 1, static_cast<size_t>(r));
          const uint64_t ab = static_cast<uint64_t>(std::atan2(x, h) * 180.0 / M_PI);
          const double a = v / 256.0;
          S.push_back({cellOf(p.lat + g * cs / kDegM, p.lon + g * sn / kx) << 32 | ab << 24 | rb, a, 1.0});
          T.push_back({(2 * stretch + static_cast<uint64_t>(sd)) << 32 | ab << 24 | rb, a, 1.0});
          const size_t at = p.first + static_cast<size_t>(sd * p.count + b);
          if (textured && at < l->across.size() && at < l->along.size() && l->across[at] && l->along[at]) {
            const double c = l->across[at] / 256.0, d = l->along[at] / 256.0;
            X.push_back({S.back().key >> 32 << 32 | rb, static_cast<float>(a), static_cast<float>(c * c), static_cast<float>(d * d), 1.f});
          }
          if (std::isfinite(p.water)) { lev[rb] += a; wat[rb] += p.water; ++levN[rb]; }
        }
      if (S.size() > mergeAt) {
        Merge(S);
        Merge(T);
        Merge(X);
        mergeAt = std::max<size_t>(4000000, 2 * S.size());
        if (cancel && *cancel) { err = "Annulé"; return false; }
      }
    }
  }
  if (side) {  // au-delà de la première distance noyée dans le bruit (après le maximum) : rien
    size_t top = 0, end = slants;
    auto mean = [&](size_t r) { return levN[r] > 0 ? lev[r] / levN[r] : 0.0; };
    for (size_t r = 0; r < slants; ++r)
      if (mean(r) > mean(top)) top = r;
    for (size_t r = top; r < end; ++r)
      if (levN[r] > 0 && lev[r] < kNoiseRatio * wat[r]) end = r;
    for (std::vector<Sample>* v : {&S, &T})
      v->erase(std::remove_if(v->begin(), v->end(), [&](const Sample& s) { return (s.key & 0xffffff) >= end; }), v->end());
    X.erase(std::remove_if(X.begin(), X.end(), [&](const TexSample& s) { return (s.key & 0xffffff) >= end; }), X.end());
  }
  Merge(S);
  Merge(T);
  Merge(X);

  // 2) mailles assez vues
  struct Cell { uint32_t id; size_t a, b; double n; };
  std::vector<Cell> cells;
  for (size_t i = 0; i < S.size();) {
    Cell c{static_cast<uint32_t>(S[i].key >> 32), i, i, 0};
    while (c.b < S.size() && static_cast<uint32_t>(S[c.b].key >> 32) == c.id) c.n += S[c.b++].n;
    i = c.b;
    if (c.n >= (side ? o.minSamples : o.minPings)) cells.push_back(c);
  }
  if (cells.size() < static_cast<size_t>(10 * k)) { err = few; return false; }

  // 3) loi du niveau selon l'angle (A) et la distance oblique (R) : comparaison des distances **à l'intérieur d'un même
  //    tronçon et d'un même bord** (niveau propre à chaque tronçon retiré), pour que l'ordre des fonds le long de la
  //    route n'y entre pas ; C : contraste entre fonds, qui change avec la distance (8 dB à 10 m, 12 dB à 35 m sur
  //    HydroSim). Une dérive avec la profondeur seule reste dans les niveaux (mesurée entre tronçons voisins : pas
  //    fiable, docs/hydrobridge/taches/T19i-etude.md)
  std::vector<double> A(kAngles, 0), R(slants, 0), C(slants, 1);
  const auto val = [side](const Sample& s) { return side ? Db(s.sum / s.n) : s.sum / s.n; };
  std::vector<double> level(cells.size());
  if (side) {
    std::vector<double> y(T.size()), own(T.size(), 0);
    for (size_t i = 0; i < T.size(); ++i) y[i] = val(T[i]);
    for (int it = 0; it < 60; ++it) {
      if (cancel && *cancel) { err = "Annulé"; return false; }
      double move = 0;
      for (int which = 1; which >= 0; --which) {
        std::vector<double>& t = which ? R : A;
        std::vector<double> s(t.size(), 0), n(t.size(), 0);
        for (size_t i = 0; i < T.size(); ++i) {
          const size_t q = which ? SlantOf(T[i]) : AngleOf(T[i]);
          s[q] += T[i].n * (y[i] - C[SlantOf(T[i])] * own[i] - (which ? A[AngleOf(T[i])] : R[SlantOf(T[i])]));
          n[q] += T[i].n;
        }
        for (size_t q = 0; q < t.size(); ++q) {
          const double v = n[q] > 0 ? s[q] / n[q] : 0;
          move = std::max(move, std::fabs(v - t[q]));
          t[q] = v;
        }
      }
      for (size_t i = 0; i < T.size();) {
        size_t e = i;
        double s = 0, n = 0;
        for (; e < T.size() && T[e].key >> 32 == T[i].key >> 32; ++e) {
          const double c = C[SlantOf(T[e])];
          s += T[e].n * c * (y[e] - A[AngleOf(T[e])] - R[SlantOf(T[e])]);
          n += T[e].n * c * c;
        }
        for (; i < e; ++i) own[i] = s / n;
      }
      double ms = 0, mn = 0;
      for (size_t i = 0; i < T.size(); ++i) { ms += T[i].n * own[i]; mn += T[i].n; }
      for (double& x : own) x -= ms / mn;
      {
        std::vector<double> s(slants, 0), n(slants, 0);
        double cs = 0, cn = 0;
        for (size_t i = 0; i < T.size(); ++i) {
          const size_t q = SlantOf(T[i]);
          s[q] += T[i].n * (own[i] * (y[i] - A[AngleOf(T[i])] - R[q]) + 1.0);  // peu de contraste : facteur ramené à 1
          n[q] += T[i].n * (own[i] * own[i] + 1.0);
        }
        for (size_t q = 0; q < slants; ++q)
          if (n[q] > 0) { C[q] = std::min(3.0, std::max(0.33, s[q] / n[q])); cs += C[q] * n[q]; cn += n[q]; }
        for (double& x : C) x *= cn / cs;
      }
      if (move < 0.01) break;
    }
  }
  double mean = 0;
  for (size_t c = 0; c < cells.size(); ++c) {
    double s = 0, n = 0;
    for (size_t i = cells[c].a; i < cells[c].b; ++i) {
      const double q = C[SlantOf(S[i])];
      s += S[i].n * q * (val(S[i]) - A[AngleOf(S[i])] - R[SlantOf(S[i])]);
      n += S[i].n * q * q;
    }
    level[c] = s / n;
    mean += level[c] / static_cast<double>(cells.size());
  }
  for (double& x : level) x -= mean;
  const std::vector<double> alone = KMeans1D(level, k);
  if (alone.size() < static_cast<size_t>(k)) { err = few; return false; }

  // texture : logarithme (variations / amplitude moyenne) par maille, moyenne sur 3 x 3 mailles
  std::vector<std::array<double, 2>> own(cells.size(), {kNaN, kNaN}), tex = own;
  for (size_t i = 0, c = 0; i < X.size();) {
    const uint32_t id = static_cast<uint32_t>(X[i].key >> 32);
    double amp = 0, a2 = 0, r2 = 0, n = 0;
    for (; i < X.size() && static_cast<uint32_t>(X[i].key >> 32) == id; ++i) { amp += X[i].amp; a2 += X[i].across2; r2 += X[i].along2; n += X[i].n; }
    while (c < cells.size() && cells[c].id < id) ++c;
    if (c < cells.size() && cells[c].id == id && n >= kTexMinBins)
      own[c] = {std::log(std::sqrt(a2 / n) / (amp / n)), std::log(std::sqrt(r2 / n) / (amp / n))};
  }
  std::array<double, 2> tm{}, ts{};
  double tn = 0;
  if (!X.empty())
    for (size_t c = 0; c < cells.size(); ++c) {
      std::array<double, 2> s{};
      double n = 0;
      for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) {
          const long long i = cells[c].id % W + di, j = cells[c].id / W + dj;
          if (i < 0 || j < 0 || i >= W || j >= H) continue;
          const uint32_t id = static_cast<uint32_t>(j * W + i);
          const auto it = std::lower_bound(cells.begin(), cells.end(), id, [](const Cell& x, uint32_t v) { return x.id < v; });
          if (it == cells.end() || it->id != id) continue;
          const auto& q = own[static_cast<size_t>(it - cells.begin())];
          if (!std::isfinite(q[0]) || !std::isfinite(q[1])) continue;
          s[0] += q[0]; s[1] += q[1]; ++n;
        }
      if (n <= 0) continue;
      tex[c] = {s[0] / n, s[1] / n};
      for (size_t q = 0; q < 2; ++q) tm[q] += tex[c][q];
      ++tn;
    }
  // chaque mesure est rapportée à son **bruit** : écart médian entre mailles à kNoiseLag l'une de l'autre, presque toujours
  // sur le même fond. Rapportée à sa dispersion totale, une texture sans contraste ne serait que du bruit agrandi
  const auto noise = [&](auto value) {
    std::vector<double> d;
    for (size_t c = 0; c < cells.size(); ++c)
      for (const long long to : {static_cast<long long>(kNoiseLag), static_cast<long long>(kNoiseLag) * W}) {
        if (to < W && cells[c].id % W + to >= W) continue;
        const long long id = cells[c].id + to;
        const auto it = std::lower_bound(cells.begin() + static_cast<std::ptrdiff_t>(c), cells.end(), id,
                                         [](const Cell& x, long long v) { return x.id < v; });
        if (it == cells.end() || it->id != id) continue;
        const double x = value(c) - value(static_cast<size_t>(it - cells.begin()));
        if (std::isfinite(x)) d.push_back(std::fabs(x));
      }
    if (d.size() < 20) return 0.0;
    std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
    return d[d.size() / 2] / (0.6745 * std::sqrt(2.0));
  };
  const double ls = X.empty() ? 0.0 : noise([&](size_t c) { return level[c]; });
  for (size_t q = 0; q < 2 && tn > 0; ++q) { tm[q] /= tn; ts[q] = noise([&](size_t c) { return tex[c][q]; }); }
  // assez de mailles à texture mesurée : trois dimensions ; sinon le niveau seul
  const bool use = tn >= 0.5 * static_cast<double>(cells.size()) && ls > 1e-6 && ts[0] > 1e-6 && ts[1] > 1e-6;
  std::vector<Point> points(cells.size(), Point{});
  for (size_t c = 0; c < cells.size(); ++c) {
    points[c][0] = use ? level[c] / ls : level[c];
    for (size_t q = 0; use && q < 2; ++q)  // texture inconnue : moyenne du journal
      if (std::isfinite(tex[c][q])) points[c][q + 1] = o.textureWeight / std::sqrt(2.0) * (tex[c][q] - tm[q]) / ts[q];
  }
  std::vector<Point> centers(alone.size(), Point{});
  for (size_t q = 0; q < alone.size(); ++q) centers[q][0] = use ? alone[q] / ls : alone[q];
  if (use) {
    centers = KMeans(points, centers);
    std::sort(centers.begin(), centers.end());  // écho le plus faible d'abord
  }

  const std::vector<double> two = k == 2 ? alone : KMeans1D(level, 2);
  m.twoClassDb = two.size() == 2 ? two[1] - two[0] : 0.0;
  if (use) {
    std::vector<double> t;
    for (const auto& x : tex)
      if (std::isfinite(x[0]) && std::isfinite(x[1])) t.push_back(0.5 * ((x[0] - tm[0]) / ts[0] + (x[1] - tm[1]) / ts[1]));
    const std::vector<double> g = KMeans1D(t, 2);
    if (g.size() == 2) m.textureGap = g[1] - g[0];
  }
  std::vector<double> heights;
  for (const SeabedLevels* l : logs)
    for (const auto& p : l->pings)
      if (p.altitudeM > 0) heights.push_back(p.altitudeM);
  if (!heights.empty()) {
    std::sort(heights.begin(), heights.end());
    const auto at = [&](double q) { return heights[static_cast<size_t>(q * static_cast<double>(heights.size() - 1))]; };
    m.depthRatio = at(0.95) / at(0.05);
  }

  // 4) image : une valeur par maille
  long long i0 = W, i1 = -1, j0 = H, j1 = -1;
  for (const Cell& c : cells) {
    i0 = std::min<long long>(i0, c.id % W); i1 = std::max<long long>(i1, c.id % W);
    j0 = std::min<long long>(j0, c.id / W); j1 = std::max<long long>(j1, c.id / W);
  }
  geo::GeoRaster8& g = m.raster;
  g.width = static_cast<int>(i1 - i0 + 1);
  g.height = static_cast<int>(j1 - j0 + 1);
  g.lonWest = west + static_cast<double>(i0) * dLon;
  g.latNorth = north - static_cast<double>(j0) * dLat;
  g.dLon = dLon;
  g.dLat = dLat;
  g.data.assign(static_cast<size_t>(g.width) * static_cast<size_t>(g.height), 0);
  m.levelDb.assign(g.data.size(), std::numeric_limits<float>::quiet_NaN());
  m.classes.assign(centers.size(), SeabedClass());
  m.cellM = o.cellM;
  for (size_t q = 0; q < centers.size(); ++q) m.classes[q].levelDb = use ? centers[q][0] * ls : centers[q][0];
  std::vector<double> classTex(centers.size(), 0), classN(centers.size(), 0);
  for (size_t c = 0; c < cells.size(); ++c) {
    const size_t q = Nearest(points[c], centers);
    bool sure = true;  // distance à la limite avec chaque autre classe, en part de l'écart entre leurs centres
    for (size_t b = 0; b < centers.size(); ++b)
      if (b != q && Dist2(points[c], centers[b]) - Dist2(points[c], centers[q]) < 2 * o.margin * Dist2(centers[b], centers[q])) sure = false;
    const size_t at = static_cast<size_t>((cells[c].id / W - j0) * g.width + (cells[c].id % W - i0));
    g.data[at] = sure ? static_cast<uint8_t>(q + 1) : kSeabedUnknown;
    m.levelDb[at] = static_cast<float>(level[c]);
    ++m.cells;
    if (!sure) { ++m.unknown; continue; }
    ++m.classes[q].cells;
    m.classes[q].areaM2 += o.cellM * o.cellM;
    if (use && std::isfinite(tex[c][0]) && std::isfinite(tex[c][1])) {
      for (size_t t = 0; t < 2; ++t) classTex[q] += 0.5 * (tex[c][t] - tm[t]) / ts[t];
      ++classN[q];
    }
  }
  for (size_t q = 0; q < centers.size(); ++q)
    if (classN[q] > 0) m.classes[q].texture = classTex[q] / classN[q];
  return true;
}

geo::GeoRaster8 EnlargeSeabedRaster(const geo::GeoRaster8& r, int k) {
  geo::GeoRaster8 g = r;
  if (k <= 1) return g;
  g.width = r.width * k;
  g.height = r.height * k;
  g.dLon = r.dLon / k;
  g.dLat = r.dLat / k;
  g.data.resize(static_cast<size_t>(g.width) * static_cast<size_t>(g.height));
  for (int j = 0; j < g.height; ++j)
    for (int i = 0; i < g.width; ++i) g.at(i, j) = r.at(i / k, j / k);
  return g;
}

}  // namespace bathycore::sonar
