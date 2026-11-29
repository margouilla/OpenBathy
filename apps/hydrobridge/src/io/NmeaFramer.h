// OpenBathy - HydroBridge : découpage d'un flux NMEA 0183 en messages de transport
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

// Découpage d'un flux d'octets (série, TCP, datagrammes UDP) en messages `nmea0183` du brut (note fichiers § 2.2,
// règles précisées au § 2.7) :
//  - un message commence à « $ » ou « ! » et finit au « \n » compris ; ses octets sont gardés tels quels (« \r »
//    compris s'il est là, somme de contrôle fausse comprise) ;
//  - une phrase interrompue (nouveau « $ » / « ! » avant le « \n », fin d'un datagramme, transport fermé) ou trop
//    longue (kMaxSentence octets) est gardée telle quelle et comptée comme coupée ; ce qui suit une phrase trop
//    longue est écarté jusqu'au début suivant ;
//  - les octets hors phrase (entre deux phrases, avant la première) sont écartés et comptés.
// Une phrase coupée entre deux lectures est recollée.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace hb::io {

class NmeaFramer {
 public:
  static constexpr size_t kMaxSentence = 1024;
  using Sink = std::function<void(const char* data, size_t size)>;

  // Octets reçus ; `out` est appelé pour chaque message complet
  void push(const char* data, size_t size, const Sink& out);
  // Fin d'un datagramme ou transport fermé : la phrase en cours est rendue telle quelle (coupée)
  void flush(const Sink& out);
  void reset();

  uint64_t discardedBytes() const { return discarded_; }  // octets hors phrase
  uint64_t cutSentences() const { return cut_; }          // phrases interrompues ou trop longues

 private:
  std::string cur_;
  bool in_ = false;    // dans une phrase
  uint64_t discarded_ = 0, cut_ = 0;
};

}  // namespace hb::io
