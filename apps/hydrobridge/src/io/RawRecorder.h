// OpenBathy - HydroBridge : enregistreur du brut MCAP (C1)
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

// Enregistreur de session : écrit le brut C1 comme le décrit la note fichiers v0.2 (§ 2, § 3, § 2.7 pour les
// précisions de T03). Un fichier MCAP par tranche de session (`<AAAAMMJJ_hhmmss>_<session8>_<n°>.hbr.mcap`) :
//  - métadonnée `session`, pièce jointe `registry.json`, canaux `/hb/events`, `/hb/clock`, `/raw/<connexion>` ;
//  - horodatage pris par l'enregistreur (horloge monotone + décalage fixé à l'ouverture, ns UTC), sous le même
//    verrou que l'écriture : log_time croissant dans le fichier, même avec plusieurs fils ;
//  - fil de service : bloc fermé et écrit sur le support chaque seconde, repère d'horloge toutes les 10 s,
//    empreinte SHA-256 des fichiers fermés (relus par la couche de fichiers) ;
//  - découpage au-delà de 60 min ou 500 Mo (A-VALIDER Q7) ;
//  - jamais le nom de la machine (A-VALIDER Q8) : seulement l'identifiant anonyme donné par l'appelant.
// Toutes les méthodes peuvent être appelées depuis plusieurs fils.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hb::io {

struct RawSessionOptions {
  std::string dir;              // dossier des fichiers (UTF-8) ; doit exister
  std::string sessionId;        // UUID texte ; vide : tiré au hasard
  std::string hbVersion;        // version de HydroBridge (obligatoire)
  bool simulated = false;       // session issue de HydroSim : marquée partout
  std::string hydrosimSession;  // facultatif ($PHBSIM)
  std::string hostId;           // identifiant anonyme du poste, facultatif (jamais le nom de la machine)
  std::string registryJson;     // registre des capteurs (pièce jointe registry.json), texte JSON

  // seuils (A-VALIDER Q7) ; les essais les réduisent
  int64_t maxFileDurationNs = 3600LL * 1000000000LL;  // 60 min
  uint64_t maxFileBytes = 500ull * 1000 * 1000;       // 500 Mo
  int64_t chunkIntervalNs = 1000000000LL;             // bloc fermé et écrit chaque seconde
  int64_t clockIntervalNs = 10LL * 1000000000LL;      // repère /hb/clock toutes les 10 s
  int64_t systemOffsetNsForTests = 0;  // essais (T10) : horloge du PC décalée d'autant
  // essais (T14c : brut fabriqué à partir d'une capture, sans attendre) : horloge monotone donnée par l'essai ;
  // l'heure du PC est alors cette horloge + systemOffsetNsForTests. Vide : horloges du système.
  std::function<int64_t()> monoClockForTests;
};

// Connexion d'un instrument : canal /raw/<name>
struct RawConnection {
  std::string name;       // lettres, chiffres, « _ », « - », « . » ; unique dans la session
  std::string encoding;   // note fichiers § 2.2 : nmea0183, n2k-ydraw, …, bytes
  std::string transport;  // « COM3 4800 8N1 », « UDP:10110 »…
  std::string via = "direct";  // direct ou opencpn
  bool simulated = false;      // forcé à vrai dans une session simulée ; refusé dans une session réelle
};

// Fichier fermé : rendu à l'appelant (le projet de session garde l'empreinte, note fichiers § 4)
struct RawFileInfo {
  uint32_t index = 0;  // n° dans la session, à partir de 1
  std::string path;    // UTF-8
  std::string name;
  uint64_t size = 0;
  std::string sha256;  // vide : fichier illisible à la relecture
};

class RawRecorder {
 public:
  RawRecorder();
  ~RawRecorder();  // ferme la session si besoin
  RawRecorder(const RawRecorder&) = delete;
  RawRecorder& operator=(const RawRecorder&) = delete;

  // Ouvre la session et son premier fichier ; false et error() en cas d'échec
  bool open(const RawSessionOptions& options);
  bool isOpen() const;
  std::string sessionId() const;
  // Heure UTC (ns) d'une heure monotone de la session (même décalage que log_time, fixé à l'ouverture) : temps des
  // sondes de la recette « direct »
  int64_t utcNs(int64_t monoNs) const;
  // Heure UTC (ns) de l'événement « session_start » du brut : heure du nom du journal (direct et rejeu)
  int64_t startUtcNs() const;

  // Ajoute une connexion (canal /raw/<name>) ; rend son numéro, ou -1 (error())
  int addConnection(const RawConnection& c);
  // Message de transport reçu sur la connexion `conn` : octets gardés tels quels, horodatés ici. `monoNs` reçoit
  // l'heure monotone de cet horodatage (pour un repère GNSS tiré du même message).
  bool write(int conn, const void* data, size_t size, int64_t* monoNs = nullptr);
  // Repère GNSS (/hb/clock, note fichiers § 3) : heure UTC lue dans un message de `conn` horodaté à `monoNs`
  // (rendu par write) ; `sentence` : adresse de la phrase (« GPZDA »…) ; `address` : adresse source NMEA 2000 (champ
  // « address », T10), -1 : aucune
  bool gnssClock(int conn, int64_t monoNs, int64_t gnssUtcNs, const std::string& sentence, int address = -1);

  // Événements (/hb/events)
  bool lineStart(int64_t line);
  bool lineEnd(int64_t line);
  bool sourceLost(int conn, const std::string& reason);
  bool sourceBack(int conn);
  bool configChanged(const std::string& registryJson);  // avec nouvelle pièce jointe registry.json
  bool note(const std::string& text);                   // note de l'opérateur (texte libre UTF-8)

  // Ferme la session : événement de fin, résumé MCAP, empreintes. `files` : tous les fichiers de la session.
  bool close(std::vector<RawFileInfo>* files = nullptr);

  // Fichiers fermés jusqu'ici (avec empreinte quand elle est calculée)
  std::vector<RawFileInfo> files() const;
  // Dernière erreur (disque plein, appel refusé…) ; une erreur d'écriture arrête l'enregistrement
  std::string error() const;

  // Essais : arrêt brutal simulé (plus rien n'atteint le disque : ni bloc en cours, ni résumé, ni pied)
  void crashForTests();

  // Ordre de livraison : tenu par une connexion de l'écriture d'un message (write, repères) jusqu'à sa livraison à
  // la recette, pour que la recette du direct reçoive les messages de toutes les connexions dans l'ordre de leurs
  // heures du brut, comme le rejeu. Pris avant tout autre verrou du recorder ou de la recette.
  std::mutex& deliveryMutex() { return delivery_; }

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
  std::mutex delivery_;
};

}  // namespace hb::io
