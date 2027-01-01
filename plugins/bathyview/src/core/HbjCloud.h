// OpenBathy - BathyView : lecture d'un journal de HydroBridge (.hbj) pour l'import (consigne T07b, A-VALIDER Q30, Q32)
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

// Un journal est lu avec ses suivants (« x_2.hbj », « x_3.hbj »…, même session). Sondes retenues : « valide », et
// « douteux » si l'utilisateur le demande (case de l'onglet Direct) ; rejetées et interpolées jamais (comme le
// direct, Q29 c). Positions WGS84, profondeurs en mètres. Un journal sous la surface est réduit au zéro des cartes
// par les hauteurs de marée par minute (LiveTideSteps, même calcul que le direct) ; les sondes sans hauteur sont
// écartées et comptées (Q32 h). Un journal déjà réduit (zref = datum) est gardé tel quel.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pd {

class LiveTideSteps;
class PointCloud;

constexpr const char* kHbjGroup = "HydroBridge";  // classe des sources tirées d'une session (nom de produit)

struct HbjInfo {
  std::vector<std::string> files;  // journal et ses suivants
  std::string session;             // UUID de la session (texte)
  std::vector<std::string> sensors;  // capteurs des flux de sondes (entête), sans double
  bool simulated = false;          // entête ou sonde marquée simulée
  bool zrefDatum = false;          // profondeurs déjà réduites au zéro
  uint64_t records = 0;            // sondes des journaux
  uint64_t kept = 0;               // sondes retenues
  int64_t tMinUs = 0, tMaxUs = 0;  // première et dernière sonde (toutes, µs UTC)
  double box[4] = {1e9, -1e9, 1e9, -1e9};  // emprise des sondes retenues (lon0 lon1 lat0 lat1)
  // minutes rondes utiles à la marée des sondes retenues (minute de la sonde et la suivante) → position (lon, lat)
  // d'une sonde de la minute
  std::map<int64_t, std::pair<double, double>> minutes;
};

bool KeepHbjState(int state, bool doubtful);

// Entêtes et sondes parcourus sans rien garder ; false + `err` si un journal est illisible ou d'une autre session
bool ScanHbj(const std::string& first, bool doubtful, HbjInfo& info, std::string& err,
             const std::function<void(float)>& progress = nullptr, const std::atomic<bool>* cancel = nullptr);

// Nuage des sondes retenues ; `tide` nul : profondeurs telles quelles (sous la surface ou au zéro selon le journal).
// pc.waterMiss : sondes écartées faute de hauteur ; pc.tMin / tMax en secondes UTC.
bool LoadHbj(const std::string& first, bool doubtful, const LiveTideSteps* tide, PointCloud& pc, std::string& err,
             const std::function<void(float)>& progress = nullptr, const std::atomic<bool>* cancel = nullptr);

}  // namespace pd
