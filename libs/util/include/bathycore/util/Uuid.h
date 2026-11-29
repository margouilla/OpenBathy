// OpenBathy - libs/util : identifiants uniques (UUID)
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

// UUID version 4 (RFC 9562, tiré au hasard) : sessions du brut, identifiant anonyme du poste, contacts…
// Partie bathycore::util. Texte : 36 caractères minuscules « xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx ».
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace bathycore::util {

struct Uuid {
  std::array<uint8_t, 16> bytes{};

  // Nouvel UUID v4 (aléa du système, mêlé à l'heure et à un compteur) ; sûr entre fils
  static Uuid Random();
  // Lecture du texte (majuscules acceptées) ; false si mal formé
  static bool Parse(const std::string& s, Uuid& out);
  std::string str() const;
  bool isNil() const;
  bool operator==(const Uuid& o) const { return bytes == o.bytes; }
  bool operator!=(const Uuid& o) const { return bytes != o.bytes; }
};

}  // namespace bathycore::util
