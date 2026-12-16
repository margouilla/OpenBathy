// OpenBathy - essais : journaux XTF et EdgeTech JSF synthétiques (T19g)
// Copyright (C) 2026 Marcaurelio Franzetti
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

// Écriture de journaux XTF et JSF SIMULÉS (essais de libs/sonar et de la commande sonar de HydroBridge), d'après les
// champs relevés pour les lecteurs (docs/DECISIONS.md, T19g). Un ping (type `Ping`) donne : utcMs, lat, lon (degrés),
// headDeg, speedKn, tempC, altM (hauteur au-dessus du fond), rangeM (portée par bord) et les niveaux 8 bits de chaque
// bord du près au loin (port, stbd, même taille). Niveaux de 2 octets : amplitude 2^(v/16).

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

#include "sonar_synth.h"

namespace sonar_xtf_synth {

using sonar_synth::Append;

inline void Put16(std::vector<uint8_t>& h, size_t o, uint16_t v) { h[o] = (uint8_t)v; h[o + 1] = (uint8_t)(v >> 8); }
inline void Put32(std::vector<uint8_t>& h, size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) h[o + i] = (uint8_t)(v >> (8 * i)); }
inline void PutF(std::vector<uint8_t>& h, size_t o, float f) { uint32_t u; std::memcpy(&u, &f, 4); Put32(h, o, u); }
inline void PutD(std::vector<uint8_t>& h, size_t o, double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  Put32(h, o, (uint32_t)u);
  Put32(h, o + 4, (uint32_t)(u >> 32));
}
// Amplitude 16 bits dont le niveau (16·log2) vaut v
inline uint16_t Amp(uint8_t v) { return (uint16_t)std::lround(std::exp2(v / 16.0)); }

// Date civile d'un nombre de jours depuis le 1970-01-01 (algorithme de H. Hinnant, domaine public)
inline void CivilFromDays(int64_t z, int& y, int& m, int& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yoe + era * 400 + (m <= 2));
}

// ---- XTF
struct XtfOpt {
  int bytes = 1;          // 1 (format 8) ou 2 (format 3)
  int format = -1;        // SampleFormat ; -1 : selon bytes ; 0 : ancien
  int16_t weight = 0;     // facteur de poids (2^-N)
  bool more = true;       // seconde paire latérale (900 kHz, listée d'abord), sondeur de sédiments, notes
  uint16_t navUnits = 3;
};

