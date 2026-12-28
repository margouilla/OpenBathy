// OpenBathy - HydroBridge : essais de la ligne de commande (info, rejeu, export CSV ; consigne T06)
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

// test_cli --dir <dossier> --capture <hydrosim_nmea0183.tsv> --expected-csv <export_attendu.csv> --fixture <dossier>
//          [--regenerate]
// 1. Export d'un journal fabriqué (champs absents, rejetées, deux flux entremêlés, sonde simulée) : CSV identique
//    octet pour octet à tests/hydrobridge/data/export_attendu.csv (relu aussi par l'essai de BathyView) ; nom imposé
//    …_SIMULATION.csv ; fichier existant refusé sauf --remplacer ; --rejetees.
// 2. Session enregistrée par le service à partir de la capture HydroSim (données SIMULÉES, jamais DATAtest) rejouée
//    en UDP (×10), avec une immersion de sondeur dans le registre ; puis :
//    - rejeu hors ligne : mêmes sondes que le journal du direct, au bit « rejeu » près ; sortie existante refusée
//      sauf --remplacer ;
//    - info (texte, --json), brut coupé (arrêt brutal : lu, « coupé »), brut abîmé (refusé) ;
//    - export du dossier de session : nom en _SIMULATION, copié dans --fixture pour tools/check_csv.py ;
//    - rejeu servi (×20) : client C2 (état `replay`, mêmes sondes que le rejeu hors ligne), navigation renvoyée en
//      UDP vers une socket d'essai.
// 3. NMEA 2000 par passerelle (T09, --capture-t09) : pour chaque passerelle de la capture (YD RAW, Actisense ASCII,
//    NGT-1), session enregistrée par le service (connexion « n2k » en UDP au format de la passerelle, sondeur 0183 à
//    côté, ×20) ; rejeu hors ligne = direct (recette 0.3, deux flux : PGN 128267 et DPT) ; info : encodage, messages,
//    appareils vus.
// 4. Qualité GNSS et estime (T11, --capture-t11) : capture T11 (HS75 en N2K YD RAW, Garmin en NMEA 0183, défauts
//    GNSS) rejouée en UDP (×20) avec dr_max_s = 12 dans le registre ; rejeu hors ligne = direct (drapeau estime
//    compris), dr_max_s relu dans le brut (recette du journal rejoué = recette du direct).
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/Config.h"
#include "app/Lang.h"
#include "cli/Cli.h"
#include "service/Journal.h"
#include "decode/Nmea2000.h"
#include "service/Service.h"

#include "bathycore/c2/Client.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif
#if defined(__linux__)
#include <linux/can.h>
#include <net/if.h>
#include <sys/ioctl.h>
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
namespace model = bathycore::model;
using bathycore::util::Json;
using namespace hb;

namespace {

#if defined(_WIN32)
using Sock = SOCKET;
const Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
const Sock kNoSock = -1;
void CloseSock(Sock s) { ::close(s); }
#endif

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
bool WaitFor(const std::function<bool()>& f, int ms = 10000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    SleepMs(10);
  }
  return f();
}

bool ReadText(const fs::path& p, std::string& out) { return bathycore::util::ReadWholeFile(p.u8string(), out); }

// Ligne de commande dans le processus : sorties gardées
struct Cli {
  std::vector<std::string> out, err;
  std::atomic<bool> stop{false};
  int servePort = -1;
  std::function<void(int)> onServing;
  int run(std::vector<std::string> a) {
    out.clear();
    err.clear();
    a.insert(a.begin(), "hydrobridge");
    if (std::find(a.begin(), a.end(), "--langue") == a.end() && std::find(a.begin(), a.end(), "--language") == a.end()) {
      a.push_back("--langue");
      a.push_back("fr");
    }
    cli::CliContext c;
    std::mutex m;
    c.out = [&](const std::string& l) {
      std::lock_guard<std::mutex> lk(m);
      out.push_back(l);
    };
    c.err = [&](const std::string& l) {
      std::lock_guard<std::mutex> lk(m);
      err.push_back(l);
    };
    c.stop = &stop;
    c.hbVersion = "0.0.0-essai";
    c.servePort = servePort;
    c.onServing = onServing;
    return cli::RunCli(a, c);
  }
  bool said(const std::string& s) const {
    for (const auto& l : out)
      if (l.find(s) != std::string::npos) return true;
    return false;
  }
  bool complained(const std::string& s) const {
    for (const auto& l : err)
      if (l.find(s) != std::string::npos) return true;
    return false;
  }
  void dump() const {
    for (const auto& l : out) std::printf("  | %s\n", l.c_str());
    for (const auto& l : err) std::printf("  ! %s\n", l.c_str());
  }
};

