// OpenBathy - libs/c2 : messages du contrat C2 (protocole 2.0, docs/contrat-C2.md § 4)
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

// Une seule implémentation des messages pour HydroBridge (écrivain) et BathyView (lecteur) : écriture par
// bathycore::util::JsonWriter, lecture par bathycore::util::Json. Messages de cette version : hello, status,
// soundings, journal, session_end, fetch, fetch_end, error (tiles et contacts : plus tard).
// Règles de lecture (§ 4.1, § 4.3) : champs et types inconnus ignorés ; majeure de `proto` différente de 2 refusée ;
// lot de sondes sans `zref`, colonnes de longueurs différentes ou `dt` décroissant refusés.
// Valeurs inconnues : NaN pour les réels, -1 pour les entiers (colonne présente, valeur `null`).
#pragma once

#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace bathycore::c2 {

constexpr int kProtoMajor = 2;
constexpr int kProtoMinor = 0;
constexpr const char* kProto = "2.0";
constexpr int kDefaultPort = 10120;
constexpr const char* kPath = "/v2";
constexpr size_t kMaxBatch = 2000;  // sondes par message (§ 4.3)

// ---- hello (BathyView → HydroBridge)
struct Hello {
  std::string from;     // « BathyView »
  std::string version;  // version du client
  std::string client;   // identifiant stable de l'installation du client (UUID)
  std::vector<std::string> subscribe;
  bool hasResume = false;
  std::string resumeSession;
  std::map<int, int64_t> resumeSoundings;  // flux → dernier seq reçu
};

// ---- status (HydroBridge → BathyView)
struct StatusSource {
  int sensor = 0;
  std::string name;
  bool simulated = false;
};
struct StatusGnss {
  int sensor = 0;
  int fix = -1;
  bool valid = false;
  int satsUsed = -1;
  double hdop = std::numeric_limits<double>::quiet_NaN();
  int64_t drSince = -1;  // µs UTC du début de l'estime ; -1 : pas d'estime (null)
};
struct StatusStream {
  int id = 0;
  std::string kind = "soundings";
  std::string sensor;
  std::string zref = "surface";
  double rateHz = 0;
  bool simulated = false;
  int chan = -1;   // facultatif : -1 absent
  int fkhz = -1;   // facultatif : -1 absent
  uint64_t orderRefused = 0;
};
// Source d'une correction navire (contrat C2 v0.8 § 4.3, ajout compatible) ; `sentence` vide : aucune (null)
struct StatusNavSource {
  int sensor = 0;        // connexion (comme sources[].sensor)
  std::string sentence;  // « HDT », « THS », « HDG », « PASHR », « XDR », « COG » (route fond)
  std::string variant;   // $PASHR : variante réglée (facultative)
  double rateHz = 0;
};
struct StatusNav {
  StatusNavSource heading, attitude, heave;
  bool pashrVariantMissing = false;  // $PASHR reçue sans variante réglée : pilonnement écarté
};
struct Status {
  std::string hbVersion;
  std::string host;  // identifiant anonyme de l'installation (jamais le nom de la machine, A-VALIDER Q16 a)
  std::string session;
  std::string state = "idle";  // idle | live | replay | simulation
  bool simulated = false;
  std::vector<StatusSource> sources;
  std::vector<StatusGnss> gnss;
  std::vector<StatusStream> streams;
  bool hasNav = false;  // « nav » absent : inconnu (versions < 0.8, ou pas de session active)
  StatusNav nav;
  bool hasJournal = false;
  std::string journalName;
  uint64_t journalRecords = 0;
};

// ---- soundings : lot en colonnes
struct Soundings {
  std::string session;
  int stream = 0;
  int64_t seq = 0;
  std::string zref = "surface";  // surface | datum (obligatoire)
  std::string datum;             // vide : null
  bool simulated = false;
  bool replay = false;
  int64_t req = -1;  // réponse à fetch : numéro de la demande
  int64_t t0 = 0;    // µs UTC
  std::vector<int64_t> dt;
  std::vector<double> lat, lon, z;
  std::vector<int> q;  // 0 valide, 1 douteux, 2 rejeté, 3 interpolé
  // colonnes facultatives : vide = absente
  std::vector<int> fix;
  std::vector<double> tvu, thu, bi, e1, e2;  // thu : contrat C2 v0.13 (recette « direct » 0.7)
  std::vector<int> chan, fkhz;

  size_t size() const { return z.size(); }
};

struct Journal {
  std::string session, name;
  uint64_t records = 0;
};
struct SessionEnd {
  std::string session, recipe;
  uint64_t records = 0;
};

// ---- fetch (BathyView → HydroBridge) ; tiles / contacts : pas encore servis (fetch_end seul)
struct Fetch {
  std::string session;
  int64_t req = 0;
  bool hasSoundings = false;
  int stream = 0;
  int64_t fromSeq = -1;  // -1 : par temps
  int64_t fromT = -1;    // µs UTC ; 0 : toute la session
};
struct FetchEnd {
  int64_t req = 0;
};
struct Error {
  std::string code;     // proto | session | refused | busy | invalid
  std::string message;  // français
  int64_t req = -1;
};

// ---- écriture (texte JSON d'un message)
std::string Encode(const Hello& m);
std::string Encode(const Status& m);
std::string Encode(const Soundings& m);
std::string Encode(const Journal& m);
std::string Encode(const SessionEnd& m);
std::string Encode(const Fetch& m);
std::string Encode(const FetchEnd& m);
std::string Encode(const Error& m);

// ---- lecture
// Enveloppe : `type` et version. false et `err` si le texte n'est pas un objet JSON avec `type`. `majorOk` faux si
// la majeure de `proto` n'est pas 2 (le message ne doit pas être lu plus loin).
bool ParseEnvelope(const std::string& text, util::Json& root, std::string& type, bool& majorOk, std::string& err);
bool Decode(const util::Json& j, Hello& m, std::string& err);
bool Decode(const util::Json& j, Status& m, std::string& err);
bool Decode(const util::Json& j, Soundings& m, std::string& err);
bool Decode(const util::Json& j, Journal& m, std::string& err);
bool Decode(const util::Json& j, SessionEnd& m, std::string& err);
bool Decode(const util::Json& j, Fetch& m, std::string& err);
bool Decode(const util::Json& j, FetchEnd& m, std::string& err);
bool Decode(const util::Json& j, Error& m, std::string& err);

// ---- passage au modèle de sonde (bathycore::model, .hbj)
// Lot → sondes (flux, état, drapeaux simulé / rejeu, colonnes facultatives ; inconnues : valeurs « absent » du
// modèle). z en float. Estime : code fix 6 (§ 2 bis), le lot ne porte pas d'autre drapeau.
void ToSoundings(const Soundings& m, std::vector<model::Sounding>& out);
// Sondes d'un même flux → lot (t0 = première sonde) ; `fieldMask` (model::mask) : colonnes facultatives écrites.
void FromSoundings(const model::Sounding* s, size_t n, uint32_t fieldMask, Soundings& m);

}  // namespace bathycore::c2
