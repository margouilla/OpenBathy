// OpenBathy - BathyView : couches d'attributs de fond (intensité, dureté) tirées des sondes (tâche T14f)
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

// Attributs de fond des sondes d'un journal d'écran (HydroBridge `sonar --sondes`, colonnes bi et e1 du contrat C2
// § 2, calculés par libs/sonar BottomAttributes) → couches d'imagerie (A-VALIDER Q46 c option 1) :
//  - « Intensité du fond » : bi (dB, relatif) ; « Dureté du fond » : e1 en 10·log10 (dB, relatif) ; e2 n'a pas de
//    couche (présent seulement par petits fonds : gardé dans les sondes) ;
//  - une couche par flux (un sondeur, une voie, des réglages) et par attribut : jamais de mélange ;
//  - moyenne des sondes par maille (grille locale de kBottomCellM m), rangée comme une image maillée dans la base
//    d'imagerie (.pdi), étirée de 2 à 98 % des mailles de la couche (libs/geo Stretch2to98), palette d'imagerie ;
//  - recalculée en entier quand des sondes arrivent (l'ancienne source est retirée) ;
//  - légende : valeurs relatives, à comparer pour un même sondeur et une même voie (texte d'information).
// Jamais dans la base de bathymétrie (contrat C2 § 4 bis point 5). Sans wxWidgets.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "BathyDb.h"
#include "PointCloud.h"

namespace pd {

enum class BottomAttr { kIntensity = 0, kHardness = 1 };
constexpr double kBottomCellM = 2.0;  // maille des couches (m) : ordre de l'empreinte du faisceau primaire

const char* BottomAttrKey(BottomAttr a);   // « bi », « e1 » (réglages de la source)
const char* BottomAttrTitle(BottomAttr a);  // « Intensité du fond », « Dureté du fond » (à traduire)
// Valeur rangée (dB) : bi tel quel, e1 en 10·log10 ; NaN si absente (ou e1 non positif)
float BottomAttrValue(BottomAttr a, float bi, float e1);

struct BottomSample {
  double lon = 0, lat = 0;
  float v = 0;
};

// Une couche : un attribut d'un flux d'une session
struct BottomLayer {
  std::string session;  // UUID de la session
  std::string sensor;   // capteur du flux (« hds.sl2/0 »)
  int stream = 0;
  int chan = -1, fkhz = -1;
  BottomAttr attr = BottomAttr::kIntensity;
  bool simulated = false;
  int64_t t0 = 0;  // première sonde (µs UTC)
  std::vector<BottomSample> samples;
};

// Mailles d'une couche : nuage des centres (valeur moyenne), pas, étirement
struct BottomGrid {
  PointCloud pc;
  double stepX = 0, stepY = 0, midLat = 0;
  double lo = 0, hi = 0;  // 2 et 98 % des moyennes
  size_t cells = 0;
};
bool GridBottomLayer(const std::vector<BottomSample>& s, double cellM, BottomGrid& g, std::string& err);

// Nom (« <préfixe> AAAA-MM-JJ hh:mm intensité du fond hds.sl2/0 200 kHz [SIMULATION] »), réglages (`live=1` ou
// `hbj=1`, session, attr, stream…), information (méthode et légende) ; chemin « hydrobridge:<session> » en direct
std::string BottomLayerName(const std::string& prefix, const BottomLayer& L);
std::string BottomLayerParams(bool live, const BottomLayer& L);
std::string BottomLayerInfo(const BottomLayer& L, const BottomGrid& g);
// Source d'une couche (BottomLayerParams) : flux et attribut ; false si ce n'en est pas une
bool IsBottomLayerSource(const DbSource& d, int* stream = nullptr, std::string* attr = nullptr);

// Rangement : couche mise en grille et importée dans la base d'imagerie (`meta` : nom, classe, chemin, réglages,
// date) ; `replaceId` (non nul) retiré d'abord ; `newId` : source créée
bool StoreBottomLayer(BathyDb& db, const BottomLayer& L, DbSource meta, int64_t replaceId, DbPriority prio,
                      std::string& err, int64_t* newId = nullptr);

// Couches d'un journal `.hbj` aux colonnes bi / e1 (sondes retenues comme l'import : valides, et douteuses si
// `doubtful`) ; vide si le journal n'a pas d'attributs
bool LoadHbjBottomLayers(const std::string& first, bool doubtful, std::vector<BottomLayer>& out, std::string& err);

}  // namespace pd
