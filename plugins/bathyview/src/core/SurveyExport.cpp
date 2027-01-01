// OpenBathy - BathyView : lecture et export d'un levé de la base (T22, A-VALIDER Q83)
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

#include "SurveyExport.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Lang.h"
#include "LiveGrid.h"
#include "Projection.h"
#include "WebMerc.h"
#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

namespace pd {

namespace geo = bathycore::geo;

namespace {

constexpr double kMercHalf = 20037508.342789244;  // demi-largeur du monde en Web Mercator (m)

const char* const kFesNotice =  // mention demandée par AVISO
    "The FES2022 Tide product was funded by CNES, produced by LEGOS, NOVELTIS and CLS and made freely available by "
    "AVISO. Depths converted by BathyView.";

const char* DatumEnglish(Datum d) {
  switch (d) {
    case Datum::Legacy:
    case Datum::Cd: return "chart datum";
    case Datum::Lat: return "lowest astronomical tide (LAT)";
    case Datum::Ell: return "WGS84 ellipsoid";
    case Datum::Msl: return "mean sea level";
    case Datum::Free: return "not tied to a sea level (lake, reservoir)";
  }
  return "unknown";
}

// Longitudes de la zone ramenées contre [lonW, lonE] ; vrai si les deux intervalles se touchent
bool LonOverlap(double lonW, double lonE, double a, double b) {
  for (double k : {-360.0, 0.0, 360.0})
    if (a + k <= lonE && b + k >= lonW) return true;
  return false;
}

std::string VersionText(const std::string& v) { return v.empty() ? "BathyView" : "BathyView " + v; }

}  // namespace

Datum SurveyOwnDatum(const DbSource& d) { return d.datum == (int)Datum::Legacy ? Datum::Cd : (Datum)d.datum; }

DatumList SurveyOtherDatums(const DbSource& d) {
  DatumList v;
  if (d.datum == (int)Datum::Legacy || d.datum == (int)Datum::Free) return v;
  for (Datum k : {Datum::Cd, Datum::Lat, Datum::Msl, Datum::Ell})
    if ((int)k != d.datum) v.add(k);
  return v;
}

namespace {

// Emprise de la source bornée à la zone ; zone à cheval sur 180° : réunion des parties communes. false : rien de commun
bool Clip(const DbSource& d, const SurveyExportOptions& o, double& lonW, double& lonE, double& latS, double& latN) {
  lonW = d.lonMin; lonE = d.lonMax; latS = d.latMin; latN = d.latMax;
  if (!o.box) return true;
  if (o.latMin > d.latMax || o.latMax < d.latMin || !LonOverlap(d.lonMin, d.lonMax, o.lonMin, o.lonMax)) return false;
  lonW = d.lonMax; lonE = d.lonMin;
  for (double k : {-360.0, 0.0, 360.0}) {
    const double a = std::max(d.lonMin, o.lonMin + k), b = std::min(d.lonMax, o.lonMax + k);
    if (a <= b) { lonW = std::min(lonW, a); lonE = std::max(lonE, b); }
  }
  latS = std::max(d.latMin, o.latMin);
  latN = std::min(d.latMax, o.latMax);
  return true;
}

// Cases de l'image (tuiles entières) qui couvre l'emprise au niveau z
void ImageSize(int z, double lonW, double lonE, double latS, double latN, long long& w, long long& h) {
  double gx0, gy0, gx1, gy1;
  LonLatToPixel(z, lonW, latN, gx0, gy0);
  LonLatToPixel(z, lonE, latS, gx1, gy1);
  w = ((long long)std::floor(gx1 / 256) - (long long)std::floor(gx0 / 256) + 1) * 256;
  h = ((long long)std::floor(gy1 / 256) - (long long)std::floor(gy0 / 256) + 1) * 256;
}

}  // namespace

bool EstimateSurveyExport(const DbSource& d, const SurveyExportOptions& o, long long& width, long long& height,
                          long long& bytes) {
  width = height = bytes = 0;
  double lonW, lonE, latS, latN;
  if (!Clip(d, o, lonW, lonE, latS, latN)) return false;
  ImageSize(d.level, lonW, lonE, latS, latN, width, height);
  bytes = width * height * 4 * (o.interpolated ? 2 : 1);
  return true;
}

bool EstimateSurveyXyz(const DbSource& d, const SurveyExportOptions& o, long long& points, long long& bytes) {
  long long w = 0, h = 0, b = 0;
  points = bytes = 0;
  if (!EstimateSurveyExport(d, o, w, h, b)) return false;
  points = d.count > 0 && !o.interpolated ? std::min(d.count, w * h) : w * h;  // count : cases mesurées seulement
  bytes = points * (o.interpolated ? 39 : 37);  // ligne la plus longue : « -179.12345678 -48.12345678 -1234.567 »
  return true;
}

int SurveyUtmEpsg(const DbSource& d) {
  const double lon = (d.lonMin + d.lonMax) / 2;
  const int zone = std::min(60, std::max(1, (int)std::floor((lon + 180) / 6) + 1));
  const double mid = zone * 6 - 183;
  if (d.lonMin < mid - 10 || d.lonMax > mid + 10 || d.latMin < -80 || d.latMax > 84) return 0;
  return (d.latMin + d.latMax < 0 ? 32700 : 32600) + zone;
}

// ================================================================ surface fusionnée : levés et taille
namespace {

struct Rect { long long x0, x1, y0, y1; };  // cases du niveau demandé, bornes comprises

// Cases que le levé peut remplir au niveau o.level, dans la zone. Un levé plus grossier est répété : ses cases entières
// comptent. Plusieurs rectangles si la zone est à cheval sur 180°
std::vector<Rect> CellRects(const DbSource& d, const SurveyExportOptions& o) {
  const int own = std::min(d.level, o.level), down = o.level - own;
  const long long last = (256LL << o.level) - 1;
  double gx0, gy0, gx1, gy1;
  LonLatToPixel(own, d.lonMin, d.latMax, gx0, gy0);
  LonLatToPixel(own, d.lonMax, d.latMin, gx1, gy1);
  const auto lo = [&](double g) { return std::max(0LL, (long long)std::floor(g) << down); };
  const auto hi = [&](double g) { return std::min(last, (((long long)std::floor(g) + 1) << down) - 1); };
  const Rect all{lo(gx0), hi(gx1), lo(gy0), hi(gy1)};
  std::vector<Rect> v;
  if (!o.box) {
    v.push_back(all);
    return v;
  }
  for (double k : {-360.0, 0.0, 360.0}) {
    LonLatToPixel(o.level, o.lonMin + k, o.latMax, gx0, gy0);
    LonLatToPixel(o.level, o.lonMax + k, o.latMin, gx1, gy1);
    Rect r = all;
    if (gx1 < 0 || gx0 > (double)last) continue;
    r.x0 = std::max(r.x0, (long long)std::floor(gx0));
    r.x1 = std::min(r.x1, (long long)std::floor(gx1));
    r.y0 = std::max(r.y0, (long long)std::floor(gy0));
    r.y1 = std::min(r.y1, (long long)std::floor(gy1));
    if (r.x0 <= r.x1 && r.y0 <= r.y1) v.push_back(r);
  }
  return v;
}

}  // namespace

std::vector<DbSource> MergedCandidates(const std::vector<DbSource>& all, const SurveyExportOptions& o) {
  std::vector<DbSource> v;
  double w, e, s, n;
  for (const DbSource& d : all)
    if (d.visible && d.datum != (int)Datum::Free && Clip(d, o, w, e, s, n)) v.push_back(d);
  return v;
}

DbSource MergedArea(const std::vector<DbSource>& candidates, const SurveyExportOptions& o) {
  DbSource a;
  a.level = o.level;
  bool first = true;
  for (const DbSource& d : candidates) {
    double w, e, s, n;
    if (!Clip(d, o, w, e, s, n)) continue;
    a.lonMin = first ? w : std::min(a.lonMin, w);
    a.lonMax = first ? e : std::max(a.lonMax, e);
    a.latMin = first ? s : std::min(a.latMin, s);
    a.latMax = first ? n : std::max(a.latMax, n);
    first = false;
  }
  return a;
}

bool EstimateMerged(const std::vector<DbSource>& candidates, const SurveyExportOptions& o, long long& width,
                    long long& height, long long& cells, long long& bytes, bool& tooBig) {
  width = height = cells = bytes = 0;
  tooBig = false;
  if (candidates.empty()) return false;
  Rect u{LLONG_MAX, -1, LLONG_MAX, -1};  // tuiles de l'image
  long long tiled = 0;  // cases des tuiles touchées par les levés : les autres tuiles ne prennent pas de place
  for (const DbSource& d : candidates) {
    long long most = 0;
    for (const Rect& r : CellRects(d, o)) {
      u = {std::min(u.x0, r.x0 >> 8), std::max(u.x1, r.x1 >> 8), std::min(u.y0, r.y0 >> 8), std::max(u.y1, r.y1 >> 8)};
      tiled += ((r.x1 >> 8) - (r.x0 >> 8) + 1) * ((r.y1 >> 8) - (r.y0 >> 8) + 1) * DepthTile::kN;
      most += (r.x1 - r.x0 + 1) * (r.y1 - r.y0 + 1);
    }
    if (!o.interpolated && d.count > 0) {  // cases mesurées, au niveau demandé
      const double k = (double)d.count * (o.level > d.level ? std::ldexp(1.0, 2 * (o.level - d.level)) : 1.0);
      if (k < (double)most) most = (long long)k;
    }
    cells += most;
  }
  if (u.x1 < 0) return false;
  width = (u.x1 - u.x0 + 1) * 256;
  height = (u.y1 - u.y0 + 1) * 256;
  tiled = std::min(tiled, width * height);
  cells = std::min(cells, width * height);
  const int extra = (o.interpolated ? 1 : 0) + (o.origin ? 1 : 0);
  const long long tiles = (o.format == SurveyFormat::Xyz ? tiled : width * height) / DepthTile::kN;
  tooBig = tiles * (o.format == SurveyFormat::Xyz ? 1 : 1 + extra) > geo::kGeoTiffMaxTiles;
  bytes = o.format == SurveyFormat::Xyz ? cells * (37 + (o.interpolated ? 2 : 0) + (o.origin ? 4 : 0)) : tiled * 4 * (1 + extra);
  return true;
}

// ================================================================ lecture
bool CellReader::inBox(double lon, double lat) const {
  return lat >= opt_.latMin && lat <= opt_.latMax && LonOverlap(lon, lon, opt_.lonMin, opt_.lonMax);
}

DatumSampler* CellReader::sampler(Datum d) {
  if (!DatumHasSurface(d)) return nullptr;
  auto& p = samplers_[(int)d];
  if (!p) p = std::make_unique<DatumSampler>(db_->datumStore(), d);
  return p.get();
}

bool CellReader::convert(Datum own, Datum to, double lon, double lat, bool noteModel, int64_t& z) {
  DatumSampler* const a = sampler(own);
  if (own == to) {  // la surface de l'import est retirée, y compris l'écart nul des zones « non défini »
    if (!a) return true;
    const double S = a->at(lon, lat);
    if (std::isnan(S)) return false;
    z -= std::llround(S * 1000.0);
    return true;
  }
  // profondeur_NM = z + S_levé ; profondeur demandée = profondeur_NM − S demandée : vrai lien exigé des deux côtés
  DatumSampler* const b = sampler(to);
  if (a && (std::isnan(a->at(lon, lat, &origins_)) || !a->linked(lon, lat))) return false;
  if (b) {
    const double S = b->at(lon, lat, &origins_);
    if (std::isnan(S) || !b->linked(lon, lat)) return false;
    z -= std::llround(S * 1000.0);
  }
  if (noteModel)
    for (DatumSampler* s : {a, b})
      if (s) {
        const std::string m = s->modelAt(lon, lat);
        if (!m.empty()) models_.insert(m);
      }
  return true;
}

std::string CellReader::surfaces() const {
  std::string s;
  const auto add = [&s](const std::string& t) { s += (s.empty() ? "" : " + ") + t; };
  if (origins_ & kOrigBathyElli) add("BathyElli v2.1 (Shom)");
  if (origins_ & kOrigNational) add(opt_.national.empty() ? "national chart datum grid" : opt_.national);
  if (origins_ & kOrigFes) add("FES2022b (CNES, LEGOS, NOVELTIS, CLS, AVISO)");
  if (origins_ & kOrigMss) {
    std::string m;
    for (const std::string& x : models_) m += (m.empty() ? "" : ", ") + x;
    add(m.empty() ? "mean sea surface grid" : "mean sea surface " + m);
  }
  return s;
}

bool SurveyReader::open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel) {
  db_ = &db;
  opt_ = o;
  const DbSource* s = db.source(o.id);
  if (!s) {
    err = pd::tr("Source absente de la base");
    return false;
  }
  src_ = *s;
  const Datum own = SurveyOwnDatum(src_);
  change_ = !o.ownDatum && o.datum != own;
  if (change_ && !SurveyOtherDatums(src_).has(o.datum)) {
    err = pd::tr("Ce levé ne peut être exporté que dans sa référence");
    return false;
  }
  std::set<std::pair<int, int>> keys;
  if (!db.sourceTiles(o.id, keys, err)) return false;
  double w = 1e9, e = -1e9, so = 1e9, n = -1e9;
  for (const auto& k : keys) {
    double lonW, lonE, latS, latN;
    TileBounds(src_.level, k.first, k.second, lonW, lonE, latS, latN);
    if (o.box && !(latS <= o.latMax && latN >= o.latMin && LonOverlap(lonW, lonE, o.lonMin, o.lonMax))) continue;
    keys_.push_back(k);
    w = std::min(w, lonW); e = std::max(e, lonE); so = std::min(so, latS); n = std::max(n, latN);
  }
  if (change_ && DatumHasSurface(o.datum) && !keys_.empty()) {
    // bornes de la source : une tuile grossière déborde largement du levé
    w = std::max(w, src_.lonMin - 0.01); e = std::min(e, src_.lonMax + 0.01);
    so = std::max(so, src_.latMin - 0.01); n = std::min(n, src_.latMax + 0.01);
    if (w < e && so < n && !db.ensureDatum(o.datum, w, e, so, n, err, cancel)) return false;
  }
  return true;
}

