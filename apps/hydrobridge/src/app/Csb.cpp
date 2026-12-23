// OpenBathy - HydroBridge : bathymétrie participative (CSB) de l'OHI, réglages et fichiers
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
#include "app/Csb.h"

#include "app/Config.h"
#include "service/Journal.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>

namespace hb::app {

namespace model = bathycore::model;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

constexpr const char* kVesselFormat = "hydrobridge-csb-vessel/1";
constexpr const char* kSimPrefix = "SIMULATION";
constexpr const char* kSimComment = "SIMULATED DATA - DO NOT SUBMIT";

bool Alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool Digit(char c) { return c >= '0' && c <= '9'; }
bool AllDigits(const std::string& s) { return std::all_of(s.begin(), s.end(), Digit); }

// Motif du schéma : ^[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,6}$
bool EmailOk(const std::string& s) {
  const size_t at = s.find('@'), dot = s.rfind('.');
  if (at == std::string::npos || at == 0 || dot == std::string::npos || dot < at + 2) return false;
  for (size_t k = 0; k < at; ++k)
    if (!Alpha(s[k]) && !Digit(s[k]) && std::string("._%+-").find(s[k]) == std::string::npos) return false;
  for (size_t k = at + 1; k < dot; ++k)
    if (!Alpha(s[k]) && !Digit(s[k]) && s[k] != '.' && s[k] != '-') return false;
  const std::string tld = s.substr(dot + 1);
  return tld.size() >= 2 && tld.size() <= 6 && std::all_of(tld.begin(), tld.end(), Alpha);
}

bool PrefixOk(const std::string& s) {
  return !s.empty() && Alpha(s[0]) && std::all_of(s.begin(), s.end(), [](char c) { return Alpha(c) || Digit(c); });
}

bool VesselIdOk(const std::string& s) {
  return (s.size() == 9 && AllDigits(s)) || (s.size() == 10 && s.compare(0, 3, "IMO") == 0 && AllDigits(s.substr(3)));
}

std::string Trim(const std::string& s) {
  std::string o;
  for (char c : s) o += static_cast<unsigned char>(c) < 0x20 || c == 0x7f ? ' ' : c;
  const size_t a = o.find_first_not_of(' '), b = o.find_last_not_of(' ');
  return a == std::string::npos ? std::string() : o.substr(a, b - a + 1);
}

double Round(double v, double unit) { return std::round(v * unit) / unit; }

// Ce que le brut dit du sondeur : décalage appliqué, immersion
struct Installation {
  bool single = false;       // un seul sondeur réglé : position et immersion connues
  bool offsetApplied = false;
  SounderSetting sounder;
};
Installation ReadInstallation(const std::string& sessionDir) {
  Installation in;
  AppConfig c;
  bool isConfig = false;
  std::vector<std::string> errors;
  const std::string reg = SessionRegistry(sessionDir);
  if (reg.empty() || !RegistryConfig(reg, c, isConfig, errors) || !isConfig || c.sounders.empty()) return in;
  in.single = c.sounders.size() == 1;
  in.sounder = c.sounders.front();
  in.offsetApplied = c.useHeading;  // décalage horizontal appliqué seulement avec un cap (recette « direct »)
  for (const auto& s : c.sounders) in.offsetApplied = in.offsetApplied && (s.offsetM[0] != 0 || s.offsetM[1] != 0);
  return in;
}

struct Metadata {
  CsbSettings s;
  std::string vesselId;  // PRÉFIXE-UUID
  std::string hbVersion, recipe;
  Installation inst;
  int fKhz = 0;          // 0 : inconnue ou plusieurs
  bool simulated = false, csv = false;
};

void WriteMetadata(JsonWriter& w, const Metadata& m) {
  const CsbSettings& s = m.s;
  w.key("trustedNode").beginObject();
  w.key("providerOrganizationName").value(s.organization).key("providerEmail").value(s.email);
  w.key("uniqueVesselID").value(m.vesselId).key("convention").value(m.csv ? "XYZ GeoJSON CSB 3.1" : "GeoJSON CSB 3.1");
  w.key("dataLicense").value("CC0 1.0").key("providerLogger").value("HydroBridge");
  w.key("providerLoggerVersion").value(m.hbVersion).key("navigationCRS").value("EPSG:4326");
  w.key("verticalReferenceOfDepth").value("Waterline");
  w.key("vesselPositionReferencePoint").value(m.inst.offsetApplied ? "Transducer" : "GNSS").endObject();

  w.key("platform").beginObject().key("uniqueID").value(m.vesselId);
  if (!s.vesselType.empty()) w.key("type").value(s.vesselType);
  if (!s.vesselName.empty()) w.key("name").value(s.vesselName);
  if (s.vesselLengthM > 0) w.key("length").value(s.vesselLengthM);
  if (!s.vesselId.empty())
    w.key("IDType").value(s.vesselId.compare(0, 3, "IMO") == 0 ? "IMO" : "MMSI").key("IDNumber").value(s.vesselId);
  // le schéma exige marque, modèle et position d'un sondeur : sinon, ce qui est connu va dans le commentaire
  std::string comment = m.simulated ? kSimComment : "";
  const auto add = [&comment](const std::string& t) { comment += (comment.empty() ? "" : "; ") + t; };
  if (m.inst.single && !s.sounderMake.empty() && !s.sounderModel.empty()) {
    const SounderSetting& x = m.inst.sounder;
    w.key("sensors").beginArray().beginObject().key("type").value("Sounder");
    w.key("make").value(s.sounderMake).key("model").value(s.sounderModel).key("position").beginArray();
    for (double v : x.offsetM) w.value(v);
    w.endArray().key("draft").value(x.transducerDepthM);
    if (m.fKhz > 0) w.key("frequency").value(m.fKhz * 1000);
    w.endObject().endArray();
  } else {
    if (!s.sounderMake.empty() || !s.sounderModel.empty())
      add("Echo sounder: " + Trim(s.sounderMake + " " + s.sounderModel));
    if (m.fKhz > 0) add("Echo sounder frequency: " + std::to_string(m.fKhz) + " kHz");
  }
  w.key("soundSpeedDocumented").value(false).key("positionOffsetsDocumented").value(m.inst.offsetApplied);
  w.key("dataProcessed").value(true);
  if (!comment.empty()) w.key("contributorComments").value(comment);
  w.endObject();

  const int64_t now = std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::system_clock::now().time_since_epoch()).count();
  w.key("processing").beginArray().beginObject().key("type").value("Algorithm");
  w.key("timestamp").value(util::IsoUtc(now, 3)).key("name").value("HydroBridge sounding georeferencing");
  w.key("source").value("OpenBathy HydroBridge").key("version").value(m.recipe.empty() ? m.hbVersion : m.recipe);
  w.key("comment").value(
      "Depths below the waterline (transducer draft applied); positions interpolated at the time of each sounding; "
      "rejected, doubtful, interpolated and dead-reckoned soundings removed.");
  w.endObject().endArray();
}

}  // namespace

