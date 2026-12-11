// OpenBathy - libs/sonar : mosaïque de sonar latéral au fil des pings (direct), égalisation causale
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

// T19a : voir LiveSideScan.h. Les étapes du calcul sont celles de BuildSideScanMosaic (SideScanCore) ; seul
// l'ordonnancement change : hauteur, entrée dans la fenêtre d'égalisation, sortie et placement de chaque ping au fil
// de l'arrivée des suivants, avec seulement les pings récents gardés en mémoire.
#include "bathycore/sonar/LiveSideScan.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <unordered_map>

#include "SideScanCore.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using detail::kAltHalf;
using detail::kDegM;
using detail::Ping;

namespace {
constexpr double kHeadingBackM = 5.0;  // cap tiré de la route : sur les derniers 5 m (comme ± 5 m en post-traitement)
}  // namespace

struct LiveSideScan::Impl {
  struct Item {
    Ping p;
    double navX = 0, navY = 0;     // point de navigation (avant le bras de levier)
    std::vector<uint8_t> data;     // échantillons
    std::vector<uint8_t> bins;     // moyennes par tranche (2 × nb), si égalisation
    bool hKnown = false, inWin = false;
    bool hasNav = false;           // position connue (cap compris ou non)
  };

  LiveSideScanOptions o;
  SideScanMosaic m;
  LiveSideScanStats st;
  std::deque<Item> items;
  long long base = 0;       // indice du premier élément de items
  long long n = 0;          // pings acceptés
  long long hNext = 0;      // premier ping dont la hauteur reste à calculer
  long long winAdd = 0;     // premier ping pas encore entré dans la fenêtre
  long long winDel = 0;     // premier ping pas encore sorti de la fenêtre
  long long placeNext = 0;  // premier ping pas encore placé
  int delay = 13;
  bool pixelSet = false, originSet = false;
  double kx = 0;
  double lastHdg = 0;
  bool hasLastHdg = false;
  int nb = 0;  // tranches de 1 m par bord
  std::vector<double> wSum, wN, bs, bn, cs;
  std::vector<float> w, wp;
  bool hasPrev = false;
  Ping prev;  // dernier ping placé (empreinte du dernier ping de la série)
  struct BlockState {
    long long last = 0;
    bool dirty = false;
  };
  std::unordered_map<int64_t, BlockState> blocks;

  Item& At(long long k) { return items[(size_t)(k - base)]; }
  bool Usable(long long k) {
    const Ping& p = At(k).p;
    return At(k).hKnown && p.ok && p.h > 0;
  }

  // Nombre de tranches agrandi : sommes de la fenêtre et moyennes des pings gardés recopiées au nouveau rang
  void GrowBins(int nbNew) {
    if (nbNew <= nb) return;
    auto remap = [&](std::vector<double>& v) {
      std::vector<double> r(2 * (size_t)nbNew, 0.0);
      for (int side = 0; side < 2 && nb > 0; ++side)
        for (int k = 0; k < nb; ++k) r[(size_t)side * nbNew + k] = v[(size_t)side * nb + k];
      v.swap(r);
    };
    remap(wSum);
    remap(wN);
    for (Item& it : items) {
      if (it.bins.empty()) continue;
      std::vector<uint8_t> r(2 * (size_t)nbNew, 0);
      for (int side = 0; side < 2; ++side)
        for (int k = 0; k < nb; ++k) r[(size_t)side * nbNew + k] = it.bins[(size_t)side * nb + k];
      it.bins.swap(r);
    }
    nb = nbNew;
  }

  void AddWindow(Item& it, double sg) {
    const uint8_t* b = it.bins.data();
    for (int k = 0; k < 2 * nb; ++k)
      if (b[k]) { wSum[k] += sg * b[k]; wN[k] += sg; }
  }

  // Cap tiré de la route passée : direction depuis le dernier point de navigation à plus de 5 m (plus de 2 m
  // parcourus), sinon le dernier cap ; false si aucun
  bool RouteHeading(double x, double y, double& hdg) {
    for (size_t k = items.size(); k-- > 0;) {
      const Item& it = items[k];
      if (!it.hasNav) continue;
      const double d = std::hypot(x - it.navX, y - it.navY);
      if (d >= kHeadingBackM || k == 0) {
        if (d > 2.0) {
          hdg = std::atan2(x - it.navX, y - it.navY);
          return true;
        }
        break;
      }
    }
    if (!hasLastHdg) return false;
    hdg = lastHdg;
    return true;
  }

