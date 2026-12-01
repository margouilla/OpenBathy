// OpenBathy - HydroBridge : journaux de sondes .hbj vus par la ligne de commande (inspection, export CSV)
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

#include "cli/Journal.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Text.h"
#include "bathycore/util/Uuid.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace hb::cli {

namespace fs = std::filesystem;
namespace model = bathycore::model;
using bathycore::util::Format;
using bathycore::util::Json;
using bathycore::util::Tr;

namespace {

const std::string kHbj = ".hbj";
const std::string kSim = "_SIMULATION";

bool EndsWith(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

// Jour civil d'un nombre de jours depuis 1970-01-01 (calendrier grégorien proleptique)
void CivilFromDays(int64_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int>(static_cast<int64_t>(yoe) + era * 400 + (m <= 2 ? 1 : 0));
}

void Split(int64_t us, int& y, unsigned& mo, unsigned& d, int& h, int& mi, int& s, int64_t& frac) {
  int64_t sec = us / 1000000;
  frac = us % 1000000;
  if (frac < 0) {
    frac += 1000000;
    --sec;
  }
  int64_t days = sec / 86400;
  int64_t rem = sec % 86400;
  if (rem < 0) {
    rem += 86400;
    --days;
  }
  CivilFromDays(days, y, mo, d);
  h = static_cast<int>(rem / 3600);
  mi = static_cast<int>(rem / 60 % 60);
  s = static_cast<int>(rem % 60);
}

std::string Num(double v, const char* fmt) {
  if (!std::isfinite(v)) return std::string();
  char b[64];
  std::snprintf(b, sizeof b, fmt, v);
  return b;
}

// Suivants d'un journal : « x.hbj » → « x_2.hbj », « x_3.hbj »… tant qu'ils existent
std::vector<std::string> WithFollowers(const std::string& first) {
  std::vector<std::string> v{first};
  const std::string base = first.substr(0, first.size() - kHbj.size());
  std::error_code ec;
  for (int n = 2;; ++n) {
    const std::string p = base + "_" + std::to_string(n) + kHbj;
    if (!fs::is_regular_file(bathycore::util::U8Path(p), ec)) break;
    v.push_back(p);
  }
  return v;
}

// « …_<chiffres>.hbj » : journal suivant d'une session
bool IsFollower(const std::string& name) {
  if (!EndsWith(name, kHbj)) return false;
  const std::string b = name.substr(0, name.size() - kHbj.size());
  const size_t u = b.rfind('_');
  if (u == std::string::npos || u + 1 >= b.size()) return false;
  for (size_t i = u + 1; i < b.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

}  // namespace

std::string IsoUtcUs(int64_t us) {
  int y, h, mi, s;
  unsigned mo, d;
  int64_t f;
  Split(us, y, mo, d, h, mi, s, f);
  char b[48];
  std::snprintf(b, sizeof b, "%04d-%02u-%02uT%02d:%02d:%02d.%06lldZ", y, mo, d, h, mi, s, static_cast<long long>(f));
  return b;
}

std::string TextUtcNs(int64_t ns) {
  int y, h, mi, s;
  unsigned mo, d;
  int64_t f;
  Split(ns / 1000, y, mo, d, h, mi, s, f);
  char b[48];
  std::snprintf(b, sizeof b, "%04d-%02u-%02u %02d:%02d:%02d UTC", y, mo, d, h, mi, s);
  return b;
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
    files = WithFollowers(path);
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
    if (EndsWith(n, kHbj) && !IsFollower(n)) firsts.push_back(it->path().u8string());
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
  files = WithFollowers(firsts.front());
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

std::string SimulationName(const std::string& path) {
  const fs::path p = bathycore::util::U8Path(path);
  const std::string stem = p.stem().u8string();
  if (EndsWith(stem, kSim)) return path;
  fs::path q = p;
  q.replace_filename(bathycore::util::U8Path(stem + kSim + p.extension().u8string()));
  return q.u8string();
}

std::string CsvHeader() {
  return "time_utc,lat,lon,z_m,zref,quality,simulated,dead_reckoning,fix,tvu_m,stream,chan,f_khz,bi_db,e1,e2";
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
  l += ',' + Num(s.bi, "%.2f") + ',' + Num(s.e1, "%.6g") + ',' + Num(s.e2, "%.6g");
  return l;
}

bool ExportCsv(const std::vector<std::string>& files, const std::string& output, bool includeRejected, bool replace,
               CsvResult& result, std::string& err) {
  result = CsvResult();
  std::vector<model::Sounding> all;
  std::vector<JournalFile> heads;
  if (!ReadSoundings(files, all, heads, err)) return false;
  bool sim = false;
  for (const auto& h : heads) sim = sim || h.header.simulated;
  for (const auto& s : all) sim = sim || s.simulated;
  std::string path = output;
  if (path.empty()) {
    const std::string& f = files.front();
    path = f.substr(0, f.size() - kHbj.size()) + ".csv";
  }
  if (sim) path = SimulationName(path);
  std::error_code ec;
  if (fs::exists(bathycore::util::U8Path(path), ec) && !replace) {
    err = Format(Tr("le fichier existe déjà : {0} (--remplacer pour le remplacer)"), {path});
    return false;
  }
  // une seule référence par session (entête du premier journal)
  const JournalFile& h0 = heads.front();
  const std::string datum =
      h0.header.zrefDatum ? (h0.datum.empty() ? std::string("datum") : h0.datum) : std::string();
  const bool headSim = heads.front().header.simulated;
  std::string text = CsvHeader() + "\n";
  text.reserve(all.size() * 120 + 128);
  for (const auto& s : all) {
    if (s.state == model::SoundingState::Rejected && !includeRejected) {
      ++result.rejectedLeft;
      continue;
    }
    text += CsvLine(s, datum, headSim);
    text += '\n';
    ++result.written;
  }
  if (!bathycore::util::WriteFileReplace(path, text, err)) {
    err = Format(Tr("écriture impossible de {0} : {1}"), {path, err});
    return false;
  }
  result.path = path;
  result.simulated = sim;
  return true;
}

}  // namespace hb::cli
