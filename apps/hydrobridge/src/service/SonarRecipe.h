// OpenBathy - HydroBridge : lecture des recettes « sonar » (hydrobridge sonar), commune à la commande et au service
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

// Recette « sonar » (`<session>/sonar/<journal>[_SIMULATION].sonar.json`, format « hydrobridge-sonar/1 ») écrite
// par `hydrobridge sonar` : recalage de l'heure du journal (objet « alignment ») et réglages (« options ») relus pour
// la reprise (--mosaique, --sondes, T14d) et pour l'échogramme du service (heure GNSS du curseur, T14g). Une seule
// lecture, ici.
#pragma once

#include "bathycore/sonar/TimeAlign.h"
#include "bathycore/util/Json.h"

#include <string>

namespace hb::service {

constexpr const char* kSonarRecipeFormat = "hydrobridge-sonar/1";
constexpr const char* kSonarRecipeSuffix = ".sonar.json";

// Recalage et réglages d'une recette relue (objets « alignment » et « options ») ; false si une clé est inconnue
bool ParseSonarAlignment(const bathycore::util::Json& j, bathycore::sonar::TimeAlignResult& r,
                         bathycore::sonar::TimeAlignOptions& o);

// Bras de levier écrit par la commande (objet « mosaic » ou « soundings », le plus récent écrit en dernier :
// « soundings » d'abord) ; false si aucun n'est connu (source « none », « log » ou absente)
bool SonarRecipeLever(const bathycore::util::Json& j, double lever[3], std::string& source);

}  // namespace hb::service
