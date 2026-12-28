// OpenBathy - essais de libs/sonar : journaux .sl2 / .sl3 synthétiques et empreintes des résultats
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

// Journaux sonar SIMULÉS écrits par les essais (repris tels quels des essais de BathyView, T14a) ; servent à
// tests/libs/test_sonar.cpp et à tests/bathyview/test_core.cpp (versement dans la base d'imagerie).
// Les empreintes (SHA-256) portent sur les octets des résultats, écrits en petit-boutien.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Sha256.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace sonar_synth {

constexpr double kLowranceR = 6356752.3142;
constexpr double kDegM = 111194.92664;

// trame ajoutée au journal (resize + memcpy : GCC 12 signale à tort un débordement sur vector::insert)
inline void Append(std::vector<uint8_t>& F, const std::vector<uint8_t>& h) {
  const size_t o = F.size();
  F.resize(o + h.size());
  std::memcpy(F.data() + o, h.data(), h.size());
}

inline bool WriteAll(const std::string& path, const std::vector<uint8_t>& F) {
  FILE* o = bathycore::util::OpenUtf8(path, "wb");
  if (!o) return false;
  const bool ok = std::fwrite(F.data(), 1, F.size(), o) == F.size();
  return std::fclose(o) == 0 && ok;
}

// Sonar latéral SL3 (canal 5) : bateau vers le nord à 1 m/s, GPS à 1 Hz, pings à 10 Hz, 10 m d'eau, portée
// ±40 m ; fond 60 jusqu'à 30 m au sol, bruit (5) au-delà ; cible brillante à tribord, 20 m au sol, 100 m après
// le départ ; un parasite sur un seul ping à bâbord.
struct SideScanTrack {
  double lon0 = -4.5, lat0 = 48.3, depth = 10, range = 40;
  int n = 400, pings = 2000;
};

