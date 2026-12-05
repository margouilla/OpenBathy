// OpenBathy - HydroBridge : lecture des messages Signal K (deltas JSON d'un serveur)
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

// Signal K (consigne T12, A-VALIDER Q42) : HydroBridge est client WebSocket d'un serveur Signal K
// (`/signalk/v1/stream?subscribe=none`, puis abonnement aux chemins de `kSignalKPaths`, à chaque changement). Chaque
// message reçu est enregistré tel quel dans le brut (encodage `signalk-delta`, un message par enregistrement).
// Un message est soit le « hello » du serveur (nom, version, `self` ; envoyé à chaque connexion), soit un delta :
// `updates[]` de `values[]` (chemin, valeur en unités SI), avec `$source` (appareil, ex. `n2k.c078880010efade2`,
// `sonde0183.SD`) et `source` (`sentence` NMEA 0183 ou `pgn` NMEA 2000 d'origine). Le `timestamp` des deltas n'est
// jamais utilisé (A-VALIDER Q42 d : selon les serveurs, horloge du serveur ou heure de la phrase).
#pragma once

#include "bathycore/util/Json.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hb::decode {

constexpr const char* kSignalKEncoding = "signalk-delta";
constexpr const char* kSignalKStreamPath = "/signalk/v1/stream?subscribe=none";

// Chemins lus (A-VALIDER Q42 b)
extern const char* const kSignalKPaths[];
extern const size_t kSignalKPathCount;

// Message d'abonnement envoyé après la connexion (contexte du navire, chemins lus, « instant »)
std::string SignalKSubscription();

struct SignalKValue {
  std::string source;    // `$source` (vide : absente)
  std::string sentence;  // `source.sentence` (NMEA 0183 d'origine), vide sinon
  int pgn = -1;          // `source.pgn` (NMEA 2000 d'origine), -1 sinon
  std::string path;
  bathycore::util::Json value;
};

enum class SignalKKind { Unreadable, Hello, Delta, Other };

// Lit un message : hello, delta (valeurs du navire seulement : contexte absent, « vessels.self » ou celui du hello,
// donné par `self`), autre (réponse, contexte d'un autre navire), illisible (JSON faux).
// `self` : contexte du navire (« vessels.urn:… ») lu dans un hello, gardé par l'appelant.
SignalKKind ReadSignalK(std::string_view text, std::string& self, std::vector<SignalKValue>& values);

// `navigation.gnss.methodQuality` → code `fix` (contrat C2 § 2 bis) ; -1 si inconnu
int SignalKMethodQuality(const std::string& s);

// Date ISO 8601 UTC (« 2026-11-26T10:00:00.4749Z ») → ns depuis 1970 ; false si illisible
bool SignalKTime(const std::string& s, int64_t& ns);

}  // namespace hb::decode
