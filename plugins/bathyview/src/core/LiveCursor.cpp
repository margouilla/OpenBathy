// OpenBathy - BathyView : curseur de l'échogramme de HydroBridge sur la carte (tâche T16)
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

#include "core/LiveCursor.h"

#include "core/Lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pd {

namespace {

// Nombre à `digits` décimales, virgule sauf en anglais
std::string Num(double v, int digits) {
  char b[64];
  std::snprintf(b, sizeof b, "%.*f", digits, v);
  std::string s = b;
  if (!IsEnglish() && Language() != kOther) std::replace(s.begin(), s.end(), '.', ',');
  return s;
}

// hh:mm:ss d'une heure en µs (jour UTC)
std::string Clock(int64_t us) {
  const int64_t day = 86400LL * 1000000LL;
  int64_t r = us % day;
  if (r < 0) r += day;
  const int64_t s = r / 1000000;
  char b[16];
  std::snprintf(b, sizeof b, "%02d:%02d:%02d", static_cast<int>(s / 3600), static_cast<int>(s / 60 % 60),
                static_cast<int>(s % 60));
  return b;
}

std::string Fmt(const char* tpl, const std::string& a) {
  const std::string t = tr(tpl);
  const size_t p = t.find("%s");
  return p == std::string::npos ? t : t.substr(0, p) + a + t.substr(p + 2);
}

}  // namespace

double CursorSearchRadiusM(double pixelsPerMeter, double px) {
  if (!(pixelsPerMeter > 0) || !std::isfinite(pixelsPerMeter)) return 50;
  return std::max(kCursorRadiusMinM, std::min(kCursorRadiusMaxM, px / pixelsPerMeter));
}

std::string CursorLabel(const LiveCursorInfo& c) {
  std::string s = tr("Échogramme");
  s += " ";
  if (c.tGnssUs >= 0)
    s += Clock(c.tGnssUs) + " UTC";
  else
    s += Fmt("%s (heure du journal)", Clock(c.tLogUs));
  if (std::isfinite(c.depthM)) s += " · " + Num(c.depthM, 1) + " m";
  if (c.positionSource == "log" || c.positionSource == "log_pending") s += std::string(" · ") + tr("position du journal");
  if (c.simulated) s += " · SIMULATION";
  return s;
}

std::string CursorErrorText(const std::string& code, const std::string& reason, double radiusM) {
  if (code.empty()) return std::string();
  if (code == "not_found" && reason == "no_logs") return tr("Échogramme : aucun journal relu par HydroBridge");
  if (code == "not_found") return Fmt("Échogramme : aucun ping à moins de %s m", Num(radiusM, 0));
  if (code == "refused") return tr("Échogramme : HydroBridge trop ancien pour cette demande");
  if (code == "lost" || code == "offline") return tr("Échogramme : HydroBridge non connecté");
  return Fmt("Échogramme : demande refusée (%s)", code);
}

std::string MapContactText(const std::string& code, int pages) {
  if (code.empty())
    return pages > 0 ? tr("Contact : à compléter dans la page de HydroBridge")
                     : tr("Contact : page de HydroBridge ouverte dans le navigateur");
  if (code == "not_found") return tr("Aucun sonar latéral à cet endroit");
  if (code == "pending") return tr("Contact : HydroBridge lit encore la navigation, réessayer dans un instant");
  if (code == "refused" || code == "invalid") return tr("Contact : HydroBridge trop ancien pour cette demande");
  if (code == "lost" || code == "offline") return tr("Contact : HydroBridge non connecté");
  return Fmt("Contact : demande refusée (%s)", code);
}

std::string MapContactUrl(const std::string& host, int port, const std::string& id) {
  const bool v6 = host.find(':') != std::string::npos && host[0] != '[';
  return "http://" + (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port) + "/#contact=" + id;
}

}  // namespace pd
