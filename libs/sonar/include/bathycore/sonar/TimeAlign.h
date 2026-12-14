// OpenBathy - libs/sonar : recalage de l'heure d'un journal sonar sur la navigation GNSS (T14c)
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

// Recalage temporel journal ↔ navigation (conception HydroBridge § 7.5, tâche T14c, A-VALIDER Q46 g) : décalage et
// dérive entre l'heure d'un journal d'écran (.sl2, .sl3) et l'heure GNSS de la navigation enregistrée par HydroBridge.
//   heure GNSS = heure du journal + décalage + dérive × (heure du journal − origine)
// Méthodes, dans l'ordre :
//  1. heure du journal (date de la 1re trame + heure relative, SonarLog::UtcUs) : point de départ ; la recherche se
//     fait à ± `searchS` autour d'elle ;
//  2. corrélation des profondeurs du journal avec celles d'un sondeur du brut (l'écran envoie sa profondeur sur le
//     NMEA : même transducteur) ; l'écart constant entre les deux références verticales est retiré ;
//  3. à défaut, corrélation des positions du journal (GPS de l'écran) avec la navigation de HydroBridge (route).
// Estimation : recherche grossière (pas de 0,5 s puis 0,05 s) sur une moyenne tronquée des écarts, puis, par
// fenêtres de `windowS` du journal, moindres carrés (Gauss-Newton sur la pente de la profondeur ou la vitesse, lissées
// sur ± 1 s) ; écart-type de chaque fenêtre = écart-type des résidus / √(Σ pente²) ; droite pondérée décalage =
// a + b × t sur les fenêtres (b : dérive), gardée si b dépasse 3 écarts-types, sinon décalage constant (dérive non
// mesurée : celle d'une horloge d'écran est sans effet sur un journal court) ; fenêtres en désaccord (> 5
// écarts-types, au plus 20 %) écartées ; variances multipliées par χ² / ddl s'il dépasse 1. Qualité : incertitude à 95 % de l'heure recalée aux deux bouts du journal
// (`u95S`) et écart quadratique des fenêtres à la droite (`scatterS`). Une méthode est retenue si `u95S` ≤ `maxU95S`
// et `scatterS` ≤ `maxScatterS` (à partir de 3 fenêtres : un autre transducteur donne des fenêtres qui changent de
// signe d'une ligne à l'autre).
// Sinon : heure du journal gardée si les positions du journal sont à moins de `logTimeCheckM` (médiane) de la
// navigation à cette heure (navire presque immobile : l'heure importe peu) ; sinon repli sur la navigation du
// journal, avec avertissement. `forced` impose le décalage (option --decalage de HydroBridge), dérive nulle.
// Sans wxWidgets ; messages en français traduits par util::Tr.
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace bathycore::sonar {

class SonarLog;

// Ping du journal retenu pour le recalage (une seule voie)
struct LogPing {
  int64_t tUs = 0;  // heure du journal (µs UTC, SonarLog::UtcUs) ; date inconnue : heure relative (µs)
  double depthM = std::numeric_limits<double>::quiet_NaN();  // sous le transducteur ; NaN : fond non trouvé
  bool hasPosition = false;
  double lat = 0, lon = 0;  // GPS de l'écran (degrés WGS84 ; Mercator Lowrance arrondi au mètre)
  bool sensor = false;      // T19g : position du capteur (XTF, JSF sans position du navire ; A-VALIDER Q63 b)
};

struct LogPings {
  std::vector<LogPing> pings;  // dans l'ordre du journal
  uint16_t channel = 0;        // voie du journal retenue
  bool dateKnown = false;      // date de la 1re trame connue (sinon heures relatives)
  size_t sensorPings = 0;      // T19g : pings dont la position est celle du capteur (à comparer à la navigation
                               // portée au transducteur par le bras de levier ; A-VALIDER Q63 b)
};

// Pings d'une voie d'un journal indexé (SonarLog::BuildIndex fait) : primaire, sinon DownScan, sinon secondaire,
// sinon la première voie présente. Position : celle du navire quand la trame l'a (XTF), sinon celle de la trame
// (capteur pour XTF et JSF : `sensor`). false si le journal n'a aucune trame.
bool ReadLogPings(const SonarLog& log, LogPings& out);

// Navigation de référence (HydroBridge : point de référence, heure GNSS), dans l'ordre du temps
struct RefNavPoint {
  int64_t tUs = 0;
  double lat = 0, lon = 0;
};
// Profondeurs de référence d'un sondeur du brut (heure GNSS de la mesure), dans l'ordre du temps ; référence
// verticale quelconque (l'écart constant avec le journal est retiré)
struct RefDepthPoint {
  int64_t tUs = 0;
  double depthM = 0;
};
struct RefDepthSeries {
  std::string name;  // sondeur (« n2k/2 »)
  std::vector<RefDepthPoint> points;
};

enum class AlignMethod { kNone, kDepth, kTrack, kLogTime, kForced, kLogNav };
// Nom stable (recette « sonar ») : none, depth, track, log_time, forced, log_nav
const char* AlignMethodKey(AlignMethod m);

// Raison pour laquelle une méthode n'est pas retenue
enum class AlignIssue { kNone, kNoData, kNoOverlap, kNoSignal, kInconsistent, kUncertain };
const char* AlignIssueKey(AlignIssue i);  // none, no_data, no_overlap, no_signal, inconsistent, uncertain
std::string AlignIssueText(AlignIssue i);  // traduit

struct TimeAlignOptions {
  bool forced = false;        // décalage imposé (dérive nulle)
  double forcedOffsetS = 0;
  double searchS = 600;       // recherche à ± autour de l'heure du journal (s)
  double windowS = 30;        // fenêtres du journal (s)
  double maxU95S = 0.2;       // incertitude à 95 % au-delà : méthode non retenue (A-VALIDER Q47)
  double maxScatterS = 0.1;   // écart des fenêtres à la droite au-delà : méthode non retenue (A-VALIDER Q47)
  double logTimeCheckM = 10;  // heure du journal gardée si positions à moins de (médiane, m)
  int minWindowPings = 20;    // pings utiles d'une fenêtre, au moins
  double maxGapS = 2;         // référence interpolée entre deux points espacés d'au plus (s)
  // T19g (A-VALIDER Q63 b), renseigné par l'appelant pour la recette : référence portée au transducteur par ce bras
  // de levier (LeverTrack) avant le recalage d'un journal qui donne la position du capteur
  bool sensorLever = false;
  double sensorLeverM[3] = {0, 0, 0};
};

// Un essai : une méthode sur une source
struct AlignTrial {
  AlignMethod method = AlignMethod::kNone;
  std::string source;  // sondeur (profondeurs) ; vide pour la route
  bool accepted = false;
  AlignIssue issue = AlignIssue::kNone;
  double offsetS = 0;   // au milieu du journal
  double driftPpm = 0;
  double u95S = -1;     // -1 : inconnue
  double scatterS = 0;
  int windows = 0, pings = 0;
};

// Remarques (avertissements de la sortie, du résultat et de la recette)
enum class AlignNoteCode {
  kFallback,          // navigation du journal (value : sans objet ; issue : raison)
  kLogTimeUnchecked,  // heure du journal gardée sans mesure fine (value : écart médian des positions, m)
  kForcedDiffers,     // décalage imposé loin du mesuré (value : écart, s)
  kDepthTrackDiffer,  // profondeurs et route en désaccord (value : écart, s)
  kDateUnknown,       // date du journal inconnue
  kSensorNoLever,     // T19g : positions du capteur, bras de levier inconnu (recalage par la route décalé)
};
struct AlignNote {
  AlignNoteCode code = AlignNoteCode::kFallback;
  double value = 0;
  AlignIssue issue = AlignIssue::kNone;
};
// fallback, log_time_unchecked, forced_differs, depth_track_differ, date_unknown, sensor_no_lever
const char* AlignNoteKey(AlignNoteCode c);
std::string AlignNoteText(const AlignNote& n);  // traduit

struct TimeAlignResult {
  AlignMethod method = AlignMethod::kLogNav;
  std::string source;         // sondeur des profondeurs retenues
  bool hbNavigation = false;  // faux : navigation du journal (repli)
  int64_t refUs = 0;          // origine de la dérive : heure du journal du premier ping
  double offsetS = 0;         // à l'origine
  double driftPpm = 0;
  bool driftKnown = false;    // dérive mesurée (plus de 3 écarts-types) ; sinon dérive nulle
  double u95S = -1;           // incertitude à 95 % (s) ; -1 : inconnue
  double scatterS = 0;
  int windows = 0, pings = 0;
  std::vector<AlignTrial> trials;
  std::vector<AlignNote> notes;

  // Heure GNSS (µs) d'une heure du journal (µs)
  int64_t GnssUs(int64_t logUs) const;
  // Décalage (s) à une heure du journal
  double OffsetAt(int64_t logUs) const;
};

TimeAlignResult AlignLogTime(const LogPings& log, const std::vector<RefNavPoint>& nav,
                             const std::vector<RefDepthSeries>& depths,
                             const TimeAlignOptions& o = TimeAlignOptions());

}  // namespace bathycore::sonar
