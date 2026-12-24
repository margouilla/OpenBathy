// OpenBathy - HydroBridge : service du direct (acquisition, recette « direct », sondes, WebSocket C2)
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

#include "service/Service.h"

#include "service/OpenSonar.h"
#include "service/SoundingStore.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace hb::service {

namespace c2 = bathycore::c2;
namespace net = bathycore::net;
using bathycore::model::Sounding;
using bathycore::util::Format;
using bathycore::util::Tr;

namespace {

constexpr int64_t kTickMs = 50;
constexpr int kReplayPerTick = 400;  // lots renvoyés au plus par passage du fil (tous clients)
constexpr int kTileMessagesPerTick = 64;  // messages tiles envoyés au plus par passage du fil (tous clients)

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::string DirectRecipeJson(const process::RecipeOptions& o) {
  bathycore::util::JsonWriter j;
  j.beginObject().key("name").value("direct").key("version").value(kDirectRecipeVersion);
  j.key("paths").beginArray().value("PGN 128267").value("DPT").value("DBT").endArray();
  j.key("path_window_s").value(double(o.pathWindowNs) * 1e-9);
  j.key("position").value("interpolation");
  // recette 0.3 : NMEA 2000 (consigne T09) ; 129025 entre deux 129029, avec la qualité du dernier 129029
  j.key("position_sources").beginArray().value("PGN 129029").value("PGN 129025").value("GGA").value("RMC").endArray();
  j.key("course_sources").beginArray().value("PGN 129026").value("RMC").value("VTG").endArray();
  j.key("position_wait_s").value(double(o.positionWaitNs) * 1e-9);
  j.key("max_fix_gap_s").value(double(o.maxFixGapNs) * 1e-9);
  j.key("dr_max_s").value(double(o.drMaxNs) * 1e-9);
  // recette 0.4 (consigne T10, A-VALIDER Q37) : instant de la mesure, heure GNSS par le modèle d'horloge
  j.key("time").value("measurement");
  j.key("clock").beginObject().key("reference").value(o.gnssClock ? "gnss" : "system");
  if (o.gnssClock) {
    j.key("marks").beginArray().value("ZDA").value("RMC").value("PGN 126992").value("PGN 129029").endArray();
    j.key("model").value("causal-lower-envelope");
    j.key("window_s").value(double(o.clock.windowNs) * 1e-9);
    j.key("tolerance_s").value(double(o.clock.toleranceNs) * 1e-9);
    j.key("confirm_marks").value(o.clock.confirmMarks);
    j.key("silence_s").value(double(o.clock.silenceNs) * 1e-9);
  }
  j.endObject();
  j.key("latency_s").beginObject().key("sounders").beginObject();
  for (const auto& kv : o.sounderLatencyNs) j.key(kv.first).value(double(kv.second) * 1e-9);
  j.endObject().key("connections").beginObject();
  for (const auto& kv : o.connectionLatencyNs) j.key(kv.first).value(double(kv.second) * 1e-9);
  j.endObject().endObject();
  j.key("zref").value("surface");
  j.key("transducer_depth_m").beginObject();
  for (const auto& kv : o.transducerDepth) j.key(kv.first).value(kv.second);
  j.endObject();
  // recette 0.2 : corrections navire (consigne T08)
  j.key("offset_m").beginObject();
  for (const auto& kv : o.offset) {
    if (kv.second[0] == 0 && kv.second[1] == 0 && kv.second[2] == 0) continue;
    j.key(kv.first).beginArray().value(kv.second[0]).value(kv.second[1]).value(kv.second[2]).endArray();
  }
  j.endObject();
  j.key("footprint").value("vertical");
  j.key("heading").beginArray();
  if (o.useHeading) j.value("PGN 127250").value("HDT").value("THS").value("PASHR").value("HDG").value("COG");
  j.endArray();
  j.key("cog_min_speed_mps").value(o.cogMinSpeedMs).key("heading_hold_s").value(double(o.headingHoldNs) * 1e-9);
  j.key("attitude").beginArray();
  if (o.useAttitude) j.value("PGN 127257").value("PASHR").value("XDR");
  j.endArray();
  j.key("heave").beginArray();
  if (o.useHeave) j.value("PGN 127252").value("PASHR");
  j.endArray();
  // recette 0.5 (consigne T10b, A-VALIDER Q38 a) : écart permis selon la cadence de la source
  j.key("attitude_gap").beginObject().key("factor").value(1.5);
  j.key("median_window_s").value(double(o.attitudeGapWindowNs) * 1e-9);
  j.key("min_s").value(double(o.attitudeGapNs) * 1e-9).key("max_s").value(double(o.attitudeGapMaxNs) * 1e-9);
  j.endObject();
  j.key("pashr").beginObject();
  for (const auto& kv : o.pashrVariant) j.key(kv.first).value(kv.second);
  j.endObject();
  // recette 0.6 (consigne T11, A-VALIDER Q39 a à d) : choix du récepteur, contrôles, estime de HydroBridge
  j.key("gnss").beginObject();
  j.key("selection").beginArray().value("RTK fixed").value("RTK float").value("precise").value("DGNSS");
  j.value("autonomous").endArray();
  j.key("switch_better_s").value(double(o.gnssBetterNs) * 1e-9);
  j.key("silence").beginObject().key("factor").value(1.5).key("min_s").value(double(o.gnssSilenceMinNs) * 1e-9);
  j.key("max_s").value(double(o.gnssSilenceNs) * 1e-9).endObject();
  j.key("checks").beginObject().key("jump_min_m").value(o.jumpMinM).key("jump_factor").value(o.jumpFactor);
  j.key("jump_confirm").value(o.jumpConfirm).key("freeze_repeats").value(o.freezeRepeats);
  j.key("freeze_min_speed_mps").value(o.freezeMinSpeedMs).key("hdop_max").value(o.hdopMax);
  j.key("sats_min").value(o.satsMin).endObject();
  j.key("accuracy_m").beginObject().key("autonomous").value(5.0).key("DGNSS").value(2.0).key("precise").value(1.0);
  j.key("RTK fixed").value(0.10).key("RTK float").value(0.5).key("hdop_factor").value("autonomous, DGNSS, precise");
  j.endObject();
  j.key("dead_reckoning").beginObject().key("velocity").beginArray().value("COG/SOG").value("heading/STW").endArray();
  j.key("start_max_age_s").value(double(o.drStartMaxAgeNs) * 1e-9);
  j.key("hold_s").value(double(o.drHoldNs) * 1e-9).key("k").value(o.drK).endObject();
  j.endObject();
  // recette 0.7 (consigne T11b, A-VALIDER Q39 e) : incertitude horizontale de chaque sonde (95 %, S-44)
  j.key("thu").beginObject().key("confidence").value(0.95).key("position").value("gnss.accuracy_m");
  j.key("receiver_dead_reckoning").value("accuracy of last valid fix + k * path length");
  j.key("hb_dead_reckoning").value("start fix + k * distance");
  j.key("interpolation").value("max of both fixes").key("nearest_fix").value("unknown");
  j.key("heading_error_deg").value(o.headingErrDeg).key("lever_arm").value("horizontal * heading error");
  j.key("lever_arm_without_heading").value("horizontal length");
  // recette 0.8 (A-VALIDER Q40 a) : erreur de l'instant de la sonde
  j.key("time_error_s").value(o.timeErrS).key("speed").value("between framing fixes; fix SOG; dead-reckoning speed");
  j.endObject();
  // recette 0.9 (A-VALIDER Q41) : incertitude verticale (95 %, sous la surface, sans la marée)
  const auto params = [&](const process::TvuParams& t) {
    j.beginObject().key("a_m").value(t.aM).key("b").value(t.b).key("draft_m").value(t.draftM).endObject();
  };
  j.key("tvu").beginObject().key("confidence").value(0.95);
  j.key("rule").value("1.96 * sqrt(a^2 + (b*depth)^2 + draft^2 + heave^2) + horizontal lever * sin(attitude_missing)");
  j.key("default");
  params(o.tvuDefault);
  j.key("sounders").beginObject();
  for (const auto& kv : o.tvu) {
    j.key(kv.first);
    params(kv.second);
  }
  j.endObject().key("heave_m").value(o.tvuHeaveM).key("heave_missing_m").value(o.tvuHeaveMissingM);
  j.key("attitude_missing_deg").value(o.tvuAttitudeMissingDeg).key("draft_unknown").value("unknown").endObject();
  // recette 0.10 (consigne T12, A-VALIDER Q42) : sources Signal K, sources ignorées
  j.key("signal_k").beginObject().key("time").value("reception - connection latency").key("cache_s");
  j.value(double(o.signalKCacheNs) * 1e-9).key("quality_wait_s").value(double(o.signalKQualityWaitNs) * 1e-9);
  j.key("merge_s").value(double(o.signalKMergeNs) * 1e-9);
  // recette 0.11 (A-VALIDER Q44 a) : arrêts du serveur, valeurs redatées à la cadence de leur source
  j.key("stall").beginObject().key("silence_s").value(double(o.skStallNs) * 1e-9);
  j.key("busy_messages").value(static_cast<int64_t>(o.skBusyMessages));
  j.key("cadence_gaps").value(static_cast<int64_t>(o.skCadenceGaps)).endObject();
  j.key("paths").beginArray();
  for (size_t i = 0; i < decode::kSignalKPathCount; ++i) j.value(decode::kSignalKPaths[i]);
  j.endArray().endObject();
  // recette 0.12 (T19d) : sonars au protocole Ping ; sondes du Ping 1D, attributs bruts du fond lu sur le profil
  j.key("ping").beginObject().key("sounder").value("ping1d").key("path").value("Ping 1D").key("chan").value(0);
  j.key("f_khz").value(115).key("time").value("reception - sounder latency").key("confidence").value("unused");
  j.key("attributes").beginObject().key("method").value("PingBottom").key("normalize").value(false);
  j.key("bi_window_m").value(o.bottom.biWindowM).key("e1_window_m").value(o.bottom.e1WindowM);
  j.key("e2_window_m").value(o.bottom.e2WindowM).key("e2_lead_m").value(o.bottom.e2LeadM);
  j.key("e2_lead_min_samples").value(o.bottom.e2LeadMinSamples);
  j.key("e2_base_min_samples").value(o.bottom.e2BaseMinSamples);
  j.key("e2_window_min_samples").value(o.bottom.e2WindowMinSamples);
  j.key("e2_base_m").value(o.bottom.e2BaseM).key("pick_tol_m").value(o.bottom.pickTolM);
  j.key("pick_tol_frac").value(o.bottom.pickTolFrac).endObject().endObject();
  j.key("ignored").beginObject();
  for (const auto& kv : o.ignoredSources) {
    j.key(kv.first).beginArray();
    for (const auto& n : kv.second) j.value(n);
    j.endArray();
  }
  j.endObject();
  j.endObject();
  return j.str();
}

std::string DirectRecipeId(const process::RecipeOptions& o) {
  return std::string("direct-") + kDirectRecipeVersion + "-" +
         bathycore::util::Sha256::OfString(DirectRecipeJson(o)).substr(0, 16);
}

struct Service::Impl {
  struct Job {
    std::string session;  // session des lots demandés : servis seulement si c'est encore celle du service
    int stream = 0;
    int64_t fromSeq = -1, fromT = -1;
    int64_t req = -1;  // -1 : resume (pas de fetch_end)
    bool resolved = false;
    int64_t next = 1, last = 0;
    bool endOnly = false;  // fetch_end seul (fetch vide)
    bool noEnd = false;    // fetch avec soundings et tiles ou contacts : fetch_end envoyé par la dernière tâche
  };
  // Tuiles d'un produit d'imagerie à envoyer à un client (T14e) : poussée (abonnement « tiles »), resume, fetch
  struct TileJob {
    std::string session, product;
    int64_t next = 1;   // prochain seq
    int64_t req = -1;   // fetch : numéro de la demande (fetch_end à la fin)
    bool replay = false;
    bool hasBox = false;
    double box[4] = {0, 0, 0, 0};
    std::string rev;    // version du produit au moment de la demande ; vide : celle du moment de l'envoi
    bool noEnd = false;  // fetch avec contacts : fetch_end envoyé par leur tâche
  };
  // fetch de contacts (T19e)
  struct ContactJob {
    std::string product;
    int64_t next = 1;
    int64_t req = -1;
  };
  struct Client {
    bool hello = false;
    bool needStatus = false;
    std::set<std::string> subs;
    bool hasResume = false;
    std::string resumeSession;
    std::map<int, int64_t> resume;
    std::map<std::string, int64_t> resumeTiles;
    std::map<std::string, int64_t> cpos;  // contacts : produit → dernier seq envoyé (ou reçu avant : resume)
    std::deque<ContactJob> cjobs;
    std::deque<Job> jobs;
    std::deque<Job> sjobs;  // sondes des journaux d'écran poussées (T14f) : après le rejeu servi, comme les tuiles
    std::deque<TileJob> tjobs;
    net::WsPeer peer;
  };
  // Un enregistrement (une session) ; gardé après sa fin pour servir ses sondes (fetch, resume) jusqu'au suivant
  struct Rec {
    ServiceOptions o;
    std::vector<process::RecipeSource> sources;
    io::Acquisition acq;
    std::unique_ptr<process::DirectRecipe> recipe;
    SoundingStore store;
    std::string recipeId;
    bool active = false;
    int64_t startUs = 0;
    std::vector<io::RawFileInfo> files;  // après la fin
    // rejeu servi (o.replay non nul) : fil de lecture du brut au rythme demandé, renvoi vers OpenCPN
    io::NavForwarder fwd;
    std::thread feeder;
    std::mutex feedM;
    std::condition_variable feedCv;
    bool feedStop = false;  // feedM
    std::string feedErr;    // feedM
    std::atomic<bool> feedDone{false};
    std::atomic<int64_t> progress{0};  // heure de réception (ns UTC) jusqu'où les phrases ont été données
    // sonars au protocole Ping (T19d) : échogramme et mosaïque en direct ; gardé après la fin (échogramme lisible)
    std::shared_ptr<OpenSonar> sonar;

