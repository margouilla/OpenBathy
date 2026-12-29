// OpenBathy - essais de libs/c2 et libs/net : messages du contrat C2 (protocole 2.0) et client du direct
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

// 1. Messages : écriture puis lecture à l'identique (colonnes facultatives, null), refus (lot sans zref, colonnes de
//    longueurs différentes, dt décroissant, majeure inconnue).
// 2. WebSocket : serveur et client de libs/net en local (texte, binaire, gros message, fermeture par le serveur).
// 3. Client du direct face à un faux HydroBridge : hello, status, trou de seq → fetch, rejeu, fetch_end avec trou
//    restant (perdu), lots refusés, reconnexion → resume, nouvelle session, version incompatible, mémoire bornée.
// 4. Curseur partagé (T16, contrat v0.20) : cursor et cursor_at écrits puis relus, refus (position, rayon) ; client :
//    abonnement « cursor », curseur poussé gardé, effacé, demande cursor_at et sa réponse (curseur ou erreur), oubli à
//    la déconnexion.
// Sondes inventées pour l'essai (aucune donnée réelle).

#include "bathycore/c2/Client.h"
#include "bathycore/c2/ContactExport.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/geo/WebMerc.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Png.h"
#include "bathycore/util/Zlib.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      return 1;                                                   \
    }                                                             \
  } while (0)

using namespace bathycore;
using namespace bathycore::c2;
using util::Json;

