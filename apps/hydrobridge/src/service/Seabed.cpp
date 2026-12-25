// OpenBathy - HydroBridge : classes de fond d'une session (T19i, A-VALIDER Q73)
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
#include "service/Seabed.h"

#include "service/Imagery.h"
#include "service/SonarRecipe.h"

#include "bathycore/geo/GeoTiffWriter.h"
#include "bathycore/sonar/SeabedClasses.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/JsonWriter.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>

namespace hb::service {

namespace fs = std::filesystem;
namespace sonar = bathycore::sonar;
namespace util = bathycore::util;
using util::Format;
using util::Json;
using util::JsonWriter;
using util::Tr;

namespace {
constexpr const char* kFormat = "hydrobridge-classes/1";
constexpr size_t kMaxJumps = 5;  // avertissements de saut par couche

fs::path SonarDir(const std::string& sessionDir) { return util::U8Path(sessionDir) / "sonar"; }

// Résultat rangé dans `dir` ; vide : aucun
std::string FindFile(const fs::path& dir) {
  std::string found;
  std::error_code ec;
  const std::string suf = kSeabedSuffix;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string n = it->path().filename().u8string();
    if (n.size() > suf.size() && n.compare(n.size() - suf.size(), suf.size(), suf) == 0 &&
        (found.empty() || it->path().u8string() < found))
      found = it->path().u8string();
  }
  return found;
}

std::string CleanName(const std::string& s) {
  std::string o;
  size_t chars = 0;
  for (char ch : s) {
    const unsigned char u = static_cast<unsigned char>(ch);
    if (u < 0x20 || u == 0x7f) continue;
    if ((u & 0xC0) != 0x80 && ++chars > 40) break;  // jamais coupé au milieu d'un caractère UTF-8
    o += ch;
  }
  const size_t a = o.find_first_not_of(' '), b = o.find_last_not_of(' ');
  return a == std::string::npos ? std::string() : o.substr(a, b - a + 1);
}

bool LoadFrom(const std::string& path, SeabedFile& out, std::string& err) {
  out = SeabedFile();
  std::string text, e;
  Json j;
  if (!util::ReadWholeFile(path, text) || !Json::Parse(text, j, e) || j["format"].str() != kFormat) {
    err = Format(Tr("classes de fond illisibles : {0}"), {util::U8Path(path).filename().u8string()});
    return false;
  }
  out.session = j["session"].str();
  out.simulated = j["simulated"].boolean();
  out.classes = static_cast<int>(j["classes"].integer(4));
  for (const Json& x : j["logs"].items()) out.logs.push_back(x.str());
  for (const Json& x : j["skipped"].items()) out.skipped.push_back({x["log"].str(), x["code"].str(), x["text"].str(), x["sample_m"].num(0)});
  for (const auto& kv : j["kept_names"].members())
    for (const Json& n : kv.second.items()) out.kept[kv.first].push_back(n.str());
  for (const Json& x : j["layers"].items()) {
    SeabedLayer l;
    l.id = x["id"].str();
    l.file = x["file"].str();
    l.sha256 = x["sha256"].str();
    l.source = x["source"].str();
    l.device = x["device"].str();
    l.key = x["key"].str();
    l.fKHz = x["f_khz"].num(0);
    l.rangeM = x["range_m"].num(0);
    for (const Json& f : x["log_files"].items()) l.files.push_back(f.str());
    l.t0 = static_cast<int64_t>(x["t0_us"].integer(-1));
    l.t1 = static_cast<int64_t>(x["t1_us"].integer(-1));
    l.cells = static_cast<uint64_t>(x["cells"].integer(0));
    l.unknown = static_cast<uint64_t>(x["undetermined"].integer(0));
    for (const Json& c : x["classes"].items()) l.classes.push_back({c["name"].str(), c["level_db"].num(0), c["area_m2"].num(0), c["texture"].str()});
    for (const Json& w : x["warnings"].items())
      l.warnings.push_back({w["code"].str(), static_cast<int64_t>(w["t_us"].integer(-1)), w["log"].str()});
    if (l.id.empty() || l.file.find_first_of("/\\") != std::string::npos) continue;
    out.layers.push_back(std::move(l));
  }
  return true;
}

std::string TextOf(const SeabedFile& f, const std::string& hbVersion) {
  JsonWriter w;
  w.beginObject().key("format").value(kFormat).key("hydrobridge").value(hbVersion);
  w.key("session").value(f.session).key("simulated").value(f.simulated);
  w.key("caution").value("Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement "
                         "ou une image.");
  w.key("classes").value(f.classes).key("cell_m").value(kSeabedCellM);
  w.key("logs").beginArray();
  for (const auto& l : f.logs) w.value(l);
  w.endArray().key("skipped").beginArray();
  for (const auto& s : f.skipped)
    w.beginObject().key("log").value(s.log).key("code").value(s.code).key("text").value(s.text).key("sample_m").value(s.sampleM).endObject();
  w.endArray().key("layers").beginArray();
  for (const auto& l : f.layers) {
    w.beginObject().key("id").value(l.id).key("file").value(l.file).key("sha256").value(l.sha256);
    w.key("source").value(l.source).key("device").value(l.device).key("key").value(l.key);
    w.key("f_khz").value(l.fKHz).key("range_m").value(l.rangeM).key("log_files").beginArray();
    for (const auto& x : l.files) w.value(x);
    w.endArray().key("t0_us").value(l.t0).key("t1_us").value(l.t1);
    w.key("cells").value(l.cells).key("undetermined").value(l.unknown).key("classes").beginArray();
    for (const auto& c : l.classes)
      w.beginObject().key("name").value(c.name).key("level_db").value(c.levelDb).key("area_m2").value(c.areaM2).key("texture").value(c.texture).endObject();
    w.endArray().key("warnings").beginArray();
    for (const auto& x : l.warnings)
      w.beginObject().key("code").value(x.code).key("t_us").value(x.tUs).key("log").value(x.log).endObject();
    w.endArray().endObject();
  }
  w.endArray().key("kept_names").beginObject();
  for (const auto& kv : f.kept) {
    w.key(kv.first).beginArray();
    for (const auto& n : kv.second) w.value(n);
    w.endArray();
  }
  w.endObject().endObject();
  return w.str() + "\n";
}

bool Write(const std::string& path, const std::string& data, std::string& err) {
  std::string e;
  if (util::WriteFileReplace(path, data, e)) return true;
  err = Format(Tr("écriture impossible de {0} : {1}"), {path, e});
  return false;
}

// Un calcul et un renommage n'écrivent jamais en même temps (page et autres pages)
std::mutex& FileMutex() {
  static std::mutex m;
  return m;
}

std::string Num(double v, int digits) {
  char b[32];
  std::snprintf(b, sizeof b, "%.*f", digits, v);
  return b;
}
}  // namespace

