// OpenBathy - HydroBridge : essais des classes de fond (T19i, A-VALIDER Q73)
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
//
// Session fabriquée (données SIMULÉES de HydroSim) : le journal aux quatre fonds de T19i, un journal XTF d'un autre
// appareil, un journal de sondeur aux échantillons trop espacés. Commandes de la page (droits, erreurs, calcul, noms),
// classes comparées à la vérité dans le GeoTIFF relu, noms gardés après un nouveau calcul, produit du catalogue et
// message « status » relu par libs/c2.
#include "app/App.h"
#include "app/Config.h"
#include "cli/Sonar.h"
#include "io/RawRecorder.h"
#include "service/Imagery.h"
#include "service/Seabed.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/geo/GeoTiffReader.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <sstream>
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

using namespace hb;
namespace c2 = bathycore::c2;
namespace fs = std::filesystem;
namespace geo = bathycore::geo;
namespace net = bathycore::net;
namespace sonar = bathycore::sonar;
namespace util = bathycore::util;
using util::Json;

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d\n", __FILE__, __LINE__); return 1; } } while (0)

namespace {

std::string kSession = "11111111-2222-4333-8444-5555555519a1";

bool Write(const fs::path& p, const std::string& s) {
  std::string e;
  return util::WriteFileReplace(p.u8string(), s, e);
}
bool Has(const std::string& s, const std::string& x) { return s.find(x) != std::string::npos; }

// Journal copié dans la session avec sa recette : navigation du journal
int AddLog(const fs::path& dir, const std::string& stem, const std::string& from) {
  const std::string file = stem + util::U8Path(from).extension().u8string();
  const fs::path to = dir / "sonar" / util::U8Path(file);
  fs::copy_file(util::U8Path(from), to, fs::copy_options::overwrite_existing);
  const std::string path = to.u8string();
  // journal daté par son appareil (XTF, JSF) : heure de début comme l'écrit la commande `sonar`
  const std::string start = stem.rfind("appareil", 0) == 0 || stem == "autre" ? R"("start_utc":"2026-11-26T10:01:25Z",)" : "";
  return Write(dir / "sonar" / (stem + "_SIMULATION.sonar.json"),
               R"({"format":"hydrobridge-sonar/1","session":")" + kSession + R"(","simulated":true,"log":{)" + start + R"("file":")" +
                   file + R"(","size":)" + std::to_string(sonar::SonarLogSize(path)) + R"(,"sha256":")" +
                   sonar::SonarLogSha256(path) + R"(","date_known":true},"alignment":{"method":"log_nav","source":"","hb_navigation":false},)" +
                   R"("options":{}})")
             ? 0 : 1;
}

// Copie du journal où le niveau du latéral monte de 3 dB au milieu du sable (réglage de l'écran changé)
bool MakeJump(const std::string& from, const fs::path& to) {
  std::string b;
  if (!util::ReadWholeFile(from, b)) return false;
  const auto u16 = [&b](size_t p) { return static_cast<unsigned char>(b[p]) | static_cast<unsigned>(static_cast<unsigned char>(b[p + 1])) << 8; };
  std::vector<std::pair<size_t, size_t>> side;  // échantillons des trames du latéral (.sl2 : taille @28, voie @32, échantillons @34)
  for (size_t p = 8; p + 144 <= b.size() && u16(p + 28) >= 144 && p + u16(p + 28) <= b.size(); p += u16(p + 28))
    if (u16(p + 32) == 5) side.emplace_back(p + u16(p + 28) - u16(p + 34), p + u16(p + 28));
  for (size_t k = side.size() * 3 / 8; k < side.size(); ++k)
    for (size_t q = side[k].first; q < side[k].second; ++q)
      b[q] = static_cast<char>(static_cast<unsigned char>(std::min(255.0, static_cast<unsigned char>(b[q]) * 1.4125 + 0.5)));
  return side.size() > 100 && Write(to, b);
}

