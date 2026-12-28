// OpenBathy - libs/net : serveur et client WebSocket (RFC 6455) sur CivetWeb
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

#include "bathycore/net/WebSocket.h"

#include "civetweb.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace bathycore::net {

namespace {

// Codes d'opération (RFC 6455 § 5.2)
constexpr int kOpContinuation = 0x0, kOpText = 0x1, kOpBinary = 0x2, kOpClose = 0x8;
constexpr int kFin = 0x80;
constexpr size_t kMaxMessage = 64u << 20;  // message reçu plus grand : connexion fermée

// CivetWeb : initialisation globale comptée (Winsock sous Windows)
std::mutex g_libMutex;
int g_libCount = 0;

void LibAcquire() {
  std::lock_guard<std::mutex> lk(g_libMutex);
  if (g_libCount++ == 0) mg_init_library(0);
}
void LibRelease() {
  std::lock_guard<std::mutex> lk(g_libMutex);
  if (--g_libCount == 0) mg_exit_library();
}

// Recolle les fragments d'un message ; rend 1 (message complet dans `out`), 0 (à suivre), -1 (erreur)
int Assemble(int flags, const char* data, size_t len, int& fragOp, std::string& frag, WsMessage& out) {
  const int op = flags & 0x0F;
  if (op == kOpText || op == kOpBinary) {
    fragOp = op;
    frag.assign(data, len);
  } else if (op == kOpContinuation) {
    if (fragOp == 0) return -1;
    if (frag.size() + len > kMaxMessage) return -1;
    frag.append(data, len);
  } else {
    return 0;  // trames de contrôle (ping, pong) : ignorées ici
  }
  if (frag.size() > kMaxMessage) return -1;
  if (!(flags & kFin)) return 0;
  out.binary = fragOp == kOpBinary;
  out.data.swap(frag);
  frag.clear();
  fragOp = 0;
  return 1;
}

#if defined(_WIN32)
using Sock = SOCKET;
const Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
const Sock kNoSock = -1;
void CloseSock(Sock s) { ::close(s); }
#endif

// Sondage TCP borné : CivetWeb attend jusqu'à 10 s une connexion sans réponse, sans pouvoir être interrompu.
bool ProbeTcp(const std::string& host, int port, int timeoutMs, std::string& err) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
    err = "hôte inconnu (" + host + ")";
    return false;
  }
  bool ok = false;
  err = "connexion refusée";
  for (addrinfo* a = res; a && !ok; a = a->ai_next) {
    Sock s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (s == kNoSock) continue;
#if defined(_WIN32)
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    const int r = ::connect(s, a->ai_addr, static_cast<int>(a->ai_addrlen));
    if (r == 0) {
      ok = true;
    } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
      fd_set wr, ex;
      FD_ZERO(&wr);
      FD_ZERO(&ex);
      FD_SET(s, &wr);
      FD_SET(s, &ex);
      timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
      const int n = select(0, nullptr, &wr, &ex, &tv);
      if (n > 0 && FD_ISSET(s, &wr)) {
        int e = 0;
        int el = sizeof(e);
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&e), &el);
        ok = e == 0;
      } else if (n == 0) {
        err = "pas de réponse";
      }
    }
#else
    const int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, fl | O_NONBLOCK);
    const int r = ::connect(s, a->ai_addr, a->ai_addrlen);
    if (r == 0) {
      ok = true;
    } else if (errno == EINPROGRESS) {
      pollfd p{s, POLLOUT, 0};
      const int n = poll(&p, 1, timeoutMs);
      if (n > 0) {
        int e = 0;
        socklen_t el = sizeof(e);
        getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &el);
        ok = e == 0;
      } else if (n == 0) {
        err = "pas de réponse";
      }
    }
#endif
    CloseSock(s);
  }
  freeaddrinfo(res);
  if (ok) err.clear();
  return ok;
}

}  // namespace

// ============================================================ serveur

struct WsServer::Impl {
  struct Client {
    ClientId id = 0;
    mg_connection* conn = nullptr;
    std::mutex qm;
    std::condition_variable qcv;
    std::deque<WsMessage> q;
    size_t qbytes = 0;
    size_t writing = 0;    // octets du message retiré de la file, en cours d'écriture
    bool closing = false;  // fermeture demandée (file abandonnée)
    bool closeAfter = false;  // fermeture quand la file sera vide
    bool gone = false;     // connexion terminée : plus d'écriture
    std::thread th;
    std::string frag;  // fil de lecture de CivetWeb seulement
    int fragOp = 0;
  };

