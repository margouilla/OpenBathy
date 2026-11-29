// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Lecture d'un nombre décimal indépendante de la langue du système.
// Partie bathycore::util : strtod / atof suivent la locale (« 1,5 » sous Windows en français) ;
// cet analyseur lit toujours le séparateur décimal demandé. Repris de PersonalDepth_pi
// (ParseFieldNumber), comportement inchangé.
#pragma once

#include <string>

namespace bathycore::util {

// Lit `s` en entier comme un nombre décimal (signe, chiffres, partie décimale, exposant e/E).
// `decimal` : '.' ou ',' (la virgule est alors lue comme point décimal).
// Espaces, tabulations, « , » « ; » et retour chariot en tête ou en fin sont ignorés.
// false si aucun chiffre, si un autre caractère suit, ou si le résultat n'est pas fini.
// Précision : < 1 ulp jusqu'à 15 chiffres significatifs.
bool ParseNumber(const std::string& s, char decimal, double& v);

// Séparateur ignoré autour d'un nombre : espace, tabulation, « , », « ; », retour chariot.
bool IsNumberSep(char c);

// Lecture en flux (fichiers texte lus par blocs) : saute les séparateurs, lit un nombre à partir de `p`
// (point décimal seulement) et avance `p` juste après. false si aucun chiffre avant la fin de ligne, ou si le
// nombre n'est pas suivi d'un séparateur, d'un « \n » ou de la fin `e`. Le résultat peut ne pas être fini.
bool ParseNumberAt(const char*& p, const char* e, double& v);

}  // namespace bathycore::util
