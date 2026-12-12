// OpenBathy - HydroBridge : sondes de la session (lots C2, journal .hbj, mémoire pour le rattrapage)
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

#include "service/SoundingStore.h"

#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>

namespace hb::service {

using bathycore::model::Sounding;
namespace c2 = bathycore::c2;
namespace model = bathycore::model;

namespace {

int64_t SystemUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string JoinPath(const std::string& dir, const std::string& name) {
  if (dir.empty()) return name;
  const char last = dir.back();
  return (last == '/' || last == '\\') ? dir + name : dir + "/" + name;
}

}  // namespace

SoundingStore::~SoundingStore() {
  std::string err;
  close(err);
}

bool SoundingStore::open(const StoreOptions& o, std::string& err) {
  close(err);
  err.clear();
  o_ = o;
  bathycore::util::Uuid u;
  if (!bathycore::util::Uuid::Parse(o.session, u)) {
    err = "session invalide : " + o.session;
    return false;
  }
  isOpen_ = true;
  return true;
}

bool SoundingStore::newFile(std::string& err) {
  if (w_.isOpen() && !w_.close(err)) return false;
  // nom : AAAA-MM-JJ_hhmm_<session8>.hbj (heure UTC de la création), puis _2, _3… pour les fichiers suivants
  if (files_.empty()) {
    char base[64];
    const std::time_t t = static_cast<std::time_t>((o_.nameUs > 0 ? o_.nameUs : SystemUs()) / 1000000);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    std::snprintf(base, sizeof(base), "%04d-%02d-%02d_%02d%02d_%.8s", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min, o_.session.c_str());
    base_ = JoinPath(o_.dir, base);
  }
  const std::string path =
      files_.empty() ? base_ + ".hbj" : base_ + "_" + std::to_string(files_.size() + 1) + ".hbj";
  model::HbjHeader h;
  // thu : recette 0.7 (C2 v0.13) ; tvu : recette 0.9 (C2 v0.15) ; bi, e1, e2, f_khz, chan : sondeur Ping 1D (recette
  // 0.12) dans le fichier
  h.fieldMask = kBaseMask;
  for (const auto& kv : known_)
    if (kv.second.attributes) h.fieldMask |= model::mask::kExtension;
  h.simulated = o_.simulated;
  h.zrefDatum = false;
  bathycore::util::Uuid u;
  bathycore::util::Uuid::Parse(o_.session, u);
  h.session = u.bytes;
  bathycore::util::JsonWriter j;
  j.beginObject().key("hb_version").value(o_.hbVersion).key("proto").value(c2::kProto).key("datum").null();
  j.key("recipe").value(o_.recipe).key("hydrosim_session");
  if (o_.hydrosimSession.empty()) j.null(); else j.value(o_.hydrosimSession);
  j.key("created_us").value(SystemUs()).key("streams").beginArray();
  for (const auto& kv : known_) {
    j.beginObject().key("id").value(kv.first).key("sensor").value(kv.second.sensor).key("chan");
    if (kv.second.chan != 255) j.value(kv.second.chan); else j.null();
    j.key("f_khz");
    if (kv.second.fKHz) j.value(kv.second.fKHz); else j.null();
    j.key("zref").value("surface").endObject();
  }
  j.endArray().endObject();
  h.json = j.str();
  if (!w_.create(path, h, err)) return false;
  files_.push_back(path);
  streamSensor_ = known_;
  readers_.emplace_back();
  return true;
}

void SoundingStore::add(const std::vector<Sounding>& s, const std::vector<process::RecipeStream>& streams,
                        int64_t nowMono) {
  for (const auto& rs : streams) known_[rs.id] = {rs.sensor, rs.chan, rs.fKHz, rs.attributes};
  for (const auto& x : s) {
    auto it = open_.find(x.stream);
    if (it == open_.end() || it->second.s.empty()) {
      Open& op = open_[x.stream];
      op.openMono = nowMono;
      op.s.push_back(x);
    } else {
      it->second.s.push_back(x);
    }
  }
}

bool SoundingStore::writeBatch(int stream, std::vector<Sounding>& s, int64_t now, std::string& out,
                               std::string& err) {
  if (!w_.isOpen() || !streamSensor_.count(stream)) {
    if (!newFile(err)) return false;  // flux absent de l'entête : fichier suivant
  }
  std::vector<Batch>& v = batches_[stream];
  Batch b;
  b.seq = static_cast<int64_t>(v.size()) + 1;
  b.closeMono = now;
  b.tLast = s.back().t_us;
  b.file = files_.size() - 1;
  b.recStart = w_.count();
  b.n = static_cast<uint32_t>(s.size());
  for (const auto& x : s) b.simulated = b.simulated || x.simulated;
  b.simulated = b.simulated || o_.simulated;
  for (auto& x : s) x.simulated = b.simulated;
  if (!w_.append(s, err)) return false;  // ordre G5 contrôlé par l'écrivain (déjà garanti par la recette)
  records_ += s.size();
  auto m = std::make_unique<c2::Soundings>();
  c2::FromSoundings(s.data(), s.size(), maskOf(stream), *m);
  m->session = o_.session;
  m->stream = stream;
  m->seq = b.seq;
  m->zref = "surface";
  m->simulated = b.simulated;
  out = c2::Encode(*m);
  b.mem = std::move(m);
  v.push_back(std::move(b));
  return true;
}

bool SoundingStore::tick(int64_t now, bool all, std::vector<std::string>& out, std::string& err) {
  if (!isOpen_) return true;
  bool wrote = false;
  for (auto& kv : open_) {
    Open& op = kv.second;
    while (!op.s.empty() && (all || op.s.size() >= c2::kMaxBatch || now - op.openMono >= o_.batchNs)) {
      std::vector<Sounding> part;
      if (op.s.size() > c2::kMaxBatch) {
        part.assign(op.s.begin(), op.s.begin() + static_cast<std::ptrdiff_t>(c2::kMaxBatch));
        op.s.erase(op.s.begin(), op.s.begin() + static_cast<std::ptrdiff_t>(c2::kMaxBatch));
      } else {
        part.swap(op.s);
      }
      std::string text;
      if (!writeBatch(kv.first, part, now, text, err)) return false;
      out.push_back(std::move(text));
      wrote = true;
      op.openMono = now;
    }
  }
  if (wrote && !w_.flush(err)) return false;
  // mémoire : lots plus anciens que memoryNs relus ensuite dans le journal
  for (auto& kv : batches_)
    for (auto& b : kv.second) {
      if (!b.mem) continue;
      if (now - b.closeMono <= o_.memoryNs) break;  // les suivants sont plus récents
      b.mem.reset();
    }
  return true;
}

bool SoundingStore::close(std::string& err) {
  bool ok = true;
  if (w_.isOpen()) ok = w_.close(err);
  for (auto& r : readers_) r.reset();  // rouverts à la demande : les lots se relisent après la fin (fetch, resume)
  readers_.resize(files_.size());
  isOpen_ = false;
  return ok;
}

std::map<int, int64_t> SoundingStore::lastSeq() const {
  std::map<int, int64_t> m;
  for (const auto& kv : batches_)
    if (!kv.second.empty()) m[kv.first] = static_cast<int64_t>(kv.second.size());
  return m;
}

void SoundingStore::range(int stream, int64_t fromSeq, int64_t fromT, int64_t& first, int64_t& last) const {
  first = 1;
  last = 0;
  auto it = batches_.find(stream);
  if (it == batches_.end() || it->second.empty()) return;
  const auto& v = it->second;
  last = static_cast<int64_t>(v.size());
  if (fromSeq >= 0) {
    first = std::max<int64_t>(1, fromSeq);
    return;
  }
  // premier lot dont la dernière sonde est à fromT ou après (tLast croissant : G5)
  size_t lo = 0, hi = v.size();
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (v[mid].tLast < fromT)
      lo = mid + 1;
    else
      hi = mid;
  }
  first = static_cast<int64_t>(lo) + 1;
}

