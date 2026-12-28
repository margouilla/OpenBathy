// OpenBathy - HydroBridge : essais du service autonome (T05a)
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

// Usage : test_app --dir <dossier> --capture <hydrosim_nmea0183.tsv> --web <apps/hydrobridge/web>
//                 [--exe <hydrobridge>] [--n2k <hydrosim_n2k_t09.tsv>]
// 1. Briques : Format, fichiers remplacés d'un coup, lecture / écriture / refus de la configuration (messages
//    traduits), appairage (code faux, blocage, jeton, révocation, nouveau code), en-tête Origin.
// 2. Premier lancement : configuration, identifiant d'installation et code créés ; identifiant stable.
// 3. Service en marche (dans le processus), capture HydroSim (données SIMULÉES, jamais DATAtest) rejouée en UDP :
//    état et sondes lus sans code ; commandes refusées sans appairage ; appairage ; fin et début d'enregistrement
//    (dossier par session, brut complet, sondes de la session finie encore servies) ; réglages refusés / appliqués
//    (nouvelle session, Q23) ; révocation ; nouveau code ; page web (fichiers servis identiques à web/,
//    types, en-têtes, /lang.json) ; whoami ; redémarrage : identifiant et jeton gardés,
//    machine locale sans code (Q24).
// 3 b. Détails traduits à l'affichage (io/Message.h, A-VALIDER Q45 b) : modèles, texte brut, erreurs de
//    bathycore::net, messages du système, imbrication, dans les trois langues.
// 4. Exécutable `hydrobridge` lancé par l'essai : page, WebSocket, arrêt propre (Ctrl+Break sous Windows, SIGTERM
//    ailleurs) avec un brut complet.

#include "app/App.h"
#include "app/Config.h"
#include "app/Lang.h"
#include "app/Pairing.h"
#include "io/Message.h"
#include "io/RawReader.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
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
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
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
using util::Json;
using namespace hb;

namespace {

constexpr int64_t S = 1000000000LL;

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
// Étapes, affichées aussitôt (sortie sans tampon, voir Run) : la dernière ligne situe un plantage. Stage, déclaré en
// tête d'un essai, est détruit en dernier : « fin » n'apparaît qu'une fois le service et les clients détruits.
void Step(const char* text) {
  static const int64_t t0 = MonoNs();
  std::printf("[%6.2f s] %s\n", static_cast<double>(MonoNs() - t0) / 1e9, text);
}
struct Stage {
  std::string name;
  explicit Stage(const char* n) : name(n) { Step((name + " : début").c_str()); }
  ~Stage() { Step((name + " : fin").c_str()); }
};
bool WaitFor(const std::function<bool()>& f, int ms = 15000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    SleepMs(10);
  }
  return f();
}

std::string ReadFile(const fs::path& p) {
  std::string s;
  util::ReadWholeFile(p.u8string(), s);
  return s;
}
bool WriteFile(const fs::path& p, const std::string& s) {
  std::string e;
  return util::WriteFileReplace(p.u8string(), s, e);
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

// Port libre (tiré par le système puis relâché)
int FreePort(int type) {
  Sock s = socket(AF_INET, type, 0);
  sockaddr_in a = Loopback(0);
  int port = 0;
  if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0) {
    socklen_t n = sizeof a;
    if (getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0) port = ntohs(a.sin_port);
  }
  CloseSock(s);
  return port;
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

// ---------------------------------------------------------------- capture HydroSim
struct Line {
  double t = 0;
  std::string output;
  std::string bytes;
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

// Rejoue les `seconds` premières secondes simulées (accélérées `speed` fois) : gnss0183 → gPort, sonde0183 → sPort
void Replay(const std::vector<Line>& cap, double seconds, double speed, int gPort, int sPort) {
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  const sockaddr_in toG = Loopback(gPort), toS = Loopback(sPort);
  const int64_t t0 = MonoNs();
  for (const Line& l : cap) {
    if (l.t > seconds) break;
    const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / speed);
    while (MonoNs() < at) SleepMs(1);
    const sockaddr_in& to = l.output == "gnss0183" ? toG : toS;
    sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
           sizeof to);
  }
  CloseSock(udp);
}

// Fichiers du brut d'un dossier de session
std::vector<fs::path> RawFiles(const fs::path& dir) {
  std::vector<fs::path> v;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().filename().u8string().find(".hbr.mcap") != std::string::npos) v.push_back(e.path());
  return v;
}
bool HasHbj(const fs::path& dir) {
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().extension() == ".hbj") return true;
  return false;
}

// Configuration d'essai : deux connexions UDP sur des ports tirés par le système, page sur 127.0.0.1
app::AppConfig TestConfig(const fs::path& data, int wsPort, int gPort = 0, int sPort = 0) {
  app::AppConfig c;
  c.language = "fr";
  c.dataDir = data.u8string();
  c.recordAtStart = true;
  c.simulation = true;
  c.netAddress = "127.0.0.1";
  c.netPort = wsPort;
  io::ConnectionConfig g;
  g.name = "gnss";
  g.kind = io::ConnectionKind::Udp;
  g.address = "127.0.0.1";
  g.port = gPort;
  io::ConnectionConfig s = g;
  s.name = "sonde";
  s.port = sPort;
  c.connections = {g, s};
  c.forward.enabled = false;  // rien vers un OpenCPN ouvert pendant les essais
  return c;
}

