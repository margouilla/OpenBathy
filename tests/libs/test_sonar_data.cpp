// OpenBathy - essais de libs/sonar : contrôle des données d'essai de T19d et T19e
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

// Relit les données SIMULÉES rangées pour T19d et T19e (tools/make_t19d_data.py, tools/make_t19e_data.py) et vérifie
// qu'elles correspondent à leur vérité, sans HydroSim (essais `sonar_data_t19d`, `sonar_data_t19e`, CI et cloud) :
//  --t19d <dossier> : index des écritures (positions contiguës, heures dans la fenêtre), flux Ping 1D et Omniscan
//     (trames toutes justes, données marquées simulées, un ping par ligne de vérité, distance = measured_m au mm,
//     heure des pings = vérité, cibles vues : écho plus fort que le fond à la portée de la vérité), phrases NMEA
//     (sommes justes, $PHBSIM), vérité de navigation couvrant la fenêtre ;
//  --t19e <dossier> : journal .sl2 (voie latérale, nombre de pings, durée, heure du premier ping), position de
//     l'écran près du transducteur vrai, épave, roche et bloc vus avec leur ombre, écho à la portée de la vérité.

#include "bathycore/sonar/PingProtocol.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace {

using namespace bathycore::sonar;
using Table = std::vector<std::map<std::string, std::string>>;

std::vector<std::string> Split(const std::string& s, char sep) {
  std::vector<std::string> v;
  std::string cur;
  std::istringstream in(s);
  while (std::getline(in, cur, sep)) v.push_back(cur);
  if (!s.empty() && s.back() == sep) v.emplace_back();
  return v;
}

std::vector<std::string> Lines(const std::string& text) {
  std::vector<std::string> v;
  std::istringstream in(text);
  std::string l;
  while (std::getline(in, l)) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    if (!l.empty()) v.push_back(l);
  }
  return v;
}

// CSV de HydroSim (sans guillemets dans ces fichiers) : une ligne = colonne → valeur
bool ReadCsv(const std::string& path, Table& t) {
  std::string text;
  if (!bathycore::util::ReadWholeFile(path, text)) return false;
  const auto lines = Lines(text);
  if (lines.empty()) return false;
  const auto head = Split(lines[0], ',');
  for (size_t i = 1; i < lines.size(); ++i) {
    const auto f = Split(lines[i], ',');
    if (f.size() != head.size()) return false;
    std::map<std::string, std::string> r;
    for (size_t k = 0; k < f.size(); ++k) r[head[k]] = f[k];
    t.push_back(std::move(r));
  }
  return true;
}

double Num(const std::map<std::string, std::string>& r, const char* k) {
  const auto it = r.find(k);
  return it == r.end() || it->second.empty() ? std::nan("") : std::atof(it->second.c_str());
}

double DistM(double lat1, double lon1, double lat2, double lon2) {
  const double kDeg = 3.14159265358979323846 / 180.0;
  const double dn = (lat2 - lat1) * kDeg * 6371000.0;
  const double de = (lon2 - lon1) * kDeg * 6371000.0 * std::cos(lat1 * kDeg);
  return std::sqrt(dn * dn + de * de);
}

// Écho d'une cible dans un bord : maximum entre les portées obliques vraies (± marge) comparé à la médiane du bord
struct Echo {
  int peak = 0;
  int median = 0;
};
Echo EchoAt(const std::vector<uint8_t>& side, double rangeM, double slantMin, double slantMax, double marginM) {
  Echo e;
  if (side.empty() || rangeM <= 0) return e;
  const double step = rangeM / static_cast<double>(side.size());
  const int a = std::max(0, static_cast<int>(std::floor((slantMin - marginM) / step)));
  const int b = std::min(static_cast<int>(side.size()) - 1, static_cast<int>(std::ceil((slantMax + marginM) / step)));
  for (int i = a; i <= b; ++i) e.peak = std::max(e.peak, static_cast<int>(side[static_cast<size_t>(i)]));
  std::vector<uint8_t> s = side;
  std::nth_element(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(s.size() / 2), s.end());
  e.median = s[s.size() / 2];
  return e;
}

