// OpenBathy - essais de HydroBridge : contacts du sonar latéral (T19e)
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

// test_contacts --dir <d> --capture <hydrosim_n2k_t14f.tsv> --t19e <dossier> --t19d <dossier> [--garder]
// Données SIMULÉES (HydroSim ; jamais DATAtest). Points et ombres pris dans la vérité (`truth_sidescan`) : l'essai juge
// la mesure de HydroBridge (hauteur du sonar lue sur l'image, position, hauteur par l'ombre), pas l'œil de l'opérateur.
// 1. Sur journal (T19e, .sl2, mosaïque) : épave, roche et bloc mesurés sur chaque ping dont l'ombre est entière ;
//    commandes de la page (contact_measure, contact_save, contact_delete, contact_list), refus (appareil non appairé,
//    demande invalide, ombre de l'autre bord, voie), vignette, GPX relu, client de libs/c2 (comme BathyView) : ajout,
//    modification, suppression, reprise ; contacts et suppressions gardés après un redémarrage ; recherche d'objets et
//    contact demandé depuis la carte (T19k) : suggestions, écartées, passages, première page servie, droits.
// 2. En direct (T19d, écritures envoyées au rythme du levé pendant un enregistrement) : contact sur la roche, rangé dans
//    la session, reçu par le client avec sa vignette une fois la mosaïque arrivée.
// --seul journal | direct : une seule partie. Les fichiers sont effacés à la fin (gardés en cas d'échec ou avec --garder).

#include "app/App.h"
#include "app/Config.h"
#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <array>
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
namespace net = bathycore::net;
namespace util = bathycore::util;
using util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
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

// ---------------------------------------------------------------- données de T19d et T19e
const double kGnssLever[3] = {0.5, 0.0, -2.8};
const double kPing1dLever[3] = {1.5, 0.3, 1.0};
const double kOmniLever[3] = {-3.0, -0.4, 0.9};
constexpr double kWaterlineZ = 0.4;


struct Write {
  double t = 0;
  std::string output;
  int64_t pos = 0, size = 0;
};