// ================================================================ 1. briques
int TestBricks(const fs::path& dir) {
  const Stage stage("briques");
  // Format
  CHECK(util::Format("a {0} b {1} {0} {{x} {2}", {"1", "2"}) == "a 1 b 2 1 {x} {2}");
  // fichier remplacé d'un coup
  const fs::path f = dir / "remplace.txt";
  CHECK(WriteFile(f, "un"));
  CHECK(WriteFile(f, "deux"));
  CHECK(ReadFile(f) == "deux");
  CHECK(!fs::exists(dir / "remplace.txt.tmp"));
  std::string e;
  CHECK(!util::WriteFileReplace((dir / "absent" / "x.txt").u8string(), "x", e) && !e.empty());

  // configuration : défaut relu identique
  const app::AppConfig d = app::DefaultConfig((dir / util::U8Path("données")).u8string(), "fr");
  CHECK(d.connections.size() == 1 && d.connections[0].port == 10110 && d.connections[0].address.empty());
  CHECK(d.forward.enabled && d.forward.address == "127.0.0.1" && d.forward.port == 10111);
  CHECK(d.netPort == 10120 && d.netAddress.empty() && d.recordAtStart && !d.simulation);
  const std::string dj = app::ConfigToJson(d, true);
  app::AppConfig r;
  std::vector<std::string> errs;
  CHECK(app::ParseConfig(dj, r, errs));
  CHECK(app::ConfigToJson(r, true) == dj);
  CHECK(dj.find("install") == std::string::npos);  // aucun identifiant dans la configuration

  // réglages refusés, un message par erreur
  auto refused = [&](const std::string& text, const std::string& expect) {
    app::AppConfig x;
    std::vector<std::string> er;
    if (app::ParseConfig(text, x, er)) return false;
    for (const auto& m : er)
      if (m.find(expect) != std::string::npos) return true;
    for (const auto& m : er) std::printf("  (message : %s)\n", m.c_str());
    return false;
  };
  const std::string head = R"({"format":"hydrobridge-config/1","data_dir":"x",)";
  CHECK(refused(head + R"("couleur":1})", "clé inconnue : couleur"));
  CHECK(refused(head + R"("network":{"port":70000}})", "network.port : 70000 hors limites"));
  CHECK(refused(head + R"("connections":[{"name":"a b","kind":"udp","port":1}]})", "nom de connexion invalide"));
  CHECK(refused(head + R"("connections":[{"name":"a","kind":"radio"}]})", "connections[0].kind"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":"x"}]})", "connections[0].port : nombre attendu"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":5000},{"name":"a","port":5001}]})", "en double"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":5000},{"name":"b","port":5000}]})", "même port UDP"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":10110}],"forward":{"port":10110}})", "renvoi refusé"));
  CHECK(refused(head + R"("sounders":[{"key":"z/SD","transducer_depth_m":0.5}]})", "connexion inconnue « z »"));
  CHECK(refused(head + R"("language":"de"})", "language"));
  CHECK(refused(R"({"format":"autre/1","data_dir":"x"})", "format"));
  CHECK(refused("{", "JSON illisible"));
  CHECK(refused(R"({"format":"hydrobridge-config/1"})", "data_dir"));
  // messages traduits (A-VALIDER Q25)
  app::SetLanguage(app::Language::En);
  CHECK(refused(head + R"("couleur":1})", "unknown key: couleur"));
  app::SetLanguage(app::Language::Fr);
  // réglages lus par-dessus la configuration courante (set_config)
  {
    Json j;
    CHECK(Json::Parse(R"({"sounders":[{"key":"nmea/SD","transducer_depth_m":0.4}]})", j, e));
    app::AppConfig n;
    errs.clear();
    CHECK(app::ConfigFromJson(j, d, n, errs));
    CHECK(n.dataDir == d.dataDir && n.connections.size() == 1 && n.sounders.size() == 1);
  }
  // corrections navire (T08, A-VALIDER Q34 b) : décalage, cap / assiette, variante de $PASHR
  {
    const std::string t = head + R"("connections":[{"name":"nmea","port":10110,"pashr":"sbg"}],)"
                                 R"("sounders":[{"key":"nmea/SD","transducer_depth_m":0.6,"offset_m":[1.0,0.3,3.8]}],)"
                                 R"("attitude":{"heading":"auto","attitude":"none","heave":"auto"}})";
    app::AppConfig x;
    errs.clear();
    CHECK(app::ParseConfig(t, x, errs));
    CHECK(x.sounders.size() == 1 && x.sounders[0].offsetM[0] == 1.0 && x.sounders[0].offsetM[2] == 3.8);
    CHECK(x.useHeading && !x.useAttitude && x.useHeave && x.pashrVariant.at("nmea") == "sbg");
    const std::string back = app::ConfigToJson(x, true);
    app::AppConfig y;
    CHECK(app::ParseConfig(back, y, errs) && app::ConfigToJson(y, true) == back);  // aller-retour
    CHECK(back.find("\"pashr\": \"sbg\"") != std::string::npos);
    const process::RecipeOptions ro = app::RecipeFromConfig(x);
    CHECK(ro.transducerDepth.at("nmea/SD") == 0.6 && ro.offset.at("nmea/SD")[1] == 0.3 && !ro.useAttitude);
    CHECK(ro.pashrVariant.at("nmea") == "sbg");
    // décalage nul : pas de correction dans la recette ; valeurs par défaut écrites
    CHECK(app::RecipeFromConfig(d).offset.empty());
    CHECK(dj.find("\"attitude\": {") != std::string::npos);
    // registre du brut : configuration sans dossier ni langue, ou registre d'une autre forme
    bool isCfg = false;
    app::AppConfig rc;
    CHECK(app::RegistryConfig(app::ConfigToJson(x, false, false, false), rc, isCfg, errs) && isCfg);
    CHECK(rc.pashrVariant.at("nmea") == "sbg" && rc.sounders[0].offsetM[1] == 0.3);
    CHECK(app::RegistryConfig(R"({"schema":"hydrosim-set/1"})", rc, isCfg, errs) && !isCfg && rc.sounders.empty());
    errs.clear();
    CHECK(!app::RegistryConfig(R"({"format":"hydrobridge-config/1","sounders":3})", rc, isCfg, errs) && isCfg);
  }
  CHECK(refused(head + R"("connections":[{"name":"a","port":5000,"pashr":"trimble"}]})",
                "connections[0].pashr : « novatel », « sbg » ou « sbg_wassp » attendu"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":5000}],"sounders":[{"key":"a","transducer_depth_m":0.5,)"
                       R"("offset_m":[1,2]}]})", "sounders[0].offset_m : trois nombres attendus"));
  CHECK(refused(head + R"("connections":[{"name":"a","port":5000}],"sounders":[{"key":"a","transducer_depth_m":0.5,)"
                       R"("offset_m":[1,2,60]}]})", "sounders[0].offset_m : 60 hors limites"));
  CHECK(refused(head + R"("attitude":{"heading":"oui"}})", "attitude.heading : « auto » ou « none » attendu"));
  CHECK(refused(head + R"("attitude":{"roulis":"auto"}})", "clé inconnue : attitude.roulis"));
  // NMEA 2000 (T09b, A-VALIDER Q36) : format relu, sondeur « <connexion>/<adresse> », jamais de renvoi
  {
    const std::string n2k = head + R"("connections":[{"name":"n2k","port":1457,"format":"yd_raw"},)"
                                   R"({"name":"nmea","port":10110}],)";
    app::AppConfig x;
    errs.clear();
    CHECK(app::ParseConfig(n2k + R"("sounders":[{"key":"n2k/35","transducer_depth_m":0.4},)"
                                 R"({"key":"n2k","transducer_depth_m":0.3}]})", x, errs));
    CHECK(x.connections[0].format == io::ConnectionFormat::YdRaw &&
          x.connections[1].format == io::ConnectionFormat::Nmea0183);
    const std::string back = app::ConfigToJson(x, true);
    CHECK(back.find("\"format\": \"yd_raw\"") != std::string::npos);
    app::AppConfig y;
    CHECK(app::ParseConfig(back, y, errs) && app::ConfigToJson(y, true) == back);
    for (const char* k : {"n2k/252", "n2k/035", "n2k/SD", "n2k/", "n2k/-1"})
      CHECK(refused(n2k + R"("sounders":[{"key":")" + k + R"(","transducer_depth_m":0.4}]})",
                    "adresse NMEA 2000 de 0 à 251 attendue après « n2k/ »"));
    CHECK(refused(n2k + R"("forward":{"enabled":true,"filters":[{"connection":"n2k","select":"all"}]}})",
                  "la connexion NMEA 2000 « n2k » n'est jamais renvoyée"));
    errs.clear();
    CHECK(app::ParseConfig(n2k + R"("sounders":[{"key":"nmea/SD","transducer_depth_m":0.4}],)"
                                 R"("forward":{"enabled":true,"filters":[{"connection":"nmea","select":"none"}]}})",
                           x, errs));
  }

  // appairage
  const fs::path pd = dir / "appairage";
  fs::create_directories(pd);
  app::Pairing p;
  CHECK(p.load(pd.u8string(), e));
  const std::string code = p.code();
  CHECK(code.size() == 6 && code.find_first_not_of("0123456789") == std::string::npos);
  CHECK(ReadFile(pd / "appairage-code.txt") == code + "\n");
  p.setLimits(5, S / 4);
  app::PairedDevice dev;
  std::string token;
  const std::string wrong = code == "000000" ? "111111" : "000000";
  for (int i = 0; i < 5; ++i) CHECK(p.pair(wrong, "", MonoNs(), dev, token, e) == app::Pairing::Result::Wrong);
  CHECK(p.pair(code, "", MonoNs(), dev, token, e) == app::Pairing::Result::Blocked);  // même le bon code
  CHECK(p.blockedSeconds(MonoNs()) >= 1);
  SleepMs(300);
  CHECK(p.pair(code, "", MonoNs(), dev, token, e) == app::Pairing::Result::Ok);
  CHECK(dev.name == "Appareil 1" && token.size() == 64);
  CHECK(ReadFile(pd / "appairage.json").find(token) == std::string::npos);  // seule l'empreinte est gardée
  CHECK(p.check(token) && !p.check(std::string(64, '0')));
  app::Pairing p2;  // relu sur le disque
  CHECK(p2.load(pd.u8string(), e) && p2.code() == code && p2.check(token));
  CHECK(p2.newCode(e) && p2.code() != code && p2.check(token));  // nouveau code : appairages gardés
  CHECK(p2.unpair(dev.id, e) && !p2.check(token));
  CHECK(!p2.unpair(dev.id, e));
  CHECK(WriteFile(pd / "appairage-code.txt", " 424242\r\n"));  // code écrit à la main
  app::Pairing p3;
  CHECK(p3.load(pd.u8string(), e) && p3.code() == "424242");

  // en-tête Origin
  CHECK(app::OriginAllowed("", "x"));
  CHECK(app::OriginAllowed("http://192.168.4.1:10120", "192.168.4.1:10120"));
  CHECK(app::OriginAllowed("HTTP://Localhost:10120", "localhost:10120"));
  CHECK(!app::OriginAllowed("http://exemple.org", "192.168.4.1:10120"));
  CHECK(!app::OriginAllowed("http://192.168.4.1:10120", ""));
  std::printf("briques : OK\n");
  return 0;
}

