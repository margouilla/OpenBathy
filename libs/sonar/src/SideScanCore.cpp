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

// Étapes de BuildSideScanMosaic extraites telles quelles (T19a) : mêmes opérations dans le même ordre, pour que la
// mosaïque de post-traitement reste identique bit pour bit (empreintes T14a, T14d, T14g) ; voir SideScanCore.h.
#include "SideScanCore.h"

#include "bathycore/sonar/BottomAttributes.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar::detail {

namespace {
constexpr float kTarget = 100.f;  // niveau moyen après égalisation
}  // namespace

// Premier écho du fond sur l'image du ping (bedpick) : la colonne d'eau est
// sombre, le fond clair ; on cherche le plus fort saut de la moyenne des deux
// bords autour de la profondeur du journal (0,5 à 1,5 fois), sinon dans la
// première moitié de la portée. Renvoie la hauteur (m), 0 si aucun saut net.
float PickBottom(const uint8_t* dd, int n, double range, float depthM) {
  if (n < 32) return 0.f;
  const double dr = range / n;
  std::vector<float> pr(n);
  for (int j = 0; j < n; ++j) pr[j] = 0.5f * (dd[n - 1 - j] + dd[n + j]);  // depuis la verticale
  // détection partagée avec les attributs de fond (T14f) : même calcul qu'avant
  const int bj = PickStepIndex(pr.data(), n, dr, depthM);
  if (bj < 0) return 0.f;
  return (float)(bj * dr);
}

void PingBins(const uint8_t* dd, int samples, double rangeM, double h, int nb, uint8_t* out, std::vector<double>& bs,
              std::vector<double>& bn) {
  bs.assign(2 * (size_t)nb, 0.0);
  bn.assign(2 * (size_t)nb, 0.0);
  const int n = samples / 2;
  const double dr = rangeM / n, hh = h;
  for (int side = 0; side < 2; ++side)
    for (int j = 0; j < n; ++j) {
      const double r = (j + 0.5) * dr;
      if (r <= hh * 1.02) continue;
      const int b = std::min(nb - 1, (int)std::sqrt(r * r - hh * hh));
      bs[side * nb + b] += side == 0 ? dd[n - 1 - j] : dd[n + j];
      bn[side * nb + b] += 1;
    }
  for (int k = 0; k < 2 * nb; ++k)
    if (bn[k] > 0) out[k] = (uint8_t)std::max(1.0, std::min(255.0, std::round(bs[k] / bn[k])));
}

