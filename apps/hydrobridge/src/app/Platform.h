// OpenBathy - HydroBridge : emplacements des fichiers et heure, selon le système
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

// Emplacements par défaut (A-VALIDER Q21) :
//  - configuration : Windows %APPDATA%\OpenBathy\HydroBridge ; Linux / Raspberry Pi ~/.config/hydrobridge
//    ($XDG_CONFIG_HOME s'il est donné) ; macOS ~/Library/Application Support/HydroBridge ;
//  - données : Windows et macOS Documents/HydroBridge ; Linux / Raspberry Pi ~/HydroBridge.
// Chemins rendus en UTF-8. Jamais le nom de la machine (A-VALIDER Q8).
#pragma once

#include <cstdint>
#include <string>

namespace hb::app {

std::string DefaultConfigDir();  // vide si introuvable (ni dossier personnel ni variable)
std::string DefaultDataDir();
// Heure UTC en µs depuis 1970
int64_t NowUtcUs();
// Nom du dossier d'une session : « 2026-11-30_1723_49ea4512 » (UTC, 8 premiers chiffres de l'identifiant)
std::string SessionDirName(int64_t utcUs, const std::string& sessionId);

}  // namespace hb::app