bool SurveyReader::read(int x, int y, DepthTile& t, SurveyExportResult& r, std::string& err) {
  if (!db_->readSourceTile(src_.id, x, y, t)) {
    err = pd::tr("Tuile du levé illisible dans la base");
    return false;
  }
  const Datum own = SurveyOwnDatum(src_), to = change_ ? opt_.datum : own;
  const bool legacy = src_.datum == (int)Datum::Legacy;  // déjà au zéro des cartes : valeurs telles quelles
  bool first = true;
  for (int j = 0; j < 256; ++j) {
    double lon = 0, lat = 0;
    PixelToLonLat(src_.level, x * 256.0 + 0.5, y * 256.0 + j + 0.5, lon, lat);
    const double step = 360.0 / std::ldexp(256.0, src_.level), lon0 = lon;
    for (int i = 0; i < 256; ++i) {
      const int k = j * 256 + i;
      int32_t& v = t.v[(size_t)k];
      if (v == DepthTile::kEmpty) continue;
      lon = lon0 + i * step;
      if (opt_.box && !inBox(lon, lat)) { v = DepthTile::kEmpty; continue; }
      if (t.isInterp(k)) {
        ++r.interpolated;
        if (!opt_.interpolated) { v = DepthTile::kEmpty; continue; }
      }
      if (legacy) continue;
      int64_t z = v;
      if (!convert(own, to, lon, lat, first || i == 0 || i == 128 || i == 255, z)) {
        err = change_ ? std::string(pd::tr("le lien avec la référence du levé manque sur une partie de la zone"))
                      : pd::tr("surface de référence absente de la base : ") + DatumName(own);
        return false;
      }
      first = false;
      v = (int32_t)z;
    }
  }
  return true;
}