std::string SeabedCoarseText(double sampleM) {
  std::string cm = Num(sampleM * 100.0, 1);
  std::replace(cm.begin(), cm.end(), '.', Tr(",")[0]);  // séparateur décimal de la langue
  return Format(Tr("Échantillons trop espacés ({0} cm) pour classer le fond"), {cm});
}

std::string SeabedCaution() {
  return Tr("Classes d'écho, non vérifiées : ce n'est pas une nature de fond. À confirmer par un prélèvement ou une image.");
}

std::string SeabedClassName(const SeabedLayer& l, int n) {
  if (n < 1 || n > static_cast<int>(l.classes.size())) return Tr("Indéterminé");
  const std::string& s = l.classes[static_cast<size_t>(n - 1)].name;
  return s.empty() ? Format(Tr("Classe {0}"), {std::to_string(n)}) : s;
}

std::string SeabedLayerLabel(const SeabedLayer& l) {
  std::string s = l.device;
  if (l.fKHz > 0) s += ", " + Num(l.fKHz, 0) + " kHz";
  if (l.rangeM > 0) s += ", " + Num(l.rangeM, 0) + " m";
  return s;
}

bool LoadSeabed(const std::string& sessionDir, SeabedFile& out, std::string& err) {
  const std::string path = FindFile(SonarDir(sessionDir));
  if (path.empty()) {
    out = SeabedFile();
    return true;
  }
  return LoadFrom(path, out, err);
}

