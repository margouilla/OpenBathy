// OpenBathy - libs/c2 : client du direct de HydroBridge (contrat C2 § 4.2, § 7)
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

// Client de la WebSocket de HydroBridge, sans wxWidgets : un fil qui se connecte, envoie `hello` (avec `resume`
// une fois une session connue), reçoit `status`, `soundings`, `journal`, `session_end`, et se reconnecte toutes les
// 5 s quand le service n'est pas joignable. Les sondes de la session sont gardées en mémoire (au plus
// `maxSoundings`, les plus anciennes retirées au-delà), une seule fois chacune (lots reconnus par flux et `seq`) ;
// un trou de `seq` déclenche un `fetch`, une reconnexion un `resume`. Lecture seule : le client n'envoie que
// `hello` et `fetch` (§ 4.2). Nouvelle session : sondes de la précédente oubliées.
// Tuiles d'imagerie (T14e, abonnement « tiles ») : chaque message `tiles` et ses binaires joints (§ 4.4) sont
// contrôlés (numéros, tailles, zlib et adler32, 65 536 octets) puis gardés compressés jusqu'à `takeTiles` ; un trou de
// `seq` d'un produit déclenche un `fetch` de son emprise, une reconnexion un `resume.tiles` ; un binaire inattendu,
// incomplet ou illisible ferme la connexion (reprise par `resume`). Un produit recalculé (`rev` changé dans
// `status.products`) est redemandé en entier.
// Contacts (T19e, abonnement « contacts ») : messages contrôlés (binaires PNG compris), de toute session, gardés dans
// l'ordre d'arrivée jusqu'à `takeContacts` ; reconnexion : `resume.contacts` (dernier seq de chaque produit). Un message
// refusé (champ invalide) est ignoré sans fermer la connexion s'il n'annonce pas de binaire, sinon elle est fermée.
// Curseur partagé (T16, abonnement « cursor ») : dernier `cursor` reçu gardé dans la vue (oublié à la déconnexion :
// HydroBridge le renvoie au hello suivant) ; `requestCursorAt` envoie `cursor_at` (lecture, comme fetch) et la vue
// note la réponse (curseur ou erreur) et le temps aller-retour.
// Utilisé par BathyView (couche « direct »), et plus tard par la ligne de commande ; essais : tests/libs/test_c2.cpp
// et tests/hydrobridge/test_ws.cpp.
#pragma once

#include "bathycore/c2/Messages.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace bathycore::c2 {

enum class LinkState {
  Stopped,       // client arrêté
  Connecting,    // connexion ou attente du premier status
  Connected,     // status reçu
  Disconnected,  // service injoignable ou connexion perdue (nouvel essai toutes les retryMs)
  Incompatible,  // version de protocole refusée (nouvel essai quand même : HydroBridge peut être mis à jour)
};

// Journal de l'application : vrai si le nouvel état est à écrire. Les essais répétés d'un service absent (Connecting,
// Disconnected, Connecting…) ne donnent qu'une ligne ; logged : dernier état écrit, Stopped à chaque start() ou stop().
inline bool LinkStateToLog(LinkState now, LinkState& logged) {
  if (now == LinkState::Connecting || now == logged) return false;
  logged = now;
  return true;
}

struct ClientOptions {
  std::string host = "localhost";
  int port = kDefaultPort;
  std::string from = "BathyView";
  std::string version;
  std::string clientId;  // UUID stable de l'installation du client
  std::vector<std::string> subscribe = {"status", "soundings", "journal"};
  int retryMs = 5000;          // nouvel essai (§ 4.2 : 5 s)
  int connectTimeoutMs = 1500;
  size_t maxSoundings = 1000000;  // A-VALIDER Q15
  // Session à reprendre au premier hello (BathyView relancé pendant une session) : `resume` sans flux, le service
  // renvoie alors toute la session depuis le seq 1 (§ 4.2) ; ignoré s'il en est à une autre session
  std::string resumeSession;
};