void EqualizeFactors(const double* wSum, const double* wN, int nb, bool equalize, const uint8_t* bc, EqFactors& f) {
  // facteurs d'égalisation et tranches hors de portée
  const int nbc = std::min(nb, kMaxBins);
  f.nbc = nbc;
  for (int side = 0; side < 2; ++side) {
    // moyennes de la fenêtre ; plancher de bruit = médiane du dernier
    // cinquième des tranches renseignées (plateau plat hors de portée)
    double w[kMaxBins];
    int last = -1, bmax = 0;
    double mx = 0;
    for (int b = 0; b < nbc; ++b) {
      w[b] = wN[side * nb + b] > 0 ? wSum[side * nb + b] / wN[side * nb + b] : 0;
      if (w[b] > 0) last = b;
      if (w[b] > mx) { mx = w[b]; bmax = b; }
    }
    double floorN = 0;
    bool cut = false;
    if (equalize && last > 10) {
      std::vector<double> tail;
      for (int b = last - (last + 1) / 5; b <= last; ++b)
        if (w[b] > 0) tail.push_back(w[b]);
      if (!tail.empty()) {
        std::nth_element(tail.begin(), tail.begin() + tail.size() / 2, tail.end());
        floorN = tail[tail.size() / 2];
        cut = mx > 2.5 * floorN;  // signal nettement au-dessus du bruit
      }
    }
    const double limit = floorN + 0.15 * (mx - floorN);
    bool beyond = false;  // au-delà de la portée utile : le reste du bord est coupé
    for (int b = 0; b < nbc; ++b) {
      f.fac[side][b] = 1.f;
      f.wq[side][b] = 1.f;
      f.on[side][b] = true;
      if (!equalize) continue;
      // recouvrements : la partie au signal fort (près de la route)
      // l'emporte sur les bords faibles et bruités des lignes voisines
      if (mx > floorN) f.wq[side][b] = (float)std::min(1.0, std::max(0.03, (w[b] - floorN) / (mx - floorN)));
      if (cut && b > bmax && w[b] < limit) beyond = true;
      f.on[side][b] = !beyond && w[b] >= 2.0;
      if (f.on[side][b]) f.fac[side][b] = (float)std::min(4.0, std::max(0.25, kTarget / w[b]));
    }
  }
  // rayures : gain d'un ping plus fort ou plus faible que ses voisins
  // (réglage automatique du sondeur, roulis) ; rapport médian entre les
  // tranches du ping et la moyenne de la fenêtre, ramené à 1
  if (bc) {
    std::vector<float> rr;
    for (int side = 0; side < 2; ++side) {
      rr.clear();
      for (int b = 0; b < nbc; ++b) {
        const double w = wN[side * nb + b] > 0 ? wSum[side * nb + b] / wN[side * nb + b] : 0;
        if (f.on[side][b] && bc[side * nb + b] && w > 0) rr.push_back((float)(bc[side * nb + b] / w));
      }
      if (rr.size() < 5) continue;
      std::nth_element(rr.begin(), rr.begin() + rr.size() / 2, rr.end());
      const float g = std::min(2.f, std::max(0.5f, rr[rr.size() / 2]));
      for (int b = 0; b < nbc; ++b) f.fac[side][b] /= g;
    }
  }
}

void PingFootprint(const Ping& p, const Ping* q, double& dAlong, double& dHdg) {
  dAlong = 0;
  dHdg = 0;
  if (q) {
    dAlong = std::hypot(q->x - p.x, q->y - p.y);
    dHdg = std::fabs(std::remainder(q->hdg - p.hdg, 2 * M_PI));
  }
  dAlong = std::min(dAlong, 4.0);  // saut de position (GPS perdu) : pas de traînée
  dHdg = std::min(dHdg, 0.2);
}

