// OpenBathy - libs/sonar : essais des classes de fond (T19i, SeabedClasses.h)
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
//
// 1. k-moyennes à une dimension, agrandissement ;
// 2. journal SIMULÉ de HydroSim (tools/make_t19i_data.py : vase, sable, gravier, roche francs à 12 m) contre sa vérité :
//    latéral à 2, 3 et 4 classes, puis sondeur seul (voies latérales effacées) ;
// 3. saut de niveau fabriqué au milieu d'un fond (±3 dB) signalé, aucun sur le journal d'origine ; journaux de portées
//    différentes séparés ; deux fois le même journal = mêmes classes ; échantillons trop espacés refusés.

#include "bathycore/sonar/SeabedClasses.h"
#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

using namespace bathycore;

namespace {

struct Truth {
  double lat0 = 0, lon0 = 0, perN = 0, perE = 0;
  std::vector<double> from, to;  // limites est (m) des fonds, du plus faible écho au plus fort
};

bool ReadTruth(const std::string& path, Truth& t) {
  std::string text;
  if (!util::ReadWholeFile(path, text)) return false;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    std::vector<std::string> f;
    std::istringstream ls(line);
    for (std::string x; std::getline(ls, x, '\t');) f.push_back(x);
    if (f.size() >= 5 && f[0] == "repere") {
      t.lat0 = std::strtod(f[1].c_str(), nullptr), t.lon0 = std::strtod(f[2].c_str(), nullptr);
      t.perN = std::strtod(f[3].c_str(), nullptr), t.perE = std::strtod(f[4].c_str(), nullptr);
    } else if (f.size() >= 4 && f[0] == "fond") {
      t.from.push_back(std::strtod(f[2].c_str(), nullptr)), t.to.push_back(std::strtod(f[3].c_str(), nullptr));
    }
  }
  return t.from.size() == 4;
}

struct Score { double right = 0, unknown = 0; size_t cells = 0; };

// `want[z]` : classe attendue (1…) du fond z ; mailles à plus de 5 m d'une limite
Score Compare(const sonar::SeabedMap& m, const Truth& t, const std::vector<int>& want) {
  size_t n = 0, good = 0, unk = 0;
  for (int64_t y = 0; y < static_cast<int64_t>(m.raster.height); ++y)
    for (int64_t x = 0; x < static_cast<int64_t>(m.raster.width); ++x) {
      const int v = m.raster.data[static_cast<size_t>(y * static_cast<int64_t>(m.raster.width) + x)];
      if (!v) continue;
      const double e = (m.raster.lonOf(static_cast<int>(x)) - t.lon0) / t.perE;
      for (size_t z = 0; z < t.from.size(); ++z) {
        if (e < t.from[z] + 5 || e > t.to[z] - 5) continue;
        ++n;
        if (v == sonar::kSeabedUnknown) ++unk;
        else if (v == want[z]) ++good;
      }
    }
  Score s;
  s.cells = n;
  if (n > unk) s.right = 100.0 * static_cast<double>(good) / static_cast<double>(n - unk);
  if (n) s.unknown = 100.0 * static_cast<double>(unk) / static_cast<double>(n);
  return s;
}

unsigned U16(const std::string& b, size_t p) {
  return static_cast<unsigned char>(b[p]) | static_cast<unsigned>(static_cast<unsigned char>(b[p + 1])) << 8;
}
// Trames d'un .sl2 (entête 144 octets : taille @28, voie @32, taille des échantillons @34)
template <class F> void Frames(std::string& b, F f) {
  for (size_t p = 8; p + 144 <= b.size();) {
    const unsigned size = U16(b, p + 28);
    if (size < 144 || p + size > b.size()) break;
    f(p, size, U16(b, p + 32), U16(b, p + 34));
    p += size;
  }
}