// ---------------------------------------------------------------- 1. export d'un journal fabriqué
int TestFixedExport(const fs::path& base, const std::string& expectedCsv, bool regenerate, const fs::path& fixture) {
  const fs::path dir = base / "fixe";
  fs::create_directories(dir);
  model::HbjHeader h;
  h.fieldMask = model::mask::kAll;
  h.simulated = false;
  bathycore::util::Uuid u;
  CHECK(bathycore::util::Uuid::Parse("5e1f0c2a-0000-4000-8000-00000000c5f0", u));
  h.session = u.bytes;
  h.json = R"({"recipe":"essai","datum":null,"streams":[{"id":1,"sensor":"Sondeur SD"},{"id":2,"sensor":"Sondeur II"}]})";
  const int64_t t0 = 1795687200000000LL;  // 2026-11-26 10:00:00 UTC
  std::vector<model::Sounding> v;
  auto add = [&](int64_t dt, double lat, double lon, float z, model::SoundingState st, uint16_t stream) {
    model::Sounding s;
    s.t_us = t0 + dt;
    s.lat = lat;
    s.lon = lon;
    s.z = z;
    s.state = st;
    s.stream = stream;
    s.fix = 1;  // bit « fix » du masque : un code est obligatoire (G4)
    v.push_back(s);
    return &v.back();
  };
  // flux 1 et 2 entremêlés (ordre G5 par flux seulement) ; écrits flux par flux pour que le tri compte
  model::Sounding* rtk = add(0, 48.380119, -4.4922955, 15.99f, model::SoundingState::Valid, 1);
  rtk->fix = 4;
  rtk->thu = 0.0685f;  // colonne thu_m (A-VALIDER Q40 b)
  add(500000, 48.38012345, -4.49228765, 16.11f, model::SoundingState::Doubtful, 1)->deadReckoning = true;
  add(1000000, 48.3801301, -4.4922801, 0.5f, model::SoundingState::Rejected, 1);
  add(1500250, -33.8, 151.2, 123.456f, model::SoundingState::Interpolated, 1)->tvu = 0.25f;
  model::Sounding* x = add(250000, 48.380121, -4.492291, 16.0f, model::SoundingState::Valid, 2);
  x->bi = -23.5f;
  x->e1 = 0.125f;
  x->e2 = 1234.5f;
  x->f_khz = 200;
  x->chan = 0;
  x->fix = 2;
  add(1000000, 48.380131, -4.492281, 16.2f, model::SoundingState::Valid, 2)->simulated = true;  // même instant
  const std::string hbj = (dir / "2026-11-27_1000_5e1f0c2a.hbj").u8string();
  {
    model::HbjWriter w;
    std::string e;
    CHECK(w.create(hbj, h, e));
    CHECK(w.append(v.data(), 4, e) && w.append(v.data() + 4, 2, e) && w.close(e));
  }
  if (!fixture.empty()) fs::copy_file(hbj, fixture / "fixe.hbj");
  Cli c;
  CHECK(c.run({"export", hbj}) == 0);
  const fs::path csv = dir / "2026-11-27_1000_5e1f0c2a_SIMULATION.csv";  // une sonde simulée : nom imposé
  CHECK(fs::exists(csv));
  CHECK(c.said("5 sondes écrites") && c.said("1 sondes rejetées laissées de côté") && c.said("SIMULATION"));
  std::string got, want;
  CHECK(ReadText(csv, got));
  if (regenerate) {
    std::string e;
    CHECK(bathycore::util::WriteFileReplace(expectedCsv, got, e));
    std::printf("CSV attendu réécrit : %s\n", expectedCsv.c_str());
  }
  CHECK(ReadText(fs::u8path(expectedCsv), want));
  if (got != want) {
    std::printf("CSV différent de %s :\n%s\n", expectedCsv.c_str(), got.c_str());
    return 1;
  }
  // fichier existant : refusé sans --remplacer ; avec --rejetees : 6 lignes
  CHECK(c.run({"export", hbj}) == 1 && c.complained("existe déjà"));
  CHECK(c.run({"export", hbj, "--remplacer", "--rejetees"}) == 0 && c.said("6 sondes écrites"));
  // --sortie : _SIMULATION ajouté ; nom anglais des options
  const fs::path other = dir / "sortie.txt";
  CHECK(c.run({"export", dir.u8string(), "--output", other.u8string()}) == 0);
  CHECK(fs::exists(dir / "sortie_SIMULATION.txt") && !fs::exists(other));
  CHECK(bathycore::util::SimulationName("a/b_SIMULATION.csv") == "a/b_SIMULATION.csv");
  CHECK(bathycore::util::SimulationName("b") == "b_SIMULATION");
  // usage : option inconnue, chemin absent
  CHECK(c.run({"export", hbj, "--nimporte"}) == 2 && c.complained("option inconnue"));
  CHECK(c.run({"export"}) == 2);
  CHECK(c.run({"export", (dir / "absent.hbj").u8string()}) == 1);
  // info du journal
  CHECK(c.run({"info", hbj}) == 0 && c.said("sondes : 6 (valides 3, douteuses 1, rejetées 1, interpolées 1)"));
  CHECK(c.run({"info", hbj, "--json"}) == 0 && c.out.size() == 1);
  Json j;
  std::string e;
  CHECK(Json::Parse(c.out[0], j, e) && j.isArray() && j[size_t(0)]["kind"].str() == "journal");
  CHECK(j[size_t(0)]["soundings"].integer() == 6 && j[size_t(0)]["streams"].size() == 2);
  // aide, langue anglaise
  CHECK(c.run({"--aide"}) == 0 && c.said("rejeu"));
  CHECK(c.run({"--help", "--language", "en"}) == 0 && c.said("replay") && !c.said("rejeu "));
  CHECK(c.run({"replay", "--help", "--language", "en"}) == 0 && c.said("--output"));
  app::SetLanguage(app::Language::Fr);
  std::printf("export d'un journal fabriqué : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. session enregistrée par le service
struct Line {
  double t = 0;
  std::string output, bytes;
  bool checksumOk = false;  // colonne « somme » de la capture (lue par HydroSim, indépendamment de HydroBridge)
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
    l.checksumOk = c[2] == "1";
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

// registre de T04 : immersion du sondeur « sonde/SD »
const char* const kRegistryT04 =
    R"({"format":"hydrobridge-config/1","sounders":[{"key":"sonde/SD","transducer_depth_m":0.4}]})";

// Enregistre une session (dossier `dir`) : capture rejouée en UDP au rythme ×`speed` ; `registry` : configuration
// enregistrée dans le brut, d'où la recette est tirée comme par le service (RegistryConfig, RecipeFromConfig)
int RecordSession(const fs::path& dir, const std::vector<Line>& capture, double speed, std::string& session,
                  const std::string& registry = kRegistryT04) {
  fs::create_directories(dir);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "t04ref00";
  so.raw.hostId = "0d1e2f3a-0000-4000-8000-00000000abcd";
  so.raw.registryJson = registry;
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig);
  so.recipe = app::RecipeFromConfig(rc);
  io::ConnectionConfig g;
  g.name = "gnss";
  g.kind = io::ConnectionKind::Udp;
  g.address = "127.0.0.1";
  g.port = 0;
  g.retryNs = 500000000;
  io::ConnectionConfig sd = g;
  sd.name = "sonde";
  so.connections = {g, sd};
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  int gPort = 0, sPort = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections()) {
      if (c.name == "gnss") gPort = c.localPort;
      if (c.name == "sonde") sPort = c.localPort;
    }
    return gPort > 0 && sPort > 0;
  }));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in toG = Loopback(gPort), toS = Loopback(sPort);
  const int64_t t0 = MonoNs() + 200000000;
  for (const Line& l : capture) {
    const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / speed);
    const int64_t wait = at - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    const sockaddr_in& to = l.output == "gnss0183" ? toG : toS;
    sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
           sizeof to);
  }
  CloseSock(udp);
  SleepMs(500);
  session = svc.session();
  CHECK(svc.stop());
  return 0;
}

bool SameSounding(const model::Sounding& a, const model::Sounding& b) {
  return a.t_us == b.t_us && a.lat == b.lat && a.lon == b.lon && a.z == b.z && a.state == b.state &&
         a.simulated == b.simulated && a.deadReckoning == b.deadReckoning && a.stream == b.stream && a.fix == b.fix &&
         (a.thu == b.thu || (std::isnan(a.thu) && std::isnan(b.thu))) &&  // thu : recette 0.7
         (a.tvu == b.tvu || (std::isnan(a.tvu) && std::isnan(b.tvu)));    // tvu : recette 0.9
}

// Champs qui diffèrent entre une sonde du direct et celle du rejeu (diagnostic des échecs intermittents de la CI)
void PrintDiff(size_t i, const model::Sounding& a, const model::Sounding& b) {
  std::string d;
  char x[160];
  const auto add = [&](const char* name, double va, double vb, const char* fmt) {
    if (va == vb || (std::isnan(va) && std::isnan(vb))) return;
    std::snprintf(x, sizeof x, fmt, name, va, vb);
    d += x;
  };
  add("t_us", static_cast<double>(a.t_us), static_cast<double>(b.t_us), " %s %.0f/%.0f");
  add("lat", a.lat, b.lat, " %s %.9f/%.9f");
  add("lon", a.lon, b.lon, " %s %.9f/%.9f");
  add("z", a.z, b.z, " %s %.4f/%.4f");
  add("état", static_cast<double>(a.state), static_cast<double>(b.state), " %s %.0f/%.0f");
  add("simulé", a.simulated ? 1 : 0, b.simulated ? 1 : 0, " %s %.0f/%.0f");
  add("estime", a.deadReckoning ? 1 : 0, b.deadReckoning ? 1 : 0, " %s %.0f/%.0f");
  add("flux", static_cast<double>(a.stream), static_cast<double>(b.stream), " %s %.0f/%.0f");
  add("fix", static_cast<double>(a.fix), static_cast<double>(b.fix), " %s %.0f/%.0f");
  add("thu", a.thu, b.thu, " %s %.4f/%.4f");
  add("tvu", a.tvu, b.tvu, " %s %.4f/%.4f");
  std::printf("sonde %zu (direct/rejeu) :%s\n", i, d.c_str());
}

std::vector<std::string> Glob(const fs::path& dir, const std::string& ext) {
  std::vector<std::string> v;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string n = it->path().filename().u8string();
    if (n.size() > ext.size() && n.compare(n.size() - ext.size(), ext.size(), ext) == 0) v.push_back(it->path().u8string());
  }
  std::sort(v.begin(), v.end());
  return v;
}