// Tuile reçue (T14e) : position au niveau du lot, niveaux compressés zlib (InflateTile)
struct LiveTile {
  int64_t x = 0, y = 0;
  std::string z;
};
// Lot de tuiles reçu (un message `tiles` et ses binaires)
struct TileBatch {
  std::string session, product, kind;
  int64_t seq = 0;
  int level = 0;
  bool isFinal = false, simulated = false, replay = false;
  bool hasBbox = false;
  double bbox[4] = {0, 0, 0, 0};
  std::vector<LiveTile> tiles;
};

// Message `contacts` reçu (T19e) : contacts et leurs vignettes PNG contrôlées (même ordre ; vide : pas de vignette)
struct ContactBatch {
  std::string session, product;
  int64_t seq = 0;
  bool remove = false;
  std::vector<Contact> contacts;
  std::vector<std::string> thumbs;
};

// Sonde gardée par le client (32 octets)
struct LiveSounding {
  int64_t t_us = 0;
  double lat = 0, lon = 0;
  float z = 0;           // m, positive vers le bas, référence : zref du flux (status)
  uint8_t flags = 0;     // bits 0–1 état (0 valide, 1 douteux, 2 rejeté, 3 interpolé), bit 2 simulé, bit 3 estime
  uint8_t fix = 255;     // code § 2 bis, 255 inconnu
  uint16_t stream = 0;
  float thu = std::numeric_limits<float>::quiet_NaN();  // incertitude horizontale (m, 95 %), NaN inconnue (C2 v0.13)
  float tvu = std::numeric_limits<float>::quiet_NaN();  // incertitude verticale (m, 95 %), NaN inconnue (C2 v0.15)
  // attributs de fond (C2 § 2, sondes d'un journal d'écran, T14f) : NaN inconnus ; voie 255 et fréquence 0 inconnues
  float bi = std::numeric_limits<float>::quiet_NaN();  // intensité du fond (dB, relative)
  float e1 = std::numeric_limits<float>::quiet_NaN();  // énergie du 1er écho (indice)
  float e2 = std::numeric_limits<float>::quiet_NaN();  // énergie du 2e écho (indice)
  uint16_t fkhz = 0;
  uint8_t chan = 255;
  int state() const { return flags & 3; }
  bool simulated() const { return (flags & 4) != 0; }
  bool deadReckoning() const { return (flags & 8) != 0; }
};

struct ClientView {
  LinkState state = LinkState::Stopped;
  std::string error;           // dernière erreur (français) : connexion, protocole, message refusé
  std::string incompatible;    // version annoncée par le service quand state == Incompatible
  bool everConnected = false;  // au moins un status reçu depuis start()
  bool hasStatus = false;
  Status status;               // dernier status (journal mis à jour par les messages journal)
  bool sessionEnded = false;
  std::string session;
  uint64_t generation = 0;     // change quand les sondes gardées sont effacées ou les plus anciennes retirées
  size_t count = 0;            // sondes gardées
  uint64_t received = 0;       // sondes reçues dans la session (doublons exclus)
  uint64_t dropped = 0;        // retirées de la mémoire (au-delà de maxSoundings)
  uint64_t lost = 0;           // lots jamais reçus (trous restés après fetch)
  uint64_t refused = 0;        // lots refusés (sans zref, colonnes incohérentes…)
  uint64_t tileBatches = 0;    // messages tiles reçus dans la session (doublons exclus, T14e)
  uint64_t tilesReceived = 0;  // tuiles reçues dans la session
  uint64_t tileBytes = 0;      // octets des binaires joints reçus (compressés)
  uint64_t tilesLost = 0;      // messages tiles jamais reçus (trous restés après fetch)
  size_t tilesQueued = 0;      // lots en attente de takeTiles
  uint64_t contactMessages = 0;  // messages contacts reçus depuis la création du client (T19e)
  uint64_t contactsRefused = 0;  // messages contacts refusés
  uint64_t changes = 0;        // compteur de changements (sondes, status) : à comparer pour redessiner
  // curseur partagé (T16)
  bool hasCursor = false;        // un curseur est posé (dernier `cursor` reçu, sans `clear`)
  Cursor cursor;
  uint64_t cursorChanges = 0;    // + 1 à chaque `cursor` reçu (posé ou effacé) et à la déconnexion
  std::string cursorSession;     // session du dernier curseur reçu (gardée après un effacement)
  int64_t cursorReq = -1;        // dernière demande cursor_at (-1 : aucune)
  bool cursorPending = false;    // réponse attendue
  uint64_t cursorAnswers = 0;    // réponses reçues (curseur ou erreur)
  std::string cursorErrorCode;   // réponse en erreur : code (not_found, invalid, refused…) ; vide : réussie
  std::string cursorErrorReason;  // not_found : no_ping | no_logs
  std::string cursorError;       // message d'erreur du service (français)
  double cursorRttMs = std::numeric_limits<double>::quiet_NaN();  // aller-retour de la dernière réponse
  // contact demandé depuis la carte (T19k) : dernière demande contact_at (-1 : aucune) et sa réponse
  int64_t contactReq = -1;
  bool contactPending = false;
  ContactAtOk contactAnswer;
  std::string contactErrorCode;  // vide : réussie ; not_found, pending, refused, invalid, lost…
  // essais
  uint64_t connects = 0, hellos = 0, fetches = 0;
  std::string lastHello;       // texte du dernier hello envoyé
};

