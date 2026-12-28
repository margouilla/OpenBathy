// OpenBathy - HydroBridge : service autonome (configuration, appairage, commandes, état)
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

#include "app/App.h"

#include "app/Csb.h"
#include "app/Exports.h"
#include "app/Lang.h"
#include "app/Platform.h"
#include "app/WebFiles.h"
#include "io/Connection.h"
#include "io/Message.h"
#include "io/Transport.h"
#include "service/Contacts.h"
#include "service/Seabed.h"
#include "service/Suggestions.h"
#include "service/Service.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/c2/SeabedColors.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/sonar/Contact.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace hb::app {

namespace fs = std::filesystem;
namespace util = bathycore::util;
namespace c2 = bathycore::c2;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

constexpr const char* kProto = "2.1";  // types ajoutés au protocole 2.0 (interface-commande.md)
constexpr const char* kConfigName = "hydrobridge.json";
constexpr const char* kInstallName = "installation.json";
constexpr const char* kInstallFormat = "hydrobridge-installation/1";
constexpr size_t kLogLines = 200;

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::string Lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string ParentDir(const std::string& path) {
  try {
    return util::U8Path(path).parent_path().u8string();
  } catch (...) {
    return std::string();
  }
}

std::string JoinPath(const std::string& dir, const std::string& name) {
  try {
    return (util::U8Path(dir) / util::U8Path(name)).u8string();
  } catch (...) {
    return dir + "/" + name;
  }
}

bool MakeDirs(const std::string& dir, std::string& err) {
  std::error_code ec;
  try {
    fs::create_directories(util::U8Path(dir), ec);
    if (!ec && fs::is_directory(util::U8Path(dir), ec)) return true;
  } catch (...) {
  }
  err = Format(Tr("dossier impossible à créer : {0}"), {dir});
  return false;
}

std::string LocalClock() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char b[16];
  std::snprintf(b, sizeof b, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
  return b;
}

const char* StateText(io::SourceState s) {
  switch (s) {
    case io::SourceState::Active: return "active";
    case io::SourceState::Lost: return "lost";
    case io::SourceState::Waiting: break;
  }
  return "waiting";
}

std::string Ipv4Text(const io::NetAddress& a) {
  return std::to_string(a.bytes[0]) + "." + std::to_string(a.bytes[1]) + "." + std::to_string(a.bytes[2]) + "." +
         std::to_string(a.bytes[3]);
}

// Réglages qui font changer de session s'ils changent pendant un enregistrement (Q23)
std::string RecordingKey(AppConfig c) {
  c.language.clear();
  c.recordAtStart = false;
  c.netAddress.clear();
  c.netPort = 0;
  c.csb = CsbSettings();
  c.displays.clear();  // écrans (T14g) : relecture des journaux seulement, pas la recette « direct »
  return ConfigToJson(c, false);
}

}  // namespace

bool OriginAllowed(const std::string& origin, const std::string& host) {
  if (origin.empty()) return true;
  return !host.empty() && Lower(origin) == "http://" + Lower(host);
}

std::string ResolveConfigPath(const std::string& given) {
  if (!given.empty()) return given;
  const std::string d = DefaultConfigDir();
  return d.empty() ? std::string() : JoinPath(d, kConfigName);
}

bool NewPairingCode(const std::string& configPath, std::string& code, std::string& err) {
  const std::string path = ResolveConfigPath(configPath);
  if (path.empty()) {
    err = Tr("dossier de configuration introuvable");
    return false;
  }
  const std::string dir = ParentDir(path);
  if (!MakeDirs(dir, err)) return false;
  Pairing p;
  if (!p.load(dir, err) || !p.newCode(err)) return false;
  code = p.code();
  return true;
}

struct App::Impl {
  struct LogLine {
    int64_t t = 0;  // µs UTC
    std::string level;
    std::string text[3];  // dans chaque langue (Language), pour la page de chaque appareil (A-VALIDER Q45 b)
  };

  AppOptions o;
  std::string configDir, configPath;
  std::string installId;
  Pairing pairing;
  service::Service svc;

  mutable std::mutex cfgM;  // cfg, sessionDir, networkPending
  AppConfig cfg;
  std::string sessionDir;
  bool networkPending = false;
  int portUsed = 0;

  std::mutex cmdM;  // une commande à la fois (début / fin, réglages)

  mutable std::mutex authM;
  std::map<uint64_t, std::string> auth;  // client → identifiant de l'appareil (« local » : cette machine)
  std::map<uint64_t, Language> clientLang;  // langue de la page de chaque client (A-VALIDER Q45 b)

  Language langOf(uint64_t c) {
    std::lock_guard<std::mutex> lk(authM);
    auto it = clientLang.find(c);
    return it == clientLang.end() ? ServiceLanguage() : it->second;
  }

  mutable std::mutex logM;
  std::deque<LogLine> logs;

  std::mutex tm;
  std::condition_variable tcv;
  bool stopReq = false;
  std::thread ticker;
  std::map<std::string, io::SourceState> lastSource;
  std::string lastError;
  // mosaïques du sonar latéral de la dernière session (T14e) : dossier <session>/sonar relu toutes les 5 s
  service::MosaicCatalog mosaics;
  int64_t nextMosaicScan = 0;
  // échogramme des journaux d'écran (T14g)
  std::unique_ptr<service::EchogramService> echo;

  void echoPlaces() {
    std::lock_guard<std::mutex> lk(cfgM);
    echo->setPlaces(cfg.dataDir, sessionDir);
  }

  // Curseur partagé (T16, A-VALIDER Q53) : dernier curseur (texte du message `cursor`, sans `req` ; vide : aucun),
  // envoyé à tout client abonné à « cursor » après son status (onWelcome)
  std::mutex cursorM;
  std::string lastCursor;

  // Pousse un curseur aux abonnés de « cursor » sauf `except` (le demandeur a sa réponse) et le garde
  void shareCursor(const bathycore::c2::Cursor& c, uint64_t except) {
    bathycore::c2::Cursor x = c;
    x.req = -1;
    const std::string text = bathycore::c2::Encode(x);
    {
      std::lock_guard<std::mutex> lk(cursorM);
      lastCursor = c.clear ? std::string() : text;
    }
    for (uint64_t k : svc.subscribers("cursor"))
      if (k != except) svc.sendTo(k, text);
  }

  void welcome(uint64_t c) {
    std::string text;
    {
      std::lock_guard<std::mutex> lk(cursorM);
      text = lastCursor;
    }
    if (text.empty()) return;
    for (uint64_t k : svc.subscribers("cursor"))
      if (k == c) svc.sendTo(c, text);
  }

  // Lecture libre (comme fetch) : journaux relus, voies d'un journal, curseur (A-VALIDER Q52 f) ; curseur partagé avec
  // la carte (T16 : cursor_at de BathyView, cursor_clear de la page ; A-VALIDER Q53)
  bool echoCommand(uint64_t c, const std::string& type, const Json& j, int64_t req) {
    if (type != "sonar_logs" && type != "sonar_log" && type != "sonar_cursor" && type != "cursor_at" &&
        type != "cursor_clear")
      return false;
    echoPlaces();
    if (type == "cursor_clear") {
      bathycore::c2::Cursor x;
      x.clear = true;
      shareCursor(x, c);
      JsonWriter w;
      begin(w, "cursor_clear_ok", req);
      w.endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    if (type == "cursor_at") {
      bathycore::c2::CursorAt q;
      std::string e;
      if (!bathycore::c2::Decode(j, q, e)) {
        sendError(c, "invalid", Tr("demande de curseur invalide"), req);
        return true;
      }
      bathycore::c2::Cursor cur;
      std::string code, reason, err;
      if (!echo->cursorAt(q.session, q.lat, q.lon, q.radiusM, cur, code, reason, err)) {
        sendError(c, code, err, req, {}, reason);
        return true;
      }
      cur.req = req;
      svc.sendTo(c, bathycore::c2::Encode(cur));
      shareCursor(cur, c);
      return true;
    }
    JsonWriter w;
    begin(w, type.c_str(), req);
    std::string code, err;
    bool ok = true;
    bathycore::c2::Cursor cur;
    if (type == "sonar_logs") {
      echo->writeLogs(w, j["session"].str());
    } else if (type == "sonar_log") {
      ok = echo->writeLog(w, j["session"].str(), j["log"].str(), code, err);
    } else {
      const Json& t = j["t_us"];
      if (t.type() != Json::Number || j["channel"].type() != Json::Number) {
        code = "invalid";
        err = Tr("demande d'échogramme invalide");
        ok = false;
      } else {
        ok = echo->cursor(j["session"].str(), j["log"].str(), static_cast<int>(j["channel"].integer()),
                          static_cast<int64_t>(t.integer()), cur, code, err);
        if (ok) bathycore::c2::WriteCursorFields(w, cur);
      }
    }
    if (!ok) {
      sendError(c, code, err, req);
      return true;
    }
    w.endObject();
    svc.sendTo(c, w.str());
    if (type == "sonar_cursor") {  // clic dans la page : montré sur la carte (et dans les autres pages)
      cur.origin = "echogram";
      shareCursor(cur, c);
    }
    return true;
  }

  // ---------------------------------------------------------------- contacts (T19e, A-VALIDER Q69)
  service::ContactBook contacts;
  std::mutex thumbM;  // thumbCat, growing
  service::MosaicCatalog thumbCat;  // mosaïques d'une session relue qui n'est pas celle du service
  struct Growing {  // vignette d'un contact en direct : refaite tant que la mosaïque se remplit autour de lui
    std::string dir;
    size_t filled = 0;
    int64_t untilNs = 0;
  };
  std::map<std::string, Growing> growing;  // identifiant du contact

  // Lieux relus, contacts à servir donnés au service, numéros envoyés notés
  void syncContacts() {
    std::string data, cur;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      data = cfg.dataDir;
      cur = sessionDir;
    }
    std::vector<std::string> notes;
    contacts.setPlaces(data, cur, &notes);
    for (const auto& n : notes) log("warning", [n] { return n; });
    contacts.markSent(svc.contactsSent());
    svc.setContacts(contacts.served());
  }

  // Vignette tirée de la mosaïque `product` : celle du service, sinon celle rangée dans la session relue `dir`
  bool cutThumb(const std::string& product, const std::string& dir, const std::string& session, double lat, double lon,
                std::string& png, double box[4], size_t& filled) {
    bool ok = false;
    const auto cut = [&](const service::ImageryProduct& p) { ok = service::ContactThumb(p, lat, lon, png, box, filled); };
    if (svc.readProduct(product, cut)) return ok;
    if (dir.empty() || session.empty() || session == svc.session()) return false;
    std::lock_guard<std::mutex> lk(thumbM);
    thumbCat.scan((bathycore::util::U8Path(dir) / "sonar").u8string(), session, false);
    for (const auto& p : thumbCat.products())
      if (p->info.id == product) cut(*p);
    return ok;
  }

  // Vignettes arrivées après le contact (fil du minuteur) : mosaïque en direct (elle suit de quelques pings, puis se
  // remplit autour du contact pendant une minute) ou calculée après coup
  void refreshThumbs() {
    const int64_t now = MonoNs();
    bool changed = false;
    for (const auto& set : contacts.served())
      for (const auto& s : set->contacts) {
        size_t before = 0;
        {
          std::lock_guard<std::mutex> lk(thumbM);
          auto it = growing.find(s.c.id);
          if (it != growing.end()) {
            before = it->second.filled;
            if (now > it->second.untilNs) growing.erase(it);
          } else if (!s.thumb.empty()) {
            continue;
          }
        }
        std::string png, err;
        double box[4];
        size_t filled = 0;
        if (!cutThumb(s.mosaic, std::string(), std::string(), s.c.lat, s.c.lon, png, box, filled)) continue;
        if (!s.thumb.empty() && double(filled) < 1.05 * double(before)) continue;
        if (!contacts.setThumb(set->dir, s.c.id, png, box, err)) {
          if (!err.empty()) log("error", [err] { return err; });
          continue;
        }
        changed = true;
        std::lock_guard<std::mutex> lk(thumbM);
        auto it = growing.find(s.c.id);
        if (it != growing.end()) it->second.filled = filled;
      }
    if (changed) contactsChanged();
  }

  // Changement : service (BathyView) et autres pages prévenus
  void contactsChanged() {
    syncContacts();
    JsonWriter w;
    begin(w, "contacts_changed", -1);
    w.endObject();
    svc.publish("state", w.str());
  }

