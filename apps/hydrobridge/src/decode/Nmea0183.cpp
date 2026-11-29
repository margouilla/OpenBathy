// OpenBathy - HydroBridge : lecture minimale des phrases NMEA 0183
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

#include "decode/Nmea0183.h"

namespace hb::decode {

namespace {

int Hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool Digits(std::string_view s) {
  if (s.empty()) return false;
  for (const char c : s)
    if (c < '0' || c > '9') return false;
  return true;
}

int Num(std::string_view s) {
  int v = 0;
  for (const char c : s) v = v * 10 + (c - '0');
  return v;
}

// Sans « \r\n » final
std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

// Jours depuis 1970-01-01 (calendrier grégorien proleptique, H. Hinnant « days_from_civil »)
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool ValidDate(int y, int m, int d) {
  if (m < 1 || m > 12 || d < 1) return false;
  static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return d <= kDays[m - 1] + (m == 2 && leap ? 1 : 0);
}

// « hhmmss » ou « hhmmss.fff… » → ns depuis minuit
bool TimeOfDay(std::string_view f, int64_t& ns) {
  if (f.size() < 6 || !Digits(f.substr(0, 6))) return false;
  const int h = Num(f.substr(0, 2)), m = Num(f.substr(2, 2)), s = Num(f.substr(4, 2));
  if (h > 23 || m > 59 || s > 60) return false;  // 60 : seconde intercalaire
  int64_t frac = 0;
  if (f.size() > 6) {
    if (f[6] != '.') return false;
    const std::string_view fr = f.substr(7);
    if (!fr.empty() && !Digits(fr)) return false;
    int64_t scale = 100000000;
    for (const char c : fr) {
      if (scale == 0) break;  // au-delà de la ns : ignoré
      frac += (c - '0') * scale;
      scale /= 10;
    }
  }
  ns = ((static_cast<int64_t>(h) * 60 + m) * 60 + s) * 1000000000LL + frac;
  return true;
}

}  // namespace

bool NmeaChecksumOk(std::string_view data) {
  const std::string_view s = Trim(data);
  if (s.size() < 4 || (s[0] != '$' && s[0] != '!')) return false;
  const size_t star = s.rfind('*');
  if (star == std::string_view::npos || star < 1 || s.size() - star != 3) return false;
  const int hi = Hex(s[star + 1]), lo = Hex(s[star + 2]);
  if (hi < 0 || lo < 0) return false;
  unsigned x = 0;
  for (size_t i = 1; i < star; ++i) x ^= static_cast<unsigned char>(s[i]);
  return x == static_cast<unsigned>(hi * 16 + lo);
}

bool ParseNmea(std::string_view data, NmeaSentence& out) {
  out = NmeaSentence();
  std::string_view s = Trim(data);
  if (s.size() < 2 || (s[0] != '$' && s[0] != '!')) return false;
  const size_t star = s.rfind('*');
  std::string_view body = s.substr(1);
  if (star != std::string_view::npos && s.size() - star == 3) {
    out.hasChecksum = true;
    out.checksumOk = NmeaChecksumOk(s);
    body = s.substr(1, star - 1);
  }
  size_t comma = body.find(',');
  out.address = body.substr(0, comma);
  if (out.address.empty()) return false;
  while (comma != std::string_view::npos) {
    const size_t next = body.find(',', comma + 1);
    out.fields.push_back(body.substr(comma + 1, next == std::string_view::npos ? std::string_view::npos
                                                                               : next - comma - 1));
    comma = next;
  }
  return true;
}

bool NmeaGnssTime(std::string_view data, int64_t& utcNs, std::string* kind) {
  // tri rapide avant toute découpe : « $xxZDA, » ou « $xxRMC, »
  const std::string_view s = Trim(data);
  if (s.size() < 8 || s[0] != '$' || s[6] != ',') return false;
  const std::string_view type = s.substr(3, 3);
  if (type != "ZDA" && type != "RMC") return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  int64_t tod = 0;
  int64_t day = 0;
  if (type == "ZDA") {
    // ZDA,hhmmss.ss,jj,mm,aaaa,zh,zm
    if (n.fields.size() < 4 || !TimeOfDay(n.fields[0], tod)) return false;
    if (!Digits(n.fields[1]) || !Digits(n.fields[2]) || n.fields[3].size() != 4 || !Digits(n.fields[3])) return false;
    const int d = Num(n.fields[1]), m = Num(n.fields[2]), y = Num(n.fields[3]);
    if (!ValidDate(y, m, d)) return false;
    day = DaysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
  } else {
    // RMC,hhmmss.ss,A,lat,N,lon,E,sog,cog,jjmmaa,…
    if (n.fields.size() < 9 || n.fields[1] != "A" || !TimeOfDay(n.fields[0], tod)) return false;
    const std::string_view dt = n.fields[8];
    if (dt.size() != 6 || !Digits(dt)) return false;
    const int d = Num(dt.substr(0, 2)), m = Num(dt.substr(2, 2)), yy = Num(dt.substr(4, 2));
    const int y = yy < 80 ? 2000 + yy : 1900 + yy;
    if (!ValidDate(y, m, d)) return false;
    day = DaysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
  }
  utcNs = day * 86400LL * 1000000000LL + tod;
  if (kind) kind->assign(n.address.data(), n.address.size());
  return true;
}

}  // namespace hb::decode