int KMeans() {
  std::vector<double> v;
  for (int i = 0; i < 300; ++i) v.push_back((i % 3) * 5.0 + 0.01 * (i % 7));
  auto c = sonar::KMeans1D(v, 3);
  CHECK(c.size() == 3);
  for (size_t k = 0; k < 3; ++k) CHECK(std::fabs(c[k] - (5.0 * static_cast<double>(k) + 0.03)) < 0.02);
  CHECK(sonar::KMeans1D({2.0, 2.0, 2.0}, 4).size() <= 1);
  CHECK(sonar::KMeans1D({}, 4).empty());
  geo::GeoRaster8 r;
  r.width = 2, r.height = 1, r.dLon = 4, r.dLat = 4, r.data = {1, 255};
  const auto g = sonar::EnlargeSeabedRaster(r, 2);
  CHECK(g.width == 4 && g.height == 2 && g.dLon == 2 && g.data == (std::vector<uint8_t>{1, 1, 255, 255, 1, 1, 255, 255}));
  return 0;
}

int Read(const std::string& path, std::vector<sonar::SeabedLevels>& v, sonar::SeabedReadStatus want, double* sample = nullptr) {
  std::string err;
  double s = 0;
  const auto st = sonar::ReadSeabedLevels(path, sonar::SeabedReadOptions(), v, s, err);
  if (st != want) std::printf("  %s : %s\n", path.c_str(), err.c_str());
  CHECK(st == want);
  if (sample) *sample = s;
  return 0;
}

