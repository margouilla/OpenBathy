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
// soundings, journal, session_end, tiles (T14e : texte et binaires joints, § 4.4), fetch, fetch_end, error, cursor et
// cursor_at (T16 : curseur partagé entre l'échogramme et la carte, contrat v0.20), contacts (T19e, vignettes PNG jointes).
// Règles de lecture (§ 4.1, § 4.3) : champs et types inconnus ignorés ; majeure de `proto` différente de 2 refusée ;
// lot de sondes sans `zref`, colonnes de longueurs différentes ou `dt` décroissant refusés.
// Valeurs inconnues : NaN pour les réels, -1 pour les entiers (colonne présente, valeur `null`).
#pragma once

#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"

#include <cmath>
#include <array>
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
constexpr size_t kMaxTilesPerMessage = 64;  // tuiles par message `tiles` (§ 4.3, point 14 du § 8 : T14e)
constexpr size_t kMaxContactsPerMessage = 64;    // contacts par message `contacts` (T19e)
constexpr size_t kMaxThumbBytes = 256 * 1024;    // vignette PNG d'un contact
constexpr int kMaxThumbSide = 512;               // côté d'une vignette (pixels)
constexpr size_t kMaxLabelBytes = 400, kMaxNoteBytes = 8000;  // nom et note d'un contact (octets UTF-8)
constexpr size_t kMinOutlinePoints = 3, kMaxOutlinePoints = 64;  // contour d'un contact (T19e, suite)
constexpr size_t kBinHeader = 8;            // entête d'un message binaire joint (§ 4.4)
constexpr size_t kTileBytes = 256 * 256;    // tuile : 256 × 256 niveaux de 8 bits

