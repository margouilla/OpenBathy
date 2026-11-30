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

#include "service/SoundingStore.h"

#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"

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

namespace {

constexpr int64_t kTickMs = 50;
constexpr int kReplayPerTick = 400;  // lots renvoyés au plus par passage du fil (tous clients)

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::string DirectRecipeJson(const process::RecipeOptions& o) {
  bathycore::util::JsonWriter j;
  j.beginObject().key("name").value("direct").key("version").value("0.1");
  j.key("paths").beginArray().value("DPT").value("DBT").endArray();
  j.key("path_window_s").value(double(o.pathWindowNs) * 1e-9);
  j.key("position").value("interpolation");
  j.key("position_wait_s").value(double(o.positionWaitNs) * 1e-9);
  j.key("max_fix_gap_s").value(double(o.maxFixGapNs) * 1e-9);
  j.key("dr_max_s").value(double(o.drMaxNs) * 1e-9);
  j.key("time").value("reception");
  j.key("zref").value("surface");
  j.key("transducer_depth_m").beginObject();
  for (const auto& kv : o.transducerDepth) j.key(kv.first).value(kv.second);
  j.endObject().endObject();
  return j.str();
}

std::string DirectRecipeId(const process::RecipeOptions& o) {
  return "direct-0.1-" + bathycore::util::Sha256::OfString(DirectRecipeJson(o)).substr(0, 16);
}

struct Service::Impl {
  struct Job {
    int stream = 0;
    int64_t fromSeq = -1, fromT = -1;
    int64_t req = -1;  // -1 : resume (pas de fetch_end)
    bool resolved = false;
    int64_t next = 1, last = 0;
    bool endOnly = false;  // fetch_end seul (fetch sans soundings)
  };
  struct Client {
    bool hello = false;
    bool needStatus = false;
    std::set<std::string> subs;
    bool hasResume = false;
    std::string resumeSession;
    std::map<int, int64_t> resume;
    std::deque<Job> jobs;
  };

  ServiceOptions o;
  io::Acquisition acq;
  std::unique_ptr<process::DirectRecipe> recipe;
  SoundingStore store;
  net::WsServer ws;
  std::string recipeId;