  mg_context* ctx = nullptr;
  Options opt;
  Handlers h;
  int port = 0;
  mutable std::mutex m;
  ClientId next = 1;
  std::map<ClientId, std::shared_ptr<Client>> clients;
  bool lib = false;

  std::shared_ptr<Client> find(ClientId c) const {
    std::lock_guard<std::mutex> lk(m);
    auto it = clients.find(c);
    return it == clients.end() ? nullptr : it->second;
  }

  static void Sender(std::shared_ptr<Client> c) {
    for (;;) {
      WsMessage msg;
      bool closeNow = false;
      {
        std::unique_lock<std::mutex> lk(c->qm);
        c->qcv.wait(lk, [&] { return c->gone || c->closing || c->closeAfter || !c->q.empty(); });
        if (c->gone) return;
        if (c->closing || (c->closeAfter && c->q.empty())) {
          closeNow = true;
        } else {
          msg = std::move(c->q.front());
          c->q.pop_front();
          c->qbytes -= msg.data.size();
          c->writing = msg.data.size();
        }
      }
      if (closeNow) {
        // trame de fermeture : le client répond ou coupe, la boucle de lecture de CivetWeb s'arrête alors
        // (mg_close_connection n'est pas sûr ici : il fermerait la connexion si la boucle venait de finir)
        mg_websocket_write(c->conn, MG_WEBSOCKET_OPCODE_CONNECTION_CLOSE, "", 0);
        std::unique_lock<std::mutex> lk(c->qm);
        c->qcv.wait(lk, [&] { return c->gone; });
        return;
      }
      const int r = mg_websocket_write(c->conn, msg.binary ? MG_WEBSOCKET_OPCODE_BINARY : MG_WEBSOCKET_OPCODE_TEXT,
                                       msg.data.data(), msg.data.size());
      std::lock_guard<std::mutex> lk(c->qm);
      c->writing = 0;
      if (r <= 0) {
        c->closing = true;
        c->q.clear();
        c->qbytes = 0;
      }
    }
  }

  static int OnConnect(const mg_connection*, void*) { return 0; }

  static int OnHttp(mg_connection* conn, void* cb);  // hors de la classe

  static void OnReady(mg_connection* conn, void* cb);  // hors de la classe : voir sa définition

  static int OnData(mg_connection* conn, int flags, char* data, size_t len, void* cb) {
    auto* d = static_cast<Impl*>(cb);
    auto* c = static_cast<Client*>(mg_get_user_connection_data(conn));
    if (!c) return 0;
    if ((flags & 0x0F) == kOpClose) return 0;
    WsMessage msg;
    const int r = Assemble(flags, data, len, c->fragOp, c->frag, msg);
    if (r < 0) return 0;
    if (r > 0 && d->h.onMessage) d->h.onMessage(c->id, std::move(msg));
    return 1;
  }

  static void OnClose(const mg_connection* conn, void* cb) {
    auto* d = static_cast<Impl*>(cb);
    auto* raw = static_cast<Client*>(mg_get_user_connection_data(conn));
    if (!raw) return;
    std::shared_ptr<Client> c;
    {
      std::lock_guard<std::mutex> lk(d->m);
      auto it = d->clients.find(raw->id);
      if (it != d->clients.end()) {
        c = it->second;
        d->clients.erase(it);
      }
    }
    if (!c) return;
    {
      std::lock_guard<std::mutex> lk(c->qm);
      c->gone = true;
      c->q.clear();
      c->qbytes = 0;
    }
    c->qcv.notify_all();
    if (c->th.joinable()) c->th.join();
    if (d->h.onClose) d->h.onClose(c->id);
  }
};

// Hors du corps de la structure (fonction non « inline ») : le type de la lambda du fil d'envoi reste caché
// (GCC rend visible celui d'une lambda d'une fonction inline : essai bathyview_exports)
void WsServer::Impl::OnReady(mg_connection* conn, void* cb) {
  auto* d = static_cast<Impl*>(cb);
  auto c = std::make_shared<Client>();
  c->conn = conn;
  {
    std::lock_guard<std::mutex> lk(d->m);
    c->id = d->next++;
    d->clients[c->id] = c;
  }
  mg_set_user_connection_data(conn, c.get());
  c->th = std::thread([c] { Sender(c); });  // lambda : aucun type de std::thread visible hors du module
  WsPeer peer;
  if (const mg_request_info* ri = mg_get_request_info(conn)) {
    peer.ip = ri->remote_addr;
    peer.address = peer.ip + ":" + std::to_string(ri->remote_port);
    if (ri->query_string) peer.query = ri->query_string;
  }
  if (const char* o = mg_get_header(conn, "Origin")) peer.origin = o;
  if (const char* hh = mg_get_header(conn, "Host")) peer.host = hh;
  if (d->h.onOpen) d->h.onOpen(c->id, peer);
}

