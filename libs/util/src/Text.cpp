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

#include "bathycore/util/Text.h"

#include <atomic>
#include <vector>

namespace bathycore::util {

namespace {
std::atomic<Translator> g_translator{nullptr};
}  // namespace

void SetTranslator(Translator t) { g_translator.store(t); }

const char* Tr(const char* fr) {
  const Translator t = g_translator.load();
  if (!t || !fr) return fr;
  const char* r = t(fr);
  return r ? r : fr;
}

std::string Format(const char* tpl, std::initializer_list<std::string> args) {
  const std::vector<std::string> a(args);
  std::string out;
  if (!tpl) return out;
  for (const char* p = tpl; *p; ++p) {
    if (p[0] == '{' && p[1] == '{') {
      out += '{';
      ++p;
      continue;
    }
    if (p[0] == '{' && p[1] >= '0' && p[1] <= '9') {
      const char* q = p + 1;
      size_t n = 0;
      while (*q >= '0' && *q <= '9') n = n * 10 + static_cast<size_t>(*q++ - '0');
      if (*q == '}' && n < a.size()) {
        out += a[n];
        p = q;
        continue;
      }
    }
    out += *p;
  }
  return out;
}

}  // namespace bathycore::util
