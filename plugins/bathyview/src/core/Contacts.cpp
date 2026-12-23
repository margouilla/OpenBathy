// OpenBathy - BathyView : contacts du sonar latéral reçus de HydroBridge et choix de l'utilisateur (T19e)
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

#include "Contacts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include <bathycore/util/FileOpen.h>
#include <bathycore/util/Json.h>
#include <bathycore/util/JsonWriter.h>
#include <bathycore/util/Sha256.h>

#include "Lang.h"
#include "WaterLevel.h"

namespace pd {

namespace {
constexpr const char* kFormat = "bathyview-contacts";
constexpr int kMajor = 1, kMinor = 0;

std::string NowUtc() {
  const std::string s = FormatTime((long long)std::time(nullptr), true);  // « AAAA-MM-JJ hh:mm:ss »
  return s.size() >= 19 ? s.substr(0, 10) + "T" + s.substr(11, 8) + "Z" : s;
}

std::string Fixed(double v, int digits) {
  if (!std::isfinite(v)) return "-";
  char b[64];
  std::snprintf(b, sizeof b, "%.*f", digits, v);
  return b;
}
}  // namespace

std::string ContactPrint(const DbContact& c) {
  const char sep = '\n';
  const std::string s = c.kind + sep + c.name + sep + c.note + sep + Fixed(c.lat, 7) + sep + Fixed(c.lon, 7) + sep +
                        Fixed(c.lengthM, 2) + sep + Fixed(c.widthM, 2) + sep + Fixed(c.heightM, 2);
  std::string o;  // contour (T19e, suite) : absent de l'empreinte des contacts sans contour (choix déjà faits gardés)
  for (const auto& p : c.outline) o += sep + Fixed(p[0], 7) + ' ' + Fixed(p[1], 7);
  if (!o.empty()) return bathycore::util::Sha256::OfString(s + sep + "outline" + o).substr(0, 16);
  return bathycore::util::Sha256::OfString(s).substr(0, 16);
}

ContactState ContactChoices::state(const std::string& uuid) const {
  auto it = all_.find(uuid);
  return it == all_.end() ? ContactState::Proposed : it->second.state;
}

bool ContactChoices::changedSince(const DbContact& c) const {
  auto it = all_.find(c.uuid);
  return it != all_.end() && it->second.print != ContactPrint(c);
}

void ContactChoices::set(const DbContact& c, ContactState s) {
  if (s == ContactState::Proposed) {
    all_.erase(c.uuid);
    return;
  }
  Choice& x = all_[c.uuid];
  x.state = s;
  x.date = NowUtc();
  x.print = ContactPrint(c);
}

std::string ContactChoices::ToJson(const std::map<std::string, Choice>& all) {
  bathycore::util::JsonWriter w;
  w.beginObject();
  w.key("format").value(kFormat);
  w.key("version").value(std::to_string(kMajor) + "." + std::to_string(kMinor));
  w.key("contacts").beginArray();
  for (const auto& kv : all) {
    w.beginObject();
    w.key("uuid").value(kv.first);
    w.key("state").value(kv.second.state == ContactState::Accepted ? "accepted" : "rejected");
    w.key("date").value(kv.second.date);
    w.key("print").value(kv.second.print);
    w.endObject();
  }
  w.endArray();
  w.endObject();
  return w.str() + "\n";
}

bool ContactChoices::FromJson(const std::string& text, std::map<std::string, Choice>& all, std::string& err) {
  using bathycore::util::Json;
  Json j;
  if (!Json::Parse(text, j, err)) return false;
  if (j["format"].str() != kFormat) {
    err = tr("Choix des contacts : format inconnu");
    return false;
  }
  const std::string v = j["version"].str();
  if (std::atoi(v.c_str()) != kMajor) {  // majeure inconnue refusée (D7)
    err = std::string(tr("Choix des contacts : version non prise en charge ")) + v;
    return false;
  }
  all.clear();
  for (const Json& x : j["contacts"].items()) {
    const std::string s = x["state"].str(), id = x["uuid"].str();
    if (id.empty() || (s != "accepted" && s != "rejected")) continue;  // état d'une version mineure plus récente
    Choice c;
    c.state = s == "accepted" ? ContactState::Accepted : ContactState::Rejected;
    c.date = x["date"].str();
    c.print = x["print"].str();
    all[id] = c;
  }
  return true;
}

bool ContactChoices::load(const std::string& folder, std::string& err) {
  all_.clear();
  const std::string path = (bathycore::util::U8Path(folder) / FileName()).u8string();
  if (bathycore::util::FileSize(path) < 0) return true;
  std::string text;
  if (!bathycore::util::ReadWholeFile(path, text)) {
    err = std::string(tr("Choix des contacts : lecture impossible de ")) + path;
    return false;
  }
  return FromJson(text, all_, err);
}

bool ContactChoices::save(const std::string& folder, std::string& err) const {
  return bathycore::util::WriteFileReplace((bathycore::util::U8Path(folder) / FileName()).u8string(), ToJson(all_), err);
}

void ApplyContactUpdate(std::vector<DbContact>& list, const ContactUpdate& u, const ContactChoices& choices,
                        std::vector<std::string>* touched) {
  for (const DbContact& c : u.contacts) {
    auto it = std::find_if(list.begin(), list.end(), [&](const DbContact& x) { return x.uuid == c.uuid; });
    if (touched && (it != list.end() || !u.remove)) touched->push_back(c.uuid);
    if (u.remove) {
      if (it == list.end()) continue;
      if (choices.state(c.uuid) == ContactState::Proposed) list.erase(it);
      else it->gone = true;
    } else if (it == list.end()) {
      list.push_back(c);
    } else {
      *it = c;
    }
  }
}

std::string ContactKindName(const std::string& k) {
  if (k == "wreck") return tr("Épave");
  if (k == "rock") return tr("Roche");
  if (k == "structure") return tr("Structure");
  return tr("Autre");
}

std::string ContactStateName(ContactState s) {
  return s == ContactState::Accepted ? tr("validé") : s == ContactState::Rejected ? tr("rejeté") : tr("proposé");
}

std::string ContactHeightText(const DbContact& c, double k, const std::string& unit) {
  if (!std::isfinite(c.heightM)) return std::string();
  std::string s = Fixed(c.heightM * k, 1);
  if (!IsEnglish() && Language() != kOther) std::replace(s.begin(), s.end(), '.', ',');
  return "≈ " + s + " " + unit;
}

std::string ContactLabel(const DbContact& c, double k, const std::string& unit) {
  std::string s = c.name;
  const std::string h = ContactHeightText(c, k, unit);
  if (!h.empty()) s += " · " + h;
  if (c.simulated) s += " · SIMULATION";
  return s;
}

}  // namespace pd