std::string SoundingStore::replayText(int stream, int64_t seq, int64_t req, std::string& err) {
  auto it = batches_.find(stream);
  if (it == batches_.end() || seq < 1 || seq > static_cast<int64_t>(it->second.size())) return std::string();
  Batch& b = it->second[static_cast<size_t>(seq - 1)];
  c2::Soundings m;
  if (b.mem) {
    m = *b.mem;
  } else {
    auto& r = readers_[b.file];
    if (!r) {
      r = std::make_unique<model::HbjReader>();
      if (!r->open(files_[b.file], err)) {
        r.reset();
        return std::string();
      }
    }
    if (r->count() < b.recStart + b.n) r->refresh();
    std::vector<Sounding> s;
    if (!r->read(b.recStart, b.n, s, err) || s.size() != b.n) return std::string();
    c2::FromSoundings(s.data(), s.size(), maskOf(stream), m);
    m.session = o_.session;
    m.stream = stream;
    m.seq = seq;
    m.zref = "surface";
    m.simulated = b.simulated;
  }
  m.replay = true;
  m.req = req;
  return c2::Encode(m);
}

uint32_t SoundingStore::maskOf(int stream) const {
  const auto it = known_.find(stream);
  return it != known_.end() && it->second.attributes ? kBaseMask | model::mask::kExtension : kBaseMask;
}

std::string SoundingStore::journalName() const {
  if (files_.empty()) return std::string();
  const std::string& p = files_.back();
  const size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? p : p.substr(s + 1);
}

std::vector<std::string> SoundingStore::journalFiles() const { return files_; }

}  // namespace hb::service