int TestSession(const fs::path& base, const std::vector<Line>& capture, const fs::path& fixture) {
  const fs::path dir = base / "session";
  std::string session;
  const int64_t t0 = MonoNs();
  if (RecordSession(dir, capture, 10.0, session)) return 1;
  std::printf("session enregistrée (×10) en %.1f s : %s\n", double(MonoNs() - t0) * 1e-9, session.c_str());
  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(a.size() > 300);

  Cli c;
  // ---- rejeu hors ligne : mêmes sondes, bit « rejeu » mis
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(fs::path(rj[0]).filename() == fs::path(live[0]).filename());  // même nom (heure de début de session)
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].session == session && hb[0].header.simulated && hb[0].recipe == ha[0].recipe);
  if (a.size() != b.size()) {
    std::printf("rejeu : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].replay || !b[i].replay) return std::printf("bit rejeu faux (sonde %zu)\n", i), 1;
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  }
  CHECK(diff == 0);
  // immersion du registre appliquée (0,4 m et non le décalage DPT de 0,6 m)
  // (première DPT de la capture : 15,59 m sous le transducteur → 15,99 m)
  CHECK(std::any_of(b.begin(), b.end(), [](const model::Sounding& x) { return std::fabs(x.z - 15.99f) < 1e-4f; }));
  CHECK(c.said("phrases relues") && c.said("SIMULATION"));
  CHECK(c.run({"rejeu", dir.u8string()}) == 1 && c.complained("existe déjà"));
  CHECK(c.run({"replay", dir.u8string(), "--replace"}) == 0);
  CHECK(Glob(dir / "rejeu", ".hbj").size() == 1);
  CHECK(c.run({"rejeu", dir.u8string(), "--vitesse", "2"}) == 2);
  std::printf("rejeu hors ligne : %zu sondes identiques au direct : OK\n", a.size());

  // ---- info
  const auto raws = Glob(dir, ".hbr.mcap");
  CHECK(raws.size() == 1);
  CHECK(c.run({"info", dir.u8string()}) == 0);
  CHECK(c.said("brut : session " + session) && c.said("SIMULATION") && c.said("gnss (UDP:127.0.0.1:0)"));
  CHECK(c.said("immersion du sondeur sonde/SD : 0.40 m") && c.said("complet") && c.said("début de session"));
  CHECK(c.said("journal de sondes") && c.said("rejeu : "));
  CHECK(c.run({"info", raws[0], "--json"}) == 0 && c.out.size() == 1);
  Json j;
  CHECK(Json::Parse(c.out[0], j, e) && j.size() == 1 && j[size_t(0)]["kind"].str() == "raw");
  CHECK(j[size_t(0)]["connections"].size() == 2 && j[size_t(0)]["simulated"].boolean());
  CHECK(j[size_t(0)]["connections"][size_t(0)]["messages"].integer() > 100);
  // brut coupé (arrêt brutal) : lu, signalé ; brut abîmé : refusé
  std::string raw;
  CHECK(ReadText(raws[0], raw));
  const fs::path cut = base / "coupe", bad = base / "abime";
  fs::create_directories(cut);
  fs::create_directories(bad);
  {
    std::string e2;
    CHECK(bathycore::util::WriteFileReplace((cut / fs::path(raws[0]).filename()).u8string(),
                                            raw.substr(0, raw.size() * 2 / 3), e2));
    // octet d'une phrase enregistrée (dans un bloc, protégé par sa somme de contrôle) ; un octet pris au hasard peut
    // tomber dans un index de messages hors bloc, que la lecture n'utilise pas
    std::string flipped = raw;
    const size_t at = flipped.find("$SDDPT", flipped.size() / 2);
    CHECK(at != std::string::npos);
    flipped[at + 3] = static_cast<char>(flipped[at + 3] ^ 0x5A);
    CHECK(bathycore::util::WriteFileReplace((bad / fs::path(raws[0]).filename()).u8string(), flipped, e2));
  }
  CHECK(c.run({"info", cut.u8string()}) == 0 && c.said("coupé (arrêt brutal)"));
  // les messages d'avant la coupure sont lus (ils étaient tous perdus à la lecture), et se rejouent
  CHECK(c.run({"info", (cut / fs::path(raws[0]).filename()).u8string(), "--json"}) == 0);
  CHECK(Json::Parse(c.out[0], j, e) && j[size_t(0)]["connections"][size_t(0)]["messages"].integer() > 50);
  CHECK(c.run({"rejeu", cut.u8string()}) == 0);
  CHECK(c.run({"info", bad.u8string()}) == 1 && c.complained("brut illisible"));
  CHECK(c.run({"rejeu", bad.u8string()}) == 1);
  std::printf("info (brut complet, coupé, abîmé ; journaux) : OK\n");

  // ---- export du dossier de session : nom en _SIMULATION ; copié pour tools/check_csv.py
  CHECK(c.run({"export", dir.u8string()}) == 0);
  const auto csvs = Glob(dir, "_SIMULATION.csv");
  CHECK(csvs.size() == 1);
  if (!fixture.empty()) {
    fs::copy_file(live[0], fixture / "direct.hbj");
    fs::copy_file(csvs[0], fixture / "direct_SIMULATION.csv");
  }
  std::printf("export du dossier de session : OK\n");

  // ---- rejeu servi (×20) : client C2, navigation renvoyée vers une socket d'essai
  Sock rx = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(rx != kNoSock);
  sockaddr_in any = Loopback(0);
  CHECK(bind(rx, reinterpret_cast<const sockaddr*>(&any), sizeof any) == 0);
  // tampon de réception agrandi : le rejeu ×20 envoie en rafales, le tampon par défaut de macOS en perd quelques-uns
  int rcvbuf = 1 << 20;
  setsockopt(rx, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcvbuf), sizeof rcvbuf);
  socklen_t alen = sizeof any;
  CHECK(getsockname(rx, reinterpret_cast<sockaddr*>(&any), &alen) == 0);
  const int fwdPort = ntohs(any.sin_port);
#if defined(_WIN32)
  DWORD tv = 200;
  setsockopt(rx, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof tv);
#else
  timeval tv{0, 200000};
  setsockopt(rx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
  std::atomic<bool> rxStop{false};
  std::atomic<uint64_t> datagrams{0};
  std::thread rxTh([&] {
    char buf[2048];
    while (!rxStop) {
      if (recv(rx, buf, sizeof buf, 0) > 0) ++datagrams;
    }
  });
  app::AppConfig cfg = app::DefaultConfig((base / "donnees").u8string(), "fr");
  cfg.forward.port = fwdPort;
  {
    std::string e2;
    CHECK(bathycore::util::WriteFileReplace((base / "hydrobridge.json").u8string(), app::ConfigToJson(cfg, true), e2));
  }
  Cli s;
  s.servePort = 0;
  c2::Client client;
  std::atomic<int> port{0};
  s.onServing = [&](int p) { port = p; };
  int rc = -1;
  std::thread th([&] {
    rc = s.run({"rejeu", dir.u8string(), "--servir", "--vitesse", "20", "--config",
                (base / "hydrobridge.json").u8string()});
  });
  bool sawReplay = false;
  CHECK(WaitFor([&] { return port.load() > 0 || rc >= 0; }));
  if (port.load() > 0) {
    c2::ClientOptions o;
    o.host = "127.0.0.1";
    o.port = port.load();
    o.version = "essai";
    o.clientId = "aaaaaaaa-0000-4000-8000-000000000000";
    o.retryMs = 300;
    client.start(o);
    WaitFor(
        [&] {
          const auto v = client.view();
          if (v.hasStatus && v.status.state == "replay") sawReplay = true;
          return v.sessionEnded || rc >= 0;
        },
        60000);
  }
  th.join();
  rxStop = true;
  rxTh.join();
  CloseSock(rx);
  if (rc != 0) s.dump();
  CHECK(rc == 0 && sawReplay);
  CHECK(WaitFor([&] { return client.view().sessionEnded; }, 5000));
  std::vector<c2::LiveSounding> ls;
  client.copy(0, 0, ls);
  client.stop();
  std::sort(ls.begin(), ls.end(), [](const c2::LiveSounding& x, const c2::LiveSounding& y) {
    return x.t_us != y.t_us ? x.t_us < y.t_us : x.stream < y.stream;
  });
  if (ls.size() != b.size()) {
    std::printf("rejeu servi : %zu sondes reçues, rejeu hors ligne : %zu\n", ls.size(), b.size());
    s.dump();
    return 1;
  }
  size_t sdiff = 0;
  for (size_t i = 0; i < ls.size(); ++i) {
    const auto& x = ls[i];
    const auto& y = b[i];
    // positions des messages C2 au 1e-7 ° près (contrat § 4.3)
    const bool same = x.t_us == y.t_us && std::fabs(x.lat - y.lat) <= 1.5e-7 && std::fabs(x.lon - y.lon) <= 1.5e-7 &&
                      std::fabs(x.z - y.z) <= 1e-3f && x.state() == int(y.state) && x.simulated() == y.simulated &&
                      x.deadReckoning() == y.deadReckoning && x.stream == y.stream && x.fix == y.fix;
    if (!same && sdiff++ < 5)
      std::printf("servi %zu : t=%lld %.9f %.9f z=%.3f état %d sim %d dr %d fix %d flux %d ; hors ligne : %.9f %.9f "
                  "z=%.3f état %d sim %d dr %d fix %d flux %d\n",
                  i, static_cast<long long>(x.t_us), x.lat, x.lon, x.z, x.state(), int(x.simulated()),
                  int(x.deadReckoning()), x.fix, x.stream, y.lat, y.lon, y.z, int(y.state), int(y.simulated),
                  int(y.deadReckoning), y.fix, y.stream);
  }
  CHECK(sdiff == 0);
  CHECK(s.said("rejeu servi terminé"));
  // navigation : HydroBridge renvoie exactement les phrases à somme juste de la capture (renvoi par défaut : sommes
  // fausses écartées, $PHBSIM renvoyées) ; la livraison UDP relève du système : réception contrôlée à 90 % près
  // (bon port, aucun doublon)
  uint64_t sentences = 0;
  for (const auto& l : capture) sentences += !l.bytes.empty() && l.checksumOk ? 1 : 0;
  std::printf("rejeu servi : %zu sondes, %llu phrases à renvoyer, %llu reçues par la socket d'essai\n", ls.size(),
              static_cast<unsigned long long>(sentences), static_cast<unsigned long long>(datagrams.load()));
  if (!s.said(", " + std::to_string(sentences) + " phrases renvoyées vers OpenCPN")) {
    s.dump();
    CHECK(false);
  }
  CHECK(datagrams.load() * 100 >= sentences * 90 && datagrams.load() <= sentences);
  std::printf("rejeu servi : OK\n");
  return 0;
}

