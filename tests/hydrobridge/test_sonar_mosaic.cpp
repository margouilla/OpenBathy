// OpenBathy - essais de HydroBridge : mosaïque du sonar latéral avec la navigation de HydroBridge (T14d)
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

// test_sonar_mosaic --dir <d> --capture <hydrosim_n2k_t14d.tsv> --nav <hydrosim_nav_t14d.tsv>
//                   --cibles <hydrosim_cibles_t14d.tsv> --lateral <hydrosim_lateral_t14d.tsv> --log <simule_hds_t14d.sl2>
// Données SIMULÉES (HydroSim 0.9.3, set tests/hydrobridge/data/set_t14d.json, copie réduite de essai_cibles_sl.json ;
// jamais DATAtest) : une même exécution donne la dorsale NMEA 2000 (HS75 : position de l'antenne, cap, assiette), le
// journal .sl2 de l'écran HDS (voie latérale ; positions de l'antenne, arrondies au mètre) et la vérité (cibles,
// échos de chaque ping, navigation).
// 1. Brut fabriqué à partir de la capture (comme test_sonar_cmd) ; piste de navigation (ReplayNavigation).
// 2. Commande : hydrobridge sonar (recette), puis --mosaique --levier (recalage repris de la recette), GeoTIFF et
//    recette relus ; copie du journal à l'heure décalée : mosaïque avec recalage au passage ; sans --levier : décalage
//    estimé ; --pixel ; refus (mosaïque existante, options sans --mosaique) ; journal et brut inchangés ; le même
//    journal récrit en XTF et en JSF (T19g, tests/libs/sonar_xtf_synth.h) : même recalage et même mosaïque.
// 3. Position des cibles lue sur des mosaïques d'un seul passage (libs/sonar, mêmes réglages que la commande) avec
//    trois navigations : journal brut (comme ReefMaster), journal avec le décalage estimé par BathyView, HydroBridge
//    (bras de levier du transducteur) ; écarts le long des lignes et en travers, par cible et par sens, à la position
//    attendue (échos de truth_sidescan.csv placés avec la navigation vraie) et au centre de la cible ; écart entre
//    deux passages de sens opposés.
// 4. Contrôle par ping (truth_sidescan.csv) : position du transducteur ; portée oblique de l'écho dans la voie
//    latérale du journal.
// 5. Journaux du même navire écrits par HydroSim (facultatifs, --journaux) : Humminbird et Garmin (T19f,
//    --log-hum, --log-rsd), XTF et JSF (T19g, --journaux-xtf, --log-xtf, --log-jsf : écrivains HS-2, mêmes pings que
//    le .sl2, échantillons comparés à ceux du .sl2 bord par bord ; recalage par la position du navire du XTF, par la
//    position du capteur du JSF sans puis avec --levier, A-VALIDER Q63 b) ; recalage, transducteur, portée oblique et
//    mosaïque de chaque passage comparés à la vérité.
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"
#include "service/Service.h"

#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/sonar/TimeAlign.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "../libs/sonar_xtf_synth.h"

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
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static bool gSoftFail = false;
// critère vérifié sans arrêter l'essai (le tableau des écarts est écrit en entier)
#define SOFT(c)                                                   \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      gSoftFail = true;                                           \
    }                                                             \
  } while (0)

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

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kDegM = 111194.92664;  // comme libs/sonar (sphère de rayon moyen)
const double kLever[3] = {-3.5, -0.4, 3.7};  // transducteur du HDS / antenne du HS75 (set : (−3 ; −0,4 ; 0,9) − (0,5 ; 0 ; −2,8))

// ---------------------------------------------------------------- capture (comme test_sonar_cmd)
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

// Tableau TSV à entête « # col1<TAB>col2… » (dernière ligne « # » avant les données)
using Row = std::map<std::string, std::string>;
bool LoadTable(const std::string& path, std::vector<Row>& rows, std::map<std::string, double>* tags = nullptr) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::vector<std::string> head;
  std::string row;
  auto split = [](const std::string& s) {
    std::vector<std::string> v;
    size_t p = 0;
    while (true) {
      const size_t q = s.find('\t', p);
      v.push_back(s.substr(p, q == std::string::npos ? std::string::npos : q - p));
      if (q == std::string::npos) break;
      p = q + 1;
    }
    return v;
  };
  while (std::getline(f, row)) {
    if (!row.empty() && row.back() == '\r') row.pop_back();
    if (row.empty()) continue;
    if (row[0] == '#') {
      if (tags && row.compare(0, 15, "# premier_ping\t") == 0) {
        const auto v = split(row.substr(2));
        if (v.size() == 3) (*tags)[v[1]] = std::strtod(v[2].c_str(), nullptr);
      } else if (row.size() > 2 && row.find('\t') != std::string::npos) {
        head = split(row.substr(2));
      }
      continue;
    }
    const auto v = split(row);
    if (v.size() != head.size()) return false;
    Row r;
    for (size_t k = 0; k < v.size(); ++k) r[head[k]] = v[k];
    rows.push_back(r);
  }
  return !rows.empty();
}
double Num(const Row& r, const char* k) {
  auto it = r.find(k);
  return it == r.end() ? NAN : std::strtod(it->second.c_str(), nullptr);
}

// ---------------------------------------------------------------- brut fabriqué (comme test_sonar_cmd)
const char* const kRegistry =
    R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":"yd_raw","latency_s":0.02}]})";

int MakeRaw(const fs::path& dir, const std::vector<Line>& capture, std::vector<std::string>& files) {
  fs::create_directories(dir);
  std::atomic<int64_t> clock{kBaseMono - 1000000000LL};
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T14D";
  ro.registryJson = kRegistry;
  ro.monoClockForTests = [&clock] { return clock.load(); };
  ro.systemOffsetNsForTests = kStartNs + 1700000000LL - kBaseMono;  // heure du PC : +1,7 s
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
    if (l.output != "ydwg_udp") continue;
    clock = kBaseMono + static_cast<int64_t>(std::llround(l.t * 1e9));
    framer.push(l.bytes.data(), l.bytes.size(), sink);
    framer.flush(sink);
  }
  CHECK(ok && marks > 300);
  clock = clock.load() + 1000000000LL;
  std::vector<io::RawFileInfo> fi;
  CHECK(rec.close(&fi));
  files.clear();
  for (const auto& f : fi) files.push_back(f.path);
  std::printf("Brut fabriqué : %zu fichier(s), %zu repères GNSS\n", files.size(), marks);
  return 0;
}

// Copie d'un .sl2 à l'heure faussée (comme test_sonar_cmd) : heure du journal = heure vraie + e0 + dérive × (heure
// vraie − début)
uint32_t U32(const std::string& b, size_t p) {
  return uint32_t(uint8_t(b[p])) | uint32_t(uint8_t(b[p + 1])) << 8 | uint32_t(uint8_t(b[p + 2])) << 16 |
         uint32_t(uint8_t(b[p + 3])) << 24;
}
void PutU32(std::string& b, size_t p, uint32_t v) {
  for (int k = 0; k < 4; ++k) b[p + static_cast<size_t>(k)] = static_cast<char>((v >> (8 * k)) & 0xFF);
}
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
    const double t = date0 + double(int32_t(U32(b, p + 140))) * 1e-3;
    const double l = t + e0 + driftPpm * 1e-6 * (t - first);
    PutU32(b, p + 60, date);
    PutU32(b, p + 140, static_cast<uint32_t>(std::llround((l - date) * 1000.0)));
  }
  std::string err;
  return bathycore::util::WriteFileReplace(dst, b, err);
}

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

std::string Sha(const std::string& p) { return bathycore::util::Sha256::OfFile(p); }

sonar::TimeAlignResult AlignOf(const Json& recipe) {
  const Json& al = recipe["alignment"];
  sonar::TimeAlignResult r;
  r.hbNavigation = al["hb_navigation"].boolean();
  r.refUs = static_cast<int64_t>(al["origin_log_us"].integer());
  r.offsetS = al["offset_s"].num();
  r.driftPpm = al["drift_ppm"].num();
  return r;
}

// ---------------------------------------------------------------- vérité des cibles
struct Echo {
  int64_t tUs = 0;
  double tSim = 0;
  std::string target, side;
  double sMin = 0, sMax = 0, alt = 0, trLat = 0, trLon = 0, hdg = 0;
};
struct Pass {
  std::string target, side;
  std::vector<Echo> e;
  double hdgDeg = 0;        // cap moyen
  double ground = 0;        // distance au sol moyenne de l'écho (m ; petite : cible survolée)
  double expLat = 0, expLon = 0;  // position attendue des échos (navigation vraie, sol plat comme la mosaïque)
  std::string dir() const { return std::cos((hdgDeg - 90) * kDeg) > 0 ? "est" : "ouest"; }
};
struct Target {
  std::string id;
  double lat = 0, lon = 0;
};

// Coordonnées locales (m) d'un point par rapport à une origine
void Local(double lat0, double lon0, double lat, double lon, double& e, double& n) {
  e = (lon - lon0) * kDegM * std::cos(lat0 * kDeg);
  n = (lat - lat0) * kDegM;
}