bool MergedReader::open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel) {
  db_ = &db;
  opt_ = o;
  if (o.level < kDbMinLevel || o.level > kDbMaxLevel || o.datum == Datum::Free || o.datum == Datum::Legacy) {
    err = pd::tr("échec");
    return false;
  }
  for (const DbSource& d : db.sources()) datumOf_[d.id] = d.datum;
  cand_ = MergedCandidates(db.sources(), o);
  src_ = MergedArea(cand_, o);
  const int z = o.level;
  const auto tooBig = [&]() {
    err = pd::tr("zone trop étendue pour cette taille de pixels");
    return false;
  };
  const auto tidy = [](Keys& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
  };
  const auto add = [&](const DbSource& d, Keys& to) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    std::set<std::pair<int, int>> own;
    if (!db.sourceTiles(d.id, own, err)) return false;
    const std::vector<Rect> rects = CellRects(d, o);
    const int up = d.level - z, down = z - d.level;
    for (const auto& k : own) {
      const long long x0 = up >= 0 ? k.first >> up : (long long)k.first << down;
      const long long y0 = up >= 0 ? k.second >> up : (long long)k.second << down;
      const long long side = up >= 0 ? 1 : 1LL << down;
      for (const Rect& r : rects) {
        const int xa = (int)std::max(r.x0 >> 8, x0), xb = (int)std::min(r.x1 >> 8, x0 + side - 1);
        const int ya = (int)std::max(r.y0 >> 8, y0), yb = (int)std::min(r.y1 >> 8, y0 + side - 1);
        if (xa > xb || ya > yb) continue;
        const long long more = (long long)(xb - xa + 1) * (yb - ya + 1);
        if (more + (long long)to.size() > 2 * geo::kGeoTiffMaxTiles) {
          tidy(to);
          if (more + (long long)to.size() > 2 * geo::kGeoTiffMaxTiles) return tooBig();
        }
        for (int x = xa; x <= xb; ++x)
          for (int y = ya; y <= yb; ++y) to.push_back({x, y});
      }
    }
    tidy(to);
    return true;
  };
  for (const DbSource& d : cand_)
    if (!add(d, keys_)) return false;
  for (const DbSource& d : db.sources())  // lacs : comptés, sans agrandir l'image
    if (d.visible && d.datum == (int)Datum::Free && !add(d, lakes_)) return false;
  if ((long long)keys_.size() > geo::kGeoTiffMaxTiles) return tooBig();
  // surface demandée : ce qui manque est calculé ; impossible quelque part : ces cases resteront vides
  if (DatumHasSurface(o.datum))
    for (const DbSource& d : cand_) {
      if (d.datum == (int)Datum::Legacy || d.datum == (int)o.datum) continue;
      double w, e, s, n;
      std::string why;
      if (!Clip(d, o, w, e, s, n) || db.ensureDatum(o.datum, w - 0.01, e + 0.01, s - 0.01, n + 0.01, why, cancel)) continue;
      if (cancel && *cancel) { err = "Annulé"; return false; }
      datumErr_ = why;
    }
  return true;
}

