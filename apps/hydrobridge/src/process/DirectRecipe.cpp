// OpenBathy - HydroBridge : recette « direct » (sondes en direct à partir des phrases NMEA 0183)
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

#include "process/DirectRecipe.h"

#include "decode/Nmea0183.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hb::process {

using bathycore::model::Sounding;
using bathycore::model::SoundingState;

namespace {
constexpr int64_t kKeepFixesNs = 120LL * 1000000000LL;  // positions gardées pour l'interpolation
constexpr int64_t kRateWindowNs = 10LL * 1000000000LL;
constexpr int64_t kNoTime = std::numeric_limits<int64_t>::min();
}  // namespace

DirectRecipe::DirectRecipe(const RecipeOptions& o, std::vector<RecipeSource> sources,
                           std::function<int64_t(int64_t)> utcNs)
    : o_(o), src_(std::move(sources)), utc_(std::move(utcNs)), simSource_(src_.size(), false) {}

double DirectRecipe::draft(int source, const std::string& talker, bool& known) const {
  known = false;
  if (source < 0 || source >= static_cast<int>(src_.size())) return 0;
  auto it = o_.transducerDepth.find(src_[source].name + "/" + talker);
  if (it == o_.transducerDepth.end()) it = o_.transducerDepth.find(src_[source].name);
  if (it == o_.transducerDepth.end()) return 0;
  known = true;
  return it->second;
}

void DirectRecipe::addStream(Sounder& s, int path) {
  RecipeStream r;
  r.id = static_cast<int>(streams_.size()) + 1;
  r.path = path == 1 ? "DPT" : "DBT";
  r.source = s.source;
  r.talker = s.talker;
  const std::string tr = s.source < static_cast<int>(src_.size()) ? src_[s.source].transport : std::string();
  r.sensor = "Sondeur " + s.talker + " (" + r.path + ", " + tr + ")";
  streams_.push_back(r);
  pending_.emplace_back();
  lastT_.push_back(kNoTime);
  recent_.emplace_back();
  s.stream = static_cast<int>(streams_.size()) - 1;
  s.path = path;
  changed_ = true;
}

void DirectRecipe::onSentence(int source, int64_t mono, std::string_view s) {
  if (source < 0 || source >= static_cast<int>(src_.size())) return;
  std::lock_guard<std::mutex> lk(m_);
  if (s.size() > 8 && s.compare(0, 8, "$PHBSIM,") == 0 && decode::NmeaChecksumOk(s)) {
    if (!simSource_[source]) changed_ = true;
    simSource_[source] = true;
    return;
  }
  decode::NmeaPositionReading pos;
  if (decode::NmeaPosition(s, pos)) {
    const auto key = std::make_pair(source, pos.talker);
    Gnss& g = gnss_[key];
    Fix* f = nullptr;
    if (!g.fixes.empty() && pos.todNs >= 0 && g.fixes.back().tod == pos.todNs) {
      f = &g.fixes.back();  // même seconde : RMC et GGA fusionnées (position de la première)
    } else {
      g.fixes.emplace_back();
      f = &g.fixes.back();
      f->mono = mono;
      f->tod = pos.todNs;
      f->lat = pos.lat;
      f->lon = pos.lon;
      f->fix = pos.fix;
    }
    if (pos.gga) {
      f->fix = pos.fix;  // la qualité de GGA prime (§ 2 bis)
      f->fromGga = true;
      f->sats = pos.satsUsed;
      f->hdop = pos.hdop;
    } else {
      if (!f->fromGga) f->fix = pos.fix;
      f->rmcV = !pos.statusValid;
    }
    if (f->fix == 6) {
      if (g.drStart < 0) g.drStart = f->mono;
    } else {
      g.drStart = -1;
    }
    f->drStart = f->fix == 6 ? g.drStart : -1;
    g.lastMono = mono;
    while (!g.fixes.empty() && mono - g.fixes.front().mono > kKeepFixesNs) g.fixes.pop_front();
    if (primary_.first < 0) {
      primary_ = key;
      changed_ = true;
    } else if (key != primary_) {
      auto it = gnss_.find(primary_);
      if (it == gnss_.end() || mono - it->second.lastMono > o_.gnssSilenceNs) {
        primary_ = key;  // récepteur choisi muet : celui-ci le remplace
        changed_ = true;
      }
    }
    return;
  }
  decode::NmeaDepthReading d;
  if (!decode::NmeaDepth(s, d)) return;
  ++cnt_.depthSentences;
  const auto key = std::make_pair(source, d.talker);
  auto it = sounders_.find(key);
  if (it == sounders_.end()) {
    Sounder sd;
    sd.source = source;
    sd.talker = d.talker;
    sd.firstMono = mono;
    it = sounders_.emplace(key, sd).first;
  }
  Sounder& sd = it->second;
  Pending p;
  p.mono = mono;
  bool known = false;
  const double dr = draft(source, d.talker, known);
  if (known) {
    p.z = d.belowTransducer + dr;
  } else if (d.kind == decode::DepthSentence::Dpt && d.hasOffset && d.offset > 0) {
    p.z = d.belowTransducer + d.offset;
  } else {
    p.z = d.belowTransducer;
    p.doubtful = true;  // sous le transducteur : immersion inconnue (A-VALIDER Q16 b)
  }
  if (d.kind == decode::DepthSentence::Dpt) {
    if (sd.path != 1) {
      if (sd.path == 2) streams_[sd.stream].active = false;  // DBT remplacé par DPT, définitivement
      cnt_.otherPath += sd.dbtWait.size();
      sd.dbtWait.clear();
      addStream(sd, 1);
    }
    pending_[sd.stream].push_back(p);
  } else if (sd.path == 2) {
    pending_[sd.stream].push_back(p);
  } else if (sd.path == 1) {
    ++cnt_.otherPath;
  } else {
    sd.dbtWait.emplace_back(mono, p);
  }
}

