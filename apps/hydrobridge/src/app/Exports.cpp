// OpenBathy - HydroBridge : exports d'une session (sondes, mosaïques, contacts, recettes)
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
#include "app/Exports.h"

#include "app/Config.h"
#include "io/RawReader.h"
#include "service/Contacts.h"
#include "service/Journal.h"
#include "service/Seabed.h"
#include "service/SonarRecipe.h"

#include "bathycore/c2/ContactExport.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace hb::app {

namespace c2 = bathycore::c2;
namespace fs = std::filesystem;
namespace model = bathycore::model;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {

const std::string kSim = "_SIMULATION", kMosaic = ".mosaique.tif", kSoundings = ".sondes.hbj", kHbj = ".hbj",
                  kRaw = ".hbr.mcap", kRecipe = service::kSonarRecipeSuffix;

bool EndsWith(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

// Noms des fichiers d'un dossier, triés
std::vector<std::string> Names(const fs::path& dir) {
  std::vector<std::string> v;
  std::error_code ec, fe;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(fe)) v.push_back(it->path().filename().u8string());
  std::sort(v.begin(), v.end());
  return v;
}

// Nom du journal : fichier sans son suffixe ni _SIMULATION
std::string LogOf(const std::string& name, const std::string& suffix) {
  std::string s = name.substr(0, name.size() - suffix.size());
  if (EndsWith(s, kSim)) s.resize(s.size() - kSim.size());
  return s;
}

// Fichier `<journal>[_SIMULATION]<suffixe>` du dossier sonar ; vide : absent
std::string SonarFile(const std::string& sessionDir, const std::string& log, const std::string& suffix, bool& sim) {
  const fs::path d = util::U8Path(sessionDir) / "sonar";
  for (const std::string& n : Names(d))
    if (EndsWith(n, suffix) && LogOf(n, suffix) == log) {
      sim = EndsWith(n, kSim + suffix);
      return (d / util::U8Path(n)).u8string();
    }
  return std::string();
}

// Texte sans chemin de la machine : un chemin absolu est réduit au nom du fichier
std::string NoPath(const std::string& s) {
  const bool drive = s.size() > 2 && s[1] == ':' && (s[2] == '\\' || s[2] == '/');
  if (!drive && s.compare(0, 1, "/") != 0 && s.compare(0, 2, "\\\\") != 0) return s;
  return s.substr(s.find_last_of("/\\") + 1);
}

// Recopie d'un arbre JSON, sans les membres « path » ni les chemins absolus
void Copy(JsonWriter& w, const Json& j) {
  switch (j.type()) {
    case Json::Null: w.null(); break;
    case Json::Bool: w.value(j.boolean()); break;
    case Json::Number:
      if (std::floor(j.num()) == j.num() && std::fabs(j.num()) < 9e15) w.value(static_cast<int64_t>(j.num()));
      else w.value(j.num());
      break;
    case Json::String: w.value(NoPath(j.str())); break;
    case Json::Array:
      w.beginArray();
      for (const Json& x : j.items()) Copy(w, x);
      w.endArray();
      break;
    case Json::Object:
      w.beginObject();
      for (const auto& kv : j.members()) {
        if (kv.first == "path") continue;
        w.key(kv.first);
        Copy(w, kv.second);
      }
      w.endObject();
      break;
  }
}

void CopyKeys(JsonWriter& w, const Json& j, std::initializer_list<const char*> keys) {
  for (const char* k : keys)
    if (j.has(k)) {
      w.key(k);
      Copy(w, j[k]);
    }
}

// Capteur sans l'adresse de sa connexion : « Sondeur SD (DPT, UDP:0.0.0.0:1457) » → « Sondeur SD (DPT) »
std::string SensorName(const std::string& s) {
  const size_t p = s.rfind(", "), q = s.rfind(" (");
  return p == std::string::npos || q == std::string::npos || p < q || s.back() != ')' ? s : s.substr(0, p) + ")";
}

// Entête d'un journal de sondes : version, recette, capteurs, simulé
void WriteJournal(JsonWriter& w, const service::JournalFile& jf) {
  Json j;
  std::string e;
  Json::Parse(jf.header.json, j, e);
  w.beginObject().key("file").value(util::U8Path(jf.path).filename().u8string());
  w.key("records").value(jf.count).key("simulated").value(jf.header.simulated);
  w.key("depth_reference").value(service::DepthReference(jf));
  if (j["created_us"].type() == Json::Number) w.key("created_utc").value(util::IsoUtc(j["created_us"].integer(), 3));
  CopyKeys(w, j, {"hb_version", "recipe", "direct_recipe", "hydrosim_session", "log", "log_sha256"});
  w.key("streams").beginArray();
  for (const Json& s : j["streams"].items()) {
    w.beginObject();
    CopyKeys(w, s, {"id", "chan", "f_khz", "zref"});
    w.key("sensor").value(SensorName(s["sensor"].str())).endObject();
  }
  w.endArray().endObject();
}

bool BuildRecipes(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  std::vector<service::JournalFile> heads;
  std::vector<std::string> files;
  std::string e;
  service::FindJournals(rq.sessionDir, files, e);
  const fs::path sd = util::U8Path(rq.sessionDir) / "sonar";
  const std::vector<std::string> names = Names(sd);
  for (const std::string& n : names)
    if (EndsWith(n, kSoundings)) files.push_back((sd / util::U8Path(n)).u8string());
  for (const std::string& f : files) {
    service::JournalFile jf;
    if (!service::OpenJournal(f, jf, err)) return false;
    counts.simulated = counts.simulated || jf.header.simulated;
    heads.push_back(jf);
  }
  std::vector<Json> recipes;
  for (const std::string& n : names) {
    if (!EndsWith(n, kRecipe)) continue;
    std::string text;
    Json j;
    if (!util::ReadWholeFile((sd / util::U8Path(n)).u8string(), text) || !Json::Parse(text, j, e)) {
      err = Format(Tr("recette illisible : {0}"), {n});
      return false;
    }
    counts.simulated = counts.simulated || j["simulated"].boolean();
    recipes.push_back(std::move(j));
  }
  if (heads.empty() && recipes.empty()) {
    err = Tr("aucune recette dans cette session");
    return false;
  }
  JsonWriter w;
  w.beginObject().key("format").value("hydrobridge-recipes/1").key("exported_by").value("HydroBridge " + rq.hbVersion);
  w.key("session").value(heads.empty() ? recipes.front()["session"].str() : heads.front().session);
  w.key("name").value(util::U8Path(rq.sessionDir).filename().u8string()).key("simulated").value(counts.simulated);
  w.key("soundings").beginArray();
  for (const auto& h : heads) WriteJournal(w, h);
  w.endArray();
  // réglages du brut : ni adresses, ni appareils, ni jetons (seulement s'il y en a un, ni leur présence)
  Json reg;
  w.key("settings");
  if (Json::Parse(SessionRegistry(rq.sessionDir), reg, e) && reg["format"].str() == kConfigFormat) {
    w.beginObject().key("connections").beginArray();
    for (const Json& c : reg["connections"].items()) {
      w.beginObject();
      CopyKeys(w, c, {"name", "kind", "format", "latency_s", "pashr", "ignore"});
      w.endObject();
    }
    w.endArray();
    CopyKeys(w, reg, {"sounders", "displays", "attitude", "gnss", "tvu"});
    w.endObject();
  } else {
    w.null();
  }
  w.key("sonar").beginArray();
  for (const Json& j : recipes) Copy(w, j);
  w.endArray().endObject();
  counts.written = heads.size() + recipes.size();
  out.contentType = "application/json; charset=utf-8";
  out.name = ExportName(rq.sessionDir, std::string(), "recettes.json", ExportRange(), counts.simulated);
  out.body = PrettyJson(w.str()) + "\n";
  return true;
}

bool BuildContacts(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  service::ContactSet set;
  if (!service::LoadContactSet(rq.sessionDir, set, err)) return false;
  if (set.contacts.empty()) {
    err = Tr("aucun contact");
    return false;
  }
  const std::vector<c2::ContactToExport> v = service::ExportContacts(set, rq.range.fromUs, rq.range.toUs);
  if (v.empty()) {
    err = Tr("aucun contact dans cet intervalle");
    return false;
  }
  for (const auto& x : v) counts.simulated = counts.simulated || x.contact.simulated;
  counts.written = v.size();
  const bool gpx = rq.product == "contacts_gpx";
  out.contentType = gpx ? "application/gpx+xml; charset=utf-8" : "application/geo+json; charset=utf-8";
  out.name = ExportName(rq.sessionDir, std::string(), gpx ? "contacts.gpx" : "contacts.geojson", rq.range, counts.simulated);
  out.body = gpx ? c2::ContactsGpx(v, "HydroBridge") : c2::ContactsGeoJson(v, "HydroBridge " + rq.hbVersion);
  return true;
}

bool BuildSoundings(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  std::vector<std::string> files;
  if (rq.log.empty()) {
    if (!service::FindJournals(rq.sessionDir, files, err)) return false;
  } else {
    bool sim = false;
    files.push_back(SonarFile(rq.sessionDir, rq.log, kSoundings, sim));
    if (files.front().empty()) {
      err = Format(Tr("journal inconnu : {0}"), {rq.log});
      return false;
    }
  }
  std::vector<model::Sounding> all;
  std::vector<service::JournalFile> heads;
  if (!service::ReadSoundings(files, all, heads, err)) return false;
  service::CsvOptions o;
  o.includeRejected = rq.includeRejected;
  o.fromUs = rq.range.fromUs;
  o.toUs = rq.range.toUs;
  service::CsvResult r;
  out.body = service::CsvText(all, heads, o, r);
  if (!r.written) {
    err = rq.range.whole() ? Tr("aucune sonde à écrire") : Tr("aucune sonde dans cet intervalle");
    return false;
  }
  counts.written = r.written;
  counts.rejectedLeft = r.rejectedLeft;
  counts.simulated = r.simulated;
  out.contentType = "text/csv; charset=utf-8";
  out.name = ExportName(rq.sessionDir, rq.log, "sondes.csv", rq.range, r.simulated);
  return true;
}

// Classes de fond (T19i, A-VALIDER Q73 k) : GeoTIFF (une maille par pixel) ou légende CSV
std::string ClassesKey(const service::SeabedLayer& l) { return l.file.substr(0, l.file.find_first_of("_.", 6)); }

std::string CsvField(const std::string& s) {
  if (s.find_first_of(",\"") == std::string::npos) return s;
  std::string o = "\"";
  for (char c : s) o += c == '"' ? std::string("\"\"") : std::string(1, c);
  return o + "\"";
}

bool BuildClasses(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  service::SeabedFile f;
  if (!service::LoadSeabed(rq.sessionDir, f, err)) return false;
  const auto it = std::find_if(f.layers.begin(), f.layers.end(), [&](const auto& l) { return ClassesKey(l) == rq.log; });
  if (it == f.layers.end()) {
    err = Tr("aucune classe de fond dans cette session");
    return false;
  }
  const service::SeabedLayer& l = *it;
  counts.simulated = f.simulated;
  counts.written = l.classes.size();
  const bool tif = rq.product == "classes_tif";
  out.name = ExportName(rq.sessionDir, l.file.substr(0, l.file.find_first_of("_.", 6)), tif ? "classes.tif" : "classes.csv",
                        ExportRange(), counts.simulated);
  if (tif) {
    if (!util::ReadWholeFile((util::U8Path(rq.sessionDir) / "sonar" / util::U8Path(l.file)).u8string(), out.body) ||
        util::Sha256::OfString(out.body) != l.sha256) {
      err = Tr("lecture impossible");
      return false;
    }
    out.contentType = "image/tiff";
    return true;
  }
  // même forme que le CSV des sondes : virgule, point décimal ; commentaires en tête
  std::string b = "\xEF\xBB\xBF";
  if (f.simulated) b += "# SIMULATION\r\n";
  b += "# " + service::SeabedCaution() + "\r\n# " + service::SeabedLayerLabel(l) + "\r\n";
  b += "class,name,level_db,area_m2\r\n";
  char n[64];
  for (size_t k = 0; k < l.classes.size(); ++k) {
    std::snprintf(n, sizeof n, ",%.2f,%.0f\r\n", l.classes[k].levelDb, l.classes[k].areaM2);
    b += std::to_string(k + 1) + "," + CsvField(service::SeabedClassName(l, static_cast<int>(k) + 1)) + n;
  }
  std::snprintf(n, sizeof n, ",,%.0f\r\n", static_cast<double>(l.unknown) * service::kSeabedCellM * service::kSeabedCellM);
  b += "255," + service::SeabedClassName(l, 255) + n;
  out.body = std::move(b);
  out.contentType = "text/csv; charset=utf-8";
  return true;
}

bool BuildMosaic(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  const std::string f = SonarFile(rq.sessionDir, rq.log, kMosaic, counts.simulated);
  if (rq.log.empty() || f.empty()) {
    err = Tr("aucune mosaïque : hydrobridge sonar --mosaique");
    return false;
  }
  if (!util::ReadWholeFile(f, out.body)) {
    err = Tr("lecture impossible");
    return false;
  }
  counts.written = 1;
  out.contentType = "image/tiff";
  out.name = ExportName(rq.sessionDir, rq.log, "mosaique.tif", ExportRange(), counts.simulated);
  return true;
}

}  // namespace

