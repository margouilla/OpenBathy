// OpenBathy - HydroBridge : essai des exports pour la recherche (T19h, A-VALIDER Q71)
// Copyright (C) 2026 Marcaurelio Franzetti <marcaurelio.franzetti@gmail.com>
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Sessions fabriquées ici (aucune mesure) : l'une marquée SIMULÉE (journal .hbj, brut avec ses réglages, contacts dont un
// avec contour, recette et mosaïque d'un journal), l'autre sans la marque, pour le CSB d'une « vraie » session.
// 1. Page : export_list, GET /export (tous les produits, intervalle, rejetées, refus, aucun chemin dans les messages) ;
//    CSB par ticket ; droits d'un appareil non appairé ; réglages « csb » absents de `config`, du brut et des recettes.
// 2. Ligne de commande : mêmes fichiers octet pour octet ; refus (--cc0, fichier existant, produit inconnu).
// Les fichiers restent dans --out pour tools/check_data_exports.py.

#include "app/App.h"
#include "app/Config.h"
#include "app/Csb.h"
#include "app/Exports.h"
#include "cli/Cli.h"
#include "cli/Sonar.h"
#include "io/RawRecorder.h"
#include "service/Contacts.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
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
namespace model = bathycore::model;
namespace net = bathycore::net;
namespace util = bathycore::util;
using util::Json;

// sans #c : MSVC 2022 refuse une chaîne brute transformée en texte (C2017)
#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d\n", __FILE__, __LINE__); return 1; } } while (0)

