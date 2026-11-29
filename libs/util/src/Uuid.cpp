// OpenBathy - libs/util : identifiants uniques (UUID)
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

#include "bathycore/util/Uuid.h"

#include <chrono>
#include <mutex>
#include <random>

namespace bathycore::util {

namespace {

std::mt19937_64 Seeded() {
  // random_device peut être déterministe sur certaines plateformes : on y mêle l'heure
  std::random_device rd;
  const uint64_t t =
      static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
  const uint64_t s = static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
  std::seed_seq seq{rd(), rd(), rd(), rd(), static_cast<unsigned>(t), static_cast<unsigned>(t >> 32),
                    static_cast<unsigned>(s), static_cast<unsigned>(s >> 32)};
  return std::mt19937_64(seq);
}

}  // namespace

Uuid Uuid::Random() {
  static std::mutex m;
  static std::mt19937_64 gen = Seeded();
  Uuid u;
  {
    std::lock_guard<std::mutex> lock(m);
    const uint64_t a = gen();
    const uint64_t b = gen();
    for (int i = 0; i < 8; ++i) {
      u.bytes[i] = static_cast<uint8_t>(a >> (8 * i));
      u.bytes[8 + i] = static_cast<uint8_t>(b >> (8 * i));
    }
  }
  u.bytes[6] = static_cast<uint8_t>((u.bytes[6] & 0x0F) | 0x40);  // version 4
  u.bytes[8] = static_cast<uint8_t>((u.bytes[8] & 0x3F) | 0x80);  // variante RFC 9562
  return u;
}

std::string Uuid::str() const {
  static const char* hex = "0123456789abcdef";
  std::string s;
  s.reserve(36);
  for (int i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) s += '-';
    s += hex[bytes[i] >> 4];
    s += hex[bytes[i] & 15];
  }
  return s;
}

bool Uuid::Parse(const std::string& s, Uuid& out) {
  if (s.size() != 36) return false;
  Uuid u;
  int n = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    const char c = s[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (c != '-') return false;
      continue;
    }
    int v;
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else return false;
    uint8_t& b = u.bytes[static_cast<size_t>(n / 2)];
    b = static_cast<uint8_t>(n % 2 ? (b | v) : (v << 4));
    ++n;
  }
  out = u;
  return true;
}

bool Uuid::isNil() const {
  for (const uint8_t b : bytes)
    if (b) return false;
  return true;
}

}  // namespace bathycore::util
