// OpenBathy - libs/sonar : attributs de fond des journaux d'écran (bi, e1, e2), tâche T14f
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

// Attributs de fond d'un ping (contrat C2 § 2 : valeurs relatives, non étalonnées ; A-VALIDER Q46 c et d) :
//  - fond lu sur l'image du ping : plus fort saut de la moyenne glissante autour de la profondeur de l'appareil (même
//    détection que la hauteur du sonar latéral, venue de PersonalDepth : PickStepIndex), puis début de l'écho (premier
//    échantillon à mi-hauteur du saut) ; **contrôlé par la profondeur de l'appareil** : écart au plus
//    max(pickTolM, pickTolFrac × profondeur), sinon pas d'attribut (ping compté « en désaccord ») ;
//  - amplitude a = octet / 255 (fraction de la pleine échelle) ; r_f = portée du fond lu (le long du faisceau) ;
//  - bi (voie primaire et DownScan) : 20 log10 de la moyenne de a sur [r_f, r_f + biWindowM] (dB, relatif à la
//    pleine échelle) ;
//  - e1 (voie primaire) : moyenne de a² sur [r_f, r_f + e1WindowM], moins le niveau de la colonne d'eau (médiane de
//    a² sur [0,5 r_f, 0,9 r_f]) ; indice sans unité ;
//  - e2 (voie primaire) : carré de l'amplitude moyenne sur [2 r_f − e2LeadM, 2 r_f + e2WindowM] (double écho, fond –
//    surface – fond) au-dessus de celle des e2BaseM qui précèdent (traîne du 1er écho, longue sur fond meuble, et
//    bruit ; soustraite en amplitude, où les deux s'ajoutent) ; absent si ces fenêtres sortent de l'image du ping
//    (échelle de l'écran trop courte : petits fonds seulement). Échantillons grossiers (Ping 1D, 17,5 cm) : `e2` ne
//    dit rien de la dureté (écho d'un fond dur plus fort mais plus court ; mesuré sur HydroSim, HS-4) ;
//  - normalisation selon la profondeur (étape « depth_slope » de la recette, A-VALIDER Q46 d 1) : par voie, pente des
//    attributs en dB (bi, 10 log10 e1, 10 log10 e2) en fonction de log10(profondeur), estimée **à l'intérieur de blocs
//    de pings voisins** (où la nature du fond change peu et la profondeur un peu : une zone dure plus profonde
//    qu'une zone meuble ne fausse pas la pente), puis retirée en ramenant chaque ping à la profondeur médiane de la
//    voie ; pente gardée seulement si elle dépasse 3 écarts-types (sinon « non mesurée », rien n'est corrigé : les
//    écrans appliquent déjà en général un gain selon la profondeur). Le gain de l'écran n'est pas écrit dans les
//    journaux : il n'est pas corrigé. Les valeurs brutes restent rendues (recalculables depuis le journal).
// Les attributs ne se comparent qu'à appareil, voie, fréquence et réglages égaux. Sans wxWidgets ; messages en
// français traduits par util::Tr.
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace bathycore::sonar {

class SonarLog;

struct BottomOptions {
  double biWindowM = 0.10;    // intensité du fond : fenêtre après le début de l'écho (m le long du faisceau)
  double e1WindowM = 0.20;    // 1er écho
  double e2WindowM = 0.30;    // 2e écho, après 2 × portée du fond
  double e2LeadM = 0.05;      // 2e écho : ouverture avant 2 × portée du fond
  double e2BaseM = 0.25;      // 2e écho : niveau de base mesuré juste avant (traîne du 1er écho)
  int e2LeadMinSamples = 1;   // … ouverture d'au moins 1 échantillon et base d'au moins 3 : profil grossier
  int e2BaseMinSamples = 3;   // (Ping 1D : 200 points, 17,5 cm à 35 m), sinon la base tombe sur le 2e écho
  int e2WindowMinSamples = 4; // … et 2e écho sur au moins 4 : son front montant dure 2 échantillons (HS-4)
  double pickTolM = 0.30;     // fond lu / profondeur de l'appareil : écart admis (m)…
  double pickTolFrac = 0.10;  // … ou fraction de la profondeur, la plus grande des deux
  bool normalize = true;      // normalisation selon la profondeur (A-VALIDER Q46 d 1)
  int blockPings = 30;        // pings d'un bloc pour la pente (voie par voie)
  double slopeZ = 3.0;        // pente gardée au-delà de 3 écarts-types
};

// Raison d'un ping sans attribut
enum class BottomStatus : uint8_t {
  kOk,          // attributs calculés
  kNoDepth,     // l'appareil n'a pas trouvé le fond (profondeur 0) : ni sonde ni attribut
  kNoSamples,   // échantillons illisibles ou échelle invalide
  kNoPick,      // pas de saut net du fond sur l'image
  kDisagree,    // fond lu loin de la profondeur de l'appareil
};
const char* BottomStatusKey(BottomStatus s);  // ok, no_depth, no_samples, no_pick, disagree

constexpr float kNoAttr = std::numeric_limits<float>::quiet_NaN();

// Attributs d'un ping
struct BottomPing {
  uint32_t frame = 0;       // indice dans SonarLog::Frames()
  uint16_t channel = 0;     // voie du journal
  uint8_t chan = 255;       // code de voie C2
  double fKHz = std::numeric_limits<double>::quiet_NaN();
  int64_t logUs = 0;        // heure du journal (SonarLog::UtcUs ; date inconnue : heure relative)
  double deviceM = std::numeric_limits<double>::quiet_NaN();  // profondeur de l'appareil sous le transducteur
  double pickM = std::numeric_limits<double>::quiet_NaN();    // portée du fond lu sur l'image
  BottomStatus status = BottomStatus::kNoSamples;
  float biRaw = kNoAttr, e1Raw = kNoAttr, e2Raw = kNoAttr;  // sans normalisation
  float bi = kNoAttr, e1 = kNoAttr, e2 = kNoAttr;           // normalisées (= brutes si pente non mesurée)
};

// Pente d'un attribut selon la profondeur (dB par décade de profondeur)
struct DepthSlope {
  bool known = false;  // gardée (et appliquée)
  double slopeDb = 0;  // estimée (même non gardée)
  double sigmaDb = -1; // écart-type ; -1 : non estimée (trop peu de pings ou de variation de profondeur)
  int blocks = 0;      // blocs utilisés
  int pings = 0;       // pings utilisés (après rejet des écarts)
};

// Bilan d'une voie
struct BottomChannel {
  uint16_t channel = 0;
  uint8_t chan = 255;
  double fKHz = std::numeric_limits<double>::quiet_NaN();
  double refDepthM = std::numeric_limits<double>::quiet_NaN();  // profondeur de référence (médiane)
  uint64_t pings = 0, ok = 0, noDepth = 0, noSamples = 0, noPick = 0, disagree = 0, e2InRange = 0;
  DepthSlope bi, e1, e2;
};

struct BottomResult {
  std::vector<BottomPing> pings;       // voies 0 et 2, dans l'ordre du journal
  std::vector<BottomChannel> channels;  // voies présentes, croissantes
};

// Détection du fond de PersonalDepth (hauteur du sonar latéral) sur un profil depuis le transducteur : plus fort saut
// de la moyenne sur k = max(3, n / 150) échantillons, entre 0,5 et 1,5 fois `depthM` (> 0), sinon dans la première
// moitié ; indice du saut, -1 si aucun saut net. `pr` : n valeurs 0–255, pas `dr` (m).
int PickStepIndex(const float* pr, int n, double dr, float depthM);

// Attributs bruts d'un ping : échantillons `s` (n octets, du haut `upperM` au bas `lowerM` de l'image), profondeur
// de l'appareil `deviceM` (sous le transducteur ; NaN ou ≤ 0 : inconnue) ; `downScan` : bi seulement. Remplit
// status, pickM, biRaw, e1Raw, e2Raw (et bi, e1, e2 = brutes).
void PingBottom(const uint8_t* s, int n, double upperM, double lowerM, double deviceM, bool downScan,
                const BottomOptions& o, BottomPing& out);

// Attributs des voies primaire (0) et DownScan (2) d'un journal indexé (SonarLog::BuildIndex fait), normalisés
// selon `o` ; false si le journal n'a aucune de ces voies
bool ReadBottomAttributes(SonarLog& log, const BottomOptions& o, BottomResult& r);

// Normalisation selon la profondeur des pings d'une voie (indices `idx` dans `pings`) ; rend la référence et les
// pentes (appelée par ReadBottomAttributes ; exposée pour les essais)
void NormalizeByDepth(std::vector<BottomPing>& pings, const std::vector<size_t>& idx, const BottomOptions& o,
                      BottomChannel& ch);

}  // namespace bathycore::sonar