std::string RangeSuffix(const ExportRange& r) {
  if (r.whole()) return std::string();
  return "_" + (r.fromUs == ExportRange::kFirst ? std::string("debut") : util::CompactUtc(r.fromUs)) + "-" +
         (r.toUs == ExportRange::kLast ? std::string("fin") : util::CompactUtc(r.toUs));
}

std::string ExportName(const std::string& sessionDir, const std::string& log, const std::string& tail,
                       const ExportRange& range, bool simulated) {
  const size_t dot = tail.find('.');
  const std::string n = util::U8Path(sessionDir).filename().u8string() + (log.empty() ? "" : "_" + log) + "_" +
                        tail.substr(0, dot) + RangeSuffix(range) + tail.substr(dot);
  return simulated ? util::SimulationName(n) : n;
}

std::string HidePath(std::string text, const std::string& sessionDir) {
  for (const std::string& d : {sessionDir, util::U8Path(sessionDir).u8string()})
    for (size_t p; !d.empty() && (p = text.find(d)) != std::string::npos;) {
      size_t n = d.size();
      if (p + n < text.size() && (text[p + n] == '/' || text[p + n] == '\\')) ++n;
      else return text.replace(p, d.size(), util::U8Path(sessionDir).filename().u8string());
      text.erase(p, n);
    }
  return text;
}

