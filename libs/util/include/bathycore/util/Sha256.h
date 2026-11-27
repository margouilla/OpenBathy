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

// Empreinte SHA-256 (FIPS 180-4), pour contrôler les fichiers téléchargés. Partie bathycore::util.
// Reprise de PersonalDepth_pi (pd::Sha256), comportement inchangé.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace bathycore::util {

class Sha256 {
 public:
  Sha256() { reset(); }
  void reset();
  void update(const void* data, size_t n);
  std::string hex();  // termine le calcul : 64 caractères hexadécimaux minuscules

  static std::string OfString(const std::string& s);
  // Empreinte d'un fichier (chemin UTF-8) ; chaîne vide si illisible
  static std::string OfFile(const std::string& path);

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t used_ = 0;
  uint64_t len_ = 0;
};

}  // namespace bathycore::util