struct Page {
  std::mutex m;
  std::vector<std::string> rx;
  int next = 1;
  net::WsClient ws;  // en dernier, donc détruit en premier : son fil de lecture se sert des membres ci-dessus
  bool open(int port) {
    net::WsClient::Handlers h;
    h.onMessage = [this](net::WsMessage&& x) {
      std::lock_guard<std::mutex> lk(m);
      if (!x.binary) rx.push_back(x.data);
    };
    std::string err;
    if (!ws.connect("127.0.0.1", port, c2::kPath, 1500, h, err)) return false;
    return ws.sendText(R"({"type":"hello","proto":"2.1","from":"essai","subscribe":["state"]})");
  }
  size_t count(const std::string& type) {
    std::lock_guard<std::mutex> lk(m);
    size_t n = 0;
    for (const auto& t : rx) n += Has(t, "\"type\":\"" + type + "\"");
    return n;
  }
  Json call(const std::string& type, const std::string& extra) {
    const int req = next++;
    ws.sendText("{\"type\":\"" + type + "\",\"proto\":\"2.1\",\"req\":" + std::to_string(req) + "," + extra + "}");
    for (int k = 0; k < 1500; ++k) {
      {
        std::lock_guard<std::mutex> lk(m);
        for (const std::string& t : rx) {
          Json j;
          std::string e;
          if (Has(t, "\"req\":" + std::to_string(req)) && Json::Parse(t, j, e) && j["req"].integer(-1) == req) return j;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return Json();
  }
  // calcul demandé et attendu
  Json run(const std::string& extra) {
    Json r = call("seabed_run", extra);
    for (int k = 0; k < 1200 && r["running"].boolean(); ++k) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      r = call("seabed_state", "\"session\":\"essai\"");
    }
    return r;
  }
};

int StartApp(app::App& a, const fs::path& conf, const app::AppConfig& cfg, bool trusted) {
  app::AppOptions o;
  o.configPath = conf.u8string();
  o.hbVersion = "0.0.0-essai";
  o.print = [](const std::string&) {};
  o.echoNav = &cli::SonarSessionTrack;
  o.localTrusted = trusted;
  std::vector<std::string> errs;
  if (util::FileSize(o.configPath) < 0) CHECK(Write(conf, app::ConfigToJson(cfg, true, true, true, true, true)));
  const bool ok = a.start(o, errs);
  for (const auto& x : errs) std::printf("  %s\n", x.c_str());
  CHECK(ok && a.port() > 0);
  return 0;
}

// Part des mailles justes à plus de 5 m d'une limite, dans le GeoTIFF rangé
int Compare(const std::string& tif, const std::string& truth, double& right, double& unknown) {
  geo::GeoRaster8 r;
  std::string err, text;
  CHECK(geo::ReadGeoTiff8(tif, r, err) && util::ReadWholeFile(truth, text));
  double lon0 = 0, perE = 1;
  std::vector<double> from;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    std::vector<std::string> f;
    std::istringstream ls(line);
    for (std::string x; std::getline(ls, x, '\t');) f.push_back(x);
    if (f.size() >= 5 && f[0] == "repere") lon0 = std::strtod(f[2].c_str(), nullptr), perE = std::strtod(f[4].c_str(), nullptr);
    if (f.size() >= 4 && f[0] == "fond") from.push_back(std::strtod(f[2].c_str(), nullptr));
  }
  CHECK(from.size() == 4);
  int n = 0, good = 0, unk = 0;
  for (int y = 0; y < r.height; ++y)
    for (int x = 0; x < r.width; ++x) {
      const int v = r.at(x, y);
      const double e = (r.lonOf(x) - lon0) / perE;
      for (int z = 0; v && z < 4; ++z)
        if (e > from[static_cast<size_t>(z)] + 5 && e < from[static_cast<size_t>(z)] + 75) ++n, unk += v == 255, good += v == z + 1;
    }
  CHECK(n > 500 && n > unk);
  right = 100.0 * good / (n - unk);
  unknown = 100.0 * unk / n;
  return 0;
}

// Essai à l'œil (docs/hydrobridge/taches/T19i-essai-local.md) : HydroBridge lancé ici, session en cours avec les journaux
// prêts à classer, couches servies à BathyView ; arrêt par Entrée
int Serve(const fs::path& base, int port, const std::string& t19i, const std::string& other, const std::string& coarse,
          const std::string& third, const std::string& textured) {
  std::error_code ec;
  fs::remove_all(base, ec);
  const fs::path data = base / "sessions", conf = base / "conf" / "hydrobridge.json";
  fs::create_directories(data, ec);
  fs::create_directories(base / "conf", ec);
  app::AppConfig cfg;
  cfg.language = "fr";
  cfg.dataDir = data.u8string();
  cfg.recordAtStart = true;
  cfg.netAddress = "127.0.0.1";
  cfg.netPort = port;
  cfg.forward.enabled = false;
  app::App a;
  if (StartApp(a, conf, cfg, true)) return 1;
  fs::path dir;
  for (int k = 0; k < 100 && dir.empty(); ++k) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    for (fs::directory_iterator it(data, ec), end; !ec && it != end; it.increment(ec))
      if (it->is_directory()) dir = it->path();
  }
  CHECK(!dir.empty());
  kSession = a.session();
  CHECK(kSession.size() == 36);
  fs::create_directories(dir / "sonar", ec);
  CHECK(MakeJump(t19i + "/simule_fonds_t19i.sl2", base / "saut.sl2"));
  if (AddLog(dir, "fonds", t19i + "/simule_fonds_t19i.sl2") || AddLog(dir, "saut_de_niveau", (base / "saut.sl2").u8string()) ||
      AddLog(dir, "appareil_2", other) || (!third.empty() && AddLog(dir, "appareil_3", third)) ||
      (!textured.empty() && AddLog(dir, "texture", textured)) || AddLog(dir, "trop_espace", coarse)) return 1;
  std::printf("SIMULATION. Page : http://127.0.0.1:%d/#echogram\nEntrée pour arrêter.\n", a.port());
  std::fflush(stdout);
  std::getchar();
  a.stop();
  return 0;
}