inline bool WriteSideScanTrack(const std::string& f, const SideScanTrack& s = SideScanTrack()) {
  const double R = kLowranceR;
  const int n = s.n;
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {3, 1, 3200, 0};
  std::memcpy(F.data(), hdr, 8);
  uint32_t idx = 0;
  for (int k = 0; k < s.pings; ++k) {
    const int gps = k / 10;  // position du dernier point GPS (1 Hz)
    const double lat = s.lat0 + gps * 1.0 / kDegM;
    std::vector<uint8_t> h(168 + 2 * n, 0);
    const uint32_t pos = (uint32_t)F.size();
    const uint16_t size = (uint16_t)h.size(), ch = 5, pk = (uint16_t)(2 * n);
    const float up = (float)(-s.range / 0.3048), lo = (float)(s.range / 0.3048), ft = (float)(s.depth / 0.3048);
    const int32_t e = (int32_t)std::lround(s.lon0 * M_PI / 180 * R);
    const int32_t nn = (int32_t)std::lround(R * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
    const int32_t ms = k * 100;
    const float cog = 0.f;
    std::memcpy(&h[0], &pos, 4); std::memcpy(&h[8], &size, 2); std::memcpy(&h[12], &ch, 2);
    std::memcpy(&h[16], &idx, 4); std::memcpy(&h[20], &up, 4); std::memcpy(&h[24], &lo, 4);
    std::memcpy(&h[44], &pk, 2); std::memcpy(&h[48], &ft, 4); std::memcpy(&h[92], &e, 4);
    std::memcpy(&h[96], &nn, 4); std::memcpy(&h[104], &cog, 4); std::memcpy(&h[124], &ms, 4);
    ++idx;
    const double along = k * 0.1;
    for (int side = 0; side < 2; ++side)
      for (int j = 0; j < n; ++j) {
        const double r = (j + 0.5) * s.range / n;
        const double g = r > s.depth ? std::sqrt(r * r - s.depth * s.depth) : -1;
        int v = 20;  // colonne d'eau
        if (g >= 0) v = g < 30 ? 55 + (int)((j * 7 + k * 13) % 11) : 4 + (j + k) % 3;
        if (side == 1 && std::fabs(g - 20) < 1.0 && std::fabs(along - 100) < 1.5) v = 250;
        if (side == 0 && k == 500 && j > 150 && j < 170) v = 255;  // parasite
        h[168 + (side == 0 ? n - 1 - j : n + j)] = (uint8_t)v;
      }
    Append(F, h);
  }
  return WriteAll(f, F);
}

// Sonar latéral en allers-retours (4 lignes nord / sud, 20 m d'écart) ; la sonde est offF m vers l'avant et
// offS m vers tribord de l'antenne ; fond texturé (Field)
struct SideScanLines {
  double lon0 = -4.5, lat0 = 48.3, depth = 8, range = 40;
  double offF = -3, offS = 1;
  int n = 400;
};

inline double Field(double x, double y) {  // bruit de valeurs, mailles de 1,5 m
  auto hash = [](int a, int b) {
    uint32_t h = (uint32_t)a * 73856093u ^ (uint32_t)b * 19349663u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return (h & 0xffff) / 65535.0;
  };
  const double u = x / 1.5, v = y / 1.5;
  const int i = (int)std::floor(u), j = (int)std::floor(v);
  const double a = u - i, b = v - j;
  const double h = hash(i, j) * (1 - a) * (1 - b) + hash(i + 1, j) * a * (1 - b) +
                   hash(i, j + 1) * (1 - a) * b + hash(i + 1, j + 1) * a * b;
  return 40 + 80 * h;
}

inline bool WriteSideScanLines(const std::string& f, const SideScanLines& s = SideScanLines()) {
  const double R = kLowranceR, kx = kDegM * std::cos(s.lat0 * M_PI / 180), ky = kDegM;
  const int n = s.n;
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {3, 1, 3200, 0};
  std::memcpy(F.data(), hdr, 8);
  uint32_t idx = 0;
  int ms = 0;
  for (int line = 0; line < 4; ++line) {
    const bool north = line % 2 == 0;
    const double lx = line * 20.0;  // abscisse de la ligne (m, est)
    const double hdg = north ? 0 : M_PI;
    const double fx = std::sin(hdg), fy = std::cos(hdg), sx = std::cos(hdg), sy = -std::sin(hdg);
    for (int k = 0; k < 1500; ++k, ms += 100) {
      // sonde : x = lx, y le long de la ligne ; antenne = sonde − décalage
      const double ty = north ? k * 0.1 : 150 - k * 0.1;
      const int kg = (k / 10) * 10;  // dernier point GPS (1 Hz)
      const double gy = (north ? kg * 0.1 : 150 - kg * 0.1);
      const double ax = lx - s.offF * fx - s.offS * sx, ay = gy - s.offF * fy - s.offS * sy;
      const double lat = s.lat0 + ay / ky, lon = s.lon0 + ax / kx;
      std::vector<uint8_t> h(168 + 2 * n, 0);
      const uint32_t pos = (uint32_t)F.size();
      const uint16_t size = (uint16_t)h.size(), ch = 5, pk = (uint16_t)(2 * n);
      const float up = (float)(-s.range / 0.3048), lo = (float)(s.range / 0.3048), ft = (float)(s.depth / 0.3048);
      const int32_t e = (int32_t)std::lround(lon * M_PI / 180 * R);
      const int32_t nn = (int32_t)std::lround(R * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
      const float cog = (float)hdg;
      std::memcpy(&h[0], &pos, 4); std::memcpy(&h[8], &size, 2); std::memcpy(&h[12], &ch, 2);
      std::memcpy(&h[16], &idx, 4); std::memcpy(&h[20], &up, 4); std::memcpy(&h[24], &lo, 4);
      std::memcpy(&h[44], &pk, 2); std::memcpy(&h[48], &ft, 4); std::memcpy(&h[92], &e, 4);
      std::memcpy(&h[96], &nn, 4); std::memcpy(&h[104], &cog, 4); std::memcpy(&h[124], &ms, 4);
      ++idx;
      for (int side = 0; side < 2; ++side)
        for (int j = 0; j < n; ++j) {
          const double r = (j + 0.5) * s.range / n;
          int v = 15;
          if (r > s.depth) {
            const double g = std::sqrt(r * r - s.depth * s.depth), sg = side == 0 ? -1 : 1;
            v = g < 30 ? (int)Field(lx + sg * g * sx, ty + sg * g * sy) : 4;
          }
          h[168 + (side == 0 ? n - 1 - j : n + j)] = (uint8_t)v;
        }
      Append(F, h);
    }
    ms += 20000;  // demi-tour
  }
  return WriteAll(f, F);
}

// SL2 : 2 positions, 3 pings primaires sur la première (médiane), 1 secondaire, un fond non trouvé
inline bool WriteSl2Depths(const std::string& path) {
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {2, 2, 3200, 1};
  std::memcpy(F.data(), hdr, 8);
  const double R = kLowranceR;
  auto frame = [&](int ch, float ft, double lon, double lat, int ms, uint32_t date) {
    std::vector<uint8_t> h(144 + 16, 0);
    const uint32_t pos = (uint32_t)F.size();
    const uint16_t size = (uint16_t)h.size(), c = (uint16_t)ch;
    const int32_t e = (int32_t)std::lround(lon * M_PI / 180 * R);
    const int32_t n = (int32_t)std::lround(R * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
    std::memcpy(&h[0], &pos, 4); std::memcpy(&h[28], &size, 2); std::memcpy(&h[32], &c, 2);
    std::memcpy(&h[60], &date, 4); std::memcpy(&h[64], &ft, 4);
    std::memcpy(&h[108], &e, 4); std::memcpy(&h[112], &n, 4); std::memcpy(&h[140], &ms, 4);
    Append(F, h);
  };
  frame(0, 10.f, 31.7, 61.37, 0, 1620821817u);
  frame(1, 99.f, 31.7, 61.37, 0, 0);
  frame(0, 30.f, 31.7, 61.37, 100, 100);
  frame(0, 20.f, 31.7, 61.37, 200, 200);
  frame(0, 0.f, 31.701, 61.371, 1500, 1500);  // fond non trouvé
  frame(0, 40.f, 31.701, 61.371, 1600, 1600);
  return WriteAll(path, F);
}

// Levé en lignes SL2 SIMULÉ : `lines` routes est-ouest de `lengthM` m, espacées de `gapM` m, une sonde primaire tous les
// `stepM` m, fond en pente douce, routes un peu sinueuses (± 4 m) ; positions au mètre de Mercator, comme Lowrance
inline bool WriteSl2Lines(const std::string& path, int lines = 12, double lengthM = 300, double gapM = 15,
                          double stepM = 0.5) {
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {2, 0, 3200, 0};
  std::memcpy(F.data(), hdr, 8);
  const double lat0 = 48.38, lon0 = -4.49, mLon = kDegM * std::cos(lat0 * M_PI / 180);
  const int perLine = (int)(lengthM / stepM);
  int32_t ms = 0;
  uint32_t idx = 0;
  for (int l = 0; l < lines; ++l)
    for (int i = 0; i < perLine; ++i, ++idx, ms += 250) {
      const double x = (l % 2 ? perLine - 1 - i : i) * stepM, y = l * gapM + 4 * std::sin(x / 25 + l);
      const double lon = lon0 + x / mLon, lat = lat0 + y / kDegM;
      std::vector<uint8_t> h(144 + 16, 0);
      const uint32_t pos = (uint32_t)F.size(), date = 1795687200u;
      const uint16_t size = (uint16_t)h.size(), c = 0;
      const float ft = (float)((10 + 0.01 * x + 0.02 * y) / 0.3048);
      const int32_t e = (int32_t)std::lround(lon * M_PI / 180 * kLowranceR);
      const int32_t n = (int32_t)std::lround(kLowranceR * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
      std::memcpy(&h[0], &pos, 4); std::memcpy(&h[28], &size, 2); std::memcpy(&h[32], &c, 2);
      std::memcpy(&h[36], &idx, 4); std::memcpy(&h[60], &date, 4); std::memcpy(&h[64], &ft, 4);
      std::memcpy(&h[108], &e, 4); std::memcpy(&h[112], &n, 4); std::memcpy(&h[140], &ms, 4);
      Append(F, h);
    }
  return WriteAll(path, F);
}

// ---- attributs de fond (T14f) : écho de fond synthétique (modèle propre aux essais, pas celui de HydroSim)
// a(r) = bruit + niveau × exp(−(r − d) / τ) après le fond d, + 0,22 × niveau × exp(−(r − 2d) / 1,5 τ) après 2d, le tout
// × gain(d) = (d / 10)^(pente / 20) (pente en dB par décade de profondeur, comme un écran sans correction exacte de la
// perte par divergence) × chatoiement uniforme (0,9 à 1,1), écrêté à 255.
struct EchoPing {
  double depthM = 10;     // portée du fond (début de l'écho, m)
  double level = 0.6;     // niveau du 1er écho (fraction de la pleine échelle)
  double tauM = 1.0;      // décroissance du 1er écho (m)
  double slopeDb = 0;     // gain selon la profondeur (dB par décade)
  double rangeM = 0;      // échelle de l'image (0 : comme HydroSim, profondeur × 1,4 arrondie aux 10 pieds, ≥ 6 m)
  int n = 1024;           // échantillons
};

inline double AutoRangeM(double d) {
  const double ft = std::max(6.0 / 0.3048, d * 1.4 / 0.3048);
  return std::ceil(ft / 10.0) * 10.0 * 0.3048;
}

// Générateur fixe (essais reproductibles sur toutes les plateformes)
struct Lcg {
  uint64_t s = 12345;
  double next() {
    s = s * 6364136223846793005ULL + 1442695040888963407ULL;
    return double((s >> 11) & ((1ULL << 53) - 1)) / double(1ULL << 53);
  }
};

inline std::vector<uint8_t> EchoSamples(const EchoPing& p, Lcg& g) {
  const double range = p.rangeM > 0 ? p.rangeM : AutoRangeM(p.depthM);
  const double dr = range / p.n, gain = std::pow(p.depthM / 10.0, p.slopeDb / 20.0);
  std::vector<uint8_t> v(static_cast<size_t>(p.n));
  for (int i = 0; i < p.n; ++i) {
    const double r = (i + 0.5) * dr;
    double a = 0.04;
    if (r >= p.depthM) a += gain * p.level * std::exp(-(r - p.depthM) / p.tauM);
    if (r >= 2 * p.depthM) a += gain * 0.22 * p.level * std::exp(-(r - 2 * p.depthM) / (1.5 * p.tauM));
    a *= 0.9 + 0.2 * g.next();
    v[static_cast<size_t>(i)] = static_cast<uint8_t>(std::min(255.0, std::floor(255.0 * a)));
  }
  return v;
}

// SL2 de pings primaires (voie 0, 200 kHz) et DownScan (voie 2, 455 kHz) : un ping de chaque voie toutes les
// 0,3 s, bateau vers l'est à 2 m/s ; profondeur de l'appareil = depthM (+ `depthBiasM` : appareil en désaccord)
inline bool WriteSl2Bottom(const std::string& path, const std::vector<EchoPing>& pings, double depthBiasM = 0) {
  std::vector<uint8_t> F(8, 0);
  const uint16_t hdr[4] = {2, 0, 3200, 0};
  std::memcpy(F.data(), hdr, 8);
  Lcg g;
  const double lat = 48.38, lon0 = -4.49;
  uint32_t idx[3] = {0, 0, 0};
  for (size_t k = 0; k < pings.size(); ++k) {
    for (int ch : {0, 2}) {
      EchoPing p = pings[k];
      if (ch == 2) p.n = 700;
      const std::vector<uint8_t> smp = EchoSamples(p, g);
      std::vector<uint8_t> h(144, 0);
      const uint32_t pos = (uint32_t)F.size();
      const uint16_t size = (uint16_t)(h.size() + smp.size()), c = (uint16_t)ch, ns = (uint16_t)smp.size();
      const float up = 0.f, lo = (float)((p.rangeM > 0 ? p.rangeM : AutoRangeM(p.depthM)) / 0.3048);
      const float ft = (float)((p.depthM + depthBiasM) / 0.3048);
      const uint8_t fc = ch == 0 ? 0 : 3;  // 200 kHz, 455 kHz
      const uint32_t date = 1795687200u;
      const int32_t ms = (int32_t)(k * 300);
      const double lon = lon0 + 2.0 * 0.3 * double(k) / (kDegM * std::cos(lat * M_PI / 180));
      const int32_t e = (int32_t)std::lround(lon * M_PI / 180 * kLowranceR);
      const int32_t n = (int32_t)std::lround(kLowranceR * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
      const uint16_t flags = 0x0010;
      std::memcpy(&h[0], &pos, 4); std::memcpy(&h[28], &size, 2); std::memcpy(&h[32], &c, 2);
      std::memcpy(&h[34], &ns, 2); std::memcpy(&h[36], &idx[ch], 4); std::memcpy(&h[40], &up, 4);
      std::memcpy(&h[44], &lo, 4); h[53] = fc; std::memcpy(&h[60], &date, 4); std::memcpy(&h[64], &ft, 4);
      std::memcpy(&h[108], &e, 4); std::memcpy(&h[112], &n, 4); std::memcpy(&h[132], &flags, 2);
      std::memcpy(&h[140], &ms, 4);
      ++idx[ch];
      Append(F, h);
      Append(F, smp);
    }
  }
  return WriteAll(path, F);
}

// ---- empreintes (octets petit-boutiens, ordre fixé)
class Print {
 public:
  void u64(uint64_t v) {
    uint8_t b[8];
    for (int i = 0; i < 8; ++i) b[i] = (uint8_t)(v >> (8 * i));
    h_.update(b, 8);
  }
  void u32(uint32_t v) {
    uint8_t b[4];
    for (int i = 0; i < 4; ++i) b[i] = (uint8_t)(v >> (8 * i));
    h_.update(b, 4);
  }
  void u16(uint16_t v) {
    const uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    h_.update(b, 2);
  }
  void f32(float v) { uint32_t u; std::memcpy(&u, &v, 4); u32(u); }
  void f64(double v) { uint64_t u; std::memcpy(&u, &v, 8); u64(u); }
  void str(const std::string& s) { u64(s.size()); h_.update(s.data(), s.size()); }
  std::string hex() { return h_.hex(); }

 private:
  bathycore::util::Sha256 h_;
};

// Mosaïque entière : origine, pas, blocs dans l'ordre des clés, sommes et poids de chaque pixel
template <class Mosaic>
std::string MosaicPrint(const Mosaic& m) {
  Print p;
  p.f64(m.lon0); p.f64(m.lat0); p.f64(m.pixel);
  std::vector<int64_t> keys;
  for (const auto& kv : m.blocks) keys.push_back(kv.first);
  std::sort(keys.begin(), keys.end());
  for (int64_t k : keys) {
    const auto& b = m.blocks.at(k);
    p.u64((uint64_t)k);
    for (size_t i = 0; i < b.w.size(); ++i) { p.f32(b.sum[i]); p.u16(b.w[i]); }
  }
  return p.hex();
}

// Résumé du calcul (SideScanInfo)
template <class Info>
std::string InfoPrint(const Info& i) {
  Print p;
  p.str(i.kind);
  p.u64((uint64_t)i.frames); p.u64((uint64_t)i.pings); p.u64((uint64_t)i.used); p.u64((uint64_t)i.picked);
  p.f64(i.offsetFwd); p.f64(i.offsetStbd); p.u32(i.offsetAuto ? 1 : 0); p.f64(i.offsetScore);
  p.f64(i.rangeM); p.f64(i.pixel); p.u32(i.pixelWidened ? 1 : 0); p.f64(i.lengthKm);
  p.f64(i.lo); p.f64(i.hi); p.u64((uint64_t)i.pixels);
  p.f64(i.lonMin); p.f64(i.lonMax); p.f64(i.latMin); p.f64(i.latMax);
  return p.hex();
}

}  // namespace sonar_synth