std::string SessionRegistry(const std::string& sessionDir) {
  const fs::path d = util::U8Path(sessionDir);
  for (const std::string& n : Names(d)) {
    if (!EndsWith(n, kRaw)) continue;
    io::RawReader r;  // un seul registre par session ; sommes du reste du brut non relues (long)
    std::vector<std::string> reg;
    if (r.open((d / util::U8Path(n)).u8string(), false) && r.attachments("registry.json", reg) && !reg.empty())
      return reg.back();
  }
  return std::string();
}

std::map<std::string, std::string> ExportSessions(const std::string& dataDir, const std::string& currentDir) {
  std::map<std::string, std::string> out;
  const auto add = [&out](const fs::path& d) {
    bool ok = util::FileSize((d / "contacts" / "contacts.json").u8string()) >= 0;
    for (const std::string& n : Names(d)) ok = ok || EndsWith(n, kHbj) || EndsWith(n, kRaw);
    if (!ok)
      for (const std::string& n : Names(d / "sonar")) ok = ok || EndsWith(n, kRecipe);
    if (ok) out[d.filename().u8string()] = d.u8string();
  };
  std::error_code ec, fe;
  if (!dataDir.empty())
    for (fs::directory_iterator it(util::U8Path(dataDir), ec), end; !ec && it != end; it.increment(ec))
      if (it->is_directory(fe)) add(it->path());
  if (!currentDir.empty()) add(util::U8Path(currentDir));
  return out;
}