  static void writeContact(JsonWriter& w, const service::ContactSet& set, const service::StoredContact& s) {
    const bathycore::c2::Contact& c = s.c;
    w.beginObject().key("session").value(set.name).key("id").value(c.id).key("t_us").value(c.t);
    w.key("lat").value(c.lat).key("lon").value(c.lon).key("kind").value(c.kind).key("label").value(c.label);
    w.key("note").value(c.note).key("length_m").value(c.lengthM).key("width_m").value(c.widthM);
    w.key("height_m").value(c.heightM).key("simulated").value(c.simulated).key("log").value(s.log);
    w.key("file").value(s.file).key("channel").value(s.channel).key("chan").value(s.chan);
    w.key("t_log_us").value(s.tLogUs).key("slant_m").value(s.slantM).key("altitude_m").value(s.altitudeM);
    w.key("shadow_start_m").value(s.shadowStartM).key("shadow_end_m").value(s.shadowEndM);
    w.key("log_position").value(s.logPosition).key("thumb").value(!s.thumb.empty()).key("seq").value(s.seq);
    w.key("outline").beginArray();  // contour dans l'image (T19e, suite) : [heure du journal µs, ordonnée m]
    for (const auto& p : s.outlineImg) w.beginArray().value(static_cast<int64_t>(p[0])).value(p[1]).endArray();
    w.endArray();
    if (s.c.outline.size() >= 3) {  // dimensions du contour (champs longueur et largeur : saisis ou repris)
      bathycore::sonar::OutlineFootprint fp;
      if (bathycore::sonar::FootprintOfOutline(s.c.outline, fp))
        w.key("outline_length_m").value(fp.lengthM).key("outline_width_m").value(fp.widthM);
    }
    w.endObject();
  }

  // Nombre facultatif d'une demande : absent ou null → NaN ; false : autre chose qu'un nombre fini
  static bool optNumber(const Json& j, double& v) {
    v = std::numeric_limits<double>::quiet_NaN();
    if (j.type() == Json::Number) v = j.num();
    return j.isNull() || (j.type() == Json::Number && std::isfinite(v));
  }

  // Texte saisi : espaces des bouts et caractères de commande (sauf fin de ligne si `lines`) retirés
  static std::string cleanText(const std::string& s, bool lines) {
    std::string o;
    for (char ch : s) {
      const unsigned char u = static_cast<unsigned char>(ch);
      if (u == 0x7f || (u < 0x20 && !(lines && ch == '\n'))) {
        if (ch == '\t') o += ' ';
        continue;
      }
      o += ch;
    }
    const auto a = o.find_first_not_of(" \n"), b = o.find_last_not_of(" \n");
    return a == std::string::npos ? std::string() : o.substr(a, b - a + 1);
  }

  // ---------------------------------------------- contact demandé depuis la carte, recherche d'objets (T19k, Q72)
  // Dernière demande `contact_at` de BathyView : prévient les pages appairées (`contact_ready`) ; la première qui
  // l'ouvre (`contact_request_take`) la prend. Aucun contact n'est créé ici.
  struct MapRequest {
    std::string id, session;
    std::vector<service::EchoPass> passes;
    int64_t untilNs = 0;
  };
  std::mutex mapM;  // mapReq, readyPages
  MapRequest mapReq;
  std::set<uint64_t> readyPages;
  std::mutex suggestM;  // fichiers des objets écartés

  void sendPages(const std::set<uint64_t>& pages, const char* type, const std::string& id, uint64_t except = 0) {
    JsonWriter w;
    begin(w, type, -1);
    w.key("id").value(id).key("pages").value(static_cast<int64_t>(pages.size())).endObject();
    for (uint64_t k : pages)
      if (k != except) svc.sendTo(k, w.str());
  }

