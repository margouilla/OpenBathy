// OpenBathy - essais de HydroBridge : mosaïque du sonar latéral en direct sur relecture d'un journal (T19b)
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

// test_sonar_live --dir <d> --capture <hydrosim_n2k_t14d.tsv> --log <simule_hds_t14d.sl2> [--vitesse <x>] [--garder]
// Données SIMULÉES (set T14d de HydroSim, comme hydrobridge_sonar_tiles ; jamais DATAtest).
// 1. Brut fabriqué à partir de la capture ; `sonar --mosaique --levier` (recette et mosaïque de post-traitement).
//    `rejeu --servir --vitesse 100 --sonar <journal>` : le client du direct de libs/c2 reçoit la mosaïque en direct
//    (même produit que la mosaïque de post-traitement, seq 1, 2… sans trou, lots d'au plus 64 tuiles, `final` au
//    dernier), puis la mosaïque de post-traitement qui la remplace (rev changé : seq repartis de 1, tuiles = GeoTIFF).
//    Dernière version de chaque tuile en direct = tuiles d'une LiveSideScan calculée par l'essai (recalage et bras
//    de levier de la recette, piste de HydroBridge, étirement figé aux 300 premiers pings placés), octet par octet.
// 2. Service et SonarLive dans l'essai, rejeu à la vitesse --vitesse (10 par défaut, 25 avec HB_TEST_LIGHT=1) :
//    tuiles reçues = LiveSideScan de la source (MosaicToRaster + TileRaster8, étirement figé) ; status.products
//    (grille, emprise, niveau, final) = image finale ; un client arrivé après coup reçoit chaque tuile une seule fois
//    (versions précédentes retirées des anciens lots) ; un envoi par seconde de levé au plus (période divisée par la
//    vitesse : envois et débit comme au rythme ×1) ; délai (réception du ping → réception de la tuile par le
//    client), débit, temps de calcul par ping et par tuile mesurés.
// Les fichiers sont effacés à la fin (gardés en cas d'échec, ou avec --garder : session `<d>/session` et journal
// `<d>/journaux/hds.sl2` pour un essai à l'œil avec BathyView).

#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"
#include "service/Imagery.h"
#include "service/Service.h"
#include "service/SonarLive.h"
#include "service/SonarRecipe.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/geo/RasterTiles.h"
#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/LiveTiles.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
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
namespace sonar = bathycore::sonar;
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


