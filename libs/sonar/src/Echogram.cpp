// OpenBathy - libs/sonar : échogramme d'un journal d'écran en relecture (tâche T14g)
// Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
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

#include "bathycore/sonar/Echogram.h"

#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace bathycore::sonar {

using util::Tr;

namespace {

uint8_t Clamp8(double v) {
  return static_cast<uint8_t>(std::lround(std::min(255.0, std::max(0.0, v))));
}

// Heures (µs) des trames d'une voie, dans l'ordre du fichier
std::vector<int64_t> ChannelTimes(const SonarLog& log, const std::vector<uint32_t>& idx) {
  std::vector<int64_t> t(idx.size());
  for (size_t k = 0; k < idx.size(); ++k) t[k] = EchoTimeUs(log, log.Frames()[idx[k]]);
  return t;
}

// Intervalle médian entre pings (µs) ; 0 si moins de deux pings
int64_t MedianStep(const std::vector<int64_t>& t) {
  if (t.size() < 2) return 0;
  std::vector<int64_t> d;
  d.reserve(t.size() - 1);
  for (size_t k = 1; k < t.size(); ++k)
    if (t[k] > t[k - 1]) d.push_back(t[k] - t[k - 1]);
  if (d.empty()) return 0;
  std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
  return d[d.size() / 2];
}

// Position (k dans la voie) du ping le plus proche de t ; -1 si vide. Heures supposées croissantes.
long long NearestIn(const std::vector<int64_t>& t, int64_t at) {
  if (t.empty()) return -1;
  const auto it = std::lower_bound(t.begin(), t.end(), at);
  if (it == t.begin()) return 0;
  if (it == t.end()) return static_cast<long long>(t.size()) - 1;
  const long long k = it - t.begin();
  return (at - t[static_cast<size_t>(k - 1)] <= *it - at) ? k - 1 : k;
}

bool HasBottom(uint8_t chan) { return chan == kChanPrimary || chan == kChanSecondary || chan == kChanDownScan; }

// Ordonnées d'un ping ajoutées à [top, bottom] (seule règle : résumé des voies et échelle de la vue) ; voie 3 (bâbord
// séparé) : distance comptée vers le haut (négative). Ping d'échelle invalide ignoré.
void ExtendRange(uint8_t chan, double up, double lo, bool& first, double& top, double& bottom) {
  if (!std::isfinite(up) || !std::isfinite(lo) || !(lo > up)) return;
  const double a = chan == kChanSideLeft ? -lo : up, b = chan == kChanSideLeft ? -up : lo;
  top = first ? a : std::min(top, a);
  bottom = first ? b : std::max(bottom, b);
  first = false;
}

}  // namespace

const char* EchoPaletteKey(EchoPalette p) {
  switch (p) {
    case EchoPalette::kAmber: return "amber";
    case EchoPalette::kNight: return "night";
    case EchoPalette::kGray: break;
  }
  return "gray";
}

bool ParseEchoPalette(const std::string& key, EchoPalette& p) {
  for (EchoPalette v : {EchoPalette::kGray, EchoPalette::kAmber, EchoPalette::kNight})
    if (key == EchoPaletteKey(v)) {
      p = v;
      return true;
    }
  return false;
}

void EchoPaletteRgb(EchoPalette p, uint8_t rgb[kEchoColors * 3]) {
  for (int i = 0; i < kEchoLevels; ++i) {
    const double t = double(i) / (kEchoLevels - 1);
    double r = 0, g = 0, b = 0;
    switch (p) {
      case EchoPalette::kGray: r = g = b = 255.0 * t; break;
      case EchoPalette::kAmber:  // noir → brun → ambre → jaune pâle (proche des écrans de pêche)
        if (t < 0.5) {
          r = 400.0 * t;
          g = 150.0 * t;
          b = 0;
        } else {
          r = 200.0 + 110.0 * (t - 0.5);
          g = 75.0 + 310.0 * (t - 0.5);
          b = 180.0 * (t - 0.5);
        }
        break;
      case EchoPalette::kNight:  // rouge seul, du rouge très sombre au rouge (vision de nuit)
        r = 40.0 + 180.0 * t;
        break;
    }
    rgb[3 * i] = Clamp8(r);
    rgb[3 * i + 1] = Clamp8(g);
    rgb[3 * i + 2] = Clamp8(b);
  }
  // sans donnée, fond de l'écran, fond lu sur l'image
  static const uint8_t kGray[9] = {40, 48, 64, 0, 200, 255, 255, 64, 255};
  static const uint8_t kAmber[9] = {32, 40, 56, 0, 200, 255, 120, 255, 120};
  static const uint8_t kNight[9] = {0, 0, 0, 255, 40, 40, 255, 0, 0};
  const uint8_t* x = p == EchoPalette::kNight ? kNight : p == EchoPalette::kAmber ? kAmber : kGray;
  for (int k = 0; k < 9; ++k) rgb[3 * kEchoNoData + k] = x[k];
}

