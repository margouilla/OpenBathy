// OpenBathy - essais : journal .sl3 SIMULÉ avec sondes 3D (T21)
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

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "sonar_synth.h"

namespace sonar_swath_synth {

constexpr double kFt = 0.3048;

inline void PutU32(std::vector<uint8_t>& v, size_t o, uint32_t x) {
  for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (8 * i));
}
inline void PutF32(std::vector<uint8_t>& v, size_t o, float x) {
  uint32_t u;
  std::memcpy(&u, &x, 4);
  PutU32(v, o, u);
}

struct Synth {  // SIMULÉ
  int version = 1;
  double lon0 = -4.5, lat0 = 48.3;
  double sounder = 10, swath = 9.5;  // profondeur de l'entête et sondes 3D (m) : écart à caler de 0,5 m
  double slope = 0;                  // z += slope · x (x positif vers tribord)
  int starboard = 60, port = 40;     // sondes par bord, tous les pieds
  bool badTime = false;
};

// Corps d'une trame 3D : bloc 1 (tribord), bloc 2 (bâbord), bloc 3 et bourrage quelconques
inline std::vector<uint8_t> Body(const Synth& s) {
  const size_t used = 76 + 8 * ((size_t)s.starboard + (size_t)s.port);
  std::vector<uint8_t> b(used + 10 + 2, 0);
  for (size_t i = used; i < b.size(); ++i) b[i] = 0xAB;
  PutU32(b, 0, 76);
  PutU32(b, 4, 8 * (uint32_t)s.starboard);
  PutU32(b, 8, 8 * (uint32_t)s.port);
  PutU32(b, 12, 10);
  size_t o = 76;
  for (int side = 0; side < 2; ++side)
    for (int i = 0; i < (side ? s.port : s.starboard); ++i, o += 8) {
      const double x = i * kFt;
      PutF32(b, o, (float)i);
      PutF32(b, o + 4, (float)((s.swath + s.slope * (side ? -x : x)) / kFt));
    }
  return b;
}

// Bateau vers le nord à 1 m/s, 60 s, GPS à 1 Hz ; voies 5 (latéral) et 9 (3D) à 5 Hz
inline bool Write(const std::string& path, const Synth& s) {
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {3, (uint16_t)s.version, 3200, 0};
  std::memcpy(F.data(), hdr, 8);
  const std::vector<uint8_t> body = Body(s);
  for (int k = 0; k < 300; ++k)
    for (int ch : {5, 9}) {
      std::vector<uint8_t> h(168 + (ch == 5 ? 40 : body.size()), 20);
      std::memset(h.data(), 0, 168);
      const double lat = s.lat0 + (k / 5) / sonar_synth::kDegM;
      const uint16_t size = (uint16_t)h.size(), c = (uint16_t)ch, pk = ch == 5 ? 40 : 60000;  // voie 9 : champ faux
      const float up = (float)(-20 / kFt), lo = (float)(20 / kFt), ft = (float)(s.sounder / kFt);
      const int32_t e = (int32_t)std::lround(s.lon0 * M_PI / 180 * sonar_synth::kLowranceR);
      const int32_t n =
          (int32_t)std::lround(sonar_synth::kLowranceR * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
      const int32_t ms = s.badTime && k == 0 && ch == 9 ? 45000 : k * 200;
      const uint32_t date = 1700000000;
      PutU32(h, 0, (uint32_t)F.size());
      std::memcpy(&h[8], &size, 2); std::memcpy(&h[12], &c, 2);
      std::memcpy(&h[20], &up, 4); std::memcpy(&h[24], &lo, 4); std::memcpy(&h[40], &date, 4);
      std::memcpy(&h[44], &pk, 2); std::memcpy(&h[48], &ft, 4); std::memcpy(&h[92], &e, 4);
      std::memcpy(&h[96], &n, 4); std::memcpy(&h[124], &ms, 4);
      if (ch == 9) std::memcpy(&h[168], body.data(), body.size());
      sonar_synth::Append(F, h);
    }
  return sonar_synth::WriteAll(path, F);
}

}  // namespace sonar_swath_synth
