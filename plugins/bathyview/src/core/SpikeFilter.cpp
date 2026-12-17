// OpenBathy - BathyView : filtre des sondes aberrantes à l'import (pics le long des routes)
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

#include "SpikeFilter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>

#include "Lang.h"
#include "PointCloud.h"

namespace pd {

namespace {

constexpr double kMad = 1.4826;  // écart absolu médian -> écart type d'une loi normale

double Median(std::vector<double>& v, size_t a, size_t b) {  // [a, b)
  const size_t k = a + (b - a) / 2;
  std::nth_element(v.begin() + (long)a, v.begin() + (long)k, v.begin() + (long)b);
  return v[k];
}

using Clock = std::chrono::steady_clock;

}  // namespace

bool SpikeParams::operator==(const SpikeParams& o) const {
  return on == o.on && along == o.along && cross == o.cross && rel == o.rel && abs == o.abs && madK == o.madK &&
         slopeK == o.slopeK && window == o.window && cellM == o.cellM && gapM == o.gapM;
}

SpikeFilter::SpikeFilter(const SpikeParams& p, double midLat, double nn50, double gap95) : p_(p) {
  p_.window = std::max(7, std::min(101, p_.window | 1));
  h_ = p_.window / 2;
  kx_ = PointCloud::kQ * 111320.0 * std::max(0.01, std::cos(midLat * 3.14159265358979323846 / 180.0));
  ky_ = PointCloud::kQ * 110540.0;
  const double nn = nn50 > 0 ? nn50 : 2.0;
  nn_ = nn;
  st_.gapM = p_.gapM > 0 ? p_.gapM : std::max(20.0, std::min(500.0, 10.0 * nn));
  st_.cellM = p_.cellM > 0 ? p_.cellM : std::max(2.0, std::min(1000.0, std::max(4.0 * nn, 0.5 * gap95)));
  // cases de la surface : ~64 octets chacune pendant la passe 1 ; moins en 32 bits (OpenCPN Windows)
  maxCells_ = sizeof(void*) == 4 ? (size_t)1 << 20 : (size_t)1 << 23;
}

double SpikeFilter::distM(const Pt& a, const Pt& b) const {
  return std::hypot((double)(a.qlon - b.qlon) * kx_, (double)(a.qlat - b.qlat) * ky_);
}

SpikeFilter::Along SpikeFilter::decideAlong(const Pt* pts, size_t n, size_t i) {
  const double gap = st_.gapM;
  size_t a = i, b = i;
  for (int c = 0; c < h_ && a > 0 && distM(pts[a - 1], pts[a]) <= gap; ++c) --a;
  for (int c = 0; c < h_ && b + 1 < n && distM(pts[b], pts[b + 1]) <= gap; ++c) ++b;
  const size_t m = b - a + 1;
  if (m < 7) return {false, false};
  // abscisse le long de la route (m), 0 à la sonde i
  ws_.assign(m, 0.0);
  for (size_t j = i; j > a; --j) ws_[j - 1 - a] = ws_[j - a] - distM(pts[j - 1], pts[j]);
  for (size_t j = i; j < b; ++j) ws_[j + 1 - a] = ws_[j - a] + distM(pts[j], pts[j + 1]);
  // pente le long de la route : médiane des pentes entre sondes consécutives (une rafale de B pics n'en fausse que
  // B + 1 : robuste tant que la rafale tient dans moins de la moitié de la fenêtre)
  wz_.clear();
  for (size_t j = 0; j + 1 < m; ++j) {
    const double d = ws_[j + 1] - ws_[j];
    if (d > 0.05) wz_.push_back(((double)pts[a + j + 1].z - (double)pts[a + j].z) / d);
  }
  const double slope = wz_.size() >= 3 ? Median(wz_, 0, wz_.size()) : 0.0;
  // écarts à la droite de pente `slope` : centre robuste et dispersion
  wr_.resize(m);
  for (size_t j = 0; j < m; ++j) wr_[j] = (double)pts[a + j].z - slope * ws_[j];
  wz_ = wr_;
  const double c0 = Median(wz_, 0, m);
  for (size_t j = 0; j < m; ++j) wz_[j] = std::fabs(wr_[j] - c0);
  const double mad = kMad * Median(wz_, 0, m);
  const double ds = (ws_[m - 1] - ws_[0]) / (double)(m - 1);
  const double tol = p_.abs + p_.rel * std::max(0.0, c0) + p_.madK * mad + p_.slopeK * std::fabs(slope) * ds;
  return {true, std::fabs((double)pts[i].z - c0) > tol};
}

uint64_t SpikeFilter::cellKey(double x, double y) const {
  const int64_t cx = (int64_t)std::floor(x / st_.cellM), cy = (int64_t)std::floor(y / st_.cellM);
  return ((uint64_t)(uint32_t)(int32_t)cx << 32) | (uint32_t)(int32_t)cy;
}

void SpikeFilter::accumulate(const Pt& p) {
  const double x = p.qlon * kx_, y = p.qlat * ky_;
  Acc& c = acc_[cellKey(x, y)];
  c.sx += x;
  c.sy += y;
  c.sz += p.z;
  ++c.n;
  if (acc_.size() > maxCells_) coarsen();
}

void SpikeFilter::coarsen() {  // cases deux fois plus grandes (sommes additives)
  st_.cellM *= 2;
  std::unordered_map<uint64_t, Acc> next;
  next.reserve(acc_.size() / 3);
  for (const auto& kv : acc_) {
    const int32_t cx = (int32_t)(uint32_t)(kv.first >> 32), cy = (int32_t)(uint32_t)kv.first;
    const uint64_t k = ((uint64_t)(uint32_t)(cx >> 1) << 32) | (uint32_t)(cy >> 1);
    Acc& o = next[k];
    o.sx += kv.second.sx;
    o.sy += kv.second.sy;
    o.sz += kv.second.sz;
    o.n += kv.second.n;
  }
  acc_.swap(next);
}

void SpikeFilter::pushBlock(const PointCloud& in, PointCloud* out, bool final) {
  // par paquets de 65 536 sondes : le tampon reste petit quel que soit le bloc lu (mémoire en 32 bits)
  const size_t kSub = (size_t)1 << 16;
  for (size_t c0 = 0; c0 < in.size(); c0 += kSub) {
    const size_t c1 = std::min(in.size(), c0 + kSub);
    for (size_t k = c0; k < c1; ++k) buf_.push_back({in.qlon[k], in.qlat[k], in.z[k]});
    decide(out, false);
  }
  if (final) decide(out, true);
}

// Rend les verdicts des sondes du tampon qui ont leur contexte (toutes si final) ; out nul : relevé de la surface
void SpikeFilter::decide(PointCloud* out, bool final) {
  const auto t0 = Clock::now();
  const size_t n = buf_.size();
  const size_t limit = final ? n : (n > (size_t)h_ ? n - (size_t)h_ : decided_);
  for (size_t i = decided_; i < limit; ++i) {
    const Along r = p_.along ? decideAlong(buf_.data(), n, i) : Along{false, false};
    const Pt& pt = buf_[i];
    if (surveying_) {
      if (!r.reject && (r.tested || !p_.along)) accumulate(pt);
      continue;
    }
    uint8_t f = kSoundKept;
    ++st_.seen;
    if (r.tested) ++st_.alongTested;
    if (r.reject) {
      f = kSoundAlong;
      ++st_.along;
    } else if (surveyed_) {
      bool tested = false;
      if (crossReject(pt, tested)) { f = kSoundCross; ++st_.cross; }
      if (tested) ++st_.crossTested;
    }
    if (!out) continue;
    out->qlon.push_back(pt.qlon);
    out->qlat.push_back(pt.qlat);
    out->z.push_back(pt.z);
    out->flag.push_back(f);
  }
  decided_ = std::max(decided_, limit);
  if (final) {
    buf_.clear();
    decided_ = 0;
  } else if (decided_ > (size_t)h_) {  // contexte gauche : h_ sondes décidées
    buf_.erase(buf_.begin(), buf_.begin() + (long)(decided_ - (size_t)h_));
    decided_ = (size_t)h_;
  }
  st_.seconds += std::chrono::duration<double>(Clock::now() - t0).count();
}

void SpikeFilter::survey(const PointCloud& blk) {
  if (!p_.cross) return;
  surveying_ = true;
  pushBlock(blk, nullptr, false);
}

void SpikeFilter::endSurvey() {
  if (!p_.cross) return;
  surveying_ = true;
  decide(nullptr, true);
  surveying_ = false;
  const auto t0 = Clock::now();
  // plan ajusté (moindres carrés pondérés) aux moyennes des 3 × 3 cases autour de chaque case ; une passe de
  // rejet des cases écartées (une route en double écho dans une case ne fausse pas le plan de ses voisines)
  const double cell = st_.cellM;
  planes_.clear();
  planes_.reserve(acc_.size());
  struct Nb { double x, y, z, w; bool in; };
  std::vector<Nb> nb;
  std::vector<double> tmp;
  for (const auto& kv : acc_) {
    const int32_t cx = (int32_t)(uint32_t)(kv.first >> 32), cy = (int32_t)(uint32_t)kv.first;
    const Acc& c0 = kv.second;
    const double X = c0.sx / c0.n, Y = c0.sy / c0.n;
    nb.clear();
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        const uint64_t k = ((uint64_t)(uint32_t)(cx + dx) << 32) | (uint32_t)(cy + dy);
        auto it = acc_.find(k);
        if (it == acc_.end()) continue;
        const Acc& c = it->second;
        nb.push_back({c.sx / c.n - X, c.sy / c.n - Y, c.sz / c.n, std::min(64.0, (double)c.n), true});
      }
    if (nb.size() < 4) continue;
    double a = 0, bx = 0, by = 0;
    bool ok = false;
    auto fit = [&]() -> bool {
      double S = 0, Sx = 0, Sy = 0, Sxx = 0, Sxy = 0, Syy = 0, Sz = 0, Sxz = 0, Syz = 0;
      int used = 0;
      for (const Nb& q : nb) {
        if (!q.in) continue;
        ++used;
        S += q.w; Sx += q.w * q.x; Sy += q.w * q.y;
        Sxx += q.w * q.x * q.x; Sxy += q.w * q.x * q.y; Syy += q.w * q.y * q.y;
        Sz += q.w * q.z; Sxz += q.w * q.x * q.z; Syz += q.w * q.y * q.z;
      }
      if (used < 4) return false;
      const double det = S * (Sxx * Syy - Sxy * Sxy) - Sx * (Sx * Syy - Sxy * Sy) + Sy * (Sx * Sxy - Sxx * Sy);
      // cases alignées (une seule route) : pas de plan, pas d'essai entre routes
      if (!(det > 1e-3 * S * S * S * cell * cell * cell * cell)) return false;
      a = (Sz * (Sxx * Syy - Sxy * Sxy) - Sx * (Sxz * Syy - Sxy * Syz) + Sy * (Sxz * Sxy - Sxx * Syz)) / det;
      bx = (S * (Sxz * Syy - Sxy * Syz) - Sz * (Sx * Syy - Sxy * Sy) + Sy * (Sx * Syz - Sxz * Sy)) / det;
      by = (S * (Sxx * Syz - Sxz * Sxy) - Sx * (Sx * Syz - Sxz * Sy) + Sz * (Sx * Sxy - Sxx * Sy)) / det;
      return true;
    };
    if (!fit()) continue;
    tmp.clear();
    for (const Nb& q : nb) tmp.push_back(std::fabs(q.z - (a + bx * q.x + by * q.y)));
    const double s0 = kMad * Median(tmp, 0, tmp.size());
    const double lim = std::max(3.0 * s0, p_.abs + 0.5 * p_.rel * std::fabs(a));
    bool dropped = false;
    for (Nb& q : nb)
      if (std::fabs(q.z - (a + bx * q.x + by * q.y)) > lim) { q.in = false; dropped = true; }
    ok = !dropped || fit();
    if (!ok) continue;
    double sw = 0, sr = 0;
    for (const Nb& q : nb)
      if (q.in) {
        const double r = q.z - (a + bx * q.x + by * q.y);
        sw += q.w;
        sr += q.w * r * r;
      }
    const double rough = std::sqrt(sr / std::max(1e-9, sw));
    // pente : la sonde peut être n'importe où dans sa case, le relief s'y écarte du plan (bords des pentes)
    const double tol = p_.abs + p_.madK * rough + p_.slopeK * std::hypot(bx, by) * cell * 0.25;
    planes_.push_back({kv.first, (float)(X - cx * cell), (float)(Y - cy * cell), (float)a, (float)bx, (float)by,
                       (float)tol});
  }
  st_.cells = acc_.size();
  std::unordered_map<uint64_t, Acc>().swap(acc_);
  std::sort(planes_.begin(), planes_.end(), [](const Plane& u, const Plane& v) { return u.key < v.key; });
  surveyed_ = true;
  st_.seconds += std::chrono::duration<double>(Clock::now() - t0).count();
}