int64_t EchoTimeUs(const SonarLog& log, const SonarFrame& fr) {
  return log.StartDate() != 0 ? static_cast<int64_t>(log.UtcUs(fr)) : static_cast<int64_t>(fr.timeMs) * 1000;
}

std::vector<EchoChannelInfo> EchogramChannels(const SonarLog& log) {
  std::vector<EchoChannelInfo> out;
  for (uint16_t ch : log.Channels()) {
    const std::vector<uint32_t>& idx = log.ChannelFrames(ch);
    if (idx.empty()) continue;
    EchoChannelInfo c;
    c.channel = ch;
    const std::vector<SonarFrame>& fr = log.Frames();
    c.chan = fr[idx.front()].chan;
    c.pings = idx.size();
    const std::vector<int64_t> t = ChannelTimes(log, idx);
    c.t0Us = t.front();
    c.t1Us = t.back();
    c.pingS = double(MedianStep(t)) * 1e-6;
    std::map<uint64_t, uint64_t> freq;  // code Lowrance (< 256) ou fréquence en Hz × 256 (autres journaux, T19f)
    bool first = true;
    for (uint32_t i : idx) {
      const SonarFrame& f = fr[i];
      ExtendRange(c.chan, f.UpperM(), f.LowerM(), first, c.topM, c.bottomM);
      c.samples = std::max(c.samples, f.samples);
      ++freq[f.freqHz ? static_cast<uint64_t>(f.freqHz) << 8 : f.freqCode];
    }
    uint64_t best = 0;
    for (const auto& kv : freq)
      if (kv.second > best) {
        best = kv.second;
        c.fKHz = kv.first < 256 ? FreqKHzOfCode(static_cast<uint8_t>(kv.first)) : static_cast<double>(kv.first >> 8) / 1000.0;
      }
    out.push_back(c);
  }
  return out;
}

bool EchoRange(const SonarLog& log, uint16_t channel, int64_t t0Us, int64_t t1Us, double& topM, double& bottomM) {
  const std::vector<uint32_t>& idx = log.ChannelFrames(channel);
  if (idx.empty() || t1Us < t0Us) return false;
  const std::vector<SonarFrame>& fr = log.Frames();
  const std::vector<int64_t> t = ChannelTimes(log, idx);
  bool first = true;
  for (auto k = static_cast<size_t>(std::lower_bound(t.begin(), t.end(), t0Us) - t.begin()); k < t.size() && t[k] <= t1Us;
       ++k) {
    const SonarFrame& f = fr[idx[k]];
    ExtendRange(f.chan, f.UpperM(), f.LowerM(), first, topM, bottomM);
  }
  return !first;
}

long long EchoNearestFrame(const SonarLog& log, uint16_t channel, int64_t tUs) {
  const std::vector<uint32_t>& idx = log.ChannelFrames(channel);
  const long long k = NearestIn(ChannelTimes(log, idx), tUs);
  return k < 0 ? -1 : static_cast<long long>(idx[static_cast<size_t>(k)]);
}

