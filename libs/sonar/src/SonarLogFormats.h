// OpenBathy - libs/sonar : en-tête interne des lecteurs de journaux sonar (Humminbird, Garmin RSD), T19f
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

// Lecture octet par octet (ordre des octets explicite), fichier lu par blocs (positions 64 bits, ouvert par
// util::OpenUtf8), états des lecteurs Humminbird et Garmin de SonarLog. Pas installé.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bathycore/sonar/SonarLog.h"

namespace bathycore::sonar {
namespace detail {

constexpr size_t kLogBlock = 8u << 20;  // lecture d'un journal à un fichier par blocs de 8 Mio (cartes SD)

inline uint16_t LeU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t LeU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
inline uint16_t BeU16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
inline uint32_t BeU32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}
inline int32_t AsI32(uint32_t u) {
  int32_t v;
  std::memcpy(&v, &u, 4);
  return v;
}
inline float AsF32(uint32_t u) {
  float v;
  std::memcpy(&v, &u, 4);
  return v;
}

// Fichier lu par blocs : At(pos, n) rend n octets contigus (n <= taille du bloc), nullptr au-delà de la fin
class BlockFile {
 public:
  explicit BlockFile(size_t block) : block_(block) {}
  ~BlockFile() { Close(); }
  BlockFile(const BlockFile&) = delete;
  BlockFile& operator=(const BlockFile&) = delete;
  bool Open(const std::string& path);
  void Close();
  long long Size() const { return size_; }
  // Octets [pos, pos + n) ; nullptr si hors du fichier ou illisibles ; valable jusqu'au prochain appel
  const uint8_t* At(long long pos, size_t n);

 private:
  std::FILE* f_ = nullptr;
  size_t block_;
  std::vector<uint8_t> buf_;
  long long base_ = -1, have_ = 0, size_ = 0;
};

// CRC-32 réfléchi (polynôme 0x04C11DB7) à reste initial nul et sans inversion finale, comme
// zlib.crc32(data, 0xFFFFFFFF) (Garmin .RSD, HydroSim)
uint32_t RsdCrc(const uint8_t* p, size_t n);

}  // namespace detail

// --- Humminbird : un .SON par faisceau
struct HumPing {
  long long pos = 0, data = 0;   // entête, échantillons
  uint32_t headLen = 0, n = 0;   // taille de l'entête, nombre d'échantillons
  bool hasRecord = false, truncated = false;
  uint32_t record = 0, timeMs = 0, depthDm = 0, freqHz = 0;
  int32_t east = 0, north = 0;
  uint16_t headQ = 0, headDeci = 0, speedQ = 0, speedDm = 0;  // qualité et cap (1/10 °), qualité et vitesse (dm/s)
  int beam = -1;
};

struct HumFile {
  explicit HumFile(size_t block) : bf(block) {}
  std::string path, name;  // name : nom du fichier (B002.SON)
  detail::BlockFile bf;
  int beam = -1;
  std::vector<uint8_t> idx;  // .IDX (temps ms, position ; gros-boutiens), vide si absent
  bool hasIdx = false;
  long long next = 0;       // position du prochain ping
  uint32_t count = 0;       // pings lus
  bool done = false, hasPeek = false;
  HumPing peek;
  LogEnd err = LogEnd::kNone;  // erreur trouvée au prochain ping
  std::string errDetail;
  long long idxMismatch = 0;
};

struct HumminbirdState {
  std::vector<std::unique_ptr<HumFile>> files;
  int port = -1, stbd = -1;            // fichiers du latéral (faisceaux 2 et 3)
  uint32_t datRecords = 0, datLengthMs = 0, lineSize = 0;
  int water = -1;
  std::map<uint16_t, uint32_t> counters;  // n° de trame par voie
  std::vector<std::string> openNotes;
  long long pings = 0, sideUnpaired = 0;
};

// --- Garmin RSD
struct RsdChannel {
  uint32_t f0 = 0, f1 = 0;   // fréquences de l'émission (Hz), 0 : inconnues
  bool mapped = false;
  uint16_t channel = 0;
};

struct RsdState {
  std::map<uint32_t, RsdChannel> chans;  // par identifiant de voie Garmin
  long long first = 0x5000;               // premier enregistrement
  std::map<uint16_t, uint32_t> counters;
  int twoD = 0;                           // voies 2D sans fréquence connue déjà rangées
};

}  // namespace bathycore::sonar
