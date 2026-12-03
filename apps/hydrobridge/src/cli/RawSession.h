// OpenBathy - HydroBridge : session du brut vue par la ligne de commande (inspection, rejeu)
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

// Consigne T06 : une session = les fichiers `.hbr.mcap` d'un dossier de session (ou ceux de la session d'un fichier
// donné), lus par RawSessionReader (sommes de contrôle vérifiées). Connexions = canaux `/raw/<connexion>` dans
// l'ordre de leurs numéros (ordre des connexions de l'enregistrement, donc des sources de la recette) ; réglages de
// la recette (immersion et décalage des sondeurs, cap, assiette, variantes de $PASHR : T05a, T08) lus dans la
// dernière pièce jointe `registry.json` (un changement de réglages pendant l'enregistrement ouvre une nouvelle
// session, A-VALIDER Q23). Le brut n'est jamais modifié.
#pragma once

#include "app/Config.h"
#include "process/DirectRecipe.h"
#include "service/Service.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hb::cli {

struct RawSessionInfo {
  std::vector<std::string> files;  // dans l'ordre de leurs numéros
  std::string sessionId, hbVersion, hostId, hydrosimSession;
  bool simulated = false;
  std::vector<process::RecipeSource> sources;  // canaux /raw/ (nom de connexion, transport)
  bool configKnown = false;     // registre = configuration de HydroBridge (sinon : aucune correction)
  app::AppConfig config;        // configuration enregistrée (registre), sans dossier ni langue
  process::RecipeOptions recipe;  // réglages de la recette tirés de `config` (RecipeFromConfig)
  std::string registry;         // dernière pièce jointe registry.json (texte)
  int64_t firstNs = -1;                           // premier message d'une connexion (ns UTC) ; -1 : aucun
  int64_t startNs = -1;  // événement « session_start » (ns UTC) : heure du nom du journal ; -1 : absent
};

// Fichiers du brut d'une session : `path` = fichier `.hbr.mcap` (tous les fichiers de sa session, dans son dossier)
// ou dossier d'une seule session. false et `err` (message traduit) sinon.
bool FindSessionFiles(const std::string& path, std::vector<std::string>& files, std::string& err);
bool OpenRawSession(const std::vector<std::string>& files, RawSessionInfo& out, std::string& err);
// Messages des connexions (phrases NMEA 0183, unités des passerelles NMEA 2000) dans l'ordre de réception ; `stop` (facultatif) arrête la lecture (err « interrompu »)
service::ReplayFeed MakeReplayFeed(const RawSessionInfo& s, const std::atomic<bool>* stop);

// Inspection (hydrobridge info)
struct RawChannelScan {
  std::string topic, transport, encoding;
  uint64_t messages = 0;
  int64_t firstNs = -1, lastNs = -1;
  // NMEA 2000 (encodage n2k-…, consigne T09) : messages réassemblés, fast-packets incomplets, unités illisibles,
  // appareils vus (adresse source → modèle du PGN 126996, vide s'il n'a pas été reçu)
  bool n2k = false;
  uint64_t n2kMessages = 0, n2kIncomplete = 0, n2kUnreadable = 0;
  std::map<int, std::string> devices;
};
struct RawEventScan {
  int64_t tNs = 0;
  std::string type, connection, reason, text;
  int64_t line = -1;
};
struct RawFileScan {
  std::string path;
  uint32_t index = 0;
  int64_t size = 0;
  bool complete = false;
  uint64_t problems = 0;  // anomalies tolérées en fin de fichier coupé
};
// Repère GNSS de /hb/clock (note fichiers § 3)
struct RawClockMark {
  int64_t monoNs = 0, gnssUtcNs = 0;
  std::string connection, sentence;  // « nmea », « GPZDA » / « PGN126992 »
  int address = -1;                  // NMEA 2000 (T10) ; -1 : absente
};
struct RawScan {
  std::vector<RawFileScan> files;
  std::vector<RawChannelScan> channels;  // /raw/ seulement
  std::vector<RawEventScan> events;
  uint64_t clockMarks = 0;  // repères /hb/clock
  std::vector<RawClockMark> gnssMarks;
  int64_t monoToLogNs = 0;  // log_time − mono_ns d'un repère système (décalage de l'enregistreur)
  bool monoToLogKnown = false;
  int64_t firstNs = -1, lastNs = -1;
};
bool ScanRawSession(const std::vector<std::string>& files, RawScan& out, std::string& err);

// Horloge d'une session enregistrée (info, consigne T10) : repères GNSS de /hb/clock passés dans le modèle d'horloge
// de la recette (process::ClockModel, réglages et latences des connexions de `s.recipe`), sur l'heure de réception
// enregistrée (heure du PC). Source : connexion × adresse NMEA 2000, sinon émetteur de la phrase.
process::RecipeClock RawClock(const RawSessionInfo& s, const RawScan& sc);

}  // namespace hb::cli
