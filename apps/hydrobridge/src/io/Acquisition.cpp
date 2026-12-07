// OpenBathy - HydroBridge : acquisition directe (session brute + connexions)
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

#include "io/Acquisition.h"

#include "io/Message.h"

namespace hb::io {

Acquisition::~Acquisition() { stop(); }

bool Acquisition::start(const RawSessionOptions& session, const std::vector<ConnectionConfig>& connections,
                        SentenceSink sink, const ForwardConfig* forward) {
  stop();
  conns_.clear();
  names_.clear();
  err_.clear();
  for (size_t i = 0; i < connections.size(); ++i) {
    if (!CheckConnectionConfig(connections[i], err_)) return false;
    for (size_t k = 0; k < i; ++k)
      if (connections[k].name == connections[i].name) {
        err_ = Msg("connexion en double : {0}", {connections[i].name});
        return false;
      }
  }
  ForwardConfig fc;
  fc.enabled = false;
  if (forward) fc = *forward;
  if (!CheckForwardConfig(fc, connections, err_)) return false;
  if (!rec_.open(session)) {
    err_ = rec_.error();
    return false;
  }
  std::vector<int> ids;
  for (const auto& c : connections) {
    RawConnection rc;
    rc.name = c.name;
    rc.encoding = FormatEncoding(c.format);
    rc.transport = TransportText(c);
    rc.via = "direct";
    rc.simulated = session.simulated;
    const int id = rec_.addConnection(rc);
    if (id < 0) {
      err_ = rec_.error();
      rec_.close();
      return false;
    }
    ids.push_back(id);
  }
  fwd_.start(fc, connections);  // avant les connexions : ses règles ne changent plus ensuite
  NavForwarder* fwd = fc.enabled ? &fwd_ : nullptr;
  for (size_t i = 0; i < connections.size(); ++i) {
    SentenceSink s;
    // connexion NMEA 2000 : jamais renvoyée vers OpenCPN, qui se connecte lui-même à la passerelle (A-VALIDER Q36 d)
    NavForwarder* f = IsNmea0183(connections[i].format) ? fwd : nullptr;
    if (sink || f) {
      const int index = static_cast<int>(i);
      s = [sink, fwd = f, index](int, int64_t mono, std::string_view sentence) {
        if (fwd) fwd->offer(index, sentence);  // ne bloque jamais (file bornée)
        if (sink) sink(index, mono, sentence);
      };
    }
    conns_.push_back(std::make_unique<Connection>(rec_, ids[i], connections[i], std::move(s)));
    names_.push_back(connections[i].name);
  }
  for (auto& c : conns_) c->start();
  return true;
}

bool Acquisition::stop(std::vector<RawFileInfo>* files) {
  for (auto& c : conns_) c->stop();  // gardées : leurs compteurs restent lisibles jusqu'au prochain start
  fwd_.stop();
  if (!rec_.isOpen()) return err_.empty();
  const bool ok = rec_.close(files);
  if (!ok) err_ = rec_.error();
  return ok;
}

std::vector<ConnectionStatus> Acquisition::status() const {
  std::vector<ConnectionStatus> v;
  for (const auto& c : conns_) v.push_back(c->status());
  return v;
}

void Acquisition::setToken(const std::string& name, const std::string& token) {
  for (size_t i = 0; i < conns_.size() && i < names_.size(); ++i)
    if (names_[i] == name) conns_[i]->setToken(token);
}

std::string Acquisition::error() const { return err_.empty() ? rec_.error() : err_; }

}  // namespace hb::io
