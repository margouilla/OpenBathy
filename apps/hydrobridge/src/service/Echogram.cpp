// OpenBathy - HydroBridge : échogramme des journaux d'écran servi à la page web (tâche T14g)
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

#include "service/Echogram.h"

#include "service/Imagery.h"
#include "service/OpenSonar.h"
#include "service/SonarRecipe.h"

#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/sonar/Contact.h"
#include "bathycore/sonar/TargetDetect.h"
#include "bathycore/sonar/Echogram.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Png.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <list>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>

namespace hb::service {

namespace fs = std::filesystem;
namespace c2 = bathycore::c2;
namespace sonar = bathycore::sonar;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

constexpr size_t kMaxOpenLogs = 8;  // T19j : plusieurs journaux montrés ensemble
constexpr uint64_t kMaxCacheBytes = 32ull << 20;  // images PNG gardées
constexpr double kDegM = 111194.92664;            // mètres par degré (comme libs/sonar)
constexpr double kPi = 3.14159265358979323846;

int HexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string UrlDecode(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') {
      o.push_back(' ');
    } else if (s[i] == '%' && i + 2 < s.size() && HexVal(s[i + 1]) >= 0 && HexVal(s[i + 2]) >= 0) {
      o.push_back(static_cast<char>(HexVal(s[i + 1]) * 16 + HexVal(s[i + 2])));
      i += 2;
    } else {
      o.push_back(s[i]);
    }
  }
  return o;
}

bool EndsWith(const std::string& s, const std::string& suf) {
  return s.size() > suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

bool ParseI64(const std::string& s, int64_t& v) {
  if (s.empty() || s.size() > 20) return false;
  size_t i = s[0] == '-' ? 1 : 0;
  if (i >= s.size()) return false;
  int64_t x = 0;
  for (; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    x = x * 10 + (s[i] - '0');
  }
  v = s[0] == '-' ? -x : x;
  return true;
}

bool ParseDouble(const std::string& s, double& v) {
  return !s.empty() && util::ParseNumber(s, '.', v) && std::isfinite(v);
}

// Recette « sonar » relue : ce qu'il faut pour la page
struct LogEntry {
  std::string id;         // nom de la recette sans « .sonar.json »
  std::string recipe;     // chemin de la recette
  Json j;
  std::string file;       // nom du journal
  std::string path;       // chemin trouvé (vide : introuvable)
  int64_t size = -1;
  std::string sha256;
};

}  // namespace

std::string QueryValue(const std::string& query, const std::string& key) {
  size_t p = 0;
  while (p <= query.size()) {
    size_t q = query.find('&', p);
    if (q == std::string::npos) q = query.size();
    const std::string part = query.substr(p, q - p);
    const size_t e = part.find('=');
    if (UrlDecode(part.substr(0, e)) == key) return e == std::string::npos ? std::string() : UrlDecode(part.substr(e + 1));
    p = q + 1;
  }
  return std::string();
}

struct EchogramService::Impl {
  EchoNavLoader navLoader;
  mutable std::mutex m;  // lieux, journaux ouverts, cache, navigation, statistiques
  std::string dataDir, currentDir;
  OpenSonarGetter live;  // sonars ouverts en direct (T19d)

  std::shared_ptr<OpenSonar> liveSonar() const {
    OpenSonarGetter g;
    {
      std::lock_guard<std::mutex> lk(m);
      g = live;
    }
    return g ? g() : nullptr;
  }

  struct OpenLog {
    std::mutex lm;  // lecture du journal (un seul tampon)
    sonar::SonarLog log;
    std::vector<sonar::EchoChannelInfo> channels;
    int64_t size = 0;
    uint64_t used = 0;
  };
  std::map<std::string, std::shared_ptr<OpenLog>> open;  // chemin → journal ouvert
  uint64_t useTick = 0;

  struct Cached {
    std::string png;
    std::list<std::string>::iterator at;
  };
  // route des pings d'un journal (T16 : ping le plus proche d'un point de la carte)
  // route d'une voie : voie de référence (ping le plus proche, rayon) ou voie latérale (fauchée, A-VALIDER Q66 b)
  struct Track {
    int channel = -1;
    bool reference = false;  // voie de référence : recherche dans le rayon
    bool swath = false;      // voie latérale : recherche dans la fauchée
    std::vector<sonar::EchoRoutePoint> pts;
  };
  struct Route {
    int64_t size = 0;
    std::string sha256;
    bool navReady = false;  // positions de la navigation de HydroBridge (sinon du journal)
    std::vector<Track> tracks;  // vide : aucune voie
  };
  std::map<std::string, std::shared_ptr<const Route>> routes;  // chemin du journal → route
  std::map<std::string, Cached> cache;
  std::list<std::string> order;  // du plus ancien au plus récent
  EchoStats st;

  // navigation de HydroBridge d'une session (une à la fois)
  struct Nav {
    std::string dir;
    bool ready = false, failed = false;
    std::string err;
    std::vector<sonar::TrackPoint> track;
  };
  std::shared_ptr<Nav> nav;
  std::mutex navM;  // navThread (fils de CivetWeb)
  std::thread navThread;
  std::atomic<bool> stopNav{false};
  std::condition_variable navCv;

  ~Impl() {
    std::lock_guard<std::mutex> g(navM);
    stopLoader();
  }

  // navM tenu
  void stopLoader() {
    stopNav = true;
    if (navThread.joinable()) navThread.join();
    stopNav = false;
  }

