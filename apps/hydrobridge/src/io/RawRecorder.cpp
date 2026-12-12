// OpenBathy - HydroBridge : enregistreur du brut MCAP (C1)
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

#include "io/RawRecorder.h"

#include "io/McapFile.h"
#include "io/Message.h"

#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Uuid.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <functional>
#include <mutex>
#include <set>
#include <thread>

namespace hb::io {

using bathycore::util::JsonWriter;

namespace {

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

int64_t SystemNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// Encodages des messages de transport (note fichiers § 2.2) : ajouter un encodage change le format C1
const std::set<std::string>& Encodings() {
  static const std::set<std::string> e = {"nmea0183",           "n2k-ydraw",     "n2k-actisense-ascii",
                                          "n2k-actisense-ngt1", "n2k-socketcan", "n2k-ocpn",
                                          "signalk-delta",      "bytes",
                                          // T19c : sonar au protocole Ping (trames et octets hors trame tels que reçus)
                                          "ping-1d",            "ping-omniscan450"};
  return e;
}

bool ValidName(const std::string& n) {
  if (n.empty() || n.size() > 64) return false;
  for (const char c : n) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                    c == '-' || c == '.';
    if (!ok) return false;
  }
  return true;
}

// Nom du fichier : heure UTC d'ouverture du fichier, 8 premiers caractères de la session, n° sur 3 chiffres
std::string FileName(int64_t utcNs, const std::string& session, uint32_t index) {
  const std::time_t t = static_cast<std::time_t>(utcNs / 1000000000LL);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char b[96];
  std::snprintf(b, sizeof b, "%04d%02d%02d_%02d%02d%02d_%s_%03u.hbr.mcap", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, session.substr(0, 8).c_str(), index);
  return b;
}

// Sortie vers le fichier, coupable pour simuler un arrêt brutal (essais)
class Sink final : public mcap::IWritable {
 public:
  explicit Sink(HbFileWriter& out) : out_(out) {}
  void cut() { cut_ = true; }
  void handleWrite(const std::byte* data, uint64_t size) override {
    if (!cut_) out_.handleWrite(data, size);
    size_ += size;
  }
  // appelé par McapWriter::close() après le pied : écrit sur le support puis ferme
  void end() override {
    if (cut_) return;
    out_.sync();
    out_.end();
  }
  void flush() override {
    if (!cut_) out_.flush();
  }
  uint64_t size() const override { return size_; }

 private:
  HbFileWriter& out_;
  bool cut_ = false;
  uint64_t size_ = 0;
};

}  // namespace

struct RawRecorder::Impl {
  struct Conn {
    RawConnection c;
    uint16_t channel = 0;  // dans le fichier en cours
    uint32_t sequence = 0;  // continue d'un fichier à l'autre
  };

  mutable std::mutex m;
  std::condition_variable cv;
  std::thread service;
  bool stop = false;

  RawSessionOptions o;
  std::string session;
  int64_t offsetNs = 0;  // log_time = monotone + offsetNs
  uint64_t startNs = 0;  // log_time de « session_start »
  uint64_t lastLog = 0;
  std::string registry;
  std::vector<Conn> conns;
  uint32_t seqEvents = 0, seqClock = 0;

  // fichier en cours
  bool open = false;
  std::unique_ptr<HbFileWriter> file;
  std::unique_ptr<Sink> sink;
  std::unique_ptr<mcap::McapWriter> w;
  uint16_t chEvents = 0, chClock = 0;
  uint32_t index = 0;
  std::string path, name;
  int64_t fileStartMono = 0, lastChunkMono = 0, lastClockMono = 0;

  std::vector<RawFileInfo> done;     // fermés, empreinte connue
  std::vector<RawFileInfo> pending;  // fermés, empreinte à calculer par le fil de service
  bool hashing = false;              // le fil de service calcule une empreinte hors du verrou
  int syncFd = -1;                   // descripteur dupliqué à écrire sur le support (fil de service, hors du verrou)
  std::string err;
  bool failed = false;

  // horloges : celles du système, ou celle de l'essai (monoClockForTests)
  int64_t mono() const { return o.monoClockForTests ? o.monoClockForTests() : MonoNs(); }
  int64_t system() const {
    return o.monoClockForTests ? o.monoClockForTests() + o.systemOffsetNsForTests
                               : SystemNs() + o.systemOffsetNsForTests;
  }

