// OpenBathy - HydroBridge : sonars au protocole Ping en direct (échogramme, mosaïque de l'Omniscan)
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

#include "service/OpenSonar.h"

#include "service/Imagery.h"

#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>

namespace hb::service {

namespace sonar = bathycore::sonar;
using bathycore::util::Tr;

namespace {

constexpr double kDegRad = 3.14159265358979323846 / 180.0;
constexpr double kDegM = 111194.92664;  // mètres par degré (comme libs/sonar)

int64_t WallNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool IsPingSource(const process::RecipeSource& s, bool& omniscan) {
  omniscan = s.encoding == "ping-omniscan450";
  return omniscan || s.encoding == "ping-1d";
}

}  // namespace

std::string OpenSonarProductId(const std::string& session, const std::string& connection) {
  return StableUuid("hydrobridge/open-sonar-mosaic/" + session + "/" + connection);
}

struct OpenSonar::Impl {
  process::DirectRecipe& recipe;
  std::function<int64_t()> clock;
  LiveProductSink sink;
  OpenSonarSetup s;

  struct Src {
    std::string name;
    bool omniscan = false;
    bool simulated = false;
    sonar::LiveEchogram echo;
    std::vector<sonar::EchoRoutePoint> route;  // pings gardés avec navigation (Q66), dans l'ordre des heures
    uint8_t routeChan = 0;
    uint64_t pings = 0, noNav = 0;
    std::unique_ptr<LiveMosaicSender> mosaic;  // fil des pings seulement (créée au premier ping placé)
    sonar::LiveSideScanStats mosaicStats;      // copie lisible (m)
    long long sends = 0;
    std::string productId;
    explicit Src(size_t bytes) : echo(bytes) {}
  };
  std::vector<std::unique_ptr<Src>> src;  // par source de la recette (nul : pas un sonar)
  mutable std::mutex m;                   // échogrammes, compteurs, err
  std::condition_variable cv;
  bool stopFlag = false;
  bool finished = false;  // dernier envoi fait
  std::thread th;
  std::string err;

  Impl(process::DirectRecipe& r, std::function<int64_t()> c, LiveProductSink k)
      : recipe(r), clock(std::move(c)), sink(std::move(k)) {}

  void fail(const std::string& e) {
    std::lock_guard<std::mutex> lk(m);
    if (err.empty()) err = e;
  }

  // Ping latéral avec navigation → mosaïque de la connexion (fil des pings)
  void place(Src& x, const process::RecipeSonarPing& p) {
    if (!x.mosaic) {
      LiveMosaicSetup ms;
      ms.session = s.session;
      ms.productId = OpenSonarProductId(s.session, x.name);
      ms.rev = bathycore::util::Sha256::OfString("hydrobridge/live-mosaic/" + s.session + "/" + ms.productId)
                   .substr(0, 16);
      ms.logName = x.name;
      ms.simulated = p.simulated || s.simulated;
      ms.stretchPings = s.stretchPings;
      ms.periodNs = s.periodNs;
      ms.chan = 5;
      if (p.side->freqHz) ms.fKHz = static_cast<int>(std::lround(p.side->freqHz / 1000.0));
      // bras de levier : décalage du transducteur réglé pour la connexion (avant, tribord, bas), comme un sondeur
      const auto off = s.recipe.offset.find(x.name);
      if (off != s.recipe.offset.end())
        for (int k = 0; k < 3; ++k) ms.live.lever[k] = off->second[static_cast<size_t>(k)];
      x.mosaic = std::make_unique<LiveMosaicSender>(ms);
      std::lock_guard<std::mutex> lk(m);
      x.productId = ms.productId;
    }
    sonar::LivePing lp = p.side->ToLive(p.utcNs / 1000);
    lp.navOk = true;
    lp.nav.lat = p.nav.lat;
    lp.nav.lon = p.nav.lon;
    if (p.nav.hasHeading) lp.nav.headingRad = p.nav.headingDeg * kDegRad;
    if (p.nav.hasAttitude) {
      lp.nav.rollRad = p.nav.rollDeg * kDegRad;
      lp.nav.pitchRad = p.nav.pitchDeg * kDegRad;
    }
    x.mosaic->push(lp, WallNs());
  }

