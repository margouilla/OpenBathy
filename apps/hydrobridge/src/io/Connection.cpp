// OpenBathy - HydroBridge : connexion NMEA 0183 directe (un fil par connexion)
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

#include "io/Connection.h"

#include "decode/Nmea0183.h"
#include "decode/Nmea2000.h"
#include "decode/SignalK.h"
#include "io/Message.h"
#include "io/N2kFramer.h"
#include "io/NmeaFramer.h"
#include "io/RawRecorder.h"
#include "io/Transport.h"

#include "bathycore/util/Text.h"

#include <chrono>
#include <cstdio>

namespace hb::io {

using bathycore::util::Format;
using bathycore::util::Tr;

namespace {

constexpr int kReadTimeoutMs = 200;      // le fil vérifie l'arrêt au moins toutes les 200 ms
// connexion TCP et Signal K : Windows met ≈ 2 s à refuser une connexion locale (port fermé) ; en deçà, le refus
// passerait pour « hôte injoignable »
constexpr int kConnectTimeoutMs = 3000;
constexpr const char* kSilence = "silence";

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

const char* FormatName(ConnectionFormat f) {
  switch (f) {
    case ConnectionFormat::Nmea0183: return "nmea0183";
    case ConnectionFormat::YdRaw: return "yd_raw";
    case ConnectionFormat::ActisenseAscii: return "actisense_n2k_ascii";
    case ConnectionFormat::Ngt1: return "actisense_ngt1";
    case ConnectionFormat::SignalK: return "signalk";
    case ConnectionFormat::Ping1d: return "ping1d";
    case ConnectionFormat::Omniscan450: return "omniscan450";
    case ConnectionFormat::SocketCan: break;
  }
  return "socketcan";
}

bool ParseFormatName(const std::string& s, ConnectionFormat& f) {
  for (ConnectionFormat x : {ConnectionFormat::Nmea0183, ConnectionFormat::YdRaw, ConnectionFormat::ActisenseAscii,
                             ConnectionFormat::Ngt1, ConnectionFormat::Ping1d, ConnectionFormat::Omniscan450})
    if (s == FormatName(x)) {
      f = x;
      return true;
    }
  return false;
}

const char* FormatEncoding(ConnectionFormat f) {
  switch (f) {
    case ConnectionFormat::Nmea0183: return "nmea0183";
    case ConnectionFormat::YdRaw: return decode::N2kEncoding(decode::N2kFormat::YdRaw);
    case ConnectionFormat::ActisenseAscii: return decode::N2kEncoding(decode::N2kFormat::ActisenseAscii);
    case ConnectionFormat::Ngt1: return decode::N2kEncoding(decode::N2kFormat::Ngt1);
    case ConnectionFormat::SocketCan: return decode::N2kEncoding(decode::N2kFormat::SocketCan);
    case ConnectionFormat::Ping1d: return "ping-1d";
    case ConnectionFormat::Omniscan450: return "ping-omniscan450";
    case ConnectionFormat::SignalK: break;
  }
  return decode::kSignalKEncoding;
}

bool IsPingEncoding(const std::string& encoding, bool* omniscan) {
  const bool o = encoding == FormatEncoding(ConnectionFormat::Omniscan450);
  if (omniscan) *omniscan = o;
  return o || encoding == FormatEncoding(ConnectionFormat::Ping1d);
}

bathycore::sonar::PingFramerOptions PingFramerFor(bool omniscan) {
  bathycore::sonar::PingFramerOptions o;
  // Ping 1D : messages de quelques centaines d'octets (profil de 200 points) ; une longueur abîmée au-delà de 4 Kio
  // est rejetée sans attendre la suite (à 10 pings/s, 4 Kio ≈ 1,5 s de flux)
  o.maxPayload = omniscan ? bathycore::sonar::kPingMaxPayload : 4096;
  return o;
}

bathycore::sonar::PingDecoderOptions PingDecoderFor(bool omniscan) {
  (void)omniscan;  // hypothèses de HydroSim (voie 0 = bâbord, points u16) : DECISIONS, A-VALIDER Q59
  return bathycore::sonar::PingDecoderOptions();
}

bool SocketCanNameOk(const std::string& s) {
  if (s.empty() || s.size() > 15) return false;  // IFNAMSIZ − 1
  for (const char ch : s)
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' ||
          ch == '-' || ch == '.'))
      return false;
  return true;
}

