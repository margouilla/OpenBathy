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

// Lecture et extraction des archives .zip et .7z (données externes : BathyElli du Shom en .7z, régions NOAA
// VDatum en .zip…). Partie bathycore::util ; reprise de PersonalDepth_pi (pd::ExtractArchive…), mêmes résultats.
//  - Zip : entrées stockées ou deflate (miniz), ZIP64 compris ; 7z : décodeur du SDK LZMA (LZMA, LZMA2, BCJ,
//    BCJ2, Delta).
//  - Lecture en flux par FileOpen (chemins UTF-8, positions 64 bits) : archives de plus de 4 Gio lues aussi en
//    32 bits. Une entrée zip est décompressée par morceaux ; un bloc 7z est décompressé en mémoire (limite :
//    la mémoire disponible pour un bloc solide).
//  - Noms des entrées nettoyés : jamais de chemin absolu ni de « .. » (rien n'est écrit hors de la destination).
//  - Messages d'erreur en français, passés par Tr() (Text.h).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bathycore::util {

struct ArchiveEntry {
  std::string name;  // chemin relatif dans l'archive, séparateur « / », nettoyé
  uint64_t size = 0;
  bool dir = false;
};

enum class ArchiveKind { None, Zip, SevenZip };

// Reconnaît une archive à sa signature (« PK\3\4 » ou « 7z\xBC\xAF\x27\x1C ») ; None si illisible.
ArchiveKind DetectArchive(const std::string& path);

// Liste les entrées dont le nom est accepté par SafeEntryName ; false et `err` en cas d'erreur.
bool ListArchive(const std::string& path, std::vector<ArchiveEntry>& out, std::string& err);

// Extrait les fichiers retenus par want(nom relatif) (tous si want est vide) dans destDir (créé au besoin).
// flatten : sans les sous-dossiers de l'archive (nom de fichier seul). written : chemins écrits (UTF-8).
// checkCrc = true (défaut) : CRC-32 de chaque entrée zip vérifié, entrée abîmée refusée ; false : option sans
// contrôle (comportement d'avant v0.2.0). Les archives 7z sont toujours contrôlées (SDK LZMA).
// En cas d'erreur, le fichier en cours n'est pas laissé à moitié écrit.
bool ExtractArchive(const std::string& path, const std::string& destDir,
                    const std::function<bool(const std::string&)>& want, bool flatten,
                    std::vector<std::string>& written, std::string& err, bool checkCrc = true);

// Nom d'entrée sûr (séparateurs « / », sans « . », « .. », lecteur ni caractère de contrôle) ; vide si refusé.
std::string SafeEntryName(const std::string& name);

}  // namespace bathycore::util