  uint64_t now(int64_t* mono = nullptr) {
    const int64_t mn = this->mono();
    if (mono) *mono = mn;
    uint64_t t = static_cast<uint64_t>(mn + offsetNs);
    if (t < lastLog) t = lastLog;  // ne recule jamais
    lastLog = t;
    return t;
  }

  bool fail(const std::string& e) {
    if (err.empty() || !failed) err = e;
    return false;
  }

  bool checkSink() {
    if (file && file->failed()) {
      failed = true;
      err = Msg("écriture impossible dans {0} : disque plein ? Enregistrement arrêté", {path});
    }
    return !failed;
  }

  bool put(uint16_t ch, uint32_t seq, uint64_t t, const void* data, size_t size) {
    mcap::Message msg;
    msg.channelId = ch;
    msg.sequence = seq;
    msg.logTime = t;
    msg.publishTime = t;
    msg.data = static_cast<const std::byte*>(data);
    msg.dataSize = size;
    const auto st = w->write(msg);
    if (!st.ok()) {
      failed = true;
      err = Msg("écriture MCAP : {0}", {st.message});
      return false;
    }
    return checkSink();
  }

  bool event(const std::string& type, const std::function<void(JsonWriter&)>& fields, uint64_t* at = nullptr) {
    JsonWriter j;
    j.beginObject().key("type").value(type);
    if (fields) fields(j);
    j.endObject();
    const uint64_t t = now();
    if (at) *at = t;
    return put(chEvents, ++seqEvents, t, j.str().data(), j.str().size());
  }

  bool clockMark() {
    int64_t mono = 0;
    const int64_t sys = system();
    const uint64_t t = now(&mono);
    JsonWriter j;
    j.beginObject().key("mono_ns").value(static_cast<int64_t>(mono)).key("system_utc_ns").value(sys).endObject();
    lastClockMono = mono;
    return put(chClock, ++seqClock, t, j.str().data(), j.str().size());
  }

  bool attachRegistry(uint64_t t) {
    mcap::Attachment a;
    a.name = "registry.json";
    a.mediaType = "application/json";
    a.logTime = t;
    a.createTime = t;
    a.data = reinterpret_cast<const std::byte*>(registry.data());
    a.dataSize = registry.size();
    const auto st = w->write(a);
    if (!st.ok()) {
      failed = true;
      err = Msg("écriture MCAP : {0}", {st.message});
      return false;
    }
    return checkSink();
  }

  void addChannel(Conn& c) {
    mcap::Channel ch("/raw/" + c.c.name, c.c.encoding, 0,
                     {{"transport", c.c.transport}, {"via", c.c.via}, {"simulated", c.c.simulated ? "true" : "false"}});
    declare(ch);
    c.channel = ch.id;
  }

  // Canal déclaré dans le fichier et écrit tout de suite dans la partie données (hors bloc). MCAP C++ ne l'écrit
  // qu'à son premier message : une connexion muette pendant tout un fichier ne serait alors que dans le résumé
  // (refusé par `mcap doctor`, et perdu à l'arrêt brutal). La bibliothèque le réécrira à l'identique dans le bloc
  // de son premier message : doublon identique permis par la spécification MCAP.
  void declare(mcap::Channel& ch) {
    w->addChannel(ch);
    w->closeLastChunk();
    mcap::McapWriter::write(*sink, ch);
    checkSink();
  }

  bool openFile(uint32_t n) {
    int64_t mono = 0;
    const uint64_t t0 = now(&mono);
    index = n;
    name = FileName(static_cast<int64_t>(t0), session, n);
    path = (std::filesystem::u8path(o.dir) / std::filesystem::u8path(name)).u8string();
    file = std::make_unique<HbFileWriter>();
    if (!file->open(path)) {
      failed = true;
      err = Msg("création impossible : {0}", {path});
      return false;
    }
    sink = std::make_unique<Sink>(*file);
    w = std::make_unique<mcap::McapWriter>();
    mcap::McapWriterOptions opt("hydrobridge");
    opt.library = "HydroBridge/" + o.hbVersion + " mcap-cpp/" MCAP_LIBRARY_VERSION;
    opt.compression = mcap::Compression::None;  // défaut de la bibliothèque : zstd
    opt.chunkSize = 4u << 20;                    // garde-fou ; le bloc est fermé chaque seconde
    w->open(*sink, opt);
    open = true;
    fileStartMono = lastChunkMono = mono;

    mcap::Metadata meta;
    meta.name = "session";
    meta.metadata = {{"session", session},
                     {"file_index", std::to_string(n)},
                     {"hb_version", o.hbVersion},
                     {"simulated", o.simulated ? "true" : "false"}};
    if (!o.hydrosimSession.empty()) meta.metadata["hydrosim_session"] = o.hydrosimSession;
    if (!o.hostId.empty()) meta.metadata["host_id"] = o.hostId;
    const auto st = w->write(meta);
    if (!st.ok()) {
      failed = true;
      err = Msg("écriture MCAP : {0}", {st.message});
      return false;
    }
    if (!attachRegistry(t0)) return false;

    // schéma 0 : pas de schéma (événements et repères en JSON, décrits par la note fichiers § 2.7)
    mcap::Channel ev("/hb/events", "json", 0);
    declare(ev);
    chEvents = ev.id;
    mcap::Channel clk("/hb/clock", "json", 0);
    declare(clk);
    chClock = clk.id;
    for (auto& c : conns) addChannel(c);
    return clockMark();
  }