int DirectRecipe::stateOf(const Fix& f, int64_t mono, bool& dr) const {
  int st = 0;
  if (f.fix == 0 || f.fix == 7) {
    st = 2;
  } else if (f.fix == 6) {
    dr = true;
    st = (f.drStart >= 0 && mono - f.drStart > o_.drMaxNs) ? 2 : 1;
  }
  if (f.rmcV) st = std::max(st, 1);  // statut « V » : au moins douteux
  return st;
}

bool DirectRecipe::resolve(const Pending& p, int64_t now, Sounding& out, bool& wait) {
  wait = false;
  auto git = gnss_.find(primary_);
  if (git == gnss_.end() || git->second.fixes.empty()) {
    wait = now - p.mono < o_.positionWaitNs;
    return false;
  }
  const std::deque<Fix>& fx = git->second.fixes;
  auto it2 = std::lower_bound(fx.begin(), fx.end(), p.mono, [](const Fix& f, int64_t m) { return f.mono < m; });
  const Fix* f1 = nullptr;
  const Fix* f2 = nullptr;
  if (it2 != fx.end()) f2 = &*it2;
  if (it2 != fx.begin()) f1 = &*std::prev(it2);
  if (f2 && f2->mono == p.mono) f1 = f2;
  bool doubtful = p.doubtful;
  const Fix* a = nullptr;
  const Fix* b = nullptr;
  double w = 0;
  if (f1 && f2) {
    if (f2->mono - f1->mono <= o_.maxFixGapNs) {
      a = f1;
      b = f2;
      w = f2->mono == f1->mono ? 0.0 : double(p.mono - f1->mono) / double(f2->mono - f1->mono);
    } else {  // positions trop espacées (coupure du GNSS) : la plus proche
      a = b = (p.mono - f1->mono <= f2->mono - p.mono) ? f1 : f2;
      doubtful = true;
    }
  } else if (f1) {
    if (now - p.mono < o_.positionWaitNs) {
      wait = true;  // position suivante attendue (jamais d'extrapolation)
      return false;
    }
    if (p.mono - f1->mono > o_.maxFixGapNs) return false;  // dernière position trop ancienne : écartée
    a = b = f1;
    doubtful = true;
  } else {  // sonde antérieure à toute position
    if (f2->mono - p.mono > o_.maxFixGapNs) return false;
    a = b = f2;
    doubtful = true;
  }
  out = Sounding();
  out.lat = a->lat + w * (b->lat - a->lat);
  double dlon = b->lon - a->lon;
  if (dlon > 180) dlon -= 360;
  if (dlon < -180) dlon += 360;
  out.lon = a->lon + w * dlon;
  if (out.lon > 180) out.lon -= 360;
  if (out.lon < -180) out.lon += 360;
  bool dr = false;
  const int sa = stateOf(*a, p.mono, dr), sb = stateOf(*b, p.mono, dr);
  int st = std::max(sa, sb);
  const Fix& worst = sb > sa ? *b : *a;
  if (doubtful) st = std::max(st, 1);
  out.state = static_cast<SoundingState>(st);
  out.fix = static_cast<uint8_t>(worst.fix);
  out.deadReckoning = dr;
  out.z = static_cast<float>(p.z);
  out.t_us = utc_(p.mono) / 1000;
  const bool gnssSim = primary_.first >= 0 && simSource_[primary_.first];
  out.simulated = o_.sessionSimulated || gnssSim || a->fix == 8 || b->fix == 8;
  return true;
}

