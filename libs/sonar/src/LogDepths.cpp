// OpenBathy - libs/sonar : profondeurs d'un journal sonar Lowrance / Simrad / B&G (.sl2, .sl3)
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

// Repris à l'identique de BathyView core/Tracks.cpp (T14a) : espace de noms, traduction (util::Tr) et taille
// du fichier (util::FileSize) seulement.
#include "bathycore/sonar/LogDepths.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;

// ---------------------------------------------------- journaux sonar SL2 / SL3
// Entête de fichier : format (2 = SL2, 3 = SL3), version, taille de bloc (u16).
// Trames : entête fixe puis image sonar ; champs petit-boutistes.
//                         SL2   SL3
//   position de la trame    0     0   (u32, contrôle)
//   taille de la trame     28     8   (u16)
//   canal                  32    12   (u16 : 0 primaire, 1 secondaire, 2 DownScan…)
//   date (1re trame)       60    40   (u32, secondes UTC ; ensuite : ms)
//   profondeur             64    48   (f32, pieds ; 0 : fond non trouvé)
//   Est, Nord              108   92   (i32, Mercator sphérique Lowrance, m)
//   heure relative         140  124   (i32, ms depuis l'ouverture)
namespace {
struct SlLayout {
  int size, chan, date, depth, east, time, header;
};
constexpr SlLayout kSl2{28, 32, 60, 64, 108, 140, 144};
constexpr SlLayout kSl3{8, 12, 40, 48, 92, 124, 128};
constexpr double kLowranceR = 6356752.3142;  // rayon polaire WGS84 (Mercator Lowrance)

template <class T>
T Get(const uint8_t* p, int off) {
  T v;
  std::memcpy(&v, p + off, sizeof v);
  return v;
}

struct RawPing {
  int32_t e, n;
  float depthFt;
  int32_t ms;
};
}  // namespace

bool ReadSonarLogSamples(const std::string& path, std::vector<TrackSample>& out, TrackInfo& info,
                         std::string& err, const ProgressFn& progress,
                         const std::atomic<bool>* cancel) {
  info = TrackInfo();
  FILE* f = util::OpenUtf8(path, "rb");
  if (!f) { err = Tr("Impossible d'ouvrir ") + path; return false; }
  const long long total = (long long)util::FileSize(path);
  uint8_t fh[8];
  if (std::fread(fh, 1, 8, f) != 8 || (Get<uint16_t>(fh, 0) != 2 && Get<uint16_t>(fh, 0) != 3)) {
    std::fclose(f);
    err = Tr("Journal sonar non reconnu (formats SL2 et SL3)");
    return false;
  }
  const bool sl3 = Get<uint16_t>(fh, 0) == 3;
  const SlLayout L = sl3 ? kSl3 : kSl2;
  info.kind = sl3 ? "SL3" : "SL2";
  // lecture séquentielle par grands blocs (cartes SD : pas de petits accès)
  const size_t BUF = 8u << 20;
  std::vector<uint8_t> buf(BUF);
  long long base = 8, have = 0;  // buf[0..have) = fichier[base..base+have)
  auto window = [&](long long pos, size_t need) -> const uint8_t* {
    if (pos < base || pos + (long long)need > base + have) {
      util::Seek64(f, pos, SEEK_SET);
      base = pos;
      have = (long long)std::fread(buf.data(), 1, BUF, f);
      if (have < (long long)need) return nullptr;
    }
    return buf.data() + (pos - base);
  };
  std::map<int, std::vector<RawPing>> byChan;  // canaux candidats
  long long t0 = 0;
  long long pos = 8, frames = 0;
  bool stop = false;
  while (pos + L.header <= total) {
    const uint8_t* h = window(pos, (size_t)L.header);
    if (!h) break;
    if (Get<uint32_t>(h, 0) != (uint32_t)pos) break;  // fin tronquée ou format inattendu
    const uint16_t size = Get<uint16_t>(h, L.size);
    if (size < L.header) break;
    const int ch = Get<uint16_t>(h, L.chan);
    if (frames == 0) t0 = Get<uint32_t>(h, L.date);
    ++frames;
    if (ch == 0 || ch == 1 || ch == 2) {
      RawPing r{Get<int32_t>(h, L.east), Get<int32_t>(h, L.east + 4), Get<float>(h, L.depth),
                Get<int32_t>(h, L.time)};
      byChan[ch].push_back(r);
    }
    pos += size;
    if ((frames & 4095) == 0) {
      if (progress && total > 0) progress((float)pos / (float)total);
      if (cancel && *cancel) { stop = true; break; }
    }
  }
  std::fclose(f);
  info.records = frames;
  if (stop) { err = "Annulé"; return false; }
  if (!frames) { err = Tr("Journal sonar non reconnu (formats SL2 et SL3)"); return false; }
  const std::vector<RawPing>* pings = nullptr;
  for (int ch : {0, 2, 1}) {
    auto it = byChan.find(ch);
    if (it != byChan.end() && !it->second.empty()) { pings = &it->second; info.channel = ch; break; }
  }
  if (!pings) { err = Tr("Journal sonar sans canal de profondeur (primaire, DownScan, secondaire)"); return false; }
  info.pings = (long long)pings->size();
  // pings d'une même position GPS (récepteur à 1–10 Hz, sondeur à 10–20 Hz) :
  // médiane des profondeurs valides, heure du milieu
  std::vector<float> d;
  const auto& P = *pings;
  for (size_t i = 0; i < P.size();) {
    size_t j = i;
    d.clear();
    while (j < P.size() && P[j].e == P[i].e && P[j].n == P[i].n) {
      const float v = P[j].depthFt;
      if (std::isfinite(v) && v > 0.f && v < 40000.f) d.push_back(v);
      else ++info.noDepth;
      ++j;
    }
    if (!d.empty() && !(P[i].e == 0 && P[i].n == 0)) {
      std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
      TrackSample t;
      t.lon = P[i].e / kLowranceR * 180.0 / M_PI;
      t.lat = (2.0 * std::atan(std::exp(P[i].n / kLowranceR)) - M_PI / 2) * 180.0 / M_PI;
      t.depth = (float)(d[d.size() / 2] * 0.3048);
      t.hasT = t0 > 0;
      t.t = t.hasT ? t0 + (long long)std::llround(P[(i + j - 1) / 2].ms / 1000.0) : 0;
      out.push_back(t);
    }
    i = j;
  }
  return true;
}

}  // namespace bathycore::sonar
