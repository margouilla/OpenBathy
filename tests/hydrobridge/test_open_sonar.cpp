// OpenBathy - essais de HydroBridge : sonars au protocole Ping ouverts en direct (T19d)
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

// test_open_sonar --data <tests/libs/data/sonar/t19d> --dir <d> [--vitesse <x>] [--garder]
// Données SIMULÉES préparées dans le dépôt (tools/make_t19d_data.py : set essai_ping_cibles réduit de HydroSim, Ping 1D
// en UDP, Omniscan 450 en TCP, NMEA 0183 du HS75 ; jamais DATAtest) et leur vérité.
// 1. Brut fabriqué comme le direct l'écrit : écritures de `index_t19d.tsv` à leur heure (horloge monotone de
//    l'essai), phrases NMEA découpées par NmeaFramer (repères d'heure GNSS), flux Ping découpés par PingStream
//    (trames et octets perdus, comme Connection::emitPing) ; registre : immersion et décalage du Ping 1D et de
//    l'Omniscan (bras de levier du set ramenés au point GNSS).
// 2. Rejeu servi (×--vitesse, 10 par défaut) par le service : la recette « direct » 0.12 décode les pings des
//    morceaux du brut (rejeu = direct). Client de libs/c2 :
//    - sondes du Ping 1D : voie 0, 115 kHz, bi / e1 / e2 présents ; profondeur comparée à `truth_depth`
//      (seabed_below_surface_m), position comparée à celle du transducteur, ping par ping ;
//    - mosaïque en direct de l'Omniscan (LiveSideScan) : tuiles reçues (dernière version), produit `final` à la fin de
//      l'enregistrement ; cibles de `truth_sidescan` retrouvées sur la mosaïque comme T14d (tache brillante,
//      médiane + 4 écarts-types robustes), comparées à la mosaïque des mêmes pings placés avec la navigation vraie
//      (`truth_nav`) et à la position vraie des échos.
// 3. Échogramme en direct (service de la page) : journaux « live:<connexion> », voies (0 du Ping 1D, 5 de
//    l'Omniscan), image PNG, curseur (profondeur, position du transducteur) ; journal inconnu refusé ; ping le plus
//    proche d'un point de la carte parmi les sonars en direct, clic dans la fauchée de l'Omniscan (A-VALIDER Q66).
// 4. Vrai direct (--direct <s>, 20 s par défaut, 0 : sauté) : les mêmes écritures envoyées au rythme du levé sur des
//    connexions du service (NMEA et Ping 1D en UDP, Omniscan en TCP, HydroBridge client) ; sondes avec attributs,
//    échogramme des deux sonars ; puis le brut de cette session rejoué (×10) : mêmes sondes (heure, position,
//    profondeur, bi, e1, e2) et mêmes pings que le direct (rejeu = direct).
// Les fichiers sont effacés à la fin (gardés en cas d'échec ou avec --garder).

#include "app/Config.h"
#include "app/Lang.h"
#include "cli/RawSession.h"
#include "io/NmeaFramer.h"
#include "io/RawRecorder.h"
#include "decode/Nmea0183.h"
#include "service/Echogram.h"
#include "service/OpenSonar.h"
#include "service/Service.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/geo/WebMerc.h"
#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/PingProtocol.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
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
namespace c2 = bathycore::c2;
namespace geo = bathycore::geo;
namespace sonar = bathycore::sonar;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;
constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr double kDegM = 111194.92664;
// set_t19d.json : bras de levier (avant, tribord, bas) par rapport au point de référence du navire, flottaison
const double kGnssLever[3] = {0.5, 0.0, -2.8};
const double kPing1dLever[3] = {1.5, 0.3, 1.0};
const double kOmniLever[3] = {-3.0, -0.4, 0.9};
constexpr double kWaterlineZ = 0.4;

// ---------------------------------------------------------------- données
struct Write {
  double t = 0;
  std::string output;
  int64_t pos = 0, size = 0;
};

