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

#include "io/N2kFramer.h"

namespace hb::io {

namespace {
constexpr char kDle = 0x10, kStx = 0x02, kEtx = 0x03;
}

void N2kFramer::cut(const Sink& out) {
  if (in_ && !cur_.empty()) {
    ++cut_;
    out(cur_.data(), cur_.size());
  }
  cur_.clear();
  in_ = false;
  dle_ = false;
}

void N2kFramer::pushLine(char c, const Sink& out) {
  if (!in_) {
    if (c == '\r' || c == '\n') {
      ++discarded_;
      return;
    }
    in_ = true;
  }
  cur_.push_back(c);
  if (c == '\n') {
    out(cur_.data(), cur_.size());
    cur_.clear();
    in_ = false;
  } else if (cur_.size() >= kMaxMessage) {
    cut(out);
  }
}

void N2kFramer::pushBst(char c, const Sink& out) {
  if (!in_) {
    if (dle_) {
      dle_ = false;
      if (c == kStx) {
        cur_.assign({kDle, kStx});
        in_ = true;
        return;
      }
      ++discarded_;  // le DLE écarté
    }
    if (c == kDle) dle_ = true;
    else ++discarded_;
    return;
  }
  cur_.push_back(c);
  if (dle_) {
    dle_ = false;
    if (c == kEtx) {
      out(cur_.data(), cur_.size());
      cur_.clear();
      in_ = false;
      return;
    }
    if (c == kStx) {  // nouvelle trame avant la fin de la précédente
      cur_.resize(cur_.size() - 2);
      cut(out);
      cur_.assign({kDle, kStx});
      in_ = true;
      return;
    }
    if (c != kDle) {  // DLE seul : trame abîmée
      cut(out);
      return;
    }
  } else if (c == kDle) {
    dle_ = true;
  }
  if (cur_.size() >= kMaxMessage) cut(out);
}

void N2kFramer::push(const char* data, size_t size, const Sink& out) {
  for (size_t i = 0; i < size; ++i) {
    if (bst_) pushBst(data[i], out);
    else pushLine(data[i], out);
  }
}

void N2kFramer::flush(const Sink& out) {
  if (!in_ && dle_) ++discarded_;
  cut(out);
}

void N2kFramer::reset() {
  cur_.clear();
  in_ = dle_ = false;
  discarded_ = cut_ = 0;
}

}  // namespace hb::io
