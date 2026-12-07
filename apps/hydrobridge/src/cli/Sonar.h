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
//  - ni le journal ni le brut ne sont modifiés. Mosaïque et sondes du journal : étapes suivantes (T14d, T14f).
#pragma once

#include "cli/Cli.h"
#include "process/DirectRecipe.h"

#include "bathycore/sonar/TimeAlign.h"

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
};

void HelpSonar(const CliContext& c);
int RunSonar(const SonarCommand& cmd, const CliContext& c);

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
