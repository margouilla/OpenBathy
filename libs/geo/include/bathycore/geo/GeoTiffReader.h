// OpenBathy - libs/geo : relecture d'une image GeoTIFF 8 bits en lon/lat WGS84 (celles de WriteGeoTiff8)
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

// Lecteur strict des GeoTIFF écrits par EncodeGeoTiff8 (tâche T14e : HydroBridge relit la mosaïque de la commande
// `sonar --mosaique` pour en servir les tuiles) : TIFF classique petit-boutien, une image, 8 bits non signés, une
// bande, sans compression, bandes de lignes ; ModelPixelScale, ModelTiepoint, GeoKeys géographiques WGS84 (4326) en
// degrés ; GDAL_NODATA facultatif. Tout autre fichier est refusé (le lecteur général est celui de BathyView).
// Champs lus octet par octet (ordre d'octets explicite), positions et tailles contrôlées.
#pragma once

#include "bathycore/geo/GeoTiffWriter.h"

#include <string>

namespace bathycore::geo {

// Octets d'un fichier → image ; false et `err` (traduit) si le fichier n'est pas un GeoTIFF 8 bits WGS84 de ce type
bool DecodeGeoTiff8(const std::string& bytes, GeoRaster8& r, std::string& err);
// Fichier (chemin UTF-8, ouvert par libs/util)
bool ReadGeoTiff8(const std::string& path, GeoRaster8& r, std::string& err);

}  // namespace bathycore::geo
