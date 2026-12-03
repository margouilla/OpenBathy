// OpenBathy - HydroBridge : modèle d'horloge (heure GNSS des mesures, recette « direct » 0.4)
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

// Consigne T10 (A-VALIDER Q37 a, d) : heure GNSS en fonction de l'heure de réception (heure de la recette :
// monotone en direct, heure de réception enregistrée en rejeu). Repères : heure GNSS lue dans ZDA, RMC (statut A),
// PGN 126992 et 129029 (mêmes fonctions que les repères /hb/clock du brut), latence de la connexion ajoutée par
// l'appelant. Écart d = réception − heure GNSS :
//  - une source : la première vue (connexion × émetteur NMEA 0183 ou adresse NMEA 2000), remplacée si elle se tait
//    (`silenceNs`) ; ses repères seuls comptent ;
//  - enveloppe basse : une latence ne fait que retarder la réception, l'écart estimé est le plus petit des repères
//    reçus dans la fenêtre glissante qui finit au dernier repère (`windowNs`) ; repères passés seulement (causal) ;
//  - repère à plus de `toleranceNs` de l'estimation : écarté ; `confirmMarks` repères concordants de suite
//    (à `toleranceNs` près) ouvrent un nouveau segment (saut de l'horloge GNSS, noté) ;
//  - source remplacée : nouveau segment tout de suite (noté comme un saut si l'écart change de plus de la
//    tolérance) ;
//  - entiers en ns : même résultat en direct et en rejeu (les heures de réception diffèrent d'une constante).
// Pas de verrou : la recette appelle sous le sien.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace hb::process {

struct ClockOptions {
  int64_t windowNs = 30LL * 1000000000LL;  // fenêtre de l'enveloppe basse
  int64_t toleranceNs = 500000000LL;       // repère hors du modèle au-delà
  int confirmMarks = 3;                    // repères concordants pour un nouveau segment
  int64_t silenceNs = 3000000000LL;        // source muette : une autre est prise
};

struct ClockJump {
  int64_t recv = 0;          // réception du repère qui l'a décidé
  int64_t gnssNs = 0;        // heure GNSS (nouveau segment) de ce repère
  int64_t stepNs = 0;        // saut de l'heure GNSS par rapport à la réception (+ : l'heure GNSS avance)
  bool sourceChanged = false;
};

class ClockModel {
 public:
  explicit ClockModel(const ClockOptions& o = ClockOptions());

  // Repère : heure GNSS `gnssNs` (latence de la connexion déjà ajoutée) d'un message de `source` × `device`
  // (`sentence` : « GPZDA », « PGN 126992 »…) reçu à `recv`. Faux s'il ne sert pas (autre source, hors modèle).
  bool mark(int source, const std::string& device, const std::string& sentence, int64_t recv, int64_t gnssNs);

  // Écart d (réception − heure GNSS) connu à `asOf` : segment ouvert à asOf, repères reçus jusqu'à asOf compris.
  // false : aucun segment à cet instant.
  bool offsetAt(int64_t asOf, int64_t& d) const;
  // Premier segment de la session : début et écart à ce début ; false s'il n'y en a pas
  bool first(int64_t& start, int64_t& d) const;

  bool known() const { return !seg_.empty(); }
  int source() const { return source_; }
  const std::string& device() const { return device_; }
  const std::string& sentence() const { return sentence_; }
  int64_t lastRecv() const { return lastRecv_; }  // dernier repère de la source
  uint64_t marks() const { return marks_; }        // repères pris
  uint64_t rejected() const { return rejected_; }  // repères de la source écartés
  const std::vector<ClockJump>& jumps() const { return jumps_; }

 private:
  struct Mark {
    int64_t recv = 0, d = 0;
  };
  struct Segment {
    int64_t start = 0;
    std::deque<Mark> marks;
  };
  static bool estimate(const Segment& s, int64_t asOf, int64_t windowNs, int64_t& d);
  void openSegment(int64_t start, std::deque<Mark> marks, int64_t gnssNs, bool sourceChanged);

  const ClockOptions o_;
  std::vector<Segment> seg_;
  std::vector<Mark> cand_;  // repères hors modèle concordants, en attente
  int source_ = -1;
  std::string device_, sentence_;
  int64_t lastRecv_ = 0;
  uint64_t marks_ = 0, rejected_ = 0;
  std::vector<ClockJump> jumps_;
};

}  // namespace hb::process