void NormalizeCsb(CsbSettings& s) {
  for (std::string* p : {&s.organization, &s.email, &s.prefix, &s.vesselType, &s.sounderMake, &s.sounderModel,
                         &s.vesselName, &s.vesselId})
    *p = Trim(*p);
  std::string id;
  for (char c : s.vesselId)
    if (c != ' ') id += c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
  s.vesselId = id.size() == 7 && AllDigits(id) ? "IMO" + id : id;
}

bool CheckCsb(const CsbSettings& s, std::vector<std::string>& errors) {
  const size_t before = errors.size();
  for (const std::string* p : {&s.organization, &s.email, &s.prefix, &s.vesselType, &s.sounderMake, &s.sounderModel,
                               &s.vesselName, &s.vesselId})
    if (p->size() > 200) {
      errors.push_back(Tr("CSB : texte trop long (200 caractères au plus)"));
      break;
    }
  if (!s.email.empty() && !EmailOk(s.email)) errors.push_back(Tr("CSB : adresse électronique invalide"));
  if (!s.prefix.empty() && (!PrefixOk(s.prefix) || s.prefix == kSimPrefix))
    errors.push_back(Tr("CSB : préfixe invalide (une lettre, puis des lettres ou des chiffres)"));
  if (s.vesselLengthM < 0 || s.vesselLengthM > 500) errors.push_back(Tr("CSB : longueur du bateau de 1 à 500 m attendue"));
  if (!s.vesselId.empty() && !VesselIdOk(s.vesselId))
    errors.push_back(Tr("CSB : MMSI (9 chiffres) ou numéro IMO (7 chiffres) attendu"));
  return errors.size() == before;
}

std::vector<std::string> MissingCsb(const CsbSettings& s) {
  std::vector<std::string> v;
  if (s.organization.empty()) v.push_back(Tr("Organisme (Trusted Node)"));
  if (s.email.empty()) v.push_back(Tr("Adresse électronique de contact"));
  if (s.prefix.empty()) v.push_back(Tr("Préfixe donné par le DCDB"));
  return v;
}

bool CsbVesselUuid(const std::string& configDir, std::string& uuid, std::string& err) {
  const std::string path = (util::U8Path(configDir) / "csb-vessel.json").u8string();
  if (util::FileSize(path) >= 0) {
    std::string text, e;
    Json j;
    util::Uuid u;
    if (!util::ReadWholeFile(path, text) || !Json::Parse(text, j, e) || j["format"].str() != kVesselFormat ||
        !util::Uuid::Parse(j["vessel_uuid"].str(), u)) {
      err = Format(Tr("{0} illisible : {1}"), {"csb-vessel.json", e.empty() ? std::string(kVesselFormat) : e});
      return false;
    }
    uuid = u.str();
    return true;
  }
  uuid = util::Uuid::Random().str();
  JsonWriter w;
  w.beginObject().key("format").value(kVesselFormat).key("vessel_uuid").value(uuid).endObject();
  std::string e;
  if (util::WriteFileReplace(path, w.str() + "\n", e)) return true;
  err = Format(Tr("écriture impossible de {0} : {1}"), {"csb-vessel.json", e});
  return false;
}

