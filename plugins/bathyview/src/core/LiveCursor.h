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

// Partie sans fenêtre du curseur partagé (contrat C2 v0.20, A-VALIDER Q53) : rayon de la demande « ping le plus
// proche », étiquette du marqueur, texte du bandeau d'une demande sans réponse utile. Le dessin (marqueur, bandeau)
// et le client du direct sont dans BathyView_pi / BathyRenderer. Essais : tests/bathyview/test_core.cpp.
#pragma once

#include <cstdint>
#include <string>

namespace pd {

// Ce que la carte montre d'un curseur reçu (champs du message `cursor`)
struct LiveCursorInfo {
  int64_t tGnssUs = -1;  // heure GNSS recalée (µs UTC) ; -1 : sans recalage
  int64_t tLogUs = 0;    // heure du journal (µs)
  double depthM = 0;     // profondeur de l'écran ; NaN : inconnue (latéral, fond non trouvé)
  std::string positionSource;  // hydrobridge | log | log_pending | pending | none
  bool simulated = false;
};

constexpr double kCursorPixels = 24;       // rayon de la demande en pixels de la carte
constexpr double kCursorRadiusMinM = 2;    // bornes du rayon (m)
constexpr double kCursorRadiusMaxM = 2000;

// Rayon de la demande : `px` pixels à l'échelle de la carte (`pixelsPerMeter`), borné à [2 m, 2 000 m] ; échelle
// inconnue (≤ 0 ou non finie) : 50 m
double CursorSearchRadiusM(double pixelsPerMeter, double px = kCursorPixels);

// Étiquette du marqueur (UTF-8, langue de l'interface) : « Échogramme 10:02:15 UTC · 12,4 m », heure du journal
// sans recalage, « position du journal » si la navigation de HydroBridge n'a pas servi, « SIMULATION » si simulé
std::string CursorLabel(const LiveCursorInfo& c);

// Bandeau d'une demande sans curseur (UTF-8, langue de l'interface) : `code` et `reason` de l'erreur reçue (ou
// « lost » : connexion perdue, « offline » : HydroBridge non connecté), rayon demandé (m) ; vide si `code` est vide
std::string CursorErrorText(const std::string& code, const std::string& reason, double radiusM);

// « Contact ici dans HydroBridge… » (T19k, A-VALIDER Q72 a, b) : bandeau après la réponse de HydroBridge ; code vide et
// `pages` > 0 : à compléter dans la page ouverte ; code vide et `pages` = 0 : navigateur ouvert
std::string MapContactText(const std::string& code, int pages);
// Adresse de la page de HydroBridge ouverte sur la demande `id` ; hôte IPv6 entre crochets
std::string MapContactUrl(const std::string& host, int port, const std::string& id);

}  // namespace pd
