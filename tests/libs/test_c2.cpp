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
// Sondes inventées pour l'essai (aucune donnée réelle).

#include "bathycore/c2/Client.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/Json.h"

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
  net::WsServer srv;
  std::mutex m;
  std::deque<net::WsMessage> got;
  std::atomic<int> opened{0}, closed{0};
  net::WsServer::ClientId last = 0;
  net::WsServer::Handlers h;
  net::WsPeer peer;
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
  std::atomic<int> pages{0};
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

  net::WsClient cl;
  std::deque<net::WsMessage> echo;
  std::atomic<bool> peerClosed{false};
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

// ---------------------------------------------------------------- 3. client du direct face à un faux service
struct FakeHb {
  net::WsServer srv;
  std::mutex m;
  std::condition_variable cv;
  std::vector<std::string> rx;  // messages reçus (texte)
  net::WsServer::ClientId client = 0;
  bool open = false;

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

}  // namespace

int main() {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  if (TestMessages()) return 1;
  if (TestWebSocket()) return 1;
  if (TestClient()) return 1;
  std::printf("c2 : tous les essais réussis\n");
  return 0;
}
