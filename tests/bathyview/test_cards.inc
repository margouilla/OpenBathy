// OpenBathy - BathyView : essais des fiches d'identité des levés (T25)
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

// Inclus par test_core.cpp. Base fabriquée : ancienne base sans fiche, saisie, plusieurs levés, réimport, retrait,
// redécoupage, source « Direct » convertie, version plus ancienne, .pdb copié seul, fichier illisible, accents et textes
// longs, exports GeoTIFF et XYZ avec et sans auteur, surface fusionnée, données simulées.

namespace cards_test {
inline std::string All(const std::filesystem::path& dir) {  // tous les octets des .pdb, journaux compris
  std::string all, one;
  for (const auto& e : std::filesystem::directory_iterator(dir))
    if (e.path().filename().u8string().find(".pdb") != std::string::npos &&
        bathycore::util::ReadWholeFile(e.path().u8string(), one))
      all += one;
  return all;
}
// SQL sur chaque .pdb ; rend la concaténation des premières colonnes
inline std::string Sql(const std::filesystem::path& dir, const std::string& sql) {
  std::string out;
  std::set<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(dir))
    if (e.path().extension() == ".pdb") files.insert(e.path());
  for (const auto& p : files) {
    sqlite3* h = nullptr;
    if (sqlite3_open(p.u8string().c_str(), &h) != SQLITE_OK) return "échec";
    sqlite3_stmt* q = nullptr;
    const char* rest = sql.c_str();
    while (*rest && sqlite3_prepare_v2(h, rest, -1, &q, &rest) == SQLITE_OK && q) {
      while (sqlite3_step(q) == SQLITE_ROW) {
        const void* b = sqlite3_column_blob(q, 0);
        out.append((const char*)b, b ? (size_t)sqlite3_column_bytes(q, 0) : 0);
        out += '\n';
      }
      sqlite3_finalize(q);
      q = nullptr;
    }
    sqlite3_close(h);
  }
  return out;
}
inline bool Has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
}  // namespace cards_test