bool NmeaChecksumOk(const std::string& l) {
  const size_t star = l.rfind('*');
  if (l.empty() || l[0] != '$' || star == std::string::npos || star + 3 > l.size()) return false;
  unsigned sum = 0;
  for (size_t i = 1; i < star; ++i) sum ^= static_cast<unsigned char>(l[i]);
  return std::strtoul(l.substr(star + 1, 2).c_str(), nullptr, 16) == sum;
}

// ============================================================================ T19d
int TestT19d(const std::string& dir) {
  constexpr double kStart = 190.0, kEnd = 680.0;  // fenêtre de tools/make_t19d_data.py (A-VALIDER Q60 g)
  std::map<std::string, std::string> files = {{"ping1d_udp", "simule_ping1d_t19d.bin"},
                                              {"omniscan_tcp", "simule_omniscan450_t19d.bin"},
                                              {"nmea0183_udp", "simule_nmea_t19d.nmea"}};
  std::map<std::string, std::string> data;
  for (const auto& f : files) CHECK(bathycore::util::ReadWholeFile(dir + "/" + f.second, data[f.first]));

  // index : positions contiguës, toutes les écritures comptées, heures dans la fenêtre (démarrage à t = 0)
  std::string text;
  CHECK(bathycore::util::ReadWholeFile(dir + "/index_t19d.tsv", text));
  struct W {
    double t;
    size_t pos, size;
  };
  std::map<std::string, std::vector<W>> idx;
  for (const auto& l : Lines(text)) {
    if (l[0] == '#') continue;
    const auto f = Split(l, '\t');
    CHECK(f.size() == 4 && files.count(f[1]));
    idx[f[1]].push_back({std::atof(f[0].c_str()), static_cast<size_t>(std::strtoull(f[2].c_str(), nullptr, 10)),
                         static_cast<size_t>(std::strtoull(f[3].c_str(), nullptr, 10))});
  }
  for (const auto& f : files) {
    const auto& v = idx[f.first];
    CHECK(!v.empty() && v[0].t == 0.0 && v[0].pos == 0);
    size_t pos = 0;
    for (size_t k = 0; k < v.size(); ++k) {
      CHECK(v[k].pos == pos && v[k].size > 0);
      CHECK(k == 0 || (v[k].t >= kStart && v[k].t <= kEnd && v[k].t >= v[k - 1].t));
      pos += v[k].size;
    }
    CHECK(pos == data[f.first].size());
  }

  // Ping 1D : trames justes, données simulées, un ping par ligne de truth_depth, distance = measured_m
  Table depth, side, targets, nav;
  CHECK(ReadCsv(dir + "/truth_depth_t19d.csv", depth) && ReadCsv(dir + "/truth_sidescan_t19d.csv", side) &&
        ReadCsv(dir + "/truth_targets_t19d.csv", targets) && ReadCsv(dir + "/truth_nav_t19d.csv", nav));
  std::vector<PingEcho> echoes;
  PingDecoder::Sinks sk;
  sk.echo = [&](const PingEcho& e) { echoes.push_back(e); };
  PingStream p1;
  const auto& b1 = data["ping1d_udp"];
  p1.Push(reinterpret_cast<const uint8_t*>(b1.data()), b1.size(), sk);
  p1.Flush(sk);
  const auto s1 = p1.Stats();
  CHECK(s1.framer.lostBytes == 0 && s1.framer.badChecksum == 0 && s1.framer.cutFrames == 0);
  CHECK(s1.decoder.simulated && s1.decoder.hasDeviceInfo && s1.decoder.unknown == 0 && s1.decoder.unreadable == 0);
  CHECK(echoes.size() == depth.size() && echoes.size() + 1 == idx["ping1d_udp"].size());
  int maxDiffMm = 0, noBottom = 0;
  for (size_t k = 0; k < echoes.size(); ++k) {
    const auto& e = echoes[k];
    CHECK(e.source == kPingProfile && e.samples.size() == 200);
    CHECK(k == 0 || e.pingNumber == echoes[k - 1].pingNumber + 1);
    const double m = Num(depth[k], "measured_m");
    const double t = Num(depth[k], "t_sim");
    CHECK(std::fabs(t - idx["ping1d_udp"][k + 1].t) < 0.0015);  // ping écrit à l'heure de sa vérité
    if (std::isnan(m)) {  // ping sans fond (aération du set) : distance 0, confiance 0, profil sans écho de fond
      CHECK(std::isnan(e.distanceM) && e.confidence == 0 && depth[k].at("outlier") == "aeration_loss");
      ++noBottom;
      continue;
    }
    const int d = static_cast<int>(std::lround(std::fabs(e.distanceM - m) * 1000.0));
    maxDiffMm = std::max(maxDiffMm, d);
  }
  CHECK(maxDiffMm <= 1);
  // pings sans fond : quelques pour cent, par rafales (Q60 g)
  CHECK(noBottom >= 50 && noBottom * 10 < static_cast<int>(echoes.size()));
  // portée manuelle de 35 m (A-VALIDER Q68) : 2e écho dans le profil, sauf aux plus grandes profondeurs
  int reachE2 = 0;
  for (const auto& e : echoes) {
    CHECK(e.upperM == 0.0 && std::fabs(e.lowerM - 35.0) < 1e-6);
    reachE2 += !std::isnan(e.distanceM) && e.lowerM >= 2.0 * e.distanceM + 0.3;
  }
  CHECK(reachE2 * 10 > static_cast<int>(echoes.size()) * 9);
  Table bottom;  // dureté vraie : une ligne par ping
  CHECK(ReadCsv(dir + "/truth_bottom_t19d.csv", bottom) && bottom.size() == depth.size());
  for (size_t k = 0; k < bottom.size(); ++k)
    CHECK(bottom[k].at("t_us") == depth[k].at("t_us") && Num(bottom[k], "hardness") >= 0 &&
          Num(bottom[k], "hardness") <= 1);
  // passage sur l'épave : fond vrai remonté de plus de 2 m sous le Ping 1D
  double minBed = 1e9, before = 0;
  for (const auto& r : depth) {
    const double t = Num(r, "t_sim");
    if (t >= 612.5 && t <= 613.5) before = Num(r, "seabed_below_surface_m");
    if (t >= 614.5 && t <= 620.5) minBed = std::min(minBed, Num(r, "seabed_below_surface_m"));
  }
  CHECK(before - minBed > 2.0);
  const double p1Hz = (echoes.size() - 1) / (Num(depth.back(), "t_sim") - Num(depth.front(), "t_sim"));
  CHECK(std::fabs(p1Hz - 10.0) < 0.1);

  // Omniscan : trames justes, données simulées, pings à l'heure de la vérité, cibles vues
  std::vector<PingSideScan> sides;
  PingDecoder::Sinks so;
  so.side = [&](const PingSideScan& s) { sides.push_back(s); };
  PingStream p2;
  const auto& b2 = data["omniscan_tcp"];
  p2.Push(reinterpret_cast<const uint8_t*>(b2.data()), b2.size(), so);
  p2.Flush(so);
  const auto s2 = p2.Stats();
  CHECK(s2.framer.lostBytes == 0 && s2.framer.badChecksum == 0 && s2.decoder.simulated);
  CHECK(s2.decoder.sideIncomplete == 0 && s2.decoder.unknown == 0 && s2.decoder.unreadable == 0);
  CHECK(sides.size() + 1 == idx["omniscan_tcp"].size());
  std::map<int64_t, size_t> byMs;
  for (size_t k = 0; k < sides.size(); ++k) {
    const auto& s = sides[k];
    CHECK(s.samples.size() == 800 && s.rangeM == 40.0 && s.port && s.stbd);
    CHECK(std::llabs(static_cast<long long>(s.timestampMs) -
                     std::llround(idx["omniscan_tcp"][k + 1].t * 1000.0)) <= 1);
    byMs[static_cast<int64_t>(s.timestampMs)] = k;
  }
  const double p2Hz = (sides.size() - 1) / ((sides.back().timestampMs - sides.front().timestampMs) / 1000.0);
  CHECK(std::fabs(p2Hz - 10.0) < 0.1);
  // cibles : chacune vue au moins une fois avec son ombre ; écho au-dessus du fond à la portée vraie
  std::set<std::string> ids, seen;
  for (const auto& r : targets) ids.insert(r.at("id"));
  CHECK(ids.size() == 3 && ids.count("epave_A") && ids.count("roche_B") && ids.count("bloc_C"));
  std::map<std::string, int> sightings, strong;
  for (const auto& r : side) {
    CHECK(r.at("output") == "omniscan_tcp");
    const int64_t ms = std::llround(Num(r, "t_sim") * 1000.0);
    const auto it = byMs.find(ms);
    CHECK(it != byMs.end());
    const auto& s = sides[it->second];
    const bool port = r.at("side") == "port";
    const size_t n = s.samples.size() / 2;
    std::vector<uint8_t> half(n);
    for (size_t i = 0; i < n; ++i) half[i] = port ? s.samples[n - 1 - i] : s.samples[n + i];  // du centre vers le loin
    const Echo e = EchoAt(half, s.rangeM, Num(r, "slant_min_m"), Num(r, "slant_max_m"), 0.5);
    const std::string id = r.at("target");
    ++sightings[id];
    if (e.peak >= e.median + 40) ++strong[id];
    if (!r.at("shadow_end_m").empty()) seen.insert(id);
  }
  CHECK(seen == ids);
  for (const auto& id : ids) CHECK(strong[id] >= 1 && sightings[id] >= 10);  // tache jugeable (Q60 g)
  // NMEA : sommes justes, annonce de simulation, position à 5 Hz
  int gga = 0, phbsim = 0;
  for (const auto& l : Lines(data["nmea0183_udp"])) {
    CHECK(NmeaChecksumOk(l));
    gga += l.compare(3, 3, "GGA") == 0;
    phbsim += l.compare(0, 7, "$PHBSIM") == 0;
  }
  CHECK(phbsim >= 1 && std::abs(gga - static_cast<int>((kEnd - kStart) * 5.0)) <= 6);
  CHECK(Num(nav.front(), "t_sim") <= kStart && Num(nav.back(), "t_sim") >= kEnd);
  std::printf("T19d : Ping 1D %zu pings (%.2f pings/s, %d sans fond, %d dont la portée atteint le 2e écho, distance = "
              "vérité à %d mm près, épave survolée : fond remonté de %.1f m) ; Omniscan %zu pings (%.2f pings/s, 2 × 400 "
              "points) ; cibles vues :",
              echoes.size(), p1Hz, noBottom, reachE2, maxDiffMm, before - minBed, sides.size(), p2Hz);
  for (const auto& id : ids) std::printf(" %s %d (%d nets)", id.c_str(), sightings[id], strong[id]);
  std::printf(" ; %d GGA\n", gga);
  return 0;
}

