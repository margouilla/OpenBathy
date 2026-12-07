// OpenBathy - libs/sonar : lecteur unique des journaux sonar Lowrance / Simrad / B&G (.sl2, .sl3), ping par ping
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

// Lecteur unique (T14b) : remplace les deux lecteurs repris de BathyView (SlLayout de LogDepths, Layout de
// SideScan). Une trame = un ping d'une voie : entête fixe puis échantillons 8 bits (fin de la trame).
//
// Entête de fichier (8 octets) : format u16 (2 = SL2, 3 = SL3), version u16, taille de bloc u16, u16.
// Champs des trames, petit-boutiens (sllib 0.2.3, doc memotech « Navico SLG Format », HydroSim) :
//                         SL2   SL3
//   position de la trame    0     0   u32 (contrôle : égale à la position dans le fichier)
//   taille de la trame     28     8   u16
//   voie                   32    12   u16 (0 primaire, 1 secondaire, 2 DownScan, 3 / 4 / 5 latéral…)
//   taille des échantillons 34   44   u16
//   n° de trame de la voie 36    16   u32
//   limites haute / basse  40    20   f32 ×2, pieds (latéral combiné : −portée, +portée)
//   fréquence              53    52   u8 (SL2, memotech, fichiers réels) ; u32 (SL3, sllib, non confirmé)
//   date                   60    40   u32, secondes UTC (1re trame)
//   profondeur             64    48   f32, pieds (0 : fond non trouvé)
//   quille                 68     —   f32, pieds
//   vitesse GPS           100    84   f32, nœuds
//   température           104    88   f32, °C
//   Est, Nord             108    92   i32 ×2, Mercator sphérique Lowrance (m)
//   vitesse surface       116   100   f32, nœuds
//   route fond            120   104   f32, radians
//   altitude              124   108   f32, pieds
//   cap                   128   112   f32, radians (0 sans compas)
//   drapeaux              132   116   u16
//   heure relative        140   124   i32, ms depuis l'ouverture du journal
//   entête (au moins)     144   128   (SL3 : 168 en général, 128 pour certaines voies de la version 2)
// Les échantillons occupent la fin de la trame (taille de la trame − taille des échantillons) : l'entête SL3
// varie selon la version.
//
// Valeurs brutes dans leurs unités d'origine (pieds, nœuds), méthodes en unités SI : les traitements repris de
// BathyView calculent exactement comme avant. Lecture séquentielle par blocs de 8 Mio (cartes SD), fichiers
// ouverts par util::OpenUtf8 (chemins UTF-8, positions 64 bits). Messages en français, traduits par util::Tr.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace bathycore::sonar {

// Codes de voie du contrat C2 (§ 2) ; numéros Lowrance 0 à 5 gardés, les autres -> 255
constexpr uint8_t kChanPrimary = 0, kChanSecondary = 1, kChanDownScan = 2, kChanSideLeft = 3, kChanSideRight = 4,
                  kChanSideComposite = 5, kChanUnknown = 255;

// Drapeaux des trames (sllib, SL2 et SL3)
constexpr uint16_t kFlagGpsSpeed = 0x0002, kFlagTemperature = 0x0004, kFlagPosition = 0x0010,
                   kFlagWaterSpeed = 0x0040, kFlagTrack = 0x0080, kFlagHeading = 0x0100, kFlagAltitude = 0x0200;

constexpr double kLowranceRadius = 6356752.3142;  // rayon polaire WGS84 (Mercator Lowrance)

// Code de voie C2 d'un numéro de voie du journal
uint8_t ChanCode(uint16_t logChannel);
// Fréquence (kHz) d'un code de fréquence Lowrance ; NaN si inconnu. Codes 7 à 10 (CHIRP) : milieu de la bande.
double FreqKHzOfCode(uint8_t code);

struct SonarFrame {
  long long pos = 0;            // position de la trame dans le fichier
  uint32_t size = 0;            // taille de la trame (entête + échantillons)
  long long dataPos = 0;        // position des échantillons : fin de trame − samples
  uint16_t samples = 0;         // taille des échantillons (octets)
  bool truncated = false;       // dernière trame coupée par la fin du fichier (entête lisible, échantillons non)
  uint16_t channel = 0;         // numéro de voie du journal
  uint8_t chan = kChanUnknown;  // code de voie C2
  uint32_t index = 0;           // numéro de la trame dans sa voie
  float upperFt = 0, lowerFt = 0;  // limites haute et basse de l'image (pieds)
  uint8_t freqCode = 255;       // code de fréquence Lowrance (255 : inconnu)
  uint32_t date = 0;            // secondes UTC (sens sûr pour la 1re trame seulement)
  float depthFt = 0;            // profondeur sous le transducteur (pieds ; 0 : fond non trouvé)
  float keelFt = 0;             // décalage de quille (pieds ; SL2 seulement, 0 en SL3)
  float gpsSpeedKn = 0;         // vitesse GPS (nœuds)
  float tempC = 0;              // température de l'eau (°C)
  int32_t east = 0, north = 0;  // Mercator sphérique Lowrance (m) ; 0, 0 : pas de position
  float waterSpeedKn = 0;       // vitesse surface (nœuds)
  float cogRad = 0;             // route fond (radians)
  float altitudeFt = 0;         // altitude GPS (pieds)
  float headingRad = 0;         // cap (radians ; 0 sans compas)
  uint16_t flags = 0;           // drapeaux kFlag…
  int32_t timeMs = 0;           // ms depuis l'ouverture du journal

