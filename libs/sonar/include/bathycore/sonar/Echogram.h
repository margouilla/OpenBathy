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
// T19d : le même rendu sert aux pings reçus en direct (LiveEchogram : derniers pings de chaque voie gardés en mémoire,
// sonars au protocole Ping) ; RenderEchogramPings est le seul calcul de l'image, appelé par les deux.
#pragma once

#include "bathycore/sonar/BottomAttributes.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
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
// Ordonnées des pings de la voie dont l'heure est dans [t0Us, t1Us] (T19j : échelle automatique sur la vue), mêmes
// règles que EchoChannelInfo::topM / bottomM ; false : aucun ping d'échelle valide dans l'intervalle
bool EchoRange(const SonarLog& log, uint16_t channel, int64_t t0Us, int64_t t1Us, double& topM, double& bottomM);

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

// Ping d'une voie pour le rendu (journal ou direct) : échantillons du haut `upperM` au bas `lowerM` de son image (m ;
// latéral combiné : −portée, +portée), fond de l'appareil `deviceM` (NaN : inconnu)
struct EchoPing {
  const uint8_t* samples = nullptr;
  int n = 0;
  double upperM = 0, lowerM = 0;
  double deviceM = std::numeric_limits<double>::quiet_NaN();
};
// Ping k de la voie (k : rang dans `times`) ; false : ping inutilisable (sauté)
using EchoPingFn = std::function<bool(size_t k, EchoPing& p)>;
// Calcul de l'image (seule implémentation, RenderEchogram et LiveEchogram) : `times` croissantes (µs), `chan` code C2
// de la voie (traits des voies 0, 1, 2 ; voie 3 en distance négative) ; `rq.channel` n'est pas lu. false et `err` :
// demande invalide, voie vide
bool RenderEchogramPings(const std::vector<int64_t>& times, uint8_t chan, const EchoPingFn& pingAt,
                         const EchogramRequest& rq, EchogramImage& out, std::string& err);

// Ping reçu en direct (T19d) : heure (µs UTC), voie (code C2 : 0 sondeur, 5 latéral réuni), échelle des échantillons,
// fond de l'appareil, fréquence ; position du point de navigation si elle est connue (curseur)
struct LiveEchoPing {
  int64_t tUs = 0;
  uint8_t chan = 0;
  double upperM = 0, lowerM = 0;
  double deviceM = std::numeric_limits<double>::quiet_NaN();
  double fKHz = std::numeric_limits<double>::quiet_NaN();
  std::vector<uint8_t> samples;
  bool navOk = false;
  double lat = 0, lon = 0;   // position du ping (degrés)
  bool transducer = false;   // position du transducteur (bras de levier appliqué), sinon du point de navigation
  double headingRad = std::numeric_limits<double>::quiet_NaN();  // cap au ping (fauchée, Q66 b) ; NaN : inconnu
};

// Échogramme en direct : derniers pings de chaque voie, au plus `maxBytes` d'échantillons en tout (les plus anciens
// oubliés d'abord, toutes voies confondues) ; rendu par RenderEchogramPings comme un journal. Voie désignée par son
// code C2 (`EchogramRequest::channel`, `EchoChannelInfo::channel` = `chan`). Pas de verrou (l'appelant en met un).
class LiveEchogram {
 public:
  explicit LiveEchogram(size_t maxBytes = size_t(32) << 20) : maxBytes_(maxBytes) {}
  // Ping ajouté ; écarté (false) s'il est plus ancien que le dernier de sa voie, sans échantillon ou d'échelle invalide
  bool Push(LiveEchoPing p);
  std::vector<EchoChannelInfo> Channels() const;
  bool Render(const EchogramRequest& rq, EchogramImage& out, std::string& err) const;
  // Ping de la voie le plus proche de t (nullptr : voie vide)
  const LiveEchoPing* Nearest(uint8_t chan, int64_t tUs) const;
  // Pings de la voie autour du plus proche de t : `half` de chaque côté au plus (T19e : hauteur au-dessus du fond)
  std::vector<LiveEchoPing> Around(uint8_t chan, int64_t tUs, size_t half) const;
  // Ordonnées des pings de la voie dans [t0Us, t1Us] (comme EchoRange) ; false : aucun ping
  bool Range(uint8_t chan, int64_t t0Us, int64_t t1Us, double& topM, double& bottomM) const;
  uint64_t Pings() const;    // pings gardés
  size_t Bytes() const { return bytes_; }
  uint64_t Dropped() const { return dropped_; }  // pings oubliés (mémoire)
  uint64_t Refused() const { return refused_; }  // pings écartés (heure, échelle)

