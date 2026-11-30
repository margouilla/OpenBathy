// OpenBathy - HydroBridge : service du direct (acquisition, recette « direct », sondes, WebSocket C2)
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

// Chaîne du direct (contrat C2 § 4) : connexions NMEA 0183 (T04) → brut MCAP, et en parallèle → recette « direct »
// → lots de sondes (journal .hbj, mémoire) → WebSocket `ws://<hôte>:10120/v2` (CivetWeb, libs/net).
// Protocole servi (2.0) : hello → status puis messages demandés (`subscribe`) ; `resume` de la même session :
// lots manquants renvoyés d'abord (`replay`) ; fetch (soundings par seq ou par temps ; tiles / contacts : pas
// encore, fetch_end seul) → messages `replay` + `req`, puis fetch_end ; status à chaque changement (au plus une fois
// toutes les 5 s pour une hausse de order_refused) ; journal toutes les 5 s ; session_end à l'arrêt.
// Lecture libre (A-VALIDER Q5) ; aucune commande dans cette version : tout autre message reçoit `error`
// (`refused`) (A-VALIDER Q17). Réseau du bord : toutes les interfaces par défaut. Jamais le nom de la machine
// (`host` = identifiant anonyme de l'installation, A-VALIDER Q16 a).
// Un fil de service (toutes les 50 ms) : recette, lots, envois ; les messages reçus sont traités dans les fils de
// CivetWeb, qui ne font que noter les demandes.
#pragma once

#include "io/Acquisition.h"
#include "process/DirectRecipe.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hb::service {

struct ServiceOptions {
  io::RawSessionOptions raw;                     // session du brut (dossier, version, simulé, identifiant du poste)
  std::vector<io::ConnectionConfig> connections;  // connexions NMEA 0183 directes
  io::ForwardConfig forward;                      // renvoi vers OpenCPN (actif par défaut, A-VALIDER Q20)
  process::RecipeOptions recipe;                  // sessionSimulated pris de raw.simulated
  std::string journalDir;                         // dossier du .hbj ; vide : celui du brut
  int64_t batchNs = 1000000000LL;                 // lots de 1 s (0,2 à 5 s)
  int64_t memoryNs = 600LL * 1000000000LL;        // lots gardés en mémoire (10 min)
  std::string wsAddress;                          // vide : toutes les interfaces (réseau du bord)
  int wsPort = 10120;                             // 0 : tiré par le système (essais)
  size_t wsMaxQueueBytes = 32u << 20;             // client plus lent : fermé (il rattrape par resume)
  size_t replayHighWater = 1u << 20;              // rejeu servi tant que la file du client est sous ce seuil
  int64_t journalEveryNs = 5000000000LL;
  int64_t statusMinNs = 5000000000LL;             // hausse de order_refused : status au plus toutes les 5 s
};

struct ServiceStats {
  uint64_t clients = 0;      // connexions WebSocket ouvertes
  uint64_t hellos = 0;
  uint64_t fetches = 0;
  uint64_t batches = 0;      // lots fermés
  uint64_t replayed = 0;     // lots renvoyés (resume, fetch)
  uint64_t refusedMessages = 0;
  uint64_t closedSlow = 0;   // clients fermés pour file pleine
};

class Service {
 public:
  Service();
  ~Service();
  Service(const Service&) = delete;
  Service& operator=(const Service&) = delete;

  bool start(const ServiceOptions& o);
  // session_end envoyé, lots en cours fermés, puis tout arrêté (WebSocket, acquisition, journal)
  bool stop();
  bool running() const;
  std::string error() const;

  int wsPort() const;
  std::string session() const;
  std::vector<std::string> journalFiles() const;
  std::vector<process::RecipeStream> streams() const;
  process::RecipeCounters recipeCounters() const;
  ServiceStats stats() const;
  io::Acquisition& acquisition();  // état des connexions et du renvoi (forwardStatus)

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Identifiant de la recette « direct » (empreinte de sa description) et sa description JSON
std::string DirectRecipeJson(const process::RecipeOptions& o);
std::string DirectRecipeId(const process::RecipeOptions& o);

}  // namespace hb::service
