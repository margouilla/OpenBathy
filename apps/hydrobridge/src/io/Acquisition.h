// OpenBathy - HydroBridge : acquisition directe (session brute + connexions)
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

// Acquisition directe (conception § 4.3, consigne T04) : ouvre la session RawRecorder, déclare un canal
// /raw/<connexion> (`nmea0183` ou `n2k-…` selon le format, `via = direct`) par connexion, démarre un fil par connexion, et arrête tout dans
// l'ordre (connexions d'abord, puis renvoi, puis session). Chaque phrase NMEA 0183 reçue est aussi offerte au renvoi
// vers OpenCPN (NavForwarder, consigne T04b), avant le `sink` de l'appelant ; les connexions NMEA 2000 ne sont pas
// renvoyées (A-VALIDER Q36 d). Les connexions sont décrites par l'appelant ; la configuration par
// fichier et par la page web viendra avec le service (T05).
#pragma once

#include "io/Connection.h"
#include "io/NavForwarder.h"
#include "io/RawRecorder.h"

#include <memory>
#include <string>
#include <vector>

namespace hb::io {

class Acquisition {
 public:
  Acquisition() = default;
  ~Acquisition();
  Acquisition(const Acquisition&) = delete;
  Acquisition& operator=(const Acquisition&) = delete;

  // Vérifie toutes les connexions et le renvoi (boucles comprises), ouvre la session, démarre les fils ; false et
  // error() sinon (rien ne tourne). `sink` (facultatif) reçoit chaque phrase après son écriture dans le brut ; son
  // argument `conn` est l'indice de la connexion dans `connections`. `forward` nul : pas de renvoi.
  bool start(const RawSessionOptions& session, const std::vector<ConnectionConfig>& connections,
             SentenceSink sink = SentenceSink(), const ForwardConfig* forward = nullptr);
  // Arrête les connexions puis ferme la session (voir RawRecorder::close)
  bool stop(std::vector<RawFileInfo>* files = nullptr);
  bool running() const { return rec_.isOpen(); }

  // État des connexions (aussi après stop : compteurs finaux)
  std::vector<ConnectionStatus> status() const;
  // État du renvoi vers OpenCPN (aussi après stop : compteurs finaux)
  ForwardStatus forwardStatus() const { return fwd_.status(); }
  // Signal K : nouveau jeton d'accès de la connexion `name` (A-VALIDER Q45 c) ; sans effet si elle n'existe pas
  void setToken(const std::string& name, const std::string& token);
  // Enregistreur de la session (événements de l'opérateur : lignes, notes…)
  RawRecorder& recorder() { return rec_; }
  std::string error() const;

 private:
  RawRecorder rec_;
  std::vector<std::unique_ptr<Connection>> conns_;
  std::vector<std::string> names_;  // nom de chaque connexion de conns_
  NavForwarder fwd_;
  std::string err_;
};

}  // namespace hb::io
