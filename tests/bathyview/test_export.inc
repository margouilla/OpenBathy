// OpenBathy - BathyView : essais de l'export d'un levé en GeoTIFF et en XYZ (T22, T23)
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

// Inclus par test_core.cpp. Base fabriquée (aucune donnée réelle), surfaces de référence rangées directement dans son
// fichier : écart en pente (vrai lien) à l'ouest, « non défini » à l'est. Levé sur plusieurs cellules et fichiers,
// relu par le lecteur GeoTIFF général de BathyView et comparé case par case à la base ; chaque référence ; interpolé ;
// simulé ; moyenne du direct ; zone ; chemin accentué ; annulation ; fichier existant ; disque refusé ; BigTIFF.

namespace export_test {
constexpr double kTilt = 0.4;                       // pente des surfaces (m par degré)
inline double Cd(double lon) { return 3.0 + kTilt * (lon + 5.0); }
inline double Lat(double lon) { return 3.5 + kTilt * (lon + 5.0); }
inline double Ell(double lon) { return 50.0 + kTilt * (lon + 5.0); }

// Première bande d'un fichier : (x, y) global du niveau → valeur en mm ; colonne et ligne du monde d'après la position
inline bool Read(const std::string& path, int level, std::map<std::pair<long long, long long>, long long>& out,
                 GeoTiffInfo* info = nullptr) {
  GeoTiff t;
  std::string err;
  if (!t.open(path, err)) { std::printf("%s\n", err.c_str()); return false; }
  const GeoTiffInfo& G = t.info();
  if (info) *info = G;
  const double half = 20037508.342789244, px = 2 * half / std::ldexp(256.0, level);
  if (G.crsDef != "EPSG:3857" || std::fabs(G.dx - px) > 1e-9 || std::fabs(G.dy - px) > 1e-9) return false;
  const long long x0 = std::llround((G.x0 + half) / px), y0 = std::llround((half - G.y0) / px);
  if (std::fabs(G.x0 + half - (double)x0 * px) > 1e-6 || std::fabs(half - G.y0 - (double)y0 * px) > 1e-6) return false;
  out.clear();
  std::vector<float> row((size_t)G.width);
  for (int r = 0; r < G.height; ++r) {
    if (!t.readRow(r, row.data(), err)) { std::printf("%s\n", err.c_str()); return false; }
    for (int c = 0; c < G.width; ++c)
      if (!std::isnan(row[(size_t)c])) out[{x0 + c, y0 + r}] = std::llround((double)row[(size_t)c] * 1000);
  }
  return true;
}
}  // namespace export_test

