// OpenBathy - libs/sonar : contacts repérés sur le sonar latéral (position, hauteur par l'ombre, vignette)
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

#include "bathycore/sonar/Contact.h"

#include "SideScanCore.h"
#include "bathycore/geo/WebMerc.h"

#include <algorithm>
#include <cmath>

namespace bathycore::sonar {

namespace {
constexpr double kRad = 3.14159265358979323846 / 180.0;
constexpr uint8_t kSideLeft = 3, kSideRight = 4, kSideBoth = 5;
}  // namespace

bool SideAltitude(const std::vector<SidePing>& pings, double& altitudeM, bool& fromImage) {
  altitudeM = std::numeric_limits<double>::quiet_NaN();
  fromImage = false;
  std::vector<detail::Ping> v;
  std::vector<uint8_t> both;
  for (const SidePing& s : pings) {
    detail::Ping p;
    if (std::isfinite(s.depthM) && s.depthM > 0 && s.depthM < 1e4) p.depthM = static_cast<float>(s.depthM);
    const bool one = s.chan == kSideLeft || s.chan == kSideRight;
    const double range = one ? std::max(std::fabs(s.upperM), std::fabs(s.lowerM)) : 0.5 * (s.lowerM - s.upperM);
    if (s.samples && s.n >= 8 && s.n <= 65535 && range > 0.5 && range < 2000) {
      if (one) {  // un seul bord : image symétrique (la détection moyenne les deux bords)
        const size_t n = static_cast<size_t>(s.n);
        both.resize(2 * n);
        for (size_t j = 0; j < n; ++j) both[n - 1 - j] = both[n + j] = s.samples[j];
        p.pick = detail::PickBottom(both.data(), s.n, range, p.depthM);
      } else if (s.chan == kSideBoth && s.n % 2 == 0) {
        p.pick = detail::PickBottom(s.samples, s.n / 2, range, p.depthM);
      }
    }
    v.push_back(p);
  }
  std::vector<float> w, wp;
  double h = 0;
  fromImage = detail::MedianAltitude(0, v.size(), [&](size_t k) -> const detail::Ping& { return v[k]; }, w, wp, h);
  if (!(h > 0)) return false;
  altitudeM = h;
  return true;
}

bool ContactPosition(double lat, double lon, double headingRad, double slantM, double altitudeM, double& outLat,
                     double& outLon, double& groundM) {
  if (!std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 89.9 || !std::isfinite(headingRad) ||
      !std::isfinite(slantM))
    return false;
  const double r = std::fabs(slantM);
  const double h = std::isfinite(altitudeM) && altitudeM > 0 ? altitudeM : 0.0;
  groundM = r > h ? std::sqrt(r * r - h * h) : 0.0;  // colonne d'eau : à la verticale
  const double g = slantM < 0 ? -groundM : groundM;  // tribord > 0
  outLat = lat - g * std::sin(headingRad) / detail::kDegM;
  outLon = lon + g * std::cos(headingRad) / (detail::kDegM * std::cos(lat * kRad));
  if (outLon > 180) outLon -= 360;
  if (outLon < -180) outLon += 360;
  return true;
}

double ShadowHeight(double altitudeM, double startM, double endM) {
  const double a = std::fabs(startM), b = std::fabs(endM);
  if (!std::isfinite(altitudeM) || !(altitudeM > 0) || !std::isfinite(startM) || !std::isfinite(endM) ||
      startM * endM <= 0 || !(b > a))
    return std::numeric_limits<double>::quiet_NaN();
  return altitudeM * (b - a) / b;
}

bool CutMosaicThumb(int level, const ThumbTileFn& tile, double lat, double lon, double pixelM, int size, double lo,
                    double hi, MosaicThumb& out) {
  out = MosaicThumb();
  if (level < 0 || level > 30 || !tile || !std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 85 ||
      !(pixelM > 0) || size < 2 || size > 1024)
    return false;
  const double ky = 1.0 / detail::kDegM, kx = 1.0 / (detail::kDegM * std::cos(lat * kRad));
  const double half = 0.5 * size * pixelM;
  out.size = size;
  out.px.assign(static_cast<size_t>(size) * static_cast<size_t>(size), 0);
  out.bbox[0] = lon - half * kx;
  out.bbox[1] = lat - half * ky;
  out.bbox[2] = lon + half * kx;
  out.bbox[3] = lat + half * ky;
  const bool stretch = hi > lo;
  const auto at = [&](int64_t ix, int64_t iy) -> uint8_t {
    if (ix < 0 || iy < 0) return 0;
    const uint8_t* t = tile(ix / geo::kTileSize, iy / geo::kTileSize);
    return t ? t[(iy % geo::kTileSize) * geo::kTileSize + ix % geo::kTileSize] : uint8_t(0);
  };
  // pixel vide entre deux pixels remplis (rangée ou colonne sautée par TileRaster8 quand le pixel Web Mercator est
  // plus fin que celui de la mosaïque) : moyenne des deux, le long de la ligne puis de la colonne sur la ligne déjà
  // comblée (croisement d'une rangée et d'une colonne vides), comme la base de BathyView ; bords et trous plus larges
  // gardés
  const auto levelAt = [&](double la, double lo2) -> uint8_t {
    double gx = 0, gy = 0;
    geo::LonLatToPixel(level, lo2, la, gx, gy);
    if (gx < 0 || gy < 0) return 0;
    const int64_t ix = static_cast<int64_t>(gx), iy = static_cast<int64_t>(gy);
    const auto row = [&](int64_t y) -> uint8_t {  // passe le long de la ligne
      const uint8_t v = at(ix, y);
      if (v) return v;
      const uint8_t a = at(ix - 1, y), b = at(ix + 1, y);
      return a && b ? static_cast<uint8_t>((a + b + 1) / 2) : uint8_t(0);
    };
    const uint8_t v = row(iy);
    if (v) return v;
    const uint8_t a = row(iy - 1), b = row(iy + 1);  // puis le long de la colonne, sur la ligne déjà comblée
    return a && b ? static_cast<uint8_t>((a + b + 1) / 2) : uint8_t(0);
  };
  for (int j = 0; j < size; ++j)
    for (int i = 0; i < size; ++i) {
      const double la = out.bbox[3] - (j + 0.5) * pixelM * ky, lo2 = out.bbox[0] + (i + 0.5) * pixelM * kx;
      uint8_t v = levelAt(la, lo2);
      if (v == 0) continue;
      ++out.filled;
      if (stretch) v = static_cast<uint8_t>(std::lround(1.0 + 254.0 * std::min(1.0, std::max(0.0, (v - lo) / (hi - lo)))));
      out.px[static_cast<size_t>(j) * static_cast<size_t>(size) + static_cast<size_t>(i)] = v;
    }
  out.center = levelAt(lat, lon) != 0;
  return true;
}

bool FootprintOfOutline(const std::vector<std::array<double, 2>>& outline, OutlineFootprint& out) {
  out = OutlineFootprint();
  const size_t n = outline.size();
  if (n < 3) return false;
  double lat0 = 0, lon0 = 0;
  for (const auto& p : outline) {
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || std::fabs(p[0]) > 85) return false;
    lat0 += p[0] / static_cast<double>(n);
  }
  lon0 = outline[0][1];
  const double kx = detail::kDegM * std::cos(lat0 * kRad), ky = detail::kDegM;
  std::vector<std::array<double, 2>> xy(n);  // m, est et nord autour du premier sommet (antiméridien compris)
  for (size_t k = 0; k < n; ++k) {
    double dl = outline[k][1] - lon0;
    if (dl > 180) dl -= 360;
    if (dl < -180) dl += 360;
    xy[k] = {{dl * kx, (outline[k][0] - lat0) * ky}};
  }
  // centre de gravité de la surface (formule du lacet)
  double a2 = 0, cx = 0, cy = 0, mx = 0, my = 0;
  for (size_t k = 0; k < n; ++k) {
    const auto &p = xy[k], &q = xy[(k + 1) % n];
    const double cr = p[0] * q[1] - q[0] * p[1];
    a2 += cr;
    cx += (p[0] + q[0]) * cr;
    cy += (p[1] + q[1]) * cr;
    mx += p[0] / static_cast<double>(n);
    my += p[1] / static_cast<double>(n);
  }
  if (std::fabs(a2) > 1e-6) {
    cx /= 3 * a2;
    cy /= 3 * a2;
  } else {
    cx = mx;
    cy = my;
  }
  out.areaM2 = std::fabs(a2) / 2;
  out.lat = lat0 + cy / ky;
  out.lon = lon0 + cx / kx;
  if (out.lon > 180) out.lon -= 360;
  if (out.lon < -180) out.lon += 360;
  // enveloppe convexe (chaîne monotone), puis un rectangle par côté de l'enveloppe : le plus petit
  std::vector<std::array<double, 2>> pts = xy, hull;
  std::sort(pts.begin(), pts.end());
  const auto cross = [](const std::array<double, 2>& o, const std::array<double, 2>& a, const std::array<double, 2>& b) {
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
  };
  for (int pass = 0; pass < 2; ++pass) {
    const size_t base = hull.size();
    for (size_t i = 0; i < pts.size(); ++i) {
      const auto& p = pass == 0 ? pts[i] : pts[pts.size() - 1 - i];
      while (hull.size() >= base + 2 && cross(hull[hull.size() - 2], hull.back(), p) <= 0) hull.pop_back();
      hull.push_back(p);
    }
    hull.pop_back();
  }
  double best = std::numeric_limits<double>::infinity();
  for (size_t k = 0; k < hull.size(); ++k) {
    const auto &p = hull[k], &q = hull[(k + 1) % hull.size()];
    const double ex = q[0] - p[0], ey = q[1] - p[1], len = std::hypot(ex, ey);
    if (len < 1e-9) continue;
    const double ux = ex / len, uy = ey / len;  // côté de l'enveloppe, et sa perpendiculaire
    double a0 = 1e300, a1 = -1e300, b0 = 1e300, b1 = -1e300;
    for (const auto& h : hull) {
      const double a = h[0] * ux + h[1] * uy, b = -h[0] * uy + h[1] * ux;
      a0 = std::min(a0, a), a1 = std::max(a1, a), b0 = std::min(b0, b), b1 = std::max(b1, b);
    }
    const double da = a1 - a0, db = b1 - b0;
    if (da * db >= best) continue;
    best = da * db;
    const bool alongU = da >= db;
    out.lengthM = alongU ? da : db;
    out.widthM = alongU ? db : da;
    const double hx = alongU ? ux : -uy, hy = alongU ? uy : ux;  // direction de la longueur (est, nord)
    double hd = std::atan2(hx, hy);
    if (hd < 0) hd += 3.14159265358979323846;
    if (hd >= 3.14159265358979323846) hd -= 3.14159265358979323846;
    out.headingRad = hd;
  }
  if (!std::isfinite(best)) {  // sommets confondus : un point
    out.lengthM = out.widthM = 0;
  }
  return true;
}

}  // namespace bathycore::sonar