  // Sessions qui ont au moins une recette « sonar » (`contacts` : ou des contacts, T19e) : nom du dossier → chemin
  std::map<std::string, std::string> sessions(bool contacts) const {
    std::map<std::string, std::string> out;
    std::string data, cur;
    {
      std::lock_guard<std::mutex> lk(m);
      data = dataDir;
      cur = currentDir;
    }
    const auto add = [&](const fs::path& d) {
      std::error_code ec;
      for (fs::directory_iterator it(d / "sonar", ec), end; !ec && it != end; it.increment(ec))
        if (EndsWith(it->path().filename().u8string(), kSonarRecipeSuffix)) {
          out[d.filename().u8string()] = d.u8string();
          return;
        }
      if (contacts && util::FileSize((d / "contacts" / "contacts.json").u8string()) >= 0)
        out[d.filename().u8string()] = d.u8string();
    };
    std::error_code ec;
    if (!data.empty())
      for (fs::directory_iterator it(util::U8Path(data), ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) add(it->path());
    if (!cur.empty()) add(util::U8Path(cur));
    return out;
  }

  // Dossier d'une session désignée par son nom ; `name` vide : celle du service si elle a des journaux, sinon la
  // plus récente (noms datés)
  bool sessionDir(const std::string& name, std::string& chosen, std::string& dir) const {
    std::map<std::string, std::string> all = sessions(!name.empty());
    if (name.empty() && all.empty()) all = sessions(true);  // aucun journal relu : session qui a des contacts
    if (name.empty()) {
      std::string cur;
      {
        std::lock_guard<std::mutex> lk(m);
        cur = currentDir;
      }
      for (const auto& kv : all)
        if (!cur.empty() && kv.second == util::U8Path(cur).u8string()) {
          chosen = kv.first;
          dir = kv.second;
          return true;
        }
      if (all.empty()) return false;
      chosen = all.rbegin()->first;
      dir = all.rbegin()->second;
      return true;
    }
    auto it = all.find(name);
    if (it == all.end()) return false;
    chosen = it->first;
    dir = it->second;
    return true;
  }

  // Journaux d'une session (recettes du dossier `sonar`), triés par nom
  static std::vector<LogEntry> logsOf(const std::string& dir) {
    std::vector<LogEntry> out;
    const fs::path sd = util::U8Path(dir) / "sonar";
    std::error_code ec;
    for (fs::directory_iterator it(sd, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = it->path().filename().u8string();
      if (!EndsWith(name, kSonarRecipeSuffix)) continue;
      LogEntry e;
      e.id = name.substr(0, name.size() - std::string(kSonarRecipeSuffix).size());
      e.recipe = it->path().u8string();
      std::string text, perr;
      if (!util::ReadWholeFile(e.recipe, text) || !Json::Parse(text, e.j, perr) ||
          e.j["format"].str() != kSonarRecipeFormat)
        continue;
      e.file = e.j["log"]["file"].str();
      e.size = static_cast<int64_t>(e.j["log"]["size"].integer(-1));
      e.sha256 = e.j["log"]["sha256"].str();
      // chemin noté par la commande (0.4), sinon à côté de la recette, sinon dans la session
      std::vector<std::string> cand;
      if (!e.j["log"]["path"].str().empty()) cand.push_back(e.j["log"]["path"].str());
      if (!e.file.empty() && e.file.find('/') == std::string::npos && e.file.find('\\') == std::string::npos) {
        cand.push_back((sd / util::U8Path(e.file)).u8string());
        cand.push_back((util::U8Path(dir) / util::U8Path(e.file)).u8string());
      }
      for (const auto& c : cand)
        if (e.size >= 0 && sonar::SonarLogSize(c) == e.size) {  // Humminbird : .DAT et dossier des .SON
          e.path = c;
          break;
        }
      out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const LogEntry& a, const LogEntry& b) { return a.id < b.id; });
    return out;
  }

  bool findLog(const std::string& session, const std::string& id, std::string& dir, LogEntry& e, std::string& code,
               std::string& err) const {
    std::string chosen;
    if (session.empty() || !sessionDir(session, chosen, dir)) {
      code = "invalid";
      err = Format(Tr("session inconnue : {0}"), {session});
      return false;
    }
    for (auto& x : logsOf(dir))
      if (x.id == id) {
        e = std::move(x);
        if (e.path.empty()) {
          code = "failed";
          err = Format(Tr("journal introuvable : {0} (carte mémoire retirée ou fichier déplacé)"), {e.file});
          return false;
        }
        return true;
      }
    code = "invalid";
    err = Format(Tr("journal inconnu : {0}"), {id});
    return false;
  }

  // Journal ouvert et indexé (cache) ; empreinte comparée à celle de la recette à la première ouverture
  std::shared_ptr<OpenLog> openLog(const LogEntry& e, std::string& code, std::string& err) {
    {
      std::lock_guard<std::mutex> lk(m);
      auto it = open.find(e.path);
      if (it != open.end() && it->second->size == e.size) {
        it->second->used = ++useTick;
        return it->second;
      }
    }
    auto ol = std::make_shared<OpenLog>();
    std::string lerr;
    if (!e.sha256.empty() && sonar::SonarLogSha256(e.path) != e.sha256) {
      code = "failed";
      err = Format(Tr("le journal {0} n'est plus celui de la recette (empreinte différente)"), {e.file});
      return nullptr;
    }
    if (!ol->log.Open(e.path, lerr) || !ol->log.BuildIndex(lerr)) {
      code = "failed";
      err = Format(Tr("journal {0} : {1}"), {e.file, lerr.empty() ? std::string(Tr("illisible")) : lerr});
      return nullptr;
    }
    ol->channels = sonar::EchogramChannels(ol->log);
    ol->size = e.size;
    std::lock_guard<std::mutex> lk(m);
    ol->used = ++useTick;
    open[e.path] = ol;
    while (open.size() > kMaxOpenLogs) {
      auto old = open.begin();
      for (auto it = open.begin(); it != open.end(); ++it)
        if (it->second->used < old->second->used) old = it;
      open.erase(old);  // encore utilisé ailleurs : fermé quand le dernier utilisateur le lâche
    }
    return ol;
  }

  // Lecture de la navigation de la session dans un fil (une session à la fois)
  void startNav(const std::string& dir) {
    if (!navLoader) return;
    std::lock_guard<std::mutex> g(navM);
    {
      std::lock_guard<std::mutex> lk(m);
      if (nav && nav->dir == dir) return;
    }
    stopLoader();
    auto n = std::make_shared<Nav>();
    n->dir = dir;
    {
      std::lock_guard<std::mutex> lk(m);
      nav = n;
    }
    navThread = std::thread([this, n] {
      std::vector<sonar::TrackPoint> track;
      std::string err;
      const bool ok = navLoader(n->dir, track, &stopNav, err);
      {
        std::lock_guard<std::mutex> lk(m);
        n->track = std::move(track);
        n->ready = ok && !n->track.empty();
        n->failed = !n->ready;
        n->err = err;
      }
      navCv.notify_all();
    });
  }

  std::shared_ptr<Nav> navOf(const std::string& dir) const {
    std::lock_guard<std::mutex> lk(m);
    return nav && nav->dir == dir ? nav : nullptr;
  }
};

EchogramService::EchogramService(EchoNavLoader navLoader) : d_(std::make_unique<Impl>()) {
  d_->navLoader = std::move(navLoader);
}

EchogramService::~EchogramService() = default;

void EchogramService::setPlaces(const std::string& dataDir, const std::string& currentSessionDir) {
  std::lock_guard<std::mutex> lk(d_->m);
  d_->dataDir = dataDir;
  d_->currentDir = currentSessionDir;
}

void EchogramService::setLive(OpenSonarGetter get) {
  std::lock_guard<std::mutex> lk(d_->m);
  d_->live = std::move(get);
}

namespace {

bool IsLiveLog(const std::string& id) { return id.rfind(kLiveLogPrefix, 0) == 0; }

// Connexion d'un journal en direct ; false : pas d'enregistrement ou connexion inconnue
bool FindLive(const std::shared_ptr<OpenSonar>& os, const std::string& id, OpenSonarSource& out) {
  if (!os || !IsLiveLog(id)) return false;
  const std::string name = id.substr(std::string(kLiveLogPrefix).size());
  for (auto& x : os->sources())
    if (x.name == name) {
      out = std::move(x);
      return true;
    }
  return false;
}

// Recalage d'un journal en direct : pings datés à l'heure GNSS par la recette « direct »
void WriteLiveAlignment(JsonWriter& w) {
  w.key("alignment").beginObject().key("method").value("live").key("hb_navigation").value(true);
  w.key("offset_s").value(0.0).key("drift_ppm").value(0.0).key("drift_known").value(true);
  w.key("u95_s").null().key("warnings").value(static_cast<uint64_t>(0)).endObject();
}

const char* LiveFormat(const OpenSonarSource& x) { return x.omniscan ? "ping-omniscan450" : "ping-1d"; }

}  // namespace

namespace {

void WriteAlignment(JsonWriter& w, const Json& j) {
  const Json& al = j["alignment"];
  w.key("alignment").beginObject().key("method").value(al["method"].str());
  if (!al["source"].str().empty()) w.key("source").value(al["source"].str());
  w.key("hb_navigation").value(al["hb_navigation"].boolean());
  w.key("offset_s").value(al["offset_s"].num()).key("drift_ppm").value(al["drift_ppm"].num());
  w.key("drift_known").value(al["drift_known"].boolean());
  w.key("u95_s");
  if (al["u95_s"].isNull() || !al.has("u95_s")) w.null();
  else w.value(al["u95_s"].num());
  w.key("warnings").value(static_cast<uint64_t>(al["warnings"].size())).endObject();
}

}  // namespace

void EchogramService::writeLogs(JsonWriter& w, const std::string& session) {
  // sonars ouverts de l'enregistrement en cours (T19d), quelle que soit la session choisie
  const std::shared_ptr<OpenSonar> os = d_->liveSonar();
  w.key("live_session");
  if (os) w.value(os->session());
  else w.null();
  w.key("live").beginArray();
  if (os)
    for (const auto& x : os->sources()) {
      w.beginObject().key("id").value(kLiveLogPrefix + x.name).key("file").value(x.name).key("found").value(true);
      w.key("live").value(true).key("format").value(LiveFormat(x)).key("simulated").value(x.simulated);
      w.key("pings").value(x.pings).key("no_nav").value(x.noNav).key("dropped").value(x.dropped);
      w.key("mosaic").value(!x.productId.empty()).endObject();
    }
  w.endArray();
  const std::map<std::string, std::string> all = d_->sessions(true);
  std::string chosen, dir;
  const bool found = d_->sessionDir(session, chosen, dir);
  w.key("sessions").beginArray();
  for (auto it = all.rbegin(); it != all.rend(); ++it) w.value(it->first);  // plus récente d'abord
  w.endArray();
  w.key("session");
  if (!found) {
    w.null();
    w.key("logs").beginArray().endArray();
    return;
  }
  w.value(chosen);
  w.key("logs").beginArray();
  for (const auto& e : Impl::logsOf(dir)) {
    w.beginObject().key("id").value(e.id).key("file").value(e.file).key("found").value(!e.path.empty());
    w.key("format").value(e.j["log"]["format"].str()).key("size").value(e.size);
    w.key("simulated").value(e.j["simulated"].boolean());
    if (e.j["log"].has("start_utc")) w.key("start_utc").value(e.j["log"]["start_utc"].str());
    if (e.j["log"].has("end_utc")) w.key("end_utc").value(e.j["log"]["end_utc"].str());
    WriteAlignment(w, e.j);
    w.key("mosaic").value(e.j["mosaic"].isObject()).key("soundings").value(e.j["soundings"].isObject());
    w.endObject();
  }
  w.endArray();
}

bool EchogramService::writeLog(JsonWriter& w, const std::string& session, const std::string& log, std::string& code,
                               std::string& err) {
  if (IsLiveLog(log)) {  // sonar ouvert (T19d) : voies des pings gardés ; heures GNSS
    const std::shared_ptr<OpenSonar> os = d_->liveSonar();
    OpenSonarSource x;
    if (!FindLive(os, log, x)) {
      code = "invalid";
      err = Format(Tr("journal inconnu : {0}"), {log});
      return false;
    }
    w.key("session").value(os->session()).key("log").value(log).key("file").value(x.name);
    w.key("format").value(LiveFormat(x)).key("simulated").value(x.simulated).key("live").value(true);
    w.key("date_known").value(true);
    WriteLiveAlignment(w);
    w.key("pings").value(x.pings).key("no_nav").value(x.noNav).key("dropped").value(x.dropped);
    int64_t t0 = 0, t1 = 0;
    bool first = true;
    w.key("channels").beginArray();
    for (const auto& c : x.channels) {
      w.beginObject().key("channel").value(static_cast<int>(c.channel)).key("chan").value(static_cast<int>(c.chan));
      w.key("pings").value(c.pings).key("t0_us").value(c.t0Us).key("t1_us").value(c.t1Us);
      w.key("top_m").value(c.topM).key("bottom_m").value(c.bottomM);
      w.key("f_khz");
      if (std::isfinite(c.fKHz)) w.value(c.fKHz);
      else w.null();
      w.key("samples").value(static_cast<int>(c.samples)).key("ping_s").value(c.pingS).endObject();
      t0 = first ? c.t0Us : std::min(t0, c.t0Us);
      t1 = first ? c.t1Us : std::max(t1, c.t1Us);
      first = false;
    }
    w.endArray();
    w.key("t0_us").value(t0).key("t1_us").value(t1).key("gnss_t0_us").value(t0).key("gnss_t1_us").value(t1);
    return true;
  }
  std::string dir;
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) return false;
  auto ol = d_->openLog(e, code, err);
  if (!ol) return false;
  sonar::TimeAlignResult r;
  sonar::TimeAlignOptions o;
  service::ParseSonarAlignment(e.j, r, o);
  if (r.hbNavigation) d_->startNav(dir);
  w.key("session").value(session).key("log").value(e.id).key("file").value(e.file);
  w.key("format").value(ol->log.Kind()).key("simulated").value(e.j["simulated"].boolean());
  w.key("date_known").value(ol->log.StartDate() != 0);
  WriteAlignment(w, e.j);
  int64_t t0 = 0, t1 = 0;
  bool first = true;
  w.key("channels").beginArray();
  for (const auto& c : ol->channels) {
    w.beginObject().key("channel").value(static_cast<int>(c.channel)).key("chan").value(static_cast<int>(c.chan));
    w.key("pings").value(c.pings).key("t0_us").value(c.t0Us).key("t1_us").value(c.t1Us);
    w.key("top_m").value(c.topM).key("bottom_m").value(c.bottomM);
    w.key("f_khz");
    if (std::isfinite(c.fKHz)) w.value(c.fKHz);
    else w.null();
    w.key("samples").value(static_cast<int>(c.samples)).key("ping_s").value(c.pingS).endObject();
    t0 = first ? c.t0Us : std::min(t0, c.t0Us);
    t1 = first ? c.t1Us : std::max(t1, c.t1Us);
    first = false;
  }
  w.endArray();
  w.key("t0_us").value(t0).key("t1_us").value(t1);
  // heure GNSS des bouts (recalage) : null si le recalage est impossible (navigation du journal)
  w.key("gnss_t0_us");
  if (r.hbNavigation) w.value(r.GnssUs(t0));
  else w.null();
  w.key("gnss_t1_us");
  if (r.hbNavigation) w.value(r.GnssUs(t1));
  else w.null();
  return true;
}

