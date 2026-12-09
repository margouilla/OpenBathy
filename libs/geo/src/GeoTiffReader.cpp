// OpenBathy - libs/geo : relecture d'une image GeoTIFF 8 bits en lon/lat WGS84 (celles de WriteGeoTiff8)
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

#include "bathycore/geo/GeoTiffReader.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

namespace bathycore::geo {

using util::Tr;

namespace {

uint16_t U16(const std::string& b, size_t p) {
  return static_cast<uint16_t>(uint8_t(b[p]) | (uint16_t(uint8_t(b[p + 1])) << 8));
}
uint32_t U32(const std::string& b, size_t p) {
  return uint32_t(uint8_t(b[p])) | uint32_t(uint8_t(b[p + 1])) << 8 | uint32_t(uint8_t(b[p + 2])) << 16 |
         uint32_t(uint8_t(b[p + 3])) << 24;
}
double F64(const std::string& b, size_t p) {
  uint64_t u = 0;
  for (int k = 7; k >= 0; --k) u = (u << 8) | uint8_t(b[p + static_cast<size_t>(k)]);
  double d = 0;
  std::memcpy(&d, &u, sizeof d);
  return d;
}

struct Tag {
  uint16_t type = 0;
  uint32_t count = 0;
  size_t pos = 0;  // position des valeurs dans le fichier
};

size_t TypeSize(uint16_t t) {
  switch (t) {
    case 1: case 2: return 1;   // BYTE, ASCII
    case 3: return 2;           // SHORT
    case 4: return 4;           // LONG
    case 12: return 8;          // DOUBLE
    default: return 0;
  }
}

}  // namespace

bool DecodeGeoTiff8(const std::string& b, GeoRaster8& r, std::string& err) {
  r = GeoRaster8();
  const std::string bad = Tr("GeoTIFF 8 bits WGS84 attendu");
  if (b.size() < 8 || b[0] != 'I' || b[1] != 'I' || U16(b, 2) != 42) {
    err = bad;
    return false;
  }
  const size_t ifd = U32(b, 4);
  if (ifd + 2 > b.size()) {
    err = bad;
    return false;
  }
  const size_t n = U16(b, ifd);
  if (ifd + 2 + n * 12 + 4 > b.size()) {
    err = bad;
    return false;
  }
  std::map<uint16_t, Tag> tags;
  for (size_t k = 0; k < n; ++k) {
    const size_t e = ifd + 2 + k * 12;
    Tag t;
    t.type = U16(b, e + 2);
    t.count = U32(b, e + 4);
    const size_t sz = TypeSize(t.type);
    if (sz == 0) continue;  // type inconnu : balise ignorée
    const uint64_t bytes = uint64_t(sz) * t.count;
    t.pos = bytes <= 4 ? e + 8 : U32(b, e + 8);
    if (t.pos + bytes > b.size()) {
      err = bad;
      return false;
    }
    tags[U16(b, e)] = t;
  }
  // valeur entière k-ième (SHORT ou LONG)
  const auto uint = [&](uint16_t tag, uint32_t k, uint32_t& v) {
    auto it = tags.find(tag);
    if (it == tags.end() || k >= it->second.count) return false;
    const Tag& t = it->second;
    if (t.type == 3) v = U16(b, t.pos + 2 * k);
    else if (t.type == 4) v = U32(b, t.pos + 4 * k);
    else return false;
    return true;
  };
  const auto dbl = [&](uint16_t tag, uint32_t k, double& v) {
    auto it = tags.find(tag);
    if (it == tags.end() || it->second.type != 12 || k >= it->second.count) return false;
    v = F64(b, it->second.pos + 8 * k);
    return true;
  };
  uint32_t W = 0, H = 0, bits = 0, comp = 0, spp = 1, planar = 1, fmt = 1, rps = 0;
  if (!uint(256, 0, W) || !uint(257, 0, H) || !uint(258, 0, bits) || !uint(259, 0, comp) || bits != 8 || comp != 1 ||
      W == 0 || H == 0) {
    err = bad;
    return false;
  }
  uint(277, 0, spp);
  uint(284, 0, planar);
  uint(339, 0, fmt);
  if (spp != 1 || planar != 1 || fmt != 1 || !uint(278, 0, rps) || rps == 0) {
    err = bad;
    return false;
  }
  double sx = 0, sy = 0, i0 = 0, j0 = 0, lon0 = 0, lat0 = 0;
  if (!dbl(33550, 0, sx) || !dbl(33550, 1, sy) || !dbl(33922, 0, i0) || !dbl(33922, 1, j0) || !dbl(33922, 3, lon0) ||
      !dbl(33922, 4, lat0) || i0 != 0 || j0 != 0 || !(sx > 0) || !(sy > 0) || !std::isfinite(lon0) ||
      !std::isfinite(lat0)) {
    err = Tr("géoréférencement de l'image invalide");
    return false;
  }
  // GeoKeys : modèle géographique, PixelIsArea, WGS84, degrés
  uint32_t ver = 0, nkeys = 0;
  if (!uint(34735, 0, ver) || !uint(34735, 3, nkeys) || ver != 1) {
    err = Tr("géoréférencement de l'image invalide");
    return false;
  }
  std::map<uint32_t, uint32_t> keys;
  for (uint32_t k = 0; k < nkeys; ++k) {
    uint32_t id = 0, loc = 0, cnt = 0, val = 0;
    if (!uint(34735, 4 + 4 * k, id) || !uint(34735, 5 + 4 * k, loc) || !uint(34735, 6 + 4 * k, cnt) ||
        !uint(34735, 7 + 4 * k, val)) {
      err = Tr("géoréférencement de l'image invalide");
      return false;
    }
    if (loc == 0 && cnt == 1) keys[id] = val;
  }
  if (keys[1024] != 2 || keys[1025] != 1 || keys[2048] != 4326 || (keys.count(2054) && keys[2054] != 9102)) {
    err = Tr("GeoTIFF 8 bits WGS84 attendu");
    return false;
  }
  // pixels : bandes de lignes contiguës dans l'ordre
  const uint64_t pixels = uint64_t(W) * H;
  if (pixels > 0xF0000000ULL) {
    err = bad;
    return false;
  }
  r.width = static_cast<int>(W);
  r.height = static_cast<int>(H);
  r.lonWest = lon0;
  r.latNorth = lat0;
  r.dLon = sx;
  r.dLat = sy;
  r.data.assign(static_cast<size_t>(pixels), 0);
  const uint32_t strips = (H + rps - 1) / rps;
  for (uint32_t s = 0; s < strips; ++s) {
    uint32_t off = 0, cnt = 0;
    const uint32_t rows = std::min(rps, H - s * rps);
    if (!uint(273, s, off) || !uint(279, s, cnt) || uint64_t(cnt) != uint64_t(rows) * W ||
        uint64_t(off) + cnt > b.size()) {
      err = bad;
      return false;
    }
    std::memcpy(r.data.data() + size_t(s) * rps * W, b.data() + off, cnt);
  }
  auto nd = tags.find(42113);
  r.hasNoData = false;
  if (nd != tags.end() && nd->second.type == 2) {
    const std::string s(b.data() + nd->second.pos, nd->second.count);
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end != s.c_str() && v >= 0 && v <= 255) {
      r.hasNoData = true;
      r.noData = static_cast<uint8_t>(v);
    }
  }
  return true;
}

bool ReadGeoTiff8(const std::string& path, GeoRaster8& r, std::string& err) {
  std::string bytes;
  if (!util::ReadWholeFile(path, bytes)) {
    err = util::Format(Tr("introuvable : {0}"), {path});
    return false;
  }
  if (!DecodeGeoTiff8(bytes, r, err)) {
    err = path + " : " + err;
    return false;
  }
  return true;
}

}  // namespace bathycore::geo