// ---- hello (BathyView → HydroBridge)
struct Hello {
  std::string from;     // « BathyView »
  std::string version;  // version du client
  std::string client;   // identifiant stable de l'installation du client (UUID)
  std::vector<std::string> subscribe;
  bool hasResume = false;
  std::string resumeSession;
  std::map<int, int64_t> resumeSoundings;  // flux → dernier seq reçu
  std::map<std::string, int64_t> resumeTiles;  // produit → dernier seq reçu (T14e)
  std::map<std::string, int64_t> resumeContacts;  // produit → dernier seq reçu, toutes sessions (T19e)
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
// Produit d'imagerie (contrat C2 § 2, § 4.3 ; T14e) : décrit les tuiles des messages `tiles` de même `id`
// Classe de fond d'un produit « classes » (T19i) : n = rang (1 : écho le plus faible) = valeur des tuiles
struct SeabedClassInfo {
  int n = 0;
  std::string name;  // donné par l'utilisateur dans HydroBridge ; vide : « Classe n »
  double levelDb = std::numeric_limits<double>::quiet_NaN();  // relatif à la moyenne du produit
  double areaM2 = 0;
};
struct StatusProduct {
  std::string id;               // UUID, stable pour un même journal d'une même session
  std::string kind = "mosaic";  // mosaic | bottom_intensity | hardness | contacts | classes
  bool simulated = false;
  int chan = -1, fkhz = -1;     // facultatifs : -1 absent
  std::string unit;             // « niveau » ou « dB » ; vide : absent
  double pixelM = std::numeric_limits<double>::quiet_NaN();  // pas du pixel de la mosaïque (m)
  int level = -1;               // niveau Web Mercator natif des tuiles
  std::string rev;              // version du contenu (empreinte) : change si le produit est recalculé
  std::string log;              // journal d'origine (nom du fichier)
  int64_t t0 = -1, t1 = -1;     // µs UTC du premier et du dernier ping ; -1 : inconnus
  bool hasBbox = false;
  double bbox[4] = {0, 0, 0, 0};  // ouest, sud, est, nord (WGS84) des données
  bool hasGrid = false;           // grille de la mosaïque (degrés WGS84)
  double lonWest = 0, latNorth = 0, dLon = 0, dLat = 0;
  int width = 0, height = 0;
  bool hasStretch = false;
  double lo = 0, hi = 0;          // étirement d'affichage des niveaux (2–98 %)
  int64_t tiles = 0;              // tuiles du produit
  int64_t seq = 0;                // dernier seq des messages `tiles` du produit
  bool isFinal = false;           // le produit ne changera plus
  // produit « classes » : tuiles = n de la classe, 255 indéterminé, 0 sans donnée ; les noms changent sans que `rev` change
  std::vector<SeabedClassInfo> classes;
  double undetermined = 0;        // part des mailles « Indéterminé » (0 à 1)
  std::string device;             // appareil, fréquence, portée : distingue deux produits « classes » de la session
  std::string session;            // contacts d'une autre session que celle du status (T19e) ; vide : la même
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
  std::vector<StatusProduct> products;  // produits d'imagerie de la session (T14e)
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

// ---- tiles (HydroBridge → BathyView, T14e) : tuiles du niveau natif, pixels en messages binaires joints (§ 4.4)
struct TileRef {
  int64_t x = 0, y = 0;  // tuile Web Mercator du niveau `level`
  int bin = 0;           // numéro du message binaire joint (1, 2… dans l'ordre)
};
struct Tiles {
  std::string session, product;
  int64_t seq = 0;              // croît de 1 par produit et par session
  std::string kind = "mosaic";
  int level = 0;
  std::vector<TileRef> tiles;
  bool hasBbox = false;
  double bbox[4] = {0, 0, 0, 0};  // ouest, sud, est, nord de la partie changée
  bool isFinal = false;           // « final » : le produit ne changera plus
  bool simulated = false;
  bool replay = false;
  int64_t req = -1;               // réponse à fetch : numéro de la demande
};

// ---- contacts (HydroBridge → BathyView, T19e) : contacts ajoutés, modifiés (upsert) ou retirés (delete)
struct Contact {
  std::string id;               // UUID
  int64_t t = 0;                // µs UTC du ping
  double lat = 0, lon = 0;      // WGS84
  std::string kind = "other";   // wreck | rock | structure | other
  std::string label, note;
  double lengthM = std::numeric_limits<double>::quiet_NaN();  // dimensions (m) ; NaN : inconnues (null)
  double widthM = std::numeric_limits<double>::quiet_NaN();
  double heightM = std::numeric_limits<double>::quiet_NaN();  // estimée par l'ombre
  std::string origin = "operator";                             // operator | detection
  std::string state = "proposed";                              // proposed | validated | rejected
  double confidence = std::numeric_limits<double>::quiet_NaN();  // 0 à 1 ; NaN : absente (null)
  std::string recipe;           // vide : absente
  bool simulated = false;
  int thumbBin = 0;             // vignette PNG jointe : numéro du binaire (1, 2…) ; 0 : pas de vignette
  double thumbBox[4] = {0, 0, 0, 0};  // ouest, sud, est, nord
  std::vector<std::array<double, 2>> outline;  // contour au sol [lat, lon] (v0.25) ; vide : pas de contour
};
struct Contacts {
  std::string session, product;
  int64_t seq = 0;              // croît à chaque changement du produit ; pas forcément de 1 (§ 4.3)
  bool remove = false;          // op « delete » : seul l'identifiant des contacts est écrit
  std::vector<Contact> contacts;
  bool replay = false;
  int64_t req = -1;             // réponse à fetch : numéro de la demande
};

// ---- fetch (BathyView → HydroBridge)
struct Fetch {
  std::string session;
  int64_t req = 0;
  bool hasSoundings = false;
  int stream = 0;
  int64_t fromSeq = -1;  // -1 : par temps
  int64_t fromT = -1;    // µs UTC ; 0 : toute la session
  bool hasTiles = false;  // T14e : tuiles d'un produit, de toute son emprise ou de `bbox`
  std::string tilesProduct;
  bool tilesHasBbox = false;
  double tilesBbox[4] = {0, 0, 0, 0};
  bool hasContacts = false;  // T19e : tous les contacts d'un produit (de toute session servie)
  std::string contactsProduct;
};
struct FetchEnd {
  int64_t req = 0;
};
struct Error {
  std::string code;     // proto | session | refused | busy | invalid | not_found | failed
  std::string message;  // français
  int64_t req = -1;
  std::string reason;   // not_found (T16) : no_ping | no_logs ; vide : absent
};

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// ---- cursor (HydroBridge → abonnés de « cursor », T16, contrat v0.20) : ping désigné dans l'échogramme d'un journal
// d'écran relu. Mêmes champs que la réponse `sonar_cursor` de la page (interface de commande § 2), écrits par
// WriteCursorFields ; inconnus : NaN pour les réels, -1 pour les entiers (null).
struct Cursor {
  bool clear = false;      // « clear » : plus de curseur (les autres champs sont absents)
  std::string origin;      // echogram (clic dans une page) | map (demande de la carte, cursor_at) ; vide : absent
  std::string session;     // dossier de la session (nom, comme sonar_logs)
  std::string log;         // journal (nom de sa recette sans « .sonar.json »)
  std::string file;        // nom du fichier du journal ; vide : absent
  int channel = -1;        // voie du journal
  int chan = -1;           // code de voie (contrat § 2)
  int64_t ping = -1;       // numéro du ping (trame) dans le journal
  int64_t tLogUs = 0;      // heure du journal (µs)
  int64_t tGnssUs = -1;    // heure GNSS recalée (µs UTC) ; -1 : sans recalage (null)
  std::string alignment;   // méthode du recalage (depth, track, log_time, forced, none)
  std::string positionSource = "none";  // hydrobridge | pending | log | log_pending | none
  double lat = kNaN, lon = kNaN;        // position du ping ; NaN : inconnue (null)
  bool transducer = false;  // bras de levier de la recette appliqué (position du transducteur)
  double depthM = kNaN;     // profondeur de l'écran sous le transducteur (m)
  double pickM = kNaN;      // fond lu sur l'image (m)
  double fKHz = kNaN;       // fréquence (kHz)
  double upperM = kNaN, lowerM = kNaN;  // portée (m)
  int samples = -1;
  bool hasSimulated = false;  // « simulated » présent
  bool simulated = false;     // journal simulé (HydroSim)
  double distanceM = kNaN;    // cursor_at : distance du point demandé au ping (m)
  int64_t req = -1;           // réponse à cursor_at : numéro de la demande

