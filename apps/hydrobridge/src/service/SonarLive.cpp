// OpenBathy - HydroBridge : mosaïque de sonar latéral en direct sur relecture d'un journal (tâche T19b)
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

#include "service/SonarLive.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/sonar/LiveTiles.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace hb::service {

namespace sonar = bathycore::sonar;
namespace geo = bathycore::geo;
namespace c2 = bathycore::c2;
using bathycore::util::Format;
using bathycore::util::Tr;

namespace {

int64_t WallNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

double Q(double deg) { return std::llround(deg / geo::kPointQuantumDeg) * geo::kPointQuantumDeg; }

}  // namespace

struct SonarLive::Impl {
  Service& svc;
  SonarLiveSetup s;
  std::unique_ptr<sonar::PingNavigation> nav;
  std::unique_ptr<sonar::LiveSideScan> live;
  sonar::SonarLog log;
  std::thread th;
  std::mutex m;  // st, err, cv
  std::condition_variable cv;
  bool stopFlag = false;
  std::atomic<bool> done{false};
  std::string err;
  SonarLiveStats st;
  // calcul (fil de relecture seulement)
  sonar::SideScanInfo stretch;  // lo, hi figés
  bool frozen = false;
  int level = -1;
  double dispLo = 0, dispHi = 0;  // étirement d'affichage des niveaux (status.products.stretch)
  bool hasDisp = false;
  sonar::MosaicExtent filled;
  int64_t lastSendWall = 0;
  int64_t t0Us = -1;
  long long accepted = 0;  // pings acceptés par LiveSideScan
  struct Recent {
    long long index = 0;
    int64_t tUs = 0, wallNs = 0;
  };
  std::deque<Recent> recent;

  explicit Impl(Service& v) : svc(v) {}

  bool stopping() {
    std::lock_guard<std::mutex> lk(m);
    return stopFlag;
  }
  void fail(const std::string& e) {
    std::lock_guard<std::mutex> lk(m);
    if (err.empty()) err = e;
  }

  // Étirement figé (A-VALIDER Q56 c 1) : dès que `stretchPings` pings sont placés (vérifié après chaque ping : le
  // résultat ne dépend pas de la vitesse du rejeu), sinon à la fin ; 2–98 % des pixels placés jusque-là. Niveau natif
  // et étirement d'affichage des niveaux figés en même temps. false si rien n'est encore placé
  bool freeze(bool final) {
    if (frozen) return true;
    if (!final && live->Stats().placed < s.stretchPings) return false;
    sonar::MosaicExtent e;
    sonar::MosaicGrid g;
    if (!sonar::MosaicExtentOf(live->Mosaic(), e) || !sonar::MosaicGridOf(live->Mosaic(), e, g)) return false;
    live->Stretch(stretch);
    level = g.level;
    geo::GeoRaster8 r;
    if (sonar::MosaicToRaster(live->Mosaic(), stretch, r)) hasDisp = geo::RasterStretch(r, dispLo, dispHi);
    frozen = true;
    std::lock_guard<std::mutex> lk(m);
    st.frozen = true;
    st.lo = stretch.lo;
    st.hi = stretch.hi;
    st.level = level;
    return true;
  }

  // Un envoi : rien avant l'étirement figé ; `final` : fin du journal
  bool send(bool final) {
    const int64_t now = WallNs();
    if (!final && now - lastSendWall < s.periodNs) return true;
    const sonar::LiveSideScanStats ls = live->Stats();
    if (!freeze(final)) {
      if (!final) return true;
      fail(Tr("mosaïque vide"));
      return false;
    }
    lastSendWall = now;
    const std::vector<int64_t> blocks = live->TakeSettled(true);
    const auto a = std::chrono::steady_clock::now();
    std::vector<geo::Tile8> tiles;
    sonar::MosaicBlockTiles(live->Mosaic(), stretch, level, blocks, tiles, &filled);
    const auto b = std::chrono::steady_clock::now();
    LiveProductUpdate u;
    u.final = final;
    u.tiles.reserve(tiles.size());
    double zipMax = 0;
    uint64_t bytes = 0;
    for (const auto& t : tiles) {
      const auto z0 = std::chrono::steady_clock::now();
      LiveTileZ z;
      z.x = t.x;
      z.y = t.y;
      if (!c2::CompressTile(t.px.data(), z.z)) {
        fail(Tr("compression d'une tuile impossible"));
        return false;
      }
      zipMax = std::max(zipMax, std::chrono::duration<double>(std::chrono::steady_clock::now() - z0).count());
      bytes += z.z.size();
      u.tiles.push_back(std::move(z));
    }
    const auto c = std::chrono::steady_clock::now();
    if (u.tiles.empty() && !final) return true;
    // description du produit (contrat C2 § 4.3) : grille et emprise des pixels renseignés envoyés jusqu'ici
    c2::StatusProduct& i = u.info;
    i.id = s.productId;
    i.rev = s.rev;
    i.kind = "mosaic";
    i.unit = "niveau";
    i.simulated = s.simulated;
    i.chan = 5;
    i.pixelM = live->Stats().pixel;
    i.level = level;
    i.log = s.logName;
    i.t0 = t0Us;
    sonar::MosaicGrid g;
    if (sonar::MosaicGridOf(live->Mosaic(), filled, g)) {
      i.hasGrid = true;
      i.lonWest = g.lonWest;
      i.latNorth = g.latNorth;
      i.dLon = g.dLon;
      i.dLat = g.dLat;
      i.width = g.width;
      i.height = g.height;
      // centres des pixels extrêmes, arrondis comme les points (RasterDataBounds de l'image finale)
      i.hasBbox = true;
      i.bbox[0] = Q(g.lonWest + 0.5 * g.dLon);
      i.bbox[2] = Q(g.lonWest + (g.width - 1 + 0.5) * g.dLon);
      i.bbox[3] = Q(g.latNorth - 0.5 * g.dLat);
      i.bbox[1] = Q(g.latNorth - (g.height - 1 + 0.5) * g.dLat);
    }
    i.hasStretch = hasDisp;
    i.lo = dispLo;
    i.hi = dispHi;
    // dernier ping placé : retard D (tous à la fin)
    const long long placedIdx = final ? accepted - 1 : accepted - 1 - ls.delayPings;
    SonarLiveSend h;
    for (const auto& x : recent)
      if (x.index == placedIdx) {
        h.pingWallNs = x.wallNs;
        i.t1 = x.tUs;
      }
    if (final && !recent.empty()) i.t1 = recent.back().tUs;
    LiveProductResult res;
    if (!svc.updateLiveProduct(s.session, std::move(u), &res)) {
      fail(Tr("mosaïque en direct refusée par le service"));
      return false;
    }
    h.firstSeq = res.firstSeq;
    h.lastSeq = res.lastSeq;
    h.tiles = tiles.size();
    h.bytes = bytes;
    h.startNs = now;
    h.wallNs = WallNs();
    h.lagPings = accepted - 1 - std::max(-1LL, placedIdx);
    h.tilesS = std::chrono::duration<double>(b - a).count();
    h.zipS = std::chrono::duration<double>(c - b).count();
    h.final = final;
    std::lock_guard<std::mutex> lk(m);
    ++st.sends;
    st.messages += res.lastSeq >= res.firstSeq && res.firstSeq > 0 ? res.lastSeq - res.firstSeq + 1 : 0;
    st.tiles += static_cast<long long>(tiles.size());
    st.bytes += bytes;
    st.tilesS += h.tilesS;
    st.zipS += h.zipS;
    st.zipMaxS = std::max(st.zipMaxS, zipMax);
    st.history.push_back(h);
    return true;
  }