int TestCards() {
  namespace fs = std::filesystem;
  namespace x = cards_test;
  const fs::path dir = fs::temp_directory_path() / fs::u8path(u8"bathyview_fiches_é"), base = dir / "base";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(base);
  const std::string folder = base.u8string(), json = (base / kSurveyCardFile).u8string();
  const DbPriority prio = DbPriority::ResolutionDate;
  std::string err, text, bytes;

  {  // accord, dates, nettoyage, fusion de fiches, instrument proposé
    SurveyCard c;
    SurveyCardChange h;
    CHECK(!h.any() && !ApplyCardChange(c, h, "2027-01-01", "t1") && !c.touched());
    h.licence = true;
    h.to.licence = "CC0-1.0";
    CHECK(ApplyCardChange(c, h, "2027-01-01", "t1") && c.sharing == SurveySharing::NotStated && c.sharingDate.empty());
    CHECK(SurveySharingEnglish(c) == "not stated (counts as no)");  // licence libre : accord jamais déduit
    h = SurveyCardChange();
    h.sharing = true;
    h.to.sharing = SurveySharing::Yes;
    CHECK(ApplyCardChange(c, h, "2027-01-02", "t2") && SurveySharingEnglish(c) == "yes (2027-01-02)");
    CHECK(!ApplyCardChange(c, h, "2027-01-09", "t3") && c.sharingDate == "2027-01-02" && c.changed == "t2");
    SurveyCard yes = c, other;
    h.to.sharing = SurveySharing::NotStated;  // accord retiré
    CHECK(ApplyCardChange(c, h, "2027-01-03", "t4") && c.sharingDate == "2027-01-03" && c.sharing == SurveySharing::NotStated);
    other.changed = "t5";
    other.instrument = "B";
    yes.instrument = "A";
    yes.author = "Y";
    SurveyCard m = MergeCards({yes, other});
    CHECK(m.instrument == "B" && m.author == "Y" && m.licence == "CC0-1.0" && m.sharing == SurveySharing::NotStated);
    other.sharing = SurveySharing::Yes;
    other.sharingDate = "2027-01-05";
    m = MergeCards({yes, other});
    CHECK(m.sharing == SurveySharing::Yes && m.sharingDate == "2027-01-05");
    other.sharing = SurveySharing::No;
    CHECK(MergeCards({yes, other}).sharing == SurveySharing::No && MergeCards({yes, SurveyCard()}).sharing == SurveySharing::NotStated);
    SurveyCard r;
    CHECK(ParseSurveyCard("{\"licence\":\"CC-BY-5.0\",\"method\":\"satellite\",\"sharing\":\"maybe\",\"changed\":\"t\"}", r));
    CHECK(SurveyLicenceEnglish(r) == "CC-BY-5.0" && r.method == SurveyMethod::Other && r.sharing == SurveySharing::NotStated);
    CHECK(InstrumentOfFile("C:/x/A.SL3") == "Lowrance / Simrad / B&G" && InstrumentOfFile("a.xyz").empty() && InstrumentOfFile("a.dat").empty());
    CHECK(InstrumentOfSensors({"Sondeur mer (Ping 1D, COM3)", "Sondeur proue (DPT, UDP:10110)", "log.rsd/0", "log.rsd/1", "x/y", ""}) ==
          "Ping 1D + Sondeur proue + Garmin");
    for (int k = 0; k < kSurveyLicences - 1; ++k) CHECK(SurveyLicenceIndex(SurveyLicenceAt(k).code) == k);
  }

  const auto cloud = [](double lon0, double lat0, float z) {
    PointCloud pc;
    for (int j = 0; j < 40; ++j)
      for (int i = 0; i < 40; ++i) pc.add(lon0 + i * 0.0002, lat0 + j * 0.0002, z + 0.01f * (float)(i + j));
    pc.computeBounds();
    return pc;
  };
  const auto import = [&](BathyDb& db, const PointCloud& pc, const std::string& name, int64_t& id, const char* params = "") {
    DbSource m;
    m.name = name;
    m.path = "C:/Users/quelqu'un/secret/" + name;
    m.date = "2025-06-14";
    m.res = 20;
    m.datum = (int)Datum::Msl;
    m.params = params;
    return db.importCloud(pc, m, false, prio, err, nullptr, nullptr, &id);
  };
  // à cheval sur deux cellules ; un voisin ; un troisième par-dessus le premier
  const PointCloud A = cloud(-4.504, 48.10, 10), B = cloud(-4.47, 48.10, 20), C = cloud(-4.503, 48.103, 30);
  int64_t ia = 0, ib = 0, ic = 0;
  {  // base d'avant les fiches : ni fichier ni table
    BathyDb db;
    CHECK(db.open(folder, err) && import(db, A, u8"baie é.xyz", ia) && import(db, B, "B.xyz", ib));
    CHECK(import(db, C, "C.xyz", ic, "simulated=1\n"));
    CHECK(db.replaceCards(ia, {}, err) && db.syncCards(err) && bathycore::util::FileSize(json) < 0);
  }
  CHECK(x::Sql(base, "DROP TABLE survey_cards;").empty());
  BathyDb db;
  CHECK(db.open(folder, err) && db.sources().size() == 3 && db.cardsError().empty());
  for (const DbSource& d : db.sources()) CHECK(!d.card.touched() && !d.card.licenceKnown());
  CHECK(db.syncCards(err) && bathycore::util::FileSize(json) < 0);  // rien d'écrit sans saisie
  const std::string tiles = "SELECT data FROM src_tiles ORDER BY src,z,x,y; SELECT data FROM merged ORDER BY z,x,y;";
  const std::string surfaces = x::Sql(base, tiles);
  CHECK(surfaces.size() > 1000);

  // saisie : accents, autres alphabets, texte trop long coupé entre deux caractères
  const std::string author = u8"Équipe « Été » & Œuvre <\"Ж\">", remark = u8"ligne 1 é\nligne 2 | fin";
  SurveyCardChange h;
  h.author = h.licence = h.instrument = h.method = h.sharing = h.remark = true;
  h.to.author = author;
  h.to.licence = "CC-BY-4.0";
  h.to.instrument = u8"Marque Modèle 200";
  h.to.method = SurveyMethod::MultiBeam;
  h.to.sharing = SurveySharing::Yes;
  h.to.remark = remark;
  CHECK(db.setCards({ia}, h, err));
  CHECK(!db.setCards({ia, 12345}, h, err) && !db.source(ib)->card.touched());  // source inconnue : rien
  // plusieurs levés : seul le champ touché change
  SurveyCardChange one;
  one.instrument = true;
  for (int k = 0; k < 400; ++k) one.to.instrument += u8"é";
  CHECK(db.setCards({ia, ib}, one, err));
  CHECK(db.source(ia)->card.author == author && db.source(ia)->card.licence == "CC-BY-4.0" && db.source(ia)->card.sharing == SurveySharing::Yes);
  CHECK(db.source(ib)->card.author.empty() && !db.source(ib)->card.licenceKnown() && db.source(ib)->card.sharing == SurveySharing::NotStated);
  CHECK(db.source(ib)->card.instrument.size() == 300 && db.source(ib)->card.instrument == db.source(ia)->card.instrument);
  one.to.instrument = h.to.instrument;
  CHECK(db.setCards({ia}, one, err));
  CHECK(x::Sql(base, tiles) == surfaces);  // aucune surface recalculée
  // .pdb : ni auteur ni remarque
  CHECK(bathycore::util::ReadWholeFile(json, text) && x::Has(text, u8"Équipe") && x::Has(text, "ligne 2"));
  bytes = x::All(base);
  CHECK(x::Has(bytes, "CC-BY-4.0") && !x::Has(bytes, u8"Équipe") && !x::Has(bytes, "ligne 2"));
  const auto same = [&](const DbSource* d) {
    return d && d->card.author == author && d->card.remark == remark && d->card.licence == "CC-BY-4.0" &&
           d->card.instrument == h.to.instrument && d->card.method == SurveyMethod::MultiBeam &&
           d->card.sharing == SurveySharing::Yes && d->card.sharingDate.size() == 10;
  };
  {
    BathyDb again;
    CHECK(again.open(folder, err) && same(again.source(ia)));
  }

  // exports d'un levé : sans puis avec auteur ; jamais de chemin
  const auto file = [&](const char* n) { return (dir / n).u8string(); };
  SurveyExportOptions o;
  SurveyExportResult r;
  for (const bool xyz : {false, true})
    for (const bool personal : {false, true}) {
      o = SurveyExportOptions();
      o.id = ia;
      o.format = xyz ? SurveyFormat::Xyz : SurveyFormat::GeoTiff;
      o.personal = personal;
      const std::string p = file(xyz ? "a.xyz" : "a.tif");
      CHECK(ExportSurvey(db, o, p, r, err) && bathycore::util::ReadWholeFile(p, bytes));
      CHECK(x::Has(bytes, "Licence: CC BY 4.0") && x::Has(bytes, u8"Marque Modèle 200") && x::Has(bytes, "multibeam echosounder"));
      CHECK(x::Has(bytes, "yes (20") && !x::Has(bytes, "secret") && !x::Has(bytes, "quelqu"));
      CHECK(x::Has(bytes, u8"Équipe") == personal && x::Has(bytes, "ligne 2") == personal);
      if (xyz) {  // relu : même nombre de points, lignes annoncées exactes
        PointCloud pc;
        LoadOptions lo;
        CHECK(LoadXYZ(p, lo, pc, err) && (long long)pc.size() == r.cells);
        size_t lines = 0, at = 0;
        while (at < bytes.size() && bytes[at] == '#') { ++lines; at = bytes.find('\n', at) + 1; }
        CHECK(x::Has(bytes.substr(0, 200), ", " + std::to_string(lines) + " header lines"));
      }
    }
  // fiche vide : « unknown », jamais deviné ; simulé toujours marqué, même avec une fiche
  o = SurveyExportOptions();
  o.id = ic;
  o.format = SurveyFormat::Xyz;
  o.personal = true;
  CHECK(ExportSurvey(db, o, file("c_SIMULATION.xyz"), r, err) && bathycore::util::ReadWholeFile(file("c_SIMULATION.xyz"), bytes));
  CHECK(x::Has(bytes, "# Licence: unknown") && x::Has(bytes, "# Instrument: unknown") && x::Has(bytes, "# Method: unknown"));
  CHECK(x::Has(bytes, "not stated (counts as no)") && x::Has(bytes, "# Author: unknown") && !x::Has(bytes, "# Remark"));
  CHECK(db.setCards({ic}, one, err) && ExportSurvey(db, o, file("c_SIMULATION.xyz"), r, err));
  CHECK(bathycore::util::ReadWholeFile(file("c_SIMULATION.xyz"), bytes) && x::Has(bytes, "# SIMULATION: simulated data"));
  CHECK(IsSimulatedSource(*db.source(ic)));

  // surface fusionnée : licence et accord de chaque levé ; sans la liste, décompte sans nom
  for (const bool xyz : {false, true})
    for (const bool origin : {true, false}) {
      o = SurveyExportOptions();
      o.merged = true;
      o.format = xyz ? SurveyFormat::Xyz : SurveyFormat::GeoTiff;
      o.level = db.source(ia)->level;
      o.datum = Datum::Msl;
      o.origin = origin;
      const std::string p = file(xyz ? "f_SIMULATION.xyz" : "f_SIMULATION.tif");
      CHECK(ExportSurvey(db, o, p, r, err) && bathycore::util::ReadWholeFile(p, bytes) && r.bySource.size() == 3);
      CHECK(x::Has(bytes, "no single licence, see each survey") && x::Has(bytes, "SIMULATION") && !x::Has(bytes, u8"Équipe"));
      CHECK(x::Has(bytes, "licence: CC BY 4.0, instrument") == origin && x::Has(bytes, "licence: unknown, instrument") == origin);
      CHECK(x::Has(bytes, "CC BY 4.0 (1), unknown (2); sharing: yes (1), no or not stated (2)") == !origin);
      CHECK(x::Has(bytes, "B.xyz") == origin && !x::Has(bytes, "secret"));
      o.personal = true;
      CHECK(ExportSurvey(db, o, p, r, err) && bathycore::util::ReadWholeFile(p, bytes) && x::Has(bytes, u8"Équipe") == origin);
    }

  // réimport : nouvelle source, même fiche ; l'ancienne retirée ne l'emporte pas
  int64_t ia2 = 0;
  CHECK(import(db, A, u8"baie é.xyz", ia2) && ia2 != ia && !db.source(ia2)->card.touched());
  CHECK(db.replaceCards(ia2, {ia}, err) && db.removeSources({ia}, prio, err) && same(db.source(ia2)));
  // redécoupage
  CHECK(db.resplit(0.1, err) && same(db.source(ia2)));
  CHECK(x::Has(x::Sql(base, "SELECT card FROM survey_cards"), "CC-BY-4.0"));
  {
    BathyDb again;
    CHECK(again.open(folder, err) && same(again.source(ia2)) && again.cellDeg() < 0.11);
  }
  // source « Direct » : mise à jour par les sondes suivantes, puis conversion (réimport du journal)
  DbSource live;
  live.name = "Direct 2026-11-26 10:00";
  live.path = std::string(kLivePathPrefix) + "s1";
  live.level = 17;
  live.res = 1;
  live.datum = (int)Datum::Msl;
  live.params = "live=1\nsession=s1\nsimulated=0\n";
  const auto pixels = [](int64_t x0) {
    std::vector<LivePixel> v;
    for (int k = 0; k < 20; ++k) v.push_back({x0 + k, 11600000, 5.f, 1});
    return v;
  };
  CHECK(db.updateLiveSource(live, pixels(16400000), prio, err) && live.id);
  CHECK(db.setCards({live.id}, h, err));
  CHECK(db.updateLiveSource(live, pixels(16400020), prio, err) && same(db.source(live.id)));
  int64_t conv = 0;
  CHECK(import(db, cloud(-4.60, 48.20, 5), "session.hbj", conv, "hbj=1\nsession=s1\n"));
  CHECK(db.replaceCards(conv, {live.id}, err) && db.removeSources({live.id}, prio, err) && same(db.source(conv)));
  // levé retiré puis réimporté : fiche vide (Q86 a)
  CHECK(db.removeSources({conv}, prio, err) && import(db, cloud(-4.60, 48.20, 5), "session.hbj", conv) && db.replaceCards(conv, {}, err));
  CHECK(!db.source(conv)->card.touched() && db.reloadSources(err) && !db.source(conv)->card.touched());
  // accord retiré et champs vidés : la fiche vide l'emporte sur une ancienne copie d'un .pdb
  CHECK(db.setCards({conv}, h, err));
  const std::string stale = x::Sql(base, "SELECT card FROM survey_cards WHERE src=" + std::to_string(conv));
  CHECK(x::Has(stale, "\"yes\""));
  SurveyCardChange none;
  none.author = none.licence = none.instrument = none.method = none.sharing = none.remark = true;
  CHECK(db.setCards({conv}, none, err));
  x::Sql(base, "UPDATE survey_cards SET card='" + stale.substr(0, stale.find('\n')) + "' WHERE src=" + std::to_string(conv));
  CHECK(db.reloadSources(err) && db.source(conv)->card.sharing == SurveySharing::NotStated && db.source(conv)->card.author.empty());
  CHECK(db.syncCards(err) && !x::Has(x::Sql(base, "SELECT card FROM survey_cards WHERE src=" + std::to_string(conv)), "\"yes\""));

  // version plus ancienne : réimport (nouveau numéro, même chemin), sans connaître ni la table ni le fichier
  const int64_t older = ia2 + 1;
  const std::string from = std::to_string(ia2), to = std::to_string(older);
  x::Sql(base, "UPDATE sources SET id=" + to + " WHERE id=" + from + "; UPDATE src_tiles SET src=" + to + " WHERE src=" + from + ";");
  CHECK(db.reloadSources(err) && !db.source(ia2) && same(db.source(older)) && db.syncCards(err));
  CHECK(bathycore::util::ReadWholeFile(json, text) && x::Has(text, to) && !x::Has(text, from));

  // .pdb copié seul : licence, instrument, méthode, accord ; repris dans le fichier des fiches de l'autre base
  const fs::path alone = dir / "ailleurs";
  fs::create_directories(alone);
  db.reloadSources(err);
  x::Sql(base, "PRAGMA wal_checkpoint(TRUNCATE);");
  for (const auto& e : fs::directory_iterator(base))
    if (e.path().extension() == ".pdb") fs::copy_file(e.path(), alone / e.path().filename());
  {
    BathyDb b;
    CHECK(b.open(alone.u8string(), err) && b.source(older));
    const SurveyCard& k = b.source(older)->card;
    CHECK(k.licence == "CC-BY-4.0" && k.sharing == SurveySharing::Yes && k.method == SurveyMethod::MultiBeam && k.author.empty() && k.remark.empty());
    CHECK(b.resplit(0.25, err) && b.source(older)->card.licence == "CC-BY-4.0");
    CHECK(bathycore::util::ReadWholeFile((alone / kSurveyCardFile).u8string(), text) && x::Has(text, "CC-BY-4.0"));
  }
  // fichier d'une version inconnue ou abîmé : base lisible, fichier jamais réécrit, saisie refusée avec un message
  for (const char* bad : {"{\"format\":\"bathyview-surveys\",\"version\":\"2.0\",\"surveys\":[]}", "{\"format\":"}) {
    CHECK(bathycore::util::WriteFileReplace(json, bad, err));
    err.clear();
    CHECK(db.reloadSources(err) && !db.cardsError().empty() && db.source(older)->card.licence == "CC-BY-4.0");  // copie du .pdb
    CHECK(!db.setCards({older}, h, err) && !err.empty() && db.syncCards(err) && db.replaceCards(older, {ib}, err));
    CHECK(bathycore::util::ReadWholeFile(json, text) && text == bad);
  }
  std::printf("fiches des levés : OK\n");
  return 0;
}
