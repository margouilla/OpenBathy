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

#include "service/Seabed.h"

#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/sonar/SeabedClasses.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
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

void BatchBounds(ImageryProduct::Batch& b, int level) {
  bool first = true;
  for (const auto& r : b.refs) {
    double w = 0, e = 0, s = 0, n = 0;
    geo::TileBounds(level, static_cast<int>(r.x), static_cast<int>(r.y), w, e, s, n);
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
    for (size_t t = k; t < end; ++t) {
      std::string z;
      if (!c2::CompressTile(tiles[t].px.data(), z)) {
        err = Tr("compression d'une tuile impossible");
        return false;
      }
      p.bytes += z.size();
      b.refs.push_back({tiles[t].x, tiles[t].y, static_cast<int>(t - k) + 1});
      b.z.push_back(std::move(z));
    }
    BatchBounds(b, g.level);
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
  sets_.clear();
  classes_.clear();
  classesSeen_.clear();
  dir_.clear();
  session_.clear();
}

bool LoadSoundingSet(const std::string& path, const std::string& sessionId, bool sessionSimulated, SoundingSet& set,
                     std::string& err) {
  namespace model = bathycore::model;
  set = SoundingSet();
  model::HbjReader rd;
  if (!rd.open(path, err)) return false;
  const model::HbjHeader& h = rd.header();
  bathycore::util::Json j;
  std::string perr;
  if (!bathycore::util::Json::Parse(h.json, j, perr)) {
    err = Format(Tr("entête JSON illisible : {0}"), {perr});
    return false;
  }
  bathycore::util::Uuid u;
  if (!bathycore::util::Uuid::Parse(sessionId, u) || u.bytes != h.session) {
    err = Tr("journal d'une autre session");
    return false;
  }
  const bool simulated = sessionSimulated || h.simulated;
  std::map<int, size_t> index;
  for (const auto& st : j["streams"].items()) {
    SoundingSet::Stream x;
    x.info.id = static_cast<int>(st["id"].integer());
    x.info.sensor = st["sensor"].str();
    x.info.zref = h.zrefDatum ? "datum" : "surface";
    x.info.simulated = simulated;
    if (st["chan"].type() == bathycore::util::Json::Number) x.info.chan = static_cast<int>(st["chan"].integer());
    if (st["f_khz"].type() == bathycore::util::Json::Number) x.info.fkhz = static_cast<int>(st["f_khz"].integer());
    if (x.info.id < 0 || x.info.id > model::kStreamMax || index.count(x.info.id)) {
      err = Tr("flux mal décrits dans l'entête");
      return false;
    }
    index[x.info.id] = set.streams.size();
    set.streams.push_back(x);
  }
  // sondes lues par paquets, rangées par flux (ordre du fichier : t croissant dans chaque flux, G5)
  std::map<int, std::vector<model::Sounding>> per;
  for (uint64_t first = 0; first < rd.count();) {
    std::vector<model::Sounding> s;
    const size_t n = static_cast<size_t>(std::min<uint64_t>(rd.count() - first, 65536));
    if (!rd.read(first, n, s, err)) return false;
    for (const auto& x : s) {
      if (!index.count(x.stream)) {
        err = Format(Tr("sonde d'un flux absent de l'entête ({0})"), {std::to_string(x.stream)});
        return false;
      }
      per[x.stream].push_back(x);
    }
    first += n;
    set.soundings += n;
  }
  for (auto& kv : per) {
    SoundingSet::Stream& st = set.streams[index[kv.first]];
    const auto& v = kv.second;
    double tSpan = 0;
    for (size_t a = 0; a < v.size(); a += c2::kMaxBatch) {
      const size_t n = std::min(c2::kMaxBatch, v.size() - a);
      c2::Soundings m;
      c2::FromSoundings(v.data() + a, n, h.fieldMask, m);
      m.session = sessionId;
      m.stream = kv.first;
      m.seq = static_cast<int64_t>(st.batches.size()) + 1;
      m.zref = st.info.zref;
      m.simulated = simulated;
      st.batches.push_back(std::move(m));
      st.tLast.push_back(v[a + n - 1].t_us);
    }
    if (v.size() > 1) tSpan = double(v.back().t_us - v.front().t_us) * 1e-6;
    st.info.rateHz = tSpan > 0 ? double(v.size() - 1) / tSpan : 0.0;
  }
  set.file = bathycore::util::U8Path(path).filename().u8string();
  return true;
}

bool MosaicCatalog::scanSoundings(const std::string& sonarDir, const bathycore::util::Json& j, bool sessionSimulated,
                                  Entry& e, std::vector<std::string>* notes) {
  const bathycore::util::Json& sj = j["soundings"];
  if (!sj.isObject() || sj["file"].str().empty()) {
    const bool had = e.set != nullptr;
    e.set.reset();
    e.hbjTime = 0;
    e.hbjSize = -1;
    return had;
  }
  const std::string hbj = (bathycore::util::U8Path(sonarDir) / bathycore::util::U8Path(sj["file"].str())).u8string();
  const int64_t ht = bathycore::util::FileMTime(hbj), hs = bathycore::util::FileSize(hbj);
  const std::string rev = sj["sha256"].str().substr(0, 16);
  if (!e.hbjRetry && ht == e.hbjTime && hs == e.hbjSize && (!e.set || e.set->rev == rev)) return false;
  e.hbjRetry = false;
  e.hbjTime = ht;
  e.hbjSize = hs;
  const auto drop = [&](const std::string& why) {
    if (notes) notes->push_back(Format(Tr("sondes {0} écartées : {1}"), {sj["file"].str(), why}));
    const bool had = e.set != nullptr;
    e.set.reset();
    return had;
  };
  if (hs < 0) return drop(Tr("fichier introuvable"));
  const std::string sha = bathycore::util::Sha256::OfFile(hbj);
  if (sha != sj["sha256"].str()) {
    e.hbjRetry = true;  // en cours d'écriture ou modifié : relu au prochain passage
    return drop(Tr("empreinte différente de celle de la recette"));
  }
  auto set = std::make_shared<SoundingSet>();
  std::string err;
  if (!LoadSoundingSet(hbj, session_, sessionSimulated, *set, err)) return drop(err);
  set->rev = sha.substr(0, 16);
  e.set = set;
  return true;
}

bool MosaicCatalog::scanClasses(const std::string& sonarDir, bool sessionSimulated, std::vector<std::string>* notes) {
  const std::string sessionDir = bathycore::util::U8Path(sonarDir).parent_path().u8string();
  SeabedFile f;
  std::string err, seen;
  const bool ok = LoadSeabed(sessionDir, f, err);
  if (ok && f.session == session_)
    for (const auto& l : f.layers) {
      seen += l.id + l.sha256;
      for (const auto& c : l.classes) seen += "/" + c.name;
      seen += "\n";
    }
  if (!ok) seen = err;
  if (seen == classesSeen_) return false;
  classesSeen_ = seen;
  const bool had = !classes_.empty();
  classes_.clear();
  if (!ok) {
    if (notes) notes->push_back(err);
    return had;
  }
  if (f.session != session_) return had;
  for (const auto& l : f.layers) {
    const std::string tif = (bathycore::util::U8Path(sonarDir) / bathycore::util::U8Path(l.file)).u8string();
    geo::GeoRaster8 r;
    auto p = std::make_shared<ImageryProduct>();
    std::string why;
    if (bathycore::util::Sha256::OfFile(tif) != l.sha256) {
      why = Tr("empreinte différente de celle de la recette");
      classesSeen_.clear();  // en cours d'écriture : relu au prochain passage
    } else if (geo::ReadGeoTiff8(tif, r, why)) {
      BuildMosaicProduct(bathycore::sonar::EnlargeSeabedRaster(r, 4), *p, why);  // mailles de 5 m : pixels de 1,25 m
    }
    if (p->batches.empty()) {
      if (notes) notes->push_back(Format(Tr("classes de fond {0} écartées : {1}"), {l.file, why}));
      continue;
    }
    c2::StatusProduct& i = p->info;
    i.id = l.id;
    i.kind = "classes";
    i.unit = "classe";
    i.rev = l.sha256.substr(0, 16);
    i.simulated = sessionSimulated || f.simulated;
    i.pixelM = kSeabedCellM;
    if (l.fKHz > 0) i.fkhz = static_cast<int>(l.fKHz + 0.5);
    i.t0 = l.t0;
    i.t1 = l.t1;
    for (const auto& x : l.files) i.log += (i.log.empty() ? "" : ", ") + x;
    i.hasStretch = false;
    for (size_t k = 0; k < l.classes.size(); ++k)
      i.classes.push_back({static_cast<int>(k + 1), l.classes[k].name, l.classes[k].levelDb, l.classes[k].areaM2});
    i.undetermined = l.cells ? static_cast<double>(l.unknown) / static_cast<double>(l.cells) : 0.0;
    i.device = SeabedLayerLabel(l);
    p->tifName = l.file;
    classes_.push_back(p);
  }
  return true;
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
      changed = changed || it->second.product != nullptr || it->second.set != nullptr;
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
    if (j["session"].str() != sessionId) {
      e.recipeTime = rt;
      e.recipeSize = rs;
      changed = changed || e.product != nullptr || e.set != nullptr;
      e.product.reset();  // autre session
      e.set.reset();
      continue;
    }
    changed = scanSoundings(sonarDir, j, sessionSimulated, e, notes) || changed;  // T14f
    if (!m.isObject() || m["file"].str().empty()) {
      e.recipeTime = e.hbjRetry ? 0 : rt;
      e.recipeSize = e.hbjRetry ? -1 : rs;
      changed = changed || e.product != nullptr;
      e.product.reset();  // recette sans mosaïque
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
  changed = scanClasses(sonarDir, sessionSimulated, notes) || changed;
  if (changed) {
    list_.clear();
    sets_.clear();
    for (const auto& kv : files_) {
      if (kv.second.product) list_.push_back(kv.second.product);
      if (kv.second.set) sets_.push_back(kv.second.set);
    }
    list_.insert(list_.end(), classes_.begin(), classes_.end());
  }
  return changed;
}

}  // namespace hb::service