  mutable std::mutex m;  // clients, stats, err, store (lu par les accesseurs)
  std::condition_variable cv;
  std::map<net::WsServer::ClientId, Client> clients;
  ServiceStats st;
  std::string err;
  bool stopReq = false;
  bool running = false;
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
      refuse("invalid", "message binaire inattendu", -1, true);
      return;
    }
    bathycore::util::Json j;
    std::string type, e;
    bool major = false;
    if (!c2::ParseEnvelope(msg.data, j, type, major, e)) {
      refuse("invalid", "message illisible : " + e, -1, false);
      return;
    }
    if (!major) {
      refuse("proto", "version de protocole non prise en charge (" + j["proto"].str() + ") ; ce service parle " +
                          c2::kProto, -1, true);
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
      if (f.session != store.session()) {
        refuse("session", "session inconnue : " + f.session, f.req, false);
        return;
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it == clients.end() || !it->second.hello) {
        refuse("invalid", "hello attendu avant fetch", f.req, false);
        return;
      }
      Job job;
      job.req = f.req;
      if (f.hasSoundings) {
        job.stream = f.stream;
        job.fromSeq = f.fromSeq;
        job.fromT = f.fromSeq >= 0 ? -1 : f.fromT;
      } else {
        job.endOnly = true;  // tiles / contacts : pas encore servis
      }
      it->second.jobs.push_back(job);
      ++st.fetches;
      cv.notify_all();
      return;
    }
    refuse("refused", "message refusé : ce service n'accepte que hello et fetch (lecture seule)", j["req"].integer(-1),
           false);
  }

  // ---- fil du service
  std::string statusText() {
    c2::Status s;
    s.hbVersion = o.raw.hbVersion;
    s.host = o.raw.hostId;
    s.session = store.session();
    s.simulated = recipe->simulated();
    s.state = o.raw.simulated ? "simulation" : "live";
    for (size_t i = 0; i < o.connections.size(); ++i)
      s.sources.push_back({static_cast<int>(i) + 1, o.connections[i].name + " (" + io::TransportText(o.connections[i]) + ")",
                           recipe->sourceSimulated(static_cast<int>(i))});
    const process::RecipeGnss g = recipe->gnss();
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
    for (const auto& rs : recipe->streams()) {
      if (!rs.active) continue;
      c2::StatusStream x;
      x.id = rs.id;
      x.sensor = rs.sensor;
      x.zref = "surface";
      x.rateHz = rs.rateHz;
      x.simulated = rs.simulated;
      x.orderRefused = rs.orderRefused;
      s.streams.push_back(x);
    }
    const std::string jn = store.journalName();
    if (!jn.empty()) {
      s.hasJournal = true;
      s.journalName = jn;
      s.journalRecords = store.records();
    }
    return c2::Encode(s);
  }

  void resolve(Job& j) {
    if (j.resolved) return;
    j.resolved = true;
    if (j.endOnly) {
      j.next = 1;
      j.last = 0;
      return;
    }
    store.range(j.stream, j.fromSeq, j.fromT, j.next, j.last);
  }

  // Une passe : rend vrai s'il reste du rejeu à servir
  bool serveJobs() {
    int budget = kReplayPerTick;
    bool more = false;
    std::vector<net::WsServer::ClientId> ids;
    {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients)
        if (!kv.second.jobs.empty() && !kv.second.needStatus) ids.push_back(kv.first);
    }
    for (auto c : ids) {
      while (budget > 0 && ws.queued(c) < o.replayHighWater) {
        Job job;
        {
          std::lock_guard<std::mutex> lk(m);
          auto it = clients.find(c);
          if (it == clients.end() || it->second.jobs.empty()) break;
          Job& f = it->second.jobs.front();
          resolve(f);
          if (f.next > f.last) {
            job = f;
            it->second.jobs.pop_front();
            job.next = -1;  // fini
          } else {
            job = f;
            ++f.next;
          }
        }
        if (job.next < 0) {
          if (job.req >= 0) send(c, c2::Encode(c2::FetchEnd{job.req}));
          continue;
        }
        std::string e;
        const std::string t = store.replayText(job.stream, job.next, job.req, e);
        if (!t.empty()) {
          send(c, t);
          --budget;
          std::lock_guard<std::mutex> lk(m);
          ++st.replayed;
        }
      }
      std::lock_guard<std::mutex> lk(m);
      auto it = clients.find(c);
      if (it != clients.end() && !it->second.jobs.empty()) more = true;
    }
    return more;
  }

  void broadcast(const std::string& topic, const std::string& t) {
    std::vector<net::WsServer::ClientId> ids;
    {
      std::lock_guard<std::mutex> lk(m);
      for (const auto& kv : clients)
        if (kv.second.hello && !kv.second.needStatus && (topic.empty() || kv.second.subs.count(topic)))
          ids.push_back(kv.first);
    }
    for (auto c : ids) send(c, t);
  }

  void step(bool final) {
    const int64_t now = MonoNs();
    std::vector<Sounding> s;
    recipe->poll(final ? now + (int64_t(1) << 50) : now, s);
    store.add(s, recipe->streams(), now);
    std::vector<std::string> batches;
    std::string e;
    if (!store.tick(now, final, batches, e)) {
      std::lock_guard<std::mutex> lk(m);
      if (err.empty()) err = "journal : " + e;
    }
    // nouveaux clients : status d'abord, puis rejeu de la session reprise (resume)
    std::vector<net::WsServer::ClientId> fresh;
    {
      std::lock_guard<std::mutex> lk(m);
      st.batches += batches.size();
      for (auto& kv : clients) {
        Client& cl = kv.second;
        if (!cl.needStatus) continue;
        fresh.push_back(kv.first);
        cl.needStatus = false;
        if (cl.hasResume && cl.resumeSession == store.session()) {
          std::deque<Job> js;
          for (const auto& ls : store.lastSeq()) {  // flux absents du resume : depuis le début
            Job j;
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
    // status à tous : changement d'état ; hausse de order_refused au plus toutes les statusMinNs
    uint64_t refused = 0;
    for (const auto& rs : recipe->streams()) refused += rs.orderRefused;
    const bool changed = recipe->takeChanged();  // flux, fix, estime, simulé
    const bool journalChanged = store.journalName() != lastJournalName;
    if (changed || journalChanged || (refused > lastRefused && now - lastStatus >= o.statusMinNs)) {
      broadcast("status", status);
      lastStatus = now;
      lastRefused = refused;
      lastJournalName = store.journalName();
    }
    for (const auto& b : batches) broadcast("soundings", b);
    if (now - lastJournalMsg >= o.journalEveryNs && !store.journalName().empty()) {
      c2::Journal jm;
      jm.session = store.session();
      jm.name = store.journalName();
      jm.records = store.records();
      broadcast("journal", c2::Encode(jm));
      lastJournalMsg = now;
    }
    serveJobs();
  }

  void run() {
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(m);
        cv.wait_for(lk, std::chrono::milliseconds(kTickMs), [&] { return stopReq; });
        if (stopReq) break;
      }
      step(false);
    }
  }
};

Service::Service() : d_(std::make_unique<Impl>()) {}
Service::~Service() { stop(); }

bool Service::start(const ServiceOptions& o) {
  stop();
  d_ = std::make_unique<Impl>();
  Impl& d = *d_;
  d.o = o;
  d.o.recipe.sessionSimulated = o.raw.simulated;
  d.recipeId = DirectRecipeId(d.o.recipe);
  std::vector<process::RecipeSource> srcs;
  for (const auto& c : o.connections) srcs.push_back({c.name, io::TransportText(c)});
  io::Acquisition& acq = d.acq;
  d.recipe = std::make_unique<process::DirectRecipe>(
      d.o.recipe, srcs, [&acq](int64_t mono) { return acq.recorder().utcNs(mono); });
  process::DirectRecipe* rec = d.recipe.get();
  if (!d.acq.start(o.raw, o.connections,
                   [rec](int conn, int64_t mono, std::string_view s) { rec->onSentence(conn, mono, s); },
                   &d.o.forward)) {
    d.err = d.acq.error();
    return false;
  }
  StoreOptions so;
  so.dir = o.journalDir.empty() ? o.raw.dir : o.journalDir;
  so.session = d.acq.recorder().sessionId();
  so.hbVersion = o.raw.hbVersion;
  so.hydrosimSession = o.raw.hydrosimSession;
  so.recipe = d.recipeId;
  so.recipeJson = DirectRecipeJson(d.o.recipe);
  so.simulated = o.raw.simulated;
  so.batchNs = o.batchNs;
  so.memoryNs = o.memoryNs;
  std::string e;
  if (!d.store.open(so, e)) {
    d.err = e;
    d.acq.stop();
    return false;
  }
  net::WsServer::Options wo;
  wo.address = o.wsAddress;
  wo.port = o.wsPort;
  wo.maxQueueBytes = o.wsMaxQueueBytes;
  net::WsServer::Handlers h;
  Impl* p = &d;
  h.onOpen = [p](net::WsServer::ClientId c, const std::string&) {
    std::lock_guard<std::mutex> lk(p->m);
    p->clients[c];
    ++p->st.clients;
  };
  h.onMessage = [p](net::WsServer::ClientId c, net::WsMessage&& msg) { p->onMessage(c, std::move(msg)); };
  h.onClose = [p](net::WsServer::ClientId c) {
    std::lock_guard<std::mutex> lk(p->m);
    p->clients.erase(c);
    if (p->st.clients) --p->st.clients;
  };
  if (!d.ws.start(wo, h, e)) {
    d.err = "WebSocket : " + e;
    d.store.close(e);
    d.acq.stop();
    return false;
  }
  d.running = true;
  d.th = std::thread([p] { p->run(); });
  return true;
}

bool Service::stop() {
  if (!d_ || !d_->running) return d_ ? d_->err.empty() : true;
  Impl& d = *d_;
  {
    std::lock_guard<std::mutex> lk(d.m);
    d.stopReq = true;
  }
  d.cv.notify_all();
  if (d.th.joinable()) d.th.join();
  // connexions arrêtées d'abord (plus de phrase), puis dernières sondes, lots, rejeux en cours, session_end
  std::vector<io::RawFileInfo> files;
  const bool acqOk = d.acq.stop(&files);
  d.step(true);
  for (int i = 0; i < 100 && d.serveJobs(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  c2::SessionEnd se;
  se.session = d.store.session();
  se.records = d.store.records();
  se.recipe = d.recipeId;
  d.broadcast(std::string(), c2::Encode(se));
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
  std::string e;
  const bool storeOk = d.store.close(e);
  std::lock_guard<std::mutex> lk(d.m);
  if (!storeOk && d.err.empty()) d.err = "journal : " + e;
  if (!acqOk && d.err.empty()) d.err = d.acq.error();
  d.running = false;
  return d.err.empty();
}

bool Service::running() const { return d_ && d_->running; }

std::string Service::error() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->err;
}

int Service::wsPort() const { return d_->ws.port(); }
std::string Service::session() const { return d_->store.session(); }
std::vector<std::string> Service::journalFiles() const { return d_->store.journalFiles(); }
std::vector<process::RecipeStream> Service::streams() const {
  return d_->recipe ? d_->recipe->streams() : std::vector<process::RecipeStream>();
}
process::RecipeCounters Service::recipeCounters() const {
  return d_->recipe ? d_->recipe->counters() : process::RecipeCounters();
}
ServiceStats Service::stats() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->st;
}
io::Acquisition& Service::acquisition() { return d_->acq; }

}  // namespace hb::service