// Voies : 0 bâbord 900 kHz, 1 tribord 900 kHz, 2 bâbord 455 kHz, 3 tribord 455 kHz, 4 sédiments 4 kHz (avec `more`)
template <class Ping>
std::vector<uint8_t> XtfBytes(const std::vector<Ping>& P, const XtfOpt& o) {
  const int kN = P.empty() ? 0 : (int)P.front().port.size();
  struct C { uint8_t type; float khz; int n; };
  std::vector<C> chans;
  if (o.more) chans.push_back(C{1, 900, kN / 2}), chans.push_back(C{2, 900, kN / 2});
  chans.push_back(C{1, 455, kN});
  chans.push_back(C{2, 455, kN});
  if (o.more) chans.push_back(C{0, 4, 300});
  std::vector<uint8_t> F(1024, 0);
  F[0] = 0x7B;
  F[1] = 1;
  std::memcpy(&F[2], "OBESSAI", 7);
  Put16(F, 164, o.navUnits);
  Put16(F, 166, (uint16_t)chans.size());
  const int fmt = o.format >= 0 ? o.format : (o.bytes == 1 ? 8 : 3);
  for (size_t c = 0; c < chans.size(); ++c) {
    const size_t b = 256 + 128 * c;
    F[b] = chans[c].type;
    Put16(F, b + 6, (uint16_t)o.bytes);
    Put32(F, b + 8, 1024);
    PutF(F, b + 32, chans[c].khz);
    F[b + 74] = (uint8_t)fmt;
  }
  for (size_t k = 0; k < P.size(); ++k) {
    const Ping& p = P[k];
    if (o.more) {  // paquet de notes (type 1) : sauté
      std::vector<uint8_t> n(256, 0);
      Put16(n, 0, 0xFACE);
      n[2] = 1;
      Put32(n, 10, 256);
      Append(F, n);
    }
    size_t size = 256;
    for (const auto& c : chans) size += 64 + (size_t)c.n * o.bytes;
    const size_t padded = (size + 63) / 64 * 64;
    std::vector<uint8_t> h(padded, 0);
    Put16(h, 0, 0xFACE);
    h[2] = 0;
    Put16(h, 4, (uint16_t)chans.size());
    Put32(h, 10, (uint32_t)padded);
    const int64_t msd = p.utcMs % 86400000;
    int y = 0, mo = 0, d = 0;
    CivilFromDays(p.utcMs / 86400000, y, mo, d);
    Put16(h, 14, (uint16_t)y);
    h[16] = (uint8_t)mo;
    h[17] = (uint8_t)d;
    h[18] = (uint8_t)(msd / 3600000);
    h[19] = (uint8_t)(msd / 60000 % 60);
    h[20] = (uint8_t)(msd / 1000 % 60);
    h[21] = (uint8_t)(msd % 1000 / 10);
    Put32(h, 28, (uint32_t)k);
    PutF(h, 64, (float)p.tempC);
    PutF(h, 120, (float)p.speedKn);
    PutD(h, 128, p.lat);  // navire = capteur (sonar sur la coque)
    PutD(h, 136, p.lon);
    PutF(h, 152, (float)p.speedKn);
    PutD(h, 160, p.lat);
    PutD(h, 168, p.lon);
    PutF(h, 196, (float)p.altM);
    PutF(h, 212, (float)p.headDeg);
    size_t q = 256;
    for (size_t c = 0; c < chans.size(); ++c) {
      Put16(h, q, (uint16_t)c);
      PutF(h, q + 4, (float)p.rangeM);
      PutF(h, q + 16, (float)(2 * p.rangeM / 1500));
      Put16(h, q + 26, (uint16_t)chans[c].khz);
      Put32(h, q + 42, (uint32_t)chans[c].n);
      Put16(h, q + 58, (uint16_t)o.weight);
      q += 64;
      for (int j = 0; j < chans[c].n; ++j) {
        uint8_t v;
        if (chans[c].n == kN && chans[c].type == 1) v = p.port[(size_t)(kN - 1 - j)];  // bâbord : du loin au centre
        else if (chans[c].n == kN && chans[c].type == 2) v = p.stbd[(size_t)j];
        else v = (uint8_t)(120 + (j + (int)k) % 60);  // autre paire, sédiments
        if (o.bytes == 1) {
          h[q + (size_t)j] = v;
        } else {
          Put16(h, q + 2 * (size_t)j, Amp(v));
        }
      }
      q += (size_t)chans[c].n * o.bytes;
    }
    Append(F, h);
  }
  return F;
}

// ---- JSF
struct JsfOpt {
  int16_t weight = 0;
  bool more = true;         // sous-système 21 (900 kHz), sédiments (0), messages auxiliaires
  int missingStbd = -1;     // ping sans tribord
  bool stbdFirst = false;   // tribord avant bâbord (pings impairs)
};