void MergedReader::countLakes(SurveyExportResult& r, const std::atomic<bool>* cancel) {
  DepthTile t;
  for (const auto& k : lakes_) {
    if (cancel && *cancel) return;
    if (std::binary_search(keys_.begin(), keys_.end(), k)) continue;  // déjà lue
    SurveyExportResult here;
    std::string err;
    read(k.first, k.second, t, here, err);
    r.lakes += here.lakes;
  }
}

bool MergedReader::read(int x, int y, DepthTile& t, SurveyExportResult& r, std::string&) {
  if (!db_->readDisplayed(src_.level, x, y, t, parents_)) {  // rien ici (source plus fine masquée, emprise large)
    t.reset();
    return true;
  }
  std::vector<int> datum;
  for (const int64_t id : t.srcIds) {
    const auto it = datumOf_.find(id);
    datum.push_back(it == datumOf_.end() ? (int)Datum::Free : it->second);
  }
  bool first = true;
  const double step = 360.0 / std::ldexp(256.0, src_.level);
  for (int j = 0; j < 256; ++j) {
    double lon0 = 0, lat = 0;
    PixelToLonLat(src_.level, x * 256.0 + 0.5, y * 256.0 + j + 0.5, lon0, lat);
    for (int i = 0; i < 256; ++i) {
      const int k = j * 256 + i;
      int32_t& v = t.v[(size_t)k];
      if (v == DepthTile::kEmpty) continue;
      const int32_t stored = v;
      v = DepthTile::kEmpty;
      const double lon = lon0 + i * step;
      if (opt_.box && !inBox(lon, lat)) continue;
      const int d = datum[t.src[(size_t)k]];
      if (d == (int)Datum::Free) { ++r.lakes; continue; }
      const bool interp = t.isInterp(k);
      if (interp && !opt_.interpolated) { ++r.interpolated; continue; }
      int64_t z = stored;
      if (d == (int)Datum::Legacy ? opt_.datum != Datum::Cd
                                  : !convert((Datum)d, opt_.datum, lon, lat, first || i == 0 || i == 128 || i == 255, z)) {
        ++r.noLink;
        continue;
      }
      r.interpolated += interp;
      first = false;
      v = (int32_t)z;
    }
  }
  return true;
}

// ================================================================ GeoTIFF
std::string SurveyDescription(const DbSource& d, const SurveyExportOptions& o) {
  const bool change = !o.ownDatum && o.datum != SurveyOwnDatum(d);
  std::string s;
  if (IsSimulatedSource(d)) s += "SIMULATION: simulated data, not a real survey | ";
  s += "Survey: " + d.name + " | Date recorded in BathyView: " + (d.date.empty() ? "unknown" : d.date);
  s += o.elevation ? " | Elevation in metres, positive up" : " | Depth in metres, positive down";
  s += std::string(" | Vertical reference: ") + DatumEnglish(change ? o.datum : SurveyOwnDatum(d));
  s += IsLiveSource(d) ? " | Pixel value: mean of the soundings" : " | Pixel value: shoalest sounding";
  s += o.interpolated ? " | Interpolated pixels: included, band 2 = 1" : " | Interpolated pixels: excluded";
  s += " | Licence: " + SurveyLicenceEnglish(d.card) + " | " + VersionText(o.version);
  return s;
}