// Tache brillante d'une cible sur une mosaïque, dans un carré de ± `half` m autour de (lat, lon) : pixels au-dessus
// de médiane + 4 écarts-types robustes, centre de gravité pondéré par l'excès
struct Spot {
  bool ok = false;
  double lat = 0, lon = 0;
  long long n = 0;
};
Spot Locate(const sonar::SideScanMosaic& m, double lat, double lon, double half) {
  struct P {
    double e, n;
    float v;
  };
  std::vector<P> pts;
  m.forEach([&](double plon, double plat, float v) {
    double e = 0, n = 0;
    Local(lat, lon, plat, plon, e, n);
    if (std::fabs(e) <= half && std::fabs(n) <= half) pts.push_back({e, n, v});
  });
  Spot s;
  if (pts.size() < 100) return s;
  std::vector<float> v;
  for (const auto& p : pts) v.push_back(p.v);
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  const float med = v[v.size() / 2];
  for (auto& x : v) x = std::fabs(x - med);
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  const double sig = 1.4826 * v[v.size() / 2];
  const double th = med + 4 * sig;
  double sw = 0, se = 0, sn = 0;
  for (const auto& p : pts) {
    const double w = p.v - th;
    if (w <= 0) continue;
    sw += w;
    se += w * p.e;
    sn += w * p.n;
    ++s.n;
  }
  if (s.n < 5 || !(sw > 0)) return s;
  s.ok = true;
  s.lat = lat + (sn / sw) / kDegM;
  s.lon = lon + (se / sw) / (kDegM * std::cos(lat * kDeg));
  return s;
}

// Mosaïque rééchantillonnée sur une grille locale carrée (± half m autour de lat0, lon0 ; mailles de `cell` m ;
// moyenne des pixels ; NaN : vide). Rangée j vers le nord, colonne i vers l'est.
struct LocalGrid {
  int n = 0;
  double cell = 0;
  std::vector<float> v;
};
LocalGrid Resample(const sonar::SideScanMosaic& m, double lat0, double lon0, double half, double cell) {
  LocalGrid g;
  g.cell = cell;
  g.n = static_cast<int>(std::lround(2 * half / cell));
  std::vector<double> sum(size_t(g.n) * size_t(g.n), 0.0);
  std::vector<int> cnt(sum.size(), 0);
  m.forEach([&](double lon, double lat, float v) {
    double e = 0, nn = 0;
    Local(lat0, lon0, lat, lon, e, nn);
    const int i = static_cast<int>(std::floor((e + half) / cell)), j = static_cast<int>(std::floor((nn + half) / cell));
    if (i < 0 || j < 0 || i >= g.n || j >= g.n) return;
    sum[size_t(j) * size_t(g.n) + size_t(i)] += v;
    ++cnt[size_t(j) * size_t(g.n) + size_t(i)];
  });
  g.v.assign(sum.size(), NAN);
  for (size_t k = 0; k < sum.size(); ++k)
    if (cnt[k]) g.v[k] = static_cast<float>(sum[k] / cnt[k]);
  return g;
}
// Corrélation normalisée de `ref` (cellules à moins de `inner` cellules du centre) avec `g` décalée de (dx, dy)
// cellules : g(x + dx, y + dy) ≈ ref(x, y) ; NaN si le recouvrement est trop petit
double Ncc(const LocalGrid& ref, const LocalGrid& g, int inner, int dx, int dy) {
  const int c = ref.n / 2;
  double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
  int n = 0, nRef = 0;
  for (int y = c - inner; y < c + inner; ++y)
    for (int x = c - inner; x < c + inner; ++x) {
      const float a = ref.v[size_t(y) * size_t(ref.n) + size_t(x)];
      if (std::isnan(a)) continue;
      ++nRef;
      const int u = x + dx, w = y + dy;
      if (u < 0 || w < 0 || u >= g.n || w >= g.n) continue;
      const float b = g.v[size_t(w) * size_t(g.n) + size_t(u)];
      if (std::isnan(b)) continue;
      sa += a; sb += b; saa += double(a) * a; sbb += double(b) * b; sab += double(a) * b;
      ++n;
    }
  if (n < 50 || n < nRef / 3) return NAN;
  const double va = saa - sa * sa / n, vb = sbb - sb * sb / n;
  if (!(va > 0 && vb > 0)) return NAN;
  return (sab - sa * sb / n) / std::sqrt(va * vb);
}
// Déplacement (m, est et nord) de la mosaïque `g` par rapport à `ref` : maximum de corrélation, recherche grossière
// puis fine, sommet sous-maille (parabole)
bool Shift(const LocalGrid& ref, const LocalGrid& g, int inner, int maxShift, double& de, double& dn, double& score) {
  int bx = 0, by = 0;
  double best = -2;
  for (int dy = -maxShift; dy <= maxShift; dy += 2)
    for (int dx = -maxShift; dx <= maxShift; dx += 2) {
      const double c = Ncc(ref, g, inner, dx, dy);
      if (!std::isnan(c) && c > best) { best = c; bx = dx; by = dy; }
    }
  if (best < -1) return false;
  const int cx = bx, cy = by;
  for (int dy = cy - 2; dy <= cy + 2; ++dy)
    for (int dx = cx - 2; dx <= cx + 2; ++dx) {
      const double c = Ncc(ref, g, inner, dx, dy);
      if (!std::isnan(c) && c > best) { best = c; bx = dx; by = dy; }
    }
  auto sub = [](double cm, double c0, double cp) {
    if (std::isnan(cm) || std::isnan(cp)) return 0.0;
    const double d = cm - 2 * c0 + cp;
    return d < 0 ? std::max(-0.5, std::min(0.5, 0.5 * (cm - cp) / d)) : 0.0;
  };
  const double fx = bx + sub(Ncc(ref, g, inner, bx - 1, by), best, Ncc(ref, g, inner, bx + 1, by));
  const double fy = by + sub(Ncc(ref, g, inner, bx, by - 1), best, Ncc(ref, g, inner, bx, by + 1));
  de = fx * g.cell;
  dn = fy * g.cell;
  score = best;
  return true;
}

// Écart (le long de la route, en travers vers tribord ; m) entre deux positions pour un cap
void AlongAcross(double hdgDeg, double lat0, double lon0, double lat, double lon, double& along, double& across) {
  double e = 0, n = 0;
  Local(lat0, lon0, lat, lon, e, n);
  const double h = hdgDeg * kDeg;
  along = e * std::sin(h) + n * std::cos(h);
  across = e * std::cos(h) - n * std::sin(h);
}

struct Placement {  // résultat d'un passage pour une navigation
  bool ok = false;
  double along = 0, across = 0;    // à la position attendue
  double alongC = 0, acrossC = 0;  // au centre de la cible
  double east = 0;                 // déplacement vers l'est (m), pour comparer deux passages opposés
  double score = 0;                // corrélation avec la mosaïque de la navigation vraie
};

// ---- T19f : journaux Humminbird (.DAT + dossier des .SON) et Garmin (.RSD) du même navire (transducteur du HDS),
// même session ; recalage, transducteur par ping, portée oblique et mosaïque de chaque passage comparés à la vérité
struct FormatLog {
  std::string path;     // journal rangé (tests/hydrobridge/data)
  const char* key;      // nom dans le tableau des journaux (« # premier_ping »)
  const char* output;   // sortie HydroSim (truth_sidescan.csv)
  const char* kind;     // SonarLog::Kind()
  std::string table;    // tableau des journaux : hydrosim_journaux_t19f.tsv ou _t19g.tsv
  bool copyOfSl2 = false;    // T19g : XTF / JSF, recopie des pings du .sl2 de l'écran (HydroSim, HS-2)
  bool portMirrored = false; // bord bâbord lu dans l'ordre inverse de celui de HydroSim (écart connu, A-VALIDER Q63)
  bool shipPosition = false; // le journal donne aussi la position du navire (XTF de HydroSim ; A-VALIDER Q63 b)
};

// T19g : bord (0 bâbord, 1 tribord) de la voie latérale réunie, du nadir vers le large ; mirrored : bâbord lu à l'envers
uint8_t SideSample(const uint8_t* d, int half, int side, int k, bool mirrored) {
  if (side == 1) return d[half + k];
  return mirrored ? d[k] : d[half - 1 - k];
}

// T19g : HydroSim écrit chaque échantillon du .sl2 × 257 sur 16 bits ; SonarLog le ramène à 8 bits par une échelle
// logarithmique de référence fixe pour tout le fichier : le niveau lu doit être une fonction croissante de l'octet du
// .sl2. Nombre d'échantillons qui contredisent cette fonction (0 : mêmes pings, même ordre des échantillons).
struct LevelMap {
  int level[256];
  long long bad = 0, n = 0;
  LevelMap() { std::fill(level, level + 256, -1); }
  void Add(uint8_t b, uint8_t v) {
    ++n;
    if (level[b] < 0) level[b] = v;
    else if (level[b] != v) ++bad;
  }
  long long Contradictions() const {
    long long c = bad;
    int last = -1;
    for (int b = 0; b < 256; ++b) {
      if (level[b] < 0) continue;
      if (level[b] < last) ++c;
      last = std::max(last, level[b]);
    }
    return c;
  }
};

