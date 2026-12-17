// OpenBathy - BathyView : essais du filtre des sondes aberrantes et des éditions manuelles (tâche T20)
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

// Inclus par test_core.cpp (après test_fileimport.inc). Données simulées seulement, écrites pendant l'essai puis
// effacées :
//  - TestSpikes (CI) : levé le long de routes sur un plateau coupé d'un canyon (500 m de dénivelé sur 1 km, pente
//    0,5), bruit de mesure et de position ; pics connus en rafales : aération (sondes trop profondes), double écho
//    (profondeur doublée), écho de surface. Pics retrouvés et fausses alarmes mesurés (plateau, flancs, fond du
//    canyon) ; lecture entière et par blocs identiques ; sondes rejetées rangées à part ; éditions manuelles
//    (rejet, rétablissement) sur une base déjà faite identiques au réimport avec les mêmes éditions, et gagnantes
//    quels que soient les réglages du filtre ; retrait, redécoupage ; fichier des éditions.
//  - TestSpikesBig (manuel, `test_core --filtre [dossier] [millions de sondes]`) : temps d'import d'un gros XYZ
//    simulé lu par blocs, sans puis avec le filtre.

namespace t20 {

constexpr double kLon0 = -4.62, kLat0 = 48.30;  // coin sud-ouest du levé simulé
constexpr double kMy = 110540.0;
inline double Mx() { return 111320.0 * std::cos(kLat0 * 3.14159265358979323846 / 180.0); }

// Fond simulé (m, positif vers le bas) : plateau de 20 à 120 m (pente douce vers le nord), canyon en V de 500 m de
// profondeur, flancs de 1 km (pente 0,5), axe sinueux ; relief de ±1,5 m
struct Terrain {
  double ox = 0, oy = 0;  // décalage des levés successifs (gros fichier : levés en damier)
  double axis(double y) const { return 1500 + 100 * std::sin(y / 400.0); }
  double z(double x, double y) const {
    const double rim = 20 + 0.05 * y;
    const double d = std::fabs(x - axis(y));
    return rim + 500 * std::max(0.0, 1 - d / 1000.0) + 1.5 * std::sin(x / 37.0) * std::cos(y / 53.0);
  }
  // 0 plateau, 1 flanc, 2 fond du canyon (axe à moins de 30 m), 3 bord (à moins de 30 m de la rupture de pente)
  int zone(double x, double y) const {
    const double d = std::fabs(x - axis(y));
    if (d < 30) return 2;
    if (std::fabs(d - 1000) < 30) return 3;
    return d < 1000 ? 1 : 0;
  }
};

enum Spike : uint8_t { kNone = 0, kAeration = 1, kDouble = 2, kSurface = 3 };

struct Survey {
  PointCloud pc;
  std::vector<uint8_t> truth;  // Spike de chaque sonde
  std::vector<uint8_t> zone;   // zone de la sonde (Terrain::zone)
  long long spikes[4] = {0, 0, 0, 0};
};

// Routes est-ouest tous les 100 m et nord-sud tous les 200 m, sondes tous les 3 m, dans l'ordre du levé ;
// bruit de profondeur 0,1 m + 0,2 %, position GNSS à 0,8 m près ; une rafale de pics démarre avec la probabilité
// `rate` à chaque sonde
Survey MakeSurvey(unsigned seed, double rate, int repeat = 1) {
  Survey s;
  std::mt19937 rng(seed);
  std::normal_distribution<double> nz(0, 1), np(0, 0.8);
  std::uniform_real_distribution<double> u(0, 1);
  const double mx = Mx();
  Terrain T;
  int burst = 0;
  uint8_t kind = kNone;
  auto sound = [&](double x, double y) {
    const double zt = T.z(x, y);
    double z = zt + nz(rng) * (0.1 + 0.002 * zt);
    if (burst == 0 && u(rng) < rate) {
      const double r = u(rng);
      kind = r < 0.6 ? kAeration : r < 0.85 ? kDouble : kSurface;
      burst = kind == kAeration ? 1 + (int)(u(rng) * 12) : kind == kDouble ? 1 + (int)(u(rng) * 8)
                                                                            : 1 + (int)(u(rng) * 3);
    }
    uint8_t t = kNone;
    if (burst > 0) {
      --burst;
      t = kind;
      if (kind == kAeration) z = zt * (1.25 + 0.75 * u(rng));
      else if (kind == kDouble) z = 2 * zt + nz(rng) * 0.3;
      else z = 0.2 + 2.3 * u(rng);
    }
    const double xs = x + T.ox + np(rng), ys = y + T.oy + np(rng);
    s.pc.add(kLon0 + xs / mx, kLat0 + ys / kMy, (float)z);
    s.truth.push_back(t);
    s.zone.push_back((uint8_t)T.zone(x, y));
    ++s.spikes[t];
  };
  for (int rep = 0; rep < repeat; ++rep) {
    T.ox = (rep % 20) * 3500.0;
    T.oy = (rep / 20) * 2500.0;
    for (int l = 0; l < 20; ++l) {  // est-ouest, sens alterné
      const double y = 50 + 100.0 * l;
      for (int k = 0; k <= 1000; ++k) sound(l % 2 ? 3000 - 3.0 * k : 3.0 * k, y);
    }
    for (int l = 0; l < 15; ++l) {  // nord-sud
      const double x = 100 + 200.0 * l;
      for (int k = 0; k <= 666; ++k) sound(x, l % 2 ? 2000 - 3.0 * k : 3.0 * k);
    }
  }
  s.pc.computeBounds();
  return s;
}

struct Score {
  long long spikes = 0, found = 0, good[4] = {0, 0, 0, 0}, alarms[4] = {0, 0, 0, 0};
  long long byKind[4] = {0, 0, 0, 0}, foundKind[4] = {0, 0, 0, 0};
  double recall() const { return spikes ? (double)found / spikes : 1; }
  double fa(int z) const { return good[z] ? (double)alarms[z] / good[z] : 0; }
  double faAll() const {
    long long g = 0, a = 0;
    for (int z = 0; z < 4; ++z) { g += good[z]; a += alarms[z]; }
    return g ? (double)a / g : 0;
  }
};

Score Rate(const Survey& s, const std::vector<uint8_t>& flag) {
  Score r;
  for (size_t k = 0; k < s.truth.size(); ++k) {
    const bool rej = !flag.empty() && flag[k] != kSoundKept;
    if (s.truth[k] != kNone) {
      ++r.spikes;
      ++r.byKind[s.truth[k]];
      r.found += rej;
      r.foundKind[s.truth[k]] += rej;
    } else {
      ++r.good[s.zone[k]];
      r.alarms[s.zone[k]] += rej;
    }
  }
  return r;
}

void PrintScore(const char* what, const Score& r) {
  std::printf("T20 %s : %lld pics, %.2f %% retrouvés (aération %.1f %%, double écho %.1f %%, surface %.1f %%) ; "
              "fausses alarmes %.3f %% (plateau %.3f %%, flancs %.3f %%, fond %.3f %%, bords %.3f %%)\n",
              what, r.spikes, 100 * r.recall(), 100.0 * r.foundKind[1] / std::max(1LL, r.byKind[1]),
              100.0 * r.foundKind[2] / std::max(1LL, r.byKind[2]), 100.0 * r.foundKind[3] / std::max(1LL, r.byKind[3]),
              100 * r.faAll(), 100 * r.fa(0), 100 * r.fa(1), 100 * r.fa(2), 100 * r.fa(3));
}

bool WriteXyz(const std::string& path, const PointCloud& pc) {
  FILE* f = bathycore::util::OpenUtf8(path, "wb");
  if (!f) return false;
  for (size_t k = 0; k < pc.size(); ++k)
    std::fprintf(f, "%.7f %.7f %.2f\n", pc.lon(k), pc.lat(k), pc.z[k]);
  return std::fclose(f) == 0;
}

// Pixels mesurés (non interpolés) de la surface fusionnée au niveau natif dont le centre est dans `e`, et plus
// grande profondeur parmi eux (m)
void PixelsIn(const std::string& dir, const SoundingEdit& e, long long& n, double& zmax) {
  n = 0;
  zmax = -1e9;
  BathyDb db;
  std::string err;
  if (!db.open(dir, err) || db.sources().empty()) return;
  const int lv = db.sources()[0].level;
  double a, b, c, d, x0, y0, x1, y1;
  e.bounds(a, b, c, d);
  LonLatToPixel(lv, a, d, x0, y0);
  LonLatToPixel(lv, b, c, x1, y1);
  for (int ty = (int)std::floor(y0 / 256); ty <= (int)std::floor(y1 / 256); ++ty)
    for (int tx = (int)std::floor(x0 / 256); tx <= (int)std::floor(x1 / 256); ++tx) {
      DepthTile t;
      if (!db.readMerged(lv, tx, ty, t)) continue;
      for (int k = 0; k < DepthTile::kN; ++k) {
        if (t.v[k] == DepthTile::kEmpty || t.isInterp(k)) continue;
        double lo, la;
        PixelToLonLat(lv, tx * 256.0 + (k & 255) + 0.5, ty * 256.0 + (k >> 8) + 0.5, lo, la);
        if (!e.contains(lo, la)) continue;
        ++n;
        zmax = std::max(zmax, t.v[k] / 1000.0);
      }
    }
}

SoundingEdit Box(double x0, double y0, double x1, double y1, bool restore, const std::string& src) {
  SoundingEdit e;
  e.restore = restore;
  if (!src.empty()) e.sources.push_back(src);
  const double mx = Mx();
  const double xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
  for (int k = 0; k < 4; ++k) {
    e.lon.push_back(kLon0 + xs[k] / mx);
    e.lat.push_back(kLat0 + ys[k] / kMy);
  }
  return e;
}

}  // namespace t20