  // Ferme le fichier en cours (résumé MCAP écrit) ; rend ses caractéristiques sans empreinte
  RawFileInfo closeFile() {
    RawFileInfo info;
    info.index = index;
    info.path = path;
    info.name = name;
    w->close();  // résumé, pied ; Sink::end() écrit sur le support et ferme
    file->end();
    checkSink();
    info.size = file->size();
    w.reset();
    sink.reset();
    file.reset();
    open = false;
    return info;
  }

  // Bloc fermé et confié au système ; l'écriture sur le support (fsync, parfois des dizaines de ms) est faite par le
  // fil de service hors du verrou : les phrases reçues pendant ce temps sont horodatées sans attendre
  void flushChunk(int64_t mono) {
    w->closeLastChunk();
    file->flush();
    const int fd = file->dupForSync();
    if (fd < 0) {
      file->sync();  // repli : sous le verrou
    } else {
      HbFileWriter::CloseDup(syncFd);  // un fsync plus récent couvre le précédent (même fichier)
      syncFd = fd;
      cv.notify_all();
    }
    checkSink();
    lastChunkMono = mono;
  }

  // Écriture sur le support demandée par flushChunk ; appelé avec `lk` tenu, le relâche pendant le fsync
  void syncOutsideLock(std::unique_lock<std::mutex>& lk) {
    if (syncFd < 0) return;
    const int fd = syncFd;
    syncFd = -1;
    lk.unlock();
    const bool ok = HbFileWriter::SyncAndClose(fd);
    lk.lock();
    if (!ok && !failed) {
      failed = true;
      err = Msg("écriture sur le support impossible : {0} ; enregistrement arrêté", {path});
    }
  }

  bool rollIfNeeded(int64_t mono) {
    if (mono - fileStartMono < o.maxFileDurationNs && sink->size() < o.maxFileBytes) return true;
    const uint32_t next = index + 1;
    if (!event("next_file", [&](JsonWriter& j) { j.key("file_index").value(next); })) return false;
    pending.push_back(closeFile());
    if (failed) return false;
    cv.notify_all();  // empreinte à calculer
    return openFile(next);
  }

  // Événement previous_file (un fichier ne porte pas sa propre empreinte)
  bool notePrevious(const RawFileInfo& f) {
    return event("previous_file", [&](JsonWriter& j) {
      j.key("file_index").value(f.index).key("name").value(f.name).key("size").value(f.size)
          .key("sha256").value(f.sha256);
    });
  }

  void serviceLoop() {
    std::unique_lock<std::mutex> lk(m);
    while (!stop) {
      cv.wait_for(lk, std::chrono::milliseconds(50));
      if (stop) break;
      if (!pending.empty() && !hashing) {
        RawFileInfo f = pending.front();
        hashing = true;
        lk.unlock();
        f.sha256 = bathycore::util::Sha256::OfFile(f.path);  // relu par la couche de fichiers
        lk.lock();
        hashing = false;
        pending.erase(pending.begin());
        done.push_back(f);
        if (open && !failed) notePrevious(f);
      }
      if (!open || failed) continue;
      const int64_t mono = this->mono();
      if (mono - lastClockMono >= o.clockIntervalNs) clockMark();
      if (mono - lastChunkMono >= o.chunkIntervalNs) flushChunk(mono);
      if (!failed) rollIfNeeded(mono);
      syncOutsideLock(lk);
    }
  }

  void stopService() {
    {
      std::lock_guard<std::mutex> lk(m);
      stop = true;
    }
    cv.notify_all();
    if (service.joinable()) service.join();
  }
};

