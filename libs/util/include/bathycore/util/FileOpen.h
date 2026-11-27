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

// Ouverture de fichiers à chemin UTF-8 et positions 64 bits, sur toutes les plateformes.
// Partie bathycore::util (architecture § 8.1, D9) : aucune dépendance ; tout module ouvre ses fichiers ici.
//  - Windows : fopen n'accepte que la page de code ANSI ; « Documents\Données » échouerait.
//    On convertit le chemin UTF-8 en UTF-16 et on passe par _wfopen.
//  - Positions : _fseeki64 / _ftelli64 sous Windows, fseeko / ftello ailleurs
//    (avec _FILE_OFFSET_BITS=64 : fichiers > 2 Go aussi sur armhf et i686).
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace bathycore::util {

// Ouvre `path` (UTF-8) avec le mode de fopen (« rb », « wb »…) ; nullptr en cas d'échec.
std::FILE* OpenUtf8(const std::string& path, const char* mode);

// Déplace la position (SEEK_SET, SEEK_CUR, SEEK_END) ; 0 si réussi, comme fseek.
int Seek64(std::FILE* f, int64_t offset, int whence);

// Position courante ; -1 en cas d'erreur, comme ftell.
int64_t Tell64(std::FILE* f);

}  // namespace bathycore::util
