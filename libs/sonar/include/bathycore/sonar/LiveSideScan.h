// OpenBathy - libs/sonar : mosaïque de sonar latéral au fil des pings (direct), égalisation causale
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

// Tâche T19a (V3, conception de HydroBridge § 7.3 « mosaïque en direct ») : version au fil des pings de
// BuildSideScanMosaic. Mêmes étapes, même code (SideScanCore : hauteur lue sur l'image, moyennes par tranche de 1 m
// au sol, égalisation, rayures, parasites, rééchantillonnage au sol, empreinte), mais :
//   - les pings arrivent un par un (Push), avec leur navigation (point de navigation, cap, roulis, tangage) ; le
//     bras de levier du transducteur est appliqué comme pour une navigation donnée (T14d) ;
//   - l'égalisation d'un ping se fait sur une fenêtre de pings **passés** (pastPings) et, si on le demande, de
//     quelques pings suivants (aheadPings, 0 par défaut : causale) ;
//   - un ping est placé avec un retard fixe de D = 12 + max(1, aheadPings) pings : la hauteur au-dessus du fond est
//     la médiane sur ± 12 pings comme en post-traitement, et la médiane des parasites a besoin du ping suivant ;
//   - repère local fixé au premier ping (ou donné), pas du pixel fixé au premier ping (ou donné) ;
//   - les blocs de 128 × 128 pixels qu'aucun ping n'a touchés depuis settlePings pings placés sont « réglés » :
//     TakeSettled les rend une fois (puis de nouveau s'ils sont retouchés, au passage d'une autre ligne).
// Avec pastPings = aheadPings = 150, la même navigation, le même repère et le même pas, la mosaïque est identique
// bit pour bit à celle de BuildSideScanMosaic (essai sonar_live). Sans wxWidgets.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"

namespace bathycore::sonar {

class SonarLog;
struct SonarFrame;

struct LiveSideScanOptions {
  double pixel = 0;         // pas de la mosaïque (m) ; 0 : portée du premier ping / 400, de 0,1 à 1 m
  bool equalize = true;     // égalisation selon la distance au sol
  bool bedpick = true;      // hauteur au-dessus du fond lue sur l'image (sinon profondeur de l'écran)
  bool destripe = true;     // rayures
  int pastPings = 150;      // fenêtre d'égalisation : pings qui précèdent le ping placé (1 à 5000)
  int aheadPings = 0;       // pings qui le suivent (0 à 1000 ; 0 : égalisation causale)
  double lever[3] = {0, 0, 0};  // transducteur / point de navigation (m) : avant, tribord, bas
  bool hasOrigin = false;   // repère local donné (sinon : premier ping placé)
  double lon0 = 0, lat0 = 0;
  int settlePings = 100;    // bloc réglé : pas touché depuis tant de pings placés
};

// Ping du sonar latéral reçu en direct (ou relu d'un journal par LivePingOf)
struct LivePing {
  int64_t tUs = 0;          // heure du ping (µs)
  double rangeM = 0;        // portée par bord (m)
  float depthM = 0;         // profondeur de l'écran sous le transducteur (m ; 0 : inconnue)
  const uint8_t* data = nullptr;  // échantillons : bâbord (du loin vers le centre) puis tribord (du centre vers le loin)
  int samples = 0;          // nombre total (pair, deux bords)
  bool navOk = false;       // navigation connue à l'heure du ping
  NavState nav;             // point de navigation ; cap inconnu : direction de la route passée
};

struct LiveSideScanStats {
  long long pings = 0;           // pings acceptés
  long long rejected = 0;        // pings refusés (taille, portée)
  long long placed = 0;          // pings placés
  long long picked = 0;          // hauteur lue sur l'image
  long long navMissing = 0;      // sans navigation
  long long headingFromTrack = 0;  // cap tiré de la route passée
  long long attitudeMissing = 0;   // roulis ou tangage inconnus (comptés nuls)
  long long settledBlocks = 0;     // blocs rendus par TakeSettled (avec les reprises)
  int delayPings = 0;              // retard de placement D
  long long kept = 0;              // pings gardés en mémoire (après le dernier ajout)
  double pixel = 0;                // pas de la mosaïque (m)
};

class LiveSideScan {
 public:
  explicit LiveSideScan(const LiveSideScanOptions& o = LiveSideScanOptions());
  ~LiveSideScan();
  LiveSideScan(const LiveSideScan&) = delete;
  LiveSideScan& operator=(const LiveSideScan&) = delete;
  // Ajoute un ping (données copiées) ; place ceux dont le retard est écoulé. false : ping refusé
  bool Push(const LivePing& p);
  // Fin du levé : place les pings restants (fenêtre tronquée à la fin, comme le post-traitement)
  void Finish();
  const SideScanMosaic& Mosaic() const;
  const LiveSideScanStats& Stats() const;
  // Blocs (clés SideScanMosaic::Key) réglés depuis le dernier appel ; `all` : tous ceux qui ont changé
  std::vector<int64_t> TakeSettled(bool all = false);
  // Pixels, emprise et étirement 2–98 % de la mosaïque actuelle (champs pixels, lonMin… latMax, lo, hi)
  void Stretch(SideScanInfo& info) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Ping du sonar latéral d'une trame de journal (voie 5, échantillons et portée plausibles), sans navigation ; les
// données restent celles du journal (valides jusqu'à la trame suivante). false sinon
bool LivePingOf(SonarLog& log, const SonarFrame& fr, LivePing& p);

}  // namespace bathycore::sonar