bool CheckConnectionConfig(const ConnectionConfig& c, std::string& err) {
  if (c.silenceNs <= 0 || c.retryNs <= 0) {
    err = Format(Tr("{0} : délai de silence et intervalle de nouvel essai doivent être positifs"), {c.name});
    return false;
  }
  switch (c.kind) {
    case ConnectionKind::Serial:
      if (c.device.empty()) {
        err = Format(Tr("{0} : port série manquant"), {c.name});
        return false;
      }
      if (!SerialBaudOk(c.baud)) {
        err = Format(Tr("{0} : débit non pris en charge ({1}) ; choix : 4800, 9600, 19200, 38400, 57600, 115200"),
                     {c.name, std::to_string(c.baud)});
        return false;
      }
      return true;
    case ConnectionKind::Udp:
      if (c.port < 0 || c.port > 65535) {
        err = Format(Tr("{0} : port UDP invalide"), {c.name});
        return false;
      }
      return true;
    case ConnectionKind::Tcp:
      if (c.address.empty()) {
        err = Format(Tr("{0} : hôte TCP manquant"), {c.name});
        return false;
      }
      if (c.port <= 0 || c.port > 65535) {
        err = Format(Tr("{0} : port TCP invalide"), {c.name});
        return false;
      }
      return true;
    case ConnectionKind::SignalK:
      if (c.address.empty()) {
        err = Format(Tr("{0} : hôte du serveur Signal K manquant"), {c.name});
        return false;
      }
      if (c.port <= 0 || c.port > 65535) {
        err = Format(Tr("{0} : port du serveur Signal K invalide"), {c.name});
        return false;
      }
      return true;
    case ConnectionKind::SocketCan:
      if (!SocketCanNameOk(c.device)) {
        err = Format(Tr("{0} : interface SocketCAN invalide (« can0 » : 1 à 15 lettres, chiffres, « _ », « - », « . »)"),
                     {c.name});
        return false;
      }
      return true;
  }
  err = Format(Tr("{0} : type de connexion inconnu"), {c.name});
  return false;
}

std::string TransportText(const ConnectionConfig& c) {
  switch (c.kind) {
    case ConnectionKind::Serial:
      return c.device + " " + std::to_string(c.baud) + " 8N1";
    case ConnectionKind::Udp:
      return "UDP:" + (c.address.empty() ? std::string("0.0.0.0") : c.address) + ":" + std::to_string(c.port);
    case ConnectionKind::Tcp:
      return "TCP:" + c.address + ":" + std::to_string(c.port);
    case ConnectionKind::SignalK:
      return "Signal K:" + c.address + ":" + std::to_string(c.port);
    case ConnectionKind::SocketCan:
      return "SocketCAN:" + c.device;
  }
  return std::string();
}

Connection::Connection(RawRecorder& rec, int id, const ConnectionConfig& cfg, SentenceSink sink)
    : rec_(rec), id_(id), cfg_(cfg), sink_(std::move(sink)), buf_(65536) {
  st_.name = cfg.name;
  st_.format = FormatName(cfg.format);
  if (IsPing(cfg.format)) {
    const bool omni = cfg.format == ConnectionFormat::Omniscan450;
    ping_ = std::make_unique<bathycore::sonar::PingStream>(PingFramerFor(omni), PingDecoderFor(omni));
    st_.ping = true;
  }
  if (IsN2k(cfg.format)) {
    decode::N2kFormat f = decode::N2kFormat::YdRaw;
    decode::N2kFormatOfEncoding(FormatEncoding(cfg.format), f);
    n2k_ = std::make_unique<decode::N2kStream>(f);
  }
  switch (cfg.kind) {
    case ConnectionKind::Serial:
      t_ = MakeSerial(cfg.device, cfg.baud);
      break;
    case ConnectionKind::Udp:
      t_ = MakeUdp(cfg.address.empty() ? std::string("0.0.0.0") : cfg.address, cfg.port);
      break;
    case ConnectionKind::Tcp:
      t_ = MakeTcpClient(cfg.address, cfg.port, kConnectTimeoutMs);
      break;
    case ConnectionKind::SignalK:
      t_ = MakeSignalK(cfg.address, cfg.port, kConnectTimeoutMs, cfg.token);
      break;
    case ConnectionKind::SocketCan:
      t_ = MakeSocketCan(cfg.device);
      break;
  }
}

