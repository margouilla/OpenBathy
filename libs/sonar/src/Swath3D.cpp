// OpenBathy - libs/sonar : sondes 3D (fauchée) des journaux .sl3 de StructureScan 3D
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

#include "bathycore/sonar/Swath3D.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "SideScanCore.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;

namespace {

constexpr size_t kFrameHeader = 168;   // entête de trame de la version 1
constexpr size_t kBlockHeader = 76;    // entête des blocs
constexpr double kCentreTan = 0.1;     // calage : sondes à moins de 6° de la verticale
constexpr size_t kCentreMin = 10;      // trames nécessaires au calage
constexpr long long kLookFrames = 5000;  // HasSwath3D : trames regardées

uint32_t U32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
float F32(const uint8_t* p) {
  const uint32_t u = U32(p);
  float v;
  std::memcpy(&v, &u, 4);
  return v;
}

void ReadBlock(const uint8_t* p, size_t n, std::vector<SwathPoint>& out) {
  out.clear();
  for (size_t i = 0; i + 8 <= n; i += 8) {
    const float x = F32(p + i), z = F32(p + i + 4);
    if (!(std::isfinite(x) && std::isfinite(z) && x >= 0.f && x < 10000.f && z > 0.f && z < 10000.f)) continue;
    out.push_back({(float)(x * detail::kFt), (float)(z * detail::kFt)});
  }
}

double Median(std::vector<double>& v) {
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

struct Frame {
  int32_t ms = 0;
  int64_t us = 0;
  double depthM = 0;               // profondeur du sondeur ; 0 : inconnue
  std::vector<SwathPoint> side[2];  // 0 tribord, 1 bâbord ; angle de montage appliqué, `across` positif vers tribord
};

}  // namespace

bool DecodeSwath3D(const uint8_t* body, size_t n, std::vector<SwathPoint>& block1, std::vector<SwathPoint>& block2) {
  block1.clear();
  block2.clear();
  if (!body || n < kBlockHeader) return false;
  const uint64_t head = U32(body), a = U32(body + 4), b = U32(body + 8), c = U32(body + 12);
  if (head != kBlockHeader || a % 8 || b % 8 || head + a + b + c > n) return false;
  ReadBlock(body + head, (size_t)a, block1);
  ReadBlock(body + head + a, (size_t)b, block2);
  return true;
}

bool HasSwath3D(const std::string& path) {
  SonarLog log;
  std::string err;
  if (!log.Open(path, err) || log.Format() != kFormatSl3) return false;
  SonarFrame fr;
  for (long long k = 0; k < kLookFrames && log.Next(fr); ++k)
    if (fr.channel == kSwath3DChannel) return true;
  return false;
}

bool ReadSwath3D(const std::string& path, const Swath3DOptions& o, std::vector<TrackSample>& out, Swath3DInfo& info,
                 std::string& err, const ProgressFn& progress, const std::atomic<bool>* cancel) {
  info = Swath3DInfo();
  SonarLog log;
  if (!log.Open(path, err)) return false;
  if (log.Format() != kFormatSl3 || log.Version() != 1) {
    err = Tr("Sondes 3D : seuls les journaux .sl3 de version 1 sont lus");
    return false;
  }
  const double maxTan = std::tan(std::min(kSwath3DMaxAngleDeg, std::max(5.0, o.maxAngleDeg)) * M_PI / 180);
  const double cm = std::cos(o.mountDeg * M_PI / 180), sm = std::sin(o.mountDeg * M_PI / 180);
  const long long total = log.FileSize();
  std::vector<Frame> frames;
  std::vector<SwathPoint> block[2];
  SonarFrame fr;
  long long count = 0;
  while (log.Next(fr)) {
    if ((++count & 1023) == 0) {
      if (progress && total > 0) progress(0.9f * (float)log.Position() / (float)total);
      if (cancel && *cancel) { err = "Annulé"; return false; }
    }
    if (fr.channel != kSwath3DChannel || fr.truncated) continue;
    ++info.frames;
    const size_t n = fr.size > kFrameHeader ? fr.size - kFrameHeader : 0;
    if (!n || !DecodeSwath3D(log.Bytes(fr.pos + (long long)kFrameHeader, n), n, block[0], block[1])) {
      ++info.badFrames;
      continue;
    }
    Frame f;
    f.ms = fr.timeMs;
    f.us = log.StartDate() != 0 ? (int64_t)log.UtcUs(fr) : (int64_t)fr.timeMs * 1000;
    f.depthM = std::isfinite(fr.depthFt) && fr.depthFt > 0.f && fr.depthFt < 3000.f ? fr.depthFt * detail::kFt : 0;
    for (int b = 0; b < 2; ++b) {
      const int side = o.swapSides ? 1 - b : b;
      info.points += (long long)block[b].size();
      for (const SwathPoint& p : block[b]) {
        if (p.across > maxTan * p.depth) { ++info.beyond; continue; }  // angle vu par l'appareil
        const double x = side == 0 ? p.across : -p.across;
        const double z = p.depth * cm + x * sm;
        if (z > 0) f.side[side].push_back({(float)(x * cm - p.depth * sm), (float)z});
      }
    }
    frames.push_back(std::move(f));
  }
  if (!info.frames) { err = Tr("Journal sans sondes 3D (voie StructureScan 3D absente)"); return false; }
  // heure fausse de la première trame (vue sur un journal réel) : plus tardive que la suivante
  if (frames.size() > 1 && (int64_t)frames[0].ms > (int64_t)frames[1].ms + 1000) {
    frames.erase(frames.begin());
    ++info.badFrames;
  }

  if (o.centre) {
    std::vector<double> gap, near;
    for (const Frame& f : frames) {
      if (f.depthM <= 0) continue;
      near.clear();
      for (const auto& s : f.side)
        for (const SwathPoint& p : s)
          if (std::fabs(p.across) <= kCentreTan * p.depth) near.push_back(p.depth);
      if (!near.empty()) gap.push_back(f.depthM - Median(near));
    }
    if (gap.size() >= kCentreMin) {
      info.centred = true;
      info.centreM = Median(gap);
    }
  }

  LogNavigation nav;
  if (!nav.Build(path, true, err)) return false;
  const bool dated = log.StartDate() != 0;
  for (const Frame& f : frames) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    NavState st;
    if (!nav.At(f.us, st) || !std::isfinite(st.headingRad)) { ++info.noNav; continue; }
    const double c = std::cos(st.headingRad), s = std::sin(st.headingRad);
    const double kx = detail::kDegM * std::cos(st.lat * M_PI / 180);
    TrackSample t;
    t.hasT = dated;
    t.t = dated ? (long long)log.StartDate() + std::llround(f.ms / 1000.0) : 0;
    for (const auto& side : f.side)
      for (const SwathPoint& p : side) {
        const double z = p.depth + info.centreM, stbd = p.across + o.offsetStbd;
        if (z <= 0) continue;
        t.lon = st.lon + (o.offsetFwd * s + stbd * c) / kx;
        t.lat = st.lat + (o.offsetFwd * c - stbd * s) / detail::kDegM;
        t.depth = (float)z;
        out.push_back(t);
        ++info.kept;
      }
  }
  if (!info.kept) { err = Tr("Sondes 3D : aucune sonde placée (position ou cap absent)"); return false; }
  if (progress) progress(1.f);
  return true;
}

}  // namespace bathycore::sonar