  bool mapCommand(uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j, int64_t req) {
    const bool ready = type == "contact_ready", take = type == "contact_request_take", drop = type == "target_dismiss";
    if (!ready && !take && !drop && type != "contact_at" && type != "targets_find") return false;
    if ((ready || take || drop) && !authorized(c, peer)) {
      sendError(c, "refused", Tr("commande refusée : appareil non appairé (code d'appairage demandé)"), req);
      return true;
    }
    JsonWriter w;
    std::string code, err;
    if (ready) {
      {
        std::lock_guard<std::mutex> lk(mapM);
        readyPages.insert(c);
      }
      begin(w, "contact_ready", req);
      w.endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    if (take) {
      MapRequest r;
      std::set<uint64_t> pages;
      {
        std::lock_guard<std::mutex> lk(mapM);
        if (!mapReq.id.empty() && mapReq.id == j["id"].str() && MonoNs() < mapReq.untilNs) std::swap(r, mapReq);
        pages = readyPages;
      }
      if (r.id.empty()) {
        sendError(c, "not_found", Tr("demande de contact expirée, ou déjà ouverte sur un autre appareil"), req);
        return true;
      }
      begin(w, "contact_request_take", req);
      w.key("session").value(r.session).key("passes").beginArray();
      for (const auto& p : r.passes) {
        w.beginObject().key("log").value(p.log).key("file").value(p.file).key("channel").value(p.channel);
        w.key("chan").value(p.chan).key("t_log_us").value(p.tLogUs).key("y_m").value(p.yM).key("slant_m").value(p.slantM);
        w.key("distance_m").value(p.distM).key("simulated").value(p.simulated).endObject();
      }
      w.endArray().endObject();
      svc.sendTo(c, w.str());
      sendPages(pages, "contact_request_end", r.id, c);
      return true;
    }
    echoPlaces();
    if (type == "contact_at") {
      bathycore::c2::ContactAt q;
      if (!OriginAllowed(peer.origin, peer.host) || !bathycore::c2::Decode(j, q, err)) {
        sendError(c, "invalid", Tr("demande de contact invalide"), req);
        return true;
      }
      MapRequest r;
      if (!echo->sidePasses(q.session, q.lat, q.lon, r.session, r.passes, code, err)) {
        sendError(c, code, err, req);
        return true;
      }
      r.id = bathycore::util::Uuid::Random().str();
      r.untilNs = MonoNs() + 300000000000LL;  // 5 min : le temps d'appairer le navigateur ouvert par BathyView
      bathycore::c2::ContactAtOk a;
      a.req = req;
      a.id = r.id;
      a.passes = static_cast<int>(r.passes.size());
      std::set<uint64_t> pages;
      std::string old;
      {
        std::lock_guard<std::mutex> lk(mapM);
        old = mapReq.id;
        mapReq = std::move(r);
        pages = readyPages;
      }
      a.pages = static_cast<int>(pages.size());
      if (!old.empty()) sendPages(pages, "contact_request_end", old);  // la dernière demande remplace l'autre
      sendPages(pages, "contact_request", a.id);
      svc.sendTo(c, bathycore::c2::Encode(a));
      return true;
    }
    const std::string session = j["session"].str(), logId = j["log"].str(), dir = echo->sessionPath(session);
    if (drop) {
      service::SeenObject x;
      x.log = logId;
      const Json &a = j["t0_us"], &b = j["t1_us"], &y = j["slant_m"];
      if (dir.empty() || logId.empty() || a.type() != Json::Number || b.type() != Json::Number ||
          y.type() != Json::Number || !std::isfinite(y.num())) {
        sendError(c, "invalid", Tr("demande de contact invalide"), req);
        return true;
      }
      x.t0Us = static_cast<int64_t>(a.integer());
      x.t1Us = static_cast<int64_t>(b.integer());
      x.slantM = y.num();
      std::lock_guard<std::mutex> lk(suggestM);
      if (!service::AddDismissed(dir, x, err)) {
        sendError(c, "failed", err, req);
        return true;
      }
      begin(w, "target_dismiss", req);
      w.endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    // targets_find : un tronçon ; ni les objets écartés ni ceux déjà devenus des contacts
    const std::string mode = j["mode"].str();
    const Json& f = j["from"];
    const int64_t from = f.type() == Json::Number ? static_cast<int64_t>(f.integer()) : 0;
    if ((mode != "careful" && mode != "sensitive") || from < 0) {
      sendError(c, "invalid", Tr("demande d'échogramme invalide"), req);
      return true;
    }
    service::EchoTargetPart part;
    if (!echo->findTargets(session, logId, mode == "sensitive", static_cast<size_t>(from), part, code, err)) {
      sendError(c, code, err, req);
      return true;
    }
    std::vector<service::SeenObject> known;
    {
      std::lock_guard<std::mutex> lk(suggestM);
      if (!service::LoadDismissed(dir, known, err)) {
        sendError(c, "failed", err, req);
        return true;
      }
    }
    syncContacts();
    if (const service::ContactSetPtr set = contacts.findByName(session))
      for (const auto& s : set->contacts) known.push_back({s.log, s.tLogUs, s.tLogUs, s.slantM});
    begin(w, "targets_find", req);
    w.key("next").value(static_cast<int64_t>(part.next)).key("total").value(static_cast<int64_t>(part.total));
    w.key("simulated").value(part.simulated).key("targets").beginArray();
    for (const auto& t : part.targets) {
      const service::SeenObject x{logId, t.t0LogUs, t.t1LogUs, t.slantM};
      if (std::any_of(known.begin(), known.end(), [&](const auto& k) { return service::SameObject(k, x); })) continue;
      w.beginObject().key("log").value(logId).key("channel").value(t.channel).key("chan").value(t.chan);
      w.key("t_log_us").value(t.tLogUs).key("t0_us").value(t.t0LogUs).key("t1_us").value(t.t1LogUs);
      w.key("slant_m").value(t.slantM).key("ground_m").value(t.groundM);
      w.key("shadow_start_m").value(t.shadowStartM).key("shadow_end_m").value(t.shadowEndM);
      w.key("pings").value(t.pings).endObject();
    }
    w.endArray().endObject();
    svc.sendTo(c, w.str());
    return true;
  }

  // ---------------------------------------------------------------- classes de fond (T19i, A-VALIDER Q73)
  // Calcul à la demande sur les journaux cochés, dans un fil ; la page interroge `seabed_state` pendant le calcul.
  service::SeabedWorker seabed;

  void seabedChanged() {
    JsonWriter w;
    begin(w, "seabed_changed", -1);
    w.endObject();
    svc.publish("state", w.str());
  }

  bool seabedCommand(uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j,
                     int64_t req) {
    const bool run = type == "seabed_run", rename = type == "seabed_rename";
    if (!run && !rename && type != "seabed_state") return false;
    if ((run || rename) && !authorized(c, peer)) {
      sendError(c, "refused", Tr("commande refusée : appareil non appairé (code d'appairage demandé)"), req);
      return true;
    }
    echoPlaces();
    const std::string session = j["session"].str(), dir = echo->sessionPath(session);
    std::string code, err;
    if (dir.empty()) {
      sendError(c, "invalid", Format(Tr("session inconnue : {0}"), {session}), req);
      return true;
    }
    if (rename) {
      std::vector<std::string> names;
      for (const Json& n : j["names"].items()) names.push_back(n.str());
      if (!service::RenameSeabed(dir, j["layer"].str(), names, err)) {
        sendError(c, "failed", err, req);
        return true;
      }
    }
    if (run) {
      const Json& k = j["classes"];
      auto rq = std::make_shared<service::SeabedRequest>();
      rq->sessionDir = dir;
      rq->hbVersion = o.hbVersion;
      if (k.type() != Json::Number || k.num() < 2 || k.num() > 6 || j["logs"].items().empty() ||
          j["logs"].items().size() > 64) {
        sendError(c, "invalid", Tr("demande de classement invalide"), req);
        return true;
      }
      rq->classes = static_cast<int>(k.integer());
      const Language l = langOf(c);
      std::vector<std::string> ids;
      for (const Json& x : j["logs"].items()) ids.push_back(x.str());
      const auto work = [this, rq, l, ids, session](std::string& e, const std::function<void(double)>& progress,
                                                    const std::atomic<bool>* stop) {
        ScopedLanguage sl(l);
        for (const std::string& id : ids) {  // empreinte de chaque journal contrôlée : long, dans le fil
          service::SeabedLogInput in;
          std::string cd;
          if (!echo->logInput(session, id, in, cd, e)) return false;
          rq->logs.push_back(std::move(in));
        }
        rq->track = [this, dir = rq->sessionDir, stop](  // jamais rq : il se garderait lui-même
                        std::vector<bathycore::sonar::TrackPoint>& t, std::string& te) {
          if (o.echoNav) return o.echoNav(dir, t, stop, te);
          te = Tr("navigation de la session illisible");
          return false;
        };
        service::SeabedFile f;
        return service::RunSeabed(*rq, f, e, progress, stop);
      };
      if (!seabed.start(dir, work, [this] { seabedChanged(); })) {
        sendError(c, "busy", Tr("un classement est déjà en cours"), req);
        return true;
      }
    }
    service::SeabedFile f;
    if (!service::LoadSeabed(dir, f, err)) {
      sendError(c, "failed", err, req);
      return true;
    }
    const service::SeabedWorker::State s = seabed.state();
    const bool here = s.sessionDir == dir;
    JsonWriter w;
    begin(w, type.c_str(), req);
    w.key("session").value(session).key("running").value(s.running).key("percent").value(s.percent);
    w.key("error").value(here && !s.running ? io::Render(s.error) : std::string());
    w.key("simulated").value(f.simulated).key("classes").value(f.classes).key("logs").beginArray();
    for (const auto& x : f.logs) w.value(x);
    w.endArray().key("skipped").beginArray();
    for (const auto& x : f.skipped)
      w.beginObject().key("log").value(x.log).key("code").value(x.code).key("text").value(x.text).key("sample_m").value(x.sampleM).endObject();
    w.endArray().key("layers").beginArray();
    for (const auto& x : f.layers) {
      w.beginObject().key("id").value(x.id).key("label").value(service::SeabedLayerLabel(x));
      w.key("source").value(x.source).key("log_files").beginArray();
      for (const auto& n : x.files) w.value(n);
      w.endArray().key("undetermined").value(x.cells ? double(x.unknown) / double(x.cells) : 0.0);
      w.key("classes").beginArray();
      for (size_t n = 0; n < x.classes.size(); ++n) {
        char color[8];
        std::snprintf(color, sizeof color, "#%06X", static_cast<unsigned>(bathycore::c2::SeabedColor(static_cast<int>(n) + 1)));
        w.beginObject().key("name").value(x.classes[n].name).key("color").value(color);
        w.key("level_db").value(x.classes[n].levelDb).key("area_m2").value(x.classes[n].areaM2);
        w.key("texture").value(x.classes[n].texture).endObject();
      }
      w.endArray().key("warnings").beginArray();
      for (const auto& n : x.warnings)
        w.beginObject().key("code").value(n.code).key("t_us").value(n.tUs).key("log").value(n.log).endObject();
      w.endArray().endObject();
    }
    w.endArray().endObject();
    svc.sendTo(c, w.str());
    if (rename) seabedChanged();
    return true;
  }

  bool contactCommand(uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j,
                      int64_t req) {
    const bool save = type == "contact_save", del = type == "contact_delete";
    if (!save && !del && type != "contact_list" && type != "contact_measure") return false;
    if ((save || del) && !authorized(c, peer)) {
      sendError(c, "refused", Tr("commande refusée : appareil non appairé (code d'appairage demandé)"), req);
      return true;
    }
    echoPlaces();
    syncContacts();
    const std::string session = j["session"].str(), id = j["id"].str();
    JsonWriter w;
    begin(w, type.c_str(), req);
    if (type == "contact_list") {  // session choisie, et celle de l'enregistrement (sonars en direct)
      std::string cur;
      {
        std::lock_guard<std::mutex> lk(cfgM);
        cur = sessionDir;
      }
      const service::ContactSetPtr a = contacts.findByName(session), b = cur.empty() ? nullptr : contacts.find(cur);
      w.key("session").value(session).key("contacts").beginArray();
      if (a)
        for (const auto& s : a->contacts) writeContact(w, *a, s);
      if (b && b != a)
        for (const auto& s : b->contacts) writeContact(w, *b, s);
      w.endArray().endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    service::ContactSetPtr set = id.empty() ? nullptr : contacts.findByName(session);
    const service::StoredContact* old = nullptr;
    if (set)
      for (const auto& s : set->contacts)
        if (s.c.id == id) old = &s;
    if (!id.empty() && !old) {
      sendError(c, "not_found", Tr("contact inconnu (supprimé sur un autre appareil ?)"), req);
      return true;
    }
    std::string err;
    if (del) {
      if (!old) {
        sendError(c, "invalid", Tr("demande de contact invalide"), req);
        return true;
      }
      const std::string label = old->c.label;
      if (!contacts.remove(set->dir, id, err)) {
        sendError(c, "failed", err, req);
        return true;
      }
      log("info", [label] { return std::string(Format(Tr("contact supprimé : {0}"), {label})); });
      w.endObject();
      svc.sendTo(c, w.str());
      contactsChanged();
      return true;
    }
    // mesure et rangement : point du ping (nouveau contact) ou contact existant (le point ne change pas)
    service::StoredContact s;
    std::string dir, sid;
    if (!optNumber(j["shadow_start_m"], s.shadowStartM) || !optNumber(j["shadow_end_m"], s.shadowEndM)) {
      sendError(c, "invalid", Tr("demande de contact invalide"), req);
      return true;
    }
    // contour (T19e, suite) : absent → gardé ; null ou [] → effacé ; sinon 3 à 64 sommets [heure du journal µs, ordonnée m]
    const bool outlineSent = j.has("outline");
    std::vector<std::array<double, 2>> outlineImg;
    if (outlineSent && !j["outline"].isNull()) {
      const Json& o = j["outline"];
      bool okO = o.isArray() && (o.size() == 0 || (o.size() >= bathycore::c2::kMinOutlinePoints &&
                                                   o.size() <= bathycore::c2::kMaxOutlinePoints));
      for (size_t k = 0; okO && k < o.size(); ++k) {
        const Json& p = o.items()[k];
        okO = p.isArray() && p.size() == 2 && p.items()[0].type() == Json::Number && p.items()[1].type() == Json::Number &&
              std::isfinite(p.items()[1].num());
        if (okO) outlineImg.push_back({{std::round(p.items()[0].num()), p.items()[1].num()}});
      }
      if (!okO) {
        sendError(c, "invalid", Tr("contour invalide (3 à 64 sommets)"), req);
        return true;
      }
    }
    service::EchoContactPoint pt;
    if (old) {
      const double a = s.shadowStartM, b = s.shadowEndM;
      s = *old;
      s.shadowStartM = a;
      s.shadowEndM = b;
      dir = set->dir;
      sid = set->session;
    } else {
      std::string code;
      const Json &t = j["t_us"], &y = j["y_m"], &ch = j["channel"];
      if (t.type() != Json::Number || y.type() != Json::Number || ch.type() != Json::Number) {
        sendError(c, "invalid", Tr("demande de contact invalide"), req);
        return true;
      }
      if (!echo->contactPoint(session, j["log"].str(), static_cast<int>(ch.integer()), static_cast<int64_t>(t.integer()),
                              y.num(), pt, code, err)) {
        sendError(c, code, err, req);
        return true;
      }
      dir = pt.dir;
      sid = pt.sessionId;
      if (dir.empty()) {  // sonar en direct : dossier de l'enregistrement
        std::lock_guard<std::mutex> lk(cfgM);
        dir = sessionDir;
      }
      if (sid.empty() || dir.empty()) {
        sendError(c, "failed", Tr("session du journal inconnue"), req);
        return true;
      }
      s.c.t = std::max<int64_t>(0, pt.tUs);
      s.c.lat = pt.lat;
      s.c.lon = pt.lon;
      s.c.recipe = pt.recipe;
      s.c.simulated = pt.ping.simulated;
      s.log = j["log"].str();
      s.file = pt.ping.file;
      s.channel = pt.ping.channel;
      s.chan = pt.ping.chan;
      s.tLogUs = pt.ping.tLogUs;
      s.slantM = pt.slantM;
      s.altitudeM = pt.altitudeM;
      s.logPosition = pt.logPosition;
      s.mosaic = pt.productId;
      s.pointLat = pt.lat;
      s.pointLon = pt.lon;
    }
    if (!std::isfinite(s.pointLat) || !std::isfinite(s.pointLon)) s.pointLat = s.c.lat, s.pointLon = s.c.lon;
    // sommets placés au sol par le même calcul que le point du contact ; centre, longueur et largeur du contour
    bathycore::sonar::OutlineFootprint fp;
    bool hasFp = false;
    if (outlineSent) {
      s.outlineImg = outlineImg;
      s.c.outline.clear();
      for (const auto& v : outlineImg) {
        service::EchoContactPoint q;
        std::string code;
        if (!echo->contactPoint(old ? set->name : session, s.log, s.channel, static_cast<int64_t>(v[0]), v[1], q, code, err)) {
          sendError(c, code, err, req);
          return true;
        }
        s.c.outline.push_back({{q.lat, q.lon}});
      }
    }
    if (!s.c.outline.empty()) hasFp = bathycore::sonar::FootprintOfOutline(s.c.outline, fp);
    if (hasFp) {
      s.c.lat = fp.lat;
      s.c.lon = fp.lon;
    } else {
      s.c.outline.clear();
      s.outlineImg.clear();
      s.c.lat = s.pointLat;
      s.c.lon = s.pointLon;
    }
    // ombre : les deux traits ou aucun, du même bord que le contact
    const bool shadow = std::isfinite(s.shadowStartM) && std::isfinite(s.shadowEndM);
    if (!shadow) s.shadowStartM = s.shadowEndM = std::numeric_limits<double>::quiet_NaN();
    if (shadow && std::fabs(s.shadowStartM) > std::fabs(s.shadowEndM)) std::swap(s.shadowStartM, s.shadowEndM);
    if (shadow && s.slantM * s.shadowStartM < 0) {
      sendError(c, "invalid", Tr("ombre de l'autre bord que le contact"), req);
      return true;
    }
    s.c.heightM = shadow ? bathycore::sonar::ShadowHeight(s.altitudeM, s.shadowStartM, s.shadowEndM)
                         : std::numeric_limits<double>::quiet_NaN();
    if (!save) {
      const double h = std::isfinite(s.altitudeM) ? s.altitudeM : 0.0;
      w.key("t_us").value(s.c.t).key("t_log_us").value(s.tLogUs).key("lat").value(s.c.lat).key("lon").value(s.c.lon);
      w.key("slant_m").value(s.slantM);
      w.key("ground_m").value(std::sqrt(std::max(0.0, s.slantM * s.slantM - h * h)));
      w.key("altitude_m").value(s.altitudeM).key("height_m").value(s.c.heightM);
      w.key("shadow_m").value(shadow ? std::fabs(s.shadowEndM - s.shadowStartM) : std::numeric_limits<double>::quiet_NaN());
      w.key("log_position").value(s.logPosition).key("simulated").value(s.c.simulated);
      w.key("upper_m").value(pt.ping.upperM).key("lower_m").value(pt.ping.lowerM);
      if (hasFp) {  // contour : centre (lat, lon ci-dessus), dimensions du plus petit rectangle, surface, cap
        w.key("outline").beginObject().key("length_m").value(fp.lengthM).key("width_m").value(fp.widthM);
        w.key("heading_deg").value(fp.headingRad * 180 / M_PI).key("area_m2").value(fp.areaM2).endObject();
      }
      w.endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    s.c.kind = j["kind"].str();
    s.c.label = cleanText(j["label"].str(), false);
    s.c.note = cleanText(j["note"].str(), true);
    if ((s.c.kind != "wreck" && s.c.kind != "rock" && s.c.kind != "structure" && s.c.kind != "other") ||
        !optNumber(j["length_m"], s.c.lengthM) || !optNumber(j["width_m"], s.c.widthM) ||
        (std::isfinite(s.c.lengthM) && !(s.c.lengthM > 0 && s.c.lengthM <= 1000)) ||
        (std::isfinite(s.c.widthM) && !(s.c.widthM > 0 && s.c.widthM <= 1000))) {
      sendError(c, "invalid", Tr("demande de contact invalide"), req);
      return true;
    }
    if (s.c.label.size() > bathycore::c2::kMaxLabelBytes || s.c.note.size() > bathycore::c2::kMaxNoteBytes - 200) {
      sendError(c, "invalid", Tr("nom ou note trop long"), req);
      return true;
    }
    size_t filled = 0;
    if (s.thumb.empty()) cutThumb(s.mosaic, dir, sid, s.c.lat, s.c.lon, s.thumb, s.c.thumbBox, filled);
    if (!contacts.put(dir, sid, s, err)) {
      sendError(c, "failed", err, req);
      return true;
    }
    if (!old && s.log.rfind(service::kLiveLogPrefix, 0) == 0) {
      std::lock_guard<std::mutex> lk(thumbM);
      growing[s.c.id] = {dir, filled, MonoNs() + 60000000000LL};
    }
    const std::string label = s.c.label;
    const bool isNew = old == nullptr;
    log("info", [label, isNew] {
      return std::string(Format(isNew ? Tr("contact ajouté : {0}") : Tr("contact modifié : {0}"), {label}));
    });
    w.key("contact");
    set = contacts.find(dir);
    writeContact(w, *set, s);
    w.endObject();
    svc.sendTo(c, w.str());
    contactsChanged();
    return true;
  }

  // Demandes d'accès Signal K (A-VALIDER Q45 c) : état par connexion, un fil par demande en cours
  struct SkAccess {
    std::string state;   // « pending », « granted », « denied », « failed »
    std::string detail;  // pourquoi (failed), français traduit
    bool running = false;
  };
  std::mutex skM;
  std::map<std::string, SkAccess> skAccess;
  std::vector<std::thread> skThreads;

  // ---------------------------------------------------------------- messages
  // `make` rend le texte dans la langue courante : appelé une fois par langue (A-VALIDER Q45 b) ; console dans la
  // langue du service
  void log(const char* level, const std::function<std::string()>& make) {
    LogLine l;
    l.t = NowUtcUs();
    l.level = level;
    for (Language g : AllLanguages()) {
      ScopedLanguage sl(g);
      l.text[static_cast<int>(g)] = io::Render(make());
    }
    {
      std::lock_guard<std::mutex> lk(logM);
      logs.push_back(l);
      while (logs.size() > kLogLines) logs.pop_front();
    }
    if (o.print) o.print(LocalClock() + "  " + l.text[static_cast<int>(ServiceLanguage())]);
    if (svc.running()) {
      std::string text[3];
      for (Language g : AllLanguages()) {
        JsonWriter w;
        w.beginObject().key("type").value("log").key("proto").value(kProto);
        w.key("t").value(l.t).key("level").value(l.level).key("text").value(l.text[static_cast<int>(g)]).endObject();
        text[static_cast<int>(g)] = w.str();
      }
      for (uint64_t c : svc.subscribers("state")) svc.sendTo(c, text[static_cast<int>(langOf(c))]);
    }
  }

  static void begin(JsonWriter& w, const char* type, int64_t req) {
    w.beginObject().key("type").value(type).key("proto").value(kProto);
    if (req >= 0) w.key("req").value(req);
  }

  void sendError(uint64_t c, const std::string& code, const std::string& text, int64_t req,
                 const std::vector<std::string>& errors = {}, const std::string& reason = std::string()) {
    JsonWriter w;
    w.beginObject().key("type").value("error").key("proto").value(c2::kProto).key("code").value(code);
    w.key("message").value(io::Render(text));
    if (req >= 0) w.key("req").value(req);
    if (!reason.empty()) w.key("reason").value(reason);
    if (!errors.empty()) {
      w.key("errors").beginArray();
      for (const auto& e : errors) w.value(io::Render(e));
      w.endArray();
    }
    w.endObject();
    svc.sendTo(c, w.str());
  }

  // ---------------------------------------------------------------- état
  std::string stateText(bool withLog, int64_t req) {
    AppConfig c;
    std::string sdir;
    bool netPending = false;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      c = cfg;
      sdir = sessionDir;
      netPending = networkPending;
    }
    JsonWriter w;
    begin(w, "state", req);
    w.key("hb_version").value(o.hbVersion).key("host").value(installId).key("language").value(c.language);
    const bool rec = svc.recording();
    w.key("recording").value(rec).key("session").value(svc.session());
    w.key("session_start").value(svc.sessionStartUs()).key("simulated").value(svc.simulated());
    w.key("now").value(NowUtcUs());  // heure du service : durée juste même si l'horloge de l'appareil est fausse
    w.key("network_next_launch").value(netPending);
    w.key("socketcan").value(io::SocketCanAvailable());  // type « SocketCAN » proposé par la page (Linux, Q43 c)
    w.key("error").value(io::Render(svc.error()));
    // brut : fichiers fermés, octets du dossier de la session, place libre
    uint64_t bytes = 0;
    int64_t freeBytes = -1;
    if (!sdir.empty()) {
      std::error_code ec;
      try {
        for (const auto& e : fs::directory_iterator(util::U8Path(sdir), ec))
          if (e.is_regular_file(ec)) bytes += static_cast<uint64_t>(e.file_size(ec));
        const fs::space_info si = fs::space(util::U8Path(sdir), ec);
        if (!ec) freeBytes = static_cast<int64_t>(si.available);
      } catch (...) {
      }
    }
    w.key("raw").beginObject().key("files_closed").value(static_cast<uint64_t>(svc.rawFiles().size()));
    w.key("bytes").value(bytes).key("free_bytes").value(freeBytes).endObject();
    const std::vector<io::ConnectionStatus> conns = svc.connections();
    w.key("sources").beginArray();
    for (const auto& s : conns) {
      w.beginObject().key("name").value(s.name);
      for (const auto& cc : c.connections)
        if (cc.name == s.name) w.key("transport").value(io::TransportText(cc));
      w.key("state").value(StateText(s.state)).key("open").value(s.open);
      w.key("reason").value(s.reason.empty() ? std::string() : std::string(Tr(s.reason.c_str())));
      w.key("detail").value(io::Render(s.detail));
      w.key("sentences").value(s.sentences).key("bytes").value(s.bytes).key("bad_checksum").value(s.badChecksum);
      w.key("discarded_bytes").value(s.discardedBytes).key("cut").value(s.cutSentences);
      w.key("losses").value(s.losses).key("gnss_marks").value(s.gnssMarks);
      // T09b (A-VALIDER Q36) : format reçu ; NMEA 2000 : compteurs et appareils vus, jamais renvoyé à OpenCPN
      io::ConnectionFormat fmt = io::ConnectionFormat::Nmea0183;
      if (s.format == io::FormatName(io::ConnectionFormat::SignalK)) fmt = io::ConnectionFormat::SignalK;
      else if (s.format == io::FormatName(io::ConnectionFormat::SocketCan)) fmt = io::ConnectionFormat::SocketCan;
      else io::ParseFormatName(s.format, fmt);
      w.key("format").value(s.format).key("forwarded").value(io::IsNmea0183(fmt));
      if (fmt == io::ConnectionFormat::Nmea0183) {  // émetteurs vus (A-VALIDER Q42 c bis 3 : case « Ignorer »)
        w.key("emitters").beginArray();
        for (const auto& kv : s.emitters) {
          w.beginObject().key("emitter").value(kv.first).key("sentences").beginArray();
          for (const auto& p : kv.second)
            w.beginObject().key("sentence").value(p.first).key("count").value(p.second).endObject();
          w.endArray().endObject();
        }
        w.endArray();
      }
      if (fmt == io::ConnectionFormat::SignalK) {  // T12 (A-VALIDER Q42) : serveur, sources vues et leurs chemins
        w.key("signalk").beginObject().key("server").value(s.skServer).key("unreadable").value(s.skUnreadable);
        w.key("sources").beginArray();
        for (const auto& kv : s.skSources) {
          w.beginObject().key("source").value(kv.first).key("origin").value(kv.second.origin).key("paths");
          w.beginArray();
          for (const auto& p : kv.second.paths)
            w.beginObject().key("path").value(p.first).key("count").value(p.second).endObject();
          w.endArray().endObject();
        }
        w.endArray().endObject();
      }
      if (s.ping) {  // T19c : sonar au protocole Ping (découpage, messages, pings)
        const auto& f = s.pingStats.framer;
        const auto& d = s.pingStats.decoder;
        w.key("ping").beginObject().key("frames").value(f.frames).key("bad_checksum").value(f.badChecksum);
        w.key("bad_length").value(f.badLength).key("lost_bytes").value(f.lostBytes).key("resyncs").value(f.resyncs);
        w.key("cut").value(f.cutFrames).key("unknown").value(d.unknown).key("unreadable").value(d.unreadable);
        w.key("echo_pings").value(d.echoPings).key("echo_no_bottom").value(d.echoNoBottom);
        w.key("side_pings").value(d.sidePings).key("side_incomplete").value(d.sideIncomplete);
        w.key("simulated").value(d.simulated).key("text").value(d.text).key("device");
        if (d.hasDeviceInfo) {
          w.beginObject().key("type").value(static_cast<int>(d.deviceInfo.deviceType));
          w.key("revision").value(static_cast<int>(d.deviceInfo.revision)).key("firmware").value(
              std::to_string(d.deviceInfo.major) + "." + std::to_string(d.deviceInfo.minor) + "." +
              std::to_string(d.deviceInfo.patch));
          w.endObject();
        } else {
          w.null();
        }
        w.key("protocol");
        if (d.hasProtocolVersion)
          w.value(std::to_string(d.protocolVersion.major) + "." + std::to_string(d.protocolVersion.minor) + "." +
                  std::to_string(d.protocolVersion.patch));
        else w.null();
        w.key("last_distance_m");
        if (d.echoPings && !std::isnan(d.lastDistanceM)) w.value(d.lastDistanceM);
        else w.null();
        w.key("last_confidence").value(d.lastConfidence).key("last_range_m").value(d.lastRangeM);
        w.key("last_side_samples").value(d.lastSideSamples).key("messages").beginArray();
        for (const auto& kv : d.byId) {
          const char* name = bathycore::sonar::PingMessageName(kv.first);
          w.beginObject().key("id").value(static_cast<int>(kv.first)).key("name");
          if (name) w.value(name);
          else w.null();
          w.key("count").value(kv.second).endObject();
        }
        w.endArray().endObject();
      }
      if (io::IsN2k(fmt)) {
        w.key("n2k").beginObject().key("messages").value(s.n2kMessages).key("incomplete").value(s.n2kIncomplete);
        w.key("unreadable").value(s.n2kUnreadable).key("devices").beginArray();
        for (const auto& d : s.devices) {
          w.beginObject().key("address").value(d.first).key("model").value(d.second.model);
          w.key("simulated").value(d.second.simulated).key("moved_from");
          if (d.second.movedFrom >= 0) w.value(d.second.movedFrom);
          else w.null();
          w.key("pgns").beginArray();
          for (const auto& p : d.second.pgns)
            w.beginObject().key("pgn").value(static_cast<uint64_t>(p.first)).key("count").value(p.second).endObject();
          w.endArray().endObject();
        }
        w.endArray().endObject();
      }
      w.endObject();
    }
    w.endArray();
    const io::ForwardStatus f = svc.forwardStatus();
    w.key("forward").beginObject().key("enabled").value(f.enabled).key("destination").value(f.destination);
    w.key("open").value(f.open).key("sent").value(f.sent).key("filtered").value(f.filtered);
    w.key("bad_checksum").value(f.badChecksum).key("dropped").value(f.dropped).key("send_errors").value(f.sendErrors);
    w.key("last_error").value(f.lastError).endObject();
    const service::ServiceStats st = svc.stats();
    const process::RecipeCounters rc = svc.recipeCounters();
    w.key("live").beginObject().key("clients").value(st.clients).key("soundings").value(rc.produced);
    w.key("batches").value(st.batches).key("streams").beginArray();
    for (const auto& s : svc.streams()) {
      w.beginObject().key("id").value(s.id).key("sensor").value(s.sensor).key("rate_hz").value(s.rateHz);
      w.key("simulated").value(s.simulated).key("order_refused").value(s.orderRefused).endObject();
    }
    w.endArray();
    // sources des corrections navire (T08, A-VALIDER Q34 f) : null = aucune
    const process::RecipeNav nv = svc.recipeNav();
    const auto navSrc = [&](const char* k, const process::RecipeNavSource& x) {
      w.key(k);
      if (!x.known) {
        w.null();
        return;
      }
      const std::string name =
          x.source >= 0 && x.source < static_cast<int>(conns.size()) ? conns[static_cast<size_t>(x.source)].name : "";
      w.beginObject().key("connection").value(name).key("sentence").value(x.sentence);
      w.key("variant").value(x.variant).key("rate_hz").value(x.rateHz).key("address");
      if (x.address >= 0) w.value(x.address);  // NMEA 2000 : adresse de l'appareil (T09b)
      else w.null();
      w.endObject();
    };
    w.key("nav").beginObject();
    navSrc("heading", nv.heading);
    navSrc("attitude", nv.attitude);
    navSrc("heave", nv.heave);
    w.key("pashr_variant_missing").value(nv.pashrVariantMissing).endObject();
    // horloge de la recette, latences appliquées, écarts entre chemins (T10b, A-VALIDER Q37 b, c, e)
    const process::RecipeClock ck = svc.recipeClock();
    const std::vector<process::RecipeSource> rs = svc.recipeSources();
    w.key("clock").beginObject().key("reference").value(ck.gnss ? "gnss" : "system").key("connection");
    if (ck.gnss && ck.source >= 0 && ck.source < static_cast<int>(rs.size()))
      w.value(rs[static_cast<size_t>(ck.source)].name);
    else
      w.null();
    w.key("device").value(ck.gnss ? ck.device : std::string()).key("sentence").value(ck.gnss ? ck.sentence : "");
    w.key("pc_minus_gnss_s");
    if (ck.gnss) w.value(double(ck.pcMinusGnssNs) * 1e-9);
    else w.null();
    w.key("last_mark_age_s");
    if (ck.gnss && ck.lastMarkAgeNs >= 0) w.value(double(ck.lastMarkAgeNs) * 1e-9);
    else w.null();
    w.key("marks").value(ck.marks).key("rejected").value(ck.rejected).key("system_time").value(rc.systemTime);
    w.key("jumps").beginArray();
    for (const auto& j : ck.jumps)
      w.beginObject().key("utc_us").value(j.utcNs / 1000).key("step_s").value(double(j.stepNs) * 1e-9)
          .key("source_changed").value(j.sourceChanged).endObject();
    w.endArray().endObject();
    const process::RecipeOptions ro = svc.recipeOptions();
    // GNSS (T11, A-VALIDER Q39 f) : récepteur suivi, fix, estime en cours, positions écartées ; null sans position
    const process::RecipeGnss gs = svc.recipeGnss();
    const process::RecipeGnssSummary gsum = svc.recipeGnssSummary();
    w.key("gnss");
    if (!gs.known) {
      w.null();
    } else {
      const bool inConns = gs.source >= 0 && gs.source < static_cast<int>(conns.size());
      std::string model;  // NMEA 2000 : modèle de l'appareil (PGN 126996), vide sinon
      if (inConns) {
        const auto& c = conns[static_cast<size_t>(gs.source)];
        for (const auto& d : c.devices)
          if (std::to_string(d.first) == gs.talker) model = d.second.model;
      }
      w.beginObject().key("receiver").value(gs.receiver).key("connection")
          .value(inConns ? conns[static_cast<size_t>(gs.source)].name : std::string());
      w.key("device").value(gs.talker).key("model").value(model).key("sentence").value(gs.sentence);
      w.key("fix").value(gs.fix).key("valid").value(gs.valid).key("satellites");
      if (gs.satsUsed >= 0) w.value(gs.satsUsed);
      else w.null();
      w.key("hdop");
      if (gs.hdop >= 0) w.value(gs.hdop);
      else w.null();
      w.key("receivers").value(gs.receivers).key("dr");
      if (gs.drSinceUs < 0) {
        w.null();
      } else {
        w.beginObject().key("by").value(gs.hbDr ? "hydrobridge" : "receiver").key("since").value(gs.drSinceUs);
        w.key("age_s").value(double(std::max<int64_t>(0, gs.drAgeNs)) * 1e-9);
        if (gs.hbDr) w.key("cog_deg").value(gs.drCogDeg).key("speed_ms").value(gs.drSpeedMs);
        w.endObject();
      }
      w.key("dr_max_s").value(double(ro.drMaxNs) * 1e-9);
      w.key("discarded").beginObject().key("jumps").value(gsum.jumps).key("frozen").value(gsum.frozen).endObject();
      w.key("switches").value(static_cast<uint64_t>(gsum.switches.size())).endObject();
    }
    w.key("latency_s").beginObject().key("sounders").beginObject();
    for (const auto& kv : ro.sounderLatencyNs) w.key(kv.first).value(double(kv.second) * 1e-9);
    w.endObject().key("connections").beginObject();
    for (const auto& kv : ro.connectionLatencyNs) w.key(kv.first).value(double(kv.second) * 1e-9);
    w.endObject().endObject();
    w.key("path_offsets").beginArray();
    for (const auto& po : svc.pathOffsets())
      w.beginObject().key("ahead").value(po.ahead).key("behind").value(po.behind)
          .key("offset_s").value(double(po.offsetNs) * 1e-9).key("at").value(po.atUtcNs / 1000)
          .key("points").value(po.points).key("residual_m").value(po.residualM).key("signal_m").value(po.signalM)
          .endObject();
    w.endArray();
    const auto jf = svc.journalFiles();
    w.key("journal").value(jf.empty() ? std::string() : util::U8Path(jf.back()).filename().u8string());
    w.endObject();
    {  // demandes d'accès Signal K (A-VALIDER Q45 c), jamais le jeton
      std::lock_guard<std::mutex> lk(skM);
      w.key("signalk_access").beginArray();
      for (const auto& kv : skAccess)
        w.beginObject().key("connection").value(kv.first).key("state").value(kv.second.state)
            .key("detail").value(io::Render(kv.second.detail)).endObject();
      w.endArray();
    }
    if (withLog) {
      std::lock_guard<std::mutex> lk(logM);
      w.key("log").beginArray();
      for (const auto& l : logs)
        w.beginObject().key("t").value(l.t).key("level").value(l.level).key("text")
            .value(l.text[static_cast<int>(CurrentLanguage())]).endObject();
      w.endArray();
    }
    w.endObject();
    return w.str();
  }

  std::string configText(bool withDataDir, int64_t req) {
    AppConfig c;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      c = cfg;
    }
    JsonWriter w;
    begin(w, "config", req);
    w.key("config");
    std::string out = w.str() + ConfigToJson(c, false, withDataDir) + "}";
    return out;
  }

  // ---------------------------------------------------------------- enregistrement
  service::ServiceOptions recordingOptions(const AppConfig& c, const std::string& dir, const std::string& session) {
    service::ServiceOptions so;
    so.raw.dir = dir;
    so.raw.sessionId = session;
    so.raw.hbVersion = o.hbVersion;
    so.raw.simulated = c.simulation;
    so.raw.hostId = installId;
    so.raw.registryJson = ConfigToJson(c, false, false, false);  // ni dossier (nom d'utilisateur) ni langue
    so.raw.maxFileDurationNs = static_cast<int64_t>(c.fileMinutes * 60e9);
    so.raw.maxFileBytes = static_cast<uint64_t>(c.fileMb * 1e6);
    so.raw.chunkIntervalNs = static_cast<int64_t>(c.chunkS * 1e9);
    so.raw.clockIntervalNs = static_cast<int64_t>(c.clockS * 1e9);
    so.connections = c.connections;
    so.forward = c.forward;
    so.recipe = RecipeFromConfig(c);
    so.batchNs = static_cast<int64_t>(c.batchS * 1e9);
    return so;
  }

  // cmdM tenu
  bool startRec(std::string& err) {
    if (svc.recording()) return true;
    AppConfig c;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      c = cfg;
    }
    if (!MakeDirs(c.dataDir, err)) {
      log("error", [&] { return std::string(Format(Tr("enregistrement impossible : {0}"), {err})); });
      return false;
    }
    const std::string session = util::Uuid::Random().str();
    const std::string dir = JoinPath(c.dataDir, SessionDirName(NowUtcUs(), session));
    if (!MakeDirs(dir, err)) {
      log("error", [&] { return std::string(Format(Tr("enregistrement impossible : {0}"), {err})); });
      return false;
    }
    const service::ServiceOptions so = recordingOptions(c, dir, session);
    if (!svc.startRecording(&so)) {
      err = svc.error();
      std::error_code ec;
      try {
        fs::remove(util::U8Path(dir), ec);  // dossier vide seulement
      } catch (...) {
      }
      log("error", [&] { return std::string(Format(Tr("enregistrement impossible : {0}"), {err})); });
      return false;
    }
    {
      std::lock_guard<std::mutex> lk(cfgM);
      sessionDir = dir;
    }
    log("info", [&] { return std::string(Format(Tr("enregistrement commencé : session {0}, dossier {1}"), {session, dir})); });
    return true;
  }

  // cmdM tenu
  bool stopRec(std::string& err) {
    if (!svc.recording()) return true;
    const std::string session = svc.session();
    const bool ok = svc.stopRecording();
    if (!ok) {
      err = svc.error();
      log("error", [&] { return std::string(Format(Tr("fin d'enregistrement : {0}"), {err})); });
    }
    log("info", [&] { return std::string(Format(Tr("enregistrement arrêté : session {0}"), {session})); });
    return ok;
  }

  // ---------------------------------------------------------------- commandes (fils de CivetWeb)
  bool authorized(uint64_t c, const bathycore::net::WsPeer& peer) {
    if (!OriginAllowed(peer.origin, peer.host)) return false;
    if (o.localTrusted && (peer.ip == "127.0.0.1" || peer.ip == "::1")) return true;
    std::string dev;
    {
      std::lock_guard<std::mutex> lk(authM);
      auto it = auth.find(c);
      if (it == auth.end()) return false;
      dev = it->second;
    }
    for (const auto& d : pairing.devices())
      if (d.id == dev) return true;
    return false;  // appareil révoqué entre-temps
  }

  void onCommand(uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j) {
    const int64_t req = j["req"].integer(-1);
    if (type == "set_language") {  // langue de la page de cet appareil (A-VALIDER Q45 b), sans appairage
      Language l;
      if (!ParseLanguage(j["language"].str(), l)) {
        ScopedLanguage sl(langOf(c));
        sendError(c, "invalid", Format(Tr("langue inconnue : {0}"), {j["language"].str()}), req);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(authM);
        clientLang[c] = l;
      }
      ScopedLanguage sl(l);
      JsonWriter w;
      begin(w, "set_language_ok", req);
      w.key("language").value(LanguageCode(l)).endObject();
      svc.sendTo(c, w.str());
      svc.sendTo(c, stateText(true, -1));  // état et journal dans la nouvelle langue
      return;
    }
    ScopedLanguage sl(langOf(c));  // réponses et erreurs dans la langue de l'appareil
    if (type == "get_state") {
      svc.sendTo(c, stateText(true, req));
      return;
    }
    if (type == "get_config") {
      svc.sendTo(c, configText(authorized(c, peer), req));
      return;
    }
    if (echoCommand(c, type, j, req) || contactCommand(c, peer, type, j, req) || mapCommand(c, peer, type, j, req) ||
        seabedCommand(c, peer, type, j, req) ||
        exportCommand(c, peer, type, j, req))
      return;
    if (type == "whoami") {
      const bool ok = authorized(c, peer);
      const bool local = ok && o.localTrusted && (peer.ip == "127.0.0.1" || peer.ip == "::1");
      std::string dev, name;
      {
        std::lock_guard<std::mutex> lk(authM);
        auto it = auth.find(c);
        if (it != auth.end()) dev = it->second;
      }
      for (const auto& d : pairing.devices())
        if (d.id == dev) name = d.name;
      JsonWriter w;
      begin(w, "whoami", req);
      w.key("authorized").value(ok).key("local").value(local).key("device").value(ok ? dev : std::string());
      w.key("name").value(ok ? name : std::string()).endObject();
      svc.sendTo(c, w.str());
      return;
    }
    if (type == "pair") {
      if (!OriginAllowed(peer.origin, peer.host)) {
        sendError(c, "refused", Tr("commande refusée : page d'un autre site"), req);
        return;
      }
      PairedDevice dev;
      std::string token, err;
      const Pairing::Result r = pairing.pair(j["code"].str(), j["name"].str(), MonoNs(), dev, token, err);
      if (r == Pairing::Result::Blocked) {
        sendError(c, "busy",
                  Format(Tr("trop de codes faux : nouvel essai dans {0} s"),
                         {std::to_string(pairing.blockedSeconds(MonoNs()))}),
                  req);
        return;
      }
      if (r == Pairing::Result::Wrong) {
        if (!err.empty()) {
          sendError(c, "failed", err, req);
          return;
        }
        log("warning", [&] { return std::string(Format(Tr("code d'appairage faux (depuis {0})"), {peer.ip})); });
        sendError(c, "refused", Tr("code d'appairage faux"), req);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(authM);
        auth[c] = dev.id;
      }
      log("info", [&] { return std::string(Format(Tr("appareil appairé : {0}"), {dev.name})); });
      JsonWriter w;
      begin(w, "paired", req);
      w.key("device").value(dev.id).key("name").value(dev.name).key("token").value(token).endObject();
      svc.sendTo(c, w.str());
      return;
    }
    if (type == "auth") {
      PairedDevice dev;
      if (!OriginAllowed(peer.origin, peer.host) || !pairing.check(j["token"].str(), &dev)) {
        sendError(c, "refused", Tr("appareil non appairé"), req);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(authM);
        auth[c] = dev.id;
      }
      JsonWriter w;
      begin(w, "auth_ok", req);
      w.key("device").value(dev.id).key("name").value(dev.name).endObject();
      svc.sendTo(c, w.str());
      return;
    }
    static const char* kGuarded[] = {"set_config", "record_start", "record_stop", "devices",
                                     "unpair",     "new_code",     "signalk_access"};
    if (std::find(std::begin(kGuarded), std::end(kGuarded), type) == std::end(kGuarded)) {
      sendError(c, "invalid", Format(Tr("type de message inconnu : {0}"), {type}), req);
      return;
    }
    if (!authorized(c, peer)) {
      sendError(c, "refused", Tr("commande refusée : appareil non appairé (code d'appairage demandé)"), req);
      return;
    }
    std::lock_guard<std::mutex> cmd(cmdM);
    if (type == "record_start" || type == "record_stop") {
      std::string err;
      const bool ok = type == "record_start" ? startRec(err) : stopRec(err);
      if (!ok) {
        sendError(c, "failed", err, req);
        return;
      }
      JsonWriter w;
      begin(w, "record_ok", req);
      w.key("recording").value(svc.recording()).key("session").value(svc.session()).endObject();
      svc.sendTo(c, w.str());
      publishState();
      return;
    }
    if (type == "set_config") {
      setConfig(c, j["config"], req);
      return;
    }
    if (type == "signalk_access") {
      requestSkAccess(c, j["connection"].str(), req);
      return;
    }
    if (type == "devices") {
      std::string self;
      {
        std::lock_guard<std::mutex> lk(authM);
        auto it = auth.find(c);
        if (it != auth.end()) self = it->second;
      }
      JsonWriter w;
      begin(w, "devices", req);
      w.key("self").value(self).key("devices").beginArray();
      for (const auto& d : pairing.devices())
        w.beginObject().key("id").value(d.id).key("name").value(d.name).key("added").value(d.addedUs).endObject();
      w.endArray().endObject();
      svc.sendTo(c, w.str());
      return;
    }
    if (type == "unpair") {
      const std::string id = j["device"].str();
      std::string name, err;
      for (const auto& d : pairing.devices())
        if (d.id == id) name = d.name;
      if (!pairing.unpair(id, err)) {
        sendError(c, "invalid", err, req);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(authM);
        std::lock_guard<std::mutex> lk2(mapM);
        for (auto it = auth.begin(); it != auth.end();) {
          if (it->second == id) readyPages.erase(it->first);
          it = it->second == id ? auth.erase(it) : std::next(it);
        }
      }
      log("info", [&] { return std::string(Format(Tr("appareil révoqué : {0}"), {name})); });
      JsonWriter w;
      begin(w, "unpair_ok", req);
      w.key("device").value(id).endObject();
      svc.sendTo(c, w.str());
      return;
    }
    if (type == "new_code") {
      std::string err;
      if (!pairing.newCode(err)) {
        sendError(c, "failed", err, req);
        return;
      }
      log("info", [&] { return std::string(Format(Tr("nouveau code d'appairage : {0}"), {pairing.code()})); });
      JsonWriter w;
      begin(w, "new_code_ok", req);
      w.key("code").value(pairing.code()).endObject();
      svc.sendTo(c, w.str());
    }
  }

  // cmdM tenu
  void setConfig(uint64_t c, const Json& jc, int64_t req) {
    AppConfig cur;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      cur = cfg;
    }
    std::vector<std::string> errors;
    AppConfig next;
    if (!jc.isObject()) errors.push_back(Format(Tr("{0} : objet attendu"), {"config"}));
    else ConfigFromJson(jc, cur, next, errors);
    if (!errors.empty()) {
      sendError(c, "invalid", Tr("réglages refusés"), req, errors);
      return;
    }
    std::string err;
    if (!util::WriteFileReplace(configPath, ConfigToJson(next, true, true, true, true, true), err)) {
      sendError(c, "failed", Format(Tr("écriture impossible de {0} : {1}"), {configPath, err}), req);
      return;
    }
    const bool netChanged = next.netAddress != cur.netAddress || next.netPort != cur.netPort;
    const bool recChanged = RecordingKey(next) != RecordingKey(cur);
    {
      std::lock_guard<std::mutex> lk(cfgM);
      cfg = next;
      if (netChanged) networkPending = true;
    }
    Language l;
    if (ParseLanguage(next.language, l)) SetLanguage(l);
    log("info", [&] { return std::string(Tr("réglages enregistrés")); });
    if (netChanged) log("info", [&] { return std::string(Tr("adresse ou port de la page : changement appliqué au prochain lancement")); });
    bool restarted = false, ok = true;
    if (recChanged && svc.recording()) {  // Q23 : nouvelle session avec les nouveaux réglages
      log("info", [&] { return std::string(Tr("réglages changés pendant l'enregistrement : nouvelle session")); });
      std::string e;
      stopRec(e);
      ok = startRec(err);
      restarted = true;
    }
    JsonWriter w;
    begin(w, "config_ok", req);
    w.key("restarted").value(restarted).key("recording").value(svc.recording());
    w.key("network_next_launch").value(netChanged).endObject();
    svc.sendTo(c, w.str());
    if (!ok) sendError(c, "failed", Format(Tr("enregistrement impossible : {0}"), {err}), req);
    svc.publish("config", configText(false, -1));
    publishState();
  }

