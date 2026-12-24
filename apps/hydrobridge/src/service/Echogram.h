// OpenBathy - HydroBridge : échogramme des journaux d'écran servi à la page web (tâche T14g)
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

// Panneau « Échogramme » de la page web (A-VALIDER Q46 b 1, Q52) : journaux d'écran déjà relus par
// `hydrobridge sonar` (une recette « sonar » par journal, dossier `<session>/sonar`), images rendues par libs/sonar
// (Echogram) et servies en PNG indexé, curseur (heure GNSS recalée, position, profondeur, fréquence, portée).
//  - sessions : dossiers du dossier des données (et la session du service) qui ont au moins une recette « sonar » ;
//    désignées par le nom de leur dossier (jamais un chemin reçu de la page) ;
//  - journal : désigné par le nom de sa recette sans « .sonar.json » ; retrouvé au chemin noté par la commande
//    (recette 0.4), sinon dans `<session>/sonar`, sinon dans `<session>` ; reconnu à sa taille, puis à son empreinte
//    SHA-256 à la première ouverture ; jamais modifié ;
//  - caches : 4 journaux ouverts et indexés au plus ; images PNG déjà rendues, 32 Mio au plus (les plus anciennes
//    sorties d'abord) ;
//  - navigation de HydroBridge (position du curseur) : piste tirée du brut de la session par `navLoader` (relecture
//    par la recette « direct », fournie par la ligne de commande), dans un fil à part, une session à la fois ; tant
//    qu'elle n'est pas prête : position du journal (« pending ») ;
//  - curseur partagé avec la carte (T16) : `cursor` (clic dans la page) et `cursorAt` (ping le plus proche d'un point
//    de la carte, parmi les journaux relus d'une session) rendent le même curseur (libs/c2 `Cursor`) ; position d'un
//    ping par une seule fonction (navigation de HydroBridge à l'heure recalée et bras de levier de la recette, sinon
//    position du journal) ; route de chaque journal (voie de référence : primaire, sinon secondaire, DownScan,
//    latéral) gardée en mémoire, refaite quand la navigation de la session devient prête ; voies latérales en plus :
//    un clic dans la fauchée d'un ping (portée de chaque bord, en travers du cap) le trouve (A-VALIDER Q66 b) ;
//    sonars en direct cherchés aussi (route de OpenSonar, Q66 a) ; trace à moins d'un tiers du rayon, puis
//    fauchée, puis rayon (Q67) ;
//  - sonars ouverts en direct (T19d) : journaux « live:<connexion> » de l'enregistrement en cours (OpenSonar, pings
//    gardés en mémoire) ; heure GNSS de la recette « direct » (recalage « live »), position du point de navigation
//    au ping (transducteur si le décalage de la connexion est réglé) ; images jamais gardées en cache.
#pragma once

#include "service/Seabed.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/util/JsonWriter.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

class OpenSonar;
// Sonars ouverts de l'enregistrement en cours (nul : aucun)
using OpenSonarGetter = std::function<std::shared_ptr<OpenSonar>()>;
// Préfixe des journaux en direct (« live:<connexion> »)
constexpr const char* kLiveLogPrefix = "live:";

// Piste de navigation de HydroBridge d'une session (points à l'heure GNSS) ; `stop` interrompt la relecture
using EchoNavLoader = std::function<bool(const std::string& sessionDir, std::vector<bathycore::sonar::TrackPoint>& track,
                                         const std::atomic<bool>* stop, std::string& err)>;

struct EchoStats {
  uint64_t images = 0;      // images rendues
  uint64_t cacheHits = 0;   // images servies du cache
  uint64_t cacheBytes = 0;  // octets en cache
  double lastRenderS = 0;   // rendu de la dernière image (s)
  double lastEncodeS = 0;   // compression PNG de la dernière image (s)
  uint64_t lastBytes = 0;   // taille de la dernière image (octets)
  uint64_t lastPings = 0;   // pings lus pour la dernière image
  uint64_t liveImages = 0;  // images des sonars ouverts en direct (T19d)
  // curseur partagé (T16)
  uint64_t routes = 0;            // routes de journal calculées
  uint64_t lastRoutePoints = 0;   // points de la dernière route
  double lastRouteS = 0;          // calcul de la dernière route (s)
  double lastCursorAtS = 0;       // dernière recherche du ping le plus proche, routes comprises (s)
  uint64_t cursorAtSwath = 0;     // pings trouvés dans la fauchée d'un sonar latéral (A-VALIDER Q66 b)
  uint64_t cursorAtLive = 0;      // pings trouvés parmi les sonars en direct (Q66 a)
};