int Run(const fs::path& base, const std::string& t19i, const std::string& other, const std::string& coarse,
        const std::string& deep) {
  std::error_code ec;
  fs::remove_all(base, ec);
  const fs::path data = base / util::U8Path("données"), dir = data / "essai", conf = base / "conf" / "hydrobridge.json";
  fs::create_directories(dir / "sonar", ec);
  fs::create_directories(base / "conf", ec);
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.sessionId = kSession;
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  io::RawRecorder rec;
  CHECK(rec.open(ro) && rec.close(nullptr));
  if (AddLog(dir, "fonds", t19i + "/simule_fonds_t19i.sl2") || AddLog(dir, "autre", other) || AddLog(dir, "espace", coarse) ||
      AddLog(dir, "profond", deep)) return 1;
  CHECK(MakeJump(t19i + "/simule_fonds_t19i.sl2", base / "saut.sl2"));
  if (AddLog(dir, "saut", (base / "saut.sl2").u8string())) return 1;
  app::AppConfig cfg;
  cfg.language = "fr";
  cfg.dataDir = data.u8string();
  cfg.recordAtStart = false;
  cfg.netAddress = "127.0.0.1";
  cfg.netPort = 0;
  cfg.forward.enabled = false;
  const std::string S = R"("session":"essai")", one = S + R"(,"logs":["fonds_SIMULATION"],"classes":4)";
  const std::string all = S + R"(,"logs":["autre_SIMULATION","espace_SIMULATION","fonds_SIMULATION"],"classes":4)";
  std::string layer, err;
  service::MosaicCatalog cat;
  std::vector<std::string> notes;
  const std::string sd = (dir / "sonar").u8string();
  {
    app::App a;
    if (StartApp(a, conf, cfg, true)) return 1;
    Page p;
    CHECK(p.open(a.port()));
    Json r = p.call("seabed_state", S);
    CHECK(r["type"].str() == "seabed_state" && r["layers"].size() == 0 && !r["running"].boolean());
    // ---- demandes refusées
    CHECK(p.call("seabed_state", R"("session":"../essai")")["code"].str() == "invalid");
    for (const char* bad : {R"(,"logs":["fonds_SIMULATION"],"classes":7)", R"(,"logs":["fonds_SIMULATION"],"classes":1)", R"(,"logs":[],"classes":4)"}) {
      const std::string q = S + bad;
      CHECK(p.call("seabed_run", q)["code"].str() == "invalid");
    }
    r = p.run(S + R"(,"logs":["inconnu"],"classes":4)");
    CHECK(!r["error"].str().empty() && r["layers"].size() == 0);
    r = p.run(S + R"(,"logs":["espace_SIMULATION"],"classes":4)");
    std::printf("  %s\n", r["error"].str().c_str());
    CHECK(Has(r["error"].str(), "Échantillons trop espacés (76,2 cm)") && r["layers"].size() == 0);
    // ---- sondeur seul, pas entre 1 et 2 cm : classé, avec l'avertissement
    r = p.run(S + R"(,"logs":["profond_SIMULATION"],"classes":2)");
    CHECK(r["layers"].size() == 1 && r["layers"][size_t(0)]["source"].str() == "sounder" &&
          r["layers"][size_t(0)]["classes"][size_t(0)]["texture"].str().empty() &&
          r["layers"][size_t(0)]["warnings"][size_t(0)]["code"].str() == "deep");
    // ---- niveau changé d'un coup : signalé, à l'heure du changement
    r = p.run(S + R"(,"logs":["saut_SIMULATION"],"classes":4)");
    CHECK(r["layers"].size() == 1 && r["layers"][size_t(0)]["warnings"].size() == 1 &&
          r["layers"][size_t(0)]["warnings"][size_t(0)]["code"].str() == "jump" &&
          r["layers"][size_t(0)]["warnings"][size_t(0)]["t_us"].num() > 1.79e15);
    // ---- un seul fond (XTF) : classé, « fond peut-être uniforme » pour toute la couche (Q74)
    r = p.run(S + R"(,"logs":["autre_SIMULATION"],"classes":4)");
    CHECK(r["layers"].size() == 1 && r["layers"][size_t(0)]["warnings"].size() == 1 &&
          r["layers"][size_t(0)]["warnings"][size_t(0)]["code"].str() == "uniform" &&
          r["layers"][size_t(0)]["warnings"][size_t(0)]["log"].str().empty());
    // ---- un journal, quatre fonds
    const size_t told = p.count("seabed_changed");
    r = p.run(one);
    CHECK(r["error"].str().empty() && r["simulated"].boolean() && r["layers"].size() == 1 && r["classes"].integer() == 4);
    const Json l = r["layers"][size_t(0)];
    layer = l["id"].str();
    CHECK(l["classes"].size() == 4 && l["warnings"].size() == 0 && l["label"].str() == "SL2, 455 kHz, 40 m");
    CHECK(l["classes"][size_t(0)]["color"].str() == "#440154" && l["classes"][size_t(0)]["name"].str().empty());
    for (const Json& c : l["classes"].items())  // Q75
      CHECK(c["texture"].str() == "smooth" || c["texture"].str() == "medium" || c["texture"].str() == "strong");
    CHECK(p.count("seabed_changed") > told);
    double right = 0, unknown = 0;
    if (Compare(sd + "/fonds_1_SIMULATION.classes.tif", t19i + "/verite_t19i.tsv", right, unknown)) return 1;
    std::printf("Page : %.1f %% de mailles justes, %.1f %% indéterminées\n", right, unknown);
    CHECK(right > 95 && unknown < 12);
    // ---- noms : gardés après d'autres calculs, même identifiant de couche
    const std::string names = R"(,"names":["vase","sable","  gravier\u0007 ",""])";
    r = p.call("seabed_rename", S + R"(,"layer":")" + layer + "\"" + names);
    CHECK(r["layers"][size_t(0)]["classes"][size_t(2)]["name"].str() == "gravier");
    CHECK(p.call("seabed_rename", S + R"(,"layer":"x")" + names)["code"].str() == "failed");
    CHECK(p.call("seabed_rename", S + R"(,"layer":")" + layer + R"(","names":["a"])")["code"].str() == "failed");
    CHECK(cat.scan(sd, kSession, true, &notes) && notes.empty() && cat.products().size() == 1);
    const c2::StatusProduct before = cat.products()[0]->info;
    CHECK(before.kind == "classes" && before.simulated && before.id == layer && before.classes.size() == 4 &&
          before.classes[0].name == "vase" && before.classes[3].name.empty());
    CHECK(!cat.scan(sd, kSession, true));
    p.call("seabed_rename", S + R"(,"layer":")" + layer + R"(","names":["vase","sable","gravier","roche"])");
    CHECK(cat.scan(sd, kSession, true) && cat.products()[0]->info.rev == before.rev && cat.products()[0]->info.classes[3].name == "roche");
    r = p.run(S + R"(,"logs":["fonds_SIMULATION"],"classes":3)");
    CHECK(r["layers"][size_t(0)]["id"].str() == layer && r["layers"][size_t(0)]["classes"].size() == 3 &&
          r["layers"][size_t(0)]["classes"][size_t(0)]["name"].str().empty());
    // ---- trois journaux : deux couches, un journal écarté ; noms des quatre classes repris
    r = p.run(all);
    CHECK(r["layers"].size() == 2 && r["skipped"].size() == 1 && r["skipped"][size_t(0)]["code"].str() == "coarse" &&
          r["skipped"][size_t(0)]["sample_m"].num() > 0.02);
    int named = 0;
    for (const Json& x : r["layers"].items()) named += x["classes"][size_t(3)]["name"].str() == "roche" && x["id"].str() == layer;
    CHECK(named == 1);
    CHECK(cat.scan(sd, kSession, true, &notes) && notes.empty() && cat.products().size() == 2);
    a.stop();
  }
  // ---- message « status » : relu comme BathyView
  {
    c2::Status st, back;
    for (const auto& x : cat.products()) st.products.push_back(x->info);
    Json j;
    std::string type;
    bool major = false;
    CHECK(c2::ParseEnvelope(c2::Encode(st), j, type, major, err) && type == "status" && c2::Decode(j, back, err));
    CHECK(back.products.size() == 2 && back.products[0].classes.size() == 4 && !back.products[0].device.empty());
    for (size_t k = 0; k < 2; ++k)
      for (size_t n = 0; n < 4; ++n) CHECK(back.products[k].classes[n].n == static_cast<int>(n) + 1 &&
                                           back.products[k].classes[n].name == st.products[k].classes[n].name);
  }
  // ---- redémarrage, appareil non appairé : lecture seule ; fichier abîmé : dit, jamais remplacé
  {
    app::App a;
    if (StartApp(a, conf, cfg, false)) return 1;
    Page p;
    CHECK(p.open(a.port()));
    CHECK(p.call("seabed_state", S)["layers"].size() == 2);
    CHECK(p.call("seabed_run", one)["code"].str() == "refused");
    CHECK(p.call("seabed_rename", S + R"(,"layer":"x","names":[])")["code"].str() == "refused");
    a.stop();
  }
  const fs::path json = dir / "sonar" / "fonds_SIMULATION.classes.json";
  CHECK(Write(json, "{"));
  {
    app::App a;
    if (StartApp(a, conf, cfg, true)) return 1;
    Page p;
    CHECK(p.open(a.port()));
    CHECK(p.call("seabed_state", S)["code"].str() == "failed");
    p.call("seabed_run", one);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    a.stop();  // calcul en cours : interrompu ou fini
    std::string text;
    CHECK(util::ReadWholeFile(json.u8string(), text) && text == "{");
  }
  fs::remove_all(base, ec);
  std::printf("classes de fond : page, groupes, noms, produit : OK\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  std::string dir = "tmp_seabed", t19i, other, coarse, deep, third, textured;
  int port = 0;  // --servir <port> : essai à l'œil
  for (int k = 1; k + 1 < argc; k += 2) {
    const std::string a = argv[k];
    if (a == "--servir") port = std::atoi(argv[k + 1]);
    if (a == "--dir") dir = argv[k + 1];
    if (a == "--t19i") t19i = argv[k + 1];
    if (a == "--autre") other = argv[k + 1];
    if (a == "--espace") coarse = argv[k + 1];
    if (a == "--autre2") third = argv[k + 1];
    if (a == "--texture") textured = argv[k + 1];  // journal de HydroSim (HS-5), hors du dépôt
    if (a == "--profond") deep = argv[k + 1];
  }
  if (port > 0) return Serve(util::U8Path(dir), port, t19i, other, coarse, third, textured);
  return Run(util::U8Path(dir), t19i, other, coarse, deep);
}