// Corrections navire (T08) : session enregistrée à partir de la capture T08 (SBG Ellipse-D : HDT, $PASHR sbg ;
// données SIMULÉES), réglages du navire dans le registre ; rejeu = direct au bit « rejeu » près (réglages relus
// dans registry.json), recette 0.2 ; info montre le navire enregistré.
int TestVesselSession(const fs::path& base, const std::vector<Line>& capture) {
  const fs::path dir = base / "session_t08";
  const std::string registry =
      R"({"format":"hydrobridge-config/1","connections":[{"name":"gnss","port":10110,"pashr":"sbg"},)"
      R"({"name":"sonde","port":10112}],)"
      R"("sounders":[{"key":"sonde/SD","transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8]}]})";
  std::string session;
  if (RecordSession(dir, capture, 10.0, session, registry)) return 1;
  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(a.size() > 80);
  CHECK(ha[0].recipe.compare(0, 12, "direct-0.12-") == 0);
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  // En direct, chaque connexion a son fil : au tout début, une sonde peut être reçue avant la première mesure de
  // cap ou d'assiette (terme non appliqué, voulu) ; quelques-unes au plus. Comparaison exacte au calcul
  // indépendant : hydrobridge_recette_t08 (sans aléa de temps).
  const auto count = [&](const std::string& what) {
    for (const auto& l : c.out)
      if (l.find(what) != std::string::npos) return std::atoi(l.c_str());
    return 0;
  };
  CHECK(count("sondes sans cap") <= 5 && count("sondes sans assiette") <= 5 && !c.said("sans variante"));
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].recipe == ha[0].recipe);
  if (a.size() != b.size()) {
    std::printf("rejeu T08 : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0, corrected = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
    // z corrigé : plus seulement la DPT (2 décimales) + 0,6 m
    const double cm = double(a[i].z) * 100.0;
    if (std::fabs(cm - std::round(cm)) > 0.05) ++corrected;
  }
  CHECK(diff == 0);
  CHECK(corrected > a.size() / 2);
  CHECK(c.run({"info", dir.u8string()}) == 0);
  CHECK(c.said("position du sondeur sonde/SD par rapport au GNSS : avant 1.00 m, tribord 0.30 m, dessous 3.80 m"));
  CHECK(c.said("cap : automatique ; assiette : automatique ; pilonnement : automatique"));
  CHECK(c.said("variante de $PASHR de gnss : sbg"));
  CHECK(c.run({"info", dir.u8string(), "--json"}) == 0);
  std::printf("corrections navire : rejeu de %zu sondes identique au direct (recette 0.2) : OK\n", a.size());

  // --pashr (A-VALIDER Q35 a) : variante enregistrée redonnée ⇒ mêmes sondes, même recette ; variante opposée
  // (novatel : pilonnement vers le haut) ⇒ mêmes positions, z changé de deux fois le pilonnement, autre recette
  const fs::path same = base / "rejeu_sbg", other = base / "rejeu_novatel";
  CHECK(c.run({"rejeu", dir.u8string(), "--sortie", same.u8string(), "--pashr", "gnss=sbg"}) == 0);
  CHECK(c.said("variante de $PASHR de gnss pour ce rejeu : sbg (enregistrée : sbg)"));
  std::vector<model::Sounding> s1, s2;
  std::vector<service::JournalFile> h1, h2;
  CHECK(service::ReadSoundings(Glob(same, ".hbj"), s1, h1, e) && s1.size() == b.size() && h1[0].recipe == hb[0].recipe);
  for (size_t i = 0; i < b.size(); ++i) CHECK(SameSounding(s1[i], b[i]));
  CHECK(c.run({"replay", dir.u8string(), "--output", other.u8string(), "--pashr", "gnss=novatel"}) == 0);
  CHECK(service::ReadSoundings(Glob(other, ".hbj"), s2, h2, e) && s2.size() == b.size());
  CHECK(h2[0].recipe != hb[0].recipe && h2[0].recipe.compare(0, 12, "direct-0.12-") == 0);
  size_t heaveChanged = 0;
  for (size_t i = 0; i < b.size(); ++i) {
    CHECK(s2[i].t_us == b[i].t_us && s2[i].lat == b[i].lat && s2[i].lon == b[i].lon);
    if (std::fabs(s2[i].z - b[i].z) > 0.005f) ++heaveChanged;
  }
  CHECK(heaveChanged > b.size() / 2);
  // refus : forme, variante, connexion
  CHECK(c.run({"rejeu", dir.u8string(), "--sortie", other.u8string(), "--pashr", "gnss"}) == 2 &&
        c.complained("<connexion>=<variante>"));
  CHECK(c.run({"rejeu", dir.u8string(), "--sortie", other.u8string(), "--pashr", "gnss=trimble"}) == 2 &&
        c.complained("variante inconnue : trimble"));
  CHECK(c.run({"rejeu", dir.u8string(), "--sortie", other.u8string(), "--pashr", "centrale=sbg"}) == 2 &&
        c.complained("connexion absente du brut : centrale (connexions : gnss, sonde)"));
  std::printf("rejeu --pashr : variante enregistrée = direct, variante opposée : pilonnement changé (%zu sondes) : "
              "OK\n", heaveChanged);
  return 0;
}