    ~Rec() {
      stopFeeder();
      if (sonar) sonar->stop();  // son fil lit la recette
    }
    // Heure de la recette et des lots : monotone en direct, heure de réception rejouée en rejeu
    int64_t clock() const { return o.replay ? progress.load() : MonoNs(); }
    void stopFeeder() {
      {
        std::lock_guard<std::mutex> lk(feedM);
        feedStop = true;
      }
      feedCv.notify_all();
      if (feeder.joinable()) feeder.join();
    }
    // Fil de lecture : chaque phrase donnée à son heure (début + écart d'origine / vitesse) ; entre deux phrases,
    // l'heure rejouée avance par pas de 20 ms au plus (attentes de position de la recette, lots)
    void feed() {
      const ReplayFeed& f = *o.replay;
      const double speed = f.speed > 0 ? f.speed : 1.0;
      const int64_t realStart = MonoNs();
      std::string e;
      const bool ok = f.forEach(
          [&](int conn, int64_t utc, std::string_view sentence) {
            for (;;) {
              const int64_t v = f.startUtcNs + static_cast<int64_t>(double(MonoNs() - realStart) * speed);
              if (v >= utc) break;
              if (v > progress.load()) progress.store(v);
              const int64_t waitNs = std::min<int64_t>(20000000, static_cast<int64_t>(double(utc - v) / speed) + 1);
              std::unique_lock<std::mutex> lk(feedM);
              if (feedCv.wait_for(lk, std::chrono::nanoseconds(waitNs), [&] { return feedStop; })) return false;
            }
            {
              std::lock_guard<std::mutex> lk(feedM);
              if (feedStop) return false;
            }
            // sonars au protocole Ping : jamais renvoyés vers OpenCPN (octets binaires, T19c)
            if (o.forward.enabled && !io::IsPingEncoding(f.sources[static_cast<size_t>(conn)].encoding))
              fwd.offer(conn, sentence);
            recipe->onSentence(conn, utc, sentence);
            if (utc > progress.load()) progress.store(utc);
            return true;
          },
          e);
      if (!ok) {
        std::lock_guard<std::mutex> lk(feedM);
        feedErr = e;
      }
      feedDone = true;
    }
  };

  ServiceOptions o;
  net::WsServer ws;

  mutable std::mutex recM;  // rec, products ; pris avant m, jamais pendant que m est tenu
  std::unique_ptr<Rec> rec;
  // produits d'imagerie de la session `rec` (T14e) ; remplacés par setProducts, oubliés à la session suivante.
  // `products` = `catalog` (setProducts) plus les mosaïques en direct (`live`, T19b) qu'aucun produit de `catalog` ne
  // remplace (même identifiant)
  std::vector<std::shared_ptr<const ImageryProduct>> products;
  std::vector<std::shared_ptr<const ImageryProduct>> catalog;
  struct Live {
    std::shared_ptr<ImageryProduct> p;
    std::map<std::pair<int, int>, int64_t> where;  // tuile (x, y) → seq du lot qui porte sa dernière version
  };
  std::vector<Live> live;
  int64_t liveStatusNs = 0;  // dernier status dû à l'emprise d'une mosaïque en direct (MonoNs)

  bool updateLive(const std::string& session, LiveProductUpdate u, LiveProductResult* res);
  void mergeProducts() {
    products = catalog;
    for (const auto& l : live) {
      bool replaced = false;
      for (const auto& c : catalog) replaced = replaced || c->info.id == l.p->info.id;
      if (!replaced) products.push_back(l.p);
    }
  }
  // sondes des journaux d'écran de la session `rec` (T14f) ; remplacées par setSoundingSets, oubliées de même
  std::vector<std::shared_ptr<const SoundingSet>> sets;