int Journal(const std::string& data, const std::string& coarse, const std::string& dir) {
  Truth t;
  CHECK(ReadTruth(data + "/verite_t19i.tsv", t));
  const std::string path = data + "/simule_fonds_t19i.sl2";
  std::vector<sonar::SeabedLevels> v;
  if (Read(path, v, sonar::SeabedReadStatus::kOk)) return 1;
  CHECK(v.size() == 1 && v[0].source == sonar::SeabedSource::kSideScan && v[0].jumpsUs.empty());
  std::string err;
  sonar::SeabedMapOptions o;
  std::vector<uint8_t> four;
  const std::vector<std::vector<int>> want = {{1, 2, 2, 2}, {1, 2, 3, 3}, {1, 2, 3, 4}};
  const double least[] = {97, 85, 95};  // mesuré : voir docs/hydrobridge/taches/T19i-etude.md
  for (int k = 2; k <= 4; ++k) {
    sonar::SeabedMap m;
    o.classes = k;
    CHECK(sonar::ClassifySeabed({&v[0]}, o, m, err));
    const Score s = Compare(m, t, want[static_cast<size_t>(k - 2)]);
    std::printf("Latéral, %d classes : %.1f %% justes, %.1f %% indéterminées, %zu mailles\n", k, s.right, s.unknown, s.cells);
    CHECK(s.cells > 500 && s.right >= least[k - 2] && s.unknown < 12);
    CHECK(static_cast<int>(m.classes.size()) == k && std::is_sorted(m.classes.begin(), m.classes.end(),
          [](const auto& a, const auto& b) { return a.levelDb < b.levelDb; }));
    CHECK(!m.uniform() && !m.depthVaries());
    if (k == 4) four = m.raster.data;
  }
  {  // le même journal deux fois : mêmes classes
    sonar::SeabedMap m;
    CHECK(sonar::ClassifySeabed({&v[0], &v[0]}, o, m, err));
    size_t same = 0, n = 0;
    CHECK(m.raster.data.size() == four.size());
    for (size_t i = 0; i < four.size(); ++i)  // au bord, deux fois plus de mesures renseignent quelques mailles de plus
      if (four[i]) ++n, same += m.raster.data[i] == four[i];
    std::printf("Journal compté deux fois : %.1f %% de mailles identiques\n", 100.0 * static_cast<double>(same) / static_cast<double>(n));
    CHECK(n > 500 && same * 100 >= n * 97);
  }
  {  // avertissements : un seul fond (dernier quart du journal), puis une moitié du journal trois fois plus profonde
    sonar::SeabedMap m;
    sonar::SeabedLevels one = v[0];
    one.pings.erase(one.pings.begin(), one.pings.begin() + static_cast<std::ptrdiff_t>(one.pings.size() * 31 / 40));
    CHECK(sonar::ClassifySeabed({&one}, o, m, err));
    std::printf("Un seul fond : %.2f dB entre deux classes\n", m.twoClassDb);
    CHECK(m.uniform() && !m.depthVaries());
    sonar::SeabedLevels deep = v[0];
    for (size_t i = deep.pings.size() / 2; i < deep.pings.size(); ++i) deep.pings[i].altitudeM *= 3;
    CHECK(sonar::ClassifySeabed({&deep}, o, m, err));
    std::printf("Profondeur changée : rapport %.1f\n", m.depthRatio);
    CHECK(m.depthVaries());
  }
  // sondeur seul : voies latérales effacées (voie inconnue)
  std::string log, b;
  CHECK(util::ReadWholeFile(path, log));
  b = log;
  Frames(b, [&](size_t p, unsigned, unsigned ch, unsigned) { if (ch == 5) b[p + 32] = 99; });
  const std::string only = dir + "/sondeur.sl2";
  CHECK(util::WriteFileReplace(only, b, err));
  std::vector<sonar::SeabedLevels> w;
  if (Read(only, w, sonar::SeabedReadStatus::kOk)) return 1;
  CHECK(w.size() == 1 && w[0].source == sonar::SeabedSource::kSounder && w[0].sampleM < 0.02);
  CHECK(!sonar::SameSeabedGroup(v[0], w[0]) && sonar::SameSeabedGroup(v[0], v[0]));
  {
    sonar::SeabedMap m;
    o.classes = 3;  // gravier et roche ne se séparent pas au sondeur
    CHECK(sonar::ClassifySeabed({&w[0]}, o, m, err));
    const Score s = Compare(m, t, {1, 2, 3, 3});
    std::printf("Sondeur (pas %.1f mm), 3 classes : %.1f %% justes, %.1f %% indéterminées, %zu mailles\n", w[0].sampleM * 1000,
                s.right, s.unknown, s.cells);
    CHECK(s.cells > 30 && s.right >= 90);
  }
  // niveau multiplié à partir du milieu du sable (est = 120 m, 37,5 % du journal)
  for (const double db : {3.0, -3.0}) {
    b = log;
    size_t n = 0, i = 0;
    Frames(b, [&](size_t, unsigned, unsigned ch, unsigned) { n += ch == 5; });
    Frames(b, [&](size_t p, unsigned size, unsigned ch, unsigned packet) {
      if (ch != 5 || i++ < n * 3 / 8) return;
      for (size_t q = p + size - packet; q < p + size; ++q)
        b[q] = static_cast<char>(static_cast<unsigned char>(std::min(255.0, std::round(static_cast<unsigned char>(b[q]) * std::pow(10, db / 20)))));
    });
    const std::string f = dir + "/saut.sl2";
    CHECK(util::WriteFileReplace(f, b, err));
    std::vector<sonar::SeabedLevels> j;
    if (Read(f, j, sonar::SeabedReadStatus::kOk)) return 1;
    std::printf("Saut de %+.0f dB : %zu signalé(s)\n", db, j[0].jumpsUs.size());
    CHECK(j.size() == 1 && j[0].jumpsUs.size() == 1);
    const int64_t want0 = j[0].pings[j[0].pings.size() * 3 / 8].logUs;
    CHECK(std::llabs(j[0].jumpsUs[0] - want0) < 5000000);
  }
  // échantillons trop espacés ; fichier absent
  double sample = 0;
  if (Read(coarse, w, sonar::SeabedReadStatus::kCoarse, &sample)) return 1;
  std::printf("Échantillons trop espacés : %.1f cm\n", sample * 100);
  CHECK(sample > 0.02);
  return Read(dir + "/absent.sl2", w, sonar::SeabedReadStatus::kError);
}

}  // namespace

int main(int argc, char** argv) {
  std::string data, coarse, dir = "tmp_sonar_seabed";
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string a = argv[i];
    if (a == "--data") data = argv[i + 1];
    if (a == "--coarse") coarse = argv[i + 1];
    if (a == "--dir") dir = argv[i + 1];
  }
  std::filesystem::create_directories(util::U8Path(dir));
  if (KMeans() || Journal(data, coarse, dir)) return 1;
  std::printf("Classes de fond : OK\n");
  return 0;
}