static int TestSpikes() {
  using namespace t20;
  const auto t0 = clk::now();
  std::string e;
  // 1) filtre seul, sur le levé simulé en mémoire
  const Survey s = MakeSurvey(20, 0.003);
  SurveyShape shape = AnalyzeSurvey(s.pc, Instrument::SingleBeam);
  SpikeParams sp;
  sp.on = true;
  Score along, both;
  {
    PointCloud pc = s.pc;
    SpikeParams a = sp;
    a.cross = false;
    SpikeFilter f(a, 48.3, shape.nn50, shape.gap95);
    f.run(pc);
    along = Rate(s, pc.flag);
    PrintScore("le long des routes seul", along);
  }
  PointCloud pc = s.pc;
  SpikeFilter f(sp, 48.3, shape.nn50, shape.gap95);
  f.run(pc);
  both = Rate(s, pc.flag);
  const SpikeStats& st = f.stats();
  std::printf("T20 levé simulé : %zu sondes, espacement %.1f m, lignes %.0f m ; case %.0f m, coupure %.0f m, %zu cases ; "
              "essayées %lld le long des routes, %lld entre routes ; %.0f ms de calcul\n",
              s.pc.size(), shape.nn50, shape.gap95, st.cellM, st.gapM, st.cells, st.alongTested, st.crossTested,
              st.seconds * 1000);
  PrintScore("filtre complet", both);
  if (std::getenv("PD_T20_DIAG")) {  // diagnostic : pics manqués par zone et par longueur de rafale
    long long miss[4][4] = {}, tot[4][4] = {};
    for (size_t k = 0; k < s.truth.size(); ++k) {
      if (!s.truth[k]) continue;
      size_t a = k, b = k;
      while (a > 0 && s.truth[a - 1]) --a;
      while (b + 1 < s.truth.size() && s.truth[b + 1]) ++b;
      const int L = (int)std::min<size_t>(3, (b - a) / 4);
      ++tot[s.zone[k]][L];
      miss[s.zone[k]][L] += pc.flag[k] == kSoundKept;
    }
    for (int z = 0; z < 4; ++z)
      std::printf("  zone %d : manqués %lld/%lld (rafale 1-4), %lld/%lld (5-8), %lld/%lld (9-12), %lld/%lld (13+)\n", z,
                  miss[z][0], tot[z][0], miss[z][1], tot[z][1], miss[z][2], tot[z][2], miss[z][3], tot[z][3]);
    for (size_t k = 0; k < s.truth.size(); ++k)
      if (s.truth[k] && pc.flag[k] == kSoundKept && std::getenv("PD_T20_DIAG")[0] == '2')
        std::printf("  manqué k=%zu type %d zone %d z=%.1f\n", k, s.truth[k], s.zone[k], s.pc.z[k]);
  }
  CHECK(pc.flag.size() == s.pc.size());
  CHECK(st.alongTested > (long long)s.pc.size() * 9 / 10 && st.crossTested > (long long)s.pc.size() * 8 / 10);
  // cible de la tâche : au moins 95 % des pics retrouvés, moins de 1 % de fausses alarmes sur la pente
  CHECK(both.recall() >= 0.95);
  CHECK(both.fa(1) < 0.01 && both.fa(2) < 0.01 && both.fa(3) < 0.01 && both.fa(0) < 0.01);
  CHECK(both.recall() >= along.recall());
  // filtre désactivé : aucun drapeau
  {
    PointCloud q = s.pc;
    SpikeParams off = sp;
    off.along = off.cross = false;
    SpikeFilter g(off, 48.3, shape.nn50, shape.gap95);
    g.run(q);
    long long n = 0;
    for (uint8_t x : q.flag) n += x != kSoundKept;
    CHECK(n == 0);
  }

  // 2) import d'un XYZ : lecture entière et par blocs identiques ; sondes rejetées rangées à part
  const std::string xyz = Tmp("pd_t20_leve_SIMULE.xyz");
  CHECK(WriteXyz(xyz, s.pc));
  LayerParams p = t17::Params(xyz, 2, 2.0);
  p.interpD = 40;
  p.interpMethod = 1;  // TIN
  p.spike = sp;
  p.spike.cellM = st.cellM;  // valeurs automatiques : d'après l'analyse, faite sur le premier bloc en lecture par blocs
  p.spike.gapM = st.gapM;
  const ImportReadLimits whole{~0ull, 0};
  const ImportReadLimits blocks{0, 7000};  // ~5 blocs, fenêtre continue d'un bloc au suivant
  FileImportResult r;
  const std::string dA = Tmp("pd_t20_db_a"), dB = Tmp("pd_t20_db_b");
  CHECK(t17::Import(dA, p, whole, r, e) && !r.streamed);
  CHECK(t17::Import(dB, p, blocks, r, e) && r.streamed);
  t17::Dig ga, gb;
  CHECK(t17::Digest(dA, 1, 0, 0, 0, ga) && t17::Digest(dB, 1, 0, 0, 0, gb));
  long long nRejA = 0, nRejB = 0;
  std::string info;
  int64_t srcA = 0;
  {
    BathyDb a, b;
    CHECK(a.open(dA, e) && b.open(dB, e));
    srcA = a.sources()[0].id;
    nRejA = a.rejectedCount(srcA);
    nRejB = b.rejectedCount(b.sources()[0].id);
    info = a.sources()[0].info;
    // nombres lus avec les sources (liste de Gestion des données) : filtre seul, pas encore d'édition
    CHECK(a.sources()[0].rejectedFilter == nRejA && a.sources()[0].rejectedEdit == 0);
    std::vector<RejectedSounding> rv;
    CHECK(a.rejectedIn(-180, 180, -90, 90, rv, e));
    CHECK((long long)rv.size() == nRejA);
    long long deep = 0;
    for (const RejectedSounding& x : rv) deep += x.z > 600;  // doubles échos du fond du canyon : valeur d'origine
    CHECK(deep > 0);
  }
  std::printf("T20 import : %lld pixels (%lld interpolés), %lld sondes rejetées (entier) / %lld (par blocs) ; %s\n",
              ga.px, ga.filled, nRejA, nRejB, info.c_str());
  CHECK(ga == gb && nRejA == nRejB);
  // proche du filtre en mémoire (XYZ arrondi au centimètre, latitude du filtre arrondie au degré)
  CHECK(std::llabs(nRejA - (st.along + st.cross)) <= (st.along + st.cross) / 20);
  CHECK(info.find(pd::tr("sondes rejetées")) != std::string::npos);

  // 3) éditions : rejet d'une zone du flanc, puis rétablissement d'une zone qui contient des pics rejetés par le
  //    filtre ; base éditée = réimport avec les mêmes éditions (fichier BathyView_edits.json du dossier)
  const std::string name = "pd_t20_leve_SIMULE.xyz";
  SoundingEditSet set;
  const SoundingEdit rejBox = Box(600, 300, 800, 520, false, name);
  CHECK(set.add(rejBox));
  CHECK(set.save(dA, e));
  long long before = 0, after = 0;
  double zmx;
  t20::PixelsIn(dA, set.edits()[0], before, zmx);
  {
    BathyDb a;
    CHECK(a.open(dA, e));
    EditResult er;
    CHECK(a.applyEdit(set.edits()[0], DbPriority::ResolutionDate, e, nullptr, nullptr, &er));
    std::printf("T20 édition (rejet) : %d source, %lld pixels rejetés\n", er.sources, er.rejected);
    CHECK(er.sources == 1 && er.rejected == before && before > 50);
    std::string e2;
    CHECK(a.reloadSources(e2));
    CHECK(a.sources()[0].rejectedEdit == before && a.sources()[0].rejectedFilter <= nRejA);
  }
  t20::PixelsIn(dA, set.edits()[0], after, zmx);
  CHECK(after == 0);
  const std::string dC = Tmp("pd_t20_db_c");
  auto reimport = [&](const std::string& dir, const LayerParams& lp, const SoundingEditSet& es) -> bool {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::string e2;
    if (!es.save(dir, e2)) return false;
    BathyDb db;
    if (!db.open(dir, e2)) return false;
    std::atomic<bool> stop{false};
    FileImportResult r2;
    return ImportFileToDb(db, lp, "", DbPriority::ResolutionDate, whole, nullptr, nullptr, &stop, r2, e2);
  };
  CHECK(reimport(dC, p, set));
  t17::Dig gA1, gC1;
  CHECK(t17::Digest(dA, 1, 0, 0, 0, gA1) && t17::Digest(dC, 1, 0, 0, 0, gC1));
  std::printf("T20 rejet : base éditée %s du réimport (%lld / %lld pixels)\n", gA1 == gC1 ? "identique" : "DIFFÉRENTE",
              gA1.px, gC1.px);
  CHECK(gA1 == gC1 && !(gA1 == ga));
  // rétablissement : zone du fond du canyon, où le filtre a rejeté des doubles échos
  const Terrain T;
  const double ax = T.axis(1000);
  SoundingEdit resBox = Box(ax - 120, 800, ax + 120, 1300, true, "");  // toutes les sources
  long long rejIn = 0;
  {
    BathyDb a;
    CHECK(a.open(dA, e));
    std::vector<RejectedSounding> rv;
    double lo0, lo1, la0, la1;
    resBox.bounds(lo0, lo1, la0, la1);
    CHECK(a.rejectedIn(lo0, lo1, la0, la1, rv, e, srcA));
    for (const RejectedSounding& x : rv) rejIn += resBox.contains(x.lon, x.lat);
  }
  CHECK(set.add(resBox));
  CHECK(set.save(dA, e));
  {
    BathyDb a;
    CHECK(a.open(dA, e));
    EditResult er;
    CHECK(a.applyEdit(set.edits()[1], DbPriority::ResolutionDate, e, nullptr, nullptr, &er));
    std::printf("T20 édition (rétablissement) : %lld sondes rejetées dans la zone, %lld rétablies\n", rejIn,
                er.restored);
    CHECK(er.restored >= rejIn * 9 / 10 && rejIn > 5);
  }
  t20::PixelsIn(dA, set.edits()[1], after, zmx);
  CHECK(zmx > 900);  // doubles échos (plus de 1 000 m) de nouveau dans la surface
  CHECK(reimport(dC, p, set));
  t17::Dig gA2, gC2;
  CHECK(t17::Digest(dA, 1, 0, 0, 0, gA2) && t17::Digest(dC, 1, 0, 0, 0, gC2));
  std::printf("T20 rétablissement : base éditée %s du réimport\n", gA2 == gC2 ? "identique" : "DIFFÉRENTE");
  CHECK(gA2 == gC2);
  // l'édition l'emporte sur le filtre, quels que soient ses réglages : filtre arrêté, puis très strict
  {
    LayerParams q = p;
    q.spike.on = false;
    CHECK(reimport(dC, q, set));
    long long n = 0;
    double z;
    t20::PixelsIn(dC, set.edits()[0], n, z);
    CHECK(n == 0);
    q.spike.on = true;
    q.spike.rel = 0.001;
    q.spike.abs = 0.05;
    q.spike.madK = 0.5;
    CHECK(reimport(dC, q, set));
    t20::PixelsIn(dC, set.edits()[0], n, z);
    CHECK(n == 0);
    BathyDb c;
    CHECK(c.open(dC, e));
    std::vector<RejectedSounding> rv;
    double lo0, lo1, la0, la1;
    resBox.bounds(lo0, lo1, la0, la1);
    CHECK(c.rejectedIn(lo0, lo1, la0, la1, rv, e));
    long long inside = 0;
    for (const RejectedSounding& x : rv) {
      double gx, gy, cl, ca;
      LonLatToPixel(c.sources()[0].level, x.lon, x.lat, gx, gy);
      PixelToLonLat(c.sources()[0].level, std::floor(gx) + 0.5, std::floor(gy) + 0.5, cl, ca);
      inside += resBox.contains(cl, ca);
    }
    std::printf("T20 filtre très strict : %lld sondes rejetées en tout, %lld dans la zone rétablie\n",
                c.rejectedCount(c.sources()[0].id), inside);
    CHECK(inside == 0 && c.rejectedCount(c.sources()[0].id) > nRejA);
  }
  // 4) fichier des éditions : relu à l'identique ; version majeure inconnue refusée
  {
    SoundingEditSet r2;
    CHECK(r2.load(dA, e) && r2.edits().size() == 2);
    CHECK(SoundingEditSet::ToJson(r2.edits()) == SoundingEditSet::ToJson(set.edits()));
    CHECK(r2.edits()[0].uuid.size() == 36 && r2.edits()[1].restore && r2.edits()[1].sources.empty());
    std::vector<SoundingEdit> v;
    CHECK(!SoundingEditSet::FromJson("{\"format\":\"bathyview-edits\",\"version\":\"2.0\",\"edits\":[]}", v, e));
    CHECK(r2.forSource("autre.xyz").size() == 1 && r2.forSource(name).size() == 2);
  }
  // 5) redécoupage : sondes rejetées gardées ; retrait de la source : effacées
  {
    BathyDb a;
    CHECK(a.open(dA, e));
    const long long n0 = a.rejectedCount(a.sources()[0].id);
    CHECK(a.resplit(0.1, e));
    CHECK(a.rejectedCount(a.sources()[0].id) == n0 && n0 > 0);
    const int64_t id = a.sources()[0].id;
    CHECK(a.removeSource(id, DbPriority::ResolutionDate, e));
    std::vector<RejectedSounding> rv;
    CHECK(a.rejectedIn(-180, 180, -90, 90, rv, e) && rv.empty());
  }
  std::error_code ec;
  for (const std::string& d : {dA, dB, dC}) std::filesystem::remove_all(d, ec);
  std::filesystem::remove(xyz, ec);
  std::printf("T20 filtre des sondes aberrantes et éditions : OK (%.0f ms)\n", ms(t0));
  return 0;
}