namespace {

bool WaitFor(const std::function<bool()>& f, int ms = 8000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return f();
}

Soundings MakeBatch(const std::string& session, int stream, int64_t seq, int n) {
  Soundings b;
  b.session = session;
  b.stream = stream;
  b.seq = seq;
  b.simulated = true;
  b.t0 = 1795687200000000LL + seq * 1000000LL;
  for (int i = 0; i < n; ++i) {
    b.dt.push_back(i * 200000LL);
    b.lat.push_back(48.38 + 1e-5 * (seq * 10 + i));
    b.lon.push_back(-4.49 + 1e-5 * (seq * 10 + i));
    b.z.push_back(12.0 + 0.01 * i);
    b.q.push_back(i % 3);
  }
  return b;
}

// ---------------------------------------------------------------- 1. messages
int TestMessages() {
  Soundings b = MakeBatch("3f2a0000-0000-4000-8000-000000000001", 1, 4182, 3);
  b.fix = {4, -1, 6};
  b.tvu = {0.15, std::nan(""), 0.2};
  b.bi = {-21.4, -21.9, std::nan("")};
  b.chan = {0, 0, 0};
  b.fkhz = {200, 200, -1};
  b.replay = true;
  b.req = 12;
  const std::string text = Encode(b);
  Json j;
  std::string type, err;
  bool major = false;
  CHECK(ParseEnvelope(text, j, type, major, err));
  CHECK(type == "soundings" && major);
  CHECK(j["proto"].str() == "2.0");
  Soundings r;
  CHECK(Decode(j, r, err));
  CHECK(r.session == b.session && r.stream == 1 && r.seq == 4182 && r.zref == "surface" && r.datum.empty());
  CHECK(r.simulated && r.replay && r.req == 12 && r.t0 == b.t0);
  CHECK(r.dt == b.dt && r.q == b.q && r.fix == b.fix && r.chan == b.chan && r.fkhz == b.fkhz);
  for (size_t i = 0; i < 3; ++i) {
    CHECK(std::fabs(r.lat[i] - b.lat[i]) < 1e-8 && std::fabs(r.lon[i] - b.lon[i]) < 1e-8);
    CHECK(std::fabs(r.z[i] - b.z[i]) < 1e-9);
  }
  CHECK(std::isnan(r.tvu[1]) && std::isnan(r.bi[2]) && r.e1.empty() && r.e2.empty());
  // texte court : pas de chiffres inutiles
  CHECK(text.find("\"z\":[12,12.01,12.02]") != std::string::npos);
  // sans thu (protocole 2.0 d'avant la v0.13) : colonne absente, inconnue pour tout le lot
  CHECK(text.find("\"thu\"") == std::string::npos && r.thu.empty());

  // avec thu (contrat C2 v0.13) : colonne facultative au mm, null = inconnue pour cette sonde
  {
    Soundings bt = b;
    bt.thu = {0.0683, std::nan(""), 1.25};
    const std::string tt = Encode(bt);
    CHECK(tt.find("\"thu\":[0.068,null,1.25]") != std::string::npos);
    Soundings rt;
    CHECK(ParseEnvelope(tt, j, type, major, err) && Decode(j, rt, err));
    CHECK(rt.thu.size() == 3 && std::fabs(rt.thu[0] - 0.068) < 1e-12 && std::isnan(rt.thu[1]) && rt.thu[2] == 1.25);
    std::vector<model::Sounding> st;
    ToSoundings(rt, st);
    CHECK(st[0].thu == 0.068f && std::isnan(st[1].thu) && st[2].thu == 1.25f);
    Soundings bk;
    FromSoundings(st.data(), st.size(), model::mask::kFix | model::mask::kThu, bk);
    CHECK(bk.thu.size() == 3 && std::isnan(bk.thu[1]) && bk.tvu.empty());
    // colonne de longueur différente : lot refusé
    Soundings bad = bt;
    bad.thu.pop_back();
    CHECK(ParseEnvelope(Encode(bad), j, type, major, err));
    CHECK(!Decode(j, rt, err));
  }

  // modèle de sonde
  std::vector<model::Sounding> s;
  ToSoundings(r, s);
  CHECK(s.size() == 3 && s[0].fix == 4 && s[1].fix == model::kFixUnknown && s[2].deadReckoning);
  CHECK(s[1].state == model::SoundingState::Doubtful && s[2].f_khz == model::kFkhzUnknown && s[0].simulated);
  Soundings back;
  FromSoundings(s.data(), s.size(), model::mask::kFix | model::mask::kTvu, back);
  CHECK(back.t0 == b.t0 && back.dt == b.dt && back.fix == b.fix && back.simulated && back.chan.empty());
  CHECK(back.thu.empty() && std::isnan(s[0].thu));  // lot sans thu : inconnue

  // refus
  {
    std::string t = text;
    const size_t p = t.find("\"zref\":\"surface\",");
    t.erase(p, std::string("\"zref\":\"surface\",").size());
    CHECK(ParseEnvelope(t, j, type, major, err));
    CHECK(!Decode(j, r, err));
  }
  {
    Soundings bad = b;
    bad.q.pop_back();
    CHECK(ParseEnvelope(Encode(bad), j, type, major, err));
    CHECK(!Decode(j, r, err));
  }
  {
    Soundings bad = b;
    bad.dt = {0, 400000, 200000};
    CHECK(ParseEnvelope(Encode(bad), j, type, major, err));
    CHECK(!Decode(j, r, err));
  }
  CHECK(ParseEnvelope("{\"type\":\"status\",\"proto\":\"3.0\",\"session\":\"x\"}", j, type, major, err));
  CHECK(!major);
  CHECK(ParseEnvelope("{\"type\":\"status\",\"proto\":\"2.7\",\"nouveau\":1,\"session\":\"x\"}", j, type, major, err));
  CHECK(major);
  CHECK(!ParseEnvelope("[1,2]", j, type, major, err));

  // status, hello, fetch
  Status st;
  st.hbVersion = "0.1.0";
  st.host = "a1b2c3d4-0000-4000-8000-000000000000";
  st.session = "S";
  st.state = "simulation";
  st.simulated = true;
  st.sources.push_back({2, "Sondeur SD (DPT, UDP:0.0.0.0:10110)", true});
  st.gnss.push_back({1, 6, false, 0, std::nan(""), 1795687320220000LL});
  StatusStream ss;
  ss.id = 1;
  ss.sensor = "Sondeur SD (DPT, UDP:0.0.0.0:10110)";
  ss.rateHz = 2.0;
  ss.simulated = true;
  ss.orderRefused = 3;
  st.streams.push_back(ss);
  st.hasJournal = true;
  st.journalName = "x.hbj";
  st.journalRecords = 77;
  CHECK(ParseEnvelope(Encode(st), j, type, major, err) && type == "status");
  Status st2;
  CHECK(Decode(j, st2, err));
  CHECK(st2.host == st.host && st2.state == "simulation" && st2.simulated && st2.sources.size() == 1);
  CHECK(st2.gnss[0].fix == 6 && st2.gnss[0].drSince == 1795687320220000LL && std::isnan(st2.gnss[0].hdop));
  CHECK(st2.streams[0].orderRefused == 3 && st2.streams[0].chan == -1 && st2.journalRecords == 77);

  Hello h;
  h.from = "BathyView";
  h.client = "c";
  h.subscribe = {"status", "soundings"};
  h.hasResume = true;
  h.resumeSession = "S";
  h.resumeSoundings[1] = 4182;
  CHECK(ParseEnvelope(Encode(h), j, type, major, err) && type == "hello");
  Hello h2;
  CHECK(Decode(j, h2, err));
  CHECK(h2.hasResume && h2.resumeSession == "S" && h2.resumeSoundings.at(1) == 4182 && h2.subscribe.size() == 2);

  Fetch f;
  f.session = "S";
  f.req = 5;
  f.hasSoundings = true;
  f.stream = 1;
  f.fromT = 0;
  CHECK(ParseEnvelope(Encode(f), j, type, major, err) && type == "fetch");
  Fetch f2;
  CHECK(Decode(j, f2, err));
  CHECK(f2.req == 5 && f2.hasSoundings && f2.fromSeq == -1 && f2.fromT == 0);
  std::printf("messages : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. WebSocket
// Requête HTTP/1.0 vers 127.0.0.1:port ; rend la réponse entière (vide : pas de réponse)
std::string HttpRaw(int port, const std::string& request) {
#if defined(_WIN32)
  SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
#else
  int s = socket(AF_INET, SOCK_STREAM, 0);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  std::string r;
  if (connect(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0) {
    send(s, request.data(), static_cast<int>(request.size()), 0);
    char buf[4096];
    for (;;) {
      const int n = static_cast<int>(recv(s, buf, sizeof buf, 0));
      if (n <= 0) break;
      r.append(buf, static_cast<size_t>(n));
    }
  }
#if defined(_WIN32)
  closesocket(s);
#else
  close(s);
#endif
  return r;
}

int TestWebSocket() {
  std::mutex m;
  std::deque<net::WsMessage> got;
  std::atomic<int> opened{0}, closed{0}, pages{0};
  net::WsServer::ClientId last = 0;
  net::WsPeer peer;
  net::WsServer srv;  // après ce dont se servent ses fils (détruit avant)
  net::WsServer::Handlers h;
  h.onOpen = [&](net::WsServer::ClientId c, const net::WsPeer& p) {
    std::lock_guard<std::mutex> lk(m);
    last = c;
    peer = p;
    ++opened;
  };
  h.onMessage = [&](net::WsServer::ClientId c, net::WsMessage&& msg) {
    std::lock_guard<std::mutex> lk(m);
    got.push_back(msg);
    srv.send(c, msg);  // écho
  };
  h.onClose = [&](net::WsServer::ClientId) { ++closed; };
  net::WsServer::Options o;
  o.address = "127.0.0.1";
  o.port = 0;
  o.http = [&](const net::HttpRequest& rq, net::HttpResponse& rs) {  // pages sur le même port
    ++pages;
    if (rq.path == u8"/é" && rq.query == "a=1" && rq.ip == "127.0.0.1") {
      rs.status = 200;
      rs.contentType = "text/html; charset=utf-8";
      rs.body = u8"<p>été</p>";
      rs.headers.push_back({"X-Essai", "1"});
    }
  };
  std::string err;
  CHECK(srv.start(o, h, err));
  CHECK(srv.port() > 0);
  {
    const std::string hostLine = "Host: 127.0.0.1:" + std::to_string(srv.port()) + "\r\n\r\n";
    std::string r = HttpRaw(srv.port(), "GET /%C3%A9?a=1 HTTP/1.0\r\n" + hostLine);
    CHECK(r.compare(0, 12, "HTTP/1.1 200") == 0 || r.compare(0, 12, "HTTP/1.0 200") == 0);
    CHECK(r.find("X-Essai: 1") != std::string::npos && r.find("Cache-Control: no-store") != std::string::npos);
    CHECK(r.size() > 10 && r.compare(r.size() - std::string(u8"<p>été</p>").size(), std::string::npos,
                                     u8"<p>été</p>") == 0);
    r = HttpRaw(srv.port(), "HEAD /%C3%A9?a=1 HTTP/1.0\r\n" + hostLine);
    CHECK(r.find(" 200") != std::string::npos && r.find(u8"été") == std::string::npos);
    r = HttpRaw(srv.port(), "GET /absent HTTP/1.0\r\n" + hostLine);
    CHECK(r.find(" 404") != std::string::npos);
    r = HttpRaw(srv.port(), "GET /v2 HTTP/1.0\r\n" + hostLine);  // la WebSocket sans poignée de main : page
    CHECK(r.find(" 404") != std::string::npos);
    CHECK(pages == 4);
  }

  std::deque<net::WsMessage> echo;
  std::atomic<bool> peerClosed{false};
  net::WsClient cl;  // après ce dont se sert son fil de lecture (détruit avant)
  net::WsClient::Handlers ch;
  ch.onMessage = [&](net::WsMessage&& msg) {
    std::lock_guard<std::mutex> lk(m);
    echo.push_back(std::move(msg));
  };
  ch.onClose = [&] { peerClosed = true; };
  CHECK(cl.connect("127.0.0.1", srv.port(), "/v2", 1500, ch, err));
  CHECK(WaitFor([&] { return opened == 1; }));
  {
    std::lock_guard<std::mutex> lk(m);
    CHECK(peer.ip == "127.0.0.1" && peer.address.compare(0, 10, "127.0.0.1:") == 0);
    CHECK(peer.origin.empty() && !peer.host.empty());  // client qui n'est pas un navigateur : pas d'Origin
  }
  CHECK(pages == 4);  // la WebSocket ne passe pas par les pages
  CHECK(cl.sendText(u8"{\"type\":\"hello\",\"é\":1}"));
  std::string big(3u << 20, 'x');  // 3 Mio : trames longues
  for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>('a' + i % 26);
  CHECK(cl.send(net::WsMessage{true, big}));
  CHECK(WaitFor([&] {
    std::lock_guard<std::mutex> lk(m);
    return echo.size() == 2;
  }));
  CHECK(!echo[0].binary && echo[0].data == u8"{\"type\":\"hello\",\"é\":1}");
  CHECK(echo[1].binary && echo[1].data == big);
  // fermeture par le serveur
  srv.close(last);
  CHECK(WaitFor([&] { return peerClosed.load(); }));
  cl.close();
  CHECK(WaitFor([&] { return closed == 1; }));
  // chemin inconnu : refusé
  net::WsClient c2;
  CHECK(!c2.connect("127.0.0.1", srv.port(), "/v9", 1500, net::WsClient::Handlers(), err));
  // personne n'écoute : échec rapide
  const int deadPort = srv.port();
  srv.stop();
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(!c2.connect("127.0.0.1", deadPort, "/v2", 1500, net::WsClient::Handlers(), err));
  CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(3));
  std::printf("WebSocket : OK (%s)\n", err.c_str());
  return 0;
}

// Arrêt juste après la file vidée, comme Service::stop : le dernier message (session_end) arrive entier. Message plus
// gros que les tampons du système et lecteur occupé par un premier message : son écriture dure, la file est déjà vide.
int TestLastMessage() {
  std::mutex m;
  size_t received = 0;
  std::atomic<net::WsServer::ClientId> id{0};
  net::WsServer srv;
  net::WsServer::Handlers h;
  h.onOpen = [&](net::WsServer::ClientId c, const net::WsPeer&) { id = c; };
  net::WsServer::Options o;
  o.address = "127.0.0.1";
  o.port = 0;
  std::string err;
  CHECK(srv.start(o, h, err));
  net::WsClient cl;
  net::WsClient::Handlers ch;
  ch.onMessage = [&](net::WsMessage&& msg) {
    if (!msg.binary) std::this_thread::sleep_for(std::chrono::milliseconds(500));
    std::lock_guard<std::mutex> lk(m);
    received = msg.data.size();
  };
  CHECK(cl.connect("127.0.0.1", srv.port(), "/v2", 1500, ch, err));
  CHECK(WaitFor([&] { return id != 0; }));
  const size_t size = 24u << 20;
  CHECK(srv.sendText(id, "lecteur occupé"));
  CHECK(srv.send(id, net::WsMessage{true, std::string(size, 'z')}));
  CHECK(WaitFor([&] { return srv.queued(id) == 0; }));
  srv.stop();
  CHECK(WaitFor([&] {
    std::lock_guard<std::mutex> lk(m);
    return received == size;
  }));
  std::printf("dernier message avant l'arrêt : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 3. client du direct face à un faux service
struct FakeHb {
  std::mutex m;
  std::condition_variable cv;
  std::vector<std::string> rx;  // messages reçus (texte)
  net::WsServer::ClientId client = 0;
  bool open = false;
  net::WsServer srv;  // après ce dont se servent ses fils (détruit avant)

  bool start(std::string& err) {
    net::WsServer::Handlers h;
    h.onOpen = [this](net::WsServer::ClientId c, const net::WsPeer&) {
      std::lock_guard<std::mutex> lk(m);
      client = c;
      open = true;
      cv.notify_all();
    };
    h.onMessage = [this](net::WsServer::ClientId, net::WsMessage&& msg) {
      std::lock_guard<std::mutex> lk(m);
      rx.push_back(msg.data);
      cv.notify_all();
    };
    h.onClose = [this](net::WsServer::ClientId c) {
      std::lock_guard<std::mutex> lk(m);
      if (c == client) open = false;
    };
    net::WsServer::Options o;
    o.address = "127.0.0.1";
    o.port = 0;
    return srv.start(o, h, err);
  }
  void send(const std::string& t) {
    net::WsServer::ClientId c;
    {
      std::lock_guard<std::mutex> lk(m);
      c = client;
    }
    srv.sendText(c, t);
  }
  void sendAll(std::vector<net::WsMessage> msgs) {
    net::WsServer::ClientId c;
    {
      std::lock_guard<std::mutex> lk(m);
      c = client;
    }
    srv.sendAll(c, std::move(msgs));
  }
  // attend le n-ième message reçu (à partir de 1) et le rend
  bool wait(size_t n, std::string& out, int ms = 8000) {
    std::unique_lock<std::mutex> lk(m);
    if (!cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return rx.size() >= n; })) return false;
    out = rx[n - 1];
    return true;
  }
};

std::string StatusText(const std::string& session, const char* proto = "2.0") {
  Status st;
  st.hbVersion = "0.1.0";
  st.host = "essai";
  st.session = session;
  st.state = "simulation";
  st.simulated = true;
  std::string t = Encode(st);
  if (std::string(proto) != "2.0") t.replace(t.find("\"2.0\""), 5, std::string("\"") + proto + "\"");
  return t;
}

int TestClient() {
  FakeHb hb;
  std::string err;
  CHECK(hb.start(err));
  const std::string S1 = "11111111-0000-4000-8000-000000000000";
  const std::string S2 = "22222222-0000-4000-8000-000000000000";

  Client cl;
  ClientOptions o;
  o.host = "127.0.0.1";
  o.port = hb.srv.port();
  o.version = "essai";
  o.clientId = "cccccccc-0000-4000-8000-000000000000";
  o.retryMs = 200;
  o.maxSoundings = 100;
  cl.start(o);

  // hello sans resume
  std::string msg;
  CHECK(hb.wait(1, msg));
  Json j;
  std::string type;
  bool major = false;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello");
  Hello h;
  CHECK(Decode(j, h, err) && !h.hasResume && h.from == "BathyView" && h.client == o.clientId);
  CHECK(h.subscribe.size() == 3);

  hb.send(StatusText(S1));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  CHECK(cl.view().session == S1 && cl.view().everConnected);

  // lots 1, 2, puis 4 : trou → fetch depuis 3
  hb.send(Encode(MakeBatch(S1, 1, 1, 5)));
  hb.send(Encode(MakeBatch(S1, 1, 2, 5)));
  CHECK(WaitFor([&] { return cl.view().count == 10; }));
  hb.send(Encode(MakeBatch(S1, 1, 4, 5)));
  CHECK(hb.wait(2, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "fetch");
  Fetch f;
  CHECK(Decode(j, f, err) && f.session == S1 && f.hasSoundings && f.stream == 1 && f.fromSeq == 3);
  Soundings r3 = MakeBatch(S1, 1, 3, 5);
  r3.replay = true;
  r3.req = f.req;
  hb.send(Encode(r3));
  Soundings dup = MakeBatch(S1, 1, 4, 5);  // déjà reçu : ignoré
  dup.replay = true;
  dup.req = f.req;
  hb.send(Encode(dup));
  hb.send(Encode(FetchEnd{f.req}));
  CHECK(WaitFor([&] { return cl.view().count == 20; }));

  // trou que le service ne peut pas rendre : perdu après fetch_end
  hb.send(Encode(MakeBatch(S1, 1, 6, 5)));
  CHECK(hb.wait(3, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, f, err) && f.fromSeq == 5);
  hb.send(Encode(FetchEnd{f.req}));
  CHECK(WaitFor([&] { return cl.view().lost == 1; }));
  CHECK(cl.view().count == 25 && cl.view().received == 25);

  // lots refusés : sans zref ; colonnes de longueurs différentes
  {
    std::string t = Encode(MakeBatch(S1, 1, 7, 2));
    t.erase(t.find("\"zref\":\"surface\","), std::string("\"zref\":\"surface\",").size());
    hb.send(t);
    Soundings bad = MakeBatch(S1, 1, 8, 3);
    bad.z.pop_back();
    hb.send(Encode(bad));
  }
  CHECK(WaitFor([&] { return cl.view().refused == 2; }));
  CHECK(cl.view().count == 25);

  // contenu des sondes gardées
  std::vector<LiveSounding> got;
  uint64_t gen = cl.copy(0, 0, got);
  CHECK(got.size() == 25 && got[0].simulated() && got[0].stream == 1);
  CHECK(got[1].state() == 1 && got[2].state() == 2);
  std::vector<LiveSounding> more;
  CHECK(cl.copy(gen, 20, more) == gen && more.size() == 5);
  // numéros d'arrivée dans la session (source « Direct » de BathyView, T07a)
  std::string ses;
  uint64_t missed = 9;
  CHECK(cl.copyReceived(0, more, &ses, &missed) == 25 && more.size() == 25 && ses == S1 && missed == 0);
  CHECK(cl.copyReceived(20, more) == 25 && more.size() == 5 && more[0].t_us == got[20].t_us);
  CHECK(cl.copyReceived(25, more) == 25 && more.empty());

  // connexion coupée par le service : reconnexion avec resume
  {
    std::lock_guard<std::mutex> lk(hb.m);
    hb.srv.close(hb.client);
  }
  CHECK(WaitFor([&] { return cl.view().connects >= 2; }));
  CHECK(hb.wait(4, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello");
  CHECK(Decode(j, h, err) && h.hasResume && h.resumeSession == S1 && h.resumeSoundings.at(1) == 6);
  hb.send(StatusText(S1));
  hb.send(Encode(MakeBatch(S1, 1, 7, 5)));
  CHECK(WaitFor([&] { return cl.view().count == 30; }));

  // mémoire bornée : au-delà de 100 sondes, les plus anciennes retirées (génération changée)
  for (int s = 8; s <= 40; ++s) hb.send(Encode(MakeBatch(S1, 1, s, 5)));
  CHECK(WaitFor([&] { return cl.view().received == 195; }));
  ClientView v = cl.view();
  CHECK(v.count <= 100 && v.dropped == 195 - v.count && v.generation != gen);
  CHECK(cl.copyReceived(30, more, &ses, &missed) == 195 && more.size() == v.count && missed == 165 - v.count);

  // nouvelle session : sondes de la précédente oubliées
  hb.send(StatusText(S2));
  CHECK(WaitFor([&] { return cl.view().session == S2; }));
  CHECK(cl.view().count == 0 && cl.view().received == 0);
  hb.send(Encode(MakeBatch(S1, 1, 41, 5)));  // ancienne session : ignoré
  hb.send(Encode(MakeBatch(S2, 3, 1, 4)));
  CHECK(WaitFor([&] { return cl.view().count == 4; }));
  CHECK(cl.copyReceived(0, more, &ses) == 4 && more.size() == 4 && ses == S2);
  hb.send(Encode(SessionEnd{S2, "", 4}));
  CHECK(WaitFor([&] { return cl.view().sessionEnded; }));

  // version incompatible : état « incompatible », connexion fermée et nouvel essai
  hb.send(StatusText(S2, "3.0"));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Incompatible; }));
  CHECK(cl.view().incompatible == "3.0");
  CHECK(WaitFor([&] { return cl.view().connects >= 3; }));
  // hello de la nouvelle connexion reçu : le faux service la connaît (connects compte dès la connexion TCP ;
  // un status envoyé avant partait vers l'ancienne, vu sur armhf émulé)
  CHECK(hb.wait(5, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello");
  hb.send(StatusText(S2));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));

  // service arrêté : déconnecté, puis nouvel essai jusqu'au retour
  hb.srv.stop();
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Disconnected; }));
  cl.stop();
  CHECK(cl.view().state == LinkState::Stopped);
  std::printf("client du direct : OK (%llu connexions, %llu fetch)\n",
              static_cast<unsigned long long>(cl.view().connects),
              static_cast<unsigned long long>(cl.view().fetches));

