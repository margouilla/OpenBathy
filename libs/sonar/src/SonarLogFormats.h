// OpenBathy - libs/sonar : en-tête interne des lecteurs de journaux sonar (Humminbird, Garmin RSD, T19f ; XTF, JSF,
// T19g)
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
#include <deque>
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

inline int16_t AsI16(uint16_t u) {
  int16_t v;
  std::memcpy(&v, &u, 2);
  return v;
}
inline double AsF64(uint64_t u) {
  double v;
  std::memcpy(&v, &u, 8);
  return v;
}
inline uint64_t LeU64(const uint8_t* p) { return static_cast<uint64_t>(LeU32(p)) | (static_cast<uint64_t>(LeU32(p + 4)) << 32); }

// --- XTF, JSF (T19g) : échantillons ramenés à 8 bits
// Codage d'un échantillon brut
enum class SampleKind : uint8_t {
  kU8,         // 1 octet, rendu tel quel (XTF « 1-byte integer »)
  kU16,        // 2 octets non signés (XTF ; JSF enveloppe, format 0)
  kU32,        // 4 octets non signés (XTF)
  kF32,        // flottant IEEE de 4 octets (XTF)
  kIbm32,      // flottant IBM de 4 octets (XTF)
  kI16Abs,     // 2 octets signés, valeur absolue (JSF brut avant filtre adapté, format 2)
  kI16Complex, // 2 × 2 octets signés, partie réelle puis imaginaire : module (JSF formats 1 et 9)
};
size_t SampleBytes(SampleKind k);
// Niveau logarithmique d'un échantillon brut, sans référence ni poids : 16·log2(amplitude) arrondi ;
// INT32_MIN si l'amplitude est nulle (ou non finie)
int32_t RawLevel(const uint8_t* p, SampleKind k);
// Échantillons bruts -> niveaux 8 bits du près au loin : `pad` zéros (début de la fenêtre), puis les n
// échantillons (dans l'ordre inverse si `reverse`), regroupés par `group` (maximum), écrits dans out[0..m) ;
// niveau = RawLevel − 16·weight + off borné à 1..255 (0 : amplitude nulle) ; kU8 : octet tel quel. Rend m.
size_t ToLevels(const uint8_t* p, size_t n, SampleKind k, int weight, int off, size_t pad, bool reverse,
                size_t group, uint8_t* out, size_t outMax);
// Référence telle que le 99,5e centile des niveaux (RawLevel − 16·weight) recueillis aille au niveau 240
int LevelReference(const std::map<int32_t, long long>& hist);
constexpr int kLevelTarget = 240;     // niveau du 99,5e centile (référence automatique)
constexpr size_t kMaxSide = 32767;    // échantillons par bord au plus (SonarFrame::samples : 16 bits)
constexpr int kCalibRecords = 200;    // enregistrements du latéral lus pour la référence automatique

// Jours depuis le 1970-01-01 d'une date grégorienne (algorithme « days from civil » de H. Hinnant, domaine public)
inline long long DaysFromCivil(long long y, unsigned m, unsigned d) {
  y -= m <= 2;
  const long long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long long>(doe) - 719468;
}
// Degrés -> demi-cercles (2^31 = 180°), bornés à l'int32
int32_t Semicircles(double deg);

// Un bord (ou une voie seule) d'un ping XTF / JSF
struct SideRec {
  bool has = false;
  long long hdr = -1, data = -1;  // entête de la voie, échantillons
  uint64_t n = 0, pad = 0;        // échantillons bruts, zéros du début de la fenêtre
  double range = 0;               // portée du dernier échantillon (m)
};
// Regroupement commun aux deux bords (au plus kMaxSide échantillons rendus par bord)
size_t SideGroup(const SideRec s[2]);
// Trame d'un ping : bords réunis (composite : voie latérale, −portée..+portée) ou voie seule (s[0], 0..portée)
void ComposeSide(SonarFrame& fr, const SideRec s[2], bool composite);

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

// --- XTF (T19g)
struct XtfChan {
  uint8_t type = 0;          // 0 sondeur de sédiments, 1 bâbord, 2 tribord, 3 bathymétrie…
  detail::SampleKind kind = detail::SampleKind::kU16;
  uint16_t bytes = 2;        // octets par échantillon
  uint32_t legacyN = 0;      // nombre d'échantillons des fichiers anciens (champ « Reserved »)
  float freqKHz = 0;         // fréquence de la voie (kHz, hypothèse) ; 0 : inconnue
  uint16_t channel = 0;      // voie du journal (5, 500 + paire, 100 + n°)
  int pair = -1, side = -1;  // paire latérale et bord (0 bâbord, 1 tribord)
};

struct XtfState {
  std::vector<XtfChan> chans;
  long long first = 1024;    // premier paquet
  int navUnits = 0;          // 0 : mètres (projeté), 3 : degrés
  std::deque<SonarFrame> ready;
  std::map<uint16_t, uint32_t> counters;
  std::map<int, long long> skipped;  // paquets d'autres types, par type
  std::vector<std::string> openNotes;  // remarques de l'ouverture (rendues à chaque relecture)
};

// --- JSF (T19g)
struct JsfPending {
  long long pos[2] = {-1, -1};  // message de chaque bord
  uint32_t ping = 0;
};

struct JsfState {
  long long first = 0;
  int sideSub = -1;                           // sous-système du latéral rangé en voie 5 (fréquence la plus basse)
  std::map<int, JsfPending> pending;          // latéral en attente de l'autre bord, par sous-système
  std::deque<SonarFrame> ready;
  std::map<uint16_t, uint32_t> counters;
  std::map<int, long long> skipped;           // messages d'autres types, par type
  long long unpaired = 0, proprietary = 0, projected = 0;
  std::vector<std::string> openNotes;
};

}  // namespace bathycore::sonar