// Essai manuel : temps d'import d'un gros XYZ simulé (lecture par blocs), sans puis avec le filtre
static int TestSpikesBig(const std::string& dirIn, double millions) {
  using namespace t20;
  const std::string dir = dirIn.empty() ? Tmp("pd_t20_gros") : dirIn;
  std::filesystem::create_directories(dir);
  const int repeat = std::max(1, (int)std::lround(millions * 1e6 / 30000.0));
  const auto t0 = clk::now();
  const Survey s = MakeSurvey(21, 0.003, repeat);
  const std::string xyz = dir + "/pd_t20_gros_SIMULE.xyz";
  CHECK(WriteXyz(xyz, s.pc));
  std::printf("T20 gros : %.1f M sondes, %.0f Mo écrits en %.0f s\n", s.pc.size() / 1e6,
              bathycore::util::FileSize(xyz) / 1048576.0, ms(t0) / 1000);
  double secs[2] = {0, 0};
  for (int on = 0; on < 2; ++on) {
    LayerParams p = t17::Params(xyz, 2, 0);  // résolution d'après le levé, comme le plugin
    p.spike.on = on == 1;
    FileImportResult r;
    std::string e;
    const auto t1 = clk::now();
    CHECK(t17::Import(dir + "/db", p, ImportReadLimits(), r, e));
    secs[on] = ms(t1) / 1000;
    BathyDb db;
    CHECK(db.open(dir + "/db", e));
    std::printf("T20 gros : import %s filtre en %.1f s (lecture par blocs %s), %lld sondes rejetées, mémoire de "
                "pointe %.0f Mo\n",
                on ? "avec" : "sans", secs[on], r.streamed ? "oui" : "non", db.rejectedCount(db.sources()[0].id),
                PeakMemory() / 1048576.0);
  }
  std::printf("T20 gros : surcoût du filtre %.1f s (%.0f %%)\n", secs[1] - secs[0],
              100 * (secs[1] - secs[0]) / std::max(1e-9, secs[0]));
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  return 0;
}