long long EchoNearestPosition(const std::vector<EchoRoutePoint>& route, double lat, double lon, double maxM,
                              double& distM) {
  constexpr double kDegM = 111194.92664;  // mètres par degré (comme SideScan)
  distM = std::numeric_limits<double>::quiet_NaN();
  if (!std::isfinite(lat) || !std::isfinite(lon) || !(maxM >= 0)) return -1;
  const double kx = kDegM * std::cos(lat * M_PI / 180.0);
  long long best = -1;
  double bestD2 = maxM * maxM;
  for (size_t k = 0; k < route.size(); ++k) {
    const EchoRoutePoint& p = route[k];
    if (!std::isfinite(p.lat) || !std::isfinite(p.lon)) continue;
    double dl = p.lon - lon;
    if (dl > 180) dl -= 360;  // antiméridien
    if (dl < -180) dl += 360;
    const double dx = dl * kx, dy = (p.lat - lat) * kDegM;
    const double d2 = dx * dx + dy * dy;
    if (d2 <= bestD2 && (best < 0 || d2 < bestD2)) {
      best = static_cast<long long>(k);
      bestD2 = d2;
    }
  }
  if (best >= 0) distM = std::sqrt(bestD2);
  return best;
}

bool EchoSwathOf(uint8_t chan, double upperM, double lowerM, double& portM, double& starboardM) {
  portM = starboardM = 0;
  if (!std::isfinite(upperM) || !std::isfinite(lowerM)) return false;
  double r = 0;
  if (chan == kChanSideComposite)
    r = 0.5 * (lowerM - upperM);
  else if (chan == kChanSideLeft || chan == kChanSideRight)
    r = std::max(std::fabs(upperM), std::fabs(lowerM));
  else
    return false;
  if (!(r >= 0.5 && r <= 2000)) return false;
  if (chan != kChanSideRight) portM = r;
  if (chan != kChanSideLeft) starboardM = r;
  return true;
}

bool EchoRouteHeading(const std::vector<EchoRoutePoint>& route, size_t k, double& headingRad) {
  constexpr double kDegM = 111194.92664;  // mètres par degré (comme SideScan)
  constexpr double kHeadWinM = 5.0, kHeadMinM = 2.0;
  constexpr size_t kHeadMaxPts = 4000;    // pings parcourus de chaque côté (arrêt)
  if (k >= route.size()) return false;
  const EchoRoutePoint& p = route[k];
  if (std::isfinite(p.headingRad)) {
    headingRad = p.headingRad;
    return true;
  }
  if (!std::isfinite(p.lat) || !std::isfinite(p.lon)) return false;
  const double kx = kDegM * std::cos(p.lat * M_PI / 180.0);
  auto xy = [&](size_t j, double& x, double& y) {  // m (est, nord) par rapport au ping k
    if (!std::isfinite(route[j].lat) || !std::isfinite(route[j].lon)) return false;
    double dl = route[j].lon - p.lon;
    if (dl > 180) dl -= 360;  // antiméridien
    if (dl < -180) dl += 360;
    x = dl * kx;
    y = (route[j].lat - p.lat) * kDegM;
    return true;
  };
  double ax = 0, ay = 0, bx = 0, by = 0, x = 0, y = 0;
  for (size_t j = k, n = 0; j-- > 0 && ++n <= kHeadMaxPts;) {
    if (!xy(j, x, y)) continue;
    if (std::hypot(x, y) > kHeadWinM) break;
    ax = x;
    ay = y;
  }
  for (size_t j = k + 1, n = 0; j < route.size() && ++n <= kHeadMaxPts; ++j) {
    if (!xy(j, x, y)) continue;
    if (std::hypot(x, y) > kHeadWinM) break;
    bx = x;
    by = y;
  }
  if (std::hypot(bx - ax, by - ay) < kHeadMinM) return false;
  headingRad = std::atan2(bx - ax, by - ay);
  return true;
}

