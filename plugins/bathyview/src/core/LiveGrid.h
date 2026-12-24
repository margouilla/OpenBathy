// OpenBathy - BathyView : mise en grille du direct de HydroBridge (consigne T07a, A-VALIDER Q29)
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

// Source « Direct » d'une session de HydroBridge : les sondes réduites sont moyennées par case (pixel du niveau
// natif de la source, le plus proche du pas choisi), sans interpolation. L'accumulateur garde la somme et le
// nombre de sondes de chaque case : une mise en grille par lots donne exactement la mise en grille en une fois.
// Les cases changées depuis le dernier passage sont rendues avec leur moyenne, puis écrites dans la base par
// BathyDb::updateLiveSource (tuiles touchées, pyramide et fusion de ces seules tuiles).
// Marée : hauteurs calculées à chaque minute ronde, interpolées linéairement à l'heure de chaque sonde.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pd {

struct DbSource;

constexpr const char* kLiveGroup = "Direct";        // classe des sources du direct
constexpr const char* kLivePathPrefix = "hydrobridge:";  // chemin : « hydrobridge:<session> »

// Niveau des tuiles dont le pixel est le plus proche du pas (m) à la latitude donnée
int LiveGridLevel(double stepM, double lat);

// Case de la grille : pixel (x, y) du niveau natif, profondeur moyenne (m, à la référence d'origine de la source)
struct LivePixel {
  int64_t x = 0, y = 0;
  float z = 0;
  uint32_t n = 0;  // sondes de la case
};

class LiveGrid {
 public:
  explicit LiveGrid(int level = 0) : level_(level) {}
  int level() const { return level_; }
  // profondeur réduite d'une sonde (m, positive vers le bas)
  void add(double lon, double lat, double z);
  // cases changées depuis le dernier appel (triées par y puis x), avec leur moyenne
  std::vector<LivePixel> take();
  // cases rendues par take() et non écrites (échec) : de nouveau à écrire
  void restore(const std::vector<LivePixel>& px);
  std::vector<LivePixel> all() const;  // toutes les cases (triées)
  size_t cells() const { return acc_.size(); }
  uint64_t soundings() const { return soundings_; }

 private:
  struct Acc {
    double sum = 0;
    uint32_t n = 0;
  };
  static uint64_t Key(int64_t x, int64_t y) { return (static_cast<uint64_t>(y) << 32) | static_cast<uint32_t>(x); }
  LivePixel pixelOf(uint64_t k, const Acc& a) const;
  int level_ = 0;
  uint64_t soundings_ = 0;
  std::unordered_map<uint64_t, Acc> acc_;
  std::unordered_set<uint64_t> dirty_;
};

// Hauteurs de marée par minute ronde (m au-dessus du zéro des cartes) ; NaN : inconnue
class LiveTideSteps {
 public:
  static int64_t MinuteOf(int64_t tUs);  // minute ronde à l'heure ou avant (secondes UTC / 60)
  void set(int64_t minute, double h) { h_[minute] = h; }
  bool has(int64_t minute) const { return h_.count(minute) != 0; }
  // hauteur à l'heure t (µs UTC), interpolée entre les deux minutes qui l'encadrent ; false si l'une manque
  bool at(int64_t tUs, double& h) const;
  void forgetBefore(int64_t minute);  // minutes antérieures oubliées (mémoire bornée)
  size_t size() const { return h_.size(); }

 private:
  std::map<int64_t, double> h_;
};

// Temps écoulé (ms) entre deux instants de l'horloge locale (ms depuis 1970, wxGetLocalTimeMillis), sur 64 bits :
// l'horloge ne tient pas dans un long de 32 bits (Windows), et un écart compté depuis l'instant 0 (« jamais essayé »)
// y changerait de signe tous les 24,9 jours (direct jamais rangé, 2026-12-18). Seule façon de compter un délai dans
// BathyView (essai bathyview_time_diffs).
inline int64_t ElapsedMs(int64_t nowMs, int64_t sinceMs) { return nowMs - sinceMs; }

// Source du direct (chemin « hydrobridge:<session> ») ; session : identifiant de la session
bool IsLiveSource(const DbSource& d, std::string* session = nullptr);
// Source simulée (sources du direct d'une session simulée : réglage « simulated=1 »)
bool IsSimulatedSource(const DbSource& d);
// Couches « Nature du fond » en direct de `session` que HydroBridge ne sert plus (T19i : un nouveau classement remplace
// le précédent). `listed` : produits « classes » annoncés dans l'état de la session ; vide : rien à retirer (état pas
// encore complet, HydroBridge relancé). Les sources converties (session finie) sont gardées.
std::vector<int64_t> StaleClassSources(const std::vector<DbSource>& sources, const std::string& session,
                                       const std::vector<std::string>& listed);
// Nom de la source : « Direct AAAA-MM-JJ hh:mm » (heure UTC du début), « … SIMULATION », « … (sans marée) »
std::string LiveSourceName(int64_t startUs, bool simulated, bool noTide);
std::string LiveSourceDate(int64_t startUs);  // jour UTC du début : AAAA-MM-JJ
// Même nom avec un autre préfixe (« HydroBridge … » : source tirée d'une session, Q32 e)
std::string SessionSourceName(const std::string& prefix, int64_t startUs, bool simulated, bool noTide);

}  // namespace pd
