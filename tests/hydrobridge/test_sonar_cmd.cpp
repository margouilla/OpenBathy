// OpenBathy - HydroBridge : essai de la commande sonar (recalage des journaux d'écran, T14c)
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

// test_sonar_cmd --dir <dossier> --capture <hydrosim_n2k_t14c.tsv> --nav <hydrosim_nav_t14c.tsv>
//                --log-nmea <simule_ecran_nmea.sl2> --log-seul <simule_ecran_seul.sl2>
// Données SIMULÉES (HydroSim, set tests/hydrobridge/data/set_t14c.json ; jamais DATAtest) : une même exécution donne
// la dorsale NMEA 2000 (HS75, DST810, écran qui envoie sa profondeur à l'adresse 2), deux journaux d'écran et la
// vérité de navigation.
// 1. Brut fabriqué à partir de la capture (RawRecorder, horloge d'essai : rien n'attend ; horloge du PC à +2,1 s),
//    unités YD RAW et repères GNSS comme le ferait une connexion ; registre : latences et immersions des sondeurs.
// 2. Piste de navigation tirée du brut (ReplayNavigation) : position, cap, assiette, pilonnement, heure GNSS.
// 3. hydrobridge sonar sur des copies des journaux (A-VALIDER Q46 h 1 : heure décalée et dérivée sur une copie) :
//    - écran qui envoie sa profondeur, heure exacte puis décalée de −12,345 s et dérivant de +500 ppm : recalage par
//      les profondeurs (n2k/2), heure de chaque ping retrouvée à moins de 0,05 s de l'heure vraie ;
//    - écran qui ne l'envoie pas (autres sondeurs du brut à d'autres places : écartés), heure exacte puis décalée de
//      +3,21 s et dérivant de −300 ppm : recalage par la route, même seuil ;
//    - journal décalé de deux jours : repli sur la navigation du journal, avertissement ; puis --decalage ;
//    - --decalage loin du décalage mesuré : avertissement ;
//    - position de chaque ping avec la navigation recalée comparée à la vérité (antenne du HS75) ;
//    - recette « sonar » relue (JSON), journal et brut inchangés (empreintes), recette existante refusée sauf
//      --remplacer, options refusées.
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/Config.h"
#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"
#include "service/Service.h"

#include "bathycore/sonar/SonarLog.h"
#include "bathycore/sonar/TimeAlign.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      std::fflush(stdout);                                        \
      return 1;                                                   \
    }                                                             \
  } while (0)

namespace fs = std::filesystem;
namespace sonar = bathycore::sonar;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (départ de la capture)
constexpr int64_t kBaseMono = 1000000000000LL;             // horloge monotone de l'essai au départ
constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kMaxErrS = 0.05;                           // consigne T14c

// ---------------------------------------------------------------- capture
struct Line {
  double t = 0;
  std::string output, bytes;
};

bool Unescape(const std::string& s, std::string& out) {
  out.clear();
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\') {
      out.push_back(s[i]);
      continue;
    }
    if (++i >= s.size()) return false;
    switch (s[i]) {
      case 'r': out.push_back('\r'); break;
      case 'n': out.push_back('\n'); break;
      case 't': out.push_back('\t'); break;
      case '\\': out.push_back('\\'); break;
      case 'x':
        if (i + 2 >= s.size()) return false;
        out.push_back(static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
        i += 2;
        break;
      default: return false;
    }
  }
  return true;
}

