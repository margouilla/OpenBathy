// OpenBathy - HydroBridge : service autonome (configuration, appairage, commandes, état)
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

// Service autonome (consigne T05a) : l'exécutable `hydrobridge` n'est qu'un `main` autour de cette classe.
//  - dossier de configuration (A-VALIDER Q21) : hydrobridge.json (Q22), installation.json (identifiant anonyme de
//    l'installation, Q8 et Q16 a), appairage-code.txt et appairage.json (Q24) ; créés au premier lancement ;
//  - configuration mal écrite ou refusée : start() échoue avec un message par erreur, sans toucher au fichier ;
//  - service (Service) sans enregistrement au départ ; enregistrement démarré si `record_at_start` ; un dossier par
//    session dans le dossier des données (Q21) ; réglages changés pendant un enregistrement : session fermée et
//    nouvelle session ouverte (Q23) ; port de la page : au prochain lancement ;
//  - commandes du protocole 2.1 (docs/hydrobridge/interface-commande.md) : lecture libre (get_state, get_config) ;
//    appairage (pair, auth) ; commandes réservées aux appareils appairés, ou à la machine elle-même (127.0.0.1,
//    Q24) ; une page d'un autre site (en-tête Origin différent de Host) n'est jamais autorisée ;
//  - messages (console, et 200 derniers pour la page) dans la langue du service (Q25) ;
//  - échogramme des journaux d'écran (T14g, A-VALIDER Q46 b 1, Q52) : lecture libre comme `fetch` (sonar_logs,
//    sonar_log, sonar_cursor ; images `GET /echogram.png`).
#pragma once

#include "app/Config.h"
#include "app/Pairing.h"
#include "service/Echogram.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace hb::app {

struct AppOptions {
  std::string configPath;  // vide : <dossier de configuration par défaut>/hydrobridge.json
  std::string hbVersion;
  std::string defaultDataDir;  // vide : DefaultDataDir() (premier lancement seulement)
  std::function<void(const std::string& line)> print;  // console ; vide : rien
  // échogramme (T14g) : piste de navigation d'une session (position du curseur) ; vide : position du journal
  service::EchoNavLoader echoNav;
  // essais
  bool localTrusted = true;                    // machine elle-même sans code (Q24)
  int pairMaxTries = 5;                        // Q24
  int64_t pairBlockNs = 60LL * 1000000000LL;   // Q24
  int64_t stateEveryNs = 1000000000LL;         // état publié aux abonnés de « state »
};

// Une page d'un autre site ne commande jamais HydroBridge : en-tête Origin absent (client qui n'est pas un
// navigateur) ou égal à « http://<Host> »
bool OriginAllowed(const std::string& origin, const std::string& host);

class App {
 public:
  App();
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  // false et `errors` (messages traduits) : configuration refusée, dossier ou port impossible à ouvrir
  bool start(const AppOptions& o, std::vector<std::string>& errors);
  void stop();

  // Pour les essais et la console
  std::string configDir() const;
  std::string configPath() const;
  AppConfig config() const;
  std::string installId() const;
  std::string pairingCode() const;
  std::string sessionDir() const;  // session en cours ou dernière session ; vide avant
  int port() const;                // port réellement écouté (page et WebSocket)
  bool recording() const;
  std::string session() const;
  std::vector<io::ConnectionStatus> connections() const;  // ports réellement écoutés compris
  bool startRecording(std::string& err);
  bool stopRecording(std::string& err);
  service::EchoStats echogramStats() const;  // mesures (essais)

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Tire un nouveau code d'appairage dans le dossier de `configPath` (option --nouveau-code) ; false et `err` sinon
bool NewPairingCode(const std::string& configPath, std::string& code, std::string& err);
// Chemin du fichier de configuration : `given`, sinon celui par défaut
std::string ResolveConfigPath(const std::string& given);

}  // namespace hb::app
