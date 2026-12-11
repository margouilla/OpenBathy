// OpenBathy - libs/sonar : tuiles Web Mercator d'une mosaïque qui se construit (mosaïque en direct, T19b)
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

// Tâche T19b (A-VALIDER Q56 b 1, c 1) : la mosaïque en direct (LiveSideScan) change par blocs de 128 × 128 pixels ;
// les tuiles du niveau natif (256 × 256 pixels Web Mercator, contrat C2 § 4.3) touchées par les blocs changés sont
// recalculées **en entier** à partir de la mosaïque, avec l'étirement figé de la session :
//  - même découpage que la mosaïque entière (libs/geo TileRaster8 sur l'image d'un rectangle de la mosaïque,
//    MosaicRegionToRaster : mêmes niveaux, même grille que MosaicToRaster) ; une tuile envoyée plusieurs fois est
//    donc, à la fin, celle du GeoTIFF de la mosaïque finale avec cet étirement ;
//  - rectangle de la mosaïque d'une tuile : emprise de la tuile plus 2 pixels de marge (positions arrondies au
//    1e-7° par TileRaster8 : un point peut changer de pixel Web Mercator de 5 mm au plus).
// Sans wxWidgets.
#pragma once

#include <cstdint>
#include <vector>

#include "bathycore/geo/RasterTiles.h"
#include "bathycore/sonar/SideScan.h"

namespace bathycore::sonar {

// Grille et niveau natif d'une mosaïque sur l'emprise `e` (ceux de l'image MosaicToRaster et de l'import d'imagerie
// de BathyView : libs/geo GroundOf)
struct MosaicGrid {
  double lonWest = 0, latNorth = 0, dLon = 0, dLat = 0;
  int width = 0, height = 0;
  int level = 0;
};
bool MosaicGridOf(const SideScanMosaic& m, const MosaicExtent& e, MosaicGrid& g);

// Tuiles du niveau `z` touchées par les blocs `blocks` (clés SideScanMosaic::Key), recalculées en entier, niveaux
// par l'étirement `stretch` (lo, hi), triées par rangée puis colonne ; tuile sans pixel : absente. `filled` (facultatif)
// est étendue aux pixels renseignés lus. Rend le nombre de tuiles.
size_t MosaicBlockTiles(const SideScanMosaic& m, const SideScanInfo& stretch, int z, const std::vector<int64_t>& blocks,
                        std::vector<geo::Tile8>& out, MosaicExtent* filled = nullptr);

}  // namespace bathycore::sonar
