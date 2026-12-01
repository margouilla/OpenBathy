// OpenBathy - libs/c2 : session entière redemandée à HydroBridge (contrat C2 § 4.2, § 7 ; consigne T07b)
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

// Toutes les sondes d'une session, redemandées sur une connexion à part (le client du direct continue) et écrites
// au fil de l'eau dans un journal .hbj : `hello` avec `resume` de la session sans flux (le service renvoie chaque
// flux depuis le seq 1), puis un `fetch` sans sondes, servi après ce rattrapage : son `fetch_end` marque la fin.
// Contrôles : seq sans trou dans chaque flux, nombre reçu au moins égal à `journal.records` du status.
#pragma once

#include "bathycore/c2/Client.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace bathycore::c2 {

enum class SessionFetchStatus {
  Ok,
  NotServed,   // service injoignable, ou il sert une autre session (ou aucune)
  Incomplete,  // lots manquants
  Failed,      // fichier, protocole, connexion perdue, délai dépassé
  Cancelled,
};

struct SessionFetchResult {
  SessionFetchStatus status = SessionFetchStatus::Failed;
  uint64_t received = 0;  // sondes écrites
  uint64_t expected = 0;  // journal.records annoncé (0 : inconnu)
  bool simulated = false;
  std::string error;      // français
};

// `o` : hôte, port, identifiants du client (subscribe et resumeSession ignorés). `path` : journal à créer (UTF-8),
// effacé si la session n'a pas été reçue en entier. `progress(reçues, attendues)` : appelé du fil de réception.
// `idleMs` : délai sans aucun message au-delà duquel la demande échoue.
SessionFetchResult FetchSessionToHbj(const ClientOptions& o, const std::string& session, const std::string& path,
                                     const std::function<void(uint64_t, uint64_t)>& progress = nullptr,
                                     const std::atomic<bool>* cancel = nullptr, int idleMs = 30000);

}  // namespace bathycore::c2