  // Pings prêts lus dans la recette ; `final` : toutes les attentes terminées, mosaïques finies et envoyées par `k`
  void tick(bool final, const LiveProductSink& k) {
    std::vector<process::RecipeSonarPing> v;
    recipe.pollSonar(final ? clock() + (int64_t(1) << 50) : clock(), v);
    for (const auto& p : v) {
      if (p.source < 0 || p.source >= static_cast<int>(src.size()) || !src[static_cast<size_t>(p.source)]) continue;
      Src& x = *src[static_cast<size_t>(p.source)];
      sonar::LiveEchoPing e;
      e.tUs = p.utcNs / 1000;
      e.navOk = p.hasNav;
      e.lat = p.nav.lat;
      e.lon = p.nav.lon;
      if (p.hasNav && p.nav.hasHeading) e.headingRad = p.nav.headingDeg * kDegRad;
      if (p.hasNav && p.nav.hasHeading) {  // transducteur : décalage réglé pour la connexion (comme les journaux)
        const auto off = s.recipe.offset.find(x.name);
        if (off != s.recipe.offset.end()) {
          const double lever[3] = {off->second[0], off->second[1], off->second[2]};
          double dn = 0, de = 0;
          sonar::LeverArmNE(lever, p.nav.headingDeg * kDegRad, p.nav.hasAttitude ? p.nav.rollDeg * kDegRad : 0,
                            p.nav.hasAttitude ? p.nav.pitchDeg * kDegRad : 0, dn, de);
          e.lat += dn / kDegM;
          e.lon += de / (kDegM * std::cos(p.nav.lat * kDegRad));
          e.transducer = true;
        }
      }
      if (p.echo) {
        e.chan = p.echo->chan;
        e.upperM = p.echo->upperM;
        e.lowerM = p.echo->lowerM;
        e.deviceM = p.echo->distanceM;
        e.fKHz = p.echo->fKHz;
        e.samples = p.echo->samples;  // distance seule (sans profil) : écartée par l'échogramme
      } else if (p.side) {
        e.chan = sonar::kChanSideComposite;
        e.upperM = -p.side->rangeM;
        e.lowerM = p.side->rangeM;
        e.fKHz = p.side->freqHz ? p.side->freqHz / 1000.0 : std::nan("");
        e.samples = p.side->samples;
      }
      {
        std::lock_guard<std::mutex> lk(m);
        ++x.pings;
        if (!p.hasNav) ++x.noNav;
        x.simulated = x.simulated || p.simulated;
        if (!e.samples.empty()) {
          sonar::EchoRoutePoint rp;
          rp.tUs = e.tUs;
          rp.lat = e.lat;
          rp.lon = e.lon;
          rp.headingRad = e.headingRad;
          sonar::EchoSwathOf(e.chan, e.upperM, e.lowerM, rp.portM, rp.starboardM);
          const bool nav = e.navOk;
          const uint8_t chan = e.chan;
          if (x.echo.Push(std::move(e)) && nav) {
            if (x.route.empty() || chan != x.routeChan) x.route.clear();  // une voie par connexion
            x.routeChan = chan;
            x.route.push_back(rp);
          }
          // pings oubliés de l'échogramme (mémoire) : retirés de la route
          const sonar::LiveEchoPing* oldest = x.echo.Nearest(x.routeChan, std::numeric_limits<int64_t>::min());
          if (!oldest) {
            x.route.clear();
          } else if (!x.route.empty() && x.route.front().tUs < oldest->tUs) {
            const int64_t t0 = oldest->tUs;
            x.route.erase(x.route.begin(), std::lower_bound(x.route.begin(), x.route.end(), t0,
                                                            [](const sonar::EchoRoutePoint& a, int64_t t) {
                                                              return a.tUs < t;
                                                            }));
          }
        }
      }
      if (p.side && p.hasNav) place(x, p);
    }
    for (auto& xp : src) {
      if (!xp || !xp->mosaic) continue;
      Src& x = *xp;
      if (final) x.mosaic->finish();
      SonarLiveSend h;
      double zipMax = 0;
      std::string e;
      const int r = x.mosaic->send(final, k, h, zipMax, e);
      std::lock_guard<std::mutex> lk(m);
      x.mosaicStats = x.mosaic->live().Stats();
      if (r > 0) ++x.sends;
      if (r < 0 && err.empty()) err = x.name + " : " + e;
    }
  }

  void run() {
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(m);
        if (cv.wait_for(lk, std::chrono::nanoseconds(s.tickNs), [&] { return stopFlag; })) return;
      }
      tick(false, sink);
    }
  }

  void join() {
    {
      std::lock_guard<std::mutex> lk(m);
      stopFlag = true;
    }
    cv.notify_all();
    if (th.joinable()) th.join();
  }
};