template <class Ping>
std::vector<uint8_t> JsfMessage(const Ping& p, int k, int sub, int chan, int n, uint32_t fHz,
                                const std::function<uint8_t(int)>& val, int16_t weight) {
  std::vector<uint8_t> m(16 + 240 + 2 * (size_t)n, 0);
  Put16(m, 0, 0x1601);
  m[2] = 0x13;
  Put16(m, 4, 80);
  m[6] = 2;
  m[7] = (uint8_t)sub;
  m[8] = (uint8_t)chan;
  Put32(m, 12, (uint32_t)(240 + 2 * n));
  const size_t b = 16;
  Put32(m, b + 0, (uint32_t)(p.utcMs / 1000));
  Put32(m, b + 8, (uint32_t)k);
  const uint32_t da = fHz / 10;  // daHz, 20 bits
  Put16(m, b + 16, (uint16_t)(((da >> 16) & 0xF) | (((da >> 16) & 0xF) << 4)));
  Put16(m, b + 28, 1);
  Put16(m, b + 30, (uint16_t)(1u | 2u | 4u | 8u | 64u | 256u | 16384u));
  Put16(m, b + 34, 0);
  Put32(m, b + 80, (uint32_t)(int32_t)std::lround(p.lon * 600000));
  Put32(m, b + 84, (uint32_t)(int32_t)std::lround(p.lat * 600000));
  Put16(m, b + 88, 2);
  Put16(m, b + 114, (uint16_t)n);
  Put32(m, b + 116, (uint32_t)std::lround(2 * p.rangeM / ((double)n * 1500) * 1e9));
  Put16(m, b + 126, (uint16_t)da);
  Put16(m, b + 128, (uint16_t)da);
  Put32(m, b + 144, (uint32_t)std::lround(p.altM * 1000));
  PutF(m, b + 148, 1500.f);
  PutF(m, b + 152, (float)fHz);
  Put16(m, b + 168, (uint16_t)weight);
  Put16(m, b + 172, (uint16_t)std::lround(p.headDeg * 100));
  Put16(m, b + 192, (uint16_t)std::lround(p.headDeg));
  Put16(m, b + 194, (uint16_t)std::lround(p.speedKn * 10));
  Put32(m, b + 200, (uint32_t)(p.utcMs % 86400000));
  Put16(m, b + 226, (uint16_t)std::lround(p.tempC * 10));
  for (int j = 0; j < n; ++j) {
    const uint8_t v = val(j);
    Put16(m, 256 + 2 * (size_t)j, v ? Amp(v) : 0);  // amplitude écrite ; le poids annoncé la multiplie par 2^-N
  }
  return m;
}

template <class Ping>
std::vector<uint8_t> JsfBytes(const std::vector<Ping>& P, const JsfOpt& o) {
  std::vector<uint8_t> F;
  for (size_t k = 0; k < P.size(); ++k) {
    const Ping& p = P[k];
    const int kN = (int)p.port.size();
    if (o.more) {  // message auxiliaire (2002, chaîne NMEA) : sauté
      std::vector<uint8_t> a(16 + 24, 0);
      Put16(a, 0, 0x1601);
      a[2] = 0x13;
      Put16(a, 4, 2002);
      Put32(a, 12, 24);
      std::memcpy(&a[16], "$GPGGA,ESSAI*00\r\n", 17);
      Append(F, a);
    }
    const auto port = JsfMessage(p, (int)k, 20, 0, kN, 455000, [&](int j) { return p.port[(size_t)j]; }, o.weight);
    const auto stbd = JsfMessage(p, (int)k, 20, 1, kN, 455000, [&](int j) { return p.stbd[(size_t)j]; }, o.weight);
    const bool hasStbd = (int)k != o.missingStbd;
    if (o.stbdFirst && (k & 1)) {
      if (hasStbd) Append(F, stbd);
      Append(F, port);
    } else {
      Append(F, port);
      if (hasStbd) Append(F, stbd);
    }
    if (o.more) {
      for (int c = 0; c < 2; ++c)
        Append(F, JsfMessage(p, (int)k, 21, c, kN / 2, 900000, [&](int j) { return (uint8_t)(120 + (j + (int)k) % 60); }, 0));
      Append(F, JsfMessage(p, (int)k, 0, 0, 300, 4000, [&](int j) { return (uint8_t)(110 + j % 90); }, 0));
    }
  }
  return F;
}

}  // namespace sonar_xtf_synth
