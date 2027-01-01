// OpenBathy - BathyView : lecture d'un journal de HydroBridge (.hbj) pour l'import (consigne T07b, A-VALIDER Q30, Q32)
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

#include "HbjCloud.h"

#include <algorithm>
#include <cmath>

#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Uuid.h"
#include "Lang.h"
#include "LiveGrid.h"
#include "PointCloud.h"

namespace pd {

namespace {

constexpr size_t kBlock = 65536;  // sondes lues à la fois

// Parcourt les sondes des journaux (même session que le premier) ; `each` reçoit chaque sonde
bool ForEach(const std::string& first, std::vector<std::string>& files, std::string& session, bool& simulated,
             bool& zrefDatum, uint64_t& records, const std::function<void(const bathycore::model::Sounding&)>& each,
             std::string& err, const std::function<void(float)>& progress, const std::atomic<bool>* cancel) {
  using bathycore::model::HbjReader;
  files = bathycore::model::HbjWithFollowers(first);
  // nombre total d'abord (avancement)
  std::vector<uint64_t> counts;
  uint64_t total = 0;
  for (size_t f = 0; f < files.size(); ++f) {
    HbjReader r;
    if (!r.open(files[f], err)) return false;
    bathycore::util::Uuid u;
    u.bytes = r.header().session;
    if (f == 0) {
      session = u.str();
      zrefDatum = r.header().zrefDatum;
    } else if (u.str() != session || r.header().zrefDatum != zrefDatum) {
      files.resize(f);  // suivant d'une autre session (nom réutilisé) : ignoré
      break;
    }
    simulated = simulated || r.header().simulated;
    counts.push_back(r.count());
    total += r.count();
  }
  records = total;
  uint64_t done = 0;
  std::vector<bathycore::model::Sounding> buf;
  for (size_t f = 0; f < files.size(); ++f) {
    HbjReader r;
    if (!r.open(files[f], err)) return false;
    for (uint64_t i = 0; i < counts[f]; i += kBlock) {
      if (cancel && *cancel) {
        err = "Annulé";
        return false;
      }
      const size_t n = static_cast<size_t>(std::min<uint64_t>(kBlock, counts[f] - i));
      if (!r.read(i, n, buf, err)) return false;
      for (const auto& s : buf) each(s);
      done += buf.size();
      if (progress && total) progress(static_cast<float>(static_cast<double>(done) / static_cast<double>(total)));
    }
  }
  return true;
}

bool Finite(const bathycore::model::Sounding& s) {
  return std::isfinite(s.lat) && std::isfinite(s.lon) && std::isfinite(s.z) && s.lat >= -90 && s.lat <= 90 &&
         s.lon >= -180 && s.lon <= 360;
}

}  // namespace

bool KeepHbjState(int state, bool doubtful) { return state == 0 || (state == 1 && doubtful); }

bool ScanHbj(const std::string& first, bool doubtful, HbjInfo& info, std::string& err,
             const std::function<void(float)>& progress, const std::atomic<bool>* cancel) {
  using bathycore::model::HbjReader;
  info = HbjInfo();
  bool any = false;
  auto each = [&](const bathycore::model::Sounding& s) {
    if (s.simulated) info.simulated = true;
    if (!any || s.t_us < info.tMinUs) info.tMinUs = s.t_us;
    if (!any || s.t_us > info.tMaxUs) info.tMaxUs = s.t_us;
    any = true;
    if (!KeepHbjState(static_cast<int>(s.state), doubtful) || !Finite(s)) return;
    ++info.kept;
    const int64_t m = LiveTideSteps::MinuteOf(s.t_us);
    const double lon = s.lon > 180 ? s.lon - 360 : s.lon;
    info.box[0] = std::min(info.box[0], lon);
    info.box[1] = std::max(info.box[1], lon);
    info.box[2] = std::min(info.box[2], s.lat);
    info.box[3] = std::max(info.box[3], s.lat);
    info.minutes.emplace(m, std::make_pair(lon, s.lat));
    info.minutes.emplace(m + 1, std::make_pair(lon, s.lat));
  };
  if (!ForEach(first, info.files, info.session, info.simulated, info.zrefDatum, info.records, each, err, progress, cancel))
    return false;
  for (const std::string& f : info.files) {
    HbjReader r;
    bathycore::util::Json j;
    std::string e;
    if (!r.open(f, e) || !bathycore::util::Json::Parse(r.header().json, j, e)) continue;  // facultatif
    for (const auto& st : j["streams"].items()) {
      const std::string s = st["sensor"].str();
      if (!s.empty() && std::find(info.sensors.begin(), info.sensors.end(), s) == info.sensors.end()) info.sensors.push_back(s);
    }
  }
  return true;
}

bool LoadHbj(const std::string& first, bool doubtful, const LiveTideSteps* tide, PointCloud& pc, std::string& err,
             const std::function<void(float)>& progress, const std::atomic<bool>* cancel) {
  pc.clear();
  std::vector<std::string> files;
  std::string session;
  bool simulated = false, zrefDatum = false;
  uint64_t records = 0;
  long long miss = 0;
  int64_t t0 = 0, t1 = 0;
  float cmin = 1e30f, cmax = -1e30f;
  auto each = [&](const bathycore::model::Sounding& s) {
    if (!KeepHbjState(static_cast<int>(s.state), doubtful) || !Finite(s)) return;
    double z = s.z;
    if (tide && !zrefDatum) {  // sous la surface → sous le zéro des cartes
      double h = 0;
      if (!tide->at(s.t_us, h)) {
        ++miss;
        return;
      }
      z -= h;
      cmin = std::min(cmin, static_cast<float>(-h));
      cmax = std::max(cmax, static_cast<float>(-h));
    }
    if (pc.empty() || s.t_us < t0) t0 = s.t_us;
    if (pc.empty() || s.t_us > t1) t1 = s.t_us;
    pc.add(s.lon > 180 ? s.lon - 360 : s.lon, s.lat, static_cast<float>(z));
  };
  if (!ForEach(first, files, session, simulated, zrefDatum, records, each, err, progress, cancel)) return false;
  pc.waterMiss = miss;
  pc.waterNoTime = 0;
  pc.waterApplied = tide && !zrefDatum && !pc.empty();
  pc.waterCorrMin = pc.waterApplied ? cmin : 0;
  pc.waterCorrMax = pc.waterApplied ? cmax : 0;
  if (pc.empty()) {
    err = miss ? pd::tr("Aucune sonde du journal n'a de hauteur de marée")
               : pd::tr("Aucune sonde retenue dans le journal (valides, ou douteuses si la case est cochée)");
    return false;
  }
  // secondes UTC (arrondi vers le bas, dates avant 1970 comprises)
  auto sec = [](int64_t us) { return static_cast<long long>(us >= 0 ? us / 1000000 : -((-us + 999999) / 1000000)); };
  pc.tMin = sec(t0);
  pc.tMax = sec(t1);
  pc.computeBounds();
  return true;
}

}  // namespace pd
