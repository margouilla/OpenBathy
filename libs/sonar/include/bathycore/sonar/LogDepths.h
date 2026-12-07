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

// Repris à l'identique de BathyView (pd::ReadSonarLogSamples de core/Tracks, venu de PersonalDepth ; T14a) :
// seule la profondeur sous le transducteur de chaque ping est lue (pieds -> m), avec la position et l'heure ;
// l'image sonar est sautée. Un seul canal est gardé (primaire, sinon DownScan, sinon secondaire) et les pings
// d'une même position GPS sont réduits à leur médiane. Sondes en WGS84, profondeurs positives en mètres.
// TrackSample et TrackInfo servent aussi aux traces GPX de BathyView (même structure).
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace bathycore::sonar {

using ProgressFn = std::function<void(float /*0..1*/)>;

struct TrackSample {
  double lon, lat;
  float depth;     // m, positive vers le bas, sous le transducteur
  long long t;     // secondes UTC (0 : inconnue)
  bool hasT;
};

struct TrackInfo {
  std::string kind;       // « GPX », « SL2 », « SL3 »
  long long records = 0;  // points (GPX) ou trames (sonar) lues
  long long noDepth = 0;  // sans profondeur, ou profondeur nulle (fond non trouvé)
  int channel = -1;       // sonar : canal gardé
  long long pings = 0;    // sonar : pings du canal gardé
};

// Sondes d'un journal .sl2 / .sl3 ; messages d'erreur en français, traduits par util::Tr
bool ReadSonarLogSamples(const std::string& path, std::vector<TrackSample>& out, TrackInfo& info,
                         std::string& err, const ProgressFn& progress = nullptr,
                         const std::atomic<bool>* cancel = nullptr);

}  // namespace bathycore::sonar
