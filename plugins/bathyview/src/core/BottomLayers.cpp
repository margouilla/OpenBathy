// OpenBathy - BathyView : couches d'attributs de fond (intensité, dureté) tirées des sondes (tâche T14f)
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

#include "BottomLayers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <utility>

#include "bathycore/geo/RasterTiles.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Uuid.h"
#include "HbjCloud.h"
#include "Lang.h"
#include "LiveGrid.h"

namespace pd {

namespace {

constexpr double kDegM = 111194.92664;  // mètres par degré (comme libs/sonar)

std::string ParamOf(const std::string& p, const std::string& key) {
  size_t k = 0;
  while (k < p.size()) {
    size_t e = p.find('\n', k);
    if (e == std::string::npos) e = p.size();
    if (p.compare(k, key.size() + 1, key + "=") == 0) return p.substr(k + key.size() + 1, e - k - key.size() - 1);
    k = e + 1;
  }
  return std::string();
}

}  // namespace

const char* BottomAttrKey(BottomAttr a) { return a == BottomAttr::kIntensity ? "bi" : "e1"; }

const char* BottomAttrTitle(BottomAttr a) {
  return a == BottomAttr::kIntensity ? "Intensité du fond" : "Dureté du fond";
}

float BottomAttrValue(BottomAttr a, float bi, float e1) {
  if (a == BottomAttr::kIntensity) return std::isfinite(bi) ? bi : NAN;
  return (std::isfinite(e1) && e1 > 0) ? 10.0f * std::log10(e1) : NAN;
}

bool GridBottomLayer(const std::vector<BottomSample>& s, double cellM, BottomGrid& g, std::string& err) {
  g = BottomGrid();
  if (s.empty() || !(cellM > 0)) {
    err = tr("aucune sonde avec attribut de fond");
    return false;
  }
  double lat0 = 0, lon0 = s.front().lon;
  for (const auto& x : s) lat0 += x.lat;
  lat0 /= double(s.size());
  const double kx = kDegM * std::cos(lat0 * M_PI / 180.0);
  // mailles de cellM m autour du premier point (est, nord) : somme et nombre
  std::map<std::pair<int64_t, int64_t>, std::pair<double, int>> acc;
  for (const auto& x : s) {
    if (!std::isfinite(x.v)) continue;
    double dl = x.lon - lon0;
    if (dl > 180) dl -= 360;
    if (dl < -180) dl += 360;
    const int64_t ix = (int64_t)std::floor(dl * kx / cellM), iy = (int64_t)std::floor((x.lat - lat0) * kDegM / cellM);
    auto& a = acc[{ix, iy}];
    a.first += x.v;
    ++a.second;
  }
  if (acc.empty()) {
    err = tr("aucune sonde avec attribut de fond");
    return false;
  }
  std::vector<float> vals;
  vals.reserve(acc.size());
  g.pc.reserve(acc.size());
  for (const auto& kv : acc) {
    const float v = (float)(kv.second.first / kv.second.second);
    double lon = lon0 + (double(kv.first.first) + 0.5) * cellM / kx;
    if (lon > 180) lon -= 360;
    if (lon < -180) lon += 360;
    g.pc.add(lon, lat0 + (double(kv.first.second) + 0.5) * cellM / kDegM, v);
    vals.push_back(v);
  }
  g.pc.computeBounds();
  std::sort(vals.begin(), vals.end());
  bathycore::geo::Stretch2to98(vals, g.lo, g.hi);
  g.stepX = g.stepY = cellM;
  g.midLat = lat0;
  g.cells = acc.size();
  return true;
}

std::string BottomLayerName(const std::string& prefix, const BottomLayer& L) {
  std::string n = SessionSourceName(prefix, L.t0 > 0 ? L.t0 : 0, false, false);
  std::string t = tr(BottomAttrTitle(L.attr));
  if (!t.empty()) t[0] = (char)std::tolower((unsigned char)t[0]);  // titres ASCII en tête (« I », « D »)
  n += " " + t;
  if (L.sensor.rfind("Sondeur ", 0) == 0) n += std::string(" ") + tr("Sondeur") + L.sensor.substr(7);  // nom écrit en français
  else if (!L.sensor.empty()) n += " " + L.sensor;
  if (L.fkhz > 0) n += " " + std::to_string(L.fkhz) + " kHz";
  if (L.simulated) n += " SIMULATION";
  return n;
}

std::string BottomLayerParams(bool live, const BottomLayer& L) {
  return std::string(live ? "live=1\n" : "hbj=1\n") + "session=" + L.session + "\nbottom=" + BottomAttrKey(L.attr) +
         "\nstream=" + std::to_string(L.stream) + "\nchan=" + std::to_string(L.chan) + "\nf_khz=" +
         std::to_string(L.fkhz) + "\nsensor=" + L.sensor + "\nsimulated=" + (L.simulated ? "1" : "0") + "\n";
}

std::string BottomLayerInfo(const BottomLayer& L, const BottomGrid& g) {
  char b[768];
  std::snprintf(b, sizeof b,
                tr("%s (%s) de la session HydroBridge %s, flux %d %s ; moyenne de %zu sondes par mailles de %.1f m "
                   "(%zu mailles), affichage %.2f – %.2f dB ; valeurs relatives, à comparer pour un même sondeur et "
                   "une même voie"),
                tr(BottomAttrTitle(L.attr)), L.attr == BottomAttr::kIntensity ? "bi" : "10·log10 e1",
                L.session.c_str(), L.stream, L.sensor.c_str(), L.samples.size(), g.stepX, g.cells, g.lo, g.hi);
  return b;
}

bool IsBottomLayerSource(const DbSource& d, int* stream, std::string* attr) {
  const std::string a = ParamOf(d.params, "bottom");
  if (a.empty()) return false;
  if (attr) *attr = a;
  if (stream) *stream = std::atoi(ParamOf(d.params, "stream").c_str());
  return true;
}

bool StoreBottomLayer(BathyDb& db, const BottomLayer& L, DbSource meta, int64_t replaceId, DbPriority prio,
                      std::string& err, int64_t* newId) {
  if (db.kind() != DbKind::Imagery) {
    err = "StoreBottomLayer : base de bathymétrie";
    return false;
  }
  BottomGrid g;
  if (!GridBottomLayer(L.samples, kBottomCellM, g, err)) return false;
  if (replaceId) {  // couche recalculée en entier : la précédente d'abord
    bool had = false;
    for (const auto& d : db.sources()) had = had || d.id == replaceId;
    if (had && !db.removeSources({replaceId}, prio, err)) return false;
  }
  meta.res = kBottomCellM;
  meta.gridStepX = g.stepX;
  meta.gridStepY = g.stepY;
  meta.vunit = "dB";
  meta.vlo = g.lo;
  meta.vhi = g.hi;
  meta.crs = "WGS84";
  meta.level = 0;  // niveau tiré de la maille
  meta.info = BottomLayerInfo(L, g);
  if (meta.date.empty() && L.t0 > 0) meta.date = LiveSourceDate(L.t0);
  return db.importCloud(g.pc, meta, true, prio, err, nullptr, nullptr, newId);
}

bool LoadHbjBottomLayers(const std::string& first, bool doubtful, std::vector<BottomLayer>& out, std::string& err) {
  using bathycore::model::HbjReader;
  out.clear();
  std::map<std::pair<int, int>, size_t> index;  // (flux, attribut) → couche
  const std::vector<std::string> files = bathycore::model::HbjWithFollowers(first);
  std::string session;
  for (size_t f = 0; f < files.size(); ++f) {
    HbjReader r;
    if (!r.open(files[f], err)) return false;
    const auto& h = r.header();
    if (!(h.fieldMask & (bathycore::model::mask::kBi | bathycore::model::mask::kE1))) continue;
    bathycore::util::Uuid u;
    u.bytes = h.session;
    if (f == 0) session = u.str();
    else if (u.str() != session) break;  // suivant d'une autre session : ignoré (comme l'import)
    bathycore::util::Json j;
    std::string perr;
    std::map<int, std::pair<std::string, std::pair<int, int>>> streams;  // flux → capteur, (voie, fréquence)
    if (bathycore::util::Json::Parse(h.json, j, perr))
      for (const auto& st : j["streams"].items())
        streams[(int)st["id"].integer()] = {st["sensor"].str(),
                                            {(int)st["chan"].integer(-1), (int)st["f_khz"].integer(-1)}};
    std::vector<bathycore::model::Sounding> buf;
    for (uint64_t i = 0; i < r.count(); i += 65536) {
      const size_t n = (size_t)std::min<uint64_t>(65536, r.count() - i);
      if (!r.read(i, n, buf, err)) return false;
      for (const auto& s : buf) {
        if (!KeepHbjState((int)s.state, doubtful) || !std::isfinite(s.lat) || !std::isfinite(s.lon)) continue;
        for (BottomAttr a : {BottomAttr::kIntensity, BottomAttr::kHardness}) {
          const float v = BottomAttrValue(a, s.bi, s.e1);
          if (!std::isfinite(v)) continue;
          auto key = std::make_pair((int)s.stream, (int)a);
          auto it = index.find(key);
          if (it == index.end()) {
            BottomLayer L;
            L.session = session;
            L.stream = s.stream;
            L.attr = a;
            auto sd = streams.find(s.stream);
            if (sd != streams.end()) {
              L.sensor = sd->second.first;
              L.chan = sd->second.second.first;
              L.fkhz = sd->second.second.second;
            }
            if (L.chan < 0 && s.chan != bathycore::model::kChanUnknown) L.chan = s.chan;
            if (L.fkhz < 0 && s.f_khz != bathycore::model::kFkhzUnknown) L.fkhz = s.f_khz;
            L.t0 = s.t_us;
            it = index.emplace(key, out.size()).first;
            out.push_back(std::move(L));
          }
          BottomLayer& L = out[it->second];
          L.simulated = L.simulated || s.simulated || h.simulated;
          L.t0 = std::min(L.t0, s.t_us);
          L.samples.push_back({s.lon > 180 ? s.lon - 360 : s.lon, s.lat, v});
        }
      }
    }
  }
  return true;
}

}  // namespace pd
