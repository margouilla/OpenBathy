// OpenBathy - BathyView : essais de l'import d'un fichier dans la base, mémoire bornée (tâche T17)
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

// Inclus par test_core.cpp. Deux essais :
//  - TestFileImport (CI) : seuils abaissés (lecture par blocs forcée sur de petits fichiers) ; grille à trous, nuage
//    interpolé, ESRI ASCII, colonnes personnalisées : import par blocs identique à la lecture entière ; estimation
//    de la mémoire ; mémoire épuisée sans arrêt du programme, base inchangée.
//  - TestBigImport (manuel, `test_core --gros <dossier> [Go]`, build.ps1 -Gros) : XYZ simulés de plus de 2 Go
//    (format standard) et de plus de 4 Go (colonnes personnalisées) écrits pendant l'essai puis effacés ; import
//    comme le plugin (seuils réels), mémoire de pointe mesurée, résultat comparé à celui d'un petit fichier découpé
//    au début du gros (même grille).
// Toutes les données sont simulées (colonne « SIMULE-T17 » du format personnalisé) ; aucun fichier dans le dépôt.

uint64_t PeakMemory();  // peak_memory.cpp

namespace t17 {

// Grille simulée : nœud (i, j), i le long des longitudes ; trous réguliers (comblés à l'import) ; profondeur en mm
struct Grid {
  long long nx = 600, ny = 500;
  long long lon0 = -46000000, lat0 = 483000000;  // 1e-7 degré
  long long step = 200;                          // 2e-5 degré : ~1,5 m est-ouest, ~2,2 m nord-sud
  bool hole(long long i, long long j) const { return (i * 7 + j * 13) % 97 == 0 || (i / 40 + j / 30) % 23 == 5; }
  long long zmm(long long i, long long j) const {
    return 12000 + (long long)std::lround(4000 * std::sin(i / 53.0) + 2500 * std::cos(j / 71.0)) + (i * 31 + j * 17) % 211;
  }
};

// Décimal exact d'un entier en 1e-7 degré (« -4.6012340 »), virgule décimale si `comma` ; `b` : 48 octets
int Deg(char* b, long long q, bool comma) {
  const char* s = q < 0 ? "-" : "";
  const unsigned long long a = (unsigned long long)(q < 0 ? -q : q);
  return std::snprintf(b, 48, "%s%llu%c%07llu", s, a / 10000000ull, comma ? ',' : '.', a % 10000000ull);
}

// Écrit les lignes [j0, j1) de la grille ; format standard « lon lat z » ou personnalisé
// « n;lat;lon;profondeur;SIMULE-T17-… » (virgule décimale, une ligne d'entête). Renvoie la taille écrite.
uint64_t WriteGrid(const std::string& path, const Grid& g, long long j0, long long j1, bool custom,
                   const std::function<void(double)>& prog = nullptr) {
  FILE* f = bathycore::util::OpenUtf8(path, "wb");
  if (!f) return 0;
  std::vector<char> buf;
  buf.reserve(1u << 22);
  uint64_t total = 0;
  auto out = [&](bool force) {
    if (!force && buf.size() < (1u << 22) - 256) return;
    total += std::fwrite(buf.data(), 1, buf.size(), f);
    buf.clear();
  };
  if (custom) {
    const char* h = "n;lat;lon;profondeur;origine\n";
    buf.insert(buf.end(), h, h + std::strlen(h));
  }
  char line[200], a[48], b[48];
  long long n = 0;
  for (long long j = j0; j < j1; ++j) {
    for (long long i = 0; i < g.nx; ++i) {
      if (g.hole(i, j)) continue;
      const long long z = g.zmm(i, j);
      Deg(a, g.lon0 + i * g.step, custom);
      Deg(b, g.lat0 + j * g.step, custom);
      int k;
      if (custom)
        k = std::snprintf(line, sizeof line, "%lld;%s;%s;%lld,%03lld;SIMULE-T17-%08lld\n", ++n, b, a, z / 1000,
                          z % 1000, (i * j) % 99999989);
      else
        k = std::snprintf(line, sizeof line, "%s %s %lld.%03lld\n", a, b, z / 1000, z % 1000);
      buf.insert(buf.end(), line, line + k);
      out(false);
    }
    if (prog && (j & 255) == 0) prog((double)(j - j0) / (double)(j1 - j0));
  }
  out(true);
  std::fclose(f);
  return total;
}

TextFormat CustomFormat() {
  TextFormat t;
  t.custom = true;
  t.skipLines = 1;
  t.sep = ';';
  t.decimal = ',';
  t.colX = 3;
  t.colY = 2;
  t.colZ = 4;
  return t;
}

// Empreinte des tuiles fusionnées du niveau natif dans une emprise (toute la source si lon0 > lon1)
struct Dig {
  uint64_t h = 1469598103934665603ull;
  long long px = 0, filled = 0;
  int level = 0;
  bool operator==(const Dig& o) const { return h == o.h && px == o.px && filled == o.filled && level == o.level; }
};

bool Digest(const std::string& dir, double lon0, double lon1, double lat0, double lat1, Dig& d) {
  BathyDb db;
  std::string e;
  if (!db.open(dir, e) || db.sources().size() != 1) return false;
  const DbSource s = db.sources()[0];
  d = Dig();
  d.level = s.level;
  if (lon0 > lon1) { lon0 = s.lonMin; lon1 = s.lonMax; lat0 = s.latMin; lat1 = s.latMax; }
  double x0, y0, x1, y1;
  LonLatToPixel(s.level, lon0, lat1, x0, y0);
  LonLatToPixel(s.level, lon1, lat0, x1, y1);
  for (long long ty = (long long)std::floor(y0 / 256); ty <= (long long)std::floor(y1 / 256); ++ty)
    for (long long tx = (long long)std::floor(x0 / 256); tx <= (long long)std::floor(x1 / 256); ++tx) {
      DepthTile t;
      if (!db.readMerged(s.level, (int)tx, (int)ty, t)) continue;
      for (int k = 0; k < DepthTile::kN; ++k) {
        const double px = (double)(tx * 256 + (k & 255)), py = (double)(ty * 256 + (k >> 8));
        if (px < x0 || px > x1 || py < y0 || py > y1 || t.v[k] == DepthTile::kEmpty) continue;
        ++d.px;
        d.filled += t.flags(k) != 0;
        const uint64_t w[4] = {(uint64_t)px, (uint64_t)py, (uint64_t)(uint32_t)t.v[k], t.flags(k)};
        for (uint64_t x : w) { d.h ^= x; d.h *= 1099511628211ull; }
      }
    }
  return true;
}

// Import dans une base neuve, comme le plugin
bool Import(const std::string& dir, const LayerParams& p, const ImportReadLimits& lim, FileImportResult& r,
            std::string& e, const DbProgress& sub = nullptr) {
  std::filesystem::remove_all(dir);
  BathyDb db;
  if (!db.open(dir, e)) return false;
  std::atomic<bool> stop{false};
  return ImportFileToDb(db, p, "", DbPriority::ResolutionDate, lim, nullptr, sub, &stop, r, e);
}

LayerParams Params(const std::string& path, int nature, double storeRes) {
  LayerParams p;
  p.path = path;
  p.readPrj = false;
  p.useCache = false;
  p.nature = nature;      // 1 grille, 2 nuage : même analyse sur le premier bloc et sur tout le fichier
  p.storeRes = storeRes;  // résolution imposée : même niveau de stockage
  p.surveyDate = "2026-12-11";
  p.load.zsign = LoadOptions::ZSign::DepthPositive;
  return p;
}

}  // namespace t17

