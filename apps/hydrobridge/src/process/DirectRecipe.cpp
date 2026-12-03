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
constexpr double kDeg = 3.14159265358979323846 / 180.0;

// b − a ramené dans [−180, 180)
double AngleDiff(double b, double a) {
  double d = std::fmod(b - a, 360.0);
  if (d >= 180) d -= 360;
  if (d < -180) d += 360;
  return d;
}

double Wrap360(double d) {
  d = std::fmod(d, 360.0);
  if (d < 0) d += 360;
  return d >= 360 ? 0.0 : d;
}

// Déplace (lat, lon) de `n` m vers le nord et `e` m vers l'est : rayons de courbure de l'ellipsoïde WGS84 au point
// (erreur relative < 1e-5 pour quelques dizaines de mètres)
void Shift(double& lat, double& lon, double n, double e) {
  constexpr double a = 6378137.0, e2 = 6.69437999014e-3;
  const double phi = lat * kDeg, s = std::sin(phi), w = 1 - e2 * s * s;
  const double m = a * (1 - e2) / (w * std::sqrt(w)), nn = a / std::sqrt(w);
  lat += n / m / kDeg;
  const double c = std::cos(phi);
  if (c > 1e-9) lon += e / (nn * c) / kDeg;
  if (lon > 180) lon -= 360;
  if (lon < -180) lon += 360;
}

const char* SentenceText(decode::AttitudeSentence k) {
  switch (k) {
    case decode::AttitudeSentence::Hdt: return "HDT";
    case decode::AttitudeSentence::Ths: return "THS";
    case decode::AttitudeSentence::Hdg: return "HDG";
    case decode::AttitudeSentence::Xdr: return "XDR";
    case decode::AttitudeSentence::Pashr: break;
  }
  return "PASHR";
}

void TrimSamples(std::deque<int64_t>& r, int64_t now) {
  while (!r.empty() && now - r.front() > kRateWindowNs) r.pop_front();
}

double Rate(const std::deque<int64_t>& r) {
  return r.size() > 1 ? double(r.size() - 1) * 1e9 / double(std::max<int64_t>(1, r.back() - r.front())) : 0.0;
}
}  // namespace

bool PashrVariant(const std::string& v, bool* heaveDown) {
  if (v == "sbg") {
    if (heaveDown) *heaveDown = true;  // « Heave, in meters, positive down » (sbgECom 5.8)
    return true;
  }
  if (v == "novatel" || v == "sbg_wassp") {
    if (heaveDown) *heaveDown = false;
    return true;
  }
  return false;
}

DirectRecipe::DirectRecipe(const RecipeOptions& o, std::vector<RecipeSource> sources,
                           std::function<int64_t(int64_t)> utcNs)
    : o_(o), src_(std::move(sources)), utc_(std::move(utcNs)), simSource_(src_.size(), false) {
  for (const auto& sc : src_) {
    decode::N2kFormat f = decode::N2kFormat::YdRaw;
    n2k_.push_back(decode::N2kFormatOfEncoding(sc.encoding, f) ? std::make_unique<decode::N2kStream>(f) : nullptr);
  }
}

double DirectRecipe::draft(int source, const std::string& talker, bool& known, std::array<double, 3>& offset) const {
  known = false;
  offset = {{0, 0, 0}};
  if (source < 0 || source >= static_cast<int>(src_.size())) return 0;
  std::string key = src_[source].name + "/" + talker;
  auto it = o_.transducerDepth.find(key);
  if (it == o_.transducerDepth.end()) {
    key = src_[source].name;
    it = o_.transducerDepth.find(key);
  }
  if (it == o_.transducerDepth.end()) return 0;
  known = true;
  auto ot = o_.offset.find(key);
  if (ot != o_.offset.end()) offset = ot->second;
  return it->second;
}

void DirectRecipe::addSample(const ProviderKey& key, Quantity q, int rank, int64_t mono) {
  Provider& p = providers_[key];
  p.rank[q] = rank;
  p.last[q] = mono;
  p.recent[q].push_back(mono);
  TrimSamples(p.recent[q], mono);
  ProviderKey& cur = sel_[q];
  if (cur == key) return;
  bool take = cur.first < 0;
  if (!take) {
    auto it = providers_.find(cur);
    take = it == providers_.end() || rank < it->second.rank[q] || mono - it->second.last[q] > o_.gnssSilenceNs;
  }
  if (take) {
    cur = key;
    changed_ = true;
  }
}

