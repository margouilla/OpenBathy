// OpenBathy - libs/sonar : tuiles Web Mercator d'une mosaïque qui se construit (mosaïque en direct, T19b)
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

#include "bathycore/sonar/LiveTiles.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "bathycore/geo/WebMerc.h"

namespace bathycore::sonar {

bool MosaicGridOf(const SideScanMosaic& m, const MosaicExtent& e, MosaicGrid& g) {
  g = MosaicGrid();
  if (!e.any || !(m.pixel > 0) || e.i0 > e.i1 || e.j0 > e.j1) return false;
  MosaicGridSteps(m, g.dLon, g.dLat);
  g.lonWest = m.lon0 + (double)e.i0 * g.dLon;        // comme MosaicRegionToRaster
  g.latNorth = m.lat0 + (double)(e.j1 + 1) * g.dLat;
  g.width = (int)(e.i1 - e.i0 + 1);
  g.height = (int)(e.j1 - e.j0 + 1);
  g.level = geo::GroundOf(g.latNorth, g.dLon, g.dLat, g.height).level;
  return true;
}

namespace {

long long BlockOf(long long i) { return i >= 0 ? i / SideScanMosaic::kB : -((-i - 1) / SideScanMosaic::kB) - 1; }

void Extend(MosaicExtent& e, long long i, long long j) {
  if (!e.any) {
    e.any = true;
    e.i0 = e.i1 = i;
    e.j0 = e.j1 = j;
    return;
  }
  e.i0 = std::min(e.i0, i); e.i1 = std::max(e.i1, i);
  e.j0 = std::min(e.j0, j); e.j1 = std::max(e.j1, j);
}

}  // namespace

size_t MosaicBlockTiles(const SideScanMosaic& m, const SideScanInfo& stretch, int z, const std::vector<int64_t>& blocks,
                        std::vector<geo::Tile8>& out, MosaicExtent* filled) {
  out.clear();
  if (!(m.pixel > 0) || z < 0 || z > 30) return 0;
  double dLon = 0, dLat = 0;
  MosaicGridSteps(m, dLon, dLat);
  const double n = std::ldexp(1.0, z);
  const long long tmax = (long long)n - 1;
  // tuiles touchées : emprise de chaque bloc, un pixel de marge
  std::set<std::pair<long long, long long>> want;  // (y, x) : rangée puis colonne
  for (int64_t key : blocks) {
    const long long bi = (key >> 32) - (1LL << 30), bj = (key & 0xffffffffLL) - (1LL << 30);
    const long long i0 = bi * SideScanMosaic::kB - 1, i1 = bi * SideScanMosaic::kB + SideScanMosaic::kB;
    const long long j0 = bj * SideScanMosaic::kB - 1, j1 = bj * SideScanMosaic::kB + SideScanMosaic::kB;
    const double lonW = m.lon0 + (double)i0 * dLon, lonE = m.lon0 + (double)(i1 + 1) * dLon;
    const double latS = m.lat0 + (double)j0 * dLat, latN = m.lat0 + (double)(j1 + 1) * dLat;
    double gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0;
    geo::LonLatToPixel(z, lonW, latN, gx0, gy0);
    geo::LonLatToPixel(z, lonE, latS, gx1, gy1);
    const long long x0 = std::max(0LL, (long long)std::floor(gx0 / geo::kTileSize));
    const long long x1 = std::min(tmax, (long long)std::floor(gx1 / geo::kTileSize));
    const long long y0 = std::max(0LL, (long long)std::floor(gy0 / geo::kTileSize));
    const long long y1 = std::min(tmax, (long long)std::floor(gy1 / geo::kTileSize));
    for (long long y = y0; y <= y1; ++y)
      for (long long x = x0; x <= x1; ++x) want.insert({y, x});
  }
  std::vector<geo::Tile8> tiles;
  geo::GeoRaster8 r;
  for (const auto& yx : want) {
    const int x = (int)yx.second, y = (int)yx.first;
    double w = 0, e = 0, s = 0, nn = 0;
    geo::TileBounds(z, x, y, w, e, s, nn);
    // pixels dont le centre peut tomber dans la tuile, deux de marge (centre du pixel i : lon0 + (i + 0,5)·dLon)
    const long long i0 = (long long)std::floor((w - m.lon0) / dLon - 0.5) - 2;
    const long long i1 = (long long)std::ceil((e - m.lon0) / dLon - 0.5) + 2;
    const long long j0 = (long long)std::floor((s - m.lat0) / dLat - 0.5) - 2;
    const long long j1 = (long long)std::ceil((nn - m.lat0) / dLat - 0.5) + 2;
    // blocs de ce rectangle : tuile vide si aucun
    bool any = false;
    for (long long bj = BlockOf(j0); bj <= BlockOf(j1) && !any; ++bj)
      for (long long bi = BlockOf(i0); bi <= BlockOf(i1) && !any; ++bi) any = m.blocks.count(SideScanMosaic::Key(bi, bj)) > 0;
    if (!any || !MosaicRegionToRaster(m, stretch, i0, i1, j0, j1, r)) continue;
    if (!geo::TileRaster8(r, z, tiles)) continue;
    for (auto& t : tiles)
      if (t.x == x && t.y == y) {
        out.push_back(std::move(t));
        break;
      }
    if (filled)
      for (int row = 0; row < r.height; ++row) {
        const uint8_t* line = r.data.data() + (size_t)row * (size_t)r.width;
        for (int c = 0; c < r.width; ++c)
          if (line[c]) Extend(*filled, i0 + c, j1 - row);
      }
  }
  return out.size();
}

}  // namespace bathycore::sonar
