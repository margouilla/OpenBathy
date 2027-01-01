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

bool EstimateSurveyExport(const DbSource& d, const SurveyExportOptions& o, long long& width, long long& height,
                          long long& bytes) {
  width = height = bytes = 0;
  double gx0, gy0, gx1, gy1;
  LonLatToPixel(d.level, d.lonMin, d.latMax, gx0, gy0);
  LonLatToPixel(d.level, d.lonMax, d.latMin, gx1, gy1);
  if (o.box) {
    if (o.latMin > d.latMax || o.latMax < d.latMin || !LonOverlap(d.lonMin, d.lonMax, o.lonMin, o.lonMax)) return false;
    double lonW = d.lonMax, lonE = d.lonMin;  // réunion des parties communes (zone à cheval sur 180°)
    for (double k : {-360.0, 0.0, 360.0}) {
      const double a = std::max(d.lonMin, o.lonMin + k), b = std::min(d.lonMax, o.lonMax + k);
      if (a <= b) { lonW = std::min(lonW, a); lonE = std::max(lonE, b); }
    }
    LonLatToPixel(d.level, lonW, std::min(d.latMax, o.latMax), gx0, gy0);
    LonLatToPixel(d.level, lonE, std::max(d.latMin, o.latMin), gx1, gy1);
  }
  width = ((long long)std::floor(gx1 / 256) - (long long)std::floor(gx0 / 256) + 1) * 256;
  height = ((long long)std::floor(gy1 / 256) - (long long)std::floor(gy0 / 256) + 1) * 256;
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

// ================================================================ lecture
bool SurveyReader::inBox(double lon, double lat) const {
  return lat >= opt_.latMin && lat <= opt_.latMax && LonOverlap(lon, lon, opt_.lonMin, opt_.lonMax);
}

bool SurveyReader::open(BathyDb& db, const SurveyExportOptions& o, std::string& err, const std::atomic<bool>* cancel) {
  db_ = &db;
  opt_ = o;
  keys_.clear();
  origins_ = 0;
  models_.clear();
  own_.reset();
  out_.reset();
  const DbSource* s = db.source(o.id);
  if (!s) {
    err = pd::tr("Source absente de la base");
    return false;
  }
  src_ = *s;
  const Datum own = SurveyOwnDatum(src_);
  change_ = !o.ownDatum && o.datum != own;
  if (change_) {
    if (!SurveyOtherDatums(src_).has(o.datum)) {
      err = pd::tr("Ce levé ne peut être exporté que dans sa référence");
      return false;
    }
  }
  if (!db.sourceTiles(o.id, keys_, err)) return false;
  if (o.box)
    for (auto it = keys_.begin(); it != keys_.end();) {
      double lonW, lonE, latS, latN;
      TileBounds(src_.level, it->first, it->second, lonW, lonE, latS, latN);
      const bool in = latS <= o.latMax && latN >= o.latMin && LonOverlap(lonW, lonE, o.lonMin, o.lonMax);
      if (in) ++it;
      else it = keys_.erase(it);
    }
  if (src_.datum == (int)Datum::Legacy) return true;  // déjà au zéro des cartes : valeurs telles quelles
  // surface du levé : celle de l'import, jamais recalculée ici (une surface perdue donne un refus, pas un écart nul)
  if (DatumHasSurface(own)) own_ = std::make_unique<DatumSampler>(db.datumStore(), own);
  if (change_ && DatumHasSurface(o.datum)) {
    if (!keys_.empty()) {
      double w = 1e9, e = -1e9, so = 1e9, n = -1e9;
      for (const auto& k : keys_) {
        double lonW, lonE, latS, latN;
        TileBounds(src_.level, k.first, k.second, lonW, lonE, latS, latN);
        w = std::min(w, lonW); e = std::max(e, lonE); so = std::min(so, latS); n = std::max(n, latN);
      }
      // bornes de la source : une tuile grossière déborde largement du levé
      w = std::max(w, src_.lonMin - 0.01); e = std::min(e, src_.lonMax + 0.01);
      so = std::max(so, src_.latMin - 0.01); n = std::min(n, src_.latMax + 0.01);
      if (w < e && so < n && !db.ensureDatum(o.datum, w, e, so, n, err, cancel)) return false;
    }
    out_ = std::make_unique<DatumSampler>(db.datumStore(), o.datum);
  }
  return true;
}

bool SurveyReader::read(int x, int y, DepthTile& t, long long& interpolated, std::string& err) {
  if (!db_->readSourceTile(src_.id, x, y, t)) {
    err = pd::tr("Tuile du levé illisible dans la base");
    return false;
  }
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
        ++interpolated;
        if (!opt_.interpolated) { v = DepthTile::kEmpty; continue; }
      }
      int64_t z = v;
      const auto missing = [&](Datum d) {
        err = change_ ? std::string(pd::tr("le lien avec la référence du levé manque sur une partie de la zone"))
                      : pd::tr("surface de référence absente de la base : ") + DatumName(d);
        return false;
      };
      if (own_) {
        const double S = own_->at(lon, lat, change_ ? &origins_ : nullptr);
        if (std::isnan(S) || (change_ && !own_->linked(lon, lat))) return missing(SurveyOwnDatum(src_));
        z -= std::llround(S * 1000.0);
      }
      if (change_) {  // profondeur_NM = z + S_levé ; profondeur demandée = profondeur_NM − S demandée
        z = v;
        if (out_) {
          const double S = out_->at(lon, lat, &origins_);
          if (std::isnan(S) || !out_->linked(lon, lat)) return missing(opt_.datum);
          z -= std::llround(S * 1000.0);
        }
        if (i == 0 || i == 255 || i == 128) {
          for (DatumSampler* s : {own_.get(), out_.get()})
            if (s) {
              const std::string m = s->modelAt(lon, lat);
              if (!m.empty()) models_.insert(m);
            }
        }
      }
      v = (int32_t)z;
    }
  }
  return true;
}