bool LoadCapture(const std::string& path, std::vector<Line>& lines) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  while (std::getline(f, row)) {
    if (row.empty() || row[0] == '#') continue;
    std::vector<std::string> c;
    size_t p = 0;
    for (int k = 0; k < 4; ++k) {
      const size_t q = row.find('\t', p);
      if (q == std::string::npos) return false;
      c.push_back(row.substr(p, q - p));
      p = q + 1;
    }
    c.push_back(row.substr(p));
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

// Vérité de navigation (point de référence du navire)
struct Truth {
  double t = 0, lat = 0, lon = 0, heading = 0, roll = 0, pitch = 0;
};

// Heure vraie du premier ping de chaque journal (s simulées) : la date du journal est tronquée à la seconde et son
// heure relative part du premier ping, tiré par HydroSim à une phase de 0 à 0,2 s ; heure vraie d'un ping = heure
// du journal d'origine + cette phase (« # premier_ping<TAB>fichier<TAB>t_sim » de la vérité de navigation)
std::map<std::string, double> gFirstPing;

bool LoadTruth(const std::string& path, std::vector<Truth>& v) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  const std::string tag = "# premier_ping\t";
  while (std::getline(f, row)) {
    if (row.compare(0, tag.size(), tag) == 0) {
      const size_t tab = row.find('\t', tag.size());
      if (tab == std::string::npos) return false;
      gFirstPing[row.substr(tag.size(), tab - tag.size())] = std::strtod(row.c_str() + tab + 1, nullptr);
      continue;
    }
    if (row.empty() || row[0] == '#') continue;
    double c[9];
    const char* p = row.c_str();
    for (double& x : c) {
      char* e = nullptr;
      x = std::strtod(p, &e);
      p = e;
    }
    v.push_back({c[0], c[1], c[2], c[3], c[6], c[7]});
  }
  return v.size() > 100 && gFirstPing.size() == 2;
}

// Phase du premier ping d'un journal rangé (simule_<fichier>), en µs
int64_t PhaseUs(const std::string& original) {
  std::string name = fs::u8path(original).filename().u8string();
  if (name.compare(0, 7, "simule_") == 0) name = name.substr(7);
  const auto it = gFirstPing.find(name);
  return it == gFirstPing.end() ? 0 : static_cast<int64_t>(std::llround(it->second * 1e6));
}

// Antenne du HS75 (bras de levier [0,5 ; 0 ; −2,8] m) à l'instant t (s simulées)
bool TruthAntenna(const std::vector<Truth>& v, double t, double& lat, double& lon) {
  auto it = std::lower_bound(v.begin(), v.end(), t, [](const Truth& a, double x) { return a.t < x; });
  if (it == v.end() || it == v.begin()) return false;
  const Truth& b = *it;
  const Truth& a = *(it - 1);
  const double w = (t - a.t) / (b.t - a.t);
  const auto mix = [&](double x, double y) { return x + w * (y - x); };
  double dh = b.heading - a.heading;
  if (dh > 180) dh -= 360;
  if (dh < -180) dh += 360;
  const double h = (a.heading + w * dh) * kDeg, r = mix(a.roll, b.roll) * kDeg, p = mix(a.pitch, b.pitch) * kDeg;
  const double lx = 0.5, ly = 0, lz = -2.8;
  // R = Rz(cap)·Ry(tangage)·Rx(roulis) (repère du contrat C2 § 1)
  const double xl = std::cos(p) * lx + std::sin(p) * std::sin(r) * ly + std::sin(p) * std::cos(r) * lz;
  const double yl = std::cos(r) * ly - std::sin(r) * lz;
  const double n = std::cos(h) * xl - std::sin(h) * yl, e = std::sin(h) * xl + std::cos(h) * yl;
  lat = mix(a.lat, b.lat) + n / 111200.0;
  lon = mix(a.lon, b.lon) + e / (111320.0 * std::cos(mix(a.lat, b.lat) * kDeg));
  return true;
}

double DistM(double la1, double lo1, double la2, double lo2) {
  const double n = (la2 - la1) * 111200.0, e = (lo2 - lo1) * 111320.0 * std::cos(la1 * kDeg);
  return std::sqrt(n * n + e * e);
}

// ---------------------------------------------------------------- brut fabriqué
const char* const kRegistry =
    R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":"yd_raw","latency_s":0.02}],)"
    R"("sounders":[{"key":"n2k/35","transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8],"latency_s":0.08},)"
    R"({"key":"n2k/2","transducer_depth_m":0.5,"offset_m":[-3.5,-0.4,3.7],"latency_s":0.05}]})";