  // État dans la langue de chaque appareil (A-VALIDER Q45 b) : un texte par langue présente
  void publishState() {
    std::map<int, std::string> byLang;
    for (uint64_t c : svc.subscribers("state")) {
      const Language l = langOf(c);
      auto it = byLang.find(static_cast<int>(l));
      if (it == byLang.end()) {
        ScopedLanguage sl(l);
        it = byLang.emplace(static_cast<int>(l), stateText(false, -1)).first;
      }
      svc.sendTo(c, it->second);
    }
  }

  // ---------------------------------------------------------------- accès Signal K (A-VALIDER Q45 c)
  // Demande d'accès « lecture seule » au serveur de la connexion `name` (enregistrée) ; le fil attend l'approbation
  // de l'administrateur du serveur, puis écrit le jeton dans hydrobridge.json et le donne à la connexion.
  // cmdM tenu
  void requestSkAccess(uint64_t c, const std::string& name, int64_t req) {
    io::ConnectionConfig cc;
    bool found = false;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      for (const auto& x : cfg.connections)
        if (x.name == name && x.kind == io::ConnectionKind::SignalK) {
          cc = x;
          found = true;
        }
    }
    if (!found) {
      sendError(c, "invalid", Format(Tr("connexion Signal K inconnue : {0}"), {name}), req);
      return;
    }
    {
      std::lock_guard<std::mutex> lk(skM);
      if (skWait(0)) return;  // arrêt en cours : stop() a déjà pris les fils à attendre, plus aucun n'est lancé
      SkAccess& a = skAccess[name];
      if (!a.running) {
        a = SkAccess();
        a.state = "pending";
        a.running = true;
        skThreads.emplace_back([this, cc] { skAccessThread(cc); });
      }
    }
    JsonWriter w;
    begin(w, "signalk_access_ok", req);
    w.key("connection").value(name).endObject();
    svc.sendTo(c, w.str());
    publishState();
  }

  void skAccessDone(const std::string& name, const char* state, const std::string& detail) {
    {
      std::lock_guard<std::mutex> lk(skM);
      SkAccess& a = skAccess[name];
      a.state = state;
      a.detail = detail;
      a.running = false;
    }
    if (std::string(state) == "granted") log("info", [&] { return std::string(Format(Tr("accès Signal K accordé : connexion « {0} »"), {name})); });
    else if (std::string(state) == "denied") log("warning", [&] { return std::string(Format(Tr("accès Signal K refusé : connexion « {0} »"), {name})); });
    else log("warning", [&] { return std::string(Format(Tr("demande d'accès Signal K (connexion « {0} ») : {1}"), {name, detail})); });
    publishState();
  }

  // attente interruptible par l'arrêt ; vrai si l'arrêt est demandé
  bool skWait(int ms) {
    std::unique_lock<std::mutex> lk(tm);
    return tcv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return stopReq; });
  }

  // Réponse du serveur à une demande (création ou suivi) : « COMPLETED » → fin (vrai) ; « PENDING » → `href`
  bool skReply(const io::ConnectionConfig& cc, const Json& r, std::string& href) {
    if (r["state"].str() != "COMPLETED") {
      if (!r["href"].str().empty()) href = r["href"].str();
      return false;
    }
    const long long code = r["statusCode"].integer();
    const Json& ar = r["accessRequest"];
    if (code == 200 && ar["permission"].str() == "APPROVED" && !ar["token"].str().empty()) {
      std::string err;
      if (!storeSkToken(cc, ar["token"].str(), err)) skAccessDone(cc.name, "failed", err);
      else skAccessDone(cc.name, "granted", std::string());
    } else if (code == 200 && ar["permission"].str() == "DENIED") {
      skAccessDone(cc.name, "denied", std::string());
    } else {
      const std::string m = r["message"].str();
      skAccessDone(cc.name, "failed",
                   io::Msg("refusée par le serveur, code {0}{1}",
                          {std::to_string(code), m.empty() ? std::string() : " : " + m}));
    }
    return true;
  }

  void skAccessThread(io::ConnectionConfig cc) {
    constexpr int kTimeoutMs = 5000, kPollMs = 2000;
    constexpr int64_t kWaitNs = 15LL * 60 * 1000000000LL;  // l'administrateur a 15 min pour répondre
    // clientId : identifiant anonyme de l'installation (Q8) ; description : « HydroBridge » (Q45 c)
    JsonWriter b;
    b.beginObject().key("clientId").value("hydrobridge-" + installId).key("description").value("HydroBridge");
    b.key("permissions").value("readonly").endObject();
    int status = 0;
    std::string resp, err, href;
    if (!bathycore::net::HttpFetch(cc.address, cc.port, "POST", "/signalk/v1/access/requests", b.str(),
                                   "application/json", kTimeoutMs, status, resp, err)) {
      skAccessDone(cc.name, "failed", io::Msg("serveur Signal K injoignable : {0}", {io::NetMsg(err)}));
      return;
    }
    if (status == 404) {
      skAccessDone(cc.name, "failed",
                   io::Msg("le serveur n'a pas de sécurité activée (aucun jeton nécessaire), ou n'est pas un serveur Signal K"));
      return;
    }
    Json r;
    std::string e;
    if (!Json::Parse(resp, r, e) || !r.isObject()) {
      skAccessDone(cc.name, "failed", io::Msg("réponse inattendue du serveur Signal K (HTTP {0})",
                                             {std::to_string(status)}));
      return;
    }
    if (status == 403 || (r["state"].str() == "COMPLETED" && r["statusCode"].integer() == 403)) {
      skAccessDone(cc.name, "failed", io::Msg("le serveur refuse les demandes d'accès d'appareils (réglage du serveur)"));
      return;
    }
    if (skReply(cc, r, href)) return;
    if (href.empty() || href[0] != '/') {
      skAccessDone(cc.name, "failed", io::Msg("réponse inattendue du serveur Signal K (HTTP {0})",
                                             {std::to_string(status)}));
      return;
    }
    const int64_t until = MonoNs() + kWaitNs;
    while (MonoNs() < until) {
      if (skWait(kPollMs)) {
        std::lock_guard<std::mutex> lk(skM);
        skAccess[cc.name].running = false;
        return;
      }
      if (!bathycore::net::HttpFetch(cc.address, cc.port, "GET", href, std::string(), std::string(), kTimeoutMs,
                                     status, resp, err))
        continue;  // serveur momentanément injoignable : on attend encore
      if (status != 200 || !Json::Parse(resp, r, e) || !r.isObject()) {
        skAccessDone(cc.name, "failed", io::Msg("demande oubliée par le serveur (redémarré ?) : redemander l'accès"));
        return;
      }
      if (skReply(cc, r, href)) return;
    }
    skAccessDone(cc.name, "failed", io::Msg("pas de réponse de l'administrateur du serveur en 15 min : redemander l'accès"));
  }

  // Jeton accordé : écrit dans hydrobridge.json et donné à la connexion (sans changer de session)
  bool storeSkToken(const io::ConnectionConfig& asked, const std::string& token, std::string& err) {
    std::lock_guard<std::mutex> cmd(cmdM);
    AppConfig next;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      next = cfg;
    }
    bool found = false;
    for (auto& x : next.connections)
      if (x.name == asked.name && x.kind == io::ConnectionKind::SignalK && x.address == asked.address &&
          x.port == asked.port) {
        x.token = token;
        found = true;
      }
    if (!found) {
      err = io::Msg("connexion changée pendant la demande : redemander l'accès");
      return false;
    }
    if (!util::WriteFileReplace(configPath, ConfigToJson(next, true, true, true, true, true), err)) {
      err = io::Msg("écriture impossible de {0} : {1}", {configPath, err});
      return false;
    }
    {
      std::lock_guard<std::mutex> lk(cfgM);
      cfg = next;
    }
    svc.setSignalKToken(asked.name, token);
    svc.publish("config", configText(false, -1));
    return true;
  }

  // ---------------------------------------------------------------- fil d'état
  void tick() {
    int64_t next = MonoNs();
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(tm);
        tcv.wait_for(lk, std::chrono::milliseconds(200), [&] { return stopReq; });
        if (stopReq) return;
      }
      // changements d'état des sources et erreurs du service : messages
      for (const auto& s : svc.connections()) {
        auto it = lastSource.find(s.name);
        const io::SourceState before = it == lastSource.end() ? io::SourceState::Waiting : it->second;
        if (s.state != before) {
          if (s.state == io::SourceState::Active)
            log("info", [&] { return std::string(Format(Tr("source « {0} » active"), {s.name})); });
          else if (s.state == io::SourceState::Lost)
            log("warning", [&] { return std::string(Format(Tr("source « {0} » perdue : {1}"), {s.name, Tr(s.reason.c_str())})); });
        }
        lastSource[s.name] = s.state;
      }
      if (!svc.recording()) lastSource.clear();
      const std::string e = svc.error();
      if (e != lastError && !e.empty()) log("error", [&] { return std::string(e); });
      lastError = e;
      const int64_t now = MonoNs();
      if (now >= next) {
        publishState();
        next = now + o.stateEveryNs;
      }
      if (now >= nextMosaicScan) {
        scanMosaics();
        refreshThumbs();
        syncContacts();
        nextMosaicScan = now + 5000000000LL;
      }
    }
  }

  // Mosaïques calculées par `hydrobridge sonar --mosaique` pour la session du service : servies en tuiles ; sondes
  // des journaux d'écran (`sonar --sondes`) : servies comme flux de la session
  void scanMosaics() {
    const std::string session = svc.session();
    std::string dir;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      dir = sessionDir;
    }
    if (session.empty() || dir.empty()) return;
    std::vector<std::string> notes;
    const bool changed =
        mosaics.scan((bathycore::util::U8Path(dir) / "sonar").u8string(), session, svc.simulated(), &notes);
    for (const auto& n : notes) log("warning", [n] { return n; });
    if (!changed) return;
    if (svc.setProducts(session, mosaics.products()))
      for (const auto& p : mosaics.products())
        log("info", [p] {
          return std::string(Format(p->info.kind == "classes" ? Tr("nature du fond servie à BathyView : {0}, {1} tuiles au niveau {2}")
                                                              : Tr("mosaïque servie à BathyView : {0}, {1} tuiles au niveau {2}"),
                                    {p->tifName, std::to_string(p->info.tiles), std::to_string(p->info.level)}));
        });
    // sondes des journaux d'écran (T14f : `sonar --sondes`)
    if (svc.setSoundingSets(session, mosaics.soundingSets()))
      for (const auto& set : mosaics.soundingSets())
        log("info", [set] {
          return std::string(Format(Tr("sondes d'un journal d'écran servies à BathyView : {0}, {1} sondes"),
                                    {set->file, std::to_string(set->soundings)}));
        });
  }

  // ---------------------------------------------------------------- exports (T19h, A-VALIDER Q71)
  // Fichiers CSB préparés pour un appareil appairé : une requête HTTP ne dit pas qui la fait, le ticket (tiré au
  // hasard, valable deux minutes) si. Au plus quatre à la fois.
  struct CsbTicket {
    std::vector<ExportFile> files;
    int64_t untilNs = 0;
  };
  std::mutex ticketM;
  std::map<std::string, CsbTicket> tickets;

  void dropTickets(size_t keep) {  // ticketM tenu
    const int64_t now = MonoNs();
    for (auto it = tickets.begin(); it != tickets.end();) it = now > it->second.untilNs ? tickets.erase(it) : std::next(it);
    while (tickets.size() > keep)
      tickets.erase(std::min_element(tickets.begin(), tickets.end(), [](const auto& a, const auto& b) {
        return a.second.untilNs < b.second.untilNs;
      }));
  }

  std::map<std::string, std::string> exportSessions() {
    std::string data, cur;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      data = cfg.dataDir;
      cur = sessionDir;
    }
    return ExportSessions(data, cur);
  }

  bool exportCommand(uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j,
                     int64_t req) {
    const bool list = type == "export_list";
    if (!list && type != "csb_settings" && type != "csb_save" && type != "csb_export") return false;
    if (!list && !authorized(c, peer)) {
      sendError(c, "refused", Tr("commande refusée : appareil non appairé (code d'appairage demandé)"), req);
      return true;
    }
    JsonWriter w;
    begin(w, type.c_str(), req);
    if (type == "csb_settings" || type == "csb_save") {
      if (type == "csb_save") {
        std::string err;
        std::vector<std::string> errors;
        if (!saveCsb(j["csb"], errors, err)) {
          sendError(c, errors.empty() ? "failed" : "invalid", errors.empty() ? err : std::string(Tr("réglages refusés")),
                    req, errors);
          return true;
        }
      }
      CsbSettings s;
      {
        std::lock_guard<std::mutex> lk(cfgM);
        s = cfg.csb;
      }
      w.key("csb");
      WriteCsb(w, s);
      w.key("missing").beginArray();
      for (const auto& m : MissingCsb(s)) w.value(m);
      w.endArray().endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    const std::map<std::string, std::string> all = exportSessions();
    std::string session = j["session"].str();
    if (list) {  // session inconnue ou vide : celle du service, sinon la plus récente (noms datés)
      if (!all.count(session)) {
        std::lock_guard<std::mutex> lk(cfgM);
        session = sessionDir.empty() ? std::string() : util::U8Path(sessionDir).filename().u8string();
      }
      if (!all.count(session)) session = all.empty() ? std::string() : all.rbegin()->first;
      w.key("sessions").beginArray();
      for (auto it = all.rbegin(); it != all.rend(); ++it) w.value(it->first);
      w.endArray().key("session").value(session).key("items").beginArray();
      bool sim = false;
      if (!session.empty())
        for (const ExportItem& x : ListExports(all.at(session), sim)) {
          w.beginObject().key("product").value(x.product).key("log").value(x.log);
          w.key("available").value(x.reason.empty()).key("reason").value(x.reason).endObject();
        }
      w.endArray().key("simulated").value(sim).endObject();
      svc.sendTo(c, w.str());
      return true;
    }
    // csb_export
    ExportRange range;
    const auto bound = [](const Json& x, int64_t& v) {
      if (x.type() == Json::Number) v = static_cast<int64_t>(x.integer());
      return x.isNull() || x.type() == Json::Number;
    };
    const std::string form = j["form"].str();
    const auto it = all.find(session);
    std::string err;
    if (it == all.end()) err = Format(Tr("session inconnue : {0}"), {session});
    else if (!bound(j["from_us"], range.fromUs) || !bound(j["to_us"], range.toUs) || range.fromUs > range.toUs)
      err = Tr("intervalle invalide");
    else if (form != "geojson" && form != "csv") err = Tr("demande d'export invalide");
    else if (!j["accept_cc0"].boolean()) err = Tr("CSB : licence CC0 1.0 non acceptée");
    if (!err.empty()) {
      sendError(c, "invalid", err, req);
      return true;
    }
    CsbSettings s;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      s = cfg.csb;
    }
    CsbTicket t;
    CsbCounts n;
    if (!BuildCsb(it->second, range, form == "csv", s, configDir, o.hbVersion, t.files, n, err)) {
      sendError(c, "failed", err, req);
      return true;
    }
    const std::string id = util::Uuid::Random().str();
    w.key("simulated").value(n.simulated).key("written").value(n.written).key("rejected").value(n.rejected);
    w.key("doubtful").value(n.doubtful).key("interpolated").value(n.interpolated);
    w.key("dead_reckoning").value(n.deadReckoning).key("files").beginArray();
    for (size_t k = 0; k < t.files.size(); ++k)
      w.beginObject().key("name").value(t.files[k].name).key("url").value("export/csb?ticket=" + id + "&file=" +
                                                                         std::to_string(k)).endObject();
    w.endArray().endObject();
    {
      std::lock_guard<std::mutex> lk(ticketM);
      dropTickets(3);
      t.untilNs = MonoNs() + 120LL * 1000000000LL;
      tickets[id] = std::move(t);
    }
    svc.sendTo(c, w.str());
    return true;
  }

  // Section « csb » seule : ni les autres réglages, ni la session en cours
  bool saveCsb(const Json& jc, std::vector<std::string>& errors, std::string& err) {
    std::lock_guard<std::mutex> cmd(cmdM);
    AppConfig next;
    {
      std::lock_guard<std::mutex> lk(cfgM);
      next = cfg;
    }
    if (!ReadCsb(jc, next.csb, errors)) return false;
    std::string e;
    if (!util::WriteFileReplace(configPath, ConfigToJson(next, true, true, true, true, true), e)) {
      err = Format(Tr("écriture impossible de {0} : {1}"), {configPath, e});
      return false;
    }
    {
      std::lock_guard<std::mutex> lk(cfgM);
      cfg.csb = next.csb;
    }
    log("info", [&] { return std::string(Tr("réglages enregistrés")); });
    return true;
  }

  // Fichier à enregistrer : nom réduit à des caractères sûrs, et nom exact en UTF-8 (RFC 6266)
  static void attach(bathycore::net::HttpResponse& rs, ExportFile& f) {
    std::string safe, enc;
    for (char ch : f.name) {
      const unsigned char u = static_cast<unsigned char>(ch);
      const bool ok = u < 0x80 && (std::isalnum(u) || ch == '-' || ch == '_' || ch == '.');
      safe += ok ? ch : '_';
      char b[8];
      std::snprintf(b, sizeof b, "%%%02X", u);
      enc += ok ? std::string(1, ch) : std::string(b);
    }
    rs.status = 200;
    rs.contentType = f.contentType;
    rs.body.swap(f.body);
    rs.headers.push_back({"Content-Disposition", "attachment; filename=\"" + safe + "\"; filename*=UTF-8''" + enc});
    rs.headers.push_back({"Cache-Control", "no-store"});
    rs.headers.push_back({"X-Content-Type-Options", "nosniff"});
  }

  // GET /export (lecture libre, Q71 c), /contacts.gpx (onglet Échogramme) et /export/csb (ticket)
  void httpExport(const bathycore::net::HttpRequest& rq, bathycore::net::HttpResponse& rs) {
    const auto q = [&rq](const char* k) { return service::QueryValue(rq.query, k); };
    Language l = ServiceLanguage();
    ParseLanguage(q("lang"), l);
    ScopedLanguage sl(l);
    const auto fail = [&rs](int status, const std::string& text) {
      rs.status = status;
      rs.contentType = "text/plain; charset=utf-8";
      rs.body = io::Render(text);
    };
    if (rq.path == "/export/csb") {
      std::lock_guard<std::mutex> lk(ticketM);
      dropTickets(4);
      const auto it = tickets.find(q("ticket"));
      const std::string k = q("file");
      if (it == tickets.end() || k.size() != 1 || k[0] < '0' || static_cast<size_t>(k[0] - '0') >= it->second.files.size())
        return fail(404, Tr("téléchargement expiré : recommencez l'export"));
      ExportFile f = it->second.files[static_cast<size_t>(k[0] - '0')];
      return attach(rs, f);
    }
    const std::map<std::string, std::string> all = exportSessions();
    const auto it = all.find(q("session"));
    if (it == all.end()) return fail(404, Format(Tr("session inconnue : {0}"), {q("session")}));
    ExportRequest e;
    e.sessionDir = it->second;
    e.product = rq.path == "/contacts.gpx" ? "contacts_gpx" : q("product");
    e.log = q("log");
    e.includeRejected = q("rejected") == "1";
    e.hbVersion = o.hbVersion;
    const auto bound = [](const std::string& t, int64_t& v) {
      if (t.empty()) return true;
      char* end = nullptr;
      v = std::strtoll(t.c_str(), &end, 10);
      return *end == 0;
    };
    if (!bound(q("from"), e.range.fromUs) || !bound(q("to"), e.range.toUs) || e.range.fromUs > e.range.toUs)
      return fail(400, Tr("intervalle invalide"));
    ExportFile f;
    ExportCounts n;
    std::string err;
    if (!BuildExport(e, f, n, err)) return fail(404, err);
    attach(rs, f);
    rs.headers.push_back({"X-Export-Count", std::to_string(n.written) + " " + std::to_string(n.rejectedLeft)});
  }

  // ---------------------------------------------------------------- page web (T05b)
  void http(const bathycore::net::HttpRequest& rq, bathycore::net::HttpResponse& rs) {
    if (rq.method != "GET" && rq.method != "HEAD") {
      rs.status = 405;
      rs.body = "405";
      return;
    }
    // rien d'extérieur : scripts, styles et connexions de la page seulement vers HydroBridge lui-même
    const std::string ws = rq.host.empty() ? std::string() : " ws://" + rq.host;
    rs.headers.push_back({"Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; "
                                                     "img-src 'self' data:; connect-src 'self'" + ws +
                                                     "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"});
    rs.headers.push_back({"Referrer-Policy", "no-referrer"});
    if (rq.path == "/lang.json") {  // table de traduction (Q25) ; `?lang=en|ru` (Q45 b), anglais par défaut ;
      // `language` : langue du service (celle de la page tant que l'appareil n'en a pas choisi)
      Language l = Language::En;
      const auto q = rq.query.find("lang=");
      if (q != std::string::npos) ParseLanguage(rq.query.substr(q + 5, 2), l);
      JsonWriter w;
      w.beginObject().key("language").value(LanguageCode(ServiceLanguage())).key("table").value(LanguageCode(l));
      w.key("t").beginObject();
      for (const auto& kv : LanguageTable(l)) w.key(kv.first).value(kv.second);
      w.endObject().endObject();
      rs.status = 200;
      rs.contentType = "application/json; charset=utf-8";
      rs.body = w.str();
      return;
    }
    if (rq.path == "/echogram.png") {  // échogramme (T14g) : lecture libre comme fetch
      echoPlaces();
      service::EchoImageRange r;
      rs.status = echo->image(rq.query, rs.contentType, rs.body, &r);
      if (r.set && rs.status == 200) {  // ordonnées de l'image (T19j : échelle automatique), point décimal
        char b[96];
        std::snprintf(b, sizeof b, "%.4f %.4f", r.topM, r.bottomM);
        for (char* p = b; *p; ++p)
          if (*p == ',') *p = '.';
        rs.headers.emplace_back("X-Echo-Range", b);
      }
      return;
    }
    if (rq.path == "/export" || rq.path == "/export/csb" || rq.path == "/contacts.gpx") {
      httpExport(rq, rs);
      return;
    }
    if (rq.path == "/contact.png") {  // vignette d'un contact (T19e) : lecture libre
      syncContacts();
      const service::ContactSetPtr set = contacts.findByName(service::QueryValue(rq.query, "session"));
      const std::string id = service::QueryValue(rq.query, "id");
      if (set)
        for (const auto& s : set->contacts)
          if (s.c.id == id && !s.thumb.empty()) {
            rs.status = 200;
            rs.contentType = "image/png";
            rs.body = s.thumb;
            return;
          }
      rs.status = 404;
      rs.body = "404";
      return;
    }
    const std::string path = rq.path == "/" ? std::string("/index.html") : rq.path;
    for (size_t i = 0; i < kWebFileCount; ++i)
      if (path == kWebFiles[i].path) {
        rs.status = 200;
        rs.contentType = kWebFiles[i].contentType;
        rs.body.assign(reinterpret_cast<const char*>(kWebFiles[i].data), kWebFiles[i].size);
        return;
      }
    rs.status = 404;
    rs.body = "404";
  }
};

