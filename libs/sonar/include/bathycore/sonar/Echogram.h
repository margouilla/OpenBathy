// OpenBathy - libs/sonar : échogramme d'un journal d'écran en relecture (tâche T14g)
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

// Échogramme (A-VALIDER Q46 b 1) : image d'une voie d'un journal sur un intervalle de temps, rééchantillonnée à la
// taille demandée — temps de gauche à droite (une colonne = un intervalle de temps égal), ordonnée de haut en bas
// (profondeur sous le transducteur pour les voies 0, 1, 2 ; distance signée pour le latéral : bâbord négatif en
// haut, tribord positif en bas, comme les échantillons de la voie combinée 5).
//  - une colonne prend les pings de son intervalle (au plus `maxPingsPerColumn`, pris à intervalles réguliers :
//    vue d'ensemble d'un long journal sans tout relire) et garde le **maximum** (un écho fin ne disparaît pas) ;
//    sans ping, le ping le plus proche de son milieu s'il est à moins de 1,5 intervalle médian (zoom : pings
//    étirés), sinon « sans donnée » ;
//  - une ligne prend les échantillons de sa tranche d'ordonnée, maximum aussi ; hors de l'image du ping : « sans
//    donnée » ;
//  - voies 0, 1, 2 : **fond de l'écran** (profondeur du journal, trait plein) et **fond lu sur l'image** (saut de
//    PersonalDepth puis front à mi-hauteur, PingBottom de BottomAttributes, trait pointillé : une colonne sur deux)
//    du ping le plus proche du milieu de la colonne, un pixel d'épaisseur ;
//  - image en indices : niveaux 0 à kEchoLevels − 1, puis « sans donnée » et les deux traits ; trois palettes
//    (grise, ambre proche des écrans, nuit rouge sur noir) donnent les couleurs (PNG indexé de libs/util).
// Lecture par SonarLog (index fait) ; ni wxWidgets ni fichier écrit ; messages en français traduits par util::Tr.
#pragma once

#include "bathycore/sonar/BottomAttributes.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace bathycore::sonar {

class SonarLog;
struct SonarFrame;

// Indices de l'image
constexpr int kEchoLevels = 250;            // niveaux d'intensité 0 à 249 (octet du journal × 249 / 255)
constexpr uint8_t kEchoNoData = 250;        // sans donnée
constexpr uint8_t kEchoDeviceLine = 251;    // fond de l'écran
constexpr uint8_t kEchoPickLine = 252;      // fond lu sur l'image
constexpr int kEchoColors = 253;            // couleurs de la palette

enum class EchoPalette : uint8_t { kGray, kAmber, kNight };
const char* EchoPaletteKey(EchoPalette p);                    // gray, amber, night
bool ParseEchoPalette(const std::string& key, EchoPalette& p);
// Couleurs (kEchoColors × 3 octets, RVB) d'une palette
void EchoPaletteRgb(EchoPalette p, uint8_t rgb[kEchoColors * 3]);

// Heure d'une trame (µs) : date du journal + heure relative si la date est connue, sinon heure relative seule
// (même règle que BottomPing::logUs)
int64_t EchoTimeUs(const SonarLog& log, const SonarFrame& fr);

// Résumé d'une voie (liste des journaux de la page)
struct EchoChannelInfo {
  uint16_t channel = 0;     // voie du journal
  uint8_t chan = 255;       // code C2
  uint64_t pings = 0;
  int64_t t0Us = 0, t1Us = 0;  // premier et dernier ping (EchoTimeUs)
  double topM = 0;          // ordonnée la plus haute des images (m ; latéral : −portée)
  double bottomM = 0;       // ordonnée la plus basse (m ; portée la plus longue)
  double fKHz = std::numeric_limits<double>::quiet_NaN();  // fréquence la plus fréquente
  uint16_t samples = 0;     // échantillons par ping (le plus grand)
  double pingS = 0;         // intervalle médian entre pings (s)
};
// Voies présentes (croissantes) d'un journal indexé
std::vector<EchoChannelInfo> EchogramChannels(const SonarLog& log);

struct EchogramRequest {
  uint16_t channel = 0;          // voie du journal
  int64_t t0Us = 0, t1Us = 0;    // intervalle (EchoTimeUs), t1 > t0
  int width = 0, height = 0;     // pixels (1 à 4096)
  double topM = 0, bottomM = 0;  // ordonnées du haut et du bas de l'image (m), bottomM > topM
  bool lines = true;             // fonds (voies 0, 1, 2)
  int maxPingsPerColumn = 4;
  BottomOptions bottom;          // détection du fond lu sur l'image
};

struct EchogramImage {
  int width = 0, height = 0;
  std::vector<uint8_t> px;       // indices, ligne par ligne, du haut
  uint64_t pingsRead = 0;        // pings lus
  int columns = 0;               // colonnes avec un ping
  int deviceLine = 0, pickLine = 0;  // colonnes avec chaque trait
};

// Image d'une voie ; false et `err` (traduit) si la demande est invalide ou la voie absente
bool RenderEchogram(SonarLog& log, const EchogramRequest& rq, EchogramImage& out, std::string& err);

// Ping de la voie le plus proche de l'heure t (EchoTimeUs) : indice dans log.Frames(), -1 si la voie est absente
long long EchoNearestFrame(const SonarLog& log, uint16_t channel, int64_t tUs);

// Point d'une route de pings (T16 : curseur partagé avec la carte) : heure du journal (µs), position WGS84 (degrés)
struct EchoRoutePoint {
  int64_t tUs = 0;
  double lat = 0, lon = 0;
};
// Point de la route le plus proche de (lat, lon) : indice, -1 si la route est vide ou si aucun point n'est à moins de
// `maxM` mètres ; `distM` : distance (plan local, mètres par degré de libs/sonar). Points de position non finie
// ignorés. À égalité de distance : le premier.
long long EchoNearestPosition(const std::vector<EchoRoutePoint>& route, double lat, double lon, double maxM,
                              double& distM);

}  // namespace bathycore::sonar