class Client {
 public:
  Client();
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  // Démarre (ou redémarre avec d'autres réglages) ; les sondes gardées sont conservées
  void start(const ClientOptions& o);
  void stop();
  bool running() const;

  ClientView view() const;
  // Copie les sondes gardées à partir de l'indice `from` si `generation` est la génération courante (sinon à
  // partir de 0) ; rend la génération des sondes copiées
  uint64_t copy(uint64_t generation, size_t from, std::vector<LiveSounding>& out) const;
  // Copie les sondes de la session numérotées de `from` à la dernière reçue (numéros d'arrivée dans la session à
  // partir de 0, doublons exclus ; `clear` ne les change pas) ; rend le nombre reçu dans la session. Les sondes
  // déjà retirées de la mémoire (au-delà de maxSoundings, ou `clear`) sont comptées dans `missed`.
  uint64_t copyReceived(uint64_t from, std::vector<LiveSounding>& out, std::string* session = nullptr,
                        uint64_t* missed = nullptr) const;
  // Oublie les sondes gardées (la session continue : les lots déjà reçus ne sont pas redemandés)
  void clear();
  // Lots de tuiles reçus depuis le dernier appel (dans l'ordre d'arrivée) ; rend leur nombre
  size_t takeTiles(std::vector<TileBatch>& out);
  // Messages contacts reçus depuis le dernier appel, dans l'ordre d'arrivée (à appliquer dans cet ordre)
  size_t takeContacts(std::vector<ContactBatch>& out);
  // Redemande tous les contacts d'un produit (`fetch`) ; false si le client n'est pas connecté
  bool fetchContacts(const std::string& session, const std::string& product);
  // Ping le plus proche du point (`cursor_at`, T16) ; rend le numéro de la demande, -1 si le client n'est pas
  // connecté (réponse dans la vue : cursorReq, cursorPending, cursor ou cursorErrorCode)
  int64_t requestCursorAt(double lat, double lon, double radiusM, const std::string& session = std::string());
  // « Contact ici » dans une page de HydroBridge (`contact_at`, T19k) ; numéro de la demande, -1 si non connecté
  // (réponse dans la vue : contactReq, contactPending, contactAnswer ou contactErrorCode)
  int64_t requestContactAt(double lat, double lon, const std::string& session = std::string());

 private:
  struct Impl;
  std::shared_ptr<Impl> d_;
};

}  // namespace bathycore::c2