App::App() : d_(std::make_unique<Impl>()) {}
App::~App() { stop(); }

bool App::start(const AppOptions& o, std::vector<std::string>& errors) {
  stop();
  d_ = std::make_unique<Impl>();
  Impl& d = *d_;
  d.o = o;
  SetLanguage(SystemLanguage());
  util::SetTranslator(&Translate);
  d.configPath = ResolveConfigPath(o.configPath);
  if (d.configPath.empty()) {
    errors.push_back(Tr("dossier de configuration introuvable"));
    return false;
  }
  d.configDir = ParentDir(d.configPath);
  std::string err;
  if (!MakeDirs(d.configDir.empty() ? std::string(".") : d.configDir, err)) {
    errors.push_back(err);
    return false;
  }
  // configuration : créée au premier lancement, sinon lue (refusée : rien n'est démarré ni écrit)
  std::string text;
  bool created = false;
  if (util::ReadWholeFile(d.configPath, text)) {
    std::vector<std::string> e;
    if (!ParseConfig(text, d.cfg, e)) {
      errors.push_back(Format(Tr("configuration refusée : {0}"), {d.configPath}));
      errors.insert(errors.end(), e.begin(), e.end());
      return false;
    }
  } else {
    if (util::FileSize(d.configPath) >= 0) {
      errors.push_back(Format(Tr("lecture impossible de {0}"), {d.configPath}));
      return false;
    }
    const std::string data = o.defaultDataDir.empty() ? DefaultDataDir() : o.defaultDataDir;
    d.cfg = DefaultConfig(data, LanguageCode(SystemLanguage()));
    if (!util::WriteFileReplace(d.configPath, ConfigToJson(d.cfg, true, true, true, true, true), err)) {
      errors.push_back(Format(Tr("écriture impossible de {0} : {1}"), {d.configPath, err}));
      return false;
    }
    created = true;
  }
  Language lang;
  if (ParseLanguage(d.cfg.language, lang)) SetLanguage(lang);
  // identifiant anonyme de l'installation (Q8, Q16 a) : tiré une fois, jamais le nom de la machine
  const std::string ip = JoinPath(d.configDir, kInstallName);
  if (util::ReadWholeFile(ip, text)) {
    Json j;
    std::string e;
    util::Uuid u;
    if (!Json::Parse(text, j, e) || j["format"].str() != kInstallFormat ||
        !util::Uuid::Parse(j["install_id"].str(), u)) {
      errors.push_back(Format(Tr("{0} illisible : {1}"), {ip, e.empty() ? std::string(kInstallFormat) : e}));
      return false;
    }
    d.installId = u.str();
  } else {
    d.installId = util::Uuid::Random().str();
    JsonWriter w;
    w.beginObject().key("format").value(kInstallFormat).key("install_id").value(d.installId).endObject();
    if (!util::WriteFileReplace(ip, w.str() + "\n", err)) {
      errors.push_back(Format(Tr("écriture impossible de {0} : {1}"), {ip, err}));
      return false;
    }
  }
  if (!d.pairing.load(d.configDir, err)) {
    errors.push_back(err);
    return false;
  }
  d.pairing.setLimits(o.pairMaxTries, o.pairBlockNs);
  // service : page et WebSocket, sans enregistrement ; puis enregistrement si demandé
  service::ServiceOptions so;
  so.raw.hbVersion = o.hbVersion;
  so.raw.hostId = d.installId;
  so.wsAddress = d.cfg.netAddress;
  so.wsPort = d.cfg.netPort;
  so.recordAtStart = false;
  d.echo = std::make_unique<service::EchogramService>(o.echoNav);
  Impl* p = &d;
  d.echo->setLive([p] { return p->svc.openSonar(); });  // sonars ouverts en direct (T19d)
  so.http = [p](const bathycore::net::HttpRequest& rq, bathycore::net::HttpResponse& rs) { p->http(rq, rs); };
  so.commands = [p](uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j) {
    p->onCommand(c, peer, type, j);
  };
  so.onWelcome = [p](uint64_t c) { p->welcome(c); };
  so.onClientClosed = [p](uint64_t c) {
    std::lock_guard<std::mutex> lk(p->authM);
    p->auth.erase(c);
    p->clientLang.erase(c);
    std::lock_guard<std::mutex> lk2(p->mapM);
    p->readyPages.erase(c);
  };
  if (!d.svc.start(so)) {
    errors.push_back(io::Render(d.svc.error()));
    return false;
  }
  d.portUsed = d.svc.wsPort();
  d.log("info", [&] { return std::string(Format(Tr("HydroBridge {0}"), {o.hbVersion})); });
  if (created) d.log("info", [&] { return std::string(Format(Tr("premier lancement : configuration créée ({0})"), {d.configPath})); });
  else d.log("info", [&] { return std::string(Format(Tr("configuration : {0}"), {d.configPath})); });
  const std::string port = std::to_string(d.portUsed);
  if (d.cfg.netAddress.empty()) {
    d.log("info", [&] { return std::string(Format(Tr("page web : http://localhost:{0}/"), {port})); });
    for (const auto& a : io::ListLocalAddresses().unicast)
      if (a.family == 4 && !io::IsLoopbackAddress(a))
        d.log("info", [&] { return std::string(Format(Tr("page web sur le réseau du bord : http://{0}:{1}/"), {Ipv4Text(a), port})); });
  } else {
    d.log("info", [&] { return std::string(Format(Tr("page web : http://{0}:{1}/"), {d.cfg.netAddress, port})); });
  }
  d.log("info", [&] { return std::string(Format(Tr("code d'appairage : {0} (fichier {1})"), {d.pairing.code(), d.pairing.codePath()})); });
  d.log("info", [&] { return std::string(Format(Tr("données : {0}"), {d.cfg.dataDir})); });
  if (d.cfg.simulation) d.log("warning", [&] { return std::string(Tr("session simulée (essais avec HydroSim)")); });
  if (d.cfg.recordAtStart) {
    std::lock_guard<std::mutex> lk(d.cmdM);
    d.startRec(err);  // échec : le service reste joignable, sans enregistrement (message déjà écrit)
  } else {
    d.log("info", [&] { return std::string(Tr("en attente : enregistrement non démarré")); });
  }
  d.ticker = std::thread([p] { p->tick(); });
  return true;
}