  // BathyView relancé pendant une session : premier hello avec resume de la session connue, sans flux (toute la
  // session renvoyée depuis le seq 1, § 4.2)
  FakeHb hb2;
  CHECK(hb2.start(err));
  Client cl2;
  o.port = hb2.srv.port();
  o.resumeSession = S1;
  cl2.start(o);
  CHECK(hb2.wait(1, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello");
  CHECK(Decode(j, h, err) && h.hasResume && h.resumeSession == S1 && h.resumeSoundings.empty());
  cl2.stop();
  hb2.srv.stop();
  std::printf("client du direct : reprise d'une session connue : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 4. tuiles d'imagerie (T14e)
std::vector<uint8_t> TilePixels(int seed) {
  std::vector<uint8_t> px(kTileBytes, 0);
  for (size_t i = 0; i < px.size(); ++i)
    if ((i / 256 + seed) % 3) px[i] = static_cast<uint8_t>(1 + (i * 7 + static_cast<size_t>(seed)) % 255);
  return px;
}

// message tiles et ses binaires (un par tuile)
std::vector<net::WsMessage> TilesMsgs(const Tiles& t, const std::vector<std::vector<uint8_t>>& px) {
  std::vector<net::WsMessage> v;
  v.push_back({false, Encode(t)});
  for (size_t k = 0; k < px.size(); ++k) {
    std::string z;
    CompressTile(px[k].data(), z);
    v.push_back({true, EncodeBinary(static_cast<uint32_t>(k + 1), z)});
  }
  return v;
}

Tiles MakeTiles(const std::string& session, const std::string& product, int64_t seq, int n) {
  Tiles t;
  t.session = session;
  t.product = product;
  t.seq = seq;
  t.level = 19;
  for (int k = 0; k < n; ++k) t.tiles.push_back({270000 + seq, 180000 + k, k + 1});
  t.hasBbox = true;
  t.bbox[0] = 5.30;
  t.bbox[1] = 43.20;
  t.bbox[2] = 5.31;
  t.bbox[3] = 43.21;
  t.simulated = true;
  return t;
}

int TestTilesMessages() {
  Json j;
  std::string type, err;
  bool major = false;
  // tiles : aller-retour
  Tiles t = MakeTiles("S", "P", 7, 3);
  t.isFinal = true;
  t.replay = true;
  t.req = 4;
  CHECK(ParseEnvelope(Encode(t), j, type, major, err) && type == "tiles" && major);
  Tiles t2;
  CHECK(Decode(j, t2, err));
  CHECK(t2.session == "S" && t2.product == "P" && t2.seq == 7 && t2.kind == "mosaic" && t2.level == 19);
  CHECK(t2.tiles.size() == 3 && t2.tiles[2].x == 270007 && t2.tiles[2].y == 180002 && t2.tiles[2].bin == 3);
  CHECK(t2.isFinal && t2.simulated && t2.replay && t2.req == 4 && t2.hasBbox && t2.bbox[3] == 43.21);
  // refus : binaires hors d'ordre, tuile hors du niveau, niveau invalide, bbox inversée
  {
    Tiles b = t;
    b.tiles[1].bin = 3;
    CHECK(ParseEnvelope(Encode(b), j, type, major, err) && !Decode(j, t2, err));
    b = t;
    b.tiles[0].x = int64_t(1) << 19;
    CHECK(ParseEnvelope(Encode(b), j, type, major, err) && !Decode(j, t2, err));
    b = t;
    b.level = 31;
    CHECK(ParseEnvelope(Encode(b), j, type, major, err) && !Decode(j, t2, err));
    b = t;
    b.bbox[0] = 6;
    CHECK(ParseEnvelope(Encode(b), j, type, major, err) && !Decode(j, t2, err));
  }
  // fetch d'une emprise, hello avec resume.tiles
  Fetch f;
  f.session = "S";
  f.req = 9;
  f.hasTiles = true;
  f.tilesProduct = "P";
  f.tilesHasBbox = true;
  f.tilesBbox[0] = -1.5, f.tilesBbox[1] = 47.25, f.tilesBbox[2] = -1.25, f.tilesBbox[3] = 47.5;
  CHECK(ParseEnvelope(Encode(f), j, type, major, err) && type == "fetch");
  Fetch f2;
  CHECK(Decode(j, f2, err) && f2.hasTiles && !f2.hasSoundings && f2.tilesProduct == "P" && f2.tilesHasBbox);
  CHECK(f2.tilesBbox[0] == -1.5 && f2.tilesBbox[3] == 47.5);
  Hello h;
  h.from = "BathyView";
  h.hasResume = true;
  h.resumeSession = "S";
  h.resumeTiles["P"] = 57;
  CHECK(ParseEnvelope(Encode(h), j, type, major, err));
  Hello h2;
  CHECK(Decode(j, h2, err) && h2.resumeTiles.at("P") == 57 && h2.resumeSoundings.empty());
  // status.products : grille exacte (17 chiffres), étirement, emprise
  Status st;
  st.session = "S";
  StatusProduct p;
  p.id = "P";
  p.simulated = true;
  p.chan = 5;
  p.unit = "niveau";
  p.pixelM = 0.1;
  p.level = 21;
  p.rev = "abcdef";
  p.log = "x.sl2";
  p.t0 = 1795687320000000LL;
  p.t1 = 1795687920000000LL;
  p.hasBbox = true;
  p.bbox[0] = 5.3, p.bbox[1] = 43.2, p.bbox[2] = 5.31, p.bbox[3] = 43.21;
  p.hasGrid = true;
  p.lonWest = 5.300000012345678;
  p.latNorth = 43.21000000987654;
  p.dLon = 1.2345678901234567e-6;
  p.dLat = 9.012345678901234e-7;
  p.width = 1234;
  p.height = 987;
  p.hasStretch = true;
  p.lo = 12;
  p.hi = 201;
  p.tiles = 40;
  p.seq = 1;
  p.isFinal = true;
  st.products.push_back(p);
  CHECK(ParseEnvelope(Encode(st), j, type, major, err));
  Status st2;
  CHECK(Decode(j, st2, err) && st2.products.size() == 1);
  const StatusProduct& q = st2.products[0];
  CHECK(q.id == "P" && q.kind == "mosaic" && q.simulated && q.chan == 5 && q.fkhz == -1 && q.unit == "niveau");
  CHECK(q.level == 21 && q.rev == "abcdef" && q.log == "x.sl2" && q.t0 == p.t0 && q.t1 == p.t1);
  CHECK(q.hasGrid && q.lonWest == p.lonWest && q.latNorth == p.latNorth && q.dLon == p.dLon && q.dLat == p.dLat);
  CHECK(q.width == 1234 && q.height == 987 && q.hasStretch && q.lo == 12 && q.hi == 201);
  CHECK(q.tiles == 40 && q.seq == 1 && q.isFinal && q.hasBbox && q.bbox[2] == 5.31);
  // binaires joints : entête petit-boutien, taille contrôlée
  const std::string bin = EncodeBinary(0x01020304u, "abc");
  CHECK(bin.size() == 11 && bin[0] == 4 && bin[3] == 1 && bin[4] == 3 && bin[5] == 0);
  uint32_t n = 0;
  std::string payload;
  CHECK(DecodeBinary(bin, n, payload, err) && n == 0x01020304u && payload == "abc");
  CHECK(!DecodeBinary(bin.substr(0, 10), n, payload, err) && !DecodeBinary("1234567", n, payload, err));
  // tuile zlib : aller-retour exact ; données abîmées ou mauvaise taille refusées
  const std::vector<uint8_t> px = TilePixels(1);
  std::string z;
  CHECK(CompressTile(px.data(), z) && z.size() < kTileBytes);
  std::vector<uint8_t> back;
  CHECK(InflateTile(z, back) && back == px);
  std::string bad = z;
  bad[bad.size() / 2] ^= 0x55;
  CHECK(!InflateTile(bad, back));
  std::vector<uint8_t> big(kTileBytes + 1, 3);
  std::vector<uint8_t> zb;
  CHECK(util::ZlibCompress(big.data(), big.size(), 6, zb));
  CHECK(!InflateTile(std::string(zb.begin(), zb.end()), back));
  // tuile dans une emprise
  const double box[4] = {5.30, 43.20, 5.31, 43.21};
  double gx = 0, gy = 0;
  geo::LonLatToPixel(19, 5.305, 43.205, gx, gy);
  CHECK(TileInBox(19, int64_t(gx) / 256, int64_t(gy) / 256, box));
  CHECK(!TileInBox(19, int64_t(gx) / 256 + 50, int64_t(gy) / 256, box));
  std::printf("messages tiles, binaires joints, produits : OK (tuile %zu octets compressés)\n", z.size());
  return 0;
}

int TestTilesClient() {
  FakeHb hb;
  std::string err;
  CHECK(hb.start(err));
  const std::string S = "33333333-0000-4000-8000-000000000000";
  Client cl;
  ClientOptions o;
  o.host = "127.0.0.1";
  o.port = hb.srv.port();
  o.version = "essai";
  o.clientId = "cccccccc-0000-4000-8000-000000000000";
  o.retryMs = 200;
  o.subscribe = {"status", "soundings", "journal", "tiles"};
  cl.start(o);
  std::string msg;
  Json j;
  std::string type;
  bool major = false;
  CHECK(hb.wait(1, msg));
  Hello h;
  CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, h, err) && h.subscribe.size() == 4);
  Status st;
  st.session = S;
  st.state = "replay";
  StatusProduct p;
  p.id = "P1";
  p.rev = "r1";
  p.level = 19;
  p.hasBbox = true;
  p.bbox[0] = 5.30, p.bbox[1] = 43.20, p.bbox[2] = 5.31, p.bbox[3] = 43.21;
  st.products.push_back(p);
  hb.send(Encode(st));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected && cl.view().status.products.size() == 1; }));

  // lots 1 et 2 (deux tuiles chacun) ; lot vide (aucune tuile) accepté
  std::vector<std::vector<uint8_t>> two = {TilePixels(1), TilePixels(2)};
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 1, 2), two));
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 2, 2), two));
  CHECK(WaitFor([&] { return cl.view().tileBatches == 2; }));
  std::vector<TileBatch> got;
  CHECK(cl.takeTiles(got) == 2 && got[0].seq == 1 && got[1].seq == 2 && got[1].tiles.size() == 2);
  std::vector<uint8_t> px;
  CHECK(InflateTile(got[0].tiles[1].z, px) && px == two[1] && got[0].tiles[1].y == 180001);
  CHECK(got[0].simulated && got[0].level == 19 && got[0].product == "P1" && !got[0].isFinal);

  // lot 4 : trou → fetch de l'emprise du produit
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 4, 1), {TilePixels(4)}));
  CHECK(hb.wait(2, msg));
  Fetch f;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "fetch" && Decode(j, f, err));
  CHECK(f.hasTiles && !f.hasSoundings && f.tilesProduct == "P1" && f.tilesHasBbox && f.tilesBbox[2] == 5.31);
  for (int64_t s = 1; s <= 4; ++s) {  // le service renvoie tout : doublons ignorés
    Tiles t = MakeTiles(S, "P1", s, 1);
    t.replay = true;
    t.req = f.req;
    t.isFinal = s == 4;
    hb.sendAll(TilesMsgs(t, {TilePixels(int(s))}));
  }
  hb.send(Encode(FetchEnd{f.req}));
  CHECK(WaitFor([&] { return cl.view().tileBatches == 4; }));
  CHECK(cl.takeTiles(got) == 2 && got[0].seq == 4 && got[1].seq == 3 && got[1].replay && cl.view().tilesLost == 0);

  // trou que le service ne rend pas : perdu après fetch_end
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 6, 1), {TilePixels(6)}));
  CHECK(hb.wait(3, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, f, err) && f.hasTiles);
  hb.send(Encode(FetchEnd{f.req}));
  CHECK(WaitFor([&] { return cl.view().tilesLost == 1; }));

  // binaire inattendu : connexion fermée, reconnexion avec resume.tiles
  const uint64_t c0 = cl.view().connects;
  hb.sendAll({net::WsMessage{true, EncodeBinary(1, "zz")}});
  CHECK(WaitFor([&] { return cl.view().connects > c0; }));
  CHECK(hb.wait(4, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello" && Decode(j, h, err));
  CHECK(h.hasResume && h.resumeSession == S && h.resumeTiles.at("P1") == 6);
  hb.send(Encode(st));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));

  // binaires annoncés manquants (message texte à la place) : connexion fermée
  {
    const uint64_t c1 = cl.view().connects;
    std::vector<net::WsMessage> v = TilesMsgs(MakeTiles(S, "P1", 7, 2), two);
    v.pop_back();
    v.push_back({false, Encode(st)});
    hb.sendAll(std::move(v));
    CHECK(WaitFor([&] { return cl.view().connects > c1; }));
    CHECK(hb.wait(5, msg));
    hb.send(Encode(st));
    CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  }
  // tuile illisible (zlib abîmé) : connexion fermée, lot non gardé
  {
    const uint64_t c2n = cl.view().connects;
    std::vector<net::WsMessage> v = TilesMsgs(MakeTiles(S, "P1", 7, 1), {TilePixels(7)});
    v[1].data[12] ^= 0x5A;
    hb.sendAll(std::move(v));
    CHECK(WaitFor([&] { return cl.view().connects > c2n; }));
    CHECK(hb.wait(6, msg));
    CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, h, err) && h.resumeTiles.at("P1") == 6);
    hb.send(Encode(st));
    CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  }
  // produit recalculé (autre rev) : seq de nouveau attendus depuis 1
  st.products[0].rev = "r2";
  hb.send(Encode(st));
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 1, 1), {TilePixels(9)}));
  CHECK(WaitFor([&] { return cl.view().tileBatches == 6; }));
  CHECK(cl.takeTiles(got) == 2 && got.back().seq == 1);
  // produit retiré puis revenu à l'identique (même rev, T19i) : ses tuiles sont reprises, pas prises pour des doublons
  Status none = st;
  none.products.clear();
  hb.send(Encode(none));
  CHECK(WaitFor([&] { return cl.view().status.products.empty(); }));
  hb.send(Encode(st));
  hb.sendAll(TilesMsgs(MakeTiles(S, "P1", 1, 1), {TilePixels(9)}));
  CHECK(WaitFor([&] { return cl.view().tileBatches == 7; }));
  CHECK(cl.takeTiles(got) == 1 && got[0].seq == 1);
  cl.stop();
  hb.srv.stop();
  std::printf("client du direct : tuiles, trous, binaires inattendus, reprise : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 4. curseur partagé (T16)
Cursor MakeCursor() {
  Cursor c;
  c.origin = "echogram";
  c.session = "2026-11-26_1000";
  c.log = "hds_SIMULATION";
  c.file = "hds.sl2";
  c.channel = 0;
  c.chan = 0;
  c.ping = 312;
  c.tLogUs = 1795687305120000LL;
  c.tGnssUs = 1795687305318000LL;
  c.alignment = "depth";
  c.positionSource = "hydrobridge";
  c.lat = 48.380123456;
  c.lon = -4.492314567;
  c.transducer = true;
  c.depthM = 12.4321;
  c.pickM = 12.38;
  c.fKHz = 200;
  c.upperM = 0;
  c.lowerM = 30.5;
  c.samples = 1500;
  c.hasSimulated = true;
  c.simulated = true;
  return c;
}

int TestCursorMessages() {
  std::string err, type;
  bool major = false;
  Json j;
  const Cursor c = MakeCursor();
  const std::string t = Encode(c);
  std::printf("cursor : %s\n", t.c_str());
  CHECK(ParseEnvelope(t, j, type, major, err) && type == "cursor" && major);
  Cursor b;
  CHECK(Decode(j, b, err));
  CHECK(!b.clear && b.origin == "echogram" && b.session == c.session && b.log == c.log && b.file == "hds.sl2");
  CHECK(b.channel == 0 && b.chan == 0 && b.ping == 312 && b.tLogUs == c.tLogUs && b.tGnssUs == c.tGnssUs);
  CHECK(b.alignment == "depth" && b.positionSource == "hydrobridge" && b.transducer && b.hasPosition());
  CHECK(std::fabs(b.lat - c.lat) < 1e-9 && std::fabs(b.lon - c.lon) < 1e-9);
  CHECK(std::fabs(b.depthM - 12.432) < 1e-9 && std::fabs(b.lowerM - 30.5) < 1e-12 && b.samples == 1500);
  CHECK(b.hasSimulated && b.simulated && b.req < 0 && !std::isfinite(b.distanceM));
  // inconnues : null ; réponse à cursor_at : req et distance
  Cursor u = MakeCursor();
  u.tGnssUs = -1;
  u.positionSource = "pending";
  u.lat = u.lon = kNaN;
  u.depthM = u.pickM = kNaN;
  u.origin = "map";
  u.req = 7;
  u.distanceM = 3.14159;
  const std::string tu = Encode(u);
  CHECK(tu.find("\"t_gnss_us\":null") != std::string::npos && tu.find("\"lat\":null") != std::string::npos);
  CHECK(tu.find("\"depth_m\":null") != std::string::npos && tu.find("\"distance_m\":3.14") != std::string::npos);
  CHECK(ParseEnvelope(tu, j, type, major, err) && Decode(j, b, err));
  CHECK(b.req == 7 && b.origin == "map" && b.tGnssUs == -1 && !b.hasPosition() && b.positionSource == "pending");
  CHECK(!std::isfinite(b.depthM) && std::fabs(b.distanceM - 3.14) < 1e-12);
  // effacement
  Cursor clr;
  clr.clear = true;
  CHECK(Encode(clr) == "{\"type\":\"cursor\",\"proto\":\"2.0\",\"clear\":true}");
  CHECK(ParseEnvelope(Encode(clr), j, type, major, err) && Decode(j, b, err) && b.clear);
  // refus : sans journal, position hors limites ou à moitié connue
  const char* bad[] = {
      R"({"type":"cursor","proto":"2.0","session":"s","ping":1,"t_log_us":5})",
      R"({"type":"cursor","proto":"2.0","session":"s","log":"l","ping":1,"t_log_us":5,"position":{"lat":95,"lon":0}})",
      R"({"type":"cursor","proto":"2.0","session":"s","log":"l","ping":1,"t_log_us":5,"position":{"lat":45,"lon":null}})",
      R"({"type":"cursor","proto":"2.0","session":"s","log":"l","ping":-2,"t_log_us":5})",
      R"({"type":"cursor","proto":"2.0","session":"s","log":"l","ping":1,"t_log_us":5,"depth_m":"x"})"};
  for (const char* x : bad) {
    CHECK(ParseEnvelope(x, j, type, major, err));
    CHECK(!Decode(j, b, err));
  }
  // ping d'un sonar en direct (v0.22) : pas de numéro de trame (ping −1), accepté
  {
    Cursor lv = c;
    lv.log = "live:omniscan";
    lv.ping = -1;
    lv.alignment = "live";
    CHECK(ParseEnvelope(Encode(lv), j, type, major, err) && Decode(j, b, err) && b.ping == -1 && b.log == lv.log);
  }
  // cursor_at
  CursorAt a;
  a.req = 12;
  a.lat = 48.3801;
  a.lon = -4.4923;
  a.radiusM = 60.004;
  a.session = "2026-11-26_1000";
  const std::string ta = Encode(a);
  std::printf("cursor_at : %s\n", ta.c_str());
  CHECK(ParseEnvelope(ta, j, type, major, err) && type == "cursor_at");
  CursorAt a2;
  CHECK(Decode(j, a2, err) && a2.req == 12 && std::fabs(a2.lat - a.lat) < 1e-12 && std::fabs(a2.radiusM - 60) < 1e-12);
  CHECK(a2.session == a.session);
  const char* badAt[] = {R"({"type":"cursor_at","proto":"2.0","req":1,"lat":91,"lon":0,"radius_m":10})",
                         R"({"type":"cursor_at","proto":"2.0","req":1,"lat":45,"lon":-181,"radius_m":10})",
                         R"({"type":"cursor_at","proto":"2.0","req":1,"lat":45,"lon":0,"radius_m":0.1})",
                         R"({"type":"cursor_at","proto":"2.0","req":1,"lat":45,"lon":0,"radius_m":6000})",
                         R"({"type":"cursor_at","proto":"2.0","req":1,"lat":45,"lon":0})"};
  for (const char* x : badAt) {
    CHECK(ParseEnvelope(x, j, type, major, err));
    CHECK(!Decode(j, a2, err));
  }
  // contact_at et sa réponse (T19k)
  ContactAt k;
  k.req = 5;
  k.lat = 48.3801;
  k.lon = -4.4923;
  k.session = "s";
  ContactAt k2;
  CHECK(ParseEnvelope(Encode(k), j, type, major, err) && type == "contact_at" && Decode(j, k2, err));
  CHECK(k2.req == 5 && std::fabs(k2.lat - k.lat) < 1e-12 && std::fabs(k2.lon - k.lon) < 1e-12 && k2.session == "s");
  for (const char* x : {R"({"type":"contact_at","proto":"2.0","lat":91,"lon":0})", R"({"type":"contact_at","proto":"2.0","lat":1})"})
    CHECK(ParseEnvelope(x, j, type, major, err) && !Decode(j, k2, err));
  ContactAtOk ko;
  ko.req = 5;
  ko.id = "0a-B";
  ko.pages = 2;
  ko.passes = 3;
  ContactAtOk ko2;
  CHECK(ParseEnvelope(Encode(ko), j, type, major, err) && type == "contact_at_ok" && Decode(j, ko2, err));
  CHECK(ko2.id == "0a-B" && ko2.pages == 2 && ko2.passes == 3);
  for (const char* id : {"", "a b", "a&b", "a/../b"}) {  // il entre dans une adresse
    ko.id = id;
    CHECK(ParseEnvelope(Encode(ko), j, type, major, err) && !Decode(j, ko2, err));
  }
  // erreur avec motif (not_found)
  Error e;
  e.code = "not_found";
  e.message = "aucun ping à moins de 60 m";
  e.req = 12;
  e.reason = "no_ping";
  Error e2;
  CHECK(ParseEnvelope(Encode(e), j, type, major, err) && Decode(j, e2, err) && e2.reason == "no_ping" && e2.req == 12);
  // status d'un service au repos qui n'a rien enregistré : sans session, accepté (curseur sans enregistrement) ;
  // sans session hors repos : refusé
  {
    Status st;
    st.hbVersion = "0.1.0";
    st.host = "essai";
    Status back;
    CHECK(ParseEnvelope(Encode(st), j, type, major, err) && Decode(j, back, err) && back.session.empty());
    st.state = "live";
    CHECK(ParseEnvelope(Encode(st), j, type, major, err) && !Decode(j, back, err));
  }
  std::printf("Messages du curseur : OK\n");
  return 0;
}

int TestCursorClient() {
  FakeHb hb;
  std::string err;
  CHECK(hb.start(err));
  const std::string S1 = "11111111-0000-4000-8000-000000000000";
  Client cl;
  ClientOptions o;
  o.host = "127.0.0.1";
  o.port = hb.srv.port();
  o.version = "essai";
  o.clientId = "cccccccc-0000-4000-8000-000000000000";
  o.retryMs = 200;
  o.subscribe = {"status", "soundings", "journal", "tiles", "cursor"};
  CHECK(cl.requestCursorAt(48, -4, 50) == -1);  // pas encore connecté
  cl.start(o);
  std::string msg, type;
  Json j;
  bool major = false;
  CHECK(hb.wait(1, msg));
  Hello h;
  CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, h, err) && h.subscribe.back() == "cursor");
  hb.send(StatusText(S1));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  CHECK(!cl.view().hasCursor);

  // curseur poussé (clic dans la page), puis effacé
  hb.send(Encode(MakeCursor()));
  CHECK(WaitFor([&] { return cl.view().hasCursor; }));
  ClientView v = cl.view();
  CHECK(v.cursor.ping == 312 && v.cursor.origin == "echogram" && v.cursorSession == "2026-11-26_1000");
  const uint64_t ch0 = v.cursorChanges;
  Cursor clr;
  clr.clear = true;
  hb.send(Encode(clr));
  CHECK(WaitFor([&] { return !cl.view().hasCursor; }));
  CHECK(cl.view().cursorChanges == ch0 + 1 && cl.view().cursorSession == "2026-11-26_1000");

  // demande de la carte → curseur avec req
  const int64_t r1 = cl.requestCursorAt(48.3801, -4.4923, 1e6, "2026-11-26_1000");  // rayon borné à 5 km
  CHECK(r1 > 0 && cl.view().cursorPending);
  CHECK(hb.wait(2, msg));
  CursorAt a;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "cursor_at" && Decode(j, a, err));
  CHECK(a.req == r1 && std::fabs(a.radiusM - kCursorRadiusMax) < 1e-9 && a.session == "2026-11-26_1000");
  Cursor rep = MakeCursor();
  rep.origin = "map";
  rep.req = a.req;
  rep.distanceM = 2.5;
  hb.send(Encode(rep));
  CHECK(WaitFor([&] { return !cl.view().cursorPending; }));
  v = cl.view();
  CHECK(v.hasCursor && v.cursor.origin == "map" && v.cursorAnswers == 1 && v.cursorErrorCode.empty());
  CHECK(std::isfinite(v.cursorRttMs) && v.cursorRttMs >= 0 && std::fabs(v.cursor.distanceM - 2.5) < 1e-12);
  std::printf("aller-retour cursor_at (faux service, boucle locale) : %.2f ms\n", v.cursorRttMs);

  // demande refusée : not_found / no_ping ; l'erreur ne reste pas comme panne de la connexion
  const int64_t r2 = cl.requestCursorAt(10, 10, 20);
  CHECK(hb.wait(3, msg));
  Error e;
  e.code = "not_found";
  e.message = "aucun ping à moins de 20 m";
  e.req = r2;
  e.reason = "no_ping";
  hb.send(Encode(e));
  CHECK(WaitFor([&] { return !cl.view().cursorPending; }));
  v = cl.view();
  CHECK(v.cursorErrorCode == "not_found" && v.cursorErrorReason == "no_ping" && v.cursorAnswers == 2);
  CHECK(v.hasCursor && v.error.empty());  // le curseur précédent reste

  // contact demandé depuis la carte (T19k) : réponse, refus
  const int64_t r3 = cl.requestContactAt(48.38, -4.49, "s");
  CHECK(r3 > r2 && cl.view().contactPending && hb.wait(4, msg));
  ContactAt ka;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "contact_at" && Decode(j, ka, err) && ka.req == r3 && ka.session == "s");
  ContactAtOk kr;
  kr.req = r3;
  kr.id = "id-1";
  kr.passes = 2;
  hb.send(Encode(kr));
  CHECK(WaitFor([&] { return !cl.view().contactPending; }));
  CHECK(cl.view().contactErrorCode.empty() && cl.view().contactAnswer.id == "id-1" && cl.view().contactAnswer.passes == 2);
  e.req = cl.requestContactAt(10, 10);
  CHECK(hb.wait(5, msg));
  hb.send(Encode(e));
  CHECK(WaitFor([&] { return !cl.view().contactPending; }));
  CHECK(cl.view().contactErrorCode == "not_found" && cl.view().error.empty() && cl.view().cursorAnswers == 2);

  // déconnexion : curseur oublié, demande en cours close (« lost ») ; reconnexion : hello avec « cursor »
  cl.requestCursorAt(10, 10, 20);
  cl.requestContactAt(10, 10);
  CHECK(hb.wait(7, msg));
  hb.srv.close(hb.client);
  CHECK(WaitFor([&] { return !cl.view().hasCursor && !cl.view().cursorPending; }));
  CHECK(cl.view().cursorErrorCode == "lost" && !cl.view().contactPending && cl.view().contactErrorCode == "lost");
  CHECK(hb.wait(8, msg) && msg.find("\"cursor\"") != std::string::npos);
  cl.stop();
  std::printf("Client et curseur : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 5. contacts (T19e)
std::string ThumbPng(int seed, int side = 128) {
  std::vector<uint8_t> px(size_t(side) * size_t(side)), rgb(768);
  for (size_t k = 0; k < px.size(); ++k) px[k] = uint8_t((k * 7 + size_t(seed)) % 251);
  for (size_t k = 0; k < rgb.size(); ++k) rgb[k] = uint8_t(k / 3);
  std::string png;
  util::EncodePngIndexed(side, side, px.data(), rgb.data(), 256, png);
  return png;
}

Contact MakeContact(int n) {
  Contact c;
  char id[40];
  std::snprintf(id, sizeof id, "9b1c0000-0000-4000-8000-%012d", n);
  c.id = id;
  c.t = 1794393012400000LL + n;
  c.lat = 48.379580412;
  c.lon = -4.490690023;
  c.kind = "wreck";
  c.label = "Épave « ? » \"1\"";
  c.note = "ligne 1\nligne 2";
  c.lengthM = 14;
  c.heightM = 2.71;
  c.recipe = "sonar";
  c.simulated = true;
  return c;
}

Contacts MakeContacts(const std::string& product, int64_t seq, int n, bool thumb) {
  Contacts m;
  m.session = "S";
  m.product = product;
  m.seq = seq;
  Contact c = MakeContact(n);
  if (thumb) {
    c.thumbBin = 1;
    c.thumbBox[0] = -4.4908, c.thumbBox[1] = 48.3795, c.thumbBox[2] = -4.4906, c.thumbBox[3] = 48.3797;
  }
  m.contacts.push_back(c);
  return m;
}

int TestContactsMessages() {
  Json j;
  std::string type, err;
  bool major = false;
  Contacts m = MakeContacts("P", 4, 1, true), r;
  m.contacts[0].outline = {{{48.3796, -4.4908}}, {{48.3797, -4.4906}}, {{48.3795, -4.4905}}};  // contour (v0.25)
  m.contacts.push_back(MakeContact(2));
  m.replay = true;
  m.req = 3;
  const std::string text = Encode(m);
  CHECK(ParseEnvelope(text, j, type, major, err) && type == "contacts" && Decode(j, r, err));
  CHECK(r.session == "S" && r.product == "P" && r.seq == 4 && !r.remove && r.replay && r.req == 3);
  CHECK(r.contacts.size() == 2 && r.contacts[0].thumbBin == 1 && r.contacts[1].thumbBin == 0);
  const Contact &a = m.contacts[0], &b = r.contacts[0];
  CHECK(b.id == a.id && b.t == a.t && b.kind == a.kind && b.label == a.label && b.note == a.note);
  CHECK(std::fabs(b.lat - a.lat) < 1e-9 && std::fabs(b.lon - a.lon) < 1e-9);
  CHECK(b.lengthM == 14 && std::isnan(b.widthM) && b.heightM == 2.71 && std::isnan(b.confidence));
  CHECK(b.origin == "operator" && b.state == "proposed" && b.recipe == "sonar" && b.simulated);
  CHECK(std::fabs(b.thumbBox[1] - 48.3795) < 1e-9);
  CHECK(b.outline.size() == 3 && std::fabs(b.outline[1][0] - 48.3797) < 1e-9 && std::fabs(b.outline[2][1] + 4.4905) < 1e-9);
  CHECK(r.contacts[1].outline.empty() && text.find("\"outline\"") == text.find("\"outline\":[[48.3796,-4.4908]"));
  // suppression : seul l'identifiant
  Contacts d = MakeContacts("P", 5, 1, true);
  d.remove = true;
  const std::string dt = Encode(d);
  CHECK(dt.find("\"contacts\":[{\"id\":\"" + a.id + "\"}]") != std::string::npos);
  CHECK(ParseEnvelope(dt, j, type, major, err) && Decode(j, r, err) && r.remove && r.contacts.size() == 1);
  // messages abîmés : refusés en entier
  const auto refused = [&](const std::string& from, const std::string& to) {
    std::string t = text;
    const size_t at = t.find(from);
    if (at == std::string::npos) return false;
    t.replace(at, from.size(), to);
    return ParseEnvelope(t, j, type, major, err) && !Decode(j, r, err) && err.compare(0, 8, "contacts") == 0;
  };
  CHECK(refused("\"upsert\"", "\"merge\""));
  CHECK(refused("\"lat\":48.", "\"lat\":148."));
  CHECK(refused("\"lat\":48.379580412", "\"lat\":null"));
  CHECK(refused(a.id, "pas-un-uuid"));
  CHECK(refused(a.id, m.contacts[1].id));  // identifiant répété
  CHECK(refused("[14,null,2.71]", "[14,2.71]"));
  CHECK(refused("[14,null,2.71]", "[14,-1,2.71]"));
  CHECK(refused("\"bin\":1", "\"bin\":2"));
  CHECK(refused("\"proposed\"", "\"douteux\""));
  CHECK(refused("\"confidence\":null", "\"confidence\":1.5"));
  CHECK(refused("\"seq\":4", "\"seq\":-4"));
  CHECK(refused("ligne 1", std::string(kMaxNoteBytes + 1, 'x')));
  CHECK(refused("[[48.3796,-4.4908],", "["));                          // contour de 2 sommets
  CHECK(refused("[48.3796,-4.4908]", "[148.3796,-4.4908]"));           // sommet hors limites
  CHECK(refused("[48.3796,-4.4908]", "[48.3796]"));                    // sommet incomplet
  CHECK(refused("\"outline\":[", "\"outline\":3,\"x\":["));              // pas une liste
  {
    Contacts big = MakeContacts("P", 6, 1, false), rb;
    big.contacts[0].outline.assign(kMaxOutlinePoints + 1, {{48.38, -4.49}});
    CHECK(ParseEnvelope(Encode(big), j, type, major, err) && !Decode(j, rb, err));  // plus de 64 sommets
  }
  // hello et fetch
  Hello h, h2;
  h.hasResume = true;
  h.resumeContacts["P"] = 4;
  CHECK(ParseEnvelope(Encode(h), j, type, major, err) && Decode(j, h2, err) && h2.resumeContacts.at("P") == 4);
  Fetch f, f2;
  f.session = "S";
  f.req = 8;
  f.hasContacts = true;
  f.contactsProduct = "P";
  CHECK(ParseEnvelope(Encode(f), j, type, major, err) && Decode(j, f2, err));
  CHECK(f2.hasContacts && f2.contactsProduct == "P" && !f2.hasTiles && !f2.hasSoundings);
  // vignette : PNG relu à l'identique ; tout octet changé est refusé, toute coupure aussi
  const std::string png = ThumbPng(1, 16);
  int w = 0, hh = 0;
  std::vector<uint8_t> px, rgb;
  CHECK(util::DecodePngIndexed(png, 16, w, hh, px, rgb, err) && w == 16 && hh == 16 && rgb.size() == 768);
  for (size_t k = 0; k < px.size(); ++k) CHECK(px[k] == uint8_t((k * 7 + 1) % 251));
  CHECK(!util::DecodePngIndexed(png, 15, w, hh, px, rgb, err));
  for (size_t k = 0; k < png.size(); ++k) {
    std::string bad = png;
    bad[k] = char(bad[k] ^ 0x41);
    CHECK(!CheckThumb(bad, err));
    CHECK(!CheckThumb(png.substr(0, k), err));
  }
  CHECK(CheckThumb(png, err) && !CheckThumb(png + "x", err) && !CheckThumb(ThumbPng(1, kMaxThumbSide + 1), err));
  std::printf("messages contacts, vignettes PNG : OK (vignette 128 × 128 : %zu octets)\n", ThumbPng(1).size());
  return 0;
}

int TestContactsClient() {
  FakeHb hb;
  std::string err, msg, type;
  CHECK(hb.start(err));
  Client cl;
  ClientOptions o;
  o.host = "127.0.0.1";
  o.port = hb.srv.port();
  o.retryMs = 200;
  o.subscribe = {"status", "contacts"};
  cl.start(o);
  CHECK(hb.wait(1, msg));
  Status st;
  st.session = "autre";  // contacts d'une autre session que celle du service : gardés aussi (Q69 h 1)
  st.state = "live";
  StatusProduct p;
  p.id = "P";
  p.kind = "contacts";
  p.seq = 3;
  p.session = "S";
  st.products.push_back(p);
  hb.send(Encode(st));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  CHECK(cl.view().status.products[0].session == "S" && cl.view().status.products[0].seq == 3);
  const std::string png = ThumbPng(3);
  const auto withThumb = [&](int64_t seq, int n, const std::string& image) {
    return std::vector<net::WsMessage>{{false, Encode(MakeContacts("P", seq, n, true))}, {true, EncodeBinary(1, image)}};
  };
  hb.sendAll(withThumb(2, 1, png));
  hb.send(Encode(MakeContacts("P", 5, 2, false)));  // seq sauté : contact remplacé entre-temps, pas un trou
  Contacts d = MakeContacts("P", 6, 1, false);
  d.remove = true;
  hb.send(Encode(d));
  CHECK(WaitFor([&] { return cl.view().contactMessages == 3; }));
  std::vector<ContactBatch> got;
  CHECK(cl.takeContacts(got) == 3 && cl.view().fetches == 0);
  CHECK(got[0].seq == 2 && got[0].session == "S" && got[0].thumbs[0] == png && got[0].contacts[0].simulated);
  CHECK(got[1].seq == 5 && got[1].thumbs.size() == 1 && got[1].thumbs[0].empty());
  CHECK(got[2].remove && got[2].contacts[0].id == got[0].contacts[0].id);
  // message refusé sans vignette annoncée : ignoré, connexion gardée
  const uint64_t c0 = cl.view().connects;
  std::string bad = Encode(MakeContacts("P", 7, 3, false));
  bad.replace(bad.find("upsert"), 6, "upzert");
  hb.send(bad);
  CHECK(WaitFor([&] { return cl.view().contactsRefused == 1; }));
  CHECK(cl.view().connects == c0 && cl.takeContacts(got) == 0);
  // vignette abîmée : contact non gardé, connexion fermée, reprise au dernier seq reçu en entier
  std::string broken = png;
  broken[broken.size() / 2] = char(broken[broken.size() / 2] ^ 0x10);
  hb.sendAll(withThumb(8, 4, broken));
  CHECK(WaitFor([&] { return cl.view().connects > c0; }));
  CHECK(hb.wait(2, msg));
  Json j;
  bool major = false;
  Hello h;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "hello" && Decode(j, h, err));
  CHECK(h.hasResume && h.resumeContacts.size() == 1 && h.resumeContacts.at("P") == 6 && cl.takeContacts(got) == 0);
  hb.send(Encode(st));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  hb.sendAll(withThumb(8, 4, png));
  CHECK(WaitFor([&] { return cl.view().contactMessages == 4; }));
  CHECK(cl.takeContacts(got) == 1 && got[0].thumbs[0] == png);
  // vignette annoncée jamais envoyée : connexion fermée
  const uint64_t c1 = cl.view().connects;
  hb.sendAll({{false, Encode(MakeContacts("P", 9, 5, true))}, {false, Encode(st)}});
  CHECK(WaitFor([&] { return cl.view().connects > c1; }));
  CHECK(hb.wait(3, msg));
  CHECK(ParseEnvelope(msg, j, type, major, err) && Decode(j, h, err) && h.resumeContacts.at("P") == 8);
  hb.send(Encode(st));
  CHECK(WaitFor([&] { return cl.view().state == LinkState::Connected; }));
  CHECK(cl.takeContacts(got) == 0 && cl.fetchContacts("S", "P"));
  CHECK(hb.wait(4, msg));
  Fetch f;
  CHECK(ParseEnvelope(msg, j, type, major, err) && type == "fetch" && Decode(j, f, err) && f.contactsProduct == "P");
  cl.stop();
  hb.srv.stop();
  std::printf("client du direct : contacts, vignettes, suppression, reprise : OK\n");
  return 0;
}

