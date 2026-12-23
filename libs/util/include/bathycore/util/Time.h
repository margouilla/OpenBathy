// OpenBathy - libs/util : heures UTC (µs depuis 1970) écrites et lues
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

// Calendrier grégorien proleptique calculé ici : ni fuseau, ni locale, ni limite de la bibliothèque C.
#pragma once

#include <cstdint>
#include <string>

namespace bathycore::util {

// Champs d'une heure UTC
struct UtcFields {
  int year = 1970;
  unsigned month = 1, day = 1;
  int hour = 0, minute = 0, second = 0;
  int64_t micros = 0;
};
UtcFields SplitUtc(int64_t us);

// « 2026-11-30T18:28:31.250000Z » ; `decimals` : 0 à 6 chiffres après la seconde (coupés, jamais arrondis)
std::string IsoUtc(int64_t us, int decimals = 6);
// « 20261130T182831 » (noms de fichiers)
std::string CompactUtc(int64_t us);
// « 2026-11-30 », « 2026-11-30T18:28 », « 2026-11-30 18:28:31.25Z » : heure UTC ; false sinon (autre fuseau compris)
bool ParseIsoUtc(const std::string& text, int64_t& us);

}  // namespace bathycore::util
