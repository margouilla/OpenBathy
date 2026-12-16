// OpenBathy - libs/sonar : navigation des pings d'un journal (journal de l'écran ou HydroBridge)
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

// Navigation d'un ping (tâche T14d, plan V2 principe 2) : la mosaïque reçoit, pour l'heure de chaque ping (heure du
// journal, SonarLog::UtcUs), la position du point de navigation, le cap, le roulis et le tangage, par une interface.
// Deux implémentations :
//  - LogNavigation : navigation du journal (comportement de BathyView : position GPS de l'écran, Mercator Lowrance
//    arrondi au mètre, interpolée dans le temps, route lissée sur ± 1,5 s, cap tiré de la route sur ± 5 m) ; avec
//    elle, la mosaïque est calculée exactement comme avant (empreintes T14a inchangées) ;
//  - TrackNavigation : piste de HydroBridge (point de référence = point de position GNSS, cap compas, roulis,
//    tangage, heure GNSS), à l'heure du ping recalée (TimeAlignResult::GnssUs, recette « sonar » de T14c).
// Le bras de levier du transducteur de l'écran par rapport au point de navigation (x avant, y tribord, z bas) est
// appliqué avec le cap, le roulis et le tangage (LeverArmNE). Sans wxWidgets.
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "bathycore/sonar/TimeAlign.h"

namespace bathycore::sonar {

// État du point de navigation à un instant
struct NavState {
  double lat = 0, lon = 0;  // degrés WGS84
  double headingRad = std::numeric_limits<double>::quiet_NaN();  // cap vrai (0 = nord, sens horaire) ; NaN inconnu
  double rollRad = std::numeric_limits<double>::quiet_NaN();     // roulis (+ : tribord vers le bas) ; NaN inconnu
  double pitchRad = std::numeric_limits<double>::quiet_NaN();    // tangage (+ : avant vers le haut) ; NaN inconnu
};

class PingNavigation {
 public:
  virtual ~PingNavigation() = default;
  // État du point de navigation à l'heure du journal `logUs` (µs, SonarLog::UtcUs) ; false si inconnu
  virtual bool At(int64_t logUs, NavState& out) const = 0;
  // Vrai pour la navigation du journal : la mosaïque garde alors le calcul de BathyView (sur toute la série des
  // pings : interpolation entre deux nouvelles positions, lissage, cap de la route) au lieu d'appeler At
  virtual bool IsLogNavigation() const { return false; }
  // Nom stable (recette) : « log », « hydrobridge »
  virtual const char* Key() const = 0;
};

// Navigation du journal (sonar latéral : voie 5), calculée comme la mosaïque de BathyView
class LogNavigation final : public PingNavigation {
 public:
  // Lit les pings du sonar latéral du journal et calcule leur navigation ; false et `err` (traduit) sinon
  bool Build(const std::string& path, bool smoothTrack, std::string& err);
  bool At(int64_t logUs, NavState& out) const override;
  bool IsLogNavigation() const override { return true; }
  const char* Key() const override { return "log"; }
  size_t Size() const { return t_.size(); }

 private:
  std::vector<int64_t> t_;
  std::vector<double> lat_, lon_, hdg_;
};

// Point de la piste de navigation de HydroBridge (heure GNSS)
struct TrackPoint {
  int64_t tUs = 0;          // heure GNSS (µs UTC)
  double lat = 0, lon = 0;  // point de position GNSS (degrés WGS84)
  double headingDeg = std::numeric_limits<double>::quiet_NaN();  // cap vrai ; NaN inconnu
  double rollDeg = std::numeric_limits<double>::quiet_NaN();
  double pitchDeg = std::numeric_limits<double>::quiet_NaN();
};

// Navigation de HydroBridge : piste (dans l'ordre du temps) interpolée à l'heure GNSS du ping, heure du journal
// recalée par `align` (heure GNSS = heure du journal + décalage + dérive) ; pas d'interpolation entre deux points
// espacés de plus de `maxGapUs` ; cap, roulis et tangage interpolés seulement entre deux points qui les ont
class TrackNavigation final : public PingNavigation {
 public:
  TrackNavigation(std::vector<TrackPoint> points, const TimeAlignResult& align, int64_t maxGapUs = 1000000);
  bool At(int64_t logUs, NavState& out) const override;
  const char* Key() const override { return "hydrobridge"; }
  size_t Size() const { return p_.size(); }

 private:
  std::vector<TrackPoint> p_;
  TimeAlignResult align_;
  int64_t maxGapUs_;
};

// Déplacement horizontal (nord, est ; m) d'un point du navire de bras de levier `lever` (x avant, y tribord, z bas ;
// m) par rapport au point de navigation, pour un cap, un roulis et un tangage (rad) : R = Rz(cap)·Ry(tangage)·
// Rx(roulis) (repère du contrat C2 § 1, comme la recette « direct » et la vérité de HydroSim)
void LeverArmNE(const double lever[3], double headingRad, double rollRad, double pitchRad, double& north,
                double& east);

// Composante verticale (m, vers le bas) du même bras de levier tourné par le roulis et le tangage (rad ; inconnus : 0) ;
// moins lever[2], c'est ce que l'assiette ajoute à la profondeur du point (T14f, comme la recette « direct »)
double LeverArmDown(const double lever[3], double rollRad, double pitchRad);

// T19g (A-VALIDER Q63 b) : piste portée au point du navire de bras de levier `lever` (cap, roulis et tangage de chaque
// point ; points sans cap écartés), référence du recalage par la route d'un journal qui donne la position du capteur
// (XTF, JSF) au lieu de celle d'un GPS
std::vector<RefNavPoint> LeverTrack(const std::vector<TrackPoint>& track, const double lever[3]);

}  // namespace bathycore::sonar
