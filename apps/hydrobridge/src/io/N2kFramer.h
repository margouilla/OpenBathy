// OpenBathy - HydroBridge : découpage d'un flux de passerelle NMEA 2000 en messages de transport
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

// Découpage d'un flux d'octets (série, TCP, datagrammes UDP) d'une passerelle NMEA 2000 en messages du brut (note
// fichiers § 2.2 : niveau transport, rien n'est réassemblé ici ; consigne T09) ; mêmes règles que NmeaFramer :
//  - lignes (YD RAW, Actisense ASCII) : une ligne finit au « \n » compris ; les « \r » / « \n » entre deux lignes
//    sont écartés et comptés ; une ligne interrompue (fin de datagramme, transport fermé) ou trop longue est gardée
//    telle quelle et comptée comme coupée ;
//  - trames BST (NGT-1) : de DLE STX à DLE ETX compris, octets doublés gardés tels quels ; une trame interrompue
//    (nouveau DLE STX, DLE suivi d'un autre octet, fin du transport) ou trop longue est gardée telle quelle et
//    comptée comme coupée ; les octets hors trame sont écartés et comptés.
// Une ligne ou une trame coupée entre deux lectures est recollée.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace hb::io {

class N2kFramer {
 public:
  static constexpr size_t kMaxMessage = 1024;
  using Sink = std::function<void(const char* data, size_t size)>;

  explicit N2kFramer(bool binary) : bst_(binary) {}
  void push(const char* data, size_t size, const Sink& out);
  void flush(const Sink& out);
  void reset();

  uint64_t discardedBytes() const { return discarded_; }
  uint64_t cutMessages() const { return cut_; }

 private:
  void cut(const Sink& out);
  void pushLine(char c, const Sink& out);
  void pushBst(char c, const Sink& out);

  const bool bst_;
  std::string cur_;
  bool in_ = false;   // dans une ligne ou une trame
  bool dle_ = false;  // BST : DLE lu, octet suivant attendu
  uint64_t discarded_ = 0, cut_ = 0;
};

}  // namespace hb::io
