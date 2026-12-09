// OpenBathy - libs/geo : découpage d'une image 8 bits en tuiles Web Mercator (messages `tiles`, tâche T14e)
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

// Une seule implémentation, pour HydroBridge (tuiles envoyées à BathyView, contrat C2 § 4.3) et BathyView (même
// géométrie que l'import d'un GeoTIFF dans sa base d'imagerie) : les tuiles reçues donnent exactement l'imagerie que
// donnerait l'import du GeoTIFF de la même mosaïque.
//  - Niveau natif : celui que choisit l'import d'imagerie de BathyView pour une grille en degrés WGS84 (pas au sol
//    à la latitude du milieu de l'image, `LevelForResolution`).
//  - Répartition : chaque pixel rempli (niveau 1 à 255) est un point au centre du pixel, position arrondie au
//    1e-7° (`kPointQuantumDeg`, positions des nuages de points de BathyView), rangé dans le pixel Web Mercator qui
//    le contient ; deux points dans un même pixel : le plus faible gardé (règle de la base). 0 = sans donnée.
//  - Les trous laissés entre deux nœuds de la grille (pixel Web Mercator plus fin que celui de l'image) ne sont pas
//    comblés ici : c'est la base de BathyView qui les comble, à l'import comme à la réception.
//  - Étirement d'affichage 2–98 % : même échantillonnage que l'analyse d'imagerie de BathyView (au plus 400 lignes).
#pragma once

#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/geo/WebMerc.h"

#include <cstdint>
#include <vector>

namespace bathycore::geo {

// Pas des positions des points rangés dans les bases (degrés) : pd::PointCloud::kQ de BathyView
constexpr double kPointQuantumDeg = 1e-7;
constexpr int kTilePixels = kTileSize * kTileSize;

// Pas au sol d'une grille en degrés (m) à la latitude `midLat` (import d'imagerie de BathyView)
void GeographicSteps(double dLon, double dLat, double midLat, double& stepX, double& stepY);
// Résolution d'une image (m) : le plus petit pas, au moins la moitié du plus grand
double ImageryResolution(double stepX, double stepY);

// Géométrie d'une image en degrés : latitude du milieu, pas au sol, résolution, niveau natif des tuiles
struct RasterGround {
  double midLat = 0, stepX = 0, stepY = 0, resM = 0;
  int level = 0;
};
RasterGround GroundOf(const GeoRaster8& r);
// Même calcul à partir de la seule géométrie (message `status.products` : grille de la mosaïque)
RasterGround GroundOf(double latNorth, double dLon, double dLat, int height);

// Tuile de 256 × 256 niveaux (ligne j, colonne i : px[j * 256 + i]), 0 = sans donnée
struct Tile8 {
  int x = 0, y = 0;
  std::vector<uint8_t> px;
};

// Tuiles du niveau `z` qui reçoivent au moins un pixel, triées par rangée (y) puis colonne (x) ; false si l'image
// est vide ou incohérente
bool TileRaster8(const GeoRaster8& r, int z, std::vector<Tile8>& out);

// Emprise des points rangés (centres des pixels remplis, arrondis comme les points) ; false si aucun
bool RasterDataBounds(const GeoRaster8& r, double& lonMin, double& lonMax, double& latMin, double& latMax);

// Échantillonnage de l'étirement (analyse d'imagerie de BathyView) : nombre de lignes lues, k-ième ligne lue, pas
// entre les colonnes lues
int StretchRowCount(int height);
int StretchRow(int k, int rowCount, int height);
int StretchColumnStep(int width, int rowCount);
// Étirement 2 % – 98 % de valeurs triées (au moins une) ; bornes écartées d'au moins 1
void Stretch2to98(const std::vector<float>& sorted, double& lo, double& hi);
// Étirement des pixels remplis de l'image ; false si aucun
bool RasterStretch(const GeoRaster8& r, double& lo, double& hi);

}  // namespace bathycore::geo