  // Blocs couverts par un ping placé (rectangle englobant de la fauchée et de son empreinte) : touchés maintenant
  void Touch(const Ping& p, double dAlong, double dHdg) {
    const double hh = p.h, R = p.rangeM;
    const double g = R > hh ? std::sqrt(R * R - hh * hh) : 0.0;
    const double along = dAlong + g * dHdg + m.pixel;
    const double fx = std::sin(p.hdg), fy = std::cos(p.hdg), sx = std::cos(p.hdg), sy = -std::sin(p.hdg);
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (int a = 0; a < 2; ++a)
      for (int sgn = -1; sgn <= 1; sgn += 2) {
        const double x = p.x + sgn * (g + m.pixel) * sx + a * along * fx;
        const double y = p.y + sgn * (g + m.pixel) * sy + a * along * fy;
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
      }
    auto blk = [&](double v) {
      const long long i = (long long)std::floor(v / m.pixel);
      return i >= 0 ? i / SideScanMosaic::kB : -((-i - 1) / SideScanMosaic::kB) - 1;
    };
    const long long bi0 = blk(x0), bi1 = blk(x1), bj0 = blk(y0), bj1 = blk(y1);
    for (long long bj = bj0; bj <= bj1; ++bj)
      for (long long bi = bi0; bi <= bi1; ++bi) {
        const int64_t key = SideScanMosaic::Key(bi, bj);
        if (!m.blocks.count(key)) continue;  // bloc jamais créé : rien à régler
        BlockState& b = blocks[key];
        b.last = st.placed;
        b.dirty = true;
      }
  }

  void PlaceOne(long long c) {
    // fenêtre d'égalisation : [c − pastPings, c + aheadPings], pings dont la hauteur est connue
    const long long addTo = std::min(c + o.aheadPings, hNext - 1);
    while (winAdd <= addTo) {
      if (o.equalize && Usable(winAdd)) {
        Item& it = At(winAdd);
        it.bins.assign(2 * (size_t)nb, 0);
        detail::PingBins(it.data.data(), it.p.samples, it.p.rangeM, it.p.h, nb, it.bins.data(), bs, bn);
        AddWindow(it, 1.0);
        it.inWin = true;
      }
      ++winAdd;
    }
    while (winDel < c - o.pastPings) {
      Item& it = At(winDel);
      if (it.inWin) {
        AddWindow(it, -1.0);
        it.inWin = false;
      }
      ++winDel;
    }
    if (!Usable(c)) return;
    Item& it = At(c);
    const Ping& p = it.p;
    // parasites : médiane avec les pings voisins de même taille
    const uint8_t* d0 = (c > base && Usable(c - 1) && At(c - 1).p.samples == p.samples) ? At(c - 1).data.data() : nullptr;
    const uint8_t* d2 = (c + 1 < hNext && Usable(c + 1) && At(c + 1).p.samples == p.samples) ? At(c + 1).data.data() : nullptr;
    detail::EqFactors f;
    detail::EqualizeFactors(wSum.data(), wN.data(), nb, o.equalize,
                            o.equalize && o.destripe ? it.bins.data() : nullptr, f);
    // empreinte le long de la route : ping suivant dont la hauteur est connue, sinon le ping placé précédent
    long long nx = c + 1;
    while (nx < hNext && !Usable(nx)) ++nx;
    double dAlong = 0, dHdg = 0;
    detail::PingFootprint(p, nx < hNext ? &At(nx).p : (hasPrev ? &prev : nullptr), dAlong, dHdg);
    detail::PlaceSamples(p, it.data.data(), d0, d2, m.pixel, f, 0.0, 0.0, dAlong, dHdg, &m, nullptr, cs);
    ++st.placed;
    Touch(p, dAlong, dHdg);
    prev = p;
    hasPrev = true;
  }

  void Advance(bool final) {
    // hauteur au-dessus du fond : médiane sur ± 12 pings (tronquée au début et, en fin de levé, à la fin)
    auto at = [this](size_t k) -> const Ping& { return At((long long)k).p; };
    while (hNext < n && (final || hNext + kAltHalf <= n - 1)) {
      Item& it = At(hNext);
      const long long lo = std::max(0LL, hNext - kAltHalf), hi = std::min(n, hNext + kAltHalf + 1);
      if (detail::MedianAltitude((size_t)lo, (size_t)hi, at, w, wp, it.p.h)) ++st.picked;
      it.hKnown = true;
      ++hNext;
    }
    while (placeNext < n && (final || placeNext + delay <= n - 1)) PlaceOne(placeNext++);
    // pings gardés : fenêtre d'égalisation, médiane des hauteurs, voisins, route des 5 derniers mètres
    long long keep = std::min({winDel, placeNext - 1, hNext - kAltHalf});
    // route : au moins les pings des 5 derniers mètres (bornés à 2000 pings)
    while (base < keep && (long long)items.size() > 2000) {
      items.pop_front();
      ++base;
    }
    while (base < keep && items.size() > 1) {
      const Item& oldest = items.front();
      const Item& newest = items.back();
      if (oldest.hasNav && newest.hasNav && std::hypot(newest.navX - oldest.navX, newest.navY - oldest.navY) < kHeadingBackM + 1.0)
        break;
      items.pop_front();
      ++base;
    }
    st.kept = (long long)items.size();
  }
};

