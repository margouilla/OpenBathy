// OpenBathy - libs/sonar : navigation des pings d'un journal (journal de l'écran ou HydroBridge)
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

// TrackNavigation et LeverArmNE ; LogNavigation est dans SideScan.cpp (même calcul que la mosaïque).
#include "bathycore/sonar/Navigation.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace bathycore::sonar {

namespace {
constexpr double kDeg = 3.14159265358979323846 / 180.0;

// Interpolation d'un angle (degrés) par le plus court chemin
double MixAngleDeg(double a, double b, double w) {
  double d = std::remainder(b - a, 360.0);
  double v = a + w * d;
  if (v < 0) v += 360.0;
  if (v >= 360.0) v -= 360.0;
  return v;
}
}  // namespace

TrackNavigation::TrackNavigation(std::vector<TrackPoint> points, const TimeAlignResult& align, int64_t maxGapUs)
    : p_(std::move(points)), align_(align), maxGapUs_(maxGapUs) {
  std::stable_sort(p_.begin(), p_.end(), [](const TrackPoint& a, const TrackPoint& b) { return a.tUs < b.tUs; });
}

bool TrackNavigation::At(int64_t logUs, NavState& out) const {
  if (p_.empty()) return false;
  const int64_t t = align_.GnssUs(logUs);
  auto it = std::lower_bound(p_.begin(), p_.end(), t, [](const TrackPoint& a, int64_t x) { return a.tUs < x; });
  const TrackPoint* a = nullptr;
  const TrackPoint* b = nullptr;
  if (it != p_.end() && it->tUs == t) {
    a = b = &*it;
  } else {
    if (it == p_.end() || it == p_.begin()) return false;  // jamais d'extrapolation
    b = &*it;
    a = &*(it - 1);
    if (b->tUs - a->tUs > maxGapUs_) return false;
  }
  const double w = b == a ? 0.0 : double(t - a->tUs) / double(b->tUs - a->tUs);
  const auto mix = [w](double x, double y) { return x + w * (y - x); };
  out = NavState();
  out.lat = mix(a->lat, b->lat);
  out.lon = mix(a->lon, b->lon);
  if (std::isfinite(a->headingDeg) && std::isfinite(b->headingDeg))
    out.headingRad = MixAngleDeg(a->headingDeg, b->headingDeg, w) * kDeg;
  if (std::isfinite(a->rollDeg) && std::isfinite(b->rollDeg)) out.rollRad = mix(a->rollDeg, b->rollDeg) * kDeg;
  if (std::isfinite(a->pitchDeg) && std::isfinite(b->pitchDeg)) out.pitchRad = mix(a->pitchDeg, b->pitchDeg) * kDeg;
  return true;
}

void LeverArmNE(const double lever[3], double headingRad, double rollRad, double pitchRad, double& north,
                double& east) {
  const double lx = lever[0], ly = lever[1], lz = lever[2];
  const double r = std::isfinite(rollRad) ? rollRad : 0.0, p = std::isfinite(pitchRad) ? pitchRad : 0.0;
  // R = Rz(cap)·Ry(tangage)·Rx(roulis) ; composantes horizontales seulement
  const double xl = std::cos(p) * lx + std::sin(p) * std::sin(r) * ly + std::sin(p) * std::cos(r) * lz;
  const double yl = std::cos(r) * ly - std::sin(r) * lz;
  north = std::cos(headingRad) * xl - std::sin(headingRad) * yl;
  east = std::sin(headingRad) * xl + std::cos(headingRad) * yl;
}

std::vector<RefNavPoint> LeverTrack(const std::vector<TrackPoint>& track, const double lever[3]) {
  constexpr double kEarthM = 6378137.0;  // petits déplacements (quelques mètres) : sphère suffisante
  std::vector<RefNavPoint> out;
  out.reserve(track.size());
  for (const auto& t : track) {
    if (!std::isfinite(t.headingDeg)) continue;
    double dn = 0, de = 0;
    LeverArmNE(lever, t.headingDeg * kDeg, t.rollDeg * kDeg, t.pitchDeg * kDeg, dn, de);
    const double lat = t.lat + dn / kEarthM / kDeg;
    const double lon = t.lon + de / (kEarthM * std::cos(t.lat * kDeg)) / kDeg;
    out.push_back({t.tUs, lat, lon});
  }
  return out;
}

double LeverArmDown(const double lever[3], double rollRad, double pitchRad) {
  const double r = std::isfinite(rollRad) ? rollRad : 0.0, p = std::isfinite(pitchRad) ? pitchRad : 0.0;
  return -std::sin(p) * lever[0] + std::cos(p) * std::sin(r) * lever[1] + std::cos(p) * std::cos(r) * lever[2];
}

}  // namespace bathycore::sonar