  std::vector<ContactSetPtr> contacts;  // recM (T19e)

  mutable std::mutex m;  // clients, stats, err, csent
  std::map<std::string, int64_t> csent;  // produit → dernier seq envoyé à un abonné
  std::condition_variable cv;
  std::map<net::WsServer::ClientId, Client> clients;
  ServiceStats st;
  std::string err;
  bool stopReq = false;
  bool running = false;
  bool statusDirty = false;
  std::thread th;

  int64_t lastJournalMsg = 0, lastStatus = 0;
  uint64_t lastRefused = 0;
  std::string lastJournalName;

  void send(net::WsServer::ClientId c, const std::string& t) {
    if (!ws.sendText(c, t)) {
      std::lock_guard<std::mutex> lk(m);
      ++st.closedSlow;
    }
  }

  std::string currentSession() const {
    std::lock_guard<std::mutex> lk(recM);
    return rec ? rec->store.session() : std::string();
  }

  // ---- fils de CivetWeb
  void onMessage(net::WsServer::ClientId c, net::WsMessage&& msg) {
    auto refuse = [&](const std::string& code, const std::string& text, int64_t req, bool close) {
      c2::Error e;
      e.code = code;
      e.message = text;
      e.req = req;
      ws.sendText(c, c2::Encode(e));
      if (close) ws.close(c, true);
      std::lock_guard<std::mutex> lk(m);
      ++st.refusedMessages;
    };
    if (msg.binary) {
      refuse("invalid", Tr("message binaire inattendu"), -1, true);
      return;
    }
    bathycore::util::Json j;
    std::string type, e;
    bool major = false;
    if (!c2::ParseEnvelope(msg.data, j, type, major, e)) {
      refuse("invalid", Format(Tr("message illisible : {0}"), {e}), -1, false);
      return;
    }
    if (!major) {
      refuse("proto",
             Format(Tr("version de protocole non prise en charge ({0}) ; ce service parle {1}"),
                    {j["proto"].str(), c2::kProto}),
             -1, true);
      return;
    }
    if (type == "hello") {
      c2::Hello h;
      if (!c2::Decode(j, h, e)) {
        refuse("invalid", e, -1, false);
        return;
      }
      std::lock_guard<std::mutex> lk(m);
      Client& cl = clients[c];
      cl.hello = true;
      cl.needStatus = true;
      cl.subs = std::set<std::string>(h.subscribe.begin(), h.subscribe.end());
      cl.hasResume = h.hasResume;
      cl.resumeSession = h.resumeSession;
      cl.resume = h.resumeSoundings;
      cl.resumeTiles = h.resumeTiles;
      cl.cpos = h.resumeContacts;
      ++st.hellos;
      cv.notify_all();
      return;
    }
    if (type == "fetch") {
      c2::Fetch f;
      if (!c2::Decode(j, f, e)) {
        refuse("invalid", e, j["req"].integer(-1), false);
        return;
      }
      const std::string cur = currentSession();
      const bool contactsOnly = f.hasContacts && !f.hasSoundings && !f.hasTiles;  // servis pour toute session
      if (!contactsOnly && (cur.empty() || f.session != cur)) {
        refuse("session", Format(Tr("session inconnue : {0}"), {f.session}), f.req, false);
        return;
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it == clients.end() || !it->second.hello) {
        refuse("invalid", Tr("hello attendu avant fetch"), f.req, false);
        return;
      }
      Job job;
      job.session = f.session;
      job.req = f.req;
      if (f.hasSoundings) {
        job.stream = f.stream;
        job.fromSeq = f.fromSeq;
        job.fromT = f.fromSeq >= 0 ? -1 : f.fromT;
        job.noEnd = f.hasTiles || f.hasContacts;
      }
      job.endOnly = !f.hasSoundings;
      if (f.hasSoundings || (!f.hasTiles && !f.hasContacts)) it->second.jobs.push_back(job);
      if (f.hasContacts) it->second.cjobs.push_back({f.contactsProduct, 1, f.req});
      if (f.hasTiles) {  // toutes les tuiles du produit qui touchent l'emprise demandée, puis fetch_end
        TileJob t;
        t.session = f.session;
        t.product = f.tilesProduct;
        t.req = f.req;
        t.replay = true;
        t.noEnd = f.hasContacts;
        t.hasBox = f.tilesHasBbox;
        for (int k = 0; k < 4; ++k) t.box[k] = f.tilesBbox[k];
        it->second.tjobs.push_back(t);
      }
      ++st.fetches;
      cv.notify_all();
      return;
    }
    if (o.commands) {
      net::WsPeer peer;
      {
        std::lock_guard<std::mutex> lk(m);
        auto it = clients.find(c);
        if (it != clients.end()) peer = it->second.peer;
      }
      o.commands(c, peer, type, j);
      return;
    }
    refuse("refused", Tr("message refusé : ce service n'accepte que hello et fetch (lecture seule)"),
           j["req"].integer(-1), false);
  }

  // ---- fil du service (recM tenu)
  std::string statusText() {
    c2::Status s;
    s.hbVersion = o.raw.hbVersion;
    s.host = o.raw.hostId;
    s.state = "idle";
    if (rec) s.session = rec->store.session();
    const auto addContacts = [&] {
      for (const auto& k : contacts) {
        c2::StatusProduct p;
        p.id = k->product;
        p.kind = "contacts";
        p.simulated = k->simulated();
        p.seq = k->seq;
        if (k->session != s.session) p.session = k->session;
        s.products.push_back(p);
      }
    };
    if (!rec) {
      addContacts();
      return c2::Encode(s);
    }
    Rec& r = *rec;
    const std::string jn = r.store.journalName();
    if (!jn.empty()) {
      s.hasJournal = true;
      s.journalName = jn;
      s.journalRecords = r.store.records();
    }
    for (const auto& p : products) s.products.push_back(p->info);
    addContacts();
    for (const auto& set : sets)
      for (const auto& st : set->streams) s.streams.push_back(st.info);
    if (!r.active) return c2::Encode(s);
    s.simulated = r.recipe->simulated();
    s.state = r.o.replay ? "replay" : r.o.raw.simulated ? "simulation" : "live";
    for (size_t i = 0; i < r.sources.size(); ++i)
      s.sources.push_back({static_cast<int>(i) + 1, r.sources[i].name + " (" + r.sources[i].transport + ")",
                           r.recipe->sourceSimulated(static_cast<int>(i))});
    const process::RecipeGnss g = r.recipe->gnss();
    if (g.known) {
      c2::StatusGnss x;
      x.sensor = g.source + 1;
      x.fix = g.fix;
      x.valid = g.valid;
      x.satsUsed = g.satsUsed;
      x.hdop = g.hdop >= 0 ? g.hdop : std::numeric_limits<double>::quiet_NaN();
      x.drSince = g.drSinceUs;
      s.gnss.push_back(x);
    }
    for (const auto& rs : r.recipe->streams()) {
      if (!rs.active) continue;
      c2::StatusStream x;
      x.id = rs.id;
      x.sensor = rs.sensor;
      x.zref = "surface";
      x.rateHz = rs.rateHz;
      x.simulated = rs.simulated;
      x.orderRefused = rs.orderRefused;
      if (rs.chan != 255) x.chan = rs.chan;  // recette 0.12 : sondeur Ping 1D
      if (rs.fKHz) x.fkhz = rs.fKHz;
      s.streams.push_back(x);
    }
    const process::RecipeNav nv = r.recipe->nav();
    const auto navSrc = [](const process::RecipeNavSource& x, c2::StatusNavSource& o) {
      if (!x.known) return;
      o.sensor = x.source + 1;
      o.sentence = x.sentence;
      o.variant = x.variant;
      o.rateHz = x.rateHz;
    };
    s.hasNav = true;
    navSrc(nv.heading, s.nav.heading);
    navSrc(nv.attitude, s.nav.attitude);
    navSrc(nv.heave, s.nav.heave);
    s.nav.pashrVariantMissing = nv.pashrVariantMissing;
    return c2::Encode(s);
  }

  void resolve(Job& j) {
    if (j.resolved) return;
    j.resolved = true;
    if (j.endOnly || !rec || j.session != rec->store.session()) {  // session remplacée entre-temps : rien
      j.next = 1;
      j.last = 0;
      return;
    }
    if (const SoundingSet::Stream* st = findSetStream(j.stream)) {  // sondes d'un journal d'écran (T14f)
      j.last = static_cast<int64_t>(st->batches.size());
      if (j.fromSeq >= 0) {
        j.next = std::max<int64_t>(1, j.fromSeq);
      } else {
        j.next = static_cast<int64_t>(std::lower_bound(st->tLast.begin(), st->tLast.end(), j.fromT) -
                                      st->tLast.begin()) + 1;
      }
      return;
    }
    rec->store.range(j.stream, j.fromSeq, j.fromT, j.next, j.last);
  }