int MakeRaw(const fs::path& dir, const std::vector<Line>& capture, std::vector<std::string>& files) {
  fs::create_directories(dir);
  std::atomic<int64_t> clock{kBaseMono - 1000000000LL};
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T14C";
  ro.registryJson = kRegistry;
  ro.monoClockForTests = [&clock] { return clock.load(); };
  ro.systemOffsetNsForTests = kStartNs + 2100000000LL - kBaseMono;  // heure du PC : +2,1 s
  io::RawRecorder rec;
  CHECK(rec.open(ro));
  io::RawConnection rc;
  rc.name = "n2k";
  rc.encoding = "n2k-ydraw";
  rc.transport = "UDP:0.0.0.0:1457";
  rc.simulated = true;
  const int conn = rec.addConnection(rc);
  CHECK(conn >= 0);
  io::N2kFramer framer(false);
  decode::N2kStream stream(decode::N2kFormat::YdRaw);
  bool ok = true;
  size_t marks = 0;
  const io::N2kFramer::Sink sink = [&](const char* d, size_t n) {
    int64_t mono = 0;
    ok = rec.write(conn, d, n, &mono) && ok;
    std::vector<decode::N2kMessage> msgs;
    stream.push(std::string_view(d, n), msgs);
    for (const auto& m : msgs) {
      int64_t utc = 0;
      if (decode::N2kGnssTime(m, utc)) {
        ok = rec.gnssClock(conn, mono, utc, "PGN" + std::to_string(m.pgn), m.source) && ok;
        ++marks;
      }
    }
  };
  for (const Line& l : capture) {
    if (l.output != "yd") continue;
    clock = kBaseMono + static_cast<int64_t>(std::llround(l.t * 1e9));
    framer.push(l.bytes.data(), l.bytes.size(), sink);
    framer.flush(sink);
  }
  CHECK(ok && marks > 400);
  clock = clock.load() + 1000000000LL;
  std::vector<io::RawFileInfo> fi;
  CHECK(rec.close(&fi));
  files.clear();
  for (const auto& f : fi) files.push_back(f.path);
  std::printf("Brut fabriqué : %zu fichier(s), %zu repères GNSS\n", files.size(), marks);
  return 0;
}

// ---------------------------------------------------------------- copies des journaux (SL2)
uint32_t U32(const std::string& b, size_t p) {
  return uint32_t(uint8_t(b[p])) | uint32_t(uint8_t(b[p + 1])) << 8 | uint32_t(uint8_t(b[p + 2])) << 16 |
         uint32_t(uint8_t(b[p + 3])) << 24;
}
void PutU32(std::string& b, size_t p, uint32_t v) {
  for (int k = 0; k < 4; ++k) b[p + static_cast<size_t>(k)] = static_cast<char>((v >> (8 * k)) & 0xFF);
}

// Copie d'un .sl2 dont l'heure est faussée : heure du journal = heure vraie + e0 + dérive × (heure vraie − début) ;
// date de la 1re trame (secondes entières, toutes les trames) et heure relative (ms) réécrites
bool ShiftedCopy(const std::string& src, const std::string& dst, double e0, double driftPpm) {
  std::string b;
  if (!bathycore::util::ReadWholeFile(src, b) || b.size() < 8 + 144) return false;
  std::vector<size_t> frames;
  for (size_t p = 8; p + 144 <= b.size();) {
    frames.push_back(p);
    const size_t size = uint8_t(b[p + 28]) | size_t(uint8_t(b[p + 29])) << 8;
    if (size < 144) return false;
    p += size;
  }
  const double date0 = U32(b, frames.front() + 60);
  const double first = date0 + double(int32_t(U32(b, frames.front() + 140))) * 1e-3;
  const double l0 = first + e0;
  const uint32_t date = static_cast<uint32_t>(std::floor(l0));
  for (size_t p : frames) {
    const double t = date0 + double(int32_t(U32(b, p + 140))) * 1e-3;  // heure vraie
    const double l = t + e0 + driftPpm * 1e-6 * (t - first);
    PutU32(b, p + 60, date);
    PutU32(b, p + 140, static_cast<uint32_t>(std::llround((l - date) * 1000.0)));
  }
  std::string err;
  return bathycore::util::WriteFileReplace(dst, b, err);
}

// ---------------------------------------------------------------- commande et recette
struct CliRun {
  int code = -1;
  std::string out, err;
};

