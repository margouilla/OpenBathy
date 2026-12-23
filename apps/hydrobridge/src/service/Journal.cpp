// OpenBathy - HydroBridge : journaux de sondes .hbj relus (inspection, export CSV)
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

#include "service/Journal.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Time.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace hb::service {

namespace fs = std::filesystem;
namespace model = bathycore::model;
using bathycore::util::Format;
using bathycore::util::Json;
using bathycore::util::Tr;

namespace {

const std::string kHbj = ".hbj";

bool EndsWith(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

std::string Num(double v, const char* fmt) {
  if (!std::isfinite(v)) return std::string();
  char b[64];
  std::snprintf(b, sizeof b, fmt, v);
  return b;
}

}  // namespace

std::string IsoUtcUs(int64_t us) { return bathycore::util::IsoUtc(us, 6); }

std::string TextUtcNs(int64_t ns) {
  std::string t = bathycore::util::IsoUtc(ns / 1000, 0);  // « 2026-11-30T18:28:31Z »
  const size_t k = t.find('T');
  t[k] = ' ';
  t.pop_back();
  return t + " UTC";
}

bool FindJournals(const std::string& path, std::vector<std::string>& files, std::string& err) {
  files.clear();
  std::error_code ec;
  const fs::path p = bathycore::util::U8Path(path);
  if (fs::is_regular_file(p, ec)) {
    if (!EndsWith(path, kHbj)) {
      err = Format(Tr("pas un journal de sondes (.hbj) : {0}"), {path});
      return false;
    }
    files = model::HbjWithFollowers(path);
    return true;
  }
  if (!fs::is_directory(p, ec)) {
    err = Format(Tr("introuvable : {0}"), {path});
    return false;
  }
  std::vector<std::string> firsts;
  for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const std::string n = it->path().filename().u8string();
    if (EndsWith(n, kHbj) && !model::IsHbjFollower(n)) firsts.push_back(it->path().u8string());
  }
  std::sort(firsts.begin(), firsts.end());
  if (firsts.empty()) {
    err = Format(Tr("aucun journal de sondes (.hbj) dans {0}"), {path});
    return false;
  }
  if (firsts.size() > 1) {
    err = Format(Tr("plusieurs journaux de sondes dans {0} : donnez le fichier .hbj voulu"), {path});
    return false;
  }
  files = model::HbjWithFollowers(firsts.front());
  return true;
}

bool OpenJournal(const std::string& path, JournalFile& out, std::string& err) {
  out = JournalFile();
  model::HbjReader r;
  std::string e;
  if (!r.open(path, e)) {
    err = Format(Tr("journal illisible : {0} : {1}"), {path, e});
    return false;
  }
  out.path = path;
  out.header = r.header();
  out.count = r.count();
  bathycore::util::Uuid u;
  u.bytes = out.header.session;
  out.session = u.str();
  Json j;
  if (Json::Parse(out.header.json, j, e)) {
    out.recipe = j["recipe"].str();
    out.datum = j["datum"].str();
    for (const auto& s : j["streams"].items()) out.streams[static_cast<int>(s["id"].integer(0))] = s["sensor"].str();
  }
  return true;
}

bool ReadSoundings(const std::vector<std::string>& files, std::vector<model::Sounding>& out,
                   std::vector<JournalFile>& headers, std::string& err) {
  out.clear();
  headers.clear();
  for (const auto& f : files) {
    JournalFile jf;
    if (!OpenJournal(f, jf, err)) return false;
    if (!headers.empty() && jf.session != headers.front().session) {
      err = Format(Tr("journaux de sessions différentes : {0}"), {f});
      return false;
    }
    model::HbjReader r;
    std::string e;
    std::vector<model::Sounding> part;
    if (!r.open(f, e) || !r.read(0, static_cast<size_t>(r.count()), part, e)) {
      err = Format(Tr("journal illisible : {0} : {1}"), {f, e});
      return false;
    }
    out.insert(out.end(), part.begin(), part.end());
    headers.push_back(jf);
  }
  std::stable_sort(out.begin(), out.end(), [](const model::Sounding& a, const model::Sounding& b) {
    return a.t_us != b.t_us ? a.t_us < b.t_us : a.stream < b.stream;
  });
  return true;
}

