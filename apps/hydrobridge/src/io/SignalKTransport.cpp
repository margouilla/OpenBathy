// OpenBathy - HydroBridge : transport Signal K (client WebSocket d'un serveur Signal K)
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

// Client WebSocket de bathycore::net (CivetWeb) : ouverture = connexion à ws://hôte:port/signalk/v1/stream
// (?subscribe=none), puis envoi de l'abonnement (decode::SignalKSubscription) ; chaque lecture rend un message texte
// entier (comme un datagramme). Lecture anonyme (A-VALIDER Q42 f) ou avec un jeton d'accès (A-VALIDER Q45 c),
// passé dans l'adresse (`&token=` : accepté par signalk-server, que CivetWeb ne permet pas d'ajouter en en-tête).
// Poignée de main refusée (CivetWeb ne rend pas le code HTTP : 401, 403 d'un serveur qui exige un jeton ou refuse
// le jeton, ou 404 d'un serveur qui n'est pas Signal K) : motif « accès refusé », détail qui nomme les causes
// possibles (sans jeton : lecture anonyme refusée ; avec : jeton expiré ou révoqué) ; connexion fermée par le
// serveur avant tout message : motif « connexion fermée », même détail. signalk-server 2.38.0 accepte aussi la
// connexion sans jeton (pour une authentification par la WebSocket) mais n'envoie alors rien, pas même son hello :
// rien reçu kHelloWaitMs après l'ouverture : motif « accès refusé », même détail.

#include "io/Transport.h"

#include "decode/SignalK.h"

#include "bathycore/net/WebSocket.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>

namespace hb::io {

namespace {

// Détail d'un refus : ce qu'il faut faire, puis la cause technique après « — » (sans parenthèses imbriquées)
constexpr const char* kRefusal =
    "le serveur refuse la lecture anonyme : cochez « Allow Readonly Access » dans le serveur, ou cliquez "
    "« Demander l'accès » sur la page ; sinon, ce n'est pas un serveur Signal K";
constexpr const char* kTokenRefusal =
    "le serveur refuse le jeton d'accès, expiré ou révoqué : cliquez « Demander l'accès » sur la page ; sinon, ce "
    "n'est pas un serveur Signal K";

// Jeton dans une adresse : tout sauf A-Z a-z 0-9 - . _ ~ codé en %XX
std::string UrlEncode(const std::string& s) {
  static const char* hex = "0123456789ABCDEF";
  std::string r;
  for (unsigned char ch : s) {
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' ||
        ch == '.' || ch == '_' || ch == '~') {
      r += static_cast<char>(ch);
    } else {
      r += '%';
      r += hex[ch >> 4];
      r += hex[ch & 15];
    }
  }
  return r;
}
constexpr int kHelloWaitMs = 3000;  // le hello arrive aussitôt d'un serveur qui accepte la lecture
constexpr size_t kMaxQueued = 10000;  // messages en attente au plus (fil de la connexion trop lent : plus anciens perdus)

class SignalKTransport final : public Transport {
 public:
  SignalKTransport(std::string host, int port, int timeoutMs, std::string token)
      : host_(std::move(host)), port_(port), cto_(timeoutMs), q_(std::make_shared<Queue>()), token_(std::move(token)) {}
  ~SignalKTransport() override { close(); }

  bool open(std::string& reason, std::string& detail) override {
    close();
    auto q = std::make_shared<Queue>();
    q_ = q;
    bathycore::net::WsClient::Handlers h;
    h.onMessage = [q](bathycore::net::WsMessage&& m) {
      if (m.binary) return;
      std::lock_guard<std::mutex> lk(q->m);
      if (q->msgs.size() >= kMaxQueued) q->msgs.pop_front();
      q->msgs.push_back(std::move(m.data));
      q->cv.notify_all();
    };
    h.onClose = [q] {
      std::lock_guard<std::mutex> lk(q->m);
      q->closed = true;
      q->cv.notify_all();
    };
    std::string err, path = decode::kSignalKStreamPath;
    {
      std::lock_guard<std::mutex> lk(tm_);
      withToken_ = !token_.empty();
      if (withToken_) path += "&token=" + UrlEncode(token_);
    }
    ws_ = std::make_unique<bathycore::net::WsClient>();
    if (!ws_->connect(host_, port_, path, cto_, std::move(h), err)) {
      ws_.reset();
      if (err.find("poignée de main") != std::string::npos) {
        reason = reason::kDenied;
        detail = std::string(withToken_ ? kTokenRefusal : kRefusal) + " — " + err;
      } else {
        reason = err == reason::kRefused ? reason::kRefused : reason::kUnreachable;
        detail = err == reason::kRefused ? std::string(reason::kNoListener) : err;
      }
      return false;
    }
    received_ = false;
    opened_ = std::chrono::steady_clock::now();
    if (!ws_->sendText(decode::SignalKSubscription())) {
      close();
      reason = reason::kClosed;
      detail = "abonnement Signal K non envoyé";
      return false;
    }
    return true;
  }

  long read(char* buf, size_t cap, int timeoutMs, std::string& reason, std::string& detail) override {
    std::string msg;
    {
      std::unique_lock<std::mutex> lk(q_->m);
      q_->cv.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&] { return !q_->msgs.empty() || q_->closed; });
      if (q_->msgs.empty()) {
        if (!q_->closed && !received_ &&
            std::chrono::steady_clock::now() - opened_ >= std::chrono::milliseconds(kHelloWaitMs)) {
          reason = reason::kDenied;
          detail = std::string(withToken_ ? kTokenRefusal : kRefusal) +
                   " — aucun message du serveur, pas même son hello";
          return -1;
        }
        if (!q_->closed) return 0;
        reason = reason::kClosed;
        detail = received_ ? std::string("fermée par le serveur Signal K")
                           : std::string(withToken_ ? kTokenRefusal : kRefusal) +
                                 " — fermée par le serveur avant tout message";
        return -1;
      }
      msg = std::move(q_->msgs.front());
      q_->msgs.pop_front();
    }
    received_ = true;
    const size_t n = std::min(msg.size(), cap);  // message plus long que le tampon : coupé (JSON illisible)
    std::memcpy(buf, msg.data(), n);
    return static_cast<long>(n);
  }

  void close() override {
    if (ws_) ws_->close();
    ws_.reset();
  }

  bool datagram() const override { return true; }

  void setToken(const std::string& token) override {
    std::lock_guard<std::mutex> lk(tm_);
    token_ = token;
  }

 private:
  struct Queue {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> msgs;
    bool closed = false;
  };
  std::string host_;
  int port_, cto_;
  std::shared_ptr<Queue> q_;
  std::unique_ptr<bathycore::net::WsClient> ws_;
  bool received_ = false;  // un message reçu depuis l'ouverture
  std::chrono::steady_clock::time_point opened_;
  std::mutex tm_;          // token_ (changé depuis un autre fil)
  std::string token_;
  bool withToken_ = false;  // dernière ouverture faite avec un jeton
};

}  // namespace

std::unique_ptr<Transport> MakeSignalK(const std::string& host, int port, int connectTimeoutMs,
                                       const std::string& token) {
  return std::make_unique<SignalKTransport>(host, port, connectTimeoutMs, token);
}

}  // namespace hb::io