CliRun Cli(const std::vector<std::string>& extra) {
  CliRun r;
  std::vector<std::string> args = {"hydrobridge", "sonar", "--langue", "fr"};
  args.insert(args.end(), extra.begin(), extra.end());
  cli::CliContext c;
  c.out = [&](const std::string& l) {
    r.out += l + "\n";
    std::printf("  | %s\n", l.c_str());
  };
  c.err = [&](const std::string& l) {
    r.err += l + "\n";
    std::printf("  ! %s\n", l.c_str());
  };
  c.hbVersion = "0.0.0-essai";
  r.code = cli::RunCli(args, c);
  return r;
}

bool LoadJson(const std::string& path, Json& j) {
  std::string text, err;
  return bathycore::util::ReadWholeFile(path, text) && Json::Parse(text, j, err);
}

// Erreur maximale (s) de l'heure GNSS recalée des pings d'une copie, par rapport à l'heure vraie (journal d'origine
// écrit par HydroSim à l'heure de la simulation, à la ms, plus la phase du premier ping)
int MaxTimeError(const std::string& original, const std::string& copy, const Json& recipe, double& maxErr) {
  sonar::SonarLog a, b;
  std::string err;
  CHECK(a.Open(original, err) && a.BuildIndex(err) && b.Open(copy, err) && b.BuildIndex(err));
  sonar::LogPings pa, pb;
  CHECK(sonar::ReadLogPings(a, pa) && sonar::ReadLogPings(b, pb) && pa.pings.size() == pb.pings.size());
  const Json& al = recipe["alignment"];
  sonar::TimeAlignResult r;
  r.refUs = static_cast<int64_t>(al["origin_log_us"].num());
  r.offsetS = al["offset_s"].num();
  r.driftPpm = al["drift_ppm"].num();
  maxErr = 0;
  const int64_t phase = PhaseUs(original);
  for (size_t i = 0; i < pa.pings.size(); ++i)
    maxErr = std::max(maxErr, std::fabs(double(r.GnssUs(pb.pings[i].tUs) - (pa.pings[i].tUs + phase)) * 1e-6));
  return 0;
}

std::string RecipePath(const fs::path& outDir, const std::string& log) {
  return (outDir / (fs::u8path(log).stem().u8string() + "_SIMULATION.sonar.json")).u8string();
}

// Écart quadratique (m) entre la navigation de HydroBridge à l'heure recalée de chaque ping et la vérité (antenne
// du HS75 à l'heure vraie), et le même écart sans recalage (heure du journal prise telle quelle)
int NavError(const std::vector<process::RecipeNavPoint>& nav, const std::vector<Truth>& truth,
             const std::string& original, const std::string& copy, const Json& recipe, double& rms, double& rmsRaw) {
  sonar::SonarLog a, b;
  std::string err;
  CHECK(a.Open(original, err) && a.BuildIndex(err) && b.Open(copy, err) && b.BuildIndex(err));
  sonar::LogPings pa, pb;
  CHECK(sonar::ReadLogPings(a, pa) && sonar::ReadLogPings(b, pb));
  const Json& al = recipe["alignment"];
  sonar::TimeAlignResult r;
  r.refUs = static_cast<int64_t>(al["origin_log_us"].num());
  r.offsetS = al["offset_s"].num();
  r.driftPpm = al["drift_ppm"].num();
  const auto navAt = [&](int64_t us, double& lat, double& lon) {
    auto it = std::lower_bound(nav.begin(), nav.end(), us * 1000,
                               [](const process::RecipeNavPoint& p, int64_t x) { return p.utcNs < x; });
    if (it == nav.end() || it == nav.begin()) return false;
    const auto& q = *it;
    const auto& p = *(it - 1);
    const double w = double(us * 1000 - p.utcNs) / double(q.utcNs - p.utcNs);
    lat = p.lat + w * (q.lat - p.lat);
    lon = p.lon + w * (q.lon - p.lon);
    return true;
  };
  double s = 0, s0 = 0;
  size_t n = 0, n0 = 0;
  for (size_t i = 0; i < pa.pings.size(); ++i) {
    double tl = 0, tn = 0, la = 0, lo = 0;
    if (!TruthAntenna(truth, double(pa.pings[i].tUs + PhaseUs(original) - kStartNs / 1000) * 1e-6, tl, tn))
      continue;
    if (navAt(r.GnssUs(pb.pings[i].tUs), la, lo)) {
      const double d = DistM(tl, tn, la, lo);
      s += d * d;
      ++n;
    }
    if (navAt(pb.pings[i].tUs, la, lo)) {
      const double d = DistM(tl, tn, la, lo);
      s0 += d * d;
      ++n0;
    }
  }
  CHECK(n > 500);
  rms = std::sqrt(s / double(n));
  rmsRaw = n0 ? std::sqrt(s0 / double(n0)) : -1;
  return 0;
}

