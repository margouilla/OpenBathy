// OpenBathy - HydroBridge : renvoi de la navigation vers OpenCPN (NMEA 0183 en UDP)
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

#include "io/NavForwarder.h"

#include "bathycore/util/Text.h"

#include "decode/Nmea0183.h"
#include "io/Transport.h"

#include <algorithm>

namespace hb::io {

using bathycore::util::Format;
using bathycore::util::Tr;

namespace {

constexpr int kSendWaitMs = 20;  // tampon du système plein : attente avant d'abandonner la phrase

bool Contains(const std::vector<NetAddress>& v, const NetAddress& a) {
  return std::find(v.begin(), v.end(), a) != v.end();
}

std::string Destination(const std::string& address, int port) {
  const bool v6 = address.find(':') != std::string::npos;
  return (v6 ? "[" + address + "]" : address) + ":" + std::to_string(port);
}

// Une phrase envoyée à `dest` arrive-t-elle à une écoute UDP sur `listen` (même port) ?
bool Reaches(const NetAddress& dest, const std::string& listenText, const LocalAddresses& local) {
  const bool toMachine = IsAnyAddress(dest) || IsLoopbackAddress(dest) || IsLimitedBroadcast(dest) ||
                         Contains(local.broadcast, dest) || Contains(local.unicast, dest);
  NetAddress listen;
  if (listenText.empty() || !ParseNetAddress(listenText, listen) || IsAnyAddress(listen))
    return toMachine;  // écoute sur toutes les interfaces (adresse illisible : prudence)
  if (dest == listen) return true;
  if (IsAnyAddress(dest)) return IsLoopbackAddress(listen) || Contains(local.unicast, listen);
  if (IsLimitedBroadcast(dest) || Contains(local.broadcast, dest)) return !IsLoopbackAddress(listen);
  return false;
}

bool TypeOk(const std::string& t) {
  if (t.empty() || t.size() > 10) return false;
  for (const char c : t)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
  return true;
}

std::string Upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return s;
}

}  // namespace

std::string SentenceType(std::string_view s) {
  if (s.empty() || (s[0] != '$' && s[0] != '!')) return std::string();
  size_t e = 1;
  while (e < s.size() && s[e] != ',' && s[e] != '*' && s[e] != '\r' && s[e] != '\n') ++e;
  const std::string_view a = s.substr(1, e - 1);
  if (a.empty()) return std::string();
  if (a[0] == 'P' || a.size() <= 3) return std::string(a);  // phrase propriétaire : adresse entière
  return std::string(a.substr(a.size() - 3));
}

bool CheckForwardConfig(const ForwardConfig& f, const std::vector<ConnectionConfig>& conns, std::string& err) {
  if (!f.enabled) return true;
  NetAddress dest;
  if (!ParseNetAddress(f.address, dest)) {
    err = Format(Tr("renvoi : adresse invalide « {0} » (adresse IP attendue, ex. 127.0.0.1)"), {f.address});
    return false;
  }
  if (f.port < 1 || f.port > 65535) {
    err = Format(Tr("renvoi : port invalide {0} (1 à 65535)"), {std::to_string(f.port)});
    return false;
  }
  if (f.queueBytes < 2048) {
    err = Tr("renvoi : file trop petite");
    return false;
  }
  for (size_t i = 0; i < f.filters.size(); ++i) {
    const ForwardFilter& r = f.filters[i];
    const bool known = std::any_of(conns.begin(), conns.end(),
                                   [&](const ConnectionConfig& c) { return c.name == r.connection; });
    if (!known) {
      err = Format(Tr("renvoi : connexion inconnue « {0} »"), {r.connection});
      return false;
    }
    // A-VALIDER Q36 d, Q42 e : une connexion NMEA 2000 ou Signal K n'est jamais renvoyée, un choix de phrases n'y a
    // pas de sens
    const bool sk = std::any_of(conns.begin(), conns.end(), [&](const ConnectionConfig& c) {
      return c.name == r.connection && c.format == ConnectionFormat::SignalK;
    });
    if (sk) {
      err = Format(Tr("renvoi : la connexion Signal K « {0} » n'est jamais renvoyée (pas de choix de phrases)"),
                   {r.connection});
      return false;
    }
    const bool n2k = std::any_of(conns.begin(), conns.end(), [&](const ConnectionConfig& c) {
      return c.name == r.connection && IsN2k(c.format);
    });
    if (n2k) {
      err = Format(Tr("renvoi : la connexion NMEA 2000 « {0} » n'est jamais renvoyée (pas de choix de phrases)"),
                   {r.connection});
      return false;
    }
    const bool sonar = std::any_of(conns.begin(), conns.end(), [&](const ConnectionConfig& c) {
      return c.name == r.connection && IsPing(c.format);
    });
    if (sonar) {  // T19c : un sonar au protocole Ping n'est jamais renvoyé
      err = Format(Tr("renvoi : la connexion sonar « {0} » n'est jamais renvoyée (pas de choix de phrases)"),
                   {r.connection});
      return false;
    }
    for (size_t k = 0; k < i; ++k)
      if (f.filters[k].connection == r.connection) {
        err = Format(Tr("renvoi : choix des phrases en double pour la connexion « {0} »"), {r.connection});
        return false;
      }
    if (r.select == ForwardSelect::Types) {
      if (r.types.empty()) {
        err = Format(Tr("renvoi : aucun type de phrase choisi pour la connexion « {0} »"), {r.connection});
        return false;
      }
      for (const auto& t : r.types)
        if (!TypeOk(Upper(t))) {
          err = Format(Tr("renvoi : type de phrase invalide « {0} » (ex. RMC, GGA, DPT)"), {t});
          return false;
        }
    }
  }
  const LocalAddresses local = ListLocalAddresses();
  for (const auto& c : conns) {
    if (c.kind != ConnectionKind::Udp || c.port != f.port || c.port == 0) continue;
    if (!Reaches(dest, c.address, local)) continue;
    err = Format(Tr("renvoi refusé : HydroBridge écoute déjà {0} (connexion {1}) — choisir un autre port"),
                 {Destination(c.address.empty() ? std::string("0.0.0.0") : c.address, c.port), c.name});
    return false;
  }
  return true;
}

