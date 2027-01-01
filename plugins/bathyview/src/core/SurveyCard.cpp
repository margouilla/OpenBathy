// OpenBathy - BathyView : fiche d'identité d'un levé (T25, A-VALIDER Q86)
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

#include "SurveyCard.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>

#include "Lang.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"

namespace pd {

namespace {

using bathycore::util::Json;
using bathycore::util::JsonWriter;

constexpr const char* kFormat = "bathyview-surveys";
constexpr int kMajor = 1, kMinor = 0;
constexpr const char* kOtherLicence = "other";
constexpr size_t kMaxLine = 300, kMaxRemark = 4000;  // octets

constexpr SurveyLicence kLicences[kSurveyLicences] = {
    {"", "Inconnue", "unknown"},
    {"CC0-1.0", "Domaine public ou CC0", "public domain or CC0"},
    {"CC-BY-4.0", "CC BY 4.0", "CC BY 4.0"},
    {"CC-BY-SA-4.0", "CC BY-SA 4.0", "CC BY-SA 4.0"},
    {"CC-BY-NC-4.0", "CC BY-NC 4.0", "CC BY-NC 4.0"},
    {"etalab-2.0", "Licence Ouverte 2.0", "Licence Ouverte / Open Licence 2.0"},
    {"ODbL-1.0", "ODbL 1.0", "ODbL 1.0"},
    {"all-rights-reserved", "Tous droits réservés", "all rights reserved"},
    {kOtherLicence, "Autre…", "other"},
};

struct MethodText { const char *code, *label, *english; };
constexpr MethodText kMethods[kSurveyMethods] = {
    {"", "Inconnue", "unknown"},
    {"singlebeam", "Monofaisceau", "single-beam echosounder"},
    {"multibeam", "Multifaisceau", "multibeam echosounder"},
    {"swath3d", "Sonar interférométrique ou 3D", "interferometric or 3D sonar"},
    {"lidar", "Lidar", "lidar"},
    {"chart", "Carte ou compilation", "chart or compilation"},
    {"other", "Autre", "other"},
};

std::string Clean(std::string s, size_t most, bool lines) {
  std::string o;
  for (char c : s) {
    if (c == '\r') continue;
    if ((unsigned char)c < 0x20 && !(lines && c == '\n')) c = ' ';
    o += c;
  }
  const auto blank = [](char c) { return c == ' ' || c == '\n'; };
  while (!o.empty() && blank(o.back())) o.pop_back();
  size_t k = 0;
  while (k < o.size() && blank(o[k])) ++k;
  o.erase(0, k);
  if (o.size() > most) {
    size_t n = most;
    while (n && ((unsigned char)o[n] & 0xC0) == 0x80) --n;
    o.resize(n);
  }
  return o;
}

std::string OneLine(std::string s) {
  for (char& c : s)
    if ((unsigned char)c < 0x20) c = ' ';
  return s;
}

std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  return s;
}

void WriteCard(JsonWriter& w, const SurveyCard& c, bool personal) {
  const auto text = [&](const char* k, const std::string& v) { if (!v.empty()) w.key(k).value(v); };
  if (personal) text("author", c.author);
  text("licence", c.licence);
  text("licence_text", c.licenceText);
  text("instrument", c.instrument);
  text("method", kMethods[(int)c.method].code);
  if (c.sharing != SurveySharing::NotStated) w.key("sharing").value(c.sharing == SurveySharing::Yes ? "yes" : "no");
  text("sharing_date", c.sharingDate);
  if (personal) text("remark", c.remark);
  text("changed", c.changed);
}

void ReadCard(const Json& j, SurveyCard& c) {
  c = SurveyCard();
  c.author = Clean(j["author"].str(), kMaxLine, false);
  c.licence = j["licence"].str();
  c.licenceText = Clean(j["licence_text"].str(), kMaxLine, false);
  if (!c.licence.empty() && SurveyLicenceIndex(c.licence) == kSurveyLicences - 1 && c.licence != kOtherLicence) {
    c.licenceText = Clean(c.licence, kMaxLine, false);  // code d'une version plus récente : gardé en texte libre
    c.licence = kOtherLicence;
  }
  c.instrument = Clean(j["instrument"].str(), kMaxLine, false);
  const std::string m = j["method"].str();
  if (!m.empty()) {
    c.method = SurveyMethod::Other;
    for (int k = 1; k < kSurveyMethods; ++k)
      if (m == kMethods[k].code) c.method = (SurveyMethod)k;
  }
  const std::string s = j["sharing"].str();  // tout autre texte : non précisé, donc refus
  c.sharing = s == "yes" ? SurveySharing::Yes : s == "no" ? SurveySharing::No : SurveySharing::NotStated;
  c.sharingDate = Clean(j["sharing_date"].str(), 10, false);
  c.remark = Clean(j["remark"].str(), kMaxRemark, true);
  c.changed = Clean(j["changed"].str(), 32, false);
}

}  // namespace

