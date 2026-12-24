// OpenBathy - libs/c2 : couleurs des classes de fond (T19i, A-VALIDER Q73 g), communes à HydroBridge et BathyView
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
// Six couleurs fixes, de l'écho le plus faible au plus fort : clarté croissante (extraits de « viridis »), lisibles par
// les daltoniens ; gris pour « Indéterminé ».
#pragma once

#include <cstdint>

namespace bathycore::c2 {

constexpr int kSeabedColors = 6;
constexpr int kSeabedUndetermined = 255;  // valeur des tuiles « classes » : « Indéterminé » (0 : sans donnée)
// 0xRRGGBB ; `n` : 1 à 6, sinon le gris
constexpr uint32_t SeabedColor(int n) {
  constexpr uint32_t k[kSeabedColors] = {0x440154, 0x414487, 0x2A788E, 0x22A884, 0x7AD151, 0xFDE725};
  return n >= 1 && n <= kSeabedColors ? k[n - 1] : 0xB4B4B4;
}

}  // namespace bathycore::c2
