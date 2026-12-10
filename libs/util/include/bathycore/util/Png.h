// OpenBathy - libs/util : écriture d'images PNG (couleurs indexées 8 bits)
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

// PNG (ISO/IEC 15948) à couleurs indexées, 8 bits par pixel : IHDR, PLTE, IDAT (zlib de miniz, filtre « Sub » sur
// chaque ligne), IEND ; écrit octet par octet, entiers gros-boutiens, CRC-32 de chaque bloc. Sert aux images de
// l'échogramme (T14g) servies par HydroBridge.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace bathycore::util {

// Image `width` × `height` (1 à 65535), pixels `px` (indices, ligne par ligne, du haut), palette `rgb` de `colors`
// couleurs (1 à 256, 3 octets chacune) ; tout indice doit être < colors. `level` : compression zlib (0 à 9).
// false si les arguments sont invalides.
bool EncodePngIndexed(int width, int height, const uint8_t* px, const uint8_t* rgb, int colors, std::string& out,
                      int level = 6);

}  // namespace bathycore::util
