// OpenBathy - essais de HydroBridge : échogramme en relecture (T14g)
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

// test_echogram --dir <d> --capture <hydrosim_n2k_t14f.tsv> --log <simule_hds_t14f.sl2> [--autre <journal>]…
//               [--garder]
// Données SIMULÉES (HydroSim 0.9.4, set_t14f.json ; jamais DATAtest) : dorsale NMEA 2000 et journal .sl2 de l'écran.
// 1. Brut fabriqué (comme test_sonar_soundings), registre de la session sans écran.
// 2. Écran du registre (Q48, Q51 i) : fichier de configuration (--config) avec l'écran « HDS » lié au sondeur n2k/2,
//    son bras de levier et son immersion ; `hydrobridge sonar --sondes` les prend avant le sondeur du registre ;
//    --immersion et --levier avant l'écran ; --ecran inconnu refusé ; options mal employées refusées (code 2) ;
//    sans écran : sondeur du registre (comme T14f).
// 3. Service (page web) : sonar_logs (session, journal, recalage), sonar_log (voies, heures GNSS), sonar_cursor
//    (heure recalée, position de la navigation de HydroBridge, profondeur, fréquence, portée), images
//    GET /echogram.png (PNG indexé, palettes, cache, erreurs 400 / 404) ; mesures : temps de rendu et taille d'un
//    écran de 1600 × 300 pixels.
// 4. Curseur partagé avec la carte (T16, contrat C2 v0.20) : client de libs/c2 (comme BathyView) abonné à « cursor » :
//    dernier curseur reçu après le status, curseur d'un clic de la page poussé (pas au demandeur), demande
//    cursor_at de la carte (ping le plus proche, réponse avec req, poussée à la page), erreurs (trop loin, demande
//    invalide, aucun journal), effacement ; délais mesurés.
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/App.h"
#include "app/Config.h"
#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/sonar/Echogram.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"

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
#include <mutex>
#include <string>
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
namespace net = bathycore::net;
namespace util = bathycore::util;
namespace sonar = bathycore::sonar;
using util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
// Attente sans sommeil (mesure des délais du curseur, T16 : le sommeil de Windows dure au moins 1 à 15 ms)
bool WaitFast(const std::function<bool()>& f, int ms = 15000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    std::this_thread::yield();
  }
  return f();
}
bool WaitFor(const std::function<bool()>& f, int ms = 15000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    SleepMs(20);
  }
  return f();
}

// ---------------------------------------------------------------- capture (comme test_sonar_soundings)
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
  util::OpenIn(f, path, std::ios::in | std::ios::binary);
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

// ---------------------------------------------------------------- brut fabriqué (comme test_sonar_soundings)
const char* const kRegistry =
    R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":"yd_raw","latency_s":0.02}],)"
    R"("sounders":[{"key":"n2k/2","transducer_depth_m":0.5,"offset_m":[-3.5,-0.4,3.7],"latency_s":0.05}]})";