bool SurveyCard::licenceKnown() const { return !licence.empty() && (licence != kOtherLicence || !licenceText.empty()); }

const SurveyLicence& SurveyLicenceAt(int i) { return kLicences[i < 0 || i >= kSurveyLicences ? 0 : i]; }

int SurveyLicenceIndex(const std::string& code) {
  for (int k = 0; k < kSurveyLicences; ++k)
    if (code == kLicences[k].code) return k;
  return kSurveyLicences - 1;
}

const char* SurveyMethodLabel(SurveyMethod m) { return kMethods[(int)m].label; }
const char* SurveyMethodEnglish(SurveyMethod m) { return kMethods[(int)m].english; }

std::string SurveyLicenceName(const SurveyCard& c) {
  if (!c.licenceKnown()) return tr("inconnue");
  return c.licence == kOtherLicence ? c.licenceText : std::string(tr(kLicences[SurveyLicenceIndex(c.licence)].label));
}

std::string SurveyLicenceEnglish(const SurveyCard& c) {
  if (!c.licenceKnown()) return "unknown";
  return c.licence == kOtherLicence ? OneLine(c.licenceText) : kLicences[SurveyLicenceIndex(c.licence)].english;
}

std::string SurveySharingName(const SurveyCard& c) {
  const std::string s = c.sharing == SurveySharing::Yes ? tr("oui") : c.sharing == SurveySharing::No ? tr("non") : tr("non précisé");
  return c.sharing == SurveySharing::NotStated || c.sharingDate.empty() ? s : s + " (" + c.sharingDate + ")";
}

std::string SurveySharingEnglish(const SurveyCard& c) {
  if (c.sharing == SurveySharing::NotStated) return "not stated (counts as no)";
  const std::string s = c.sharing == SurveySharing::Yes ? "yes" : "no";
  return c.sharingDate.empty() ? s : s + " (" + c.sharingDate + ")";
}

bool ApplyCardChange(SurveyCard& c, const SurveyCardChange& ch, const std::string& today, const std::string& nowUtc) {
  bool diff = false;
  const auto put = [&](std::string& to, const std::string& v) {
    diff = diff || to != v;
    to = v;
  };
  if (ch.author) put(c.author, Clean(ch.to.author, kMaxLine, false));
  if (ch.licence) {
    put(c.licence, ch.to.licence);
    put(c.licenceText, ch.to.licence == kOtherLicence ? Clean(ch.to.licenceText, kMaxLine, false) : std::string());
  }
  if (ch.instrument) put(c.instrument, Clean(ch.to.instrument, kMaxLine, false));
  if (ch.method && c.method != ch.to.method) {
    c.method = ch.to.method;
    diff = true;
  }
  if (ch.sharing && c.sharing != ch.to.sharing) {
    c.sharing = ch.to.sharing;
    c.sharingDate = today;
    diff = true;
  }
  if (ch.remark) put(c.remark, Clean(ch.to.remark, kMaxRemark, true));
  if (diff) c.changed = nowUtc;
  return diff;
}

SurveyCard MergeCards(std::vector<SurveyCard> v) {
  if (v.empty()) return SurveyCard();
  if (v.size() == 1) return v.front();
  std::stable_sort(v.begin(), v.end(), [](const SurveyCard& a, const SurveyCard& b) { return a.changed > b.changed; });
  SurveyCard o;
  o.changed = v.front().changed;
  bool all = true, refused = false;
  for (const SurveyCard& c : v) {
    if (o.author.empty()) o.author = c.author;
    if (!o.licenceKnown() && c.licenceKnown()) {
      o.licence = c.licence;
      o.licenceText = c.licenceText;
    }
    if (o.instrument.empty()) o.instrument = c.instrument;
    if (o.method == SurveyMethod::Unknown) o.method = c.method;
    if (o.remark.empty()) o.remark = c.remark;
    all = all && c.sharing == SurveySharing::Yes;
    refused = refused || c.sharing == SurveySharing::No;
  }
  o.sharing = all ? SurveySharing::Yes : refused ? SurveySharing::No : SurveySharing::NotStated;
  for (const SurveyCard& c : v)
    if (c.sharing == o.sharing && o.sharing != SurveySharing::NotStated) o.sharingDate = std::max(o.sharingDate, c.sharingDate);
  return o;
}