namespace {

// Position d'un ping (une seule fonction pour le curseur et pour la route, T16) : navigation de HydroBridge à
// l'heure recalée (transducteur si le bras de levier de la recette est connu), sinon position du journal
struct PingPlacer {
  bool hbNav = false;   // recalage sur la navigation de HydroBridge
  bool ready = false;   // navigation de la session lue
  bool failed = false;  // lecture impossible
  std::unique_ptr<sonar::TrackNavigation> tn;
  double lever[3] = {0, 0, 0};
  bool hasLever = false;

  // source : « hydrobridge », « pending » (navigation en lecture), « log », « log_pending », « none » ; `heading` :
  // cap de la navigation de HydroBridge (NaN sinon : la fauchée prend la direction de la route, comme la mosaïque)
  std::string at(const sonar::SonarFrame& f, int64_t tLog, double& lat, double& lon, bool& transducer,
                 double* heading = nullptr) const {
    std::string src = "none";
    transducer = false;
    lat = lon = std::numeric_limits<double>::quiet_NaN();
    if (heading) *heading = std::numeric_limits<double>::quiet_NaN();
    if (hbNav) {
      sonar::NavState ns;
      if (ready && tn && tn->At(tLog, ns)) {
        if (heading) *heading = ns.headingRad;
        double dn = 0, de = 0;
        if (hasLever && std::isfinite(ns.headingRad)) {
          sonar::LeverArmNE(lever, ns.headingRad, ns.rollRad, ns.pitchRad, dn, de);
          transducer = true;
        }
        lat = ns.lat + dn / kDegM;
        lon = ns.lon + de / (kDegM * std::cos(ns.lat * (kPi / 180.0)));
        return "hydrobridge";
      }
      if (!ready && !failed) src = "pending";
    }
    if (f.HasPosition()) {
      lat = f.Lat();
      lon = f.Lon();
      return src == "none" ? "log" : "log_pending";
    }
    return src;
  }
};

// Voie de référence de la route d'un journal : primaire, sinon secondaire, DownScan, latéral
int RouteChannel(const std::vector<sonar::EchoChannelInfo>& chs) {
  static const int kOrder[] = {0, 1, 2, 5, 3, 4};
  for (int c : kOrder)
    for (const auto& x : chs)
      if (x.chan == c && x.pings > 0) return static_cast<int>(x.channel);
  for (const auto& x : chs)
    if (x.pings > 0) return static_cast<int>(x.channel);
  return -1;
}

bool IsSideChan(int chan) {
  return chan == sonar::kChanSideLeft || chan == sonar::kChanSideRight || chan == sonar::kChanSideComposite;
}

}  // namespace

