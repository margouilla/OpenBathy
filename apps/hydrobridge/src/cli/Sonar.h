// OpenBathy - HydroBridge : post-traitement des journaux sonar d'écran (hydrobridge sonar)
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

// Commande `hydrobridge sonar <session> <journal…>` (tâche T14c, A-VALIDER Q46 a 1 et g 3) :
//  - piste de navigation tirée du brut par la recette « direct » enregistrée (point de référence, cap, assiette,
//    pilonnement, heure GNSS, qualité : process::RecipeNavPoint, toutes les 0,1 s) et profondeurs des sondeurs du
//    brut (pilonnement rajouté : profondeur vue par le transducteur, comme le journal) ;
//  - pour chaque journal : recalage de son heure sur l'heure GNSS (bathycore::sonar::AlignLogTime : profondeurs,
//    route, heure du journal, repli sur la navigation du journal avec avertissement ; --decalage l'impose), affiché
//    et écrit dans une recette « sonar » (JSON) du dossier `<session>/sonar` (ou --sortie) ;
//  - --mosaique (T14d) : mosaïque du sonar latéral du journal placée avec la navigation de HydroBridge (piste à
//    l'heure recalée du ping, cap compas, roulis, tangage, bras de levier du transducteur de l'écran), écrite en
//    GeoTIFF (niveaux 8 bits, lon/lat WGS84, contrat C2 § 4 bis point 4) à côté de la recette ; le recalage d'une
//    recette existante est repris tel quel (sinon fait au passage) ; repli : navigation du journal ;
//  - --sondes (T14f) : sondes des voies primaire et DownScan du journal (profondeur de l'écran) placées avec la même
//    navigation, attributs de fond bi, e1, e2 de libs/sonar (BottomAttributes, normalisés selon la profondeur),
//    écrites dans un journal `.hbj` de post-traitement (`<journal>[_SIMULATION].sondes.hbj`, colonnes bi, e1, e2,
//    chan, f_khz) à côté de la recette ; un flux par voie (capteur « <journal>/<voie> » ; identifiants 3000 à
//    4095, choisis par l'empreinte du journal, différents de ceux des autres journaux du dossier et de la version
//    remplacée) ; servies à BathyView par le service et par `rejeu --servir` (contrat C2 § 6) ;
//  - ni le journal ni le brut ne sont modifiés.
#pragma once

#include "cli/Cli.h"
#include "process/DirectRecipe.h"

#include "bathycore/sonar/TimeAlign.h"

#include <array>
#include <string>
#include <vector>

namespace hb::cli {

struct SonarCommand {
  std::string session;            // dossier de session ou brut .hbr.mcap
  std::vector<std::string> logs;  // journaux .sl2 / .sl3
  bool forced = false;            // --decalage
  double offsetS = 0;
  std::string outDir;             // --sortie ; vide : <session>/sonar
  bool replace = false;           // --remplacer
  bool mosaic = false;            // --mosaique (T14d)
  bool soundings = false;         // --sondes (T14f)
  double pixelM = 0;              // --pixel ; 0 : automatique (portée / 400, de 0,1 à 1 m, A-VALIDER Q46 i)
  bool leverGiven = false;        // --levier
  std::array<double, 3> lever{{0, 0, 0}};  // transducteur de l'écran / point de position GNSS : avant, tribord, bas
};

// Valeur de --levier : « avant;tribord;bas » (décimales avec virgule ou point) ou « avant,tribord,bas » (point
// décimal) ; false si illisible ou hors de ± 100 m
bool ParseLever(const std::string& text, std::array<double, 3>& out);

void HelpSonar(const CliContext& c);
int RunSonar(const SonarCommand& cmd, const CliContext& c);

// Flux des sondes d'un journal d'écran (T14f) : premier identifiant possible ; voie C2 ajoutée (0 primaire, 2 DownScan)
constexpr int kSonarStreamFirst = 3000;

// Pas de la piste de navigation (0,1 s)
constexpr int64_t kSonarNavStepNs = 100000000LL;

// Entrées du recalage tirées de la session rejouée : navigation (points non rejetés, à l'heure GNSS) et profondeurs
// de chaque sondeur (pilonnement rajouté quand la piste le connaît)
void SonarReferences(const std::vector<process::RecipeNavPoint>& nav,
                     const std::vector<bathycore::model::Sounding>& soundings,
                     const std::vector<process::RecipeStream>& streams,
                     const std::vector<process::RecipeSource>& sources,
                     std::vector<bathycore::sonar::RefNavPoint>& refNav,
                     std::vector<bathycore::sonar::RefDepthSeries>& refDepths);

}  // namespace hb::cli
