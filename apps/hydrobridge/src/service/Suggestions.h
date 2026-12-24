// OpenBathy - HydroBridge : objets écartés de la recherche sur le sonar latéral (T19k, A-VALIDER Q72 e)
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
// Fichier `<session>/contacts/suggestions.json` (format « hydrobridge-suggestions ») : les objets écartés seulement ; les
// suggestions elles-mêmes ne sont jamais rangées, envoyées à BathyView ni exportées. Un fichier illisible n'est jamais
// remplacé.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hb::service {

// Objet vu dans un journal : heures du journal du premier et du dernier ping, distance oblique signée (bâbord < 0)
struct SeenObject {
  std::string log;
  int64_t t0Us = 0, t1Us = 0;
  double slantM = 0;
};
// Même objet : même journal, même bord, moins de 3 s d'écart et moins de 3 m (d'un réglage ou d'une voie à l'autre)
bool SameObject(const SeenObject& a, const SeenObject& b);

bool LoadDismissed(const std::string& sessionDir, std::vector<SeenObject>& out, std::string& err);
bool AddDismissed(const std::string& sessionDir, const SeenObject& x, std::string& err);

}  // namespace hb::service
