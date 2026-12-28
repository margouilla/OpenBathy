// OpenBathy - libs/sonar : sondes 3D (fauchée) des journaux .sl3 de StructureScan 3D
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

// T21 (A-VALIDER Q80). Voie 9 des .sl3 de version 1 : l'appareil y range, pour chaque bord, des couples (distance en
// travers, profondeur) en pieds. Disposition relevée sur des journaux réels, à partir de la fin de l'entête de trame
// (168 octets), petit-boutien :
//   0   six u32 : taille de cet entête (76), du bloc 1 (tribord), du bloc 2 (bâbord), du bloc 3, puis deux tailles
//   76  bloc 1, bloc 2 : couples f32 (x, z) ; bloc 3 : sens inconnu, ignoré
// Sondes approchées : trop hautes au centre (d'où le calage) et de plus en plus vers les bords (d'où la coupure d'angle).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bathycore/sonar/LogDepths.h"

namespace bathycore::sonar {

constexpr int kSwath3DChannel = 9;          // numéro de voie du journal
constexpr double kSwath3DMaxAngleDeg = 70;  // coupure la plus large acceptée

struct SwathPoint {
  float across;  // distance en travers, sur le bord (m, positive)
  float depth;   // m sous le transducteur
};

struct Swath3DOptions {
  double maxAngleDeg = 45;    // angle gardé de part et d'autre de la verticale (5 à 70)
  bool swapSides = false;     // bloc 1 = bâbord (transducteur monté à l'envers)
  bool centre = true;         // calage sur la profondeur du sondeur, écart médian du journal
  double mountDeg = 0;        // angle de montage ; positif : les sondes de tribord deviennent plus profondes
  double offsetFwd = 0, offsetStbd = 0;  // sonde / antenne GPS (m) : vers l'avant, vers tribord
};

struct Swath3DInfo {
  long long frames = 0;       // trames 3D lues
  long long badFrames = 0;    // trames incohérentes (tailles, heure), ignorées
  long long noNav = 0;        // trames sans position
  long long points = 0;       // sondes de l'appareil dans les trames placées
  long long beyond = 0;       // sondes au-delà de la coupure d'angle
  long long kept = 0;         // sondes rendues
  bool centred = false;       // calage appliqué
  double centreM = 0;         // calage ajouté aux profondeurs (m)
};

// Sondes d'une trame : `body` = octets qui suivent l'entête de trame. false si les tailles ne tiennent pas dans `n`.
// Les couples non finis ou impossibles sont sautés.
bool DecodeSwath3D(const uint8_t* body, size_t n, std::vector<SwathPoint>& block1, std::vector<SwathPoint>& block2);

// Le journal contient-il des sondes 3D ? Regarde les premières trames seulement (fenêtre d'import).
bool HasSwath3D(const std::string& path);

// Sondes 3D placées par la route lissée et le cap de LogNavigation (voie latérale du même journal) ; messages d'erreur
// en français, traduits par util::Tr
bool ReadSwath3D(const std::string& path, const Swath3DOptions& o, std::vector<TrackSample>& out, Swath3DInfo& info,
                 std::string& err, const ProgressFn& progress = nullptr, const std::atomic<bool>* cancel = nullptr);

}  // namespace bathycore::sonar