RawRecorder::RawRecorder() : d_(std::make_unique<Impl>()) {}

RawRecorder::~RawRecorder() {
  if (isOpen()) close();
  d_->stopService();
}

bool RawRecorder::open(const RawSessionOptions& options) {
  if (isOpen()) close();
  d_->stopService();
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  d.o = options;
  d.err.clear();
  d.failed = false;
  d.conns.clear();
  d.done.clear();
  d.pending.clear();
  d.seqEvents = d.seqClock = 0;
  d.lastLog = 0;
  d.stop = false;
  if (d.o.hbVersion.empty()) return d.fail("version de HydroBridge manquante");
  if (d.o.maxFileDurationNs <= 0 || d.o.maxFileBytes == 0 || d.o.chunkIntervalNs <= 0 || d.o.clockIntervalNs <= 0)
    return d.fail("seuils de l'enregistreur invalides");
  std::error_code ec;
  if (!std::filesystem::is_directory(std::filesystem::u8path(d.o.dir), ec))
    return d.fail("dossier de session introuvable : " + d.o.dir);
  bathycore::util::Uuid u;
  if (d.o.sessionId.empty()) {
    u = bathycore::util::Uuid::Random();
  } else if (!bathycore::util::Uuid::Parse(d.o.sessionId, u)) {
    return d.fail("identifiant de session invalide (UUID attendu) : " + d.o.sessionId);
  }
  d.session = u.str();
  d.registry = d.o.registryJson;
  d.offsetNs = d.system() - d.mono();  // fixé pour toute la session
  if (!d.openFile(1)) return false;
  if (!d.event(
          "session_start",
          [&](JsonWriter& j) { j.key("session").value(d.session).key("simulated").value(d.o.simulated); },
          &d.startNs))
    return false;
  d.service = std::thread([this] { d_->serviceLoop(); });
  return true;
}

bool RawRecorder::isOpen() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->open;
}

std::string RawRecorder::sessionId() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->session;
}

int64_t RawRecorder::utcNs(int64_t monoNs) const {
  std::lock_guard<std::mutex> lk(d_->m);
  return monoNs + d_->offsetNs;
}

int64_t RawRecorder::startUtcNs() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return static_cast<int64_t>(d_->startNs);
}

int RawRecorder::addConnection(const RawConnection& c) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) {
    d.fail("session fermée");
    return -1;
  }
  if (!ValidName(c.name)) {
    d.fail("nom de connexion invalide : « " + c.name + " »");
    return -1;
  }
  for (const auto& k : d.conns)
    if (k.c.name == c.name) {
      d.fail("connexion déjà présente : " + c.name);
      return -1;
    }
  if (!Encodings().count(c.encoding)) {
    d.fail("encodage inconnu : « " + c.encoding + " » (note fichiers § 2.2)");
    return -1;
  }
  if (c.via != "direct" && c.via != "opencpn") {
    d.fail("« via » doit valoir direct ou opencpn : " + c.via);
    return -1;
  }
  if (c.simulated && !d.o.simulated) {
    d.fail("connexion simulée refusée dans une session réelle : " + c.name);
    return -1;
  }
  Impl::Conn k;
  k.c = c;
  k.c.simulated = d.o.simulated;  // une session simulée marque toutes ses connexions
  d.addChannel(k);
  d.conns.push_back(k);
  return static_cast<int>(d.conns.size() - 1);
}

bool RawRecorder::write(int conn, const void* data, size_t size, int64_t* monoNs) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) return d.fail("session fermée");
  if (conn < 0 || static_cast<size_t>(conn) >= d.conns.size()) return d.fail("connexion inconnue");
  int64_t mono = 0;
  d.now(&mono);
  if (!d.rollIfNeeded(mono)) return false;
  Impl::Conn& k = d.conns[static_cast<size_t>(conn)];
  const uint64_t t = d.now(&mono);  // heure de réception, prise sous le verrou
  if (monoNs) *monoNs = mono;
  if (!d.put(k.channel, ++k.sequence, t, data, size)) return false;
  if (mono - d.lastChunkMono >= d.o.chunkIntervalNs) d.flushChunk(mono);
  return !d.failed;
}