// ================================================================ 2. premier lancement
int TestFirstLaunch(const fs::path& dir) {
  const Stage stage("premier lancement");
  const fs::path conf = dir / "premier" / "conf";
  const fs::path data = dir / "premier" / util::U8Path("données");
  app::AppOptions o;
  o.configPath = (conf / "hydrobridge.json").u8string();
  o.defaultDataDir = data.u8string();
  o.hbVersion = "0.0.0-essai";
  std::string id1;
  {
    app::App a;
    std::vector<std::string> errs;
    // ports par défaut (10120, 10110) peut-être occupés sur ce poste : seuls les fichiers créés comptent
    const bool started = a.start(o, errs);
    if (!started)
      for (const auto& m : errs) std::printf("  (premier lancement sans service : %s)\n", m.c_str());
    a.stop();
  }
  app::AppConfig c;
  std::vector<std::string> errs;
  CHECK(app::ParseConfig(ReadFile(conf / "hydrobridge.json"), c, errs));
  CHECK(app::ConfigToJson(c, false) ==
        app::ConfigToJson(app::DefaultConfig(data.u8string(), app::LanguageCode(app::SystemLanguage())), false));
  Json j;
  std::string e;
  CHECK(Json::Parse(ReadFile(conf / "installation.json"), j, e));
  id1 = j["install_id"].str();
  util::Uuid u;
  CHECK(util::Uuid::Parse(id1, u) && !u.isNil());
  CHECK(ReadFile(conf / "appairage-code.txt").size() == 7);
  // configuration mal écrite : refusée, fichier intact
  const std::string bad = R"({"format":"hydrobridge-config/1","data_dir":"x","couleur":1})";
  CHECK(WriteFile(conf / "hydrobridge.json", bad));
  {
    app::App a;
    errs.clear();
    CHECK(!a.start(o, errs));
    CHECK(errs.size() >= 2 && errs[1].find("couleur") != std::string::npos);
  }
  CHECK(ReadFile(conf / "hydrobridge.json") == bad);
  CHECK(Json::Parse(ReadFile(conf / "installation.json"), j, e) && j["install_id"].str() == id1);
  std::printf("premier lancement : OK\n");
  return 0;
}