// Ordonnées de l'image rendue (T19j : en-tête « X-Echo-Range » de la réponse, page sans autre demande)
struct EchoImageRange {
  bool set = false;
  double topM = 0, bottomM = 0;
};

// Point d'une voie latérale désigné dans l'échogramme (contact, T19e)
struct EchoContactPoint {
  bathycore::c2::Cursor ping;  // ping le plus proche de l'heure demandée (position du transducteur, heures)
  std::string sessionId;       // UUID de la session
  std::string dir;             // dossier de la session ; vide : sonar en direct (celui de l'enregistrement)
  std::string productId;       // mosaïque du journal ou du sonar en direct (vignette)
  std::string recipe;          // recette de la position
  int64_t tUs = 0;             // heure GNSS du ping (µs UTC), sinon heure du journal
  double lat = 0, lon = 0;     // position du contact
  double slantM = 0;           // distance oblique signée (bâbord < 0)
  double groundM = 0;          // distance au sol (≥ 0)
  double altitudeM = 0;        // hauteur du sonar au-dessus du fond ; NaN : fond non trouvé
  bool altitudeFromImage = false;
  bool logPosition = false;    // position du journal (sans navigation de HydroBridge)
};

// Passage d'un sonar latéral sur un point de la carte (T19k, A-VALIDER Q72 c)
struct EchoPass {
  std::string log, file;  // journal ou sonar en direct
  int channel = -1, chan = -1;
  int64_t tLogUs = 0;     // ping (heure du journal)
  double yM = 0;          // ordonnée du point dans l'image
  double slantM = 0;      // distance oblique signée (bâbord < 0)
  double distM = 0;       // distance du point au ping
  bool live = false, simulated = false;
};

// Objet proposé par la recherche (T19k, A-VALIDER Q72 d à g) : heures du journal, distances obliques signées
struct EchoTarget {
  int channel = -1, chan = -1;
  int64_t tLogUs = 0, t0LogUs = 0, t1LogUs = 0;  // ping retenu, premier et dernier ping
  double slantM = 0, shadowStartM = 0, shadowEndM = 0;
  double groundM = 0;  // distance au sol
  int pings = 0;
};
struct EchoTargetPart {
  std::vector<EchoTarget> targets;
  size_t next = 0, total = 0;  // pings latéraux déjà cherchés, en tout (next == total : fini)
  bool simulated = false;
};
constexpr size_t kTargetPart = 1000;  // pings cherchés par demande (la page demande la suite)

class EchogramService {
 public:
  explicit EchogramService(EchoNavLoader navLoader = nullptr);
  ~EchogramService();
  EchogramService(const EchogramService&) = delete;
  EchogramService& operator=(const EchogramService&) = delete;

  // Dossier des données et dossier de la session du service (vide : aucun)
  void setPlaces(const std::string& dataDir, const std::string& currentSessionDir);
  // Sonars ouverts en direct (T19d) ; appelé une fois, avant les demandes
  void setLive(OpenSonarGetter get);

