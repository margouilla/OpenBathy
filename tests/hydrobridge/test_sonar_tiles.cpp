// OpenBathy - essais de HydroBridge : mosaïque du sonar latéral servie en tuiles à BathyView (T14e)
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

// test_sonar_tiles --dir <d> --capture <hydrosim_n2k_t14d.tsv> --log <simule_hds_t14d.sl2>
// Données SIMULÉES (set T14d de HydroSim, comme hydrobridge_sonar_mosaic ; jamais DATAtest).
// 1. Brut fabriqué à partir de la capture, mosaïque calculée par `hydrobridge sonar --mosaique --levier`.
// 2. `hydrobridge rejeu --servir` : le client du direct de libs/c2 (abonné à « tiles ») reçoit status.products puis
//    les messages tiles (rejeu, dernier lot `final`) ; chaque tuile reçue est comparée à la tuile du GeoTIFF relu et
//    découpé par libs/geo (identique, octet par octet) ; débit mesuré (compression, envoi et réception en boucle
//    locale, décompression).
// 3. Service seul (rejeu du même brut, produit donné par MosaicCatalog) face à un client WebSocket brut : pas de
//    tuiles sans abonnement ; fetch d'une partie de l'emprise (tuiles qui la touchent, puis fetch_end) ; fetch d'un
//    produit inconnu (fetch_end seul) ; resume.tiles (lots suivants seulement) ; identifiant stable.
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"
#include "service/Imagery.h"
#include "service/Service.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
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
namespace c2 = bathycore::c2;
namespace geo = bathycore::geo;
namespace net = bathycore::net;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;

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

bool WaitFor(const std::function<bool()>& f, int ms = 60000) {
  for (int i = 0; i < ms / 10; ++i) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return f();
}

double Seconds(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
  return std::chrono::duration<double>(b - a).count();
}

using TileKey = std::pair<int64_t, int64_t>;  // x, y

struct CliRun {
  int code = -1;
  std::string out, err;
};

CliRun Cli(const std::vector<std::string>& args, cli::CliContext c = cli::CliContext()) {
  CliRun r;
  std::vector<std::string> a = {"hydrobridge"};
  a.insert(a.end(), args.begin(), args.end());
  std::mutex m;
  c.out = [&](const std::string& l) {
    std::lock_guard<std::mutex> lk(m);
    r.out += l + "\n";
    std::printf("  | %s\n", l.c_str());
  };
  c.err = [&](const std::string& l) {
    std::lock_guard<std::mutex> lk(m);
    r.err += l + "\n";
    std::printf("  ! %s\n", l.c_str());
  };
  c.hbVersion = "0.0.0-essai";
  r.code = cli::RunCli(a, c);
  return r;
}

// Client WebSocket brut (messages tels que reçus, binaires compris)
struct RawClient {
  std::mutex m;
  std::vector<net::WsMessage> rx;
  bool closed = false;
  net::WsClient ws;  // en dernier, donc détruit en premier : son fil de lecture se sert des membres ci-dessus
  bool open(int port, std::string& err) {
    net::WsClient::Handlers h;
    h.onMessage = [this](net::WsMessage&& msg) {
      std::lock_guard<std::mutex> lk(m);
      rx.push_back(std::move(msg));
    };
    h.onClose = [this] {
      std::lock_guard<std::mutex> lk(m);
      closed = true;
    };
    return ws.connect("127.0.0.1", port, "/v2", 2000, h, err);
  }
  size_t count() {
    std::lock_guard<std::mutex> lk(m);
    return rx.size();
  }
  std::vector<net::WsMessage> all() {
    std::lock_guard<std::mutex> lk(m);
    return rx;
  }
  // rang du premier message texte de type `type` à partir de `from` ; -1 sinon
  int find(const std::string& type, size_t from = 0, int64_t req = -2) {
    std::lock_guard<std::mutex> lk(m);
    for (size_t k = from; k < rx.size(); ++k) {
      if (rx[k].binary) continue;
      Json j;
      std::string t, e;
      bool major = false;
      if (!c2::ParseEnvelope(rx[k].data, j, t, major, e) || t != type) continue;
      if (req != -2 && j["req"].integer(-1) != req) continue;
      return static_cast<int>(k);
    }
    return -1;
  }
};

