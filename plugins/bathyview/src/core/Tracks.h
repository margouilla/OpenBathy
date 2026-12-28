// PersonalDepth_pi - personal bathymetry plugin for OpenCPN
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

// Traces de sondeur : sondes horodatées le long de la route du bateau.
//   - GPX (Garmin et autres) : points de trace, de route et waypoints portant
//     une profondeur en extension (gpxx:Depth, gpxtpx:depth… : tout élément
//     nommé « depth », en mètres) et leur heure <time> ;
//   - journaux sonar Lowrance / Simrad / B&G .sl2 et .sl3 : seule la
//     profondeur sous le transducteur de chaque ping est lue (pieds -> m),
//     avec la position et l'heure ; l'image sonar est sautée. Un seul canal
//     est gardé (primaire, sinon DownScan, sinon secondaire) et les pings
//     d'une même position GPS sont réduits à leur médiane (lecture dans
//     libs/sonar, bathycore::sonar::ReadSonarLogSamples).
// Les sondes sont en WGS84, profondeurs positives en mètres. Le décalage
// vertical de l'import (enfoncement du transducteur) et les hauteurs d'eau
// observées (correction à l'heure de chaque sonde) s'appliquent.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "PointCloud.h"
#include "bathycore/sonar/LogDepths.h"
#include "bathycore/sonar/Swath3D.h"

namespace pd {

// .gpx .sl2 .sl3 .rsd, et .dat d'un journal Humminbird (reconnu par son contenu : un .dat XYZ ne l'est pas)
bool IsTrackFile(const std::string& path);

// Sonde d'une trace et résumé de lecture : ceux de libs/sonar (journaux .sl2 / .sl3), repris pour le GPX
using TrackSample = bathycore::sonar::TrackSample;
using TrackInfo = bathycore::sonar::TrackInfo;

// Lecture brute (tests)
bool ReadGpxSamples(const std::string& path, std::vector<TrackSample>& out, TrackInfo& info,
                    std::string& err);
using bathycore::sonar::ReadSonarLogSamples;  // libs/sonar (T14a)
using bathycore::sonar::HasSwath3D;           // T21

// Décalage sonde / antenne le long de la route estimé sur les profondeurs
// (« patch test » : sur une pente, les lignes de sens opposés ne donnent la
// même profondeur qu'une fois le décalage appliqué). x, y en mètres (repère
// local), z profondeurs, hdg cap (rad) ou NaN. false si pas assez de lignes
// en sens opposés ou de relief pour décider.
bool EstimateTrackOffset(const std::vector<double>& x, const std::vector<double>& y, const std::vector<float>& z,
                         const std::vector<double>& hdg, double& offFwd, double& quality,
                         std::vector<double>* costOut = nullptr);  // coût pour d = −20…20 m par 0,5 m

// Nuage de sondes d'une trace (hauteurs d'eau et décalage vertical de `opt`)
bool LoadTrack(const std::string& path, const LoadOptions& opt, PointCloud& pc, std::string& err,
               const ProgressFn& progress = nullptr, const std::atomic<bool>* cancel = nullptr,
               TrackInfo* info = nullptr);

}  // namespace pd