struct EchogramService::CursorWork {
  // Placement des pings d'un journal (navigation de la session copiée une fois)
  static PingPlacer Placer(Impl& d, const std::string& dir, const Json& recipe, const sonar::TimeAlignResult& r) {
    PingPlacer p;
    p.hbNav = r.hbNavigation;
    if (!p.hbNav) return p;
    auto n = d.navOf(dir);
    if (n) {
      std::vector<sonar::TrackPoint> track;
      {
        std::lock_guard<std::mutex> lk(d.m);
        p.ready = n->ready;
        p.failed = n->failed;
        if (p.ready) track = n->track;  // copie : la piste reste lisible sans tenir le verrou
      }
      if (p.ready) p.tn = std::make_unique<sonar::TrackNavigation>(std::move(track), r);
    }
    std::string ls;
    p.hasLever = SonarRecipeLever(recipe, p.lever, ls);
    return p;
  }

  // Route des pings d'un journal ouvert (voie de référence et voies latérales), gardée en mémoire
  static std::shared_ptr<const Impl::Route> RouteOf(Impl& d, const LogEntry& e, Impl::OpenLog& ol, const PingPlacer& pl) {
    // route gardée : refaite si la navigation de la session est devenue prête depuis
    std::shared_ptr<const Impl::Route> route;
    {
      std::lock_guard<std::mutex> lk(d.m);
      auto it = d.routes.find(e.path);
      if (it != d.routes.end() && it->second->size == e.size && it->second->navReady == pl.ready &&
          it->second->sha256 == e.sha256)
        route = it->second;
    }
    if (!route) {
      const auto r0 = std::chrono::steady_clock::now();
      auto rt = std::make_shared<Impl::Route>();
      rt->size = e.size;
      rt->sha256 = e.sha256;
      rt->navReady = pl.ready;
      size_t points = 0;
      {
        std::lock_guard<std::mutex> lk(ol.lm);
        const int ref = RouteChannel(ol.channels);
        for (const auto& ch : ol.channels) {
          const bool isRef = static_cast<int>(ch.channel) == ref, side = IsSideChan(ch.chan);
          if (ch.pings == 0 || (!isRef && !side)) continue;
          Impl::Track tr;
          tr.channel = static_cast<int>(ch.channel);
          tr.reference = isRef;
          tr.swath = side;
          const auto& frames = ol.log.Frames();
          const std::vector<uint32_t>& idx = ol.log.ChannelFrames(ch.channel);
          tr.pts.reserve(idx.size());
          for (uint32_t k : idx) {
            const sonar::SonarFrame& f = frames[k];
            sonar::EchoRoutePoint p;
            p.tUs = sonar::EchoTimeUs(ol.log, f);
            bool td = false;
            pl.at(f, p.tUs, p.lat, p.lon, td, &p.headingRad);
            if (side) sonar::EchoSwathOf(f.chan, f.UpperM(), f.LowerM(), p.portM, p.starboardM);
            tr.pts.push_back(p);
          }
          points += tr.pts.size();
          rt->tracks.push_back(std::move(tr));
        }
      }
      const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - r0).count();
      std::lock_guard<std::mutex> lk(d.m);
      if (d.routes.size() >= 16) d.routes.clear();  // journaux de plusieurs sessions : refaites à la demande
      d.routes[e.path] = rt;
      ++d.st.routes;
      d.st.lastRoutePoints = points;
      d.st.lastRouteS = sec;
      route = rt;
    }
    return route;
  }
};

bool EchogramService::cursor(const std::string& session, const std::string& log, int channel, int64_t tUs,
                             c2::Cursor& out, std::string& code, std::string& err) {
  if (IsLiveLog(log)) {  // sonar ouvert (T19d) : ping gardé le plus proche
    const std::shared_ptr<OpenSonar> os = d_->liveSonar();
    OpenSonarSource x;
    sonar::LiveEchoPing p;
    if (!FindLive(os, log, x)) {
      code = "invalid";
      err = Format(Tr("journal inconnu : {0}"), {log});
      return false;
    }
    if (channel < 0 || channel > 255 || !os->nearest(x.name, static_cast<uint8_t>(channel), tUs, p)) {
      code = "invalid";
      err = Tr("voie absente du journal");
      return false;
    }
    out = c2::Cursor();
    out.session = os->session();
    out.log = log;
    out.file = x.name;
    out.channel = channel;
    out.chan = static_cast<int>(p.chan);
    out.ping = -1;  // pas de numéro de trame en direct
    out.tLogUs = p.tUs;
    out.tGnssUs = p.tUs;
    out.alignment = "live";
    out.positionSource = p.navOk ? "hydrobridge" : "none";
    if (p.navOk) {
      out.lat = p.lat;
      out.lon = p.lon;
      out.transducer = p.transducer;
    }
    out.depthM = p.deviceM;
    if (p.chan <= sonar::kChanDownScan && std::isfinite(p.deviceM) && !p.samples.empty()) {
      sonar::BottomPing bp;
      sonar::PingBottom(p.samples.data(), static_cast<uint16_t>(std::min<size_t>(p.samples.size(), 65535)),
                        p.upperM, p.lowerM, p.deviceM, p.chan == sonar::kChanDownScan, sonar::BottomOptions(), bp);
      out.pickM = bp.pickM;
    }
    out.fKHz = p.fKHz;
    out.upperM = p.upperM;
    out.lowerM = p.lowerM;
    out.samples = static_cast<int>(p.samples.size());
    out.hasSimulated = true;
    out.simulated = x.simulated;
    return true;
  }
  std::string dir;
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) return false;
  auto ol = d_->openLog(e, code, err);
  if (!ol) return false;
  if (channel < 0 || channel > 65535) {
    code = "invalid";
    err = Tr("voie absente du journal");
    return false;
  }
  sonar::TimeAlignResult r;
  sonar::TimeAlignOptions o;
  service::ParseSonarAlignment(e.j, r, o);
  if (r.hbNavigation) d_->startNav(dir);
  sonar::SonarFrame f;
  double pickM = std::numeric_limits<double>::quiet_NaN();
  int64_t tLog = 0;
  {
    std::lock_guard<std::mutex> lk(ol->lm);
    const long long k = sonar::EchoNearestFrame(ol->log, static_cast<uint16_t>(channel), tUs);
    if (k < 0) {
      code = "invalid";
      err = Tr("voie absente du journal");
      return false;
    }
    f = ol->log.Frames()[static_cast<size_t>(k)];
    tLog = sonar::EchoTimeUs(ol->log, f);
    if (f.chan <= sonar::kChanDownScan && std::isfinite(f.DepthM())) {
      const uint8_t* s = ol->log.Samples(f);
      if (s) {
        sonar::BottomPing bp;
        sonar::PingBottom(s, f.samples, f.UpperM(), f.LowerM(), f.DepthM(), f.chan == sonar::kChanDownScan,
                          sonar::BottomOptions(), bp);
        pickM = bp.pickM;
      }
    }
  }
  out = c2::Cursor();
  out.session = session;
  out.log = e.id;
  out.file = e.file;
  out.channel = channel;
  out.chan = static_cast<int>(f.chan);
  out.ping = static_cast<int64_t>(f.index);
  out.tLogUs = tLog;
  out.tGnssUs = r.hbNavigation ? r.GnssUs(tLog) : -1;
  out.alignment = sonar::AlignMethodKey(r.method);
  const PingPlacer pl = CursorWork::Placer(*d_, dir, e.j, r);
  out.positionSource = pl.at(f, tLog, out.lat, out.lon, out.transducer);
  out.depthM = f.DepthM();
  out.pickM = pickM;
  out.fKHz = f.FreqKHz();
  out.upperM = f.UpperM();
  out.lowerM = f.LowerM();
  out.samples = static_cast<int>(f.samples);
  out.hasSimulated = true;
  out.simulated = e.j["simulated"].boolean();
  return true;
}