Connection::~Connection() { stop(); }

void Connection::setToken(const std::string& token) {
  if (t_) t_->setToken(token);
}

void Connection::start() {
  if (th_.joinable()) return;
  {
    std::lock_guard<std::mutex> lk(m_);
    stop_ = false;
  }
  th_ = std::thread([this] { run(); });
}

void Connection::stop() {
  {
    std::lock_guard<std::mutex> lk(m_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

ConnectionStatus Connection::status() const {
  std::lock_guard<std::mutex> lk(m_);
  return st_;
}

bool Connection::waitStop(int64_t ns) {
  std::unique_lock<std::mutex> lk(m_);
  cv_.wait_for(lk, std::chrono::nanoseconds(ns), [this] { return stop_; });
  return stop_;
}

// Appelé par le fil de la connexion seulement. Déjà perdue : motif et détail de la dernière cause (silence puis
// jeton refusé à la réouverture : « accès refusé »), sans nouvelle perte comptée ni nouvel événement dans le brut
void Connection::lose(const std::string& reason, const std::string& detail) {
  {
    std::lock_guard<std::mutex> lk(m_);
    st_.detail = detail;
    st_.reason = reason;
    if (st_.state == SourceState::Lost) return;
    st_.state = SourceState::Lost;
    ++st_.losses;
  }
  if (!rec_.sourceLost(id_, reason)) {
    std::lock_guard<std::mutex> lk(m_);
    st_.recordError = true;
  }
}

void Connection::emit(const char* data, size_t size) {
  // écriture et livraison à la recette d'un seul tenant (voir RawRecorder::deliveryMutex) : sans lui, une autre
  // connexion pouvait livrer un message plus récent entre l'horodatage et la livraison (rejeu ≠ direct)
  std::lock_guard<std::mutex> order(rec_.deliveryMutex());
  bool back = false;
  {
    std::lock_guard<std::mutex> lk(m_);
    back = st_.state == SourceState::Lost;
    st_.state = SourceState::Active;
  }
  bool ok = true;
  if (back) ok = rec_.sourceBack(id_);  // avant la phrase qui marque le retour
  int64_t mono = 0;
  ok = rec_.write(id_, data, size, &mono) && ok;
  const std::string_view s(data, size);
  if (cfg_.format == ConnectionFormat::SignalK) {
    signalK(s, mono, ok);
    if (sink_) sink_(id_, mono, s);
    lastData_ = MonoNs();
    std::lock_guard<std::mutex> lk(m_);
    ++st_.sentences;
    if (!ok) st_.recordError = true;
    return;
  }
  if (n2k_) {
    n2k(s, mono, ok);
    if (sink_) sink_(id_, mono, s);
    lastData_ = MonoNs();
    std::lock_guard<std::mutex> lk(m_);
    ++st_.sentences;
    if (!ok) st_.recordError = true;
    return;
  }
  const bool sumOk = decode::NmeaChecksumOk(s);
  int64_t utc = 0;
  std::string kind;
  bool mark = false;
  if (sumOk && decode::NmeaGnssTime(s, utc, &kind)) {
    mark = true;
    ok = rec_.gnssClock(id_, mono, utc, kind) && ok;
  }
  std::string emitter, sentence;
  const bool known = sumOk && decode::NmeaEmitter(s, emitter, sentence);
  if (sink_) sink_(id_, mono, s);
  lastData_ = MonoNs();
  std::lock_guard<std::mutex> lk(m_);
  ++st_.sentences;
  if (known && (st_.emitters.size() < 64 || st_.emitters.count(emitter))) {
    auto& e = st_.emitters[emitter];
    if (e.size() < 32 || e.count(sentence)) ++e[sentence];
  }
  if (!sumOk) ++st_.badChecksum;
  if (mark) ++st_.gnssMarks;
  if (!ok) st_.recordError = true;
}

void Connection::emitPing(const bathycore::sonar::PingFramer::Piece& p) {
  // même ordre que emit : écriture d'un seul tenant (voir RawRecorder::deliveryMutex)
  std::lock_guard<std::mutex> order(rec_.deliveryMutex());
  bool back = false;
  if (p.frame) {  // seule une trame entière rend la source active (octets perdus : appareil muet ou mal réglé)
    std::lock_guard<std::mutex> lk(m_);
    back = st_.state == SourceState::Lost;
    st_.state = SourceState::Active;
  }
  bool ok = true;
  if (back) ok = rec_.sourceBack(id_);
  int64_t mono = 0;
  ok = rec_.write(id_, p.data, p.size, &mono) && ok;
  // T19d : morceau livré à la recette tel qu'enregistré (trame ou octets perdus) : elle le redécoupe comme le rejeu
  if (sink_) sink_(id_, mono, std::string_view(reinterpret_cast<const char*>(p.data), p.size));
  if (p.frame) lastData_ = MonoNs();
  if (!ok) {
    std::lock_guard<std::mutex> lk(m_);
    st_.recordError = true;
  }
}

void Connection::pingPush(const char* data, size_t size, bool flush) {
  const bathycore::sonar::PingDecoder::Sinks none;  // pings : état seulement (sondes, échogramme, mosaïque : recette)
  const auto piece = [this](const bathycore::sonar::PingFramer::Piece& p) { emitPing(p); };
  if (size) ping_->Push(reinterpret_cast<const uint8_t*>(data), size, none, piece);
  if (flush) ping_->Flush(none, piece);
  const bathycore::sonar::PingStreamStats s = ping_->Stats();
  std::lock_guard<std::mutex> lk(m_);
  st_.pingStats = s;
  st_.sentences = s.framer.frames;
  st_.badChecksum = s.framer.badChecksum;
  st_.discardedBytes = s.framer.lostBytes;
  st_.cutSentences = s.framer.cutFrames;
}

bool Connection::n2k(std::string_view unit, int64_t mono, bool& ok) {
  std::vector<decode::N2kMessage> msgs;
  const bool readable = n2k_->push(unit, msgs);
  uint64_t marks = 0;
  for (const auto& m : msgs) {
    int64_t utc = 0;
    if (decode::N2kGnssTime(m, utc)) {
      ok = rec_.gnssClock(id_, mono, utc, "PGN" + std::to_string(m.pgn), m.source) && ok;
      ++marks;
    }
  }
  std::lock_guard<std::mutex> lk(m_);
  st_.gnssMarks += marks;
  st_.n2kMessages = n2k_->messages();
  st_.n2kUnreadable = n2k_->unreadable();
  st_.n2kIncomplete = n2k_->incomplete();
  for (const auto& m : msgs) {
    N2kDevice& d = st_.devices[m.source];
    ++d.pgns[m.pgn];
    uint64_t name = 0;
    if (decode::N2kAddressClaim(m, name) && name != d.name) {
      // même NAME vu à une autre adresse : appareil déplacé, son modèle le suit
      for (auto& kv : st_.devices) {
        if (kv.first == m.source || kv.second.name != name) continue;
        d.movedFrom = kv.first;
        if (d.model.empty()) {
          d.model = kv.second.model;
          d.simulated = kv.second.simulated;
        }
        kv.second.name = 0;
      }
      d.name = name;
    }
    decode::N2kProduct p;
    if (decode::N2kProductInfo(m, p)) {
      d.model = p.model;
      d.simulated = decode::N2kProductSimulated(p);
    }
  }
  return readable;
}

void Connection::signalK(std::string_view msg, int64_t mono, bool& ok) {
  std::vector<decode::SignalKValue> values;
  const decode::SignalKKind k = decode::ReadSignalK(msg, skSelf_, values);
  uint64_t marks = 0;
  for (const auto& v : values) {
    int64_t utc = 0;
    if (v.path == "navigation.datetime" && decode::SignalKTime(v.value.str(), utc)) {
      ok = rec_.gnssClock(id_, mono, utc, "SK " + v.source) && ok;
      ++marks;
    }
  }
  std::lock_guard<std::mutex> lk(m_);
  st_.gnssMarks += marks;
  if (k == decode::SignalKKind::Unreadable) ++st_.skUnreadable;
  if (k == decode::SignalKKind::Hello) {
    bathycore::util::Json j;
    std::string e;
    if (bathycore::util::Json::Parse(std::string(msg), j, e))
      st_.skServer = j["name"].str() + (j.has("version") ? " " + j["version"].str() : std::string());
  }
  for (const auto& v : values) {
    SignalKSource& src = st_.skSources[v.source];
    ++src.paths[v.path];
    if (v.pgn >= 0) src.origin = "PGN " + std::to_string(v.pgn);
    else if (!v.sentence.empty()) src.origin = v.sentence;
  }
}

// Découpage selon le format : phrases NMEA 0183, ou unités de transport d'une passerelle NMEA 2000
class Connection::Framer {
 public:
  explicit Framer(ConnectionFormat f)
      : n2k_(f == ConnectionFormat::Ngt1),
        isN2k_(IsN2k(f)),
        whole_(f == ConnectionFormat::SignalK || f == ConnectionFormat::SocketCan) {}
  void push(const char* d, size_t n, const NmeaFramer::Sink& out) {
    if (whole_) out(d, n);  // Signal K : un message WebSocket entier par lecture ; SocketCAN : une trame
    else if (isN2k_) n2k_.push(d, n, out);
    else nmea_.push(d, n, out);
  }
  void flush(const NmeaFramer::Sink& out) {
    if (isN2k_) n2k_.flush(out);
    else nmea_.flush(out);
  }
  uint64_t discarded() const { return isN2k_ ? n2k_.discardedBytes() : nmea_.discardedBytes(); }
  uint64_t cut() const { return isN2k_ ? n2k_.cutMessages() : nmea_.cutSentences(); }

 private:
  NmeaFramer nmea_;
  N2kFramer n2k_;
  bool isN2k_, whole_;
};

void Connection::run() {
  Framer framer(cfg_.format);
  const auto out = [this](const char* d, size_t n) { emit(d, n); };
  const auto counters = [&] {
    if (ping_) return;  // compteurs du protocole Ping : pingPush
    std::lock_guard<std::mutex> lk(m_);
    st_.discardedBytes = framer.discarded();
    st_.cutSentences = framer.cut();
  };
  bool opened = false;
  lastData_ = MonoNs();
  for (;;) {
    {
      std::lock_guard<std::mutex> lk(m_);
      if (stop_) break;
    }
    std::string reason, detail;
    if (!opened) {
      if (!t_->open(reason, detail)) {
        lose(reason, detail);
        if (waitStop(cfg_.retryNs)) break;
        continue;
      }
      opened = true;
      lastData_ = MonoNs();  // le délai de silence repart de l'ouverture
      std::lock_guard<std::mutex> lk(m_);
      st_.localPort = t_->localPort();
      st_.open = true;
    }
    const long n = t_->read(buf_.data(), buf_.size(), kReadTimeoutMs, reason, detail);
    if (n > 0) {
      {
        std::lock_guard<std::mutex> lk(m_);
        st_.bytes += static_cast<uint64_t>(n);
      }
      // protocole Ping : une trame peut déborder d'un datagramme ou d'une lecture (rien n'est vidé à la fin d'un
      // datagramme ; une trame perdue en partie est écartée par sa somme de contrôle)
      if (ping_) {
        pingPush(buf_.data(), static_cast<size_t>(n), false);
      } else {
        framer.push(buf_.data(), static_cast<size_t>(n), out);
        if (t_->datagram()) framer.flush(out);  // une phrase ne déborde pas d'un datagramme
      }
      counters();
    } else if (n < 0) {
      if (ping_) pingPush(nullptr, 0, true);  // transport tombé : trame commencée coupée
      else framer.flush(out);
      counters();
      t_->close();
      opened = false;
      {
        std::lock_guard<std::mutex> lk(m_);
        st_.open = false;
      }
      lose(reason, detail);
      if (waitStop(cfg_.retryNs)) break;
      continue;
    }
    const int64_t quiet = MonoNs() - lastData_;
    if (quiet >= cfg_.silenceNs) {
      char b[32];
      std::snprintf(b, sizeof b, "%.1f", static_cast<double>(quiet) / 1e9);
      lose(kSilence, Msg("rien reçu depuis {0} s", {b}));
    }
  }
  if (ping_) pingPush(nullptr, 0, true);
  else framer.flush(out);
  counters();
  t_->close();
  std::lock_guard<std::mutex> lk(m_);
  st_.open = false;
}

}  // namespace hb::io
