// OpenBathy - libs/sonar : classes de fond non supervisées d'après la force de l'écho, tâche T19i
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
//
// Classes d'écho, **pas une nature de fond** (A-VALIDER Q73) : rangées de l'écho le plus faible au plus fort, sans nom ;
// l'utilisateur les nomme. Étude et mesures : docs/hydrobridge/taches/T19i-etude.md.
//  - sonar latéral : amplitude moyenne par tranche de 1 m de distance au sol, relue dans le journal **sans
//    égalisation** (celle de la mosaïque efface les fonds) ; loi du niveau selon l'angle et la distance oblique
//    **commune aux deux bords et à tous les journaux du groupe**, estimée à l'intérieur de tronçons de 10 m pour que
//    la répartition des fonds n'y entre pas ; contraste entre fonds ramené au même à toutes les distances ; distances noyées dans le bruit et verticale écartées ;
//  - texture du latéral (A-VALIDER Q75) : écart-type des variations de 0,6 à 5 m en travers et le long de la route,
//    divisé par l'amplitude moyenne, lissé sur 15 m ; niveau et texture sont rapportés chacun à leur bruit (écart entre
//    mailles proches). Deux classes peuvent donc avoir le même niveau ;
//  - sans latéral : sondeur, moyenne de bi et de e1 (dB) ; le long de la route seulement, sans texture. e2 n'entre pas
//    dans le calcul (aucun gain mesuré) ;
//  - mailles de 5 m, k-moyennes (exactes sans texture ; sinon départs tirés d'une suite fixe : même résultat à chaque
//    calcul) ; maille proche d'une limite : « Indéterminé ».
// Le gain de l'écran n'est pas écrit dans les journaux : un saut est signalé, jamais corrigé.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/sonar/SideScan.h"