int WsServer::Impl::OnHttp(mg_connection* conn, void* cb) {
  auto* d = static_cast<Impl*>(cb);
  const mg_request_info* ri = mg_get_request_info(conn);
  if (!ri || !d->opt.http) return 0;
  HttpRequest rq;
  rq.method = ri->request_method ? ri->request_method : "";
  rq.path = ri->local_uri ? ri->local_uri : "/";
  rq.query = ri->query_string ? ri->query_string : "";
  rq.ip = ri->remote_addr;
  if (const char* hh = mg_get_header(conn, "Host")) rq.host = hh;
  if (rq.method == "POST" || rq.method == "PUT") {
    char buf[4096];
    int n = 0;
    while (rq.body.size() < (64u << 10) && (n = mg_read(conn, buf, sizeof(buf))) > 0)
      rq.body.append(buf, static_cast<size_t>(n));
  }
  HttpResponse rs;
  try {
    d->opt.http(rq, rs);
  } catch (...) {
    rs = HttpResponse();
    rs.status = 500;
    rs.body = "erreur interne";
  }
  if (rs.status < 100 || rs.status > 599) rs.status = 500;
  mg_response_header_start(conn, rs.status);
  mg_response_header_add(conn, "Content-Type", rs.contentType.c_str(), -1);
  const std::string len = std::to_string(rs.body.size());
  mg_response_header_add(conn, "Content-Length", len.c_str(), -1);
  mg_response_header_add(conn, "Cache-Control", "no-store", -1);
  mg_response_header_add(conn, "X-Content-Type-Options", "nosniff", -1);
  for (const auto& kv : rs.headers) mg_response_header_add(conn, kv.first.c_str(), kv.second.c_str(), -1);
  mg_response_header_send(conn);
  if (rq.method != "HEAD" && !rs.body.empty()) mg_write(conn, rs.body.data(), rs.body.size());
  return rs.status;
}

WsServer::WsServer() = default;
WsServer::~WsServer() { stop(); }

bool WsServer::start(const Options& o, Handlers h, std::string& err) {
  stop();
  auto d = std::make_shared<Impl>();
  d->opt = o;
  d->h = std::move(h);
  LibAcquire();
  d->lib = true;
  const std::string ports = (o.address.empty() ? std::string() : o.address + ":") + std::to_string(o.port);
  const std::string threads = std::to_string(o.threads > 0 ? o.threads : 4);
  const char* options[] = {"listening_ports", ports.c_str(),
                           "num_threads", threads.c_str(),
                           "request_timeout_ms", "10000",  // envoi bloqué au-delà : client fermé
                           "websocket_timeout_ms", "2000",  // la boucle de lecture vérifie l'arrêt
                           "enable_keep_alive", "no",
                           nullptr, nullptr};
  mg_callbacks cbs;
  std::memset(&cbs, 0, sizeof(cbs));
  mg_init_data init;
  std::memset(&init, 0, sizeof(init));
  init.callbacks = &cbs;
  init.user_data = d.get();
  init.configuration_options = options;
  char ebuf[256] = {0};
  mg_error_data ed;
  std::memset(&ed, 0, sizeof(ed));
  ed.text = ebuf;
  ed.text_buffer_size = sizeof(ebuf);
  d->ctx = mg_start2(&init, &ed);
  if (!d->ctx) {
    err = "écoute impossible sur " + (o.address.empty() ? std::string("0.0.0.0") : o.address) + ":" +
          std::to_string(o.port) + (ebuf[0] ? std::string(" (") + ebuf + ")" : std::string());
    LibRelease();
    return false;
  }
  mg_set_websocket_handler(d->ctx, o.path.c_str(), &Impl::OnConnect, &Impl::OnReady, &Impl::OnData,
                           &Impl::OnClose, d.get());
  // pages : toute requête qui n'est pas une ouverture de WebSocket (CivetWeb choisit le gestionnaire WebSocket pour
  // celles-ci) ; enregistrées après la WebSocket, comme elle
  if (o.http) mg_set_request_handler(d->ctx, "/", &Impl::OnHttp, d.get());
  mg_server_port sp[4];
  std::memset(sp, 0, sizeof(sp));
  const int n = mg_get_server_ports(d->ctx, 4, sp);
  d->port = n > 0 ? sp[0].port : o.port;
  d_ = d;
  return true;
}

