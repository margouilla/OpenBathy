// OpenBathy - HydroBridge : langue de l'interface (français, anglais, russe)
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
thread_local int t_lang = -1;  // ScopedLanguage ; -1 : langue du service

using Table = std::vector<std::pair<const char*, const char*>>;

const Table& English() {
  static const Table t = {
#include "app/LangEn.inc"
  };
  return t;
}

const Table& Russian() {
  static const Table t = {
#include "app/LangRu.inc"
  };
  return t;
}

using Map = std::unordered_map<std::string, const char*>;

Map MakeMap(const Table& t) {
  Map r;
  for (const auto& kv : t) r.emplace(kv.first, kv.second);
  return r;
}

const Map& MapOf(Language l) {
  static const Map en = MakeMap(English());
  static const Map ru = MakeMap(Russian());
  return l == Language::Ru ? ru : en;
}

}  // namespace

const std::vector<Language>& AllLanguages() {
  static const std::vector<Language> v = {Language::Fr, Language::En, Language::Ru};
  return v;
}

const std::vector<std::pair<const char*, const char*>>& LanguageTable(Language l) {
  static const Table none;
  return l == Language::En ? English() : l == Language::Ru ? Russian() : none;
}

void SetLanguage(Language l) { g_lang.store(static_cast<int>(l)); }
Language ServiceLanguage() { return static_cast<Language>(g_lang.load()); }
Language CurrentLanguage() { return t_lang >= 0 ? static_cast<Language>(t_lang) : ServiceLanguage(); }

ScopedLanguage::ScopedLanguage(Language l) : prev_(t_lang) { t_lang = static_cast<int>(l); }
ScopedLanguage::~ScopedLanguage() { t_lang = prev_; }

std::string LanguageCode(Language l) { return l == Language::En ? "en" : l == Language::Ru ? "ru" : "fr"; }

bool ParseLanguage(const std::string& code, Language& out) {
  for (Language l : AllLanguages())
    if (code == LanguageCode(l)) {
      out = l;
      return true;
    }
  return false;
}

Language SystemLanguage() {
#if defined(_WIN32)
  const LANGID id = PRIMARYLANGID(GetUserDefaultUILanguage());
  return id == LANG_FRENCH ? Language::Fr : id == LANG_RUSSIAN ? Language::Ru : Language::En;
#else
  for (const char* v : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* s = std::getenv(v);
    if (s && *s) {
      if (std::strncmp(s, "fr", 2) == 0) return Language::Fr;
      if (std::strncmp(s, "ru", 2) == 0) return Language::Ru;
      return Language::En;
    }
  }
  return Language::En;
#endif
}

const char* Translate(const char* fr) {
  const Language l = CurrentLanguage();
  if (!fr || l == Language::Fr) return fr;
  const auto& m = MapOf(l);
  auto it = m.find(fr);
  return it == m.end() ? fr : it->second;
}

}  // namespace hb::app
