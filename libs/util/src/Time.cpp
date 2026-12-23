// OpenBathy - libs/util : heures UTC (µs depuis 1970) écrites et lues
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
#include "bathycore/util/Time.h"

#include <cstdio>

namespace bathycore::util {

namespace {

// Jour civil d'un nombre de jours depuis 1970-01-01 (calendrier grégorien proleptique), et l'inverse
void CivilFromDays(int64_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int>(static_cast<int64_t>(yoe) + era * 400 + (m <= 2 ? 1 : 0));
}

int64_t DaysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2 ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// `n` chiffres à partir de `p` ; false sinon
bool Digits(const std::string& s, size_t& p, int n, int& v) {
  v = 0;
  for (int k = 0; k < n; ++k, ++p) {
    if (p >= s.size() || s[p] < '0' || s[p] > '9') return false;
    v = v * 10 + (s[p] - '0');
  }
  return true;
}

}  // namespace

UtcFields SplitUtc(int64_t us) {
  UtcFields f;
  int64_t sec = us / 1000000;
  f.micros = us % 1000000;
  if (f.micros < 0) {
    f.micros += 1000000;
    --sec;
  }
  int64_t days = sec / 86400;
  int64_t rem = sec % 86400;
  if (rem < 0) {
    rem += 86400;
    --days;
  }
  CivilFromDays(days, f.year, f.month, f.day);
  f.hour = static_cast<int>(rem / 3600);
  f.minute = static_cast<int>(rem / 60 % 60);
  f.second = static_cast<int>(rem % 60);
  return f;
}

std::string IsoUtc(int64_t us, int decimals) {
  const UtcFields f = SplitUtc(us);
  char b[64];
  std::snprintf(b, sizeof b, "%04d-%02u-%02uT%02d:%02d:%02d", f.year, f.month, f.day, f.hour, f.minute, f.second);
  std::string o = b;
  if (decimals > 0) {
    std::snprintf(b, sizeof b, "%06lld", static_cast<long long>(f.micros));
    o += '.' + std::string(b, static_cast<size_t>(decimals < 6 ? decimals : 6));
  }
  return o + 'Z';
}

std::string CompactUtc(int64_t us) {
  const UtcFields f = SplitUtc(us);
  char b[64];
  std::snprintf(b, sizeof b, "%04d%02u%02uT%02d%02d%02d", f.year, f.month, f.day, f.hour, f.minute, f.second);
  return b;
}

bool ParseIsoUtc(const std::string& s, int64_t& us) {
  size_t p = 0;
  int y, mo, d, h = 0, mi = 0, se = 0;
  const auto is = [&](char c) { return p < s.size() && s[p] == c; };
  if (!Digits(s, p, 4, y) || !is('-') || !Digits(s, ++p, 2, mo) || !is('-') || !Digits(s, ++p, 2, d)) return false;
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (mo < 1 || mo > 12) return false;
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  if (d < 1 || d > kDays[mo - 1] + (mo == 2 && leap ? 1 : 0)) return false;
  int64_t frac = 0;
  if (is('T') || is(' ')) {
    if (!Digits(s, ++p, 2, h) || !is(':') || !Digits(s, ++p, 2, mi)) return false;
    if (is(':')) {
      if (!Digits(s, ++p, 2, se)) return false;
      if (is('.') || is(',')) {
        ++p;
        const size_t first = p;
        int64_t unit = 100000;
        for (; p < s.size() && s[p] >= '0' && s[p] <= '9'; ++p, unit /= 10) frac += unit * (s[p] - '0');
        if (p == first) return false;
      }
    }
    if (is('Z')) ++p;
  }
  if (p != s.size() || h > 23 || mi > 59 || se > 59) return false;
  us = (DaysFromCivil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d)) * 86400 + h * 3600 + mi * 60 + se) *
           1000000 + frac;
  return true;
}

}  // namespace bathycore::util