std::vector<EchoSwathPass> EchoSwathPasses(const std::vector<EchoRoutePoint>& route, double lat, double lon) {
  constexpr double kDegM = 111194.92664;  // mètres par degré (comme SideScan)
  constexpr double kGapM = 5.0;           // voisin plus loin : trou de la route, pas de bande jusqu'à lui
  constexpr double kMinHalfM = 0.25;      // demi-largeur minimale de la bande d'un ping
  constexpr size_t kPassGap = 20;         // pings sans couvrir le point : autre passage
  std::vector<EchoSwathPass> out;
  if (!std::isfinite(lat) || !std::isfinite(lon)) return out;
  const double kx = kDegM * std::cos(lat * M_PI / 180.0);
  // position (m, est et nord) du ping k par rapport au point demandé
  auto xy = [&](size_t k, double& x, double& y) {
    const EchoRoutePoint& p = route[k];
    if (!std::isfinite(p.lat) || !std::isfinite(p.lon)) return false;
    double dl = p.lon - lon;
    if (dl > 180) dl -= 360;  // antiméridien
    if (dl < -180) dl += 360;
    x = dl * kx;
    y = (p.lat - lat) * kDegM;
    return true;
  };
  size_t last = 0;  // dernier ping couvrant
  for (size_t k = 0; k < route.size(); ++k) {
    const EchoRoutePoint& p = route[k];
    if (!(p.portM > 0) && !(p.starboardM > 0)) continue;
    double x = 0, y = 0, h = 0;
    if (!xy(k, x, y)) continue;
    const double d = std::hypot(x, y);
    if (!(d <= std::max(p.portM, p.starboardM) + kGapM) || !EchoRouteHeading(route, k, h)) continue;
    const double s = std::sin(h), c = std::cos(h);
    const double along = -x * s - y * c, across = -x * c + y * s;  // point demandé dans le repère du ping (tribord > 0)
    if (across < -p.portM || across > p.starboardM) continue;
    double half = kMinHalfM;
    for (size_t j : {k - 1, k + 1}) {  // k − 1 = SIZE_MAX pour k = 0 : écarté
      double xj = 0, yj = 0, hj = 0;
      if (j >= route.size() || !xy(j, xj, yj)) continue;
      const double gap = std::hypot(xj - x, yj - y);
      if (gap > kGapM) continue;
      const double turn = EchoRouteHeading(route, j, hj) ? std::fabs(std::remainder(hj - h, 2 * M_PI)) : 0.0;
      half = std::max(half, 0.5 * (gap + std::fabs(across) * turn));
    }
    if (std::fabs(along) > half) continue;
    if (out.empty() || k - last > kPassGap)
      out.push_back({k, d, across});
    else if (d < out.back().distM)
      out.back() = {k, d, across};
    last = k;
  }
  return out;
}

long long EchoSwathPosition(const std::vector<EchoRoutePoint>& route, double lat, double lon, double& distM) {
  distM = std::numeric_limits<double>::quiet_NaN();
  long long best = -1;
  for (const EchoSwathPass& p : EchoSwathPasses(route, lat, lon))
    if (best < 0 || p.distM < distM) {
      best = static_cast<long long>(p.index);
      distM = p.distM;
    }
  return best;
}