std::string Sha(const std::string& p) { return bathycore::util::Sha256::OfFile(p); }

int Test(const fs::path& base, const std::string& capturePath, const std::string& navPath, const std::string& logNmea,
         const std::string& logSeul) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  std::vector<Truth> truth;
  CHECK(LoadTruth(navPath, truth));
  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  std::map<std::string, std::string> rawSha;
  for (const auto& f : raw) rawSha[f] = Sha(f);

  // ---- piste de navigation tirée du brut
  cli::RawSessionInfo s;
  std::string err;
  std::vector<std::string> files;
  CHECK(cli::FindSessionFiles(sess.u8string(), files, err) && cli::OpenRawSession(files, s, err));
  CHECK(s.simulated && s.configKnown);
  service::ReplayNavigationResult rn;
  CHECK(service::ReplayNavigation(cli::MakeReplayFeed(s, nullptr), s.recipe, s.simulated, cli::kSonarNavStepNs, rn,
                                  err));
  size_t heading = 0, attitude = 0, heave = 0, gnssTime = 0;
  for (const auto& p : rn.nav) {
    heading += p.hasHeading;
    attitude += p.hasAttitude;
    heave += p.hasHeave;
    gnssTime += !p.systemTime;
  }
  std::printf("Piste : %zu points (cap %zu, assiette %zu, pilonnement %zu, heure GNSS %zu) ; %zu sondes, %zu flux\n",
              rn.nav.size(), heading, attitude, heave, gnssTime, rn.soundings.size(), rn.streams.size());
  // premier point : avant la première mesure de cap et d'assiette (jamais extrapolées)
  CHECK(rn.nav.size() > 2300 && heading + 1 >= rn.nav.size() && attitude + 1 >= rn.nav.size() &&
        heave + 1 >= rn.nav.size());
  CHECK(gnssTime == rn.nav.size() && rn.streams.size() == 2 && rn.simulated);
  for (size_t i = 1; i < rn.nav.size(); ++i) CHECK(rn.nav[i].utcNs > rn.nav[i - 1].utcNs);
  {  // piste comparée à la vérité (antenne du HS75) : erreur du GNSS simulé (σ 0,6 m) ; cap comparé
    double s2 = 0, h2 = 0, lagSum = 0;
    size_t n = 0, nh = 0, lagN = 0;
    for (const auto& p : rn.nav) {
      double la = 0, lo = 0;
      const double t = double(p.utcNs - kStartNs) * 1e-9;
      if (!TruthAntenna(truth, t, la, lo)) continue;
      const double d = DistM(la, lo, p.lat, p.lon);
      s2 += d * d;
      ++n;
      {  // retard de la piste le long de la route : écart projeté sur la vitesse vraie
        double la2 = 0, lo2 = 0;
        if (TruthAntenna(truth, t + 0.5, la2, lo2)) {
          const double vn = (la2 - la) * 111200.0 / 0.5, ve = (lo2 - lo) * 111320.0 * std::cos(la * kDeg) / 0.5;
          const double v2 = vn * vn + ve * ve;
          if (v2 > 4) {
            const double en = (p.lat - la) * 111200.0, ee = (p.lon - lo) * 111320.0 * std::cos(la * kDeg);
            lagSum += (en * vn + ee * ve) / v2;
            ++lagN;
          }
        }
      }
      if (!p.hasHeading) continue;
      auto it = std::lower_bound(truth.begin(), truth.end(), t, [](const Truth& a, double x) { return a.t < x; });
      const Truth& b = *it;
      const Truth& a = *(it - 1);
      double dt = b.heading - a.heading;
      if (dt > 180) dt -= 360;
      if (dt < -180) dt += 360;
      const double th = a.heading + (t - a.t) / (b.t - a.t) * dt;
      const double dh = std::fmod(p.headingDeg - th + 720.0 + 180.0, 360.0) - 180.0;
      h2 += dh * dh;
      ++nh;
    }
    // heure de la piste : retard du cap sur la vérité (le cap n'a pas l'erreur lente du GNSS) cherché à 0,02 s près
    double bestLag = 0, bestRms = 1e300;
    for (double lag = -0.3; lag <= 0.31; lag += 0.02) {
      double e2 = 0;
      size_t m = 0;
      for (const auto& p : rn.nav) {
        if (!p.hasHeading) continue;
        const double t = double(p.utcNs - kStartNs) * 1e-9 - lag;
        auto it = std::lower_bound(truth.begin(), truth.end(), t, [](const Truth& a, double x) { return a.t < x; });
        if (it == truth.begin() || it == truth.end()) continue;
        const Truth& b = *it;
        const Truth& a = *(it - 1);
        double dt = b.heading - a.heading;
        if (dt > 180) dt -= 360;
        if (dt < -180) dt += 360;
        const double th = a.heading + (t - a.t) / (b.t - a.t) * dt;
        const double dh = std::fmod(p.headingDeg - th + 900.0, 360.0) - 180.0;
        e2 += dh * dh;
        ++m;
      }
      const double e = std::sqrt(e2 / double(m));
      if (e < bestRms) {
        bestRms = e;
        bestLag = lag;
      }
    }
    const double rms = std::sqrt(s2 / double(n)), hr = std::sqrt(h2 / double(nh));
    std::printf("Piste / vérité : position %.2f m, cap %.2f° (moyennes quadratiques, %zu points) ; retard du cap "
                "%+.2f s ; avance le long de la route %+.3f s (erreur lente du GNSS)\n", rms, hr, n, bestLag,
                lagN ? lagSum / double(lagN) : 0.0);
    CHECK(rms < 1.5 && hr < 1.0 && std::fabs(bestLag) < 0.03);
  }

  // ---- copies des journaux (Q46 h 1) ; les originaux restent intacts
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string nmea = (logs / "ecran_nmea.sl2").u8string(), seul = (logs / "ecran_seul.sl2").u8string();
  const std::string nmeaShift = (logs / "ecran_nmea_decale.sl2").u8string();
  const std::string seulShift = (logs / "ecran_seul_decale.sl2").u8string();
  const std::string farAway = (logs / "ecran_seul_2jours.sl2").u8string();
  fs::copy_file(fs::u8path(logNmea), fs::u8path(nmea), fs::copy_options::overwrite_existing);
  fs::copy_file(fs::u8path(logSeul), fs::u8path(seul), fs::copy_options::overwrite_existing);
  CHECK(ShiftedCopy(nmea, nmeaShift, -12.345, 100));
  CHECK(ShiftedCopy(seul, seulShift, 3.21, -300));
  CHECK(ShiftedCopy(seul, farAway, 2 * 86400.0, 0));
  std::map<std::string, std::string> logSha;
  for (const auto& f : {nmea, seul, nmeaShift, seulShift, farAway}) logSha[f] = Sha(f);
  const fs::path out = sess / "sonar";

  // ---- écran qui envoie sa profondeur : profondeurs de n2k/2
  {
    const CliRun r = Cli({sess.u8string(), nmea, nmeaShift});
    CHECK(r.code == 0 && r.err.empty());
    CHECK(r.out.find("recalage : profondeurs du sondeur n2k/2") != std::string::npos);
    CHECK(r.out.find("SIMULATION") != std::string::npos);
    for (const auto& [copy, e0, drift] :
         {std::make_tuple(nmea, 0.0, 0.0), std::make_tuple(nmeaShift, -12.345, 100.0)}) {
      Json j;
      CHECK(LoadJson(RecipePath(out, copy), j));
      const Json& al = j["alignment"];
      CHECK(j["format"].str() == "hydrobridge-sonar/1" && j["simulated"].boolean());
      CHECK(al["method"].str() == "depth" && al["source"].str() == "n2k/2" && al["hb_navigation"].boolean());
      double maxErr = 0;
      if (MaxTimeError(logNmea, copy, j, maxErr)) return 1;
      std::printf("%s : décalage %+.4f s (vrai %+.4f), dérive %+.1f ppm (vraie %+.1f), u95 %.4f s, "
                  "écart maximal à l'heure vraie %.4f s\n",
                  fs::u8path(copy).filename().u8string().c_str(), al["offset_s"].num(),
                  -e0 + double(PhaseUs(logNmea)) * 1e-6, al["drift_ppm"].num(),
                  -drift, al["u95_s"].num(), maxErr);
      CHECK(maxErr < kMaxErrS);
      CHECK(al["u95_s"].num() < 0.2);
      // les autres sondeurs (DST810) et la route sont essayés ; le DST810 est écarté (autre transducteur)
      bool dst = false, track = false;
      for (size_t k = 0; k < al["trials"].size(); ++k) {
        const Json& t = al["trials"][k];
        if (t["method"].str() == "depth" && t["source"].str() == "n2k/35") dst = !t["accepted"].boolean();
        if (t["method"].str() == "track") track = true;
      }
      CHECK(dst && track);
      double rms = 0, rmsRaw = 0;
      if (NavError(rn.nav, truth, logNmea, copy, j, rms, rmsRaw)) return 1;
      std::printf("  position des pings, navigation recalée / vérité : %.2f m (heure du journal telle quelle : "
                  "%.2f m)\n", rms, rmsRaw);
      CHECK(rms < 1.5);
    }
  }
  // ---- écran qui ne l'envoie pas : route
  {
    const CliRun r = Cli({sess.u8string(), seul, seulShift});
    CHECK(r.code == 0 && r.err.empty());
    CHECK(r.out.find("recalage : route (positions du journal)") != std::string::npos);
    for (const auto& [copy, e0, drift] :
         {std::make_tuple(seul, 0.0, 0.0), std::make_tuple(seulShift, 3.21, -300.0)}) {
      Json j;
      CHECK(LoadJson(RecipePath(out, copy), j));
      const Json& al = j["alignment"];
      CHECK(al["method"].str() == "track" && al["hb_navigation"].boolean());
      size_t rejected = 0;
      for (size_t k = 0; k < al["trials"].size(); ++k) {
        const Json& t = al["trials"][k];
        if (t["method"].str() == "depth") {
          CHECK(!t["accepted"].boolean());
          ++rejected;
        }
      }
      CHECK(rejected == 2);  // DST810 et écran qui envoie : autres transducteurs
      double maxErr = 0;
      if (MaxTimeError(logSeul, copy, j, maxErr)) return 1;
      std::printf("%s : décalage %+.4f s (vrai %+.4f), dérive %+.1f ppm (vraie %+.1f), u95 %.4f s, "
                  "écart maximal à l'heure vraie %.4f s\n",
                  fs::u8path(copy).filename().u8string().c_str(), al["offset_s"].num(),
                  -e0 + double(PhaseUs(logSeul)) * 1e-6, al["drift_ppm"].num(),
                  -drift, al["u95_s"].num(), maxErr);
      CHECK(maxErr < kMaxErrS);
      double rms = 0, rmsRaw = 0;
      if (NavError(rn.nav, truth, logSeul, copy, j, rms, rmsRaw)) return 1;
      std::printf("  position des pings, navigation recalée / vérité : %.2f m (heure du journal telle quelle : "
                  "%.2f m)\n", rms, rmsRaw);
      CHECK(rms < 1.5);
    }
  }
  // ---- recette existante : refusée sans --remplacer
  {
    const CliRun r = Cli({sess.u8string(), seul});
    CHECK(r.code == 1 && r.err.find("--remplacer") != std::string::npos);
    const CliRun r2 = Cli({sess.u8string(), seul, "--remplacer"});
    CHECK(r2.code == 0);
  }
  // ---- journal deux jours plus tard : repli sur la navigation du journal, avertissement
  {
    const CliRun r = Cli({sess.u8string(), farAway});
    CHECK(r.code == 0);
    CHECK(r.out.find("recalage : aucun, navigation du journal") != std::string::npos);
    CHECK(r.out.find("AVERTISSEMENT : recalage impossible") != std::string::npos);
    Json j;
    CHECK(LoadJson(RecipePath(out, farAway), j));
    const Json& al = j["alignment"];
    CHECK(al["method"].str() == "log_nav" && !al["hb_navigation"].boolean() && al["u95_s"].isNull());
    CHECK(al["warnings"].size() == 1 && al["warnings"][size_t(0)]["code"].str() == "fallback");
    CHECK(al["warnings"][size_t(0)]["issue"].str() == "no_overlap");
    // --decalage : le décalage connu est imposé (deux jours, moins la phase du premier ping)
    const double forced = -172800.0 + double(PhaseUs(logSeul)) * 1e-6;
    char forcedText[32];
    std::snprintf(forcedText, sizeof forcedText, "%.6f", forced);
    const CliRun f = Cli({sess.u8string(), farAway, "--decalage", forcedText, "--remplacer"});
    CHECK(f.code == 0 && f.out.find("recalage : décalage imposé (--decalage)") != std::string::npos);
    CHECK(f.out.find("AVERTISSEMENT") == std::string::npos);
    Json k;
    CHECK(LoadJson(RecipePath(out, farAway), k));
    CHECK(k["alignment"]["method"].str() == "forced" && k["alignment"]["hb_navigation"].boolean());
    CHECK(std::fabs(k["alignment"]["offset_s"].num() - forced) < 1e-6);
    CHECK(std::fabs(k["options"]["forced_offset_s"].num() - forced) < 1e-6);
    double maxErr = 0;
    if (MaxTimeError(logSeul, farAway, k, maxErr)) return 1;
    CHECK(maxErr < 0.002);
  }
  // ---- --decalage loin du décalage mesuré : avertissement ; anglais (--offset)
  {
    const CliRun r = Cli({sess.u8string(), nmea, "--offset", "0,5", "--remplacer"});
    CHECK(r.code == 0 && r.out.find("AVERTISSEMENT : décalage imposé à") != std::string::npos);
    Json j;
    CHECK(LoadJson(RecipePath(out, nmea), j));
    CHECK(j["alignment"]["method"].str() == "forced" && j["alignment"]["warnings"][size_t(0)]["code"].str() == "forced_differs");
  }
  // ---- usage
  {
    CHECK(Cli({sess.u8string()}).code == 2);
    CHECK(Cli({sess.u8string(), nmea, "--decalage", "abc"}).code == 2);
    CHECK(Cli({sess.u8string(), nmea, "--json"}).code == 2);
    const CliRun r = Cli({sess.u8string(), (logs / "absent.sl2").u8string()});
    CHECK(r.code == 1 && !r.err.empty());
    std::vector<std::string> args = {"hydrobridge", "sonar", "--aide", "--langue", "en"};
    std::string help;
    cli::CliContext c;
    c.out = [&](const std::string& l) { help += l + "\n"; };
    c.err = c.out;
    CHECK(cli::RunCli(args, c) == 0 && help.find("--offset") != std::string::npos);
    app::SetLanguage(app::Language::Fr);
  }
  // ---- ni le journal ni le brut ne sont modifiés
  for (const auto& kv : logSha) CHECK(Sha(kv.first) == kv.second);
  for (const auto& kv : rawSha) CHECK(Sha(kv.first) == kv.second);
  std::printf("Journaux et brut inchangés : OK\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, nav, logNmea, logSeul;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--capture") capture = args[i + 1];
    else if (args[i] == "--nav") nav = args[i + 1];
    else if (args[i] == "--log-nmea") logNmea = args[i + 1];
    else if (args[i] == "--log-seul") logSeul = args[i + 1];
  }
  if (dir.empty() || capture.empty() || nav.empty() || logNmea.empty() || logSeul.empty()) {
    std::printf("usage : test_sonar_cmd --dir <d> --capture <c> --nav <v> --log-nmea <j> --log-seul <j>\n");
    return 2;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  const int r = Test(base, capture, nav, logNmea, logSeul);
  if (r == 0) {
    fs::remove_all(base, ec);
    std::printf("Tous les essais de la commande sonar réussis\n");
  }
  return r;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) a.push_back(fs::path(argv[i]).u8string());
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
