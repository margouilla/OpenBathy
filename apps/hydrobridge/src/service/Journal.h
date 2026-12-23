// OpenBathy - HydroBridge : journaux de sondes .hbj relus (inspection, export CSV)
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

// Consigne T06, A-VALIDER Q28 c et d ; ligne de commande et page (T19h, Q71 d, e). Une session peut avoir plusieurs journaux (`<nom>.hbj`, `<nom>_2.hbj`… : un
// flux apparu en cours de session ouvre le fichier suivant, contrat C2 § 6.5) : un `.hbj` donné entraîne ses
// suivants. CSV : séparateur virgule, point décimal, une ligne d'entête (noms anglais), champ vide = inconnu, sondes
// triées par temps (puis par flux) ; rejetées écartées sauf demande ; une session simulée a toujours un nom de
// fichier en `…_SIMULATION.csv`.
#pragma once

#include "bathycore/model/Hbj.h"

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace hb::service {

// Heure UTC : « 2026-11-30T18:28:31.250000Z » (CSV) et « 2026-11-30 18:28:31 UTC » (affichage)
std::string IsoUtcUs(int64_t us);
std::string TextUtcNs(int64_t ns);

struct JournalFile {
  std::string path;
  bathycore::model::HbjHeader header;
  uint64_t count = 0;
  std::string session;  // UUID texte
  std::string recipe;   // identifiant de la recette (bloc JSON de l'entête)
  std::string datum;    // zéro de réduction ; vide : sous la surface
  std::map<int, std::string> streams;  // flux → capteur (bloc JSON)
};

// Journaux d'une session : `path` = fichier `.hbj` (lui et ses suivants `_2`, `_3`…) ou dossier (tous ses `.hbj`, une
// seule session). false et `err` (message traduit) sinon.
bool FindJournals(const std::string& path, std::vector<std::string>& files, std::string& err);
bool OpenJournal(const std::string& path, JournalFile& out, std::string& err);
// Toutes les sondes des journaux, triées par temps puis par flux (tri stable)
bool ReadSoundings(const std::vector<std::string>& files, std::vector<bathycore::model::Sounding>& out,
                   std::vector<JournalFile>& headers, std::string& err);

// Référence des profondeurs écrite dans les exports : « surface », sinon le zéro de l'entête
std::string DepthReference(const JournalFile& j);
// Vrai si un journal ou une sonde est simulé
bool AnySimulated(const std::vector<JournalFile>& headers, const std::vector<bathycore::model::Sounding>& all);

// Choix des sondes : intervalle (µs UTC, bornes comprises), rejetées gardées ou non
struct CsvOptions {
  bool includeRejected = false;
  int64_t fromUs = std::numeric_limits<int64_t>::min(), toUs = std::numeric_limits<int64_t>::max();
};
struct CsvResult {
  std::string path;  // fichier écrit (nom imposé compris)
  uint64_t written = 0, rejectedLeft = 0;
  bool simulated = false;
};
// Texte du CSV de sondes lues par ReadSoundings ; `result` : comptes et marque « simulé » (sans nom de fichier)
std::string CsvText(const std::vector<bathycore::model::Sounding>& all, const std::vector<JournalFile>& headers,
                    const CsvOptions& o, CsvResult& result);
// Écrit le CSV de `files` ; `output` vide : à côté du premier journal (« <nom>.csv »). Fichier existant refusé sauf
// `replace`. Écriture d'un coup (fichier temporaire puis remplacement).
bool ExportCsv(const std::vector<std::string>& files, const std::string& output, const CsvOptions& o, bool replace,
               CsvResult& result, std::string& err);
// Une ligne de CSV (sans fin de ligne) ; `datum` : référence des profondeurs (vide : « surface »)
std::string CsvHeader();
std::string CsvLine(const bathycore::model::Sounding& s, const std::string& datum, bool headerSimulated);

}  // namespace hb::service