bool EchogramService::cursorAt(const std::string& session, double lat, double lon, double radiusM, c2::Cursor& out,
                               std::string& code, std::string& reason, std::string& err) {
  const auto t0 = std::chrono::steady_clock::now();
  std::string chosen, dir;
  bool haveDir = true;
  if (session.empty() || !d_->sessionDir(session, chosen, dir))  // session inconnue : celle par défaut
    haveDir = d_->sessionDir(std::string(), chosen, dir);
  // candidats de tous les journaux et sonars en direct (A-VALIDER Q66 a 1), par ordre de priorité (Q67 2) : ping d'une
  // route à moins d'un tiers du rayon (trace visée), sinon ping dont la fauchée latérale couvre le point (Q66 b 1),
  // sinon ping d'une route dans le rayon ; dans chaque classe, le plus proche du point
  struct Best {
    bool found = false;
    std::string id;
    int channel = -1;
    int64_t tUs = 0;
    double distM = 0;
    bool swath = false;
  } near, sw, far;
  bool any = false;
  auto offer = [&](const std::string& id, int channel, int64_t tUs, double distM, bool swath) {
    Best& b = swath ? sw : distM <= radiusM / 3 ? near : far;
    if (b.found && !(distM < b.distM)) return;
    b.found = true;
    b.id = id;
    b.channel = channel;
    b.tUs = tUs;
    b.distM = distM;
    b.swath = swath;
  };
  std::string lastErr;
  for (const LogEntry& e : haveDir ? Impl::logsOf(dir) : std::vector<LogEntry>()) {
    if (e.path.empty()) continue;
    std::string c, er;
    auto ol = d_->openLog(e, c, er);
    if (!ol) {
      lastErr = er;
      continue;
    }
    any = true;
    sonar::TimeAlignResult r;
    sonar::TimeAlignOptions o;
    service::ParseSonarAlignment(e.j, r, o);
    if (r.hbNavigation) d_->startNav(dir);
    const PingPlacer pl = CursorWork::Placer(*d_, dir, e.j, r);
    const std::shared_ptr<const Impl::Route> route = CursorWork::RouteOf(*d_, e, *ol, pl);
    for (const Impl::Track& tr : route->tracks) {
      double dist = 0;
      if (tr.reference) {
        const long long k = sonar::EchoNearestPosition(tr.pts, lat, lon, radiusM, dist);
        if (k >= 0) offer(e.id, tr.channel, tr.pts[static_cast<size_t>(k)].tUs, dist, false);
      }
      if (tr.swath) {
        const long long k = sonar::EchoSwathPosition(tr.pts, lat, lon, dist);
        if (k >= 0) offer(e.id, tr.channel, tr.pts[static_cast<size_t>(k)].tUs, dist, true);
      }
    }
  }
  // sonars ouverts de l'enregistrement en cours (T19d), quelle que soit la session choisie (comme sonar_logs)
  const std::shared_ptr<OpenSonar> os = d_->liveSonar();
  if (os) {
    if (!os->sources().empty()) any = true;
    for (const OpenSonarHit& h : os->nearestAt(lat, lon, radiusM))
      offer(kLiveLogPrefix + h.connection, static_cast<int>(h.chan), h.tUs, h.distM, h.swath);
  }
  if (!any) {
    if (!lastErr.empty()) {
      code = "failed";
      err = lastErr;
    } else {
      code = "not_found";
      reason = "no_logs";
      err = Tr("aucun journal relu");
    }
    return false;
  }
  const Best& best = near.found ? near : sw.found ? sw : far;
  if (!best.found) {
    code = "not_found";
    reason = "no_ping";
    err = Format(Tr("aucun ping à moins de {0} m"), {std::to_string(std::llround(radiusM))});
    return false;
  }
  if (!cursor(chosen, best.id, best.channel, best.tUs, out, code, err)) return false;
  out.origin = "map";
  out.distanceM = best.distM;
  std::lock_guard<std::mutex> lk(d_->m);
  if (best.swath) ++d_->st.cursorAtSwath;
  if (IsLiveLog(best.id)) ++d_->st.cursorAtLive;
  d_->st.lastCursorAtS = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  return true;
}

bool EchogramService::sidePasses(const std::string& session, double lat, double lon, std::string& chosen,
                                 std::vector<EchoPass>& out, std::string& code, std::string& err) {
  constexpr size_t kMaxPasses = 9;
  struct Found {
    std::string id;
    int channel;
    int64_t tUs;
    double distM, acrossM;
  };
  std::vector<Found> found;
  out.clear();
  std::string dir, lastErr;
  bool haveDir = true;
  if (session.empty() || !d_->sessionDir(session, chosen, dir)) haveDir = d_->sessionDir(std::string(), chosen, dir);
  for (const LogEntry& e : haveDir ? Impl::logsOf(dir) : std::vector<LogEntry>()) {
    if (e.path.empty()) continue;
    std::string c, er;
    auto ol = d_->openLog(e, c, er);
    if (!ol) {
      lastErr = er;
      continue;
    }
    if (std::none_of(ol->channels.begin(), ol->channels.end(), [](const auto& ch) { return IsSideChan(ch.chan); })) continue;
    sonar::TimeAlignResult r;
    sonar::TimeAlignOptions o;
    service::ParseSonarAlignment(e.j, r, o);
    if (r.hbNavigation) d_->startNav(dir);
    const PingPlacer pl = CursorWork::Placer(*d_, dir, e.j, r);
    if (pl.hbNav && !pl.ready && !pl.failed) {  // positions pas encore sûres : la page mesurerait ailleurs
      code = "pending";
      err = Tr("navigation de la session en cours de lecture");
      return false;
    }
    const std::shared_ptr<const Impl::Route> route = CursorWork::RouteOf(*d_, e, *ol, pl);
    for (const Impl::Track& tr : route->tracks)
      if (tr.swath)
        for (const auto& p : sonar::EchoSwathPasses(tr.pts, lat, lon))
          found.push_back({e.id, tr.channel, tr.pts[p.index].tUs, p.distM, p.acrossM});
  }
  if (const std::shared_ptr<OpenSonar> os = d_->liveSonar())
    for (const OpenSonarHit& h : os->passesAt(lat, lon))
      found.push_back({kLiveLogPrefix + h.connection, static_cast<int>(h.chan), h.tUs, h.distM, h.acrossM});
  std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.distM < b.distM; });
  for (const Found& f : found) {
    if (out.size() >= kMaxPasses) break;
    c2::Cursor cur;
    std::string c, er;
    if (!cursor(chosen, f.id, f.channel, f.tUs, cur, c, er)) continue;
    const auto yOf = [&](double slant) {  // inverse de slantOf
      return cur.chan == sonar::kChanSideComposite ? slant + 0.5 * (cur.upperM + cur.lowerM)
             : cur.lowerM <= 0                     ? -std::fabs(slant)
                                                   : std::fabs(slant);
    };
    // distance oblique : distance en travers et hauteur au-dessus du fond (lue autour du ping, comme pour un contact)
    EchoContactPoint pt;
    if (!contactPoint(chosen, f.id, f.channel, cur.tLogUs, yOf(f.acrossM), pt, c, er)) {
      lastErr = er;
      continue;
    }
    const double h = std::isfinite(pt.altitudeM) ? pt.altitudeM : 0.0;
    EchoPass p;
    p.slantM = std::copysign(std::hypot(f.acrossM, h), f.acrossM);
    p.yM = yOf(p.slantM);
    if (!std::isfinite(slantOf(cur.chan, cur.upperM, cur.lowerM, p.yM))) continue;  // au bout de la portée, sous l'image
    p.log = f.id;
    p.file = cur.file;
    p.channel = f.channel;
    p.chan = cur.chan;
    p.tLogUs = cur.tLogUs;
    p.distM = f.distM;
    p.live = IsLiveLog(f.id);
    p.simulated = cur.simulated;
    out.push_back(std::move(p));
  }
  if (!out.empty()) return true;
  code = found.empty() && !lastErr.empty() ? "failed" : "not_found";
  err = code == "failed" ? lastErr : std::string(Tr("aucun sonar latéral à cet endroit"));
  return false;
}