bool BuildCsb(const std::string& sessionDir, const ExportRange& range, bool csv, const CsbSettings& settings,
              const std::string& configDir, const std::string& hbVersion, std::vector<ExportFile>& files,
              CsbCounts& counts, std::string& err) {
  files.clear();
  counts = CsbCounts();
  std::vector<std::string> paths;
  std::vector<model::Sounding> all;
  std::vector<service::JournalFile> heads;
  if (!service::FindJournals(sessionDir, paths, err) || !service::ReadSoundings(paths, all, heads, err)) {
    err = HidePath(err, sessionDir);
    return false;
  }
  for (const auto& h : heads)
    if (h.header.zrefDatum) {
      err = Tr("CSB : profondeurs réduites à un zéro, la surface de l'eau est attendue");
      return false;
    }
  Metadata m;
  m.s = settings;
  m.csv = csv;
  m.hbVersion = hbVersion.empty() ? std::string("0") : hbVersion;
  m.recipe = heads.front().recipe;
  m.simulated = counts.simulated = service::AnySimulated(heads, all);
  if (m.simulated) {  // valeurs d'essai (Q71 j) : aucun fichier simulé ne peut passer pour un vrai
    m.s.organization = "SIMULATION";
    m.s.email = "simulation@example.org";
    m.s.prefix = kSimPrefix;
    m.s.vesselName.clear();
    m.s.vesselId.clear();
    m.vesselId = std::string(kSimPrefix) + "-00000000-0000-0000-0000-000000000000";
  } else {
    std::string list;
    for (const std::string& x : MissingCsb(settings)) list += (list.empty() ? "" : ", ") + x;
    if (!list.empty()) {
      err = Format(Tr("CSB : à remplir d'abord : {0}"), {list});
      return false;
    }
    std::vector<std::string> bad;
    if (!CheckCsb(settings, bad)) {
      err = bad.front();
      return false;
    }
  }
  std::vector<const model::Sounding*> keep;
  std::set<int> freq;
  for (const auto& s : all) {
    if (!range.has(s.t_us)) continue;
    if (s.state == model::SoundingState::Rejected) ++counts.rejected;
    else if (s.state == model::SoundingState::Doubtful) ++counts.doubtful;
    else if (s.state == model::SoundingState::Interpolated) ++counts.interpolated;
    else if (s.deadReckoning) ++counts.deadReckoning;
    else if (std::isfinite(s.lat) && std::isfinite(s.lon) && std::isfinite(s.z) && s.z > 0) keep.push_back(&s);
    else ++counts.rejected;
  }
  for (const auto* s : keep) freq.insert(s->f_khz);
  if (freq.size() == 1) m.fKhz = *freq.begin();
  counts.written = keep.size();
  if (keep.empty()) {
    err = range.whole() ? Tr("aucune sonde valide") : Tr("aucune sonde valide dans cet intervalle");
    return false;
  }
  if (!m.simulated) {
    std::string uuid;
    if (!CsbVesselUuid(configDir, uuid, err)) return false;
    m.vesselId = settings.prefix + "-" + uuid;
  }
  m.inst = ReadInstallation(sessionDir);
  JsonWriter w;
  w.beginObject();
  if (csv) {
    WriteMetadata(w, m);
    w.endObject();
    std::string text = "LON,LAT,DEPTH,TIME\n";
    text.reserve(keep.size() * 64 + 32);
    for (const auto* s : keep) {
      char b[96];
      std::snprintf(b, sizeof b, "%.7f,%.7f,%.2f,", s->lon, s->lat, static_cast<double>(s->z));
      text += b + util::IsoUtc(s->t_us, 3) + "\n";
    }
    files.push_back({ExportName(sessionDir, "", "csb.csv", range, m.simulated), "text/csv; charset=utf-8", text});
    files.push_back({ExportName(sessionDir, "", "csb.json", range, m.simulated), "application/json; charset=utf-8",
                     PrettyJson(w.str()) + "\n"});
    return true;
  }
  w.key("type").value("FeatureCollection").key("crs").beginObject().key("type").value("name").key("properties");
  w.beginObject().key("name").value("EPSG:4326").endObject().endObject();
  w.key("properties").beginObject();
  WriteMetadata(w, m);
  w.endObject().key("features").beginArray();
  for (const auto* s : keep) {
    w.beginObject().key("type").value("Feature").key("geometry").beginObject().key("type").value("Point");
    w.key("coordinates").beginArray().value(Round(s->lon, 1e7)).value(Round(s->lat, 1e7)).endArray().endObject();
    w.key("properties").beginObject().key("depth").value(Round(s->z, 100)).key("time").value(util::IsoUtc(s->t_us, 3));
    w.endObject().endObject();
  }
  w.endArray().endObject();
  files.push_back({ExportName(sessionDir, "", "csb.geojson", range, m.simulated), "application/geo+json; charset=utf-8",
                   w.str() + "\n"});
  return true;
}

}  // namespace hb::app
