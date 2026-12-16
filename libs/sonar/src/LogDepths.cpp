// OpenBathy - libs/sonar : profondeurs d'un journal sonar Lowrance / Simrad / B&G (.sl2, .sl3)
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

// Repris de BathyView core/Tracks.cpp (T14a) ; lecture par le lecteur unique SonarLog (T14b), calcul inchangé.
#include "bathycore/sonar/LogDepths.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;

namespace {
struct RawPing {
  int32_t e, n;
  uint8_t posCode;
  float depthFt;
  int32_t ms;
};
}  // namespace

bool ReadSonarLogSamples(const std::string& path, std::vector<TrackSample>& out, TrackInfo& info,
                         std::string& err, const ProgressFn& progress,
                         const std::atomic<bool>* cancel) {
  info = TrackInfo();
  SonarLog log;
  if (!log.Open(path, err)) return false;
  const long long total = log.FileSize();
  info.kind = log.Kind();
  std::map<int, std::vector<RawPing>> byChan;  // canaux candidats
  long long t0 = 0;
  long long frames = 0;
  bool stop = false;
  SonarFrame fr;
  while (log.Next(fr)) {  // une dernière trame coupée compte encore (entête lisible)
    const int ch = fr.channel;
    if (frames == 0) t0 = fr.date;
    ++frames;
    if (ch == 0 || ch == 1 || ch == 2) byChan[ch].push_back(RawPing{fr.east, fr.north, fr.posCode, fr.depthFt, fr.timeMs});
    if ((frames & 4095) == 0) {
      if (progress && total > 0) progress((float)log.Position() / (float)total);
      if (cancel && *cancel) { stop = true; break; }
    }
  }
  log.Close();
  info.records = frames;
  if (stop) { err = "Annulé"; return false; }
  if (!frames) { err = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)"); return false; }
  const std::vector<RawPing>* pings = nullptr;
  for (int ch : {0, 2, 1}) {
    auto it = byChan.find(ch);
    if (it != byChan.end() && !it->second.empty()) { pings = &it->second; info.channel = ch; break; }
  }
  if (!pings) { err = Tr("Journal sonar sans canal de profondeur (primaire, DownScan, secondaire)"); return false; }
  info.pings = (long long)pings->size();
  // pings d'une même position GPS (récepteur à 1–10 Hz, sondeur à 10–20 Hz) :
  // médiane des profondeurs valides, heure du milieu
  std::vector<float> d;
  const auto& P = *pings;
  for (size_t i = 0; i < P.size();) {
    size_t j = i;
    d.clear();
    while (j < P.size() && P[j].e == P[i].e && P[j].n == P[i].n) {
      const float v = P[j].depthFt;
      if (std::isfinite(v) && v > 0.f && v < 40000.f) d.push_back(v);
      else ++info.noDepth;
      ++j;
    }
    if (!d.empty() && !(P[i].e == 0 && P[i].n == 0)) {
      std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
      TrackSample t;
      t.lon = PositionLon(P[i].posCode, P[i].e);
      t.lat = PositionLat(P[i].posCode, P[i].n);
      t.depth = (float)(d[d.size() / 2] * 0.3048);
      t.hasT = t0 > 0;
      t.t = t.hasT ? t0 + (long long)std::llround(P[(i + j - 1) / 2].ms / 1000.0) : 0;
      out.push_back(t);
    }
    i = j;
  }
  return true;
}

}  // namespace bathycore::sonar