std::vector<ExportItem> ListExports(const std::string& sessionDir, bool& simulated) {
  simulated = false;
  std::vector<ExportItem> v;
  const auto put = [&v](const char* product, const std::string& log, const std::string& reason) {
    v.push_back({product, log, reason});
  };
  std::vector<std::string> files;
  std::string e, noSoundings;
  service::JournalFile jf;
  if (!service::FindJournals(sessionDir, files, e)) {
    size_t n = 0;
    for (const std::string& f : Names(util::U8Path(sessionDir))) n += EndsWith(f, kHbj) ? 1 : 0;
    noSoundings = n ? Tr("plusieurs journaux de sondes dans la session") : Tr("aucune sonde enregistrée");
  } else if (!service::OpenJournal(files.front(), jf, e)) {
    noSoundings = HidePath(e, sessionDir);
  } else {
    simulated = jf.header.simulated;
  }
  put("soundings", "", noSoundings);
  const std::vector<std::string> names = Names(util::U8Path(sessionDir) / "sonar");
  for (const std::string& n : names)
    if (EndsWith(n, kSoundings)) put("soundings", LogOf(n, kSoundings), "");
  bool mosaic = false, recipe = !files.empty();
  for (const std::string& n : names) {
    recipe = recipe || EndsWith(n, kRecipe) || EndsWith(n, kSoundings);
    if (!EndsWith(n, kMosaic)) continue;
    put("mosaic", LogOf(n, kMosaic), "");
    mosaic = true;
  }
  if (!mosaic) put("mosaic", "", Tr("aucune mosaïque : hydrobridge sonar --mosaique"));
  service::SeabedFile seabed;
  const bool classes = service::LoadSeabed(sessionDir, seabed, e);
  for (const auto& l : seabed.layers)
    for (const char* p : {"classes_tif", "classes_csv"}) put(p, ClassesKey(l), "");
  if (seabed.layers.empty())
    for (const char* p : {"classes_tif", "classes_csv"}) put(p, "", classes ? Tr("aucune classe de fond dans cette session") : HidePath(e, sessionDir));
  service::ContactSet set;
  std::string noContact;
  if (!service::LoadContactSet(sessionDir, set, e)) noContact = HidePath(e, sessionDir);
  else if (set.contacts.empty()) noContact = Tr("aucun contact");
  put("contacts_gpx", "", noContact);
  put("contacts_geojson", "", noContact);
  put("recipes", "", recipe ? "" : Tr("aucune recette dans cette session"));
  put("csb", "", noSoundings);
  return v;
}

bool BuildExport(const ExportRequest& rq, ExportFile& out, ExportCounts& counts, std::string& err) {
  out = ExportFile();
  counts = ExportCounts();
  err.clear();
  bool ok = false;
  if (rq.product == "soundings") ok = BuildSoundings(rq, out, counts, err);
  else if (rq.product == "mosaic") ok = BuildMosaic(rq, out, counts, err);
  else if (rq.product == "classes_tif" || rq.product == "classes_csv") ok = BuildClasses(rq, out, counts, err);
  else if (rq.product == "contacts_gpx" || rq.product == "contacts_geojson") ok = BuildContacts(rq, out, counts, err);
  else if (rq.product == "recipes") ok = BuildRecipes(rq, out, counts, err);
  else err = Format(Tr("produit inconnu : {0}"), {rq.product});
  if (!ok) err = HidePath(err, rq.sessionDir);
  return ok;
}

}  // namespace hb::app