 private:
  struct Channel {
    std::deque<LiveEchoPing> pings;
  };
  std::map<uint8_t, Channel> ch_;
  size_t maxBytes_;
  size_t bytes_ = 0;
  uint64_t dropped_ = 0, refused_ = 0;
};

// Ping de la voie le plus proche de l'heure t (EchoTimeUs) : indice dans log.Frames(), -1 si la voie est absente
long long EchoNearestFrame(const SonarLog& log, uint16_t channel, int64_t tUs);

// Point d'une route de pings (T16 : curseur partagé avec la carte) : heure du journal (µs), position WGS84 (degrés) ;
// sonar latéral (A-VALIDER Q66 b) : portée de la fauchée de chaque bord (m ; 0 : aucune) et cap (non fini : direction
// de la route, comme la mosaïque)
struct EchoRoutePoint {
  int64_t tUs = 0;
  double lat = 0, lon = 0;
  double portM = 0, starboardM = 0;
  double headingRad = std::numeric_limits<double>::quiet_NaN();
};
// Point de la route le plus proche de (lat, lon) : indice, -1 si la route est vide ou si aucun point n'est à moins de
// `maxM` mètres ; `distM` : distance (plan local, mètres par degré de libs/sonar). Points de position non finie
// ignorés. À égalité de distance : le premier.
long long EchoNearestPosition(const std::vector<EchoRoutePoint>& route, double lat, double lon, double maxM,
                              double& distM);

// Cap au point k de la route : celui du point, sinon direction de la route sur ± 5 m (comme la mosaïque ; au moins 2 m
// entre les extrémités) ; false : inconnu
bool EchoRouteHeading(const std::vector<EchoRoutePoint>& route, size_t k, double& headingRad);

// Fauchée d'un ping de sonar latéral (Q66 b) : portée de chaque bord tirée des limites de l'image (voie 5 réunie :
// moitié de l'étendue de chaque côté ; voie 3 bâbord, 4 tribord : un seul bord) ; false (portées nulles) : autre voie
// ou portée invraisemblable (0,5 à 2 000 m)
bool EchoSwathOf(uint8_t chan, double upperM, double lowerM, double& portM, double& starboardM);
// Ping dont la fauchée couvre (lat, lon) (Q66 b) : point à moins de la portée du bord, en travers du cap, et dans la
// bande du ping le long de la route (moitié de l'écart aux pings voisins, élargie en virage à cette distance ; voisin
// à plus de 5 m ignoré ; 0,25 m au moins). Plusieurs : le plus proche de la position du ping (`distM`). -1 : aucun.
// Cap inconnu : direction de la route sur ± 5 m (au moins 2 m entre les extrémités, sinon ping ignoré).
long long EchoSwathPosition(const std::vector<EchoRoutePoint>& route, double lat, double lon, double& distM);
// Passages dont la fauchée couvre (lat, lon) (T19k, A-VALIDER Q72 c) : même recherche ; un passage = pings couvrants
// séparés de moins de 20 pings, représenté par le plus proche ; dans l'ordre de la route
struct EchoSwathPass {
  size_t index = 0;    // ping
  double distM = 0;    // distance du point à la position du ping
  double acrossM = 0;  // distance en travers du cap (bâbord < 0)
};
std::vector<EchoSwathPass> EchoSwathPasses(const std::vector<EchoRoutePoint>& route, double lat, double lon);

}  // namespace bathycore::sonar