std::string SurveyFileName(const DbSource& d) {
  std::string n = d.name;
  const size_t dot = n.find_last_of('.');
  if (dot != std::string::npos && dot > 0 && n.size() - dot >= 2 && n.size() - dot <= 5 &&
      std::all_of(n.begin() + (std::ptrdiff_t)dot + 1, n.end(), [](unsigned char c) { return std::isalnum(c) != 0; }) &&
      !std::all_of(n.begin() + (std::ptrdiff_t)dot + 1, n.end(), [](unsigned char c) { return std::isdigit(c) != 0; }))
    n.resize(dot);
  const std::string sim = " SIMULATION";  // remplacé par le suffixe imposé _SIMULATION
  if (n.size() > sim.size() && n.compare(n.size() - sim.size(), sim.size(), sim) == 0) n.resize(n.size() - sim.size());
  for (char& c : n)
    if ((unsigned char)c < 0x20 || std::string("<>:\"/\\|?*").find(c) != std::string::npos) c = '-';
  while (!n.empty() && (n.back() == ' ' || n.back() == '.')) n.pop_back();  // refusés en fin de nom par Windows
  return n.empty() ? "survey" : n;
}

std::vector<std::string> SurveyFileNames(const std::vector<DbSource>& sources) {
  const auto low = [](std::string s) {  // ASCII et lettres latines accentuées (UTF-8 : C3 80 à C3 9E)
    for (size_t k = 0; k < s.size(); ++k) {
      unsigned char c = (unsigned char)s[k];
      if (c >= 'A' && c <= 'Z') s[k] = (char)(c + 32);
      else if (k && (unsigned char)s[k - 1] == 0xC3 && c >= 0x80 && c <= 0x9E && c != 0x97) s[k] = (char)(c + 32);
    }
    return s;
  };
  std::set<std::string> taken;
  std::vector<std::string> v;
  for (const DbSource& d : sources) {
    const std::string base = SurveyFileName(d), sim = IsSimulatedSource(d) ? "_SIMULATION" : "";
    std::string n = base + sim;
    for (int k = 2; !taken.insert(low(n)).second; ++k) n = base + " (" + std::to_string(k) + ")" + sim;
    v.push_back(n);
  }
  return v;
}

namespace {

std::string OneLine(std::string s) {
  for (char& c : s)
    if ((unsigned char)c < 0x20) c = ' ';
  return s;
}

const char* PriorityEnglish(DbPriority p) {
  switch (p) {
    case DbPriority::ResolutionDate: return "best resolution, then most recent survey";
    case DbPriority::Shoalest: return "shoalest value";
    case DbPriority::Newest: return "most recent survey";
    case DbPriority::Manual: return "rank set by the user";
  }
  return "unknown";
}

// « nom (date), résolution » d'un levé de la surface fusionnée
std::string SurveyLine(const DbSource& d) {
  char res[32];
  const long long cm = std::llround(d.res * 100);
  std::snprintf(res, sizeof res, "%lld.%02lld", cm / 100, cm % 100);
  return OneLine(d.name) + " (" + (d.date.empty() ? "date unknown" : OneLine(d.date)) + "), resolution " + res + " m" +
         (IsSimulatedSource(d) ? ", SIMULATION" : "");
}

const char* const kSharingLabel = "Sharing agreement noted in BathyView";

std::string OrUnknown(const std::string& s) { return s.empty() ? "unknown" : OneLine(s); }

// Suite de SurveyLine : la fiche du levé (T25) ; auteur et remarque seulement s'ils sont demandés
std::string CardLine(const SurveyCard& c, bool personal) {
  std::string s = ", licence: " + SurveyLicenceEnglish(c) + ", instrument: " + OrUnknown(c.instrument) +
                  ", method: " + SurveyMethodEnglish(c.method) + ", sharing: " + SurveySharingEnglish(c);
  if (personal) s += ", author: " + OrUnknown(c.author) + (c.remark.empty() ? "" : ", remark: " + OneLine(c.remark));
  return s;
}

// Décompte sans nom de levé (surface fusionnée exportée sans l'origine des pixels, Q86 d)
std::string LicenceCounts(const std::vector<DbSource>& used) {
  std::map<std::string, int> n;
  int yes = 0;
  for (const DbSource& d : used) {
    ++n[SurveyLicenceEnglish(d.card)];
    yes += d.card.sharing == SurveySharing::Yes;
  }
  std::string s;
  for (const auto& kv : n) s += (s.empty() ? "" : ", ") + kv.first + " (" + std::to_string(kv.second) + ")";
  return s + "; sharing: yes (" + std::to_string(yes) + "), no or not stated (" + std::to_string((int)used.size() - yes) + ")";
}

// Lecteur ouvert pour les options, et ce que le fichier dit de lui
struct Export {
  SurveyReader one;
  MergedReader all;
  CellReader* in = nullptr;
  bool merged = false, change = false, simulated = false;
  std::map<int64_t, int> number;  // levé → numéro écrit dans le fichier

  bool open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel) {
    merged = o.merged;
    if (merged) {
      if (!all.open(db, o, err, cancel)) return false;
      in = &all;
      change = true;
      for (const DbSource& d : all.candidates()) {
        const int n = (int)number.size() + 1;
        number[d.id] = n;
        simulated = simulated || IsSimulatedSource(d);
      }
    } else {
      if (!one.open(db, o, err, cancel)) return false;
      in = &one;
      change = !o.ownDatum && o.datum != SurveyOwnDatum(one.area());
      simulated = IsSimulatedSource(one.area());
    }
    return true;
  }
  std::vector<DbSource> used(const SurveyExportResult& r) const {  // levés qui ont donné au moins un pixel
    std::vector<DbSource> v;
    for (const DbSource& d : all.candidates())
      if (r.bySource.count(d.id)) v.push_back(d);
    return v;
  }
  Datum datum(const SurveyExportOptions& o) const { return change ? o.datum : SurveyOwnDatum(in->area()); }
  bool nothing(std::string& err) const {
    err = merged && !all.datumError().empty() ? all.datumError() : std::string(pd::tr("aucun pixel à exporter dans cette zone"));
    return false;
  }
};

}  // namespace