// Session NMEA 2000 (T09) : passerelle `gateway` de la capture (yd, ascii, ngt1) en UDP vers la connexion « n2k »,
// sortie sonde0183 vers la connexion du même nom ; YD RAW : une trame par datagramme. `t10` (consigne T10) : capture
// T10 au rythme réel (20 premières secondes : l'heure GNSS doit avancer comme celle du PC), latences réglées,
// horloge du PC de l'enregistreur décalée pour lire « début de la capture + 2,1 s » ; sondes datées à l'heure GNSS,
// rejeu = direct, info : horloge GNSS, ordinateur ≈ +1,85 s (2,1 s − décalage de l'horloge du HS75, 0,25 s)
int TestN2kSession(const fs::path& base, const std::vector<Line>& capture, const std::string& gateway,
                   bool t10 = false) {
  const fs::path dir = base / ((t10 ? "session_t10_" : "session_n2k_") + gateway);
  fs::create_directories(dir);
  const std::map<std::string, std::string> formats = {
      {"yd", "yd_raw"}, {"ascii", "actisense_n2k_ascii"}, {"ngt1", "actisense_ngt1"}};
  const std::string lat = t10 ? R"(,"latency_s":0.2)" : "";
  const std::string registry =
      R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":")" + formats.at(gateway) +
      (t10 ? R"(","latency_s":0.05)" : R"(")") +
      R"(},{"name":"sonde0183","port":10112}],"sounders":[{"key":"n2k/35","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8])" + lat + R"(},{"key":"sonde0183/SD","transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8])" +
      lat + "}]}";
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig && rc.connections.size() == 2);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = t10 ? "T10" : "T09";
  so.raw.registryJson = registry;
  so.recipe = app::RecipeFromConfig(rc);
  if (t10) CHECK(so.recipe.connectionLatencyNs.at("n2k") == 50000000 && so.recipe.sounderLatencyNs.size() == 2);
  const double speed = t10 ? 1.0 : 20.0;
  const int64_t t0 = MonoNs() + 400000000;  // envoi de la première ligne
  constexpr int64_t kCaptureStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z
  if (t10) {
    const int64_t sysNow = std::chrono::duration_cast<std::chrono::nanoseconds>(
                               std::chrono::system_clock::now().time_since_epoch()).count();
    so.raw.systemOffsetNsForTests = kCaptureStartNs + 2100000000LL - (sysNow + (t0 - MonoNs()));
  }
  for (auto c : rc.connections) {
    c.kind = io::ConnectionKind::Udp;
    c.address = "127.0.0.1";
    c.port = 0;
    c.retryNs = 500000000;
    so.connections.push_back(c);
  }
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  int nPort = 0, sPort = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections()) {
      if (c.name == "n2k") nPort = c.localPort;
      if (c.name == "sonde0183") sPort = c.localPort;
    }
    return nPort > 0 && sPort > 0;
  }));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in toN = Loopback(nPort), toS = Loopback(sPort);
  const auto send = [&](const sockaddr_in& to, const char* d, size_t n) {
    sendto(udp, d, static_cast<int>(n), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
  };
  for (const Line& l : capture) {
    if (l.output != gateway && l.output != "sonde0183") continue;
    if (t10 && l.t >= 20.0) break;
    const int64_t wait = t0 + static_cast<int64_t>(l.t * 1e9 / speed) - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    if (l.output == "sonde0183") {
      send(toS, l.bytes.data(), l.bytes.size());
    } else if (gateway == "yd") {
      for (size_t p = 0; p < l.bytes.size();) {
        const size_t q = l.bytes.find('\n', p) + 1;
        send(toN, l.bytes.data() + p, q - p);
        p = q;
      }
    } else {
      send(toN, l.bytes.data(), l.bytes.size());
    }
  }
  CloseSock(udp);
  SleepMs(500);
  for (const auto& c : svc.connections())
    if (c.name == "n2k") CHECK(c.n2kMessages > (t10 ? 1000u : 5000u) && c.n2kUnreadable == 0 && c.devices.size() == 2);
  const auto nv = svc.recipeNav();
  CHECK(nv.heading.sentence == "PGN 127250" && nv.attitude.sentence == "PGN 127257" &&
        nv.heave.sentence == "PGN 127252" && nv.heading.address == 10);
  CHECK(svc.stop());

  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(ha[0].recipe.compare(0, 12, "direct-0.12-") == 0);
  CHECK(a.size() > (t10 ? 120u : 700u));  // T09 : ≈ 600 sondes PGN 128267 + 240 DPT ; T10 : 20 s
  if (t10) {  // heure GNSS : première mesure à ≈ 0,25 s (horloge du HS75) ; heure du PC : ≥ 2 s
    const int64_t first = std::min_element(a.begin(), a.end(), [](const model::Sounding& x, const model::Sounding& y) {
                            return x.t_us < y.t_us;
                          })->t_us - kCaptureStartNs / 1000;
    std::printf("T10 : première sonde à %+.3f s du début de la capture (heure GNSS)\n", double(first) * 1e-6);
    CHECK(first > -500000 && first < 1000000);
  }
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  CHECK(c.said("NMEA 2000 : ") && c.said(" 0 fast-packets incomplets, 0 illisibles"));
  CHECK(c.said("« Sondeur 35 (PGN 128267, UDP:127.0.0.1:0) »") && c.said("« Sondeur SD (DPT, UDP:127.0.0.1:0) »"));
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].recipe == ha[0].recipe);
  if (a.size() != b.size()) {
    std::printf("rejeu N2K %s : %zu sondes, direct : %zu\n", gateway.c_str(), b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  CHECK(diff == 0);
  CHECK(c.run({"info", dir.u8string()}) == 0);
  const std::string enc = gateway == "yd" ? "n2k-ydraw" : gateway == "ascii" ? "n2k-actisense-ascii" : "n2k-actisense-ngt1";
  CHECK(c.said("NMEA 2000 (" + enc + ") : ") && c.said("appareil 10 : HS75") && c.said("appareil 35 : DST810"));
  CHECK(c.run({"info", dir.u8string(), "--json"}) == 0 && c.said("\"encoding\":\"" + enc + "\""));
  if (t10) {
    CHECK(c.run({"info", dir.u8string()}) == 0);
    CHECK(c.said("  horloge : GNSS (n2k, PGN126992) — ordinateur +1.") || c.said("  horloge : GNSS (n2k, PGN129029) — ordinateur +1."));
    CHECK(c.said("  latences : n2k/35 0.20 s · sonde0183/SD 0.20 s · n2k (navigation) 0.05 s"));
    CHECK(c.run({"info", dir.u8string(), "--json"}) == 0 && c.said("\"reference\":\"gnss\",\"connection\":\"n2k\""));
    CHECK(c.said("\"latency_s\":{\"sounders\":{\"n2k/35\":0.2,\"sonde0183/SD\":0.2},\"connections\":{\"n2k\":0.05}}"));
    CHECK(c.run({"rejeu", dir.u8string(), "--remplacer"}) == 0 && c.said("  horloge : GNSS (n2k, PGN "));
    // --latence (A-VALIDER Q38 b) : latence du sondeur n2k/35 essayée à 0,05 s au lieu de 0,2 s ⇒ ses sondes
    // mesurées 0,15 s plus tard (heure GNSS + 0,15 s), celles de sonde0183/SD inchangées ; recette du journal rejoué
    // = celle des latences essayées ; info montre toujours la latence du brut
    const fs::path l1 = base / ("rejeu_latence_" + gateway), l2 = base / ("rejeu_latence2_" + gateway);
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l1.u8string(), "--latence", "n2k/35=0.05"}) == 0);
    CHECK(c.said("latence du sondeur n2k/35 pour ce rejeu : 0.05 s (enregistrée : 0.20 s)"));
    CHECK(c.said("  latences : n2k/35 0.05 s · sonde0183/SD 0.20 s · n2k (navigation) 0.05 s"));
    std::vector<model::Sounding> l;
    std::vector<service::JournalFile> hl;
    CHECK(service::ReadSoundings(Glob(l1, ".hbj"), l, hl, e) && l.size() == b.size());
    process::RecipeOptions o1 = so.recipe;
    o1.sounderLatencyNs["n2k/35"] = 50000000;
    CHECK(hb[0].recipe == service::DirectRecipeId(so.recipe) && hl[0].recipe == service::DirectRecipeId(o1));
    int n2kStream = -1;
    for (const auto& kv : hl[0].streams)
      if (kv.second.find("Sondeur 35 ") == 0) n2kStream = kv.first;
    CHECK(n2kStream > 0);
    std::map<int, std::vector<int64_t>> tb, tl;  // heures par flux (ordre du journal dans chaque flux)
    for (const auto& x : b) tb[x.stream].push_back(x.t_us);
    for (const auto& x : l) tl[x.stream].push_back(x.t_us);
    CHECK(tb.size() == tl.size());
    size_t later = 0, same0183 = 0, n35 = 0;
    for (const auto& kv : tb) {
      const auto& v = tl[kv.first];
      CHECK(v.size() == kv.second.size());
      for (size_t i = 0; i < v.size(); ++i) {
        if (kv.first == n2kStream) {
          ++n35;
          if (std::llabs(v[i] - kv.second[i] - 150000) <= 1) ++later;
        } else if (v[i] == kv.second[i]) {
          ++same0183;
        }
      }
    }
    std::printf("rejeu --latence n2k/35=0.05 : %zu / %zu sondes N2K 0,15 s plus tard, %zu / %zu NMEA 0183 inchangées\n",
                later, n35, same0183, l.size() - n35);
    CHECK(n35 > 0 && later == n35 && same0183 == l.size() - n35);
    CHECK(c.run({"info", dir.u8string()}) == 0 &&
          c.said("  latences : n2k/35 0.20 s · sonde0183/SD 0.20 s · n2k (navigation) 0.05 s"));
    // connexion (virgule décimale acceptée) et latence remise à 0 : retirée de la recette
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latency", "n2k=0,1", "--latence",
                 "sonde0183/SD=0"}) == 0);
    CHECK(c.said("latence de n2k (navigation) pour ce rejeu : 0.10 s (enregistrée : 0.05 s)"));
    CHECK(c.said("latence du sondeur sonde0183/SD pour ce rejeu : 0.00 s (enregistrée : 0.20 s)"));
    CHECK(c.said("  latences : n2k/35 0.20 s · n2k (navigation) 0.10 s"));
    process::RecipeOptions o2 = so.recipe;
    o2.connectionLatencyNs["n2k"] = 100000000;
    o2.sounderLatencyNs.erase("sonde0183/SD");
    CHECK(service::ReadSoundings(Glob(l2, ".hbj"), l, hl, e) && hl[0].recipe == service::DirectRecipeId(o2));
    // refus : forme, nombre, bornes, adresse N2K, connexion
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "n2k/35"}) == 2 &&
          c.complained("<clé>=<secondes> attendu : n2k/35"));
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "n2k/35=5.5"}) == 2 &&
          c.complained("latence invalide : 5.5 (0 à 5 s)"));
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "n2k/35=abc"}) == 2 &&
          c.complained("latence invalide : abc"));
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "n2k/035=0.1"}) == 2 &&
          c.complained("sondeur invalide : n2k/035"));
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "n2k/252=0.1"}) == 2 &&
          c.complained("sondeur invalide : n2k/252"));
    CHECK(c.run({"rejeu", dir.u8string(), "--sortie", l2.u8string(), "--latence", "centrale=0.1"}) == 2 &&
          c.complained("connexion absente du brut : centrale (connexions : n2k, sonde0183)"));
  }
  std::printf("NMEA 2000 (%s) : rejeu de %zu sondes identique au direct, info : OK\n", gateway.c_str(), a.size());
  return 0;
}