  // Réponse « sonar_logs » (clés écrites dans l'objet ouvert) : sessions qui ont des journaux relus, session choisie
  // (`session` vide : celle du service si elle en a, sinon la plus récente), ses journaux (recalage, fichier trouvé)
  void writeLogs(bathycore::util::JsonWriter& w, const std::string& session);
  // Réponse « sonar_log » : voies du journal (ouvre et indexe le journal) ; lance la lecture de la navigation de la
  // session. false : `code` (« invalid » : session ou journal inconnu ; « failed » : journal introuvable ou
  // illisible) et `err` (traduit)
  bool writeLog(bathycore::util::JsonWriter& w, const std::string& session, const std::string& log, std::string& code,
                std::string& err);
  // Curseur de la réponse « sonar_cursor » : ping de la voie le plus proche de `tUs` (heure du journal) ; `out.session`
  // = `session` (nom du dossier), `file`, `simulated` remplis
  bool cursor(const std::string& session, const std::string& log, int channel, int64_t tUs,
              bathycore::c2::Cursor& out, std::string& code, std::string& err);
  // Curseur de la demande « cursor_at » de la carte (T16) : ping le plus proche de (lat, lon) à moins de `radiusM`
  // parmi les journaux relus de la session `session` (vide ou inconnue : celle de sonar_logs par défaut) et les
  // sonars en direct de l'enregistrement en cours (Q66 a), ou ping latéral dont la fauchée couvre le point (Q66 b,
  // toute distance). Priorité (Q67 2) : ping à moins d'un tiers du rayon, puis fauchée, puis rayon ; dans chaque
  // classe, le plus proche. `distanceM` et `origin` = « map » remplis. false : `code`
  // « not_found » (`reason` « no_logs » : aucun journal relu ou retrouvé, aucun sonar en direct ; « no_ping » : aucun
  // ping assez proche) ou « failed » (journaux illisibles), `err` traduit
  bool cursorAt(const std::string& session, double lat, double lon, double radiusM, bathycore::c2::Cursor& out,
                std::string& code, std::string& reason, std::string& err);
  // Contact (T19e) : point d'ordonnée `yM` (m, comme l'image) du ping de la voie latérale le plus proche de `tUs`.
  // Position : transducteur + distance au sol en travers du cap (cap de la navigation, sinon direction de la route) ;
  // hauteur au-dessus du fond : pings voisins, comme la mosaïque. false : `code` « invalid » (voie non latérale, point
  // hors de l'image), « no_position » (ping sans position ou sans cap), « pending » (navigation en lecture : à
  // redemander) ou « failed »
  bool contactPoint(const std::string& session, const std::string& log, int channel, int64_t tUs, double yM,
                    EchoContactPoint& out, std::string& code, std::string& err);
  // Passages des sonars latéraux qui couvrent (lat, lon) : journaux relus de la session (`session` vide ou inconnue :
  // celle par défaut ; `chosen` : la session prise) et sonars en direct ; du plus proche au plus lointain, 9 au plus.
  // false : `code` « not_found » (aucun), « pending » (navigation en lecture) ou « failed »
  bool sidePasses(const std::string& session, double lat, double lon, std::string& chosen, std::vector<EchoPass>& out,
                  std::string& code, std::string& err);
  // Recherche d'objets dans les voies latérales d'un journal relu, `kTargetPart` pings à partir de `from` (compté sur
  // toutes ses voies latérales, l'une après l'autre) ; jamais sur un sonar en direct (Q72 d 1)
  bool findTargets(const std::string& session, const std::string& log, bool sensitive, size_t from,
                   EchoTargetPart& out, std::string& code, std::string& err);
  // Journal relu désigné par son identifiant (T19i : classement des fonds) ; false comme writeLog ; en direct : refusé
  bool logInput(const std::string& session, const std::string& log, SeabedLogInput& out, std::string& code,
                std::string& err) const;
  // Distance oblique signée de l'ordonnée `yM` d'un ping latéral ; NaN : voie non latérale ou hors de l'image
  static double slantOf(int chan, double upperM, double lowerM, double yM);
  // Dossier d'une session désignée par son nom (sonar_logs) ; vide : inconnue
  std::string sessionPath(const std::string& name) const;
  // Image : requête HTTP (`session`, `log`, `ch`, `t0`, `t1` (µs, heure du journal), `w`, `h`, `top`, `bottom` (m),
  // `pal` (gray | amber | night), `lines` (0 | 1), `auto` (0 | 1 ; 1 : échelle automatique de T19j, `top` et
  // `bottom` ignorés : ordonnées des pings de [t0, t1], sinon de la voie entière ; sondeur depuis 0 m au moins))
  // → statut HTTP (200, 400, 404, 500), type et corps ; `range` : ordonnées de l'image (réponse 200, échelle
  // automatique ou non)
  int image(const std::string& query, std::string& contentType, std::string& body, EchoImageRange* range = nullptr);

  EchoStats stats() const;
  // Attend la navigation de la session (essais) ; false si elle n'a pas pu être lue
  bool waitNavigation(const std::string& session, int timeoutMs);

 private:
  struct Impl;
  struct CursorWork;
  std::unique_ptr<Impl> d_;
};

// Décodage d'une requête d'URL (« a=1&b=%C3%A9 ») : valeur de `key`, vide si absente
std::string QueryValue(const std::string& query, const std::string& key);

}  // namespace hb::service