void DirectRecipe::onAttitude(int source, int64_t mono, std::string_view s) {
  decode::NmeaAttitudeReading r;
  if (!decode::NmeaAttitude(s, r)) return;
  const ProviderKey key(source, r.address);
  Provider& p = providers_[key];
  p.source = source;
  p.sentence = SentenceText(r.kind);
  const bool pashr = r.kind == decode::AttitudeSentence::Pashr;
  if (r.hasHeading && o_.useHeading) {
    const int rank = (r.kind == decode::AttitudeSentence::Hdt || r.kind == decode::AttitudeSentence::Ths) ? 0
                     : pashr                                                                              ? 1
                                                                                                           : 2;
    p.heading.push_back({mono, r.headingDeg});
    addSample(key, kHeading, rank, mono);
  }
  if ((r.hasRoll || r.hasPitch) && o_.useAttitude) {
    if (r.hasRoll) p.roll.push_back({mono, r.rollDeg});
    if (r.hasPitch) p.pitch.push_back({mono, r.pitchDeg});
    addSample(key, kAttitude, pashr ? 0 : 1, mono);
  }
  if (pashr && r.hasHeave && o_.useHeave) {
    auto vt = o_.pashrVariant.find(src_[static_cast<size_t>(source)].name);
    bool down = false;
    if (vt == o_.pashrVariant.end() || !PashrVariant(vt->second, &down)) {
      if (!pashrVariantMissing_) changed_ = true;  // pilonnement écarté : la phrase reste dans le brut (Q34 e)
      pashrVariantMissing_ = true;
    } else {
      p.variant = vt->second;
      p.heave.push_back({mono, down ? -r.heaveSentenceM : r.heaveSentenceM});
      heaveSeen_ = true;
      addSample(key, kHeave, 0, mono);
    }
  }
  for (auto* d : {&p.heading, &p.roll, &p.pitch, &p.heave})
    while (!d->empty() && mono - d->front().mono > kKeepFixesNs) d->pop_front();
}

int DirectRecipe::interp(const std::deque<Sample>& s, int64_t t, int64_t now, bool angle, double& v) const {
  if (s.empty()) return 0;
  auto it2 = std::lower_bound(s.begin(), s.end(), t, [](const Sample& x, int64_t m) { return x.mono < m; });
  const Sample* f2 = it2 != s.end() ? &*it2 : nullptr;
  const Sample* f1 = it2 != s.begin() ? &*std::prev(it2) : nullptr;
  if (f2 && f2->mono == t) {
    v = f2->v;
    return 1;
  }
  if (f1 && f2) {
    if (f2->mono - f1->mono > o_.attitudeGapNs) return 0;  // capteur muet entre les deux mesures
    const double w = double(t - f1->mono) / double(f2->mono - f1->mono);
    v = angle ? Wrap360(f1->v + w * AngleDiff(f2->v, f1->v)) : f1->v + w * (f2->v - f1->v);
    return 1;
  }
  if (f1) {
    if (t - f1->mono > o_.attitudeGapNs) return 0;  // capteur muet
    return now - t < o_.attitudeGapNs ? -1 : 0;     // mesure suivante attendue, jamais d'extrapolation
  }
  return 0;  // sonde antérieure à toute mesure
}

int DirectRecipe::heading(int64_t t, int64_t now, const Fix* a, const Fix* b, double w, double& deg) const {
  if (!o_.useHeading) return 0;
  const Provider* comp = nullptr;
  if (sel_[kHeading].first >= 0) {
    auto it = providers_.find(sel_[kHeading]);
    if (it != providers_.end()) comp = &it->second;
  }
  if (comp) {
    const int r = interp(comp->heading, t, now, true, deg);
    if (r != 0) return r;
  }
  // route fond des positions qui encadrent la sonde, au-delà de la vitesse minimale
  if (a && b && a->cog >= 0 && b->cog >= 0 && a->sog >= o_.cogMinSpeedMs && b->sog >= o_.cogMinSpeedMs) {
    deg = Wrap360(a->cog + w * AngleDiff(b->cog, a->cog));
    return 1;
  }
  // dernier cap connu (compas ou route fond)
  int64_t best = kNoTime;
  if (comp) {
    auto it = std::upper_bound(comp->heading.begin(), comp->heading.end(), t,
                               [](int64_t m, const Sample& x) { return m < x.mono; });
    if (it != comp->heading.begin()) {
      best = std::prev(it)->mono;
      deg = std::prev(it)->v;
    }
  }
  auto git = gnss_.find(primary_);
  if (git != gnss_.end()) {
    const auto& fx = git->second.fixes;
    for (auto it = fx.rbegin(); it != fx.rend(); ++it) {
      if (it->mono > t) continue;
      if (it->cog >= 0 && it->sog >= o_.cogMinSpeedMs) {
        if (it->mono > best) {
          best = it->mono;
          deg = it->cog;
        }
        break;
      }
    }
  }
  return best != kNoTime && t - best <= o_.headingHoldNs ? 1 : 0;
}