// Session T11 (consigne T11, A-VALIDER Q39) : sorties yd, sonde0183 et gnss0183 de la capture vers les connexions
// du même nom ; registre avec la section « gnss » (dr_max_s 12, k 0,05) ; rejeu = direct, estime comprise
int TestGnssSession(const fs::path& base, const std::vector<Line>& capture) {
  const fs::path dir = base / "session_t11";
  fs::create_directories(dir);
  const std::string registry =
      R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":"yd_raw"},)"
      R"({"name":"sonde0183","port":10112},{"name":"gnss0183","port":10113}],"sounders":[{"key":"n2k/35",)"
      R"("transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8]},{"key":"sonde0183/SD","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8]}],"gnss":{"dr_max_s":12,"k":0.05}})";
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig && rc.connections.size() == 3);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T11";
  so.raw.registryJson = registry;
  so.recipe = app::RecipeFromConfig(rc);
  CHECK(so.recipe.drMaxNs == 12000000000LL && so.recipe.drK == 0.05);
  for (auto c : rc.connections) {
    c.kind = io::ConnectionKind::Udp;
    c.address = "127.0.0.1";
    c.port = 0;
    c.retryNs = 500000000;
    so.connections.push_back(c);
  }
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  std::map<std::string, int> ports;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections())
      if (c.localPort > 0) ports[c.name] = c.localPort;
    return ports.size() == 3;
  }));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const std::map<std::string, sockaddr_in> to = {
      {"yd", Loopback(ports["n2k"])}, {"sonde0183", Loopback(ports["sonde0183"])},
      {"gnss0183", Loopback(ports["gnss0183"])}};
  const auto send = [&](const sockaddr_in& a, const char* d, size_t n) {
    sendto(udp, d, static_cast<int>(n), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
  };
  const double speed = 20.0;
  const int64_t t0 = MonoNs() + 400000000;
  for (const Line& l : capture) {
    auto it = to.find(l.output);
    if (it == to.end()) continue;
    const int64_t wait = t0 + static_cast<int64_t>(l.t * 1e9 / speed) - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    if (l.output == "yd") {
      for (size_t p = 0; p < l.bytes.size();) {
        const size_t q = l.bytes.find('\n', p) + 1;
        send(it->second, l.bytes.data() + p, q - p);
        p = q;
      }
    } else {
      send(it->second, l.bytes.data(), l.bytes.size());
    }
  }
  CloseSock(udp);
  SleepMs(500);
  CHECK(svc.stop());

  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(ha[0].recipe == service::DirectRecipeId(so.recipe));
  const size_t dr = static_cast<size_t>(
      std::count_if(a.begin(), a.end(), [](const model::Sounding& x) { return x.deadReckoning; }));
  CHECK(a.size() > 1000u && dr > 0);
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].recipe == ha[0].recipe);  // dr_max_s et k relus dans le brut
  if (a.size() != b.size()) {
    std::printf("rejeu T11 : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  CHECK(diff == 0);
  // résumé GNSS (A-VALIDER Q39 f) : rejeu et info rejouent le même brut hors ligne, lignes identiques ; seule leur
  // présence est contrôlée (le brut reçu à ×20 dépend de la vitesse de la machine ; nombres et durées contrôlés sur la
  // capture par hydrobridge_t11_compteurs)
  const auto gnssLines = [](const std::vector<std::string>& o) {
    std::vector<std::string> v;
    bool in = false;
    for (const auto& l : o) {
      if (l.rfind("  GNSS : ", 0) == 0) in = true;
      else if (in && l.rfind("    ", 0) != 0 && l.rfind("  positions écartées", 0) != 0 &&
               l.rfind("  changements de récepteur", 0) != 0)
        in = false;
      if (in) v.push_back(l);
    }
    return v;
  };
  const std::vector<std::string> gr = gnssLines(c.out);
  const auto has = [&](const char* k) {
    return std::any_of(gr.begin(), gr.end(), [&](const std::string& l) { return l.find(k) != std::string::npos; });
  };
  // sondes à l'estime (dr > 0) : au moins une période d'estime, du récepteur ou de HydroBridge selon le rythme reçu ;
  // modes (RTK fixe…) non exigés : à ×20, le premier récepteur choisi dépend de la vitesse de la machine (CI macOS :
  // Garmin d'emblée, HS75 jamais retenu)
  if (!has("  GNSS : ") || !has("    estime ") || !has("positions écartées : ") || !has("changements de récepteur : ")) {
    c.dump();
    return 1;
  }
  CHECK(c.run({"info", dir.u8string()}) == 0);
  const std::vector<std::string> gi = gnssLines(c.out);
  if (gi != gr) {
    c.dump();
    return 1;
  }
  CHECK(c.run({"info", dir.u8string(), "--json"}) == 0 && !c.out.empty());
  CHECK(c.out.back().find("\"gnss\":{\"fix_s\":{") != std::string::npos);
  CHECK(c.out.back().find("\"by\":\"hydrobridge\"") != std::string::npos);
  std::printf("qualité GNSS (T11) : rejeu de %zu sondes (%zu à l'estime) identique au direct, thu comprise ; "
              "résumé GNSS de rejeu et info identique (%zu lignes) : OK\n", a.size(), dr, gr.size());
  for (const auto& l : gr) std::printf("  | %s\n", l.c_str());
  return 0;
}

// Session Signal K (consigne T12, A-VALIDER Q42) : un serveur WebSocket local joue le serveur Signal K de la capture
// T12 (hello à l'ouverture, puis les messages reçus du vrai serveur, 60 premières secondes à ×20) vers une connexion
// « signalk » ; rejeu = direct ; info : encodage signalk-delta
int TestSignalKSession(const fs::path& base, const std::vector<Line>& capture) {
  const fs::path dir = base / "session_t12";
  fs::create_directories(dir);
  std::string hello;
  std::vector<const Line*> msgs;
  for (const Line& l : capture) {
    if (l.output != "sk" || l.t >= 60.0) continue;
    if (hello.empty()) hello = l.bytes;  // première ligne : hello du serveur
    else msgs.push_back(&l);
  }
  CHECK(hello.find("\"self\"") != std::string::npos && msgs.size() > 3000);
  std::mutex m;
  std::vector<bathycore::net::WsServer::ClientId> clients;
  bathycore::net::WsServer srv;  // après ce dont se servent ses fils (détruit avant)
  bathycore::net::WsServer::Options wo;
  wo.address = "127.0.0.1";
  wo.port = 0;
  wo.path = "/signalk/v1/stream";
  wo.threads = 4;
  bathycore::net::WsServer::Handlers wh;
  wh.onOpen = [&](bathycore::net::WsServer::ClientId c, const bathycore::net::WsPeer&) {
    std::lock_guard<std::mutex> lk(m);
    clients.push_back(c);
    srv.sendText(c, hello);
  };
  std::string err;
  CHECK(srv.start(wo, wh, err));
  const std::string registry =
      R"({"format":"hydrobridge-config/1","simulation":true,"connections":[{"name":"sk","kind":"signalk",)"
      R"("address":"127.0.0.1","port":)" + std::to_string(srv.port()) +
      R"(,"latency_s":0.05}],"sounders":[{"key":"sk/n2k.c078880010efade2","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8],"latency_s":0.05},{"key":"sk/sonde0183.SD","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8],"latency_s":0.2}]})";
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig && rc.connections.size() == 1);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T12";
  so.raw.registryJson = registry;
  so.recipe = app::RecipeFromConfig(rc);
  so.connections = rc.connections;
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  CHECK(WaitFor([&] {
    std::lock_guard<std::mutex> lk(m);
    return !clients.empty();
  }));
  bathycore::net::WsServer::ClientId client;
  {
    std::lock_guard<std::mutex> lk(m);
    client = clients[0];
  }
  const double speed = 20.0;
  const int64_t t0 = MonoNs() + 300000000;
  for (const Line* l : msgs) {
    const int64_t wait = t0 + static_cast<int64_t>(std::max(0.0, l->t) * 1e9 / speed) - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    CHECK(srv.sendText(client, l->bytes));
  }
  SleepMs(500);
  for (const auto& c : svc.connections())
    CHECK(c.name == "sk" && c.sentences == msgs.size() + 1 && c.skServer == "signalk-server 2.38.0" &&
          c.skSources.size() == 4 && c.skUnreadable == 0);
  CHECK(svc.stop());
  srv.stop();

  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(ha[0].recipe == service::DirectRecipeId(so.recipe));
  CHECK(a.size() > 300u && std::all_of(a.begin(), a.end(), [](const model::Sounding& x) { return x.simulated; }));
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].recipe == ha[0].recipe);
  if (a.size() != b.size()) {
    std::printf("rejeu T12 : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  CHECK(diff == 0);
  CHECK(c.run({"info", dir.u8string(), "--json"}) == 0 && c.said("\"encoding\":\"signalk-delta\""));
  std::string names;
  for (const auto& kv : ha[0].streams) {
    const auto n = std::count_if(a.begin(), a.end(), [&](const model::Sounding& x) { return x.stream == kv.first; });
    names += kv.second + " : " + std::to_string(n) + " ; ";
  }
  std::printf("Signal K (T12) : %zu messages d'un serveur rejoués, flux %s%zu sondes, rejeu identique au direct : OK\n",
              msgs.size() + 1, names.c_str(), a.size());
  return 0;
}


// Double lecture (A-VALIDER Q44, vérification) : serveur Signal K ET dorsale NMEA 2000 lue en direct (passerelle YD
// RAW en UDP), la même capture T12 (le serveur était alimenté par la sortie « yd »). Sources NMEA 2000 ignorées sur la
// connexion Signal K (HS75, DST810) : pas de doublon, le pilonnement vient de la dorsale (le serveur ne le convertit
// pas), le sondeur 0183 vient toujours du serveur ; rejeu = direct.
int TestDualSession(const fs::path& base, const std::vector<Line>& capture) {
  const fs::path dir = base / "session_t12_double";
  fs::create_directories(dir);
  std::string hello;
  std::vector<const Line*> lines;  // « sk » et « yd », dans l'ordre de la capture
  size_t skCount = 0;
  for (const Line& l : capture) {
    if (l.t >= 60.0 || (l.output != "sk" && l.output != "yd")) continue;
    if (l.output == "sk" && hello.empty()) {
      hello = l.bytes;  // première ligne : hello du serveur
      continue;
    }
    if (l.output == "sk") ++skCount;
    lines.push_back(&l);
  }
  std::stable_sort(lines.begin(), lines.end(), [](const Line* a, const Line* b) { return a->t < b->t; });
  CHECK(hello.find("\"self\"") != std::string::npos && skCount > 3000);
  std::mutex m;
  std::vector<bathycore::net::WsServer::ClientId> clients;
  bathycore::net::WsServer srv;  // après ce dont se servent ses fils (détruit avant)
  bathycore::net::WsServer::Options wo;
  wo.address = "127.0.0.1";
  wo.port = 0;
  wo.path = "/signalk/v1/stream";
  wo.threads = 4;
  bathycore::net::WsServer::Handlers wh;
  wh.onOpen = [&](bathycore::net::WsServer::ClientId c, const bathycore::net::WsPeer&) {
    std::lock_guard<std::mutex> lk(m);
    clients.push_back(c);
    srv.sendText(c, hello);
  };
  std::string err;
  CHECK(srv.start(wo, wh, err));
  const std::string registry =
      R"({"format":"hydrobridge-config/1","simulation":true,"connections":[{"name":"sk","kind":"signalk",)"
      R"("address":"127.0.0.1","port":)" + std::to_string(srv.port()) +
      R"(,"latency_s":0.05,"ignore":["n2k.c0789100e82c18d6","n2k.c078880010efade2"]},)"
      R"({"name":"n2k","port":1457,"format":"yd_raw"}],"sounders":[{"key":"n2k/35","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8]},{"key":"sk/sonde0183.SD","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8],"latency_s":0.2}]})";
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig && rc.connections.size() == 2);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T12";
  so.raw.registryJson = registry;
  so.recipe = app::RecipeFromConfig(rc);
  for (auto c : rc.connections) {
    if (c.name == "n2k") {
      c.kind = io::ConnectionKind::Udp;
      c.address = "127.0.0.1";
      c.port = 0;
      c.retryNs = 500000000;
    }
    so.connections.push_back(c);
  }
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  int n2kPort = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections())
      if (c.name == "n2k" && c.localPort > 0) n2kPort = c.localPort;
    std::lock_guard<std::mutex> lk(m);
    return n2kPort > 0 && !clients.empty();
  }));
  bathycore::net::WsServer::ClientId client;
  {
    std::lock_guard<std::mutex> lk(m);
    client = clients[0];
  }
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in to = Loopback(n2kPort);
  const double speed = 20.0;
  const int64_t t0 = MonoNs() + 300000000;
  for (const Line* l : lines) {
    const int64_t wait = t0 + static_cast<int64_t>(std::max(0.0, l->t) * 1e9 / speed) - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    if (l->output == "sk") {
      CHECK(srv.sendText(client, l->bytes));
      continue;
    }
    for (size_t p = 0; p < l->bytes.size();) {  // une trame YD RAW par datagramme
      const size_t q = l->bytes.find('\n', p) + 1;
      sendto(udp, l->bytes.data() + p, static_cast<int>(q - p), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
      p = q;
    }
  }
  CloseSock(udp);
  SleepMs(500);
  const process::RecipeNav nav = svc.recipeNav();
  CHECK(nav.heave.known && nav.heave.source == 1);  // pilonnement : connexion n2k (dorsale)
  CHECK(svc.stop());
  srv.stop();

  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(a.size() > 300u);
  // deux flux seulement : DST810 par la dorsale, sondeur 0183 par le serveur ; aucun par les sources ignorées
  std::string names;
  for (const auto& kv : ha[0].streams) {
    const auto n = std::count_if(a.begin(), a.end(), [&](const model::Sounding& x) { return x.stream == kv.first; });
    names += kv.second + " : " + std::to_string(n) + " ; ";
  }
  CHECK(ha[0].streams.size() == 2 && names.find("n2k.c07") == std::string::npos);
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  if (a.size() != b.size()) {
    std::printf("rejeu double lecture : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  CHECK(diff == 0);
  std::printf("Signal K + dorsale (T12) : flux %s%zu sondes, pilonnement de la dorsale, rejeu identique au direct : OK\n",
              names.c_str(), a.size());
  return 0;
}


#if defined(__linux__)
// Session SocketCAN (consigne T13, A-VALIDER Q43 ; Linux, bus virtuel HB_VCAN monté par la CI) : trames YD RAW de
// la capture T09 envoyées comme trames CAN sur le bus, sortie sonde0183 en UDP ; rejeu = direct, info : encodage
// n2k-socketcan et appareils de la dorsale
int TestSocketCanSession(const fs::path& base, const std::vector<Line>& capture, const std::string& itf) {
  const fs::path dir = base / "session_socketcan";
  fs::create_directories(dir);
  const std::string registry =
      R"({"format":"hydrobridge-config/1","connections":[{"name":"can","kind":"socketcan","interface":")" + itf +
      R"("},{"name":"sonde0183","port":10112}],"sounders":[{"key":"can/35","transducer_depth_m":0.6,)"
      R"("offset_m":[1.0,0.3,3.8]},{"key":"sonde0183/SD","transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8]}]})";
  app::AppConfig rc;
  bool isConfig = false;
  std::vector<std::string> errs;
  CHECK(app::RegistryConfig(registry, rc, isConfig, errs) && isConfig && rc.connections.size() == 2);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "T09";
  so.raw.registryJson = registry;
  so.recipe = app::RecipeFromConfig(rc);
  for (auto c : rc.connections) {
    if (c.kind != io::ConnectionKind::SocketCan) {
      c.kind = io::ConnectionKind::Udp;
      c.address = "127.0.0.1";
      c.port = 0;
    }
    c.retryNs = 500000000;
    so.connections.push_back(c);
  }
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.forward.enabled = false;
  service::Service svc;
  CHECK(svc.start(so));
  int sPort = 0;
  bool canOpen = false;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections()) {
      if (c.name == "sonde0183") sPort = c.localPort;
      if (c.name == "can") canOpen = c.open;
    }
    return sPort > 0 && canOpen;
  }));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in toS = Loopback(sPort);
  const int cs = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
  CHECK(cs >= 0);
  ifreq ifr{};
  std::snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", itf.c_str());
  CHECK(::ioctl(cs, SIOCGIFINDEX, &ifr) == 0);
  sockaddr_can ca{};
  ca.can_family = AF_CAN;
  ca.can_ifindex = ifr.ifr_ifindex;
  CHECK(::bind(cs, reinterpret_cast<sockaddr*>(&ca), sizeof ca) == 0);
  const double speed = 20.0;
  const int64_t t0 = MonoNs() + 400000000;
  size_t frames = 0;
  for (const Line& l : capture) {
    if (l.output != "yd" && l.output != "sonde0183") continue;
    const int64_t wait = t0 + static_cast<int64_t>(l.t * 1e9 / speed) - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    if (l.output == "sonde0183") {
      sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&toS),
             sizeof toS);
      continue;
    }
    for (size_t p = 0; p < l.bytes.size();) {
      const size_t q = l.bytes.find('\n', p) + 1;
      decode::CanFrame f;
      CHECK(decode::ParseYdRaw(std::string_view(l.bytes).substr(p, q - p), f));
      can_frame cf{};
      cf.can_id = f.id | CAN_EFF_FLAG;
      cf.can_dlc = f.size;
      std::memcpy(cf.data, f.data, f.size);
      // file d'émission du bus virtuel pleine : on réessaie (le bus ne perd rien)
      while (::write(cs, &cf, sizeof cf) != static_cast<ssize_t>(sizeof cf)) SleepMs(1);
      ++frames;
      p = q;
    }
  }
  ::close(cs);
  CloseSock(udp);
  SleepMs(500);
  for (const auto& c : svc.connections())
    if (c.name == "can") {
      std::printf("SocketCAN : %zu trames envoyées, %llu reçues, %llu messages, %zu appareils\n", frames,
                  static_cast<unsigned long long>(c.sentences), static_cast<unsigned long long>(c.n2kMessages),
                  c.devices.size());
      CHECK(c.sentences == frames && c.n2kUnreadable == 0 && c.n2kIncomplete == 0 && c.devices.size() == 2);
    }
  CHECK(svc.stop());

  const auto live = Glob(dir, ".hbj");
  CHECK(live.size() == 1);
  std::vector<model::Sounding> a, b;
  std::vector<service::JournalFile> ha, hb;
  std::string e;
  CHECK(service::ReadSoundings(live, a, ha, e));
  CHECK(a.size() > 700u);
  Cli c;
  CHECK(c.run({"rejeu", dir.u8string()}) == 0);
  CHECK(c.said("« Sondeur 35 (PGN 128267, SocketCAN:" + itf + ") »"));
  const auto rj = Glob(dir / "rejeu", ".hbj");
  CHECK(rj.size() == 1);
  CHECK(service::ReadSoundings(rj, b, hb, e));
  CHECK(hb[0].recipe == ha[0].recipe);
  if (a.size() != b.size()) {
    std::printf("rejeu SocketCAN : %zu sondes, direct : %zu\n", b.size(), a.size());
    c.dump();
    return 1;
  }
  size_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (!SameSounding(a[i], b[i]) && diff++ < 5)
      PrintDiff(i, a[i], b[i]);
  CHECK(diff == 0);
  CHECK(c.run({"info", dir.u8string()}) == 0);
  CHECK(c.said("NMEA 2000 (n2k-socketcan) : ") && c.said("appareil 10 : HS75") && c.said("appareil 35 : DST810"));
  CHECK(c.run({"info", dir.u8string(), "--json"}) == 0 && c.said("\"encoding\":\"n2k-socketcan\""));
  std::printf("SocketCAN (%s) : %zu trames, rejeu de %zu sondes identique au direct, info : OK\n", itf.c_str(), frames,
              a.size());
  return 0;
}
#endif

