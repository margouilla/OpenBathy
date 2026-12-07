// OpenBathy - HydroBridge : textes traduits au moment de les montrer (détails des connexions, erreurs)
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

#include "io/Message.h"

#include "bathycore/util/Text.h"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace hb::io {

namespace {

using bathycore::util::Tr;

// Codage de Msg : début, séparateur d'argument, fin (caractères de contrôle absents des textes)
constexpr char kStart = '\x01';
constexpr char kSep = '\x1f';
constexpr char kEnd = '\x02';
constexpr const char* kSysKey = "\x05sys";  // modèle réservé de SysMsg

std::atomic<LanguageCodeFn> g_lang{nullptr};

// Codes du système courants : texte d'HydroBridge, traduit ; sinon nullptr
const char* CommonSysText(long code) {
  switch (code) {
#if defined(_WIN32)
    case WSAECONNREFUSED: return Tr("connexion refusée par l'autre machine");
    case WSAETIMEDOUT:
    case ERROR_SEM_TIMEOUT: return Tr("délai dépassé");
    case WSAENETUNREACH: return Tr("réseau injoignable");
    case WSAEHOSTUNREACH: return Tr("hôte injoignable");
    case WSAECONNRESET: return Tr("connexion coupée par l'autre machine");
    case WSAECONNABORTED: return Tr("connexion abandonnée par le système");
    case WSAEADDRINUSE: return Tr("port déjà utilisé par un autre programme");
    case WSAEADDRNOTAVAIL: return Tr("adresse absente de cette machine");
    case WSAENETDOWN: return Tr("réseau hors service");
    case ERROR_FILE_NOT_FOUND: return Tr("appareil ou fichier introuvable");
    case ERROR_PATH_NOT_FOUND: return Tr("chemin introuvable");
    case ERROR_ACCESS_DENIED: return Tr("accès refusé : port déjà ouvert par un autre programme, ou droits insuffisants");
    case ERROR_GEN_FAILURE: return Tr("l'appareil ne répond pas");
    case ERROR_BAD_COMMAND: return Tr("l'appareil ne reconnaît pas la commande");
    case ERROR_OPERATION_ABORTED: return Tr("opération interrompue");
    case ERROR_DEVICE_NOT_CONNECTED: return Tr("appareil non connecté");
    case ERROR_DISK_FULL: return Tr("disque plein");
#else
    case ECONNREFUSED: return Tr("connexion refusée par l'autre machine");
    case ETIMEDOUT: return Tr("délai dépassé");
    case ENETUNREACH: return Tr("réseau injoignable");
    case EHOSTUNREACH: return Tr("hôte injoignable");
    case ECONNRESET: return Tr("connexion coupée par l'autre machine");
    case ECONNABORTED: return Tr("connexion abandonnée par le système");
    case EADDRINUSE: return Tr("port déjà utilisé par un autre programme");
    case EADDRNOTAVAIL: return Tr("adresse absente de cette machine");
    case ENETDOWN: return Tr("réseau hors service");
    case ENOENT: return Tr("appareil ou fichier introuvable");
    case EACCES:
    case EPERM: return Tr("accès refusé : droits insuffisants");
    case EBUSY: return Tr("appareil occupé par un autre programme");
    case ENODEV:
    case ENXIO: return Tr("appareil absent");
    case EIO: return Tr("erreur d'entrée-sortie de l'appareil");
    case ENOSPC: return Tr("disque plein");
#endif
    default: return nullptr;
  }
}

// Message du système, dans la langue courante si le système l'a, sinon dans la sienne
std::string OsText(long code) {
#if defined(_WIN32)
  const LanguageCodeFn f = g_lang.load();
  const std::string l = f ? f() : "";
  std::vector<LANGID> ids;
  if (l == "fr") ids.push_back(MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH));
  if (l == "en") ids.push_back(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
  if (l == "ru") ids.push_back(MAKELANGID(LANG_RUSSIAN, SUBLANG_RUSSIAN_RUSSIA));
  ids.push_back(0);
  std::string s;
  for (LANGID id : ids) {
    wchar_t* w = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, static_cast<DWORD>(code), id, reinterpret_cast<wchar_t*>(&w), 0, nullptr);
    if (n && w) {
      const int len = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
      s.resize(static_cast<size_t>(len));
      WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), s.data(), len, nullptr, nullptr);
      LocalFree(w);
      break;
    }
  }
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '.')) s.pop_back();
  return s;