// ================================================================ 4. NMEA 2000 dans l'état (T09b)
// Capture HydroSim T09 (sortie YD RAW, données simulées) rejouée vers une connexion UDP `yd_raw` : compteurs,
// appareils vus (adresse, modèle 126996, simulé, PGN reçus), sources de la recette nommées par PGN, appareil qui
// change d'adresse (Address Claim du DST810 rejoué à l'adresse 36), connexion jamais renvoyée. T10b : horloge de la
// recette (heure GNSS, repères), latences appliquées, écarts entre chemins (liste, vide : un seul sondeur).
int TestN2kState(const fs::path& dir, const std::vector<Line>& cap) {
  const Stage stage("état NMEA 2000");
  const fs::path conf = dir / "n2k" / "conf";
  const fs::path data = dir / "n2k" / util::U8Path("données");
  fs::create_directories(conf);
  app::AppConfig c = TestConfig(data, 0);
  c.connections.resize(1);
  c.connections[0].name = "n2k";
  c.connections[0].format = io::ConnectionFormat::YdRaw;
  c.forward.enabled = true;  // activé, mais la connexion NMEA 2000 n'est pas proposée
  c.forward.port = 9;        // port « discard » : rien n'est envoyé de toute façon
  app::SounderSetting sd;
  sd.key = "n2k/35";
  sd.transducerDepthM = 0.5;
  sd.latencyS = 0.2;
  c.sounders = {sd};
  c.connectionLatencyS["n2k"] = 0.05;
  const fs::path cpath = conf / "hydrobridge.json";
  CHECK(WriteFile(cpath, app::ConfigToJson(c, true)));
  app::AppOptions o;
  o.configPath = cpath.u8string();
  o.hbVersion = "0.0.0-essai";
  o.stateEveryNs = S / 5;
  o.print = [](const std::string&) {};
  app::App a;
  std::vector<std::string> errs;
  CHECK(a.start(o, errs));
  int port = 0;
  CHECK(WaitFor([&] {
    for (const auto& x : a.connections())
      if (x.name == "n2k") port = x.localPort;
    return port > 0;
  }));
  // une trame CAN par datagramme, comme une passerelle Yacht Devices en UDP ; 12 s simulées ×8
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  const sockaddr_in to = Loopback(port);
  const auto sendLines = [&](const std::string& b) {
    size_t p = 0;
    while (p < b.size()) {
      const size_t q = b.find('\n', p) + 1;
      sendto(udp, b.data() + p, static_cast<int>(q - p), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
      p = q;
    }
  };
  std::string claim35;
  const int64_t t0 = MonoNs();
  for (const Line& l : cap) {
    if (l.output != "yd") continue;
    if (l.t > 12) break;
    if (l.bytes.find(" R 18EEFF23 ") != std::string::npos) claim35 = l.bytes;
    const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / 8);
    while (MonoNs() < at) SleepMs(1);
    sendLines(l.bytes);
  }
  CHECK(!claim35.empty());
  RawClient P;
  CHECK(P.connect(a.port()));
  CHECK(P.hello({"state"}));
  Json st;
  CHECK(WaitFor([&] {
    st = P.call("get_state");
    return st["live"]["nav"]["heading"].has("sentence") && st["sources"].size() == 1 &&
           st["sources"][size_t(0)]["n2k"]["devices"].size() == 2;
  }));
  const Json src = st["sources"][size_t(0)];  // copie : `st` est relu plus bas
  CHECK(src["format"].str() == "yd_raw" && !src["forwarded"].boolean());
  CHECK(src["n2k"]["messages"].integer() > 100 && src["n2k"]["incomplete"].integer() == 0 &&
        src["n2k"]["unreadable"].integer() == 0);
  const Json devs = src["n2k"]["devices"];
  const auto hasPgn = [](const Json& d, int64_t pgn) {
    for (size_t i = 0; i < d["pgns"].size(); ++i)
      if (d["pgns"][i]["pgn"].integer() == pgn && d["pgns"][i]["count"].integer() > 0) return true;
    return false;
  };
  CHECK(devs[size_t(0)]["address"].integer() == 10 && devs[size_t(0)]["model"].str() == "HS75" &&
        devs[size_t(0)]["simulated"].boolean() && devs[size_t(0)]["moved_from"].isNull());
  CHECK(hasPgn(devs[size_t(0)], 127250) && hasPgn(devs[size_t(0)], 129029) && hasPgn(devs[size_t(0)], 126996));
  CHECK(devs[size_t(1)]["address"].integer() == 35 && hasPgn(devs[size_t(1)], 128267));
  const Json& nav = st["live"]["nav"];
  CHECK(nav["heading"]["sentence"].str() == "PGN 127250" && nav["heading"]["connection"].str() == "n2k" &&
        nav["heading"]["address"].integer() == 10);
  CHECK(nav["attitude"]["sentence"].str() == "PGN 127257" && nav["heave"]["sentence"].str() == "PGN 127252");
  // T10b (A-VALIDER Q37 e) : horloge, latences, écarts entre chemins
  const Json& ck = st["live"]["clock"];
  CHECK(ck["reference"].str() == "gnss" || ck["reference"].str() == "system");
  CHECK(ck["marks"].integer() > 0 && ck["jumps"].isArray() && ck.has("system_time") && ck.has("pc_minus_gnss_s"));
  if (ck["reference"].str() == "gnss")
    CHECK(ck["connection"].str() == "n2k" && ck["device"].str() == "10" && ck["sentence"].str().compare(0, 4, "PGN ") == 0 &&
          ck["pc_minus_gnss_s"].type() == Json::Number && ck["last_mark_age_s"].type() == Json::Number);
  const Json& lat = st["live"]["latency_s"];
  CHECK(std::fabs(lat["sounders"]["n2k/35"].num() - 0.2) < 1e-9 && std::fabs(lat["connections"]["n2k"].num() - 0.05) < 1e-9);
  CHECK(st["live"]["path_offsets"].isArray() && st["live"]["path_offsets"].size() == 0);
  // T11 (A-VALIDER Q39 f) : récepteur suivi, modèle (PGN 126996), fix, estime, positions écartées
  const Json& gn = st["live"]["gnss"];
  CHECK(gn["receiver"].str() == "n2k/10" && gn["connection"].str() == "n2k" && gn["device"].str() == "10" &&
        gn["model"].str() == "HS75" && gn["sentence"].str().compare(0, 4, "PGN ") == 0);
  CHECK(gn["fix"].integer() >= 1 && gn["fix"].integer() <= 8 && gn["receivers"].integer() == 1 &&
        gn.has("satellites") && gn.has("hdop") && gn.has("dr") && std::fabs(gn["dr_max_s"].num() - 10) < 1e-9);
  CHECK(gn["discarded"].has("jumps") && gn["discarded"].has("frozen") && gn.has("switches"));
  // le DST810 réclame l'adresse 36 (même NAME) : signalé « passé de 35 à 36 », modèle repris
  std::string claim36 = claim35;
  claim36.replace(claim36.find("18EEFF23"), 8, "18EEFF24");
  sendLines(claim36);
  CHECK(WaitFor([&] {
    st = P.call("get_state");
    const Json& d = st["sources"][size_t(0)]["n2k"]["devices"];
    return d.size() == 3 && d[size_t(2)]["address"].integer() == 36 && !d[size_t(2)]["moved_from"].isNull();
  }));
  const Json& moved = st["sources"][size_t(0)]["n2k"]["devices"][size_t(2)];
  CHECK(moved["moved_from"].integer() == 35 && moved["model"].str() == devs[size_t(1)]["model"].str());
  CHECK(st["forward"]["enabled"].boolean() && st["forward"]["sent"].integer() == 0);
  CloseSock(udp);
  Step("arrêt du service");
  a.stop();
  Step("service arrêté");
  std::printf("NMEA 2000 dans l'état : %lld messages, 2 appareils, cap PGN 127250, adresse changée : OK\n",
              static_cast<long long>(src["n2k"]["messages"].integer()));
  return 0;
}

// ================================================================ 3 bis. jeton d'accès Signal K (A-VALIDER Q45 c)
// Faux serveur Signal K : demande d'accès (POST), suivi (GET : deux fois « PENDING », puis la réponse), flux qui
// accepte une connexion sans jeton mais n'envoie rien (comme signalk-server 2.38.0) : « accès refusé ». Jeton accordé : écrit dans hydrobridge.json, jamais dans l'état, la
// configuration lue par les pages ni le brut ; donné à la connexion sans changer de session. Puis refus.
int TestMessages() {
  const Stage stage("messages");
  using app::Language;
  using app::ScopedLanguage;
  const std::string d = io::Msg("rien reçu depuis {0} s", {"8.0"}) + " — " +
                        io::NetMsg("poignée de main WebSocket refusée : Unexpected server reply") + " ; " +
                        io::NetMsg("hôte inconnu (bateau.local)") + " ; " + io::NetMsg("texte inconnu");
  {
    ScopedLanguage l(Language::Fr);
    CHECK(io::Render(d) == u8"rien reçu depuis 8.0 s — poignée de main WebSocket refusée : Unexpected server reply ; "
                           u8"hôte inconnu : bateau.local ; texte inconnu");
  }
  {
    ScopedLanguage l(Language::En);
    CHECK(io::Render(d) == u8"nothing received for 8.0 s — WebSocket handshake refused: Unexpected server reply ; "
                           u8"unknown host: bateau.local ; texte inconnu");
  }
  {
    ScopedLanguage l(Language::Ru);
    std::printf("détail en russe : %s\n", io::Render(d).c_str());
    CHECK(io::Render(d).find(u8"ничего не получено уже 8.0 с — рукопожатие WebSocket отклонено") == 0);
  }
  // imbrication : un argument lui-même à traduire
  const std::string n = io::Msg("CAN absent du noyau, modules can et can_raw : {0}", {io::Msg("appareil absent")});
  {
    ScopedLanguage l(Language::En);
    CHECK(io::Render(n) == "CAN missing from the kernel, modules can and can_raw: device absent");
  }
  // messages du système : texte d'HydroBridge pour un code courant, sinon celui du système ; code toujours donné
#if defined(_WIN32)
  const long refused = WSAECONNREFUSED;
#else
  const long refused = ECONNREFUSED;
#endif
  {
    ScopedLanguage l(Language::En);
    CHECK(io::Render(io::SysMsg(refused)) ==
          "connection refused by the other machine (" + std::to_string(refused) + ")");
    const std::string other = io::Render(io::SysMsg(99991));
    CHECK(other.size() >= 8 && other.compare(other.size() - 8, 8, " (99991)") == 0);
  }
  {
    ScopedLanguage l(Language::Ru);
    CHECK(io::Render(io::SysMsg(refused)).find(u8"подключение отклонено другим компьютером") == 0);
  }
  CHECK(io::Render("texte brut") == "texte brut" && io::Render("") == "");
  return 0;
}