void WsServer::stop() {
  auto d = d_;
  if (!d) return;
  if (d->ctx) mg_stop(d->ctx);  // ferme les connexions : OnClose pour chacune
  d->ctx = nullptr;
  // clients restants (ne devrait pas arriver) : fils d'envoi arrêtés
  std::map<ClientId, std::shared_ptr<Impl::Client>> rest;
  {
    std::lock_guard<std::mutex> lk(d->m);
    rest.swap(d->clients);
  }
  for (auto& kv : rest) {
    {
      std::lock_guard<std::mutex> lk(kv.second->qm);
      kv.second->gone = true;
    }
    kv.second->qcv.notify_all();
    if (kv.second->th.joinable()) kv.second->th.join();
  }
  if (d->lib) LibRelease();
  d->lib = false;
  d_.reset();
}

bool WsServer::running() const { return d_ && d_->ctx; }
int WsServer::port() const { return d_ ? d_->port : 0; }

bool WsServer::send(ClientId id, WsMessage msg) {
  if (!d_) return false;
  auto c = d_->find(id);
  if (!c) return false;
  {
    std::lock_guard<std::mutex> lk(c->qm);
    if (c->gone || c->closing || c->closeAfter) return false;
    if (c->qbytes + msg.data.size() > d_->opt.maxQueueBytes) {
      c->closing = true;  // client trop lent : fermé, il rattrapera par resume
      c->q.clear();
      c->qbytes = 0;
    } else {
      c->qbytes += msg.data.size();
      c->q.push_back(std::move(msg));
      c->qcv.notify_all();
      return true;
    }
  }
  c->qcv.notify_all();
  return false;
}

bool WsServer::sendAll(ClientId id, std::vector<WsMessage> msgs) {
  if (!d_) return false;
  auto c = d_->find(id);
  if (!c) return false;
  size_t bytes = 0;
  for (const auto& m : msgs) bytes += m.data.size();
  {
    std::lock_guard<std::mutex> lk(c->qm);
    if (c->gone || c->closing || c->closeAfter) return false;
    if (c->qbytes + bytes > d_->opt.maxQueueBytes) {
      c->closing = true;  // client trop lent : fermé, il rattrapera par resume
      c->q.clear();
      c->qbytes = 0;
    } else {
      c->qbytes += bytes;
      for (auto& m : msgs) c->q.push_back(std::move(m));
      c->qcv.notify_all();
      return true;
    }
  }
  c->qcv.notify_all();
  return false;
}

size_t WsServer::queued(ClientId id) const {
  if (!d_) return 0;
  auto c = d_->find(id);
  if (!c) return 0;
  std::lock_guard<std::mutex> lk(c->qm);
  return c->qbytes + c->writing;
}

void WsServer::close(ClientId id, bool afterQueued) {
  if (!d_) return;
  auto c = d_->find(id);
  if (!c) return;
  {
    std::lock_guard<std::mutex> lk(c->qm);
    if (afterQueued) {
      c->closeAfter = true;
    } else {
      c->closing = true;
      c->q.clear();
      c->qbytes = 0;
    }
  }
  c->qcv.notify_all();
}

// ============================================================ client

bool HttpFetch(const std::string& host, int port, const std::string& method, const std::string& path,
               const std::string& body, const std::string& contentType, int timeoutMs, int& status,
               std::string& response, std::string& err) {
  status = 0;
  response.clear();
  LibAcquire();
  struct Release {
    ~Release() { LibRelease(); }
  } release;
  if (!ProbeTcp(host, port, timeoutMs, err)) return false;
  char ebuf[256] = {0};
  mg_connection* c = mg_connect_client(host.c_str(), port, 0, ebuf, sizeof(ebuf));
  if (!c) {
    err = std::string("connexion HTTP impossible") + (ebuf[0] ? std::string(" : ") + ebuf : "");
    return false;
  }
  std::string head = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) +
                     "\r\nConnection: close\r\nAccept: application/json\r\n";
  if (!body.empty() || method == "POST" || method == "PUT")
    head += "Content-Type: " + contentType + "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
  head += "\r\n";
  bool ok = mg_write(c, head.data(), head.size()) == static_cast<int>(head.size()) &&
            (body.empty() || mg_write(c, body.data(), body.size()) == static_cast<int>(body.size()));
  if (!ok) err = "requête HTTP non envoyée";
  if (ok && mg_get_response(c, ebuf, sizeof(ebuf), timeoutMs) < 0) {
    ok = false;
    err = std::string("pas de réponse HTTP") + (ebuf[0] ? std::string(" : ") + ebuf : "");
  }
  if (ok) {
    const mg_response_info* ri = mg_get_response_info(c);
    status = ri ? ri->status_code : 0;
    char buf[4096];
    int n = 0;
    while (response.size() < (1u << 20) && (n = mg_read(c, buf, sizeof(buf))) > 0)
      response.append(buf, static_cast<size_t>(n));
    if (status <= 0) {
      ok = false;
      err = "réponse HTTP illisible";
    }
  }
  mg_close_connection(c);
  return ok;
}