  void run() {
    sonar::SonarFrame fr;
    while (!stopping() && log.Next(fr)) {
      {
        std::lock_guard<std::mutex> lk(m);
        ++st.frames;
      }
      sonar::LivePing p;
      if (!sonar::LivePingOf(log, fr, p)) continue;
      const int64_t logUs = p.tUs;
      const int64_t tUs = s.hbNavigation ? s.align.GnssUs(logUs) : logUs;
      // attente de l'heure rejouée (envois faits pendant l'attente)
      for (;;) {
        const int64_t clock = svc.replayClockNs();
        if (clock < 0 || svc.replayFinished() || clock / 1000 >= tUs) break;
        if (!send(false)) return finish(false);
        std::unique_lock<std::mutex> lk(m);
        if (cv.wait_for(lk, std::chrono::milliseconds(5), [&] { return stopFlag; })) return;
      }
      // les données de la trame restent valides jusqu'à la trame suivante
      p.navOk = nav->At(logUs, p.nav);
      p.tUs = tUs;
      const auto a = std::chrono::steady_clock::now();
      const bool ok = live->Push(p);
      const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
      if (ok) {
        if (t0Us < 0) t0Us = tUs;
        recent.push_back({accepted, tUs, WallNs()});
        if (recent.size() > 5000) recent.pop_front();
        ++accepted;
        freeze(false);
      }
      {
        std::lock_guard<std::mutex> lk(m);
        st.pushS += dt;
        st.pushMaxS = std::max(st.pushMaxS, dt);
        st.live = live->Stats();
      }
      if (!send(false)) return finish(false);
    }
    if (stopping()) return;
    if (log.End() != sonar::LogEnd::kEnd && log.End() != sonar::LogEnd::kTruncated)
      fail(Format(Tr("journal {0} : lecture interrompue"), {s.logName}));
    live->Finish();
    finish(true);
  }

  void finish(bool sendFinal) {
    if (sendFinal) send(true);
    std::lock_guard<std::mutex> lk(m);
    st.live = live->Stats();
    done = true;
  }
};

SonarLive::SonarLive(Service& svc) : d_(std::make_unique<Impl>(svc)) {}

SonarLive::~SonarLive() { stop(); }

bool SonarLive::start(const SonarLiveSetup& s, std::string& err) {
  Impl& d = *d_;
  if (d.th.joinable()) {
    err = Tr("mosaïque en direct déjà lancée");
    return false;
  }
  if (d.svc.replayClockNs() < 0) {
    err = Tr("mosaïque en direct : le service ne sert pas de rejeu");
    return false;
  }
  d.s = s;
  if (!d.log.Open(s.logPath, err)) return false;
  if (s.hbNavigation) {
    d.nav = std::make_unique<sonar::TrackNavigation>(s.track, s.align);
  } else {
    auto ln = std::make_unique<sonar::LogNavigation>();
    if (!ln->Build(s.logPath, true, err)) return false;
    d.nav = std::move(ln);
  }
  d.live = std::make_unique<sonar::LiveSideScan>(s.live);
  d.th = std::thread([&d] { d.run(); });
  return true;
}

void SonarLive::stop() {
  Impl& d = *d_;
  {
    std::lock_guard<std::mutex> lk(d.m);
    d.stopFlag = true;
  }
  d.cv.notify_all();
  if (d.th.joinable()) d.th.join();
}

bool SonarLive::finished() const { return d_->done.load(); }

std::string SonarLive::error() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->err;
}

SonarLiveStats SonarLive::stats() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->st;
}

const sonar::SideScanMosaic& SonarLive::mosaic() const { return d_->live->Mosaic(); }

sonar::SideScanInfo SonarLive::frozenStretch() const { return d_->stretch; }

}  // namespace hb::service
