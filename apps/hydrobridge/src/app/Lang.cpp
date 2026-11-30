// OpenBathy - HydroBridge : langue de l'interface (français, anglais)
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

#include "app/Lang.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace hb::app {

namespace {

std::atomic<int> g_lang{static_cast<int>(Language::Fr)};

const std::unordered_map<std::string, const char*>& Map() {
  static const std::unordered_map<std::string, const char*> m = [] {
    std::unordered_map<std::string, const char*> r;
    for (const auto& kv : EnglishTable()) r.emplace(kv.first, kv.second);
    return r;
  }();
  return m;
}

}  // namespace

const std::vector<std::pair<const char*, const char*>>& EnglishTable() {
  static const std::vector<std::pair<const char*, const char*>> t = {
#include "app/LangEn.inc"
  };
  return t;
}

void SetLanguage(Language l) { g_lang.store(static_cast<int>(l)); }
Language CurrentLanguage() { return static_cast<Language>(g_lang.load()); }

std::string LanguageCode(Language l) { return l == Language::En ? "en" : "fr"; }

bool ParseLanguage(const std::string& code, Language& out) {
  if (code == "fr") {
    out = Language::Fr;
    return true;
  }
  if (code == "en") {
    out = Language::En;
    return true;
  }
  return false;
}

Language SystemLanguage() {
#if defined(_WIN32)
  return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? Language::Fr : Language::En;
#else
  for (const char* v : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* s = std::getenv(v);
    if (s && *s) return std::strncmp(s, "fr", 2) == 0 ? Language::Fr : Language::En;
  }
  return Language::En;
#endif
}

const char* Translate(const char* fr) {
  if (!fr || CurrentLanguage() == Language::Fr) return fr;
  const auto& m = Map();
  auto it = m.find(fr);
  return it == m.end() ? fr : it->second;
}

}  // namespace hb::app