namespace {

constexpr int64_t kT0 = 1798020000000000LL;  // 2026-12-23T10:00:00Z
const char* const kSession = "11111111-2222-4333-8444-555555555555";
// jeton et adresse : ne doivent jamais sortir
const char* const kRegistry =
    R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","kind":"udp","address":"10.9.8.7","port":1457,)"
    R"("format":"yd_raw","latency_s":0.02}],"sounders":[{"key":"n2k/2","transducer_depth_m":0.5,)"
    R"("offset_m":[-3.5,-0.4,3.7],"latency_s":0.05}]})";

bool Write(const fs::path& p, const std::string& s) {
  std::string e;
  return util::WriteFileReplace(p.u8string(), s, e);
}
bool Has(const std::string& s, const std::string& x) { return s.find(x) != std::string::npos; }

// 300 sondes à 1 s : la 11e de chaque dizaine de dix est dans un autre état
int MakeSession(const fs::path& dir, bool simulated) {
  std::error_code ec;
  fs::create_directories(dir / "sonar", ec);
  fs::create_directories(dir / "contacts", ec);
  std::string err;
  util::Uuid u;
  CHECK(util::Uuid::Parse(kSession, u));
  model::HbjHeader h;
  h.simulated = simulated;
  h.session = u.bytes;
  h.fieldMask = model::mask::kAll;
  h.json = R"({"hb_version":"0.0.0-essai","recipe":"direct/0.12","created_us":1798020000000000,)"
           R"j("streams":[{"id":1,"sensor":"Sondeur 2 (PGN 128267, UDP:10.9.8.7:1457)","zref":"surface"}]})j";
  model::HbjWriter w;
  CHECK(w.create((dir / "essai.hbj").u8string(), h, err));
  std::vector<model::Sounding> v;
  for (int k = 0; k < 300; ++k) {
    model::Sounding s;
    s.t_us = kT0 + k * 1000000LL + 250;
    s.lat = 48.3 + k * 2e-5;
    s.lon = -4.5 + k * 1e-5;
    s.z = 12.0f + 0.01f * static_cast<float>(k);
    s.tvu = 0.2f;
    s.thu = 1.5f;
    s.fix = 4;
    s.f_khz = 200;
    s.stream = 1;
    s.simulated = simulated;
    if (k % 10 == 1) s.state = model::SoundingState::Rejected;
    if (k % 10 == 2) s.state = model::SoundingState::Doubtful;
    if (k % 10 == 3) s.state = model::SoundingState::Interpolated;
    if (k % 10 == 4) s.deadReckoning = true;
    v.push_back(s);
  }
  CHECK(w.append(v, err) && w.close(err));

  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.sessionId = kSession;
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = simulated;
  ro.registryJson = kRegistry;
  io::RawRecorder rec;
  CHECK(rec.open(ro) && rec.close(nullptr));

  service::ContactSet set;
  set.dir = dir.u8string();
  set.session = kSession;
  for (int k = 0; k < 3; ++k) {
    service::StoredContact c;
    c.c.id = util::Uuid::Random().str();
    c.c.t = kT0 + 100 * k * 1000000LL;
    c.c.lat = 48.301;
    c.c.lon = -4.499;
    c.c.kind = k == 0 ? "wreck" : "rock";
    c.c.label = k == 0 ? "Épave <A&B>" : "Roche " + std::to_string(k);
    c.c.simulated = simulated;
    c.log = "hds";
    c.pointLat = c.c.lat;
    c.pointLon = c.c.lon;
    if (k < 2) {  // même contour dans les deux sens : l'anneau écrit est toujours antihoraire
      c.c.lengthM = 20;
      c.c.widthM = 5.5;
      c.c.note = "mât\ncouché";
      c.c.outline = {{{48.3010, -4.4992}}, {{48.3010, -4.4988}}, {{48.3012, -4.4988}}, {{48.3012, -4.4992}}};
      if (k == 1) c.c.outline = {{{48.3010, -4.4992}}, {{48.3012, -4.4992}}, {{48.3012, -4.4988}}, {{48.3010, -4.4988}}};
      for (int i = 0; i < 4; ++i) c.outlineImg.push_back({{double(i), double(i)}});
    }
    set.contacts.push_back(c);
  }
  CHECK(service::SaveContactSet(set, err));

  const std::string stem = simulated ? "hds_SIMULATION" : "hds", sim = simulated ? "true" : "false";
  CHECK(Write(dir / "sonar" / (stem + ".sonar.json"),
              R"({"format":"hydrobridge-sonar/1","recipe":"sonar","version":"0.6","session":")" + std::string(kSession) +
                  R"(","simulated":)" + sim + R"(,"log":{"file":"hds.sl2","path":"C:\\Users\\untel\\hds.sl2","size":10},)"
                  R"("alignment":{"origin_log_us":1798020000000001,"offset_s":1.25}})"));
  geo::GeoRaster8 r;
  r.width = r.height = 8;
  r.lonWest = -4.5;
  r.latNorth = 48.31;
  r.dLon = r.dLat = 1e-5;
  r.data.assign(64, 100);
  CHECK(geo::WriteGeoTiff8((dir / "sonar" / (stem + ".mosaique.tif")).u8string(), r, err));
  // classes de fond (T19i) : une couche de deux classes, la seconde nommée
  r.description = "Classes d'echo, non verifiees";
  std::string tif;
  CHECK(geo::EncodeGeoTiff8(r, tif, err));
  r.description.clear();
  const std::string classes = simulated ? "fonds_1_SIMULATION.classes.tif" : "fonds_1.classes.tif";
  CHECK(Write(dir / "sonar" / classes, tif));
  CHECK(Write(dir / "sonar" / (simulated ? "fonds_SIMULATION.classes.json" : "fonds.classes.json"),
              R"({"format":"hydrobridge-classes/1","session":")" + std::string(kSession) + R"(","simulated":)" + sim +
                  R"(,"classes":2,"layers":[{"id":"x","file":")" + classes + R"(","sha256":")" + util::Sha256::OfString(tif) +
                  R"(","device":"SL2","f_khz":455,"range_m":40,"cells":10,"undetermined":2,"classes":[)"
                  R"({"name":"","level_db":-3.25,"area_m2":125},{"name":"sable, \"fin\"","level_db":4,"area_m2":75}]}]})"));
  // sondes du journal relu : un CSV à part
  h.json = R"({"hb_version":"0.0.0-essai","recipe":"sonar/0.6","direct_recipe":"direct/0.12","log":"hds.sl2",)"
           R"("streams":[{"id":1,"sensor":"hds.sl2, voie 0","zref":"surface"}]})";
  model::HbjWriter w2;
  CHECK(w2.create((dir / "sonar" / (stem + ".sondes.hbj")).u8string(), h, err) && w2.append(v.data(), 20, err) && w2.close(err));
  return 0;
}

