// OpenBathy - libs/geo : découpage d'une image 8 bits en tuiles Web Mercator (messages `tiles`, tâche T14e)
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

#include "bathycore/geo/RasterTiles.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <unordered_map>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::geo {

namespace {

// Position rangée (comme pd::PointCloud : entier de 1e-7°, relu × 1e-7)
int32_t Quantum(double deg) { return static_cast<int32_t>(std::llround(deg / kPointQuantumDeg)); }
double Dequantum(int32_t q) { return q * kPointQuantumDeg; }

bool Valid(const GeoRaster8& r) {
  return r.width > 0 && r.height > 0 &&
         r.data.size() == static_cast<size_t>(r.width) * static_cast<size_t>(r.height) && r.dLon > 0 &&
         r.dLat > 0 && std::isfinite(r.lonWest) && std::isfinite(r.latNorth);
}

bool Filled(const GeoRaster8& r, uint8_t v) { return v != 0 && !(r.hasNoData && v == r.noData); }

}  // namespace

void GeographicSteps(double dLon, double dLat, double midLat, double& stepX, double& stepY) {
  stepX = dLon * 111320.0 * std::cos(midLat * M_PI / 180.0);
  stepY = dLat * 110574.0;
}

double ImageryResolution(double stepX, double stepY) {
  return std::max(std::min(stepX, stepY), 0.5 * std::max(stepX, stepY));
}

RasterGround GroundOf(double latNorth, double dLon, double dLat, int height) {
  RasterGround g;
  g.midLat = latNorth - 0.5 * height * dLat;  // centre de l'image (comme l'analyse de BathyView)
  GeographicSteps(dLon, dLat, g.midLat, g.stepX, g.stepY);
  g.resM = ImageryResolution(g.stepX, g.stepY);
  g.level = LevelForResolution(g.resM, g.midLat);
  return g;
}

RasterGround GroundOf(const GeoRaster8& r) { return GroundOf(r.latNorth, r.dLon, r.dLat, r.height); }

bool TileRaster8(const GeoRaster8& r, int z, std::vector<Tile8>& out) {
  out.clear();
  if (!Valid(r) || z < 0 || z > 30) return false;
  // pixel global de chaque colonne et de chaque ligne : x ne dépend que de la longitude, y que de la latitude
  // (même calcul que LonLatToPixel point par point)
  const double lon0 = Dequantum(Quantum(r.lonOf(0))), lat0 = Dequantum(Quantum(r.latOf(0)));
  std::vector<int64_t> px(static_cast<size_t>(r.width)), py(static_cast<size_t>(r.height));
  for (int c = 0; c < r.width; ++c) {
    double gx = 0, gy = 0;
    LonLatToPixel(z, Dequantum(Quantum(r.lonOf(c))), lat0, gx, gy);
    px[static_cast<size_t>(c)] = static_cast<int64_t>(std::floor(gx));
  }
  for (int row = 0; row < r.height; ++row) {
    double gx = 0, gy = 0;
    LonLatToPixel(z, lon0, Dequantum(Quantum(r.latOf(row))), gx, gy);
    py[static_cast<size_t>(row)] = static_cast<int64_t>(std::floor(gy));
  }
  std::unordered_map<uint64_t, size_t> index;  // (y << 32 | x) → rang dans `out`
  Tile8* cur = nullptr;
  uint64_t curKey = ~0ULL;
  for (int row = 0; row < r.height; ++row) {
    const int64_t iy = py[static_cast<size_t>(row)];
    const uint8_t* line = r.data.data() + static_cast<size_t>(row) * static_cast<size_t>(r.width);
    for (int c = 0; c < r.width; ++c) {
      const uint8_t v = line[c];
      if (!Filled(r, v)) continue;
      const int64_t ix = px[static_cast<size_t>(c)];
      const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(iy >> 8)) << 32) |
                           static_cast<uint32_t>(ix >> 8);
      if (key != curKey) {
        auto it = index.find(key);
        if (it == index.end()) {
          Tile8 t;
          t.x = static_cast<int>(ix >> 8);
          t.y = static_cast<int>(iy >> 8);
          t.px.assign(kTilePixels, 0);
          it = index.emplace(key, out.size()).first;
          out.push_back(std::move(t));
        }
        cur = &out[it->second];
        curKey = key;
      }
      uint8_t& p = cur->px[static_cast<size_t>((iy & 255) * 256 + (ix & 255))];
      if (p == 0 || v < p) p = v;  // le plus faible (règle de la base)
    }
  }
  std::sort(out.begin(), out.end(), [](const Tile8& a, const Tile8& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
  return !out.empty();
}

bool RasterDataBounds(const GeoRaster8& r, double& lonMin, double& lonMax, double& latMin, double& latMax) {
  if (!Valid(r)) return false;
  int c0 = INT_MAX, c1 = -1, r0 = INT_MAX, r1 = -1;
  for (int row = 0; row < r.height; ++row) {
    const uint8_t* line = r.data.data() + static_cast<size_t>(row) * static_cast<size_t>(r.width);
    for (int c = 0; c < r.width; ++c) {
      if (!Filled(r, line[c])) continue;
      c0 = std::min(c0, c);
      c1 = std::max(c1, c);
      r0 = std::min(r0, row);
      r1 = std::max(r1, row);
    }
  }
  if (c1 < 0) return false;
  // positions arrondies, croissantes avec la colonne et décroissantes avec la ligne
  lonMin = Dequantum(Quantum(r.lonOf(c0)));
  lonMax = Dequantum(Quantum(r.lonOf(c1)));
  latMax = Dequantum(Quantum(r.latOf(r0)));
  latMin = Dequantum(Quantum(r.latOf(r1)));
  return true;
}

int StretchRowCount(int height) { return std::min(height, 400); }

int StretchRow(int k, int rowCount, int height) {
  return rowCount == 1 ? 0 : static_cast<int>(std::lround(static_cast<double>(k) * (height - 1) / (rowCount - 1)));
}

int StretchColumnStep(int width, int rowCount) {
  return std::max(1, static_cast<int>(static_cast<double>(width) * rowCount / 1500000.0));
}

void Stretch2to98(const std::vector<float>& vals, double& lo, double& hi) {
  lo = vals[static_cast<size_t>(0.02 * (vals.size() - 1))];
  hi = vals[static_cast<size_t>(0.98 * (vals.size() - 1))];
  if (hi <= lo) {
    lo = vals.front();
    hi = vals.back();
  }
  if (hi <= lo) hi = lo + 1;
}

bool RasterStretch(const GeoRaster8& r, double& lo, double& hi) {
  if (!Valid(r)) return false;
  const int n = StretchRowCount(r.height), step = StretchColumnStep(r.width, n);
  std::vector<float> vals;
  for (int k = 0; k < n; ++k) {
    const int row = StretchRow(k, n, r.height);
    const uint8_t* line = r.data.data() + static_cast<size_t>(row) * static_cast<size_t>(r.width);
    for (int c = 0; c < r.width; c += step)
      if (Filled(r, line[c])) vals.push_back(static_cast<float>(line[c]));
  }
  if (vals.empty()) return false;
  std::sort(vals.begin(), vals.end());
  Stretch2to98(vals, lo, hi);
  return true;
}

}  // namespace bathycore::geo
