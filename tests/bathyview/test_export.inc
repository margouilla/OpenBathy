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
                   "Vertical reference: chart datum | Pixel value: shoalest sounding | Interpolated pixels: excluded | "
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
  {  // plusieurs levés dans un dossier : noms distincts, même à la casse près
    std::vector<DbSource> many(5);
    many[0].name = u8"Été.xyz";
    many[1].name = u8"ÉTÉ.tif";
    many[2].name = u8"été";
    many[3].name = many[4].name = "Direct 2026-11-26 10:00 SIMULATION";
    many[3].path = many[4].path = live.path;
    many[3].params = many[4].params = live.params;
    const std::vector<std::string> names = SurveyFileNames(many);
    CHECK((names == std::vector<std::string>{u8"Été", u8"ÉTÉ (2)", u8"été (3)", "Direct 2026-11-26 10-00_SIMULATION",
                                            "Direct 2026-11-26 10-00 (2)_SIMULATION"}));
  }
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
  // ---- surface fusionnée (T24) : levé grossier sous le levé fin, et lac par-dessus une partie
  int64_t ib = 0, ik = 0, ih = 0;
  {
    const auto add = [&](const PointCloud& pc, const char* name, double res, Datum d, const char* date, const char* params,
                         int64_t& id) {
      DbSource m;
      m.name = name;
      m.path = std::string("C:/secret/") + name;
      m.date = date;
      m.res = res;
      m.datum = (int)d;
      m.params = params;
      return db.importCloud(pc, m, false, DbPriority::ResolutionDate, err, nullptr, nullptr, &id);
    };
    CHECK(add(cloud(-4.54, -4.47, 48.22, 48.258, 0.0008), "grossier", 90, Datum::Msl, "2001-01-01", "", ib));
    CHECK(add(cloud(-4.50, -4.495, 48.25, 48.255, 0.0001), "lac", 10, Datum::Free, "2020-01-01", "", ik));
    CHECK(add(cloud(-4.53, -4.52, 48.24, 48.25, 0.0002), "masqué", 20, Datum::Cd, "2024-01-01", "", ih));
    CHECK(db.setVisible(ih, false, DbPriority::ResolutionDate, err));
  }
  const int zk = db.source(ik)->level, zb = db.source(ib)->level;
  CHECK(zb < za && za < zk);
  struct Brute { Cells v, src; size_t all = 0; long long noLink = 0, lakes = 0, interp = 0; };
  // recalcul indépendant, sans lire la fusion : mesuré d'abord, puis interpolé ; levé le plus fin, puis le plus récent
  const auto brute = [&](const SurveyExportOptions& q, int sign, Brute& out) {
    out = Brute();
    std::vector<DbSource> by;
    for (const DbSource& d : db.sources())
      if (d.visible) by.push_back(d);
    std::sort(by.begin(), by.end(), [](const DbSource& a, const DbSource& b) {
      return a.level != b.level ? a.level > b.level : std::fabs(a.res - b.res) > 1e-6 ? a.res < b.res : a.date > b.date;
    });
    struct C { int32_t v; int64_t id; bool interp; int datum; };
    std::map<std::pair<long long, long long>, C> top;
    for (const bool interp : {false, true})
      for (const DbSource& d : by) {
        std::set<std::pair<int, int>> keys;
        if (!db.sourceTiles(d.id, keys, err) || d.level > q.level) return false;
        const int up = q.level - d.level;
        for (const auto& k : keys) {
          DepthTile t;
          if (!db.readSourceTile(d.id, k.first, k.second, t)) return false;
          for (int p = 0; p < DepthTile::kN; ++p) {
            if (t.v[(size_t)p] == DepthTile::kEmpty || t.isInterp(p) != interp) continue;
            const long long gx = (k.first * 256LL + (p & 255)) << up, gy = (k.second * 256LL + (p >> 8)) << up;
            for (long long b0 = 0; b0 < (1LL << up); ++b0)
              for (long long a0 = 0; a0 < (1LL << up); ++a0) {
                double lon, lat;
                PixelToLonLat(q.level, (double)(gx + a0) + 0.5, (double)(gy + b0) + 0.5, lon, lat);
                if (q.box && (lon < q.lonMin || lon > q.lonMax || lat < q.latMin || lat > q.latMax)) continue;
                top.emplace(std::make_pair(gx + a0, gy + b0), C{t.v[(size_t)p], d.id, interp, d.datum});
              }
          }
        }
      }
    const auto surf = [](int d, double lon) {
      return d == (int)Datum::Cd ? x::Cd(lon) : d == (int)Datum::Lat ? x::Lat(lon) : d == (int)Datum::Ell ? x::Ell(lon) : 0.0;
    };
    out.all = top.size();
    for (const auto& c : top) {
      if (c.second.datum == (int)Datum::Free) { ++out.lakes; continue; }
      if (c.second.interp && !q.interpolated) { ++out.interp; continue; }
      double lon, lat;
      PixelToLonLat(q.level, (double)c.first.first + 0.5, (double)c.first.second + 0.5, lon, lat);
      const bool known = lon < -4.25, same = c.second.datum == (int)q.datum;
      if (!known && !same) { ++out.noLink; continue; }
      out.interp += c.second.interp;
      out.v[c.first] = sign * (c.second.v - std::llround((known ? surf((int)q.datum, lon) : 0.0) * 1000));
      out.src[c.first] = c.second.id;
    }
    return true;
  };
  o = SurveyExportOptions();
  o.merged = true;
  o.version = "0.0.0";
  o.format = SurveyFormat::Xyz;
  o.coords = SurveyCoords::WebMercator;
  Brute bt;
  const auto readMergedXyz = [&](const SurveyExportOptions& q, const std::vector<DbSource>& cand, Cells& v, Cells& src,
                                 long long& interp, std::string& text) {
    v.clear();
    src.clear();
    interp = 0;
    if (!bathycore::util::ReadWholeFile(px, text)) return false;
    const double half = 20037508.342789244, cell = 2 * half / std::ldexp(256.0, q.level);
    int nHead = 0;
    for (size_t a = 0; a < text.size();) {
      const size_t e = text.find('\n', a);
      if (e == std::string::npos) return false;
      if (text[a] == '#') { ++nHead; a = e + 1; continue; }
      const char *p = text.data() + a, *pe = text.data() + e;
      double f[5];
      int n = 0;
      while (n < 5 && bathycore::util::ParseNumberAt(p, pe, f[n])) ++n;
      a = e + 1;
      if (n != 3 + q.interpolated + q.origin) return false;
      const std::pair<long long, long long> key((long long)std::floor((f[0] + half) / cell), (long long)std::floor((half - f[1]) / cell));
      if (!v.emplace(key, std::llround(f[2] * 1000)).second) return false;
      if (q.interpolated) interp += f[3] == 1;
      if (q.origin) {
        const int num = (int)f[n - 1];
        if (num < 1 || num > (int)cand.size()) return false;
        src[key] = cand[(size_t)num - 1].id;
      }
    }
    return text.find(" XYZ export, " + std::to_string(nHead) + " header lines\n") != std::string::npos;
  };
  std::string text2;
  long long w2, h2, c2, b2;
  bool big2 = false;
  Cells gotSrc;
  const struct { bool box; int level; Datum datum; bool interp, origin; } cases[] = {
      {false, zk, Datum::Cd, false, true}, {false, zk, Datum::Msl, true, true}, {true, zk + 1, Datum::Lat, true, true},
      {true, zk, Datum::Ell, false, false}};
  for (const auto& c : cases) {
    o.box = c.box;
    o.lonMin = -4.515; o.lonMax = -4.48; o.latMin = 48.24; o.latMax = 48.262;
    o.level = c.level;
    o.datum = c.datum;
    o.interpolated = c.interp;
    o.origin = c.origin;
    const auto cand = MergedCandidates(db.sources(), o);
    CHECK(brute(o, -1, bt) && ExportSurvey(db, o, px, r, err));
    CHECK(readMergedXyz(o, cand, got, gotSrc, marked, text2) && near1(got, bt.v) && (!c.origin || gotSrc == bt.src));
    CHECK(r.cells == (long long)bt.v.size() && r.noLink == bt.noLink && r.lakes == bt.lakes && r.interpolated == bt.interp);
    CHECK(!c.interp || (marked == bt.interp && marked > 0));
    CHECK(r.lakes > 0 && (c.box || c.datum == Datum::Cd || r.noLink > 0) && r.bySource.count(ib) && r.bySource.count(ia) && !r.bySource.count(ih));
    CHECK(EstimateMerged(cand, o, w2, h2, c2, b2, big2) && !big2 && c2 >= r.cells && b2 >= bathycore::util::FileSize(px) - 4096);
    CHECK((text2.find("# Survey number ") != std::string::npos) == c.origin && text2.find("secret") == std::string::npos);
    CHECK(text2.find("lac (") == std::string::npos && text2.find(u8"masqué") == std::string::npos);
    std::printf("surface fusionnée, niveau %d : %lld cases, %lld sans lien, %lld de lac, %lld interpolées\n", c.level, r.cells,
                r.noLink, r.lakes, r.interpolated);
  }
  {  // la carte montre les mêmes cases, sans trou au bord du levé fin
    o.box = true;
    o.level = zk;
    o.lonMin = -4.54; o.lonMax = -4.47; o.latMin = 48.22; o.latMax = 48.28;
    PointCloud view;
    double dlon = 0, dlat = 0;
    int used = 0;
    std::vector<int64_t> ids;
    CHECK(brute(o, -1, bt) && db.buildView(o.lonMin, o.lonMax, o.latMin, o.latMax, zk, 4000000, view, dlon, dlat, used, err, nullptr, &ids));
    std::set<std::pair<long long, long long>> shown;
    for (size_t k = 0; k < view.size(); ++k) {
      if (view.lon(k) < o.lonMin || view.lon(k) > o.lonMax || view.lat(k) < o.latMin || view.lat(k) > o.latMax) continue;
      double gx, gy;
      LonLatToPixel(zk, view.lon(k), view.lat(k), gx, gy);
      shown.insert({(long long)std::floor(gx), (long long)std::floor(gy)});
    }
    std::printf("carte : niveau %d, %zu cases montrées sur %zu\n", used, shown.size(), bt.all);
    CHECK(used == zk && shown.size() + 600 > bt.all && shown.size() <= bt.all);  // 600 : lignes et colonnes du bord
  }
  // GeoTIFF : mêmes cases, trois bandes, levés cités avec leur nombre de cases ; niveau plus grossier que les levés
  o.box = false;
  o.format = SurveyFormat::GeoTiff;
  o.level = zk;
  o.datum = Datum::Cd;
  o.interpolated = o.origin = true;
  CHECK(brute(o, -1, bt) && ExportSurvey(db, o, pa, r, err) && x::Read(pa, zk, got, &info) && near1(got, bt.v) && info.samples == 3);
  CHECK(bathycore::util::ReadWholeFile(pa, bytes) && bytes.find("name=\"SURVEY_1\"") != std::string::npos);
  CHECK(bytes.find("2001-01-01), resolution 90.00 m, " + std::to_string(r.bySource[ib]) + " pixels") != std::string::npos);
  CHECK(bytes.find("secret") == std::string::npos && bytes.find("SIMULATION") == std::string::npos);
  CHECK(EstimateMerged(MergedCandidates(db.sources(), o), o, w2, h2, c2, b2, big2) && w2 >= r.width && h2 >= r.height);
  o.origin = false;
  CHECK(ExportSurvey(db, o, pa, r, err) && x::Read(pa, zk, got, &info) && near1(got, bt.v) && info.samples == 2);
  CHECK(bathycore::util::ReadWholeFile(pa, bytes) && bytes.find("SURVEY_1") == std::string::npos);
  for (const int level : {za - 1, zb}) {
    o.level = level;
    CHECK(ExportSurvey(db, o, pa, r, err) && x::Read(pa, level, got) && (long long)got.size() == r.cells && r.cells > 0);
  }
  // fichiers .pdb masqués : rien de leur emprise
  o.level = zk;
  CHECK(ExportSurvey(db, o, pa, r, err));
  const long long all = r.cells;
  {
    std::set<std::string> names;
    for (const auto& e : fs::directory_iterator(dir / "base"))
      if (e.path().extension() == ".pdb") names.insert(e.path().filename().u8string());
    db.setHiddenCells(names);
    CHECK(!ExportSurvey(db, o, pa, r, err) && err == pd::tr("aucun pixel à exporter dans cette zone"));
    names.erase(CellFileName(-4.49, 48.26, kDefaultCellDeg));
    db.setHiddenCells(names);
    CHECK(ExportSurvey(db, o, pa, r, err) && r.cells > 0 && r.cells < all);
    db.setHiddenCells({});
  }
  // levé simulé parmi les levés ; annulation ; niveau trop fin pour la base entière ; zone vide
  CHECK(bathycore::util::ReadWholeFile(pa, before));
  const size_t nf = files();
  stop = false;
  CHECK(!ExportSurvey(db, o, pa, r, err, [&](float, const std::string&) { stop = true; }, &stop) && err == "Annulé");
  o.level = kDbMaxLevel;
  CHECK(EstimateMerged(MergedCandidates(db.sources(), o), o, w2, h2, c2, b2, big2) && big2 && !ExportSurvey(db, o, pa, r, err));
  o.level = zk;
  o.box = true;
  o.latMin = 10; o.latMax = 11;
  CHECK(MergedCandidates(db.sources(), o).empty() && !ExportSurvey(db, o, pa, r, err));
  CHECK(bathycore::util::ReadWholeFile(pa, after) && after == before && files() == nf);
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
