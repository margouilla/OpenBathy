// OpenBathy - HydroBridge : écart temporel entre deux chemins d'un même transducteur (information seulement)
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

#include "process/PathOffset.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hb::process {

namespace {

constexpr int64_t kMs = 1000000LL;
constexpr int64_t kNeighbourNs = 2000000000LL;  // voisins pris pour la médiane
constexpr int64_t kCoarseNs = 50 * kMs, kFineNs = 5 * kMs;
constexpr int kFineSteps = 10;

// Mesures de la fenêtre, aberrantes retirées
std::vector<DepthSample> Clean(const std::vector<DepthSample>& s, int64_t endNs, const PathOffsetOptions& o) {
  std::vector<DepthSample> w;
  for (const auto& x : s)
    if (x.recv > endNs - o.windowNs && x.recv <= endNs) w.push_back(x);
  std::vector<DepthSample> out;
  std::vector<double> nb;
  for (size_t i = 0; i < w.size(); ++i) {
    nb.clear();
    const size_t lo = i >= 2 ? i - 2 : 0, hi = std::min(w.size() - 1, i + 2);
    for (size_t j = lo; j <= hi; ++j)
      if (j != i && std::llabs(w[j].recv - w[i].recv) <= kNeighbourNs) nb.push_back(w[j].z);
    if (nb.size() >= 2) {
      std::sort(nb.begin(), nb.end());
      const size_t n = nb.size();
      const double med = n % 2 ? nb[n / 2] : 0.5 * (nb[n / 2 - 1] + nb[n / 2]);
      if (std::fabs(w[i].z - med) > o.outlierM) continue;
    }
    out.push_back(w[i]);
  }
  return out;
}

class Smoother {
 public:
  Smoother(const std::vector<DepthSample>& s, const std::vector<double>& table) : s_(s), w_(table) {}
  // Valeur lissée à `t` ; false si les mesures proches pèsent moins de 0,5
  bool at(int64_t t, double& v) const {
    const int64_t half = static_cast<int64_t>(w_.size() - 1) * kMs;
    auto it = std::lower_bound(s_.begin(), s_.end(), t - half,
                               [](const DepthSample& x, int64_t m) { return x.recv < m; });
    double sw = 0, sz = 0;
    for (; it != s_.end() && it->recv <= t + half; ++it) {
      const int64_t d = std::llabs(it->recv - t);
      const double w = w_[static_cast<size_t>((d + kMs / 2) / kMs)];
      sw += w;
      sz += w * it->z;
    }
    if (sw < 0.5) return false;
    v = sz / sw;
    return true;
  }

 private:
  const std::vector<DepthSample>& s_;
  const std::vector<double>& w_;
};

}  // namespace

bool EstimatePathOffset(const std::vector<DepthSample>& a, const std::vector<DepthSample>& b, int64_t endNs,
                        const PathOffsetOptions& o, PathOffsetResult& out) {
  out = PathOffsetResult();
  if (o.sigmaNs < kMs || o.gridNs <= 0 || o.windowNs <= 0) return false;
  const std::vector<DepthSample> ca = Clean(a, endNs, o), cb = Clean(b, endNs, o);
  if (ca.size() < 2 || cb.size() < 2) return false;
  // noyau gaussien tronqué à 3 σ, une valeur par milliseconde
  const int64_t halfMs = 3 * o.sigmaNs / kMs;
  std::vector<double> table(static_cast<size_t>(halfMs + 1));
  const double sigmaMs = double(o.sigmaNs) / double(kMs);
  for (size_t k = 0; k < table.size(); ++k) table[k] = std::exp(-0.5 * (double(k) / sigmaMs) * (double(k) / sigmaMs));
  const Smoother sa(ca, table), sb(cb, table);
  // grille : de la fin de la fenêtre (moins 3 σ) vers son début (plus 3 σ)
  const int64_t half = halfMs * kMs;
  std::vector<std::pair<int64_t, double>> grid;
  for (int64_t g = endNs - half; g >= endNs - o.windowNs + half; g -= o.gridNs) {
    double v = 0;
    if (sa.at(g, v)) grid.emplace_back(g, v);
  }
  if (grid.empty()) return false;
  // écart quadratique moyen (moyenne retirée) entre a et b décalé de tau ; nombre de points
  const auto score = [&](int64_t tau, double& s) {
    double sum = 0, sum2 = 0;
    int n = 0;
    for (const auto& gv : grid) {
      double v = 0;
      if (!sb.at(gv.first - tau, v)) continue;
      const double d = gv.second - v;
      sum += d;
      sum2 += d * d;
      ++n;
    }
    if (n < o.minPoints || n == 0) return 0;
    const double m = sum / n;
    s = std::max(0.0, sum2 / n - m * m);
    return n;
  };
  int64_t best = 0;
  double bestS = std::numeric_limits<double>::infinity();
  int bestN = 0;
  for (int64_t tau = -o.maxLagNs; tau <= o.maxLagNs; tau += kCoarseNs) {
    double s = 0;
    const int n = score(tau, s);
    if (n > 0 && s < bestS) {
      bestS = s;
      best = tau;
      bestN = n;
    }
  }
  if (bestN == 0) return false;
  const int64_t coarse = best;
  double fine[2 * kFineSteps + 1];
  bool have[2 * kFineSteps + 1];
  for (int k = -kFineSteps; k <= kFineSteps; ++k) {
    double s = 0;
    const int n = score(coarse + k * kFineNs, s);
    have[k + kFineSteps] = n > 0;
    fine[k + kFineSteps] = s;
    if (n > 0 && s < bestS) {
      bestS = s;
      best = coarse + k * kFineNs;
      bestN = n;
    }
  }
  // parabole par les voisins à ±5 ms
  const int64_t kb = (best - coarse) / kFineNs + kFineSteps;
  double off = 0;
  if (kb > 0 && kb < 2 * kFineSteps && have[kb - 1] && have[kb + 1]) {
    const double s0 = fine[kb - 1], s1 = fine[kb], s2 = fine[kb + 1];
    const double den = s0 - 2 * s1 + s2;
    if (den > 0) off = std::max(-0.5, std::min(0.5, 0.5 * (s0 - s2) / den));
  }
  out.lagNs = best + std::llround(off * double(kFineNs));
  out.points = bestN;
  out.residualM = std::sqrt(bestS);
  double m = 0;
  for (const auto& gv : grid) m += gv.second;
  m /= double(grid.size());
  double var = 0;
  for (const auto& gv : grid) var += (gv.second - m) * (gv.second - m);
  out.signalM = std::sqrt(var / double(grid.size()));
  out.valid = out.points >= o.minPoints && std::llabs(out.lagNs) <= o.maxLagNs - 100 * kMs &&
              out.signalM >= o.minSignalM && out.residualM <= o.maxResidualRatio * out.signalM;
  return true;
}

}  // namespace hb::process
