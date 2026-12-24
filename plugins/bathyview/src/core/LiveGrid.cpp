// OpenBathy - BathyView : mise en grille du direct de HydroBridge (consigne T07a, A-VALIDER Q29)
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

#include "LiveGrid.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#include "BathyDb.h"
#include "Lang.h"
#include "WebMerc.h"

namespace pd {

int LiveGridLevel(double stepM, double lat) {
  if (!(stepM > 0)) stepM = 5;
  // pixel au niveau z : g0 / 2^z (m) ; niveau dont le pixel est le plus proche du pas (échelle logarithmique)
  const double g0 = 2 * M_PI * 6378137.0 / kTileSize * std::cos(lat * M_PI / 180.0);
  const int z = static_cast<int>(std::lround(std::log2(g0 / stepM)));
  return std::max(kDbMinLevel, std::min(kDbMaxLevel, z));
}

void LiveGrid::add(double lon, double lat, double z) {
  if (!std::isfinite(lon) || !std::isfinite(lat) || !std::isfinite(z) || std::fabs(lat) > 85.0) return;
  double gx, gy;
  LonLatToPixel(level_, lon, lat, gx, gy);
  const uint64_t k = Key(static_cast<int64_t>(std::floor(gx)), static_cast<int64_t>(std::floor(gy)));
  Acc& a = acc_[k];
  a.sum += z;
  ++a.n;
  ++soundings_;
  dirty_.insert(k);
}

LivePixel LiveGrid::pixelOf(uint64_t k, const Acc& a) const {
  LivePixel p;
  p.x = static_cast<int64_t>(static_cast<uint32_t>(k));
  p.y = static_cast<int64_t>(k >> 32);
  p.z = static_cast<float>(a.sum / a.n);
  p.n = a.n;
  return p;
}

static void SortPixels(std::vector<LivePixel>& v) {
  std::sort(v.begin(), v.end(),
            [](const LivePixel& a, const LivePixel& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
}

std::vector<LivePixel> LiveGrid::take() {
  std::vector<LivePixel> out;
  out.reserve(dirty_.size());
  for (uint64_t k : dirty_) {
    auto it = acc_.find(k);
    if (it != acc_.end()) out.push_back(pixelOf(k, it->second));
  }
  dirty_.clear();
  SortPixels(out);
  return out;
}

void LiveGrid::restore(const std::vector<LivePixel>& px) {
  for (const auto& p : px) dirty_.insert(Key(p.x, p.y));
}

std::vector<LivePixel> LiveGrid::all() const {
  std::vector<LivePixel> out;
  out.reserve(acc_.size());
  for (const auto& kv : acc_) out.push_back(pixelOf(kv.first, kv.second));
  SortPixels(out);
  return out;
}

int64_t LiveTideSteps::MinuteOf(int64_t tUs) {
  const int64_t s = tUs >= 0 ? tUs / 1000000 : -((-tUs + 999999) / 1000000);
  return s >= 0 ? s / 60 : -((-s + 59) / 60);
}

bool LiveTideSteps::at(int64_t tUs, double& h) const {
  const int64_t m0 = MinuteOf(tUs);
  auto a = h_.find(m0), b = h_.find(m0 + 1);
  if (a == h_.end() || b == h_.end() || !std::isfinite(a->second) || !std::isfinite(b->second)) return false;
  const double f = static_cast<double>(tUs - m0 * 60000000) / 60e6;  // 0 … 1
  h = a->second + (b->second - a->second) * f;
  return true;
}

void LiveTideSteps::forgetBefore(int64_t minute) { h_.erase(h_.begin(), h_.lower_bound(minute)); }

bool IsLiveSource(const DbSource& d, std::string* session) {
  const std::string pre = kLivePathPrefix;
  if (d.path.compare(0, pre.size(), pre) != 0) return false;
  if (session) *session = d.path.substr(pre.size());
  return true;
}

std::vector<int64_t> StaleClassSources(const std::vector<DbSource>& sources, const std::string& session,
                                       const std::vector<std::string>& listed) {
  std::vector<int64_t> out;
  if (listed.empty() || session.empty()) return out;
  for (const DbSource& d : sources) {
    std::string s;
    if (!IsClassesSource(d) || !IsLiveSource(d, &s) || s != session) continue;
    const std::string p = "\n" + d.params + "\n";
    bool kept = false;
    for (const std::string& id : listed) kept = kept || p.find("\nproduct=" + id + "\n") != std::string::npos;
    if (!kept) out.push_back(d.id);
  }
  return out;
}

bool IsSimulatedSource(const DbSource& d) {
  // réglages « clé=valeur » d'une ligne chacun
  const std::string& p = d.params;
  size_t k = 0;
  while (k < p.size()) {
    size_t e = p.find('\n', k);
    if (e == std::string::npos) e = p.size();
    if (p.compare(k, e - k, "simulated=1") == 0) return true;
    k = e + 1;
  }
  return false;
}

static std::tm UtcOf(int64_t us) {
  const time_t t = static_cast<time_t>(us / 1000000);
  std::tm u{};
#ifdef _WIN32
  gmtime_s(&u, &t);
#else
  gmtime_r(&t, &u);
#endif
  return u;
}

std::string LiveSourceDate(int64_t startUs) {
  const std::tm u = UtcOf(startUs);
  char b[32];
  std::snprintf(b, sizeof b, "%04d-%02d-%02d", u.tm_year + 1900, u.tm_mon + 1, u.tm_mday);
  return b;
}

std::string LiveSourceName(int64_t startUs, bool simulated, bool noTide) {
  return SessionSourceName(tr("Direct"), startUs, simulated, noTide);
}

std::string SessionSourceName(const std::string& prefix, int64_t startUs, bool simulated, bool noTide) {
  const std::tm u = UtcOf(startUs);
  char b[32];
  std::snprintf(b, sizeof b, "%02d:%02d", u.tm_hour, u.tm_min);
  std::string n = prefix + " " + LiveSourceDate(startUs) + " " + b;
  if (simulated) n += " SIMULATION";
  if (noTide) n += std::string(" (") + tr("sans marée") + ")";
  return n;
}

}  // namespace pd