int MakeRaw(const fs::path& dir, const std::vector<Line>& capture, std::vector<std::string>& files) {
  fs::create_directories(dir);
  std::atomic<int64_t> clock{kBaseMono - 1000000000LL};
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T14G";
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
  CHECK(ok && marks > 150);
  clock = clock.load() + 1000000000LL;
  std::vector<io::RawFileInfo> fi;
  CHECK(rec.close(&fi));
  files.clear();
  for (const auto& f : fi) files.push_back(f.path);
  std::printf("Brut fabriqué : %zu fichier(s), %zu repères GNSS\n", files.size(), marks);
  return 0;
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

// ---------------------------------------------------------------- réseau
#if defined(_WIN32)
using Sock = SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
void CloseSock(Sock s) { ::close(s); }
#endif

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

// Requête HTTP/1.0 minimale ; rend le code (0 : pas de réponse), le corps et (si `head`) les en-têtes
int HttpGet(int port, const std::string& method, const std::string& path, std::string& body,
            std::string* head = nullptr) {
  body.clear();
  Sock s = socket(AF_INET, SOCK_STREAM, 0);
  const sockaddr_in a = Loopback(port);
  if (connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
    CloseSock(s);
    return 0;
  }
  const std::string rq = method + " " + path + " HTTP/1.0\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n\r\n";
  send(s, rq.data(), static_cast<int>(rq.size()), 0);
  std::string r;
  char buf[4096];
  for (;;) {
    const int n = static_cast<int>(recv(s, buf, sizeof buf, 0));
    if (n <= 0) break;
    r.append(buf, static_cast<size_t>(n));
  }
  CloseSock(s);
  if (r.compare(0, 5, "HTTP/") != 0) return 0;
  const size_t sp = r.find(' ');
  const size_t he = r.find("\r\n\r\n");
  if (he != std::string::npos) body = r.substr(he + 4);
  if (head) *head = r.substr(0, he);
  return std::atoi(r.c_str() + sp + 1);
}

// Client WebSocket brut : note les messages texte reçus
struct RawClient {
  std::mutex m;
  std::vector<std::string> rx;
  std::atomic<bool> closed{false};
  net::WsClient ws;  // en dernier, donc détruit en premier : son fil de lecture se sert des membres ci-dessus
  bool connect(int port) {
    net::WsClient::Handlers h;
    h.onMessage = [this](net::WsMessage&& msg) {
      std::lock_guard<std::mutex> lk(m);
      rx.push_back(msg.data);
    };
    h.onClose = [this] { closed = true; };
    std::string err;
    return ws.connect("127.0.0.1", port, c2::kPath, 1500, h, err);
  }
  bool hello(const std::vector<std::string>& subs) {
    c2::Hello h;
    h.from = "essai";
    h.version = "0";
    h.client = "eeeeeeee-0000-4000-8000-000000000000";
    h.subscribe = subs;
    return ws.sendText(c2::Encode(h));
  }
  size_t count() {
    std::lock_guard<std::mutex> lk(m);
    return rx.size();
  }
  // premier message de type `type` à partir de `from` (et dont le texte contient `with`) ; -1 sinon
  int find(const std::string& type, size_t from = 0, const std::string& with = std::string()) {
    std::lock_guard<std::mutex> lk(m);
    for (size_t i = from; i < rx.size(); ++i)
      if (rx[i].find("\"type\":\"" + type + "\"") != std::string::npos &&
          (with.empty() || rx[i].find(with) != std::string::npos))
        return static_cast<int>(i);
    return -1;
  }
  std::string at(int i) {
    std::lock_guard<std::mutex> lk(m);
    return i >= 0 && static_cast<size_t>(i) < rx.size() ? rx[static_cast<size_t>(i)] : std::string();
  }
  // Envoie une commande `{"type":…,"proto":"2.1","req":N,…extra}` et attend la réponse portant ce `req`
  Json call(const std::string& type, const std::string& extra = std::string(), int ms = 15000) {
    static std::atomic<int> next{100};
    const int req = next++;
    const size_t from = count();
    ws.sendText("{\"type\":\"" + type + "\",\"proto\":\"2.1\",\"req\":" + std::to_string(req) +
                (extra.empty() ? std::string() : "," + extra) + "}");
    Json out;
    const std::string tag = "\"req\":" + std::to_string(req);
    WaitFor(
        [&] {
          std::lock_guard<std::mutex> lk(m);
          for (size_t i = from; i < rx.size(); ++i)
            if (rx[i].find(tag + ",") != std::string::npos || rx[i].find(tag + "}") != std::string::npos) {
              std::string e;
              Json::Parse(rx[i], out, e);
              return true;
            }
          return false;
        },
        ms);
    return out;
  }
};

// ---------------------------------------------------------------- PNG reçu
uint32_t Be32(const std::string& s, size_t o) {
  return (uint32_t)(uint8_t)s[o] << 24 | (uint32_t)(uint8_t)s[o + 1] << 16 | (uint32_t)(uint8_t)s[o + 2] << 8 |
         (uint32_t)(uint8_t)s[o + 3];
}
// PNG indexé 8 bits de `w` × `h` pixels (signature, IHDR, PLTE de 253 couleurs)
bool IsEchoPng(const std::string& b, uint32_t w, uint32_t h) {
  static const char kSig[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};
  return b.size() > 64 && std::memcmp(b.data(), kSig, 8) == 0 && b.compare(12, 4, "IHDR") == 0 &&
         Be32(b, 16) == w && Be32(b, 20) == h && b[24] == 8 && b[25] == 3 && b.compare(37, 4, "PLTE") == 0 &&
         Be32(b, 33) == 253 * 3 && b.compare(b.size() - 8, 4, "IEND") == 0;
}

std::string Url(const std::string& log, int ch, int64_t t0, int64_t t1, int w, int h, double top, double bottom,
                const std::string& pal, const std::string& session = "session") {
  char q[512];
  std::snprintf(q, sizeof q, "/echogram.png?session=%s&log=%s&ch=%d&t0=%lld&t1=%lld&w=%d&h=%d&top=%g&bottom=%g&pal=%s",
                session.c_str(), log.c_str(), ch, (long long)t0, (long long)t1, w, h, top, bottom, pal.c_str());
  return q;
}

// ---------------------------------------------------------------- essais
int Test(const fs::path& base, const std::string& capturePath, const std::string& logPath,
         const std::vector<std::string>& otherLogs) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  const fs::path data = base / util::U8Path("données");
  const fs::path sess = data / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string log = (logs / "hds.sl2").u8string();
  fs::copy_file(fs::u8path(logPath), fs::u8path(log), fs::copy_options::overwrite_existing);
  const std::string recipe = (sess / "sonar" / "hds_SIMULATION.sonar.json").u8string();

  // ---- fichier de configuration : connexion n2k, écran « HDS » lié au sondeur n2k/2 (bras de levier et immersion
  // différents de ceux du sondeur du registre de la session)
  const fs::path conf = base / "conf";
  fs::create_directories(conf);
  app::AppConfig cfg;
  cfg.language = "fr";
  cfg.dataDir = data.u8string();
  cfg.recordAtStart = false;
  cfg.simulation = true;
  cfg.netAddress = "127.0.0.1";
  cfg.netPort = 0;
  io::ConnectionConfig n2k;
  n2k.name = "n2k";
  n2k.kind = io::ConnectionKind::Udp;
  n2k.address = "127.0.0.1";
  n2k.port = 0;
  n2k.format = io::ConnectionFormat::YdRaw;
  cfg.connections = {n2k};
  cfg.forward.enabled = false;
  app::DisplaySetting hds;
  hds.name = "HDS";
  hds.sounder = "n2k/2";
  hds.hasOffset = true;
  hds.offsetM = {{-3.4, -0.4, 3.6}};
  hds.hasDepth = true;
  hds.transducerDepthM = 0.45;
  app::DisplaySetting other;
  other.name = "Autre";
  cfg.displays = {hds, other};
  const std::string cpath = (conf / "hydrobridge.json").u8string();
  {
    std::string e;
    CHECK(util::WriteFileReplace(cpath, app::ConfigToJson(cfg, true), e));
    // relu : écrans gardés (et rien de plus) ; écran sans bras de levier ni immersion
    std::string text;
    app::AppConfig back;
    std::vector<std::string> errors;
    CHECK(util::ReadWholeFile(cpath, text) && app::ParseConfig(text, back, errors) && errors.empty());
    CHECK(back.displays.size() == 2 && back.displays[0].name == "HDS" && back.displays[0].sounder == "n2k/2");
    CHECK(back.displays[0].hasOffset && std::fabs(back.displays[0].offsetM[2] - 3.6) < 1e-12);
    CHECK(back.displays[0].hasDepth && std::fabs(back.displays[0].transducerDepthM - 0.45) < 1e-12);
    CHECK(!back.displays[1].hasOffset && !back.displays[1].hasDepth && back.displays[1].sounder.empty());
    CHECK(text.find("\"displays\"") != std::string::npos);
    // sans écran : clé absente (fichiers d'avant T14g inchangés)
    app::AppConfig none = cfg;
    none.displays.clear();
    CHECK(app::ConfigToJson(none, true).find("displays") == std::string::npos);
    // refus : nom vide, en double, connexion inconnue, bras de levier hors limites
    const char* bad[] = {
        R"({"displays":[{"name":""}]})", R"({"displays":[{"name":"A"},{"name":"A"}]})",
        R"({"displays":[{"name":"A","sounder":"nmea/SD"}]})", R"({"displays":[{"name":"A","offset_m":[0,0,80]}]})",
        R"({"displays":[{"name":"A","transducer_depth_m":-1}]})"};
    for (const char* b : bad) {
      app::AppConfig x;
      std::vector<std::string> errs;
      std::string t = app::ConfigToJson(none, true);
      t = t.substr(0, t.rfind('}'));
      t += std::string(",") + (b + 1);  // réglages valides plus « displays » refusé
      CHECK(!app::ParseConfig(t, x, errs) && !errs.empty());
      std::printf("  refusé : %s -> %s\n", b, errs[0].c_str());
    }
  }

  // ---- commande sonar : écran du fichier de configuration avant le sondeur du registre
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes", "--config", cpath});
    CHECK(r.code == 0 && r.err.empty());
    CHECK(r.out.find("écran du registre : HDS (fichier de configuration)") != std::string::npos);
    CHECK(r.out.find("immersion du transducteur 0.45 m (écran HDS du registre)") != std::string::npos);
    Json j;
    CHECK(LoadJson(recipe, j));
    CHECK(j["version"].str() == "0.4" && j["log"]["path"].str() == fs::u8path(log).lexically_normal().u8string());
    CHECK(j["display"]["name"].str() == "HDS" && j["display"]["from"].str() == "config");
    CHECK(j["display"]["sounder"].str() == "n2k/2");
    const Json& s = j["soundings"];
    CHECK(s["lever_arm_source"].str() == "display" && s["lever_arm_display"].str() == "HDS");
    CHECK(std::fabs(s["lever_arm_m"][size_t(0)].num() + 3.4) < 1e-12 && std::fabs(s["immersion_m"].num() - 0.45) < 1e-12);
    CHECK(s["immersion_source"].str() == "display" && s["immersion_key"].str() == "HDS");
  }
  // --immersion et --levier avant l'écran ; --ecran choisi
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes", "--remplacer", "--config", cpath, "--immersion", "0,6",
                          "--levier", "-3;-0.4;3.5", "--ecran", "HDS"});
    CHECK(r.code == 0);
    CHECK(r.out.find("immersion du transducteur 0.60 m (option --immersion)") != std::string::npos);
    Json j;
    CHECK(LoadJson(recipe, j));
    const Json& s = j["soundings"];
    CHECK(s["lever_arm_source"].str() == "option" && std::fabs(s["lever_arm_m"][size_t(0)].num() + 3.0) < 1e-12);
    CHECK(s["immersion_source"].str() == "option" && std::fabs(s["immersion_m"].num() - 0.6) < 1e-12);
  }
  // écran sans bras de levier ni immersion : ceux du sondeur du registre qui a servi au recalage (A-VALIDER Q52)
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes", "--remplacer", "--config", cpath, "--ecran", "Autre"});
    CHECK(r.code == 0 && r.out.find("écran du registre : Autre (fichier de configuration)") != std::string::npos);
    CHECK(r.out.find("immersion du transducteur 0.50 m (sondeur n2k/2 du registre)") != std::string::npos);
    Json j;
    CHECK(LoadJson(recipe, j));
    CHECK(j["display"]["name"].str() == "Autre" && j["soundings"]["lever_arm_source"].str() == "registry");
  }
  // refus
  CHECK(Cli({sess.u8string(), log, "--sondes", "--remplacer", "--config", cpath, "--ecran", "Inconnu"}).code == 1);
  CHECK(Cli({sess.u8string(), log, "--immersion", "0.5"}).code == 2);  // sans --sondes
  CHECK(Cli({sess.u8string(), log, "--sondes", "--immersion", "60"}).code == 2);
  CHECK(Cli({sess.u8string(), log, "--sondes", "--immersion", "x"}).code == 2);
  CHECK(Cli({sess.u8string(), log, "--ecran", "HDS"}).code == 2);  // sans --mosaique ni --sondes
  // sans écran (fichier absent) : sondeur du registre, comme T14f
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes", "--remplacer", "--config", (conf / "absent.json").u8string()});
    CHECK(r.code == 0 && r.out.find("écran du registre") == std::string::npos);
    CHECK(r.out.find("immersion du transducteur 0.50 m (sondeur n2k/2 du registre)") != std::string::npos);
    Json j;
    CHECK(LoadJson(recipe, j));
    CHECK(j["display"].type() == Json::Null && j["soundings"]["lever_arm_source"].str() == "registry");
  }
  // recette finale : écran HDS (positions du curseur au transducteur de l'écran)
  CHECK(Cli({sess.u8string(), log, "--sondes", "--remplacer", "--config", cpath}).code == 0);
  std::printf("Écran du registre, --immersion, --ecran : OK\n");

  // ---- service
  app::AppOptions o;
  o.configPath = cpath;
  o.hbVersion = "0.0.0-essai";
  o.print = [](const std::string&) {};
  o.echoNav = &cli::SonarSessionTrack;
  app::App a;
  std::vector<std::string> errs;
  CHECK(a.start(o, errs));
  const int port = a.port();
  CHECK(port > 0);
  RawClient P;
  CHECK(P.connect(port));
  CHECK(P.hello({}));
  Json r = P.call("sonar_logs");
  CHECK(r["type"].str() == "sonar_logs" && r["session"].str() == "session" && r["sessions"].size() == 1);
  CHECK(r["logs"].size() == 1);
  const Json& L = r["logs"][size_t(0)];
  const std::string id = L["id"].str();
  CHECK(id == "hds_SIMULATION" && L["file"].str() == "hds.sl2" && L["found"].boolean() && L["simulated"].boolean());
  CHECK(L["alignment"]["method"].str() == "depth" && L["alignment"]["hb_navigation"].boolean());
  CHECK(L["soundings"].boolean() && !L["mosaic"].boolean() && L["format"].str() == "SL2");
  // requêtes hors de CHECK : MSVC 2022 refuse une chaîne brute changée en texte par la macro (C2017)
  const Json none = P.call("sonar_logs", R"("session":"inconnue")");
  CHECK(none["logs"].size() == 0);

  r = P.call("sonar_log", R"("session":"session","log":")" + id + "\"");
  CHECK(r["type"].str() == "sonar_log" && r["channels"].size() == 2 && r["date_known"].boolean());
  const Json& C0 = r["channels"][size_t(0)];
  CHECK(C0["channel"].integer() == 0 && C0["chan"].integer() == 0 && std::fabs(C0["f_khz"].num() - 200) < 1e-9);
  CHECK(r["channels"][size_t(1)]["chan"].integer() == 2);
  const int64_t t0 = r["t0_us"].integer(), t1 = r["t1_us"].integer();
  CHECK(t1 > t0 && r["gnss_t0_us"].type() == Json::Number);
  const double bottom = C0["bottom_m"].num();
  // erreurs de commande
  const Json e1 = P.call("sonar_log", R"("session":"session","log":"inconnu")");
  const Json e2 = P.call("sonar_log", R"("session":"autre","log":")" + id + "\"");
  const Json e3 = P.call("sonar_cursor", R"("session":"session","log":")" + id + "\",\"channel\":0");
  CHECK(e1["code"].str() == "invalid" && e2["type"].str() == "error" && e3["code"].str() == "invalid");

  // curseur : navigation de HydroBridge lue en arrière-plan (« pending » d'abord, puis « hydrobridge »)
  const int64_t tm = (t0 + t1) / 2;
  const std::string cq = R"("session":"session","log":")" + id + R"(","channel":0,"t_us":)" + std::to_string(tm);
  Json cu;
  CHECK(WaitFor([&] {
    cu = P.call("sonar_cursor", cq);
    return cu["position"]["source"].str() == "hydrobridge";
  }, 60000));
  std::printf("curseur : ping %lld, heure GNSS %lld µs, %.6f %.6f, profondeur %.2f m (lue %.2f m), %.0f kHz\n",
              cu["ping"].integer(), cu["t_gnss_us"].integer(), cu["position"]["lat"].num(), cu["position"]["lon"].num(),
              cu["depth_m"].num(), cu["pick_m"].num(), cu["f_khz"].num());
  CHECK(std::llabs(cu["t_log_us"].integer() - tm) <= 300000 && cu["t_gnss_us"].type() == Json::Number);
  CHECK(cu["alignment"].str() == "depth" && cu["position"]["transducer"].boolean());
  CHECK(std::fabs(cu["position"]["lat"].num()) > 1 && cu["depth_m"].num() > 1 && cu["pick_m"].num() > 1);
  CHECK(std::fabs(cu["depth_m"].num() - cu["pick_m"].num()) < 1.0);
  CHECK(std::fabs(cu["f_khz"].num() - 200) < 1e-9 && cu["lower_m"].num() > cu["upper_m"].num());
  // heure GNSS : heure du journal + décalage du recalage (dérive comprise), à moins d'une seconde
  CHECK(std::llabs(cu["t_gnss_us"].integer() - cu["t_log_us"].integer()) < 30000000LL);

  // ---- images
  std::string body, head;
  const auto q0 = std::chrono::steady_clock::now();
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 1600, 300, 0, bottom, "amber"), body, &head) == 200);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - q0).count();
  CHECK(head.find("image/png") != std::string::npos && IsEchoPng(body, 1600, 300));
  const service::EchoStats s1 = a.echogramStats();
  std::printf("écran 1600 × 300, journal entier (%lld s) : %zu octets, rendu %.1f ms, PNG %.1f ms, %llu pings lus, "
              "requête %.1f ms\n", (long long)((t1 - t0) / 1000000), body.size(), s1.lastRenderS * 1e3,
              s1.lastEncodeS * 1e3, (unsigned long long)s1.lastPings, ms);
  CHECK(s1.images == 1 && s1.cacheHits == 0 && body.size() < 400000);
  const std::string amber = body;
  // même demande : cache
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 1600, 300, 0, bottom, "amber"), body) == 200 && body == amber);
  CHECK(a.echogramStats().cacheHits == 1 && a.echogramStats().images == 1);
  // nuit, gris : autres palettes, mêmes pixels (taille du PNG voisine)
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 1600, 300, 0, bottom, "night"), body) == 200);
  CHECK(IsEchoPng(body, 1600, 300) && body != amber);
  CHECK(HttpGet(port, "GET", Url(id, 2, t0, t0 + 10000000, 400, 120, 0, bottom, "gray"), body) == 200);
  CHECK(IsEchoPng(body, 400, 120));
  // un écran de 10 s (zoom)
  CHECK(HttpGet(port, "GET", Url(id, 0, tm, tm + 10000000, 1600, 300, 0, bottom, "amber"), body) == 200);
  const service::EchoStats s2 = a.echogramStats();
  std::printf("écran 1600 × 300, 10 s : %zu octets, rendu %.1f ms, PNG %.1f ms, %llu pings lus\n", body.size(),
              s2.lastRenderS * 1e3, s2.lastEncodeS * 1e3, (unsigned long long)s2.lastPings);
  // échelle automatique sur la vue (T19j) : ordonnées des pings de [t0, t1] relues dans le journal ici (sans le
  // service), en-tête X-Echo-Range, même image qu'avec ces ordonnées données ; sondeur depuis 0 m
  {
    sonar::SonarLog sl;
    std::string lerr;
    CHECK(sl.Open(logPath, lerr) && sl.BuildIndex(lerr));
    auto expect = [&](int64_t a0, int64_t a1, double& top, double& bot) {
      bool first = true;
      for (uint32_t k : sl.ChannelFrames(0)) {
        const sonar::SonarFrame& f = sl.Frames()[k];
        const int64_t t = sonar::EchoTimeUs(sl, f);
        if (t < a0 || t > a1 || !(f.LowerM() > f.UpperM())) continue;
        top = first ? f.UpperM() : std::min(top, f.UpperM());
        bot = first ? f.LowerM() : std::max(bot, f.LowerM());
        first = false;
      }
      top = std::min(0.0, top);
      return !first;
    };
    auto headRange = [](const std::string& h, double& top, double& bot) {
      const size_t p = h.find("X-Echo-Range: ");
      return p != std::string::npos && std::sscanf(h.c_str() + p + 14, "%lf %lf", &top, &bot) == 2;
    };
    const int64_t step = (t1 - t0) / 8;
    double minBot = 1e9, maxBot = 0;
    for (int k = 0; k < 8; ++k) {
      const int64_t a0 = t0 + k * step, a1 = a0 + step;
      double et = 0, eb = 0, ht = 0, hb = 0;
      CHECK(expect(a0, a1, et, eb));
      CHECK(HttpGet(port, "GET", Url(id, 0, a0, a1, 400, 200, 0, 0, "amber") + "&auto=1", body, &head) == 200);
      CHECK(IsEchoPng(body, 400, 200) && headRange(head, ht, hb));
      CHECK(std::fabs(ht - et) < 1e-3 && std::fabs(hb - eb) < 1e-3 && hb <= bottom + 1e-3);
      minBot = std::min(minBot, hb);
      maxBot = std::max(maxBot, hb);
      if (k == 3) {  // même image que la demande à ces ordonnées
        std::string fixed;
        char q[64];
        std::snprintf(q, sizeof q, "%.4f", hb);
        CHECK(HttpGet(port, "GET", Url(id, 0, a0, a1, 400, 200, 0, std::atof(q), "amber"), fixed) == 200 && fixed == body);
      }
    }
    std::printf("échelle automatique sur 8 vues : bas de %.2f à %.2f m (journal entier %.2f m)\n", minBot, maxBot, bottom);
    double ht = 0, hb = 0;
    CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 400, 200, 0, 0, "amber") + "&auto=1", body, &head) == 200);
    CHECK(headRange(head, ht, hb) && ht == 0 && std::fabs(hb - bottom) < 1e-3);
    // sans auto : ordonnées demandées ; auto faux ou voie absente : refusé
    CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 400, 200, 2, 12, "amber"), body, &head) == 200);
    CHECK(headRange(head, ht, hb) && ht == 2 && hb == 12);
    CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 400, 200, 0, 0, "amber") + "&auto=2", body) == 400);
    CHECK(HttpGet(port, "GET", Url(id, 5, t0, t1, 400, 200, 0, 0, "amber") + "&auto=1", body) == 400);
  }
  // erreurs : demande invalide (400), session ou journal inconnus (404), voie absente (400)
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 0, 300, 0, bottom, "amber"), body) == 400);
  CHECK(HttpGet(port, "GET", Url(id, 0, t1, t0, 100, 300, 0, bottom, "amber"), body) == 400);
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 100, 300, 0, bottom, "rose"), body) == 400);
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 5000, 300, 0, bottom, "amber"), body) == 400);
  CHECK(HttpGet(port, "GET", "/echogram.png", body) == 400);
  CHECK(HttpGet(port, "GET", Url(id, 0, t0, t1, 100, 30, 0, bottom, "amber", "autre"), body) == 404);
  CHECK(HttpGet(port, "GET", Url("inconnu", 0, t0, t1, 100, 30, 0, bottom, "amber"), body) == 404);
  CHECK(body.find("journal inconnu") != std::string::npos);
  CHECK(HttpGet(port, "GET", Url(id, 5, t0, t1, 100, 30, 0, bottom, "amber"), body) == 400);
  CHECK(body.find("voie absente") != std::string::npos);
  std::printf("Service : journaux, voies, curseur, images, erreurs : OK\n");

  // ---- curseur partagé (T16)
  {
    constexpr double kDegM = 111194.92664;
    const auto ms = [](std::chrono::steady_clock::time_point t) {
      return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    };
    // « BathyView » : client du direct abonné à « cursor » ; le dernier curseur (celui de P) arrive après le status
    c2::Client bv;
    c2::ClientOptions co;
    co.host = "127.0.0.1";
    co.port = port;
    co.version = "essai";
    co.clientId = "bbbbbbbb-0000-4000-8000-000000000000";
    co.retryMs = 200;
    co.subscribe = {"status", "cursor"};
    bv.start(co);
    if (!WaitFor([&] { return bv.view().state == c2::LinkState::Connected; }))
      std::printf("client : état %d, erreur %s\n", static_cast<int>(bv.view().state), bv.view().error.c_str());
    CHECK(bv.view().state == c2::LinkState::Connected);
    CHECK(WaitFor([&] { return bv.view().hasCursor; }));
    c2::ClientView v = bv.view();
    CHECK(v.cursor.origin == "echogram" && v.cursor.ping == cu["ping"].integer() && v.cursor.session == "session");
    CHECK(v.cursor.hasSimulated && v.cursor.simulated && v.cursor.file == "hds.sl2" && v.cursor.req < 0);
    // une autre page abonnée à « cursor »
    RawClient P2;
    CHECK(P2.connect(port) && P2.hello({"cursor"}));
    CHECK(WaitFor([&] { return P2.find("cursor") >= 0; }));  // dernier curseur, à elle aussi
    // clic dans la page P2 : réponse à P2, poussé à BathyView (pas à P2)
    const size_t p2Before = P2.count();
    const uint64_t ch0 = bv.view().cursorChanges;
    const int64_t tc = t0 + (t1 - t0) / 3;
    const auto c0 = std::chrono::steady_clock::now();
    P2.ws.sendText(R"({"type":"sonar_cursor","proto":"2.1","req":9001,"session":"session","log":")" + id +
                   R"(","channel":0,"t_us":)" + std::to_string(tc) + "}");
    CHECK(WaitFast([&] { return bv.view().cursorChanges > ch0; }));
    const double pushMs = ms(c0);
    CHECK(WaitFor([&] { return P2.find("sonar_cursor", p2Before) >= 0; }));
    Json rc;
    {
      std::string e;
      CHECK(Json::Parse(P2.at(P2.find("sonar_cursor", p2Before)), rc, e));
    }
    v = bv.view();
    CHECK(rc["type"].str() == "sonar_cursor" && v.cursor.ping == rc["ping"].integer());
    CHECK(rc["position"]["source"].str() == "hydrobridge" && v.cursor.positionSource == "hydrobridge");
    CHECK(std::fabs(v.cursor.lat - rc["position"]["lat"].num()) < 1e-9 && v.cursor.tGnssUs == rc["t_gnss_us"].integer());
    CHECK(rc["simulated"].boolean() && rc["file"].str() == "hds.sl2");
    CHECK(P2.find("cursor", p2Before) < 0);  // le demandeur n'a que sa réponse
    std::printf("clic dans la page → curseur reçu par le client de la carte : %.1f ms\n", pushMs);

    // demande de la carte : à 2 m au nord d'un ping, rayon 30 m
    const double la = rc["position"]["lat"].num(), lo = rc["position"]["lon"].num();
    const size_t p2b = P2.count();
    auto q0 = std::chrono::steady_clock::now();
    const int64_t rq1 = bv.requestCursorAt(la + 2.0 / kDegM, lo, 30, "session");
    CHECK(rq1 > 0);
    CHECK(WaitFast([&] { return P2.find("cursor", p2b, "\"origin\":\"map\"") >= 0; }));
    const double pageMs = ms(q0);  // demande de la carte → curseur reçu par la page
    CHECK(WaitFor([&] { return !bv.view().cursorPending; }));
    const double firstMs = bv.view().cursorRttMs;
    v = bv.view();
    CHECK(v.cursorErrorCode.empty() && v.cursor.origin == "map" && v.cursor.req == rq1);
    CHECK(v.cursor.distanceM <= 2.0 + 1e-6 && v.cursor.positionSource == "hydrobridge" && v.cursor.channel == 0);
    {  // distance donnée = distance du point demandé à la position rendue
      const double dy = (v.cursor.lat - (la + 2.0 / kDegM)) * kDegM;
      const double dx = (v.cursor.lon - lo) * kDegM * std::cos(la * 3.14159265358979323846 / 180);
      CHECK(std::fabs(std::sqrt(dx * dx + dy * dy) - v.cursor.distanceM) < 0.02);
    }
    // la page P2 reçoit le curseur de la carte (sans req)
    CHECK(WaitFor([&] { return P2.find("cursor", p2b, "\"origin\":\"map\"") >= 0; }));
    {
      Json pj;
      std::string e;
      CHECK(Json::Parse(P2.at(P2.find("cursor", p2b, "\"origin\":\"map\"")), pj, e));
      CHECK(!pj.has("req") && pj["ping"].integer() == v.cursor.ping && pj["log"].str() == id);
    }
    const service::EchoStats es = a.echogramStats();
    std::printf("carte → ping le plus proche (1re demande, route comprise) : %.1f ms aller-retour, %.1f ms jusqu'à la "
                "page ; route %llu points en %.1f ms ; recherche %.1f ms ; ping %lld à %.2f m\n", firstMs, pageMs,
                (unsigned long long)es.lastRoutePoints, es.lastRouteS * 1e3, es.lastCursorAtS * 1e3,
                (long long)v.cursor.ping, v.cursor.distanceM);
    CHECK(es.routes == 1 && es.lastRoutePoints > 100);
    // au ping même : distance nulle ; route gardée ; mesure sur 20 demandes
    double sum = 0, worst = 0;
    for (int k = 0; k < 20; ++k) {
      q0 = std::chrono::steady_clock::now();
      const int64_t rq = bv.requestCursorAt(la, lo, 30);  // sans session : celle par défaut
      CHECK(WaitFast([&] { return !bv.view().cursorPending && bv.view().cursorReq == rq; }));
      const double d = ms(q0);
      sum += d;
      worst = std::max(worst, d);
    }
    v = bv.view();
    CHECK(v.cursorErrorCode.empty() && v.cursor.distanceM < 0.01 && a.echogramStats().routes == 1);
    std::printf("carte → ping le plus proche (route gardée) : %.2f ms en moyenne, %.2f ms au pire (20 demandes) ; "
                "aller-retour du client %.2f ms\n", sum / 20, worst, v.cursorRttMs);
    // trop loin : not_found / no_ping ; le curseur précédent reste
    bv.requestCursorAt(la + 0.01, lo, 50);
    CHECK(WaitFor([&] { return !bv.view().cursorPending; }));
    v = bv.view();
    CHECK(v.cursorErrorCode == "not_found" && v.cursorErrorReason == "no_ping" && v.hasCursor);
    CHECK(v.cursorError.find("aucun ping à moins de 50 m") != std::string::npos);
    // session inconnue : session par défaut
    bv.requestCursorAt(la, lo, 30, "autre");
    CHECK(WaitFor([&] { return !bv.view().cursorPending; }));
    CHECK(bv.view().cursorErrorCode.empty() && bv.view().cursor.session == "session");
    // demandes invalides (rayon, position)
    const Json i1 = P2.call("cursor_at", R"("lat":95,"lon":0,"radius_m":10)");
    const Json i2 = P2.call("cursor_at", R"("lat":48,"lon":-4,"radius_m":0)");
    CHECK(i1["code"].str() == "invalid" && i2["code"].str() == "invalid");
    // effacement par la page : BathyView n'a plus de curseur ; un nouveau client n'en reçoit pas
    const Json cl = P2.call("cursor_clear");
    CHECK(cl["type"].str() == "cursor_clear_ok");
    CHECK(WaitFor([&] { return !bv.view().hasCursor; }));
    RawClient P3;
    CHECK(P3.connect(port) && P3.hello({"cursor", "status"}));
    CHECK(WaitFor([&] { return P3.find("status") >= 0; }));
    SleepMs(300);
    CHECK(P3.find("cursor") < 0);
    P3.ws.close();
    P2.ws.close();
    bv.stop();
  }
  std::printf("Curseur partagé : OK\n");
  P.ws.close();
  a.stop();

  // ---- journal déplacé : signalé introuvable dans la liste, image 404
  {
    std::error_code ec;
    fs::rename(fs::u8path(log), logs / "ailleurs.sl2", ec);  // journal fermé par a.stop()
    CHECK(!ec);
  }
  // ---- journaux Humminbird (.DAT et dossier des .SON) et Garmin (.RSD) de T19f : recette (décalage imposé : ces
  // petits journaux de contrôle n'ont pas la route de la session), liste, voies, image, dossier des .SON déplacé
  std::vector<std::pair<std::string, std::string>> others;  // id, format
  for (const std::string& src : otherLogs) {
    const fs::path s0 = fs::u8path(src);
    fs::copy_file(s0, logs / s0.filename(), fs::copy_options::overwrite_existing);
    if (fs::is_directory(s0.parent_path() / s0.stem())) {
      std::error_code ec;
      fs::remove_all(logs / s0.stem(), ec);
      fs::copy(s0.parent_path() / s0.stem(), logs / s0.stem(), fs::copy_options::recursive);
    }
    const CliRun r = Cli({sess.u8string(), (logs / s0.filename()).u8string(), "--decalage", "0"});
    CHECK(r.code == 0);
    others.push_back({s0.stem().u8string() + "_SIMULATION", s0.extension().u8string() == ".RSD" ? "RSD" : "Humminbird"});
  }
  {
    app::App b;
    CHECK(b.start(o, errs));
    RawClient Q;
    CHECK(Q.connect(b.port()) && Q.hello({}));
    Json x = Q.call("sonar_logs");
    CHECK(x["logs"].size() == 1 + others.size());
    for (size_t k = 0; k < x["logs"].size(); ++k)
      if (x["logs"][k]["id"].str() == id) CHECK(!x["logs"][k]["found"].boolean());
    CHECK(HttpGet(b.port(), "GET", Url(id, 0, t0, t1, 100, 30, 0, bottom, "amber"), body) == 404);
    CHECK(body.find("introuvable") != std::string::npos);
    // curseur de la carte : aucun journal retrouvé (T16)
    if (others.empty()) {
      const Json nf = Q.call("cursor_at", R"("lat":48,"lon":-4,"radius_m":50)");
      CHECK(nf["code"].str() == "not_found" && nf["reason"].str() == "no_logs");
    }
    for (const auto& ot : others) {
      const Json* e = nullptr;
      for (size_t k = 0; k < x["logs"].size(); ++k)
        if (x["logs"][k]["id"].str() == ot.first) e = &x["logs"][k];
      CHECK(e && (*e)["found"].boolean() && (*e)["format"].str() == ot.second && (*e)["simulated"].boolean());
      const Json lg = Q.call("sonar_log", R"("session":"session","log":")" + ot.first + "\"");
      CHECK(lg["type"].str() == "sonar_log" && lg["channels"].size() == 4);
      CHECK(std::fabs(lg["channels"][size_t(0)]["f_khz"].num() - 200) < 1e-9);
      CHECK(lg["channels"][size_t(3)]["channel"].integer() == 5);
      const int64_t a0 = lg["t0_us"].integer(), a1 = lg["t1_us"].integer();
      CHECK(HttpGet(b.port(), "GET", Url(ot.first, 0, a0, a1 + 1, 200, 100, 0, 20, "amber"), body) == 200);
      CHECK(IsEchoPng(body, 200, 100));
      CHECK(HttpGet(b.port(), "GET", Url(ot.first, 5, a0, a1 + 1, 200, 100, -4, 4, "gray"), body) == 200);
      // clic dans la fauchée de la voie 5 (A-VALIDER Q66 b 1) : à mi-portée à bâbord du ping du milieu, loin du
      // rayon ; cap tiré des positions du premier et du dernier ping (petits journaux : route de quelques mètres)
      {
        constexpr double kDegM = 111194.92664;
        auto at = [&](int64_t t, Json& c) {
          c = Q.call("sonar_cursor", R"("session":"session","log":")" + ot.first + R"(","channel":5,"t_us":)" +
                                         std::to_string(t));
          return c["type"].str() == "sonar_cursor" && c["position"].has("lat");
        };
        const int64_t am = a0 + (a1 - a0) / 2, da = (a1 - a0) / 2;
        Json cb, cm, ca;
        // positions définitives : navigation de la session lue (sinon « pending », position du journal en attendant)
        for (int k = 0; k < 100; ++k) {
          CHECK(at(am - da, cb) && at(am, cm) && at(am + da, ca));
          const std::string src = cm["position"]["source"].str();
          if (src != "pending" && src != "log_pending") break;
          SleepMs(100);
        }
        const double la = cm["position"]["lat"].num(), lo = cm["position"]["lon"].num();
        const double kx = kDegM * std::cos(la * 3.14159265358979323846 / 180);
        const double hx = (ca["position"]["lon"].num() - cb["position"]["lon"].num()) * kx,
                     hy = (ca["position"]["lat"].num() - cb["position"]["lat"].num()) * kDegM, hn = std::hypot(hx, hy);
        const double half = 0.25 * (cm["lower_m"].num() - cm["upper_m"].num());  // mi-portée d'un bord
        if (hn > 2 && half > 1) {
          char rq[200];
          std::snprintf(rq, sizeof rq, R"("lat":%.10f,"lon":%.10f,"radius_m":1,"session":"session")",
                        la + half * (hx / hn) / kDegM, lo - half * (hy / hn) / kx);
          const Json f = Q.call("cursor_at", rq);
          std::printf("  %s : clic à %.1f m à bâbord (fauchée) → %s voie %lld à %.2f m %s %s\n", ot.first.c_str(), half,
                      f["log"].str().c_str(), (long long)f["channel"].integer(), f["distance_m"].num(),
                      f["code"].str().c_str(), f["message"].str().c_str());
          CHECK(f["type"].str() == "cursor" && f["channel"].integer() == 5 && std::fabs(f["distance_m"].num() - half) < 2);
        } else {
          std::printf("  %s : route de %.1f m, image de %.1f à %.1f m : fauchée non essayée\n", ot.first.c_str(), hn,
                      cm["upper_m"].num(), cm["lower_m"].num());
        }
      }
      std::printf("  %s (%s) : %zu voies, image : OK\n", ot.first.c_str(), ot.second.c_str(),
                  lg["channels"].size());
    }
    Q.ws.close();
    b.stop();
  }
  std::printf("Journal déplacé : OK\n");
  // Humminbird sans son dossier de .SON : introuvable (la taille de la recette couvre tous ses fichiers)
  for (const std::string& src : otherLogs) {
    const fs::path s0 = fs::u8path(src);
    if (s0.extension().u8string() == ".RSD") continue;
    std::error_code ec;
    fs::rename(logs / s0.stem(), logs / (s0.stem().u8string() + "_ailleurs"), ec);
    CHECK(!ec);
    app::App b;
    CHECK(b.start(o, errs));
    RawClient Q;
    CHECK(Q.connect(b.port()) && Q.hello({}));
    const Json x = Q.call("sonar_logs");
    bool seen = false;
    for (size_t k = 0; k < x["logs"].size(); ++k)
      if (x["logs"][k]["id"].str() == s0.stem().u8string() + "_SIMULATION") {
        seen = true;
        CHECK(!x["logs"][k]["found"].boolean());
      }
    CHECK(seen);
    Q.ws.close();
    b.stop();
    std::printf("Humminbird sans le dossier des .SON : introuvable : OK\n");
  }
  // journaux remis en place : session gardée par --garder lisible en entier (page essayée à la main, T19j)
  {
    std::error_code ec;
    fs::rename(logs / "ailleurs.sl2", fs::u8path(log), ec);
    CHECK(!ec);
    for (const std::string& src : otherLogs) {
      const fs::path s0 = fs::u8path(src);
      if (s0.extension().u8string() == ".RSD") continue;
      fs::rename(logs / (s0.stem().u8string() + "_ailleurs"), logs / s0.stem(), ec);
      CHECK(!ec);
    }
  }
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, logPath;
  std::vector<std::string> otherLogs;  // T19f : --autre <journal .DAT | .RSD>, répétable
  bool keep = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--garder") {
      keep = true;
      continue;
    }
    if (i + 1 >= args.size()) break;
    if (args[i] == "--dir") dir = args[++i];
    else if (args[i] == "--capture") capture = args[++i];
    else if (args[i] == "--log") logPath = args[++i];
    else if (args[i] == "--autre") otherLogs.push_back(args[++i]);
  }
  if (dir.empty() || capture.empty() || logPath.empty()) {
    std::printf("usage : test_echogram --dir <d> --capture <c> --log <j> [--autre <journal>]… [--garder]\n");
    return 2;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  const int r = Test(base, capture, logPath, otherLogs);
  if (r == 0) {
    if (!keep) fs::remove_all(base, ec);  // --garder : session et configuration gardées (page essayée à la main)
    std::printf("Tous les essais de l'échogramme réussis\n");
  }
  return r;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) a.push_back(fs::path(argv[i]).u8string());
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
