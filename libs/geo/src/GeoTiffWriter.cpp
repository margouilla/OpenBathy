// OpenBathy - libs/geo : écriture d'une image GeoTIFF 8 bits en lon/lat WGS84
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

#include "bathycore/geo/GeoTiffWriter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

namespace bathycore::geo {

using util::Tr;

namespace {

// Types TIFF
constexpr uint16_t kShort = 3, kLong = 4, kAscii = 2, kDouble = 12;
constexpr size_t kStripBytes = 64 * 1024;  // bandes d'environ 64 Kio

void Put32(std::string& b, size_t p, uint32_t v) {
  for (int k = 0; k < 4; ++k) b[p + static_cast<size_t>(k)] = static_cast<char>((v >> (8 * k)) & 0xFF);
}
void Add16(std::string& b, uint16_t v) {
  b.push_back(static_cast<char>(v & 0xFF));
  b.push_back(static_cast<char>((v >> 8) & 0xFF));
}
void Add32(std::string& b, uint32_t v) {
  for (int k = 0; k < 4; ++k) b.push_back(static_cast<char>((v >> (8 * k)) & 0xFF));
}
void AddDouble(std::string& b, double d) {
  uint64_t u = 0;
  static_assert(sizeof u == sizeof d, "double de 64 bits");
  std::memcpy(&u, &d, sizeof u);  // IEEE 754 ; octets écrits du poids faible au poids fort
  for (int k = 0; k < 8; ++k) b.push_back(static_cast<char>((u >> (8 * k)) & 0xFF));
}

struct Entry {
  uint16_t tag = 0, type = 0;
  uint32_t count = 0;
  std::string data;  // valeurs petit-boutiennes
};

Entry Shorts(uint16_t tag, const std::vector<uint16_t>& v) {
  Entry e;
  e.tag = tag;
  e.type = kShort;
  e.count = static_cast<uint32_t>(v.size());
  for (uint16_t x : v) Add16(e.data, x);
  return e;
}
Entry Longs(uint16_t tag, const std::vector<uint32_t>& v) {
  Entry e;
  e.tag = tag;
  e.type = kLong;
  e.count = static_cast<uint32_t>(v.size());
  for (uint32_t x : v) Add32(e.data, x);
  return e;
}
Entry Doubles(uint16_t tag, const std::vector<double>& v) {
  Entry e;
  e.tag = tag;
  e.type = kDouble;
  e.count = static_cast<uint32_t>(v.size());
  for (double x : v) AddDouble(e.data, x);
  return e;
}
Entry Ascii(uint16_t tag, const std::string& s) {
  Entry e;
  e.tag = tag;
  e.type = kAscii;
  e.data = s;
  e.data.push_back('\0');
  e.count = static_cast<uint32_t>(e.data.size());
  return e;
}

}  // namespace

bool EncodeGeoTiff8(const GeoRaster8& r, std::string& out, std::string& err) {
  out.clear();
  const uint64_t pixels = static_cast<uint64_t>(r.width > 0 ? r.width : 0) * static_cast<uint64_t>(r.height > 0 ? r.height : 0);
  if (r.width <= 0 || r.height <= 0 || r.data.size() != pixels) {
    err = Tr("image vide ou de taille incohérente");
    return false;
  }
  if (!(r.dLon > 0) || !(r.dLat > 0) || !std::isfinite(r.lonWest) || !std::isfinite(r.latNorth)) {
    err = Tr("géoréférencement de l'image invalide");
    return false;
  }
  if (pixels > 0xF0000000ULL) {  // TIFF classique : positions sur 32 bits
    err = Tr("image trop grande pour un GeoTIFF classique (4 Gio)");
    return false;
  }
  const uint32_t W = static_cast<uint32_t>(r.width), H = static_cast<uint32_t>(r.height);
  const uint32_t rowsPerStrip = static_cast<uint32_t>(std::max<size_t>(1, kStripBytes / W));
  const uint32_t strips = (H + rowsPerStrip - 1) / rowsPerStrip;

  // entête (8 octets), puis pixels, puis données des balises longues, puis l'IFD
  out.reserve(static_cast<size_t>(pixels) + 1024 + strips * 8);
  out.append("II", 2);
  Add16(out, 42);
  Add32(out, 0);  // position de l'IFD, écrite à la fin
  std::vector<uint32_t> offsets, counts;
  for (uint32_t s = 0; s < strips; ++s) {
    const uint32_t r0 = s * rowsPerStrip, n = std::min(rowsPerStrip, H - r0);
    offsets.push_back(static_cast<uint32_t>(out.size()));
    counts.push_back(n * W);
    out.append(reinterpret_cast<const char*>(r.data.data()) + static_cast<size_t>(r0) * W, static_cast<size_t>(n) * W);
  }

  std::vector<Entry> e;
  e.push_back(Longs(256, {W}));                    // ImageWidth
  e.push_back(Longs(257, {H}));                    // ImageLength
  e.push_back(Shorts(258, {8}));                   // BitsPerSample
  e.push_back(Shorts(259, {1}));                   // Compression : aucune
  e.push_back(Shorts(262, {1}));                   // Photometric : noir = 0
  if (!r.description.empty()) e.push_back(Ascii(270, r.description));  // ImageDescription
  e.push_back(Longs(273, offsets));                // StripOffsets
  e.push_back(Shorts(277, {1}));                   // SamplesPerPixel
  e.push_back(Longs(278, {rowsPerStrip}));         // RowsPerStrip
  e.push_back(Longs(279, counts));                 // StripByteCounts
  e.push_back(Shorts(284, {1}));                   // PlanarConfiguration
  e.push_back(Shorts(339, {1}));                   // SampleFormat : entier non signé
  e.push_back(Doubles(33550, {r.dLon, r.dLat, 0.0}));                         // ModelPixelScale
  e.push_back(Doubles(33922, {0.0, 0.0, 0.0, r.lonWest, r.latNorth, 0.0}));  // ModelTiepoint
  // GeoKeyDirectory : version 1.1.0, 4 clés (identifiant, emplacement 0 = valeur directe, nombre, valeur)
  e.push_back(Shorts(34735, {1, 1, 0, 4,
                             1024, 0, 1, 2,        // GTModelType : géographique
                             1025, 0, 1, 1,        // GTRasterType : PixelIsArea
                             2048, 0, 1, 4326,     // GeographicType : WGS84
                             2054, 0, 1, 9102}));  // GeogAngularUnits : degré
  if (r.hasNoData) e.push_back(Ascii(42113, std::to_string(static_cast<int>(r.noData))));  // GDAL_NODATA

  // valeurs de plus de 4 octets rangées avant l'IFD (positions paires)
  std::vector<uint32_t> valuePos(e.size(), 0);
  for (size_t k = 0; k < e.size(); ++k) {
    if (e[k].data.size() <= 4) continue;
    if (out.size() & 1) out.push_back('\0');
    valuePos[k] = static_cast<uint32_t>(out.size());
    out += e[k].data;
  }
  if (out.size() & 1) out.push_back('\0');
  const uint32_t ifd = static_cast<uint32_t>(out.size());
  Put32(out, 4, ifd);
  Add16(out, static_cast<uint16_t>(e.size()));
  for (size_t k = 0; k < e.size(); ++k) {  // balises dans l'ordre croissant (exigé par TIFF)
    Add16(out, e[k].tag);
    Add16(out, e[k].type);
    Add32(out, e[k].count);
    if (e[k].data.size() <= 4) {
      std::string v = e[k].data;
      v.resize(4, '\0');  // valeur cadrée à gauche
      out += v;
    } else {
      Add32(out, valuePos[k]);
    }
  }
  Add32(out, 0);  // pas d'image suivante
  return true;
}

bool WriteGeoTiff8(const std::string& path, const GeoRaster8& r, std::string& err) {
  std::string bytes;
  if (!EncodeGeoTiff8(r, bytes, err)) return false;
  std::string werr;
  if (!util::WriteFileReplace(path, bytes, werr)) {
    err = util::Format(Tr("écriture impossible de {0} : {1}"), {path, werr});
    return false;
  }
  return true;
}

}  // namespace bathycore::geo