bool EchogramService::logInput(const std::string& session, const std::string& log, SeabedLogInput& out,
                               std::string& code, std::string& err) const {
  if (IsLiveLog(log)) {
    code = "invalid";
    err = Tr("le classement des fonds se fait après le levé, sur un journal relu");
    return false;
  }
  std::string dir;
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) return false;
  if (!e.sha256.empty() && sonar::SonarLogSha256(e.path) != e.sha256) {
    code = "failed";
    err = Format(Tr("le journal {0} n'est plus celui de la recette (empreinte différente)"), {e.file});
    return false;
  }
  out = {e.id, e.file, e.path, std::move(e.j)};
  return true;
}

bool EchogramService::findTargets(const std::string& session, const std::string& log, bool sensitive, size_t from,
                                  EchoTargetPart& out, std::string& code, std::string& err) {
  out = EchoTargetPart();
  if (IsLiveLog(log)) {
    code = "invalid";
    err = Tr("la recherche d'objets se fait après le levé, sur un journal relu");
    return false;
  }
  std::string dir;
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) return false;
  auto ol = d_->openLog(e, code, err);
  if (!ol) return false;
  out.simulated = e.j["simulated"].boolean();
  std::vector<std::vector<uint8_t>> px;
  std::vector<sonar::SidePing> images;
  std::vector<int64_t> tm;
  size_t a = 0, b = 0, c0 = 0;  // tronçon [a, b) de la voie, premier ping lu
  int channel = -1, chan = -1;
  {
    std::lock_guard<std::mutex> lk(ol->lm);  // échantillons copiés : la recherche se fait hors du verrou
    const auto& frames = ol->log.Frames();
    const std::vector<uint32_t>* idx = nullptr;
    for (const auto& ch : ol->channels) {
      if (!IsSideChan(ch.chan)) continue;
      const auto& v = ol->log.ChannelFrames(ch.channel);
      if (!idx && from < out.total + v.size()) {
        idx = &v;
        channel = static_cast<int>(ch.channel);
        chan = static_cast<int>(ch.chan);
        a = (from - out.total) / sonar::kTargetBlock * sonar::kTargetBlock;
        b = std::min(v.size(), a + kTargetPart);
        out.next = out.total + b;
      }
      out.total += v.size();
    }
    if (!idx) {
      out.next = out.total;
      return true;
    }
    c0 = a > sonar::kTargetContext ? a - sonar::kTargetContext : 0;
    const size_t c1 = std::min(idx->size(), b + sonar::kTargetContext);
    px.reserve(c1 - c0);
    for (size_t k = c0; k < c1; ++k) {
      const sonar::SonarFrame& f = frames[(*idx)[k]];
      const uint8_t* s = ol->log.Samples(f);
      px.emplace_back(s ? std::vector<uint8_t>(s, s + f.samples) : std::vector<uint8_t>());
      sonar::SidePing p;
      p.chan = f.chan;
      p.samples = px.back().empty() ? nullptr : px.back().data();
      p.n = static_cast<int>(px.back().size());
      p.upperM = f.UpperM();
      p.lowerM = f.LowerM();
      p.depthM = f.DepthM();
      images.push_back(p);
      tm.push_back(sonar::EchoTimeUs(ol->log, f));
    }
  }
  std::vector<sonar::TargetPing> pings(images.size());
  double altitude = std::numeric_limits<double>::quiet_NaN();
  for (size_t k = 0; k < images.size(); ++k) {
    if (k % sonar::kTargetBlock == 0) {  // hauteur au-dessus du fond : pings voisins, comme la mosaïque
      const size_t m = std::min(images.size() - 1, k + sonar::kTargetBlock / 2), half = sonar::kAltitudeHalfPings;
      const std::vector<sonar::SidePing> near(images.begin() + static_cast<std::ptrdiff_t>(m > half ? m - half : 0),
                                              images.begin() + static_cast<std::ptrdiff_t>(std::min(images.size(), m + half + 1)));
      bool img = false;
      if (!sonar::SideAltitude(near, altitude, img)) altitude = std::numeric_limits<double>::quiet_NaN();
    }
    pings[k].image = images[k];
    pings[k].altitudeM = altitude;
  }
  for (const sonar::Target& t : sonar::FindTargets(pings, sensitive ? sonar::SensitiveTargets() : sonar::TargetOptions())) {
    if (t.first + c0 < a || t.first + c0 >= b) continue;  // trouvé par le tronçon voisin
    EchoTarget x;
    x.channel = channel;
    x.chan = chan;
    x.tLogUs = tm[t.ping];
    x.t0LogUs = tm[t.first];
    x.t1LogUs = tm[t.last];
    x.slantM = t.slantM;
    x.shadowStartM = t.shadowStartM;
    x.shadowEndM = t.shadowEndM;
    const double h = pings[t.ping].altitudeM;
    x.groundM = std::sqrt(std::max(0.0, t.slantM * t.slantM - h * h));
    x.pings = t.count;
    out.targets.push_back(x);
  }
  return true;
}

std::string EchogramService::sessionPath(const std::string& name) const {
  std::string chosen, dir;
  return !name.empty() && d_->sessionDir(name, chosen, dir) ? dir : std::string();
}

double EchogramService::slantOf(int chan, double upperM, double lowerM, double yM) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  if (!IsSideChan(chan) || !std::isfinite(yM) || !(lowerM > upperM)) return nan;
  if (yM < upperM - 1e-6 || yM > lowerM + 1e-6) return nan;
  if (chan == sonar::kChanSideComposite) return yM - 0.5 * (upperM + lowerM);
  return chan == sonar::kChanSideLeft ? -std::fabs(yM) : std::fabs(yM);
}