void PlaceSamples(const Ping& p, const uint8_t* dd, const uint8_t* d0, const uint8_t* d2, double pix,
                  const EqFactors& f, double offF, double offS, double dAlong, double dHdg, SideScanMosaic* mm,
                  SideScanMosaic* cls, std::vector<double>& cs) {
  // parasites (autres sondeurs, canaux du même appareil) : traits brefs
  // sur un seul ping ; médiane de chaque échantillon avec les pings voisins
  auto sample = [&](int k) -> float {
    if (!d0 || !d2) return dd[k];
    const uint8_t a = d0[k], b = dd[k], e = d2[k];
    return (float)std::max(std::min(a, b), std::min(std::max(a, b), e));
  };
  const int nbc = f.nbc;
  const double fx = std::sin(p.hdg), fy = std::cos(p.hdg);  // avant
  const double sx = std::cos(p.hdg), sy = -std::sin(p.hdg);  // tribord
  // position de la sonde : antenne GPS + décalage (avant, tribord)
  const double tx = p.x + offF * fx + offS * sx, ty = p.y + offF * fy + offS * sy;
  const int n = p.samples / 2;
  const double dr = p.rangeM / n, hh = p.h;
  // rééchantillonnage au sol : pas de pix / 2 ; chaque pas prend la
  // moyenne des échantillons obliques qu'il couvre (loin de la verticale,
  // plusieurs par pas) ou l'interpolation entre les deux plus proches (près
  // de la verticale, où un échantillon s'étale sur plusieurs pas)
  const double gs = 0.5 * pix;
  cs.assign((size_t)n + 1, 0.0);
  for (int side = 0; side < 2; ++side) {
    const double sg = side == 0 ? -1.0 : 1.0;
    cs[0] = 0;
    for (int j = 0; j < n; ++j) cs[j + 1] = cs[j] + sample(side == 0 ? n - 1 - j : n + j);
    // valeur moyenne entre les positions continues u0 < u1 (en échantillons,
    // l'échantillon j couvrant [j, j + 1[)
    auto meanAt = [&](double u0, double u1) -> double {
      u0 = std::max(0.0, u0);
      u1 = std::min((double)n, u1);
      if (u1 - u0 < 1.0) {  // moins d'un échantillon : interpolation au centre
        const double u = 0.5 * (u0 + u1) - 0.5;
        const int j = std::max(0, std::min(n - 2, (int)std::floor(u)));
        const double t = std::min(1.0, std::max(0.0, u - j));
        return (cs[j + 1] - cs[j]) * (1 - t) + (cs[j + 2] - cs[j + 1]) * t;
      }
      auto at = [&](double u) {  // somme de 0 à u
        const int j = std::min(n - 1, (int)u);
        return cs[j] + (cs[j + 1] - cs[j]) * (u - j);
      };
      return (at(u1) - at(u0)) / (u1 - u0);
    };
    const double rMin = hh * 1.02, rMax = p.rangeM;
    if (rMax <= rMin) continue;
    const double gMax = std::sqrt(rMax * rMax - hh * hh);
    for (double g = std::sqrt(rMin * rMin - hh * hh) + 0.5 * gs; g < gMax; g += gs) {
      const int b = std::min(nbc - 1, (int)g);
      if (!f.on[side][b]) continue;
      const double ga = g - 0.5 * gs, gb = g + 0.5 * gs;
      const double r0 = std::sqrt(ga * ga + hh * hh), r1 = std::sqrt(gb * gb + hh * hh);
      const float v = (float)meanAt(r0 / dr, r1 / dr) * f.fac[side][b];
      const double cx = tx + sg * g * sx, cy = ty + sg * g * sy;
      // poids : force du signal ; près de la verticale (incidence presque
      // normale, image peu contrastée) les lignes voisines l'emportent
      float wk = f.wq[side][b] * f.wq[side][b];
      if (g < 0.7 * hh) wk *= 0.05f;
      const double along = dAlong + g * dHdg;
      const int na = std::min(16, std::max(1, (int)std::ceil(along / pix)));
      for (int a = 0; a < na; ++a) {
        const double ua = (na > 1 ? (double)a / na : 0.0) * along;
        if (mm) mm->add(cx + ua * fx, cy + ua * fy, v, wk);
        if (cls && wk > 0.2f) cls->add(cx + ua * fx, cy + ua * fy, v, 1.f);
      }
    }
  }
}

void MosaicStretch(const SideScanMosaic& m, SideScanInfo& info) {
  std::vector<long long> hist(4096, 0);
  info.pixels = 0;
  info.lonMin = info.latMin = 1e9;
  info.lonMax = info.latMax = -1e9;
  m.forEach([&](double lon, double lat, float v) {
    ++info.pixels;
    ++hist[(size_t)std::min(4095.f, std::max(0.f, v * 8.f))];
    info.lonMin = std::min(info.lonMin, lon); info.lonMax = std::max(info.lonMax, lon);
    info.latMin = std::min(info.latMin, lat); info.latMax = std::max(info.latMax, lat);
  });
  long long acc = 0;
  const long long a2 = (long long)(0.02 * info.pixels), a98 = (long long)(0.98 * info.pixels);
  bool loSet = false;
  for (size_t k = 0; k < hist.size(); ++k) {
    acc += hist[k];
    if (!loSet && acc > a2) { info.lo = k / 8.0; loSet = true; }
    if (acc > a98) { info.hi = (k + 1) / 8.0; break; }
  }
  if (info.hi <= info.lo) info.hi = info.lo + 1;
}

}  // namespace bathycore::sonar::detail