  const SoundingSet::Stream* findSetStream(int id) const {
    for (const auto& set : sets)
      for (const auto& st : set->streams)
        if (st.info.id == id) return &st;
    return nullptr;
  }

  // Lot `seq` d'un flux (session ou journal d'écran), marqué rejeu ; vide s'il n'existe pas
  std::string batchText(int stream, int64_t seq, int64_t req, std::string& e) {
    if (const SoundingSet::Stream* st = findSetStream(stream)) {
      if (seq < 1 || seq > static_cast<int64_t>(st->batches.size())) return std::string();
      c2::Soundings m = st->batches[static_cast<size_t>(seq - 1)];
      m.session = rec->store.session();  // session servie (rejeu servi : une nouvelle session)
      m.replay = true;
      m.req = req;
      return c2::Encode(m);
    }
    return rec->store.replayText(stream, seq, req, e);
  }

  // Une passe (recM tenu, rec non nul) : rend vrai s'il reste du rejeu à servir
  bool serveJobs() {
    int budget = kReplayPerTick;
    bool more = serveQueue(&Client::jobs, budget);
    // sondes des journaux d'écran poussées : après le rejeu servi (comme les tuiles)
    if (tilesHeld()) {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients) more = more || !kv.second.sjobs.empty();
    } else {
      more = serveQueue(&Client::sjobs, budget) || more;
    }
    return serveTiles() || more;
  }

