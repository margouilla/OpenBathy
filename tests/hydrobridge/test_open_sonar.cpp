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

// test_open_sonar --data <tests/libs/data/sonar/t19d> --dir <d> [--vitesse <x>] [--direct <s>] [--garder]
// test_open_sonar --croise <sortie de tools/croise_t19d.py> --dir <d> [--nmea <port>] [--garder]
// Données SIMULÉES préparées dans le dépôt (tools/make_t19d_data.py : set essai_ping_cibles réduit de HydroSim, Ping 1D
// en UDP, Omniscan 450 en TCP, NMEA 0183 du HS75 ; jamais DATAtest) et leur vérité.
// 1. Brut fabriqué comme le direct l'écrit : écritures de `index_t19d.tsv` à leur heure (horloge monotone de
//    l'essai), phrases NMEA découpées par NmeaFramer (repères d'heure GNSS), flux Ping découpés par PingStream
//    (trames et octets perdus, comme Connection::emitPing) ; registre : immersion et décalage du Ping 1D et de
//    l'Omniscan (bras de levier du set ramenés au point GNSS).
// 2. Rejeu servi (×--vitesse, 10 par défaut) par le service : la recette « direct » 0.12 décode les pings des
//    morceaux du brut (rejeu = direct). Client de libs/c2 :
//    - sondes du Ping 1D : voie 0, 115 kHz, bi et e1 présents ; profondeur comparée à `truth_depth`
//      (seabed_below_surface_m), position comparée à celle du transducteur, ping par ping ; pings sans fond
//      (distance 0) : ni sonde ni attribut ; e2 inconnu quand le 2e écho sort du profil, connu quand il y entre ;
//    - mosaïque en direct de l'Omniscan (LiveSideScan) : tuiles reçues (dernière version), produit `final` à la fin de
//      l'enregistrement ; les trois cibles de `truth_sidescan` (épave, roche, bloc ; au moins 10 échos chacune)
//      retrouvées sur la mosaïque comme T14d (tache brillante, médiane + 4 écarts-types robustes ; bloc par ses
//      ombres), comparées à la mosaïque des mêmes pings placés avec la navigation vraie (`truth_nav`, étirement figé
//      comme celui du service) et à la position vraie des échos.
// 3. Échogramme en direct (service de la page) : journaux « live:<connexion> », voies (0 du Ping 1D, 5 de
//    l'Omniscan), image PNG, curseur (profondeur, position du transducteur) ; journal inconnu refusé ; ping le plus
//    proche d'un point de la carte parmi les sonars en direct, clic dans la fauchée de l'Omniscan (A-VALIDER Q66) ;
//    pings sans fond comptés dans l'échogramme.
// 4. Vrai direct (--direct <s>, 20 s par défaut, 0 : sauté) : les mêmes écritures envoyées au rythme du levé sur des
//    connexions du service (NMEA et Ping 1D en UDP, Omniscan en TCP, HydroBridge client) ; sondes avec attributs,
//    échogramme des deux sonars ; puis le brut de cette session rejoué (×10) : mêmes sondes (heure, position,
//    profondeur, bi, e1, e2) et mêmes pings que le direct (rejeu = direct).
// 5. Essai croisé (--croise <dossier>, en local, pas dans CTest) : vrais flux de HydroSim (tools/croise_t19d.py) reçus
//    par le service pendant un enregistrement ; mêmes contrôles qu'en 2 et 3 contre la vérité de HydroSim, puis
//    rejeu = direct (guide : docs/hydrobridge/taches/T19d-essai-croise.md).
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
#include <array>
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
// robustes (au plus 254), centre de gravité pondéré par l'excès ; `shadow` : tache sombre (ombre portée), pixels
// sous médiane − 2 écarts-types robustes (au moins 2), pondérés par le manque
Spot Locate(const std::vector<Px>& all, double lat, double lon, double half, bool shadow = false) {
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
  const double th = shadow ? std::max(med - 2 * sig, 2.0) : std::min(med + 4 * sig, 254.0);
  double sw = 0, se = 0, sn = 0;
  for (const auto& p : pts) {
    const double w = shadow ? th - p.v : p.v - th;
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

// Mosaïque de référence : pings de l'Omniscan décodés des octets émis, placés avec la navigation vraie à l'heure de
// l'appareil (HydroSim : ms depuis le début du levé, `startUs`), bras de levier du set par rapport au point de
// référence ; étirement figé comme celui du service (LiveMosaicSender : 2–98 % des pixels quand 300 pings sont
// placés), qui fait les niveaux des tuiles
int ReferenceMosaic(const std::string& omni, int64_t startUs, const TruthNav& nav, std::vector<Px>& out,
                    sonar::SideScanInfo& stretch) {
  sonar::LiveSideScanOptions o;
  for (int k = 0; k < 3; ++k) o.lever[k] = kOmniLever[k];
  sonar::LiveSideScan L(o);
  sonar::PingStream ps;
  bool frozen = false;
  sonar::PingDecoder::Sinks sk;
  sk.side = [&](const sonar::PingSideScan& p) {
    const int64_t tUs = startUs + static_cast<int64_t>(p.timestampMs) * 1000;
    sonar::LivePing lp = p.ToLive(tUs);
    lp.navOk = nav.at(tUs, lp.nav);
    L.Push(lp);
    if (!frozen && L.Stats().placed >= 300) L.Stretch(stretch), frozen = true;
  };
  ps.Push(reinterpret_cast<const uint8_t*>(omni.data()), omni.size(), sk);
  ps.Flush(sk);
  L.Finish();
  CHECK(L.Stats().placed > 500 && frozen);
  L.Mosaic().forEach([&](double lon, double lat, float v) { out.push_back({lat, lon, v}); });
  std::printf("Mosaïque de référence (navigation vraie) : %lld pings placés, %zu pixels\n", L.Stats().placed,
              out.size());
  return 0;
}

// Vérité de HydroSim et pings tels qu'émis : données de T19d (tests/libs/data/sonar/t19d) ou dossier de résultats de
// HydroSim d'un essai croisé (tools/croise_t19d.py)
struct Truth {
  Csv depth, side;
  std::vector<double> hard;             // dureté vraie du fond, un par ping du Ping 1D (truth_bottom)
  TruthNav nav;
  std::vector<sonar::PingEcho> echoes;  // Ping 1D : un par ligne « ping1d » de truth_depth, dans l'ordre
  std::vector<Px> ref;                  // mosaïque de référence (navigation vraie)
  sonar::SideScanInfo stretch;          // son étirement figé
};

int LoadTruth(const fs::path& depthCsv, const fs::path& bottomCsv, const fs::path& sideCsv, const fs::path& navCsv, const std::string& ping1d,
              const std::string& omni, Truth& T) {
  Csv navT;
  CHECK(LoadCsv(depthCsv, T.depth));
  Csv bottom;
  CHECK(LoadCsv(bottomCsv, bottom));
  for (size_t r = 0; r < bottom.rows.size(); ++r) T.hard.push_back(bottom.num(r, "hardness"));
  CHECK(LoadCsv(sideCsv, T.side));
  CHECK(LoadCsv(navCsv, navT));
  CHECK(!T.depth.rows.empty());
  // début du levé (t_sim = 0) : t_us − t_sim, à la seconde (HydroSim part d'une seconde entière dans les deux cas)
  const int64_t startUs =
      static_cast<int64_t>(std::llround((T.depth.num(0, "t_us") - T.depth.num(0, "t_sim") * 1e6) * 1e-6)) * 1000000;
  {
    sonar::PingDecoder::Sinks sk;
    sk.echo = [&](const sonar::PingEcho& e) { T.echoes.push_back(e); };
    sonar::PingStream ps;
    ps.Push(reinterpret_cast<const uint8_t*>(ping1d.data()), ping1d.size(), sk);
    ps.Flush(sk);
  }
  for (size_t r = 0; r < navT.rows.size(); ++r) {
    T.nav.t.push_back(static_cast<int64_t>(navT.num(r, "t_us")));
    T.nav.lat.push_back(navT.num(r, "lat"));
    T.nav.lon.push_back(navT.num(r, "lon"));
    T.nav.hdg.push_back(navT.num(r, "heading_deg"));
    T.nav.roll.push_back(navT.num(r, "roll_deg"));
    T.nav.pitch.push_back(navT.num(r, "pitch_deg"));
  }
  // contrôle de la convention des bras de levier : transducteur de l'Omniscan de la vérité retrouvé à partir de la
  // navigation vraie et du bras de levier du set (point de référence)
  {
    double sum = 0;
    int n = 0;
    for (size_t r = 0; r < T.side.rows.size(); ++r) {
      sonar::NavState s;
      if (!T.nav.at(static_cast<int64_t>(T.side.num(r, "t_us")), s)) continue;
      double dn = 0, de = 0;
      sonar::LeverArmNE(kOmniLever, s.headingRad, s.rollRad, s.pitchRad, dn, de);
      sum += Dist(T.side.num(r, "transducer_lat"), T.side.num(r, "transducer_lon"), s.lat + dn / kDegM,
                  s.lon + de / (kDegM * std::cos(s.lat * kDeg)));
      ++n;
    }
    std::printf("Bras de levier de l'Omniscan (navigation vraie) : écart moyen au transducteur vrai %.3f m (%d)\n",
                sum / std::max(1, n), n);
    CHECK(n > 50 && sum / n < 0.1);
  }
  return ReferenceMosaic(omni, startUs, T.nav, T.ref, T.stretch);
}

// ---------------------------------------------------------------- 2. sondes du Ping 1D
// `echoes` : pings du Ping 1D décodés du fichier, dans l'ordre des lignes « ping1d » de la vérité (un par ligne)
int CheckSoundings(const std::vector<c2::LiveSounding>& got, const Csv& truth,
                   const std::vector<sonar::PingEcho>& echoes, const std::vector<double>& hard) {
  CHECK(!got.empty());
  // vérité par heure (µs) : ping le plus proche à moins de 50 ms
  // (pings aberrants de la vérité, colonne `outlier` : appariés mais écartés des écarts)
  std::vector<std::pair<int64_t, size_t>> tt;
  std::map<size_t, size_t> echoOf;  // ligne de la vérité → ping décodé
  size_t outliers = 0, noBottom = 0;
  for (size_t r = 0; r < truth.rows.size(); ++r)
    if (truth.str(r, "device") == "ping1d") {
      echoOf[r] = tt.size();
      tt.push_back({static_cast<int64_t>(truth.num(r, "t_us")), r});
      outliers += !truth.str(r, "outlier").empty();
      noBottom += truth.str(r, "measured_m").empty();
    }
  CHECK(echoes.size() == tt.size() && hard.size() == tt.size());
  std::sort(tt.begin(), tt.end());
  std::vector<double> dz, dzm, dh, dt;
  size_t attrs = 0, withE2 = 0, matched = 0, matchedOut = 0, early = 0, onNoBottom = 0;
  // e2 (A-VALIDER Q60 d 1) : connu quand la fenêtre du 2e écho (2 × fond + 0,30 m) est dans le profil, inconnu
  // sinon ; jugé à 0,5 m près de ce bord (fond lu sur l'image ≈ distance de l'appareil)
  size_t e2Out = 0, e2OutBad = 0, e2In = 0, e2InBad = 0;
  std::vector<std::array<double, 3>> e2v;  // dureté vraie, e2 reçu (dB), e2 du modèle de HydroSim (dB)
  size_t e2Zero = 0, noAttr = 0, noAttrBad = 0;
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
    // ping sans fond (distance 0) : ni sonde ni attribut
    if (truth.str(best, "measured_m").empty()) {
      ++onNoBottom;
      continue;
    }
    const sonar::PingEcho& e = echoes[echoOf[best]];
    if (!std::isfinite(s.bi)) {
      ++noAttr;
      std::printf("  sonde sans attribut : distance %.2f m (vérité : « %s »)\n", e.distanceM,
                  truth.str(best, "outlier").c_str());
      noAttrBad += truth.str(best, "outlier").empty();
      continue;
    }
    const double e2End = 2.0 * e.distanceM + 0.30;
    if (e2End > e.lowerM + 0.5) ++e2Out, e2OutBad += std::isfinite(s.e2);
    if (e2End < e.lowerM - 0.5) ++e2In, e2InBad += !std::isfinite(s.e2);
    if (!truth.str(best, "outlier").empty()) {
      ++matchedOut;
      continue;
    }
    if (std::isfinite(s.e2)) {
      // 2e écho de HydroSim (encoders/sl2.py, front montant de HS-4 : 0.9.17) sans bruit : amplitude moyenne de 1
      // échantillon avant à 4 après 2 × fond, moins celle des 3 échantillons d'avant
      const double h = hard[echoOf[best]];
      const double decay = 1.5 * (0.25 + 1.2 * (1 - h)) * std::pow(200.0 / 115.0, 0.3);
      const double dr = (e.lowerM - e.upperM) / double(e.samples.size()), edge = std::max(0.02, 2 * dr);
      const auto mean2 = [&](double from, double to) {  // moyenne du 2e écho, distances comptées depuis 2 × fond
        double sum = 0;
        for (int k = 0; k < 200; ++k) {
          const double x = from + (to - from) * (k + 0.5) / 200;
          if (x >= -edge) sum += std::exp(-std::max(0.0, x) / decay) / (1 + std::exp(-x / (0.3 * edge)));
        }
        return 0.22 * (0.55 + 0.4 * h) * sum / 200;
      };
      const double a2 = mean2(-dr, 4 * dr) - mean2(-4 * dr, -dr);
      if (s.e2 < 1e-6f) ++e2Zero;  // plancher : 2e écho perdu
      e2v.push_back({h, 10 * std::log10(double(s.e2)), 20 * std::log10(a2)});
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
  std::printf("  pings sans fond : %zu dans la vérité, %zu appariés à une sonde ; e2 : %zu pings au 2e écho hors de "
              "portée (%zu avec e2), %zu dans la portée (%zu sans e2)\n", noBottom, onNoBottom, e2Out, e2OutBad, e2In,
              e2InBad);
  CHECK(noBottom >= 50 && onNoBottom == 0);
  CHECK(got.size() + noBottom >= tt.size() * 95 / 100 && got.size() <= tt.size() - noBottom);
  // part des pings au 2e écho dans le profil : contrôlée sur les données de T19d par `sonar_data_t19d` ; dans l'essai
  // croisé, elle change avec la marée simulée (départ à l'heure du PC)
  CHECK(e2In > 1000 && e2OutBad == 0 && e2InBad == 0);
  // valeur de e2 (A-VALIDER Q68) : contre le modèle de HydroSim et la dureté vraie ; un ping seul est bruité
  // (chatoiement de ±20 %, 2 ou 3 échantillons de 17,5 cm) : médianes par tranches de dureté
  std::sort(e2v.begin(), e2v.end());
  std::vector<double> diff, med, mod;
  for (const auto& x : e2v) diff.push_back(x[1] - x[2]);
  for (size_t k = 0; k < 4; ++k) {
    std::vector<double> v, m;
    for (size_t i = e2v.size() * k / 4; i < e2v.size() * (k + 1) / 4; ++i) v.push_back(e2v[i][1]), m.push_back(e2v[i][2]);
    med.push_back(pct(v, 0.5));
    mod.push_back(pct(m, 0.5));
    std::printf("  e2, dureté vraie %.2f à %.2f : médiane %.2f dB (modèle de HydroSim %.2f dB)\n",
                e2v[e2v.size() * k / 4][0], e2v[e2v.size() * (k + 1) / 4 - 1][0], med.back(), mod.back());
  }
  std::printf("  e2 : %zu valeurs, %zu nulles, écart médian au modèle %+.2f dB (5 %% %+.2f, 95 %% %+.2f)\n", e2v.size(),
              e2Zero, pct(diff, 0.5), pct(diff, 0.05), pct(diff, 0.95));
  CHECK(e2v.size() > 1000 && e2Zero * 100 < e2v.size());
  CHECK(std::fabs(pct(diff, 0.5)) < 2.0);
  // avec le front montant, le modèle lui-même ne croît plus avec la dureté (écho plus fort mais plus court, échantillons
  // de 17,5 cm) : chaque tranche est comparée au modèle, sans exiger d'ordre entre elles
  for (size_t k = 0; k < 4; ++k) CHECK(std::fabs(med[k] - mod[k]) < 2.0);
  // sans attribut : seulement des échos aberrants (surface, trop près pour des échantillons de 17,5 cm ; double, au
  // bord du profil)
  CHECK(attrs + noAttr == got.size() && noAttrBad == 0 && noAttr < 20);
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
                std::vector<Px> ref, double lo, double hi, bool replay = true) {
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
    CHECK(b.kind == "mosaic" && b.simulated && b.replay == replay && !fin);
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
    // carré de recherche à la taille de la cible ; bloc_C (cube de 1 m) : son écho est plus faible que le flanc
    // éclairé du haut-fond voisin (15 m au nord), il est cherché par ses ombres (une par passage, de part et d'autre)
    const bool epave = kv.first == "epave_A", shadow = kv.first == "bloc_C";
    const double half = epave ? 8.0 : shadow ? 4.0 : 5.0;
    const Spot sl = Locate(live, x.lat, x.lon, half, shadow), sr = Locate(ref, x.lat, x.lon, half, shadow);
    if (!sl.ok || !sr.ok) {
      std::printf("%-8s %6d | tache introuvable (%s)\n", kv.first.c_str(), x.n,
                  !sl.ok && !sr.ok ? "deux mosaïques" : !sl.ok ? "mosaïque en direct" : "référence");
      CHECK(x.n < 10);  // moins de 10 échos : tache trop petite pour être sûre
      continue;
    }
    const double lr = Dist(sr.lat, sr.lon, sl.lat, sl.lon), le = Dist(x.lat, x.lon, sl.lat, sl.lon),
                 re = Dist(x.lat, x.lon, sr.lat, sr.lon);
    std::printf("%-8s %6d | %8.2f m                   | %8.2f m                   | %8.2f m%s\n", kv.first.c_str(), x.n,
                lr, le, re, shadow ? " (ombres)" : "");
    if (x.n >= 10) {
      CHECK(lr < 1.5);  // bruit du GNSS du set : 0,6 m (comme T14d)
      CHECK(le < re + 1.5);
      ++checked;
    }
  }
  // les trois cibles jugées (A-VALIDER Q60 g : données refaites, au moins 10 échos par cible)
  CHECK(checked == 3);
  return 0;
}

// ---------------------------------------------------------------- 3. échogramme en direct
// Ping 1D : tous les pings dans l'échogramme, pings sans fond compris (A-VALIDER Q60 g). À appeler après l'arrêt de
// l'enregistrement : avant, les derniers pings attendent encore leur navigation (le tout dernier, jusqu'à l'arrêt)
int CheckPingCount(const std::vector<service::OpenSonarSource>& srcs, const Csv& depth) {
  size_t n = 0;
  for (size_t r = 0; r < depth.rows.size(); ++r) n += depth.str(r, "device") == "ping1d";
  for (const auto& s : srcs)
    if (!s.omniscan) {
      std::printf("Pings du Ping 1D dans l'échogramme après l'arrêt : %llu (%zu dans la vérité)\n",
                  (unsigned long long)s.pings, n);
      CHECK(s.pings == n);
      return 0;
    }
  CHECK(!"Ping 1D absent");
  return 1;
}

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
      std::string outlier;  // écho aberrant simulé (« surface ») : pas de fond lisible sur l'image à ce ping
      for (size_t r = 0; r < depth.rows.size(); ++r) {
        const double d = std::fabs(depth.num(r, "t_us") - double(cur.tLogUs));
        if (d < best) best = d, meas = depth.num(r, "measured_m"), tlat = depth.num(r, "transducer_lat"),
                      tlon = depth.num(r, "transducer_lon"), outlier = depth.str(r, "outlier");
      }
      std::printf("Curseur du Ping 1D : distance %.3f m (vérité %.3f m), fond lu sur l'image %.3f m, position à "
                  "%.2f m du transducteur vrai\n", cur.depthM, meas, cur.pickM, Dist(tlat, tlon, cur.lat, cur.lon));
      // le ping visé dépend de la vitesse de la machine (macOS de la CI : un écho de surface, 12 pings sur 4 900)
      CHECK(best < 50000 && std::fabs(cur.depthM - meas) < 0.05 && (!outlier.empty() || std::fabs(cur.pickM - meas) < 0.5));
      CHECK(Dist(tlat, tlon, cur.lat, cur.lon) < 2.5 && cur.chan == 0 && cur.fKHz == 115 && cur.ping == -1);
    } else {
      CHECK(cur.chan == 5 && std::fabs(cur.upperM + 40) < 1e-6 && std::fabs(cur.lowerM - 40) < 1e-6 &&
            cur.samples == int(ch["samples"].integer()) && std::fabs(cur.fKHz - 450) < 1e-6);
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

// Rejeu (×10) du brut d'une session enregistrée en direct : mêmes sondes (heure, position, profondeur, bi, e1, e2) et
// mêmes pings que le direct (rejeu = direct)
int ReplayEqualsLive(const fs::path& base, const fs::path& sess, const std::string& name, Served& live) {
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
  ro.journalDir = (base / name).u8string();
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
  // attribut absent (NaN) des deux côtés : égal (sondes sans attribut : échos aberrants)
  const auto same = [](float x, float y) { return x == y || (std::isnan(x) && std::isnan(y)); };
  size_t noAttr = 0;
  for (size_t k = 0; k < live.soundings.size(); ++k) {
    const c2::LiveSounding &a = live.soundings[k], &b = rep.soundings[k];
    CHECK(a.t_us == b.t_us && a.lat == b.lat && a.lon == b.lon && a.z == b.z && a.flags == b.flags);
    CHECK(same(a.bi, b.bi) && same(a.e1, b.e1) && same(a.e2, b.e2));
    noAttr += std::isnan(a.bi);
  }
  std::printf("Rejeu = direct : OK (dont %zu sondes sans attribut)\n", noAttr);
  return 0;
}

int TestDirect(const fs::path& base, const std::vector<Write>& idx, const std::map<std::string, std::string>& files,
               double seconds) {
  // début de la fenêtre des données : première écriture après les trames de démarrage (t = 0)
  double tStart = 0;
  for (const Write& w : idx)
    if (w.t >= 1) {
      tStart = w.t;
      break;
    }
  const double tEnd = tStart + seconds;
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
    const double at = w.t < 1 ? 0.0 : w.t - tStart + 0.5;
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
  for (const auto& x : live.soundings) CHECK(x.chan == 0 && x.fkhz == 115 && x.simulated());
  // sans attribut : échos aberrants de surface seulement (jugés un par un dans CheckSoundings)
  size_t noAttr = 0;
  for (const auto& x : live.soundings) noAttr += !std::isfinite(x.bi);
  CHECK(noAttr * 100 <= live.soundings.size());
  CHECK(live.sources.size() == 2 && live.sources[0].pings == rc.pingEchoes && live.sources[1].pings == rc.pingSide);

  return ReplayEqualsLive(base, sess, "direct_rejeu", live);
}

// ---------------------------------------------------------------- 5. essai croisé avec HydroSim (en local)
// Le service reçoit les vrais flux de HydroSim pendant un enregistrement : NMEA 0183 en UDP `nmeaPort`, Ping 1D en
// UDP 9090, Omniscan 450 en TCP 51200 (HydroBridge client du serveur de HydroSim). tools/croise_t19d.py attend la
// connexion de l'Omniscan, diffuse le levé en temps réel puis écrit `<dossier>/FIN` (dossier de résultats de
// HydroSim : vérité, octets émis). Sondes, attributs, mosaïque et échogramme en direct jugés comme en 2 et 3 ; puis
// rejeu du brut = direct.
int TestCross(const fs::path& base, const fs::path& crossDir, int nmeaPort) {
  std::vector<io::ConnectionConfig> cfg(3);
  cfg[0].name = "gnss";
  cfg[0].kind = io::ConnectionKind::Udp;
  cfg[0].format = io::ConnectionFormat::Nmea0183;
  cfg[0].port = nmeaPort;
  cfg[1].name = "ping1d";
  cfg[1].kind = io::ConnectionKind::Udp;
  cfg[1].format = io::ConnectionFormat::Ping1d;
  cfg[1].port = 9090;
  cfg[2].name = "omniscan";
  cfg[2].kind = io::ConnectionKind::Tcp;
  cfg[2].format = io::ConnectionFormat::Omniscan450;
  cfg[2].port = 51200;
  for (auto& c : cfg) {
    c.address = "127.0.0.1";
    c.retryNs = 300000000;
    c.silenceNs = 60LL * 1000000000LL;
  }
  std::error_code ec;
  fs::remove(crossDir / "FIN", ec);
  const fs::path sess = base / "croise";
  fs::create_directories(sess);
  service::ServiceOptions so;
  so.raw.dir = sess.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T19D-CROISE";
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
  CHECK(WaitFor([&] { return col.cl.view().hasStatus; }, 10000));
  std::printf("Essai croisé : HydroBridge écoute NMEA UDP %d, Ping 1D UDP 9090 et se connecte à l'Omniscan TCP "
              "127.0.0.1:51200 ; lancer tools/croise_t19d.py --sortie %s\n", nmeaPort, crossDir.u8string().c_str());
  std::fflush(stdout);
  // fin du levé : FIN écrit par l'outil (au plus 3 h)
  const auto w0 = std::chrono::steady_clock::now();
  auto shown = w0;
  while (!fs::exists(crossDir / "FIN")) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const auto now = std::chrono::steady_clock::now();
    CHECK(now - w0 < std::chrono::hours(3));
    if (now - shown >= std::chrono::seconds(60)) {
      shown = now;
      const process::RecipeCounters rc = svc.recipeCounters();
      std::printf("  %4.0f s : %llu pings du Ping 1D (%llu sans fond), %llu pings de l'Omniscan, %zu sondes reçues\n",
                  std::chrono::duration<double>(now - w0).count(), (unsigned long long)rc.pingEchoes,
                  (unsigned long long)rc.pingNoBottom, (unsigned long long)rc.pingSide,
                  static_cast<size_t>(col.cl.view().received));
      std::fflush(stdout);
    }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // dernières attentes de navigation
  std::string runDir;
  CHECK(ReadAll(crossDir / "FIN", runDir));
  while (!runDir.empty() && (runDir.back() == '\n' || runDir.back() == '\r')) runDir.pop_back();
  const fs::path run = fs::u8path(runDir);
  std::string ping1d, omni;
  CHECK(ReadAll(run / "ping1d.bin", ping1d) && ReadAll(run / "omniscan450.bin", omni));
  Truth T;
  if (LoadTruth(run / "truth_depth.csv", run / "truth_bottom.csv", run / "truth_sidescan.csv", run / "truth_nav.csv", ping1d, omni, T)) return 1;
  const process::RecipeCounters rc = svc.recipeCounters();
  std::printf("Direct reçu de HydroSim : %llu pings du Ping 1D (%llu avec attributs, %llu sans fond), %llu pings de "
              "l'Omniscan, %llu oubliés\n", (unsigned long long)rc.pingEchoes, (unsigned long long)rc.pingAttributes,
              (unsigned long long)rc.pingNoBottom, (unsigned long long)rc.pingSide,
              (unsigned long long)rc.sonarDropped);
  CHECK(rc.sonarDropped == 0);
  for (const auto& c : svc.connections()) {
    std::printf("  connexion %-8s : %llu octets, %llu messages, %llu sommes fausses, %llu octets perdus, %llu pertes\n",
                c.name.c_str(), (unsigned long long)c.bytes, (unsigned long long)c.sentences,
                (unsigned long long)c.badChecksum, (unsigned long long)c.discardedBytes, (unsigned long long)c.losses);
    CHECK(c.bytes > 0 && c.badChecksum == 0 && c.discardedBytes == 0);
  }
  int r = CheckEchogram(svc, T.depth);
  const std::string productId = service::OpenSonarProductId(svc.session(), "omniscan");
  Served live;
  const auto os = svc.openSonar();
  CHECK(os);
  svc.stopRecording();  // mosaïque finie : dernier envoi `final`
  live.sources = os->sources();
  if (r == 0) r = CheckPingCount(live.sources, T.depth);
  CHECK(WaitFor([&] { return col.finalCount() >= 1; }, 20000));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  col.finish();
  col.cl.copyReceived(0, live.soundings);
  const c2::ClientView v = col.cl.view();
  col.cl.stop();
  svc.stop();
  CHECK(v.lost == 0 && v.refused == 0 && v.tilesLost == 0);
  bool found = false;
  for (const auto& p : v.status.products)
    if (p.id == productId) {
      found = true;
      CHECK(p.hasStretch && p.isFinal && p.simulated && p.kind == "mosaic" && p.log == "omniscan" && p.chan == 5 &&
            p.fkhz == 450);
    }
  CHECK(found);
  if (r == 0) r = CheckSoundings(live.soundings, T.depth, T.echoes, T.hard);
  if (r == 0) r = CheckMosaic(col.got, productId, T.side, T.ref, T.stretch.lo, T.stretch.hi, false);
  if (r == 0) r = ReplayEqualsLive(base, sess, "croise_rejeu", live);
  if (r == 0) std::printf("Essai croisé avec HydroSim réussi\n");
  return r;
}

int Run(const std::vector<std::string>& args) {
  std::string dataDir, dir, crossDir;
  double speed = 0, direct = 20;
  int nmeaPort = 10115;
  bool keep = false;
  for (const auto& a : args) keep = keep || a == "--garder";
  for (size_t i = 1; i + 1 < args.size(); ++i) {
    if (args[i] == "--data") dataDir = args[i + 1];
    else if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--vitesse") speed = std::strtod(args[i + 1].c_str(), nullptr);
    else if (args[i] == "--direct") direct = std::strtod(args[i + 1].c_str(), nullptr);
    else if (args[i] == "--croise") crossDir = args[i + 1];
    else if (args[i] == "--nmea") nmeaPort = std::atoi(args[i + 1].c_str());
  }
  if ((dataDir.empty() && crossDir.empty()) || dir.empty()) {
    std::printf("usage : test_open_sonar --data <t19d> --dir <d> [--vitesse <x>] [--direct <s>] [--garder]\n"
                "        test_open_sonar --croise <sortie de croise_t19d.py> --dir <d> [--nmea <port>] [--garder]\n");
    return 2;
  }
  if (!(speed > 0)) speed = 10;
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path data = fs::u8path(dataDir), base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  if (!crossDir.empty()) {
    fs::create_directories(fs::u8path(crossDir));
    const int r = TestCross(base, fs::u8path(crossDir), nmeaPort);
    if (r == 0 && !keep) fs::remove_all(base, ec);
    else std::printf("Gardés : %s\n", base.u8string().c_str());
    return r;
  }

  std::vector<Write> idx;
  std::map<std::string, std::string> files;
  CHECK(LoadIndex(data / "index_t19d.tsv", idx));
  CHECK(ReadAll(data / "simule_nmea_t19d.nmea", files["nmea0183_udp"]));
  CHECK(ReadAll(data / "simule_ping1d_t19d.bin", files["ping1d_udp"]));
  CHECK(ReadAll(data / "simule_omniscan450_t19d.bin", files["omniscan_tcp"]));
  Truth T;
  if (LoadTruth(data / "truth_depth_t19d.csv", data / "truth_bottom_t19d.csv", data / "truth_sidescan_t19d.csv", data / "truth_nav_t19d.csv",
                files["ping1d_udp"], files["omniscan_tcp"], T))
    return 1;
  const Csv &depth = T.depth, &side = T.side;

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
  const auto os = svc.openSonar();
  CHECK(os);
  svc.stopRecording();  // mosaïque finie : dernier envoi `final`
  if (r == 0) r = CheckPingCount(os->sources(), depth);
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
  for (const auto& p : v.status.products)
    if (p.id == productId) {
      found = true;
      CHECK(p.hasStretch);  // étirement d'affichage des niveaux (pas celui qui fait les niveaux des tuiles)
      CHECK(p.isFinal && p.simulated && p.kind == "mosaic" && p.log == "omniscan" && p.chan == 5 && p.fkhz == 450);
    }
  CHECK(found);
  if (r == 0) r = CheckSoundings(sd, depth, T.echoes, T.hard);
  if (r == 0) r = CheckMosaic(col.got, productId, side, T.ref, T.stretch.lo, T.stretch.hi);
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
