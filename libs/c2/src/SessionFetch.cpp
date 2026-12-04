// OpenBathy - libs/c2 : session entière redemandée à HydroBridge (contrat C2 § 4.2, § 7 ; consigne T07b)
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

#include "bathycore/c2/SessionFetch.h"

#include "bathycore/model/Hbj.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Uuid.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>

namespace bathycore::c2 {

namespace {

constexpr int64_t kEndReq = 1;  // numéro du fetch qui marque la fin du rattrapage

struct Fetcher {
  std::mutex m;
  std::condition_variable cv;
  std::string session, path;
  std::function<void(uint64_t, uint64_t)> progress;

  bool haveStatus = false, done = false, closed = false;
  SessionFetchResult r;
  std::map<int, int64_t> lastSeq;  // flux → dernier seq écrit
  model::HbjWriter w;
  int zrefDatum = -1;              // -1 : pas encore connu (premier lot)
  std::chrono::steady_clock::time_point lastMsg = std::chrono::steady_clock::now();

  // sous le verrou
  void finish(SessionFetchStatus s, const std::string& e) {
    if (done) return;
    r.status = s;
    if (r.error.empty()) r.error = e;
    done = true;
    cv.notify_all();
  }

  bool openWriter(const Soundings& b) {
    model::HbjHeader h;
    // tvu, fix et thu : 56 octets par sonde (attributs de fond non gardés ; thu : contrat C2 v0.13)
    h.fieldMask = model::mask::kTvu | model::mask::kFix | model::mask::kThu;
    h.simulated = b.simulated;
    h.zrefDatum = b.zref == "datum";
    util::Uuid u;
    util::Uuid::Parse(session, u);
    h.session = u.bytes;
    util::JsonWriter j;
    j.beginObject().key("proto").value(kProto).key("datum");
    if (b.datum.empty()) j.null(); else j.value(b.datum);
    j.key("from").value("fetch").endObject();
    h.json = j.str();
    std::string e;
    if (!w.create(path, h, e)) {
      finish(SessionFetchStatus::Failed, e);
      return false;
    }
    zrefDatum = h.zrefDatum ? 1 : 0;
    return true;
  }

  void onSoundings(const util::Json& j) {
    Soundings b;
    std::string e;
    if (!Decode(j, b, e)) {
      finish(SessionFetchStatus::Failed, e);
      return;
    }
    if (b.session != session || !b.replay) return;  // direct d'une session en cours : pas dans la demande
    int64_t& last = lastSeq[b.stream];
    if (b.seq <= last) return;  // déjà reçu
    if (b.seq != last + 1) {
      finish(SessionFetchStatus::Incomplete, "lot " + std::to_string(last + 1) + " du flux " +
                                                 std::to_string(b.stream) + " manquant");
      return;
    }
    if (zrefDatum < 0 && !openWriter(b)) return;
    if ((b.zref == "datum") != (zrefDatum == 1)) {
      finish(SessionFetchStatus::Failed, "références des profondeurs mêlées dans la session");
      return;
    }
    std::vector<model::Sounding> s;
    ToSoundings(b, s);
    if (!w.append(s, e)) {
      finish(SessionFetchStatus::Failed, e);
      return;
    }
    last = b.seq;
    r.received += s.size();
    r.simulated = r.simulated || b.simulated;
    if (progress) progress(r.received, r.expected);
  }