  // Une file de tâches de sondes de chaque client (recM tenu) ; rend vrai s'il en reste
  bool serveQueue(std::deque<Job> Client::*queue, int& budget) {
    bool more = false;
    std::vector<net::WsServer::ClientId> ids;
    {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients)
        if (!(kv.second.*queue).empty() && !kv.second.needStatus) ids.push_back(kv.first);
    }
    for (auto c : ids) {
      while (budget > 0 && ws.queued(c) < o.replayHighWater) {
        Job job;
        {
          std::lock_guard<std::mutex> lk(m);
          auto it = clients.find(c);
          if (it == clients.end() || (it->second.*queue).empty()) break;
          Job& f = (it->second.*queue).front();
          resolve(f);
          if (f.next > f.last) {
            job = f;
            (it->second.*queue).pop_front();
            job.next = -1;  // fini
          } else {
            job = f;
            ++f.next;
          }
        }
        if (job.next < 0) {
          if (job.req >= 0 && !job.noEnd) send(c, c2::Encode(c2::FetchEnd{job.req}));
          continue;
        }
        std::string e;
        const std::string t = batchText(job.stream, job.next, job.req, e);
        if (!t.empty()) {
          send(c, t);
          --budget;
          std::lock_guard<std::mutex> lk(m);
          ++st.replayed;
        }
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it != clients.end() && !(it->second.*queue).empty()) more = true;
    }
    return more;
  }

  // Sondes des journaux d'écran poussées à un client abonné à « soundings » (m tenu) : flux de `only` (tous s'il
  // est nul), depuis le seq suivant celui du resume
  void queueSetPush(Client& cl, const std::string& session, const std::map<int, int64_t>& from,
                    const std::set<int>* only) {
    if (!cl.subs.count("soundings")) return;
    for (const auto& set : sets)
      for (const auto& st : set->streams) {
        if (only && !only->count(st.info.id)) continue;
        Job j;
        j.session = session;
        j.stream = st.info.id;
        auto r = from.find(st.info.id);
        j.fromSeq = r == from.end() ? 1 : r->second + 1;
        if (j.fromSeq <= static_cast<int64_t>(st.batches.size())) cl.sjobs.push_back(j);
      }
  }

  const ImageryProduct* findProduct(const std::string& id) const {
    for (const auto& p : products)
      if (p->info.id == id) return p.get();
    return nullptr;
  }

  // Rejeu servi : tuiles envoyées une fois la session rejouée (sondes d'abord)
  bool tilesHeld() const { return rec && rec->active && rec->o.replay && !rec->feedDone.load(); }

  // Tâches de tuiles (recM tenu) : un message `tiles` et ses binaires d'un seul envoi, tant que la file du client
  // est sous replayHighWater ; rend vrai s'il en reste
  // En rejeu servi, avant la fin du rejeu des sondes, seules les mosaïques en direct (T19b) partent.
  bool serveTiles() {
    const bool held = tilesHeld();
    int budget = kTileMessagesPerTick;
    bool more = false;
    std::vector<net::WsServer::ClientId> ids;
    {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients)
        if (!kv.second.tjobs.empty() && !kv.second.needStatus) ids.push_back(kv.first);
    }
    const std::string session = rec ? rec->store.session() : std::string();
    for (auto c : ids) {
      while (budget > 0 && ws.queued(c) < o.replayHighWater) {
        TileJob job;
        const ImageryProduct* p = nullptr;
        bool done = false;
        {
          std::lock_guard<std::mutex> lk(m);
          auto it = clients.find(c);
          if (it == clients.end() || it->second.tjobs.empty()) break;
          auto& q = it->second.tjobs;
          size_t ji = 0;  // tâche servie : la première, sauf tuiles gardées (rejeu servi) : la première en direct
          if (held)
            while (ji < q.size()) {
              const ImageryProduct* lp = q[ji].session == session ? findProduct(q[ji].product) : nullptr;
              if (lp && lp->live) break;
              ++ji;
            }
          if (ji >= q.size()) break;
          TileJob& f = q[ji];
          if (f.req >= 0) {  // fetch avec soundings : ses sondes d'abord
            bool waiting = false;
            for (const auto& j : it->second.jobs) waiting = waiting || j.req == f.req;
            if (waiting) break;
          }
          p = f.session == session ? findProduct(f.product) : nullptr;
          if (p && f.rev.empty()) f.rev = p->info.rev;
          // produit inconnu, remplacé (autre version) ou entièrement envoyé : tâche finie
          if (!p || p->info.rev != f.rev || f.next > static_cast<int64_t>(p->batches.size())) {
            done = true;
            job = f;
            q.erase(q.begin() + static_cast<std::ptrdiff_t>(ji));
          } else {
            job = f;
            // lots sans tuile dans l'emprise demandée : sautés
            while (f.hasBox && f.next <= static_cast<int64_t>(p->batches.size()) &&
                   !BatchInBox(p->batches[static_cast<size_t>(f.next - 1)], p->info.level, f.box))
              ++f.next;
            job.next = f.next;
            if (f.next > static_cast<int64_t>(p->batches.size())) continue;
            ++f.next;
          }
        }
        if (done) {
          if (job.req >= 0 && !job.noEnd) send(c, c2::Encode(c2::FetchEnd{job.req}));
          continue;
        }
        sendTileBatch(c, *p, job);
        --budget;
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it != clients.end() && !it->second.tjobs.empty()) more = true;
    }
    return more;
  }

  // Changement de numéro `seq` ≥ `from` le plus ancien d'un produit : message et vignette ; false : il n'y en a plus
  static bool NextContact(const ContactSet& s, int64_t from, int64_t req, bool replay, int64_t& seq,
                          std::vector<net::WsMessage>& out) {
    const StoredContact* at = nullptr;
    const std::string* gone = nullptr;
    seq = std::numeric_limits<int64_t>::max();
    for (const auto& x : s.contacts)
      if (x.seq >= from && x.seq < seq) {
        seq = x.seq;
        at = &x;
      }
    for (const auto& kv : s.deleted)
      if (kv.second >= from && kv.second < seq) {
        seq = kv.second;
        gone = &kv.first;
      }
    if (!at && !gone) return false;
    c2::Contacts m;
    m.session = s.session;
    m.product = s.product;
    m.seq = seq;
    m.req = req;
    m.replay = replay;
    out.clear();
    c2::Contact c;
    if (gone) {
      m.remove = true;
      c.id = *gone;
    } else {
      c = WireContact(*at);
      if (!at->thumb.empty()) c.thumbBin = 1;
    }
    m.contacts.push_back(c);
    out.push_back({false, c2::Encode(m)});
    if (c.thumbBin) out.push_back({true, c2::EncodeBinary(1, at->thumb)});
    return true;
  }

  // Contacts (recM tenu) : changements pas encore envoyés à chaque abonné, puis fetch ; rend vrai s'il en reste
  bool serveContacts() {
    bool more = false;
    std::vector<net::WsServer::ClientId> ids;
    {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients)
        if (kv.second.hello && !kv.second.needStatus) ids.push_back(kv.first);
    }
    const auto sendMsgs = [&](net::WsServer::ClientId c, std::vector<net::WsMessage>& msgs) {
      const bool ok = ws.sendAll(c, std::move(msgs));
      std::lock_guard<std::mutex> lk(m);
      ++(ok ? st.contactMessages : st.closedSlow);
      return ok;
    };
    for (auto c : ids) {
      bool push = false;
      std::map<std::string, int64_t> pos;
      std::deque<ContactJob> jobs;
      {
        std::lock_guard<std::mutex> lk(m);
        auto it = clients.find(c);
        if (it == clients.end()) continue;
        push = it->second.subs.count("contacts") != 0;
        pos = it->second.cpos;
        if (!it->second.cjobs.empty()) {  // fetch : après ses sondes et ses tuiles
          const int64_t req = it->second.cjobs.front().req;
          bool waiting = false;
          for (const auto& j : it->second.jobs) waiting = waiting || j.req == req;
          for (const auto& j : it->second.tjobs) waiting = waiting || j.req == req;
          if (waiting) more = true;
          else jobs.swap(it->second.cjobs);
        }
      }
      std::vector<net::WsMessage> msgs;
      int64_t seq = 0;
      bool open = true;
      if (push)
        for (const auto& s : contacts) {
          int64_t& p = pos[s->product];
          if (p > s->seq) p = 0;  // fichier reparti de zéro : tout renvoyé
          const bool resumed = p > 0;
          while (open && NextContact(*s, p + 1, -1, resumed, seq, msgs)) {
            if (ws.queued(c) >= o.replayHighWater) {
              more = true;
              break;
            }
            open = sendMsgs(c, msgs);
            if (open) p = seq;
          }
        }
      while (open && !jobs.empty()) {
        ContactJob& j = jobs.front();
        const ContactSet* s = nullptr;
        for (const auto& k : contacts)
          if (k->product == j.product) s = k.get();
        if (!s || !NextContact(*s, j.next, j.req, true, seq, msgs)) {
          send(c, c2::Encode(c2::FetchEnd{j.req}));
          jobs.pop_front();
          continue;
        }
        if (ws.queued(c) >= o.replayHighWater) {
          more = true;
          break;
        }
        open = sendMsgs(c, msgs);
        j.next = seq + 1;
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it == clients.end() || it->second.needStatus) continue;  // nouveau hello entre-temps : sa reprise
      if (push) {
        it->second.cpos = pos;
        for (const auto& kv : pos) csent[kv.first] = std::max(csent[kv.first], kv.second);
      }
      it->second.cjobs.insert(it->second.cjobs.begin(), jobs.begin(), jobs.end());
    }
    return more;
  }

  static bool BatchInBox(const ImageryProduct::Batch& b, int level, const double box[4]) {
    for (const auto& r : b.refs)
      if (c2::TileInBox(level, r.x, r.y, box)) return true;
    return false;
  }

  void sendTileBatch(net::WsServer::ClientId c, const ImageryProduct& p, const TileJob& job) {
    const ImageryProduct::Batch& b = p.batches[static_cast<size_t>(job.next - 1)];
    c2::Tiles t;
    t.session = job.session;
    t.product = p.info.id;
    t.seq = job.next;
    t.kind = p.info.kind;
    t.level = p.info.level;
    t.hasBbox = true;
    for (int k = 0; k < 4; ++k) t.bbox[k] = b.bbox[k];
    t.isFinal = p.info.isFinal && job.next == static_cast<int64_t>(p.batches.size());
    t.simulated = p.info.simulated;
    t.replay = job.replay;
    t.req = job.req;
    std::vector<net::WsMessage> msgs;
    std::vector<size_t> keep;  // tuiles envoyées (emprise demandée)
    for (size_t k = 0; k < b.refs.size(); ++k)
      if (!job.hasBox || c2::TileInBox(p.info.level, b.refs[k].x, b.refs[k].y, job.box)) keep.push_back(k);
    msgs.reserve(keep.size() + 1);
    msgs.push_back(net::WsMessage{false, std::string()});
    uint64_t bytes = 0;
    for (size_t k : keep) {
      c2::TileRef r = b.refs[k];
      r.bin = static_cast<int>(t.tiles.size()) + 1;
      t.tiles.push_back(r);
      msgs.push_back(net::WsMessage{true, c2::EncodeBinary(static_cast<uint32_t>(r.bin), b.z[k])});
      bytes += b.z[k].size();
    }
    msgs.front().data = c2::Encode(t);
    const bool ok = ws.sendAll(c, std::move(msgs));
    std::lock_guard<std::mutex> lk(m);
    if (!ok) {
      ++st.closedSlow;
      return;
    }
    ++st.tileMessages;
    st.tilesSent += keep.size();
    st.tileBytes += bytes;
  }

  // Tuiles poussées à un client abonné à « tiles » (m tenu) : produits absents de `from` en entier, les autres
  // depuis le seq suivant (resume) ; `replay` : messages marqués rejeu
  void queueProductPush(Client& cl, const std::string& session, const std::map<std::string, int64_t>& from,
                        bool replay) {
    if (!cl.subs.count("tiles")) return;
    for (const auto& p : products) {
      TileJob t;
      t.session = session;
      t.product = p->info.id;
      t.rev = p->info.rev;
      auto r = from.find(p->info.id);
      t.next = r == from.end() ? 1 : r->second + 1;
      t.replay = replay || r != from.end();
      if (t.next <= p->info.seq) cl.tjobs.push_back(t);
    }
  }

  std::vector<net::WsServer::ClientId> subscribed(const std::string& topic) {
    std::vector<net::WsServer::ClientId> ids;
    std::lock_guard<std::mutex> lk(m);
    for (const auto& kv : clients)
      if (kv.second.hello && !kv.second.needStatus && (topic.empty() || kv.second.subs.count(topic)))
        ids.push_back(kv.first);
    return ids;
  }

  void broadcast(const std::string& topic, const std::string& t) {
    for (auto c : subscribed(topic)) send(c, t);
  }

  // recM tenu ; `final` : dernières sondes de l'enregistrement (connexions déjà arrêtées)
  void step(bool final) {
    const int64_t now = rec && rec->active ? rec->clock() : MonoNs();
    std::vector<std::string> batches;
    if (rec && rec->active) {
      Rec& r = *rec;
      std::vector<Sounding> s;
      r.recipe->poll(final ? now + (int64_t(1) << 50) : now, s);
      if (r.o.replay)
        for (auto& x : s) x.replay = true;
      r.store.add(s, r.recipe->streams(), now);
      std::string e;
      if (!r.store.tick(now, final, batches, e)) {
        std::lock_guard<std::mutex> lk(m);
        if (err.empty()) err = Format(Tr("journal : {0}"), {e});
      }
    }
    // nouveaux clients : status d'abord, puis rejeu de la session reprise (resume)
    std::vector<net::WsServer::ClientId> fresh;
    const std::string session = rec ? rec->store.session() : std::string();
    bool dirty = false;
    {
      std::lock_guard<std::mutex> lk(m);
      st.batches += batches.size();
      dirty = statusDirty;
      statusDirty = false;
      for (auto& kv : clients) {
        Client& cl = kv.second;
        if (!cl.needStatus) continue;
        fresh.push_back(kv.first);
        cl.needStatus = false;
        const bool resumed = rec && cl.hasResume && cl.resumeSession == session;
        {  // tuiles : celles du resume d'abord, fetch déjà reçus ensuite
          std::deque<TileJob> fetched;
          fetched.swap(cl.tjobs);
          queueProductPush(cl, session, resumed ? cl.resumeTiles : std::map<std::string, int64_t>(),
                           rec && rec->o.replay);
          for (auto& t : fetched) cl.tjobs.push_back(t);
        }
        // sondes des journaux d'écran (T14f) : depuis le resume, sinon en entier
        queueSetPush(cl, session, resumed ? cl.resume : std::map<int, int64_t>(), nullptr);
        if (resumed) {
          std::deque<Job> js;
          for (const auto& ls : rec->store.lastSeq()) {  // flux absents du resume : depuis le début
            Job j;
            j.session = session;
            j.stream = ls.first;
            auto r = cl.resume.find(ls.first);
            j.fromSeq = r == cl.resume.end() ? 1 : r->second + 1;
            js.push_back(j);
          }
          for (auto& j : cl.jobs) js.push_back(j);  // fetch déjà reçus : après
          cl.jobs.swap(js);
        }
      }
    }
    const std::string status = statusText();
    for (auto c : fresh) send(c, status);
    if (o.onWelcome)  // après le status (T16 : dernier curseur aux abonnés de « cursor »)
      for (auto c : fresh) o.onWelcome(c);
    // status à tous : changement d'état ; hausse de order_refused au plus toutes les statusMinNs
    uint64_t refused = 0;
    bool changed = dirty;
    if (rec && rec->active) {
      for (const auto& rs : rec->recipe->streams()) refused += rs.orderRefused;
      changed = rec->recipe->takeChanged() || changed;  // flux, fix, estime, simulé
    }
    const std::string jn = rec ? rec->store.journalName() : std::string();
    const bool journalChanged = jn != lastJournalName;
    if (changed || journalChanged || (refused > lastRefused && now - lastStatus >= o.statusMinNs)) {
      broadcast("status", status);
      lastStatus = now;
      lastRefused = refused;
      lastJournalName = jn;
    }
    for (const auto& b : batches) broadcast("soundings", b);
    if (rec && rec->active && now - lastJournalMsg >= o.journalEveryNs && !jn.empty()) {
      c2::Journal jm;
      jm.session = session;
      jm.name = jn;
      jm.records = rec->store.records();
      broadcast("journal", c2::Encode(jm));
      lastJournalMsg = now;
    }
    serveContacts();
    if (rec) serveJobs();
  }

  void run() {
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(m);
        cv.wait_for(lk, std::chrono::milliseconds(kTickMs), [&] { return stopReq; });
        if (stopReq) break;
      }
      std::lock_guard<std::mutex> lk(recM);
      step(false);
    }
  }

  // recM tenu ; la session précédente (terminée) n'est remplacée que si l'ouverture réussit
  bool openRecording(const ServiceOptions& ro) {
    auto r = std::make_unique<Rec>();
    r->o = ro;
    r->o.recipe.sessionSimulated = ro.raw.simulated;
    bool pingSonar = false;  // T19d : pings des sonars au protocole Ping lus par OpenSonar
    if (ro.replay) {
      for (const auto& src : ro.replay->sources) pingSonar = pingSonar || io::IsPingEncoding(src.encoding);
    } else {
      for (const auto& c : ro.connections) pingSonar = pingSonar || io::IsPing(c.format);
    }
    r->o.recipe.sonarPings = pingSonar;
    r->recipeId = DirectRecipeId(r->o.recipe);
    if (ro.replay) {
      r->sources = ro.replay->sources;
      r->recipe = std::make_unique<process::DirectRecipe>(r->o.recipe, r->sources, [](int64_t t) { return t; });
    } else {
      for (const auto& c : ro.connections)
        r->sources.push_back({c.name, io::TransportText(c), io::FormatEncoding(c.format)});
      io::Acquisition& acq = r->acq;
      r->recipe = std::make_unique<process::DirectRecipe>(
          r->o.recipe, r->sources, [&acq](int64_t mono) { return acq.recorder().utcNs(mono); });
    }
    process::DirectRecipe* rp = r->recipe.get();
    std::string e;
    std::string sid = ro.raw.sessionId;
    if (ro.replay) {
      if (sid.empty()) sid = bathycore::util::Uuid::Random().str();
      if (ro.journalDir.empty()) e = Tr("journal : ouverture impossible");
    } else if (!r->acq.start(ro.raw, ro.connections,
                             [rp](int conn, int64_t mono, std::string_view s) { rp->onSentence(conn, mono, s); },
                             &r->o.forward)) {
      e = r->acq.error();
    } else {
      sid = r->acq.recorder().sessionId();
    }
    if (e.empty()) {
      StoreOptions so;
      so.dir = ro.journalDir.empty() ? ro.raw.dir : ro.journalDir;
      so.session = sid;
      so.hbVersion = ro.raw.hbVersion;
      so.hydrosimSession = ro.raw.hydrosimSession;
      so.recipe = r->recipeId;
      so.recipeJson = DirectRecipeJson(r->o.recipe);
      so.simulated = ro.raw.simulated;
      // nom du journal : heure du début de session du brut, comme le rejeu (et non celle de la première sonde)
      if (!ro.replay) so.nameUs = r->acq.recorder().startUtcNs() / 1000;
      so.batchNs = ro.batchNs;
      so.memoryNs = ro.memoryNs;
      if (!r->store.open(so, e)) {
        if (e.empty()) e = Tr("journal : ouverture impossible");
        r->acq.stop();
      }
    }
    if (e.empty() && pingSonar) {
      Rec* rr = r.get();
      r->sonar = std::make_shared<OpenSonar>(
          *r->recipe, [rr] { return rr->clock(); },
          [this, sid](LiveProductUpdate u, LiveProductResult* res) {
            std::lock_guard<std::mutex> lk(recM);
            return updateLive(sid, std::move(u), res);
          });
      OpenSonarSetup os;
      os.session = sid;
      os.simulated = ro.raw.simulated;
      os.sources = r->sources;
      os.recipe = r->o.recipe;
      r->sonar->start(os);
    }
    if (e.empty() && ro.replay) {
      std::vector<io::ConnectionConfig> names;  // filtres du renvoi : connexions du brut
      for (const auto& src : r->sources) {
        io::ConnectionConfig c;
        c.name = src.name;
        names.push_back(c);
      }
      if (ro.forward.enabled) r->fwd.start(ro.forward, names);
      r->progress = ro.replay->startUtcNs;
      Rec* rr = r.get();
      r->feeder = std::thread([rr] { rr->feed(); });
    }
    if (!e.empty()) {
      std::lock_guard<std::mutex> lk(m);
      err = e;
      return false;
    }
    r->active = true;
    r->startUs = ro.replay ? ro.replay->startUtcNs / 1000 : r->acq.recorder().utcNs(MonoNs()) / 1000;
    rec = std::move(r);
    products.clear();  // produits d'imagerie de la session précédente
    catalog.clear();
    live.clear();
    sets.clear();
    lastJournalMsg = 0;
    lastStatus = 0;
    lastRefused = 0;
    std::lock_guard<std::mutex> lk(m);
    err.clear();
    statusDirty = true;
    return true;
  }

  // Fil des sonars ouverts arrêté **avant** de prendre recM (ses envois le prennent) : appelé avant closeRecording
  void haltSonar() {
    std::shared_ptr<OpenSonar> sn;
    {
      std::lock_guard<std::mutex> lk(recM);
      if (rec && rec->active) sn = rec->sonar;
    }
    if (sn) sn->stop();
  }

  // recM tenu ; haltSonar appelé avant
  bool closeRecording() {
    if (!rec || !rec->active) return true;
    Rec& r = *rec;
    // connexions (ou lecture du rejeu) arrêtées d'abord (plus de phrase), puis dernières sondes, lots, rejeux en
    // cours, session_end
    r.stopFeeder();
    r.fwd.stop();
    const bool acqOk = r.o.replay ? true : r.acq.stop(&r.files);
    if (r.sonar) {  // derniers pings, mosaïques en direct finies (recM tenu : forme interne de l'envoi)
      const std::string sid = r.store.session();
      r.sonar->finish([this, sid](LiveProductUpdate u, LiveProductResult* res) {
        return updateLive(sid, std::move(u), res);
      });
    }
    step(true);
    r.active = false;
    for (int i = 0; i < 100 && serveJobs(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    c2::SessionEnd se;
    se.session = r.store.session();
    se.records = r.store.records();
    se.recipe = r.recipeId;
    broadcast(std::string(), c2::Encode(se));
    std::string e;
    const bool storeOk = r.store.close(e);
    std::lock_guard<std::mutex> lk(m);
    statusDirty = true;
    if (!storeOk && err.empty()) err = Format(Tr("journal : {0}"), {e});
    if (!acqOk && err.empty()) err = r.acq.error();
    return acqOk && storeOk;
  }
};

Service::Service() : d_(std::make_unique<Impl>()) {}
Service::~Service() { stop(); }

bool Service::start(const ServiceOptions& o) {
  stop();
  d_ = std::make_unique<Impl>();
  Impl& d = *d_;
  d.o = o;
  net::WsServer::Options wo;
  wo.address = o.wsAddress;
  wo.port = o.wsPort;
  wo.maxQueueBytes = o.wsMaxQueueBytes;
  wo.http = o.http;
  net::WsServer::Handlers h;
  Impl* p = &d;
  h.onOpen = [p](net::WsServer::ClientId c, const net::WsPeer& peer) {
    std::lock_guard<std::mutex> lk(p->m);
    p->clients[c].peer = peer;
    ++p->st.clients;
  };
  h.onMessage = [p](net::WsServer::ClientId c, net::WsMessage&& msg) { p->onMessage(c, std::move(msg)); };
  h.onClose = [p](net::WsServer::ClientId c) {
    {
      std::lock_guard<std::mutex> lk(p->m);
      p->clients.erase(c);
      if (p->st.clients) --p->st.clients;
    }
    if (p->o.onClientClosed) p->o.onClientClosed(c);
  };
  if (o.recordAtStart) {
    std::lock_guard<std::mutex> lk(d.recM);
    if (!d.openRecording(o)) return false;
  }
  std::string e;
  if (!d.ws.start(wo, h, e)) {
    d.haltSonar();
    {
      std::lock_guard<std::mutex> lk(d.recM);
      d.closeRecording();
    }
    std::lock_guard<std::mutex> lk(d.m);
    d.err = Format(Tr("WebSocket : {0}"), {e});
    return false;
  }
  d.running = true;
  d.th = std::thread([p] { p->run(); });
  return true;
}

void Service::setSignalKToken(const std::string& connection, const std::string& token) {
  Impl& d = *d_;
  std::lock_guard<std::mutex> lk(d.recM);
  for (auto& c : d.o.connections)
    if (c.name == connection) c.token = token;
  if (!d.rec) return;
  for (auto& c : d.rec->o.connections)
    if (c.name == connection) c.token = token;
  d.rec->acq.setToken(connection, token);
}

bool Service::startRecording(const ServiceOptions* o) {
  Impl& d = *d_;
  if (!d.running) return false;
  std::lock_guard<std::mutex> lk(d.recM);
  if (d.rec && d.rec->active) return true;
  if (o) {
    d.o.raw = o->raw;
    d.o.connections = o->connections;
    d.o.forward = o->forward;
    d.o.recipe = o->recipe;
    d.o.journalDir = o->journalDir;
    d.o.batchNs = o->batchNs;
    d.o.memoryNs = o->memoryNs;
  }
  return d.openRecording(d.o);
}

bool Service::stopRecording() {
  Impl& d = *d_;
  d.haltSonar();
  std::lock_guard<std::mutex> lk(d.recM);
  return d.closeRecording();
}

bool Service::recording() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec && d_->rec->active;
}