int TestSignalKAccess(const fs::path& dir) {
  const Stage stage("accès Signal K");
  const std::string kToken = "eyJhbGciOiJIUzI1NiJ9.essai-jeton.signature";
  std::mutex m;
  std::string posted, wsQuery;
  int polls = 0;
  bool approve = true, revoked = false;
  net::WsServer::ClientId streamClient = 0;
  net::WsServer srv;
  net::WsServer::Options so;
  so.address = "127.0.0.1";
  so.port = 0;
  so.path = "/signalk/v1/stream";
  so.http = [&](const net::HttpRequest& rq, net::HttpResponse& rs) {
    std::lock_guard<std::mutex> lk(m);
    rs.contentType = "application/json";
    if (rq.method == "POST" && rq.path == "/signalk/v1/access/requests") {
      posted = rq.body;
      polls = 0;
      rs.status = 202;
      rs.body = R"({"state":"PENDING","requestId":"r1","statusCode":202,"href":"/signalk/v1/requests/r1"})";
    } else if (rq.method == "GET" && rq.path == "/signalk/v1/requests/r1") {
      rs.status = 200;
      if (++polls < 3) rs.body = R"({"state":"PENDING","requestId":"r1","statusCode":202,"href":"/signalk/v1/requests/r1"})";
      else if (approve)
        rs.body = R"({"state":"COMPLETED","requestId":"r1","statusCode":200,"accessRequest":{"permission":"APPROVED","token":")" +
                  kToken + "\"}}";
      else rs.body = R"({"state":"COMPLETED","requestId":"r1","statusCode":200,"accessRequest":{"permission":"DENIED"}})";
    }
  };
  net::WsServer::Handlers sh;
  sh.onOpen = [&](net::WsServer::ClientId c, const net::WsPeer& p) {
    std::lock_guard<std::mutex> lk(m);
    if (p.query.find("token=") == std::string::npos || revoked) return;  // refusé : rien envoyé
    wsQuery = p.query;
    streamClient = c;
    srv.sendText(c, R"({"name":"signalk-server","version":"2.38.0","self":"vessels.urn:mrn:imo:mmsi:0","roles":["main"]})");
  };
  std::string err;
  CHECK(srv.start(so, sh, err));

  // réglages : jeton lu dans le fichier ; ailleurs « token_set » ; réglages de la page sans jeton : gardé
  {
    app::AppConfig c;
    std::vector<std::string> errs;
    CHECK(app::ParseConfig(R"({"format":"hydrobridge-config/1","data_dir":"x","connections":[{"name":"sk","kind":"signalk","address":"h","token":"abc"}]})",
                           c, errs));
    CHECK(c.connections.size() == 1 && c.connections[0].token == "abc");
    CHECK(app::ConfigToJson(c, false).find("abc") == std::string::npos);
    CHECK(app::ConfigToJson(c, false).find("\"token_set\":true") != std::string::npos);
    CHECK(app::ConfigToJson(c, false, true, true, true).find("\"token\":\"abc\"") != std::string::npos);
    app::AppConfig n;
    Json j;
    std::string e;
    CHECK(Json::Parse(R"({"connections":[{"name":"sk","kind":"signalk","address":"h","port":3000,"token_set":true}]})", j, e));
    CHECK(app::ConfigFromJson(j, c, n, errs) && n.connections[0].token == "abc");
    CHECK(Json::Parse(R"({"connections":[{"name":"sk","kind":"signalk","address":"autre","port":3000}]})", j, e));
    CHECK(app::ConfigFromJson(j, c, n, errs) && n.connections[0].token.empty());  // autre serveur : oublié
    CHECK(Json::Parse(R"({"connections":[{"name":"u","kind":"udp","port":10110,"token":"x"}]})", j, e));
    CHECK(!app::ConfigFromJson(j, c, n, errs));
  }

  const fs::path conf = dir / "jeton" / "conf";
  const fs::path data = dir / "jeton" / "data";
  fs::create_directories(conf);
  app::AppConfig c = TestConfig(data, 0);
  c.connections.resize(1);
  c.connections[0].name = "sk";
  c.connections[0].kind = io::ConnectionKind::SignalK;
  c.connections[0].format = io::ConnectionFormat::SignalK;
  c.connections[0].address = "127.0.0.1";
  c.connections[0].port = srv.port();
  c.connections[0].retryNs = S / 2;
  c.sounders.clear();
  c.forward.enabled = false;
  c.forward.filters.clear();
  const fs::path cpath = conf / "hydrobridge.json";
  CHECK(WriteFile(cpath, app::ConfigToJson(c, true)));
  app::AppOptions o;
  o.configPath = cpath.u8string();
  o.hbVersion = "0.0.0-essai";
  o.localTrusted = true;
  o.stateEveryNs = S / 5;
  app::App a;
  std::vector<std::string> errs;
  CHECK(a.start(o, errs));
  CHECK(a.recording());
  const std::string session = a.session();
  RawClient P;
  CHECK(P.connect(a.port()));
  CHECK(P.hello({"state", "config"}));
  CHECK(WaitFor([&] { return P.find("state", 0, u8"\"reason\":\"accès refusé\"") >= 0; }, 10000));
  Json r = P.call("signalk_access", R"("connection":"inconnue")");
  CHECK(r["type"].str() == "error" && r["code"].str() == "invalid");
  r = P.call("signalk_access", R"("connection":"sk")");
  CHECK(r["type"].str() == "signalk_access_ok");
  CHECK(WaitFor([&] { return P.find("state", 0, "\"state\":\"pending\"") >= 0; }));
  CHECK(WaitFor([&] { return P.find("state", 0, "\"state\":\"granted\"") >= 0; }, 20000));
  {
    std::lock_guard<std::mutex> lk(m);
    CHECK(posted.find("\"description\":\"HydroBridge\"") != std::string::npos);
    CHECK(posted.find("\"permissions\":\"readonly\"") != std::string::npos);
    CHECK(posted.find("\"clientId\":\"hydrobridge-" + a.installId() + "\"") != std::string::npos);
  }
  CHECK(ReadFile(cpath).find("\"token\": \"" + kToken + "\"") != std::string::npos);
  // la connexion reprend avec le jeton, même session
  CHECK(WaitFor([&] {
    std::lock_guard<std::mutex> lk(m);
    return wsQuery.find("token=" + kToken) != std::string::npos;
  }, 10000));
  CHECK(a.session() == session);
  Json cf = P.call("get_config");
  CHECK(cf["config"]["connections"][size_t(0)]["token_set"].boolean());
  CHECK(P.call("get_state")["signalk_access"][size_t(0)]["state"].str() == "granted");
  for (size_t i = 0; i < P.count(); ++i) CHECK(P.at(static_cast<int>(i)).find(kToken) == std::string::npos);
  Step("refus, puis jeton révoqué");
  // refus de l'administrateur
  {
    std::lock_guard<std::mutex> lk(m);
    approve = false;
  }
  const size_t from = P.count();
  r = P.call("signalk_access", R"("connection":"sk")");
  CHECK(r["type"].str() == "signalk_access_ok");
  CHECK(WaitFor([&] { return P.find("state", from, "\"state\":\"denied\"") >= 0; }, 20000));
  CHECK(ReadFile(cpath).find(kToken) != std::string::npos);  // jeton précédent gardé
  // jeton révoqué : le serveur coupe, puis refuse le jeton à la réouverture ⇒ motif « accès refusé » (et non celui
  // de la première cause, « connexion fermée »)
  {
    std::lock_guard<std::mutex> lk(m);
    revoked = true;
    srv.close(streamClient);
  }
  CHECK(WaitFor([&] {
    Json st = P.call("get_state");
    for (size_t i = 0; i < st["sources"].size(); ++i)
      if (st["sources"][i]["name"].str() == "sk")
        return st["sources"][i]["state"].str() == "lost" && st["sources"][i]["reason"].str() == u8"accès refusé" &&
               st["sources"][i]["detail"].str().find("jeton") != std::string::npos;
    return false;
  }, 15000));
  {  // le même détail pour un appareil en russe et un en anglais (A-VALIDER Q45 b)
    for (const char* lang : {"ru", "en"}) {
      RawClient R;
      CHECK(R.connect(a.port()));
      CHECK(R.hello({"state"}));
      CHECK(R.call("set_language", std::string("\"language\":\"") + lang + "\"")["type"].str() == "set_language_ok");
      Json st = R.call("get_state");
      std::string detail;
      for (size_t i = 0; i < st["sources"].size(); ++i)
        if (st["sources"][i]["name"].str() == "sk") detail = st["sources"][i]["detail"].str();
      std::printf("détail (%s) : %s\n", lang, detail.c_str());
      CHECK(detail.find(std::string(lang) == "ru" ? u8"сервер отклоняет токен доступа" : "the server refuses the access token") == 0);
      CHECK(detail.find('\x01') == std::string::npos);
    }
  }
  const std::string sdir = a.sessionDir();
  Step("arrêt du service");
  a.stop();
  Step("arrêt du faux serveur Signal K");
  srv.stop();
  Step("serveurs arrêtés");
  // jamais dans le brut ni le journal
  for (const auto& f : fs::recursive_directory_iterator(util::U8Path(sdir)))
    if (f.is_regular_file()) CHECK(ReadFile(f.path()).find(kToken) == std::string::npos);
  std::printf("jeton Signal K : demande, approbation après %d suivis, connexion reprise avec le jeton, refus\n", 3);
  return 0;
}

