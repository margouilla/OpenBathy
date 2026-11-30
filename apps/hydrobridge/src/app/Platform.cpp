// OpenBathy - HydroBridge : emplacements des fichiers et heure, selon le système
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

#include "app/Platform.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

namespace hb::app {

namespace {

#if defined(_WIN32)
std::string Known(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  std::string out;
  if (SHGetKnownFolderPath(id, 0, nullptr, &p) == S_OK && p) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, p, -1, nullptr, 0, nullptr, nullptr);
    if (n > 1) {
      out.assign(static_cast<size_t>(n - 1), '\0');
      WideCharToMultiByte(CP_UTF8, 0, p, -1, &out[0], n, nullptr, nullptr);
    }
  }
  if (p) CoTaskMemFree(p);
  return out;
}
#else
std::string Home() {
  const char* h = std::getenv("HOME");
  return h && *h ? std::string(h) : std::string();
}
#endif

}  // namespace

std::string DefaultConfigDir() {
#if defined(_WIN32)
  const std::string a = Known(FOLDERID_RoamingAppData);
  return a.empty() ? a : a + "\\OpenBathy\\HydroBridge";
#elif defined(__APPLE__)
  const std::string h = Home();
  return h.empty() ? h : h + "/Library/Application Support/HydroBridge";
#else
  const char* x = std::getenv("XDG_CONFIG_HOME");
  if (x && *x == '/') return std::string(x) + "/hydrobridge";
  const std::string h = Home();
  return h.empty() ? h : h + "/.config/hydrobridge";
#endif
}

std::string DefaultDataDir() {
#if defined(_WIN32)
  const std::string d = Known(FOLDERID_Documents);
  return d.empty() ? d : d + "\\HydroBridge";
#elif defined(__APPLE__)
  const std::string h = Home();
  return h.empty() ? h : h + "/Documents/HydroBridge";
#else
  const std::string h = Home();
  return h.empty() ? h : h + "/HydroBridge";
#endif
}

int64_t NowUtcUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string SessionDirName(int64_t utcUs, const std::string& sessionId) {
  const std::time_t t = static_cast<std::time_t>(utcUs / 1000000);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char b[64];  // largeur maximale des %d : jamais tronqué (-Wformat-truncation)
  std::snprintf(b, sizeof b, "%04d-%02d-%02d_%02d%02d_", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                tm.tm_min);
  std::string id;
  for (char c : sessionId)
    if (c != '-' && id.size() < 8) id += c;
  return b + id;
}

}  // namespace hb::app