bool LoadIndex(const fs::path& p, std::vector<Write>& out) {
  std::ifstream f;
  bathycore::util::OpenIn(f, p.u8string(), std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  while (std::getline(f, row)) {
    if (row.empty() || row[0] == '#' || row.rfind("t_sim", 0) == 0) continue;
    std::vector<std::string> c;
    size_t a = 0;
    for (;;) {
      const size_t b = row.find('\t', a);
      c.push_back(row.substr(a, b == std::string::npos ? std::string::npos : b - a));
      if (b == std::string::npos) break;
      a = b + 1;
    }
    if (c.size() != 4) return false;
    Write w;
    w.t = std::strtod(c[0].c_str(), nullptr);
    w.output = c[1];
    w.pos = std::strtoll(c[2].c_str(), nullptr, 10);
    w.size = std::strtoll(c[3].c_str(), nullptr, 10);
    out.push_back(w);
  }
  return !out.empty();
}

bool ReadAll(const fs::path& p, std::string& out) { return bathycore::util::ReadWholeFile(p.u8string(), out); }

// Table CSV : en-tête → colonnes
struct Csv {
  std::map<std::string, size_t> col;
  std::vector<std::vector<std::string>> rows;
  double num(size_t r, const char* name) const {
    auto it = col.find(name);
    if (it == col.end() || it->second >= rows[r].size() || rows[r][it->second].empty())
      return std::nan("");
    return std::strtod(rows[r][it->second].c_str(), nullptr);
  }
  std::string str(size_t r, const char* name) const {
    auto it = col.find(name);
    return it == col.end() || it->second >= rows[r].size() ? std::string() : rows[r][it->second];
  }
};

bool LoadCsv(const fs::path& p, Csv& out) {
  std::string text;
  if (!ReadAll(p, text)) return false;
  size_t a = 0;
  bool head = true;
  while (a < text.size()) {
    size_t b = text.find('\n', a);
    if (b == std::string::npos) b = text.size();
    std::string line = text.substr(a, b - a);
    a = b + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    std::vector<std::string> c;
    size_t x = 0;
    for (;;) {
      const size_t y = line.find(',', x);
      c.push_back(line.substr(x, y == std::string::npos ? std::string::npos : y - x));
      if (y == std::string::npos) break;
      x = y + 1;
    }
    if (head) {
      for (size_t k = 0; k < c.size(); ++k) out.col[c[k]] = k;
      head = false;
    } else {
      out.rows.push_back(std::move(c));
    }
  }
  return !out.rows.empty();
}

// Décalage d'un appareil par rapport au point GNSS (avant, tribord, bas)
void FromGnss(const double lever[3], double out[3]) {
  for (int k = 0; k < 3; ++k) out[k] = lever[k] - kGnssLever[k];
}

std::string Registry() {
  double p[3], o[3];
  FromGnss(kPing1dLever, p);
  FromGnss(kOmniLever, o);
  char buf[1024];
  std::snprintf(buf, sizeof buf,
                R"({"format":"hydrobridge-config/1","connections":[)"
                R"({"name":"gnss","kind":"udp","port":10110,"format":"nmea0183"},)"
                R"({"name":"ping1d","kind":"udp","port":9090,"format":"ping1d"},)"
                R"({"name":"omniscan","kind":"tcp","address":"127.0.0.1","port":51200,"format":"omniscan450"}],)"
                R"("sounders":[{"key":"ping1d","transducer_depth_m":%.3f,"offset_m":[%.3f,%.3f,%.3f]},)"
                R"({"key":"omniscan","transducer_depth_m":%.3f,"offset_m":[%.3f,%.3f,%.3f]}]})",
                kPing1dLever[2] - kWaterlineZ, p[0], p[1], p[2], kOmniLever[2] - kWaterlineZ, o[0], o[1], o[2]);
  return buf;
}

// ---------------------------------------------------------------- brut fabriqué (comme le direct l'écrit)
int MakeRaw(const fs::path& dir, const std::vector<Write>& idx, const std::map<std::string, std::string>& files,
            std::vector<std::string>& out) {
  fs::create_directories(dir);
  std::atomic<int64_t> clock{kBaseMono - 1000000000LL};
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T19D";
  ro.registryJson = Registry();
  ro.monoClockForTests = [&clock] { return clock.load(); };
  ro.systemOffsetNsForTests = kStartNs + 1700000000LL - kBaseMono;  // heure du PC : +1,7 s
  io::RawRecorder rec;
  CHECK(rec.open(ro));
  const auto add = [&](const char* name, const char* enc, const char* tr) {
    io::RawConnection rc;
    rc.name = name;
    rc.encoding = enc;
    rc.transport = tr;
    rc.simulated = true;
    return rec.addConnection(rc);
  };
  const int cGnss = add("gnss", "nmea0183", "UDP:0.0.0.0:10110");
  const int cPing = add("ping1d", "ping-1d", "UDP:0.0.0.0:9090");
  const int cOmni = add("omniscan", "ping-omniscan450", "TCP:127.0.0.1:51200");
  CHECK(cGnss >= 0 && cPing >= 0 && cOmni >= 0);
  io::NmeaFramer nf;
  sonar::PingFramerOptions f1;
  f1.maxPayload = 4096;  // comme Connection (Ping 1D)
  sonar::PingStream s1(f1), s2;
  bool ok = true;
  size_t marks = 0, frames = 0;
  const sonar::PingDecoder::Sinks none;
  const auto nmea = [&](const char* d, size_t n) {
    int64_t mono = 0;
    ok = rec.write(cGnss, d, n, &mono) && ok;
    int64_t utc = 0;
    std::string kind;
    if (decode::NmeaChecksumOk(std::string_view(d, n)) && decode::NmeaGnssTime(std::string_view(d, n), utc, &kind)) {
      ok = rec.gnssClock(cGnss, mono, utc, kind) && ok;
      ++marks;
    }
  };
  const auto piece = [&](int conn) {
    return [&, conn](const sonar::PingFramer::Piece& p) {
      ok = rec.write(conn, p.data, p.size, nullptr) && ok;
      frames += p.frame ? 1 : 0;
    };
  };
  const auto p1 = piece(cPing), p2 = piece(cOmni);
  for (const Write& w : idx) {
    auto it = files.find(w.output);
    CHECK(it != files.end() && w.pos >= 0 && size_t(w.pos + w.size) <= it->second.size());
    const char* d = it->second.data() + w.pos;
    clock = kBaseMono + static_cast<int64_t>(std::llround(w.t * 1e9));
    if (w.output == "nmea0183_udp") {
      nf.push(d, size_t(w.size), nmea);
      nf.flush(nmea);  // fin du datagramme
    } else if (w.output == "ping1d_udp") {
      s1.Push(reinterpret_cast<const uint8_t*>(d), size_t(w.size), none, p1);
    } else if (w.output == "omniscan_tcp") {
      s2.Push(reinterpret_cast<const uint8_t*>(d), size_t(w.size), none, p2);
    }
  }
  CHECK(ok && marks > 100 && frames > 1000);
  clock = clock.load() + 1000000000LL;
  std::vector<io::RawFileInfo> fi;
  CHECK(rec.close(&fi));
  out.clear();
  for (const auto& x : fi) out.push_back(x.path);
  std::printf("Brut fabriqué : %zu fichier(s), %zu repères GNSS, %zu trames Ping\n", out.size(), marks, frames);
  return 0;
}

bool WaitFor(const std::function<bool()>& f, int ms) {
  for (int i = 0; i < ms / 10; ++i) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return f();
}

// ---------------------------------------------------------------- client du direct
struct Collector {
  c2::Client cl;
  std::atomic<bool> done{false};
  std::mutex m;
  std::vector<c2::TileBatch> got;
  int finals = 0;
  std::thread th;
  void start(int port) {
    c2::ClientOptions o;
    o.host = "127.0.0.1";
    o.port = port;
    o.version = "essai";
    o.clientId = "cccccccc-0000-4000-8000-00000000019d";
    o.retryMs = 200;
    o.subscribe = {"status", "soundings", "tiles"};
    cl.start(o);
    th = std::thread([this] {
      while (!done.load()) {
        std::vector<c2::TileBatch> b;
        if (cl.takeTiles(b)) {
          std::lock_guard<std::mutex> lk(m);
          for (auto& x : b) {
            finals += x.isFinal ? 1 : 0;
            got.push_back(std::move(x));
          }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    });
  }
  int finalCount() {
    std::lock_guard<std::mutex> lk(m);
    return finals;
  }
  void finish() {
    done = true;
    if (th.joinable()) th.join();
  }
  ~Collector() {
    finish();
    cl.stop();
  }
};

// ---------------------------------------------------------------- recherche des cibles (comme T14d)
struct Px {
  double lat, lon;
  float v;
};
struct Spot {
  bool ok = false;
  double lat = 0, lon = 0;
  long long n = 0;
};

void Local(double lat0, double lon0, double lat, double lon, double& e, double& n) {
  e = (lon - lon0) * kDegM * std::cos(lat0 * kDeg);
  n = (lat - lat0) * kDegM;
}

// Tache brillante dans un carré de ± `half` m autour de (lat, lon) : pixels au-dessus de médiane + 4 écarts-types
// robustes (au plus 254), centre de gravité pondéré par l'excès
Spot Locate(const std::vector<Px>& all, double lat, double lon, double half) {
  struct P {
    double e, n;
    float v;
  };
  std::vector<P> pts;
  for (const Px& p : all) {
    double e = 0, n = 0;
    Local(lat, lon, p.lat, p.lon, e, n);
    if (std::fabs(e) <= half && std::fabs(n) <= half) pts.push_back({e, n, p.v});
  }
  Spot s;
  if (pts.size() < 100) return s;
  std::vector<float> v;
  for (const auto& p : pts) v.push_back(p.v);
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  const float med = v[v.size() / 2];
  for (auto& x : v) x = std::fabs(x - med);
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  const double sig = 1.4826 * v[v.size() / 2];
  // niveaux 1 à 255 des tuiles (étirement figé) : une cible brillante sature, seuil ramené sous 255
  const double th = std::min(med + 4 * sig, 254.0);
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

double Dist(double lat0, double lon0, double lat, double lon) {
  double e = 0, n = 0;
  Local(lat0, lon0, lat, lon, e, n);
  return std::hypot(e, n);
}

// Navigation vraie interpolée (point de référence du navire)
struct TruthNav {
  std::vector<int64_t> t;
  std::vector<double> lat, lon, hdg, roll, pitch;
  bool at(int64_t tUs, sonar::NavState& s) const {
    auto it = std::lower_bound(t.begin(), t.end(), tUs);
    if (it == t.begin() || it == t.end()) return false;
    const size_t k = size_t(it - t.begin());
    const double a = double(tUs - t[k - 1]) / double(t[k] - t[k - 1]);
    const auto mix = [&](const std::vector<double>& v) { return v[k - 1] + a * (v[k] - v[k - 1]); };
    double dh = hdg[k] - hdg[k - 1];
    if (dh > 180) dh -= 360;
    if (dh < -180) dh += 360;
    s.lat = mix(lat);
    s.lon = mix(lon);
    s.headingRad = (hdg[k - 1] + a * dh) * kDeg;
    s.rollRad = mix(roll) * kDeg;
    s.pitchRad = mix(pitch) * kDeg;
    return true;
  }
};

// Mosaïque de référence : pings de l'Omniscan décodés du fichier, placés avec la navigation vraie (heure de
// l'écriture qui finit la trame), bras de levier du set par rapport au point de référence
int ReferenceMosaic(const std::vector<Write>& idx, const std::string& omni, const TruthNav& nav,
                    std::vector<Px>& out) {
  sonar::LiveSideScanOptions o;
  for (int k = 0; k < 3; ++k) o.lever[k] = kOmniLever[k];
  sonar::LiveSideScan L(o);
  sonar::PingStream ps;
  double t = 0;
  sonar::PingDecoder::Sinks sk;
  sk.side = [&](const sonar::PingSideScan& p) {
    const int64_t tUs = (kStartNs / 1000) + static_cast<int64_t>(std::llround(t * 1e6));
    sonar::LivePing lp = p.ToLive(tUs);
    lp.navOk = nav.at(tUs, lp.nav);
    L.Push(lp);
  };
  for (const Write& w : idx) {
    if (w.output != "omniscan_tcp") continue;
    t = w.t;
    ps.Push(reinterpret_cast<const uint8_t*>(omni.data() + w.pos), size_t(w.size), sk);
  }
  ps.Flush(sk);
  L.Finish();
  CHECK(L.Stats().placed > 500);
  L.Mosaic().forEach([&](double lon, double lat, float v) { out.push_back({lat, lon, v}); });
  std::printf("Mosaïque de référence (navigation vraie) : %lld pings placés, %zu pixels\n", L.Stats().placed,
              out.size());
  return 0;
}

// ---------------------------------------------------------------- 2. sondes du Ping 1D
int CheckSoundings(const std::vector<c2::LiveSounding>& got, const Csv& truth) {
  CHECK(!got.empty());
  // vérité par heure (µs) : ping le plus proche à moins de 50 ms
  // (pings aberrants de la vérité, colonne `outlier` : appariés mais écartés des écarts)
  std::vector<std::pair<int64_t, size_t>> tt;
  size_t outliers = 0;
  for (size_t r = 0; r < truth.rows.size(); ++r)
    if (truth.str(r, "device") == "ping1d") {
      tt.push_back({static_cast<int64_t>(truth.num(r, "t_us")), r});
      outliers += !truth.str(r, "outlier").empty();
    }
  std::sort(tt.begin(), tt.end());
  std::vector<double> dz, dzm, dh, dt;
  size_t attrs = 0, withE2 = 0, matched = 0, matchedOut = 0, early = 0;
  // premières secondes : sondes datées à l'heure du PC (+1,7 s dans l'essai) tant que l'horloge GNSS n'est pas
  // établie (règle de la recette depuis T08, A-VALIDER Q16) : écartées de l'appariement
  const int64_t firstOk = tt.empty() ? 0 : tt.front().first + 3000000;
  for (const auto& s : got) {
    CHECK(s.simulated() && s.chan == 0 && s.fkhz == 115);
    // e2 : 2e écho (deux fois la profondeur) souvent au-delà de la portée de l'appareil (24,4 m pour 15 m d'eau)
    if (std::isfinite(s.bi) && std::isfinite(s.e1)) ++attrs;
    if (std::isfinite(s.e2)) ++withE2;
    if (s.t_us < firstOk) {
      ++early;
      continue;
    }
    auto it = std::lower_bound(tt.begin(), tt.end(), std::make_pair(s.t_us, size_t(0)));
    size_t best = SIZE_MAX;
    int64_t bd = INT64_MAX;
    for (auto j = it; j != tt.end() && j - it < 2; ++j)
      if (std::llabs(j->first - s.t_us) < bd) bd = std::llabs(j->first - s.t_us), best = j->second;
    if (it != tt.begin()) {
      auto j = it - 1;
      if (std::llabs(j->first - s.t_us) < bd) bd = std::llabs(j->first - s.t_us), best = j->second;
    }
    if (best == SIZE_MAX || bd > 50000) continue;
    ++matched;
    if (!truth.str(best, "outlier").empty()) {
      ++matchedOut;
      continue;
    }
    dz.push_back(double(s.z) - truth.num(best, "seabed_below_surface_m"));
    // même mesure que l'appareil : distance mesurée + immersion vraie du transducteur (pilonnement compris)
    dzm.push_back(double(s.z) - truth.num(best, "measured_m") - truth.num(best, "transducer_down_m"));

    dh.push_back(Dist(truth.num(best, "transducer_lat"), truth.num(best, "transducer_lon"), s.lat, s.lon));
    dt.push_back(double(bd) * 1e-3);
  }
  const auto pct = [](std::vector<double> v, double q) {
    std::sort(v.begin(), v.end());
    return v.empty() ? std::nan("") : v[std::min(v.size() - 1, size_t(q * double(v.size())))];
  };
  std::vector<double> adz, adzm;
  double mean = 0, meanM = 0;
  for (double x : dz) adz.push_back(std::fabs(x)), mean += x;
  for (double x : dzm) adzm.push_back(std::fabs(x)), meanM += x;
  mean /= std::max<size_t>(1, dz.size());
  meanM /= std::max<size_t>(1, dzm.size());
  std::printf("Sondes du Ping 1D : %zu reçues (%zu pings dans la vérité, dont %zu aberrants), %zu avec bi et e1, %zu "
              "avec e2, %zu appariées dont %zu à un ping aberrant, %zu des 3 premières secondes écartées (écart d'heure médian %.1f ms)\n",
              got.size(), tt.size(), outliers, attrs, withE2, matched, matchedOut, early, pct(dt, 0.5));
  std::printf("  profondeur sous la surface − seabed_below_surface_m : moyenne %+.3f m, |écart| médian %.3f m, 95 %% "
              "%.3f m, max %.3f m\n", mean, pct(adz, 0.5), pct(adz, 0.95), pct(adz, 1.0));
  std::printf("  profondeur sous la surface − (measured_m + transducer_down_m) : moyenne %+.3f m, |écart| médian "
              "%.3f m, 95 %% %.3f m, max %.3f m\n", meanM, pct(adzm, 0.5), pct(adzm, 0.95), pct(adzm, 1.0));
  std::printf("  position − transducteur vrai : médiane %.2f m, 95 %% %.2f m\n", pct(dh, 0.5), pct(dh, 0.95));
  CHECK(got.size() >= tt.size() * 9 / 10);
  CHECK(attrs == got.size());
  CHECK(early < 40 && matched + early >= got.size() * 95 / 100);
  // immersion fixe : le pilonnement (±0,25 m dans le set) n'est pas compensé ; mesure de l'appareil retrouvée
  CHECK(std::fabs(meanM) < 0.1 && pct(adzm, 0.95) < 0.4 && pct(adzm, 1.0) < 0.6);
  // fond vrai : faisceau incliné par le roulis et le tangage, fond en pente
  CHECK(std::fabs(mean) < 0.25 && pct(adz, 0.95) < 1.2);
  CHECK(pct(dh, 0.5) < 1.5 && pct(dh, 0.95) < 2.5);  // bruit du GNSS du set : 0,6 m
  return 0;
}

// ---------------------------------------------------------------- 2. mosaïque en direct de l'Omniscan
int CheckMosaic(const std::vector<c2::TileBatch>& got, const std::string& productId, const Csv& side,
                std::vector<Px> ref, double lo, double hi) {
  // référence ramenée aux niveaux des tuiles par l'étirement du produit (MosaicToRaster)
  CHECK(hi > lo);
  for (Px& p : ref)
    p.v = float(std::min(255.0, std::max(1.0, double(std::lround(1.0 + 254.0 * (p.v - lo) / (hi - lo))))));
  std::map<std::pair<int64_t, int64_t>, std::vector<uint8_t>> last;
  int level = -1;
  size_t batches = 0;
  bool fin = false;
  for (const auto& b : got) {
    if (b.product != productId) continue;
    CHECK(b.kind == "mosaic" && b.simulated && b.replay && !fin);
    CHECK(level < 0 || b.level == level);
    CHECK(b.seq == int64_t(batches) + 1);
    level = b.level;
    ++batches;
    fin = b.isFinal;
    for (const auto& t : b.tiles) {
      std::vector<uint8_t> px;
      CHECK(c2::InflateTile(t.z, px) && px.size() == size_t(geo::kTilePixels));
      last[{t.x, t.y}] = std::move(px);
    }
  }
  CHECK(batches > 2 && fin && level > 0);
  std::vector<Px> live;
  for (const auto& kv : last)
    for (int j = 0; j < geo::kTileSize; ++j)
      for (int i = 0; i < geo::kTileSize; ++i) {
        const uint8_t v = kv.second[size_t(j) * geo::kTileSize + size_t(i)];
        if (!v) continue;
        double lon = 0, lat = 0;
        geo::PixelToLonLat(level, double(kv.first.first) * geo::kTileSize + i + 0.5,
                           double(kv.first.second) * geo::kTileSize + j + 0.5, lon, lat);
        live.push_back({lat, lon, float(v)});
      }
  std::printf("Mosaïque en direct : %zu messages, niveau %d, %zu tuiles, %zu pixels\n", batches, level, last.size(),
              live.size());
  // échos vrais par cible : position moyenne
  struct T {
    double lat = 0, lon = 0, trDev = 0;
    int n = 0;
  };
  std::map<std::string, T> tg;
  for (size_t r = 0; r < side.rows.size(); ++r) {
    T& x = tg[side.str(r, "target")];
    x.lat += side.num(r, "echo_lat");
    x.lon += side.num(r, "echo_lon");
    ++x.n;
  }
  std::printf("%-8s %6s | %-28s | %-28s | %s\n", "cible", "échos", "en direct − navigation vraie", "en direct − échos "
              "vrais", "navigation vraie − échos vrais");
  int checked = 0;
  for (auto& kv : tg) {
    T& x = kv.second;
    x.lat /= x.n;
    x.lon /= x.n;
    const double half = kv.first == "epave_A" ? 15.0 : 8.0;
    const Spot sl = Locate(live, x.lat, x.lon, half), sr = Locate(ref, x.lat, x.lon, half);
    if (!sl.ok || !sr.ok) {
      std::printf("%-8s %6d | tache introuvable (%s)\n", kv.first.c_str(), x.n,
                  !sl.ok && !sr.ok ? "deux mosaïques" : !sl.ok ? "mosaïque en direct" : "référence");
      CHECK(x.n < 10);  // bloc_C (2 pings), roche_B (4 pings) : tache trop petite pour être sûre
      continue;
    }
    const double lr = Dist(sr.lat, sr.lon, sl.lat, sl.lon), le = Dist(x.lat, x.lon, sl.lat, sl.lon),
                 re = Dist(x.lat, x.lon, sr.lat, sr.lon);
    std::printf("%-8s %6d | %8.2f m                   | %8.2f m                   | %8.2f m\n", kv.first.c_str(), x.n,
                lr, le, re);
    if (x.n >= 10) {
      CHECK(lr < 1.5);  // bruit du GNSS du set : 0,6 m (comme T14d)
      CHECK(le < re + 1.5);
      ++checked;
    }
  }
  CHECK(checked >= 1);  // epave_A (78 échos des deux bords)
  return 0;
}

// ---------------------------------------------------------------- 3. échogramme en direct
int CheckEchogram(service::Service& svc, const Csv& depth) {
  const std::shared_ptr<service::OpenSonar> os = svc.openSonar();
  CHECK(os);
  const auto srcs = os->sources();
  CHECK(srcs.size() == 2);
  for (const auto& s : srcs) {
    CHECK(s.simulated && s.pings > 0 && s.channels.size() == 1 && s.noNav < s.pings / 10);
    std::printf("Échogramme en direct %s : %llu pings, %llu sans navigation, %llu oubliés ; voie %d, %.3f – %.3f "
                "m, %u échantillons, %.3f s entre pings%s\n", s.name.c_str(), (unsigned long long)s.pings,
                (unsigned long long)s.noNav, (unsigned long long)s.dropped, int(s.channels[0].chan),
                s.channels[0].topM, s.channels[0].bottomM, unsigned(s.channels[0].samples), s.channels[0].pingS,
                s.productId.empty() ? "" : " ; mosaïque en direct");
    CHECK(s.channels[0].chan == (s.omniscan ? 5 : 0));
    CHECK(s.omniscan == !s.productId.empty());
  }
  service::EchogramService echo(nullptr);
  echo.setLive([&svc] { return svc.openSonar(); });
  bathycore::util::JsonWriter w;
  w.beginObject();
  echo.writeLogs(w, std::string());
  w.endObject();
  Json j;
  std::string err;
  CHECK(Json::Parse(w.str(), j, err));
  CHECK(j["live_session"].str() == svc.session() && j["live"].size() == 2);
  CHECK(j["live"][size_t(0)]["id"].str() == "live:ping1d" && j["live"][size_t(0)]["format"].str() == "ping-1d");
  CHECK(j["live"][size_t(1)]["id"].str() == "live:omniscan" && j["live"][size_t(1)]["mosaic"].boolean());
  for (const char* id : {"live:ping1d", "live:omniscan"}) {
    bathycore::util::JsonWriter v;
    v.beginObject();
    std::string code;
    CHECK(echo.writeLog(v, std::string(), id, code, err));
    v.endObject();
    Json k;
    CHECK(Json::Parse(v.str(), k, err));
    CHECK(k["live"].boolean() && k["alignment"]["method"].str() == "live" && k["channels"].size() == 1);
    const Json& ch = k["channels"][size_t(0)];
    const int64_t t0 = ch["t0_us"].integer(), t1 = ch["t1_us"].integer();
    CHECK(t1 > t0 && k["gnss_t1_us"].integer() == t1);
    // image des 60 dernières secondes (rendu de RenderEchogramPings)
    char q[512];
    std::snprintf(q, sizeof q, "session=&log=%s&ch=%d&t0=%lld&t1=%lld&w=600&h=200&top=%.3f&bottom=%.3f&pal=amber",
                  id, int(ch["channel"].integer()), (long long)(t1 - 60000000), (long long)t1, ch["top_m"].num(),
                  ch["bottom_m"].num());
    std::string type, body;
    CHECK(echo.image(q, type, body) == 200 && type == "image/png" && body.size() > 1000 &&
          body.compare(1, 3, "PNG") == 0);
    // échelle automatique de la vue (T19j) : sondeur de 0 m à la portée la plus longue des 60 s (Ping 1D : portée
    // réglée par l'appareil), latéral ± 40 m ; même image qu'avec ces ordonnées données
    {
      std::snprintf(q, sizeof q, "log=%s&ch=%d&t0=%lld&t1=%lld&w=600&h=200&pal=amber&auto=1", id,
                    int(ch["channel"].integer()), (long long)(t1 - 60000000), (long long)t1);
      service::EchoImageRange rg;
      std::string autoBody;
      CHECK(echo.image(q, type, autoBody, &rg) == 200 && rg.set && rg.bottomM > rg.topM);
      CHECK(rg.bottomM <= ch["bottom_m"].num() + 1e-9);
      if (std::string(id) == "live:ping1d") CHECK(rg.topM == 0 && rg.bottomM > 5);
      else CHECK(std::fabs(rg.topM + 40) < 1e-6 && std::fabs(rg.bottomM - 40) < 1e-6);
      std::printf("%s : échelle automatique des 60 dernières secondes %.2f → %.2f m (voie entière %.2f → %.2f m)\n",
                  id, rg.topM, rg.bottomM, ch["top_m"].num(), ch["bottom_m"].num());
      std::snprintf(q, sizeof q, "log=%s&ch=%d&t0=%lld&t1=%lld&w=600&h=200&top=%.17g&bottom=%.17g&pal=amber", id,
                    int(ch["channel"].integer()), (long long)(t1 - 60000000), (long long)t1, rg.topM, rg.bottomM);
      CHECK(echo.image(q, type, body) == 200 && body == autoBody);
      // vue sans ping : voie entière
      std::snprintf(q, sizeof q, "log=%s&ch=%d&t0=%lld&t1=%lld&w=60&h=20&auto=1", id, int(ch["channel"].integer()),
                    (long long)(t1 + 1000000), (long long)(t1 + 2000000));
      CHECK(echo.image(q, type, body, &rg) == 200 && std::fabs(rg.bottomM - ch["bottom_m"].num()) < 1e-9);
    }
    // curseur au milieu de la vue
    c2::Cursor cur;
    CHECK(echo.cursor(std::string(), id, int(ch["channel"].integer()), t1 - 30000000, cur, code, err));
    CHECK(cur.alignment == "live" && cur.tGnssUs == cur.tLogUs && std::llabs(cur.tLogUs - (t1 - 30000000)) < 300000);
    CHECK(cur.positionSource == "hydrobridge" && cur.transducer && cur.hasPosition() && cur.simulated);
    if (std::string(id) == "live:ping1d") {
      // profondeur sous le transducteur : distance mesurée de la vérité au même ping
      double best = 1e18, meas = 0, tlat = 0, tlon = 0;
      for (size_t r = 0; r < depth.rows.size(); ++r) {
        const double d = std::fabs(depth.num(r, "t_us") - double(cur.tLogUs));
        if (d < best) best = d, meas = depth.num(r, "measured_m"), tlat = depth.num(r, "transducer_lat"),
                      tlon = depth.num(r, "transducer_lon");
      }
      std::printf("Curseur du Ping 1D : distance %.3f m (vérité %.3f m), fond lu sur l'image %.3f m, position à "
                  "%.2f m du transducteur vrai\n", cur.depthM, meas, cur.pickM, Dist(tlat, tlon, cur.lat, cur.lon));
      CHECK(best < 50000 && std::fabs(cur.depthM - meas) < 0.05 && std::fabs(cur.pickM - meas) < 0.5);
      CHECK(Dist(tlat, tlon, cur.lat, cur.lon) < 2.5 && cur.chan == 0 && cur.fKHz == 115 && cur.ping == -1);
    } else {
      CHECK(cur.chan == 5 && std::fabs(cur.upperM + 40) < 1e-6 && std::fabs(cur.lowerM - 40) < 1e-6 &&
            cur.samples == 800 && std::fabs(cur.fKHz - 450) < 1e-6);
    }
    // ping le plus proche d'un point de la carte (T16, A-VALIDER Q66 a 1) : sonars en direct cherchés aussi, sans
    // journal relu ; sur la position même du ping du curseur : ce ping
    {
      c2::Cursor at;
      std::string reason;
      CHECK(echo.cursorAt(std::string(), cur.lat, cur.lon, 5, at, code, reason, err));
      CHECK(at.log == id && at.origin == "map" && at.distanceM < 0.01 && at.chan == cur.chan);
      CHECK(std::llabs(at.tLogUs - cur.tLogUs) < 2000000 && at.alignment == "live" && at.simulated);
      // lu par le client du direct (BathyView) : curseur du direct (ping −1) accepté, comme celui d'un clic de la page
      for (const c2::Cursor* x : {&at, &cur}) {
        Json cj;
        std::string type, perr;
        bool major = false;
        c2::Cursor back;
        CHECK(c2::ParseEnvelope(c2::Encode(*x), cj, type, major, perr) && c2::Decode(cj, back, perr));
        CHECK(back.ping == -1 && back.log == id && back.hasPosition());
      }
    }
  }
  // Omniscan : clics loin de la route, hors du rayon (A-VALIDER Q66 b 1) : ping dont la fauchée couvre le point ;
  // cap tiré des positions des pings voisins (± 2 s)
  {
    const auto omni = os->sources()[1];
    CHECK(omni.omniscan && omni.channels.size() == 1);
    const int64_t tm = (omni.channels[0].t0Us + omni.channels[0].t1Us) / 2;
    c2::Cursor c0, cm, c1;
    std::string code, reason;
    CHECK(echo.cursor(std::string(), "live:omniscan", 5, tm - 2000000, c0, code, err));
    CHECK(echo.cursor(std::string(), "live:omniscan", 5, tm, cm, code, err));
    CHECK(echo.cursor(std::string(), "live:omniscan", 5, tm + 2000000, c1, code, err));
    const double kx = 111194.92664 * std::cos(cm.lat * 3.14159265358979323846 / 180.0);
    const double hx = (c1.lon - c0.lon) * kx, hy = (c1.lat - c0.lat) * 111194.92664, hn = std::hypot(hx, hy);
    CHECK(hn > 2);
    // clics à 10, 15… 35 m de chaque bord : toujours le ping le plus proche (une autre ligne passe peut-être plus
    // près) ; au moins un clic trouvé dans la fauchée du ping visé, loin du rayon
    const auto before = echo.stats().cursorAtSwath;
    int own = 0;
    c2::Cursor at;
    for (int side : {-1, 1})
      for (double off = 10; off <= 35; off += 5) {
        const double e = side * off * (hy / hn), n = -side * off * (hx / hn);  // tribord (side 1) ou bâbord (−1)
        CHECK(echo.cursorAt(std::string(), cm.lat + n / 111194.92664, cm.lon + e / kx, 5, at, code, reason, err));
        CHECK(at.distanceM <= off + 0.5);
        if (at.log == "live:omniscan" && std::llabs(at.tLogUs - cm.tLogUs) < 1000000) {
          CHECK(at.chan == 5 && std::fabs(at.distanceM - off) < 2);
          ++own;
        }
        std::printf("Clic à %.0f m %s de l'Omniscan : %s voie %d, %.2f m du ping, %.2f s du ping visé\n", off,
                    side < 0 ? "à bâbord" : "à tribord", at.log.c_str(), at.chan, at.distanceM,
                    double(at.tLogUs - cm.tLogUs) * 1e-6);
      }
    CHECK(own >= 2 && echo.stats().cursorAtSwath >= before + static_cast<uint64_t>(own));
    // loin de tout : aucun ping (sonars en direct présents : pas « aucun journal »)
    CHECK(!echo.cursorAt(std::string(), cm.lat + 0.1, cm.lon, 50, at, code, reason, err));
    CHECK(code == "not_found" && reason == "no_ping");
  }
  // journal en direct inconnu, voie absente
  {
    bathycore::util::JsonWriter v;
    v.beginObject();
    std::string code;
    CHECK(!echo.writeLog(v, std::string(), "live:inconnu", code, err) && code == "invalid");
    c2::Cursor cur;
    CHECK(!echo.cursor(std::string(), "live:ping1d", 3, 0, cur, code, err) && code == "invalid");
    std::string type, body;
    CHECK(echo.image("log=live:inconnu&ch=0&t0=0&t1=10&w=10&h=10&top=0&bottom=1", type, body) == 404);
    CHECK(echo.image("log=live:ping1d&ch=3&t0=0&t1=10&w=10&h=10&auto=1", type, body) == 400);
  }
  std::printf("Échogramme en direct (journaux, voies, images, curseur) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 4. vrai direct
#if defined(_WIN32)
using Sock = SOCKET;
constexpr Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock x) { closesocket(x); }
using SockLen = int;
#else
using Sock = int;
constexpr Sock kNoSock = -1;
void CloseSock(Sock x) { ::close(x); }
using SockLen = socklen_t;
#endif

void NetInit() {
#if defined(_WIN32)
  static bool done = false;
  if (!done) {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    done = true;
  }
#endif
}

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

Sock Listener(int& port) {
  NetInit();
  Sock x = socket(AF_INET, SOCK_STREAM, 0);
  if (x == kNoSock) return x;
  const sockaddr_in a = Loopback(0);
  if (bind(x, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 || listen(x, 2) != 0) {
    CloseSock(x);
    return kNoSock;
  }
  sockaddr_in b{};
  SockLen len = sizeof b;
  getsockname(x, reinterpret_cast<sockaddr*>(&b), &len);
  port = ntohs(b.sin_port);
  return x;
}

Sock AcceptWithin(Sock l, int ms) {
#if defined(_WIN32)
  fd_set set;
  FD_ZERO(&set);
  FD_SET(l, &set);
  timeval tv{ms / 1000, (ms % 1000) * 1000};
  if (select(0, &set, nullptr, nullptr, &tv) <= 0) return kNoSock;
#else
  pollfd p{l, POLLIN, 0};
  if (poll(&p, 1, ms) <= 0) return kNoSock;
#endif
  return accept(l, nullptr, nullptr);
}

bool SendAll(Sock x, const char* d, size_t size) {
  while (size) {
    const auto n = send(x, d, static_cast<int>(size), 0);
    if (n <= 0) return false;
    d += n;
    size -= static_cast<size_t>(n);
  }
  return true;
}

process::RecipeOptions DirectOptions() {
  app::AppConfig c;
  bool isConfig = false;
  std::vector<std::string> errors;
  app::RegistryConfig(Registry(), c, isConfig, errors);
  process::RecipeOptions o = app::RecipeFromConfig(c);
  o.sessionSimulated = true;
  return o;
}

// Sondes et pings d'une session servie : client du direct jusqu'à la fin de l'enregistrement
struct Served {
  std::vector<c2::LiveSounding> soundings;
  std::vector<service::OpenSonarSource> sources;
  std::vector<std::string> raw;
};

int Finish(service::Service& svc, Collector& col, Served& out) {
  const auto os = svc.openSonar();
  CHECK(os);
  svc.stopRecording();
  out.sources = os->sources();
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  col.finish();
  col.cl.copyReceived(0, out.soundings);
  const c2::ClientView v = col.cl.view();
  col.cl.stop();
  CHECK(v.lost == 0 && v.refused == 0);
  return 0;
}

int TestDirect(const fs::path& base, const std::vector<Write>& idx, const std::map<std::string, std::string>& files,
               double seconds) {
  const double tEnd = 160.0 + seconds;
  int portO = 0;
  Sock lo = Listener(portO);
  CHECK(lo != kNoSock);
  std::vector<io::ConnectionConfig> cfg(3);
  cfg[0].name = "gnss";
  cfg[0].kind = io::ConnectionKind::Udp;
  cfg[0].format = io::ConnectionFormat::Nmea0183;
  cfg[1].name = "ping1d";
  cfg[1].kind = io::ConnectionKind::Udp;
  cfg[1].format = io::ConnectionFormat::Ping1d;
  cfg[2].name = "omniscan";
  cfg[2].kind = io::ConnectionKind::Tcp;
  cfg[2].format = io::ConnectionFormat::Omniscan450;
  cfg[2].port = portO;
  cfg[0].port = cfg[1].port = 0;  // UDP : port tiré par le système (localPort)
  for (auto& c : cfg) {
    c.address = "127.0.0.1";
    c.retryNs = 300000000;
    c.silenceNs = 60LL * 1000000000LL;
  }
  const fs::path sess = base / "direct";
  fs::create_directories(sess);
  service::ServiceOptions so;
  so.raw.dir = sess.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T19D";
  so.raw.registryJson = Registry();
  so.connections = cfg;
  so.recipe = DirectOptions();
  so.forward.enabled = false;
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  service::Service svc;
  if (!svc.start(so)) std::printf("  %s\n", svc.error().c_str());
  CHECK(svc.error().empty());
  Collector col;
  col.start(svc.wsPort());
  Sock to = AcceptWithin(lo, 5000);
  CHECK(to != kNoSock);
  int pG = 0, pP = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections()) {
      if (c.name == "gnss") pG = c.localPort;
      if (c.name == "ping1d") pP = c.localPort;
    }
    return pG > 0 && pP > 0 && col.cl.view().hasStatus;
  }, 5000));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in aG = Loopback(pG), aP = Loopback(pP);
  // écritures au rythme du levé : trames de démarrage (t = 0), puis de 160 s à tEnd
  const auto w0 = std::chrono::steady_clock::now();
  size_t sent = 0;
  for (const Write& w : idx) {
    if (w.t > tEnd) break;
    const double at = w.t < 1 ? 0.0 : w.t - 160.0 + 0.5;
    std::this_thread::sleep_until(w0 + std::chrono::microseconds(static_cast<int64_t>(at * 1e6)));
    const char* d = files.at(w.output).data() + w.pos;
    if (w.output == "omniscan_tcp") {
      CHECK(SendAll(to, d, size_t(w.size)));
    } else {
      const sockaddr_in& a = w.output == "ping1d_udp" ? aP : aG;
      sendto(udp, d, static_cast<int>(w.size), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
    }
    ++sent;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // dernières attentes de navigation
  CloseSock(udp);
  const process::RecipeCounters rc = svc.recipeCounters();
  Served live;
  if (Finish(svc, col, live)) return 1;
  svc.stop();
  CloseSock(to);
  CloseSock(lo);
  std::printf("Vrai direct (%.0f s, %zu écritures) : %llu pings du Ping 1D (%llu avec attributs, %llu sans fond), "
              "%llu pings de l'Omniscan, %zu sondes reçues\n", seconds, sent, (unsigned long long)rc.pingEchoes,
              (unsigned long long)rc.pingAttributes, (unsigned long long)rc.pingNoBottom,
              (unsigned long long)rc.pingSide, live.soundings.size());
  CHECK(rc.pingEchoes >= uint64_t(seconds * 9) && rc.pingAttributes >= rc.pingEchoes * 9 / 10);
  CHECK(rc.pingSide >= uint64_t(seconds * 4) && rc.sonarDropped == 0);
  CHECK(live.soundings.size() >= size_t(seconds * 8));
  for (const auto& x : live.soundings) CHECK(x.chan == 0 && x.fkhz == 115 && std::isfinite(x.bi) && x.simulated());
  CHECK(live.sources.size() == 2 && live.sources[0].pings == rc.pingEchoes && live.sources[1].pings == rc.pingSide);

  // rejeu du brut de cette session : mêmes sondes
  std::vector<std::string> raw;
  std::string err;
  CHECK(cli::FindSessionFiles(sess.u8string(), raw, err));
  cli::RawSessionInfo s;
  CHECK(cli::OpenRawSession(raw, s, err));
  auto feed = std::make_shared<service::ReplayFeed>(cli::MakeReplayFeed(s, nullptr));
  feed->speed = 10;
  service::ServiceOptions ro;
  ro.replay = feed;
  ro.raw.hbVersion = "0.0.0-essai";
  ro.raw.simulated = true;
  ro.journalDir = (base / "direct_rejeu").u8string();
  fs::create_directories(ro.journalDir);
  ro.recipe = s.recipe;
  ro.forward.enabled = false;
  ro.wsAddress = "127.0.0.1";
  ro.wsPort = 0;
  service::Service rsv;
  CHECK(rsv.start(ro));
  Collector rcol;
  rcol.start(rsv.wsPort());
  CHECK(WaitFor([&] { return rcol.cl.view().hasStatus; }, 10000));
  CHECK(WaitFor([&] { return rsv.replayFinished(); }, 300000));
  Served rep;
  if (Finish(rsv, rcol, rep)) return 1;
  rsv.stop();
  CHECK(rep.sources.size() == 2 && rep.sources[0].pings == live.sources[0].pings &&
        rep.sources[1].pings == live.sources[1].pings);
  std::printf("Rejeu du brut du direct : %zu sondes (direct : %zu), pings %llu et %llu (direct : %llu et %llu)\n",
              rep.soundings.size(), live.soundings.size(), (unsigned long long)rep.sources[0].pings,
              (unsigned long long)rep.sources[1].pings, (unsigned long long)live.sources[0].pings,
              (unsigned long long)live.sources[1].pings);
  CHECK(rep.soundings.size() == live.soundings.size());
  const auto key = [](const c2::LiveSounding& a, const c2::LiveSounding& b) { return a.t_us < b.t_us; };
  std::sort(live.soundings.begin(), live.soundings.end(), key);
  std::sort(rep.soundings.begin(), rep.soundings.end(), key);
  for (size_t k = 0; k < live.soundings.size(); ++k) {
    const c2::LiveSounding &a = live.soundings[k], &b = rep.soundings[k];
    CHECK(a.t_us == b.t_us && a.lat == b.lat && a.lon == b.lon && a.z == b.z && a.flags == b.flags);
    CHECK(a.bi == b.bi && a.e1 == b.e1 && (a.e2 == b.e2 || (std::isnan(a.e2) && std::isnan(b.e2))));
  }
  std::printf("Rejeu = direct : OK\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dataDir, dir;
  double speed = 0, direct = 20;
  bool keep = false;
  for (const auto& a : args) keep = keep || a == "--garder";
  for (size_t i = 1; i + 1 < args.size(); ++i) {
    if (args[i] == "--data") dataDir = args[i + 1];
    else if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--vitesse") speed = std::strtod(args[i + 1].c_str(), nullptr);
    else if (args[i] == "--direct") direct = std::strtod(args[i + 1].c_str(), nullptr);
  }
  if (dataDir.empty() || dir.empty()) {
    std::printf("usage : test_open_sonar --data <t19d> --dir <d> [--vitesse <x>] [--garder]\n");
    return 2;
  }
  if (!(speed > 0)) speed = 10;
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path data = fs::u8path(dataDir), base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);

  std::vector<Write> idx;
  std::map<std::string, std::string> files;
  CHECK(LoadIndex(data / "index_t19d.tsv", idx));
  CHECK(ReadAll(data / "simule_nmea_t19d.nmea", files["nmea0183_udp"]));
  CHECK(ReadAll(data / "simule_ping1d_t19d.bin", files["ping1d_udp"]));
  CHECK(ReadAll(data / "simule_omniscan450_t19d.bin", files["omniscan_tcp"]));
  Csv depth, side, navCsv;
  CHECK(LoadCsv(data / "truth_depth_t19d.csv", depth));
  CHECK(LoadCsv(data / "truth_sidescan_t19d.csv", side));
  CHECK(LoadCsv(data / "truth_nav_t19d.csv", navCsv));
  TruthNav nav;
  for (size_t r = 0; r < navCsv.rows.size(); ++r) {
    nav.t.push_back(static_cast<int64_t>(navCsv.num(r, "t_us")));
    nav.lat.push_back(navCsv.num(r, "lat"));
    nav.lon.push_back(navCsv.num(r, "lon"));
    nav.hdg.push_back(navCsv.num(r, "heading_deg"));
    nav.roll.push_back(navCsv.num(r, "roll_deg"));
    nav.pitch.push_back(navCsv.num(r, "pitch_deg"));
  }
  // contrôle de la convention des bras de levier : transducteur de l'Omniscan de la vérité retrouvé à partir de la
  // navigation vraie et du bras de levier du set (point de référence)
  {
    double sum = 0;
    int n = 0;
    for (size_t r = 0; r < side.rows.size(); ++r) {
      sonar::NavState s;
      if (!nav.at(static_cast<int64_t>(side.num(r, "t_us")), s)) continue;
      double dn = 0, de = 0;
      sonar::LeverArmNE(kOmniLever, s.headingRad, s.rollRad, s.pitchRad, dn, de);
      sum += Dist(side.num(r, "transducer_lat"), side.num(r, "transducer_lon"), s.lat + dn / kDegM,
                  s.lon + de / (kDegM * std::cos(s.lat * kDeg)));
      ++n;
    }
    std::printf("Bras de levier de l'Omniscan (navigation vraie) : écart moyen au transducteur vrai %.3f m (%d)\n",
                sum / std::max(1, n), n);
    CHECK(n > 50 && sum / n < 0.1);
  }
  std::vector<Px> ref;
  if (ReferenceMosaic(idx, files["omniscan_tcp"], nav, ref)) return 1;

  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, idx, files, raw)) return 1;

  // ---- rejeu servi
  std::string err;
  cli::RawSessionInfo s;
  CHECK(cli::OpenRawSession(raw, s, err));
  CHECK(s.recipe.offset.count("ping1d") && s.recipe.offset.count("omniscan") && s.recipe.transducerDepth.count("ping1d"));
  auto feed = std::make_shared<service::ReplayFeed>(cli::MakeReplayFeed(s, nullptr));
  feed->speed = speed;
  const fs::path jdir = base / "journal_servi";
  fs::create_directories(jdir);
  service::ServiceOptions so;
  so.replay = feed;
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.journalDir = jdir.u8string();
  so.recipe = s.recipe;
  so.forward.enabled = false;
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  service::Service svc;
  CHECK(svc.start(so));
  Collector col;
  col.start(svc.wsPort());
  CHECK(WaitFor([&] { return col.cl.view().hasStatus; }, 10000));
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(WaitFor([&] { return svc.replayFinished(); }, 900000));
  std::printf("Rejeu servi ×%g : %.1f s\n", speed,
              std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  const std::string productId = service::OpenSonarProductId(svc.session(), "omniscan");
  int r = CheckEchogram(svc, depth);
  svc.stopRecording();  // mosaïque finie : dernier envoi `final`
  CHECK(WaitFor([&] { return col.finalCount() >= 1; }, 20000));
  // sondes : toutes reçues (dernier lot fermé à la fin de l'enregistrement)
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  col.finish();
  std::vector<c2::LiveSounding> sd;
  col.cl.copyReceived(0, sd);
  const c2::ClientView v = col.cl.view();
  col.cl.stop();
  svc.stop();
  CHECK(v.lost == 0 && v.refused == 0 && v.tilesLost == 0);
  bool found = false;
  double lo = 0, hi = 0;
  for (const auto& p : v.status.products)
    if (p.id == productId) {
      found = true;
      lo = p.lo;
      hi = p.hi;
      CHECK(p.hasStretch);
      CHECK(p.isFinal && p.simulated && p.kind == "mosaic" && p.log == "omniscan" && p.chan == 5 && p.fkhz == 450);
    }
  CHECK(found);
  if (r == 0) r = CheckSoundings(sd, depth);
  if (r == 0) r = CheckMosaic(col.got, productId, side, ref, lo, hi);
  if (r == 0 && direct > 0) r = TestDirect(base, idx, files, direct);
  if (r == 0) {
    if (!keep) fs::remove_all(base, ec);
    else std::printf("Gardés : %s\n", base.u8string().c_str());
    std::printf("Tous les essais des sonars ouverts en direct réussis\n");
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