std::string DepthReference(const JournalFile& j) {
  if (!j.header.zrefDatum) return "surface";
  return j.datum.empty() ? std::string("datum") : j.datum;
}

bool AnySimulated(const std::vector<JournalFile>& headers, const std::vector<model::Sounding>& all) {
  for (const auto& h : headers)
    if (h.header.simulated) return true;
  for (const auto& s : all)
    if (s.simulated) return true;
  return false;
}

std::string CsvHeader() {
  // thu_m en dernière colonne (A-VALIDER Q40 b) : les numéros des autres colonnes ne changent pas
  return "time_utc,lat,lon,z_m,zref,quality,simulated,dead_reckoning,fix,tvu_m,stream,chan,f_khz,bi_db,e1,e2,thu_m";
}

std::string CsvLine(const model::Sounding& s, const std::string& datum, bool headerSimulated) {
  static const char* const kQuality[] = {"valid", "doubtful", "rejected", "interpolated"};
  std::string l = IsoUtcUs(s.t_us);
  l += ',' + Num(s.lat, "%.8f") + ',' + Num(s.lon, "%.8f") + ',' + Num(s.z, "%.3f") + ',';
  l += datum.empty() ? std::string("surface") : datum;
  l += ',';
  l += kQuality[static_cast<int>(s.state) & 3];
  l += (s.simulated || headerSimulated) ? ",1" : ",0";
  l += s.deadReckoning ? ",1," : ",0,";
  if (s.fix != model::kFixUnknown) l += std::to_string(s.fix);
  l += ',' + Num(s.tvu, "%.3f") + ',' + std::to_string(s.stream) + ',';
  if (s.chan != model::kChanUnknown) l += std::to_string(s.chan);
  l += ',';
  if (s.f_khz != model::kFkhzUnknown) l += std::to_string(s.f_khz);
  l += ',' + Num(s.bi, "%.2f") + ',' + Num(s.e1, "%.6g") + ',' + Num(s.e2, "%.6g") + ',' + Num(s.thu, "%.3f");
  return l;
}

std::string CsvText(const std::vector<model::Sounding>& all, const std::vector<JournalFile>& headers,
                    const CsvOptions& o, CsvResult& result) {
  result = CsvResult();
  result.simulated = AnySimulated(headers, all);
  // une seule référence par session (entête du premier journal)
  const std::string datum = headers.empty() ? std::string() : DepthReference(headers.front());
  const bool headSim = !headers.empty() && headers.front().header.simulated;
  std::string text = CsvHeader() + "\n";
  text.reserve(all.size() * 120 + 128);
  for (const auto& s : all) {
    if (s.t_us < o.fromUs || s.t_us > o.toUs) continue;
    if (s.state == model::SoundingState::Rejected && !o.includeRejected) {
      ++result.rejectedLeft;
      continue;
    }
    text += CsvLine(s, datum, headSim);
    text += '\n';
    ++result.written;
  }
  return text;
}

bool ExportCsv(const std::vector<std::string>& files, const std::string& output, const CsvOptions& o, bool replace,
               CsvResult& result, std::string& err) {
  result = CsvResult();
  std::vector<model::Sounding> all;
  std::vector<JournalFile> heads;
  if (!ReadSoundings(files, all, heads, err)) return false;
  std::string path = output;
  if (path.empty()) {
    const std::string& f = files.front();
    path = f.substr(0, f.size() - kHbj.size()) + ".csv";
  }
  if (AnySimulated(heads, all)) path = bathycore::util::SimulationName(path);
  std::error_code ec;
  if (fs::exists(bathycore::util::U8Path(path), ec) && !replace) {
    err = Format(Tr("le fichier existe déjà : {0} (--remplacer pour le remplacer)"), {path});
    return false;
  }
  const std::string text = CsvText(all, heads, o, result);
  if (!bathycore::util::WriteFileReplace(path, text, err)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {path, err});
    return false;
  }
  result.path = path;
  return true;
}

}  // namespace hb::service