// Contacts exportés en GPX et en GeoJSON (T19h) : point, contour antihoraire et fermé, textes échappés
// Journal d'OpenCPN : une ligne par changement d'état, pas à chaque nouvel essai
int TestLinkStateLog() {
  using S = LinkState;
  S logged = S::Stopped;
  std::vector<S> out;
  for (S s : {S::Connecting, S::Disconnected, S::Connecting, S::Disconnected, S::Connecting, S::Disconnected,  // absent
              S::Connecting, S::Connected, S::Disconnected, S::Connecting, S::Disconnected,                    // perdu
              S::Connecting, S::Connected, S::Incompatible, S::Incompatible})
    if (LinkStateToLog(s, logged)) out.push_back(s);
  CHECK((out == std::vector<S>{S::Disconnected, S::Connected, S::Disconnected, S::Connected, S::Incompatible}));
  logged = S::Stopped;  // réglages changés (autre adresse) : l'absence est écrite de nouveau
  CHECK(LinkStateToLog(S::Disconnected, logged) && !LinkStateToLog(S::Disconnected, logged));
  std::printf("états de la liaison dans le journal : OK\n");
  return 0;
}

int TestContactExport() {
  Contact c;
  c.id = "a-1";
  c.t = 1798020000000000LL;
  c.lat = 48.301;
  c.lon = -4.499;
  c.kind = "wreck";
  c.label = "Épave <A&B>";
  c.note = "mât \"couché\"\n";
  c.lengthM = 20;
  c.outline = {{{48.0, -4.0}}, {{48.1, -4.0}}, {{48.1, -3.9}}};  // horaire (nord, puis est)
  Contact d = c;
  d.id = "b-2";
  d.simulated = true;
  d.outline.clear();
  const std::string gpx = ContactsGpx({{c, "s"}, {d, "s"}}, "Essai");
  CHECK(gpx.find("Épave &lt;A&amp;B&gt;") != std::string::npos && gpx.find("<A&B>") == std::string::npos);
  CHECK(gpx.find("SIMULATION") != std::string::npos);
  CHECK(ContactsGpx({{c, "s"}}, "Essai").find("SIMULATION") == std::string::npos);
  Json j;
  std::string err;
  CHECK(Json::Parse(ContactsGeoJson({{c, "s"}, {d, "s"}}, "Essai"), j, err));
  const auto& f = j["features"].items();
  CHECK(f.size() == 3 && j["simulated"].boolean());
  CHECK(f[0]["geometry"]["type"].str() == "Point" && f[1]["geometry"]["type"].str() == "Polygon");
  CHECK(f[0]["properties"]["id"].str() == "a-1" && f[1]["properties"]["id"].str() == "a-1");
  CHECK(f[0]["properties"]["part"].str() == "point" && f[1]["properties"]["part"].str() == "outline");
  CHECK(f[0]["properties"]["note"].str() == c.note && f[0]["properties"]["width_m"].isNull());
  const auto& ring = f[1]["geometry"]["coordinates"].items()[0].items();
  CHECK(ring.size() == 4);
  double area = 0;
  for (size_t k = 0; k + 1 < ring.size(); ++k)
    area += ring[k].items()[0].num() * ring[k + 1].items()[1].num() - ring[k + 1].items()[0].num() * ring[k].items()[1].num();
  CHECK(area > 0 && ring[0].items()[0].num() == ring[3].items()[0].num() && ring[0].items()[1].num() == ring[3].items()[1].num());
  // contour qui se croise (nœud papillon) : mêmes sommets, polygone simple (le carré)
  c.outline = {{{48.0, -4.0}}, {{48.1, -3.9}}, {{48.1, -4.0}}, {{48.0, -3.9}}};
  const std::string bowtie = ContactsGeoJson({{c, "s"}}, "Essai");
  CHECK(Json::Parse(bowtie, j, err) && j["features"].size() == 2);
  const auto& sq = j["features"].items()[1]["geometry"]["coordinates"].items()[0].items();
  CHECK(sq.size() == 5);
  for (size_t k = 0; k + 1 < sq.size(); ++k)  // côtés du carré seulement, aucune diagonale
    CHECK((sq[k].items()[0].num() == sq[k + 1].items()[0].num()) != (sq[k].items()[1].num() == sq[k + 1].items()[1].num()));
  std::printf("contacts exportés (GPX, GeoJSON) : OK\n");
  return 0;
}

}  // namespace

int main() {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  if (TestMessages()) return 1;
  if (TestWebSocket()) return 1;
  if (TestLastMessage()) return 1;
  if (TestClient()) return 1;
  if (TestTilesMessages()) return 1;
  if (TestTilesClient()) return 1;
  if (TestCursorMessages()) return 1;
  if (TestCursorClient()) return 1;
  if (TestContactsMessages()) return 1;
  if (TestContactsClient()) return 1;
  if (TestContactExport()) return 1;
  if (TestLinkStateLog()) return 1;
  std::printf("c2 : tous les essais réussis\n");
  return 0;
}