bool RenderEchogramPings(const std::vector<int64_t>& times, uint8_t chan, const EchoPingFn& pingAt,
                         const EchogramRequest& rq, EchogramImage& out, std::string& err) {
  out = EchogramImage();
  if (rq.width < 1 || rq.width > 4096 || rq.height < 1 || rq.height > 4096 || !(rq.t1Us > rq.t0Us) ||
      !(rq.bottomM > rq.topM) || !std::isfinite(rq.topM) || !std::isfinite(rq.bottomM) || rq.maxPingsPerColumn < 1) {
    err = Tr("demande d'échogramme invalide");
    return false;
  }
  if (times.empty()) {
    err = Tr("voie absente du journal");
    return false;
  }
  const int64_t step = MedianStep(times);
  const int64_t tol = step > 0 ? step + step / 2 : 0;  // ping étiré jusqu'à 1,5 intervalle médian
  const int W = rq.width, H = rq.height;
  out.width = W;
  out.height = H;
  out.px.assign(static_cast<size_t>(W) * static_cast<size_t>(H), kEchoNoData);
  const bool bottom = rq.lines && HasBottom(chan);
  const double sign = chan == kChanSideLeft ? -1.0 : 1.0;  // voie 3 : distance négative (bâbord, vers le haut)
  const double span = rq.bottomM - rq.topM;
  const int64_t dt = rq.t1Us - rq.t0Us;
  std::vector<uint8_t> col(static_cast<size_t>(H));
  std::vector<int> devRow(static_cast<size_t>(W), -1), pickRow(static_cast<size_t>(W), -1);
  // vue rapprochée : plusieurs colonnes de suite sur le même ping, lu une seule fois (colonne précédente recopiée)
  long long prevSingle = -1;
  for (int c = 0; c < W; ++c) {
    const int64_t ca = rq.t0Us + dt * c / W, cb = rq.t0Us + dt * (c + 1) / W;
    const int64_t mid = ca + (cb - ca) / 2;
    const size_t lo = static_cast<size_t>(std::lower_bound(times.begin(), times.end(), ca) - times.begin());
    const size_t hi = static_cast<size_t>(std::lower_bound(times.begin(), times.end(), cb) - times.begin());
    std::vector<size_t> pick;  // positions dans la voie
    if (hi > lo) {
      const size_t n = hi - lo, m = std::min(n, static_cast<size_t>(rq.maxPingsPerColumn));
      for (size_t k = 0; k < m; ++k) pick.push_back(lo + (k * n + n / 2) / m);
    } else {
      const long long k = NearestIn(times, mid);
      if (k >= 0 && std::llabs(times[static_cast<size_t>(k)] - mid) <= tol) pick.push_back(static_cast<size_t>(k));
    }
    if (pick.empty()) {
      prevSingle = -1;
      continue;
    }
    if (pick.size() == 1 && static_cast<long long>(pick.front()) == prevSingle) {
      ++out.columns;
      devRow[static_cast<size_t>(c)] = devRow[static_cast<size_t>(c) - 1];
      pickRow[static_cast<size_t>(c)] = pickRow[static_cast<size_t>(c) - 1];
      for (int r = 0; r < H; ++r)
        out.px[static_cast<size_t>(r) * W + c] = out.px[static_cast<size_t>(r) * W + c - 1];
      continue;
    }
    prevSingle = -1;
    // ping qui porte les traits : le plus proche du milieu de la colonne
    size_t ref = pick.front();
    for (size_t k : pick)
      if (std::llabs(times[k] - mid) < std::llabs(times[ref] - mid)) ref = k;
    std::fill(col.begin(), col.end(), kEchoNoData);
    bool any = false;
    for (size_t k : pick) {
      EchoPing f;
      if (!pingAt(k, f)) continue;
      const double up = f.upperM, dr = (f.lowerM - up) / std::max<int>(1, f.n);
      if (f.n < 1 || !(dr > 0) || !std::isfinite(up) || !f.samples) continue;
      const uint8_t* s = f.samples;
      ++out.pingsRead;
      const int n = f.n;
      for (int r = 0; r < H; ++r) {
        // tranche d'ordonnée de la ligne → échantillons (voie 3 : distance comptée vers le haut)
        double o0 = rq.topM + span * r / H, o1 = rq.topM + span * (r + 1) / H;
        if (sign < 0) {
          const double a = -o1, b = -o0;
          o0 = a;
          o1 = b;
        }
        int j0 = static_cast<int>(std::floor((o0 - up) / dr));
        int j1 = static_cast<int>(std::ceil((o1 - up) / dr));
        if (j1 <= j0) j1 = j0 + 1;
        if (j1 <= 0 || j0 >= n) continue;
        j0 = std::max(j0, 0);
        j1 = std::min(j1, n);
        int v = 0;
        for (int j = j0; j < j1; ++j) v = std::max<int>(v, s[j]);
        const uint8_t lv = static_cast<uint8_t>((v * (kEchoLevels - 1) + 127) / 255);
        uint8_t& d = col[static_cast<size_t>(r)];
        if (d == kEchoNoData || lv > d) d = lv;
        any = true;
      }
      if (bottom && k == ref) {
        const double dev = f.deviceM;
        if (std::isfinite(dev)) {
          const int r = static_cast<int>(std::floor((dev - rq.topM) / span * H));
          if (r >= 0 && r < H) devRow[static_cast<size_t>(c)] = r;
          BottomPing bp;
          PingBottom(s, n, up, f.lowerM, dev, chan == kChanDownScan, rq.bottom, bp);
          if (std::isfinite(bp.pickM)) {
            const int rp = static_cast<int>(std::floor((bp.pickM - rq.topM) / span * H));
            if (rp >= 0 && rp < H) pickRow[static_cast<size_t>(c)] = rp;
          }
        }
      }
    }
    if (!any) continue;
    ++out.columns;
    if (pick.size() == 1) prevSingle = static_cast<long long>(pick.front());
    for (int r = 0; r < H; ++r) out.px[static_cast<size_t>(r) * W + c] = col[static_cast<size_t>(r)];
  }
  // traits fins : fond lu sur l'image en pointillé (une colonne sur deux), fond de l'écran plein par-dessus
  for (int c = 0; c < W; ++c) {
    const int rp = pickRow[static_cast<size_t>(c)], rd = devRow[static_cast<size_t>(c)];
    if (rp >= 0) {
      ++out.pickLine;
      if (c % 2 == 0) out.px[static_cast<size_t>(rp) * W + c] = kEchoPickLine;
    }
    if (rd >= 0) {
      ++out.deviceLine;
      out.px[static_cast<size_t>(rd) * W + c] = kEchoDeviceLine;
    }
  }
  return true;
}