int Run(const std::vector<std::string>& args) {
  app::SetLanguage(app::Language::Fr);
  bathycore::util::SetTranslator(&app::Translate);
  fs::path dir = fs::current_path() / "hb_test_cli", fixture;
  std::string capturePath, captureT08Path, captureT09Path, captureT10Path, captureT11Path, captureT12Path, expectedCsv;
  bool regenerate = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = fs::u8path(args[++i]);
    else if (args[i] == "--capture" && i + 1 < args.size()) capturePath = args[++i];
    else if (args[i] == "--capture-t08" && i + 1 < args.size()) captureT08Path = args[++i];
    else if (args[i] == "--capture-t09" && i + 1 < args.size()) captureT09Path = args[++i];
    else if (args[i] == "--capture-t10" && i + 1 < args.size()) captureT10Path = args[++i];
    else if (args[i] == "--capture-t11" && i + 1 < args.size()) captureT11Path = args[++i];
    else if (args[i] == "--capture-t12" && i + 1 < args.size()) captureT12Path = args[++i];
    else if (args[i] == "--expected-csv" && i + 1 < args.size()) expectedCsv = args[++i];
    else if (args[i] == "--fixture" && i + 1 < args.size()) fixture = fs::u8path(args[++i]);
    else if (args[i] == "--regenerate") regenerate = true;
    else {
      std::printf("usage : test_cli --capture <capture.tsv> --expected-csv <export_attendu.csv> [--dir <dossier>] "
                  "[--fixture <dossier>] [--capture-t08 <capture.tsv>] [--capture-t09 <capture.tsv>] [--capture-t10 <capture.tsv>] [--capture-t11 <capture.tsv>] [--capture-t12 <capture.tsv>] [--regenerate]\n");
      return 2;
    }
  }
  std::vector<Line> capture, captureT08, captureT09, captureT10, captureT11, captureT12;
  if (!captureT12Path.empty() && !LoadCapture(captureT12Path, captureT12)) {
    std::printf("capture HydroSim illisible : %s\n", captureT12Path.c_str());
    return 1;
  }
  if (!captureT11Path.empty() && !LoadCapture(captureT11Path, captureT11)) {
    std::printf("capture HydroSim illisible : %s\n", captureT11Path.c_str());
    return 1;
  }
  if (!captureT09Path.empty() && !LoadCapture(captureT09Path, captureT09)) {
    std::printf("capture HydroSim illisible : %s\n", captureT09Path.c_str());
    return 1;
  }
  if (!captureT10Path.empty() && !LoadCapture(captureT10Path, captureT10)) {
    std::printf("capture HydroSim illisible : %s\n", captureT10Path.c_str());
    return 1;
  }
  if (capturePath.empty() || !LoadCapture(capturePath, capture)) {
    std::printf("capture HydroSim illisible : %s\n", capturePath.c_str());
    return 1;
  }
  if (!captureT08Path.empty()) {
    if (!LoadCapture(captureT08Path, captureT08)) {
      std::printf("capture HydroSim illisible : %s\n", captureT08Path.c_str());
      return 1;
    }
    // 60 premières secondes : assez pour le rejeu, session courte (×10)
    captureT08.erase(std::remove_if(captureT08.begin(), captureT08.end(), [](const Line& l) { return l.t >= 60.0; }),
                     captureT08.end());
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  if (!fixture.empty()) {
    fs::remove_all(fixture, ec);
    fs::create_directories(fixture, ec);
  }
  int fail = TestFixedExport(dir, expectedCsv, regenerate, fixture);
  if (!fail) fail = TestSession(dir, capture, fixture);
  if (!fail && !captureT08.empty()) fail = TestVesselSession(dir, captureT08);
  for (const char* g : {"yd", "ascii", "ngt1"})
    if (!fail && !captureT09.empty()) fail = TestN2kSession(dir, captureT09, g);
#if defined(__linux__)
  // bus virtuel monté par la CI (HB_VCAN) ; sans lui : sauté (dit)
  const char* vcan = std::getenv("HB_VCAN");
  if (!fail && !captureT09.empty() && vcan && *vcan) fail = TestSocketCanSession(dir, captureT09, vcan);
  else if (!captureT09.empty()) std::printf("SocketCAN : session sautée (HB_VCAN absent)\n");
#endif
  if (!fail && !captureT10.empty()) fail = TestN2kSession(dir, captureT10, "yd", true);
  if (!fail && !captureT11.empty()) fail = TestGnssSession(dir, captureT11);
  if (!fail && !captureT12.empty()) fail = TestSignalKSession(dir, captureT12);
  if (!fail && !captureT12.empty()) fail = TestDualSession(dir, captureT12);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", dir.u8string().c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais de la ligne de commande réussis\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    a.push_back(u);
  }
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
