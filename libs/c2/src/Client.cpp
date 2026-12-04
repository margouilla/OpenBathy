// OpenBathy - libs/c2 : client du direct de HydroBridge (contrat C2 § 4.2, § 7)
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

#include "bathycore/c2/Client.h"

#include "bathycore/net/WebSocket.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

namespace bathycore::c2 {

namespace {

// Lots reçus d'un flux : intervalles [début, fin] de seq, fusionnés
struct StreamTrack {
  std::map<int64_t, int64_t> have;  // début → fin
  int64_t maxSeq = 0;
  int64_t fetchReq = -1;  // fetch en cours pour ce flux

  bool has(int64_t s) const {
    auto it = have.upper_bound(s);
    if (it == have.begin()) return false;
    --it;
    return s <= it->second;
  }
  void add(int64_t s) {
    int64_t a = s, b = s;
    auto it = have.upper_bound(s);
    if (it != have.end() && it->first == s + 1) {  // colle à l'intervalle suivant
      b = it->second;
      it = have.erase(it);
    }
    if (it != have.begin()) {
      auto p = std::prev(it);
      if (p->second + 1 >= s) {  // colle à l'intervalle précédent
        a = p->first;
        b = std::max(b, p->second);
        have.erase(p);
      }
    }
    have[a] = b;
    maxSeq = std::max(maxSeq, s);
  }
  // Premier seq manquant sous maxSeq (seq à partir de 1) ; 0 s'il n'y en a pas
  int64_t firstHole() const {
    int64_t next = 1;
    for (const auto& kv : have) {
      if (kv.first > next) return next;
      next = kv.second + 1;
    }
    return next <= maxSeq ? next : 0;
  }
  // Trous restants : comptés comme perdus et marqués reçus (plus redemandés)
  uint64_t giveUp() {
    uint64_t n = 0;
    for (int64_t h = firstHole(); h != 0; h = firstHole()) {
      auto it = have.upper_bound(h);
      const int64_t end = it == have.end() ? maxSeq : it->first - 1;
      for (int64_t s = h; s <= end; ++s) add(s);
      n += static_cast<uint64_t>(end - h + 1);
    }
    return n;
  }
};

}  // namespace

struct Client::Impl {
  mutable std::mutex m;
  std::condition_variable cv;
  ClientOptions opt;
  bool stop = true;
  std::thread th;

  // connexion en cours (fil du client)
  std::vector<std::string> outbox;
  bool closeReq = false;
  bool linkClosed = false;
  int64_t nextReq = 1;

  // état de la session
  ClientView v;
  std::vector<LiveSounding> data;
  std::map<int, StreamTrack> tracks;

  // ---- appelé sous le verrou
  void newSession(const std::string& s) {
    v.session = s;
    v.sessionEnded = false;
    v.received = v.dropped = v.lost = v.refused = 0;
    data.clear();
    tracks.clear();
    ++v.generation;
    ++v.changes;
  }

  void queueFetch(int stream, StreamTrack& t, int64_t fromSeq) {
    Fetch f;
    f.session = v.session;
    f.req = nextReq++;
    f.hasSoundings = true;
    f.stream = stream;
    f.fromSeq = fromSeq;
    t.fetchReq = f.req;
    outbox.push_back(Encode(f));
    ++v.fetches;
    cv.notify_all();
  }

  void fail(const std::string& e) {
    v.error = e;
    closeReq = true;
    cv.notify_all();
  }

  void onSoundings(const util::Json& j) {
    Soundings b;
    std::string err;
    if (!Decode(j, b, err)) {
      ++v.refused;
      v.error = err;
      return;
    }
    if (b.session != v.session) return;  // autre session : status suit
    StreamTrack& t = tracks[b.stream];
    if (t.has(b.seq)) return;  // déjà reçu (direct et rejeu mêlés)
    const int64_t before = t.maxSeq;
    t.add(b.seq);
    std::vector<model::Sounding> s;
    ToSoundings(b, s);
    for (const auto& x : s) {
      LiveSounding l;
      l.t_us = x.t_us;
      l.lat = x.lat;
      l.lon = x.lon;
      l.z = x.z;
      l.flags = static_cast<uint8_t>(static_cast<int>(x.state) | (x.simulated ? 4 : 0) | (x.deadReckoning ? 8 : 0));
      l.fix = x.fix;
      l.stream = x.stream;
      l.thu = x.thu;
      l.tvu = x.tvu;
      data.push_back(l);
    }
    v.received += s.size();
    if (data.size() > opt.maxSoundings) {  // les plus anciennes reçues retirées (par dixième)
      const size_t cut = std::max(data.size() - opt.maxSoundings, opt.maxSoundings / 10);
      data.erase(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(std::min(cut, data.size())));
      v.dropped += cut;
      ++v.generation;
    }
    ++v.changes;
    // trou de seq en direct : fetch depuis le premier manquant
    if (!b.replay && b.seq > before + 1 && t.fetchReq < 0) queueFetch(b.stream, t, t.firstHole());
  }