bool RenderEchogram(SonarLog& log, const EchogramRequest& rq, EchogramImage& out, std::string& err) {
  const std::vector<uint32_t>& idx = log.ChannelFrames(rq.channel);
  const std::vector<SonarFrame>& frames = log.Frames();
  const std::vector<int64_t> times = ChannelTimes(log, idx);
  const uint8_t chan = idx.empty() ? uint8_t(255) : frames[idx.front()].chan;
  return RenderEchogramPings(
      times, chan,
      [&](size_t k, EchoPing& p) {
        const SonarFrame& f = frames[idx[k]];
        p.n = f.samples;
        p.upperM = f.UpperM();
        p.lowerM = f.LowerM();
        p.deviceM = f.DepthM();
        // échantillons lus seulement pour un ping utilisable (comme avant : rien n'est lu sinon)
        const double dr = (p.lowerM - p.upperM) / std::max<int>(1, f.samples);
        if (f.samples < 1 || !(dr > 0) || !std::isfinite(p.upperM)) return false;
        p.samples = log.Samples(f);
        return p.samples != nullptr;
      },
      rq, out, err);
}

// ---- échogramme en direct (T19d) -----------------------------------------------------------------------------------

bool LiveEchogram::Push(LiveEchoPing p) {
  if (p.samples.empty() || !std::isfinite(p.upperM) || !std::isfinite(p.lowerM) || !(p.lowerM > p.upperM)) {
    ++refused_;
    return false;
  }
  Channel& c = ch_[p.chan];
  if (!c.pings.empty() && p.tUs < c.pings.back().tUs) {  // heures croissantes par voie (recherche par dichotomie)
    ++refused_;
    return false;
  }
  bytes_ += p.samples.size();
  c.pings.push_back(std::move(p));
  // mémoire bornée : le ping le plus ancien de toutes les voies d'abord (au moins le dernier de chaque voie gardé)
  while (bytes_ > maxBytes_) {
    Channel* oldest = nullptr;
    for (auto& kv : ch_)
      if (kv.second.pings.size() > 1 && (!oldest || kv.second.pings.front().tUs < oldest->pings.front().tUs))
        oldest = &kv.second;
    if (!oldest) break;
    bytes_ -= oldest->pings.front().samples.size();
    oldest->pings.pop_front();
    ++dropped_;
  }
  return true;
}

uint64_t LiveEchogram::Pings() const {
  uint64_t n = 0;
  for (const auto& kv : ch_) n += kv.second.pings.size();
  return n;
}

