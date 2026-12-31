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
#include <filesystem>
#include <fstream>
#include <string>

namespace bathycore::util {

// Ouvre `path` (UTF-8) avec le mode de fopen (« rb », « wb »…) ; nullptr en cas d'échec.
std::FILE* OpenUtf8(const std::string& path, const char* mode);

// Flux C++ sur un chemin UTF-8 (même conversion que OpenUtf8) ; `f.is_open()` dit si l'ouverture a réussi.
void OpenIn(std::ifstream& f, const std::string& path, std::ios::openmode mode = std::ios::in);
void OpenOut(std::ofstream& f, const std::string& path, std::ios::openmode mode = std::ios::out);

// Chemin std::filesystem depuis l'UTF-8 (std::filesystem::u8path ; peut lever une exception si `utf8` n'est
// pas de l'UTF-8 valide).
inline std::filesystem::path U8Path(const std::string& utf8) { return std::filesystem::u8path(utf8); }

// Taille en octets (64 bits) ; -1 si le fichier est introuvable.
int64_t FileSize(const std::string& path);

// Date de dernière modification (secondes depuis 1970 UTC) ; 0 si le fichier est introuvable.
int64_t FileMTime(const std::string& path);

// Efface un fichier ; sans effet ni erreur s'il n'existe pas.
void RemoveFile(const std::string& path);

// Lit tout le fichier `path` dans `out` (octets tels quels) ; false s'il est introuvable ou illisible.
bool ReadWholeFile(const std::string& path, std::string& out);

// Écrit `data` dans `path` sans jamais laisser un fichier à moitié écrit : écriture dans « <path>.tmp », écriture
// sur le support (fsync / _commit), puis remplacement de `path` d'un coup (rename / MoveFileExW). false et `err`
// (message du système) sinon ; l'ancien fichier reste alors intact.
bool WriteFileReplace(const std::string& path, const std::string& data, std::string& err);

// Fin d'une écriture par morceaux, même garantie : `f` (ouvert sur `tmp`) est écrit sur le support et fermé, puis `tmp`
// remplace `path` d'un coup. false et `err` sinon : `tmp` est effacé, l'ancien fichier reste intact. `f` est toujours fermé.
bool CommitFile(std::FILE* f, const std::string& tmp, const std::string& path, std::string& err);

// Déplace la position (SEEK_SET, SEEK_CUR, SEEK_END) ; 0 si réussi, comme fseek.
int Seek64(std::FILE* f, int64_t offset, int whence);

// Position courante ; -1 en cas d'erreur, comme ftell.
int64_t Tell64(std::FILE* f);

// Nom imposé à l'export de données simulées : « x.csv » → « x_SIMULATION.csv » (déjà en _SIMULATION : inchangé)
std::string SimulationName(const std::string& path);

}  // namespace bathycore::util
