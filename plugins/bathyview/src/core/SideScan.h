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

// Imagerie de sonar latéral des journaux .sl2 / .sl3 : lecture, mosaïque et décalage sonde / antenne dans
// libs/sonar (bathycore::sonar, T14a) ; ici, seulement le versement dans la base d'imagerie.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

#include "BathyDb.h"
#include "bathycore/sonar/SideScan.h"

namespace pd {

using bathycore::sonar::IsSonarLogFile;
using bathycore::sonar::SideScanOptions;
using bathycore::sonar::SideScanInfo;
using bathycore::sonar::SideScanMosaic;
using bathycore::sonar::BuildSideScanMosaic;
using bathycore::sonar::EstimateSideScanOffset;

// Import dans une base d'imagerie (db.kind() == Imagery)
bool ImportSideScan(BathyDb& db, const std::string& path, const SideScanOptions& o, DbSource meta,
                    DbPriority prio, std::string& err, const DbProgress& progress = nullptr,
                    const std::atomic<bool>* cancel = nullptr, int64_t* newId = nullptr,
                    SideScanInfo* info = nullptr);

}  // namespace pd