LiveSideScan::LiveSideScan(const LiveSideScanOptions& o) : d_(new Impl) {
  d_->o = o;
  d_->o.pastPings = std::max(1, std::min(5000, o.pastPings));
  d_->o.aheadPings = std::max(0, std::min(1000, o.aheadPings));
  d_->o.settlePings = std::max(1, o.settlePings);
  d_->delay = kAltHalf + std::max(1, d_->o.aheadPings);
  d_->st.delayPings = d_->delay;
}

LiveSideScan::~LiveSideScan() = default;

const SideScanMosaic& LiveSideScan::Mosaic() const { return d_->m; }
const LiveSideScanStats& LiveSideScan::Stats() const { return d_->st; }

bool LiveSideScan::Push(const LivePing& lp) {
  Impl& d = *d_;
  const double R = lp.rangeM;
  if (!lp.data || lp.samples < 8 || (lp.samples & 1) || lp.samples > 65535 || !(R > 0.5 && R < 2000)) {
    ++d.st.rejected;
    return false;
  }
  if (!d.pixelSet) {  // pas : celui demandé, sinon portée du premier ping / 400 (de 0,1 à 1 m)
    d.m.pixel = d.o.pixel > 0 ? d.o.pixel : std::min(1.0, std::max(0.1, std::round(R * 10) / 10 / 400.0));
    d.st.pixel = d.m.pixel;
    d.pixelSet = true;
  }
  d.GrowBins((int)std::ceil(R) + 1);
  Impl::Item it;
  Ping& p = it.p;
  p.rangeM = (float)R;
  p.depthM = (std::isfinite(lp.depthM) && lp.depthM > 0.f && lp.depthM < 1e4f) ? lp.depthM : 0.f;
  p.samples = (uint16_t)lp.samples;
  p.utc = lp.tUs;
  it.data.assign(lp.data, lp.data + lp.samples);
  if (d.o.bedpick) p.pick = detail::PickBottom(it.data.data(), lp.samples / 2, R, p.depthM);
  if (lp.navOk && std::isfinite(lp.nav.lat) && std::isfinite(lp.nav.lon)) {
    if (!d.originSet) {
      d.m.lon0 = d.o.hasOrigin ? d.o.lon0 : lp.nav.lon;
      d.m.lat0 = d.o.hasOrigin ? d.o.lat0 : lp.nav.lat;
      d.kx = kDegM * std::cos(d.m.lat0 * M_PI / 180.0);
      d.originSet = true;
    }
    it.navX = (lp.nav.lon - d.m.lon0) * d.kx;  // point de navigation
    it.navY = (lp.nav.lat - d.m.lat0) * kDegM;
    it.hasNav = true;
    p.x = it.navX;
    p.y = it.navY;
    p.ok = true;
    if (std::isfinite(lp.nav.headingRad)) {
      p.hdg = lp.nav.headingRad;
    } else if (d.RouteHeading(p.x, p.y, p.hdg)) {
      ++d.st.headingFromTrack;
    } else {
      p.ok = false;  // ni cap ni route : pas placé
    }
    if (p.ok) {
      d.lastHdg = p.hdg;
      d.hasLastHdg = true;
      if (!std::isfinite(lp.nav.rollRad) || !std::isfinite(lp.nav.pitchRad)) ++d.st.attitudeMissing;
      double dn = 0, de = 0;
      LeverArmNE(d.o.lever, p.hdg, lp.nav.rollRad, lp.nav.pitchRad, dn, de);
      p.x += de;
      p.y += dn;
    }
  } else {
    ++d.st.navMissing;
  }
  d.items.push_back(std::move(it));
  ++d.n;
  ++d.st.pings;
  d.Advance(false);
  return true;
}

void LiveSideScan::Finish() { d_->Advance(true); }

std::vector<int64_t> LiveSideScan::TakeSettled(bool all) {
  Impl& d = *d_;
  std::vector<int64_t> out;
  for (auto& kv : d.blocks) {
    if (!kv.second.dirty) continue;
    if (!all && d.st.placed - kv.second.last < d.o.settlePings) continue;
    kv.second.dirty = false;
    out.push_back(kv.first);
  }
  std::sort(out.begin(), out.end());
  d.st.settledBlocks += (long long)out.size();
  return out;
}

void LiveSideScan::Stretch(SideScanInfo& info) const { detail::MosaicStretch(d_->m, info); }

}  // namespace bathycore::sonar
