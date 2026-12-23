// OpenBathy - BathyView : essais des contacts du sonar latéral (tâche T19e)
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

// Inclus par test_core.cpp. Contacts fabriqués pendant l'essai (aucune donnée réelle), base d'imagerie dans un dossier
// temporaire : rangement dans la cellule du point, valeurs relues (vignette, textes, « simulé »), choix de l'utilisateur
// gardé après une mise à jour, après une suppression dans HydroBridge et après réouverture ; messages reçus deux fois ;
// contact déplacé d'une cellule à l'autre ; fichier sans image mais avec des contacts gardé ; base d'avant T19e ouverte ;
// fichier des choix abîmé ou trop récent refusé.

int TestContacts() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "bathyview_contacts";
  std::error_code ec;
  fs::remove_all(dir, ec);
  std::string err;
  const auto make = [](const char* id, double lat, double lon, const char* name) {
    DbContact c;
    c.uuid = id;
    c.session = "session-1";
    c.product = "produit-1";
    c.t = 1795687396887212LL;
    c.lat = lat;
    c.lon = lon;
    c.kind = "wreck";
    c.name = name;
    c.note = "mât couché\nposition du journal";
    c.heightM = 2.73;
    c.simulated = true;
    c.thumb = std::string("\x89PNG\0\1\2", 7);
    c.box[0] = lon - 1e-4;
    c.box[3] = lat + 1e-4;
    return c;
  };
  const auto put = [](const std::vector<DbContact>& v, bool remove = false) {
    ContactUpdate u;
    u.remove = remove;
    u.contacts = v;
    return u;
  };
  const DbContact A = make("a", 48.3796, -4.4907, "Épave ?"), B = make("b", 48.3800, -4.4883, "Roche"),
                  C = make("c", 48.60, -4.10, "Autre cellule");
  ContactChoices ch;
  std::vector<DbContact> v;
  {
    BathyDb db;
    CHECK(db.open(dir.u8string(), err, 0, DbKind::Imagery));
    CHECK(db.applyContacts({put({A, B}), put({C}), put({A})}, ch, err, &v) && v.size() == 3);  // A reçu deux fois
    CHECK(db.sources().empty());
  }
  CHECK(fs::exists(dir / CellFileName(A.lon, A.lat, kDefaultCellDeg, ".pdi")));
  CHECK(fs::exists(dir / CellFileName(C.lon, C.lat, kDefaultCellDeg, ".pdi")));
  // l'utilisateur valide A, rejette B, laisse C
  ch.set(A, ContactState::Accepted);
  ch.set(B, ContactState::Rejected);
  CHECK(ch.save(dir.u8string(), err));
  DbContact A2 = A;  // HydroBridge change A et B (hauteur, nom), puis supprime B et C
  A2.heightM = 3.1;
  A2.name = "Épave";
  A2.outline = {{{48.37955, -4.49075}}, {{48.37965, -4.49065}}, {{48.37958, -4.49060}}};  // contour (T19e, suite)
  DbContact Bv = B;
  Bv.thumb += "x";  // vignette complétée seulement
  {
    BathyDb db;  // réouverture
    CHECK(db.open(dir.u8string(), err, 0, DbKind::Imagery) && db.pruneEmptyCells() == 0);
    ContactChoices c2;
    CHECK(c2.load(dir.u8string(), err) && c2.all().size() == 2);
    CHECK(db.contacts(v, err) && v.size() == 3);
    const DbContact& a = v[0];
    CHECK(a.uuid == "a" && a.session == A.session && a.product == A.product && a.t == A.t && a.lat == A.lat && a.lon == A.lon);
    CHECK(a.kind == A.kind && a.name == A.name && a.note == A.note && a.heightM == A.heightM && std::isnan(a.lengthM));
    CHECK(a.simulated && !a.gone && a.thumb == A.thumb && a.box[0] == A.box[0] && a.box[3] == A.box[3]);
    CHECK(c2.state("a") == ContactState::Accepted && !c2.changedSince(a) && c2.state("c") == ContactState::Proposed);
    CHECK(db.applyContacts({put({A2}), put({Bv})}, c2, err, &v) && v.size() == 3);
    CHECK(v[0].heightM == 3.1 && c2.state("a") == ContactState::Accepted && c2.changedSince(v[0]));
    CHECK(v[0].outline == A2.outline && v[1].outline.empty());
    {  // contour seul changé : « modifié depuis le choix » ; empreinte d'un contact sans contour inchangée
      DbContact x = A2, y = A2;
      y.outline[1][0] += 1e-5;
      CHECK(ContactPrint(x) != ContactPrint(y));
      x.outline.clear();
      DbContact z = A2;
      z.outline.clear();
      CHECK(ContactPrint(x) == ContactPrint(z));
    }
    CHECK(c2.state("b") == ContactState::Rejected && !c2.changedSince(v[1]) && v[1].thumb == Bv.thumb);
    CHECK(db.applyContacts({put({B, C}, true)}, c2, err, &v) && v.size() == 2);  // C (proposé) retiré, B gardé
    CHECK(v[1].uuid == "b" && v[1].gone && v[1].name == "Roche" && !v[0].gone);
    CHECK(db.applyContacts({put({C, B}, true)}, c2, err, &v) && v.size() == 2);  // suppression reçue deux fois
  }
  {
    BathyDb db;  // relancé : rien de perdu
    ContactChoices c3;
    CHECK(db.open(dir.u8string(), err, 0, DbKind::Imagery) && db.contacts(v, err) && v.size() == 2);
    CHECK(c3.load(dir.u8string(), err) && c3.state("a") == ContactState::Accepted && c3.state("b") == ContactState::Rejected);
    CHECK(v[1].gone && c3.changedSince(v[0]) && db.pruneEmptyCells() == 1);  // cellule de C vide : retirée
    CHECK(v[0].outline.size() == 3 && v[0].outline[2][1] == -4.49060);  // contour relu à l'identique
    c3.set(v[0], ContactState::Accepted);  // revalidé : plus « modifié »
    CHECK(!c3.changedSince(v[0]));
    c3.set(v[0], ContactState::Proposed);
    CHECK(c3.state("a") == ContactState::Proposed && c3.all().size() == 1);
    DbContact moved = A2;  // autre cellule : un seul exemplaire
    moved.lon = -4.10;
    CHECK(db.applyContacts({put({moved})}, c3, err, &v) && v.size() == 2 && db.contacts(v, err) && v.size() == 2);
    c3.forget("b");  // bouton « Retirer » d'un contact supprimé dans HydroBridge
    CHECK(db.applyContacts({put({B}, true)}, c3, err, &v) && db.contacts(v, err) && v.size() == 1 && v[0].lon == -4.10);
    CHECK(db.applyContacts({put({B})}, c3, err, &v) && v.size() == 2 && !v[1].gone);  // renvoyé : de nouveau là
  }
  {  // fichier de cellule d'avant T19e (sans la table) : table ajoutée à l'ouverture, sans image perdue
    const fs::path cell = dir / CellFileName(B.lon, B.lat, kDefaultCellDeg, ".pdi");
    sqlite3* s = nullptr;
    CHECK(sqlite3_open(cell.u8string().c_str(), &s) == SQLITE_OK);
    CHECK(sqlite3_exec(s, "DROP TABLE contacts", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(s);
    BathyDb db;
    CHECK(db.open(dir.u8string(), err, 0, DbKind::Imagery) && db.contacts(v, err) && v.size() == 1);
  }
  {  // table de T19e sans la colonne du contour : colonne ajoutée à l'ouverture, contacts gardés
    const fs::path cell = dir / CellFileName(B.lon, B.lat, kDefaultCellDeg, ".pdi");
    sqlite3* s = nullptr;
    CHECK(sqlite3_open(cell.u8string().c_str(), &s) == SQLITE_OK);
    CHECK(sqlite3_exec(s, "DROP TABLE contacts;"
                          "CREATE TABLE contacts(uuid TEXT PRIMARY KEY, session TEXT, product TEXT, t INTEGER,"
                          " lat REAL, lon REAL, kind TEXT, name TEXT, note TEXT, length REAL, width REAL, height REAL,"
                          " simulated INTEGER, gone INTEGER, thumb BLOB, west REAL, south REAL, east REAL, north REAL);"
                          "INSERT INTO contacts VALUES('old','s','p',1,48.38,-4.49,'rock','Ancienne','',NULL,NULL,NULL,0,0,"
                          "NULL,0,0,0,0);",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(s);
    BathyDb db;
    CHECK(db.open(dir.u8string(), err, 0, DbKind::Imagery) && db.contacts(v, err));
    bool old = false;
    for (const auto& x : v) old = old || (x.uuid == "old" && x.outline.empty() && x.name == "Ancienne");
    CHECK(old);
    DbContact o = B;
    o.uuid = "old";
    o.outline = A2.outline;
    CHECK(db.applyContacts({put({o})}, ContactChoices(), err, &v) && db.contacts(v, err));
    bool kept = false;
    for (const auto& x : v) kept = kept || (x.uuid == "old" && x.outline == A2.outline);
    CHECK(kept);
  }
  // fichier des choix : aller-retour, abîmé, version trop récente
  std::map<std::string, ContactChoices::Choice> m;
  CHECK(ContactChoices::FromJson(ContactChoices::ToJson(ch.all()), m, err) && m.size() == 2);
  CHECK(ContactChoices::ToJson(m) == ContactChoices::ToJson(ch.all()));
  CHECK(!ContactChoices::FromJson("{pas du json", m, err));
  CHECK(!ContactChoices::FromJson("{\"format\":\"bathyview-contacts\",\"version\":\"2.0\",\"contacts\":[]}", m, err));
  CHECK(!ContactChoices::FromJson("{\"format\":\"autre\",\"version\":\"1.0\"}", m, err));
  // étiquette : unité d'OpenCPN, hauteur absente, marque « simulé »
  CHECK(ContactLabel(A, 1, "m").find("Épave ? · ≈ 2") == 0 && ContactLabel(A, 1, "m").find(" · SIMULATION") != std::string::npos);
  CHECK(ContactLabel(A, 3.280839895, "ft").find("≈ 9") == ContactLabel(A, 3.280839895, "ft").find("≈"));
  DbContact flat = A;
  flat.heightM = std::numeric_limits<double>::quiet_NaN();
  flat.simulated = false;
  CHECK(ContactLabel(flat, 1, "m") == "Épave ?");
  fs::remove_all(dir, ec);
  std::printf("contacts : rangement, choix, mise à jour, suppression, réouverture, contour OK\n");
  return 0;
}