std::vector<EchoChannelInfo> LiveEchogram::Channels() const {
  std::vector<EchoChannelInfo> out;
  for (const auto& kv : ch_) {
    const std::deque<LiveEchoPing>& v = kv.second.pings;
    if (v.empty()) continue;
    EchoChannelInfo c;
    c.channel = kv.first;
    c.chan = kv.first;
    c.pings = v.size();
    c.t0Us = v.front().tUs;
    c.t1Us = v.back().tUs;
    std::vector<int64_t> t;
    t.reserve(v.size());
    std::map<long long, uint64_t> freq;  // fréquence en Hz
    bool first = true;
    for (const LiveEchoPing& p : v) {
      t.push_back(p.tUs);
      ExtendRange(c.chan, p.upperM, p.lowerM, first, c.topM, c.bottomM);
      c.samples = std::max<uint16_t>(c.samples, static_cast<uint16_t>(std::min<size_t>(p.samples.size(), 65535)));
      if (std::isfinite(p.fKHz)) ++freq[std::llround(p.fKHz * 1000.0)];
    }
    c.pingS = double(MedianStep(t)) * 1e-6;
    uint64_t best = 0;
    for (const auto& f : freq)
      if (f.second > best) {
        best = f.second;
        c.fKHz = double(f.first) / 1000.0;
      }
    out.push_back(c);
  }
  return out;
}

bool LiveEchogram::Render(const EchogramRequest& rq, EchogramImage& out, std::string& err) const {
  static const std::deque<LiveEchoPing> kEmpty;
  const auto it = ch_.find(static_cast<uint8_t>(std::min<uint16_t>(rq.channel, 255)));
  const std::deque<LiveEchoPing>& v = (rq.channel <= 255 && it != ch_.end()) ? it->second.pings : kEmpty;
  std::vector<int64_t> times;
  times.reserve(v.size());
  for (const LiveEchoPing& p : v) times.push_back(p.tUs);
  return RenderEchogramPings(
      times, static_cast<uint8_t>(std::min<uint16_t>(rq.channel, 255)),
      [&](size_t k, EchoPing& e) {
        const LiveEchoPing& p = v[k];
        e.samples = p.samples.data();
        e.n = static_cast<int>(p.samples.size());
        e.upperM = p.upperM;
        e.lowerM = p.lowerM;
        e.deviceM = p.deviceM;
        return true;
      },
      rq, out, err);
}

std::vector<LiveEchoPing> LiveEchogram::Around(uint8_t chan, int64_t tUs, size_t half) const {
  std::vector<LiveEchoPing> out;
  const LiveEchoPing* c = Nearest(chan, tUs);
  if (!c) return out;
  const auto& d = ch_.at(chan).pings;
  size_t k = 0;
  while (k < d.size() && &d[k] != c) ++k;
  for (size_t j = k > half ? k - half : 0; j < d.size() && j <= k + half; ++j) out.push_back(d[j]);
  return out;
}

const LiveEchoPing* LiveEchogram::Nearest(uint8_t chan, int64_t tUs) const {
  const auto it = ch_.find(chan);
  if (it == ch_.end() || it->second.pings.empty()) return nullptr;
  const std::deque<LiveEchoPing>& v = it->second.pings;
  const auto lb = std::lower_bound(v.begin(), v.end(), tUs, [](const LiveEchoPing& p, int64_t t) { return p.tUs < t; });
  if (lb == v.begin()) return &v.front();
  if (lb == v.end()) return &v.back();
  const auto pr = std::prev(lb);
  return (tUs - pr->tUs <= lb->tUs - tUs) ? &*pr : &*lb;
}

bool LiveEchogram::Range(uint8_t chan, int64_t t0Us, int64_t t1Us, double& topM, double& bottomM) const {
  const auto it = ch_.find(chan);
  if (it == ch_.end() || t1Us < t0Us) return false;
  const std::deque<LiveEchoPing>& v = it->second.pings;
  bool first = true;
  for (auto p = std::lower_bound(v.begin(), v.end(), t0Us, [](const LiveEchoPing& x, int64_t t) { return x.tUs < t; });
       p != v.end() && p->tUs <= t1Us; ++p)
    ExtendRange(chan, p->upperM, p->lowerM, first, topM, bottomM);
  return !first;
}

}  // namespace bathycore::sonar
