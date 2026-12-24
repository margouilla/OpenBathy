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

  bool broken = false;  // connexion condamnée (erreur de protocole) : messages suivants ignorés

  // état de la session
  ClientView v;
  std::vector<LiveSounding> data;
  std::map<int, StreamTrack> tracks;
  // tuiles (T14e)
  std::map<std::string, StreamTrack> ptracks;   // produit → seq des messages tiles reçus
  std::map<std::string, std::string> prevRev;   // produit → version du contenu connue
  std::vector<TileBatch> tq;                    // lots en attente de takeTiles
  bool binWait = false;                         // binaires joints attendus
  Tiles pending;
  TileBatch building;
  // contacts (T19e) : gardés d'une session à l'autre
  std::map<std::string, int64_t> cseq;          // produit → dernier seq reçu
  std::vector<ContactBatch> cq;                 // messages en attente de takeContacts
  bool binContacts = false;                     // binaires attendus : vignettes d'un message contacts
  ContactBatch cbuild;
  size_t cbinAt = 0;                            // contact dont la vignette est attendue
  std::chrono::steady_clock::time_point cursorSent;  // envoi de la dernière demande cursor_at (T16)

  // ---- appelé sous le verrou
  void newSession(const std::string& s) {
    v.session = s;
    v.sessionEnded = false;
    v.received = v.dropped = v.lost = v.refused = 0;
    data.clear();
    tracks.clear();
    ptracks.clear();
    prevRev.clear();
    v.tileBatches = v.tilesReceived = v.tileBytes = v.tilesLost = 0;
    ++v.generation;
    ++v.changes;
  }

  void queueTileFetch(const std::string& product, StreamTrack& t) {
    Fetch f;
    f.session = v.session;
    f.req = nextReq++;
    f.hasTiles = true;
    f.tilesProduct = product;
    for (const auto& p : v.status.products)  // emprise du produit (§ 4.3), sinon toutes ses tuiles
      if (p.id == product && p.hasBbox) {
        f.tilesHasBbox = true;
        for (int k = 0; k < 4; ++k) f.tilesBbox[k] = p.bbox[k];
      }
    t.fetchReq = f.req;
    outbox.push_back(Encode(f));
    ++v.fetches;
    cv.notify_all();
  }

  // message tiles complet (binaires reçus)
  void onTileBatch() {
    TileBatch b = std::move(building);
    building = TileBatch();
    if (b.session != v.session) return;  // autre session : status suit
    StreamTrack& t = ptracks[b.product];
    if (t.has(b.seq)) return;  // déjà reçu (direct et rejeu mêlés)
    const int64_t before = t.maxSeq;
    t.add(b.seq);
    ++v.tileBatches;
    v.tilesReceived += b.tiles.size();
    ++v.changes;
    tq.push_back(std::move(b));
    // trou de seq : fetch de l'emprise du produit
    if (tq.back().seq > before + 1 && t.fetchReq < 0) queueTileFetch(tq.back().product, t);
  }

  void onTiles(const util::Json& j) {
    std::string err;
    if (!Decode(j, pending, err)) {  // binaires annoncés illisibles : connexion fermée, reprise par resume
      fail("tiles : " + err);
      return;
    }
    building = TileBatch();
    building.session = pending.session;
    building.product = pending.product;
    building.kind = pending.kind;
    building.seq = pending.seq;
    building.level = pending.level;
    building.isFinal = pending.isFinal;
    building.simulated = pending.simulated;
    building.replay = pending.replay;
    building.hasBbox = pending.hasBbox;
    for (int k = 0; k < 4; ++k) building.bbox[k] = pending.bbox[k];
    building.tiles.reserve(pending.tiles.size());
    if (pending.tiles.empty()) {
      onTileBatch();
    } else {
      binWait = true;
    }
  }

  void onContactBatch() {
    // dans l'ordre d'arrivée : un service dont le fichier des contacts est reparti de zéro (seq plus petit) est suivi
    cseq[cbuild.product] = cbuild.seq;
    ++v.contactMessages;
    ++v.changes;
    cq.push_back(std::move(cbuild));
    cbuild = ContactBatch();
  }

  // vignette suivante attendue à partir du contact cbinAt ; false : il n'y en a plus
  bool nextThumb() {
    while (cbinAt < cbuild.contacts.size() && cbuild.contacts[cbinAt].thumbBin == 0) ++cbinAt;
    return cbinAt < cbuild.contacts.size();
  }

  void onContacts(const util::Json& j) {
    Contacts c;
    std::string err;
    if (!Decode(j, c, err)) {
      ++v.contactsRefused;
      ++v.changes;
      bool bins = false;
      for (const util::Json& x : j["contacts"].items()) bins = bins || x["thumb"].isObject();
      if (bins)
        fail(err);  // binaires annoncés illisibles : connexion fermée, reprise par resume
      else
        v.error = err;
      return;
    }
    cbuild = ContactBatch();
    cbuild.session = c.session;
    cbuild.product = c.product;
    cbuild.seq = c.seq;
    cbuild.remove = c.remove;
    cbuild.contacts = std::move(c.contacts);
    cbuild.thumbs.resize(cbuild.contacts.size());
    cbinAt = 0;
    if (nextThumb())
      binWait = binContacts = true;
    else
      onContactBatch();
  }

  void onThumb(uint32_t bin, std::string&& payload) {
    std::string err;
    if (static_cast<int>(bin) != cbuild.contacts[cbinAt].thumbBin) {
      fail("message binaire inattendu (numéro " + std::to_string(bin) + ")");
      return;
    }
    if (!CheckThumb(payload, err)) {
      ++v.contactsRefused;
      fail("vignette illisible : " + err);
      return;
    }
    cbuild.thumbs[cbinAt++] = std::move(payload);
    if (nextThumb()) return;
    binWait = binContacts = false;
    onContactBatch();
  }

  void onBinary(const std::string& data) {
    std::lock_guard<std::mutex> lk(m);
    if (broken) return;
    if (!binWait) {  // aucun message texte n'en annonce (§ 4.4) : connexion fermée
      fail("message binaire inattendu");
      return;
    }
    uint32_t bin = 0;
    std::string payload, err;
    const size_t k = building.tiles.size();
    if (!DecodeBinary(data, bin, payload, err)) {
      fail(err);
      return;
    }
    if (binContacts) {
      onThumb(bin, std::move(payload));
      return;
    }
    if (static_cast<int>(bin) != pending.tiles[k].bin) {
      fail("message binaire inattendu (numéro " + std::to_string(bin) + ")");
      return;
    }
    std::vector<uint8_t> px;
    if (!InflateTile(payload, px)) {
      fail("tuile illisible (zlib, adler32 ou taille)");
      return;
    }
    v.tileBytes += payload.size();
    building.tiles.push_back({pending.tiles[k].x, pending.tiles[k].y, std::move(payload)});
    if (building.tiles.size() == pending.tiles.size()) {
      binWait = false;
      onTileBatch();
    }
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
    broken = true;
    binWait = binContacts = false;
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
      l.bi = x.bi;
      l.e1 = x.e1;
      l.e2 = x.e2;
      l.fkhz = x.f_khz;
      l.chan = x.chan;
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

  // réponse à la demande cursor_at en cours (sous le verrou)
  void answerCursor() {
    v.cursorPending = false;
    ++v.cursorAnswers;
    v.cursorRttMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cursorSent).count();
    v.cursorErrorCode.clear();
    v.cursorErrorReason.clear();
    v.cursorError.clear();
    ++v.changes;
  }

  void onCursor(const util::Json& j) {
    Cursor c;
    std::string err;
    if (!Decode(j, c, err)) {
      v.error = err;
      return;
    }
    if (c.req >= 0 && c.req == v.cursorReq && v.cursorPending) answerCursor();
    v.hasCursor = !c.clear;
    if (!c.clear) v.cursorSession = c.session;
    v.cursor = c;
    ++v.cursorChanges;
    ++v.changes;
  }

  void onText(const std::string& text) {
    util::Json j;
    std::string type, err;
    bool major = false;
    std::lock_guard<std::mutex> lk(m);
    if (broken) return;
    if (binWait) {  // les binaires annoncés suivent immédiatement leur message (§ 4.4)
      fail("binaires joints manquants");
      return;
    }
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
      // service au repos sans session (rien enregistré depuis son lancement) : sondes déjà reçues gardées
      if (!st.session.empty() && st.session != v.session) newSession(st.session);
      // produit recalculé (autre version du contenu) : ses lots sont de nouveau attendus depuis le seq 1
      for (const auto& p : st.products) {
        std::string& r = prevRev[p.id];
        if (!r.empty() && r != p.rev) ptracks.erase(p.id);
        r = p.rev;
      }
      // produit retiré : s'il revient, même identique, ses lots sont de nouveau attendus depuis le seq 1
      if (!st.session.empty())
        for (auto it = prevRev.begin(); it != prevRev.end();) {
          const std::string& id = it->first;
          if (std::any_of(st.products.begin(), st.products.end(), [&id](const StatusProduct& p) { return p.id == id; })) {
            ++it;
            continue;
          }
          ptracks.erase(id);
          it = prevRev.erase(it);
        }
      // journal tenu à jour par les messages journal entre deux status
      v.status = st;
      v.hasStatus = true;
      v.everConnected = true;
      v.state = LinkState::Connected;
      v.incompatible.clear();
      ++v.changes;
    } else if (type == "soundings") {
      onSoundings(j);
    } else if (type == "tiles") {
      onTiles(j);
    } else if (type == "contacts") {
      onContacts(j);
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
    } else if (type == "cursor") {
      onCursor(j);
    } else if (type == "contact_at_ok") {
      ContactAtOk a;
      const bool ok = Decode(j, a, err);
      if (j["req"].integer(-1) == v.contactReq && v.contactPending) {
        v.contactPending = false;
        v.contactAnswer = a;
        v.contactErrorCode = ok ? "" : "invalid";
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
      for (auto& kv : ptracks) {
        if (kv.second.fetchReq != fe.req) continue;
        kv.second.fetchReq = -1;
        v.tilesLost += kv.second.giveUp();
      }
    } else if (type == "error") {
      Error e;
      Decode(j, e, err);
      v.error = e.message.empty() ? e.code : e.message;
      if (e.code == "proto") {
        v.state = LinkState::Incompatible;
        fail(v.error);
      }
      if (e.req >= 0 && e.req == v.contactReq && v.contactPending) {  // contact_at sans suite (T19k)
        v.contactPending = false;
        v.contactErrorCode = e.code.empty() ? "invalid" : e.code;
        v.error.clear();  // réponse attendue, pas une panne
        ++v.changes;
      }
      if (e.req >= 0 && e.req == v.cursorReq && v.cursorPending) {  // demande cursor_at refusée (T16)
        answerCursor();
        v.cursorErrorCode = e.code;
        v.cursorErrorReason = e.reason;
        v.cursorError = e.message;
        v.error.clear();  // réponse attendue, pas une panne
      }
      if (e.req >= 0) {
        for (auto& kv : tracks)
          if (kv.second.fetchReq == e.req) kv.second.fetchReq = -1;
        for (auto& kv : ptracks)
          if (kv.second.fetchReq == e.req) kv.second.fetchReq = -1;
      }
    }
    // autres types : ignorés (§ 4.1)
  }

  // connexion perdue : curseur oublié (renvoyé au hello suivant), demande en cours sans réponse
  void dropCursor() {
    if (v.contactPending) {
      v.contactPending = false;
      v.contactErrorCode = "lost";
      ++v.changes;
    }
    if (v.hasCursor) ++v.cursorChanges;
    v.hasCursor = false;
    v.cursor = Cursor();
    if (v.cursorPending) {
      answerCursor();
      v.cursorErrorCode = "lost";
    }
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
      for (const auto& kv : ptracks) h.resumeTiles[kv.first] = kv.second.maxSeq;
    } else if (!opt.resumeSession.empty()) {  // reprise d'une session connue avant le lancement : tout depuis le seq 1
      h.hasResume = true;
      h.resumeSession = opt.resumeSession;
    }
    if (!cseq.empty()) {  // contacts : de toute session (T19e)
      h.hasResume = true;
      h.resumeContacts = cseq;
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
        broken = binWait = binContacts = false;
        ++v.changes;
      }
      net::WsClient ws;
      net::WsClient::Handlers h;
      h.onMessage = [this](net::WsMessage&& msg) {
        if (msg.binary) {  // binaire joint d'un message tiles ou contacts (§ 4.4)
          onBinary(msg.data);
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
        for (auto& kv : ptracks) {
          kv.second.fetchReq = -1;
          if (kv.second.firstHole()) queueTileFetch(kv.first, kv.second);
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
        dropCursor();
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
  v.tilesQueued = d_->tq.size();
  return v;
}

size_t Client::takeTiles(std::vector<TileBatch>& out) {
  std::lock_guard<std::mutex> lk(d_->m);
  out.clear();
  out.swap(d_->tq);
  return out.size();
}

size_t Client::takeContacts(std::vector<ContactBatch>& out) {
  std::lock_guard<std::mutex> lk(d_->m);
  out.clear();
  out.swap(d_->cq);
  return out.size();
}

bool Client::fetchContacts(const std::string& session, const std::string& product) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (d_->stop || d_->v.state != LinkState::Connected || product.empty()) return false;
  Fetch f;
  f.session = session;
  f.req = d_->nextReq++;
  f.hasContacts = true;
  f.contactsProduct = product;
  d_->outbox.push_back(Encode(f));
  ++d_->v.fetches;
  d_->cv.notify_all();
  return true;
}

int64_t Client::requestCursorAt(double lat, double lon, double radiusM, const std::string& session) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (d_->stop || d_->v.state != LinkState::Connected) return -1;
  CursorAt c;
  c.req = d_->nextReq++;
  c.lat = lat;
  c.lon = lon;
  c.radiusM = std::max(kCursorRadiusMin, std::min(kCursorRadiusMax, radiusM));
  c.session = session;
  d_->outbox.push_back(Encode(c));
  d_->cursorSent = std::chrono::steady_clock::now();
  d_->v.cursorReq = c.req;
  d_->v.cursorPending = true;
  ++d_->v.changes;
  d_->cv.notify_all();
  return c.req;
}

int64_t Client::requestContactAt(double lat, double lon, const std::string& session) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (d_->stop || d_->v.state != LinkState::Connected) return -1;
  ContactAt c;
  c.req = d_->nextReq++;
  c.lat = lat;
  c.lon = lon;
  c.session = session;
  d_->outbox.push_back(Encode(c));
  d_->v.contactReq = c.req;
  d_->v.contactPending = true;
  d_->v.contactAnswer = ContactAtOk();
  d_->v.contactErrorCode.clear();
  ++d_->v.changes;
  d_->cv.notify_all();
  return c.req;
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
