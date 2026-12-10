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

#include "service/SonarRecipe.h"

#include "bathycore/sonar/BottomAttributes.h"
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
namespace sonar = bathycore::sonar;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

constexpr size_t kMaxOpenLogs = 4;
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

  // Sessions qui ont au moins une recette « sonar » : nom du dossier → chemin
  std::map<std::string, std::string> sessions() const {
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
    const std::map<std::string, std::string> all = sessions();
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
        if (e.size >= 0 && util::FileSize(c) == e.size) {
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
    if (!e.sha256.empty() && util::Sha256::OfFile(e.path) != e.sha256) {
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
  const std::map<std::string, std::string> all = d_->sessions();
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

bool EchogramService::writeCursor(JsonWriter& w, const std::string& session, const std::string& log, int channel,
                                  int64_t tUs, std::string& code, std::string& err) {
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
  w.key("session").value(session).key("log").value(e.id).key("channel").value(channel);
  w.key("chan").value(static_cast<int>(f.chan)).key("ping").value(static_cast<uint64_t>(f.index));
  w.key("t_log_us").value(tLog).key("t_gnss_us");
  if (r.hbNavigation) w.value(r.GnssUs(tLog));
  else w.null();
  w.key("alignment").value(sonar::AlignMethodKey(r.method));
  // position : navigation de HydroBridge à l'heure recalée (transducteur si le bras de levier est connu), sinon
  // position du journal
  std::string src = "none";
  double lat = 0, lon = 0;
  bool leverApplied = false;
  if (r.hbNavigation) {
    auto n = d_->navOf(dir);
    bool ready = false;
    std::vector<sonar::TrackPoint> track;
    if (n) {
      std::lock_guard<std::mutex> lk(d_->m);
      ready = n->ready;
      if (ready) track = n->track;  // copie : la piste reste lisible sans tenir le verrou
    }
    if (ready) {
      sonar::TrackNavigation tn(std::move(track), r);
      sonar::NavState ns;
      if (tn.At(tLog, ns)) {
        double lever[3] = {0, 0, 0};
        std::string ls;
        double dn = 0, de = 0;
        if (SonarRecipeLever(e.j, lever, ls) && std::isfinite(ns.headingRad)) {
          sonar::LeverArmNE(lever, ns.headingRad, ns.rollRad, ns.pitchRad, dn, de);
          leverApplied = true;
        }
        lat = ns.lat + dn / kDegM;
        lon = ns.lon + de / (kDegM * std::cos(ns.lat * (kPi / 180.0)));
        src = "hydrobridge";
      }
    } else if (!n || !n->failed) {
      src = "pending";
    }
  }
  if ((src == "none" || src == "pending") && f.HasPosition()) {
    lat = f.Lat();
    lon = f.Lon();
    if (src == "none") src = "log";
    else src = "log_pending";
  }
  w.key("position").beginObject().key("source").value(src);
  if (src == "none" || src == "pending") {
    w.key("lat").null().key("lon").null();
  } else {
    w.key("lat").value(lat).key("lon").value(lon);
  }
  w.key("transducer").value(leverApplied).endObject();
  w.key("depth_m");
  if (std::isfinite(f.DepthM())) w.value(f.DepthM());
  else w.null();
  w.key("pick_m");
  if (std::isfinite(pickM)) w.value(pickM);
  else w.null();
  w.key("f_khz");
  if (std::isfinite(f.FreqKHz())) w.value(f.FreqKHz());
  else w.null();
  w.key("upper_m").value(f.UpperM()).key("lower_m").value(f.LowerM()).key("samples").value(static_cast<int>(f.samples));
  return true;
}

int EchogramService::image(const std::string& query, std::string& contentType, std::string& body) {
  contentType = "text/plain; charset=utf-8";
  sonar::EchogramRequest rq;
  int64_t ch = -1, w = 0, h = 0;
  sonar::EchoPalette pal = sonar::EchoPalette::kGray;
  const std::string session = QueryValue(query, "session"), log = QueryValue(query, "log");
  const std::string lines = QueryValue(query, "lines");
  if (session.empty() || log.empty() || !ParseI64(QueryValue(query, "ch"), ch) || ch < 0 || ch > 65535 ||
      !ParseI64(QueryValue(query, "t0"), rq.t0Us) || !ParseI64(QueryValue(query, "t1"), rq.t1Us) ||
      !ParseI64(QueryValue(query, "w"), w) || !ParseI64(QueryValue(query, "h"), h) || w < 1 || w > 4096 || h < 1 ||
      h > 4096 || !ParseDouble(QueryValue(query, "top"), rq.topM) ||
      !ParseDouble(QueryValue(query, "bottom"), rq.bottomM) || !(rq.t1Us > rq.t0Us) || !(rq.bottomM > rq.topM) ||
      (!QueryValue(query, "pal").empty() && !sonar::ParseEchoPalette(QueryValue(query, "pal"), pal)) ||
      (!lines.empty() && lines != "0" && lines != "1")) {
    body = Tr("demande d'échogramme invalide");
    return 400;
  }
  rq.channel = static_cast<uint16_t>(ch);
  rq.width = static_cast<int>(w);
  rq.height = static_cast<int>(h);
  rq.lines = lines != "0";
  // clé du cache : valeurs lues (et non le texte reçu)
  char key[512];
  std::snprintf(key, sizeof key, "%lld|%lld|%lld|%lld|%lld|%.6f|%.6f|%s|%d|", static_cast<long long>(ch),
                static_cast<long long>(rq.t0Us), static_cast<long long>(rq.t1Us), static_cast<long long>(w),
                static_cast<long long>(h), rq.topM, rq.bottomM, sonar::EchoPaletteKey(pal), rq.lines ? 1 : 0);
  std::string dir, code, err;
  LogEntry e;
  if (!d_->findLog(session, log, dir, e, code, err)) {
    body = err;
    return 404;
  }
  const std::string ck = std::string(key) + e.path + "|" + e.sha256;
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
  auto ol = d_->openLog(e, code, err);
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