#else
  return std::strerror(static_cast<int>(code));  // anglais (locale C)
#endif
}

// {0}, {1}… de `tpl` remplacés par `args`
std::string Expand(const char* tpl, const std::vector<std::string>& args) {
  std::string out;
  for (const char* p = tpl; *p; ++p) {
    if (*p == '{' && p[1] >= '0' && p[1] <= '9' && p[2] == '}' && static_cast<size_t>(p[1] - '0') < args.size()) {
      out += args[static_cast<size_t>(p[1] - '0')];
      p += 2;
    } else {
      out += *p;
    }
  }
  return out;
}

// Rend s[i…] jusqu'au séparateur ou à la fin de ce niveau (exclus)
std::string RenderAt(std::string_view s, size_t& i) {
  std::string out;
  while (i < s.size() && s[i] != kSep && s[i] != kEnd) {
    if (s[i] != kStart) {
      out += s[i++];
      continue;
    }
    ++i;
    size_t k = i;
    while (k < s.size() && s[k] != kSep && s[k] != kEnd) ++k;
    const std::string key(s.substr(i, k - i));
    i = k;
    std::vector<std::string> args;
    while (i < s.size() && s[i] == kSep) args.push_back(RenderAt(s, ++i));
    if (i < s.size()) ++i;  // fin
    if (key == kSysKey) {
      const long code = args.empty() ? 0 : std::strtol(args[0].c_str(), nullptr, 10);
      const char* t = CommonSysText(code);
      out += (t ? std::string(t) : OsText(code)) + " (" + std::to_string(code) + ")";
    } else {
      out += Expand(Tr(key.c_str()), args);
    }
  }
  return out;
}

}  // namespace

std::string Msg(const char* fr, std::initializer_list<std::string> args) {
  std::string r(1, kStart);
  r += fr;
  for (const auto& a : args) {
    r += kSep;
    r += a;
  }
  r += kEnd;
  return r;
}

std::string SysMsg(long code) { return Msg(kSysKey, {std::to_string(code)}); }

std::string Render(std::string_view s) {
  if (s.find(kStart) == std::string_view::npos) return std::string(s);
  std::string out;
  size_t i = 0;
  while (i < s.size()) {
    out += RenderAt(s, i);
    if (i < s.size()) ++i;  // séparateur ou fin orphelins : écartés
  }
  return out;
}

std::string NetMsg(const std::string& err) {
  // modèle dont le texte suit « : », ou rien
  const auto tail = [&](const char* head, std::string& rest) {
    const std::string h(head);
    if (err == h) return true;
    if (err.compare(0, h.size() + 3, h + " : ") != 0) return false;
    rest = err.substr(h.size() + 3);
    return true;
  };
  std::string rest;
  if (err == "connexion refusée") return Msg("connexion refusée");
  if (err == "pas de réponse") return Msg("pas de réponse");
  if (err == "requête HTTP non envoyée") return Msg("requête HTTP non envoyée");
  if (err == "réponse HTTP illisible") return Msg("réponse HTTP illisible");
  const std::string unknown = "hôte inconnu (";
  if (err.size() > unknown.size() && err.compare(0, unknown.size(), unknown) == 0 && err.back() == ')')
    return Msg("hôte inconnu : {0}", {err.substr(unknown.size(), err.size() - unknown.size() - 1)});
  if (tail("connexion HTTP impossible", rest))
    return rest.empty() ? Msg("connexion HTTP impossible") : Msg("connexion HTTP impossible : {0}", {rest});
  if (tail("pas de réponse HTTP", rest))
    return rest.empty() ? Msg("pas de réponse HTTP") : Msg("pas de réponse HTTP : {0}", {rest});
  if (tail("poignée de main WebSocket refusée", rest))
    return rest.empty() ? Msg("poignée de main WebSocket refusée")
                        : Msg("poignée de main WebSocket refusée : {0}", {rest});
  return err;
}

void SetMessageLanguage(LanguageCodeFn f) { g_lang.store(f); }

}  // namespace hb::io