struct Page {
  std::mutex m;
  std::vector<std::string> rx;
  int port = 0, next = 1;
  net::WsClient ws;  // en dernier, donc détruit en premier : son fil de lecture se sert des membres ci-dessus
  bool open(int p) {
    port = p;
    net::WsClient::Handlers h;
    h.onMessage = [this](net::WsMessage&& x) {
      std::lock_guard<std::mutex> lk(m);
      rx.push_back(x.data);
    };
    std::string err;
    if (!ws.connect("127.0.0.1", p, c2::kPath, 1500, h, err)) return false;
    c2::Hello hello;
    hello.from = "essai";
    hello.version = "0";
    hello.client = "eeeeeeee-0000-4000-8000-000000000000";
    return ws.sendText(c2::Encode(hello));
  }
  Json call(const std::string& type, const std::string& extra = std::string()) {
    const int req = next++;
    ws.sendText("{\"type\":\"" + type + "\",\"proto\":\"2.1\",\"req\":" + std::to_string(req) +
                (extra.empty() ? "" : "," + extra) + "}");
    for (int k = 0; k < 1000; ++k) {
      {
        std::lock_guard<std::mutex> lk(m);
        for (const std::string& t : rx) {
          Json j;
          std::string e;
          if (Json::Parse(t, j, e) && j["req"].integer(-1) == req) return j;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return Json();
  }
  int get(const std::string& path, std::string& body) {
    int status = 0;
    std::string err;
    return net::HttpFetch("127.0.0.1", port, "GET", path, "", "", 5000, status, body, err) ? status : 0;
  }
};

int Cli(const std::vector<std::string>& extra, std::string& text) {
  std::vector<std::string> args = {"hydrobridge", "export", "--langue", "fr"};
  args.insert(args.end(), extra.begin(), extra.end());
  cli::CliContext c;
  text.clear();
  c.out = c.err = [&text](const std::string& l) { text += l + "\n"; };
  c.hbVersion = "0.0.0-essai";
  return cli::RunCli(args, c);
}

size_t Lines(const std::string& s) {
  size_t n = 0;
  for (char c : s) n += c == '\n';
  return n;
}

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

int Run(const fs::path& base, const fs::path& out) {
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::remove_all(out, ec);
  const fs::path data = base / util::U8Path("données"), simDir = data / "2026-12-23_essai", realDir = data / "2026-12-22_reel";
  fs::create_directories(out / "page", ec);
  fs::create_directories(out / "commande", ec);
  fs::create_directories(base / "conf", ec);
  if (MakeSession(simDir, true) || MakeSession(realDir, false)) return 1;
  const fs::path conf = base / "conf" / "hydrobridge.json";
  app::AppConfig cfg;
  cfg.language = "fr";
  cfg.dataDir = data.u8string();
  cfg.recordAtStart = false;
  cfg.netAddress = "127.0.0.1";
  cfg.netPort = 0;
  cfg.forward.enabled = false;

  // ---- noms, intervalle, réglages
  app::ExportRange part;
  part.fromUs = kT0 + 100 * 1000000LL;
  part.toUs = kT0 + 199 * 1000000LL + 999999;
  CHECK(app::ExportName("x/s1", "hds", "sondes.csv", part, true) == "s1_hds_sondes_20261223T100140-20261223T100319_SIMULATION.csv");
  CHECK(app::ExportName("x/s1", "", "contacts.gpx", app::ExportRange(), false) == "s1_contacts.gpx");
  app::CsbSettings bad;
  bad.email = "pas une adresse";
  bad.prefix = "9A";
  bad.vesselId = "12";
  std::vector<std::string> errors;
  CHECK(!app::CheckCsb(bad, errors) && errors.size() == 3 && app::MissingCsb(app::CsbSettings()).size() == 3);
  bad.vesselId = " 9074729 ";
  app::NormalizeCsb(bad);
  CHECK(bad.vesselId == "IMO9074729");
  for (const char* e : {"a@b.fr", "a.b+c@d-e.org"}) {
    app::CsbSettings s;
    s.email = e;
    errors.clear();
    CHECK(app::CheckCsb(s, errors));
  }
  for (const char* e : {"@b.fr", "a@.fr", "a@b", "a@b.c", "a b@c.fr", "a@b.fr1", "a@@b.fr"}) {
    app::CsbSettings s;
    s.email = e;
    errors.clear();
    CHECK(!app::CheckCsb(s, errors));
  }

  std::string body, csbReal;
  const std::string S = "session=2026-12-23_essai", R = "\"session\":\"2026-12-22_reel\"";
  {
    app::App a;
    if (StartApp(a, conf, cfg, true)) return 1;
    Page p;
    CHECK(p.open(a.port()));
    Json r = p.call("export_list");
    CHECK(r["sessions"].size() == 2 && r["session"].str() == "2026-12-23_essai" && r["simulated"].boolean());
    CHECK(r["items"].size() == 9);
    for (const Json& x : r["items"].items()) CHECK(x["available"].boolean());
    // ---- chaque produit
    struct Want {
      const char *query, *name;
    };
    for (const Want& x : {Want{"product=soundings", "sondes_SIMULATION.csv"}, Want{"product=soundings&log=hds", "hds_sondes_SIMULATION.csv"},
                          Want{"product=mosaic&log=hds", "hds_mosaique_SIMULATION.tif"},
                          Want{"product=contacts_gpx", "contacts_SIMULATION.gpx"},
                          Want{"product=contacts_geojson", "contacts_SIMULATION.geojson"},
                          Want{"product=classes_tif&log=fonds_1", "fonds_1_classes_SIMULATION.tif"},
                          Want{"product=classes_csv&log=fonds_1", "fonds_1_classes_SIMULATION.csv"},
                          Want{"product=recipes", "recettes_SIMULATION.json"}}) {
      CHECK(p.get("/export?" + S + "&" + x.query, body) == 200 && !body.empty());
      CHECK(Write(out / "page" / util::U8Path(std::string("2026-12-23_essai_") + x.name), body));
    }
    CHECK(!Has(body, "untel") && !Has(body, "10.9.8.7") && Has(body, "\"origin_log_us\": 1798020000000001"));  // recettes
    CHECK(Has(body, "\"offset_m\"") && Has(body, "Sondeur 2 (PGN 128267)") && Has(body, "\"latency_s\": 0.05"));
    // ---- rejetées, intervalle
    CHECK(p.get("/export?" + S + "&product=soundings", body) == 200 && Lines(body) == 271);
    CHECK(p.get("/export?" + S + "&product=soundings&rejected=1", body) == 200 && Lines(body) == 301);
    const std::string range = "&from=" + std::to_string(part.fromUs) + "&to=" + std::to_string(part.toUs);
    CHECK(p.get("/export?" + S + "&product=soundings&rejected=1" + range, body) == 200 && Lines(body) == 101);
    CHECK(p.get("/export?" + S + "&product=contacts_geojson" + range, body) == 200);
    CHECK(Has(body, "Roche 1") && !Has(body, "Roche 2") && !Has(body, "Épave"));
    // ---- refus, sans chemin de la machine
    for (const char* q : {"session=..&product=soundings", "session=&product=soundings", "session=2026-12-23_essai&product=x",
                          "session=2026-12-23_essai&product=mosaic&log=../x", "session=2026-12-23_essai&product=soundings&to=1"}) {
      CHECK(p.get(std::string("/export?") + q, body) == 404);
      CHECK(!Has(body, util::U8Path(data.u8string()).u8string()) && !Has(body, "tmp_exports"));
    }
    CHECK(p.get("/export?" + S + "&product=soundings&from=abc", body) == 400);
    CHECK(p.get("/export?" + S + "&product=soundings&from=5&to=4", body) == 400);
    // ---- CSB simulé : sans réglages, valeurs d'essai
    const std::string sess = "\"session\":\"2026-12-23_essai\",";
    CHECK(p.call("csb_export", sess + R"("form":"geojson")")["code"].str() == "invalid");  // licence
    r = p.call("csb_export", sess + R"("form":"geojson","accept_cc0":true)");
    CHECK(r["type"].str() == "csb_export" && r["written"].integer() == 180 && r["rejected"].integer() == 30);
    CHECK(r["doubtful"].integer() == 30 && r["interpolated"].integer() == 30 && r["dead_reckoning"].integer() == 30);
    CHECK(r["files"].size() == 1 && r["files"][size_t(0)]["name"].str() == "2026-12-23_essai_csb_SIMULATION.geojson");
    CHECK(p.get("/" + r["files"][size_t(0)]["url"].str(), body) == 200);
    CHECK(Write(out / "page" / "2026-12-23_essai_csb_SIMULATION.geojson", body));
    CHECK(util::FileSize((base / "conf" / "csb-vessel.json").u8string()) < 0);  // simulé : aucun UUID tiré
    r = p.call("csb_export", sess + R"("form":"csv","accept_cc0":true)");
    CHECK(r["files"].size() == 2);
    for (const Json& f : r["files"].items()) {
      CHECK(p.get("/" + f["url"].str(), body) == 200 && Write(out / "page" / f["name"].str(), body));
    }
    CHECK(p.get("/export/csb?ticket=x&file=0", body) == 404);
    // ---- CSB d'une session sans la marque : réglages demandés, puis identifiant stable
    r = p.call("csb_export", R + R"(,"form":"geojson","accept_cc0":true)");
    CHECK(r["code"].str() == "failed" && Has(r["message"].str(), "Trusted Node"));
    CHECK(p.call("csb_save", R"("csb":{"prefix":"9"})")["code"].str() == "invalid");
    CHECK(p.call("csb_save", R"("csb":{"inconnu":"9"})")["code"].str() == "invalid");
    r = p.call("csb_save", R"("csb":{"organization":"Essai","email":"essai@example.org","prefix":"ESSAI","vessel_length_m":12,)"
                           R"("sounder_make":"Airmar","sounder_model":"DST810","vessel_id":"9074729"})");
    CHECK(r["type"].str() == "csb_save" && r["missing"].size() == 0 && r["csb"]["vessel_id"].str() == "IMO9074729");
    r = p.call("csb_export", R + R"(,"form":"geojson","accept_cc0":true)");
    CHECK(r["files"].size() == 1 && p.get("/" + r["files"][size_t(0)]["url"].str(), csbReal) == 200);
    CHECK(Write(out / "page" / "2026-12-22_reel_csb.geojson", csbReal));
    CHECK(Has(csbReal, "\"ESSAI-") && Has(csbReal, "\"frequency\":200000") && Has(csbReal, "\"vesselPositionReferencePoint\":\"Transducer\""));
    CHECK(!Has(csbReal, a.installId()));
    // ---- les réglages CSB ne sortent ni par `config`, ni par set_config
    r = p.call("get_config");
    CHECK(r["config"].isObject() && !r["config"].has("csb"));
    CHECK(p.call("set_config", R"("config":{"simulation":true})")["type"].str() == "config_ok");
    CHECK(p.call("csb_settings")["csb"]["email"].str() == "essai@example.org");
    CHECK(util::ReadWholeFile(conf.u8string(), body) && Has(body, "essai@example.org"));
    // ---- enregistrement : rien du CSB dans le brut
    std::string err;
    CHECK(a.startRecording(err) && a.stopRecording(err));
    const std::string reg = app::SessionRegistry(a.sessionDir());
    CHECK(Has(reg, "hydrobridge-config/1") && !Has(reg, "csb") && !Has(reg, "essai@example.org"));
    a.stop();
  }
  {  // appareil non appairé : exports libres, CSB refusé
    app::App a;
    if (StartApp(a, conf, cfg, false)) return 1;
    Page p;
    CHECK(p.open(a.port()));
    CHECK(p.call("export_list", "\"session\":\"2026-12-23_essai\"")["items"].size() == 9);
    CHECK(p.get("/export?" + S + "&product=soundings", body) == 200);
    for (const char* t : {"csb_settings", "csb_save", "csb_export"}) CHECK(p.call(t, R)["code"].str() == "refused");
    a.stop();
  }

  // ---- ligne de commande : mêmes fichiers que la page
  std::string text;
  const std::string sess = simDir.u8string(), cmdOut = (out / "commande").u8string();
  for (const char* product : {"sondes-journaux", "mosaiques", "contacts-gpx", "contacts-geojson", "classes-tif", "classes-csv", "recettes"})
    CHECK(Cli({sess, "--produit", product, "--sortie", cmdOut}, text) == 0);
  CHECK(Cli({sess, "--sortie", (out / "commande" / "2026-12-23_essai_sondes.csv").u8string()}, text) == 0);
  CHECK(Cli({sess, "--produit", "csb", "--cc0", "--config", conf.u8string(), "--sortie", cmdOut}, text) == 0);
  CHECK(Has(text, "180") && Has(text, "SIMULATION"));
  int same = 0;
  for (fs::directory_iterator it(out / "commande"), end; it != end; ++it) {
    const std::string n = it->path().filename().u8string();
    std::string x, y;
    CHECK(util::ReadWholeFile(it->path().u8string(), x) && util::ReadWholeFile((out / "page" / it->path().filename()).u8string(), y));
    if (!Has(n, "_csb")) CHECK(x == y);  // CSB : heure de l'export à l'intérieur
    ++same;
  }
  CHECK(same == 9);
  CHECK(Cli({sess, "--produit", "recettes", "--sortie", cmdOut}, text) == 1 && Has(text, "--remplacer"));
  CHECK(Cli({sess, "--produit", "recettes", "--sortie", cmdOut, "--remplacer"}, text) == 0);
  CHECK(Cli({sess, "--produit", "csb", "--config", conf.u8string()}, text) == 2 && Has(text, "--cc0"));
  CHECK(Cli({sess, "--produit", "baleines"}, text) == 2);
  CHECK(Cli({sess, "--debut", "hier"}, text) == 2);
  CHECK(Cli({sess, "--debut", "2026-12-23T10:03", "--fin", "2026-12-23T10:02"}, text) == 2);
  // intervalle : à côté du journal, dans le nom ; --fin sans secondes : toute la minute
  CHECK(Cli({sess, "--debut", "2026-12-23T10:01", "--fin", "2026-12-23T10:02", "--rejetees"}, text) == 0);
  CHECK(util::ReadWholeFile((simDir / "essai_20261223T100100-20261223T100259_SIMULATION.csv").u8string(), body) && Lines(body) == 121);
  // même UUID du bateau que la page
  CHECK(Cli({realDir.u8string(), "--product", "csb", "--cc0", "--csv", "--config", conf.u8string(), "--output", cmdOut}, text) == 0);
  CHECK(util::ReadWholeFile((out / "commande" / "2026-12-22_reel_csb.json").u8string(), body));
  const size_t k = body.find("ESSAI-");
  CHECK(k != std::string::npos && Has(csbReal, body.substr(k, 42)));
  fs::remove_all(base, ec);
  std::printf("exports : page, CSB, droits, ligne de commande : OK\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  std::string dir = "tmp_exports", out = "exports_t19h";
  for (int k = 1; k + 1 < argc; k += 2) {
    if (std::string(argv[k]) == "--dir") dir = argv[k + 1];
    if (std::string(argv[k]) == "--out") out = argv[k + 1];
  }
  return Run(util::U8Path(dir), util::U8Path(out));
}