bool LoadIndex(const fs::path& p, std::vector<Write>& out) {
  std::ifstream f;
  util::OpenIn(f, p.u8string(), std::ios::in | std::ios::binary);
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

bool ReadAll(const fs::path& p, std::string& out) { return util::ReadWholeFile(p.u8string(), out); }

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

// ---------------------------------------------------------------- outils des essais
double DistanceM(double lat0, double lon0, double lat1, double lon1) {
  const double k = 111194.92664;
  return std::hypot((lat1 - lat0) * k, (lon1 - lon0) * k * std::cos(lat0 * 3.14159265358979323846 / 180.0));
}

double Median(std::vector<double> v) {
  if (v.empty()) return std::nan("");
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

std::string Num(double v) {
  char b[40];
  std::snprintf(b, sizeof b, "%.4f", v);
  return b;
}

// Client de libs/c2 abonné aux contacts (comme BathyView) : contacts appliqués dans l'ordre d'arrivée
struct ContactClient {
  c2::Client cl;
  std::map<std::string, c2::Contact> at;
  std::map<std::string, std::string> thumbs;
  std::vector<c2::ContactBatch> all;
  void start(int port, const std::string& id) {
    c2::ClientOptions o;
    o.host = "127.0.0.1";
    o.port = port;
    o.version = "essai";
    o.clientId = id;
    o.retryMs = 200;
    o.subscribe = {"status", "contacts"};
    cl.start(o);
  }
  void poll() {
    std::vector<c2::ContactBatch> b;
    cl.takeContacts(b);
    for (auto& x : b) {
      for (size_t i = 0; i < x.contacts.size(); ++i) {
        const std::string& id = x.contacts[i].id;
        if (x.remove) {
          at.erase(id);
          thumbs.erase(id);
          continue;
        }
        at[id] = x.contacts[i];
        thumbs[id] = i < x.thumbs.size() ? x.thumbs[i] : std::string();
      }
      all.push_back(std::move(x));
    }
  }
  bool wait(const std::function<bool()>& f, int ms = 15000) {
    return WaitFor([&] {
      poll();
      return f();
    }, ms);
  }
  ~ContactClient() { cl.stop(); }
};

// Points du GPX : nom, latitude, longitude ; false si le document n'a pas la forme attendue
struct GpxPoint {
  std::string name, type, desc;
  double lat = 0, lon = 0;
};
std::string Tag(const std::string& s, const std::string& t) {
  const size_t a = s.find("<" + t + ">"), b = s.find("</" + t + ">");
  return a == std::string::npos || b == std::string::npos ? std::string() : s.substr(a + t.size() + 2, b - a - t.size() - 2);
}
bool ReadGpx(const std::string& x, std::vector<GpxPoint>& out) {
  if (x.rfind("<?xml", 0) != 0 || x.find("http://www.topografix.com/GPX/1/1") == std::string::npos) return false;
  size_t p = 0;
  while ((p = x.find("<wpt ", p)) != std::string::npos) {
    const size_t e = x.find("</wpt>", p);
    if (e == std::string::npos) return false;
    const std::string w = x.substr(p, e - p);
    GpxPoint g;
    if (std::sscanf(w.c_str(), "<wpt lat=\"%lf\" lon=\"%lf\"", &g.lat, &g.lon) != 2) return false;
    g.name = Tag(w, "name");
    g.type = Tag(w, "type");
    g.desc = Tag(w, "desc");
    out.push_back(g);
    p = e;
  }
  return x.find("</gpx>") != std::string::npos;
}

struct Truth {
  double lat = 0, lon = 0, height = 0;
};
bool LoadTargets(const fs::path& p, std::map<std::string, Truth>& out) {
  Csv c;
  if (!LoadCsv(p, c)) return false;
  for (size_t i = 0; i < c.rows.size(); ++i)
    out[c.str(i, "id")] = {c.num(i, "lat"), c.num(i, "lon"), c.num(i, "height_m")};
  return out.size() == 3;
}

app::AppConfig BaseConfig(const fs::path& data) {
  app::AppConfig cfg;
  cfg.language = "fr";
  cfg.dataDir = data.u8string();
  cfg.recordAtStart = false;
  cfg.simulation = true;
  cfg.netAddress = "127.0.0.1";
  cfg.netPort = 0;
  cfg.forward.enabled = false;
  return cfg;
}

int StartApp(app::App& a, const fs::path& conf, const app::AppConfig& cfg, bool trusted = true) {
  std::string e;
  fs::create_directories(conf);
  const std::string path = (conf / "hydrobridge.json").u8string();
  CHECK(util::WriteFileReplace(path, app::ConfigToJson(cfg, true), e));
  app::AppOptions o;
  o.configPath = path;
  o.hbVersion = "0.0.0-essai";
  o.print = [](const std::string&) {};
  o.echoNav = &cli::SonarSessionTrack;
  o.localTrusted = trusted;
  std::vector<std::string> errs;
  const bool ok = a.start(o, errs);
  for (const auto& x : errs) std::printf("  %s\n", x.c_str());
  CHECK(ok && a.port() > 0);
  return 0;
}

// ---------------------------------------------------------------- 1. sur journal
int TestLog(const fs::path& base, const std::string& capturePath, const fs::path& d) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  const fs::path data = base / util::U8Path("données"), sess = data / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  fs::create_directories(base / "journaux");
  const fs::path log = base / "journaux" / "hds.sl2";
  fs::copy_file(d / "simule_hds_t19e.sl2", log, fs::copy_options::overwrite_existing);
  CHECK(Cli({sess.u8string(), log.u8string(), "--mosaique"}).code == 0);
  Csv side;
  std::map<std::string, Truth> targets;
  CHECK(LoadCsv(d / "truth_sidescan_t19e.csv", side) && LoadTargets(d / "truth_targets_t19e.csv", targets));
  std::string text;
  CHECK(ReadAll(d / "journal_t19e.tsv", text));
  const size_t k = text.find("simule_hds_t19e.sl2\t");
  CHECK(k != std::string::npos);
  const double firstPing = std::strtod(text.c_str() + k + 20, nullptr);

  std::string wreckId, rockId;
  const app::AppConfig cfg = BaseConfig(data);
  const std::string kMe = "cccccccc-0000-4000-8000-0000000019e1";
  std::string q0;
  double wreckLat = 0, wreckLon = 0;
  {
    app::App a;
    if (StartApp(a, base / "conf", cfg)) return 1;
    const int port = a.port();
    RawClient P;
    CHECK(P.connect(port) && P.hello({"state"}));
    Json r = P.call("sonar_logs");
    CHECK(r["logs"].size() == 1);
    const std::string id = r["logs"][size_t(0)]["id"].str();
    r = P.call("sonar_log", R"("session":"session","log":")" + id + "\"");
    CHECK(r["channels"].size() == 1);
    const int channel = static_cast<int>(r["channels"][size_t(0)]["channel"].integer());
    const int64_t t0 = r["t0_us"].integer();
    q0 = R"("session":"session","log":")" + id + R"(","channel":)" + std::to_string(channel);

    // recherche d'objets (T19k) : roche et épave proposées, traits de l'ombre près de la vérité ; roche écartée : plus
    // proposée, quel que soit le réglage
    const std::string f0 = R"("session":"session","log":")" + id + R"(","mode":")";
    r = P.call("targets_find", f0 + "careful\"");
    CHECK(r["type"].str() == "targets_find" && r["simulated"].boolean() && r["next"].integer() == 375 && r["total"].integer() == 375);
    CHECK(r["targets"].size() == 2);
    for (const Json& t : r["targets"].items()) {
      const double sim = firstPing + static_cast<double>(t["t_log_us"].integer() - t0) / 1e6;
      bool seen = false;
      for (size_t i = 0; i < side.rows.size(); ++i)
        seen = seen || (std::fabs(side.num(i, "t_sim") - sim) < 0.1 && (side.str(i, "side") == "port") == (t["slant_m"].num() < 0) &&
                        std::fabs(std::fabs(t["shadow_end_m"].num()) - side.num(i, "shadow_end_m")) < 0.5);
      std::printf("Suggestion : %.1f m, au sol %.1f m, ombre %.1f à %.1f m, %d pings\n", t["slant_m"].num(), t["ground_m"].num(),
                  t["shadow_start_m"].num(), t["shadow_end_m"].num(), static_cast<int>(t["pings"].integer()));
      CHECK(seen && t["ground_m"].num() > 5 && t["ground_m"].num() < std::fabs(t["slant_m"].num()));
    }
    const Json rock = r["targets"][size_t(0)];
    CHECK(rock["slant_m"].num() > 0);
    const std::string dismiss = R"("session":"session","log":")" + id + "\",\"t0_us\":" + std::to_string(rock["t0_us"].integer()) +
                                ",\"t1_us\":" + std::to_string(rock["t1_us"].integer()) + ",\"slant_m\":" + Num(rock["slant_m"].num());
    CHECK(P.call("target_dismiss", dismiss)["type"].str() == "target_dismiss");
    for (const char* mode : {"careful\"", "sensitive\""}) {
      r = P.call("targets_find", f0 + mode);
      CHECK(r["targets"].size() == 1 && r["targets"][size_t(0)]["slant_m"].num() < 0);
    }
    const std::string past = f0 + "careful\",\"from\":375", badMode = f0 + "x\"";
    CHECK(P.call("targets_find", past)["targets"].size() == 0);
    CHECK(P.call("targets_find", badMode)["code"].str() == "invalid");
    CHECK(P.call("targets_find", R"("session":"session","log":"live:x","mode":"careful")")["code"].str() == "invalid");
    CHECK(P.call("target_dismiss", R"("session":"../x","log":"a","t0_us":1,"t1_us":1,"slant_m":1)")["code"].str() == "invalid");
    CHECK(P.call("contact_list", R"("session":"session")")["contacts"].size() == 0);  // une suggestion n'est pas un contact

    // chaque ping dont l'ombre est entière : ombre de la fin de l'écho à shadow_end_m
    std::map<std::string, std::vector<double>> dist, center, height, alt, shadow;
    std::map<std::string, std::string> best;  // demande du ping médian
    std::map<std::string, double> bestH;
    std::vector<std::array<double, 2>> nearSide, farSide;  // contour de l'épave : bords de son écho, ping par ping
    for (size_t i = 0; i < side.rows.size(); ++i) {           // tous les pings de l'épave, ombre entière ou non
      const double smax = side.num(i, "slant_max_m"), smin = side.num(i, "slant_min_m");
      if (side.str(i, "target") != "epave_A" || !std::isfinite(smin) || !std::isfinite(smax)) continue;
      const double sg = side.str(i, "side") == "port" ? -1 : 1;
      const double tl = static_cast<double>(t0) + std::round((side.num(i, "t_sim") - firstPing) * 1e6);
      nearSide.push_back({{tl, sg * smin}});
      farSide.push_back({{tl, sg * smax}});
    }
    for (size_t i = 0; i < side.rows.size(); ++i) {
      const double end = side.num(i, "shadow_end_m"), smax = side.num(i, "slant_max_m"), smin = side.num(i, "slant_min_m");
      if (!std::isfinite(end)) continue;
      const std::string t = side.str(i, "target");
      const double sg = side.str(i, "side") == "port" ? -1 : 1;
      const int64_t tl = t0 + static_cast<int64_t>(std::llround((side.num(i, "t_sim") - firstPing) * 1e6));
      const std::string q = q0 + ",\"t_us\":" + std::to_string(tl) + ",\"y_m\":" + Num(sg * smin) +
                            ",\"shadow_start_m\":" + Num(sg * smax) + ",\"shadow_end_m\":" + Num(sg * end);
      Json m;
      CHECK(WaitFor([&] {
        m = P.call("contact_measure", q);
        return m["code"].str() != "pending";
      }, 60000));
      if (m["type"].str() != "contact_measure") std::printf("  %s\n", m["message"].str().c_str());
      CHECK(m["type"].str() == "contact_measure" && m["simulated"].boolean());
      CHECK(std::llabs(m["t_log_us"].integer() - tl) < 110000);
      CHECK(std::fabs(m["slant_m"].num() - sg * smin) < 1e-3 && std::fabs(m["shadow_m"].num() - (end - smax)) < 1e-3);
      dist[t].push_back(DistanceM(side.num(i, "echo_lat"), side.num(i, "echo_lon"), m["lat"].num(), m["lon"].num()));
      center[t].push_back(DistanceM(targets[t].lat, targets[t].lon, m["lat"].num(), m["lon"].num()));
      CHECK(m["altitude_m"].type() == Json::Number && m["height_m"].type() == Json::Number);
      alt[t].push_back(m["altitude_m"].num() - side.num(i, "altitude_m"));
      height[t].push_back(m["height_m"].num());
      shadow[t].push_back(end - smax);
      best[t] = q;
      bestH[t] = m["height_m"].num();
      if (t == "epave_A") {
        wreckLat = m["lat"].num();
        wreckLon = m["lon"].num();
      }
      if (dist[t].size() == 1)
        std::printf("  %s : position %s\n", t.c_str(), m["log_position"].boolean() ? "du journal" : "de HydroBridge");
    }
    CHECK(best.size() == 3);
    for (const auto& x : best) {
      const std::string& t = x.first;
      std::printf("Journal, %s : %zu pings ; écart à l'écho vrai %.2f m (médiane), %.2f m (max) ; au centre de la cible "
                  "%.2f m ; hauteur du sonar %+.2f m ; ombre %.2f m ; hauteur %.2f m (vraie %.2f)\n", t.c_str(),
                  dist[t].size(), Median(dist[t]), *std::max_element(dist[t].begin(), dist[t].end()), Median(center[t]),
                  Median(alt[t]), Median(shadow[t]), Median(height[t]), targets[t].height);
      // position du journal (décalage de l'écran) ; hauteur lissée sur ± 12 pings (5 s), fond en pente
      CHECK(Median(dist[t]) < 5 && std::fabs(Median(alt[t])) < 1.0);
      CHECK(std::fabs(Median(height[t]) - targets[t].height) < 0.25 * targets[t].height + 0.2);
    }

    // ajout : nom vide, puis épave nommée ; client déjà connecté
    ContactClient B;
    B.start(port, kMe);
    CHECK(B.wait([&] { return B.cl.view().hasStatus; }));
    r = P.call("contact_save", best["bloc_C"] + R"(,"kind":"other","label":" ","note":"")");
    CHECK(r["type"].str() == "contact_save" && r["contact"]["label"].str() == "Contact 1");
    CHECK(r["contact"]["length_m"].type() == Json::Null && r["contact"]["simulated"].boolean());
    const std::string blockId = r["contact"]["id"].str();
    r = P.call("contact_save", best["epave_A"] + R"(,"kind":"wreck","label":"Épave ? <A&B>","note":"mât\ncouché","length_m":20,"width_m":5.5)");
    CHECK(r["type"].str() == "contact_save" && r["contact"]["thumb"].boolean());
    wreckId = r["contact"]["id"].str();
    r = P.call("contact_save", q0 + ",\"t_us\":" + std::to_string(t0 + 8500000) + R"(,"y_m":20,"kind":"rock","label":"Roche","note":"")");
    CHECK(r["type"].str() == "contact_save" && r["contact"]["height_m"].type() == Json::Null);  // sans ombre
    rockId = r["contact"]["id"].str();
    CHECK(P.find("contacts_changed") >= 0);
    CHECK(B.wait([&] { return B.at.size() == 3; }));
    const c2::Contact w = B.at[wreckId];
    CHECK(w.label == "Épave ? <A&B>" && w.kind == "wreck" && w.simulated && w.origin == "operator");
    CHECK(w.lengthM == 20 && w.widthM == 5.5 && std::fabs(w.heightM - bestH["epave_A"]) < 0.01);
    CHECK(DistanceM(w.lat, w.lon, wreckLat, wreckLon) < 0.01 && w.note.find("mât\ncouché") == 0);
    CHECK(!std::isfinite(B.at[rockId].heightM) && B.at[blockId].label == "Contact 1");
    CHECK(B.thumbs[wreckId].compare(1, 3, "PNG") == 0);
    std::string body, head;
    CHECK(HttpGet(port, "GET", "/contact.png?session=session&id=" + wreckId, body, &head) == 200 && body == B.thumbs[wreckId]);
    CHECK(HttpGet(port, "GET", "/contact.png?session=session&id=x", body) == 404);
    std::printf("Vignette de l'épave : %zu octets\n", B.thumbs[wreckId].size());

    // modification : ombre effacée puis remise, point inchangé
    const std::string qe = R"("session":"session","id":")" + wreckId + "\"";
    r = P.call("contact_measure", qe);
    CHECK(r["height_m"].type() == Json::Null && std::fabs(r["lat"].num() - wreckLat) < 1e-9);
    r = P.call("contact_save", qe + R"(,"kind":"wreck","label":"Épave","note":"")");
    CHECK(r["type"].str() == "contact_save");
    CHECK(B.wait([&] { return B.at[wreckId].label == "Épave" && !std::isfinite(B.at[wreckId].heightM); }));
    CHECK(DistanceM(B.at[wreckId].lat, B.at[wreckId].lon, wreckLat, wreckLon) < 0.01 && !B.thumbs[wreckId].empty());

    // contour (T19e, suite, A-VALIDER Q70 b) : bord proche de l'écho à l'aller, bord lointain au retour ; centre,
    // longueur, largeur comparés à la vérité (20 × 5 m) ; gardé, envoyé à BathyView, écrit dans le GPX
    std::string outline = "[";
    {
      std::vector<std::array<double, 2>> ring;
      const size_t n = nearSide.size(), step = std::max<size_t>(1, (n + 29) / 30);
      for (size_t i = 0; i < n; i += step) ring.push_back(nearSide[i]);
      ring.push_back(nearSide.back());
      ring.push_back(farSide.back());
      for (size_t i = (n - 1) / step * step + 1; i-- > 0;)
        if (i % step == 0) ring.push_back(farSide[i]);
      for (const auto& v : ring)
        outline += (outline.size() > 1 ? "," : "") + std::string("[") + std::to_string(static_cast<int64_t>(v[0])) + "," + Num(v[1]) + "]";
      outline += "]";
      CHECK(ring.size() >= 3 && ring.size() <= 64);
    }
    r = P.call("contact_measure", qe + ",\"outline\":" + outline);
    CHECK(r["type"].str() == "contact_measure" && r["outline"].isObject());
    const double oLen = r["outline"]["length_m"].num(), oWid = r["outline"]["width_m"].num();
    const double oDist = DistanceM(r["lat"].num(), r["lon"].num(), targets["epave_A"].lat, targets["epave_A"].lon);
    std::printf("Contour de l'épave : %.1f × %.1f m (vraie 20 × 5), cap %.0f° (vrai 60°), centre à %.1f m de la vraie position "
                "(point seul : %.1f m)\n", oLen, oWid, r["outline"]["heading_deg"].num(), oDist,
                DistanceM(wreckLat, wreckLon, targets["epave_A"].lat, targets["epave_A"].lon));
    CHECK(std::fabs(oLen - 20) < 5 && oWid > 2 && oWid < 10 && oDist < 5);
    r = P.call("contact_save", qe + ",\"outline\":" + outline + R"(,"kind":"wreck","label":"Épave","note":"","length_m":20,"width_m":5)");
    CHECK(r["type"].str() == "contact_save" && r["contact"]["outline"].size() >= 3);
    const double outLat = r["contact"]["lat"].num(), outLon = r["contact"]["lon"].num();
    CHECK(B.wait([&] { return B.at[wreckId].outline.size() >= 3; }));
    CHECK(DistanceM(B.at[wreckId].lat, B.at[wreckId].lon, outLat, outLon) < 0.01);
    // mesure sans contour : contour gardé ; contour vide : effacé, position du point ; remis
    r = P.call("contact_measure", qe);
    CHECK(r["outline"].isObject() && std::fabs(r["lat"].num() - outLat) < 1e-9);
    r = P.call("contact_measure", qe + R"(,"outline":[])");
    CHECK(r["type"].str() == "contact_measure" && !r.has("outline") && std::fabs(r["lat"].num() - wreckLat) < 1e-9);
    CHECK(P.call("contact_measure", qe + R"(,"outline":[[1,2],[3,4]])")["code"].str() == "invalid");
    CHECK(P.call("contact_measure", qe + R"(,"outline":[[1,2],[3,4],["x",5]])")["code"].str() == "invalid");

    // refus
    CHECK(P.call("contact_save", q0 + R"(,"y_m":20,"kind":"rock")")["code"].str() == "invalid");
    CHECK(P.call("contact_save", best["bloc_C"] + R"(,"kind":"baleine")")["code"].str() == "invalid");
    CHECK(P.call("contact_save", best["bloc_C"] + R"(,"kind":"other","length_m":-3)")["code"].str() == "invalid");
    CHECK(P.call("contact_save", best["bloc_C"] + R"(,"kind":"other","length_m":"x")")["code"].str() == "invalid");
    // arguments écrits hors de CHECK : MSVC 2022 refuse #c sur une chaîne brute suivie de "\"" (C2017)
    const std::string longLabel = best["bloc_C"] + ",\"kind\":\"other\",\"label\":\"" + std::string(500, 'a') + "\"";
    CHECK(P.call("contact_save", longLabel)["code"].str() == "invalid");
    const std::string otherSide = q0 + ",\"t_us\":" + std::to_string(t0 + 8500000) +
                                  ",\"y_m\":20,\"shadow_start_m\":-21,\"shadow_end_m\":-23";
    CHECK(P.call("contact_measure", otherSide)["code"].str() == "invalid");
    CHECK(P.call("contact_save", R"("session":"session","id":"inconnu","kind":"other")")["code"].str() == "not_found");
    CHECK(P.call("contact_delete", R"("session":"session")")["type"].str() == "error");

    // GPX relu
    CHECK(HttpGet(port, "GET", "/contacts.gpx?session=session", body, &head) == 200);
    CHECK(head.find("application/gpx+xml") != std::string::npos && head.find("session_contacts_SIMULATION.gpx") != std::string::npos);
    std::vector<GpxPoint> g;
    CHECK(ReadGpx(body, g) && g.size() == 3);
    for (const auto& x : g) CHECK(x.name.find("SIMULATION") == 0);
    CHECK(g[1].name.find("Épave") != std::string::npos && DistanceM(g[1].lat, g[1].lon, outLat, outLon) < 0.1);
    CHECK(body.find("contour : 48.") != std::string::npos);
    CHECK(HttpGet(port, "GET", "/contacts.gpx?session=../session", body) == 404);

    // suggestion devenue un contact : plus proposée
    CHECK(P.call("targets_find", f0 + "careful\"")["targets"].size() == 0);

    // contact demandé depuis la carte (T19k, A-VALIDER Q72 a à c) : deux pages appairées prévenues, la première qui ouvre
    // l'emporte ; le point rendu par la mesure est celui de la carte ; aucun contact n'est créé
    {
      RawClient P2;
      CHECK(P2.connect(port) && P2.hello({"state"}));
      CHECK(P.call("contact_ready")["type"].str() == "contact_ready" && P2.call("contact_ready")["type"].str() == "contact_ready");
      const auto ask = [&](double lat, double lon) {
        const int64_t rq = B.cl.requestContactAt(lat, lon, "session");
        return rq > 0 && WaitFor([&] { return !B.cl.view().contactPending; });
      };
      for (const char* t : {"epave_A", "roche_B", "bloc_C"}) {
        const size_t from = P.count(), from2 = P2.count();
        const double la = targets[t].lat, lo = targets[t].lon;
        CHECK(ask(la, lo));
        const c2::ClientView v = B.cl.view();
        CHECK(v.contactErrorCode.empty() && v.contactAnswer.pages == 2 && v.contactAnswer.passes >= 1);
        CHECK(WaitFor([&] { return P.find("contact_request", from, v.contactAnswer.id) >= 0 && P2.find("contact_request", from2, v.contactAnswer.id) >= 0; }));
        const std::string idq = "\"id\":\"" + v.contactAnswer.id + "\"";
        r = P2.call("contact_request_take", idq);
        CHECK(r["type"].str() == "contact_request_take" && r["session"].str() == "session");
        CHECK(static_cast<int>(r["passes"].size()) == v.contactAnswer.passes);
        CHECK(WaitFor([&] { return P.find("contact_request_end", from, v.contactAnswer.id) >= 0; }));
        CHECK(P.call("contact_request_take", idq)["code"].str() == "not_found");
        double last = 0;
        for (const Json& x : r["passes"].items()) {
          const Json m = P2.call("contact_measure", R"("session":"session","log":")" + x["log"].str() + "\",\"channel\":" +
                                 std::to_string(x["channel"].integer()) + ",\"t_us\":" + std::to_string(x["t_log_us"].integer()) + ",\"y_m\":" + Num(x["y_m"].num()));
          CHECK(m["type"].str() == "contact_measure");
          const double off = DistanceM(la, lo, m["lat"].num(), m["lon"].num());
          std::printf("Depuis la carte, %s : passage à %.1f m, %.1f m oblique ; point mesuré à %.2f m du point demandé\n", t,
                      x["distance_m"].num(), x["slant_m"].num(), off);
          CHECK(off < 1.0 && x["distance_m"].num() >= last);
          last = x["distance_m"].num();
        }
      }
      CHECK(ask(48.0, -4.0) && B.cl.view().contactErrorCode == "not_found");
      P2.ws.close();
      CHECK(WaitFor([&] { return ask(targets["epave_A"].lat, targets["epave_A"].lon) && B.cl.view().contactAnswer.pages == 1; }));
      CHECK(P.call("contact_list", R"("session":"session")")["contacts"].size() == 3);
    }

    // suppression
    const std::string delBlock = "\"session\":\"session\",\"id\":\"" + blockId + "\"";
    CHECK(P.call("contact_delete", delBlock)["type"].str() == "contact_delete");
    CHECK(B.wait([&] { return B.at.size() == 2 && !B.at.count(blockId); }));
    CHECK(P.call("contact_list", R"("session":"session")")["contacts"].size() == 2);
    a.stop();
  }
  // appareil non appairé : lecture et GPX libres, commandes refusées ; contacts relus, suppression gardée
  {
    app::App a;
    if (StartApp(a, base / "conf", cfg, false)) return 1;
    RawClient P;
    CHECK(P.connect(a.port()) && P.hello({}));
    CHECK(P.call("contact_list", R"("session":"session")")["contacts"].size() == 2);
    CHECK(P.call("contact_save", q0 + R"(,"t_us":1,"y_m":20,"kind":"rock")")["code"].str() == "refused");
    const std::string delWreck = "\"session\":\"session\",\"id\":\"" + wreckId + "\"";
    CHECK(P.call("contact_delete", delWreck)["code"].str() == "refused");
    // recherche libre (roche écartée et épave gardée retenues) ; écarter, se dire prête et ouvrir : appareils appairés
    const std::string find = "\"mode\":\"careful\"," + q0;
    CHECK(P.call("targets_find", find)["targets"].size() == 0);
    CHECK(P.call("target_dismiss", q0 + R"(,"t0_us":1,"t1_us":1,"slant_m":1)")["code"].str() == "refused");
    CHECK(P.call("contact_ready")["code"].str() == "refused");
    CHECK(P.call("contact_request_take", R"("id":"x")")["code"].str() == "refused");
    const Json at = P.call("contact_at", "\"lat\":" + std::to_string(targets["epave_A"].lat) + ",\"lon\":" + std::to_string(targets["epave_A"].lon));
    CHECK(at["type"].str() == "contact_at_ok" && at["pages"].integer() == 0 && !at["id"].str().empty());
    std::string body;
    CHECK(HttpGet(a.port(), "GET", "/contacts.gpx?session=session", body) == 200);
    std::vector<GpxPoint> g;
    CHECK(ReadGpx(body, g) && g.size() == 2);
    const Json list = P.call("contact_list", R"("session":"session")");
    CHECK(list["contacts"].size() == 2);
    bool kept = false;  // contour relu de contacts.json
    for (const Json& x : list["contacts"].items()) kept = kept || (x["id"].str() == wreckId && x["outline"].size() >= 3);
    CHECK(kept);
    a.stop();
  }
  std::printf("Contacts sur journal : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. en direct
int TestLive(const fs::path& base, const fs::path& d) {
  std::vector<Write> idx;
  CHECK(LoadIndex(d / "index_t19d.tsv", idx));
  std::map<std::string, std::string> files;
  CHECK(ReadAll(d / "simule_nmea_t19d.nmea", files["nmea0183_udp"]) && ReadAll(d / "simule_ping1d_t19d.bin", files["ping1d_udp"]) &&
        ReadAll(d / "simule_omniscan450_t19d.bin", files["omniscan_tcp"]));
  Csv side;
  std::map<std::string, Truth> targets;
  CHECK(LoadCsv(d / "truth_sidescan_t19d.csv", side) && LoadTargets(d / "truth_targets_t19d.csv", targets));
  int portO = 0;
  Sock lo = Listener(portO);
  CHECK(lo != kNoSock);
  app::AppConfig cfg;
  bool isConfig = false;
  std::vector<std::string> errors;
  CHECK(app::RegistryConfig(Registry(), cfg, isConfig, errors) && isConfig && cfg.connections.size() == 3);
  {
    const app::AppConfig b = BaseConfig(base / "direct");
    cfg.language = b.language;
    cfg.dataDir = b.dataDir;
    cfg.recordAtStart = false;
    cfg.simulation = true;
    cfg.netAddress = b.netAddress;
    cfg.netPort = 0;
    cfg.forward.enabled = false;
  }
  for (auto& c : cfg.connections) {
    c.address = "127.0.0.1";
    c.port = c.name == "omniscan" ? portO : 0;
  }
  app::App a;
  if (StartApp(a, base / "conf_direct", cfg)) return 1;
  std::string err;
  CHECK(a.startRecording(err));
  Sock to = AcceptWithin(lo, 10000);
  CHECK(to != kNoSock);
  int pG = 0, pP = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : a.connections()) {
      if (c.name == "gnss") pG = c.localPort;
      if (c.name == "ping1d") pP = c.localPort;
    }
    return pG > 0 && pP > 0;
  }));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in aG = Loopback(pG), aP = Loopback(pP);
  double tStart = 0;
  for (const Write& w : idx)
    if (w.t >= 1) {
      tStart = w.t;
      break;
    }
  std::atomic<double> now{0};
  std::atomic<bool> bad{false}, quit{false};
  std::thread feed([&] {  // écritures au rythme du levé, jusqu'à 226 s : la mosaïque en
                            // direct part après 300 pings placés (30 s) ; la roche est vue de 195,7 à 198,3 s
    const auto w0 = std::chrono::steady_clock::now();
    for (const Write& w : idx) {
      if (w.t > 226 || quit) break;
      const double at = w.t < 1 ? 0.0 : w.t - tStart + 0.5;
      std::this_thread::sleep_until(w0 + std::chrono::microseconds(static_cast<int64_t>(at * 1e6)));
      const char* p = files.at(w.output).data() + w.pos;
      if (w.output == "omniscan_tcp") {
        if (!SendAll(to, p, size_t(w.size))) bad = true;
      } else {
        const sockaddr_in& x = w.output == "ping1d_udp" ? aP : aG;
        sendto(udp, p, static_cast<int>(w.size), 0, reinterpret_cast<const sockaddr*>(&x), sizeof x);
      }
      now = w.t;
    }
    now = 1e9;
  });
  const int res = [&]() -> int {
    RawClient P;
    CHECK(P.connect(a.port()) && P.hello({}));
    ContactClient B;
    B.start(a.port(), "cccccccc-0000-4000-8000-0000000019e2");
    CHECK(WaitFor([&] { return now.load() > 200; }, 40000));
    std::vector<double> dist, center, height, alt;
    std::string pick;
    size_t seen = 0;
    for (size_t i = 0; i < side.rows.size(); ++i) {
      const double end = side.num(i, "shadow_end_m"), smax = side.num(i, "slant_max_m"), smin = side.num(i, "slant_min_m");
      if (side.str(i, "target") != "roche_B" || side.num(i, "t_sim") > 200 || !std::isfinite(end)) continue;
      ++seen;
      const double sg = side.str(i, "side") == "port" ? -1 : 1;
      const int64_t t = static_cast<int64_t>(side.num(i, "t_us"));
      const std::string q = R"("session":"","log":"live:omniscan","channel":5,"t_us":)" + std::to_string(t) + ",\"y_m\":" +
                            Num(sg * smin) + ",\"shadow_start_m\":" + Num(sg * smax) + ",\"shadow_end_m\":" + Num(sg * end);
      const Json m = P.call("contact_measure", q);
      if (m["type"].str() != "contact_measure") std::printf("  %s\n", m["message"].str().c_str());
      CHECK(m["type"].str() == "contact_measure" && m["simulated"].boolean() && !m["log_position"].boolean());
      dist.push_back(DistanceM(side.num(i, "echo_lat"), side.num(i, "echo_lon"), m["lat"].num(), m["lon"].num()));
      center.push_back(DistanceM(targets["roche_B"].lat, targets["roche_B"].lon, m["lat"].num(), m["lon"].num()));
      if (m["altitude_m"].type() == Json::Number) {
        alt.push_back(m["altitude_m"].num() - side.num(i, "altitude_m"));
        height.push_back(m["height_m"].num());
      }
      if (seen == 13) pick = q;
    }
    CHECK(seen >= 13 && !height.empty());
    std::printf("Direct, roche_B : %zu pings (%zu avec hauteur du sonar) ; écart à l'écho vrai %.2f m (médiane), %.2f m "
                "(max) ; au centre %.2f m ; hauteur du sonar %+.2f m ; hauteur %.2f m (vraie %.2f)\n", seen, height.size(),
                Median(dist), *std::max_element(dist.begin(), dist.end()), Median(center), Median(alt), Median(height),
                targets["roche_B"].height);
    CHECK(Median(dist) < 2 && std::fabs(Median(alt)) < 0.6 && std::fabs(Median(height) - 2.0) < 0.7);
    Json r = P.call("contact_save", pick + R"(,"kind":"rock","label":"","note":"en direct")");
    CHECK(r["type"].str() == "contact_save");
    const std::string id = r["contact"]["id"].str();
    CHECK(P.call("contact_list", R"("session":"")")["contacts"].size() == 1);
    CHECK(B.wait([&] { return B.at.count(id) == 1; }));
    CHECK(B.at[id].simulated && B.at[id].kind == "rock" && B.at[id].label == "Contact 1");
    CHECK(B.wait([&] { return !B.thumbs[id].empty(); }, 40000));  // vignette : mosaïque en direct
    CHECK(a.recording());
    std::printf("Vignette en direct : %zu octets, %zu messages\n", B.thumbs[id].size(), B.all.size());
    std::string e;
    CHECK(WaitFor([&] { return now.load() > 1e8; }, 20000) && !bad);
    CHECK(a.stopRecording(e));
    CHECK(util::FileSize((util::U8Path(a.sessionDir()) / "contacts" / "contacts.json").u8string()) > 0);
    std::string body;
    std::vector<GpxPoint> g;
    CHECK(HttpGet(a.port(), "GET", "/contacts.gpx?session=" + util::U8Path(a.sessionDir()).filename().u8string(), body) == 200);
    CHECK(ReadGpx(body, g) && g.size() == 1 && g[0].name.find("SIMULATION") == 0);
    return 0;
  }();
  quit = true;
  feed.join();
  a.stop();
  CloseSock(udp);
  CloseSock(to);
  CloseSock(lo);
  if (res == 0) std::printf("Contacts en direct : OK\n");
  return res;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, t19e, t19d, only;
  bool keep = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--garder") {
      keep = true;
      continue;
    }
    if (i + 1 >= args.size()) break;
    if (args[i] == "--dir") dir = args[++i];
    else if (args[i] == "--capture") capture = args[++i];
    else if (args[i] == "--t19e") t19e = args[++i];
    else if (args[i] == "--t19d") t19d = args[++i];
    else if (args[i] == "--seul") only = args[++i];
  }
  if (dir.empty() || capture.empty() || t19e.empty() || t19d.empty()) {
    std::printf("usage : test_contacts --dir <d> --capture <c> --t19e <dossier> --t19d <dossier> [--seul journal|direct] [--garder]\n");
    return 2;
  }
  util::SetTranslator(&app::Translate);
  NetInit();
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  int live = 0;
  std::thread th([&] { if (only != "journal") live = TestLive(base, fs::u8path(t19d)); });  // attend surtout : en même temps que le journal
  const int log = only == "direct" ? 0 : TestLog(base, capture, fs::u8path(t19e));
  th.join();
  if (log || live) return 1;
  if (!keep) fs::remove_all(base, ec);
  std::printf("Tous les essais des contacts réussis\n");
  return 0;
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