// ============================================================================ T19e
int TestT19e(const std::string& dir) {
  constexpr double kStart = 160.0, kEnd = 235.0;
  std::string text;
  CHECK(bathycore::util::ReadWholeFile(dir + "/journal_t19e.tsv", text));
  double first = -1;
  for (const auto& l : Lines(text)) {
    const auto f = Split(l, '\t');
    if (f.size() == 3 && f[0] == "premier_ping") first = std::atof(f[2].c_str());
  }
  CHECK(first >= kStart && first < kStart + 1.0);
  Table targets, side;
  CHECK(ReadCsv(dir + "/truth_targets_t19e.csv", targets) && ReadCsv(dir + "/truth_sidescan_t19e.csv", side));
  std::map<std::string, std::string> types;
  for (const auto& r : targets) {
    types[r.at("id")] = r.at("type");
    CHECK(!std::isnan(Num(r, "length_m")) && !std::isnan(Num(r, "heading_deg")) &&
          !std::isnan(Num(r, "top_below_datum_m")));
  }
  CHECK(types.size() == 3 && types["epave_A"] == "wreck" && types["roche_B"] == "rock" && types["bloc_C"] == "wreck");

  SonarLog log;
  std::string err;
  CHECK(log.Open(dir + "/simule_hds_t19e.sl2", err));
  CHECK(log.Format() == kFormatSl2);
  std::vector<SonarFrame> frames;
  std::vector<std::vector<uint8_t>> pix;
  SonarFrame fr;
  while (log.Next(fr)) {
    if (fr.chan != kChanSideComposite) continue;
    const uint8_t* s = log.Samples(fr);
    CHECK(s != nullptr && fr.samples == 400 && fr.HasPosition());
    frames.push_back(fr);
    pix.emplace_back(s, s + fr.samples);
  }
  CHECK(frames.size() > 100);
  const double span = (frames.back().timeMs - frames.front().timeMs) / 1000.0;
  CHECK(std::fabs(span - (kEnd - kStart)) < 1.0);
  const double hz = (frames.size() - 1) / span;

  // chaque écho de la vérité : ping du journal à la même heure, position de l'écran près du transducteur vrai,
  // écho au-dessus du fond à la portée oblique vraie ; épave, roche et bloc vus avec leur ombre
  std::map<std::string, int> sightings, shadows, strong;
  double maxPos = 0;
  for (const auto& r : side) {
    CHECK(r.at("output") == "hds_sl2");
    const double t = Num(r, "t_sim");
    CHECK(t >= kStart && t <= kEnd);
    const int32_t ms = static_cast<int32_t>(std::lround((t - first) * 1000.0)) + frames.front().timeMs;
    size_t k = 0;
    for (size_t i = 1; i < frames.size(); ++i)
      if (std::abs(frames[i].timeMs - ms) < std::abs(frames[k].timeMs - ms)) k = i;
    CHECK(std::abs(frames[k].timeMs - ms) <= 2);
    maxPos = std::max(maxPos, DistM(frames[k].Lat(), frames[k].Lon(), Num(r, "transducer_lat"), Num(r, "transducer_lon")));
    const bool port = r.at("side") == "port";
    const size_t n = pix[k].size() / 2;
    std::vector<uint8_t> half(n);
    for (size_t i = 0; i < n; ++i) half[i] = port ? pix[k][n - 1 - i] : pix[k][n + i];  // du centre vers le loin
    const Echo e = EchoAt(half, frames[k].LowerM(), Num(r, "slant_min_m"), Num(r, "slant_max_m"), 0.5);
    const std::string id = r.at("target");
    ++sightings[id];
    shadows[id] += !r.at("shadow_end_m").empty();
    strong[id] += e.peak >= e.median + 40;
  }
  CHECK(maxPos < 10.0);
  for (const char* id : {"epave_A", "roche_B", "bloc_C"}) CHECK(shadows[id] >= 1 && strong[id] >= 1);
  std::printf("T19e : journal SL2, %zu pings latéraux (%.2f pings/s) sur %.1f s, premier ping à %.3f s ; écran à %.1f m "
              "au plus du transducteur vrai ; vus avec ombre :", frames.size(), hz, span, first, maxPos);
  for (const auto& s : sightings)
    std::printf(" %s %d (%d ombres, %d nets)", s.first.c_str(), s.second, shadows[s.first], strong[s.first]);
  std::printf("\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::printf("usage : test_sonar_data --t19d <dossier> | --t19e <dossier>\n");
    return 2;
  }
  const std::string mode = argv[1], dir = argv[2];
  int fail = 2;
  if (mode == "--t19d") fail = TestT19d(dir);
  else if (mode == "--t19e") fail = TestT19e(dir);
  std::printf(fail ? "ÉCHEC\n" : "données d'essai conformes à leur vérité\n");
  return fail;
}
