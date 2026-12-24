// OpenBathy - HydroBridge : exports d'une session (sondes, mosaïques, contacts, recettes)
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

// Exports pour la recherche (T19h, A-VALIDER Q71) : mêmes fichiers depuis la page et la ligne de commande. Rien n'est
// écrit ici : les fichiers sont rendus à l'appelant. Noms (Q71 f) : `<session>_sondes.csv`,
// `<session>_<journal>_mosaique.tif`… ; `_<début>-<fin>` avec un intervalle ; `_SIMULATION` imposé.
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace hb::app {

// Intervalle (µs UTC, bornes comprises) ; sans borne : toute la session
struct ExportRange {
  static constexpr int64_t kFirst = std::numeric_limits<int64_t>::min(), kLast = std::numeric_limits<int64_t>::max();
  int64_t fromUs = kFirst, toUs = kLast;
  bool whole() const { return fromUs == kFirst && toUs == kLast; }
  bool has(int64_t t) const { return t >= fromUs && t <= toUs; }
};

struct ExportFile {
  std::string name, contentType, body;
};

// Produits : « soundings », « mosaic », « contacts_gpx », « contacts_geojson », « recipes », « csb »,
// « classes_tif » et « classes_csv » (T19i ; `log` : nom du GeoTIFF sans suffixe)
struct ExportItem {
  std::string product;
  std::string log;     // journal relu (sans _SIMULATION) ; vide : la session
  std::string reason;  // vide : disponible ; sinon raison traduite, sans chemin
};

// Sessions du dossier des données (dossiers qui ont des sondes, un brut, des journaux relus ou des contacts) et session
// du service : nom du dossier → chemin
std::map<std::string, std::string> ExportSessions(const std::string& dataDir, const std::string& currentDir);
// Produits d'une session, présents ou non ; `simulated` : journal de la session simulé
std::vector<ExportItem> ListExports(const std::string& sessionDir, bool& simulated);

struct ExportRequest {
  std::string sessionDir, product, log;
  ExportRange range;             // sondes et contacts
  bool includeRejected = false;  // sondes
  std::string hbVersion;
};
struct ExportCounts {
  uint64_t written = 0, rejectedLeft = 0;  // sondes ou contacts
  bool simulated = false;
};
// false et `err` (traduit, sans le chemin de la session) si le produit n'existe pas ou est illisible
bool BuildExport(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err);

// « <session>[_<journal>]_<fin> » avec l'intervalle avant l'extension et _SIMULATION si `simulated`
std::string ExportName(const std::string& sessionDir, const std::string& log, const std::string& tail,
                       const ExportRange& range, bool simulated);
std::string RangeSuffix(const ExportRange& r);  // « _20261130T182831-20261130T190000 » ; vide : toute la session
// Dernière configuration enregistrée dans le brut de la session (registry.json) ; vide : pas de brut lisible
std::string SessionRegistry(const std::string& sessionDir);
// Chemin du dossier de la session retiré d'un message
std::string HidePath(std::string text, const std::string& sessionDir);

}  // namespace hb::app