int64_t WallNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// Lots reçus par un client de libs/c2, avec l'heure de réception (horloge monotone)
struct Collector {
  c2::Client cl;
  std::atomic<bool> started{false}, done{false};
  std::mutex m;
  std::vector<c2::TileBatch> got;
  std::vector<int64_t> at;
  int finals = 0;
  std::thread th;
  void start(int port, const char* id) {
    c2::ClientOptions o;
    o.host = "127.0.0.1";
    o.port = port;
    o.version = "essai";
    o.clientId = id;
    o.retryMs = 200;
    o.subscribe = {"status", "tiles"};
    cl.start(o);
    started = true;
  }
  void run() {
    th = std::thread([this] {
      while (!done.load()) {
        std::vector<c2::TileBatch> b;
        if (started.load() && cl.takeTiles(b)) {
          const int64_t now = WallNs();
          std::lock_guard<std::mutex> lk(m);
          for (auto& x : b) {
            finals += x.isFinal ? 1 : 0;
            got.push_back(std::move(x));
            at.push_back(now);
          }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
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
};

using Tiles = std::map<TileKey, std::vector<uint8_t>>;

// Dernière version de chaque tuile des lots [a, b[ ; `once` : nombre de fois que chaque tuile a été reçue
int LastVersions(const std::vector<c2::TileBatch>& got, size_t a, size_t b, Tiles& out, std::map<TileKey, int>* once) {
  for (size_t k = a; k < b; ++k)
    for (const auto& t : got[k].tiles) {
      std::vector<uint8_t> px;
      CHECK(c2::InflateTile(t.z, px));
      out[{t.x, t.y}] = std::move(px);
      if (once) ++(*once)[{t.x, t.y}];
    }
  return 0;
}

int SameTiles(const Tiles& got, const std::vector<geo::Tile8>& ref, const char* what) {
  size_t diffPx = 0, diffTiles = 0;
  for (const auto& t : ref) {
    auto it = got.find({t.x, t.y});
    if (it == got.end()) {
      ++diffTiles;
      continue;
    }
    size_t d = 0;
    for (size_t q = 0; q < t.px.size(); ++q) d += it->second[q] != t.px[q];
    diffPx += d;
    diffTiles += d > 0;
  }
  std::printf("%s : %zu tuiles reçues, %zu attendues, %zu différentes (%zu pixels)\n", what, got.size(), ref.size(),
              diffTiles, diffPx);
  CHECK(got.size() == ref.size() && diffTiles == 0);
  return 0;
}

// Mosaïque en direct calculée par l'essai : recette (recalage, bras de levier, pas), piste de HydroBridge, pings du
// journal un par un, étirement figé aux 300 premiers pings placés ; tuiles du niveau natif figé au même moment
int Reference(const fs::path& sess, const std::string& log, std::vector<geo::Tile8>& tiles, int& level) {
  std::string text, err;
  Json j;
  const std::string stem = fs::u8path(log).stem().u8string();
  CHECK(bathycore::util::ReadWholeFile((sess / "sonar" / (stem + "_SIMULATION.sonar.json")).u8string(), text));
  CHECK(Json::Parse(text, j, err));
  sonar::TimeAlignResult r;
  sonar::TimeAlignOptions ro;
  CHECK(service::ParseSonarAlignment(j, r, ro) && r.hbNavigation);
  double lever[3] = {0, 0, 0};
  std::string src;
  CHECK(service::SonarRecipeLever(j, lever, src));
  std::vector<sonar::TrackPoint> track;
  CHECK(cli::SonarSessionTrack(sess.u8string(), track, nullptr, err));
  sonar::TrackNavigation nav(track, r);
  sonar::LiveSideScanOptions o;
  for (int k = 0; k < 3; ++k) o.lever[k] = lever[k];
  o.pixel = j["mosaic"]["pixel_m"].num();
  sonar::LiveSideScan L(o);
  sonar::SonarLog sl;
  CHECK(sl.Open(log, err));
  sonar::SonarFrame fr;
  sonar::SideScanInfo st;
  bool frozen = false;
  while (sl.Next(fr)) {
    sonar::LivePing p;
    if (!sonar::LivePingOf(sl, fr, p)) continue;
    const int64_t logUs = p.tUs;
    p.navOk = nav.At(logUs, p.nav);
    p.tUs = r.GnssUs(logUs);
    if (L.Push(p) && !frozen && L.Stats().placed >= 300) {
      L.Stretch(st);
      sonar::MosaicExtent e;
      sonar::MosaicGrid g;
      CHECK(sonar::MosaicExtentOf(L.Mosaic(), e) && sonar::MosaicGridOf(L.Mosaic(), e, g));
      level = g.level;
      frozen = true;
    }
  }
  L.Finish();
  CHECK(frozen);
  geo::GeoRaster8 img;
  CHECK(sonar::MosaicToRaster(L.Mosaic(), st, img));
  CHECK(geo::TileRaster8(img, level, tiles));
  std::printf("Référence : %lld pings placés sur %lld, étirement figé %.3f – %.3f, niveau %d, %zu tuiles\n",
              L.Stats().placed, L.Stats().pings, st.lo, st.hi, level, tiles.size());
  return 0;
}

// ---- 1. chemin de la commande : rejeu servi avec --sonar, remplacement par la mosaïque de post-traitement
// (journal .sl2 du HDS, puis journaux Humminbird et Garmin du même navire, T19f : chacun dans sa session)
int TestCli(const fs::path& base, const fs::path& sess, const std::string& log) {
  const std::string file = fs::u8path(log).filename().u8string(), stem = fs::u8path(log).stem().u8string();
  {
    const CliRun r = Cli({"sonar", "--langue", "fr", sess.u8string(), log, "--mosaique", "--levier", "-3,5;-0,4;3,7"});
    CHECK(r.code == 0 && r.err.empty());
  }
  const std::string tif = (sess / "sonar" / (stem + "_SIMULATION.mosaique.tif")).u8string();
  geo::GeoRaster8 img;
  std::string err;
  CHECK(geo::ReadGeoTiff8(tif, img, err));
  const geo::RasterGround g = geo::GroundOf(img);
  std::vector<geo::Tile8> post;
  CHECK(geo::TileRaster8(img, g.level, post));
  std::vector<geo::Tile8> ref;
  int level = -1;
  if (Reference(sess, log, ref, level)) return 1;

  Collector col;
  cli::CliContext cc;
  cc.servePort = 0;
  cc.onServing = [&](int port) { col.start(port, "cccccccc-0000-4000-8000-000000000001"); };
  col.run();
  const CliRun rs = Cli({"rejeu", "--langue", "fr", sess.u8string(), "--servir", "--vitesse", "100", "--sonar", log}, cc);
  WaitFor([&] { return col.finalCount() >= 2; }, 20000);
  col.finish();
  const c2::ClientView v = col.cl.view();
  col.cl.stop();
  CHECK(rs.code == 0 && rs.err.empty());
  CHECK(rs.out.find("mosaïque en direct du journal " + file + ", envoyée en tuiles pendant le rejeu") !=
        std::string::npos);
  CHECK(rs.out.find("recalage repris de la recette") != std::string::npos);
  CHECK(rs.out.find("bras de levier avant -3.50 m, tribord -0.40 m, bas +3.70 m (recette du journal)") !=
        std::string::npos);
  CHECK(rs.out.find("elle remplacera la mosaïque en direct du même journal") != std::string::npos);
  CHECK(rs.out.find("mosaïque en direct " + file + " : ") != std::string::npos);
  CHECK(v.tilesLost == 0 && v.hasStatus && v.status.products.size() == 1);
  // lots en direct jusqu'au premier `final`, puis ceux de la mosaïque de post-traitement
  size_t cut = 0;
  while (cut < col.got.size() && !col.got[cut].isFinal) ++cut;
  CHECK(cut < col.got.size());
  ++cut;
  const c2::StatusProduct& p = v.status.products[0];
  for (size_t k = 0; k < cut; ++k) {
    const c2::TileBatch& b = col.got[k];
    CHECK(b.product == p.id && b.seq == int64_t(k) + 1 && b.simulated && b.level == level && b.kind == "mosaic");
    CHECK(b.tiles.size() <= c2::kMaxTilesPerMessage);
  }
  Tiles live;
  std::map<TileKey, int> times;
  if (LastVersions(col.got, 0, cut, live, &times)) return 1;
  size_t again = 0;
  for (const auto& kv : times) again += kv.second > 1;
  std::printf("Mosaïque en direct : %zu messages, %zu tuiles distinctes, %zu reçues plusieurs fois\n", cut,
              live.size(), again);
  CHECK(again > 0);  // la fauchée s'affiche en continu : des tuiles sont renvoyées
  if (SameTiles(live, ref, "Tuiles en direct (dernière version) = LiveSideScan de l'essai")) return 1;
  // mosaïque de post-traitement : même produit, autre version (seq depuis 1), tuiles du GeoTIFF
  for (size_t k = cut; k < col.got.size(); ++k) CHECK(col.got[k].seq == int64_t(k - cut) + 1);
  Tiles pp;
  if (LastVersions(col.got, cut, col.got.size(), pp, nullptr)) return 1;
  if (SameTiles(pp, post, "Mosaïque de post-traitement servie ensuite = GeoTIFF")) return 1;
  CHECK(p.isFinal && p.rev.size() == 16 && p.tiles == int64_t(post.size()) && p.level == g.level);
  (void)base;
  return 0;
}

// ---- 2. service et source dans l'essai : identité, status, rattrapage, mesures
int TestService(const fs::path& base, const fs::path& sess, const std::string& log, double speed) {
  std::string err;
  std::vector<std::string> files;
  cli::RawSessionInfo s;
  CHECK(cli::FindSessionFiles(sess.u8string(), files, err) && cli::OpenRawSession(files, s, err));
  service::ReplayNavigationResult rn;
  CHECK(service::ReplayNavigation(cli::MakeReplayFeed(s, nullptr), s.recipe, s.simulated, cli::kSonarNavStepNs, rn,
                                  err));
  cli::LiveSonarPrep prep;
  CHECK(cli::PrepareLiveSonar(s, rn, log, std::string(), prep, err));
  CHECK(!prep.recipe.empty() && prep.leverSource == "recipe" && prep.setup.simulated && prep.setup.hbNavigation);
  const fs::path jdir = base / "journal_servi";
  fs::create_directories(jdir);
  auto feed = std::make_shared<service::ReplayFeed>(cli::MakeReplayFeed(s, nullptr));
  feed->speed = speed;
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
  Collector a;
  a.start(svc.wsPort(), "cccccccc-0000-4000-8000-000000000002");
  a.run();
  CHECK(WaitFor([&] { return a.cl.view().hasStatus; }, 10000));
  prep.setup.session = svc.session();
  prep.setup.rev = "0123456789abcdef";
  // un envoi par seconde de levé (comme au rythme ×1) : nombre d'envois, tuiles renvoyées et débit représentatifs
  prep.setup.periodNs = static_cast<int64_t>(1e9 / speed);
  service::SonarLive run(svc);
  const int64_t t0 = WallNs();
  CHECK(run.start(prep.setup, err));
  CHECK(WaitFor([&] { return run.finished() && svc.replayFinished(); }, 600000));
  const double runS = double(WallNs() - t0) * 1e-9;
  CHECK(run.error().empty());
  CHECK(WaitFor([&] { return a.finalCount() >= 1; }, 20000));
  // client arrivé après coup : tout le produit, chaque tuile une fois
  Collector b;
  b.start(svc.wsPort(), "cccccccc-0000-4000-8000-000000000003");
  b.run();
  CHECK(WaitFor([&] { return b.finalCount() >= 1; }, 20000));
  a.finish();
  b.finish();
  const c2::ClientView va = a.cl.view();
  a.cl.stop();
  b.cl.stop();
  const service::SonarLiveStats st = run.stats();
  svc.stopRecording();
  svc.stop();

  // référence : mosaïque de la source, étirement figé
  CHECK(st.frozen && st.level > 0);
  geo::GeoRaster8 img;
  CHECK(sonar::MosaicToRaster(run.mosaic(), run.frozenStretch(), img));
  std::vector<geo::Tile8> ref;
  CHECK(geo::TileRaster8(img, st.level, ref));
  Tiles la, lb;
  std::map<TileKey, int> tb;
  if (LastVersions(a.got, 0, a.got.size(), la, nullptr) || LastVersions(b.got, 0, b.got.size(), lb, &tb)) return 1;
  if (SameTiles(la, ref, "Tuiles reçues (dernière version) = LiveSideScan du service")) return 1;
  if (SameTiles(lb, ref, "Client arrivé après coup = LiveSideScan du service")) return 1;
  for (const auto& kv : tb) CHECK(kv.second == 1);  // anciennes versions retirées des lots précédents
  CHECK(va.tilesLost == 0 && a.got.size() == size_t(st.messages));
  for (size_t k = 0; k < a.got.size(); ++k)
    CHECK(a.got[k].seq == int64_t(k) + 1 && a.got[k].isFinal == (k + 1 == a.got.size()) && a.got[k].simulated &&
          a.got[k].replay && a.got[k].tiles.size() <= c2::kMaxTilesPerMessage);
  // description du produit : grille, emprise et niveau de l'image finale
  CHECK(va.status.products.size() == 1);
  const c2::StatusProduct& p = va.status.products[0];
  double bw = 0, be = 0, bs = 0, bn = 0;
  CHECK(geo::RasterDataBounds(img, bw, be, bs, bn));
  CHECK(p.id == prep.setup.productId && p.rev == "0123456789abcdef" && p.isFinal && p.simulated && p.level == st.level);
  CHECK(p.hasGrid && p.width == img.width && p.height == img.height && p.dLon == img.dLon && p.dLat == img.dLat);
  CHECK(std::fabs(p.lonWest - img.lonWest) < 1e-12 && std::fabs(p.latNorth - img.latNorth) < 1e-12);
  CHECK(p.hasBbox && std::fabs(p.bbox[0] - bw) < 1e-9 && std::fabs(p.bbox[2] - be) < 1e-9 &&
        std::fabs(p.bbox[1] - bs) < 1e-9 && std::fabs(p.bbox[3] - bn) < 1e-9);
  CHECK(p.hasStretch && p.lo < p.hi && p.t0 > 0 && p.t1 > p.t0 && p.tiles == int64_t(ref.size()));
  CHECK(p.log == "hds.sl2" && p.chan == 5 && p.unit == "niveau");

  // ---- mesures
  std::map<int64_t, int64_t> recv;  // seq → réception
  for (size_t k = 0; k < a.got.size(); ++k) recv[a.got[k].seq] = a.at[k];
  double dSum = 0, dMax = 0, tSum = 0, tMax = 0, lagSum = 0, prepSum = 0, prepMax = 0, gapMin = 1e9;
  size_t n = 0, perSendMax = 0;
  int64_t prevWall = 0;
  for (const auto& h : st.history) {
    if (h.firstSeq <= 0 || !recv.count(h.lastSeq)) continue;
    const double d = double(recv[h.lastSeq] - h.pingWallNs) * 1e-9;  // réception du ping → réception de la tuile
    const double t = double(recv[h.lastSeq] - h.wallNs) * 1e-9;      // envoi → réception
    dSum += d, dMax = std::max(dMax, d), tSum += t, tMax = std::max(tMax, t);
    lagSum += double(h.lagPings);
    prepSum += h.tilesS + h.zipS, prepMax = std::max(prepMax, h.tilesS + h.zipS);
    perSendMax = std::max(perSendMax, h.tiles);
    if (prevWall && !h.final) gapMin = std::min(gapMin, double(h.startNs - prevWall) * 1e-9);
    prevWall = h.startNs;
    ++n;
  }
  CHECK(n > 3);
  CHECK(gapMin >= 1.0 / speed - 1e-6);  // au plus un envoi par période
  const double logS = double(p.t1 - p.t0) * 1e-6;
  const double rate = double(st.live.pings) / std::max(logS, 1e-9);
  const double lag = lagSum / double(n);
  const double prepMean = prepSum / double(n), transit = tSum / double(n);
  std::printf("Vitesse ×%g : %.1f s de levé rejoués en %.1f s ; %lld pings (%.2f pings/s), %lld placés, %lld sans "
              "navigation\n", speed, logS, runS, st.live.pings, rate, st.live.placed, st.live.navMissing);
  std::printf("Envois : %lld (%zu reçus mesurés), %lld messages, %lld tuiles envoyées (%zu distinctes, %.2f envois "
              "par tuile), %.2f Mio compressés ; au plus %zu tuiles par envoi\n", st.sends, n, st.messages, st.tiles,
              ref.size(), double(st.tiles) / double(ref.size()), double(st.bytes) / 1048576.0, perSendMax);
  std::printf("Débit (temps du levé) : %.2f tuiles/s, %.1f Kio/s compressés, %.2f messages/s\n",
              double(st.tiles) / logS, double(st.bytes) / 1024.0 / logS, double(st.messages) / logS);
  std::printf("Temps : Push %.3f ms par ping en moyenne (%.2f ms au plus) ; tuiles %.2f ms par tuile (calcul) + "
              "%.2f ms (compression zlib, %.2f ms au plus) ; préparation d'un envoi %.1f ms en moyenne, %.1f ms au "
              "plus\n", 1000.0 * st.pushS / double(std::max(1LL, st.live.pings)), 1000.0 * st.pushMaxS,
              1000.0 * st.tilesS / double(std::max(1LL, st.tiles)), 1000.0 * st.zipS / double(std::max(1LL, st.tiles)),
              1000.0 * st.zipMaxS, 1000.0 * prepMean, 1000.0 * prepMax);
  std::printf("Délai (réception du dernier ping placé → tuile reçue par le client) : %.3f s en moyenne, %.3f s au "
              "plus à ×%g ; retard de placement %.1f pings ; envoi → réception %.1f ms en moyenne (%.1f au plus)\n",
              dSum / double(n), dMax, speed, lag, 1000.0 * transit, 1000.0 * tMax);
  // délai au rythme du levé (×1) : retard de placement + attente de l'envoi suivant (0,5 s en moyenne, 1 s au plus) +
  // préparation et transit
  const double d1 = lag / rate, x1 = d1 + 0.5 + prepMean + transit, x1max = d1 + 1.0 + prepMax + tMax;
  std::printf("Délai estimé au rythme du levé (×1) : %.2f s en moyenne (placement %.2f s + attente de l'envoi 0,5 s "
              "+ préparation et transit %.0f ms), %.2f s au plus\n", x1, d1, 1000.0 * (prepMean + transit), x1max);
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, logPath;
  std::vector<std::string> others;  // T19f : --autre <journal .DAT | .RSD>, répétable
  double speed = 0;
  bool keep = false;
  for (const auto& a : args) keep = keep || a == "--garder";
  for (size_t i = 1; i + 1 < args.size(); ++i) {
    if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--capture") capture = args[i + 1];
    else if (args[i] == "--log") logPath = args[i + 1];
    else if (args[i] == "--vitesse") speed = std::strtod(args[i + 1].c_str(), nullptr);
    else if (args[i] == "--autre") others.push_back(args[i + 1]);
  }
  if (dir.empty() || capture.empty() || logPath.empty()) {
    std::printf("usage : test_sonar_live --dir <d> --capture <c> --log <j> [--vitesse <x>] [--autre <journal>]…\n");
    return 2;
  }
  if (!(speed > 0)) {
    const char* light = std::getenv("HB_TEST_LIGHT");
    speed = light && *light == '1' ? 25 : 10;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  std::vector<Line> lines;
  if (!LoadCapture(capture, lines)) {
    std::printf("capture illisible : %s\n", capture.c_str());
    return 1;
  }
  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, lines, raw)) return 1;
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string log = (logs / "hds.sl2").u8string();
  fs::copy_file(fs::u8path(logPath), fs::u8path(log), fs::copy_options::overwrite_existing);
  int r = TestCli(base, sess, log);
  if (r == 0) r = TestService(base, sess, log, speed);
  // journaux Humminbird (.DAT et dossier des .SON) et Garmin (.RSD) : même chemin de la commande, session à part
  // (un rejeu sert aussi les mosaïques déjà faites de sa session)
  for (size_t k = 0; r == 0 && k < others.size(); ++k) {
    const fs::path src = fs::u8path(others[k]);
    const fs::path sk = base / ("session_" + std::to_string(k + 1));
    std::vector<std::string> rk;
    if (MakeRaw(sk, lines, rk)) return 1;
    fs::copy_file(src, logs / src.filename(), fs::copy_options::overwrite_existing);
    const fs::path sonDir = src.parent_path() / src.stem();
    if (fs::is_directory(sonDir)) {
      fs::remove_all(logs / src.stem(), ec);
      fs::copy(sonDir, logs / src.stem(), fs::copy_options::recursive);
    }
    std::printf("\n== %s\n", src.filename().u8string().c_str());
    r = TestCli(base, sk, (logs / src.filename()).u8string());
  }
  if (r == 0) {
    if (!keep) fs::remove_all(base, ec);
    else std::printf("Gardés : %s, %s\n", sess.u8string().c_str(), log.c_str());
    std::printf("Tous les essais de la mosaïque en direct réussis\n");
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