int TestFormat(const fs::path& sess, const fs::path& logs, const FormatLog& fl, const std::vector<Row>& journalRows,
               const std::map<std::string, double>& firstPing, const std::vector<sonar::TrackPoint>& pts,
               const std::vector<sonar::TrackPoint>& truthPts, const double* truthLever, const std::string& sl2,
               double sl2FirstPing) {
  std::string err;
  // copie : .DAT et dossier des .SON, ou .RSD
  const fs::path src = fs::u8path(fl.path);
  const fs::path dst = logs / src.filename();
  fs::copy_file(src, dst, fs::copy_options::overwrite_existing);
  const fs::path srcDir = src.parent_path() / src.stem();
  if (fs::is_directory(srcDir)) {
    std::error_code ec;
    fs::remove_all(logs / src.stem(), ec);
    fs::copy(srcDir, logs / src.stem(), fs::copy_options::recursive);
  }
  const std::string log = dst.u8string();
  const std::string logSha = sonar::SonarLogSha256(log);
  const fs::path out = sess / "sonar";
  const std::string recipe = (out / (dst.stem().u8string() + "_SIMULATION.sonar.json")).u8string();
  const std::string tifPath = (out / (dst.stem().u8string() + "_SIMULATION.mosaique.tif")).u8string();
  std::printf("\n== %s (%s)\n", dst.filename().u8string().c_str(), fl.kind);

  // heure vraie = heure du journal + delta
  sonar::SonarLog sl;
  CHECK(sl.Open(log, err) && sl.BuildIndex(err) && sl.End() == sonar::LogEnd::kEnd);
  const auto& side = sl.ChannelFrames(5);
  CHECK(side.size() > 300);
  const int64_t firstLogUs = sl.UtcUs(sl.Frames()[side.front()]);
  CHECK(firstPing.count(fl.key));
  const int64_t delta = kStartNs / 1000 + std::llround(firstPing.at(fl.key) * 1e6) - firstLogUs;
  CHECK(delta >= 0 && delta < 1000000);

  const CliRun r0 = Cli({sess.u8string(), log});
  CHECK(r0.code == 0 && r0.err.empty());
  if (fl.copyOfSl2) {
    // T19g (A-VALIDER Q63 b) : positions du journal = capteur (transducteur, HydroSim). XTF : position du navire
    // (celle du .sl2) prise par le recalage ; JSF (capteur seul) : sans bras de levier, recalage décalé du bras de
    // levier le long de la route divisé par la vitesse et avertissement ; avec --levier, piste portée au transducteur
    Json j0;
    CHECK(LoadJson(recipe, j0) && j0["alignment"]["method"].str() == "track");
    CHECK(j0["options"]["sensor_positions"].boolean() == !fl.shipPosition);
    const double route0 = j0["alignment"]["offset_s"].num();
    if (fl.shipPosition) {
      CHECK(r0.out.find("AVERTISSEMENT") == std::string::npos && j0["options"]["sensor_lever_arm_m"].isNull());
      std::printf("Recalage par la route (position du navire du XTF) : %+.4f s pour un décalage vrai %+.4f s\n", route0,
                  double(delta) * 1e-6);
    } else {
      const int64_t t0 = firstLogUs + delta, t1 = sl.UtcUs(sl.Frames()[side.back()]) + delta;
      double dist = 0;
      for (size_t k = 1; k < truthPts.size(); ++k) {
        if (truthPts[k - 1].tUs < t0 || truthPts[k].tUs > t1) continue;
        double de = 0, dn = 0;
        Local(truthPts[k - 1].lat, truthPts[k - 1].lon, truthPts[k].lat, truthPts[k].lon, de, dn);
        dist += std::hypot(de, dn);
      }
      const double speed = dist / (double(t1 - t0) * 1e-6), expected = double(delta) * 1e-6 + kLever[0] / speed;
      CHECK(r0.out.find("AVERTISSEMENT : positions du capteur : recalage décalé du bras de levier ; donner --levier") !=
            std::string::npos);
      std::printf("Sans bras de levier : recalage par la route %+.3f s pour un décalage vrai %+.3f s ; attendu avec la "
                  "position du capteur %+.3f s (%+.2f m le long, %.2f m/s) ; avertissement affiché\n", route0,
                  double(delta) * 1e-6, expected, kLever[0], speed);
      SOFT(std::fabs(route0 - expected) < 0.1);
      const CliRun rl = Cli({sess.u8string(), log, "--levier", "-3,5;-0,4;3,7", "--remplacer"});
      CHECK(rl.code == 0 && rl.err.empty() && rl.out.find("AVERTISSEMENT") == std::string::npos);
      Json j1;
      CHECK(LoadJson(recipe, j1) && j1["alignment"]["method"].str() == "track");
      const Json& lv = j1["options"]["sensor_lever_arm_m"];
      CHECK(lv.isArray() && lv.size() == 3 && lv[size_t(0)].num() == -3.5 && lv[size_t(2)].num() == 3.7);
      std::printf("Avec --levier : recalage par la route %+.4f s (piste portée au transducteur)\n",
                  j1["alignment"]["offset_s"].num());
    }
  }
  const CliRun r = Cli({sess.u8string(), log, "--mosaique", "--levier", "-3,5;-0,4;3,7"});
  CHECK(r.code == 0 && r.err.empty() && r.out.find("recalage repris de la recette") != std::string::npos);
  CHECK(r.out.find("AVERTISSEMENT") == std::string::npos);
  Json j;
  CHECK(LoadJson(recipe, j) && j.has("mosaic"));
  CHECK(j["log"]["format"].str() == fl.kind && j["log"]["sha256"].str() == logSha);
  CHECK(j["log"]["size"].integer() == sonar::SonarLogSize(log) && j["log"]["date_known"].boolean());
  std::string tif;
  CHECK(bathycore::util::ReadWholeFile(tifPath, tif) && bathycore::util::Sha256::OfString(tif) ==
                                                            j["mosaic"]["sha256"].str());
  const Json& mo = j["mosaic"];
  std::printf("Recette : %s, voie %lld, %lld pings ; recalage %s, %+.4f s, %+.1f ppm ; mosaïque %lld × %lld pixels "
              "de %.2f m, %lld pings placés sur %lld\n", j["log"]["format"].str().c_str(),
              j["log"]["channel"].integer(), j["log"]["pings"].integer(), j["alignment"]["method"].str().c_str(),
              j["alignment"]["offset_s"].num(), j["alignment"]["drift_ppm"].num(), mo["width"].integer(),
              mo["height"].integer(), mo["pixel_m"].num(), mo["placed"].integer(), mo["pings"].integer());
  CHECK(mo["nav_missing"].integer() == 0 && mo["placed"].integer() > 300);

  // ---- recalage comparé à la vérité
  const sonar::TimeAlignResult align = AlignOf(j);
  CHECK(align.hbNavigation);
  double worst = 0;
  for (uint32_t k : side) {
    const int64_t lu = sl.UtcUs(sl.Frames()[k]);
    worst = std::max(worst, std::fabs(double(align.GnssUs(lu) - (lu + delta)) * 1e-6));
  }
  std::printf("Heure vraie = heure du journal %+.3f s ; recalage : écart maximal à l'heure vraie %.4f s (u95 %.4f s)\n",
              double(delta) * 1e-6, worst, j["alignment"]["u95_s"].num());
  SOFT(worst < 0.05);

  // ---- T19g : mêmes pings que le .sl2 de l'écran (HydroSim recopie l'imagerie latérale) ; ordre des échantillons de
  // chaque bord comparé à celui du .sl2 (du nadir vers le large), bâbord dans les deux sens
  if (fl.copyOfSl2) {
    sonar::SonarLog ref;
    CHECK(ref.Open(sl2, err) && ref.BuildIndex(err));
    const auto& rs = ref.ChannelFrames(5);
    CHECK(!rs.empty());
    const int64_t refDelta = kStartNs / 1000 + std::llround(sl2FirstPing * 1e6) - ref.UtcUs(ref.Frames()[rs.front()]);
    LevelMap port[2], stbd;  // port[0] : ordre de HydroSim, port[1] : inversé
    size_t paired = 0;
    size_t q = 0;
    for (uint32_t k : side) {
      const sonar::SonarFrame& fr = sl.Frames()[k];
      const int64_t t = sl.UtcUs(fr) + delta;
      while (q + 1 < rs.size() && std::llabs(ref.UtcUs(ref.Frames()[rs[q + 1]]) + refDelta - t) <=
                                      std::llabs(ref.UtcUs(ref.Frames()[rs[q]]) + refDelta - t))
        ++q;
      const sonar::SonarFrame& rf = ref.Frames()[rs[q]];
      CHECK(std::llabs(ref.UtcUs(rf) + refDelta - t) <= 15000);  // XTF : heure au centième de seconde
      CHECK(fr.samples == rf.samples && fr.samples % 2 == 0);
      const uint8_t* a = ref.Samples(rf);
      CHECK(a);
      std::vector<uint8_t> av(a, a + rf.samples);
      const uint8_t* b = sl.Samples(fr);
      CHECK(b);
      const int half = int(fr.samples / 2);
      for (int j = 0; j < half; ++j) {
        const uint8_t r0 = SideSample(av.data(), half, 0, j, false);
        port[0].Add(r0, SideSample(b, half, 0, j, false));
        port[1].Add(r0, SideSample(b, half, 0, j, true));
        stbd.Add(SideSample(av.data(), half, 1, j, false), SideSample(b, half, 1, j, false));
      }
      ++paired;
    }
    const long long p0 = port[0].Contradictions(), p1 = port[1].Contradictions(), s0 = stbd.Contradictions();
    std::printf("Mêmes pings que le .sl2 : %zu pings appariés ; échantillons contredisant « niveau = fonction croissante "
                "de l'octet du .sl2 » : tribord %lld / %lld, bâbord dans l'ordre de HydroSim %lld, inversé %lld ; "
                "référence des niveaux %d\n", paired, s0, stbd.n, p0, p1, sl.LevelOffset());
    CHECK(paired == side.size() && s0 == 0);
    if (fl.portMirrored) {
      CHECK(p1 == 0 && p0 > 0);
      std::printf("ÉCART CONNU (A-VALIDER Q63) : bâbord %s lu dans l'ordre inverse de celui de HydroSim (HydroSim : du "
                  "nadir vers le large ; SonarLog : du large vers le nadir)\n", fl.kind);
    } else {
      CHECK(p0 == 0);
    }
  }

  // ---- échos des cibles du journal (vérité)
  std::vector<Echo> echoes;
  for (const auto& row : journalRows) {
    if (row.at("output") != fl.output) continue;
    Echo e;
    e.tUs = static_cast<int64_t>(std::llround(Num(row, "t_us")));
    e.tSim = Num(row, "t_sim");
    e.target = row.at("target");
    e.side = row.at("side");
    e.sMin = Num(row, "slant_min_m");
    e.sMax = Num(row, "slant_max_m");
    e.alt = Num(row, "altitude_m");
    e.trLat = Num(row, "transducer_lat");
    e.trLon = Num(row, "transducer_lon");
    e.hdg = Num(row, "heading_deg");
    echoes.push_back(e);
  }
  CHECK(echoes.size() >= 8);
  const sonar::TrackNavigation hbNav(pts, align);
  sonar::TimeAlignResult truthAlign;
  truthAlign.hbNavigation = true;
  truthAlign.offsetS = double(delta) * 1e-6;
  const sonar::TrackNavigation truthNav(truthPts, truthAlign);

  // ---- par ping : transducteur (navigation de HydroBridge) et portée oblique de l'écho dans la voie latérale
  std::vector<sonar::SideScanPingTrack> tr;
  {
    sonar::SideScanOptions o;
    o.keepTrack = true;
    o.estimateOnly = true;
    o.autoOffset = false;
    o.nav = &hbNav;
    for (int q = 0; q < 3; ++q) o.lever[q] = kLever[q];
    sonar::SideScanMosaic m;
    sonar::SideScanInfo info;
    CHECK(sonar::BuildSideScanMosaic(log, o, m, info, err));
    tr = info.track;
  }
  double sH = 0, mH = 0;
  int slantOk = 0;
  std::vector<double> wreckErr, rockErr;
  for (const auto& e : echoes) {
    const int64_t logUs = e.tUs - delta;
    const auto it = std::min_element(tr.begin(), tr.end(), [&](const sonar::SideScanPingTrack& a,
                                                                const sonar::SideScanPingTrack& b) {
      return std::llabs(a.logUs - logUs) < std::llabs(b.logUs - logUs);
    });
    CHECK(it != tr.end() && std::llabs(it->logUs - logUs) <= 2000);
    double de = 0, dn = 0;
    Local(e.trLat, e.trLon, it->lat, it->lon, de, dn);
    sH += de * de + dn * dn;
    mH = std::max(mH, std::hypot(de, dn));
    const long long fi = sl.Nearest(5, static_cast<int32_t>((logUs - firstLogUs) / 1000 +
                                                            sl.Frames()[side.front()].timeMs));
    CHECK(fi >= 0);
    const sonar::SonarFrame& fr = sl.Frames()[size_t(fi)];
    CHECK(std::llabs(sl.UtcUs(fr) - logUs) <= 2000);
    const uint8_t* d = sl.Samples(fr);
    CHECK(d);
    const int ns = fr.samples / 2;
    const double dr = 0.5 * (fr.LowerM() - fr.UpperM()) / ns;
    // profil du bord lissé sur 0,2 m (pas de 2 cm des Humminbird : le chatoiement d'un échantillon seul ne compte
    // pas) ; premier point au-dessus de la moitié du maximum autour de l'écho attendu
    const int w = std::max(1, int(std::lround(0.2 / dr)));
    const auto raw = [&](int k) { return int(SideSample(d, ns, e.side == "port" ? 0 : 1, k, fl.portMirrored)); };
    const auto at = [&](int k) {
      int sum = 0, n = 0;
      for (int q = k; q < k + w && q < ns; ++q, ++n) sum += raw(q);
      return n ? double(sum) / n : 0.0;
    };
    const int j0 = std::max(0, int((e.sMin - 2.0) / dr)), j1 = std::min(ns - 1, int((e.sMax + 1.0) / dr));
    double mx = 0;
    int first = -1;
    for (int k = j0; k <= j1; ++k) mx = std::max(mx, at(k));
    // moitié de l'amplitude : octet / 2 ; XTF et JSF de HydroSim (16 bits ramenés à 8 bits, échelle logarithmique de
    // 16 niveaux par 6 dB) : maximum − 16 niveaux
    const double half = fl.copyOfSl2 ? mx - 16.0 : mx / 2;
    for (int k = j0; k <= j1 && first < 0; ++k)
      if (at(k) >= half) first = k;
    if (first >= 0) {
      const double er = (first + 0.5 * w) * dr - e.sMin;
      (e.target == "epave_A" ? wreckErr : rockErr).push_back(er);
      if (e.target == "epave_A" && std::fabs(er) <= 0.3) ++slantOk;
      if (std::getenv("OB_DEBUG_SLANT"))
        std::printf("    %s %s %.3f..%.3f : %+.3f (pas %.3f, max %.0f)\n", e.target.c_str(), e.side.c_str(), e.sMin,
                    e.sMax, er, dr, mx);
    }
  }
  const auto median = [](std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 99.0 : v[v.size() / 2];
  };
  const double med = median(wreckErr), medRock = median(rockErr);
  const double rms = std::sqrt(sH / double(echoes.size()));
  std::printf("Par ping (%zu échos de cibles) : transducteur, navigation de HydroBridge %.2f m (max %.2f m)\n",
              echoes.size(), rms, mH);
  std::printf("Portée oblique du début de l'écho (profil lissé sur 0,2 m) : épave %zu échos, écart médian %+.3f m, "
              "%d à moins de 0,3 m ; roche et bloc %zu échos, écart médian %+.3f m\n", wreckErr.size(), med, slantOk,
              rockErr.size(), medRock);
  SOFT(rms < 1.0);
  SOFT(std::fabs(med) < 0.25 && slantOk >= int(0.8 * double(wreckErr.size())) && !wreckErr.empty());

  // ---- mosaïque d'un passage : navigation de HydroBridge comparée à la navigation vraie (corrélation)
  std::sort(echoes.begin(), echoes.end(), [](const Echo& a, const Echo& b) {
    return a.target != b.target ? a.target < b.target : a.side != b.side ? a.side < b.side : a.tUs < b.tUs;
  });
  std::vector<Pass> passes;
  for (const auto& e : echoes) {
    if (passes.empty() || passes.back().target != e.target || passes.back().side != e.side ||
        e.tUs - passes.back().e.back().tUs > 5000000)
      passes.push_back(Pass{e.target, e.side, {}, 0, 0, 0, 0});
    passes.back().e.push_back(e);
  }
  int nCrit = 0;
  double sum = 0;
  for (auto& p : passes) {
    double c = 0, sn = 0, la = 0, lo = 0;
    for (const auto& e : p.e) {
      c += std::cos(e.hdg * kDeg);
      sn += std::sin(e.hdg * kDeg);
      const double sg = e.side == "stbd" ? 1.0 : -1.0;
      const auto ground = [&](double s) { return std::sqrt(std::max(0.0, s * s - e.alt * e.alt)); };
      const double g = 0.5 * (ground(e.sMin) + ground(e.sMax)), h = e.hdg * kDeg;
      la += e.trLat + (-sg * g * std::sin(h)) / kDegM;
      lo += e.trLon + (sg * g * std::cos(h)) / (kDegM * std::cos(e.trLat * kDeg));
      p.ground += g;
    }
    const double n = double(p.e.size());
    p.ground /= n;
    p.hdgDeg = std::fmod(std::atan2(sn, c) / kDeg + 360.0, 360.0);
    p.expLat = la / n;
    p.expLon = lo / n;
    auto build = [&](bool truth, sonar::SideScanMosaic& m) {
      sonar::SideScanOptions o;
      const int64_t t0 = p.e.front().tUs - 2000000, t1 = p.e.back().tUs + 2000000;
      const sonar::TimeAlignResult& al = truth ? truthAlign : align;
      o.placePing = [&al, t0, t1](int64_t logUs) {
        const int64_t t = al.GnssUs(logUs);
        return t >= t0 && t <= t1;
      };
      o.autoOffset = false;
      o.nav = truth ? &truthNav : &hbNav;
      for (int q = 0; q < 3; ++q) o.lever[q] = truth ? truthLever[q] : kLever[q];
      sonar::SideScanInfo info;
      std::string e2;
      return sonar::BuildSideScanMosaic(log, o, m, info, e2);
    };
    sonar::SideScanMosaic mt, mh;
    CHECK(build(true, mt) && build(false, mh));
    const LocalGrid ref = Resample(mt, p.expLat, p.expLon, 24.0, 0.25);
    const LocalGrid g = Resample(mh, p.expLat, p.expLon, 24.0, 0.25);
    double de = 0, dn = 0, score = 0;
    if (!Shift(ref, g, 32, 56, de, dn, score)) {
      std::printf("  %-8s %-5s %-6s %3zu pings : recouvrement insuffisant\n", p.target.c_str(), p.side.c_str(),
                  p.dir().c_str(), p.e.size());
      continue;
    }
    const double h = p.hdgDeg * kDeg;
    const double along = de * std::sin(h) + dn * std::cos(h), across = de * std::cos(h) - dn * std::sin(h);
    std::printf("  %-8s %-5s %-6s %3zu pings : mosaïque HydroBridge − vraie %+.2f m le long, %+.2f m en travers "
                "(corr. %.2f)\n", p.target.c_str(), p.side.c_str(), p.dir().c_str(), p.e.size(), along, across, score);
    if (p.target == "bloc_C" || p.ground < 8.0) continue;
    SOFT(std::hypot(along, across) < 1.5);
    sum += std::hypot(along, across);
    ++nCrit;
  }
  CHECK(nCrit >= 1);
  std::printf("Écart moyen de la mosaïque à celle de la navigation vraie (%d passages de côté) : %.2f m\n", nCrit,
              sum / nCrit);
  // ---- journal Humminbird sans son bord bâbord (B002) : recette faite, remarques affichées (A-VALIDER Q58 b)
  if (std::string(fl.kind) == "Humminbird") {
    const fs::path cut = logs / "sans_babord.DAT";
    fs::copy_file(dst, cut, fs::copy_options::overwrite_existing);
    std::error_code ec;
    fs::remove_all(logs / "sans_babord", ec);
    fs::copy(logs / dst.stem(), logs / "sans_babord", fs::copy_options::recursive);
    fs::remove(logs / "sans_babord" / "B002.SON");
    fs::remove(logs / "sans_babord" / "B002.IDX");
    const CliRun rc = Cli({sess.u8string(), cut.u8string(), "--decalage", "0"});
    CHECK(rc.code == 0);
    CHECK(rc.out.find("  remarque : latéral : fichier bâbord (faisceau 2) absent, bord laissé vide") !=
          std::string::npos);
    CHECK(rc.out.find("  remarque : latéral : 412 ping(s) sans l'autre bord") != std::string::npos);
    std::printf("Humminbird sans bord bâbord : remarques affichées par la commande : OK\n");
  }
  // ---- journal inchangé
  CHECK(sonar::SonarLogSha256(log) == logSha);
  return 0;
}

