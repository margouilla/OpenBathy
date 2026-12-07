// PersonalDepth_pi - personal bathymetry plugin for OpenCPN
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

// Tuiles « Web Mercator » : déplacées à l'identique dans libs/geo (bathycore::geo, tâche T14d, une seule
// implémentation pour BathyView et HydroBridge) ; BathyView garde ses noms.
#pragma once
#include "bathycore/geo/WebMerc.h"

namespace pd {

using bathycore::geo::kDbMaxLevel;
using bathycore::geo::kDbMinLevel;
using bathycore::geo::kTileSize;
using bathycore::geo::LevelForResolution;
using bathycore::geo::LonLatToPixel;
using bathycore::geo::PixelGroundSize;
using bathycore::geo::PixelToLonLat;
using bathycore::geo::TileBounds;

}  // namespace pd