static int TestFileImport() {
  using namespace t17;
  std::string e;
  const ImportReadLimits whole{~0ull, 0};
  ImportReadLimits blocks{0, 60000};  // lecture par blocs forcée, ~5 blocs
  // 1) grille à trous, ~530 tuiles (au-delà des 320 tuiles gardées en mémoire par blocs) : lecture entière
  //    (tuiles en mémoire) et par blocs (tuiles écrites au fil de l'eau, comblement par fenêtre) identiques ;
  //    colonnes personnalisées identiques au format standard
  // PD_TEST_LIGHT (émulation armhf) : grille plus petite et pixels plus gros (~40 tuiles : écritures au fil de
  // l'eau sans dépasser les 320 tuiles gardées), nuage plus petit
  const bool light = std::getenv("PD_TEST_LIGHT") != nullptr;
  const auto t0 = clk::now();
  Grid g;
  if (light) { g.nx = 300; g.ny = 250; blocks.blockN = 15000; }
  const double gridRes = light ? 0.3 : 0.15;
  const std::string fs = Tmp("pd_t17_grille.xyz"), fc = Tmp("pd_t17_grille_perso.txt");
  CHECK(WriteGrid(fs, g, 0, g.ny, false) > 0 && WriteGrid(fc, g, 0, g.ny, true) > 0);
  LayerParams ps = Params(fs, 1, gridRes), pc = Params(fc, 1, gridRes);
  pc.load.text = CustomFormat();
  CHECK(BathyLayer::IsStreamable(ps) && BathyLayer::IsStreamable(pc));  // colonnes personnalisées : par blocs
  FileImportResult r;
  Dig dW, dB, dC;
  CHECK(Import(Tmp("pd_t17_db_w"), ps, whole, r, e) && !r.streamed);
  CHECK(Digest(Tmp("pd_t17_db_w"), 1, 0, 0, 0, dW));
  CHECK(Import(Tmp("pd_t17_db_b"), ps, blocks, r, e) && r.streamed);
  CHECK(Digest(Tmp("pd_t17_db_b"), 1, 0, 0, 0, dB));
  CHECK(Import(Tmp("pd_t17_db_c"), pc, blocks, r, e) && r.streamed);
  CHECK(Digest(Tmp("pd_t17_db_c"), 1, 0, 0, 0, dC));
  std::printf("T17 grille : %lld pixels (%lld comblés), niveau %d, empreinte %016llx (%.0f ms)\n", dW.px, dW.filled,
              dW.level, (unsigned long long)dW.h, ms(t0));
  CHECK(dW.px > (light ? 10000 : 100000) && dW.filled > dW.px / 3);
  CHECK(dW == dB && dW == dC);
  // 2) nuage interpolé (TIN) : lecture entière et par blocs identiques
  {
    const std::string fn = Tmp("pd_t17_nuage.xyz");
    std::mt19937 rng(17);
    std::uniform_real_distribution<double> ux(-4.600, -4.592), uy(48.300, 48.306);
    if (FILE* f = std::fopen(fn.c_str(), "wb")) {
      for (int k = 0; k < (light ? 20000 : 120000); ++k) {
        const double x = ux(rng), y = uy(rng);
        std::fprintf(f, "%.7f %.7f %.3f\n", x, y, 8 + 300 * (x + 4.6) + 200 * (y - 48.3));
      }
      std::fclose(f);
    }
    LayerParams p = Params(fn, 2, 0.5);
    p.interpD = 6;
    p.interpMethod = 1;  // TIN
    Dig a, b;
    CHECK(Import(Tmp("pd_t17_db_nw"), p, whole, r, e) && Digest(Tmp("pd_t17_db_nw"), 1, 0, 0, 0, a));
    CHECK(Import(Tmp("pd_t17_db_nb"), p, ImportReadLimits{0, light ? 4000u : 20000u}, r, e) && r.streamed);
    CHECK(Digest(Tmp("pd_t17_db_nb"), 1, 0, 0, 0, b));
    std::printf("T17 nuage : %lld pixels (%lld interpolés) (%.0f ms)\n", a.px, a.filled, ms(t0));
    CHECK(a.filled > a.px / 2 && a == b);
    std::error_code ec;
    std::filesystem::remove(fn, ec);
  }
  // 3) ESRI ASCII : lu par blocs de rangées, identique à la lecture entière
  {
    const std::string fa = Tmp("pd_t17_grille.asc");
    if (FILE* f = std::fopen(fa.c_str(), "wb")) {
      std::fprintf(f, "ncols 300\nnrows 200\nxllcorner -4.6\nyllcorner 48.3\ncellsize 0.00002\nNODATA_value -9999\n");
      for (int j = 0; j < 200; ++j) {
        for (int i = 0; i < 300; ++i)
          std::fprintf(f, "%s%.3f", i ? " " : "", g.hole(i, j) ? -9999.0 : g.zmm(i, j) / 1000.0);
        std::fputc('\n', f);
      }
      std::fclose(f);
    }
    LayerParams p = Params(fa, 1, 0.3);
    p.load.zsign = LoadOptions::ZSign::Auto;  // signe automatique : décidé sur le premier bloc
    CHECK(BathyLayer::IsStreamable(p));
    Dig a, b;
    CHECK(Import(Tmp("pd_t17_db_aw"), p, whole, r, e) && !r.streamed && Digest(Tmp("pd_t17_db_aw"), 1, 0, 0, 0, a));
    CHECK(Import(Tmp("pd_t17_db_ab"), p, ImportReadLimits{0, 9000}, r, e) && r.streamed);
    CHECK(Digest(Tmp("pd_t17_db_ab"), 1, 0, 0, 0, b));
    std::printf("T17 ESRI ASCII : %lld pixels (%.0f ms)\n", a.px, ms(t0));
    CHECK(a.px > 20000 && a == b);
    // estimation : une valeur par sonde (entête écarté)
    const LoadEstimate le = EstimateLoad(p);
    CHECK(le.known && !le.streamed && le.points > 55000 && le.points < 65000);
    std::error_code ec;
    std::filesystem::remove(fa, ec);
  }
  // 4) estimation avant lecture : octets par ligne mesurés sur le début ; seuil ; texte du message
  {
    const LoadEstimate es = EstimateLoad(ps), ecu = EstimateLoad(pc);
    double lines = 0;
    for (long long j = 0; j < g.ny; ++j)
      for (long long i = 0; i < g.nx; ++i) lines += !g.hole(i, j);
    CHECK(es.known && !es.streamed && std::fabs((double)es.points / lines - 1) < 0.02);
    CHECK(ecu.known && std::fabs((double)ecu.points / lines - 1) < 0.05 && ecu.bytesPerPoint > es.bytesPerPoint);
    CHECK(EstimateLoad(ps, blocks).streamed && !WholeLoadTooBig(EstimateLoad(ps, blocks)));
    CHECK(WholeLoadLimitBytes() == (sizeof(void*) == 4 ? (600ull << 20) : (4ull << 30)));
    // TIN LandXML (lu d'un bloc) : un fichier dont la lecture dépasserait la limite est signalé avant de lire
    LoadEstimate big = es;
    big.memBytes = WholeLoadLimitBytes() + 1;
    CHECK(WholeLoadTooBig(big));
    big.streamed = true;
    CHECK(!WholeLoadTooBig(big));
    LayerParams px = Params(Tmp("pd_t17.xml"), 0, 0);
    CHECK(!BathyLayer::IsStreamable(px));
    CHECK(FormatBytes(3ull << 29) == "1.50 Go" && FormatBytes(640ull << 20) == "640 Mo");
    const std::string line = WholeLoadLine("a.xml", es);
    CHECK(line.find("a.xml : ") == 0 && line.find("millions de sondes") != std::string::npos);
    pd::SetLanguage(pd::kEnglish);
    CHECK(std::string(MemImportMessage()).find("Not enough memory to import") == 0 &&
          std::string(MemGridMessage()).find("Not enough memory to build the grid") == 0 &&
          WholeLoadLine("a.xml", es).find("million soundings") != std::string::npos);
    pd::SetLanguage(pd::kRussian);
    CHECK(std::string(MemImportMessage()).find("Недостаточно памяти") == 0 && FormatBytes(640ull << 20) == "640 МБ");
    pd::SetLanguage(pd::kFrench);
  }
  // 5) mémoire épuisée : message, pas d'arrêt du programme, base inchangée
  {
    const std::string dir = Tmp("pd_t17_db_b");
    BathyDb db;
    CHECK(db.open(dir, e) && db.sources().size() == 1);
    int blocksFed = 0;
    BathyDb::CloudFeed feed = [&](const BathyDb::CloudSink& sink, std::string&) -> bool {
      PointCloud b;
      for (int k = 0; k < 1000; ++k) b.add(-4.59 + k * 1e-6, 48.31, 5.f);
      b.computeBounds();
      if (!sink(b, 0.5f)) return false;
      ++blocksFed;
      throw std::bad_alloc();  // bloc suivant impossible à allouer
    };
    DbSource m;
    m.name = "memoire";
    m.res = 0.5;
    std::string err;
    CHECK(!db.importCloudStream(feed, 48.31, m, false, DbPriority::ResolutionDate, err) && blocksFed == 1);
    CHECK(err == MemImportMessage() && db.sources().size() == 1);
    BathyDb again;
    CHECK(again.open(dir, e) && again.sources().size() == 1);
    Dig d;
    CHECK(Digest(dir, 1, 0, 0, 0, d) && d == dB);
    // mise en grille (couche calculée) : message de la mise en grille, couche en échec
    LayerParams lp;
    lp.custom = [](PointCloud&, double&, double&, std::vector<int64_t>&, std::vector<uint8_t>&, std::string&) -> bool {
      throw std::bad_alloc();
    };
    BathyLayer L(lp);
    L.loadSync();
    CHECK(L.state() == BathyLayer::Failed && L.error() == MemGridMessage());
    // lecture : bloc refusé par manque de mémoire dans le récepteur -> message de l'import
    std::string se;
    BathyLayer L2(ps);
    CHECK(!L2.streamXYZ(5000, [](PointCloud&) -> bool { throw std::bad_alloc(); }, se) && se == MemImportMessage());
  }
  // 6) journal de sondeur (SIMULÉ), positions au mètre : l'analyse seule y voit une grille ; l'import en fait un nuage
  //    en lignes, interpolé, sauf si l'utilisateur choisit « grille »
  {
    const std::string log = Tmp("pd_lignes_simule.sl2"), dir = Tmp("pd_t17_db_trace");
    CHECK(sonar_synth::WriteSl2Lines(log));
    PointCloud c;
    CHECK(LoadTrack(log, LoadOptions(), c, e) && AnalyzeSurvey(c).isGrid());  // sinon l'essai ne prouve rien
    for (int nature : {0, 2, 1}) {
      std::filesystem::remove_all(dir);
      BathyDb db;  // gardée ouverte : le pas et D ne sont relus que des réglages techniques
      CHECK(db.open(dir, e));
      CHECK(ImportFileToDb(db, Params(log, nature, 0), "", DbPriority::ResolutionDate, whole, nullptr, nullptr, nullptr, r, e));
      CHECK(db.source(r.newId));
      const DbSource s = *db.source(r.newId);
      std::printf("Journal simulé, nature %d : pas %.2f m, D %.2f m, %s\n", nature, s.res, s.interpD, s.info.c_str());
      if (nature == 1) {
        CHECK(s.interpD == 0 && s.gridStepX > 0 && s.info.find("grille") == 0);
      } else {
        CHECK(s.gridStepX == 0 && s.info.find("nuage en lignes") == 0 && s.info.find("(imposé)") == std::string::npos);
        CHECK(s.interpD > 15 && s.interpD < 40);  // écart entre lignes : 15 m
      }
    }
    std::error_code ec;
    std::filesystem::remove(log, ec);
    std::filesystem::remove_all(dir, ec);
  }
  std::error_code ec;
  for (const char* d : {"pd_t17_db_w", "pd_t17_db_b", "pd_t17_db_c", "pd_t17_db_nw", "pd_t17_db_nb", "pd_t17_db_aw",
                        "pd_t17_db_ab"})
    std::filesystem::remove_all(Tmp(d), ec);
  std::filesystem::remove(fs, ec);
  std::filesystem::remove(fc, ec);
  std::printf("T17 import par blocs (grille, nuage, ESRI ASCII, colonnes personnalisées), estimation, mémoire "
              "épuisée : OK\n");
  return 0;
}

