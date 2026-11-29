// OpenBathy - libs/util : écriture JSON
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

#include "bathycore/util/JsonWriter.h"

#include "bathycore/util/Number.h"

#include <cmath>
#include <cstdio>

namespace bathycore::util {

std::string JsonWriter::Quote(const std::string& s) {
  std::string o;
  o.reserve(s.size() + 2);
  o += '"';
  for (const char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      case '\b': o += "\\b"; break;
      case '\f': o += "\\f"; break;
      default: {
        const unsigned u = static_cast<unsigned char>(c);
        if (u < 0x20) {
          char b[8];
          std::snprintf(b, sizeof b, "\\u%04x", u);
          o += b;
        } else {
          o += c;
        }
      }
    }
  }
  o += '"';
  return o;
}

void JsonWriter::beforeValue() {
  if (stack_.empty()) {
    if (!out_.empty()) bad_ = true;  // une seule valeur au premier niveau
    return;
  }
  Level& l = stack_.back();
  if (l.object) {
    if (!l.keyDone) bad_ = true;  // valeur sans clé
    l.keyDone = false;
  } else {
    if (!l.first) out_ += ',';
    l.first = false;
  }
}

JsonWriter& JsonWriter::key(const std::string& k) {
  if (stack_.empty() || !stack_.back().object || stack_.back().keyDone) {
    bad_ = true;
    return *this;
  }
  Level& l = stack_.back();
  if (!l.first) out_ += ',';
  l.first = false;
  l.keyDone = true;
  out_ += Quote(k);
  out_ += ':';
  return *this;
}

JsonWriter& JsonWriter::beginObject() {
  beforeValue();
  out_ += '{';
  stack_.push_back({true, true, false});
  return *this;
}

JsonWriter& JsonWriter::endObject() {
  if (stack_.empty() || !stack_.back().object || stack_.back().keyDone) {
    bad_ = true;
    return *this;
  }
  stack_.pop_back();
  out_ += '}';
  return *this;
}

JsonWriter& JsonWriter::beginArray() {
  beforeValue();
  out_ += '[';
  stack_.push_back({false, true, false});
  return *this;
}

JsonWriter& JsonWriter::endArray() {
  if (stack_.empty() || stack_.back().object) {
    bad_ = true;
    return *this;
  }
  stack_.pop_back();
  out_ += ']';
  return *this;
}

JsonWriter& JsonWriter::value(const std::string& s) {
  beforeValue();
  out_ += Quote(s);
  return *this;
}

JsonWriter& JsonWriter::value(int64_t v) {
  beforeValue();
  out_ += std::to_string(v);
  return *this;
}

JsonWriter& JsonWriter::value(uint64_t v) {
  beforeValue();
  out_ += std::to_string(v);
  return *this;
}

JsonWriter& JsonWriter::value(bool b) {
  beforeValue();
  out_ += b ? "true" : "false";
  return *this;
}

JsonWriter& JsonWriter::null() {
  beforeValue();
  out_ += "null";
  return *this;
}

JsonWriter& JsonWriter::value(double v) {
  if (!std::isfinite(v)) return null();
  beforeValue();
  char b[40];
  for (int prec = 15; prec <= 17; ++prec) {
    std::snprintf(b, sizeof b, "%.*g", prec, v);
    // la locale peut donner une virgule décimale : c'est le seul séparateur possible dans %g
    for (char* p = b; *p; ++p)
      if (*p == ',') *p = '.';
    double back = 0;
    if (ParseNumber(b, '.', back) && back == v) break;
  }
  out_ += b;
  return *this;
}

}  // namespace bathycore::util