bool Service::replayFinished() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec && d_->rec->o.replay && d_->rec->feedDone.load();
}

std::string Service::replayError() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  if (!d_->rec) return std::string();
  std::lock_guard<std::mutex> lk2(d_->rec->feedM);
  return d_->rec->feedErr;
}

bool Service::stop() {
  if (!d_ || !d_->running) return d_ ? error().empty() : true;
  Impl& d = *d_;
  {
    std::lock_guard<std::mutex> lk(d.m);
    d.stopReq = true;
  }
  d.cv.notify_all();
  if (d.th.joinable()) d.th.join();
  d.haltSonar();
  {
    std::lock_guard<std::mutex> lk(d.recM);
    d.closeRecording();
  }
  // files d'envoi vidées (≤ 2 s) avant de fermer
  for (int i = 0; i < 200; ++i) {
    bool empty = true;
    {
      std::lock_guard<std::mutex> lk(d.m);
      for (const auto& kv : d.clients)
        if (d.ws.queued(kv.first)) empty = false;
    }
    if (empty) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  d.ws.stop();
  std::lock_guard<std::mutex> lk(d.m);
  d.running = false;
  return d.err.empty();
}

bool Service::running() const { return d_ && d_->running; }

std::string Service::error() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->err;
}

bool Service::sendTo(uint64_t client, const std::string& text) { return d_->ws.sendText(client, text); }