// Essai manuel : XYZ simulés de plus de 2 Go (standard) et de plus de 4 Go (personnalisé)
static int TestBigImport(const std::string& dirIn, double gib) {
  using namespace t17;
  const std::string dir = dirIn.empty() ? Tmp("pd_t17_gros") : dirIn;
  std::filesystem::create_directories(dir);
  std::string e;
  Grid g;
  // ~29 octets par ligne en standard : nx = ny pour ~gib Gio, 1 % de trous
  const long long side = (long long)std::sqrt(gib * 1073741824.0 / 28.4 / 0.985) + 1;
  g.nx = g.ny = side;
  g.step = 100;  // 1e-5 degré
  const double storeRes = 0.6;
  std::printf("T17 gros : grille %lld × %lld, dossier %s ; mémoire de départ %.0f Mo\n", side, side, dir.c_str(),
              PeakMemory() / 1048576.0);
  auto t0 = std::chrono::steady_clock::now();
  auto secs = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
  // petit fichier : le début du gros (mêmes lignes de la grille), lu d'un bloc
  const long long rowsSmall = 600;
  const std::string smallFile = dir + "/pd_t17_petit.xyz";
  CHECK(WriteGrid(smallFile, g, 0, rowsSmall, false) > 0);
  FileImportResult r;
  CHECK(Import(dir + "/db_petit", Params(smallFile, 1, storeRes), ImportReadLimits(), r, e) && !r.streamed);
  std::error_code ec;
  std::filesystem::remove(smallFile, ec);
  double lastShown = -1;
  int lastPct = -1;
  std::string lastStep;
  DbProgress sub = [&](float f, const std::string& st) {
    const int pct = (int)(f * 100);
    if (st != lastStep || pct >= lastPct + 10 || secs() > lastShown + 60) {
      std::printf("  %7.1f s  %3d %%  %-32s mémoire de pointe %.0f Mo\n", secs(), pct, st.c_str(), PeakMemory() / 1048576.0);
      std::fflush(stdout);
      lastStep = st;
      lastPct = pct;
      lastShown = secs();
    }
  };
  struct Run { const char* name; bool custom; } runs[] = {{"standard", false}, {"personnalisé", true}};
  Dig ref;
  for (const Run& run : runs) {
    const std::string f = dir + (run.custom ? "/pd_t17_gros_perso.txt" : "/pd_t17_gros.xyz");
    t0 = std::chrono::steady_clock::now();
    const uint64_t bytes = WriteGrid(f, g, 0, g.ny, run.custom, [&](double x) {
      if (secs() > lastShown + 30) { std::printf("  écriture %3.0f %%\n", 100 * x); std::fflush(stdout); lastShown = secs(); }
    });
    std::printf("T17 gros (%s) : %.2f Gio écrits en %.0f s\n", run.name, bytes / 1073741824.0, secs());
    CHECK(bytes > (run.custom ? (4ull << 30) : (2ull << 30)));
    LayerParams p = Params(f, 1, storeRes);
    if (run.custom) p.load.text = CustomFormat();
    const LoadEstimate le = EstimateLoad(p);
    std::printf("  estimation : %.1f M sondes, %.1f octets par sonde, lecture par blocs %s\n", le.points / 1e6,
                le.bytesPerPoint, le.streamed ? "oui" : "NON");
    CHECK(le.streamed && !WholeLoadTooBig(le));
    t0 = std::chrono::steady_clock::now();
    lastShown = -1; lastPct = -1; lastStep.clear();
    const std::string db = dir + (run.custom ? "/db_perso" : "/db_std");
    const bool ok = Import(db, p, ImportReadLimits(), r, e, sub);
    const uint64_t peak = PeakMemory();
    std::printf("T17 gros (%s) : import %s en %.0f s, lecture par blocs %s, mémoire de pointe %.0f Mo\n", run.name,
                ok ? "OK" : e.c_str(), secs(), r.streamed ? "oui" : "non", peak / 1048576.0);
    CHECK(ok && r.streamed && lastPct >= 99);
    CHECK(peak < (sizeof(void*) == 4 ? (500ull << 20) : (800ull << 20)));
    std::filesystem::remove(f, ec);
    // identique au petit fichier sur ses rangées intérieures (bord du petit : une tuile de marge), et entre formats
    double lonA, lonB, latA, latB;
    const double q = 1e-7;
    lonA = g.lon0 * q; lonB = (g.lon0 + (g.nx - 1) * g.step) * q;
    latA = g.lat0 * q; latB = (g.lat0 + (rowsSmall - 1) * g.step) * q;
    BathyDb tmp;
    CHECK(tmp.open(dir + "/db_petit", e) && !tmp.sources().empty());
    const int lv = tmp.sources()[0].level;
    const double tileDegLat = 256 * 360.0 / (256.0 * std::ldexp(1.0, lv)) * 1.2;  // marge > une tuile
    Dig a, b;
    CHECK(Digest(dir + "/db_petit", lonA, lonB, latA, latB - tileDegLat, a));
    CHECK(Digest(db, lonA, lonB, latA, latB - tileDegLat, b));
    std::printf("  rangées communes avec le petit fichier : %lld pixels, %s\n", a.px, a == b ? "identiques" : "DIFFÉRENTES");
    CHECK(a.px > 100000 && a == b);
    Dig all;
    CHECK(Digest(db, 1, 0, 0, 0, all));
    if (!run.custom) ref = all;
    else std::printf("  standard et personnalisé : %s\n", all == ref ? "identiques" : "DIFFÉRENTS");
    CHECK(!run.custom || all == ref);
  }
  std::filesystem::remove_all(dir, ec);
  std::printf("T17 gros : import de plus de 2 et de 4 Go par blocs, mémoire bornée : OK\n");
  return 0;
}