// Messages tiles reçus par un client brut : chaque binaire suit son message, tuile vérifiée
int ReadTiles(const std::vector<net::WsMessage>& rx, size_t from, size_t to, std::map<TileKey, std::string>& tiles,
              std::vector<c2::Tiles>& msgs) {
  for (size_t k = from; k < to; ++k) {
    if (rx[k].binary) {
      std::printf("binaire inattendu au rang %zu\n", k);
      return 1;
    }
    Json j;
    std::string t, e;
    bool major = false;
    CHECK(c2::ParseEnvelope(rx[k].data, j, t, major, e));
    if (t != "tiles") continue;
    c2::Tiles m;
    CHECK(c2::Decode(j, m, e));
    for (const auto& r : m.tiles) {
      CHECK(k + 1 < to && rx[k + 1].binary);
      ++k;
      uint32_t bin = 0;
      std::string payload;
      CHECK(c2::DecodeBinary(rx[k].data, bin, payload, e) && int(bin) == r.bin);
      tiles[{r.x, r.y}] = payload;
    }
    msgs.push_back(m);
  }
  return 0;
}

int Test(const fs::path& base, const std::string& capturePath, const std::string& logPath) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string log = (logs / "hds.sl2").u8string();
  fs::copy_file(fs::u8path(logPath), fs::u8path(log), fs::copy_options::overwrite_existing);

  // ---- 1. mosaïque (T14d), relue et découpée par libs/geo
  {
    const CliRun r = Cli({"sonar", "--langue", "fr", sess.u8string(), log, "--mosaique", "--levier", "-3,5;-0,4;3,7"});
    CHECK(r.code == 0 && r.err.empty());
  }
  const std::string tif = (sess / "sonar" / "hds_SIMULATION.mosaique.tif").u8string();
  geo::GeoRaster8 img;
  std::string err;
  CHECK(geo::ReadGeoTiff8(tif, img, err));
  const geo::RasterGround g = geo::GroundOf(img);
  std::vector<geo::Tile8> ref;
  CHECK(geo::TileRaster8(img, g.level, ref));
  std::map<TileKey, const geo::Tile8*> expected;
  for (const auto& t : ref) expected[{t.x, t.y}] = &t;
  double lo = 0, hi = 0;
  CHECK(geo::RasterStretch(img, lo, hi));
  std::printf("Mosaïque : %d × %d pixels, niveau natif %d (résolution %.3f m), %zu tuiles\n", img.width, img.height,
              g.level, g.resM, ref.size());
  // compression (temps du service)
  service::ImageryProduct built;
  CHECK(service::BuildMosaicProduct(img, built, err));
  CHECK(built.info.tiles == int64_t(ref.size()) && built.info.level == g.level);

  // ---- 2. rejeu servi : client du direct de libs/c2
  c2::Client cl;
  std::atomic<bool> started{false};
  cli::CliContext cc;
  cc.servePort = 0;
  cc.onServing = [&](int port) {
    c2::ClientOptions o;
    o.host = "127.0.0.1";
    o.port = port;
    o.version = "essai";
    o.clientId = "cccccccc-0000-4000-8000-000000000000";
    o.retryMs = 200;
    o.subscribe = {"status", "soundings", "journal", "tiles"};
    cl.start(o);
    started = true;
  };
  std::vector<c2::TileBatch> got;
  std::chrono::steady_clock::time_point tFirst{}, tFinal{};
  std::atomic<bool> done{false};
  bool finalSeen = false;
  std::thread collector([&] {
    while (!done.load()) {
      std::vector<c2::TileBatch> b;
      if (started.load() && cl.takeTiles(b)) {
        if (got.empty()) tFirst = std::chrono::steady_clock::now();
        for (auto& x : b) {
          if (x.isFinal) {
            finalSeen = true;
            tFinal = std::chrono::steady_clock::now();
          }
          got.push_back(std::move(x));
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  });
  const CliRun rs = Cli({"rejeu", "--langue", "fr", sess.u8string(), "--servir", "--vitesse", "100"}, cc);
  WaitFor([&] { return finalSeen; }, 10000);
  done = true;
  collector.join();
  const c2::ClientView v = cl.view();
  cl.stop();
  CHECK(rs.code == 0 && rs.err.empty());
  CHECK(rs.out.find("mosaïque servie après le rejeu : hds_SIMULATION.mosaique.tif") != std::string::npos);
  CHECK(rs.out.find("tuiles envoyées : " + std::to_string(built.batches.size()) + " messages, " +
                    std::to_string(ref.size()) + " tuiles") != std::string::npos);
  CHECK(finalSeen && v.tilesLost == 0 && v.tilesReceived == ref.size());
  // status.products : description du produit
  CHECK(v.status.products.size() == 1);
  const c2::StatusProduct& p = v.status.products[0];
  CHECK(p.kind == "mosaic" && p.simulated && p.unit == "niveau" && p.level == g.level && p.log == "hds.sl2");
  CHECK(p.hasGrid && p.lonWest == img.lonWest && p.latNorth == img.latNorth && p.dLon == img.dLon &&
        p.dLat == img.dLat && p.width == img.width && p.height == img.height);
  CHECK(p.hasStretch && p.lo == lo && p.hi == hi && p.tiles == int64_t(ref.size()) && p.isFinal);
  CHECK(p.hasBbox && p.t0 > 0 && p.t1 > p.t0 && p.chan >= 0 && !p.rev.empty());
  CHECK(p.id.size() == 36 && p.id[14] == '5');
  // tuiles reçues = tuiles du GeoTIFF, octet par octet
  std::set<TileKey> seen;
  uint64_t zBytes = 0;
  const auto t0 = std::chrono::steady_clock::now();
  std::vector<uint8_t> px;
  for (size_t k = 0; k < got.size(); ++k) {
    const c2::TileBatch& b = got[k];
    CHECK(b.product == p.id && b.replay && b.simulated && b.level == g.level && b.seq == int64_t(k) + 1);
    CHECK(b.isFinal == (k + 1 == got.size()) && b.tiles.size() <= c2::kMaxTilesPerMessage);
    for (const auto& t : b.tiles) {
      auto it = expected.find({t.x, t.y});
      CHECK(it != expected.end() && seen.insert({t.x, t.y}).second);
      CHECK(c2::InflateTile(t.z, px) && px == it->second->px);
      zBytes += t.z.size();
    }
  }
  const double inflateS = Seconds(t0, std::chrono::steady_clock::now());
  CHECK(seen.size() == ref.size());
  const double rawMiB = double(ref.size()) * 65536.0 / 1048576.0, zMiB = double(zBytes) / 1048576.0;
  const double netS = Seconds(tFirst, tFinal);
  std::printf("Débit : %zu tuiles, %.2f Mio bruts, %.3f Mio compressés (rapport %.1f) ; compression %.3f s "
              "(%.1f Mio/s bruts) ; réception en boucle locale %.3f s ; décompression %.3f s (%.1f Mio/s bruts)\n",
              ref.size(), rawMiB, zMiB, rawMiB / std::max(zMiB, 1e-9), built.encodeS,
              rawMiB / std::max(built.encodeS, 1e-6), netS, inflateS, rawMiB / std::max(inflateS, 1e-6));

  // ---- 3. service seul face à un client brut : fetch, resume
  cli::RawSessionInfo s;
  std::vector<std::string> files;
  CHECK(cli::FindSessionFiles(sess.u8string(), files, err) && cli::OpenRawSession(files, s, err));
  service::MosaicCatalog cat;
  std::vector<std::string> notes;
  CHECK(cat.scan((sess / "sonar").u8string(), s.sessionId, s.simulated, &notes) && notes.empty());
  CHECK(cat.products().size() == 1 && cat.products()[0]->info.id == p.id);  // identifiant stable
  CHECK(!cat.scan((sess / "sonar").u8string(), s.sessionId, s.simulated));  // rien de changé
  const auto prod = cat.products()[0];
  const fs::path jdir = base / "journal_servi";
  fs::create_directories(jdir);
  auto feed = std::make_shared<service::ReplayFeed>(cli::MakeReplayFeed(s, nullptr));
  feed->speed = 100;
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
  CHECK(svc.setProducts(svc.session(), cat.products()));
  CHECK(!svc.setProducts("autre", cat.products()));
  const std::string S = svc.session();
  RawClient a;
  CHECK(a.open(svc.wsPort(), err));
  a.ws.sendText(R"({"type":"hello","proto":"2.0","from":"essai","subscribe":["status"]})");
  CHECK(WaitFor([&] { return a.find("status") >= 0; }));
  // tuiles gardées jusqu'à la fin du rejeu des sondes : fetch servi ensuite
  const double* pb = prod->info.bbox;
  const double box[4] = {pb[0], pb[1], 0.5 * (pb[0] + pb[2]), 0.5 * (pb[1] + pb[3])};  // quart sud-ouest
  char fetch[512];
  std::snprintf(fetch, sizeof fetch,
                R"({"type":"fetch","proto":"2.0","session":"%s","req":7,"tiles":{"product":"%s","bbox":[%.9f,%.9f,%.9f,%.9f]}})",
                S.c_str(), prod->info.id.c_str(), box[0], box[1], box[2], box[3]);
  a.ws.sendText(fetch);
  std::snprintf(fetch, sizeof fetch,
                R"({"type":"fetch","proto":"2.0","session":"%s","req":8,"tiles":{"product":"inconnu"}})", S.c_str());
  a.ws.sendText(fetch);
  CHECK(WaitFor([&] { return a.find("fetch_end", 0, 8) >= 0 && a.find("fetch_end", 0, 7) >= 0; }));
  CHECK(svc.replayFinished());
  {
    const auto rx = a.all();
    const int e7 = a.find("fetch_end", 0, 7);
    std::map<TileKey, std::string> tiles;
    std::vector<c2::Tiles> msgs;
    if (ReadTiles(rx, 0, size_t(e7), tiles, msgs)) return 1;
    size_t inBox = 0;
    for (const auto& t : ref) inBox += c2::TileInBox(g.level, t.x, t.y, box);
    CHECK(!tiles.empty() && tiles.size() == inBox && tiles.size() < ref.size());
    for (const auto& kv : tiles) {
      CHECK(c2::TileInBox(g.level, kv.first.first, kv.first.second, box));
      CHECK(c2::InflateTile(kv.second, px) && px == expected.at(kv.first)->px);
    }
    for (const auto& m : msgs) CHECK(m.replay && m.req == 7 && m.session == S && m.product == prod->info.id);
    std::printf("fetch d'un quart de l'emprise : %zu tuiles sur %zu, %zu messages\n", tiles.size(), ref.size(),
                msgs.size());
  }
  // client abonné avec resume.tiles : lots suivants seulement
  RawClient b;
  CHECK(b.open(svc.wsPort(), err));
  const int64_t last = prod->info.seq;
  CHECK(last >= 2);
  char hello[512];
  std::snprintf(hello, sizeof hello,
                R"({"type":"hello","proto":"2.0","from":"essai","subscribe":["status","tiles"],"resume":{"session":"%s","soundings":{"1":999999},"tiles":{"%s":%lld}}})",
                S.c_str(), prod->info.id.c_str(), static_cast<long long>(last - 2));
  b.ws.sendText(hello);
  CHECK(WaitFor([&] {
    const auto rx = b.all();
    std::map<TileKey, std::string> t;
    std::vector<c2::Tiles> m;
    return ReadTiles(rx, 0, rx.size(), t, m) == 0 && !m.empty() && m.back().isFinal;
  }));
  {
    const auto rx = b.all();
    std::map<TileKey, std::string> t;
    std::vector<c2::Tiles> m;
    if (ReadTiles(rx, 0, rx.size(), t, m)) return 1;
    CHECK(m.size() == 2 && m[0].seq == last - 1 && m[1].seq == last && m[0].replay && m[1].isFinal);
    CHECK(t.size() == prod->batches[size_t(last - 2)].refs.size() + prod->batches[size_t(last - 1)].refs.size());
  }
  // client abonné sans resume : produit en entier ; le client brut « a » (sans abonnement) n'a rien reçu d'autre
  RawClient c;
  CHECK(c.open(svc.wsPort(), err));
  c.ws.sendText(R"({"type":"hello","proto":"2.0","from":"essai","subscribe":["tiles"]})");
  CHECK(WaitFor([&] {
    const auto rx = c.all();
    std::map<TileKey, std::string> t;
    std::vector<c2::Tiles> m;
    return ReadTiles(rx, 0, rx.size(), t, m) == 0 && t.size() == ref.size();
  }));
  {  // « a » n'est pas abonné : seulement les réponses à son fetch 7
    const auto rx = a.all();
    std::map<TileKey, std::string> t;
    std::vector<c2::Tiles> m;
    if (ReadTiles(rx, 0, rx.size(), t, m)) return 1;
    for (const auto& x : m) CHECK(x.req == 7);
  }
  // binaire envoyé au service : refusé, connexion fermée
  c.ws.send(net::WsMessage{true, "xx"});
  CHECK(WaitFor([&] { return c.find("error") >= 0; }));
  const service::ServiceStats st = svc.stats();
  svc.stopRecording();
  svc.stop();
  std::printf("service : %llu messages tiles, %llu tuiles, %llu octets\n",
              static_cast<unsigned long long>(st.tileMessages), static_cast<unsigned long long>(st.tilesSent),
              static_cast<unsigned long long>(st.tileBytes));
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, logPath;
  for (size_t i = 1; i + 1 < args.size(); ++i) {
    if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--capture") capture = args[i + 1];
    else if (args[i] == "--log") logPath = args[i + 1];
  }
  if (dir.empty() || capture.empty() || logPath.empty()) {
    std::printf("usage : test_sonar_tiles --dir <d> --capture <c> --log <j>\n");
    return 2;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  const int r = Test(base, capture, logPath);
  if (r == 0) {
    fs::remove_all(base, ec);
    std::printf("Tous les essais des tuiles de la mosaïque réussis\n");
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
