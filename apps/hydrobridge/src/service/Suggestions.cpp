// OpenBathy - HydroBridge : objets écartés de la recherche sur le sonar latéral (T19k, A-VALIDER Q72 e)
// Copyright (C) 2026 Marcaurelio Franzetti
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
#include "service/Suggestions.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>

namespace hb::service {

namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::Tr;

namespace {
constexpr const char* kFormat = "hydrobridge-suggestions";
std::filesystem::path FileOf(const std::string& dir) { return util::U8Path(dir) / "contacts" / "suggestions.json"; }
}  // namespace

bool SameObject(const SeenObject& a, const SeenObject& b) {
  constexpr int64_t kTimeUs = 3000000;
  return a.log == b.log && a.slantM * b.slantM > 0 && std::fabs(a.slantM - b.slantM) < 3.0 &&
         a.t0Us - kTimeUs < b.t1Us && b.t0Us - kTimeUs < a.t1Us;
}

bool LoadDismissed(const std::string& dir, std::vector<SeenObject>& out, std::string& err) {
  out.clear();
  const std::string path = FileOf(dir).u8string();
  if (util::FileSize(path) < 0) return true;
  std::string text, e;
  Json j;
  if (!util::ReadWholeFile(path, text) || !Json::Parse(text, j, e) || j["format"].str() != kFormat ||
      std::atoi(j["version"].str().c_str()) != 1) {
    err = Format(Tr("suggestions écartées illisibles : {0}"), {path});
    return false;
  }
  for (const Json& x : j["dismissed"].items()) {
    SeenObject o;
    o.log = x["log"].str();
    o.t0Us = static_cast<int64_t>(x["t0_us"].integer());
    o.t1Us = static_cast<int64_t>(x["t1_us"].integer());
    o.slantM = x["slant_m"].num();
    out.push_back(o);
  }
  return true;
}

bool AddDismissed(const std::string& dir, const SeenObject& x, std::string& err) {
  std::vector<SeenObject> all;
  if (!LoadDismissed(dir, all, err)) return false;
  all.push_back(x);
  util::JsonWriter w;
  w.beginObject().key("format").value(kFormat).key("version").value("1.0").key("dismissed").beginArray();
  for (const SeenObject& o : all) {
    w.beginObject().key("log").value(o.log).key("t0_us").value(o.t0Us).key("t1_us").value(o.t1Us);
    w.key("slant_m").value(o.slantM).endObject();
  }
  w.endArray().endObject();
  std::error_code ec;
  std::filesystem::create_directories(FileOf(dir).parent_path(), ec);
  std::string e;
  if (util::WriteFileReplace(FileOf(dir).u8string(), w.str() + "\n", e)) return true;
  err = Format(Tr("écriture impossible de {0} : {1}"), {FileOf(dir).u8string(), e});
  return false;
}

}  // namespace hb::service