bool ExportSurveyGeoTiff(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                         std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel) {
  r = SurveyExportResult();
  err.clear();
  Export x;
  if (!x.open(db, o, err, cancel)) return false;
  CellReader& in = *x.in;
  const auto& keys = in.tiles();
  if (keys.empty()) return x.nothing(err);
  int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
  for (const auto& k : keys) {
    x0 = std::min(x0, k.first); x1 = std::max(x1, k.first);
    y0 = std::min(y0, k.second); y1 = std::max(y1, k.second);
  }
  const DbSource& d = in.area();
  const bool origin = x.merged && o.origin;
  geo::GeoTiffTiles g;
  g.tilesX = x1 - x0 + 1;
  g.tilesY = y1 - y0 + 1;
  g.pixel = 2 * kMercHalf / std::ldexp(256.0, in.level());
  g.xWest = x0 * 256.0 * g.pixel - kMercHalf;
  g.yNorth = kMercHalf - y0 * 256.0 * g.pixel;
  g.bands = 1 + (o.interpolated ? 1 : 0) + (origin ? 1 : 0);
  g.dataTiles = (int64_t)keys.size();
  g.bandNames = {o.elevation ? "Elevation" : "Depth"};
  if (o.interpolated) g.bandNames.push_back("Interpolated (1) or measured (0)");
  if (origin) g.bandNames.push_back("Survey number (see SURVEY_n in the metadata)");
  g.bandUnits = {"m"};
  // surfaces et levés relevés pendant la lecture : la table des métadonnées n'est écrite qu'après les tuiles
  const char* const values = o.elevation ? "elevation, metres, positive up" : "depth, metres, positive down";
  const std::string reference = DatumEnglish(x.datum(o));
  if (x.merged) {
    g.description = std::string(x.simulated ? "SIMULATION: contains simulated data | " : "") +
                    "Merged surface of several surveys | " +
                    (o.elevation ? "Elevation in metres, positive up" : "Depth in metres, positive down") +
                    " | Vertical reference: " + reference + " | Overlaps: " + PriorityEnglish(o.priority) +
                    (o.interpolated ? " | Interpolated pixels: included, band 2 = 1" : " | Interpolated pixels: excluded") +
                    " | Licences: no single licence, see each survey | " + VersionText(o.version);
    g.metadata = {{"CONTENT", "merged surface of several surveys"},
                  {"SIMULATED", x.simulated ? "YES, at least one survey of the area" : "NO"},
                  {"VALUES", values},
                  {"VERTICAL_REFERENCE", reference},
                  {"PIXEL_VALUE", "value of the survey that has priority in the pixel; coarser surveys are repeated on finer pixels"},
                  {"OVERLAPS", PriorityEnglish(o.priority)},
                  {"INTERPOLATED_PIXELS", o.interpolated ? "included, marked 1 in band 2" : "excluded"},
                  {"LICENCE", "no single licence, see each survey"},
                  {"SOFTWARE", VersionText(o.version)}};
  } else {
    g.description = SurveyDescription(d, o);
    g.metadata = {{"SURVEY", d.name},
                  {"SURVEY_DATE_IN_BATHYVIEW", d.date.empty() ? "unknown" : d.date},
                  {"SIMULATED", x.simulated ? "YES" : "NO"},
                  {"VALUES", values},
                  {"VERTICAL_REFERENCE", reference},
                  {"PIXEL_VALUE", IsLiveSource(d) ? "mean of the soundings of the pixel, at the pixel centre"
                                                 : "shoalest sounding of the pixel, at the pixel centre"},
                  {"INTERPOLATED_PIXELS", o.interpolated ? "included, marked 1 in band 2" : "excluded"},
                  {"GRID_GAPS", "pixels filled between two nodes of a gridded survey count as measured"},
                  {"LICENCE", SurveyLicenceEnglish(d.card)},
                  {"INSTRUMENT", OrUnknown(d.card.instrument)},
                  {"METHOD", SurveyMethodEnglish(d.card.method)},
                  {"SHARING_AGREEMENT", SurveySharingEnglish(d.card)},
                  {"SOFTWARE", VersionText(o.version)}};
    if (o.personal) {
      g.metadata.push_back({"AUTHOR", OrUnknown(d.card.author)});
      if (!d.card.remark.empty()) g.metadata.push_back({"REMARK", OneLine(d.card.remark)});
    }
  }
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  size_t done = 0;
  DepthTile t;
  const auto fill = [&](int tx, int ty, std::vector<float>& px, std::string& e) {
    if (cancel && *cancel) { e = "Annulé"; return geo::TileFill::Stop; }
    const std::pair<int, int> key(x0 + tx, y0 + ty);
    if (!std::binary_search(keys.begin(), keys.end(), key)) return geo::TileFill::Empty;
    if (progress) progress((float)done / (float)keys.size(), pd::tr("écriture"));
    ++done;
    if (!in.read(key.first, key.second, t, r, e)) return geo::TileFill::Stop;
    bool any = false;
    for (int k = 0; k < DepthTile::kN; ++k) {
      if (t.v[(size_t)k] == DepthTile::kEmpty) continue;
      const int32_t mm = o.elevation ? -t.v[(size_t)k] : t.v[(size_t)k];
      lo = std::min(lo, mm);
      hi = std::max(hi, mm);
      px[(size_t)k] = (float)(mm / 1000.0);
      if (o.interpolated) px[(size_t)(DepthTile::kN + k)] = t.isInterp(k) ? 1.f : 0.f;
      if (x.merged) {
        const int64_t id = t.sourceAt(k);
        ++r.bySource[id];
        if (origin) px[(size_t)((g.bands - 1) * DepthTile::kN + k)] = (float)x.number[id];
      }
      ++r.cells;
      any = true;
    }
    if (done == keys.size()) {
      if (!r.cells) {  // rien d'écrit : pas de fichier
        x.nothing(e);
        return geo::TileFill::Stop;
      }
      if (x.change) {
        const std::string s = in.surfaces();
        g.metadata.push_back({"VERTICAL_SURFACES", s.empty() ? "none needed" : s});
        if (in.usesFes()) g.metadata.push_back({"FES2022", kFesNotice});
      }
      if (origin)
        for (const DbSource& c : x.all.candidates())
          if (r.bySource.count(c.id))
            g.metadata.push_back({"SURVEY_" + std::to_string(x.number[c.id]),
                                  SurveyLine(c) + ", " + std::to_string(r.bySource[c.id]) + " pixels" +
                                      CardLine(c.card, o.personal)});
      if (x.merged && !origin) g.metadata.push_back({"LICENCES_OF_SURVEYS_USED", LicenceCounts(x.used(r))});
    }
    return any ? geo::TileFill::Data : geo::TileFill::Empty;
  };
  if (!geo::WriteGeoTiffTiles(path, g, fill, err)) return false;
  if (x.merged) x.all.countLakes(r, cancel);
  r.lo = lo / 1000.0;
  r.hi = hi / 1000.0;
  r.width = g.tilesX * 256;
  r.height = g.tilesY * 256;
  if (progress) progress(1.f, pd::tr("écriture"));
  return true;
}