// ================================================================ 3. service en marche
int TestService(const fs::path& dir, const std::vector<Line>& cap, const std::string& webDir) {
  const Stage stage("service");
  const fs::path conf = dir / "service" / "conf";
  const fs::path data = dir / "service" / util::U8Path("données");
  fs::create_directories(conf);
  const fs::path cpath = conf / "hydrobridge.json";
  CHECK(WriteFile(cpath, app::ConfigToJson(TestConfig(data, 0), true)));
  app::AppOptions o;
  o.configPath = cpath.u8string();
  o.hbVersion = "0.0.0-essai";
  o.localTrusted = false;  // l'essai joue un appareil du réseau du bord
  o.pairBlockNs = S / 2;
  o.stateEveryNs = S / 5;
  std::mutex pm;
  std::vector<std::string> printed;
  o.print = [&](const std::string& l) {
    std::lock_guard<std::mutex> lk(pm);
    printed.push_back(l);
  };
  app::App a;
  std::vector<std::string> errs;
  CHECK(a.start(o, errs));
  CHECK(a.recording() && a.port() > 0);
  const std::string install = a.installId();
  const std::string session1 = a.session();
  const fs::path dir1 = util::U8Path(a.sessionDir());
  CHECK(fs::is_directory(dir1) && dir1.parent_path() == data);
  CHECK(dir1.filename().u8string().find(session1.substr(0, 8)) != std::string::npos);
  {
    std::lock_guard<std::mutex> lk(pm);
    bool code = false;
    for (const auto& l : printed)
      if (l.find("code d'appairage : " + a.pairingCode()) != std::string::npos) code = true;
    CHECK(code);
  }
  int gPort = 0, sPort = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : a.connections()) {
      if (c.name == "gnss") gPort = c.localPort;
      if (c.name == "sonde") sPort = c.localPort;
    }
    return gPort > 0 && sPort > 0;
  }));
  const int port = a.port();

  // lecture libre : état, sondes, configuration (sans le dossier des données)
  RawClient P;
  CHECK(P.connect(port));
  CHECK(P.hello({"status", "soundings", "state", "config"}));
  CHECK(WaitFor([&] { return P.find("status") >= 0; }));
  Replay(cap, 40, 8, gPort, sPort);
  CHECK(WaitFor([&] { return P.find("soundings", 0, "\"simulated\":true") >= 0; }));
  CHECK(WaitFor([&] { return P.find("state", 0, "\"state\":\"active\"") >= 0; }));
  Json st = P.call("get_state");
  CHECK(st["type"].str() == "state" && st["recording"].boolean() && st["session"].str() == session1);
  CHECK(st["host"].str() == install && st["simulated"].boolean());
  CHECK(st["sources"].size() == 2 && st["sources"][size_t(0)]["sentences"].integer() > 0);
  CHECK(st["live"]["soundings"].integer() > 0 && st["log"].size() > 0);
  CHECK(st["now"].num() >= st["session_start"].num() && st["session_start"].num() > 1.7e15);
  Json who = P.call("whoami");
  CHECK(who["type"].str() == "whoami" && !who["authorized"].boolean() && !who["local"].boolean());
  Json cf = P.call("get_config");
  CHECK(cf["type"].str() == "config" && cf["config"]["connections"].size() == 2);
  CHECK(!cf["config"].has("data_dir"));

  Step("appairage");
  // commandes sans appairage : refusées
  Json r = P.call("record_stop");
  CHECK(r["type"].str() == "error" && r["code"].str() == "refused");
  CHECK(a.recording());
  r = P.call("auth", R"("token":"0000000000000000000000000000000000000000000000000000000000000000")");
  CHECK(r["code"].str() == "refused");
  r = P.call("inconnu");
  CHECK(r["code"].str() == "invalid");
  // code faux ×5 puis blocage, même pour le bon code
  const std::string code = a.pairingCode();
  const std::string wrong = code == "000000" ? "111111" : "000000";
  for (int i = 0; i < 5; ++i) CHECK(P.call("pair", "\"code\":\"" + wrong + "\"")["code"].str() == "refused");
  CHECK(P.call("pair", "\"code\":\"" + code + "\"")["code"].str() == "busy");
  SleepMs(600);
  r = P.call("pair", "\"code\":\"" + code + "\",\"name\":\"Tablette\"");
  CHECK(r["type"].str() == "paired" && r["name"].str() == "Tablette");
  const std::string token = r["token"].str();
  const std::string devId = r["device"].str();
  CHECK(token.size() == 64);
  who = P.call("whoami");
  CHECK(who["authorized"].boolean() && !who["local"].boolean() && who["device"].str() == r["device"].str() &&
        who["name"].str() == "Tablette");
  cf = P.call("get_config");
  CHECK(cf["config"]["data_dir"].str() == data.u8string());

  Step("fin d'enregistrement");
  // fin d'enregistrement : session_end, idle, brut complet ; sondes de la session finie encore servies
  const size_t before = P.count();
  r = P.call("record_stop");
  CHECK(r["type"].str() == "record_ok" && !r["recording"].boolean());
  CHECK(WaitFor([&] { return P.find("session_end", before) >= 0; }));
  CHECK(WaitFor([&] { return P.find("status", before, "\"state\":\"idle\"") >= 0; }));
  CHECK(P.at(P.find("status", before, "\"state\":\"idle\"")).find(session1) != std::string::npos);
  CHECK(!a.recording() && HasHbj(dir1));
  {
    const auto files = RawFiles(dir1);
    CHECK(files.size() == 1);
    io::RawReader rr;
    CHECK(rr.open(files[0].u8string()));
    CHECK(rr.complete() && rr.sessionId() == session1 && rr.simulated());
    CHECK(rr.session().at("host_id") == install);
    std::vector<std::string> reg;
    CHECK(rr.attachments("registry.json", reg) && reg.size() == 1);
    CHECK(reg[0].find("data_dir") == std::string::npos && reg[0].find("\"gnss\"") != std::string::npos);
  }
  {
    const size_t b2 = P.count();
    P.ws.sendText(R"({"type":"fetch","proto":"2.0","session":")" + session1 +
                  R"(","req":7,"soundings":{"stream":1,"from_seq":1}})");
    CHECK(WaitFor([&] { return P.find("fetch_end", b2) >= 0; }));
    CHECK(P.find("soundings", b2, "\"replay\":true") >= 0);
  }

  Step("nouvel enregistrement, réglages");
  // nouvel enregistrement : nouvelle session, nouveau dossier
  r = P.call("record_start");
  CHECK(r["type"].str() == "record_ok" && r["recording"].boolean());
  const std::string session2 = a.session();
  const fs::path dir2 = util::U8Path(a.sessionDir());
  CHECK(session2 != session1 && dir2 != dir1 && fs::is_directory(dir2));

  // réglages refusés : rien ne change
  const std::string fileBefore = ReadFile(cpath);
  r = P.call("set_config", R"("config":{"connections":[{"name":"a b"}]})");
  CHECK(r["type"].str() == "error" && r["code"].str() == "invalid" && r["errors"].size() >= 1);
  CHECK(ReadFile(cpath) == fileBefore && a.session() == session2);
  // réglages appliqués pendant l'enregistrement : nouvelle session (Q23), fichier réécrit
  r = P.call("set_config", R"("config":{"sounders":[{"key":"sonde/SD","transducer_depth_m":0.5}]})");
  CHECK(r["type"].str() == "config_ok" && r["restarted"].boolean() && r["recording"].boolean());
  CHECK(!r["network_next_launch"].boolean());
  CHECK(a.session() != session2);
  CHECK(ReadFile(cpath).find("\"transducer_depth_m\": 0.5") != std::string::npos);
  CHECK(a.config().sounders.size() == 1);
  // changement sans effet sur l'enregistrement (langue) : même session ; port de la page : au prochain lancement
  const std::string session3 = a.session();
  r = P.call("set_config", R"("config":{"language":"en","network":{"address":"127.0.0.1","port":0}})");
  CHECK(r["type"].str() == "config_ok" && !r["restarted"].boolean() && a.session() == session3);
  CHECK(app::CurrentLanguage() == app::Language::En);
  r = P.call("unpair", "\"device\":\"inconnu\"");  // message dans la langue du service
  CHECK(r["type"].str() == "error" && r["message"].str().find("unknown device") != std::string::npos);
  r = P.call("set_config", R"("config":{"language":"fr"})");
  CHECK(app::CurrentLanguage() == app::Language::Fr);
  r = P.call("set_config", R"("config":{"network":{"address":"127.0.0.1","port":1}})");
  CHECK(r["network_next_launch"].boolean());
  r = P.call("set_config", R"("config":{"network":{"address":"127.0.0.1","port":0}})");

  Step("langue par appareil");
  // langue par appareil (A-VALIDER Q45 b) : R en russe, P reste dans la langue du service (français)
  {
    RawClient R;
    CHECK(R.connect(port));
    CHECK(R.hello({"state"}));
    CHECK(R.call("set_language", R"("language":"xx")")["code"].str() == "invalid");
    r = R.call("set_language", R"("language":"ru")");
    CHECK(r["type"].str() == "set_language_ok" && r["language"].str() == "ru");
    r = R.call("inconnu");  // erreur dans la langue de l'appareil
    CHECK(r["type"].str() == "error" && r["message"].str().find(u8"неизвестный тип сообщения") != std::string::npos);
    r = P.call("inconnu");
    CHECK(r["message"].str().find("type de message inconnu") != std::string::npos);
    Json sr = R.call("get_state");  // journal dans la langue de l'appareil
    bool ru = false;
    for (size_t i = 0; i < sr["log"].size(); ++i)
      ru = ru || sr["log"][i]["text"].str().find(u8"запись начата") != std::string::npos;
    CHECK(ru);
    const size_t rf = R.count(), pf = P.count();
    r = P.call("set_config", R"("config":{"network":{"address":"127.0.0.1","port":0}})");  // une ligne de journal
    CHECK(WaitFor([&] { return R.find("log", rf, u8"настройки сохранены") >= 0; }));
    CHECK(WaitFor([&] { return P.find("log", pf, u8"réglages enregistrés") >= 0; }));
    CHECK(app::CurrentLanguage() == app::Language::Fr);  // langue du service inchangée
  }

  Step("second appareil, révocation");
  // appareil Q : jeton gardé par le « navigateur » ; liste, nouveau code, révocation
  RawClient Q;
  CHECK(Q.connect(port));
  CHECK(Q.call("record_start")["code"].str() == "refused");
  r = Q.call("auth", "\"token\":\"" + token + "\"");
  CHECK(r["type"].str() == "auth_ok" && r["device"].str() == devId);
  r = Q.call("devices");
  CHECK(r["type"].str() == "devices" && r["devices"].size() == 1 && r["self"].str() == devId);
  r = Q.call("new_code");
  CHECK(r["type"].str() == "new_code_ok" && r["code"].str() != code && r["code"].str() == a.pairingCode());
  CHECK(ReadFile(conf / "appairage-code.txt") == a.pairingCode() + "\n");
  r = Q.call("unpair", "\"device\":\"" + devId + "\"");
  CHECK(r["type"].str() == "unpair_ok");
  CHECK(Q.call("record_start")["code"].str() == "refused");
  CHECK(P.call("record_start")["code"].str() == "refused");  // révoqué pour toutes ses connexions
  r = P.call("pair", "\"code\":\"" + a.pairingCode() + "\"");
  CHECK(r["type"].str() == "paired" && r["name"].str() == "Appareil 1");
  const std::string token2 = r["token"].str();

  Step("pages HTTP");
  // pages HTTP sur le port du WebSocket
  std::string body;
  std::string head;
  CHECK(HttpGet(port, "GET", "/", body, &head) == 200);
  CHECK(head.find("Content-Type: text/html; charset=utf-8") != std::string::npos);
  CHECK(head.find("Content-Security-Policy: default-src 'none'") != std::string::npos);
  CHECK(body.find("<title>HydroBridge</title>") != std::string::npos);
  // fichiers que la page demande : servis, avec leur type, identiques à ceux de web/
  const fs::path web = util::U8Path(webDir);
  for (const auto& f : {std::make_pair("style.css", "text/css"), std::make_pair("app.js", "text/javascript")}) {
    CHECK(body.find(std::string("\"") + f.first + "\"") != std::string::npos);
    CHECK(HttpGet(port, "GET", std::string("/") + f.first, body, &head) == 200);
    CHECK(head.find(std::string("Content-Type: ") + f.second) != std::string::npos);
    CHECK(body == ReadFile(web / f.first));
    CHECK(HttpGet(port, "GET", "/", body) == 200);
  }
  CHECK(HttpGet(port, "GET", "/index.html", body) == 200 && body == ReadFile(web / "index.html"));
  // table de traduction de la page
  CHECK(HttpGet(port, "GET", "/lang.json", body, &head) == 200);
  CHECK(head.find("application/json") != std::string::npos);
  {
    Json lj;
    std::string e;
    CHECK(Json::Parse(body, lj, e));
    CHECK(lj["language"].str() == "fr" && lj["t"].size() == app::EnglishTable().size());
    CHECK(lj["t"][u8"Réglages"].str() == "Settings" && lj["t"][u8"colonne|État"].str() == "State");
  }
  CHECK(HttpGet(port, "GET", "/lang.json?lang=ru", body) == 200);  // table russe (A-VALIDER Q45 b)
  {
    Json lj;
    std::string e;
    CHECK(Json::Parse(body, lj, e));
    CHECK(lj["table"].str() == "ru" && lj["t"].size() == app::LanguageTable(app::Language::Ru).size());
    CHECK(lj["t"][u8"Réglages"].str() == u8"Настройки");
  }
  CHECK(HttpGet(port, "GET", "/absent", body) == 404);
  CHECK(HttpGet(port, "POST", "/", body) == 405);
  CHECK(HttpGet(port, "GET", "/v2", body) == 404);

  Step("arrêt du service");
  a.stop();
  Step("redémarrage du service");

  // redémarrage : identifiant et jeton gardés ; machine locale sans code (Q24)
  o.localTrusted = true;
  app::App b;
  errs.clear();
  CHECK(b.start(o, errs));
  CHECK(b.installId() == install && b.recording());
  RawClient L;
  CHECK(L.connect(b.port()));
  r = L.call("record_stop");
  CHECK(r["type"].str() == "record_ok" && !b.recording());
  RawClient T;
  CHECK(T.connect(b.port()));
  CHECK(T.call("auth", "\"token\":\"" + token2 + "\"")["type"].str() == "auth_ok");
  Step("arrêt du second service");
  b.stop();
  Step("second service arrêté");
  std::printf("service : OK (%s)\n", dir2.filename().u8string().c_str());
  return 0;
}