int TestExport() {
  namespace fs = std::filesystem;
  namespace x = export_test;
  using Cells = std::map<std::pair<long long, long long>, long long>;
  const fs::path dir = fs::temp_directory_path() / fs::u8path(u8"bathyview_export_é");
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir / "base");
  fs::create_directories(dir / "sortie");
  const std::string folder = (dir / "base").u8string();
  std::string err;
  const auto file = [&](const char* n) { return (dir / "sortie" / fs::u8path(n)).u8string(); };
  const auto files = [&]() {
    size_t n = 0;
    for (const auto& e : fs::directory_iterator(dir / "sortie")) { (void)e; ++n; }
    return n;
  };
  BathyDb db;
  CHECK(db.open(folder, err));
  {  // surfaces : lien connu à l'ouest de 4,25° W ; à l'est, zéro des cartes « non défini » et pas de LAT
    DatumStore& st = db.datumStore();
    CHECK(st.begin(err));
    for (double lon = -5.5; lon < -3.5; lon += 0.25)
      for (double lat = 47.5; lat < 49.0; lat += 0.25) {
        int tx, ty;
        double lonW, latS;
        DatumStore::TileOf(lon + 0.1, lat + 0.1, tx, ty);
        DatumStore::TileBox(tx, ty, lonW, latS);
        const bool known = lon < -4.25;
        for (Datum k : {Datum::Cd, Datum::Lat, Datum::Ell}) {
          if (k == Datum::Lat && !known) continue;
          DatumStore::Tile T;
          T.origin = k == Datum::Cd ? (known ? kOrigBathyElli : kOrigNone) : k == Datum::Lat ? kOrigFes : kOrigMss;
          if (k == Datum::Ell) T.model = "essai";
          for (int j = 0; j < kDatumTileN; ++j)
            for (int i = 0; i < kDatumTileN; ++i) {
              const double lo = lonW + (double)i / kDatumPerDeg;
              T.v.push_back((float)(k == Datum::Cd ? (known ? x::Cd(lo) : 0.0) : k == Datum::Lat ? x::Lat(lo) : x::Ell(lo)));
            }
          CHECK(st.put(k, tx, ty, T, err));
        }
      }
    CHECK(st.commit(err));
  }
  const auto cloud = [](double lon0, double lon1, double lat0, double lat1, double step) {
    PointCloud pc;
    for (double la = lat0; la <= lat1; la += step)
      for (double lo = lon0; lo <= lon1; lo += step) pc.add(lo, la, (float)(20 + 30 * std::sin(lo * 90) * std::cos(la * 70)));
    pc.computeBounds();
    return pc;
  };
  const auto import = [&](const PointCloud& pc, const char* name, Datum d, double interpD, int64_t& id) {
    DbSource m;
    m.name = name;
    m.path = "C:/Users/quelqu'un/secret/" + m.name;
    m.date = "2025-06-14";
    m.res = 20;
    m.datum = (int)d;
    m.interpD = interpD;
    m.params = "vrefDirect=C:/Users/quelqu'un/secret\n";
    return db.importCloud(pc, m, false, DbPriority::ResolutionDate, err, nullptr, nullptr, &id);
  };
  // levé à cheval sur quatre cellules de 0,25° (quatre fichiers), sondes éloignées : cases vides et cases interpolées
  const PointCloud A = cloud(-4.52, -4.48, 48.23, 48.27, 0.0006);
  int64_t ia = 0, im = 0, il = 0, ie = 0, in = 0, iz = 0;
  CHECK(import(A, "levé & <A>.xyz", Datum::Cd, 150, ia));
  CHECK(import(cloud(-4.42, -4.41, 48.10, 48.11, 0.0002), "M", Datum::Msl, 0, im));
  CHECK(import(cloud(-4.42, -4.41, 48.12, 48.13, 0.0002), "L", Datum::Lat, 0, il));
  CHECK(import(cloud(-4.42, -4.41, 48.14, 48.15, 0.0002), "E", Datum::Ell, 0, ie));
  CHECK(import(cloud(-4.05, -4.04, 48.10, 48.11, 0.0002), "N", Datum::Cd, 0, in));  // zéro non défini
  CHECK(import(cloud(-4.42, -4.41, 48.16, 48.17, 0.0002), "Z", Datum::Free, 0, iz));
  size_t pdb = 0;
  for (const auto& e : fs::directory_iterator(dir / "base")) pdb += e.path().extension() == ".pdb";
  CHECK(pdb >= 5);

  // cases attendues, lues directement dans la base ; `shift` : S de la référence demandée (m), selon la longitude
  const auto expected = [&](int64_t id, const std::function<double(double)>& shift, bool interp, int sign, Cells& out,
                            long long* nInterp = nullptr) {
    out.clear();
    if (nInterp) *nInterp = 0;
    std::set<std::pair<int, int>> keys;
    if (!db.sourceTiles(id, keys, err)) return false;
    const int z = db.source(id)->level;
    for (const auto& k : keys) {
      DepthTile t;
      if (!db.readSourceTile(id, k.first, k.second, t)) return false;
      for (int q = 0; q < DepthTile::kN; ++q) {
        if (t.v[(size_t)q] == DepthTile::kEmpty) continue;
        if (t.isInterp(q)) {
          if (nInterp) ++*nInterp;
          if (!interp) continue;
        }
        const long long px = k.first * 256LL + (q & 255), py = k.second * 256LL + (q >> 8);
        double lon, lat;
        PixelToLonLat(z, (double)px + 0.5, (double)py + 0.5, lon, lat);
        out[{px, py}] = sign * (t.v[(size_t)q] - std::llround(shift(lon) * 1000));
      }
    }
    return true;
  };
  const auto near1 = [](const Cells& a, const Cells& b) {  // mêmes cases, valeurs à 1 mm près (arrondi de S)
    if (a.size() != b.size() || a.empty()) return false;
    auto i = b.begin();
    for (const auto& c : a) {
      if (c.first != i->first || std::llabs(c.second - i->second) > 1) return false;
      ++i;
    }
    return true;
  };
  SurveyExportOptions o;
  SurveyExportResult r;
  Cells got, want;
  GeoTiffInfo info;
  o.id = ia;
  o.version = "0.0.0";
  long long nInterp = 0;
  const int za = db.source(ia)->level;
  // référence du levé, altitudes, interpolé exclu ; fichier existant remplacé
  const std::string pa = file(u8"levé é.tif");
  CHECK(bathycore::util::WriteFileReplace(pa, "ancien", err));
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err));
  CHECK(expected(ia, x::Cd, false, -1, want, &nInterp) && x::Read(pa, za, got, &info) && near1(got, want));
  CHECK(r.cells == (long long)want.size() && r.interpolated == nInterp && nInterp > 1000 && files() == 1);
  CHECK(info.samples == 1 && info.bits == 32 && info.sampleFormat == 3 && info.width == r.width && r.lo < r.hi);
  {  // valeurs d'origine retrouvées : chaque case contient la plus faible sonde du fichier, à 2 mm près
    std::map<std::pair<long long, long long>, float> low;
    for (size_t k = 0; k < A.size(); ++k) {
      double gx, gy;
      LonLatToPixel(za, A.lon(k), A.lat(k), gx, gy);
      auto p = low.emplace(std::make_pair((long long)std::floor(gx), (long long)std::floor(gy)), A.z[k]);
      if (!p.second) p.first->second = std::min(p.first->second, A.z[k]);
    }
    CHECK(low.size() == got.size());
    for (const auto& c : low) CHECK(got.count(c.first) && std::fabs((double)got[c.first] / 1000 + c.second) < 0.0025);
    long long w, h, b;
    CHECK(EstimateSurveyExport(*db.source(ia), o, w, h, b) && w == r.width && h == r.height && b == w * h * 4);
  }
  std::string bytes;
  CHECK(bathycore::util::ReadWholeFile(pa, bytes));
  CHECK(bytes.find("secret") == std::string::npos && bytes.find("Users") == std::string::npos);  // aucun chemin
  CHECK(bytes.find(u8"Survey: levé & <A>.xyz | Date recorded in BathyView: 2025-06-14 | Elevation in metres, positive up | "
                   "Vertical reference: chart datum | Cell value: shoalest sounding | Interpolated cells: excluded | "
                   "Licence: unknown to BathyView | BathyView 0.0.0") != std::string::npos);
  CHECK(bytes.find("&amp;amp; &amp;lt;A&amp;gt;") != std::string::npos && bytes.find("SIMULATION") == std::string::npos);
  // interpolé inclus : deux bandes ; profondeurs
  o.interpolated = true;
  o.elevation = false;
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err));
  CHECK(expected(ia, x::Cd, true, 1, want) && x::Read(pa, za, got, &info) && near1(got, want));
  CHECK(info.samples == 2 && info.planar == 2 && r.interpolated == nInterp && r.cells == (long long)want.size());
  o.interpolated = false;
  // autres références du même levé
  o.ownDatum = false;
  o.datum = Datum::Msl;
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && expected(ia, [](double) { return 0.0; }, false, 1, want));
  CHECK(x::Read(pa, za, got) && near1(got, want));
  CHECK(bathycore::util::ReadWholeFile(pa, bytes) && bytes.find("BathyElli v2.1 (Shom)") != std::string::npos);
  o.datum = Datum::Lat;
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && expected(ia, x::Lat, false, 1, want) && x::Read(pa, za, got) && near1(got, want));
  CHECK(bathycore::util::ReadWholeFile(pa, bytes) && bytes.find("made freely available by AVISO") != std::string::npos);
  o.datum = Datum::Ell;
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && expected(ia, x::Ell, false, 1, want) && x::Read(pa, za, got) && near1(got, want));
  CHECK(bathycore::util::ReadWholeFile(pa, bytes) && bytes.find("mean sea surface essai") != std::string::npos);
  // chaque référence d'origine, dans la sienne puis au zéro des cartes
  const struct { int64_t id; double (*s)(double); } own[] = {
      {im, [](double) { return 0.0; }}, {il, x::Lat}, {ie, x::Ell}, {in, [](double) { return 0.0; }}, {iz, [](double) { return 0.0; }}};
  for (const auto& c : own) {
    o.id = c.id;
    o.ownDatum = true;
    CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && expected(c.id, c.s, false, 1, want));
    CHECK(x::Read(pa, db.source(c.id)->level, got) && near1(got, want));
    if (c.id == in || c.id == iz) continue;
    o.ownDatum = false;
    o.datum = Datum::Cd;
    CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && expected(c.id, x::Cd, false, 1, want));
    CHECK(x::Read(pa, db.source(c.id)->level, got) && near1(got, want));
  }
  // lien manquant (zéro non défini), lac, base ancienne : refus, rien d'écrit, fichier existant intact
  std::string before, after;
  CHECK(bathycore::util::ReadWholeFile(pa, before));
  o.ownDatum = false;
  o.id = in;
  for (Datum k : {Datum::Msl, Datum::Ell}) {
    o.datum = k;
    CHECK(!ExportSurveyGeoTiff(db, o, pa, r, err) && err.find("le lien") == 0);
  }
  o.id = iz;
  CHECK(!ExportSurveyGeoTiff(db, o, pa, r, err) && !err.empty());
  CHECK(SurveyOtherDatums(*db.source(iz)).empty() && SurveyOtherDatums(*db.source(ia)).size() == 3);
  DbSource old = *db.source(ia);
  old.datum = (int)Datum::Legacy;
  CHECK(SurveyOtherDatums(old).empty() && SurveyOwnDatum(old) == Datum::Cd);
  // annulation pendant la première tuile
  o = SurveyExportOptions();
  o.id = ia;
  std::atomic<bool> stop{false};
  int calls = 0;
  CHECK(!ExportSurveyGeoTiff(db, o, pa, r, err, [&](float, const std::string&) { ++calls; stop = true; }, &stop));
  CHECK(err == "Annulé" && calls == 1);
  // exception (mémoire épuisée) : rien de laissé
  bool thrown = false;
  try {
    ExportSurveyGeoTiff(db, o, pa, r, err, [&](float, const std::string&) { throw std::bad_alloc(); });
  } catch (const std::bad_alloc&) { thrown = true; }
  CHECK(thrown);
  CHECK(!ExportSurveyGeoTiff(db, o, file("absent/x.tif"), r, err) && !err.empty());
  CHECK(bathycore::util::ReadWholeFile(pa, after) && after == before && files() == 1);
  // zone : cases dont le centre est dans l'emprise, longitudes de la carte à 360° près
  o.box = true;
  o.lonMin = -4.507 + 360; o.lonMax = -4.493 + 360; o.latMin = 48.244; o.latMax = 48.256;
  CHECK(ExportSurveyGeoTiff(db, o, pa, r, err) && x::Read(pa, za, got) && expected(ia, x::Cd, false, -1, want));
  for (auto it = want.begin(); it != want.end();) {
    double lon, lat;
    PixelToLonLat(za, (double)it->first.first + 0.5, (double)it->first.second + 0.5, lon, lat);
    if (lon < -4.507 || lon > -4.493 || lat < 48.244 || lat > 48.256) it = want.erase(it);
    else ++it;
  }
  CHECK(near1(got, want));
  long long w, h, b;
  CHECK(EstimateSurveyExport(*db.source(ia), o, w, h, b) && w >= r.width && h >= r.height && w <= r.width + 512);
  o.latMin = 10; o.latMax = 11;
  CHECK(!EstimateSurveyExport(*db.source(ia), o, w, h, b));
  CHECK(!ExportSurveyGeoTiff(db, o, file("vide.tif"), r, err) && files() == 1);
  // direct simulé : moyenne, SIMULATION dans le fichier ; nom proposé
  DbSource live;
  live.name = "Direct 2026-11-26 10:00 SIMULATION";
  live.path = std::string(kLivePathPrefix) + "s1";
  live.params = "live=1\nsession=s1\nsimulated=1\n";
  live.datum = (int)Datum::Free;
  const std::string text = SurveyDescription(live, o);
  CHECK(text.find("SIMULATION") == 0 && text.find("mean of the soundings") != std::string::npos);
  CHECK(text.find("not tied to a sea level") != std::string::npos && text.find("s1") == std::string::npos);
  CHECK(SurveyFileName(live) == "Direct 2026-11-26 10-00" && SurveyFileName(*db.source(ia)) == u8"levé & -A-");
  live.name = "zone 1.25";
  CHECK(SurveyFileName(live) == "zone 1.25");
  // XYZ (T23) : chaque système de coordonnées, relu et comparé case par case à la base ; une virgule décimale du système
  // ne doit pas passer dans le fichier
  const char* const oldLocale = std::setlocale(LC_NUMERIC, nullptr);
  const std::string locale = oldLocale ? oldLocale : "C";
  for (const char* l : {"fr_FR.UTF-8", "French_France.1252", "de_DE.UTF-8"})
    if (std::setlocale(LC_NUMERIC, l)) break;
  const std::string px = file(u8"levé é.xyz");
  const auto readXyz = [&](const SurveyExportOptions& q, const std::string& p, int level, Cells& out, long long& interp,
                           std::string& head) {
    std::string text;
    Crs crs;
    if (!bathycore::util::ReadWholeFile(p, text)) return false;
    if (q.coords == SurveyCoords::Utm && !Crs::Parse("EPSG:" + std::to_string(SurveyUtmEpsg(*db.source(q.id))), crs, err))
      return false;
    out.clear();
    head.clear();
    interp = 0;
    int nHead = 0;
    size_t b0 = 0;
    while (b0 < text.size()) {
      const size_t e0 = text.find('\n', b0);
      if (e0 == std::string::npos) return false;  // dernière ligne finie
      const std::string line = text.substr(b0, e0 - b0);
      b0 = e0 + 1;
      if (line[0] == '#') {
        if (!out.empty()) return false;
        head += line + "\n";
        ++nHead;
        continue;
      }
      if (line.find(',') != std::string::npos) return false;
      double v[4];
      int n = 0;
      const char *c = line.data(), *ce = c + line.size();
      while (n < 4 && bathycore::util::ParseNumberAt(c, ce, v[n])) ++n;
      if (n != (q.interpolated ? 4 : 3)) return false;
      double lon = v[0], lat = v[1], gx, gy;
      if (q.coords == SurveyCoords::Utm && !crs.toWGS84(v[0], v[1], lon, lat)) return false;
      if (q.coords == SurveyCoords::WebMercator) {
        const double half = 20037508.342789244, cell = 2 * half / std::ldexp(256.0, level);
        gx = (v[0] + half) / cell;
        gy = (half - v[1]) / cell;
      } else {
        LonLatToPixel(level, lon, lat, gx, gy);
      }
      // centre de la case, à 1 % de case près
      if (std::fabs(gx - std::floor(gx) - 0.5) > 0.01 || std::fabs(gy - std::floor(gy) - 0.5) > 0.01) return false;
      if (!out.emplace(std::make_pair((long long)std::floor(gx), (long long)std::floor(gy)), std::llround(v[2] * 1000)).second)
        return false;
      if (q.interpolated) interp += v[3] == 1;
    }
    return head.find(" XYZ export, " + std::to_string(nHead) + " header lines\n") != std::string::npos;
  };
  const size_t nFiles = files();
  std::string head;
  long long marked = 0, points = 0;
  CHECK(SurveyUtmEpsg(*db.source(ia)) == 32630);
  for (const SurveyCoords c : {SurveyCoords::Wgs84, SurveyCoords::WebMercator, SurveyCoords::Utm})
    for (const bool interp : {false, true}) {
      o = SurveyExportOptions();
      o.id = ia;
      o.version = "0.0.0";
      o.format = SurveyFormat::Xyz;
      o.coords = c;
      o.interpolated = interp;
      CHECK(ExportSurvey(db, o, px, r, err) && expected(ia, x::Cd, interp, -1, want));
      CHECK(readXyz(o, px, za, got, marked, head) && near1(got, want));
      CHECK(r.cells == (long long)want.size() && r.interpolated == nInterp && marked == (interp ? nInterp : 0));
      CHECK(EstimateSurveyXyz(*db.source(ia), o, points, b) && points >= r.cells && b >= bathycore::util::FileSize(px));
      CHECK(head.find(c == SurveyCoords::Wgs84 ? "EPSG:4326" : c == SurveyCoords::Utm ? "UTM zone 30N" : "EPSG:3857") !=
            std::string::npos);
    }
  std::setlocale(LC_NUMERIC, locale.c_str());
  CHECK(head.find(u8"# Survey: levé & <A>.xyz\n") != std::string::npos && head.find("secret") == std::string::npos);
  CHECK(head.find("# Vertical reference: chart datum\n") != std::string::npos && head.find("SIMULATION") == std::string::npos);
  // autre référence : surfaces et mention de FES2022 dans une ligne de longueur fixe ; profondeurs
  o.coords = SurveyCoords::Wgs84;
  o.interpolated = false;
  o.elevation = false;
  o.ownDatum = false;
  o.datum = Datum::Lat;
  CHECK(ExportSurvey(db, o, px, r, err) && expected(ia, x::Lat, false, 1, want));
  CHECK(readXyz(o, px, za, got, marked, head) && near1(got, want));
  CHECK(head.find("# Vertical surfaces: BathyElli v2.1 (Shom) + FES2022b") != std::string::npos);
  CHECK(head.find("made freely available by AVISO. Depths converted by BathyView.") != std::string::npos);
  {  // relu par l'import de BathyView : les lignes « # » sont sautées
    PointCloud back;
    LoadOptions lo;
    CHECK(LoadXYZ(px, lo, back, err) && back.size() == got.size());
  }
  // zone ; refus et annulation : fichier existant intact, rien de laissé
  o.box = true;
  o.lonMin = -4.507; o.lonMax = -4.493; o.latMin = 48.244; o.latMax = 48.256;
  const size_t whole = got.size();
  CHECK(ExportSurvey(db, o, px, r, err) && readXyz(o, px, za, got, marked, head) && got.size() < whole && !got.empty());
  CHECK(bathycore::util::ReadWholeFile(px, before));
  o.latMin = 10; o.latMax = 11;
  CHECK(!ExportSurvey(db, o, px, r, err) && !EstimateSurveyXyz(*db.source(ia), o, points, b));
  o.box = false;
  stop = false;
  CHECK(!ExportSurvey(db, o, px, r, err, [&](float, const std::string&) { stop = true; }, &stop) && err == "Annulé");
  thrown = false;
  try {
    ExportSurvey(db, o, px, r, err, [&](float, const std::string&) { throw std::bad_alloc(); });
  } catch (const std::bad_alloc&) { thrown = true; }
  CHECK(thrown && !ExportSurvey(db, o, file("absent/x.xyz"), r, err));
  o.id = in;
  o.datum = Datum::Msl;
  CHECK(!ExportSurvey(db, o, px, r, err) && err.find("le lien") == 0);
  CHECK(bathycore::util::ReadWholeFile(px, after) && after == before && files() == nFiles + 1);
  {  // fuseau : sud, levé trop étendu, régions polaires
    DbSource u;
    u.lonMin = 174; u.lonMax = 175; u.latMin = -37; u.latMax = -36;
    CHECK(SurveyUtmEpsg(u) == 32760);
    u.lonMin = -180; u.lonMax = 180;
    CHECK(SurveyUtmEpsg(u) == 0);
    u.lonMin = 0; u.lonMax = 1; u.latMin = 80; u.latMax = 84.5;
    CHECK(SurveyUtmEpsg(u) == 0);
  }
  bathycore::util::RemoveFile(px);
  // BigTIFF, tuiles vides partagées, valeurs relues ; limite de taille annoncée avant d'écrire
  bathycore::geo::GeoTiffTiles g;
  g.tilesX = 40;
  g.tilesY = 30;
  g.pixel = 2 * 20037508.342789244 / std::ldexp(256.0, 17);
  g.xWest = 1000 * 256 * g.pixel - 20037508.342789244;
  g.yNorth = 20037508.342789244 - 2000 * 256 * g.pixel;
  g.forceBig = true;
  const auto fill = [](int tx, int ty, std::vector<float>& px, std::string&) {
    if (tx != 7 || ty != 11) return bathycore::geo::TileFill::Empty;
    px[5 * 256 + 3] = -12.345f;
    px[5 * 256 + 4] = 0.f;
    return bathycore::geo::TileFill::Data;
  };
  const std::string big = file("big.tif");
  CHECK(bathycore::geo::WriteGeoTiffTiles(big, g, fill, err));
  CHECK(bathycore::util::ReadWholeFile(big, bytes) && bytes.compare(0, 4, std::string("II\x2b\0", 4)) == 0 && bytes.size() < 60000);
  CHECK(x::Read(big, 17, got) && got.size() == 2);
  CHECK((got[{1007 * 256 + 3, 2011 * 256 + 5}] == -12345 && got.count({1007 * 256 + 4, 2011 * 256 + 5})));
  g.forceBig = false;
  g.dataTiles = 1;
  CHECK(bathycore::geo::WriteGeoTiffTiles(big, g, fill, err) && bathycore::util::ReadWholeFile(big, bytes) && bytes[2] == 42);
  CHECK(x::Read(big, 17, got) && got.size() == 2);
  g.tilesX = 100000;
  g.tilesY = 100;
  CHECK(!bathycore::geo::WriteGeoTiffTiles(file("trop.tif"), g, fill, err) && files() == 2);
  if (const char* keep = std::getenv("BATHYVIEW_EXPORT_KEEP")) {  // contrôle par GDAL (à la main)
    o = SurveyExportOptions();
    o.id = ia;
    CHECK(ExportSurveyGeoTiff(db, o, std::string(keep) + "/une_bande.tif", r, err));
    o.interpolated = true;
    o.ownDatum = false;
    o.datum = Datum::Lat;
    CHECK(ExportSurveyGeoTiff(db, o, std::string(keep) + "/deux_bandes.tif", r, err));
    g.tilesX = 40; g.tilesY = 30; g.forceBig = true;
    CHECK(bathycore::geo::WriteGeoTiffTiles(std::string(keep) + "/big.tif", g, fill, err));
    for (const SurveyCoords c : {SurveyCoords::Wgs84, SurveyCoords::WebMercator, SurveyCoords::Utm}) {
      o.format = SurveyFormat::Xyz;
      o.coords = c;
      CHECK(ExportSurvey(db, o, std::string(keep) + "/xyz_" + std::to_string((int)c) + ".xyz", r, err));
    }
    std::printf("levé : %lld cases, %.3f à %.3f m\n", r.cells, r.lo, r.hi);
  }
  std::printf("export d'un levé en GeoTIFF et en XYZ : OK (%zu fichiers .pdb)\n", pdb);
  return 0;
}
