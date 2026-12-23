// OpenBathy - libs/sonar : contacts repérés sur le sonar latéral (position, hauteur par l'ombre, vignette)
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

// Tâche T19e (A-VALIDER Q56 f 1, Q69) :
//  - hauteur du sonar au-dessus du fond h à un ping : médiane des hauteurs lues sur l'image des pings voisins (± 12,
//    même calcul que la mosaïque), sinon profondeur de l'écran ;
//  - position du contact : transducteur + distance au sol √(r² − h²) en travers du cap ;
//  - hauteur par l'ombre : h × longueur de l'ombre / (distance + ombre), distances obliques (triangles semblables :
//    le rapport est le même en oblique et au sol, fond supposé plat) ;
//  - vignette : carré de la mosaïque autour du contact, nord en haut, tiré de ses tuiles.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace bathycore::sonar {

constexpr int kAltitudeHalfPings = 12;  // pings de chaque côté pour la hauteur au-dessus du fond (comme la mosaïque)

// Ping d'une voie latérale (codes C2 : 3 bâbord, 4 tribord, échantillons depuis le transducteur ; 5 réunie, bâbord du
// loin vers le centre puis tribord) ; limites de son image (m), profondeur de l'écran (NaN ou 0 : inconnue)
struct SidePing {
  uint8_t chan = 5;
  const uint8_t* samples = nullptr;
  int n = 0;
  double upperM = 0, lowerM = 0;
  double depthM = std::numeric_limits<double>::quiet_NaN();
};
// Hauteur du sonar au-dessus du fond : pings voisins dans l'ordre du temps ; `fromImage` : lue sur l'image (au moins 5
// pings), sinon profondeur de l'écran. false : ni l'une ni l'autre
bool SideAltitude(const std::vector<SidePing>& pings, double& altitudeM, bool& fromImage);

// Position d'un point de l'image : transducteur (degrés), cap (rad), distance oblique signée (bâbord < 0), hauteur
// au-dessus du fond (NaN : inconnue, distance au sol = distance oblique) ; `groundM` : distance au sol (≥ 0).
// false : valeur non finie
bool ContactPosition(double lat, double lon, double headingRad, double slantM, double altitudeM, double& outLat,
                     double& outLon, double& groundM);

// Hauteur (m) d'un objet dont l'ombre va de `startM` à `endM` (distances obliques d'un même bord, m ; signes ignorés) ;
// NaN si h est inconnue ou si les limites ne conviennent pas (0 < début < fin, même bord)
double ShadowHeight(double altitudeM, double startM, double endM);

// Vignette de `size` × `size` pixels (niveaux 0 à 255 ; 0 : sans donnée)
struct MosaicThumb {
  int size = 0;
  std::vector<uint8_t> px;            // ligne par ligne, du nord
  double bbox[4] = {0, 0, 0, 0};      // ouest, sud, est, nord
  size_t filled = 0;                  // pixels renseignés
  bool center = false;                // le pixel du contact est renseigné
};
// Niveaux de la tuile (x, y) (256 × 256, 0 : sans donnée) ; nullptr : absente. Pointeur valide pendant l'appel
using ThumbTileFn = std::function<const uint8_t*(int64_t x, int64_t y)>;
// Carré de `size` pixels de `pixelM` mètres centré sur (lat, lon), pris au plus proche dans les tuiles Web Mercator du
// niveau `level` ; étirement [lo, hi] ramené à 1–255 (lo ≥ hi : niveaux gardés) ; pixel vide entre deux pixels remplis
// de la même ligne ou colonne des tuiles : leur moyenne (trous de TileRaster8). false : demande invalide
bool CutMosaicThumb(int level, const ThumbTileFn& tile, double lat, double lon, double pixelM, int size, double lo,
                    double hi, MosaicThumb& out);

// Contour d'un objet au sol (T19e, suite, A-VALIDER Q70 b 1) : sommets [lat, lon] dans l'ordre (polygone fermé
// implicitement, au moins 3) ; centre = centre de gravité de la surface (moyenne des sommets si elle est nulle) ;
// longueur et largeur = plus grand et plus petit côté du rectangle de plus petite surface qui contient le contour (m) ;
// cap de la longueur (rad, 0 à π, depuis le nord vers l'est). false : moins de 3 sommets ou valeur non finie
struct OutlineFootprint {
  double lat = 0, lon = 0, lengthM = 0, widthM = 0, headingRad = 0, areaM2 = 0;
};
bool FootprintOfOutline(const std::vector<std::array<double, 2>>& outline, OutlineFootprint& out);

}  // namespace bathycore::sonar