// ================================================================ 4. exécutable
#if defined(_WIN32)
std::wstring Widen(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? static_cast<size_t>(n - 1) : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
  return w;
}
#endif

int TestExe(const fs::path& dir, const std::string& exe, const std::vector<Line>& cap) {
  const Stage stage("exécutable");
  const fs::path conf = dir / "exe" / "conf";
  const fs::path data = dir / "exe" / util::U8Path("données");
  fs::create_directories(conf);
  const int wsPort = FreePort(SOCK_STREAM);
  const int gPort = FreePort(SOCK_DGRAM), sPort = FreePort(SOCK_DGRAM);
  CHECK(wsPort > 0 && gPort > 0 && sPort > 0 && gPort != sPort);
  const fs::path cpath = conf / "hydrobridge.json";
  CHECK(WriteFile(cpath, app::ConfigToJson(TestConfig(data, wsPort, gPort, sPort), true)));
#if defined(_WIN32)
  if (!GetConsoleWindow()) AllocConsole();  // Ctrl+Break n'arrive qu'aux processus d'une même console
  std::wstring cmd = L"\"" + Widen(exe) + L"\" --config \"" + Widen(cpath.u8string()) + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  CHECK(CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si,
                       &pi));
#else
  const pid_t pid = fork();
  CHECK(pid >= 0);
  if (pid == 0) {
    const std::string c = cpath.u8string();
    execl(exe.c_str(), exe.c_str(), "--config", c.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }
#endif
  std::string body;
  const bool up = WaitFor([&] { return HttpGet(wsPort, "GET", "/", body) == 200; }, 20000);
  bool ok = up && body.find("HydroBridge") != std::string::npos;
  if (ok) {
    RawClient C;
    ok = C.connect(wsPort) && C.hello({"status", "soundings"}) &&
         WaitFor([&] { return C.find("status", 0, "\"state\":\"simulation\"") >= 0; });
    if (ok) {
      Replay(cap, 20, 8, gPort, sPort);
      ok = WaitFor([&] { return C.find("soundings") >= 0; });
    }
  }
  Step("arrêt de l'exécutable");
  // arrêt propre demandé comme le ferait l'utilisateur
  int exitCode = -1;
#if defined(_WIN32)
  GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pi.dwProcessId);
  if (WaitForSingleObject(pi.hProcess, 20000) != WAIT_OBJECT_0) {
    std::printf("  hydrobridge ne s'est pas arrêté : tué\n");
    TerminateProcess(pi.hProcess, 9);
    WaitForSingleObject(pi.hProcess, 5000);
  } else {
    DWORD c = 1;
    GetExitCodeProcess(pi.hProcess, &c);
    exitCode = static_cast<int>(c);
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
#else
  kill(pid, SIGTERM);
  int status = 0;
  bool done = WaitFor([&] { return waitpid(pid, &status, WNOHANG) == pid; }, 20000);
  if (!done) {
    std::printf("  hydrobridge ne s'est pas arrêté : tué\n");
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
  } else if (WIFEXITED(status)) {
    exitCode = WEXITSTATUS(status);
  }
#endif
  CHECK(ok);
  CHECK(exitCode == 0);
  // un dossier de session, brut complet (fermé proprement), journal .hbj
  std::vector<fs::path> sessions;
  for (const auto& e : fs::directory_iterator(data)) sessions.push_back(e.path());
  CHECK(sessions.size() == 1 && HasHbj(sessions[0]));
  const auto files = RawFiles(sessions[0]);
  CHECK(files.size() == 1);
  io::RawReader rr;
  CHECK(rr.open(files[0].u8string()));
  CHECK(rr.complete() && rr.simulated());
  CHECK(fs::exists(conf / "installation.json") && fs::exists(conf / "appairage-code.txt"));
  std::printf("exécutable : OK\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // rien de perdu si l'essai plante
  fs::path dir = fs::current_path() / "tmp_app";
  std::string capture, exe, webDir, n2kCapture;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = util::U8Path(args[++i]);
    else if (args[i] == "--capture" && i + 1 < args.size()) capture = args[++i];
    else if (args[i] == "--exe" && i + 1 < args.size()) exe = args[++i];
    else if (args[i] == "--web" && i + 1 < args.size()) webDir = args[++i];
    else if (args[i] == "--n2k" && i + 1 < args.size()) n2kCapture = args[++i];
    else {
      std::printf("usage : test_app --dir <dossier> --capture <capture.tsv> --web <dossier web> "
                  "[--exe <hydrobridge>]\n");
      return 2;
    }
  }
  std::vector<Line> cap;
  if (webDir.empty()) {
    std::printf("--web <dossier de la page> attendu\n");
    return 2;
  }
  if (capture.empty() || !LoadCapture(capture, cap)) {
    std::printf("capture illisible : %s\n", capture.c_str());
    return 1;
  }
#if defined(_WIN32)
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
#endif
  util::SetTranslator(&app::Translate);  // comme l'exécutable (sans effet en français)
  app::SetLanguage(app::Language::Fr);
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  // dossier accentué : chemins UTF-8 jusqu'au bout
  const fs::path work = dir / util::U8Path("essai-é");
  fs::create_directories(work);
  if (TestBricks(work)) return 1;
  if (TestFirstLaunch(work)) return 1;
  if (TestService(work, cap, webDir)) return 1;
  if (TestMessages()) return 1;
  if (TestSignalKAccess(work)) return 1;
  if (!n2kCapture.empty()) {
    std::vector<Line> n2k;
    if (!LoadCapture(n2kCapture, n2k)) {
      std::printf("capture illisible : %s\n", n2kCapture.c_str());
      return 1;
    }
    if (TestN2kState(work, n2k)) return 1;
  }
  if (!exe.empty() && TestExe(work, exe, cap)) return 1;
  if (exe.empty()) std::printf("exécutable : non essayé (--exe absent)\n");
  fs::remove_all(dir, ec);
  std::printf("OK\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> args;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? static_cast<size_t>(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    args.push_back(u);
  }
  return Run(args);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