  bool HasPosition() const { return east != 0 || north != 0; }
  double Lon() const;           // degrés WGS84
  double Lat() const;
  double DepthM() const;        // m sous le transducteur ; NaN si fond non trouvé ou invalide
  double UpperM() const { return upperFt * 0.3048; }
  double LowerM() const { return lowerFt * 0.3048; }
  double FreqKHz() const { return FreqKHzOfCode(freqCode); }
  double GpsSpeedMs() const { return gpsSpeedKn * (1852.0 / 3600.0); }
  double WaterSpeedMs() const { return waterSpeedKn * (1852.0 / 3600.0); }
};

// Raison de la fin de lecture
enum class LogEnd {
  kNone,        // lecture en cours
  kEnd,         // fin du fichier, à la limite d'une trame
  kTruncated,   // fin du fichier au milieu d'une trame (entête ou échantillons incomplets)
  kBadOffset,   // position de trame inattendue (fichier abîmé ou format inconnu)
  kBadSize,     // taille de trame plus petite que l'entête
  kReadError,   // lecture impossible
  kCancelled,   // index annulé
};

class SonarLog {
 public:
  using ProgressFn = std::function<void(float /*0..1*/)>;

  SonarLog();
  ~SonarLog();
  SonarLog(const SonarLog&) = delete;
  SonarLog& operator=(const SonarLog&) = delete;

  // Ouvre le journal et lit son entête ; messages « Impossible d'ouvrir <chemin> » ou « Journal sonar non
  // reconnu (formats SL2 et SL3) » (traduits par util::Tr)
  bool Open(const std::string& path, std::string& err);
  void Close();
  bool IsOpen() const { return f_ != nullptr; }
  int Format() const { return format_; }  // 2 = SL2, 3 = SL3
  const char* Kind() const { return format_ == 3 ? "SL3" : "SL2"; }
  int Version() const { return version_; }
  int BlockSize() const { return block_; }
  long long FileSize() const { return total_; }

  // --- lecture ping par ping, dans l'ordre du fichier
  void Rewind();
  // Trame suivante ; false à la fin (End() en donne la raison). Une dernière trame coupée est rendue avec
  // truncated = true, puis la lecture s'arrête.
  bool Next(SonarFrame& fr);
  LogEnd End() const { return end_; }
  long long Position() const { return pos_; }  // position de la prochaine trame

  // Échantillons d'une trame complète (nullptr si illisibles) ; pointeur valable jusqu'au prochain appel de
  // Next, Samples ou Bytes. Ordre : celui du journal (latéral combiné : bâbord du loin vers le centre, puis
  // tribord du centre vers le loin).
  const uint8_t* Samples(const SonarFrame& fr);
  const uint8_t* Bytes(long long pos, size_t n);

  // --- index : toutes les trames complètes, accès par voie et par heure
  bool BuildIndex(std::string& err, const ProgressFn& progress = nullptr, const std::atomic<bool>* cancel = nullptr);
  const std::vector<SonarFrame>& Frames() const { return frames_; }
  std::vector<uint16_t> Channels() const;  // numéros de voie du journal présents, croissants
  // Indices (dans Frames()) des trames d'une voie, dans l'ordre du fichier ; vide si la voie est absente
  const std::vector<uint32_t>& ChannelFrames(uint16_t channel) const;
  // Indice (dans Frames()) de la trame de la voie la plus proche de l'heure relative t (ms) ; -1 si aucune.
  // Heures supposées croissantes dans chaque voie (cas des journaux).
  long long Nearest(uint16_t channel, int32_t timeMs) const;

  // Date de la première trame (secondes UTC, 0 : inconnue) ; heure absolue d'une trame : date de la 1re trame
  // + heure relative (comme l'import de BathyView). -1 si la date est inconnue.
  uint32_t StartDate() const { return startDate_; }
  long long UtcUs(const SonarFrame& fr) const;

 private:
  const uint8_t* At(long long pos, size_t need);

  std::FILE* f_ = nullptr;
  int format_ = 0, version_ = 0, block_ = 0;
  long long total_ = 0;
  std::vector<uint8_t> buf_;
  long long base_ = -1, have_ = 0;  // buf_[0..have_) = fichier[base_..base_+have_)
  long long pos_ = 8;
  LogEnd end_ = LogEnd::kNone;
  uint32_t startDate_ = 0;
  bool startSeen_ = false;
  std::vector<SonarFrame> frames_;
  std::map<uint16_t, std::vector<uint32_t>> byChannel_;
};

}  // namespace bathycore::sonar
