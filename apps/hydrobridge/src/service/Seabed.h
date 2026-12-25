// OpenBathy - HydroBridge : classes de fond d'une session (T19i, A-VALIDER Q73)
// Copyright (C) 2026 Marcaurelio Franzetti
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
//
// Calcul (libs/sonar SeabedClasses) sur des journaux relus d'une session, à la demande : page (SeabedWorker, un fil) et
// commande `sonar --classes`. Journaux de même appareil, fréquence et portée classés ensemble : une couche par groupe.
// Résultat dans `<session>/sonar` : `fonds[_SIMULATION].classes.json` (« hydrobridge-classes/1 » : couches, noms donnés
// par l'utilisateur, avertissements) et un GeoTIFF par couche `fonds_<n>[_SIMULATION].classes.tif` (une maille par pixel :
// 0 sans donnée, 1 à 6 classe, 255 « Indéterminé »). Un nouveau calcul remplace le précédent ; les noms donnés sont gardés
// pour chaque jeu de journaux et nombre de classes. Fichier illisible : jamais remplacé.
#pragma once

#include "bathycore/sonar/Navigation.h"
#include "bathycore/util/Json.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hb::service {

struct SeabedWarning {
  std::string code;   // « jump » : niveau changé d'un coup ; « deep » : pas du sondeur entre 1 et 2 cm ;
                      // « uniform » : classes très proches ; « depths » : profondeur très variable (tout le groupe)
  int64_t tUs = -1;   // heure GNSS du saut (µs UTC), sinon heure du journal
  std::string log;    // nom du journal ; vide : tout le groupe
};
struct SeabedClassRow {
  std::string name;   // donné par l'utilisateur ; vide : « Classe n »
  double levelDb = 0, areaM2 = 0;
  std::string texture;  // par rapport aux autres classes de la couche : smooth, medium, strong ; vide : non mesurée
};
struct SeabedLayer {
  std::string id, file, sha256;       // produit C2 ; GeoTIFF (nom) et son empreinte
  std::string source, device, key;    // sidescan | sounder ; appareil ; journaux et nombre de classes (noms gardés)
  double fKHz = 0, rangeM = 0;
  std::vector<std::string> files;     // journaux classés ensemble (noms des fichiers)
  int64_t t0 = -1, t1 = -1;           // µs UTC
  uint64_t cells = 0, unknown = 0;
  std::vector<SeabedClassRow> classes;  // écho le plus faible d'abord
  std::vector<SeabedWarning> warnings;
};
struct SeabedSkipped {
  std::string log, code, text;        // fichier ; « coarse », « no_data », « error » ; raison traduite
  double sampleM = 0;                 // « coarse » : pas des échantillons
};
struct SeabedFile {
  std::string session;                // UUID ; vide : jamais calculé
  bool simulated = false;
  int classes = 4;
  std::vector<std::string> logs;      // identifiants demandés
  std::vector<SeabedLayer> layers;
  std::vector<SeabedSkipped> skipped;
  std::map<std::string, std::vector<std::string>> kept;  // SeabedLayer::key → noms
};
constexpr const char* kSeabedSuffix = ".classes.json";
constexpr double kSeabedCellM = 5.0;

// Résultat d'une session ; true sans couche s'il n'y en a pas ; false : illisible (`err`)
bool LoadSeabed(const std::string& sessionDir, SeabedFile& out, std::string& err);
// Noms de la couche `layer` (un par classe ; vide : « Classe n ») ; caractères de commande retirés, 40 caractères au plus
bool RenameSeabed(const std::string& sessionDir, const std::string& layer, const std::vector<std::string>& names,
                  std::string& err);

struct SeabedLogInput {
  std::string id, file, path;         // recette (nom), fichier, chemin trouvé
  bathycore::util::Json recipe;
};
struct SeabedRequest {
  std::string sessionDir, outDir;     // outDir vide : <session>/sonar
  std::string hbVersion;
  int classes = 4;
  std::vector<SeabedLogInput> logs;
  // piste de navigation de la session, lue seulement si un recalage s'en sert
  std::function<bool(std::vector<bathycore::sonar::TrackPoint>&, std::string&)> track;
};
// false et `err` si aucune couche n'a pu être calculée (rien n'est écrit : le résultat précédent reste)
bool RunSeabed(const SeabedRequest& rq, SeabedFile& out, std::string& err,
               const std::function<void(double)>& progress = nullptr, const std::atomic<bool>* stop = nullptr);

// Raison d'un journal refusé pour échantillons trop espacés, traduite
std::string SeabedCoarseText(double sampleM);
// Phrase de prudence (A-VALIDER Q73 l), traduite : sorties, légendes et exports
std::string SeabedCaution();
// « Classe n » traduit, ou le nom donné ; n = 255 : « Indéterminé »
std::string SeabedClassName(const SeabedLayer& l, int n);
// « SL2, 455 kHz, 40 m » : ce qui distingue une couche d'une autre
std::string SeabedLayerLabel(const SeabedLayer& l);

// Un calcul à la fois, dans un fil
class SeabedWorker {
 public:
  struct State {
    bool running = false;
    std::string sessionDir;
    double percent = 0;
    std::string error;  // dernier calcul de cette session
  };
  ~SeabedWorker() { stop(); }
  // false : un calcul est déjà en cours ; `work` rend false et remplit l'erreur ; `done` appelé à la fin
  bool start(const std::string& sessionDir,
             std::function<bool(std::string& err, const std::function<void(double)>&, const std::atomic<bool>*)> work,
             std::function<void()> done);
  State state() const;
  void stop();

 private:
  mutable std::mutex m_;
  State st_;
  std::thread th_;
  std::atomic<bool> stop_{false};
};

}  // namespace hb::service