  void onText(const std::string& text) {
    util::Json j;
    std::string type, err;
    bool major = false;
    std::lock_guard<std::mutex> lk(m);
    if (!ParseEnvelope(text, j, type, major, err)) {
      v.error = "message illisible : " + err;
      return;
    }
    if (!major) {
      v.state = LinkState::Incompatible;
      v.incompatible = j["proto"].str();
      fail("version de protocole incompatible (" + v.incompatible + ")");
      return;
    }
    if (type == "status") {
      Status st;
      if (!Decode(j, st, err)) {
        v.error = err;
        return;
      }
      if (st.session != v.session) newSession(st.session);
      // journal tenu à jour par les messages journal entre deux status
      v.status = st;
      v.hasStatus = true;
      v.everConnected = true;
      v.state = LinkState::Connected;
      v.incompatible.clear();
      ++v.changes;
    } else if (type == "soundings") {
      onSoundings(j);
    } else if (type == "journal") {
      Journal jr;
      Decode(j, jr, err);
      if (jr.session == v.session && v.hasStatus) {
        v.status.hasJournal = true;
        v.status.journalName = jr.name;
        v.status.journalRecords = jr.records;
      }
    } else if (type == "session_end") {
      SessionEnd se;
      Decode(j, se, err);
      if (se.session == v.session) {
        v.sessionEnded = true;
        ++v.changes;
      }
    } else if (type == "fetch_end") {
      FetchEnd fe;
      Decode(j, fe, err);
      for (auto& kv : tracks) {
        if (kv.second.fetchReq != fe.req) continue;
        kv.second.fetchReq = -1;
        v.lost += kv.second.giveUp();  // ce que le service n'a pas pu rendre
      }
    } else if (type == "error") {
      Error e;
      Decode(j, e, err);
      v.error = e.message.empty() ? e.code : e.message;
      if (e.code == "proto") {
        v.state = LinkState::Incompatible;
        fail(v.error);
      }
      if (e.req >= 0)
        for (auto& kv : tracks)
          if (kv.second.fetchReq == e.req) kv.second.fetchReq = -1;
    }
    // autres types (tiles, contacts…) : ignorés (§ 4.1)
  }

  std::string helloText() {
    Hello h;
    h.from = opt.from;
    h.version = opt.version;
    h.client = opt.clientId;
    h.subscribe = opt.subscribe;
    if (!v.session.empty()) {
      h.hasResume = true;
      h.resumeSession = v.session;
      for (const auto& kv : tracks) h.resumeSoundings[kv.first] = kv.second.maxSeq;
    } else if (!opt.resumeSession.empty()) {  // reprise d'une session connue avant le lancement : tout depuis le seq 1
      h.hasResume = true;
      h.resumeSession = opt.resumeSession;
    }
    return Encode(h);
  }