struct WsClient::Impl {
  std::mutex m;  // protège conn (écriture, fermeture)
  mg_connection* conn = nullptr;
  Handlers h;
  std::mutex sm;  // état vu par le fil de lecture
  bool open = false;
  bool closing = false;
  std::string frag;
  int fragOp = 0;
  bool lib = false;

  static int OnData(mg_connection*, int flags, char* data, size_t len, void* cb) {
    auto* d = static_cast<Impl*>(cb);
    if ((flags & 0x0F) == kOpClose) return 0;
    WsMessage msg;
    const int r = Assemble(flags, data, len, d->fragOp, d->frag, msg);
    if (r < 0) return 0;
    if (r > 0 && d->h.onMessage) d->h.onMessage(std::move(msg));
    return 1;
  }
  static void OnClose(const mg_connection*, void* cb) {
    auto* d = static_cast<Impl*>(cb);
    bool notify = false;
    {
      std::lock_guard<std::mutex> lk(d->sm);
      notify = d->open && !d->closing;
      d->open = false;
    }
    if (notify && d->h.onClose) d->h.onClose();
  }
};

WsClient::WsClient() = default;
WsClient::~WsClient() { close(); }

bool WsClient::connect(const std::string& host, int port, const std::string& path, int timeoutMs, Handlers h,
                       std::string& err) {
  close();
  auto d = std::make_shared<Impl>();
  d->h = std::move(h);
  LibAcquire();
  d->lib = true;
  if (!ProbeTcp(host, port, timeoutMs, err)) {
    LibRelease();
    return false;
  }
  {
    std::lock_guard<std::mutex> lk(d->sm);
    d->open = true;  // avant le premier rappel possible
  }
  char ebuf[256] = {0};
  mg_connection* c = mg_connect_websocket_client(host.c_str(), port, 0, ebuf, sizeof(ebuf), path.c_str(), nullptr,
                                                 &Impl::OnData, &Impl::OnClose, d.get());
  if (!c) {
    err = std::string("poignée de main WebSocket refusée") + (ebuf[0] ? std::string(" : ") + ebuf : "");
    LibRelease();
    return false;
  }
  {
    std::lock_guard<std::mutex> lk(d->m);
    d->conn = c;
  }
  d_ = d;
  return true;
}

bool WsClient::isOpen() const {
  if (!d_) return false;
  std::lock_guard<std::mutex> lk(d_->sm);
  return d_->open;
}

bool WsClient::send(const WsMessage& msg) {
  auto d = d_;
  if (!d) return false;
  std::lock_guard<std::mutex> lk(d->m);
  if (!d->conn) return false;
  {
    std::lock_guard<std::mutex> lk2(d->sm);
    if (!d->open) return false;
  }
  return mg_websocket_client_write(d->conn, msg.binary ? MG_WEBSOCKET_OPCODE_BINARY : MG_WEBSOCKET_OPCODE_TEXT,
                                   msg.data.data(), msg.data.size()) > 0;
}

void WsClient::close() {
  auto d = d_;
  if (!d) return;
  mg_connection* c = nullptr;
  {
    std::lock_guard<std::mutex> lk(d->sm);
    d->closing = true;
  }
  {
    std::lock_guard<std::mutex> lk(d->m);
    c = d->conn;
    d->conn = nullptr;
  }
  if (c) {
    bool wasOpen = false;
    {
      std::lock_guard<std::mutex> lk(d->sm);
      wasOpen = d->open;
    }
    if (wasOpen) mg_websocket_client_write(c, MG_WEBSOCKET_OPCODE_CONNECTION_CLOSE, "", 0);
    mg_close_connection(c);  // attend la fin du fil de lecture (≤ 2 s)
  }
  if (d->lib) LibRelease();
  d->lib = false;
  d_.reset();
}

}  // namespace bathycore::net
