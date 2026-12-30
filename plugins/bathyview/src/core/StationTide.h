// OpenBathy - BathyView : hauteur d'une station de marée d'OpenCPN
// Copyright (C) 2026 Marcaurelio Franzetti
// SPDX-License-Identifier: GPL-2.0-or-later
//
// OpenCPN (5.14 et 5.15) garde la dernière basse mer et la dernière pleine mer
// dans des variables communes à toutes les stations (time2asecondary,
// gui/src/tcmgr.cpp) : une station secondaire peut prendre celles de la station
// calculée juste avant, avec des mètres d'erreur. Il les recalcule quand elles
// sont à plus de 45 h de l'instant demandé : une première demande, 10 jours
// plus tôt et dont le résultat est ignoré, l'y oblige.
#pragma once
#include <cmath>
#include <utility>

namespace pd {

constexpr long long kStationTidePrimeS = 10 * 86400;

// get(t, float& h) -> bool : demande à OpenCPN. À créer pour chaque suite de
// demandes à une même station, sans autre station entre elles.
template <class Get>
class StationTide {
 public:
  StationTide(Get get, long long firstTime) : get_(std::move(get)) {
    float ignored = 0;
    get_(firstTime - kStationTidePrimeS, ignored);
  }
  // Hauteur dans l'unité de la station ; NaN si OpenCPN n'en donne pas
  double at(long long t) {
    float h = 0;
    return get_(t, h) && std::isfinite(h) ? (double)h : NAN;
  }

 private:
  Get get_;
};

template <class Get>
StationTide<Get> MakeStationTide(Get get, long long firstTime) {
  return StationTide<Get>(std::move(get), firstTime);
}

}  // namespace pd