bool Service::setProducts(const std::string& session, std::vector<std::shared_ptr<const ImageryProduct>> list) {
  Impl& d = *d_;
  std::lock_guard<std::mutex> lk(d.recM);
  if (!d.rec || d.rec->store.session() != session) return false;
  std::map<std::string, std::string> before;
  for (const auto& p : d.products) before[p->info.id] = p->info.rev;
  d.catalog = std::move(list);
  d.mergeProducts();
  std::vector<std::shared_ptr<const ImageryProduct>> fresh;  // nouveaux ou recalculés
  for (const auto& p : d.products) {
    auto it = before.find(p->info.id);
    if (it == before.end() || it->second != p->info.rev) fresh.push_back(p);
  }
  std::lock_guard<std::mutex> lk2(d.m);
  d.statusDirty = true;
  const bool replay = d.rec->o.replay != nullptr;
  for (auto& kv : d.clients) {
    Impl::Client& cl = kv.second;
    if (!cl.hello || cl.needStatus || !cl.subs.count("tiles")) continue;  // needStatus : poussée au status
    for (const auto& p : fresh) {
      Impl::TileJob t;
      t.session = session;
      t.product = p->info.id;
      t.rev = p->info.rev;
      t.replay = replay;
      cl.tjobs.push_back(t);
    }
  }
  d.cv.notify_all();
  return true;
}

bool Service::updateLiveProduct(const std::string& session, LiveProductUpdate u, LiveProductResult* res) {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->updateLive(session, std::move(u), res);
}

// recM tenu
bool Service::Impl::updateLive(const std::string& session, LiveProductUpdate u, LiveProductResult* res) {
  Impl& d = *this;
  if (res) *res = LiveProductResult();
  if (!d.rec || d.rec->store.session() != session || u.info.id.empty()) return false;
  Impl::Live* L = nullptr;
  for (auto& x : d.live)
    if (x.p->info.id == u.info.id) L = &x;
  const bool created = L == nullptr || L->p->info.rev != u.info.rev;
  if (L && !created && L->p->info.isFinal) return false;
  if (created) {
    if (!L) {
      d.live.emplace_back();
      L = &d.live.back();
    }
    L->p = std::make_shared<ImageryProduct>();
    L->p->live = true;
    L->where.clear();
  }
  ImageryProduct& p = *L->p;
  const double oldBox[4] = {p.info.bbox[0], p.info.bbox[1], p.info.bbox[2], p.info.bbox[3]};
  const bool hadBox = p.info.hasBbox;
  // tuiles renvoyées : retirées de leur lot précédent (seq gardés : un lot peut devenir vide)
  for (const auto& t : u.tiles) {
    auto w = L->where.find({t.x, t.y});
    if (w == L->where.end()) continue;
    ImageryProduct::Batch& b = p.batches[static_cast<size_t>(w->second - 1)];
    for (size_t k = 0; k < b.refs.size(); ++k)
      if (b.refs[k].x == t.x && b.refs[k].y == t.y) {
        p.bytes -= b.z[k].size();
        b.refs.erase(b.refs.begin() + static_cast<std::ptrdiff_t>(k));
        b.z.erase(b.z.begin() + static_cast<std::ptrdiff_t>(k));
        break;
      }
    for (size_t k = 0; k < b.refs.size(); ++k) b.refs[k].bin = static_cast<int>(k) + 1;
    if (!b.refs.empty()) BatchBounds(b, p.info.level);
  }
  const int64_t first = static_cast<int64_t>(p.batches.size()) + 1;
  const int level = u.info.level;
  for (size_t k = 0; k < u.tiles.size(); k += bathycore::c2::kMaxTilesPerMessage) {
    ImageryProduct::Batch b;
    const size_t end = std::min(u.tiles.size(), k + bathycore::c2::kMaxTilesPerMessage);
    const int64_t seq = static_cast<int64_t>(p.batches.size()) + 1;
    for (size_t t = k; t < end; ++t) {
      b.refs.push_back({u.tiles[t].x, u.tiles[t].y, static_cast<int>(t - k) + 1});
      p.bytes += u.tiles[t].z.size();
      b.z.push_back(std::move(u.tiles[t].z));
      L->where[{u.tiles[t].x, u.tiles[t].y}] = seq;
    }
    BatchBounds(b, level);
    p.batches.push_back(std::move(b));
  }
  if (u.final && (p.batches.empty() || static_cast<int64_t>(p.batches.size()) < first)) {
    ImageryProduct::Batch b;  // dernier lot sans tuile : porte seulement `final`
    if (!p.batches.empty()) std::copy(p.batches.back().bbox, p.batches.back().bbox + 4, b.bbox);
    p.batches.push_back(std::move(b));
  }
  const int64_t last = static_cast<int64_t>(p.batches.size());
  p.info = u.info;
  p.info.seq = last;
  p.info.tiles = static_cast<int64_t>(L->where.size());
  p.info.isFinal = u.final;
  d.mergeProducts();
  if (res && last >= first) {
    res->firstSeq = first;
    res->lastSeq = last;
  }
  const int64_t now = MonoNs();
  const bool grew = !hadBox || !std::equal(oldBox, oldBox + 4, p.info.bbox);
  std::lock_guard<std::mutex> lk2(d.m);
  if (created || u.final || (grew && now - d.liveStatusNs >= d.o.statusMinNs)) {
    d.statusDirty = true;
    d.liveStatusNs = now;
  }
  if (last >= first) {
    bool shown = false;  // remplacé par un produit de setProducts : rien à pousser
    for (const auto& x : d.products) shown = shown || x.get() == L->p.get();
    const bool replay = d.rec->o.replay != nullptr;
    for (auto& kv : d.clients) {
      Impl::Client& cl = kv.second;
      if (!shown || !cl.hello || cl.needStatus || !cl.subs.count("tiles")) continue;  // needStatus : au status
      bool pending = false;  // poussée en cours : elle prendra les nouveaux lots
      for (const auto& t : cl.tjobs)
        pending = pending || (t.product == p.info.id && t.req < 0 && t.rev == p.info.rev && t.session == session);
      if (pending) continue;
      Impl::TileJob t;
      t.session = session;
      t.product = p.info.id;
      t.rev = p.info.rev;
      t.next = created ? 1 : first;
      t.replay = replay;
      cl.tjobs.push_back(t);
    }
  }
  d.cv.notify_all();
  return true;
}

std::shared_ptr<OpenSonar> Service::openSonar() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->sonar : nullptr;
}

int64_t Service::replayClockNs() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  const auto& r = d_->rec;
  return r && r->active && r->o.replay ? r->progress.load() : -1;
}

