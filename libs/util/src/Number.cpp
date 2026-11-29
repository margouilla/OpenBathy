// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

#include "bathycore/util/Number.h"

#include <cmath>
#include <cstdint>

namespace bathycore::util {

bool IsNumberSep(char c) { return c == ' ' || c == '\t' || c == ',' || c == ';' || c == '\r'; }

namespace {
inline bool IsSep(char c) { return IsNumberSep(c); }
}  // namespace

// Lit un nombre à partir de p ; false si aucun chiffre ou si le nombre n'est pas suivi
// d'un séparateur ou d'une fin de ligne.
bool ParseNumberAt(const char*& p, const char* e, double& out) {
  while (p < e && IsSep(*p)) ++p;
  if (p >= e || *p == '\n') return false;
  bool neg = false;
  if (*p == '-' || *p == '+') {
    neg = (*p == '-');
    ++p;
  }
  uint64_t mant = 0;
  int exp10 = 0, nd = 0;
  bool any = false;
  while (p < e && *p >= '0' && *p <= '9') {
    if (nd < 18) {
      mant = mant * 10 + static_cast<uint64_t>(*p - '0');
      ++nd;
    } else {
      ++exp10;
    }
    ++p;
    any = true;
  }
  if (p < e && *p == '.') {
    ++p;
    while (p < e && *p >= '0' && *p <= '9') {
      if (nd < 18) {
        mant = mant * 10 + static_cast<uint64_t>(*p - '0');
        ++nd;
        --exp10;
      }
      ++p;
      any = true;
    }
  }
  if (!any) return false;
  if (p < e && (*p == 'e' || *p == 'E')) {
    ++p;
    bool en = false;
    int ev = 0;
    if (p < e && (*p == '-' || *p == '+')) {
      en = (*p == '-');
      ++p;
    }
    while (p < e && *p >= '0' && *p <= '9') {
      ev = ev * 10 + (*p - '0');
      ++p;
    }
    exp10 += en ? -ev : ev;
  }
  static const double p10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                               1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
  double v = static_cast<double>(mant);
  if (exp10 < 0) v = (exp10 >= -22) ? v / p10[-exp10] : v * std::pow(10.0, exp10);
  else if (exp10 > 0) v = (exp10 <= 22) ? v * p10[exp10] : v * std::pow(10.0, exp10);
  out = neg ? -v : v;
  return p >= e || IsSep(*p) || *p == '\n';
}

bool ParseNumber(const std::string& s, char decimal, double& v) {
  if (s.empty()) return false;
  std::string t = s;
  if (decimal == ',')
    for (char& c : t)
      if (c == ',') c = '.';
  const char* p = t.c_str();
  const char* e = p + t.size();
  if (!ParseNumberAt(p, e, v)) return false;
  while (p < e && IsSep(*p)) ++p;
  return p == e && std::isfinite(v);
}

}  // namespace bathycore::util
