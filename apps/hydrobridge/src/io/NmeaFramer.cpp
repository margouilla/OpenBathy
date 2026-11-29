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

#include "io/NmeaFramer.h"

namespace hb::io {

void NmeaFramer::push(const char* data, size_t size, const Sink& out) {
  for (size_t i = 0; i < size; ++i) {
    const char c = data[i];
    if (c == '$' || c == '!') {
      if (in_) {  // phrase interrompue par le début de la suivante
        ++cut_;
        out(cur_.data(), cur_.size());
      }
      cur_.assign(1, c);
      in_ = true;
      continue;
    }
    if (!in_) {
      ++discarded_;
      continue;
    }
    cur_.push_back(c);
    if (c == '\n') {
      out(cur_.data(), cur_.size());
      cur_.clear();
      in_ = false;
    } else if (cur_.size() >= kMaxSentence) {
      ++cut_;
      out(cur_.data(), cur_.size());
      cur_.clear();
      in_ = false;
    }
  }
}

void NmeaFramer::flush(const Sink& out) {
  if (in_ && !cur_.empty()) {
    ++cut_;
    out(cur_.data(), cur_.size());
  }
  cur_.clear();
  in_ = false;
}

void NmeaFramer::reset() {
  cur_.clear();
  in_ = false;
  discarded_ = cut_ = 0;
}

}  // namespace hb::io