// Essai manuel (point 4 de T20, bande blanche) : `test_core --bande` ; levé en routes est-ouest, serrées (60 m) au
// début du fichier puis espacées (160 m). En lecture par blocs, la distance d'interpolation D automatique vient de
// l'analyse du premier bloc : mesure des rangées de pixels vides entre les routes, lecture entière et par blocs.
static int TestBandRepro() {
  using namespace t20;
  const double mx = Mx();
  PointCloud pc;
  std::mt19937 rng(4);
  std::normal_distribution<double> nz(0, 0.2);
  for (int l = 0; l < 40; ++l) {
    const double y = l < 12 ? 60.0 * l : 60.0 * 11 + 160.0 * (l - 11);
    for (int k = 0; k <= 1000; ++k) {
      const double x = l % 2 ? 3000 - 3.0 * k : 3.0 * k;
      pc.add(kLon0 + x / mx, kLat0 + y / kMy, (float)(300 + 0.1 * y + nz(rng)));
    }
  }
  pc.computeBounds();
  const std::string xyz = Tmp("pd_t20_bande_SIMULE.xyz");
  CHECK(WriteXyz(xyz, pc));
  LayerParams p = t17::Params(xyz, 2, 4.0);
  std::string e;
  for (int streamed = 0; streamed < 2; ++streamed) {
    const std::string dir = Tmp(streamed ? "pd_t20_bande_b" : "pd_t20_bande_w");
    FileImportResult r;
    CHECK(t17::Import(dir, p, streamed ? ImportReadLimits{0, 12000} : ImportReadLimits{~0ull, 0}, r, e));
    BathyDb db;
    CHECK(db.open(dir, e));
    const DbSource& s = db.sources()[0];
    // rangées de pixels vides (ni mesurées ni interpolées) au milieu du levé : routes serrées, puis espacées
    const int lv = s.level;
    auto emptyRows = [&](double ya, double yb, long long& rows) {
      double x, p0, p1, xx;
      LonLatToPixel(lv, kLon0 + 1500 / mx, kLat0 + yb / kMy, x, p0);
      LonLatToPixel(lv, kLon0 + 1500 / mx, kLat0 + ya / kMy, xx, p1);
      long long n = 0;
      rows = 0;
      for (long long py = (long long)p0; py <= (long long)p1; ++py) {
        DepthTile t;
        const long long px = (long long)x;
        ++rows;
        if (!db.readMerged(lv, (int)(px >> 8), (int)(py >> 8), t) ||
            t.v[(size_t)((py & 255) * 256 + (px & 255))] == DepthTile::kEmpty)
          ++n;
      }
      return n;
    };
    long long r0, r1;
    const long long e0 = emptyRows(0, 660, r0), e1 = emptyRows(700, 5100, r1);
    std::printf("T20 bande (%s) : rangées vides %lld/%lld (routes à 60 m), %lld/%lld (routes à 160 m) ; %s\n",
                streamed ? "par blocs" : "entier", e0, r0, e1, r1, s.info.c_str());
  }
  std::error_code ec;
  std::filesystem::remove(xyz, ec);
  return 0;
}
