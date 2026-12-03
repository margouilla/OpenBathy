// OpenBathy - HydroBridge : écart temporel entre deux chemins d'un même transducteur (information seulement)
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

// Consigne T10 point 4 (A-VALIDER Q37 b) : un même transducteur reçu par deux chemins (DST810 en NMEA 0183 et en
// NMEA 2000) donne deux séries de profondeurs ; leur décalage dans le temps est l'écart entre les latences des deux
// chemins. Il est mesuré et affiché, jamais appliqué. Calcul sur les heures de **réception** (heure de la recette) et
// la profondeur sous le transducteur telle que reçue (sans immersion ni corrections) :
//  - fenêtre : mesures reçues dans les `windowNs` qui finissent à `endNs` ;
//  - mesures aberrantes retirées : écart de plus de `outlierM` à la médiane de leurs voisins (deux de chaque côté,
//    à moins de 2 s ; au moins deux voisins) ;
//  - les deux séries sont lissées par le même noyau gaussien (écart type `sigmaNs`, tronqué à 3 σ, poids lus dans
//    une table à la milliseconde) sur une grille de pas `gridNs` : la rugosité du fond entre deux mesures (portée
//    minimale du cône) n'est pas suivie par une interpolation linéaire et fausserait le décalage ; un point de grille
//    sert si la somme de ses poids atteint 0,5 ;
//  - décalage τ (a(t) ≈ b(t − τ) : a reçu τ après b) : plus petit écart quadratique moyen, moyenne des différences
//    retirée (immersions différentes), cherché de −`maxLagNs` à +`maxLagNs` par pas de 50 ms puis de 5 ms autour du
//    meilleur, affiné par une parabole ;
//  - valable si au moins `minPoints` points de grille, τ à plus de 0,1 s des bornes, variation du fond (écart type
//    de a lissé) d'au moins `minSignalM` et écart résiduel d'au plus `maxResidualRatio` fois cette variation.
// Précision mesurée sur HydroSim (DST810 à 2 Hz en NMEA 0183 et 5 Hz en NMEA 2000, fond de dunes) : environ 0,04 s.
#pragma once

#include <cstdint>
#include <vector>

namespace hb::process {

struct DepthSample {
  int64_t recv = 0;  // réception (ns, heure de la recette)
  double z = 0;      // profondeur sous le transducteur (m)
};

struct PathOffsetOptions {
  int64_t windowNs = 120LL * 1000000000LL;
  int64_t maxLagNs = 2000000000LL;
  int64_t sigmaNs = 400000000LL;
  int64_t gridNs = 100000000LL;
  double outlierM = 0.5;
  int minPoints = 300;  // 30 s communes sur la grille de 0,1 s
  double minSignalM = 0.1;
  double maxResidualRatio = 0.5;
};

struct PathOffsetResult {
  bool valid = false;
  int64_t lagNs = 0;  // a reçu lagNs après b (négatif : avant)
  int points = 0;
  double residualM = 0, signalM = 0;
};

// `a`, `b` : mesures dans l'ordre de réception. Vrai si un décalage a pu être calculé (voir `valid`).
bool EstimatePathOffset(const std::vector<DepthSample>& a, const std::vector<DepthSample>& b, int64_t endNs,
                        const PathOffsetOptions& o, PathOffsetResult& out);

}  // namespace hb::process
