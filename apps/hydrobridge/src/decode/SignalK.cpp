// OpenBathy - HydroBridge : lecture des messages Signal K (deltas JSON d'un serveur)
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

#include "decode/SignalK.h"

#include "decode/Nmea0183.h"

#include "bathycore/util/JsonWriter.h"

namespace hb::decode {

using bathycore::util::Json;

const char* const kSignalKPaths[] = {
    "navigation.position",
    "navigation.gnss.methodQuality",
    "navigation.gnss.satellites",
    "navigation.gnss.horizontalDilution",
    "navigation.courseOverGroundTrue",
    "navigation.speedOverGround",
    "navigation.headingTrue",
    "navigation.headingMagnetic",
    "navigation.magneticVariation",
    "navigation.attitude",
    "navigation.heave",
    "navigation.speedThroughWater",
    "navigation.datetime",
    "environment.depth.belowTransducer",
};
const size_t kSignalKPathCount = sizeof(kSignalKPaths) / sizeof(kSignalKPaths[0]);

std::string SignalKSubscription() {
  bathycore::util::JsonWriter w;
  w.beginObject().key("context").value("vessels.self").key("subscribe").beginArray();
  for (size_t i = 0; i < kSignalKPathCount; ++i)
    w.beginObject().key("path").value(kSignalKPaths[i]).key("policy").value("instant").endObject();
  w.endArray().endObject();
  return w.str();
}

SignalKKind ReadSignalK(std::string_view text, std::string& self, std::vector<SignalKValue>& values) {
  values.clear();
  Json j;
  std::string err;
  if (!Json::Parse(std::string(text), j, err) || !j.isObject()) return SignalKKind::Unreadable;
  if (!j.has("updates")) {
    if (j.has("self") && j.has("version")) {
      self = j["self"].str();
      return SignalKKind::Hello;
    }
    return SignalKKind::Other;
  }
  if (j.has("context")) {
    const std::string c = j["context"].str();
    if (c != "vessels.self" && c != self && !(self.empty() && c.compare(0, 8, "vessels.") == 0))
      return SignalKKind::Other;  // autre navire (AIS…)
  }
  for (const Json& u : j["updates"].items()) {
    std::string src = u["$source"].str();
    const Json& so = u["source"];
    std::string sentence = so["sentence"].str();
    const int pgn = so.has("pgn") ? static_cast<int>(so["pgn"].integer(-1)) : -1;
    if (src.empty() && so.isObject()) {  // ancien format : `source` seule (label, src / talker)
      src = so["label"].str();
      const std::string sub = so.has("src") ? so["src"].str() : so["talker"].str();
      if (!sub.empty()) src += "." + sub;
    }
    for (const Json& v : u["values"].items()) {
      SignalKValue x;
      x.source = src;
      x.sentence = sentence;
      x.pgn = pgn;
      x.path = v["path"].str();
      x.value = v["value"];
      if (!x.path.empty()) values.push_back(std::move(x));
    }
  }
  return SignalKKind::Delta;
}

int SignalKMethodQuality(const std::string& s) {
  static const char* const kNames[] = {"no GPS",     "GNSS Fix",  "DGNSS fix",           "Precise GNSS",
                                       "RTK fixed integer", "RTK float", "Estimated (DR) mode", "Manual input",
                                       "Simulator mode"};
  for (int i = 0; i < 9; ++i)
    if (s == kNames[i]) return i;
  return -1;
}

bool SignalKTime(const std::string& s, int64_t& ns) {
  // AAAA-MM-JJTHH:MM:SS[.fraction](Z|+00:00)
  if (s.size() < 19 || s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') || s[13] != ':' ||
      s[16] != ':')
    return false;
  const auto num = [&](size_t at, size_t n, int& out) {
    out = 0;
    for (size_t i = at; i < at + n; ++i) {
      if (s[i] < '0' || s[i] > '9') return false;
      out = out * 10 + (s[i] - '0');
    }
    return true;
  };
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
  if (!num(0, 4, y) || !num(5, 2, mo) || !num(8, 2, d) || !num(11, 2, h) || !num(14, 2, mi) || !num(17, 2, se))
    return false;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return false;
  size_t i = 19;
  int64_t frac = 0, scale = 1000000000;
  if (i < s.size() && s[i] == '.') {
    ++i;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
      if (scale > 1) {
        scale /= 10;
        frac += (s[i] - '0') * scale;
      }
      ++i;
    }
  }
  const std::string zone = s.substr(i);
  if (zone != "Z" && zone != "+00:00" && zone != "z") return false;
  const int64_t days = DaysFromCivil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d));
  ns = ((days * 24 + h) * 60 + mi) * 60000000000LL + se * 1000000000LL + frac;
  return true;
}

}  // namespace hb::decode