  bool waitStop(int ms) {
    std::unique_lock<std::mutex> lk(m);
    cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return stop; });
    return stop;
  }

  void run() {
    for (;;) {
      ClientOptions o;
      {
        std::lock_guard<std::mutex> lk(m);
        if (stop) break;
        o = opt;
        if (v.state != LinkState::Incompatible) v.state = LinkState::Connecting;
        outbox.clear();
        closeReq = linkClosed = false;
        ++v.changes;
      }
      net::WsClient ws;
      net::WsClient::Handlers h;
      h.onMessage = [this](net::WsMessage&& msg) {
        if (msg.binary) {  // aucun type à données jointes demandé : connexion fermée (§ 4.4)
          std::lock_guard<std::mutex> lk(m);
          fail("message binaire inattendu");
          return;
        }
        onText(msg.data);
      };
      h.onClose = [this] {
        std::lock_guard<std::mutex> lk(m);
        linkClosed = true;
        cv.notify_all();
      };
      std::string err;
      if (!ws.connect(o.host, o.port, kPath, o.connectTimeoutMs, std::move(h), err)) {
        {
          std::lock_guard<std::mutex> lk(m);
          if (v.state != LinkState::Incompatible) v.state = LinkState::Disconnected;
          v.error = o.host + ":" + std::to_string(o.port) + " : " + err;
          ++v.changes;
        }
        if (waitStop(o.retryMs)) break;
        continue;
      }
      {
        std::lock_guard<std::mutex> lk(m);
        ++v.connects;
        ++v.hellos;
        v.lastHello = helloText();
        outbox.insert(outbox.begin(), v.lastHello);
        // trous laissés par une connexion perdue pendant un fetch : redemandés après le hello
        for (auto& kv : tracks) {
          kv.second.fetchReq = -1;
          if (const int64_t hole = kv.second.firstHole()) queueFetch(kv.first, kv.second, hole);
        }
      }
      for (;;) {
        std::vector<std::string> out;
        {
          std::unique_lock<std::mutex> lk(m);
          cv.wait_for(lk, std::chrono::milliseconds(200),
                      [&] { return stop || closeReq || linkClosed || !outbox.empty(); });
          if (stop || closeReq || linkClosed) break;
          out.swap(outbox);
        }
        bool sent = true;
        for (const auto& t : out) sent = sent && ws.sendText(t);
        if (!sent) break;
      }
      ws.close();
      bool quit = false;
      {
        std::lock_guard<std::mutex> lk(m);
        quit = stop;
        if (v.state != LinkState::Incompatible) v.state = LinkState::Disconnected;
        if (v.error.empty()) v.error = "connexion perdue";
        ++v.changes;
      }
      if (quit || waitStop(o.retryMs)) break;
    }
  }
};

Client::Client() : d_(std::make_shared<Impl>()) {}
Client::~Client() { stop(); }

void Client::start(const ClientOptions& o) {
  stop();
  {
    std::lock_guard<std::mutex> lk(d_->m);
    d_->opt = o;
    d_->stop = false;
    d_->v.state = LinkState::Connecting;
    d_->v.error.clear();
    d_->v.everConnected = false;
    d_->v.connects = d_->v.hellos = d_->v.fetches = 0;
    ++d_->v.changes;
  }
  auto d = d_;
  d_->th = std::thread([d] { d->run(); });
}

void Client::stop() {
  {
    std::lock_guard<std::mutex> lk(d_->m);
    d_->stop = true;
  }
  d_->cv.notify_all();
  if (d_->th.joinable()) d_->th.join();
  std::lock_guard<std::mutex> lk(d_->m);
  d_->v.state = LinkState::Stopped;
  ++d_->v.changes;
}

bool Client::running() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return !d_->stop;
}

ClientView Client::view() const {
  std::lock_guard<std::mutex> lk(d_->m);
  ClientView v = d_->v;
  v.count = d_->data.size();
  return v;
}

uint64_t Client::copy(uint64_t generation, size_t from, std::vector<LiveSounding>& out) const {
  std::lock_guard<std::mutex> lk(d_->m);
  if (generation != d_->v.generation) from = 0;
  out.clear();
  if (from < d_->data.size())
    out.assign(d_->data.begin() + static_cast<std::ptrdiff_t>(from), d_->data.end());
  return d_->v.generation;
}

uint64_t Client::copyReceived(uint64_t from, std::vector<LiveSounding>& out, std::string* session,
                              uint64_t* missed) const {
  std::lock_guard<std::mutex> lk(d_->m);
  out.clear();
  const uint64_t total = d_->v.received;
  const uint64_t first = total - std::min<uint64_t>(total, d_->data.size());  // numéro de data[0]
  if (missed) *missed = from < first ? first - from : 0;
  if (from < first) from = first;
  if (from < total)
    out.assign(d_->data.begin() + static_cast<std::ptrdiff_t>(from - first), d_->data.end());
  if (session) *session = d_->v.session;
  return total;
}

void Client::clear() {
  std::lock_guard<std::mutex> lk(d_->m);
  d_->data.clear();
  ++d_->v.generation;
  ++d_->v.changes;
}

}  // namespace bathycore::c2
