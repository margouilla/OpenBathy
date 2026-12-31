// OpenBathy - libs/geo : écriture d'une image GeoTIFF 8 bits en lon/lat WGS84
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

// Image de niveaux 8 bits (imagerie : mosaïque de sonar latéral, contrat C2 § 4 bis point 4 ; tâche T14d) écrite en
// GeoTIFF sans GDAL :
//   - TIFF classique petit-boutien (« II », 42), une seule image, un échantillon de 8 bits non signé par pixel,
//     niveaux de gris (Photometric = 1, noir = 0), sans compression, bandes de lignes (StripOffsets / StripByteCounts) ;
//   - géoréférencement : ModelPixelScale (33550) et ModelTiepoint (33922) au coin nord-ouest du pixel (0, 0),
//     GeoKeys (34735) : modèle géographique (1024 = 2), PixelIsArea (1025 = 1), WGS84 (2048 = 4326), degrés
//     (2054 = 9102) ;
//   - valeur « sans donnée » : balise GDAL_NODATA (42113), texte ASCII.
// Fichier ouvert par util::OpenUtf8 (chemin UTF-8), écrit octet par octet (ordre d'octets explicite) dans un fichier
// temporaire voisin renommé à la fin : un fichier existant n'est remplacé que par une image complète. Au plus 4 Gio
// (TIFF classique) ; au-delà, refus.
// Messages en français, traduits par util::Tr ; sans wxWidgets.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace bathycore::geo {

// Grille de niveaux 8 bits, lignes du nord au sud, colonnes d'ouest en est ; pas constants en degrés
struct GeoRaster8 {
  int width = 0, height = 0;
  double lonWest = 0, latNorth = 0;  // coin nord-ouest du pixel (0, 0), degrés WGS84
  double dLon = 0, dLat = 0;         // taille d'un pixel (degrés, > 0)
  bool hasNoData = true;
  uint8_t noData = 0;                // valeur des pixels sans donnée
  std::vector<uint8_t> data;         // width × height, ligne par ligne
  std::string description;           // balise ImageDescription (ASCII) ; vide : absente

  uint8_t& at(int col, int row) { return data[static_cast<size_t>(row) * static_cast<size_t>(width) + col]; }
  uint8_t at(int col, int row) const { return data[static_cast<size_t>(row) * static_cast<size_t>(width) + col]; }
  // Centre du pixel (col, row)
  double lonOf(int col) const { return lonWest + (col + 0.5) * dLon; }
  double latOf(int row) const { return latNorth - (row + 0.5) * dLat; }
};

// Écrit `r` dans `path` (remplace un fichier existant) ; false et `err` (traduit) sinon
bool WriteGeoTiff8(const std::string& path, const GeoRaster8& r, std::string& err);

// Octets du fichier GeoTIFF (même contenu que WriteGeoTiff8) ; false si l'image est vide ou trop grande
bool EncodeGeoTiff8(const GeoRaster8& r, std::string& out, std::string& err);

// Image de réels de 32 bits en tuiles de 256 × 256 (T22 : levé de BathyView), écrite au fil de l'eau : une tuile en
// mémoire à la fois. Petit-boutien, Deflate avec prédicteur des réels (3), plans séparés s'il y a plusieurs bandes ;
// système projeté en mètres (GeoKeys, code EPSG), PixelIsArea. Les tuiles sans donnée partagent un seul bloc.
// TIFF classique, ou BigTIFF quand 4 Gio pourraient être dépassés.
struct GeoTiffTiles {
  int tilesX = 0, tilesY = 0;             // image de 256·tilesX × 256·tilesY pixels
  double xWest = 0, yNorth = 0;           // coin nord-ouest (m)
  double pixel = 0;                       // côté d'un pixel (m, > 0)
  int epsg = 3857;
  int bands = 1;
  float noData = -99999.f;                // valeur des pixels sans donnée, dans toutes les bandes
  int64_t dataTiles = -1;                 // tuiles avec données, au plus (choix du BigTIFF) ; -1 : toutes
  bool forceBig = false;                  // BigTIFF imposé (essais)
  std::string description;                // balise ImageDescription (UTF-8)
  std::vector<std::pair<std::string, std::string>> metadata;  // balise GDAL_METADATA (lue par GDAL, QGIS)
  std::vector<std::string> bandNames, bandUnits;              // facultatifs, une entrée par bande
};
constexpr int kGeoTiffTile = 256;
constexpr int64_t kGeoTiffMaxTiles = 2000000;  // table des tuiles bornée en mémoire

// Remplit la tuile (tx, ty) : `px` reçoit bands × 65536 valeurs, bande après bande, déjà à noData. Les tuiles sont
// demandées du nord au sud, d'ouest en est.
enum class TileFill { Data, Empty, Stop };  // Stop : arrêt (annulation, erreur), `err` rempli
using TileFillFn = std::function<TileFill(int tx, int ty, std::vector<float>& px, std::string& err)>;

// Écrit `path` (chemin UTF-8) dans un fichier voisin renommé à la fin ; false et `err` sinon, rien n'est alors laissé
bool WriteGeoTiffTiles(const std::string& path, const GeoTiffTiles& g, const TileFillFn& fill, std::string& err);

}  // namespace bathycore::geo
