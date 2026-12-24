// OpenBathy - libs/sonar : recherche d'objets sur un sonar latéral (écho fort suivi d'une ombre), tâche T19k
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
#include "bathycore/sonar/TargetDetect.h"

#include <algorithm>
#include <cmath>

namespace bathycore::sonar {
namespace {

constexpr double kSmoothM = 0.15, kMinEchoM = 0.1, kGapM = 0.6, kGroupM = 1.5, kJoinM = 3.0, kBreakM = 0.6, kAgainM = 0.4;
constexpr double kEndSigma = 0.8;  // fin de l'ombre : seuil commun aux deux réglages
constexpr size_t kBefore = 40, kAfter = 50, kGroupPings = 3, kJoinPings = 5, kMinRun = 20;

struct Hit {
  size_t ping;
  int side;  // 0 bâbord, 1 tribord
  double echo, echoEnd, shadow, shadowEnd;  // m
};

double Median(std::vector<float>& v) {
  const size_t h = v.size() / 2;
  std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(h), v.end());
  const double b = v[h];
  if (v.size() % 2) return b;
  return 0.5 * (b + *std::max_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(h)));
}

bool SameScale(const SidePing& a, const SidePing& b) {
  const double tol = 1e-3 * std::fabs(a.lowerM - a.upperM);
  return a.chan == b.chan && a.n == b.n && std::fabs(a.upperM - b.upperM) <= tol &&
         std::fabs(a.lowerM - b.lowerM) <= tol;
}

// Un bord des pings [s0, s1), tous à la même échelle : `bins` cases de `dr` m à partir de `r0`
void ScanSide(const std::vector<TargetPing>& pings, size_t s0, size_t s1, int side, const TargetOptions& o,
              std::vector<Hit>& hits) {
  const SidePing& im = pings[s0].image;
  const bool both = im.chan == 5;
  const int bins = both ? im.n / 2 : im.n;
  double r0 = 0, range = 0.5 * (im.lowerM - im.upperM);
  if (!both) {
    r0 = std::min(std::fabs(im.upperM), std::fabs(im.lowerM));
    range = std::fabs(im.lowerM - im.upperM);
  }
  if (bins < 32 || !(range > 0.5) || !(range < 2000)) return;
  const double dr = range / bins;
  const size_t rows = s1 - s0, nb = static_cast<size_t>(bins);
  // niveaux lissés, du transducteur vers le large ; case × ping (médianes prises dans le sens du temps)
  std::vector<float> lev(rows * nb, 0.0f);
  std::vector<char> ok(rows, 0);
  const int w = std::max(1, static_cast<int>(kSmoothM / dr)), ahead = (w - 1) / 2;
  std::vector<int> raw(nb);
  for (size_t i = 0; i < rows; ++i) {
    const uint8_t* s = pings[s0 + i].image.samples;
    if (!s) continue;
    ok[i] = 1;
    for (int j = 0; j < bins; ++j)
      raw[static_cast<size_t>(j)] = !both ? s[j] : side == 0 ? s[bins - 1 - j] : s[im.n - bins + j];
    int sum = 0;
    for (int j = 0; j < std::min(ahead, bins); ++j) sum += raw[static_cast<size_t>(j)];
    for (int j = 0; j < bins; ++j) {
      if (j + ahead < bins) sum += raw[static_cast<size_t>(j + ahead)];
      if (j + ahead - w >= 0) sum -= raw[static_cast<size_t>(j + ahead - w)];
      lev[static_cast<size_t>(j) * rows + i] = static_cast<float>(sum) / static_cast<float>(w);
    }
  }
  std::vector<float> med(nb), dev(nb), v;
  const int gap = static_cast<int>(kGapM / dr);
  // fin de l'ombre mesurée : reprise après une coupure de kBreakM au plus (échantillon bruité), si elle dure encore
  const auto shadowEnd = [&](const auto& z, int f) {
    const int hole = std::max(1, static_cast<int>(kBreakM / dr)), again = std::max(1, static_cast<int>(kAgainM / dr));
    for (;;) {
      int a = f;
      while (a < std::min(bins - 1, f + hole + 1) && !(z(a) < -kEndSigma)) ++a;
      int b = a;
      while (b < bins - 1 && z(b) < -kEndSigma) ++b;
      if (b - a < again) return f;
      f = b;
    }
  };
  for (size_t b0 = s0; b0 < s1;) {
    const size_t block = b0 / kTargetBlock * kTargetBlock, b1 = std::min(s1, block + kTargetBlock);
    const size_t w0 = std::max(s0, block > kBefore ? block - kBefore : 0) - s0, w1 = std::min(s1, block + kAfter) - s0;
    for (size_t j = 0; j < nb; ++j) {
      v.clear();
      for (size_t i = w0; i < w1; ++i)
        if (ok[i]) v.push_back(lev[j * rows + i]);
      if (v.size() < kMinRun) {
        med[j] = 0;
        dev[j] = 0;  // fond voisin inconnu
        continue;
      }
      const float m = static_cast<float>(Median(v));
      for (float& x : v) x = std::fabs(x - m);
      med[j] = m;
      dev[j] = static_cast<float>(Median(v) * 1.4826 + 2.0);
    }
    for (size_t p = b0; p < b1; ++p) {
      const double h = pings[p].altitudeM;
      if (!ok[p - s0] || !std::isfinite(h) || h < 0) continue;
      const auto z = [&](int j) {
        const size_t k = static_cast<size_t>(j);
        return dev[k] > 0 ? (lev[k * rows + (p - s0)] - med[k]) / dev[k] : 0.0f;
      };
      int j = std::max(1, static_cast<int>(std::min<double>(bins, std::max(0.0, (h * 1.15 + 0.5 - r0) / dr))));
      while (j < bins - 2) {
        if (!(z(j) > o.echoSigma)) {
          ++j;
          continue;
        }
        int e = j;
        while (e < bins - 1 && z(e) > o.echoSigma / 2) ++e;
        int g = e;
        while (g < std::min(bins - 1, e + gap) && z(g) > -o.shadowSigma) ++g;
        int f = g;
        while (f < bins - 1 && z(f) < -o.shadowSigma) ++f;
        if ((e - j) * dr >= kMinEchoM && (f - g) * dr >= o.minShadowM)
          hits.push_back({p, side, r0 + j * dr, r0 + e * dr, r0 + g * dr, r0 + shadowEnd(z, f) * dr});
        j = std::max(f, e) + 1;
      }
    }
    b0 = b1;
  }
}

}  // namespace

