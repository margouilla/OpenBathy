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
//  - écran du registre (T14g, A-VALIDER Q48 b 2, Q51 i) : bras de levier et immersion du transducteur de l'écran
//    pris dans l'entrée « écran » (« displays ») choisie par --ecran, sinon celle liée au sondeur du recalage, sinon
//    la seule ; écrans du registre du brut, sinon du fichier de configuration (--config) ; ordre : --levier /
//    --immersion, puis l'écran, puis le sondeur du registre qui a servi au recalage ;
//  - ni le journal ni le brut ne sont modifiés.
#pragma once

#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "process/DirectRecipe.h"
#include "service/SonarLive.h"

#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/TimeAlign.h"

#include <array>
#include <atomic>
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
  int classes = 0;                // --classes : nombre de classes de fond (T19i) ; 0 : non demandé
  double pixelM = 0;              // --pixel ; 0 : automatique (portée / 400, de 0,1 à 1 m, A-VALIDER Q46 i)
  bool leverGiven = false;        // --levier
  std::array<double, 3> lever{{0, 0, 0}};  // transducteur de l'écran / point de position GNSS : avant, tribord, bas
  bool immersionGiven = false;    // --immersion (T14g, A-VALIDER Q51 i)
  double immersionM = 0;
  std::string display;            // --ecran : nom de l'écran du registre ; vide : choisi seul
  std::string configPath;         // fichier de configuration (écrans absents du registre du brut)
};

// Valeur de --levier : « avant;tribord;bas » (décimales avec virgule ou point) ou « avant,tribord,bas » (point
// décimal) ; false si illisible ou hors de ± 100 m
bool ParseLever(const std::string& text, std::array<double, 3>& out);

void HelpSonar(const CliContext& c);
int RunSonar(const SonarCommand& cmd, const CliContext& c);

// Flux des sondes d'un journal d'écran (T14f) : premier identifiant possible ; voie C2 ajoutée (0 primaire, 2 DownScan)
constexpr int kSonarStreamFirst = 3000;

// Piste de navigation de HydroBridge d'une session (dossier ou brut) : relecture du brut par la recette « direct »
// enregistrée, points non rejetés à l'heure GNSS (comme --mosaique) ; sert au curseur de l'échogramme du service
// (service::EchoNavLoader, T14g). false et `err` (traduit) si la session est illisible ou la relecture interrompue.
bool SonarSessionTrack(const std::string& session, std::vector<bathycore::sonar::TrackPoint>& track,
                       const std::atomic<bool>* stop, std::string& err);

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

// Mosaïque en direct sur relecture d'un journal (T19b, `rejeu --servir --sonar`) : recalage repris de la recette
// « sonar » du journal (dossier `<session>/sonar`) s'il y en a une, sinon calculé comme `sonar` (rien n'est écrit) ;
// bras de levier de la recette, sinon de l'écran ou du sondeur du registre ; pas de la mosaïque de post-traitement,
// sinon automatique ; identifiant de la mosaïque de post-traitement du même journal. `setup.session` et `setup.rev`
// restent à remplir (session servie).
struct LiveSonarPrep {
  service::SonarLiveSetup setup;
  bathycore::sonar::TimeAlignResult alignment;
  std::string recipe;                      // recette reprise (chemin) ; vide : recalage calculé
  std::string leverSource, leverKey;       // « recipe », « display », « registry », « none »
  std::array<double, 3> lever{{0, 0, 0}};  // appliqué
  std::vector<std::string> warnings;       // traduits
};
bool PrepareLiveSonar(const RawSessionInfo& s, const service::ReplayNavigationResult& rn, const std::string& logPath,
                      const std::string& configPath, LiveSonarPrep& out, std::string& err);
// Lignes affichées (traduites) : recalage, navigation, bras de levier, avertissements
std::vector<std::string> LiveSonarLines(const LiveSonarPrep& p);

}  // namespace hb::cli
