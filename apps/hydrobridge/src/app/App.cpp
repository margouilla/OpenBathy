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

#include "app/Lang.h"
#include "app/Platform.h"
#include "app/WebFiles.h"
#include "io/Connection.h"
#include "io/Transport.h"
#include "service/Service.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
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
    std::string text;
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

  mutable std::mutex logM;
  std::deque<LogLine> logs;

  std::mutex tm;
  std::condition_variable tcv;
  bool stopReq = false;
  std::thread ticker;
  std::map<std::string, io::SourceState> lastSource;
  std::string lastError;

  // ---------------------------------------------------------------- messages
  void log(const char* level, const std::string& text) {
    LogLine l;
    l.t = NowUtcUs();
    l.level = level;
    l.text = text;
    {
      std::lock_guard<std::mutex> lk(logM);
      logs.push_back(l);
      while (logs.size() > kLogLines) logs.pop_front();
    }
    if (o.print) o.print(LocalClock() + "  " + text);
    if (svc.running()) {
      JsonWriter w;
      w.beginObject().key("type").value("log").key("proto").value(kProto);
      w.key("t").value(l.t).key("level").value(l.level).key("text").value(l.text).endObject();
      svc.publish("state", w.str());
    }
  }

  static void begin(JsonWriter& w, const char* type, int64_t req) {
    w.beginObject().key("type").value(type).key("proto").value(kProto);
    if (req >= 0) w.key("req").value(req);
  }

  void sendError(uint64_t c, const std::string& code, const std::string& text, int64_t req,
                 const std::vector<std::string>& errors = {}) {
    JsonWriter w;
    w.beginObject().key("type").value("error").key("proto").value(c2::kProto).key("code").value(code);
    w.key("message").value(text);
    if (req >= 0) w.key("req").value(req);
    if (!errors.empty()) {
      w.key("errors").beginArray();
      for (const auto& e : errors) w.value(e);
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
    w.key("error").value(svc.error());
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
      w.key("detail").value(s.detail);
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
    if (withLog) {
      std::lock_guard<std::mutex> lk(logM);
      w.key("log").beginArray();
      for (const auto& l : logs)
        w.beginObject().key("t").value(l.t).key("level").value(l.level).key("text").value(l.text).endObject();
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
      log("error", Format(Tr("enregistrement impossible : {0}"), {err}));
      return false;
    }
    const std::string session = util::Uuid::Random().str();
    const std::string dir = JoinPath(c.dataDir, SessionDirName(NowUtcUs(), session));
    if (!MakeDirs(dir, err)) {
      log("error", Format(Tr("enregistrement impossible : {0}"), {err}));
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
      log("error", Format(Tr("enregistrement impossible : {0}"), {err}));
      return false;
    }
    {
      std::lock_guard<std::mutex> lk(cfgM);
      sessionDir = dir;
    }
    log("info", Format(Tr("enregistrement commencé : session {0}, dossier {1}"), {session, dir}));
    return true;
  }

  // cmdM tenu
  bool stopRec(std::string& err) {
    if (!svc.recording()) return true;
    const std::string session = svc.session();
    const bool ok = svc.stopRecording();
    if (!ok) {
      err = svc.error();
      log("error", Format(Tr("fin d'enregistrement : {0}"), {err}));
    }
    log("info", Format(Tr("enregistrement arrêté : session {0}"), {session}));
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
    if (type == "get_state") {
      svc.sendTo(c, stateText(true, req));
      return;
    }
    if (type == "get_config") {
      svc.sendTo(c, configText(authorized(c, peer), req));
      return;
    }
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
        log("warning", Format(Tr("code d'appairage faux (depuis {0})"), {peer.ip}));
        sendError(c, "refused", Tr("code d'appairage faux"), req);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(authM);
        auth[c] = dev.id;
      }
      log("info", Format(Tr("appareil appairé : {0}"), {dev.name}));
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
    static const char* kGuarded[] = {"set_config", "record_start", "record_stop", "devices", "unpair", "new_code"};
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
        for (auto it = auth.begin(); it != auth.end();)
          it = it->second == id ? auth.erase(it) : std::next(it);
      }
      log("info", Format(Tr("appareil révoqué : {0}"), {name}));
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
      log("info", Format(Tr("nouveau code d'appairage : {0}"), {pairing.code()}));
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
    if (!util::WriteFileReplace(configPath, ConfigToJson(next, true), err)) {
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
    log("info", Tr("réglages enregistrés"));
    if (netChanged) log("info", Tr("adresse ou port de la page : changement appliqué au prochain lancement"));
    bool restarted = false, ok = true;
    if (recChanged && svc.recording()) {  // Q23 : nouvelle session avec les nouveaux réglages
      log("info", Tr("réglages changés pendant l'enregistrement : nouvelle session"));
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

  void publishState() { svc.publish("state", stateText(false, -1)); }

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
            log("info", Format(Tr("source « {0} » active"), {s.name}));
          else if (s.state == io::SourceState::Lost)
            log("warning", Format(Tr("source « {0} » perdue : {1}"), {s.name, Tr(s.reason.c_str())}));
        }
        lastSource[s.name] = s.state;
      }
      if (!svc.recording()) lastSource.clear();
      const std::string e = svc.error();
      if (e != lastError && !e.empty()) log("error", e);
      lastError = e;
      const int64_t now = MonoNs();
      if (now >= next) {
        publishState();
        next = now + o.stateEveryNs;
      }
    }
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
    if (rq.path == "/lang.json") {  // table de traduction (Q25) : la page traduit ses textes comme le service
      JsonWriter w;
      w.beginObject().key("language").value(LanguageCode(CurrentLanguage())).key("t").beginObject();
      for (const auto& kv : EnglishTable()) w.key(kv.first).value(kv.second);
      w.endObject().endObject();
      rs.status = 200;
      rs.contentType = "application/json; charset=utf-8";
      rs.body = w.str();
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
    if (!util::WriteFileReplace(d.configPath, ConfigToJson(d.cfg, true), err)) {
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
  Impl* p = &d;
  so.http = [p](const bathycore::net::HttpRequest& rq, bathycore::net::HttpResponse& rs) { p->http(rq, rs); };
  so.commands = [p](uint64_t c, const bathycore::net::WsPeer& peer, const std::string& type, const Json& j) {
    p->onCommand(c, peer, type, j);
  };
  so.onClientClosed = [p](uint64_t c) {
    std::lock_guard<std::mutex> lk(p->authM);
    p->auth.erase(c);
  };
  if (!d.svc.start(so)) {
    errors.push_back(d.svc.error());
    return false;
  }
  d.portUsed = d.svc.wsPort();
  d.log("info", Format(Tr("HydroBridge {0}"), {o.hbVersion}));
  if (created) d.log("info", Format(Tr("premier lancement : configuration créée ({0})"), {d.configPath}));
  else d.log("info", Format(Tr("configuration : {0}"), {d.configPath}));
  const std::string port = std::to_string(d.portUsed);
  if (d.cfg.netAddress.empty()) {
    d.log("info", Format(Tr("page web : http://localhost:{0}/"), {port}));
    for (const auto& a : io::ListLocalAddresses().unicast)
      if (a.family == 4 && !io::IsLoopbackAddress(a))
        d.log("info", Format(Tr("page web sur le réseau du bord : http://{0}:{1}/"), {Ipv4Text(a), port}));
  } else {
    d.log("info", Format(Tr("page web : http://{0}:{1}/"), {d.cfg.netAddress, port}));
  }
  d.log("info", Format(Tr("code d'appairage : {0} (fichier {1})"), {d.pairing.code(), d.pairing.codePath()}));
  d.log("info", Format(Tr("données : {0}"), {d.cfg.dataDir}));
  if (d.cfg.simulation) d.log("warning", Tr("session simulée (essais avec HydroSim)"));
  if (d.cfg.recordAtStart) {
    std::lock_guard<std::mutex> lk(d.cmdM);
    d.startRec(err);  // échec : le service reste joignable, sans enregistrement (message déjà écrit)
  } else {
    d.log("info", Tr("en attente : enregistrement non démarré"));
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
  {
    std::lock_guard<std::mutex> lk(d.cmdM);
    std::string e;
    d.stopRec(e);
  }
  d.svc.stop();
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

bool App::startRecording(std::string& err) {
  std::lock_guard<std::mutex> lk(d_->cmdM);
  return d_->startRec(err);
}

bool App::stopRecording(std::string& err) {
  std::lock_guard<std::mutex> lk(d_->cmdM);
  return d_->stopRec(err);
}

}  // namespace hb::app
