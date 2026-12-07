// PersonalDepth_pi - personal bathymetry plugin for OpenCPN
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

#include "SideScan.h"

#include <cstdio>

#include "Datum.h"
#include "Lang.h"
#include "PointCloud.h"

namespace pd {

bool ImportSideScan(BathyDb& db, const std::string& path, const SideScanOptions& o, DbSource meta,
                    DbPriority prio, std::string& err, const DbProgress& progress,
                    const std::atomic<bool>* cancel, int64_t* newId, SideScanInfo* infoOut) {
  if (db.kind() != DbKind::Imagery) { err = "ImportSideScan : base de bathymétrie"; return false; }
  SideScanMosaic m;
  SideScanInfo info;
  auto sub = [&](float f, const std::string& s) { if (progress) progress(0.6f * f, s); };
  if (!BuildSideScanMosaic(path, o, m, info, err, sub, cancel)) return false;
  meta.res = info.pixel;
  meta.gridStepX = meta.gridStepY = info.pixel;
  meta.vunit = pd::tr("niveau");
  meta.vlo = info.lo;
  meta.vhi = info.hi;
  meta.crs = "WGS84";
  meta.datum = (int)Datum::Free;
  {
    char b[320];
    std::snprintf(b, sizeof b,
                  pd::tr("sonar latéral %s : %lld pings, portée ±%.0f m, route %.2f km, pixel %.2f m%s%s"),
                  info.kind.c_str(), info.used, info.rangeM, info.lengthKm, info.pixel,
                  info.pixelWidened ? pd::tr(" (élargi : levé étendu)") : "",
                  o.equalize ? pd::tr(", égalisé") : "");
    meta.info = b;
    if (info.offsetFwd != 0 || info.offsetStbd != 0) {
      std::snprintf(b, sizeof b, pd::tr(" ; sonde à %+.1f m vers l'avant, %+.1f m vers tribord de l'antenne (%s)"),
                    info.offsetFwd, info.offsetStbd, info.offsetAuto ? pd::tr("estimé") : pd::tr("saisi"));
      meta.info += b;
    } else if (o.autoOffset) {
      meta.info += pd::tr(" ; décalage sonde / antenne non estimé (pas de lignes en sens opposés au fond reconnaissable)");
    }
  }
  const size_t kBlock = (size_t)1 << 21;
  BathyDb::CloudFeed feed = [&](const BathyDb::CloudSink& sink, std::string&) {
    PointCloud block;
    block.reserve(kBlock);
    long long done = 0;
    bool ok = true;
    m.forEach([&](double lon, double lat, float v) {
      if (!ok) return;
      block.add(lon, lat, v);
      ++done;
      if (block.size() >= kBlock) {
        block.computeBounds();
        if (!sink(block, (float)done / (float)info.pixels)) ok = false;
        block.clear();
      }
    });
    if (ok && !block.empty()) {
      block.computeBounds();
      ok = sink(block, 1.f);
    }
    return ok;
  };
  auto sub2 = [&](float f, const std::string& s) { if (progress) progress(0.6f + 0.4f * f, s); };
  if (!db.importCloudStream(feed, 0.5 * (info.latMin + info.latMax), meta, true, prio, err, sub2, cancel, newId))
    return false;
  if (infoOut) *infoOut = info;
  return true;
}

}  // namespace pd