bool SpikeFilter::crossReject(const Pt& p, bool& tested) const {
  tested = false;
  const double x = p.qlon * kx_, y = p.qlat * ky_;
  const uint64_t k = cellKey(x, y);
  auto it = std::lower_bound(planes_.begin(), planes_.end(), k,
                             [](const Plane& q, uint64_t key) { return q.key < key; });
  if (it == planes_.end() || it->key != k) return false;
  tested = true;
  const int32_t cx = (int32_t)(uint32_t)(k >> 32), cy = (int32_t)(uint32_t)k;
  const double dx = x - (cx * st_.cellM + it->xc), dy = y - (cy * st_.cellM + it->yc);
  const double pred = it->a + it->bx * dx + it->by * dy;
  const double tol = it->tol + p_.rel * std::max(0.0, pred);
  return std::fabs((double)p.z - pred) > tol;
}

void SpikeFilter::classify(const PointCloud& in, PointCloud& out) {
  surveying_ = false;
  pushBlock(in, &out, false);
  out.computeBounds();
}

void SpikeFilter::endClassify(PointCloud& out) {
  surveying_ = false;
  decide(&out, true);
  out.computeBounds();
}

void SpikeFilter::run(PointCloud& pc) {
  // par paquets d'un million de sondes : même chemin que la lecture par blocs, verdicts rangés dans pc.flag
  const size_t n = pc.size(), kChunk = (size_t)1 << 20;
  auto chunk = [&](size_t c0) {
    PointCloud b;
    const size_t c1 = std::min(n, c0 + kChunk);
    b.qlon.assign(pc.qlon.begin() + (long)c0, pc.qlon.begin() + (long)c1);
    b.qlat.assign(pc.qlat.begin() + (long)c0, pc.qlat.begin() + (long)c1);
    b.z.assign(pc.z.begin() + (long)c0, pc.z.begin() + (long)c1);
    return b;
  };
  if (p_.cross) {
    for (size_t c0 = 0; c0 < n; c0 += kChunk) survey(chunk(c0));
    endSurvey();
  }
  std::vector<uint8_t> flags;
  flags.reserve(n);
  PointCloud out;
  auto take = [&]() {
    flags.insert(flags.end(), out.flag.begin(), out.flag.end());
    out.qlon.clear(); out.qlat.clear(); out.z.clear(); out.flag.clear();
  };
  for (size_t c0 = 0; c0 < n; c0 += kChunk) {
    classify(chunk(c0), out);
    take();
  }
  endClassify(out);  // dernières sondes, retenues pour la fenêtre
  take();
  pc.flag.swap(flags);
}

std::string SpikeFilter::describe() const {
  char b[256];
  std::snprintf(b, sizeof b, pd::tr("seuil %.0f %% de la profondeur + %.1f m, fenêtre de %d sondes, case de %.0f m"),
                p_.rel * 100.0, p_.abs, p_.window, st_.cellM);
  return b;
}

}  // namespace pd
