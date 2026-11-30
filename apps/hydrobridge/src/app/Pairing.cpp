// OpenBathy - HydroBridge : appairage des appareils qui commandent le service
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

#include "app/Pairing.h"

#include "app/Platform.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <cstdio>

namespace hb::app {

namespace util = bathycore::util;
using util::Format;
using util::Tr;

namespace {

constexpr const char* kCodeFile = "appairage-code.txt";
constexpr const char* kDevicesFile = "appairage.json";
constexpr const char* kDevicesFormat = "hydrobridge-pairing/1";

std::string Join(const std::string& dir, const char* name) {
#if defined(_WIN32)
  return dir + "\\" + name;
#else
  return dir + "/" + name;
#endif
}

// Comparaison en temps constant (même longueur)
bool SameText(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
  return d == 0;
}

// Six chiffres au début du fichier (espaces et fin de ligne tolérés) ; vide sinon
std::string ReadCode(const std::string& text) {
  std::string c;
  for (char ch : text) {
    if (ch >= '0' && ch <= '9') c += ch;
    else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\xEF' || ch == '\xBB' || ch == '\xBF')
      continue;
    else return std::string();
  }
  return c.size() == 6 ? c : std::string();
}

}  // namespace

std::string RandomCode() {
  // 32 bits d'aléa par essai, rejet au-delà du dernier multiple de 10^6 : chiffres uniformes
  for (;;) {
    const auto b = util::Uuid::Random().bytes;
    const uint32_t v = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | uint32_t(b[3]);
    if (v >= 4294000000u) continue;
    char s[16];
    std::snprintf(s, sizeof s, "%06u", static_cast<unsigned>(v % 1000000u));
    return std::string(s, 6);
  }
}

std::string RandomToken() {
  // deux UUID v4 : 244 bits d'aléa du système (mêlés à l'heure, Uuid::Random), écrits en entier
  static const char* hex = "0123456789abcdef";
  std::string t;
  for (int k = 0; k < 2; ++k)
    for (uint8_t x : util::Uuid::Random().bytes) {
      t += hex[x >> 4];
      t += hex[x & 15];
    }
  return t;
}

bool Pairing::load(const std::string& dir, std::string& err) {
  std::lock_guard<std::mutex> lk(m_);
  dir_ = dir;
  std::string text;
  const std::string cp = Join(dir_, kCodeFile);
  if (util::ReadWholeFile(cp, text)) code_ = ReadCode(text);
  if (code_.empty()) {  // absent ou illisible : nouveau code
    code_ = RandomCode();
    if (!util::WriteFileReplace(cp, code_ + "\n", err)) {
      err = Format(Tr("écriture impossible de {0} : {1}"), {cp, err});
      return false;
    }
  }
  devices_.clear();
  const std::string dp = Join(dir_, kDevicesFile);
  if (util::ReadWholeFile(dp, text)) {
    util::Json j;
    std::string e;
    if (!util::Json::Parse(text, j, e) || j["format"].str() != kDevicesFormat) {
      err = Format(Tr("{0} illisible : {1}"), {dp, e.empty() ? std::string(kDevicesFormat) : e});
      return false;
    }
    for (const util::Json& d : j["devices"].items()) {
      PairedDevice p;
      p.id = d["id"].str();
      p.name = d["name"].str();
      p.tokenHash = d["token_sha256"].str();
      p.addedUs = d["added"].integer(0);
      if (!p.id.empty() && p.tokenHash.size() == 64) devices_.push_back(p);
    }
  }
  return true;
}

void Pairing::setLimits(int maxTries, int64_t blockNs) {
  std::lock_guard<std::mutex> lk(m_);
  maxTries_ = std::max(1, maxTries);
  blockNs_ = blockNs;
}

std::string Pairing::code() const {
  std::lock_guard<std::mutex> lk(m_);
  return code_;
}

std::string Pairing::codePath() const {
  std::lock_guard<std::mutex> lk(m_);
  return Join(dir_, kCodeFile);
}

bool Pairing::newCode(std::string& err) {
  std::lock_guard<std::mutex> lk(m_);
  std::string c;
  do c = RandomCode();
  while (c == code_);
  const std::string cp = Join(dir_, kCodeFile);
  if (!util::WriteFileReplace(cp, c + "\n", err)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {cp, err});
    return false;
  }
  code_ = c;
  wrong_ = 0;
  return true;
}

int Pairing::blockedSeconds(int64_t nowMono) const {
  std::lock_guard<std::mutex> lk(m_);
  if (!blocked_ || nowMono >= blockedUntil_) return 0;
  return static_cast<int>((blockedUntil_ - nowMono + 999999999LL) / 1000000000LL);
}

Pairing::Result Pairing::pair(const std::string& code, const std::string& name, int64_t nowMono, PairedDevice& dev,
                              std::string& token, std::string& err) {
  std::lock_guard<std::mutex> lk(m_);
  if (blocked_ && nowMono < blockedUntil_) return Result::Blocked;
  if (blocked_) {  // blocage fini : nouvelle série d'essais
    blocked_ = false;
    wrong_ = 0;
  }
  if (!SameText(code, code_)) {
    if (++wrong_ >= maxTries_) {
      blocked_ = true;
      blockedUntil_ = nowMono + blockNs_;
    }
    return Result::Wrong;
  }
  wrong_ = 0;
  PairedDevice d;
  d.id = util::Uuid::Random().str();
  d.name = name;
  if (d.name.empty() || d.name.size() > 64)
    d.name = Format(Tr("Appareil {0}"), {std::to_string(devices_.size() + 1)});
  const std::string t = RandomToken();
  d.tokenHash = util::Sha256::OfString(t);
  d.addedUs = NowUtcUs();
  devices_.push_back(d);
  if (!saveDevices(err)) {
    devices_.pop_back();
    return Result::Wrong;  // l'appelant lit `err`
  }
  dev = d;
  token = t;
  return Result::Ok;
}

bool Pairing::check(const std::string& token, PairedDevice* dev) const {
  if (token.size() != 64) return false;
  const std::string h = util::Sha256::OfString(token);
  std::lock_guard<std::mutex> lk(m_);
  for (const auto& d : devices_)
    if (SameText(d.tokenHash, h)) {
      if (dev) *dev = d;
      return true;
    }
  return false;
}

bool Pairing::unpair(const std::string& id, std::string& err) {
  std::lock_guard<std::mutex> lk(m_);
  auto it = std::find_if(devices_.begin(), devices_.end(), [&](const PairedDevice& d) { return d.id == id; });
  if (it == devices_.end()) {
    err = Format(Tr("appareil inconnu : {0}"), {id});
    return false;
  }
  const PairedDevice keep = *it;
  devices_.erase(it);
  if (!saveDevices(err)) {
    devices_.push_back(keep);
    return false;
  }
  return true;
}

std::vector<PairedDevice> Pairing::devices() const {
  std::lock_guard<std::mutex> lk(m_);
  return devices_;
}

bool Pairing::saveDevices(std::string& err) const {
  util::JsonWriter w;
  w.beginObject().key("format").value(kDevicesFormat).key("devices").beginArray();
  for (const auto& d : devices_)
    w.beginObject()
        .key("id").value(d.id)
        .key("name").value(d.name)
        .key("token_sha256").value(d.tokenHash)
        .key("added").value(d.addedUs)
        .endObject();
  w.endArray().endObject();
  const std::string dp = Join(dir_, kDevicesFile);
  std::string e;
  if (!util::WriteFileReplace(dp, w.str() + "\n", e)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {dp, e});
    return false;
  }
  return true;
}

}  // namespace hb::app