NavForwarder::NavForwarder() = default;
NavForwarder::~NavForwarder() { stop(); }

void NavForwarder::start(const ForwardConfig& f, const std::vector<ConnectionConfig>& conns) {
  stop();
  rules_.assign(conns.size(), Rule());
  for (const auto& r : f.filters)
    for (size_t i = 0; i < conns.size(); ++i)
      if (conns[i].name == r.connection) {
        rules_[i].select = r.select;
        for (const auto& t : r.types) rules_[i].types.push_back(Upper(t));
      }
  badChecksum_ = f.badChecksum;
  hbsim_ = f.hbsim;
  cap_ = f.queueBytes;
  std::lock_guard<std::mutex> lk(m_);
  st_ = ForwardStatus();
  st_.enabled = f.enabled;
  st_.destination = Destination(f.address, f.port);
  q_.clear();
  qBytes_ = 0;
  if (!f.enabled) return;
  NetAddress to;
  if (!ParseNetAddress(f.address, to)) {
    st_.lastError = "adresse invalide";
    return;
  }
  out_ = std::make_unique<UdpSender>();
  std::string detail;
  if (!out_->open(to, f.port, detail)) {
    st_.lastError = detail;
    out_.reset();
    return;
  }
  st_.open = true;
  stop_ = false;
  th_ = std::thread([this] { run(); });
}

void NavForwarder::stop() {
  {
    std::lock_guard<std::mutex> lk(m_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
  std::lock_guard<std::mutex> lk(m_);
  if (out_) out_->close();
  st_.open = false;
}

void NavForwarder::offer(int conn, std::string_view s) {
  if (conn < 0 || static_cast<size_t>(conn) >= rules_.size()) return;
  const Rule& r = rules_[static_cast<size_t>(conn)];
  enum { Send, Filtered, BadSum } verdict = Send;
  if (r.select == ForwardSelect::None) {
    verdict = Filtered;
  } else if (!badChecksum_ && !decode::NmeaChecksumOk(s)) {
    verdict = BadSum;
  } else {
    const std::string t = SentenceType(s);
    if (t == "PHBSIM") {
      if (!hbsim_) verdict = Filtered;
    } else if (r.select == ForwardSelect::Types &&
               std::find(r.types.begin(), r.types.end(), t) == r.types.end()) {
      verdict = Filtered;
    }
  }
  {
    std::lock_guard<std::mutex> lk(m_);
    if (stop_) return;  // renvoi inactif ou arrêté
    if (verdict == Filtered) {
      ++st_.filtered;
      return;
    }
    if (verdict == BadSum) {
      ++st_.badChecksum;
      return;
    }
    if (qBytes_ + s.size() > cap_) {
      ++st_.dropped;
      return;
    }
    q_.emplace_back(s);
    qBytes_ += s.size();
  }
  cv_.notify_one();
}

void NavForwarder::run() {
  std::unique_lock<std::mutex> lk(m_);
  for (;;) {
    cv_.wait(lk, [this] { return stop_ || !q_.empty(); });
    if (stop_) return;
    std::string s = std::move(q_.front());
    q_.pop_front();
    qBytes_ -= s.size();
    sending_ = true;
    lk.unlock();
    std::string detail;
    const int r = out_->send(s.data(), s.size(), kSendWaitMs, detail);
    lk.lock();
    sending_ = false;
    if (r > 0) {
      ++st_.sent;
    } else if (r == 0) {
      ++st_.dropped;
    } else {
      ++st_.sendErrors;
      st_.lastError = detail;
    }
  }
}

ForwardStatus NavForwarder::status() const {
  std::lock_guard<std::mutex> lk(m_);
  ForwardStatus s = st_;
  s.pending = q_.size() + (sending_ ? 1 : 0);
  return s;
}

}  // namespace hb::io
