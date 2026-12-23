// OpenBathy - HydroBridge : bathymétrie participative (CSB) de l'OHI, réglages et fichiers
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

// Fichiers au format CSB de l'OHI (B-12, schéma du groupe de travail 3.1.0, révision 2024-04 ; T19h, A-VALIDER Q71 h à
// k) : un GeoJSON complet, ou un CSV `LON,LAT,DEPTH,TIME` et ses métadonnées JSON. HydroBridge n'envoie jamais rien.
// Sondes « valides » du journal de la session seulement, sous la surface ; rejetées, douteuses, interpolées et à
// l'estime écartées et comptées. Données simulées : identifiant, organisme et adresse d'essai, commentaire « SIMULATED
// DATA - DO NOT SUBMIT », nom de fichier en _SIMULATION, rien sur le bateau. Les réglages (adresse électronique, nom
// du bateau) ne sont jamais dans le brut ni dans un message `config`.
#pragma once

#include "app/Exports.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hb::app {

// Section « csb » de hydrobridge.json ; tout est vide au départ
struct CsbSettings {
  std::string organization;  // « Organisme (Trusted Node) »
  std::string email;         // « Adresse électronique de contact »
  std::string prefix;        // « Préfixe donné par le DCDB »
  // facultatifs
  std::string vesselType;
  int vesselLengthM = 0;     // 0 : non renseignée
  std::string sounderMake, sounderModel;
  std::string vesselName;
  std::string vesselId;      // MMSI (9 chiffres) ou « IMO » et 7 chiffres
};

// Espaces retirés, « 1234567 » → « IMO1234567 »
void NormalizeCsb(CsbSettings& s);
// Forme de chaque champ rempli (un champ vide est accepté) ; `errors` : messages traduits
bool CheckCsb(const CsbSettings& s, std::vector<std::string>& errors);
// Champs obligatoires encore vides (libellés traduits de la page)
std::vector<std::string> MissingCsb(const CsbSettings& s);

// UUID du bateau, tiré au hasard au premier usage et gardé dans `<dossier de configuration>/csb-vessel.json`, sans lien
// avec l'identifiant d'installation (Q71 h) ; un fichier illisible n'est jamais remplacé
bool CsbVesselUuid(const std::string& configDir, std::string& uuid, std::string& err);

struct CsbCounts {
  uint64_t written = 0, rejected = 0, doubtful = 0, interpolated = 0, deadReckoning = 0;
  bool simulated = false;
};

// Fichiers CSB d'une session ; `csv` : CSV et métadonnées JSON, sinon GeoJSON ; `configDir` : dossier de csb-vessel.json.
// false et `err` (traduit) : champ manquant, aucune sonde valide, profondeurs réduites à un zéro
bool BuildCsb(const std::string& sessionDir, const ExportRange& range, bool csv, const CsbSettings& settings,
              const std::string& configDir, const std::string& hbVersion, std::vector<ExportFile>& files,
              CsbCounts& counts, std::string& err);

}  // namespace hb::app