TargetOptions SensitiveTargets() {
  TargetOptions o;
  o.echoSigma = 2.0;
  o.shadowSigma = 1.0;
  return o;
}

std::vector<Target> FindTargets(const std::vector<TargetPing>& pings, const TargetOptions& o) {
  std::vector<Hit> hits;
  for (size_t s0 = 0; s0 < pings.size();) {
    size_t s1 = s0 + 1;
    while (s1 < pings.size() && SameScale(pings[s0].image, pings[s1].image)) ++s1;
    const int chan = pings[s0].image.chan;
    if (s1 - s0 >= kMinRun) {
      if (chan == 3 || chan == 5) ScanSide(pings, s0, s1, 0, o, hits);
      if (chan == 4 || chan == 5) ScanSide(pings, s0, s1, 1, o, hits);
    }
    s0 = s1;
  }
  std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
    return a.ping != b.ping ? a.ping < b.ping : a.side != b.side ? a.side < b.side : a.echo < b.echo;
  });
  std::vector<std::vector<Hit>> groups;
  size_t open = 0;  // groupes d'avant : trop anciens pour être continués
  for (const Hit& h : hits) {
    while (open < groups.size() && groups[open].back().ping + kGroupPings < h.ping) ++open;
    bool put = false;
    for (size_t k = open; k < groups.size() && !put; ++k) {
      const Hit& l = groups[k].back();
      if (l.side != h.side || h.ping == l.ping || h.ping - l.ping > kGroupPings || !(std::fabs(l.echo - h.echo) < kGroupM))
        continue;
      groups[k].push_back(h);
      put = true;
    }
    if (!put) groups.push_back({h});
  }
  // objet long (épave) vu en plusieurs morceaux : réunis, une seule proposition
  std::vector<std::vector<Hit>> objects;
  for (auto& g : groups) {
    if (static_cast<int>(g.size()) < o.minPings) continue;
    bool joined = false;
    for (auto& x : objects) {
      const Hit& l = x.back();
      if (l.side != g.front().side || g.front().ping > l.ping + kJoinPings || !(std::fabs(l.echo - g.front().echo) < kJoinM))
        continue;
      x.insert(x.end(), g.begin(), g.end());
      std::stable_sort(x.begin(), x.end(), [](const Hit& a, const Hit& b) { return a.ping < b.ping; });
      joined = true;
      break;
    }
    if (!joined) objects.push_back(std::move(g));
  }
  std::vector<Target> out;
  for (auto& g : objects) {
    Target t;
    t.first = g.front().ping;
    t.last = g.back().ping;
    size_t before = pings.size();
    for (const Hit& h : g) {  // un ping compte une fois
      if (h.ping != before) ++t.count;
      before = h.ping;
    }
    std::stable_sort(g.begin(), g.end(),
                     [](const Hit& a, const Hit& b) { return a.shadowEnd - a.shadow < b.shadowEnd - b.shadow; });
    const Hit& m = g[g.size() / 2];
    const double sign = m.side == 0 ? -1 : 1;
    t.ping = m.ping;
    t.slantM = sign * 0.5 * (m.echo + m.echoEnd);
    t.shadowStartM = sign * m.shadow;
    t.shadowEndM = sign * m.shadowEnd;
    out.push_back(t);
  }
  return out;
}

}  // namespace bathycore::sonar