bool EchogramService::contactPoint(const std::string& session, const std::string& log, int channel, int64_t tUs,
                                   double yM, EchoContactPoint& out, std::string& code, std::string& err) {
  constexpr size_t kHeadPings = 400;  // pings de chaque côté pour la direction de la route
  out = EchoContactPoint();
  if (!cursor(session, log, channel, tUs, out.ping, code, err)) return false;
  const c2::Cursor& c = out.ping;
  out.slantM = slantOf(c.chan, c.upperM, c.lowerM, yM);
  if (!std::isfinite(out.slantM)) {
    code = "invalid";
    err = Tr("un contact se place sur une voie latérale");
    return false;
  }
  if (c.positionSource == "pending" || c.positionSource == "log_pending") {
    code = "pending";
    err = Tr("navigation de la session en cours de lecture");
    return false;
  }
  out.tUs = c.tGnssUs >= 0 ? c.tGnssUs : c.tLogUs;
  out.logPosition = c.positionSource == "log";
  // pings voisins : route (cap) et hauteur au-dessus du fond
  std::vector<sonar::EchoRoutePoint> route;
  size_t at = 0;
  double altitude = 0;
  if (IsLiveLog(log)) {
    const std::shared_ptr<OpenSonar> os = d_->liveSonar();
    const std::vector<sonar::LiveEchoPing> near =
        os ? os->around(c.file, static_cast<uint8_t>(channel), c.tLogUs, kHeadPings) : std::vector<sonar::LiveEchoPing>();
    if (!os || near.empty()) {
      code = "invalid";
      err = Format(Tr("journal inconnu : {0}"), {log});
      return false;
    }
    std::vector<sonar::SidePing> pings;
    for (size_t k = 0; k < near.size(); ++k) {
      if (near[k].tUs == c.tLogUs) at = k;
      sonar::EchoRoutePoint p;
      p.tUs = near[k].tUs;
      p.lat = near[k].navOk ? near[k].lat : std::numeric_limits<double>::quiet_NaN();
      p.lon = near[k].navOk ? near[k].lon : std::numeric_limits<double>::quiet_NaN();
      p.headingRad = near[k].headingRad;
      route.push_back(p);
    }
    for (size_t k = at > size_t(sonar::kAltitudeHalfPings) ? at - sonar::kAltitudeHalfPings : 0;
         k < near.size() && k <= at + sonar::kAltitudeHalfPings; ++k) {
      sonar::SidePing s;
      s.chan = near[k].chan;
      s.samples = near[k].samples.data();
      s.n = static_cast<int>(near[k].samples.size());
      s.upperM = near[k].upperM;
      s.lowerM = near[k].lowerM;
      s.depthM = near[k].deviceM;
      pings.push_back(s);
    }
    sonar::SideAltitude(pings, altitude, out.altitudeFromImage);
    out.sessionId = os->session();
    out.productId = OpenSonarProductId(out.sessionId, c.file);
    out.recipe = "direct";
  } else {
    std::string dir;
    LogEntry e;
    if (!d_->findLog(session, log, dir, e, code, err)) return false;
    auto ol = d_->openLog(e, code, err);
    if (!ol) return false;
    sonar::TimeAlignResult r;
    sonar::TimeAlignOptions o;
    service::ParseSonarAlignment(e.j, r, o);
    const PingPlacer pl = CursorWork::Placer(*d_, dir, e.j, r);
    std::lock_guard<std::mutex> lk(ol->lm);
    const auto& frames = ol->log.Frames();
    const std::vector<uint32_t>& idx = ol->log.ChannelFrames(static_cast<uint16_t>(channel));
    const size_t k0 = static_cast<size_t>(
        std::find_if(idx.begin(), idx.end(), [&](uint32_t f) { return static_cast<int64_t>(frames[f].index) == c.ping; }) -
        idx.begin());
    if (k0 >= idx.size()) {
      code = "invalid";
      err = Tr("voie absente du journal");
      return false;
    }
    for (size_t k = k0 > kHeadPings ? k0 - kHeadPings : 0; k < idx.size() && k <= k0 + kHeadPings; ++k) {
      if (k == k0) at = route.size();
      const sonar::SonarFrame& f = frames[idx[k]];
      sonar::EchoRoutePoint p;
      p.tUs = sonar::EchoTimeUs(ol->log, f);
      bool td = false;
      pl.at(f, p.tUs, p.lat, p.lon, td, &p.headingRad);
      route.push_back(p);
    }
    std::vector<std::vector<uint8_t>> copies;  // le journal n'a qu'un tampon : échantillons copiés
    std::vector<sonar::SidePing> pings;
    for (size_t k = k0 > size_t(sonar::kAltitudeHalfPings) ? k0 - sonar::kAltitudeHalfPings : 0;
         k < idx.size() && k <= k0 + sonar::kAltitudeHalfPings; ++k) {
      const sonar::SonarFrame& f = frames[idx[k]];
      const uint8_t* s = ol->log.Samples(f);
      copies.emplace_back(s ? std::vector<uint8_t>(s, s + f.samples) : std::vector<uint8_t>());
      sonar::SidePing p;
      p.chan = f.chan;
      p.n = static_cast<int>(copies.back().size());
      p.upperM = f.UpperM();
      p.lowerM = f.LowerM();
      p.depthM = f.DepthM();
      pings.push_back(p);
    }
    for (size_t k = 0; k < pings.size(); ++k) pings[k].samples = copies[k].empty() ? nullptr : copies[k].data();
    sonar::SideAltitude(pings, altitude, out.altitudeFromImage);
    out.sessionId = e.j["session"].str();
    out.dir = dir;
    out.productId = StableUuid("hydrobridge/mosaic/" + out.sessionId + "/" + e.sha256);
    out.recipe = "sonar";
  }
  out.altitudeM = altitude;
  double heading = 0;
  if (!c.hasPosition()) {
    code = "no_position";
    err = Tr("ping sans position");
    return false;
  }
  if (!sonar::EchoRouteHeading(route, at, heading) ||
      !sonar::ContactPosition(c.lat, c.lon, heading, out.slantM, out.altitudeM, out.lat, out.lon, out.groundM)) {
    code = "no_position";
    err = Tr("cap inconnu à ce ping : position du contact impossible");
    return false;
  }
  return true;
}

namespace {

// Échelle automatique (T19j, A-VALIDER Q62 a 3) : ordonnées des pings de la vue, sinon de la voie entière ; sondeur
// (voies 0, 1, 2) depuis la surface (0 m) au moins, comme la page le faisait pour la voie entière
void AutoRange(bool inView, double vTop, double vBottom, const sonar::EchoChannelInfo* whole, uint8_t chan,
               double& top, double& bottom) {
  if (inView) {
    top = vTop;
    bottom = vBottom;
  } else if (whole) {
    top = whole->topM;
    bottom = whole->bottomM;
  }
  if (chan <= sonar::kChanDownScan) top = std::min(0.0, top);
}

}  // namespace