std::vector<std::shared_ptr<const ImageryProduct>> Service::products() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->products;
}

bool Service::readProduct(const std::string& id, const std::function<void(const ImageryProduct&)>& f) const {
  std::lock_guard<std::mutex> lk(d_->recM);
  for (const auto& p : d_->products)
    if (p->info.id == id) {
      f(*p);
      return true;
    }
  return false;
}

void Service::setContacts(std::vector<ContactSetPtr> list) {
  std::lock_guard<std::mutex> lk(d_->recM);
  if (list == d_->contacts) return;
  d_->contacts = std::move(list);
  std::lock_guard<std::mutex> lk2(d_->m);
  d_->statusDirty = true;
  d_->cv.notify_all();
}

std::map<std::string, int64_t> Service::contactsSent() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->csent;
}

bool Service::tilesPending() const {
  std::lock_guard<std::mutex> lk(d_->m);
  for (const auto& kv : d_->clients)
    if (!kv.second.tjobs.empty() || !kv.second.sjobs.empty()) return true;
  return false;
}

bool Service::setSoundingSets(const std::string& session, std::vector<std::shared_ptr<const SoundingSet>> list) {
  Impl& d = *d_;
  std::lock_guard<std::mutex> lk(d.recM);
  if (!d.rec || d.rec->store.session() != session) return false;
  std::set<int> before;
  for (const auto& set : d.sets)
    for (const auto& st : set->streams) before.insert(st.info.id);
  d.sets = std::move(list);
  std::set<int> fresh;  // nouveaux flux (un journal recalculé a de nouveaux identifiants)
  for (const auto& set : d.sets)
    for (const auto& st : set->streams)
      if (!before.count(st.info.id)) fresh.insert(st.info.id);
  std::lock_guard<std::mutex> lk2(d.m);
  d.statusDirty = true;
  for (auto& kv : d.clients) {
    Impl::Client& cl = kv.second;
    if (!cl.hello || cl.needStatus) continue;  // needStatus : poussée au status
    d.queueSetPush(cl, session, std::map<int, int64_t>(), &fresh);
  }
  d.cv.notify_all();
  return true;
}

std::vector<std::shared_ptr<const SoundingSet>> Service::soundingSets() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->sets;
}

void Service::publish(const std::string& topic, const std::string& text) { d_->broadcast(topic, text); }

std::vector<uint64_t> Service::subscribers(const std::string& topic) const {
  const auto ids = d_->subscribed(topic);
  return std::vector<uint64_t>(ids.begin(), ids.end());
}

int Service::wsPort() const { return d_->ws.port(); }

std::string Service::session() const { return d_->currentSession(); }

std::vector<std::string> Service::journalFiles() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->store.journalFiles() : std::vector<std::string>();
}

std::vector<process::RecipeStream> Service::streams() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->streams() : std::vector<process::RecipeStream>();
}

process::RecipeCounters Service::recipeCounters() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->counters() : process::RecipeCounters();
}

process::RecipeNav Service::recipeNav() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->nav() : process::RecipeNav();
}

process::RecipeClock Service::recipeClock() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->clock() : process::RecipeClock();
}

process::RecipeGnss Service::recipeGnss() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->gnss() : process::RecipeGnss();
}

process::RecipeGnssSummary Service::recipeGnssSummary() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->gnssSummary() : process::RecipeGnssSummary();
}

std::vector<process::RecipePathOffset> Service::pathOffsets() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->pathOffsets() : std::vector<process::RecipePathOffset>();
}

process::RecipeOptions Service::recipeOptions() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->recipe->options() : process::RecipeOptions();
}

std::vector<process::RecipeSource> Service::recipeSources() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->sources : std::vector<process::RecipeSource>();
}

std::vector<io::ConnectionStatus> Service::connections() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->acq.status() : std::vector<io::ConnectionStatus>();
}

io::ForwardStatus Service::forwardStatus() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  if (!d_->rec) return io::ForwardStatus();
  return d_->rec->o.replay ? d_->rec->fwd.status() : d_->rec->acq.forwardStatus();
}

std::vector<io::RawFileInfo> Service::rawFiles() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  if (!d_->rec) return {};
  return d_->rec->active ? d_->rec->acq.recorder().files() : d_->rec->files;
}

int64_t Service::sessionStartUs() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec ? d_->rec->startUs : 0;
}

bool Service::simulated() const {
  std::lock_guard<std::mutex> lk(d_->recM);
  return d_->rec && (d_->rec->o.raw.simulated || d_->rec->recipe->simulated());
}

ServiceStats Service::stats() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->st;
}

bool ReplayGnssSummary(const ReplayFeed& feed, const process::RecipeOptions& recipe,
                       process::RecipeGnssSummary& out, std::string& err) {
  out = process::RecipeGnssSummary();
  err.clear();
  process::DirectRecipe r(recipe, feed.sources, [](int64_t t) { return t; });
  std::vector<Sounding> s;
  int64_t last = feed.startUtcNs;
  std::string e;
  const bool read = feed.forEach(
      [&](int conn, int64_t utc, std::string_view sentence) {
        r.onSentence(conn, utc, sentence);
        last = std::max(last, utc);
        s.clear();
        r.poll(last, s);  // sondes résolues au même instant que dans ReplayToJournal : mêmes périodes d'estime
        return true;
      },
      e);
  if (read) {
    s.clear();
    r.poll(last + (int64_t(1) << 50), s);
  }
  out = r.gnssSummary();
  if (!read) err = e;
  return read;
}

bool ReplayNavigation(const ReplayFeed& feed, const process::RecipeOptions& recipe, bool simulated, int64_t navStepNs,
                      ReplayNavigationResult& out, std::string& err) {
  out = ReplayNavigationResult();
  err.clear();
  process::RecipeOptions ro = recipe;
  ro.sessionSimulated = simulated;
  ro.navTrackNs = navStepNs;
  process::DirectRecipe r(ro, feed.sources, [](int64_t t) { return t; });
  int64_t last = feed.startUtcNs;
  std::string e;
  const bool read = feed.forEach(
      [&](int conn, int64_t utc, std::string_view sentence) {
        ++out.sentences;
        r.onSentence(conn, utc, sentence);
        last = std::max(last, utc);
        r.poll(last, out.soundings);  // mêmes instants que ReplayToJournal : mêmes sondes
        r.pollNav(last, out.nav);
        return true;
      },
      e);
  if (read) {
    r.poll(last + (int64_t(1) << 50), out.soundings);
    r.pollNav(last + (int64_t(1) << 50), out.nav);
  }
  out.streams = r.streams();
  out.simulated = simulated || r.simulated();
  out.gnss = r.gnss();
  out.navSources = r.nav();
  out.clock = r.clock();
  if (!read) err = e;
  return read;
}

bool ReplayToJournal(const ReplayFeed& feed, const process::RecipeOptions& recipe, const StoreOptions& store,
                     ReplayJournalResult& result, std::string& err) {
  result = ReplayJournalResult();
  err.clear();
  process::RecipeOptions ro = recipe;
  ro.sessionSimulated = store.simulated;
  process::DirectRecipe r(ro, feed.sources, [](int64_t t) { return t; });
  StoreOptions so = store;
  so.recipe = DirectRecipeId(ro);
  so.recipeJson = DirectRecipeJson(ro);
  SoundingStore st;
  if (!st.open(so, err)) return false;
  std::vector<Sounding> s;
  std::vector<std::string> msgs;
  int64_t last = feed.startUtcNs;
  // sondes prêtes à l'heure `now` (recette), puis lots dus à l'heure `at` : comme le fil du service, mais après
  // chaque phrase (le service : toutes les 50 ms)
  const auto drain = [&](int64_t now, int64_t at, bool all) {
    s.clear();
    r.poll(now, s);
    for (auto& x : s) x.replay = true;
    st.add(s, r.streams(), at);
    msgs.clear();
    return st.tick(at, all, msgs, err);
  };
  bool ok = true;
  std::string e;
  const bool read = feed.forEach(
      [&](int conn, int64_t utc, std::string_view sentence) {
        ++result.sentences;
        r.onSentence(conn, utc, sentence);
        last = std::max(last, utc);
        if (!drain(last, last, false)) {
          ok = false;
          return false;
        }
        return true;
      },
      e);
  if (ok && read) ok = drain(last + (int64_t(1) << 50), last, true);
  std::string ce;
  const bool closed = st.close(ce);
  result.files = st.journalFiles();
  result.records = st.records();
  result.counters = r.counters();
  result.streams = r.streams();
  result.simulated = store.simulated || r.simulated();
  result.pashrVariantMissing = r.nav().pashrVariantMissing;
  result.clock = r.clock();
  result.pathOffsets = r.pathOffsets();
  result.gnss = r.gnssSummary();
  if (!read) {
    err = e;
    return false;
  }
  if (!ok) return false;
  if (!closed) {
    err = ce;
    return false;
  }
  return true;
}

}  // namespace hb::service