std::string SurveyReader::surfaces() const {
  if (!change_) return std::string();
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

// ================================================================ GeoTIFF
std::string SurveyDescription(const DbSource& d, const SurveyExportOptions& o) {
  const bool change = !o.ownDatum && o.datum != SurveyOwnDatum(d);
  std::string s;
  if (IsSimulatedSource(d)) s += "SIMULATION: simulated data, not a real survey | ";
  s += "Survey: " + d.name + " | Date recorded in BathyView: " + (d.date.empty() ? "unknown" : d.date);
  s += o.elevation ? " | Elevation in metres, positive up" : " | Depth in metres, positive down";
  s += std::string(" | Vertical reference: ") + DatumEnglish(change ? o.datum : SurveyOwnDatum(d));
  s += IsLiveSource(d) ? " | Cell value: mean of the soundings" : " | Cell value: shoalest sounding";
  s += o.interpolated ? " | Interpolated cells: included, band 2 = 1" : " | Interpolated cells: excluded";
  s += " | Licence: unknown to BathyView | " + VersionText(o.version);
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

bool ExportSurveyGeoTiff(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                         std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel) {
  r = SurveyExportResult();
  err.clear();
  SurveyReader in;
  if (!in.open(db, o, err, cancel)) return false;
  const auto& keys = in.tiles();
  const auto nothing = [&]() {
    err = pd::tr("aucune case à exporter dans cette zone");
    return false;
  };
  if (keys.empty()) return nothing();
  int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
  for (const auto& k : keys) {
    x0 = std::min(x0, k.first); x1 = std::max(x1, k.first);
    y0 = std::min(y0, k.second); y1 = std::max(y1, k.second);
  }
  geo::GeoTiffTiles g;
  g.tilesX = x1 - x0 + 1;
  g.tilesY = y1 - y0 + 1;
  g.pixel = 2 * kMercHalf / std::ldexp(256.0, in.level());
  g.xWest = x0 * 256.0 * g.pixel - kMercHalf;
  g.yNorth = kMercHalf - y0 * 256.0 * g.pixel;
  g.bands = o.interpolated ? 2 : 1;
  g.dataTiles = (int64_t)keys.size();
  g.description = SurveyDescription(in.source(), o);
  g.bandNames = {o.elevation ? "Elevation" : "Depth"};
  if (o.interpolated) g.bandNames.push_back("Interpolated (1) or measured (0)");
  g.bandUnits = {"m"};
  // surfaces relevées pendant la lecture : la table des métadonnées n'est écrite qu'après les tuiles
  const bool change = !o.ownDatum && o.datum != SurveyOwnDatum(in.source());
  const DbSource& d = in.source();
  g.metadata = {{"SURVEY", d.name},
                {"SURVEY_DATE_IN_BATHYVIEW", d.date.empty() ? "unknown" : d.date},
                {"SIMULATED", IsSimulatedSource(d) ? "YES" : "NO"},
                {"VALUES", o.elevation ? "elevation, metres, positive up" : "depth, metres, positive down"},
                {"VERTICAL_REFERENCE", DatumEnglish(change ? o.datum : SurveyOwnDatum(d))},
                {"CELL_VALUE", IsLiveSource(d) ? "mean of the soundings of the cell, at the cell centre"
                                               : "shoalest sounding of the cell, at the cell centre"},
                {"INTERPOLATED_CELLS", o.interpolated ? "included, marked 1 in band 2" : "excluded"},
                {"GRID_GAPS", "cells filled between two nodes of a gridded survey count as measured"},
                {"LICENCE", "unknown to BathyView"},
                {"SOFTWARE", VersionText(o.version)}};
  int32_t lo = INT32_MAX, hi = INT32_MIN;
  size_t done = 0;
  DepthTile t;
  const auto fill = [&](int tx, int ty, std::vector<float>& px, std::string& e) {
    if (cancel && *cancel) { e = "Annulé"; return geo::TileFill::Stop; }
    const int x = x0 + tx, y = y0 + ty;
    if (!keys.count({x, y})) return geo::TileFill::Empty;
    if (progress) progress((float)done / (float)keys.size(), pd::tr("écriture"));
    ++done;
    if (!in.read(x, y, t, r.interpolated, e)) return geo::TileFill::Stop;
    if (change && done == keys.size()) {
      g.metadata.push_back({"VERTICAL_SURFACES", in.surfaces()});
      if (in.usesFes())
        g.metadata.push_back({"FES2022", kFesNotice});
    }
    bool any = false;
    for (int k = 0; k < DepthTile::kN; ++k) {
      if (t.v[(size_t)k] == DepthTile::kEmpty) continue;
      const int32_t mm = o.elevation ? -t.v[(size_t)k] : t.v[(size_t)k];
      lo = std::min(lo, mm);
      hi = std::max(hi, mm);
      px[(size_t)k] = (float)(mm / 1000.0);
      if (o.interpolated) px[(size_t)(DepthTile::kN + k)] = t.isInterp(k) ? 1.f : 0.f;
      ++r.cells;
      any = true;
    }
    if (done == keys.size() && !r.cells) {  // rien d'écrit : pas de fichier
      nothing();
      e = err;
      return geo::TileFill::Stop;
    }
    return any ? geo::TileFill::Data : geo::TileFill::Empty;
  };
  if (!geo::WriteGeoTiffTiles(path, g, fill, err)) return false;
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

std::string OneLine(std::string s) {
  for (char& c : s)
    if ((unsigned char)c < 0x20) c = ' ';
  return s;
}

}  // namespace

bool ExportSurveyXyz(BathyDb& db, const SurveyExportOptions& o, const std::string& path, SurveyExportResult& r,
                     std::string& err, const DbProgress& progress, const std::atomic<bool>* cancel) {
  namespace util = bathycore::util;
  r = SurveyExportResult();
  err.clear();
  SurveyReader in;
  if (!in.open(db, o, err, cancel)) return false;
  const DbSource& d = in.source();
  const bool geographic = o.coords == SurveyCoords::Wgs84;
  const int utm = o.coords == SurveyCoords::Utm ? SurveyUtmEpsg(d) : 0;
  Crs crs;
  if (o.coords == SurveyCoords::Utm) {
    if (!utm) {
      err = pd::tr("ce levé est trop étendu pour un seul fuseau UTM");
      return false;
    }
    if (!Crs::Parse("EPSG:" + std::to_string(utm), crs, err)) return false;
  }
  const bool change = !o.ownDatum && o.datum != SurveyOwnDatum(d);

  std::vector<std::string> head;
  if (IsSimulatedSource(d)) head.push_back("SIMULATION: simulated data, not a real survey");
  head.push_back("Survey: " + OneLine(d.name));
  head.push_back("Date recorded in BathyView: " + (d.date.empty() ? "unknown" : OneLine(d.date)));
  head.push_back(geographic ? std::string("Coordinates: WGS84 longitude and latitude, decimal degrees (EPSG:4326)")
                 : utm ? "Coordinates: WGS84 / UTM zone " + std::to_string(utm % 100) + (utm >= 32700 ? "S" : "N") +
                             ", easting and northing in metres (EPSG:" + std::to_string(utm) + ")"
                       : std::string("Coordinates: WGS84 / Pseudo-Mercator, easting and northing in metres (EPSG:3857)"));
  head.push_back(o.elevation ? "Values: elevation in metres, positive up" : "Values: depth in metres, positive down");
  head.push_back(std::string("Vertical reference: ") + DatumEnglish(change ? o.datum : SurveyOwnDatum(d)));
  head.push_back(IsLiveSource(d) ? "One point per cell, at the cell centre: mean of the soundings of the cell"
                                 : "One point per cell, at the cell centre: shoalest sounding of the cell");
  head.push_back(o.interpolated ? "Interpolated cells: included, last column 1 (0 = measured)" : "Interpolated cells: excluded");
  head.push_back("Licence: unknown to BathyView");
  // surfaces connues après la lecture seulement : ligne de longueur fixe, remplie à la fin
  constexpr size_t kSurfaces = 700;
  const size_t lines = head.size() + 2 + (change ? 1 : 0);
  std::string buf = "# " + VersionText(o.version) + " XYZ export, " + std::to_string(lines) + " header lines\n";
  for (const std::string& h : head) buf += "# " + h + "\n";
  const size_t surfacesAt = buf.size();
  if (change) buf += "#" + std::string(kSurfaces - 1, ' ') + "\n";
  buf += geographic ? "# longitude latitude " : "# easting northing ";
  buf += o.elevation ? "elevation" : "depth";
  buf += o.interpolated ? " interpolated\n" : "\n";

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
    if (!in.read(key.first, key.second, t, r.interpolated, err)) return false;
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
          double x = (gx + i) * pixel - kMercHalf, y = kMercHalf - gy * pixel;
          if (utm && !crs.fromWGS84(lon, lat, x, y)) {
            err = pd::tr("ce levé est trop étendu pour un seul fuseau UTM");
            return false;
          }
          AddFixed(buf, std::llround(x * 1000), 3);
          buf += ' ';
          AddFixed(buf, std::llround(y * 1000), 3);
        }
        const int32_t mm = o.elevation ? -t.v[k] : t.v[k];
        lo = std::min(lo, mm);
        hi = std::max(hi, mm);
        buf += ' ';
        AddFixed(buf, mm, 3);
        if (o.interpolated) buf += t.isInterp((int)k) ? " 1" : " 0";
        buf += '\n';
        ++r.cells;
      }
    }
    if (!flush()) return failed(std::strerror(errno));
  }
  if (!r.cells) {
    err = pd::tr("aucune case à exporter dans cette zone");
    return false;
  }
  if (change) {
    std::string s = "# Vertical surfaces: " + OneLine(in.surfaces());
    if (in.usesFes()) s += std::string(". ") + kFesNotice;
    if (s.size() > kSurfaces) {
      size_t n = kSurfaces;
      while (n && ((unsigned char)s[n] & 0xC0) == 0x80) --n;  // pas au milieu d'un caractère UTF-8
      s.resize(n);
    }
    s.resize(kSurfaces, ' ');
    buf = s;
    if (util::Seek64(f, (int64_t)surfacesAt, SEEK_SET) != 0 || !flush()) return failed(std::strerror(errno));
  }
  std::FILE* whole = f;
  f = nullptr;  // fermé par CommitFile
  std::string why;
  if (!util::CommitFile(whole, tmp, path, why)) return failed(why);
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
