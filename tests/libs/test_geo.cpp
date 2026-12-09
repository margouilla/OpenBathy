// OpenBathy - essais de libs/geo : tuiles Web Mercator, écriture GeoTIFF 8 bits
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

// test_geo --dir <dossier temporaire>
//  - Web Mercator (repris à l'identique de BathyView, T14d) : valeurs comparées à un calcul indépendant (Python,
//    mêmes formules, 17 chiffres) ; aller-retour pixel ↔ lon/lat ; emprise d'une tuile ;
//  - GeoTIFF : image écrite puis relue par un lecteur minimal propre à l'essai (balises, géoréférencement, GeoKeys,
//    NoData, pixels), chemin UTF-8, remplacement d'un fichier existant, refus d'une image vide ou mal géoréférencée.
//    La relecture par le lecteur de BathyView est essayée dans tests/bathyview/test_core.cpp.

#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/geo/WebMerc.h"
#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define CHECK(c)                                               \
  do {                                                         \
    if (!(c)) {                                                \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); \
      std::fflush(stdout);                                     \
      return 1;                                                \
    }                                                          \
  } while (0)

namespace geo = bathycore::geo;
namespace fs = std::filesystem;

namespace {

bool Near(double a, double b, double rel = 1e-12) { return std::fabs(a - b) <= rel * std::max(1.0, std::fabs(b)); }

int TestWebMerc() {
  struct L2P {
    int z;
    double lon, lat, gx, gy;
  };
  // tools : calcul indépendant en Python (formules de BathyView), 17 chiffres significatifs
  const L2P l2p[] = {
      {10, -4.49231, 48.38012, 127800.79968711111, 90709.835272135242},
      {16, 2.35, 48.85, 8498125.9377777781, 5772306.2863434479},
      {22, -4.4907, 48.37958, 523476877.53045332, 371549910.20544291},
      {14, -179.9, -60.5, 1165.0844444443783, 2988019.5685766442},
      {18, 151.2, -33.86, 61740154.879999995, 40269533.711908281},
      {12, 0.0, 90.0, 524288, -6.5302010625600815e-06},  // latitude bornée à 85,05112878°
  };
  for (const auto& v : l2p) {
    double gx = 0, gy = 0;
    geo::LonLatToPixel(v.z, v.lon, v.lat, gx, gy);
    CHECK(Near(gx, v.gx) && std::fabs(gy - v.gy) <= 1e-12 * std::max(1.0, std::fabs(v.gy)) + 1e-9);
    if (std::fabs(v.lat) < 85) {  // aller-retour
      double lon = 0, lat = 0;
      geo::PixelToLonLat(v.z, gx, gy, lon, lat);
      CHECK(std::fabs(lon - v.lon) < 1e-9 && std::fabs(lat - v.lat) < 1e-9);
    }
  }
  struct P2L {
    int z;
    double gx, gy, lon, lat;
  };
  const P2L p2l[] = {{10, 123456.5, 98765.25, -10.458297729492188, 40.499964147067253},
                     {20, 1.5e8, 1.1e8, 21.165676116943359, 30.867015163582742}};
  for (const auto& v : p2l) {
    double lon = 0, lat = 0;
    geo::PixelToLonLat(v.z, v.gx, v.gy, lon, lat);
    CHECK(Near(lon, v.lon) && Near(lat, v.lat));
  }
  CHECK(Near(geo::PixelGroundSize(10, 48.38), 101.53699204084774));
  CHECK(Near(geo::PixelGroundSize(22, 0.0), 0.037322767717371218));
  CHECK(Near(geo::PixelGroundSize(17, -60.0), 0.59716428347793959));
  CHECK(geo::LevelForResolution(0.1, 48.38) == 20);
  CHECK(geo::LevelForResolution(1, 48.38) == 17);
  CHECK(geo::LevelForResolution(5, 0) == 15);
  CHECK(geo::LevelForResolution(0.01, 48) == 22);    // borné au niveau le plus fin
  CHECK(geo::LevelForResolution(1000, 10) == 10);    // borné au niveau le plus grossier
  CHECK(geo::LevelForResolution(0, 10) == geo::kDbMinLevel);
  {  // emprise d'une tuile : coins = pixels globaux de ses bords
    double w = 0, e = 0, s = 0, n = 0;
    geo::TileBounds(16, 32950, 22545, w, e, s, n);
    double gx = 0, gy = 0;
    geo::LonLatToPixel(16, w, n, gx, gy);
    CHECK(std::fabs(gx - 32950.0 * 256) < 1e-6 && std::fabs(gy - 22545.0 * 256) < 1e-6);
    geo::LonLatToPixel(16, e, s, gx, gy);
    CHECK(std::fabs(gx - 32951.0 * 256) < 1e-6 && std::fabs(gy - 22546.0 * 256) < 1e-6);
    CHECK(w < e && s < n);
  }
  std::printf("Web Mercator : OK\n");
  return 0;
}

// ---------------------------------------------------------------- lecteur TIFF minimal (essai)
uint16_t U16(const std::string& b, size_t p) { return uint16_t(uint8_t(b[p]) | uint8_t(b[p + 1]) << 8); }
uint32_t U32(const std::string& b, size_t p) {
  return uint32_t(uint8_t(b[p])) | uint32_t(uint8_t(b[p + 1])) << 8 | uint32_t(uint8_t(b[p + 2])) << 16 |
         uint32_t(uint8_t(b[p + 3])) << 24;
}
double F64(const std::string& b, size_t p) {
  uint64_t u = 0;
  for (int k = 7; k >= 0; --k) u = (u << 8) | uint8_t(b[p + size_t(k)]);
  double d = 0;
  std::memcpy(&d, &u, 8);
  return d;
}

struct Tag {
  uint16_t type = 0;
  uint32_t count = 0;
  std::vector<double> num;
  std::string text;
};

bool ParseTiff(const std::string& b, std::map<int, Tag>& tags) {
  if (b.size() < 8 || b.compare(0, 2, "II") != 0 || U16(b, 2) != 42) return false;
  const size_t ifd = U32(b, 4);
  if (ifd + 2 > b.size()) return false;
  const size_t n = U16(b, ifd);
  int prev = -1;
  for (size_t k = 0; k < n; ++k) {
    const size_t e = ifd + 2 + 12 * k;
    if (e + 12 > b.size()) return false;
    const int tag = U16(b, e);
    if (tag <= prev) return false;  // ordre croissant exigé
    prev = tag;
    Tag t;
    t.type = U16(b, e + 2);
    t.count = U32(b, e + 4);
    const size_t sz = t.type == 3 ? 2 : t.type == 4 ? 4 : t.type == 12 ? 8 : 1;
    const size_t len = sz * t.count;
    const size_t at = len <= 4 ? e + 8 : U32(b, e + 8);
    if (at + len > b.size()) return false;
    for (uint32_t i = 0; i < t.count; ++i) {
      const size_t q = at + i * sz;
      if (t.type == 3) t.num.push_back(U16(b, q));
      else if (t.type == 4) t.num.push_back(U32(b, q));
      else if (t.type == 12) t.num.push_back(F64(b, q));
      else t.text.push_back(b[q]);
    }
    tags[tag] = t;
  }
  return U32(b, ifd + 2 + 12 * n) == 0;
}

int TestGeoTiff(const fs::path& dir) {
  geo::GeoRaster8 r;
  r.width = 301;  // largeur impaire : lignes et bandes non alignées
  r.height = 517;
  r.lonWest = -4.4935;
  r.latNorth = 48.3812;
  r.dLon = 1.3e-6;
  r.dLat = 0.9e-6;
  r.data.resize(size_t(r.width) * r.height);
  for (int y = 0; y < r.height; ++y)
    for (int x = 0; x < r.width; ++x) r.at(x, y) = uint8_t((x * 7 + y * 13) % 256);
  r.at(0, 0) = 0;  // sans donnée
  std::string bytes, err;
  CHECK(geo::EncodeGeoTiff8(r, bytes, err));
  std::map<int, Tag> t;
  CHECK(ParseTiff(bytes, t));
  CHECK(t[256].num.at(0) == 301 && t[257].num.at(0) == 517 && t[258].num.at(0) == 8 && t[259].num.at(0) == 1);
  CHECK(t[262].num.at(0) == 1 && t[277].num.at(0) == 1 && t[284].num.at(0) == 1 && t[339].num.at(0) == 1);
  // pixels relus bande par bande
  const auto& off = t[273].num;
  const auto& cnt = t[279].num;
  const uint32_t rps = uint32_t(t[278].num.at(0));
  CHECK(off.size() == cnt.size() && off.size() == (517 + rps - 1) / rps && off.size() > 1);
  std::string pix;
  for (size_t k = 0; k < off.size(); ++k) pix += bytes.substr(size_t(off[k]), size_t(cnt[k]));
  CHECK(pix.size() == r.data.size() && std::memcmp(pix.data(), r.data.data(), pix.size()) == 0);
  // géoréférencement : pas, point d'attache au coin nord-ouest, GeoKeys, NoData
  CHECK(t[33550].num.size() == 3 && t[33550].num[0] == r.dLon && t[33550].num[1] == r.dLat);
  const auto& tp = t[33922].num;
  CHECK(tp.size() == 6 && tp[0] == 0 && tp[1] == 0 && tp[3] == r.lonWest && tp[4] == r.latNorth);
  const auto& gk = t[34735].num;
  CHECK(gk.size() == 20 && gk[3] == 4);
  std::map<int, int> keys;
  for (size_t k = 0; k < 4; ++k) {
    CHECK(gk[5 + 4 * k] == 0);  // valeurs directes
    keys[int(gk[4 + 4 * k])] = int(gk[7 + 4 * k]);
  }
  CHECK(keys[1024] == 2 && keys[1025] == 1 && keys[2048] == 4326 && keys[2054] == 9102);
  CHECK(t[42113].text == std::string("0") + '\0');

  // fichier : chemin UTF-8, mêmes octets, remplacement d'un fichier existant
  const std::string path = (dir / fs::u8path(u8"mosaïque é.tif")).u8string();
  {
    std::string e2;
    CHECK(bathycore::util::WriteFileReplace(path, "ancien", e2));
  }
  CHECK(geo::WriteGeoTiff8(path, r, err));
  std::string back;
  CHECK(bathycore::util::ReadWholeFile(path, back) && back == bytes);
  CHECK(bathycore::util::FileSize(path + ".tmp") < 0);

  // sans NoData : pas de balise 42113
  geo::GeoRaster8 r2 = r;
  r2.hasNoData = false;
  CHECK(geo::EncodeGeoTiff8(r2, bytes, err));
  t.clear();
  CHECK(ParseTiff(bytes, t) && !t.count(42113));
  // refus
  geo::GeoRaster8 bad = r;
  bad.data.pop_back();
  CHECK(!geo::EncodeGeoTiff8(bad, bytes, err) && !err.empty());
  bad = r;
  bad.dLat = 0;
  err.clear();
  CHECK(!geo::EncodeGeoTiff8(bad, bytes, err) && !err.empty());
  bad = geo::GeoRaster8();
  err.clear();
  CHECK(!geo::WriteGeoTiff8((dir / "vide.tif").u8string(), bad, err) && !err.empty());
  CHECK(bathycore::util::FileSize((dir / "vide.tif").u8string()) < 0);
  std::printf("GeoTIFF : OK (%zu octets)\n", back.size());
  return 0;
}

// Relecture des GeoTIFF écrits (T14e) et découpage en tuiles, comparé à un calcul pixel par pixel
int TestRasterTiles(const fs::path& dir) {
  geo::GeoRaster8 r;
  r.width = 413;
  r.height = 377;
  r.lonWest = 5.3012345;
  r.latNorth = 43.2087654;
  r.dLon = 1.25e-6;  // ~0,1 m
  r.dLat = 0.9e-6;
  r.data.assign(size_t(r.width) * r.height, 0);
  for (int y = 20; y < r.height - 7; ++y)
    for (int x = 3 + y / 9; x < r.width - 11; ++x) r.at(x, y) = uint8_t(1 + (x * 31 + y * 17) % 250);
  const std::string path = (dir / fs::u8path(u8"tuilage é.tif")).u8string();
  std::string err;
  CHECK(geo::WriteGeoTiff8(path, r, err));
  // relecture : identique
  geo::GeoRaster8 b;
  CHECK(geo::ReadGeoTiff8(path, b, err));
  CHECK(b.width == r.width && b.height == r.height && b.lonWest == r.lonWest && b.latNorth == r.latNorth);
  CHECK(b.dLon == r.dLon && b.dLat == r.dLat && b.hasNoData && b.noData == 0 && b.data == r.data);
  std::string bytes;
  CHECK(geo::EncodeGeoTiff8(r, bytes, err));
  {  // refus : compression, 16 bits, fichier tronqué, pas un TIFF
    std::string x = bytes;
    std::map<int, Tag> t;
    CHECK(ParseTiff(x, t));
    CHECK(!geo::DecodeGeoTiff8(x.substr(0, x.size() / 2), b, err) && !err.empty());
    CHECK(!geo::DecodeGeoTiff8("MM\0*", b, err));
    // balise 259 (compression) passée à 5 (LZW) dans l'IFD
    const uint32_t ifd = uint8_t(x[4]) | uint32_t(uint8_t(x[5])) << 8 | uint32_t(uint8_t(x[6])) << 16 |
                         uint32_t(uint8_t(x[7])) << 24;
    const uint16_t n = uint16_t(uint8_t(x[ifd]) | uint8_t(x[ifd + 1]) << 8);
    bool done = false;
    for (uint16_t k = 0; k < n; ++k) {
      const size_t e = ifd + 2 + size_t(k) * 12;
      const int tag = uint8_t(x[e]) | uint8_t(x[e + 1]) << 8;
      if (tag == 259) {
        x[e + 8] = 5;
        done = true;
      }
    }
    CHECK(done && !geo::DecodeGeoTiff8(x, b, err));
  }
  // géométrie : niveau natif de l'import d'imagerie de BathyView
  const geo::RasterGround g = geo::GroundOf(r);
  CHECK(Near(g.midLat, r.latNorth - 0.5 * r.height * r.dLat));
  CHECK(g.level == geo::LevelForResolution(g.resM, g.midLat) && g.level >= 20 && g.level <= geo::kDbMaxLevel);
  // tuiles : chaque point (centre arrondi au 1e-7°) dans son pixel, le plus faible gardé
  std::vector<geo::Tile8> tiles;
  CHECK(geo::TileRaster8(r, g.level, tiles) && !tiles.empty());
  std::map<std::pair<int64_t, int64_t>, uint8_t> ref;
  const auto q = [](double d) { return std::llround(d / geo::kPointQuantumDeg) * geo::kPointQuantumDeg; };
  for (int y = 0; y < r.height; ++y)
    for (int x = 0; x < r.width; ++x) {
      const uint8_t v = r.at(x, y);
      if (!v) continue;
      double gx = 0, gy = 0;
      geo::LonLatToPixel(g.level, q(r.lonOf(x)), q(r.latOf(y)), gx, gy);
      const auto key = std::make_pair(int64_t(std::floor(gx)), int64_t(std::floor(gy)));
      auto it = ref.find(key);
      if (it == ref.end() || v < it->second) ref[key] = v;
    }
  size_t filled = 0;
  for (size_t k = 0; k < tiles.size(); ++k) {
    const geo::Tile8& t = tiles[k];
    CHECK(t.px.size() == size_t(geo::kTilePixels));
    if (k) CHECK(tiles[k - 1].y < t.y || (tiles[k - 1].y == t.y && tiles[k - 1].x < t.x));
    for (int j = 0; j < 256; ++j)
      for (int i = 0; i < 256; ++i) {
        const uint8_t v = t.px[size_t(j) * 256 + size_t(i)];
        if (!v) continue;
        ++filled;
        auto it = ref.find(std::make_pair(int64_t(t.x) * 256 + i, int64_t(t.y) * 256 + j));
        CHECK(it != ref.end() && it->second == v);
      }
  }
  CHECK(filled == ref.size());
  const size_t tileCount = tiles.size();
  // emprise des points
  double w = 0, e = 0, s = 0, n = 0;
  CHECK(geo::RasterDataBounds(r, w, e, s, n));
  // comparées en quanta entiers : sous x87 (i686), q() garde 80 bits avant la comparaison
  const auto iq = [](double d) { return std::llround(d / geo::kPointQuantumDeg); };
  CHECK(iq(w) == iq(r.lonOf(3 + 20 / 9)) && iq(e) == iq(r.lonOf(r.width - 12)) && iq(n) == iq(r.latOf(20)) &&
        iq(s) == iq(r.latOf(r.height - 8)));
  // étirement 2–98 %
  std::vector<float> vals;
  for (int k = 1; k <= 100; ++k) vals.push_back(float(k));
  double lo = 0, hi = 0;
  geo::Stretch2to98(vals, lo, hi);
  CHECK(lo == 2 && hi == 98);
  geo::Stretch2to98(std::vector<float>(5, 7.f), lo, hi);
  CHECK(lo == 7 && hi == 8);
  CHECK(geo::RasterStretch(r, lo, hi) && lo >= 1 && hi <= 251 && lo < hi);
  CHECK(geo::StretchRowCount(1000) == 400 && geo::StretchRow(399, 400, 1000) == 999 && geo::StretchRow(0, 1, 1) == 0);
  // image vide : aucune tuile
  geo::GeoRaster8 z = r;
  std::fill(z.data.begin(), z.data.end(), 0);
  CHECK(!geo::TileRaster8(z, g.level, tiles) && tiles.empty() && !geo::RasterDataBounds(z, w, e, s, n));
  std::printf("relecture GeoTIFF et tuiles du niveau %d : OK (%zu tuiles, %zu pixels)\n", g.level, tileCount,
              filled);
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir;
  for (size_t i = 1; i + 1 < args.size(); ++i)
    if (args[i] == "--dir") dir = args[i + 1];
  if (dir.empty()) {
    std::printf("usage : test_geo --dir <dossier>\n");
    return 2;
  }
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  if (TestWebMerc() || TestGeoTiff(base) || TestRasterTiles(base)) return 1;
  fs::remove_all(base, ec);
  std::printf("Tous les essais de geo réussis\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) a.push_back(fs::path(argv[i]).u8string());
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
