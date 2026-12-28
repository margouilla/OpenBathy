// OpenBathy - essais de libs/sonar : sondes 3D des .sl3 (T21)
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

// Usage : test_sonar_swath --dir <dossier temporaire> [--lire <journal.sl3>]
// --lire : relit un journal réel (hors du dépôt) et affiche les comptes, sans contrôle.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "bathycore/sonar/Swath3D.h"
#include "sonar_swath_synth.h"

namespace fs = std::filesystem;
using namespace bathycore::sonar;
using namespace sonar_swath_synth;

#define CHECK(c)                                                        \
  do {                                                                  \
    if (!(c)) {                                                         \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);          \
      return 1;                                                         \
    }                                                                   \
  } while (0)

namespace {

// Plus grande distance vers l'est et vers l'ouest (m), profondeurs extrêmes
struct Extent {
  double east = 0, west = 0, zmin = 1e9, zmax = -1e9, zEast = 0, zWest = 0;
};
Extent Of(const std::vector<TrackSample>& v, const Synth& s) {
  Extent e;
  const double kx = sonar_synth::kDegM * std::cos(s.lat0 * M_PI / 180);
  for (const auto& t : v) {
    const double x = (t.lon - s.lon0) * kx;
    if (x > e.east) { e.east = x; e.zEast = t.depth; }
    if (-x > e.west) { e.west = -x; e.zWest = t.depth; }
    e.zmin = std::min(e.zmin, (double)t.depth);
    e.zmax = std::max(e.zmax, (double)t.depth);
  }
  return e;
}

int TestDecode() {
  Synth s;
  const std::vector<uint8_t> b = Body(s);
  std::vector<SwathPoint> a, p;
  CHECK(DecodeSwath3D(b.data(), b.size(), a, p) && a.size() == 60 && p.size() == 40);
  CHECK(a[0].across == 0 && std::fabs(a[10].across - 3.048) < 1e-4 && std::fabs(a[10].depth - 9.5) < 1e-4);
  for (size_t n = 0; n < b.size() - 2; ++n) {  // trame coupée n'importe où (copie exacte : ASan)
    const std::vector<uint8_t> cut(b.begin(), b.begin() + (std::ptrdiff_t)n);
    CHECK(!DecodeSwath3D(cut.data(), cut.size(), a, p));
  }
  for (size_t o : {0, 4, 8, 12})
    for (uint32_t v : {0xffffffffu, 0xfffffff8u, 0x80000000u, 7u}) {
      std::vector<uint8_t> bad = b;
      PutU32(bad, o, v);
      const bool ok = DecodeSwath3D(bad.data(), bad.size(), a, p);
      CHECK(ok == (o == 12 && v == 7u));  // seul un bloc 3 plus court reste cohérent
    }
  std::vector<uint8_t> nan = b;
  PutF32(nan, 80, NAN);
  PutF32(nan, 88, -3.f);
  CHECK(DecodeSwath3D(nan.data(), nan.size(), a, p) && a.size() == 58);
  std::printf("trame 3D : OK\n");
  return 0;
}

int TestRead(const fs::path& dir) {
  const std::string f = (dir / "simule_3d.sl3").u8string();
  Synth s;
  s.badTime = true;
  CHECK(Write(f, s) && HasSwath3D(f));
  std::vector<TrackSample> v;
  Swath3DInfo i;
  std::string err;
  Swath3DOptions o;
  CHECK(ReadSwath3D(f, o, v, i, err));
  CHECK(i.frames == 300 && i.badFrames == 1 && i.noNav == 0 && i.kept == (long long)v.size());
  Extent e = Of(v, s);
  CHECK(i.centred && std::fabs(i.centreM - 0.5) < 0.01 && std::fabs(e.zmin - 10) < 0.01 && std::fabs(e.zmax - 10) < 0.01);
  CHECK(std::fabs(e.east - 9.45) < 0.35 && std::fabs(e.west - 9.45) < 0.35);  // 45° par 9,5 m
  CHECK(v[0].hasT && v[0].t >= 1700000000 && v.back().t <= 1700000060);

  // bords : le bloc 1, plus long, est à tribord (est, bateau vers le nord) ; inversion
  o.maxAngleDeg = 70;
  o.centre = false;
  v.clear();
  CHECK(ReadSwath3D(f, o, v, i, err) && !i.centred);
  e = Of(v, s);
  CHECK(std::fabs(e.east - 59 * kFt) < 0.6 && std::fabs(e.west - 39 * kFt) < 0.6 && std::fabs(e.zmax - 9.5) < 0.01);
  o.swapSides = true;
  v.clear();
  CHECK(ReadSwath3D(f, o, v, i, err));
  e = Of(v, s);
  CHECK(std::fabs(e.west - 59 * kFt) < 0.6 && std::fabs(e.east - 39 * kFt) < 0.6);
  // décalage sonde / antenne : 2 m vers tribord
  o.swapSides = false;
  o.offsetStbd = 2;
  v.clear();
  CHECK(ReadSwath3D(f, o, v, i, err));
  CHECK(std::fabs(Of(v, s).east - 59 * kFt - 2) < 0.6);

  // angle de montage : une pente de 5° (tribord moins profond) est redressée par + 5°
  s.slope = -std::tan(5 * M_PI / 180);
  CHECK(Write(f, s));
  o = Swath3DOptions();
  o.centre = false;
  v.clear();
  CHECK(ReadSwath3D(f, o, v, i, err));
  e = Of(v, s);
  CHECK(e.zEast < e.zWest - 1);
  o.mountDeg = 5;
  v.clear();
  CHECK(ReadSwath3D(f, o, v, i, err));
  e = Of(v, s);
  CHECK(e.zmax - e.zmin < 0.02);

  // refus : version 2, journal sans voie 9
  s.version = 2;
  CHECK(Write(f, s));
  v.clear();
  CHECK(!ReadSwath3D(f, o, v, i, err) && err.find("version 1") != std::string::npos && v.empty());
  sonar_synth::SideScanTrack t;
  t.pings = 50;
  CHECK(sonar_synth::WriteSideScanTrack(f, t) && !HasSwath3D(f) && !ReadSwath3D(f, o, v, i, err) && !err.empty());
  CHECK(!HasSwath3D((dir / "absent.sl3").u8string()));
  std::printf("sondes 3D placées : OK\n");
  return 0;
}

int Read(const std::string& f) {
  for (double a : {45.0, 70.0}) {
    std::vector<TrackSample> v;
    Swath3DInfo i;
    std::string err;
    Swath3DOptions o;
    o.maxAngleDeg = a;
    const bool ok = ReadSwath3D(f, o, v, i, err);
    std::printf("%.0f° : %s ; %lld trames (%lld incohérentes, %lld sans position), %lld sondes, %lld hors angle, %lld "
                "gardées, calage %+.2f m\n",
                a, ok ? "lu" : err.c_str(), i.frames, i.badFrames, i.noNav, i.points, i.beyond, i.kept, i.centreM);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  fs::path dir = "tmp_swath";
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], "--dir") == 0) dir = fs::u8path(argv[i + 1]);
    if (std::strcmp(argv[i], "--lire") == 0) return Read(argv[i + 1]);
  }
  fs::create_directories(dir);
  if (TestDecode() || TestRead(dir)) return 1;
  fs::remove_all(dir);
  return 0;
}
