// OpenBathy - libs/c2 : contacts du sonar latéral écrits en GPX et en GeoJSON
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

// Exports des contacts (T19e, T19h, A-VALIDER Q69, Q71 l, m) : une seule implémentation pour HydroBridge (page, ligne
// de commande) et BathyView (contacts validés). Mêmes champs dans les deux formats ; nom précédé de « SIMULATION » pour
// un contact simulé. Textes traduits par util::Tr (tables des deux produits).
#pragma once

#include "bathycore/c2/Messages.h"

#include <string>
#include <vector>

namespace bathycore::c2 {

struct ContactToExport {
  Contact contact;      // `note` telle qu'elle doit être écrite
  std::string session;  // UUID de la session
};

// GPX 1.1 : un point (`wpt`) par contact ; dimensions, contour, note et « SIMULATION » dans `desc`
std::string ContactsGpx(const std::vector<ContactToExport>& contacts, const std::string& creator);
// GeoJSON (RFC 7946, longitude puis latitude, WGS84) : par contact un objet `Point` (`part` = « point ») et, s'il a un
// contour, un objet `Polygon` (`part` = « outline ») de même `id` ; champs id, part, kind, label, note, length_m,
// width_m, height_m (null : inconnu), time_utc, session, simulated
std::string ContactsGeoJson(const std::vector<ContactToExport>& contacts, const std::string& creator);

}  // namespace bathycore::c2