std::string InstrumentOfFile(const std::string& path) {
  const std::string p = Lower(path);
  const auto ends = [&](const char* e) {
    const std::string s = e;
    return p.size() > s.size() && p.compare(p.size() - s.size(), s.size(), s) == 0;
  };
  if (ends(".sl2") || ends(".sl3")) return "Lowrance / Simrad / B&G";  // même format : marque exacte inconnue
  if (ends(".son")) return "Humminbird";
  if (ends(".rsd")) return "Garmin";
  return std::string();
}

std::string InstrumentOfSensors(const std::vector<std::string>& sensors) {
  std::vector<std::string> names;
  for (const std::string& s : sensors) {
    std::string n;
    const size_t slash = s.rfind('/');
    if (s.find("Ping 1D") != std::string::npos) n = "Ping 1D";
    else if (slash != std::string::npos && !InstrumentOfFile(s.substr(0, slash)).empty()) n = InstrumentOfFile(s.substr(0, slash));
    else if (slash == std::string::npos) n = s.substr(0, s.find(" ("));  // sans la connexion (« DPT, COM3 »)
    n = Clean(n, kMaxLine, false);
    if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
  }
  std::string o;
  for (const std::string& n : names) o += (o.empty() ? "" : " + ") + n;
  return o;
}

std::string SurveyCardJson(const SurveyCard& c, bool personal) {
  JsonWriter w;
  w.beginObject();
  WriteCard(w, c, personal);
  w.endObject();
  return w.str();
}

bool ParseSurveyCard(const std::string& json, SurveyCard& c) {
  Json j;
  std::string err;
  if (!Json::Parse(json, j, err) || !j.isObject()) return false;
  ReadCard(j, c);
  return true;
}

std::string SurveyCardsToJson(const SurveyCardMap& m) {
  JsonWriter w;
  w.beginObject();
  w.key("format").value(kFormat);
  w.key("version").value(std::to_string(kMajor) + "." + std::to_string(kMinor));
  w.key("surveys").beginArray();
  for (const auto& kv : m) {
    w.beginObject();
    w.key("id").value(std::to_string(kv.first));  // texte : plus de 53 bits
    w.key("name").value(kv.second.name);
    w.key("path").value(kv.second.path);
    WriteCard(w, kv.second.card, true);
    w.endObject();
  }
  w.endArray();
  w.endObject();
  return w.str() + "\n";
}

bool SurveyCardsFromJson(const std::string& text, SurveyCardMap& m, std::string& err) {
  m.clear();
  Json j;
  if (!Json::Parse(text, j, err)) return false;
  if (j["format"].str() != kFormat) {
    err = tr("Fiches des levés : format inconnu");
    return false;
  }
  const std::string v = j["version"].str();
  if (std::atoi(v.c_str()) != kMajor) {
    err = std::string(tr("Fiches des levés : version non prise en charge ")) + v;
    return false;
  }
  for (const Json& x : j["surveys"].items()) {
    const int64_t id = (int64_t)std::strtoll(x["id"].str().c_str(), nullptr, 10);
    if (id <= 0) continue;
    SurveyCardEntry& e = m[id];
    e.name = x["name"].str();
    e.path = x["path"].str();
    ReadCard(x, e.card);
  }
  return true;
}

bool LoadSurveyCards(const std::string& folder, SurveyCardMap& m, std::string& err) {
  m.clear();
  const std::string path = (bathycore::util::U8Path(folder) / kSurveyCardFile).u8string();
  if (bathycore::util::FileSize(path) < 0) return true;
  std::string text;
  if (!bathycore::util::ReadWholeFile(path, text)) {
    err = std::string(tr("Fiches des levés : lecture impossible de ")) + path;
    return false;
  }
  return SurveyCardsFromJson(text, m, err);
}

bool SaveSurveyCards(const std::string& folder, const SurveyCardMap& m, std::string& err) {
  const std::string path = (bathycore::util::U8Path(folder) / kSurveyCardFile).u8string();
  const std::string text = SurveyCardsToJson(m);
  // Windows : remplacement refusé pendant que la vue de la carte lit le fichier ; quelques essais
  for (int k = 0; k < 20; ++k) {
    err.clear();
    if (bathycore::util::WriteFileReplace(path, text, err)) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  err = std::string(tr("Fiches des levés : écriture impossible de ")) + path + " (" + err + ")";
  return false;
}

bool SameSurveyPath(const std::string& a, const std::string& b) {
  if (a.empty() || b.empty()) return false;
#if defined(_WIN32)
  const auto norm = [](const std::string& s) {
    std::string o = Lower(s);
    std::replace(o.begin(), o.end(), '\\', '/');
    return o;
  };
  return norm(a) == norm(b);
#else
  return a == b;
#endif
}

}  // namespace pd