namespace bathycore::sonar {

constexpr int kSeabedMinClasses = 2, kSeabedMaxClasses = 6;
constexpr uint8_t kSeabedUnknown = 255;  // image des classes : « Indéterminé » ; 0 : sans donnée ; 1… : classe

enum class SeabedSource : uint8_t { kSideScan, kSounder };
const char* SeabedSourceKey(SeabedSource s);  // sidescan, sounder

// Niveaux d'un journal, à appareil, fréquence et portée constants
struct SeabedLevels {
  struct Ping {
    int64_t logUs = 0;
    double lat = 0, lon = 0, headingRad = 0;
    float altitudeM = 0;
    float water = 0;       // latéral : niveau moyen de la colonne d'eau (0 – 255) ; NaN : non mesuré
    float level = 0;       // latéral : niveau moyen du fond (0 – 255) ; sondeur : (bi + e1) / 2, dB
    uint32_t first = 0;    // latéral : 1re tranche dans `bins` (bâbord puis tribord, `count` par bord)
    uint16_t count = 0;
  };
  SeabedSource source = SeabedSource::kSideScan;
  std::string device;      // format et variante du journal (« SL3 », « Humminbird helix »…)
  double fKHz = 0;         // 0 : inconnue
  double rangeM = 0;       // latéral : portée par bord ; sondeur : 0 (sans effet)
  double sampleM = 0;      // sondeur : pas médian des échantillons
  std::vector<Ping> pings;
  std::vector<uint16_t> bins;  // amplitude moyenne × 256 par tranche de 1 m au sol ; 0 : vide
  std::vector<uint16_t> across, along;  // latéral, mêmes tranches : variations en travers, le long de la route (écart
                                        // quadratique moyen d'amplitude × 256 ; 0 : non mesuré)
  std::vector<int64_t> jumpsUs;  // heures du journal où le niveau saute d'un coup
};
// Mêmes appareil, fréquence et portée (à 5 % près) : classes comparables
bool SameSeabedGroup(const SeabedLevels& a, const SeabedLevels& b);

struct SeabedReadOptions {
  SideScanOptions side;        // navigation, bras de levier ou décalage (mosaïque non calculée)
  double maxSampleM = 0.02;    // sondeur : pas plus grand refusé
  double warnSampleM = 0.01;   // … averti
  double jumpDb = 2.0;         // saut de niveau signalé
};
enum class SeabedReadStatus : uint8_t {
  kOk,
  kError,    // journal illisible, annulé… (`err`)
  kNoData,   // ni latéral ni sondeur exploitable
  kCoarse,   // sondeur aux échantillons trop espacés (`sampleM`)
};
// Un élément par portée du latéral (portées de moins de 60 pings laissées), ou un seul pour le sondeur
SeabedReadStatus ReadSeabedLevels(const std::string& path, const SeabedReadOptions& o, std::vector<SeabedLevels>& out,
                                  double& sampleM, std::string& err, const std::function<void(float)>& progress = nullptr,
                                  const std::atomic<bool>* cancel = nullptr);

struct SeabedMapOptions {
  int classes = 4;
  double cellM = 5.0;
  double margin = 0.10;       // « Indéterminé » : à moins de cette part de l'écart entre deux classes voisines
  int minSamples = 12;        // latéral : tranches par maille ; sondeur : minPings
  int minPings = 3;
  double textureWeight = 0.8;  // latéral : poids de la texture, le niveau valant 1, chacun rapporté à son bruit ; 0 : sans
};
struct SeabedClass {
  double levelDb = 0;         // niveau moyen, relatif à la moyenne du groupe
  // texture par rapport à la moyenne du groupe, en écarts-types du bruit de la mesure ; NaN : non mesurée
  double texture = std::numeric_limits<double>::quiet_NaN();
  uint64_t cells = 0;
  double areaM2 = 0;
};
// Texture d'une classe par rapport à la moyenne du groupe : « smooth » (lisse), « medium », « strong » (marquée) ;
// vide : non mesurée
const char* SeabedTextureKey(double texture);

// Avertissements (A-VALIDER Q74 ; seuils mesurés : docs/hydrobridge/taches/T19i-etude.md § 7)
constexpr double kSeabedUniformDb = 1.5;   // écart de niveau entre deux classes : au-dessous, fond peut-être uniforme
constexpr double kSeabedTextureGap = 4.0;  // … et textures de deux classes plus proches que cet écart (en bruits)
constexpr double kSeabedDepthRatio = 2.0;  // grande profondeur / petite : au-dessus, classes moins sûres
struct SeabedMap {
  std::vector<SeabedClass> classes;  // écho le plus faible d'abord
  uint64_t cells = 0, unknown = 0;   // mailles renseignées, dont « Indéterminé »
  double cellM = 0;
  geo::GeoRaster8 raster;            // une valeur par maille
  std::vector<float> levelDb;        // niveau de chaque maille (NaN : sans donnée)
  double twoClassDb = 0;             // écart de niveau si le fond était coupé en deux classes (tout nombre demandé)
  double textureGap = 0;             // de même pour la texture, en écarts-types du bruit ; 0 : non mesurée
  double depthRatio = 1;             // hauteur d'eau sous l'appareil : 95e centile / 5e centile
  bool uniform() const { return twoClassDb < kSeabedUniformDb && textureGap < kSeabedTextureGap; }
  bool depthVaries() const { return depthRatio > kSeabedDepthRatio; }
};
// Classes d'un groupe (SameSeabedGroup) ; false si trop peu de mailles pour `classes` ou emprise trop grande
bool ClassifySeabed(const std::vector<const SeabedLevels*>& logs, const SeabedMapOptions& o, SeabedMap& m,
                    std::string& err, const std::atomic<bool>* cancel = nullptr);

// Image agrandie `k` fois (mailles répétées : tuiles sans trou ni mélange)
geo::GeoRaster8 EnlargeSeabedRaster(const geo::GeoRaster8& r, int k);

// k-moyennes exactes à une dimension : centres croissants de `k` classes (moins si trop peu de valeurs distinctes)
std::vector<double> KMeans1D(const std::vector<double>& v, int k);

}  // namespace bathycore::sonar
