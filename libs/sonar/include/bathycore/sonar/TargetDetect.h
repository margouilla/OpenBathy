// OpenBathy - libs/sonar : recherche d'objets sur un sonar latéral (écho fort suivi d'une ombre), tâche T19k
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
// Aide au repérage (A-VALIDER Q72 d à h) : propose des endroits à regarder ; **l'absence de proposition ne veut pas dire
// absence d'objet** (objets vus sur un seul ping, sans ombre, ou près de la verticale : jamais proposés).
//  - chaque bord, chaque ping : niveaux lissés sur 0,15 m ; écart au fond voisin = (niveau − médiane) / dispersion, à la
//    même portée sur les pings voisins (40 avant, 50 après, par blocs de 10) ;
//  - écho : écart > `echoSigma` sur au moins 0,1 m, au-delà du premier retour du fond ; ombre : écart < −`shadowSigma`
//    sur au moins `minShadowM`, commençant à 0,6 m au plus derrière l'écho
//    (fin mesurée : l'ombre reprend après une coupure de 0,6 m au plus) ;
//  - objet : échos de `minPings` pings au moins, à 3 pings et 1,5 m au plus l'un de l'autre ; morceaux
//    d'un même objet long (5 pings et 3 m au plus) réunis.
// Pings d'échelles différentes (portée changée) : fonds voisins calculés à part.
#pragma once

#include "bathycore/sonar/Contact.h"

#include <cstddef>
#include <vector>

namespace bathycore::sonar {

constexpr size_t kTargetBlock = 10;    // pings partageant le même fond voisin
constexpr size_t kTargetContext = 60;  // pings à lire de chaque côté d'un tronçon pour le même résultat que d'un trait

struct TargetPing {
  SidePing image;            // échantillons lisibles pendant l'appel
  double altitudeM = std::numeric_limits<double>::quiet_NaN();  // hauteur au-dessus du fond ; NaN : ping ignoré
};

struct TargetOptions {
  double echoSigma = 3.0, shadowSigma = 1.5;  // « Prudente »
  double minShadowM = 0.4;
  int minPings = 2;
};
TargetOptions SensitiveTargets();  // « Sensible » : plus d'objets, plus de fausses propositions

struct Target {
  size_t first = 0, last = 0;  // premier et dernier ping de l'objet (indices dans `pings`)
  size_t ping = 0;             // ping retenu : celui dont l'ombre a la longueur médiane
  int count = 0;               // pings où l'objet est vu
  // sur le ping retenu, distances obliques signées (bâbord < 0) : milieu de l'écho, début et fin de l'ombre
  double slantM = 0, shadowStartM = 0, shadowEndM = 0;
};
// Pings d'une même voie dans l'ordre du temps ; objets rangés par premier ping. Lecture par tronçons : commencer à un
// multiple de kTargetBlock, lire kTargetContext pings de plus de chaque côté et ne garder que les objets dont `first`
// est dans le tronçon.
std::vector<Target> FindTargets(const std::vector<TargetPing>& pings, const TargetOptions& o);

}  // namespace bathycore::sonar