// ================================================================ XYZ
namespace {

// Ajoute v / 10^dec avec un point décimal (snprintf suivrait la langue du système : « 4,5 »)
void AddFixed(std::string& s, long long v, int dec) {
  char b[32];
  int n = 0;
  unsigned long long u = v < 0 ? 0ULL - (unsigned long long)v : (unsigned long long)v;
  do {
    b[n++] = (char)('0' + u % 10);
    u /= 10;
    if (n == dec) b[n++] = '.';
  } while (u || n < dec + 2);
  if (v < 0) s += '-';
  while (n) s += b[--n];
}

// Lignes « # » du début. Ce qui n'est connu qu'après la lecture (surfaces, cases par levé) occupe une place fixe : les lignes
// écrites avant les points et celles de la fin ont la même longueur
std::string XyzHeader(const Export& x, const SurveyExportOptions& o, int utm, const SurveyExportResult& r) {
  const DbSource& d = x.in->area();
  const bool geographic = o.coords == SurveyCoords::Wgs84;
  std::vector<std::string> head;
  if (x.merged) {
    if (x.simulated) head.push_back("SIMULATION: contains simulated data, not only real surveys");
    head.push_back("Merged surface of several surveys; overlaps: " + std::string(PriorityEnglish(o.priority)));
  } else {
    if (x.simulated) head.push_back("SIMULATION: simulated data, not a real survey");
    head.push_back("Survey: " + OneLine(d.name));
    head.push_back("Date recorded in BathyView: " + (d.date.empty() ? "unknown" : OneLine(d.date)));
  }
  head.push_back(geographic ? std::string("Coordinates: WGS84 longitude and latitude, decimal degrees (EPSG:4326)")
                 : utm ? "Coordinates: WGS84 / UTM zone " + std::to_string(utm % 100) + (utm >= 32700 ? "S" : "N") +
                             ", easting and northing in metres (EPSG:" + std::to_string(utm) + ")"
                       : std::string("Coordinates: WGS84 / Pseudo-Mercator, easting and northing in metres (EPSG:3857)"));
  head.push_back(o.elevation ? "Values: elevation in metres, positive up" : "Values: depth in metres, positive down");
  head.push_back(std::string("Vertical reference: ") + DatumEnglish(x.datum(o)));
  if (x.merged) {
    head.push_back("One point per pixel, at the pixel centre: value of the survey that has priority; coarser surveys are repeated "
                   "on finer pixels");
    head.push_back(o.interpolated ? "Interpolated pixels: included, fourth column 1 (0 = measured)" : "Interpolated pixels: excluded");
    head.push_back("Licences: no single licence, see each survey");
    if (!o.origin) {  // connu après la lecture : place prévue pour tous les levés de la zone
      std::string s = "Licences of the surveys used: ";
      const size_t room = s.size() + LicenceCounts(x.all.candidates()).size() + 16;
      s += LicenceCounts(x.used(r));
      s.resize(std::max(room, s.size()), ' ');
      head.push_back(s);
    }
    if (o.origin)
      for (const DbSource& c : x.all.candidates()) {
        const auto it = r.bySource.find(c.id);
        std::string n = std::to_string(it == r.bySource.end() ? 0 : it->second);
        n.insert(0, n.size() < 12 ? 12 - n.size() : 0, ' ');
        head.push_back("Survey number " + std::to_string(x.number.at(c.id)) + ":" + n + " pixels, " + SurveyLine(c) +
                       CardLine(c.card, o.personal));
      }
  } else {
    head.push_back(IsLiveSource(d) ? "One point per pixel, at the pixel centre: mean of the soundings of the pixel"
                                   : "One point per pixel, at the pixel centre: shoalest sounding of the pixel");
    head.push_back(o.interpolated ? "Interpolated pixels: included, last column 1 (0 = measured)" : "Interpolated pixels: excluded");
    head.push_back("Licence: " + SurveyLicenceEnglish(d.card));
    head.push_back("Instrument: " + OrUnknown(d.card.instrument));
    head.push_back(std::string("Method: ") + SurveyMethodEnglish(d.card.method));
    head.push_back(std::string(kSharingLabel) + ": " + SurveySharingEnglish(d.card));
    if (o.personal) {
      head.push_back("Author: " + OrUnknown(d.card.author));
      if (!d.card.remark.empty()) head.push_back("Remark: " + OneLine(d.card.remark));
    }
  }
  if (x.change) {
    constexpr size_t kSurfaces = 700;
    const std::string used = x.in->surfaces();
    std::string s = "Vertical surfaces: " + (used.empty() ? std::string("none needed") : OneLine(used));
    if (x.in->usesFes()) s += std::string(". ") + kFesNotice;
    if (s.size() > kSurfaces) {
      size_t n = kSurfaces;
      while (n && ((unsigned char)s[n] & 0xC0) == 0x80) --n;  // pas au milieu d'un caractère UTF-8
      s.resize(n);
    }
    s.resize(kSurfaces, ' ');
    head.push_back(s);
  }
  std::string b = "# " + VersionText(o.version) + " XYZ export, " + std::to_string(head.size() + 2) + " header lines\n";
  for (const std::string& h : head) b += "# " + h + "\n";
  b += geographic ? "# longitude latitude " : "# easting northing ";
  b += o.elevation ? "elevation" : "depth";
  if (o.interpolated) b += " interpolated";
  if (x.merged && o.origin) b += " survey";
  return b + "\n";
}

}  // namespace