OpenSonar::OpenSonar(process::DirectRecipe& recipe, std::function<int64_t()> clock, LiveProductSink sink)
    : d_(std::make_unique<Impl>(recipe, std::move(clock), std::move(sink))) {}

OpenSonar::~OpenSonar() { stop(); }

bool OpenSonar::start(const OpenSonarSetup& s) {
  Impl& d = *d_;
  if (d.th.joinable()) return false;
  d.s = s;
  d.src.clear();
  for (const auto& x : s.sources) {
    bool omni = false;
    if (!IsPingSource(x, omni)) {
      d.src.push_back(nullptr);
      continue;
    }
    auto p = std::make_unique<Impl::Src>(s.echoBytes);
    p->name = x.name;
    p->omniscan = omni;
    p->simulated = s.simulated;
    d.src.push_back(std::move(p));
  }
  d.th = std::thread([&d] { d.run(); });
  return true;
}

void OpenSonar::stop() { d_->join(); }

void OpenSonar::finish(const LiveProductSink& sink) {
  Impl& d = *d_;
  d.join();
  if (d.finished || d.src.empty()) return;
  d.finished = true;
  d.tick(true, sink);
}

std::vector<OpenSonarSource> OpenSonar::sources() const {
  std::lock_guard<std::mutex> lk(d_->m);
  std::vector<OpenSonarSource> v;
  for (const auto& p : d_->src) {
    if (!p) continue;
    OpenSonarSource o;
    o.name = p->name;
    o.omniscan = p->omniscan;
    o.simulated = p->simulated;
    o.channels = p->echo.Channels();
    o.pings = p->pings;
    o.noNav = p->noNav;
    o.dropped = p->echo.Dropped();
    o.productId = p->productId;
    o.mosaic = p->mosaicStats;
    o.sends = p->sends;
    v.push_back(std::move(o));
  }
  return v;
}

bool OpenSonar::render(const std::string& connection, const sonar::EchogramRequest& rq, sonar::EchogramImage& out,
                       std::string& err) const {
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src)
    if (p && p->name == connection) return p->echo.Render(rq, out, err);
  err = bathycore::util::Format(Tr("journal inconnu : {0}"), {connection});
  return false;
}

bool OpenSonar::nearest(const std::string& connection, uint8_t chan, int64_t tUs, sonar::LiveEchoPing& out) const {
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src)
    if (p && p->name == connection) {
      const sonar::LiveEchoPing* e = p->echo.Nearest(chan, tUs);
      if (!e) return false;
      out = *e;
      return true;
    }
  return false;
}

std::vector<sonar::LiveEchoPing> OpenSonar::around(const std::string& connection, uint8_t chan, int64_t tUs,
                                                   size_t half) const {
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src)
    if (p && p->name == connection) return p->echo.Around(chan, tUs, half);
  return {};
}

bool OpenSonar::range(const std::string& connection, uint8_t chan, int64_t t0Us, int64_t t1Us, double& topM,
                      double& bottomM) const {
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src)
    if (p && p->name == connection) return p->echo.Range(chan, t0Us, t1Us, topM, bottomM);
  return false;
}

std::vector<OpenSonarHit> OpenSonar::nearestAt(double lat, double lon, double maxM) const {
  std::vector<OpenSonarHit> v;
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src) {
    if (!p || p->route.empty()) continue;
    for (const bool sw : {false, true}) {
      double dist = 0;
      const long long k = sw ? sonar::EchoSwathPosition(p->route, lat, lon, dist)
                             : sonar::EchoNearestPosition(p->route, lat, lon, maxM, dist);
      if (k < 0) continue;
      OpenSonarHit h;
      h.connection = p->name;
      h.chan = p->routeChan;
      h.tUs = p->route[static_cast<size_t>(k)].tUs;
      h.distM = dist;
      h.swath = sw;
      v.push_back(std::move(h));
    }
  }
  return v;
}

std::vector<OpenSonarHit> OpenSonar::passesAt(double lat, double lon) const {
  std::vector<OpenSonarHit> v;
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& p : d_->src) {
    if (!p) continue;
    for (const auto& x : sonar::EchoSwathPasses(p->route, lat, lon)) {
      OpenSonarHit h;
      h.connection = p->name;
      h.chan = p->routeChan;
      h.tUs = p->route[x.index].tUs;
      h.distM = x.distM;
      h.swath = true;
      h.acrossM = x.acrossM;
      v.push_back(std::move(h));
    }
  }
  return v;
}

std::string OpenSonar::session() const { return d_->s.session; }

std::string OpenSonar::error() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->err;
}

}  // namespace hb::service
