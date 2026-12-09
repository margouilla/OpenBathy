// OpenBathy - HydroBridge : produits d'imagerie servis à BathyView en tuiles (messages `tiles`, tâche T14e)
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

#include "service/Imagery.h"

#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace hb::service {

namespace c2 = bathycore::c2;
namespace geo = bathycore::geo;
using bathycore::util::Format;
using bathycore::util::Tr;

namespace {

// « AAAA-MM-JJThh:mm:ss.ffffffZ » (recette « sonar ») → µs UTC ; -1 si illisible
int64_t ParseIsoUs(const std::string& s) {
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
  long long f = 0;
  if (std::sscanf(s.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d.%6lldZ", &y, &mo, &d, &h, &mi, &se, &f) != 7) return -1;
  if (mo < 1 || mo > 12 || d < 1 || d > 31) return -1;
  // jours depuis 1970-01-01 (calendrier grégorien proleptique)
  const int64_t yy = y - (mo <= 2 ? 1 : 0);
  const int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
  const int64_t yoe = yy - era * 400;
  const int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = era * 146097 + doe - 719468;
  return ((days * 86400 + h * 3600 + mi * 60 + se) * 1000000LL) + f;
}

}  // namespace

std::string StableUuid(const std::string& key) {
  std::string h = bathycore::util::Sha256::OfString(key).substr(0, 32);
  h[12] = '5';  // version 5 (nom → empreinte)
  static const char* hex = "0123456789abcdef";
  const int v = std::stoi(h.substr(16, 1), nullptr, 16);
  h[16] = hex[(v & 0x3) | 0x8];  // variante RFC 4122
  return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20);
}

bool BuildMosaicProduct(const geo::GeoRaster8& r, ImageryProduct& p, std::string& err) {
  const auto t0 = std::chrono::steady_clock::now();
  p.batches.clear();
  p.bytes = 0;
  const geo::RasterGround g = geo::GroundOf(r);
  std::vector<geo::Tile8> tiles;
  if (!geo::TileRaster8(r, g.level, tiles)) {
    err = Tr("mosaïque vide");
    return false;
  }
  c2::StatusProduct& i = p.info;
  i.kind = "mosaic";
  i.unit = "niveau";
  i.level = g.level;
  i.hasGrid = true;
  i.lonWest = r.lonWest;
  i.latNorth = r.latNorth;
  i.dLon = r.dLon;
  i.dLat = r.dLat;
  i.width = r.width;
  i.height = r.height;
  i.hasBbox = geo::RasterDataBounds(r, i.bbox[0], i.bbox[2], i.bbox[1], i.bbox[3]);
  i.hasStretch = geo::RasterStretch(r, i.lo, i.hi);
  for (size_t k = 0; k < tiles.size(); k += c2::kMaxTilesPerMessage) {
    ImageryProduct::Batch b;
    const size_t end = std::min(tiles.size(), k + c2::kMaxTilesPerMessage);
    bool first = true;
    for (size_t t = k; t < end; ++t) {
      std::string z;
      if (!c2::CompressTile(tiles[t].px.data(), z)) {
        err = Tr("compression d'une tuile impossible");
        return false;
      }
      p.bytes += z.size();
      b.refs.push_back({tiles[t].x, tiles[t].y, static_cast<int>(t - k) + 1});
      b.z.push_back(std::move(z));
      double w = 0, e = 0, s = 0, n = 0;
      geo::TileBounds(g.level, tiles[t].x, tiles[t].y, w, e, s, n);
      if (first) {
        b.bbox[0] = w, b.bbox[1] = s, b.bbox[2] = e, b.bbox[3] = n;
        first = false;
      } else {
        b.bbox[0] = std::min(b.bbox[0], w);
        b.bbox[1] = std::min(b.bbox[1], s);
        b.bbox[2] = std::max(b.bbox[2], e);
        b.bbox[3] = std::max(b.bbox[3], n);
      }
    }
    p.batches.push_back(std::move(b));
  }
  i.tiles = static_cast<int64_t>(tiles.size());
  i.seq = static_cast<int64_t>(p.batches.size());
  i.isFinal = true;  // mosaïque calculée après coup : ne change plus (une nouvelle version change `rev`)
  p.encodeS = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  return true;
}

void MosaicCatalog::clear() {
  files_.clear();
  list_.clear();
  dir_.clear();
  session_.clear();
}

bool MosaicCatalog::scan(const std::string& sonarDir, const std::string& sessionId, bool sessionSimulated,
                         std::vector<std::string>* notes) {
  namespace fs = std::filesystem;
  if (sonarDir != dir_ || sessionId != session_) {
    const bool had = !list_.empty();
    clear();
    dir_ = sonarDir;
    session_ = sessionId;
    if (had && sonarDir.empty()) return true;
  }
  if (sonarDir.empty()) return false;
  std::error_code ec;
  std::vector<std::string> recipes;
  for (fs::directory_iterator it(bathycore::util::U8Path(sonarDir), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().u8string();
    const std::string suf = ".sonar.json";
    if (name.size() > suf.size() && name.compare(name.size() - suf.size(), suf.size(), suf) == 0)
      recipes.push_back(it->path().u8string());
  }
  std::sort(recipes.begin(), recipes.end());
  bool changed = false;
  // recettes disparues
  for (auto it = files_.begin(); it != files_.end();) {
    if (!std::binary_search(recipes.begin(), recipes.end(), it->first)) {
      changed = changed || it->second.product != nullptr;
      it = files_.erase(it);
    } else {
      ++it;
    }
  }
  for (const auto& rp : recipes) {
    Entry& e = files_[rp];
    const int64_t rt = bathycore::util::FileMTime(rp), rs = bathycore::util::FileSize(rp);
    std::string text, perr;
    bathycore::util::Json j;
    if (rt == e.recipeTime && rs == e.recipeSize && !e.product) continue;  // écartée, inchangée
    if (!bathycore::util::ReadWholeFile(rp, text) || !bathycore::util::Json::Parse(text, j, perr) ||
        j["format"].str() != "hydrobridge-sonar/1") {
      // recette en cours d'écriture ou illisible : relue au prochain passage
      e.recipeTime = 0;
      e.recipeSize = -1;
      continue;
    }
    const bathycore::util::Json& m = j["mosaic"];
    if (j["session"].str() != sessionId || !m.isObject() || m["file"].str().empty()) {
      e.recipeTime = rt;
      e.recipeSize = rs;
      changed = changed || e.product != nullptr;
      e.product.reset();  // autre session, ou recette sans mosaïque
      continue;
    }
    const std::string tif = (bathycore::util::U8Path(sonarDir) / bathycore::util::U8Path(m["file"].str())).u8string();
    const int64_t tt = bathycore::util::FileMTime(tif), ts = bathycore::util::FileSize(tif);
    if (rt == e.recipeTime && rs == e.recipeSize && tt == e.tifTime && ts == e.tifSize) continue;
    e.recipeTime = rt;
    e.recipeSize = rs;
    e.tifTime = tt;
    e.tifSize = ts;
    const auto drop = [&](const std::string& why) {
      if (notes) notes->push_back(Format(Tr("mosaïque {0} écartée : {1}"), {m["file"].str(), why}));
      changed = changed || e.product != nullptr;
      e.product.reset();
    };
    if (ts < 0) {
      drop(Tr("fichier introuvable"));
      continue;
    }
    const std::string sha = bathycore::util::Sha256::OfFile(tif);
    if (sha != m["sha256"].str()) {
      // GeoTIFF en cours d'écriture (sa recette est écrite après lui) ou modifié : relu au prochain passage
      e.recipeTime = 0;
      e.recipeSize = -1;
      drop(Tr("empreinte différente de celle de la recette"));
      continue;
    }
    geo::GeoRaster8 r;
    std::string err;
    if (!geo::ReadGeoTiff8(tif, r, err)) {
      drop(err);
      continue;
    }
    auto p = std::make_shared<ImageryProduct>();
    if (!BuildMosaicProduct(r, *p, err)) {
      drop(err);
      continue;
    }
    const bathycore::util::Json& lg = j["log"];
    p->info.id = StableUuid("hydrobridge/mosaic/" + sessionId + "/" + lg["sha256"].str());
    p->info.rev = sha.substr(0, 16);
    p->info.simulated = sessionSimulated || j["simulated"].boolean();
    if (lg["channel"].type() == bathycore::util::Json::Number) p->info.chan = static_cast<int>(lg["channel"].num());
    if (m["pixel_m"].type() == bathycore::util::Json::Number) p->info.pixelM = m["pixel_m"].num();
    p->info.t0 = ParseIsoUs(lg["start_utc"].str());
    p->info.t1 = ParseIsoUs(lg["end_utc"].str());
    p->info.log = lg["file"].str();
    p->tifName = m["file"].str();
    e.product = p;
    changed = true;
  }
  if (changed) {
    list_.clear();
    for (const auto& kv : files_)
      if (kv.second.product) list_.push_back(kv.second.product);
  }
  return changed;
}

}  // namespace hb::service