  bool hasPosition() const { return std::isfinite(lat) && std::isfinite(lon); }
};

// ---- cursor_at (BathyView → HydroBridge, T16) : ping le plus proche d'un point de la carte
constexpr double kCursorRadiusMin = 0.5;   // m
constexpr double kCursorRadiusMax = 5000;  // m
struct CursorAt {
  int64_t req = 0;
  double lat = 0, lon = 0;  // WGS84
  double radiusM = 50;      // rayon de recherche (kCursorRadiusMin à kCursorRadiusMax)
  std::string session;      // dossier de la session ; vide : session de l'échogramme par défaut
};

// ---- contact_at (BathyView → HydroBridge, T19k, A-VALIDER Q72 a) : « Contact ici » demandé depuis la carte ; aucun
// contact n'est créé : une page de HydroBridge ouvre sa fenêtre. Réponse contact_at_ok, ou error : not_found (aucun
// sonar latéral ne couvre le point), pending (navigation en lecture : à redemander)
struct ContactAt {
  int64_t req = 0;
  double lat = 0, lon = 0;  // WGS84
  std::string session;      // dossier de la session ; vide : session de l'échogramme par défaut
};
struct ContactAtOk {
  int64_t req = -1;
  std::string id;   // demande, à ouvrir par « #contact=<id> » si aucune page appairée n'est ouverte
  int pages = 0;    // pages appairées prévenues
  int passes = 0;   // passages du sonar latéral sur le point
};

// ---- écriture (texte JSON d'un message)
std::string Encode(const Hello& m);
std::string Encode(const Status& m);
std::string Encode(const Soundings& m);
std::string Encode(const Journal& m);
std::string Encode(const SessionEnd& m);
std::string Encode(const Tiles& m);
std::string Encode(const Contacts& m);
std::string Encode(const Fetch& m);
std::string Encode(const FetchEnd& m);
std::string Encode(const Error& m);
std::string Encode(const Cursor& m);
std::string Encode(const CursorAt& m);
std::string Encode(const ContactAt& m);
std::string Encode(const ContactAtOk& m);
// Champs d'un curseur dans un objet ouvert (message `cursor`, réponse `sonar_cursor` de la page : une seule écriture)
void WriteCursorFields(util::JsonWriter& w, const Cursor& m);

// ---- lecture
// Enveloppe : `type` et version. false et `err` si le texte n'est pas un objet JSON avec `type`. `majorOk` faux si
// la majeure de `proto` n'est pas 2 (le message ne doit pas être lu plus loin).
bool ParseEnvelope(const std::string& text, util::Json& root, std::string& type, bool& majorOk, std::string& err);
bool Decode(const util::Json& j, Hello& m, std::string& err);
bool Decode(const util::Json& j, Status& m, std::string& err);
bool Decode(const util::Json& j, Soundings& m, std::string& err);
bool Decode(const util::Json& j, Journal& m, std::string& err);
bool Decode(const util::Json& j, SessionEnd& m, std::string& err);
// tiles : niveau 0 à 30, x et y dans le niveau, bin = 1, 2… dans l'ordre (un binaire par tuile), bbox de 4 nombres
bool Decode(const util::Json& j, Tiles& m, std::string& err);
// contacts : identifiants UUID distincts ; upsert : position, heure, type et valeurs dans leurs limites, vignettes
// numérotées 1, 2… dans l'ordre ; un message refusé l'est en entier
bool Decode(const util::Json& j, Contacts& m, std::string& err);
bool Decode(const util::Json& j, Fetch& m, std::string& err);
bool Decode(const util::Json& j, FetchEnd& m, std::string& err);
bool Decode(const util::Json& j, Error& m, std::string& err);
// cursor : session, journal et ping obligatoires (sauf clear) ; position dans [-90, 90] × [-180, 180] ou null
bool Decode(const util::Json& j, Cursor& m, std::string& err);
// cursor_at : lat, lon et radius_m obligatoires et dans leurs limites
bool Decode(const util::Json& j, CursorAt& m, std::string& err);
bool Decode(const util::Json& j, ContactAt& m, std::string& err);
// contact_at_ok : id fait de chiffres, de lettres et de « - » seulement (il entre dans une adresse)
bool Decode(const util::Json& j, ContactAtOk& m, std::string& err);

// ---- messages binaires joints (§ 4.4) : entête petit-boutien uint32 bin, uint32 taille, puis les octets
std::string EncodeBinary(uint32_t bin, const std::string& payload);
// false et `err` si le message est plus court que l'entête ou si la taille annoncée n'est pas celle reçue
bool DecodeBinary(const std::string& msg, uint32_t& bin, std::string& payload, std::string& err);
// Tuile : 65 536 niveaux compressés zlib (libs/util) ; `level` 1 à 9
bool CompressTile(const uint8_t* px, std::string& out, int level = 6);
// Décompression contrôlée (adler32 vérifié, exactement 65 536 octets) ; false sinon
bool InflateTile(const std::string& payload, std::vector<uint8_t>& px);
// Vignette de contact (T19e) : PNG à couleurs indexées lisible (libs/util), au plus kMaxThumbBytes et kMaxThumbSide
bool CheckThumb(const std::string& png, std::string& err);
// Tuiles Web Mercator qui touchent l'emprise (ouest, sud, est, nord) au niveau z
bool TileInBox(int z, int64_t x, int64_t y, const double box[4]);

// ---- passage au modèle de sonde (bathycore::model, .hbj)
// Lot → sondes (flux, état, drapeaux simulé / rejeu, colonnes facultatives ; inconnues : valeurs « absent » du
// modèle). z en float. Estime : code fix 6 (§ 2 bis), le lot ne porte pas d'autre drapeau.
void ToSoundings(const Soundings& m, std::vector<model::Sounding>& out);
// Sondes d'un même flux → lot (t0 = première sonde) ; `fieldMask` (model::mask) : colonnes facultatives écrites.
void FromSoundings(const model::Sounding* s, size_t n, uint32_t fieldMask, Soundings& m);

}  // namespace bathycore::c2