void DirectRecipe::addStream(Sounder& s, int path) {
  RecipeStream r;
  r.id = static_cast<int>(streams_.size()) + 1;
  r.path = path == 1 ? "DPT" : path == 2 ? "DBT" : "PGN 128267";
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

void DirectRecipe::fixAdded(const std::pair<int, std::string>& key, Gnss& g, Fix& f, int64_t mono) {
  if (f.fix == 6) {
    if (g.drStart < 0) g.drStart = f.mono;
  } else {
    g.drStart = -1;
  }
  f.drStart = f.fix == 6 ? g.drStart : -1;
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
}

void DirectRecipe::onDepth(int source, const std::string& talker, int path, int64_t mono, double below,
                           bool hasOffset, double offset) {
  ++cnt_.depthSentences;
  const auto key = std::make_pair(source, talker);
  auto it = sounders_.find(key);
  if (it == sounders_.end()) {
    Sounder sd;
    sd.source = source;
    sd.talker = talker;
    sd.firstMono = mono;
    it = sounders_.emplace(key, sd).first;
  }
  Sounder& sd = it->second;
  Pending p;
  p.mono = mono;
  bool known = false;
  const double dr = draft(source, talker, known, p.offset);
  if (known) {
    p.z = below + dr;
  } else if (path != 2 && hasOffset && offset > 0) {
    p.z = below + offset;
  } else {
    p.z = below;
    p.doubtful = true;  // sous le transducteur : immersion inconnue (A-VALIDER Q16 b)
  }
  if (path == 3) {  // sondeur NMEA 2000 : un seul chemin
    if (sd.path != 3) addStream(sd, 3);
    pending_[sd.stream].push_back(p);
  } else if (path == 1) {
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

void DirectRecipe::addN2kSample(int source, const decode::N2kMessage& m, Quantity q, int64_t mono) {
  const ProviderKey key(source, std::to_string(m.source) + ":" + std::to_string(m.pgn));
  Provider& p = providers_[key];
  p.source = source;
  p.address = m.source;
  p.sentence = "PGN " + std::to_string(m.pgn);
  addSample(key, q, 0, mono);
}

void DirectRecipe::onN2k(int source, int64_t mono, const decode::N2kMessage& m) {
  const std::string addr = std::to_string(m.source);
  const auto key = std::make_pair(source, addr);
  switch (m.pgn) {
    case 126996: {
      decode::N2kProduct pr;
      if (decode::N2kProductInfo(m, pr) && decode::N2kProductSimulated(pr)) {
        if (!simSource_[static_cast<size_t>(source)]) changed_ = true;
        simSource_[static_cast<size_t>(source)] = true;
      }
      return;
    }
    case 129029: {
      decode::N2kGnssPosition gp;
      if (!decode::N2kGnss(m, gp)) return;
      Gnss& g = gnss_[key];
      g.n2kQuality = true;
      g.n2kFix = gp.method;
      g.n2kSats = gp.satellites;
      g.n2kHdop = gp.hdop;
      if (!gp.hasPosition) return;
      g.fixes.emplace_back();
      Fix& f = g.fixes.back();
      f.mono = mono;
      f.lat = gp.lat;
      f.lon = gp.lon;
      f.fix = gp.method;
      f.fromGga = true;
      f.sats = gp.satellites;
      f.hdop = gp.hdop;
      fixAdded(key, g, f, mono);
      return;
    }
    case 129025: {
      double lat = 0, lon = 0;
      if (!decode::N2kRapidPosition(m, lat, lon)) return;
      auto it = gnss_.find(key);
      if (it == gnss_.end() || !it->second.n2kQuality) return;  // qualité encore inconnue
      Gnss& g = it->second;
      g.fixes.emplace_back();
      Fix& f = g.fixes.back();
      f.mono = mono;
      f.lat = lat;
      f.lon = lon;
      f.fix = g.n2kFix;
      f.fromGga = true;
      f.sats = g.n2kSats;
      f.hdop = g.n2kHdop;
      fixAdded(key, g, f, mono);
      return;
    }
    case 129026: {  // rattachée à la dernière position du même appareil, comme VTG
      double cog = 0, sog = 0;
      if (!decode::N2kCogSog(m, cog, sog)) return;
      auto it = gnss_.find(key);
      if (it != gnss_.end() && !it->second.fixes.empty()) {
        Fix& f = it->second.fixes.back();
        if (f.cog < 0 && mono - f.mono < 1000000000LL) {
          f.cog = cog;
          f.sog = sog;
        }
      }
      return;
    }
    case 128267: {
      double below = 0, offset = 0;
      bool hasOffset = false;
      if (decode::N2kDepth(m, below, hasOffset, offset)) onDepth(source, addr, 3, mono, below, hasOffset, offset);
      return;
    }
    default:
      break;
  }
  if (o_.useHeading && m.pgn == 127250) {
    double h = 0;
    if (!decode::N2kHeading(m, h)) return;
    const ProviderKey pk(source, addr + ":127250");
    providers_[pk].heading.push_back({mono, h});
    addN2kSample(source, m, kHeading, mono);
  } else if (o_.useAttitude && m.pgn == 127257) {
    bool hr = false, hp = false;
    double r = 0, pt = 0;
    if (!decode::N2kAttitude(m, hr, r, hp, pt)) return;
    Provider& p = providers_[ProviderKey(source, addr + ":127257")];
    if (hr) p.roll.push_back({mono, r});
    if (hp) p.pitch.push_back({mono, pt});
    addN2kSample(source, m, kAttitude, mono);
  } else if (o_.useHeave && m.pgn == 127252) {
    double hv = 0;
    if (!decode::N2kHeave(m, hv)) return;
    providers_[ProviderKey(source, addr + ":127252")].heave.push_back({mono, hv});
    heaveSeen_ = true;
    addN2kSample(source, m, kHeave, mono);
  } else {
    return;
  }
  Provider& p = providers_[ProviderKey(source, addr + ":" + std::to_string(m.pgn))];
  for (auto* d : {&p.heading, &p.roll, &p.pitch, &p.heave})
    while (!d->empty() && mono - d->front().mono > kKeepFixesNs) d->pop_front();
}

void DirectRecipe::onSentence(int source, int64_t mono, std::string_view s) {
  if (source < 0 || source >= static_cast<int>(src_.size())) return;
  std::lock_guard<std::mutex> lk(m_);
  lastMono_ = std::max(lastMono_, mono);
  if (decode::N2kStream* ns = n2k_[static_cast<size_t>(source)].get()) {
    std::vector<decode::N2kMessage> msgs;
    ns->push(s, msgs);
    for (const auto& m : msgs) onN2k(source, mono, m);
    cnt_.n2kMessages = cnt_.n2kIncomplete = cnt_.n2kUnreadable = 0;
    for (const auto& x : n2k_)
      if (x) {
        cnt_.n2kMessages += x->messages();
        cnt_.n2kIncomplete += x->incomplete();
        cnt_.n2kUnreadable += x->unreadable();
      }
    return;
  }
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
      if (pos.cogDeg >= 0 && pos.sogMs >= 0) {
        f->cog = pos.cogDeg;
        f->sog = pos.sogMs;
      }
    }
    fixAdded(key, g, *f, mono);
    return;
  }
  double cog = 0, sog = 0;
  if (decode::NmeaCourse(s, cog, sog)) {  // VTG : rattachée à la position de la même seconde (même récepteur)
    auto it = gnss_.find(std::make_pair(source, std::string(s.substr(1, 2))));
    if (it != gnss_.end() && !it->second.fixes.empty()) {
      Fix& f = it->second.fixes.back();
      if (f.cog < 0 && mono - f.mono < 1000000000LL) {
        f.cog = cog;
        f.sog = sog;
      }
    }
    return;
  }
  decode::NmeaDepthReading d;
  if (!decode::NmeaDepth(s, d)) {
    onAttitude(source, mono, s);
    return;
  }
  onDepth(source, d.talker, d.kind == decode::DepthSentence::Dpt ? 1 : 2, mono, d.belowTransducer, d.hasOffset,
          d.offset);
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
  // corrections navire (recette 0.2) : cap, assiette, pilonnement au temps de la sonde
  const std::array<double, 3>& off = p.offset;
  const bool any = off[0] != 0 || off[1] != 0 || off[2] != 0;
  double hdg = 0, roll = 0, pitch = 0, heave = 0;
  const int rh = any ? heading(p.mono, now, a, b, w, hdg) : 0;
  int ra = 0;
  if (any && o_.useAttitude && sel_[kAttitude].first >= 0) {
    auto it = providers_.find(sel_[kAttitude]);
    if (it != providers_.end()) {
      const int r1 = interp(it->second.roll, p.mono, now, false, roll);
      const int r2 = interp(it->second.pitch, p.mono, now, false, pitch);
      if (r1 < 0 || r2 < 0) ra = -1;
      else if (r1 > 0 || r2 > 0) ra = 1;
      if (r1 <= 0) roll = 0;
      if (r2 <= 0) pitch = 0;
    }
  }
  int rv = 0;
  if (o_.useHeave && sel_[kHeave].first >= 0) {
    auto it = providers_.find(sel_[kHeave]);
    if (it != providers_.end()) rv = interp(it->second.heave, p.mono, now, false, heave);
  }
  if (rh < 0 || ra < 0 || rv < 0) {
    wait = true;  // mesure suivante attendue
    return false;
  }
  if (ra <= 0) roll = pitch = 0;
  // décalage tourné par l'assiette, dans le plan horizontal du navire (avant, tribord) et vers le bas :
  // Ry(tangage)·Rx(roulis)·décalage ; puis le cap le tourne vers (nord, est) : R = Rz(cap)·Ry(tangage)·Rx(roulis)
  const double cr = std::cos(roll * kDeg), sr = std::sin(roll * kDeg);
  const double cp = std::cos(pitch * kDeg), sp = std::sin(pitch * kDeg);
  const double xl = cp * off[0] + sp * sr * off[1] + sp * cr * off[2];
  const double yl = cr * off[1] - sr * off[2];
  const double dl = -sp * off[0] + cp * sr * off[1] + cp * cr * off[2];
  double z = p.z;
  if (ra > 0) z += dl - off[2];
  else if (any) ++cnt_.noAttitude;
  if (rv > 0) z -= heave;
  else if (heaveSeen_ && o_.useHeave) ++cnt_.noHeave;
  if (xl != 0 || yl != 0) {
    if (rh > 0) {
      const double ch = std::cos(hdg * kDeg), sh = std::sin(hdg * kDeg);
      Shift(out.lat, out.lon, ch * xl - sh * yl, sh * xl + ch * yl);
    } else {
      ++cnt_.noHeading;
    }
  }
  out.state = static_cast<SoundingState>(st);
  out.fix = static_cast<uint8_t>(worst.fix);
  out.deadReckoning = dr;
  out.z = static_cast<float>(z);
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
    TrimSamples(r, now);
    rs.rateHz = Rate(r);
  }
  // sources de cap / assiette / pilonnement visibles : status à renvoyer
  std::string sig;
  for (int q = 0; q < kQuantities; ++q) {
    const RecipeNavSource ns = navSource(static_cast<Quantity>(q));
    sig += ns.known ? std::to_string(ns.source) + ns.sentence + ns.variant + ";" : std::string("-;");
  }
  if (sig != lastNavSig_) changed_ = true;
  lastNavSig_ = sig;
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

RecipeNavSource DirectRecipe::navSource(Quantity q) const {
  RecipeNavSource r;
  auto it = sel_[q].first >= 0 ? providers_.find(sel_[q]) : providers_.end();
  if (it != providers_.end() && lastMono_ - it->second.last[q] <= o_.gnssSilenceNs) {
    r.known = true;
    r.source = it->second.source;
    r.address = it->second.address;
    r.sentence = it->second.sentence;
    if (q == kHeave) r.variant = it->second.variant;
    std::deque<int64_t> rec = it->second.recent[q];
    TrimSamples(rec, lastMono_);
    r.rateHz = Rate(rec);
    return r;
  }
  if (q == kHeading && o_.useHeading) {  // route fond
    auto git = gnss_.find(primary_);
    if (git != gnss_.end() && !git->second.fixes.empty()) {
      const Fix& f = git->second.fixes.back();
      if (f.cog >= 0 && f.sog >= o_.cogMinSpeedMs && lastMono_ - f.mono <= o_.gnssSilenceNs) {
        r.known = true;
        r.source = primary_.first;
        r.sentence = "COG";
      }
    }
  }
  return r;
}

RecipeNav DirectRecipe::nav() const {
  std::lock_guard<std::mutex> lk(m_);
  RecipeNav n;
  n.heading = navSource(kHeading);
  n.attitude = navSource(kAttitude);
  n.heave = navSource(kHeave);
  n.pashrVariantMissing = pashrVariantMissing_;
  return n;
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