int Test(const fs::path& base, const std::string& capturePath, const std::string& navPath,
         const std::string& targetsPath, const std::string& lateralPath, const std::string& logPath,
         const std::vector<FormatLog>& formats) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  std::vector<Row> navRows, targetRows, echoRows;
  std::map<std::string, double> firstPing;
  CHECK(LoadTable(navPath, navRows, &firstPing) && firstPing.count("hds_t14d.sl2"));
  CHECK(LoadTable(targetsPath, targetRows) && targetRows.size() == 3);
  CHECK(LoadTable(lateralPath, echoRows) && echoRows.size() > 100);
  std::map<std::string, Target> targets;
  for (const auto& r : targetRows) targets[r.at("id")] = {r.at("id"), Num(r, "lat"), Num(r, "lon")};

  // ---- brut et piste de navigation
  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  std::map<std::string, std::string> rawSha;
  for (const auto& f : raw) rawSha[f] = Sha(f);
  cli::RawSessionInfo s;
  std::string err;
  std::vector<std::string> files;
  CHECK(cli::FindSessionFiles(sess.u8string(), files, err) && cli::OpenRawSession(files, s, err));
  service::ReplayNavigationResult rn;
  CHECK(service::ReplayNavigation(cli::MakeReplayFeed(s, nullptr), s.recipe, s.simulated, cli::kSonarNavStepNs, rn,
                                  err));
  size_t heading = 0, attitude = 0;
  for (const auto& p : rn.nav) {
    heading += p.hasHeading;
    attitude += p.hasAttitude;
  }
  std::printf("Piste : %zu points (cap %zu, assiette %zu)\n", rn.nav.size(), heading, attitude);
  CHECK(rn.nav.size() > 4000 && heading + 2 >= rn.nav.size() && attitude + 2 >= rn.nav.size());

  // ---- journaux (copies ; l'original rangé n'est jamais touché)
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string log = (logs / "hds.sl2").u8string(), shifted = (logs / "hds_decale.sl2").u8string();
  const std::string noLever = (logs / "hds_sans_levier.sl2").u8string();
  fs::copy_file(fs::u8path(logPath), fs::u8path(log), fs::copy_options::overwrite_existing);
  fs::copy_file(fs::u8path(logPath), fs::u8path(noLever), fs::copy_options::overwrite_existing);
  CHECK(ShiftedCopy(log, shifted, -7.25, 200));
  std::map<std::string, std::string> logSha;
  for (const auto& f : {log, shifted, noLever}) logSha[f] = Sha(f);
  const fs::path out = sess / "sonar";
  const auto recipeOf = [&](const std::string& l) {
    return (out / (fs::u8path(l).stem().u8string() + "_SIMULATION.sonar.json")).u8string();
  };
  const auto tifOf = [&](const std::string& l) {
    return (out / (fs::u8path(l).stem().u8string() + "_SIMULATION.mosaique.tif")).u8string();
  };

  // ---- commande : recette, puis mosaïque qui reprend son recalage
  Json j0, j;
  {
    const CliRun r = Cli({sess.u8string(), log});
    CHECK(r.code == 0 && r.err.empty() && r.out.find("recalage : route (positions du journal)") != std::string::npos);
    CHECK(LoadJson(recipeOf(log), j0) && !j0.has("mosaic"));
    const CliRun m = Cli({sess.u8string(), log, "--mosaique", "--levier", "-3,5;-0,4;3,7"});
    CHECK(m.code == 0 && m.err.empty());
    CHECK(m.out.find("recalage repris de la recette") != std::string::npos);
    CHECK(m.out.find("mosaïque : navigation de HydroBridge, bras de levier avant -3.50 m, tribord -0.40 m, bas +3.70 m "
                     "(option --levier)") != std::string::npos);
    CHECK(m.out.find("AVERTISSEMENT") == std::string::npos);
    CHECK(LoadJson(recipeOf(log), j) && j.has("mosaic"));
    CHECK(j["version"].str() == "0.4");
    // recalage repris tel quel
    for (const char* k : {"method", "offset_s", "drift_ppm", "origin_log_us", "u95_s", "scatter_s"})
      CHECK(j["alignment"][k].str() == j0["alignment"][k].str() && j["alignment"][k].num() == j0["alignment"][k].num());
    CHECK(j["alignment"]["trials"].size() == j0["alignment"]["trials"].size());
    const Json& mo = j["mosaic"];
    CHECK(mo["navigation"].str() == "hydrobridge" && mo["lever_arm_source"].str() == "option");
    CHECK(mo["lever_arm_m"].size() == 3 && mo["lever_arm_m"][size_t(0)].num() == -3.5 &&
          mo["lever_arm_m"][size_t(2)].num() == 3.7);
    CHECK(!mo["offset_estimated"].boolean() && mo["nav_missing"].integer() == 0);
    CHECK(mo["heading_from_track"].integer() == 0 && mo["attitude_missing"].integer() == 0);
    CHECK(std::fabs(mo["pixel_m"].num() - 0.1) < 1e-9 && mo["pixel_asked_m"].isNull());
    CHECK(mo["placed"].integer() > 1900 && mo["pings"].integer() > 2000);
    // GeoTIFF : empreinte et taille de la recette
    std::string tif;
    CHECK(bathycore::util::ReadWholeFile(tifOf(log), tif) && tif.compare(0, 4, std::string("II*\0", 4)) == 0);
    CHECK(bathycore::util::Sha256::OfString(tif) == mo["sha256"].str() && mo["file"].str() == "hds_SIMULATION.mosaique.tif");
    CHECK(tif.size() > static_cast<size_t>(mo["width"].integer() * mo["height"].integer()));
    std::printf("Mosaïque : %lld × %lld pixels de %.2f m, %lld pings placés sur %lld\n",
                mo["width"].integer(), mo["height"].integer(), mo["pixel_m"].num(), mo["placed"].integer(),
                mo["pings"].integer());
    // mosaïque existante : refusée sans --remplacer ; --decalage avec une recette existante : refusé
    const CliRun again = Cli({sess.u8string(), log, "--mosaique"});
    CHECK(again.code == 1 && again.err.find("mosaïque de ce journal existe déjà") != std::string::npos);
  }
  // ---- copie à l'heure décalée : recalage fait au passage, même mosaïque
  Json js;
  {
    const CliRun r = Cli({sess.u8string(), shifted, "--mosaique", "--levier", "-3.5,-0.4,3.7", "--pixel", "0,1"});
    CHECK(r.code == 0 && r.err.empty() && r.out.find("recalage repris") == std::string::npos);
    CHECK(LoadJson(recipeOf(shifted), js) && js["alignment"]["method"].str() == "track");
    CHECK(std::fabs(js["mosaic"]["pixel_asked_m"].num() - 0.1) < 1e-12);
    std::printf("Copie décalée (−7,25 s, +200 ppm) : décalage retrouvé %+.4f s, dérive %+.1f ppm\n",
                js["alignment"]["offset_s"].num(), js["alignment"]["drift_ppm"].num());
  }
  // ---- sans --levier (aucun sondeur du registre) : bras de levier nul, avertissement
  {
    const CliRun r = Cli({sess.u8string(), noLever, "--mosaique"});
    CHECK(r.code == 0 && r.out.find("AVERTISSEMENT : bras de levier du transducteur inconnu") != std::string::npos);
    Json k;
    CHECK(LoadJson(recipeOf(noLever), k));
    const Json& mo = k["mosaic"];
    CHECK(mo["lever_arm_source"].str() == "none" && !mo["offset_estimated"].boolean());
    CHECK(mo["lever_arm_m"][size_t(0)].num() == 0 && mo["lever_arm_m"][size_t(1)].num() == 0);
  }
  // ---- T19g : le même journal récrit en XTF et en JSF (latéral seul) : recalage par la route et mosaïque proches de
  // ceux du .sl2 (XTF : heure au centième de seconde ; JSF : positions au 1/10 000 de minute, niveaux sur 16 bits)
  {
    struct XPing {
      int64_t utcMs = 0;
      double lat = 0, lon = 0, headDeg = 0, speedKn = 0, tempC = 0, altM = 0, rangeM = 0;
      std::vector<uint8_t> port, stbd;
    };
    std::vector<XPing> P;
    long long noPos = 0;
    sonar::SonarLog src;
    CHECK(src.Open(log, err) && src.BuildIndex(err));
    for (uint32_t k : src.ChannelFrames(5)) {
      const sonar::SonarFrame& fr = src.Frames()[k];
      const uint8_t* d = src.Samples(fr);
      CHECK(d && fr.chan == sonar::kChanSideComposite);  // bâbord du loin vers le centre, puis tribord
      if (!fr.HasPosition()) {  // pings d'avant la première position : non récrits
        ++noPos;
        continue;
      }
      XPing x;
      x.utcMs = src.UtcUs(fr) / 1000;
      x.lat = fr.Lat();
      x.lon = fr.Lon();
      x.headDeg = std::fmod(fr.headingRad * 180 / M_PI + 360, 360);
      x.speedKn = fr.gpsSpeedKn;
      x.tempC = fr.tempC;
      x.altM = fr.DepthM();
      x.rangeM = fr.LowerM();
      const int n = fr.samples / 2;
      for (int i = 0; i < n; ++i) {
        x.port.push_back(d[n - 1 - i]);
        x.stbd.push_back(d[n + i]);
      }
      P.push_back(x);
    }
    std::printf("Copies XTF et JSF : %zu pings latéraux récrits, %lld sans position laissés de côté\n", P.size(), noPos);
    CHECK(P.size() > 2000 && noPos < 50);
    sonar_xtf_synth::XtfOpt xo;
    xo.more = false;
    sonar_xtf_synth::JsfOpt jo;
    jo.more = false;
    const std::string xtf = (logs / "hds_xtf.xtf").u8string(), jsf = (logs / "hds_jsf.jsf").u8string();
    CHECK(sonar_synth::WriteAll(xtf, sonar_xtf_synth::XtfBytes(P, xo)));
    CHECK(sonar_synth::WriteAll(jsf, sonar_xtf_synth::JsfBytes(P, jo)));
    const Json& mo = j["mosaic"];
    for (const auto& c : {std::make_pair(xtf, "XTF"), std::make_pair(jsf, "JSF")}) {
      const std::string sha = Sha(c.first);
      const CliRun r = Cli({sess.u8string(), c.first, "--mosaique", "--levier", "-3,5;-0,4;3,7"});
      CHECK(r.code == 0 && r.err.empty() && r.out.find("recalage : route (positions du journal)") != std::string::npos);
      CHECK(r.out.find("AVERTISSEMENT") == std::string::npos);
      Json k;
      CHECK(LoadJson(recipeOf(c.first), k) && k.has("mosaic"));
      CHECK(k["log"]["format"].str() == c.second && k["log"]["channel"].integer() == 5);
      CHECK(k["log"]["pings"].integer() == (long long)P.size() && k["log"]["date_known"].boolean());
      std::string tif;
      CHECK(bathycore::util::ReadWholeFile(tifOf(c.first), tif) &&
            bathycore::util::Sha256::OfString(tif) == k["mosaic"]["sha256"].str());
      const Json& km = k["mosaic"];
      const double dOff = k["alignment"]["offset_s"].num() - j["alignment"]["offset_s"].num();
      std::printf("Copie %s : recalage %s, %+.4f s (.sl2 %+.4f s) ; mosaïque %lld × %lld (.sl2 %lld × %lld), %lld pings "
                  "placés (.sl2 %lld)\n", c.second, k["alignment"]["method"].str().c_str(),
                  k["alignment"]["offset_s"].num(), j["alignment"]["offset_s"].num(), km["width"].integer(),
                  km["height"].integer(), mo["width"].integer(), mo["height"].integer(), km["placed"].integer(),
                  mo["placed"].integer());
      CHECK(k["alignment"]["method"].str() == "track" && std::fabs(dOff) < 0.02);
      CHECK(std::llabs(km["width"].integer() - mo["width"].integer()) <= 2 &&
            std::llabs(km["height"].integer() - mo["height"].integer()) <= 2);
      CHECK(std::llabs(km["placed"].integer() - mo["placed"].integer()) <= noPos + 2 && km["nav_missing"].integer() == 0);
      CHECK(Sha(c.first) == sha);  // journal inchangé
    }
  }
  // ---- usage
  {
    CHECK(Cli({sess.u8string(), log, "--levier", "1;2"}).code == 2);  // --levier seul accepté (Q63 b), mal écrit refusé
    CHECK(Cli({sess.u8string(), log, "--pixel", "0.5"}).code == 2);
    CHECK(Cli({sess.u8string(), log, "--mosaique", "--levier", "1;2"}).code == 2);
    CHECK(Cli({sess.u8string(), log, "--mosaique", "--pixel", "0"}).code == 2);
    std::array<double, 3> v{};
    CHECK(cli::ParseLever("-3,5;-0,4;3,7", v) && v[0] == -3.5 && v[1] == -0.4 && v[2] == 3.7);
    CHECK(cli::ParseLever(" 1.5, 0 ,2", v) && v[0] == 1.5 && v[1] == 0 && v[2] == 2);
    CHECK(!cli::ParseLever("1,5,0,2", v) && !cli::ParseLever("1;2;300", v) && !cli::ParseLever("a;b;c", v));
  }

  // ---- vérité : échos du journal .sl2 et passages
  sonar::SonarLog sl;
  CHECK(sl.Open(log, err) && sl.BuildIndex(err));
  int64_t firstLogUs = -1;
  for (const auto& fr : sl.Frames())
    if (fr.channel == 5) {
      firstLogUs = sl.UtcUs(fr);
      break;
    }
  CHECK(firstLogUs > 0);
  // heure vraie d'un ping = heure du journal + delta (date tronquée à la seconde, phase du premier ping)
  const int64_t delta = kStartNs / 1000 + std::llround(firstPing["hds_t14d.sl2"] * 1e6) - firstLogUs;
  std::printf("Heure vraie = heure du journal %+.3f s\n", double(delta) * 1e-6);
  CHECK(delta >= 0 && delta < 1000000);
  std::vector<Echo> echoes;
  for (const auto& r : echoRows) {
    Echo e;
    e.tUs = static_cast<int64_t>(std::llround(Num(r, "t_us")));
    e.tSim = Num(r, "t_sim");
    e.target = r.at("target");
    e.side = r.at("side");
    e.sMin = Num(r, "slant_min_m");
    e.sMax = Num(r, "slant_max_m");
    e.alt = Num(r, "altitude_m");
    e.trLat = Num(r, "transducer_lat");
    e.trLon = Num(r, "transducer_lon");
    e.hdg = Num(r, "heading_deg");
    if (e.tSim >= 86 && e.tSim <= 509) echoes.push_back(e);  // pings du journal
  }
  std::sort(echoes.begin(), echoes.end(), [](const Echo& a, const Echo& b) {
    return a.target != b.target ? a.target < b.target : a.side != b.side ? a.side < b.side : a.tUs < b.tUs;
  });
  std::vector<Pass> passes;
  for (const auto& e : echoes) {
    if (passes.empty() || passes.back().target != e.target || passes.back().side != e.side ||
        e.tUs - passes.back().e.back().tUs > 5000000)
      passes.push_back(Pass{e.target, e.side, {}, 0, 0, 0, 0});
    passes.back().e.push_back(e);
  }
  for (auto& p : passes) {
    double c = 0, sn = 0, la = 0, lo = 0;
    for (const auto& e : p.e) {
      c += std::cos(e.hdg * kDeg);
      sn += std::sin(e.hdg * kDeg);
      const double sg = e.side == "stbd" ? 1.0 : -1.0;
      const auto ground = [&](double r) { return std::sqrt(std::max(0.0, r * r - e.alt * e.alt)); };
      const double g = 0.5 * (ground(e.sMin) + ground(e.sMax));
      const double h = e.hdg * kDeg;
      const double de = sg * g * std::cos(h), dn = -sg * g * std::sin(h);
      la += e.trLat + dn / kDegM;
      lo += e.trLon + de / (kDegM * std::cos(e.trLat * kDeg));
      p.ground += g;
    }
    p.ground /= double(p.e.size());
    p.hdgDeg = std::fmod(std::atan2(sn, c) / kDeg + 360.0, 360.0);
    p.expLat = la / double(p.e.size());
    p.expLon = lo / double(p.e.size());
  }
  std::printf("Passages vus : %zu\n", passes.size());
  CHECK(passes.size() >= 7);

  // ---- mosaïques d'un seul passage, trois navigations
  const sonar::TimeAlignResult align = AlignOf(j), alignShift = AlignOf(js);
  CHECK(align.hbNavigation && alignShift.hbNavigation);
  std::vector<sonar::TrackPoint> pts;
  for (const auto& p : rn.nav) {
    if (p.state >= 2 || p.systemTime) continue;
    sonar::TrackPoint t;
    t.tUs = p.utcNs / 1000;
    t.lat = p.lat;
    t.lon = p.lon;
    if (p.hasHeading) t.headingDeg = p.headingDeg;
    if (p.hasAttitude) {
      t.rollDeg = p.rollDeg;
      t.pitchDeg = p.pitchDeg;
    }
    pts.push_back(t);
  }
  const sonar::TrackNavigation hbNav(pts, align), hbNavShift(pts, alignShift);
  sonar::LogNavigation logNav;
  CHECK(logNav.Build(log, true, err) && logNav.Size() > 2000);
  enum NavKind { kTrue, kJournal, kJournalBv, kHb, kHbShift, kNavs };
  // ---- contrôle par ping : transducteur et portée oblique de l'écho
  {
    std::vector<sonar::SideScanPingTrack> trHb, trJ;
    for (int k : {kHb, kJournal}) {
      sonar::SideScanOptions o;
      o.keepTrack = true;
      o.estimateOnly = true;
      o.autoOffset = false;
      if (k == kHb) {
        o.nav = &hbNav;
        for (int q = 0; q < 3; ++q) o.lever[q] = kLever[q];
      }
      sonar::SideScanMosaic m;
      sonar::SideScanInfo info;
      CHECK(sonar::BuildSideScanMosaic(log, o, m, info, err));
      (k == kHb ? trHb : trJ) = info.track;
    }
    CHECK(trHb.size() == trJ.size() && trHb.size() > 2000);
    const auto find = [](const std::vector<sonar::SideScanPingTrack>& v, int64_t logUs) -> const sonar::SideScanPingTrack* {
      auto it = std::lower_bound(v.begin(), v.end(), logUs,
                                 [](const sonar::SideScanPingTrack& a, int64_t x) { return a.logUs < x; });
      const sonar::SideScanPingTrack* best = nullptr;
      for (auto c : {it, it == v.begin() ? it : it - 1})
        if (c != v.end() && (!best || std::llabs(c->logUs - logUs) < std::llabs(best->logUs - logUs))) best = &*c;
      return best && std::llabs(best->logUs - logUs) <= 2000 ? best : nullptr;
    };
    double sH = 0, sJ = 0, mH = 0;
    size_t n = 0;
    int slantOk = 0, slantN = 0;
    double drSeen = 0;
    std::vector<double> slantErr;
    for (const auto& e : echoes) {
      const int64_t logUs = e.tUs - delta;
      const sonar::SideScanPingTrack* h = find(trHb, logUs);
      const sonar::SideScanPingTrack* jn = find(trJ, logUs);
      CHECK(h && jn);
      double de = 0, dn = 0;
      Local(e.trLat, e.trLon, h->lat, h->lon, de, dn);
      const double dh = std::hypot(de, dn);
      Local(e.trLat, e.trLon, jn->lat, jn->lon, de, dn);
      sH += dh * dh;
      sJ += de * de + dn * dn;
      mH = std::max(mH, dh);
      ++n;
      // portée oblique : premier échantillon du bord au-dessus de la moitié du maximum autour de l'écho attendu
      const long long fi = sl.Nearest(5, static_cast<int32_t>((logUs - firstLogUs) / 1000 + sl.Frames()[0].timeMs));
      CHECK(fi >= 0);
      const sonar::SonarFrame& fr = sl.Frames()[size_t(fi)];
      CHECK(std::llabs(sl.UtcUs(fr) - logUs) <= 2000);
      const uint8_t* d = sl.Samples(fr);
      CHECK(d);
      const int ns = fr.samples / 2;
      const double range = 0.5 * (fr.lowerFt - fr.upperFt) * 0.3048, dr = range / ns;
      drSeen = dr;
      const auto at = [&](int jj) { return e.side == "port" ? d[ns - 1 - jj] : d[ns + jj]; };
      const int j0 = std::max(0, int((e.sMin - 2.0) / dr)), j1 = std::min(ns - 1, int((e.sMax + 1.0) / dr));
      int mx = 0;
      for (int jj = j0; jj <= j1; ++jj) mx = std::max(mx, int(at(jj)));
      int first = -1;
      for (int jj = j0; jj <= j1 && first < 0; ++jj)
        if (at(jj) >= mx / 2) first = jj;
      ++slantN;
      if (first >= 0) {
        const double err2 = (first + 0.5) * dr - e.sMin;
        slantErr.push_back(err2);
        if (std::fabs(err2) <= 2 * dr + 0.1) ++slantOk;
      }
    }
    // par passage : transducteur (HydroBridge − vrai, le long / en travers) et hauteur d'eau de la mosaïque
    for (const auto& p : passes) {
      double al = 0, ac = 0, dz = 0;
      int k = 0;
      for (const auto& e : p.e) {
        const sonar::SideScanPingTrack* h = find(trHb, e.tUs - delta);
        if (!h) continue;
        double a1 = 0, c1 = 0;
        AlongAcross(e.hdg, e.trLat, e.trLon, h->lat, h->lon, a1, c1);
        al += a1;
        ac += c1;
        dz += h->altitudeM - e.alt;
        ++k;
      }
      if (k)
        std::printf("  %-8s %-5s %-6s %3d pings : transducteur %+.2f m le long, %+.2f m en travers ; hauteur d'eau "
                    "%+.2f m\n", p.target.c_str(), p.side.c_str(), p.dir().c_str(), k, al / k, ac / k, dz / k);
    }
    std::sort(slantErr.begin(), slantErr.end());
    const double med = slantErr.empty() ? 99 : slantErr[slantErr.size() / 2];
    std::printf("Par ping (%zu échos de cibles) : transducteur, navigation de HydroBridge %.2f m (max %.2f m), "
                "journal (antenne, arrondi au mètre) %.2f m (moyennes quadratiques)\n",
                n, std::sqrt(sH / double(n)), mH, std::sqrt(sJ / double(n)));
    std::printf("Portée oblique de l'écho dans la voie latérale : écart médian %+.3f m, %d sur %d à moins de deux "
                "échantillons (%.2f m)\n", med, slantOk, slantN, 2 * drSeen);
    SOFT(std::sqrt(sH / double(n)) < 1.0 && std::sqrt(sJ / double(n)) > 3.0);
    SOFT(std::fabs(med) < 0.25 && slantOk >= 0.8 * slantN);
  }

  // décalage antenne / sonde estimé par BathyView (navigation du journal), une fois pour tout le journal
  double bvF = 0, bvS = 0, bvScore = 0;
  const bool bvOk = sonar::EstimateSideScanOffset(log, bvF, bvS, bvScore);
  std::printf("Décalage estimé par BathyView (navigation du journal) : %s avant %+.2f m, tribord %+.2f m (score %.2f)\n",
              bvOk ? "" : "ÉCHEC,", bvF, bvS, bvScore);

  // navigation vraie (vérité de HydroSim : point de référence, cap, assiette ; bras de levier du transducteur du set)
  // à l'heure vraie des pings : référence de la mosaïque, mêmes calculs (sol plat, tache) que les autres navigations
  std::vector<sonar::TrackPoint> truthPts;
  for (const auto& r : navRows) {
    sonar::TrackPoint t;
    t.tUs = kStartNs / 1000 + std::llround(Num(r, "t_sim") * 1e6);
    t.lat = Num(r, "lat");
    t.lon = Num(r, "lon");
    t.headingDeg = Num(r, "heading_deg");
    t.rollDeg = Num(r, "roll_deg");
    t.pitchDeg = Num(r, "pitch_deg");
    truthPts.push_back(t);
  }
  sonar::TimeAlignResult truthAlign;
  truthAlign.hbNavigation = true;
  truthAlign.offsetS = double(delta) * 1e-6;
  const sonar::TrackNavigation truthNav(truthPts, truthAlign);
  const double kTruthLever[3] = {-3.0, -0.4, 0.9};  // transducteur du HDS / point de référence du navire (set)

  const char* navName[kNavs] = {"vraie (référence)", "journal", "journal+décalage BathyView", "HydroBridge",
                                "HydroBridge, copie décalée"};
  auto build = [&](NavKind k, const Pass& p, sonar::SideScanMosaic& m) {
    sonar::SideScanOptions o;
    const int64_t t0 = p.e.front().tUs - 2000000, t1 = p.e.back().tUs + 2000000;  // pings de l'écho ± 2 s
    const sonar::TimeAlignResult& al = k == kHbShift ? alignShift : k == kTrue ? truthAlign : align;
    o.placePing = [&al, t0, t1](int64_t logUs) {
      const int64_t t = al.GnssUs(logUs);
      return t >= t0 && t <= t1;
    };
    o.autoOffset = false;
    if (k == kJournalBv) {
      o.offsetFwd = bvF;
      o.offsetStbd = bvS;
    }
    if (k == kHb || k == kHbShift) {
      o.nav = k == kHb ? &hbNav : &hbNavShift;
      for (int q = 0; q < 3; ++q) o.lever[q] = kLever[q];
    } else if (k == kTrue) {
      o.nav = &truthNav;
      for (int q = 0; q < 3; ++q) o.lever[q] = kTruthLever[q];
    } else {
      o.nav = &logNav;
    }
    sonar::SideScanInfo info;
    std::string e;
    return sonar::BuildSideScanMosaic(k == kHbShift ? shifted : log, o, m, info, e);
  };
  // déplacement de chaque mosaïque par rapport à celle de la navigation vraie (mêmes pings, autour de l'écho
  // attendu : corrélation sur ± 8 m, recherche jusqu'à ± 14 m) ; position de la cible : tache brillante de la
  // mosaïque de la navigation vraie, déplacée
  constexpr double kCell = 0.25, kHalf = 24.0;
  constexpr int kInner = 32, kMaxShift = 56;
  std::vector<std::vector<Placement>> res(passes.size(), std::vector<Placement>(kNavs));
  std::printf("\nPosition des cibles sur la mosaïque d'un passage (m ; le long = sens de marche, travers = vers "
              "tribord)\n  écart à la mosaïque de la navigation vraie (corrélation) | écart au centre de la cible "
              "(truth_targets.csv)\n");
  std::printf("%-8s %-5s %-6s %-28s %8s %8s %6s | %8s %8s\n", "cible", "bord", "sens", "navigation", "long", "travers",
              "corr.", "long", "travers");
  for (size_t i = 0; i < passes.size(); ++i) {
    const Pass& p = passes[i];
    const Target& tg = targets[p.target];
    sonar::SideScanMosaic mt;
    CHECK(build(kTrue, p, mt));
    const LocalGrid ref = Resample(mt, p.expLat, p.expLon, kHalf, kCell);
    const Spot sp = Locate(mt, p.expLat, p.expLon, 12.0);
    for (int k = 0; k < kNavs; ++k) {
      LocalGrid g;
      if (k == kTrue) {
        g = ref;
      } else {
        sonar::SideScanMosaic m;
        CHECK(build(NavKind(k), p, m));
        g = Resample(m, p.expLat, p.expLon, kHalf, kCell);
      }
      Placement& pl = res[i][static_cast<size_t>(k)];
      double de = 0, dn = 0, score = 0;
      if (!Shift(ref, g, kInner, kMaxShift, de, dn, score)) {
        std::printf("%-8s %-5s %-6s %-28s   (recouvrement insuffisant)\n", p.target.c_str(), p.side.c_str(),
                    p.dir().c_str(), navName[k]);
        continue;
      }
      pl.ok = true;
      pl.score = score;
      const double h = p.hdgDeg * kDeg;
      pl.along = de * std::sin(h) + dn * std::cos(h);
      pl.across = de * std::cos(h) - dn * std::sin(h);
      pl.east = de;
      if (sp.ok) {
        const double lat = sp.lat + dn / kDegM, lon = sp.lon + de / (kDegM * std::cos(sp.lat * kDeg));
        AlongAcross(p.hdgDeg, tg.lat, tg.lon, lat, lon, pl.alongC, pl.acrossC);
        std::printf("%-8s %-5s %-6s %-28s %+8.2f %+8.2f %6.2f | %+8.2f %+8.2f\n", p.target.c_str(), p.side.c_str(),
                    p.dir().c_str(), navName[k], pl.along, pl.across, score, pl.alongC, pl.acrossC);
      } else {
        std::printf("%-8s %-5s %-6s %-28s %+8.2f %+8.2f %6.2f |  (tache introuvable)\n", p.target.c_str(),
                    p.side.c_str(), p.dir().c_str(), navName[k], pl.along, pl.across, score);
      }
    }
  }
  // critères : passages de côté de l'épave et de la roche (bloc : 2 à 4 pings ; épave survolée : échos sous le
  // navire, hors de la mosaïque ou à la verticale) ; écart à la tache de la navigation vraie
  double sumJ = 0, sumH = 0;
  int nCrit = 0;
  for (size_t i = 0; i < passes.size(); ++i) {
    if (passes[i].target == "bloc_C" || passes[i].ground < 8.0) continue;
    const Placement &pt = res[i][kTrue], &pj = res[i][kJournal], &ph = res[i][kHb], &ps = res[i][kHbShift];
    CHECK(pt.ok && pj.ok && ph.ok && ps.ok);
    SOFT(std::hypot(ph.along, ph.across) < 1.5);                          // bruit du GNSS : 0,6 m (set)
    SOFT(std::hypot(ps.along - ph.along, ps.across - ph.across) < 0.3);  // copie décalée : même résultat
    sumJ += std::hypot(pj.along, pj.across);
    sumH += std::hypot(ph.along, ph.across);
    ++nCrit;
  }
  CHECK(nCrit >= 3);
  std::printf("Écart moyen à la navigation vraie (épave et roche, %d passages de côté) : journal %.2f m, "
              "HydroBridge %.2f m\n", nCrit, sumJ / nCrit, sumH / nCrit);
  SOFT(sumH < 0.5 * sumJ);
  // deux passages de sens opposés : écart le long des lignes (est)
  for (const char* t : {"roche_B", "bloc_C"}) {
    int a = -1, b = -1;
    for (size_t i = 0; i < passes.size(); ++i) {
      if (passes[i].target != t) continue;
      if (passes[i].dir() == "est" && a < 0) a = int(i);
      if (passes[i].dir() == "ouest" && b < 0) b = int(i);
    }
    if (a < 0 || b < 0) continue;
    std::printf("%s, passages vers l'est et vers l'ouest : écart entre les deux, vers l'est (m)", t);
    for (int k = 0; k < kNavs; ++k) {
      const Placement &pa = res[size_t(a)][size_t(k)], &pb = res[size_t(b)][size_t(k)];
      if (pa.ok && pb.ok) std::printf(" ; %s %+.2f m", navName[k], pa.east - pb.east);
    }
    std::printf("\n");
    if (std::string(t) == "roche_B") {
      const Placement &ta = res[size_t(a)][kTrue], &tb = res[size_t(b)][kTrue];
      const Placement &ja = res[size_t(a)][kJournal], &jb = res[size_t(b)][kJournal];
      const Placement &ha = res[size_t(a)][kHb], &hb = res[size_t(b)][kHb];
      CHECK(ta.ok && tb.ok && ja.ok && jb.ok && ha.ok && hb.ok);
      SOFT(std::fabs(ja.east - jb.east) > 5.0);  // défaut du journal : environ 8 m
      SOFT(std::fabs(ha.east - hb.east) < 1.0);
    }
  }

  // ---- journaux Humminbird et Garmin (T19f)
  if (!formats.empty()) {
    for (const FormatLog& fl : formats) {
      std::vector<Row> journalRows;
      std::map<std::string, double> firstPings;
      CHECK(LoadTable(fl.table, journalRows, &firstPings));
      if (TestFormat(sess, logs, fl, journalRows, firstPings, pts, truthPts, kTruthLever, log,
                     firstPing["hds_t14d.sl2"]))
        return 1;
    }
  }

  // ---- ni le journal ni le brut ne sont modifiés
  for (const auto& kv : logSha) CHECK(Sha(kv.first) == kv.second);
  for (const auto& kv : rawSha) CHECK(Sha(kv.first) == kv.second);
  std::printf("Journaux et brut inchangés : OK\n");
  return gSoftFail ? 1 : 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, nav, cibles, lateral, logPath, journaux, logHum, logRsd, journauxXtf, logXtf, logJsf;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--capture") capture = args[i + 1];
    else if (args[i] == "--nav") nav = args[i + 1];
    else if (args[i] == "--cibles") cibles = args[i + 1];
    else if (args[i] == "--lateral") lateral = args[i + 1];
    else if (args[i] == "--log") logPath = args[i + 1];
    else if (args[i] == "--journaux") journaux = args[i + 1];
    else if (args[i] == "--log-hum") logHum = args[i + 1];
    else if (args[i] == "--log-rsd") logRsd = args[i + 1];
    else if (args[i] == "--journaux-xtf") journauxXtf = args[i + 1];
    else if (args[i] == "--log-xtf") logXtf = args[i + 1];
    else if (args[i] == "--log-jsf") logJsf = args[i + 1];
  }
  std::vector<FormatLog> formats;  // T19f, T19g : facultatifs (tableau des journaux et un journal au moins)
  if (!journaux.empty() && !logHum.empty())
    formats.push_back({logHum, "hum_t19f.DAT", "hds_hum", "Humminbird", journaux});
  if (!journaux.empty() && !logRsd.empty()) formats.push_back({logRsd, "rsd_t19f.RSD", "hds_rsd", "RSD", journaux});
  // XTF : bâbord rangé du large vers le nadir par SonarLog, du nadir vers le large par HydroSim (A-VALIDER Q63)
  if (!journauxXtf.empty() && !logXtf.empty())
    formats.push_back({logXtf, "hds_t19g_xtf_SIMULATED.xtf", "hds_sl2", "XTF", journauxXtf, true, true, true});
  if (!journauxXtf.empty() && !logJsf.empty())
    formats.push_back({logJsf, "hds_t19g_jsf_SIMULATED.jsf", "hds_sl2", "JSF", journauxXtf, true, false, false});
  if (dir.empty() || capture.empty() || nav.empty() || cibles.empty() || lateral.empty() || logPath.empty()) {
    std::printf("usage : test_sonar_mosaic --dir <d> --capture <c> --nav <v> --cibles <c> --lateral <l> --log <j> "
                "[--journaux <t> --log-hum <.DAT> --log-rsd <.RSD>] [--journaux-xtf <t> --log-xtf <.xtf> --log-jsf <.jsf>]\n");
    return 2;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  const int r = Test(base, capture, nav, cibles, lateral, logPath, formats);
  if (r == 0) {
    fs::remove_all(base, ec);
    std::printf("Tous les essais de la mosaïque réussis\n");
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