bool ExportSurveyXyz(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                     std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel) {
  namespace util = bathycore::util;
  r = SurveyExportResult();
  err.clear();
  Export x;
  if (!x.open(db, o, err, cancel)) return false;
  CellReader& in = *x.in;
  if (in.tiles().empty()) return x.nothing(err);
  const bool geographic = o.coords == SurveyCoords::Wgs84, origin = x.merged && o.origin;
  const int utm = o.coords == SurveyCoords::Utm ? SurveyUtmEpsg(in.area()) : 0;
  const auto tooWide = [&]() {
    err = x.merged ? pd::tr("cette zone est trop étendue pour un seul fuseau UTM")
                   : pd::tr("ce levé est trop étendu pour un seul fuseau UTM");
    return false;
  };
  Crs crs;
  if (o.coords == SurveyCoords::Utm) {
    if (!utm) return tooWide();
    if (!Crs::Parse("EPSG:" + std::to_string(utm), crs, err)) return false;
  }
  std::string buf = XyzHeader(x, o, utm, r);
  const size_t headSize = buf.size();

  const std::string tmp = path + ".tmp";
  std::FILE* f = util::OpenUtf8(tmp, "wb");
  const auto failed = [&](const std::string& why) {
    err = util::Format(pd::tr("écriture impossible de {0} : {1}"), {path, why});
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
  const auto flush = [&]() {
    const bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    buf.clear();
    return ok;
  };
  if (!flush()) return failed(std::strerror(errno));

  const double pixel = 2 * kMercHalf / std::ldexp(256.0, in.level());
  const double step = 360.0 / std::ldexp(256.0, in.level());
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  size_t done = 0;
  DepthTile t;
  for (const auto& key : in.tiles()) {
    if (cancel && *cancel) { err = "Annulé"; return false; }
    if (progress) progress((float)done / (float)in.tiles().size(), pd::tr("écriture"));
    ++done;
    if (!in.read(key.first, key.second, t, r, err)) return false;
    for (int j = 0; j < 256; ++j) {
      const double gx = key.first * 256.0 + 0.5, gy = key.second * 256.0 + j + 0.5;
      double lon0 = 0, lat = 0;
      PixelToLonLat(in.level(), gx, gy, lon0, lat);
      for (int i = 0; i < 256; ++i) {
        const size_t k = (size_t)(j * 256 + i);
        if (t.v[k] == DepthTile::kEmpty) continue;
        const double lon = lon0 + i * step;
        if (geographic) {  // 8 décimales : environ 1 mm
          AddFixed(buf, std::llround(lon * 1e8), 8);
          buf += ' ';
          AddFixed(buf, std::llround(lat * 1e8), 8);
        } else {
          double e = (gx + i) * pixel - kMercHalf, n = kMercHalf - gy * pixel;
          if (utm && !crs.fromWGS84(lon, lat, e, n)) return tooWide();
          AddFixed(buf, std::llround(e * 1000), 3);
          buf += ' ';
          AddFixed(buf, std::llround(n * 1000), 3);
        }
        const int32_t mm = o.elevation ? -t.v[k] : t.v[k];
        lo = std::min(lo, mm);
        hi = std::max(hi, mm);
        buf += ' ';
        AddFixed(buf, mm, 3);
        if (o.interpolated) buf += t.isInterp((int)k) ? " 1" : " 0";
        if (x.merged) {
          const int64_t id = t.sourceAt((int)k);
          ++r.bySource[id];
          if (origin) buf += ' ' + std::to_string(x.number[id]);
        }
        buf += '\n';
        ++r.cells;
      }
    }
    if (!flush()) return failed(std::strerror(errno));
  }
  if (!r.cells) return x.nothing(err);
  if (x.merged || x.change) {
    buf = XyzHeader(x, o, utm, r);
    if (buf.size() != headSize) return failed(pd::tr("échec"));
    if (util::Seek64(f, 0, SEEK_SET) != 0 || !flush()) return failed(std::strerror(errno));
  }
  std::FILE* whole = f;
  f = nullptr;  // fermé par CommitFile
  std::string why;
  if (!util::CommitFile(whole, tmp, path, why)) return failed(why);
  if (x.merged) x.all.countLakes(r, cancel);
  r.lo = lo / 1000.0;
  r.hi = hi / 1000.0;
  if (progress) progress(1.f, pd::tr("écriture"));
  return true;
}

bool ExportSurvey(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                  std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel) {
  return o.format == SurveyFormat::Xyz ? ExportSurveyXyz(db, o, path, r, err, progress, cancel)
                                       : ExportSurveyGeoTiff(db, o, path, r, err, progress, cancel);
}

}  // namespace pd