bool RenameSeabed(const std::string& sessionDir, const std::string& layer, const std::vector<std::string>& names,
                  std::string& err) {
  std::lock_guard<std::mutex> lk(FileMutex());
  const std::string path = FindFile(SonarDir(sessionDir));
  SeabedFile f;
  if (!path.empty() && !LoadFrom(path, f, err)) return false;
  for (SeabedLayer& l : f.layers) {
    if (l.id != layer || names.size() != l.classes.size()) continue;
    std::vector<std::string>& kept = f.kept[l.key];
    kept.clear();
    for (size_t k = 0; k < names.size(); ++k) {
      l.classes[k].name = CleanName(names[k]);
      kept.push_back(l.classes[k].name);
    }
    std::string text, e;
    Json j;
    if (util::ReadWholeFile(path, text)) Json::Parse(text, j, e);
    return Write(path, TextOf(f, j["hydrobridge"].str()), err);
  }
  err = Tr("ces classes ont été recalculées : noms non enregistrés");
  return false;
}

bool RunSeabed(const SeabedRequest& rq, SeabedFile& out, std::string& err, const std::function<void(double)>& progress,
               const std::atomic<bool>* stop) {
  out = SeabedFile();
  out.classes = std::min(sonar::kSeabedMaxClasses, std::max(sonar::kSeabedMinClasses, rq.classes));
  std::vector<sonar::TrackPoint> track;
  bool wantTrack = false;
  std::vector<sonar::TimeAlignResult> align(rq.logs.size());
  for (size_t k = 0; k < rq.logs.size(); ++k) {
    const Json& j = rq.logs[k].recipe;
    sonar::TimeAlignOptions to;
    if (!ParseSonarAlignment(j, align[k], to)) {
      err = Format(Tr("recette illisible : {0}"), {rq.logs[k].id});
      return false;
    }
    wantTrack = wantTrack || align[k].hbNavigation;
    out.session = j["session"].str();
    out.simulated = out.simulated || j["simulated"].boolean();
    out.logs.push_back(rq.logs[k].id);
  }
  if (wantTrack && (!rq.track || !rq.track(track, err))) return false;
  if (progress) progress(20);

  // niveaux de chaque journal, puis groupes comparables
  struct Read { sonar::SeabedLevels levels; size_t log; };
  std::vector<Read> reads;
  for (size_t k = 0; k < rq.logs.size(); ++k) {
    const SeabedLogInput& in = rq.logs[k];
    sonar::SeabedReadOptions o;
    std::unique_ptr<sonar::PingNavigation> nav;
    if (align[k].hbNavigation) {
      nav = std::make_unique<sonar::TrackNavigation>(track, align[k]);
      std::string source;
      SonarRecipeLever(in.recipe, o.side.lever, source);
      o.side.autoOffset = false;
      o.side.nav = nav.get();
    }
    std::vector<sonar::SeabedLevels> v;
    double sample = 0;
    std::string e;
    const double p0 = 20.0 + 70.0 * static_cast<double>(k) / static_cast<double>(rq.logs.size());
    const auto step = [&](float f) { if (progress) progress(p0 + 70.0 * f / static_cast<double>(rq.logs.size())); };
    const sonar::SeabedReadStatus st = sonar::ReadSeabedLevels(in.path, o, v, sample, e, step, stop);
    if (stop && *stop) {
      err = Tr("calcul interrompu");
      return false;
    }
    switch (st) {
      case sonar::SeabedReadStatus::kOk: break;
      case sonar::SeabedReadStatus::kCoarse: out.skipped.push_back({in.file, "coarse", SeabedCoarseText(sample), sample}); break;
      case sonar::SeabedReadStatus::kNoData:
        out.skipped.push_back({in.file, "no_data", Tr("ni sonar latéral ni sondeur utilisable pour classer le fond"), 0});
        break;
      case sonar::SeabedReadStatus::kError: out.skipped.push_back({in.file, "error", e, 0}); break;
    }
    for (auto& l : v) reads.push_back({std::move(l), k});
  }
  std::vector<std::vector<size_t>> groups;
  for (size_t i = 0; i < reads.size(); ++i) {
    auto g = std::find_if(groups.begin(), groups.end(),
                          [&](const std::vector<size_t>& x) { return sonar::SameSeabedGroup(reads[x[0]].levels, reads[i].levels); });
    if (g == groups.end()) groups.push_back({i});
    else g->push_back(i);
  }

  std::vector<std::string> images;
  for (const auto& g : groups) {
    const sonar::SeabedLevels& first = reads[g[0]].levels;
    std::vector<const sonar::SeabedLevels*> set;
    SeabedLayer l;
    std::vector<std::string> shas;
    for (size_t i : g) {
      const sonar::SeabedLevels& lv = reads[i].levels;
      const SeabedLogInput& in = rq.logs[reads[i].log];
      const sonar::TimeAlignResult& al = align[reads[i].log];
      const auto gnss = [&al](int64_t t) {  // heure du journal → heure GNSS (recette « sonar »)
        return al.hbNavigation ? t + static_cast<int64_t>(std::llround(al.offsetS * 1e6 + al.driftPpm * 1e-6 * static_cast<double>(t - al.refUs))) : t;
      };
      set.push_back(&lv);
      if (l.files.empty() || l.files.back() != in.file) {
        l.files.push_back(in.file);
        shas.push_back(in.recipe["log"]["sha256"].str());
      }
      if (in.recipe["log"]["date_known"].boolean() && !lv.pings.empty()) {
        const int64_t a = gnss(lv.pings.front().logUs), b = gnss(lv.pings.back().logUs);
        l.t0 = l.t0 < 0 ? a : std::min(l.t0, a);
        l.t1 = std::max(l.t1, b);
      }
      for (size_t n = 0; n < lv.jumpsUs.size() && l.warnings.size() < kMaxJumps; ++n)
        l.warnings.push_back({"jump", gnss(lv.jumpsUs[n]), in.file});
      if (lv.source == sonar::SeabedSource::kSounder && lv.sampleM > sonar::SeabedReadOptions().warnSampleM)
        l.warnings.push_back({"deep", -1, in.file});
    }
    sonar::SeabedMapOptions mo;
    mo.classes = out.classes;
    mo.cellM = kSeabedCellM;
    sonar::SeabedMap m;
    std::string e;
    if (!sonar::ClassifySeabed(set, mo, m, e, stop)) {
      if (stop && *stop) {
        err = Tr("calcul interrompu");
        return false;
      }
      for (const auto& f : l.files) out.skipped.push_back({f, "error", e, 0});
      continue;
    }
    if (m.uniform()) l.warnings.push_back({"uniform", -1, ""});
    if (m.depthVaries()) l.warnings.push_back({"depths", -1, ""});
    l.source = sonar::SeabedSourceKey(first.source);
    l.device = first.device;
    l.fKHz = first.fKHz;
    l.rangeM = first.rangeM;
    l.id = StableUuid("hydrobridge/classes/" + out.session + "/" + l.source + "/" + SeabedLayerLabel(l));
    std::sort(shas.begin(), shas.end());
    // « t1 » : classes avec la texture (Q75) ; les noms donnés aux classes du niveau seul ne leur sont pas repris
    std::string key = l.id + "/" + std::to_string(out.classes) + (first.source == sonar::SeabedSource::kSideScan ? "/t1" : "");
    for (const auto& s : shas) key += "/" + s;
    l.key = util::Sha256::OfString(key).substr(0, 16);
    l.cells = m.cells;
    l.unknown = m.unknown;
    for (const auto& c : m.classes) l.classes.push_back({std::string(), c.levelDb, c.areaM2, sonar::SeabedTextureKey(c.texture)});
    m.raster.description = std::string(out.simulated ? "SIMULATION. " : "") + "Classes d'echo, non verifiees : ce n'est pas "
                           "une nature de fond. 1 = echo le plus faible, 255 = indetermine, 0 = sans donnee.";
    std::string bytes;
    if (!bathycore::geo::EncodeGeoTiff8(m.raster, bytes, err)) return false;
    l.sha256 = util::Sha256::OfString(bytes);
    l.file = "fonds_" + std::to_string(out.layers.size() + 1) + (out.simulated ? "_SIMULATION" : "") + ".classes.tif";
    out.layers.push_back(std::move(l));
    images.push_back(std::move(bytes));
  }
  if (out.layers.empty()) {
    err = Tr("aucun journal à classer");
    for (const auto& s : out.skipped) err += " ; " + s.log + " : " + s.text;
    return false;
  }

  // écriture : images, puis description ; noms déjà donnés à ces journaux repris
  std::lock_guard<std::mutex> lk(FileMutex());
  const fs::path dir = rq.outDir.empty() ? SonarDir(rq.sessionDir) : util::U8Path(rq.outDir);
  const std::string oldPath = FindFile(dir);
  SeabedFile old;
  if (!oldPath.empty() && !LoadFrom(oldPath, old, err)) return false;
  if (old.session == out.session) out.kept = old.kept;
  for (auto& l : out.layers) {
    const auto it = out.kept.find(l.key);
    for (size_t k = 0; it != out.kept.end() && k < l.classes.size() && k < it->second.size(); ++k) l.classes[k].name = it->second[k];
  }
  const std::string path = (dir / util::U8Path(std::string("fonds") + (out.simulated ? "_SIMULATION" : "") + kSeabedSuffix)).u8string();
  for (size_t k = 0; k < images.size(); ++k)
    if (!Write((dir / util::U8Path(out.layers[k].file)).u8string(), images[k], err)) return false;
  if (!Write(path, TextOf(out, rq.hbVersion), err)) return false;
  // images du calcul précédent qui ne servent plus
  std::error_code ec;
  for (const auto& l : old.layers)
    if (std::none_of(out.layers.begin(), out.layers.end(), [&](const SeabedLayer& x) { return x.file == l.file; }))
      fs::remove(dir / util::U8Path(l.file), ec);
  if (!oldPath.empty() && oldPath != path) fs::remove(util::U8Path(oldPath), ec);
  if (progress) progress(100);
  return true;
}

bool SeabedWorker::start(const std::string& sessionDir,
                         std::function<bool(std::string&, const std::function<void(double)>&, const std::atomic<bool>*)> work,
                         std::function<void()> done) {
  std::lock_guard<std::mutex> lk(m_);
  if (st_.running || stop_) return false;
  if (th_.joinable()) th_.join();  // calcul précédent fini
  st_ = State();
  st_.running = true;
  st_.sessionDir = sessionDir;
  th_ = std::thread([this, work = std::move(work), done = std::move(done)] {
    std::string err;
    const bool ok = work(err, [this](double p) {
      std::lock_guard<std::mutex> g(m_);
      st_.percent = p;
    }, &stop_);
    if (!stop_ && done) done();
    std::lock_guard<std::mutex> g(m_);
    st_.running = false;
    st_.error = ok ? std::string() : err;
  });
  return true;
}

SeabedWorker::State SeabedWorker::state() const {
  std::lock_guard<std::mutex> lk(m_);
  return st_;
}

void SeabedWorker::stop() {
  stop_ = true;
  std::thread t;
  {
    std::lock_guard<std::mutex> lk(m_);
    t.swap(th_);
  }
  if (t.joinable()) t.join();
}

}  // namespace hb::service