  void onText(const std::string& text) {
    util::Json j;
    std::string type, e;
    bool major = false;
    std::lock_guard<std::mutex> lk(m);
    lastMsg = std::chrono::steady_clock::now();
    if (done) return;
    if (!ParseEnvelope(text, j, type, major, e)) {
      finish(SessionFetchStatus::Failed, "message illisible : " + e);
      return;
    }
    if (!major) {
      finish(SessionFetchStatus::Failed, "version de protocole incompatible (" + j["proto"].str() + ")");
      return;
    }
    if (type == "status") {
      if (haveStatus) return;  // seul le premier compte (celui d'avant le rattrapage)
      Status st;
      if (!Decode(j, st, e)) {
        finish(SessionFetchStatus::Failed, e);
        return;
      }
      haveStatus = true;
      if (st.session != session) {
        finish(SessionFetchStatus::NotServed, st.session.empty() ? "aucune session servie" : "autre session servie");
        return;
      }
      r.expected = st.hasJournal ? st.journalRecords : 0;
      cv.notify_all();
    } else if (type == "soundings") {
      if (haveStatus) onSoundings(j);
    } else if (type == "fetch_end") {
      FetchEnd fe;
      Decode(j, fe, e);
      if (fe.req != kEndReq) return;
      if (!w.isOpen()) {
        finish(SessionFetchStatus::Incomplete, "aucune sonde reçue");
      } else if (r.expected > r.received) {
        finish(SessionFetchStatus::Incomplete, "");
      } else {
        finish(SessionFetchStatus::Ok, "");
      }
    } else if (type == "error") {
      Error er;
      Decode(j, er, e);
      finish(er.code == "session" ? SessionFetchStatus::NotServed : SessionFetchStatus::Failed,
             er.message.empty() ? er.code : er.message);
    }
  }
};

}  // namespace

SessionFetchResult FetchSessionToHbj(const ClientOptions& o, const std::string& session, const std::string& path,
                                     const std::function<void(uint64_t, uint64_t)>& progress,
                                     const std::atomic<bool>* cancel, int idleMs) {
  auto f = std::make_shared<Fetcher>();
  f->session = session;
  f->path = path;
  f->progress = progress;
  net::WsClient ws;
  net::WsClient::Handlers h;
  h.onMessage = [f](net::WsMessage&& msg) {
    if (msg.binary) {
      std::lock_guard<std::mutex> lk(f->m);
      f->finish(SessionFetchStatus::Failed, "message binaire inattendu");
      return;
    }
    f->onText(msg.data);
  };
  h.onClose = [f] {
    std::lock_guard<std::mutex> lk(f->m);
    f->closed = true;
    f->cv.notify_all();
  };
  std::string err;
  if (!ws.connect(o.host, o.port, kPath, o.connectTimeoutMs, std::move(h), err)) {
    SessionFetchResult r;
    r.status = SessionFetchStatus::NotServed;
    r.error = o.host + ":" + std::to_string(o.port) + " : " + err;
    return r;
  }
  Hello hello;
  hello.from = o.from;
  hello.version = o.version;
  hello.client = o.clientId;
  hello.subscribe = {"status"};
  hello.hasResume = true;  // sans flux : toute la session depuis le seq 1
  hello.resumeSession = session;
  Fetch end;  // sans sondes : seulement fetch_end, servi après le rattrapage du resume
  end.session = session;
  end.req = kEndReq;
  bool sent = ws.sendText(Encode(hello));
  {
    // le fetch part après le status : un fetch reçu avant serait refusé si le service n'a pas cette session
    std::unique_lock<std::mutex> lk(f->m);
    f->cv.wait_for(lk, std::chrono::milliseconds(idleMs), [&] { return f->haveStatus || f->done || f->closed; });
  }
  bool ready = false;
  {
    std::lock_guard<std::mutex> lk(f->m);
    ready = f->haveStatus && !f->done && !f->closed;
  }
  if (sent && ready) sent = ws.sendText(Encode(end));
  {
    std::unique_lock<std::mutex> lk(f->m);
    if (!sent) f->finish(SessionFetchStatus::Failed, "connexion perdue");
    while (!f->done) {
      if (cancel && *cancel) {
        f->finish(SessionFetchStatus::Cancelled, "Annulé");
        break;
      }
      if (f->closed) {
        f->finish(SessionFetchStatus::Failed, "connexion perdue");
        break;
      }
      if (std::chrono::steady_clock::now() - f->lastMsg > std::chrono::milliseconds(idleMs)) {
        f->finish(SessionFetchStatus::Failed, f->haveStatus ? "délai dépassé" : "pas de réponse du service");
        break;
      }
      f->cv.wait_for(lk, std::chrono::milliseconds(100));
    }
  }
  ws.close();  // plus aucun rappel après le retour
  std::lock_guard<std::mutex> lk(f->m);
  SessionFetchResult r = f->r;
  std::string e;
  if (f->w.isOpen() && !f->w.close(e) && r.status == SessionFetchStatus::Ok) {
    r.status = SessionFetchStatus::Failed;
    r.error = e;
  }
  if (r.status != SessionFetchStatus::Ok) util::RemoveFile(path);
  return r;
}

}  // namespace bathycore::c2
