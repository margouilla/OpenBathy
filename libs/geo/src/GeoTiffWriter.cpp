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
#include <cerrno>
#include <cstring>

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Zlib.h"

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

void Add64(std::string& b, uint64_t v) {
  for (int k = 0; k < 8; ++k) b.push_back(static_cast<char>((v >> (8 * k)) & 0xFF));
}

// Texte XML : caractères réservés échappés, caractères de commande retirés
std::string Xml(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (static_cast<unsigned char>(c) >= 0x20) o += c;
  }
  return o;
}

// Tuile de réels → octets du prédicteur 3 (poids fort d'abord, regroupés par ligne, différenciés) → flux zlib
bool PackFloatTile(const float* v, std::vector<uint8_t>& raw, std::vector<uint8_t>& out) {
  constexpr size_t N = kGeoTiffTile, row = N * 4;
  raw.resize(N * row);
  for (size_t y = 0; y < N; ++y) {
    uint8_t* d = raw.data() + y * row;
    for (size_t x = 0; x < N; ++x) {
      uint32_t u = 0;
      static_assert(sizeof u == sizeof(float), "float de 32 bits");
      std::memcpy(&u, v + y * N + x, 4);
      for (size_t b = 0; b < 4; ++b) d[b * N + x] = static_cast<uint8_t>(u >> (24 - 8 * b));
    }
    for (size_t k = row - 1; k > 0; --k) d[k] = static_cast<uint8_t>(d[k] - d[k - 1]);
  }
  return util::ZlibCompress(raw.data(), raw.size(), 6, out);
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

bool WriteGeoTiffTiles(const std::string& path, const GeoTiffTiles& g, const TileFillFn& fill, std::string& err) {
  err.clear();
  if (g.tilesX <= 0 || g.tilesY <= 0 || g.bands <= 0 || !fill) {
    err = Tr("image vide ou de taille incohérente");
    return false;
  }
  if (!(g.pixel > 0) || !std::isfinite(g.pixel) || !std::isfinite(g.xWest) || !std::isfinite(g.yNorth) || g.epsg <= 0 ||
      g.epsg > 0xFFFF) {
    err = Tr("géoréférencement de l'image invalide");
    return false;
  }
  const uint64_t perBand = static_cast<uint64_t>(g.tilesX) * static_cast<uint64_t>(g.tilesY);
  const uint64_t bands = static_cast<uint64_t>(g.bands), blocks = perBand * bands;
  if (g.tilesX > INT32_MAX / kGeoTiffTile || g.tilesY > INT32_MAX / kGeoTiffTile ||
      blocks > static_cast<uint64_t>(kGeoTiffMaxTiles)) {
    err = Tr("zone trop étendue pour une seule image");
    return false;
  }
  // majorant de la taille : Deflate ajoute au plus quelques octets à une tuile incompressible
  const uint64_t data = g.dataTiles < 0 ? perBand : std::min<uint64_t>(perBand, static_cast<uint64_t>(g.dataTiles));
  const uint64_t bound = (data * bands + 1) * (static_cast<uint64_t>(kGeoTiffTile) * kGeoTiffTile * 4 + 1024) +
                         blocks * 16 + g.description.size() + (1u << 20);
  const bool big = g.forceBig || bound > 0xFFFFFFFFULL;

  const std::string tmp = path + ".tmp";
  std::FILE* f = util::OpenUtf8(tmp, "wb");
  const auto failed = [&](const std::string& why) {
    err = util::Format(Tr("écriture impossible de {0} : {1}"), {path, why});
    return false;
  };
  if (!f) return failed(std::strerror(errno));
  struct Guard {  // fichier provisoire fermé et effacé, même après une exception (mémoire épuisée)
    std::FILE*& f;
    const std::string& tmp;
    ~Guard() {
      if (!f) return;
      std::fclose(f);
      util::RemoveFile(tmp);
    }
  } guard{f, tmp};
  uint64_t pos = 0;
  const auto put = [&](const void* p, size_t n) {
    if (std::fwrite(p, 1, n, f) != n) return false;
    pos += n;
    return true;
  };
  // `err` vide : erreur du système
  const auto giveUp = [&]() { return err.empty() ? failed(std::strerror(errno)) : false; };

  std::string head("II", 2);
  Add16(head, big ? 43 : 42);
  if (big) {
    Add16(head, 8);  // positions de 8 octets
    Add16(head, 0);
    Add64(head, 0);
  } else {
    Add32(head, 0);  // position de l'IFD, écrite à la fin
  }
  if (!put(head.data(), head.size())) return giveUp();

  std::vector<uint64_t> offsets(static_cast<size_t>(blocks), 0);
  std::vector<uint32_t> counts(static_cast<size_t>(blocks), 0);
  constexpr size_t kPx = static_cast<size_t>(kGeoTiffTile) * kGeoTiffTile;
  std::vector<float> px;
  std::vector<uint8_t> raw, z;
  px.assign(kPx, g.noData);  // bloc commun des tuiles sans donnée
  if (!PackFloatTile(px.data(), raw, z)) {
    err = Tr("compression impossible");
    return giveUp();
  }
  const uint64_t emptyPos = pos;
  const uint32_t emptyLen = static_cast<uint32_t>(z.size());
  if (!put(z.data(), z.size())) return giveUp();
  for (int ty = 0; ty < g.tilesY; ++ty)
    for (int tx = 0; tx < g.tilesX; ++tx) {
      px.assign(kPx * static_cast<size_t>(g.bands), g.noData);
      const TileFill r = fill(tx, ty, px, err);
      if (r == TileFill::Stop) {
        if (err.empty()) err = Tr("échec");
        return giveUp();
      }
      const size_t id = static_cast<size_t>(ty) * static_cast<size_t>(g.tilesX) + static_cast<size_t>(tx);
      for (size_t b = 0; b < bands; ++b) {
        const size_t k = b * static_cast<size_t>(perBand) + id;
        offsets[k] = emptyPos;
        counts[k] = emptyLen;
        if (r == TileFill::Empty) continue;
        if (!PackFloatTile(px.data() + b * kPx, raw, z)) {
          err = Tr("compression impossible");
          return giveUp();
        }
        offsets[k] = pos;
        counts[k] = static_cast<uint32_t>(z.size());
        if (!put(z.data(), z.size())) return giveUp();
      }
    }

  const auto shorts = [&](uint16_t v) { return std::vector<uint16_t>(static_cast<size_t>(g.bands), v); };
  std::vector<Entry> e;
  e.push_back(Longs(256, {static_cast<uint32_t>(g.tilesX) * kGeoTiffTile}));
  e.push_back(Longs(257, {static_cast<uint32_t>(g.tilesY) * kGeoTiffTile}));
  e.push_back(Shorts(258, shorts(32)));  // BitsPerSample
  e.push_back(Shorts(259, {8}));         // Compression : Deflate
  e.push_back(Shorts(262, {1}));         // Photometric : noir = 0
  if (!g.description.empty()) e.push_back(Ascii(270, g.description));
  e.push_back(Shorts(277, {static_cast<uint16_t>(g.bands)}));                               // SamplesPerPixel
  e.push_back(Shorts(284, {static_cast<uint16_t>(g.bands > 1 ? 2 : 1)}));                   // PlanarConfiguration
  e.push_back(Shorts(317, {3}));                                                            // Predictor : réels
  e.push_back(Shorts(322, {static_cast<uint16_t>(kGeoTiffTile)}));                          // TileWidth
  e.push_back(Shorts(323, {static_cast<uint16_t>(kGeoTiffTile)}));                          // TileLength
  Entry off;  // TileOffsets
  off.tag = 324;
  off.type = big ? 16 : kLong;  // LONG8 en BigTIFF
  off.count = static_cast<uint32_t>(offsets.size());
  off.data.reserve(offsets.size() * (big ? 8 : 4));
  for (uint64_t o : offsets) {
    if (big) Add64(off.data, o);
    else Add32(off.data, static_cast<uint32_t>(o));
  }
  e.push_back(std::move(off));
  e.push_back(Longs(325, counts));  // TileByteCounts
  if (g.bands > 1) e.push_back(Shorts(338, std::vector<uint16_t>(static_cast<size_t>(g.bands - 1), 0)));  // ExtraSamples
  e.push_back(Shorts(339, shorts(3)));  // SampleFormat : réel
  e.push_back(Doubles(33550, {g.pixel, g.pixel, 0.0}));
  e.push_back(Doubles(33922, {0.0, 0.0, 0.0, g.xWest, g.yNorth, 0.0}));
  e.push_back(Shorts(34735, {1, 1, 0, 4,
                             1024, 0, 1, 1,                               // GTModelType : projeté
                             1025, 0, 1, 1,                               // GTRasterType : PixelIsArea
                             3072, 0, 1, static_cast<uint16_t>(g.epsg),   // ProjectedCSType
                             3076, 0, 1, 9001}));                         // ProjLinearUnits : mètre
  // valeurs échappées deux fois : GDAL les écrit ainsi et les relit de même (sinon coupées à un « & »)
  std::string xml = "<GDALMetadata>";
  for (const auto& m : g.metadata) xml += "<Item name=\"" + Xml(m.first) + "\">" + Xml(Xml(m.second)) + "</Item>";
  const auto bandItems = [&](const std::vector<std::string>& v, const char* name, const char* role) {
    for (size_t b = 0; b < v.size() && b < bands; ++b)
      if (!v[b].empty())
        xml += std::string("<Item name=\"") + name + "\" sample=\"" + std::to_string(b) + "\" role=\"" + role + "\">" +
               Xml(Xml(v[b])) + "</Item>";
  };
  bandItems(g.bandNames, "DESCRIPTION", "description");
  bandItems(g.bandUnits, "UNITTYPE", "unittype");
  xml += "</GDALMetadata>";
  e.push_back(Ascii(42112, xml));
  char nd[40];
  std::snprintf(nd, sizeof nd, "%lld", static_cast<long long>(g.noData));  // entier : point décimal sans objet
  e.push_back(Ascii(42113, nd));

  // valeurs longues, puis IFD, à des positions multiples de 8 ; enfin la position de l'IFD dans l'entête
  const std::string zero(8, '\0');
  const auto align = [&]() { return pos % 8 == 0 || put(zero.data(), static_cast<size_t>(8 - pos % 8)); };
  const size_t inl = big ? 8 : 4;
  std::vector<uint64_t> valuePos(e.size(), 0);
  for (size_t k = 0; k < e.size(); ++k) {
    if (e[k].data.size() <= inl) continue;
    if (!align()) return giveUp();
    valuePos[k] = pos;
    if (!put(e[k].data.data(), e[k].data.size())) return giveUp();
  }
  if (!align()) return giveUp();
  const uint64_t ifd = pos;
  std::string d;
  if (big) Add64(d, e.size());
  else Add16(d, static_cast<uint16_t>(e.size()));
  for (size_t k = 0; k < e.size(); ++k) {
    Add16(d, e[k].tag);
    Add16(d, e[k].type);
    if (big) Add64(d, e[k].count);
    else Add32(d, e[k].count);
    if (e[k].data.size() <= inl) {
      std::string v = e[k].data;
      v.resize(inl, '\0');
      d += v;
    } else if (big) {
      Add64(d, valuePos[k]);
    } else {
      Add32(d, static_cast<uint32_t>(valuePos[k]));
    }
  }
  if (big) Add64(d, 0);  // pas d'image suivante
  else Add32(d, 0);
  if (!put(d.data(), d.size())) return giveUp();
  if (!big && pos > 0xFFFFFFFFULL) {  // impossible d'après le majorant : jamais de fichier aux positions fausses
    err = Tr("image trop grande pour un GeoTIFF classique (4 Gio)");
    return giveUp();
  }
  std::string at;
  if (big) Add64(at, ifd);
  else Add32(at, static_cast<uint32_t>(ifd));
  if (util::Seek64(f, big ? 8 : 4, SEEK_SET) != 0 || std::fwrite(at.data(), 1, at.size(), f) != at.size()) return giveUp();
  std::string werr;
  std::FILE* whole = f;
  f = nullptr;  // fermé par CommitFile
  return util::CommitFile(whole, tmp, path, werr) || failed(werr);
}

}  // namespace bathycore::geo
