// OpenBathy - HydroBridge : lecture minimale des phrases NMEA 0183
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

// Lecture d'une phrase NMEA 0183 telle qu'enregistrée dans le brut (de « $ » / « ! » jusqu'au « \n ») : adresse,
// champs, somme de contrôle ; heure UTC des phrases ZDA et RMC (repères GNSS de /hb/clock, note fichiers § 3).
// Aucune allocation pour les phrases qui ne sont pas des heures GNSS.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hb::decode {

struct NmeaSentence {
  std::string_view address;  // « GPZDA », « SDDPT », « PHBSIM »… (sans « $ »)
  std::vector<std::string_view> fields;  // champs après l'adresse
  bool hasChecksum = false;
  bool checksumOk = false;  // faux aussi si la somme manque
};

// Découpe une phrase ; false si ce n'est pas une phrase NMEA 0183 (début « $ » / « ! », adresse non vide).
// Les vues renvoient dans `data`, qui doit rester valable.
bool ParseNmea(std::string_view data, NmeaSentence& out);

// Somme de contrôle présente et juste
bool NmeaChecksumOk(std::string_view data);

// Heure UTC (ns depuis 1970) d'une phrase ZDA, ou RMC de statut « A » ; toute origine (GP, GN, GL, II…). Phrase
// à somme fausse ou absente, champs incomplets ou hors limites : false. Année de RMC sur deux chiffres : 1980–2079.
// `kind` reçoit l'adresse (ex. « GPZDA »).
bool NmeaGnssTime(std::string_view data, int64_t& utcNs, std::string* kind = nullptr);

}  // namespace hb::decode