bool RawRecorder::gnssClock(int conn, int64_t monoNs, int64_t gnssUtcNs, const std::string& sentence, int address) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) return d.fail("session fermée");
  if (conn < 0 || static_cast<size_t>(conn) >= d.conns.size()) return d.fail("connexion inconnue");
  JsonWriter j;
  j.beginObject()
      .key("mono_ns").value(monoNs)
      .key("gnss_utc_ns").value(gnssUtcNs)
      .key("source").value(d.conns[static_cast<size_t>(conn)].c.name)
      .key("sentence").value(sentence);
  if (address >= 0) j.key("address").value(static_cast<int64_t>(address));
  j.endObject();
  const uint64_t t = d.now();
  return d.put(d.chClock, ++d.seqClock, t, j.str().data(), j.str().size());
}

bool RawRecorder::lineStart(int64_t line) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (!d_->open || d_->failed) return d_->fail("session fermée");
  return d_->event("line_start", [&](JsonWriter& j) { j.key("line").value(line); });
}

bool RawRecorder::lineEnd(int64_t line) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (!d_->open || d_->failed) return d_->fail("session fermée");
  return d_->event("line_end", [&](JsonWriter& j) { j.key("line").value(line); });
}

bool RawRecorder::sourceLost(int conn, const std::string& reason) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) return d.fail("session fermée");
  if (conn < 0 || static_cast<size_t>(conn) >= d.conns.size()) return d.fail("connexion inconnue");
  const std::string& n = d.conns[static_cast<size_t>(conn)].c.name;
  return d.event("source_lost", [&](JsonWriter& j) {
    j.key("connection").value(n);
    if (!reason.empty()) j.key("reason").value(reason);
  });
}

bool RawRecorder::sourceBack(int conn) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) return d.fail("session fermée");
  if (conn < 0 || static_cast<size_t>(conn) >= d.conns.size()) return d.fail("connexion inconnue");
  const std::string& n = d.conns[static_cast<size_t>(conn)].c.name;
  return d.event("source_back", [&](JsonWriter& j) { j.key("connection").value(n); });
}

bool RawRecorder::configChanged(const std::string& registryJson) {
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (!d.open || d.failed) return d.fail("session fermée");
  d.registry = registryJson;
  uint64_t t = 0;
  if (!d.event("config_changed", [&](JsonWriter& j) { j.key("attachment").value("registry.json"); }, &t))
    return false;
  return d.attachRegistry(t);
}

bool RawRecorder::note(const std::string& text) {
  std::lock_guard<std::mutex> lk(d_->m);
  if (!d_->open || d_->failed) return d_->fail("session fermée");
  return d_->event("note", [&](JsonWriter& j) { j.key("text").value(text); });
}

bool RawRecorder::close(std::vector<RawFileInfo>* files) {
  d_->stopService();  // attend une empreinte en cours
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  if (d.syncFd >= 0 && !HbFileWriter::SyncAndClose(d.syncFd) && !d.failed) {
    d.failed = true;
    d.err = Msg("écriture sur le support impossible : {0}", {d.path});
  }
  d.syncFd = -1;
  bool ok = !d.failed;
  if (d.open) {
    // empreintes restantes : notées dans le dernier fichier
    for (auto& f : d.pending) {
      f.sha256 = bathycore::util::Sha256::OfFile(f.path);
      d.done.push_back(f);
      if (!d.failed) d.notePrevious(f);
    }
    d.pending.clear();
    const uint32_t count = d.index;
    if (!d.failed) d.event("session_end", [&](JsonWriter& j) { j.key("files").value(count); });
    RawFileInfo last = d.closeFile();
    last.sha256 = bathycore::util::Sha256::OfFile(last.path);
    d.done.push_back(last);
    ok = ok && !d.failed;
  }
  for (const auto& f : d.done)
    if (f.sha256.empty()) {
      ok = false;
      d.err = Msg("empreinte impossible, fichier illisible : {0}", {f.path});
    }
  if (files) *files = d.done;
  return ok;
}

std::vector<RawFileInfo> RawRecorder::files() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->done;
}

std::string RawRecorder::error() const {
  std::lock_guard<std::mutex> lk(d_->m);
  return d_->err;
}

void RawRecorder::crashForTests() {
  d_->stopService();
  std::lock_guard<std::mutex> lk(d_->m);
  Impl& d = *d_;
  HbFileWriter::CloseDup(d.syncFd);
  d.syncFd = -1;
  if (!d.open) return;
  d.sink->cut();
  d.w->close();
  d.file->end();
  d.w.reset();
  d.sink.reset();
  d.file.reset();
  d.open = false;
}

}  // namespace hb::io
