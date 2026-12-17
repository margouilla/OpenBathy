// OpenBathy - BathyView : éditions manuelles des sondes (rejet / rétablissement d'une zone), surcouche de la base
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

#include "SoundingEdits.h"

#include <algorithm>
#include <cmath>
#include <ctime>

#include <bathycore/util/FileOpen.h>
#include <bathycore/util/Json.h>
#include <bathycore/util/JsonWriter.h>
#include <bathycore/util/Uuid.h>

#include "Lang.h"
#include "SpikeFilter.h"
#include "WaterLevel.h"

namespace pd {

namespace {
constexpr const char* kFormat = "bathyview-edits";
constexpr int kMajor = 1, kMinor = 0;

std::string NowUtc() {
  const std::string s = FormatTime((long long)std::time(nullptr), true);  // « AAAA-MM-JJ hh:mm:ss »
  std::string o = s;
  if (o.size() >= 19) { o[10] = 'T'; o = o.substr(0, 19) + "Z"; }
  return o;
}
}  // namespace

bool SoundingEdit::appliesTo(const std::string& name) const {
  return sources.empty() || std::find(sources.begin(), sources.end(), name) != sources.end();
}

void SoundingEdit::bounds(double& lonMin, double& lonMax, double& latMin, double& latMax) const {
  lonMin = latMin = 1e9;
  lonMax = latMax = -1e9;
  for (size_t k = 0; k < lon.size(); ++k) {
    lonMin = std::min(lonMin, lon[k]); lonMax = std::max(lonMax, lon[k]);
    latMin = std::min(latMin, lat[k]); latMax = std::max(latMax, lat[k]);
  }
}

bool SoundingEdit::contains(double lo, double la) const {
  if (!valid()) return false;
  bool in = false;
  const size_t n = lon.size();
  for (size_t i = 0, j = n - 1; i < n; j = i++) {
    if ((lat[i] > la) != (lat[j] > la) &&
        lo < (lon[j] - lon[i]) * (la - lat[i]) / (lat[j] - lat[i]) + lon[i])
      in = !in;
  }
  return in;
}

bool SoundingEditSet::add(SoundingEdit e) {
  if (!e.valid()) return false;
  if (e.uuid.empty()) e.uuid = bathycore::util::Uuid::Random().str();
  if (e.created.empty()) e.created = NowUtc();
  edits_.push_back(std::move(e));
  return true;
}

bool SoundingEditSet::remove(const std::string& uuid) {
  auto it = std::find_if(edits_.begin(), edits_.end(), [&](const SoundingEdit& e) { return e.uuid == uuid; });
  if (it == edits_.end()) return false;
  edits_.erase(it);
  return true;
}

std::vector<SoundingEdit> SoundingEditSet::forSource(const std::string& name) const {
  std::vector<SoundingEdit> o;
  for (const SoundingEdit& e : edits_)
    if (e.appliesTo(name)) o.push_back(e);
  return o;
}

std::string SoundingEditSet::ToJson(const std::vector<SoundingEdit>& edits) {
  bathycore::util::JsonWriter w;
  w.beginObject();
  w.key("format").value(kFormat);
  w.key("version").value(std::to_string(kMajor) + "." + std::to_string(kMinor));
  w.key("edits").beginArray();
  for (const SoundingEdit& e : edits) {
    w.beginObject();
    w.key("uuid").value(e.uuid);
    w.key("created").value(e.created);
    w.key("action").value(e.restore ? "restore" : "reject");
    w.key("sources").beginArray();
    for (const std::string& s : e.sources) w.value(s);
    w.endArray();
    w.key("polygon").beginArray();  // [lon, lat] en degrés
    for (size_t k = 0; k < e.lon.size(); ++k) w.beginArray().value(e.lon[k]).value(e.lat[k]).endArray();
    w.endArray();
    w.endObject();
  }
  w.endArray();
  w.endObject();
  return w.str() + "\n";
}

bool SoundingEditSet::FromJson(const std::string& text, std::vector<SoundingEdit>& edits, std::string& err) {
  using bathycore::util::Json;
  Json j;
  if (!Json::Parse(text, j, err)) return false;
  if (j["format"].str() != kFormat) { err = tr("Éditions des sondes : format inconnu"); return false; }
  const std::string v = j["version"].str();
  if (std::atoi(v.c_str()) != kMajor) {  // majeure inconnue refusée (D7)
    err = std::string(tr("Éditions des sondes : version non prise en charge ")) + v;
    return false;
  }
  edits.clear();
  for (const Json& x : j["edits"].items()) {
    SoundingEdit e;
    e.uuid = x["uuid"].str();
    e.created = x["created"].str();
    const std::string a = x["action"].str();
    if (a != "reject" && a != "restore") continue;  // action inconnue (version mineure plus récente) : ignorée
    e.restore = a == "restore";
    for (const Json& s : x["sources"].items()) e.sources.push_back(s.str());
    for (const Json& p : x["polygon"].items()) {
      if (p.size() < 2) continue;
      e.lon.push_back(p[(size_t)0].num());
      e.lat.push_back(p[(size_t)1].num());
    }
    if (e.valid()) edits.push_back(std::move(e));
  }
  return true;
}

bool SoundingEditSet::load(const std::string& folder, std::string& err) {
  edits_.clear();
  const std::string path = (bathycore::util::U8Path(folder) / FileName()).u8string();
  if (bathycore::util::FileSize(path) < 0) return true;
  std::string text;
  if (!bathycore::util::ReadWholeFile(path, text)) {
    err = std::string(tr("Éditions des sondes : lecture impossible de ")) + path;
    return false;
  }
  return FromJson(text, edits_, err);
}

bool SoundingEditSet::save(const std::string& folder, std::string& err) const {
  const std::string path = (bathycore::util::U8Path(folder) / FileName()).u8string();
  return bathycore::util::WriteFileReplace(path, ToJson(edits_), err);
}

unsigned char ApplyEdits(const std::vector<SoundingEdit>& edits, double lon, double lat, unsigned char flag) {
  for (const SoundingEdit& e : edits)
    if (e.contains(lon, lat)) flag = e.restore ? (unsigned char)kSoundKept : (unsigned char)kSoundManual;
  return flag;
}

}  // namespace pd
