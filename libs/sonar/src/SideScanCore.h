// OpenBathy - libs/sonar : cœur commun de la mosaïque de sonar latéral (post-traitement et direct)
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

// En-tête interne (non installé) : étapes de BuildSideScanMosaic extraites sans changer un calcul (T19a), pour
// qu'une seule implémentation serve à la mosaïque de post-traitement (SideScan.cpp, tout le journal) et à la
// mosaïque au fil des pings (LiveSideScan.cpp, fenêtre d'égalisation passée) :
//   - PickBottom : hauteur au-dessus du fond lue sur l'image d'un ping ;
//   - MedianAltitude : médiane glissante de ces hauteurs (sinon de la profondeur de l'écran) ;
//   - PingBins : moyenne de chaque tranche de 1 m de distance au sol d'un ping ;
//   - EqualizeFactors : facteurs d'égalisation, poids, tranches hors de portée et rayures, à partir des sommes de la
//     fenêtre ;
//   - PingFootprint : empreinte le long de la route (écart au ping suivant, virage) ;
//   - PlaceSamples : rééchantillonnage au sol et ajout à la mosaïque ;
//   - MosaicStretch : étirement 2–98 % et emprise.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"

namespace bathycore::sonar::detail {

constexpr double kFt = 0.3048;
constexpr double kDegM = 111194.92664;  // mètres par degré (sphère de rayon moyen)
constexpr int kAltHalf = 12;            // demi-fenêtre de la médiane des hauteurs (pings)
constexpr int kMaxBins = 1024;          // tranches de 1 m par bord prises en compte

// Ping du sonar latéral (journal ou direct)
struct Ping {
  long long dataPos = 0;  // position des données dans le fichier (journal)
  int32_t e = 0, n = 0, ms = 0;
  uint8_t posCode = 0;    // codage de e, n (SonarFrame::posCode)
  uint32_t frame = 0;     // trame du journal (indice dans la liste des trames latérales de la lecture)
  float depthM = 0;       // profondeur de l'écran (0 : inconnue)
  float rangeM = 0;       // portée par bord
  float cog = 0, head = 0;
  uint16_t samples = 0;   // échantillons (deux bords)
  float pick = 0;         // hauteur au-dessus du fond lue sur l'image (premier écho), 0 : non trouvée
  int64_t utc = 0;        // heure du ping (µs)
  // calculés
  double x = 0, y = 0, hdg = 0, h = 0, s = 0;
  bool ok = false;
};

// Ping du sonar latéral d'une trame (voie 5, échantillons et portée plausibles) ; `range` : portée par bord (m, en
// double comme le calcul de BathyView) ; false sinon
constexpr int kSideScanChannel = 5;
bool SideScanPingOf(const SonarLog& log, const SonarFrame& fr, Ping& p, double& range);

// Premier écho du fond sur l'image du ping (deux bords de n échantillons) ; hauteur (m), 0 si aucun saut net
float PickBottom(const uint8_t* dd, int n, double range, float depthM);

// Hauteur au-dessus du fond du ping central : médiane des hauteurs lues sur l'image des pings [lo, hi[ (au moins 5),
// sinon des profondeurs de l'écran ; `at(k)` rend le ping k. Renvoie vrai si la hauteur vient de l'image.
template <class At>
bool MedianAltitude(size_t lo, size_t hi, const At& at, std::vector<float>& w, std::vector<float>& wp, double& h) {
  w.clear();
  wp.clear();
  for (size_t k = lo; k < hi; ++k) {
    const Ping& q = at(k);
    if (q.depthM > 0) w.push_back(q.depthM);
    if (q.pick > 0) wp.push_back(q.pick);
  }
  if (wp.size() >= 5) {
    std::nth_element(wp.begin(), wp.begin() + wp.size() / 2, wp.end());
    h = wp[wp.size() / 2];
    return true;
  }
  if (!w.empty()) {
    std::nth_element(w.begin(), w.begin() + w.size() / 2, w.end());
    h = w[w.size() / 2];
  }
  return false;
}

// Moyenne de chaque tranche de 1 m de distance au sol (par bord : out[side * nb + b], 0 = vide) d'un ping de
// `samples` échantillons (deux bords), portée `rangeM`, hauteur `h` ; bs, bn : tampons de 2 × nb
void PingBins(const uint8_t* dd, int samples, double rangeM, double h, int nb, uint8_t* out, std::vector<double>& bs,
              std::vector<double>& bn);

// Facteurs d'un ping placé (par bord et par tranche)
struct EqFactors {
  int nbc = 0;  // tranches prises en compte : min(nb, kMaxBins)
  float fac[2][kMaxBins];  // facteur d'égalisation
  float wq[2][kMaxBins];   // poids (force du signal)
  bool on[2][kMaxBins];    // tranche placée
};

// Facteurs à partir des sommes de la fenêtre (wSum, wN : 2 × nb) ; `bc` : moyennes par tranche du ping (rayures ;
// nullptr : pas de correction des rayures)
void EqualizeFactors(const double* wSum, const double* wN, int nb, bool equalize, const uint8_t* bc, EqFactors& f);

// Empreinte le long de la route vers le ping `q` (suivant, sinon précédent ; nullptr : aucun)
void PingFootprint(const Ping& p, const Ping* q, double& dAlong, double& dHdg);

// Rééchantillonnage au sol du ping `p` (données dd ; d0, d2 : pings voisins de même taille, sinon nullptr) et ajout
// à `mm` (et à `cls`, mosaïque grossière de l'estimation du décalage) ; transducteur au point (p.x, p.y) décalé de
// offF vers l'avant et offS vers tribord ; cs : tampon
void PlaceSamples(const Ping& p, const uint8_t* dd, const uint8_t* d0, const uint8_t* d2, double pix,
                  const EqFactors& f, double offF, double offS, double dAlong, double dHdg, SideScanMosaic* mm,
                  SideScanMosaic* cls, std::vector<double>& cs);

// Pixels, emprise et étirement 2–98 % de la mosaïque (champs pixels, lonMin… latMax, lo, hi de `info`)
void MosaicStretch(const SideScanMosaic& m, SideScanInfo& info);

}  // namespace bathycore::sonar::detail
