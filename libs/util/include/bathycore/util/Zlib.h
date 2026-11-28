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

// Compression zlib (RFC 1950) et deflate brut (RFC 1951). Partie bathycore::util, sur miniz 3.1.2 (deps/).
// Une seule implémentation de inflate dans la chaîne : remplace le décodeur maison de PersonalDepth
// (pd::ZlibInflate) et ses appels directs à miniz (tuiles .pdb, netCDF, archives).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bathycore::util {

// Décompresse un flux zlib dans `out` ; `expected` sert de réservation (0 si inconnu).
// Contrôles : en-tête zlib (méthode 8, somme de l'en-tête, pas de dictionnaire), au moins 6 octets.
// checkAdler = true (défaut depuis v0.2.0) : l'adler32 qui suit les données deflate est vérifié (comme
// mz_uncompress) ; un fichier abîmé est refusé. checkAdler = false (option sans contrôle, comportement de
// l'ancien pd::ZlibInflate) : les 4 derniers octets sont pris pour l'adler32, non vérifié, et les données
// deflate doivent tenir avant eux.
// Ce qui suit la fin du flux est ignoré. false si le flux est invalide (out est alors vidé).
bool ZlibInflate(const uint8_t* src, size_t n, std::vector<uint8_t>& out, size_t expected = 0,
                 bool checkAdler = true);

// Décompresse un flux zlib de taille connue : true seulement si exactement dstLen octets sont produits et que
// l'adler32 est juste (équivaut à mz_uncompress suivi du contrôle de longueur).
bool ZlibUncompress(const uint8_t* src, size_t n, uint8_t* dst, size_t dstLen);

// Compresse en flux zlib, niveau 0 à 10 (1 : rapide, 6 : défaut, 9–10 : plus serré) ; false si erreur.
bool ZlibCompress(const uint8_t* src, size_t n, int level, std::vector<uint8_t>& out);

// Décompresse un flux deflate brut (sans en-tête, archives ZIP) ; `expected` : réservation.
bool RawInflate(const uint8_t* src, size_t n, std::vector<uint8_t>& out, size_t expected = 0);

// CRC-32 (ZIP, PNG) : crc = Crc32(0, data, n), puis Crc32(crc, suite, m)…
uint32_t Crc32(uint32_t crc, const void* data, size_t n);

}  // namespace bathycore::util
