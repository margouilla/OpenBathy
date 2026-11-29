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
// /raw/<connexion> (`nmea0183`, `via = direct`) par connexion, démarre un fil par connexion, et arrête tout dans
// l'ordre (connexions d'abord, puis session). Les connexions sont décrites par l'appelant ; la configuration par
// fichier et par la page web viendra avec le service (T05).
#pragma once

#include "io/Connection.h"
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

  // Vérifie toutes les connexions, ouvre la session, démarre les fils ; false et error() sinon (rien ne tourne).
  // `sink` (facultatif) reçoit chaque phrase après son écriture dans le brut ; son argument `conn` est l'indice de
  // la connexion dans `connections`.
  bool start(const RawSessionOptions& session, const std::vector<ConnectionConfig>& connections,
             SentenceSink sink = SentenceSink());
  // Arrête les connexions puis ferme la session (voir RawRecorder::close)
  bool stop(std::vector<RawFileInfo>* files = nullptr);
  bool running() const { return rec_.isOpen(); }

  // État des connexions (aussi après stop : compteurs finaux)
  std::vector<ConnectionStatus> status() const;
  // Enregistreur de la session (événements de l'opérateur : lignes, notes…)
  RawRecorder& recorder() { return rec_; }
  std::string error() const;

 private:
  RawRecorder rec_;
  std::vector<std::unique_ptr<Connection>> conns_;
  std::string err_;
};

}  // namespace hb::io