void DirectRecipe::poll(int64_t now, std::vector<Sounding>& out) {
  std::lock_guard<std::mutex> lk(m_);
  for (auto& kv : sounders_) {  // sondeurs sans DPT : DBT après la fenêtre de choix
    Sounder& sd = kv.second;
    if (sd.path != 0 || now - sd.firstMono < o_.pathWindowNs) continue;
    addStream(sd, 2);
    for (auto& w : sd.dbtWait) pending_[sd.stream].push_back(w.second);
    sd.dbtWait.clear();
  }
  for (size_t i = 0; i < streams_.size(); ++i) {
    RecipeStream& rs = streams_[i];
    auto& q = pending_[i];
    while (!q.empty()) {
      Sounding s;
      bool wait = false;
      if (!resolve(q.front(), now, s, wait)) {
        if (wait) break;
        ++cnt_.noPosition;
        q.pop_front();
        continue;
      }
      s.simulated = s.simulated || simSource_[static_cast<size_t>(rs.source)];
      s.stream = static_cast<uint16_t>(rs.id);
      if (s.t_us < lastT_[i]) {
        ++rs.orderRefused;  // G5 : jamais envoyée (status : au plus toutes les 5 s, par le service)
      } else {
        lastT_[i] = s.t_us;
        out.push_back(s);
        ++rs.soundings;
        ++cnt_.produced;
        recent_[i].push_back(q.front().mono);
      }
      q.pop_front();
    }
    auto& r = recent_[i];
    while (!r.empty() && now - r.front() > kRateWindowNs) r.pop_front();
    rs.rateHz = r.size() > 1 ? double(r.size() - 1) * 1e9 / double(std::max<int64_t>(1, r.back() - r.front())) : 0.0;
  }
  // état GNSS visible (fix, estime) : status à renvoyer
  auto git = gnss_.find(primary_);
  if (git != gnss_.end() && !git->second.fixes.empty()) {
    const Fix& f = git->second.fixes.back();
    const bool dr = f.fix == 6;
    if (f.fix != lastFix_ || dr != lastDr_) changed_ = true;
    lastFix_ = f.fix;
    lastDr_ = dr;
  }
}

std::vector<RecipeStream> DirectRecipe::streams() const {
  std::lock_guard<std::mutex> lk(m_);
  std::vector<RecipeStream> v = streams_;
  const bool gnssSim = primary_.first >= 0 && simSource_[primary_.first];
  for (auto& s : v) s.simulated = o_.sessionSimulated || gnssSim || simSource_[static_cast<size_t>(s.source)];
  return v;
}

RecipeGnss DirectRecipe::gnss() const {
  std::lock_guard<std::mutex> lk(m_);
  RecipeGnss g;
  auto it = gnss_.find(primary_);
  if (it == gnss_.end() || it->second.fixes.empty()) return g;
  const Fix& f = it->second.fixes.back();
  g.known = true;
  g.source = primary_.first;
  g.talker = primary_.second;
  g.fix = f.fix;
  g.valid = !f.rmcV && f.fix > 0;
  g.satsUsed = f.sats;
  g.hdop = f.hdop;
  g.drSinceUs = f.drStart >= 0 ? utc_(f.drStart) / 1000 : -1;
  g.simulated = o_.sessionSimulated || simSource_[static_cast<size_t>(primary_.first)] || f.fix == 8;
  return g;
}

RecipeCounters DirectRecipe::counters() const {
  std::lock_guard<std::mutex> lk(m_);
  return cnt_;
}

bool DirectRecipe::simulated() const {
  std::lock_guard<std::mutex> lk(m_);
  if (o_.sessionSimulated) return true;
  for (size_t i = 0; i < simSource_.size(); ++i)
    if (simSource_[i]) return true;
  return false;
}

bool DirectRecipe::sourceSimulated(int source) const {
  std::lock_guard<std::mutex> lk(m_);
  if (o_.sessionSimulated) return true;
  return source >= 0 && source < static_cast<int>(simSource_.size()) && simSource_[static_cast<size_t>(source)];
}

bool DirectRecipe::takeChanged() {
  std::lock_guard<std::mutex> lk(m_);
  const bool c = changed_;
  changed_ = false;
  return c;
}

}  // namespace hb::process
