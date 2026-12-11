// OpenBathy - BathyView : import d'un fichier dans la base, mémoire bornée (tâche T17)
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

// Import d'un fichier de sondes dans la base de bathymétrie, tel que le fait le plugin (Gestion des données) :
// lecture par blocs au-delà d'une taille (formats texte lus ligne à ligne : XYZ, CSV, format personnalisé, ESRI
// ASCII), sinon lecture entière ; analyse du levé, puis importCloud / importCloudStream. Estimation de la mémoire
// d'une lecture entière, mesurée sur le début du fichier, pour prévenir avant de lire. Sans fenêtre : essayé par
// tests/bathyview/test_core.cpp (dont l'essai manuel « --gros » d'un XYZ de plus de 2 Go).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "BathyDb.h"
#include "BathyLayer.h"

namespace pd {

// Lecture par blocs : au-delà de `streamBytes` octets, par blocs d'environ `blockN` sondes. Les essais abaissent
// les deux valeurs pour forcer la lecture par blocs sur un petit fichier.
struct ImportReadLimits {
  uint64_t streamBytes = 200ull << 20;  // ~7 millions de sondes en XYZ
  size_t blockN = 4u << 20;             // ~50 Mo par bloc
};

// Mémoire d'une lecture entière, estimée avant de lire
struct LoadEstimate {
  uint64_t fileBytes = 0;
  bool streamed = false;     // sera lu par blocs (mémoire bornée, quelle que soit la taille)
  bool known = false;        // estimation possible (texte mesuré, entête GeoTIFF)
  double bytesPerPoint = 0;  // octets du fichier par sonde, mesurés sur le début
  uint64_t points = 0;       // sondes estimées
  uint64_t memBytes = 0;     // mémoire d'une lecture entière suivie de l'import
};

// Le fichier sera-t-il lu par blocs à l'import ?
bool ImportStreamed(const LayerParams& p, uint64_t fileBytes, const ImportReadLimits& lim = {});
LoadEstimate EstimateLoad(const LayerParams& p, const ImportReadLimits& lim = {});
// Mémoire au-delà de laquelle une lecture entière est déconseillée : plus basse en 32 bits (OpenCPN Windows, 2 Go
// d'adresses partagés avec les cartes)
uint64_t WholeLoadLimitBytes();
inline bool WholeLoadTooBig(const LoadEstimate& e) {
  return !e.streamed && e.known && e.memBytes > WholeLoadLimitBytes();
}
// « 2,31 Go », « 640 Mo » (unités françaises, traduites)
std::string FormatBytes(uint64_t b);
// Ligne d'avertissement d'un fichier trop gros (nom, taille, sondes, mémoire, limite), traduite
std::string WholeLoadLine(const std::string& name, const LoadEstimate& e);

// Ce que l'import d'un fichier renvoie au plugin
struct FileImportResult {
  int64_t newId = 0;
  bool streamed = false;
  // traces : décalage sonde / antenne estimé (p.load.antAuto)
  bool antSet = false, antOk = false;
  double antFwd = 0, antStbd = 0;
  std::string crsUsed;
};

// Import de `p` (p.cloudOnly et p.stop sont imposés ici) ; `group` : classe par défaut. `step` reçoit les étapes
// avant l'import (« lecture », « analyse du levé ») ; `sub` la progression de l'import (0..1, étape). Faux + err si
// échec ; arrêt : faux et *cancel vrai. Mémoire épuisée : faux et message traduit, la base n'est pas modifiée.
bool ImportFileToDb(BathyDb& db, LayerParams p, const std::string& group, DbPriority prio,
                    const ImportReadLimits& lim, const std::function<void(const std::string&)>& step,
                    const DbProgress& sub, const std::atomic<bool>* cancel, FileImportResult& r, std::string& err);

}  // namespace pd