int EchogramService::image(const std::string& query, std::string& contentType, std::string& body,
                           EchoImageRange* range) {
  contentType = "text/plain; charset=utf-8";
  if (range) *range = EchoImageRange();
  sonar::EchogramRequest rq;
  int64_t ch = -1, w = 0, h = 0;
  sonar::EchoPalette pal = sonar::EchoPalette::kGray;
  const std::string session = QueryValue(query, "session"), log = QueryValue(query, "log");
  const std::string lines = QueryValue(query, "lines"), autoQ = QueryValue(query, "auto");
  const bool autoRange = autoQ == "1";  // échelle de la vue (T19j) : top et bottom ignorés
  if ((session.empty() && !IsLiveLog(log)) || log.empty() || !ParseI64(QueryValue(query, "ch"), ch) || ch < 0 || ch > 65535 ||
      !ParseI64(QueryValue(query, "t0"), rq.t0Us) || !ParseI64(QueryValue(query, "t1"), rq.t1Us) ||
      !ParseI64(QueryValue(query, "w"), w) || !ParseI64(QueryValue(query, "h"), h) || w < 1 || w > 4096 || h < 1 ||
      h > 4096 || (!autoQ.empty() && autoQ != "0" && autoQ != "1") ||
      (!autoRange && (!ParseDouble(QueryValue(query, "top"), rq.topM) ||
                      !ParseDouble(QueryValue(query, "bottom"), rq.bottomM) || !(rq.bottomM > rq.topM))) ||
      !(rq.t1Us > rq.t0Us) ||
      (!QueryValue(query, "pal").empty() && !sonar::ParseEchoPalette(QueryValue(query, "pal"), pal)) ||
      (!lines.empty() && lines != "0" && lines != "1")) {
    body = Tr("demande d'échogramme invalide");
    return 400;
  }
  rq.channel = static_cast<uint16_t>(ch);
  rq.width = static_cast<int>(w);
  rq.height = static_cast<int>(h);
  rq.lines = lines != "0";
  // clé du cache : valeurs lues (et non le texte reçu), échelle automatique résolue
  auto cacheKey = [&]() {
    char key[512];
    std::snprintf(key, sizeof key, "%lld|%lld|%lld|%lld|%lld|%.6f|%.6f|%s|%d|", static_cast<long long>(ch),
                  static_cast<long long>(rq.t0Us), static_cast<long long>(rq.t1Us), static_cast<long long>(w),
                  static_cast<long long>(h), rq.topM, rq.bottomM, sonar::EchoPaletteKey(pal), rq.lines ? 1 : 0);
    return std::string(key);
  };
  auto noScale = [&]() {
    body = Tr("voie absente du journal");
    return 400;
  };
  auto setRange = [&]() {
    if (range) {
      range->set = true;
      range->topM = rq.topM;
      range->bottomM = rq.bottomM;
    }
  };
  std::string dir, code, err;
  if (IsLiveLog(log)) {  // sonar ouvert (T19d) : rendu à chaque demande (les pings changent), jamais en cache
    const std::shared_ptr<OpenSonar> os = d_->liveSonar();
    OpenSonarSource x;
    if (!FindLive(os, log, x)) {
      body = Format(Tr("journal inconnu : {0}"), {log});
      return 404;
    }
    if (autoRange) {
      if (ch > 255) return noScale();
      const uint8_t c8 = static_cast<uint8_t>(ch);
      double vt = 0, vb = 0;
      const bool in = os->range(x.name, c8, rq.t0Us, rq.t1Us, vt, vb);
      const sonar::EchoChannelInfo* whole = nullptr;
      for (const auto& c : x.channels)
        if (c.channel == ch) whole = &c;
      if (!in && !whole) return noScale();
      AutoRange(in, vt, vb, whole, c8, rq.topM, rq.bottomM);
      if (!(rq.bottomM > rq.topM)) return noScale();
    }
    setRange();
    sonar::EchogramImage img;
    const auto t0 = std::chrono::steady_clock::now();
    if (!os->render(x.name, rq, img, err)) {
      body = err;
      return 400;
    }
    const auto t1 = std::chrono::steady_clock::now();
    uint8_t rgb[sonar::kEchoColors * 3];
    sonar::EchoPaletteRgb(pal, rgb);
    std::string png;
    if (!util::EncodePngIndexed(img.width, img.height, img.px.data(), rgb, sonar::kEchoColors, png, 1)) {
      body = Tr("image impossible à écrire");
      return 500;
    }
    const auto t2 = std::chrono::steady_clock::now();
    {
      std::lock_guard<std::mutex> lk(d_->m);
      ++d_->st.images;
      ++d_->st.liveImages;
      d_->st.lastRenderS = std::chrono::duration<double>(t1 - t0).count();
      d_->st.lastEncodeS = std::chrono::duration<double>(t2 - t1).count();
      d_->st.lastBytes = png.size();
      d_->st.lastPings = img.pingsRead;
    }
    contentType = "image/png";
    body = std::move(png);
    return 200;
  }
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) {
    body = err;
    return 404;
  }
  std::shared_ptr<Impl::OpenLog> ol;
  if (autoRange) {  // journal ouvert d'abord : l'échelle fait partie de la clé du cache
    ol = d_->openLog(e, code, err);
    if (!ol) {
      body = err;
      return 404;
    }
    const sonar::EchoChannelInfo* whole = nullptr;
    for (const auto& c : ol->channels)
      if (c.channel == ch) whole = &c;
    if (!whole) return noScale();
    double vt = 0, vb = 0;
    bool in = false;
    {
      std::lock_guard<std::mutex> lk(ol->lm);
      in = sonar::EchoRange(ol->log, rq.channel, rq.t0Us, rq.t1Us, vt, vb);
    }
    AutoRange(in, vt, vb, whole, whole->chan, rq.topM, rq.bottomM);
    if (!(rq.bottomM > rq.topM)) return noScale();
  }
  setRange();
  const std::string ck = cacheKey() + e.path + "|" + e.sha256;
  {
    std::lock_guard<std::mutex> lk(d_->m);
    auto it = d_->cache.find(ck);
    if (it != d_->cache.end()) {
      d_->order.splice(d_->order.end(), d_->order, it->second.at);
      ++d_->st.cacheHits;
      contentType = "image/png";
      body = it->second.png;
      return 200;
    }
  }
  if (!ol) ol = d_->openLog(e, code, err);
  if (!ol) {
    body = err;
    return 404;
  }
  sonar::EchogramImage img;
  const auto t0 = std::chrono::steady_clock::now();
  {
    std::lock_guard<std::mutex> lk(ol->lm);
    if (!sonar::RenderEchogram(ol->log, rq, img, err)) {
      body = err;
      return 400;
    }
  }
  const auto t1 = std::chrono::steady_clock::now();
  uint8_t rgb[sonar::kEchoColors * 3];
  sonar::EchoPaletteRgb(pal, rgb);
  std::string png;
  if (!util::EncodePngIndexed(img.width, img.height, img.px.data(), rgb, sonar::kEchoColors, png, 1)) {
    body = Tr("image impossible à écrire");
    return 500;
  }
  const auto t2 = std::chrono::steady_clock::now();
  {
    std::lock_guard<std::mutex> lk(d_->m);
    ++d_->st.images;
    d_->st.lastRenderS = std::chrono::duration<double>(t1 - t0).count();
    d_->st.lastEncodeS = std::chrono::duration<double>(t2 - t1).count();
    d_->st.lastBytes = png.size();
    d_->st.lastPings = img.pingsRead;
    if (png.size() <= kMaxCacheBytes / 4 && !d_->cache.count(ck)) {
      d_->order.push_back(ck);
      d_->cache[ck] = {png, std::prev(d_->order.end())};
      d_->st.cacheBytes += png.size();
      while (d_->st.cacheBytes > kMaxCacheBytes && !d_->order.empty()) {
        auto old = d_->cache.find(d_->order.front());
        d_->st.cacheBytes -= old->second.png.size();
        d_->cache.erase(old);
        d_->order.pop_front();
      }
    }
  }
  contentType = "image/png";
  body = std::move(png);
  return 200;
}

EchoStats EchogramService::stats() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->st;
}

bool EchogramService::waitNavigation(const std::string& session, int timeoutMs) {
  std::string chosen, dir;
  if (!d_->sessionDir(session, chosen, dir)) return false;
  std::unique_lock<std::mutex> lk(d_->m);
  d_->navCv.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] {
    return d_->nav && d_->nav->dir == dir && (d_->nav->ready || d_->nav->failed);
  });
  return d_->nav && d_->nav->dir == dir && d_->nav->ready;
}

}  // namespace hb::service