void App::stop() {
  if (!d_ || !d_->svc.running()) return;
  Impl& d = *d_;
  {
    std::lock_guard<std::mutex> lk(d.tm);
    d.stopReq = true;
  }
  d.tcv.notify_all();
  if (d.ticker.joinable()) d.ticker.join();
  d.seabed.stop();  // classement des fonds interrompu : le résultat précédent reste
  {
    std::vector<std::thread> sk;
    {
      std::lock_guard<std::mutex> lk(d.skM);
      sk.swap(d.skThreads);
    }
    for (auto& t : sk)
      if (t.joinable()) t.join();
  }
  {
    std::lock_guard<std::mutex> lk(d.cmdM);
    std::string e;
    d.stopRec(e);
  }
  d.svc.stop();
  d.seabed.stop();
  d.echo.reset();  // échogramme : journaux ouverts fermés, lecture de la navigation arrêtée (plus aucun fil du serveur)
  if (d.o.print) d.o.print(LocalClock() + "  " + Tr("HydroBridge arrêté"));
}

std::string App::configDir() const { return d_->configDir; }
std::string App::configPath() const { return d_->configPath; }
AppConfig App::config() const {
  std::lock_guard<std::mutex> lk(d_->cfgM);
  return d_->cfg;
}
std::string App::installId() const { return d_->installId; }
std::string App::pairingCode() const { return d_->pairing.code(); }
std::string App::sessionDir() const {
  std::lock_guard<std::mutex> lk(d_->cfgM);
  return d_->sessionDir;
}
int App::port() const { return d_->portUsed; }
bool App::recording() const { return d_->svc.recording(); }
std::string App::session() const { return d_->svc.session(); }
std::vector<io::ConnectionStatus> App::connections() const { return d_->svc.connections(); }
service::EchoStats App::echogramStats() const {
  return d_->echo ? d_->echo->stats() : service::EchoStats();
}

bool App::startRecording(std::string& err) {
  std::lock_guard<std::mutex> lk(d_->cmdM);
  return d_->startRec(err);
}

bool App::stopRecording(std::string& err) {
  std::lock_guard<std::mutex> lk(d_->cmdM);
  return d_->stopRec(err);
}

}  // namespace hb::app
