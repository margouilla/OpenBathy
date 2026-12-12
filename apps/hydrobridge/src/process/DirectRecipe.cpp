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
constexpr size_t kMaxDrSpans = 1000;  // périodes d'estime gardées pour le résumé (comme les changements)
constexpr int64_t kNoTime = std::numeric_limits<int64_t>::min();
constexpr double kDeg = 3.14159265358979323846 / 180.0;
constexpr int64_t kDayNs = 86400LL * 1000000000LL;
// position figée : même position à 2 cm près (129025 : 1e-7°, 1,1 cm ; 129029 : pleine précision)
constexpr double kSamePositionM = 0.02;
// début de session : une sonde reçue avant le premier repère d'horloge l'attend (recette 0.4)
constexpr int64_t kClockStartNs = 10LL * 1000000000LL;

int64_t Abs64(int64_t v) { return v < 0 ? -v : v; }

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

// Écart (m, nord et est) de (lat1, lon1) par rapport à (lat0, lon0) : mêmes rayons de courbure que Shift
void Offset(double lat0, double lon0, double lat1, double lon1, double& n, double& e) {
  constexpr double a = 6378137.0, e2 = 6.69437999014e-3;
  const double phi = lat0 * kDeg, s = std::sin(phi), w = 1 - e2 * s * s;
  const double m = a * (1 - e2) / (w * std::sqrt(w)), nn = a / std::sqrt(w);
  double dlon = lon1 - lon0;
  if (dlon > 180) dlon -= 360;
  if (dlon < -180) dlon += 360;
  n = (lat1 - lat0) * kDeg * m;
  e = dlon * kDeg * nn * std::cos(phi);
}

// Code fix d'une position valable pour le choix du récepteur et l'estime (recette 0.6)
bool ValidCode(int fix) { return (fix >= 1 && fix <= 5) || fix == 8; }

// Rang du choix du récepteur (A-VALIDER Q39 c) : RTK fixe > RTK flottant > précis > DGNSS > autonome (simulateur)
int FixRank(int fix) {
  switch (fix) {
    case 4: return 5;
    case 5: return 4;
    case 3: return 3;
    case 2: return 2;
    case 1:
    case 8: return 1;
    default: return 0;
  }
}

// Précision horizontale d'un fix (m, 95 %, A-VALIDER Q39 e) : autonome 5, DGNSS 2, précis 1, RTK fixe 0,05, RTK
// flottant 0,5 ; × HDOP s'il dépasse 1 (autonome, DGNSS, précis ; simulateur comme autonome)
double FixAccuracy(int fix, double hdop) {
  double a = 5.0;
  switch (fix) {
    case 4: return 0.10;  // recette 0.8 (A-VALIDER Q40 a ; 0,05 en 0.7)
    case 5: return 0.5;
    case 3: a = 1.0; break;
    case 2: a = 2.0; break;
    default: break;
  }
  return hdop > 1 ? a * hdop : a;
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
    : o_(o),
      src_(std::move(sources)),
      utc_(std::move(utcNs)),
      clock_(o.clock),
      firstRecv_(kNoTime),
      simSource_(src_.size(), false),
      lastOffsetEnd_(kNoTime),
      navNext_(kNoTime) {
  for (const auto& sc : src_) {
    decode::N2kFormat f = decode::N2kFormat::YdRaw;
    n2k_.push_back(decode::N2kFormatOfEncoding(sc.encoding, f) ? std::make_unique<decode::N2kStream>(f) : nullptr);
    SkConn c;
    c.sk = sc.encoding == decode::kSignalKEncoding;
    sk_.push_back(c);
    // recette 0.12 : sonars au protocole Ping, découpés et décodés comme par la connexion (mêmes réglages)
    bool omni = false;
    const bool ping = sc.encoding == "ping-1d" || (omni = sc.encoding == "ping-omniscan450");
    bathycore::sonar::PingFramerOptions fo;
    fo.maxPayload = omni ? bathycore::sonar::kPingMaxPayload : 4096;  // comme io::PingFramerFor
    ping_.push_back(ping ? std::make_unique<bathycore::sonar::PingStream>(fo, bathycore::sonar::PingDecoderOptions())
                         : nullptr);
  }
}

bool DirectRecipe::ignoredSource(int source, const std::string& name) const {
  if (o_.ignoredSources.empty() || source < 0 || source >= static_cast<int>(src_.size())) return false;
  auto it = o_.ignoredSources.find(src_[static_cast<size_t>(source)].name);
  return it != o_.ignoredSources.end() && it->second.count(name) > 0;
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

TvuParams DirectRecipe::tvuParams(int source, const std::string& talker) const {
  if (source < 0 || source >= static_cast<int>(src_.size())) return o_.tvuDefault;
  const std::string& name = src_[static_cast<size_t>(source)].name;
  auto it = o_.tvu.find(name + "/" + talker);
  if (it == o_.tvu.end()) it = o_.tvu.find(name);
  return it == o_.tvu.end() ? o_.tvuDefault : it->second;
}

int64_t DirectRecipe::connLatency(int source) const {
  if (source < 0 || source >= static_cast<int>(src_.size())) return 0;
  auto it = o_.connectionLatencyNs.find(src_[static_cast<size_t>(source)].name);
  return it == o_.connectionLatencyNs.end() ? 0 : it->second;
}

int64_t DirectRecipe::sounderLatency(int source, const std::string& talker) const {
  if (source < 0 || source >= static_cast<int>(src_.size())) return 0;
  const std::string& name = src_[static_cast<size_t>(source)].name;
  auto it = o_.sounderLatencyNs.find(name + "/" + talker);
  if (it == o_.sounderLatencyNs.end()) it = o_.sounderLatencyNs.find(name);
  return it == o_.sounderLatencyNs.end() ? 0 : it->second;
}

void DirectRecipe::clockMark(int source, const std::string& device, const std::string& sentence, int64_t recv,
                             int64_t gnssNs) {
  if (!o_.gnssClock) return;
  // latence de la connexion : le message a été émis après l'instant qu'il date
  clock_.mark(source, device, sentence, recv, gnssNs + connLatency(source));
}

int64_t DirectRecipe::measureTime(int source, int64_t recv, int64_t gnssNs, bool tod) {
  const int64_t lat = connLatency(source);
  int64_t d = 0;
  if (gnssNs < 0 || !o_.gnssClock || !clock_.offsetAt(recv, d)) return recv - lat;
  int64_t t = gnssNs;
  if (tod) {  // heure du jour : jour le plus proche de l'heure GNSS de la réception
    const int64_t now = recv - d;
    const int64_t day = (now >= 0 ? now / kDayNs : -((-now + kDayNs - 1) / kDayNs)) * kDayNs;
    t = day + gnssNs;
    if (t - now > kDayNs / 2) t -= kDayNs;
    else if (now - t > kDayNs / 2) t += kDayNs;
  }
  const int64_t tau = t + d;
  if (Abs64(recv - lat - tau) > o_.clock.toleranceNs) {  // heure en désaccord (saut de l'horloge GNSS en cours)
    ++cnt_.clockFallback;
    return recv - lat;
  }
  return tau;
}

int64_t DirectRecipe::utcAt(int64_t mono, int64_t asOf) const {
  int64_t d = 0;
  if (o_.gnssClock && clock_.offsetAt(asOf, d)) return mono - d;
  return utc_(mono);
}

int DirectRecipe::soundingTime(const Pending& p, int64_t now, int64_t& utcNs, bool& system) const {
  system = false;
  int64_t d = 0;
  if (o_.gnssClock) {
    // repères reçus avant la sonde seulement (pas ceux de son instant : même résultat en direct et en rejeu)
    if (clock_.offsetAt(p.recv - 1, d)) {
      utcNs = p.mono - d;
      return 1;
    }
    if (firstRecv_ != kNoTime && p.recv - firstRecv_ < kClockStartNs) {  // début de session : premier repère
      int64_t start = 0;
      if (clock_.first(start, d)) {
        if (start <= p.recv + o_.positionWaitNs) {
          utcNs = p.mono - d;
          return 1;
        }
      } else if (now - p.recv < o_.positionWaitNs) {
        return 0;
      }
    }
  }
  system = true;
  utcNs = utc_(p.mono);
  return 1;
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
  // instant de la mesure : heure de $PASHR, sinon réception − latence de la connexion (recette 0.4)
  const int64_t recv = mono;
  mono = pashr && r.todNs >= 0 ? measureTime(source, recv, r.todNs, true) : recv - connLatency(source);
  for (const auto* d : {&p.heading, &p.roll, &p.pitch, &p.heave})
    if (!d->empty() && mono < d->back().mono) {
      ++cnt_.timeBackwards;
      return;
    }
  if (r.hasHeading && o_.useHeading) {
    const int rank = (r.kind == decode::AttitudeSentence::Hdt || r.kind == decode::AttitudeSentence::Ths) ? 0
                     : pashr                                                                              ? 1
                                                                                                           : 2;
    p.heading.push_back({mono, r.headingDeg});
    addSample(key, kHeading, rank, recv);
  }
  if ((r.hasRoll || r.hasPitch) && o_.useAttitude) {
    if (r.hasRoll) p.roll.push_back({mono, r.rollDeg});
    if (r.hasPitch) p.pitch.push_back({mono, r.pitchDeg});
    addSample(key, kAttitude, pashr ? 0 : 1, recv);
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
      addSample(key, kHeave, 0, recv);
    }
  }
  for (auto* d : {&p.heading, &p.roll, &p.pitch, &p.heave})
    while (!d->empty() && mono - d->front().mono > kKeepFixesNs) d->pop_front();
}

int64_t DirectRecipe::sampleGap(const std::deque<Sample>& s, size_t i) const {
  // intervalles entre les mesures des `attitudeGapWindowNs` qui finissent à la mesure i (comprise)
  std::vector<int64_t> iv;
  for (size_t k = i; k > 0 && s[k - 1].mono >= s[i].mono - o_.attitudeGapWindowNs; --k)
    iv.push_back(s[k].mono - s[k - 1].mono);
  if (iv.empty()) return o_.attitudeGapNs;
  const size_t mid = (iv.size() - 1) / 2;  // médiane basse
  std::nth_element(iv.begin(), iv.begin() + static_cast<std::ptrdiff_t>(mid), iv.end());
  const int64_t gap = iv[mid] + iv[mid] / 2;
  return std::max(o_.attitudeGapNs, std::min(o_.attitudeGapMaxNs, gap));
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
  const int64_t gap = f1 ? sampleGap(s, static_cast<size_t>(std::distance(s.begin(), it2)) - 1) : 0;
  if (f1 && f2) {
    if (f2->mono - f1->mono > gap) return 0;  // capteur muet entre les deux mesures
    const double w = double(t - f1->mono) / double(f2->mono - f1->mono);
    v = angle ? Wrap360(f1->v + w * AngleDiff(f2->v, f1->v)) : f1->v + w * (f2->v - f1->v);
    return 1;
  }
  if (f1) {
    if (t - f1->mono > gap) return 0;  // capteur muet
    return now - t < gap ? -1 : 0;     // mesure suivante attendue, jamais d'extrapolation
  }
  return 0;  // sonde antérieure à toute mesure
}

int DirectRecipe::heading(int64_t t, int64_t now, const Fix* a, const Fix* b, double w, int64_t solved,
                          double& deg) const {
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
  const auto cogOk = [&](const Fix& f) { return f.cog >= 0 && f.cogRecv <= solved && f.sog >= o_.cogMinSpeedMs; };
  if (a && b && cogOk(*a) && cogOk(*b)) {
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
  for (auto it = track_.rbegin(); it != track_.rend(); ++it) {
    if (it->mono > t) continue;
    if (cogOk(*it)) {
      if (it->mono > best) {
        best = it->mono;
        deg = it->cog;
      }
      break;
    }
  }
  return best != kNoTime && t - best <= o_.headingHoldNs ? 1 : 0;
}

void DirectRecipe::addStream(Sounder& s, int path) {
  RecipeStream r;
  r.id = static_cast<int>(streams_.size()) + 1;
  r.path = path == 1 ? "DPT" : path == 2 ? "DBT" : path == 3 ? "PGN 128267" : "Ping 1D";
  r.source = s.source;
  r.talker = s.talker;
  const std::string tr = s.source < static_cast<int>(src_.size()) ? src_[s.source].transport : std::string();
  if (path == 4) {  // recette 0.12 : sondeur Ping 1D, désigné par sa connexion
    const std::string name = s.source < static_cast<int>(src_.size()) ? src_[s.source].name : std::string();
    r.sensor = "Sondeur " + name + " (" + r.path + ", " + tr + ")";
    r.chan = 0;
    r.fKHz = 115;
    r.attributes = true;
  } else {
    r.sensor = "Sondeur " + s.talker + " (" + r.path + ", " + tr + ")";
  }
  streams_.push_back(r);
  pending_.emplace_back();
  lastT_.push_back(kNoTime);
  recent_.emplace_back();
  s.stream = static_cast<int>(streams_.size()) - 1;
  s.path = path;
  changed_ = true;
}

DirectRecipe::Gnss& DirectRecipe::receiver(const std::pair<int, std::string>& key) {
  auto it = gnss_.find(key);
  if (it != gnss_.end()) return it->second;
  Gnss& g = gnss_[key];
  g.id = static_cast<int>(gnss_.size()) - 1;
  g.name = src_[static_cast<size_t>(key.first)].name + "/" + key.second;
  return g;
}

int64_t DirectRecipe::silence(const Gnss& g) const {
  // 1,5 × intervalle habituel (médiane basse des intervalles entre les réceptions des 10 dernières secondes)
  if (g.recvs.size() < 2) return o_.gnssSilenceNs;
  std::vector<int64_t> iv;
  for (size_t k = 1; k < g.recvs.size(); ++k) iv.push_back(g.recvs[k] - g.recvs[k - 1]);
  const size_t mid = (iv.size() - 1) / 2;
  std::nth_element(iv.begin(), iv.begin() + static_cast<std::ptrdiff_t>(mid), iv.end());
  return std::max(o_.gnssSilenceMinNs, std::min(o_.gnssSilenceNs, iv[mid] + iv[mid] / 2));
}

bool DirectRecipe::receiverValid(const Gnss& g, int64_t now) const {
  if (g.fixes.empty() || g.frozen) return false;
  const Fix& f = g.fixes.back();
  return ValidCode(f.fix) && !f.rmcV && now - g.lastRecv <= silence(g) && g.lostRecv <= g.lastRecv;
}

double DirectRecipe::referenceSpeed(const Gnss& g, int64_t now) const {
  // vitesse fond : dernière reçue de ce récepteur, celle de ses deux positions acceptées qui précèdent la série de
  // positions identiques, celles des autres récepteurs reçues depuis moins de `maxFixGapNs`
  double v = std::max(g.hasVel ? g.sog : -1.0, g.movingSpeed);
  for (const auto& kv : gnss_)
    if (&kv.second != &g && kv.second.hasVel && now - kv.second.velRecv <= o_.maxFixGapNs)
      v = std::max(v, kv.second.sog);
  return v;
}

void DirectRecipe::switchTo(const std::pair<int, std::string>& key, int64_t now) {
  if (key == primary_) return;
  RecipeGnssSwitch sw;
  sw.utcNs = utcAt(now, now);
  if (primary_.first >= 0) {
    sw.from = gnss_[primary_].name;
    ++cnt_.gnssSwitches;
  }
  sw.to = gnss_[key].name;
  if (switches_.size() < 1000) switches_.push_back(sw);
  primary_ = key;
  better_ = {-1, std::string()};
  changed_ = true;
}

void DirectRecipe::selectReceiver(int64_t now) {
  // meilleur récepteur valable (à rang égal : le premier vu)
  const std::pair<int, std::string>* best = nullptr;
  int bestRank = 0, bestId = 0;
  for (const auto& kv : gnss_) {
    if (!receiverValid(kv.second, now)) continue;
    const int r = FixRank(kv.second.fixes.back().fix);
    if (!best || r > bestRank || (r == bestRank && kv.second.id < bestId)) {
      best = &kv.first;
      bestRank = r;
      bestId = kv.second.id;
    }
  }
  auto cur = gnss_.find(primary_);
  if (cur == gnss_.end()) {  // premier récepteur : le meilleur valable, sinon le premier qui a une position
    if (best) {
      switchTo(*best, now);
      return;
    }
    const std::pair<int, std::string>* first = nullptr;
    int firstId = 0;
    for (const auto& kv : gnss_)
      if (!kv.second.fixes.empty() && (!first || kv.second.id < firstId)) {
        first = &kv.first;
        firstId = kv.second.id;
      }
    if (first) switchTo(*first, now);
    return;
  }
  if (!receiverValid(cur->second, now)) {  // estime, fix perdu, figé ou muet : tout de suite un autre valable
    better_ = {-1, std::string()};
    if (best) switchTo(*best, now);
    return;
  }
  if (best && *best != primary_ && bestRank > FixRank(cur->second.fixes.back().fix)) {
    if (better_ != *best) {
      better_ = *best;
      betterSince_ = now;
    } else if (now - betterSince_ >= o_.gnssBetterNs) {
      switchTo(*best, now);
    }
  } else {
    better_ = {-1, std::string()};
  }
}

void DirectRecipe::acceptPosition(const std::pair<int, std::string>& key, Gnss& g, const Fix& f, int64_t recv) {
  (void)key;
  if (g.same == 0 && !g.fixes.empty()) {  // vitesse entre deux positions acceptées différentes (position figée)
    const Fix& a = g.fixes.back();
    if (f.mono > a.mono && f.mono - a.mono <= o_.maxFixGapNs) {
      double n = 0, e = 0;
      Offset(a.lat, a.lon, f.lat, f.lon, n, e);
      g.movingSpeed = std::sqrt(n * n + e * e) / (double(f.mono - a.mono) * 1e-9);
    } else {
      g.movingSpeed = -1;
    }
  }
  g.fixes.push_back(f);
  Fix& x = g.fixes.back();
  x.rx = g.id;
  drChain(g.fixes.size() > 1 ? &g.fixes[g.fixes.size() - 2] : nullptr, x);
  if (x.fix == 6) {
    if (g.drStart < 0) g.drStart = x.mono;
  } else {
    g.drStart = -1;
  }
  x.drStart = x.fix == 6 ? g.drStart : -1;
  g.lastMono = x.mono;
  g.lastRecv = recv;
  g.recvs.push_back(recv);
  while (!g.recvs.empty() && recv - g.recvs.front() > kRateWindowNs) g.recvs.pop_front();
  if (ValidCode(x.fix) && !x.rmcV) {
    g.ref = x;
    g.hasRef = true;
  }
  while (!g.fixes.empty() && x.mono - g.fixes.front().mono > kKeepFixesNs) g.fixes.pop_front();
}

void DirectRecipe::syncTrack(const std::pair<int, std::string>& key) {
  if (key != primary_) return;
  const Gnss& g = gnss_[key];
  const int64_t end = track_.empty() ? kNoTime : track_.back().mono;
  size_t k = g.fixes.size();
  while (k > 0 && g.fixes[k - 1].mono > end) --k;
  for (; k < g.fixes.size(); ++k) {
    trackAppended(g.fixes[k]);
    track_.push_back(g.fixes[k]);
  }
  if (!track_.empty())
    while (track_.back().mono - track_.front().mono > kKeepFixesNs) track_.pop_front();
}

void DirectRecipe::trackAppended(const Fix& f) {
  // durée par code fix : écart à la position précédente de la piste, s'il ne dépasse pas `maxFixGapNs`
  if (!track_.empty()) {
    const Fix& p = track_.back();
    if (f.mono > p.mono && f.mono - p.mono <= o_.maxFixGapNs) fixSeconds_[p.fix] += double(f.mono - p.mono) * 1e-9;
  }
  std::string name;
  for (const auto& kv : gnss_)
    if (kv.second.id == f.rx) name = kv.second.name;
  if (f.fix == 6) {  // estime annoncée par le récepteur suivi
    if (rxSpanOpen_ && !drSpans_.empty() && drSpans_.back().receiver == name) {
      drSpans_.back().end = f.mono;
    } else if (drSpans_.size() < kMaxDrSpans) {
      drSpans_.push_back({false, name, f.mono, f.mono});
      rxSpanOpen_ = true;
    }
  } else {
    rxSpanOpen_ = false;
  }
}

bool DirectRecipe::addPosition(const std::pair<int, std::string>& key, Gnss& g, Fix f, int64_t recv) {
  // position figée : même position (à `kSamePositionM` près : 129029 et 129025 n'ont pas la même résolution) que la
  // précédente reçue, `freezeRepeats` fois de suite, alors que le bateau avance ; dès la dernière, positions écartées
  bool same = false;
  if (g.hasLast) {
    double n = 0, e = 0;
    Offset(g.lastLat, g.lastLon, f.lat, f.lon, n, e);
    same = std::sqrt(n * n + e * e) < kSamePositionM && referenceSpeed(g, f.mono) > o_.freezeMinSpeedMs;
  }
  g.hasLast = true;
  g.lastLat = f.lat;
  g.lastLon = f.lon;
  if (same) {
    ++g.same;
    if (g.same + 1 >= o_.freezeRepeats) {
      if (!g.frozen) {
        g.frozen = true;
        ++cnt_.gnssFrozen;
        changed_ = true;
      }
      selectReceiver(recv);
      syncTrack(primary_);
      return false;
    }
  } else {
    if (g.frozen) changed_ = true;
    g.same = 0;
    g.frozen = false;
  }
  // saut : position annoncée valide loin de la position attendue
  if (ValidCode(f.fix) && !f.rmcV && g.hasRef && f.mono - g.ref.mono <= o_.maxFixGapNs && g.hasVel &&
      f.mono - g.velRecv <= o_.maxFixGapNs) {
    const double thr = std::max(o_.jumpMinM, o_.jumpFactor * FixAccuracy(f.fix, f.hdop));
    const auto off = [&](const Fix& from) {
      double lat = from.lat, lon = from.lon;
      const double d = g.sog * double(f.mono - from.mono) * 1e-9;
      Shift(lat, lon, d * std::cos(g.cog * kDeg), d * std::sin(g.cog * kDeg));
      double n = 0, e = 0;
      Offset(lat, lon, f.lat, f.lon, n, e);
      return std::sqrt(n * n + e * e);
    };
    if (off(g.ref) > thr) {
      if (!g.cand.empty() && off(g.cand.back()) > thr) g.cand.clear();
      g.cand.push_back(f);
      ++cnt_.gnssJumps;
      if (static_cast<int>(g.cand.size()) < o_.jumpConfirm) {
        selectReceiver(recv);
        syncTrack(primary_);
        return false;
      }
      // positions concordantes : nouvelle trace (vrai saut du récepteur)
      cnt_.gnssJumps -= g.cand.size();
      ++cnt_.gnssNewTracks;
      std::vector<Fix> c;
      c.swap(g.cand);
      for (const Fix& x : c) acceptPosition(key, g, x, recv);
      selectReceiver(recv);
      syncTrack(primary_);
      return true;
    }
  }
  g.cand.clear();
  acceptPosition(key, g, f, recv);
  selectReceiver(recv);
  syncTrack(primary_);
  return true;
}

void DirectRecipe::mergePosition(const std::pair<int, std::string>& key, Gnss& g, int64_t recv) {
  Fix& x = g.fixes.back();
  drChain(g.fixes.size() > 1 ? &g.fixes[g.fixes.size() - 2] : nullptr, x);
  if (x.fix == 6) {
    if (g.drStart < 0) g.drStart = x.mono;
  } else {
    g.drStart = -1;
  }
  x.drStart = x.fix == 6 ? g.drStart : -1;
  if (ValidCode(x.fix) && !x.rmcV) {
    g.ref = x;
    g.hasRef = true;
  }
  for (auto it = track_.rbegin(); it != track_.rend() && it->mono >= x.mono; ++it)
    if (it->rx == x.rx && it->mono == x.mono) *it = x;
  selectReceiver(recv);
  syncTrack(key);
  syncTrack(primary_);
}

void DirectRecipe::courseReceived(Gnss& g, double cog, double sog, int64_t recv) {
  g.cog = cog;
  g.sog = sog;
  g.velRecv = recv;
  g.hasVel = true;
}

void DirectRecipe::attachCourse(Gnss& g, double cog, double sog, int64_t recv) {
  courseReceived(g, cog, sog, recv);
  if (g.fixes.empty()) return;
  Fix& f = g.fixes.back();
  if (f.cog >= 0 || recv - f.mono >= 1000000000LL) return;
  f.cog = cog;
  f.sog = sog;
  f.cogRecv = recv;
  for (auto it = track_.rbegin(); it != track_.rend() && it->mono >= f.mono; ++it)
    if (it->rx == f.rx && it->mono == f.mono) *it = f;
}

bool DirectRecipe::deadReckon(size_t end, int64_t t, DrPos& out) const {
  size_t k = end;
  while (k > 0 && !(ValidCode(track_[k - 1].fix) && !track_[k - 1].rmcV)) --k;
  if (k == 0) return false;  // aucune position valide
  const Fix& v = track_[k - 1];
  // la coupure (estime du récepteur, fix perdu) commence moins de `drStartMaxAgeNs` après la dernière position valide
  if (k < end && track_[k].mono - v.mono >= o_.drStartMaxAgeNs) return false;
  if (t - v.mono > o_.drHoldNs) return false;
  double cog = -1, sp = -1;
  if (v.cog >= 0 && v.sog >= 0) {
    cog = v.cog;
    sp = v.sog;
  } else {
    for (size_t j = k - 1; j-- > 0;) {
      const Fix& x = track_[j];
      if (v.mono - x.mono > o_.maxFixGapNs) break;
      if (x.cog >= 0 && x.sog >= 0) {
        cog = x.cog;
        sp = x.sog;
        break;
      }
    }
  }
  if (sp < 0) {  // cap et vitesse surface (VHW, PGN 128259) à l'instant de la position de départ
    const Sample* h = nullptr;
    auto pit = sel_[kHeading].first >= 0 ? providers_.find(sel_[kHeading]) : providers_.end();
    if (pit != providers_.end())
      for (auto it = pit->second.heading.rbegin(); it != pit->second.heading.rend(); ++it)
        if (it->mono <= v.mono) {
          if (v.mono - it->mono <= o_.maxFixGapNs) h = &*it;
          break;
        }
    const Sample* w = nullptr;
    for (auto it = stw_.rbegin(); it != stw_.rend(); ++it)
      if (it->mono <= v.mono) {
        if (v.mono - it->mono <= o_.maxFixGapNs) w = &*it;
        break;
      }
    if (!h || !w) return false;
    cog = h->v;
    sp = w->v;
  }
  out.lat = v.lat;
  out.lon = v.lon;
  const double d = sp * double(t - v.mono) * 1e-9;
  Shift(out.lat, out.lon, d * std::cos(cog * kDeg), d * std::sin(cog * kDeg));
  out.cog = cog;
  out.speed = sp;
  out.dist = d;
  out.from = k - 1;
  return true;
}

void DirectRecipe::drChain(const Fix* prev, Fix& x) {
  x.drBase = -1;
  x.drDist = 0;
  if (x.fix != 6 || !prev) return;
  double n = 0, e = 0;
  Offset(prev->lat, prev->lon, x.lat, x.lon, n, e);
  const double d = std::sqrt(n * n + e * e);
  if (prev->fix == 6) {
    if (prev->drBase >= 0) {
      x.drBase = prev->drBase;
      x.drDist = prev->drDist + d;
    }
  } else if (ValidCode(prev->fix) && !prev->rmcV) {
    x.drBase = FixAccuracy(prev->fix, prev->hdop);
    x.drDist = d;
  }
}

double DirectRecipe::fixThu(const Fix& f) const {
  if (ValidCode(f.fix)) return FixAccuracy(f.fix, f.hdop);
  if (f.fix == 6 && f.drBase >= 0) return f.drBase + o_.drK * f.drDist;
  return -1;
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
  p.recv = mono;
  p.below = below;
  p.timeErrS = skDepthErrS_;     // Signal K redaté (recette 0.11)
  p.shift = skDepthShift_;
  p.lateDoubtful = skDepthDoubtful_;
  p.mono = mono - sounderLatency(source, talker);  // instant de la mesure (Q37 b)
  bool known = false;
  const double dr = draft(source, talker, known, p.offset);
  p.tvu = tvuParams(source, talker);
  if (known) {
    p.z = below + dr;
  } else if (path != 2 && hasOffset && offset > 0) {
    p.z = below + offset;
  } else {
    p.z = below;
    p.doubtful = true;  // sous le transducteur : immersion inconnue (A-VALIDER Q16 b)
  }
  if (pingAttr_) {  // recette 0.12 : attributs du ping du Ping 1D
    p.attrs = true;
    p.bi = pingAttr_->bi;
    p.e1 = pingAttr_->e1;
    p.e2 = pingAttr_->e2;
    p.chan = pingAttr_->chan;
    p.fKhz = pingAttr_->fKhz;
  }
  if (path == 3 || path == 4) {  // sondeur NMEA 2000, Ping 1D : un seul chemin
    if (sd.path != path) addStream(sd, path);
    pending_[sd.stream].push_back(p);
    keepDepth(sd, mono, below);
  } else if (path == 1) {
    if (sd.path != 1) {
      if (sd.path == 2) {
        streams_[sd.stream].active = false;  // DBT remplacé par DPT, définitivement
        sd.series.clear();
      }
      cnt_.otherPath += sd.dbtWait.size();
      sd.dbtWait.clear();
      addStream(sd, 1);
    }
    pending_[sd.stream].push_back(p);
    keepDepth(sd, mono, below);
  } else if (sd.path == 2) {
    pending_[sd.stream].push_back(p);
    keepDepth(sd, mono, below);
  } else if (sd.path == 1) {
    ++cnt_.otherPath;
  } else {
    sd.dbtWait.emplace_back(mono, p);
  }
}

void DirectRecipe::keepDepth(Sounder& sd, int64_t recv, double below) {
  if (o_.pathOffsetEveryNs <= 0) return;
  sd.series.push_back({recv, below});
  // gardées : la fenêtre du calcul et la période entre deux calculs
  const int64_t keep = o_.pathOffset.windowNs + o_.pathOffsetEveryNs;
  size_t drop = 0;
  while (drop < sd.series.size() && recv - sd.series[drop].recv > keep) ++drop;
  if (drop > 256 || drop == sd.series.size()) sd.series.erase(sd.series.begin(), sd.series.begin() + drop);
}

void DirectRecipe::computePathOffsets(int64_t endNs) {
  std::vector<const Sounder*> v;
  for (const auto& kv : sounders_)
    if (kv.second.series.size() >= 2) v.push_back(&kv.second);
  for (size_t i = 0; i < v.size(); ++i)
    for (size_t j = i + 1; j < v.size(); ++j) {
      PathOffsetResult r;
      if (!EstimatePathOffset(v[i]->series, v[j]->series, endNs, o_.pathOffset, r) || !r.valid) continue;
      const auto key = [&](const Sounder* s) { return src_[static_cast<size_t>(s->source)].name + "/" + s->talker; };
      RecipePathOffset po;
      // r.lagNs > 0 : i reçu après j, j en avance
      po.ahead = key(r.lagNs >= 0 ? v[j] : v[i]);
      po.behind = key(r.lagNs >= 0 ? v[i] : v[j]);
      po.offsetNs = r.lagNs >= 0 ? r.lagNs : -r.lagNs;
      po.atUtcNs = utcAt(endNs, endNs);
      po.points = r.points;
      po.residualM = r.residualM;
      po.signalM = r.signalM;
      offsets_[std::make_pair(key(v[i]), key(v[j]))] = po;  // état lu chaque seconde : pas de status renvoyé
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
  int64_t gnssUtc = -1;
  if (decode::N2kGnssTime(m, gnssUtc)) clockMark(source, addr, "PGN " + std::to_string(m.pgn), mono, gnssUtc);
  else gnssUtc = -1;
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
      Gnss& g = receiver(key);
      g.n2kQuality = true;
      g.n2kFix = gp.method;
      g.n2kSats = gp.satellites;
      g.n2kHdop = gp.hdop;
      const int64_t tau = measureTime(source, mono, gnssUtc, false);  // heure du fix
      g.lag29 = mono - tau;
      if (!gp.hasPosition) {
        if (!ValidCode(gp.method)) {  // fix perdu annoncé (recette 0.6)
          g.lostRecv = mono;
          selectReceiver(mono);
          syncTrack(primary_);
        }
        return;
      }
      if (!g.fixes.empty() && tau < g.fixes.back().mono) {
        ++cnt_.timeBackwards;
        return;
      }
      Fix f;
      f.mono = tau;
      f.recv = mono;
      f.lat = gp.lat;
      f.lon = gp.lon;
      f.fix = gp.method;
      f.fromGga = true;
      f.sats = gp.satellites;
      f.hdop = gp.hdop;
      g.sentence = "PGN 129029";
      addPosition(key, g, f, mono);
      return;
    }
    case 129025: {
      double lat = 0, lon = 0;
      if (!decode::N2kRapidPosition(m, lat, lon)) return;
      auto it = gnss_.find(key);
      if (it == gnss_.end() || !it->second.n2kQuality) return;  // qualité encore inconnue
      Gnss& g = it->second;
      const int64_t tau = mono - (g.lag29 >= 0 ? g.lag29 : connLatency(source));  // retard de son 129029
      if (!g.fixes.empty() && tau < g.fixes.back().mono) {
        ++cnt_.timeBackwards;
        return;
      }
      Fix f;
      f.mono = tau;
      f.recv = mono;
      f.lat = lat;
      f.lon = lon;
      f.fix = g.n2kFix;
      f.fromGga = true;
      f.sats = g.n2kSats;
      f.hdop = g.n2kHdop;
      g.sentence = "PGN 129025";
      addPosition(key, g, f, mono);
      return;
    }
    case 129026: {  // rattachée à la dernière position du même appareil, comme VTG
      double cog = 0, sog = 0;
      if (!decode::N2kCogSog(m, cog, sog)) return;
      auto it = gnss_.find(key);
      if (it != gnss_.end()) attachCourse(it->second, cog, sog, mono);
      return;
    }
    case 128259: {  // vitesse surface (estime de HydroBridge sans route fond)
      double v = 0;
      if (decode::N2kWaterSpeed(m, v)) {
        const int64_t tau = mono - connLatency(source);
        if (stw_.empty() || tau >= stw_.back().mono) stw_.push_back({tau, v});
        while (!stw_.empty() && tau - stw_.front().mono > kKeepFixesNs) stw_.pop_front();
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
  // instant de la mesure : réception − latence de la connexion (Q37 c) ; jamais avant la précédente
  const int64_t tau = mono - connLatency(source);
  const auto later = [&](const std::deque<Sample>& d) {
    if (d.empty() || tau >= d.back().mono) return true;
    ++cnt_.timeBackwards;
    return false;
  };
  if (o_.useHeading && m.pgn == 127250) {
    double h = 0;
    if (!decode::N2kHeading(m, h)) return;
    auto& d = providers_[ProviderKey(source, addr + ":127250")].heading;
    if (!later(d)) return;
    d.push_back({tau, h});
    addN2kSample(source, m, kHeading, mono);
  } else if (o_.useAttitude && m.pgn == 127257) {
    bool hr = false, hp = false;
    double r = 0, pt = 0;
    if (!decode::N2kAttitude(m, hr, r, hp, pt)) return;
    Provider& p = providers_[ProviderKey(source, addr + ":127257")];
    if (!later(p.roll) || !later(p.pitch)) return;
    if (hr) p.roll.push_back({tau, r});
    if (hp) p.pitch.push_back({tau, pt});
    addN2kSample(source, m, kAttitude, mono);
  } else if (o_.useHeave && m.pgn == 127252) {
    double hv = 0;
    if (!decode::N2kHeave(m, hv)) return;
    auto& d = providers_[ProviderKey(source, addr + ":127252")].heave;
    if (!later(d)) return;
    d.push_back({tau, hv});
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
  if (firstRecv_ == kNoTime) firstRecv_ = mono;
  if (decode::N2kStream* ns = n2k_[static_cast<size_t>(source)].get()) {
    std::vector<decode::N2kMessage> msgs;
    ns->push(s, msgs);
    for (const auto& m : msgs) {
      if (ignoredSource(source, std::to_string(m.source))) {  // A-VALIDER Q42 c bis 3
        ++cnt_.ignored;
        continue;
      }
      onN2k(source, mono, m);
    }
    cnt_.n2kMessages = cnt_.n2kIncomplete = cnt_.n2kUnreadable = 0;
    for (const auto& x : n2k_)
      if (x) {
        cnt_.n2kMessages += x->messages();
        cnt_.n2kIncomplete += x->incomplete();
        cnt_.n2kUnreadable += x->unreadable();
      }
    return;
  }
  if (sk_[static_cast<size_t>(source)].sk) {
    onSignalK(source, mono, s);
    return;
  }
  if (bathycore::sonar::PingStream* ps = ping_[static_cast<size_t>(source)].get()) {  // recette 0.12
    bathycore::sonar::PingDecoder::Sinks sk;
    sk.echo = [&](const bathycore::sonar::PingEcho& e) { onPingEcho(source, mono, e); };
    sk.side = [&](const bathycore::sonar::PingSideScan& p) { onPingSide(source, mono, p); };
    ps->Push(reinterpret_cast<const uint8_t*>(s.data()), s.size(), sk);
    // Ping 1D : un 1212 attend le message suivant ; le flux d'un appareil réel envoie 1212 et 1300 d'un même ping à
    // la suite : rien n'est retardé au-delà du message suivant (le dernier ping d'une session est rendu à sa fin)
    if (ps->Stats().decoder.simulated && !simSource_[static_cast<size_t>(source)]) {
      simSource_[static_cast<size_t>(source)] = true;
      changed_ = true;
    }
    return;
  }
  if (s.size() > 8 && s.compare(0, 8, "$PHBSIM,") == 0 && decode::NmeaChecksumOk(s)) {
    if (!simSource_[source]) changed_ = true;
    simSource_[source] = true;
    return;
  }
  if (!o_.ignoredSources.empty()) {  // A-VALIDER Q42 c bis 3 : émetteur de la phrase (« GP », « PASHR »)
    std::string emitter, sentence;
    if (decode::NmeaEmitter(s, emitter, sentence) && ignoredSource(source, emitter)) {
      ++cnt_.ignored;
      return;
    }
  }
  int64_t gnssUtc = 0;
  std::string kind;
  if (decode::NmeaGnssTime(s, gnssUtc, &kind)) clockMark(source, kind.substr(0, 2), kind, mono, gnssUtc);
  decode::NmeaPositionReading pos;
  if (decode::NmeaPosition(s, pos)) {
    const auto key = std::make_pair(source, pos.talker);
    Gnss& g = receiver(key);
    if (pos.todNs >= 0 && g.todSeen == pos.todNs) {
      // même seconde : RMC et GGA fusionnées (position de la première) ; première écartée : la seconde aussi
      if (!g.todAccepted || g.fixes.empty()) {
        if (!pos.gga && pos.cogDeg >= 0 && pos.sogMs >= 0) courseReceived(g, pos.cogDeg, pos.sogMs, mono);
        return;
      }
      Fix& f = g.fixes.back();
      if (pos.gga) {
        g.sentence = "GGA";
        f.fix = pos.fix;  // la qualité de GGA prime (§ 2 bis)
        f.fromGga = true;
        f.sats = pos.satsUsed;
        f.hdop = pos.hdop;
      } else {
        if (!f.fromGga) f.fix = pos.fix;
        f.rmcV = !pos.statusValid;
        if (pos.cogDeg >= 0 && pos.sogMs >= 0) {
          f.cogRecv = mono;
          f.cog = pos.cogDeg;
          f.sog = pos.sogMs;
          courseReceived(g, pos.cogDeg, pos.sogMs, mono);
        }
      }
      mergePosition(key, g, mono);
      return;
    }
    const int64_t tau = measureTime(source, mono, pos.todNs, true);  // heure du fix (recette 0.4)
    if (!g.fixes.empty() && tau < g.fixes.back().mono) {
      ++cnt_.timeBackwards;
      return;
    }
    Fix f;
    f.mono = tau;
    f.recv = mono;
    f.tod = pos.todNs;
    f.lat = pos.lat;
    f.lon = pos.lon;
    f.fix = pos.fix;
    if (pos.gga) {
      f.fromGga = true;
      f.sats = pos.satsUsed;
      f.hdop = pos.hdop;
    } else {
      f.rmcV = !pos.statusValid;
      if (pos.cogDeg >= 0 && pos.sogMs >= 0) {
        f.cogRecv = mono;
        f.cog = pos.cogDeg;
        f.sog = pos.sogMs;
      }
    }
    g.todSeen = pos.todNs;
    g.sentence = pos.gga ? "GGA" : "RMC";
    // contrôles avec la route et la vitesse connues avant cette phrase ; celles de RMC servent ensuite
    g.todAccepted = addPosition(key, g, f, mono);
    if (!pos.gga && pos.cogDeg >= 0 && pos.sogMs >= 0) courseReceived(g, pos.cogDeg, pos.sogMs, mono);
    return;
  }
  double cog = 0, sog = 0;
  if (decode::NmeaCourse(s, cog, sog)) {  // VTG : rattachée à la position de la même seconde (même récepteur)
    auto it = gnss_.find(std::make_pair(source, std::string(s.substr(1, 2))));
    if (it != gnss_.end()) attachCourse(it->second, cog, sog, mono);
    return;
  }
  double stw = 0;
  if (decode::NmeaWaterSpeed(s, stw)) {  // vitesse surface (estime de HydroBridge sans route fond)
    const int64_t tau = mono - connLatency(source);
    if (stw_.empty() || tau >= stw_.back().mono) stw_.push_back({tau, stw});
    while (!stw_.empty() && tau - stw_.front().mono > kKeepFixesNs) stw_.pop_front();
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

void DirectRecipe::onSignalK(int source, int64_t mono, std::string_view msg) {
  SkConn& c = sk_[static_cast<size_t>(source)];
  // arrêt du serveur (recette 0.11) : connexion active muette plus de skStallNs ; tous les messages comptent
  if (c.lastArr >= 0) {
    const int64_t gap = mono - c.lastArr;
    if (gap > o_.skStallNs) {
      if (c.msgGaps.size() >= o_.skBusyMessages) {
        std::vector<int64_t> g(c.msgGaps.begin(), c.msgGaps.end());
        std::sort(g.begin(), g.end());
        if (g[(g.size() - 1) / 2] <= o_.skStallNs / 5) {
          c.stallFrom = c.lastArr;
          c.stallAt = mono;
          ++cnt_.signalKStalls;
        }
      }
    } else {
      c.msgGaps.push_back(gap);
      while (c.msgGaps.size() > o_.skBusyMessages) c.msgGaps.pop_front();
    }
  }
  c.lastArr = mono;
  std::vector<decode::SignalKValue> values;
  const decode::SignalKKind k = decode::ReadSignalK(msg, c.self, values);
  if (k == decode::SignalKKind::Unreadable) {
    ++cnt_.signalKUnreadable;
    return;
  }
  if (k == decode::SignalKKind::Hello) {  // (re)connexion : les valeurs qui suivent aussitôt viennent du cache
    c.hello = true;
    c.cacheUntil = mono + o_.signalKCacheNs;
    return;
  }
  if (k != decode::SignalKKind::Delta) return;
  if (c.hello && mono < c.cacheUntil) {
    cnt_.signalKCached += values.size();
    return;
  }
  for (const auto& v : values) {
    if (ignoredSource(source, v.source)) {
      ++cnt_.ignored;
      continue;
    }
    double errS = 0;
    bool doubtful = false;
    const int64_t t = skValueTime(c, v, mono, errS, doubtful);
    skDepthErrS_ = errS;
    skDepthDoubtful_ = doubtful;
    skDepthShift_ = mono - t;
    onSignalKValue(source, t, v);
    skDepthErrS_ = 0;
    skDepthDoubtful_ = false;
    skDepthShift_ = 0;
  }
}

// Recette 0.11 (A-VALIDER Q44 a) : instant d'une valeur Signal K, redatée à la cadence de sa source après un arrêt
// du serveur (règles en tête de DirectRecipe.h)
int64_t DirectRecipe::skValueTime(SkConn& c, const decode::SignalKValue& v, int64_t mono, double& errS,
                                  bool& doubtful) {
  errS = 0;
  doubtful = false;
  SkConn::Timing& k = c.timing[v.source + '\x1f' + v.path];
  const int64_t stallLen = c.stallAt >= 0 ? c.stallAt - c.stallFrom : 0;
  const bool afterStall = c.stallFrom >= 0 && k.lastArr >= 0 && k.lastArr <= c.stallFrom;
  const bool inBurst = c.stallAt >= 0 && mono - c.stallAt <= stallLen;
  int64_t t = mono;
  bool redated = false;
  if (inBurst && (afterStall || k.redating)) {
    std::vector<int64_t> g(k.gaps.begin(), k.gaps.end());
    std::sort(g.begin(), g.end());
    const size_t n = g.size();
    const int64_t period = n ? g[(n - 1) / 2] : 0;
    const int64_t spread = n ? g[3 * n / 4] - g[n / 4] : 0;
    if (n >= 8 && 4 * spread <= period) {
      const int64_t cand = k.lastT + period;
      const int64_t minShift = std::max<int64_t>(10000000, 3 * spread / 2);
      if (cand < mono - minShift && mono - cand <= stallLen + period) {
        t = cand;
        redated = true;
        ++k.steps;
        errS = std::sqrt(double(k.steps)) * double(spread) * 1e-9 / 1.349;
        ++cnt_.signalKRedated;
      }
    } else {
      doubtful = true;
    }
  } else if (inBurst && k.gaps.size() >= 8) {
    std::vector<int64_t> g(k.gaps.begin(), k.gaps.end());
    std::sort(g.begin(), g.end());
    const size_t n = g.size();
    if (4 * (g[3 * n / 4] - g[n / 4]) > g[(n - 1) / 2]) doubtful = true;  // source irrégulière dans la rafale
  }
  if (!redated) {
    k.redating = false;
    k.steps = 0;
  } else {
    k.redating = true;
  }
  if (k.lastArr >= 0 && !afterStall && !redated && !inBurst) {
    k.gaps.push_back(mono - k.lastArr);
    while (k.gaps.size() > o_.skCadenceGaps) k.gaps.pop_front();
  }
  k.lastArr = mono;
  k.lastT = t;
  return t;
}

void DirectRecipe::onSignalKValue(int source, int64_t mono, const decode::SignalKValue& v) {
  constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
  SkDevice& d = sk_[static_cast<size_t>(source)].dev[v.source];
  const auto key = std::make_pair(source, v.source);
  const std::string origin = v.pgn >= 0 ? "PGN " + std::to_string(v.pgn) : v.sentence;
  const std::string label = "Signal K" + (origin.empty() ? std::string() : " (" + origin + ")");
  const std::string& p = v.path;
  const bool num = v.value.type() == bathycore::util::Json::Number;
  if (p == "navigation.datetime") {
    int64_t utc = 0;
    if (decode::SignalKTime(v.value.str(), utc)) clockMark(source, v.source, label, mono, utc);
    return;
  }
  const bool nmea = !v.sentence.empty();  // venue d'une phrase NMEA 0183
  if (p == "navigation.gnss.methodQuality" || p == "navigation.gnss.satellites" ||
      p == "navigation.gnss.horizontalDilution") {
    int code = -1;
    if (p == "navigation.gnss.methodQuality") {
      code = decode::SignalKMethodQuality(v.value.str());
      if (code < 0) return;
    } else if (!num) {
      return;
    }
    Gnss& g = receiver(key);
    g.n2kQuality = true;
    if (code >= 0) {
      d.quality = true;
      g.n2kFix = code;
    } else if (p == "navigation.gnss.satellites") {
      g.n2kSats = static_cast<int>(v.value.num());
    } else {
      g.n2kHdop = v.value.num();
    }
    // qualité de la seconde ouverte par la dernière position (même PGN, ou NMEA 0183 : fusion de GGA) : la corrige
    if (d.epochAccepted && mono - d.epochRecv < o_.signalKMergeNs && (nmea ? d.epochNmea : origin == d.epochOrigin) &&
        !g.fixes.empty() && g.fixes.back().recv == d.epochRecv) {
      Fix& f = g.fixes.back();
      if (code >= 0) f.fix = code;
      else if (p == "navigation.gnss.satellites") f.sats = g.n2kSats;
      else f.hdop = g.n2kHdop;
      mergePosition(key, g, mono);
    }
    if (code >= 0 && !ValidCode(code)) {  // fix perdu annoncé (comme un 129029 sans position)
      g.lostRecv = mono;
      selectReceiver(mono);
      syncTrack(primary_);
    }
    return;
  }
  if (p == "navigation.position") {
    const auto& lat = v.value["latitude"];
    const auto& lon = v.value["longitude"];
    if (lat.type() != bathycore::util::Json::Number || lon.type() != bathycore::util::Json::Number) return;
    if (d.firstPos < 0) d.firstPos = mono;
    Gnss& g = receiver(key);
    // RMC et GGA d'une même seconde : la première position reçue est retenue, l'autre écartée
    if (nmea && d.epochNmea && mono - d.epochRecv < o_.signalKMergeNs && v.sentence != d.epochOrigin) return;
    int code = g.n2kFix;
    if (!d.quality) {
      if (!nmea && mono - d.firstPos < o_.signalKQualityWaitNs) return;  // qualité attendue (NMEA 2000)
      code = 1;  // autonome en attendant (NMEA 0183 : qualité de la même seconde reçue ensuite)
    }
    d.epochRecv = mono;
    d.epochOrigin = origin;
    d.epochNmea = nmea;
    d.epochAccepted = false;
    const int64_t tau = mono - connLatency(source);
    if (!g.fixes.empty() && tau < g.fixes.back().mono) {
      ++cnt_.timeBackwards;
      return;
    }
    Fix f;
    f.mono = tau;
    f.recv = mono;
    f.lat = lat.num();
    f.lon = lon.num();
    f.fix = code;
    f.fromGga = true;
    f.sats = d.quality ? g.n2kSats : -1;
    f.hdop = d.quality ? g.n2kHdop : -1;
    g.sentence = label;
    d.epochAccepted = addPosition(key, g, f, mono);
    return;
  }
  if (p == "navigation.courseOverGroundTrue" || p == "navigation.speedOverGround") {
    if (!num) return;
    if (p == "navigation.speedOverGround") {
      d.sog = v.value.num();
      d.sogRecv = mono;
    } else {
      d.cog = std::fmod(v.value.num() * kRadToDeg + 360.0, 360.0);
      d.cogRecv = mono;
    }
    // les deux de la même seconde (129026, RMC) : rattachées à la dernière position de la source
    if (d.cogRecv >= 0 && d.sogRecv >= 0 && d.sog >= 0 && std::llabs(d.cogRecv - d.sogRecv) < o_.signalKMergeNs) {
      auto it = gnss_.find(key);
      if (it != gnss_.end()) attachCourse(it->second, d.cog, d.sog, mono);
      d.cogRecv = d.sogRecv = -1;  // une fois
    }
    return;
  }
  if (p == "navigation.speedThroughWater") {
    if (!num) return;
    const int64_t tau = mono - connLatency(source);
    if (stw_.empty() || tau >= stw_.back().mono) stw_.push_back({tau, v.value.num()});
    while (!stw_.empty() && tau - stw_.front().mono > kKeepFixesNs) stw_.pop_front();
    return;
  }
  if (p == "navigation.magneticVariation") {
    if (num) {
      d.hasVar = true;
      d.varDeg = v.value.num() * kRadToDeg;
    }
    return;
  }
  if (p == "environment.depth.belowTransducer") {
    if (!num) return;
    if (skDepthDoubtful_) ++cnt_.signalKDoubtful;
    const int path = v.sentence == "DPT" ? 1 : v.sentence == "DBT" ? 2 : 3;
    onDepth(source, v.source, path, mono, v.value.num(), false, 0);
    return;
  }
  // cap, assiette, pilonnement : instant = réception − latence de la connexion ; jamais avant le précédent
  const int64_t tau = mono - connLatency(source);
  const auto later = [&](const std::deque<Sample>& q) {
    if (q.empty() || tau >= q.back().mono) return true;
    ++cnt_.timeBackwards;
    return false;
  };
  Quantity q = kHeading;
  int rank = 0;
  std::string what;
  if (p == "navigation.headingTrue" || p == "navigation.headingMagnetic") {
    if (!o_.useHeading || !num) return;
    double h = v.value.num() * kRadToDeg;
    if (p == "navigation.headingMagnetic") {
      if (!d.hasVar) return;  // magnétique sans déclinaison : inutilisable
      h += d.varDeg;
      rank = 2;
    }
    h = std::fmod(h + 720.0, 360.0);
    what = rank == 0 ? ":headingTrue" : ":headingMagnetic";
    auto& dq = providers_[ProviderKey(source, v.source + what)].heading;
    if (!later(dq)) return;
    dq.push_back({tau, h});
  } else if (p == "navigation.attitude") {
    if (!o_.useAttitude) return;
    const auto& r = v.value["roll"];
    const auto& pt = v.value["pitch"];
    const bool hr = r.type() == bathycore::util::Json::Number, hp = pt.type() == bathycore::util::Json::Number;
    if (!hr && !hp) return;
    what = ":attitude";
    Provider& pv = providers_[ProviderKey(source, v.source + what)];
    if (!later(pv.roll) || !later(pv.pitch)) return;
    if (hr) pv.roll.push_back({tau, r.num() * kRadToDeg});
    if (hp) pv.pitch.push_back({tau, pt.num() * kRadToDeg});
    q = kAttitude;
  } else if (p == "navigation.heave") {
    if (!o_.useHeave || !num) return;
    what = ":heave";
    auto& dq = providers_[ProviderKey(source, v.source + what)].heave;
    if (!later(dq)) return;
    dq.push_back({tau, v.value.num()});  // positif vers le haut (comme le PGN 127252)
    heaveSeen_ = true;
    q = kHeave;
  } else {
    return;
  }
  const ProviderKey pk(source, v.source + what);
  Provider& pv = providers_[pk];
  pv.source = source;
  pv.sentence = label;
  addSample(pk, q, rank, mono);
  for (auto* dq : {&pv.heading, &pv.roll, &pv.pitch, &pv.heave})
    while (!dq->empty() && mono - dq->front().mono > kKeepFixesNs) dq->pop_front();
}

int DirectRecipe::stateOf(const Fix& f, int64_t mono, bool& dr, bool& weak) const {
  int st = 0;
  if (f.fix == 0 || f.fix == 7) {
    st = 2;
  } else if (f.fix == 6) {
    dr = true;
    st = (f.drStart >= 0 && mono - f.drStart > o_.drMaxNs) ? 2 : 1;
  }
  if (f.rmcV) st = std::max(st, 1);  // statut « V » : au moins douteux
  // recette 0.6 (Q39 d) : HDOP élevé ou trop peu de satellites ⇒ au moins douteux
  if (ValidCode(f.fix) && (f.hdop > o_.hdopMax || (f.sats >= 0 && f.sats < o_.satsMin))) {
    weak = true;
    st = std::max(st, 1);
  }
  return st;
}

bool DirectRecipe::resolve(const Pending& p, int64_t now, Sounding& out, bool& wait, bool& system,
                           RecipeNavPoint* nav) {
  wait = false;
  int64_t tUtc = 0;
  if (soundingTime(p, now, tUtc, system) == 0) {
    wait = true;  // premier repère d'horloge attendu (début de session)
    return false;
  }
  // attentes depuis la réception d'une sonde Signal K redatée (recette 0.11)
  const int64_t waitNow = now - p.shift;
  if (track_.empty()) {
    wait = waitNow - p.mono < o_.positionWaitNs;
    return false;
  }
  const std::deque<Fix>& fx = track_;
  auto it2 = std::lower_bound(fx.begin(), fx.end(), p.mono, [](const Fix& f, int64_t m) { return f.mono < m; });
  const size_t end = static_cast<size_t>(std::distance(fx.begin(), it2));
  DrPos drp;
  bool hb = false;  // estime de HydroBridge (recette 0.6)
  const Fix* f1 = nullptr;
  const Fix* f2 = nullptr;
  if (it2 != fx.end()) f2 = &*it2;
  if (it2 != fx.begin()) f1 = &*std::prev(it2);
  if (f2 && f2->mono == p.mono) f1 = f2;
  bool doubtful = p.doubtful || p.lateDoubtful;
  bool nearest = false;  // position la plus proche faute de positions encadrantes : thu inconnue
  const Fix* a = nullptr;
  const Fix* b = nullptr;
  double w = 0;
  if (f1 && f2) {
    if (f2->mono - f1->mono <= o_.maxFixGapNs) {
      a = f1;
      b = f2;
      w = f2->mono == f1->mono ? 0.0 : double(p.mono - f1->mono) / double(f2->mono - f1->mono);
    } else if (deadReckon(end, p.mono, drp)) {  // coupure du GNSS : estime de HydroBridge
      hb = true;
    } else {  // positions trop espacées, pas d'estime possible : la plus proche
      a = b = (p.mono - f1->mono <= f2->mono - p.mono) ? f1 : f2;
      doubtful = nearest = true;
    }
  } else if (f1) {
    if (waitNow - p.mono < o_.positionWaitNs) {
      wait = true;  // position suivante attendue (jamais d'extrapolation avant)
      return false;
    }
    if (deadReckon(end, p.mono, drp)) {  // GNSS muet : estime de HydroBridge
      hb = true;
    } else {
      if (p.mono - f1->mono > o_.maxFixGapNs) return false;  // dernière position trop ancienne : écartée
      a = b = f1;
      doubtful = nearest = true;
    }
  } else {  // sonde antérieure à toute position
    if (f2->mono - p.mono > o_.maxFixGapNs) return false;
    a = b = f2;
    doubtful = nearest = true;
  }
  out = Sounding();
  bool dr = false, weak = false;
  int st = 0, worstFix = 0;
  if (hb) {
    a = b = &fx[drp.from];
    w = 0;
    out.lat = drp.lat;
    out.lon = drp.lon;
    st = std::max(stateOf(*a, p.mono, dr, weak), p.mono - a->mono > o_.drMaxNs ? 2 : 1);
    dr = true;
    worstFix = 6;
  } else {
    out.lat = a->lat + w * (b->lat - a->lat);
    double dlon = b->lon - a->lon;
    if (dlon > 180) dlon -= 360;
    if (dlon < -180) dlon += 360;
    out.lon = a->lon + w * dlon;
    if (out.lon > 180) out.lon -= 360;
    if (out.lon < -180) out.lon += 360;
    const int sa = stateOf(*a, p.mono, dr, weak), sb = stateOf(*b, p.mono, dr, weak);
    st = std::max(sa, sb);
    worstFix = sb > sa ? b->fix : a->fix;
  }
  if (doubtful) st = std::max(st, 1);
  // corrections navire (recette 0.2) : cap, assiette, pilonnement au temps de la sonde
  const std::array<double, 3>& off = p.offset;
  const bool any = off[0] != 0 || off[1] != 0 || off[2] != 0;
  double hdg = 0, roll = 0, pitch = 0, heave = 0;
  // instant de la résolution, indépendant du rythme des appels : sonde et position suivante reçues, sinon fin de
  // l'attente de la position
  const int64_t solved = std::max(p.recv, f2 ? f2->recv : p.mono + o_.positionWaitNs);
  const int rh = (any || nav) ? heading(p.mono, waitNow, a, b, w, solved, hdg) : 0;
  int ra = 0;
  if ((any || nav) && o_.useAttitude && sel_[kAttitude].first >= 0) {
    auto it = providers_.find(sel_[kAttitude]);
    if (it != providers_.end()) {
      const int r1 = interp(it->second.roll, p.mono, waitNow, false, roll);
      const int r2 = interp(it->second.pitch, p.mono, waitNow, false, pitch);
      if (r1 < 0 || r2 < 0) ra = -1;
      else if (r1 > 0 || r2 > 0) ra = 1;
      if (r1 <= 0) roll = 0;
      if (r2 <= 0) pitch = 0;
    }
  }
  int rv = 0;
  if (o_.useHeave && sel_[kHeave].first >= 0) {
    auto it = providers_.find(sel_[kHeave]);
    if (it != providers_.end()) rv = interp(it->second.heave, p.mono, waitNow, false, heave);
  }
  if (rh < 0 || ra < 0 || rv < 0) {
    wait = true;  // mesure suivante attendue
    return false;
  }
  if (ra <= 0) roll = pitch = 0;
  if (nav) {  // point de la piste : position du point de référence, sans compteur ni résumé
    nav->lat = out.lat;
    nav->lon = out.lon;
    nav->fix = worstFix;
    nav->state = st;
    nav->deadReckoning = dr;
    nav->hasHeading = rh > 0;
    nav->headingDeg = rh > 0 ? hdg : 0;
    nav->hasAttitude = ra > 0;
    nav->rollDeg = roll;
    nav->pitchDeg = pitch;
    nav->hasHeave = rv > 0;
    nav->heaveM = rv > 0 ? heave : 0;
    nav->thuM = -1;
    if (!nearest) {
      double thu = -1, speed = 0;
      if (hb) {
        thu = fixThu(*a);
        if (thu >= 0) thu += o_.drK * drp.dist;
        speed = drp.speed;
      } else {
        const double ta = fixThu(*a), tb = fixThu(*b);
        thu = (ta < 0 || tb < 0) ? -1 : std::max(ta, tb);
        if (b->mono > a->mono) {
          double n = 0, e = 0;
          Offset(a->lat, a->lon, b->lat, b->lon, n, e);
          speed = std::sqrt(n * n + e * e) / (double(b->mono - a->mono) * 1e-9);
        } else if (a->sog >= 0) {
          speed = a->sog;
        }
      }
      if (thu >= 0) thu += std::max(0.0, speed) * o_.timeErrS;
      nav->thuM = thu;
    }
    nav->utcNs = tUtc;
    nav->systemTime = system;
    const bool gnssSim = primary_.first >= 0 && simSource_[primary_.first];
    nav->simulated = o_.sessionSimulated || gnssSim || a->fix == 8 || b->fix == 8;
    return true;
  }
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
  // thu (recettes 0.7, 0.8) : précision des positions, estime, erreur de temps × vitesse, bras de levier
  double thu = -1;
  if (!nearest) {
    double speed = 0;
    if (hb) {
      thu = fixThu(*a);
      if (thu >= 0) thu += o_.drK * drp.dist;
      speed = drp.speed;
    } else {
      const double ta = fixThu(*a), tb = fixThu(*b);
      thu = (ta < 0 || tb < 0) ? -1 : std::max(ta, tb);
      if (b->mono > a->mono) {
        double n = 0, e = 0;
        Offset(a->lat, a->lon, b->lat, b->lon, n, e);
        speed = std::sqrt(n * n + e * e) / (double(b->mono - a->mono) * 1e-9);
      } else if (a->sog >= 0) {
        speed = a->sog;
      }
    }
    if (thu >= 0) thu += std::max(0.0, speed) * (o_.timeErrS + p.timeErrS);
  }
  const double lever = std::sqrt(xl * xl + yl * yl);
  if (xl != 0 || yl != 0) {
    if (rh > 0) {
      const double ch = std::cos(hdg * kDeg), sh = std::sin(hdg * kDeg);
      Shift(out.lat, out.lon, ch * xl - sh * yl, sh * xl + ch * yl);
      if (thu >= 0) thu += lever * o_.headingErrDeg * kDeg;
    } else {
      ++cnt_.noHeading;
      if (thu >= 0) thu += lever;  // décalage horizontal non appliqué
    }
  }
  out.thu = thu >= 0 ? static_cast<float>(thu) : bathycore::model::kNoValue;
  out.state = static_cast<SoundingState>(st);
  out.fix = static_cast<uint8_t>(worstFix);
  if (hb) {
    ++cnt_.hbDeadReckoning;
    // période d'estime de HydroBridge : de sa position de départ à la dernière sonde placée
    const Fix& from = fx[drp.from];
    auto sp = hbSpans_.find(from.mono);
    if (sp != hbSpans_.end()) {
      drSpans_[sp->second].end = std::max(drSpans_[sp->second].end, p.mono);
    } else if (drSpans_.size() < kMaxDrSpans) {
      std::string name;
      for (const auto& kv : gnss_)
        if (kv.second.id == from.rx) name = kv.second.name;
      hbSpans_[from.mono] = drSpans_.size();
      drSpans_.push_back({true, name, from.mono, p.mono});
      rxSpanOpen_ = false;
    }
  }
  if (weak) ++cnt_.weakGeometry;
  out.deadReckoning = dr;
  out.z = static_cast<float>(z);
  // tvu (recette 0.9, A-VALIDER Q41) : inconnue si l'immersion l'est (profondeur sous le transducteur)
  if (p.doubtful) {
    out.tvu = bathycore::model::kNoValue;
  } else {
    const TvuParams& tp = p.tvu;
    const double hv = rv > 0 ? o_.tvuHeaveM : o_.tvuHeaveMissingM;
    const double bz = tp.b * z;
    double u = 1.96 * std::sqrt(tp.aM * tp.aM + bz * bz + tp.draftM * tp.draftM + hv * hv);
    if (ra <= 0) u += std::sqrt(off[0] * off[0] + off[1] * off[1]) * std::sin(o_.tvuAttitudeMissingDeg * kDeg);
    out.tvu = static_cast<float>(u);
  }
  out.t_us = tUtc / 1000;
  if (p.attrs) {  // recette 0.12 : sonde d'un ping du Ping 1D
    out.bi = p.bi;
    out.e1 = p.e1;
    out.e2 = p.e2;
    out.chan = p.chan;
    out.f_khz = p.fKhz;
  }
  const bool gnssSim = primary_.first >= 0 && simSource_[primary_.first];
  out.simulated = o_.sessionSimulated || gnssSim || a->fix == 8 || b->fix == 8;
  return true;
}

void DirectRecipe::onPingEcho(int source, int64_t mono, const bathycore::sonar::PingEcho& e) {
  ++cnt_.pingEchoes;
  if (o_.sonarPings) {
    SonarItem it;
    it.source = source;
    it.p.mono = mono - sounderLatency(source, std::string());
    it.p.recv = mono;
    it.echo = std::make_shared<const bathycore::sonar::PingEcho>(e);
    queueSonar(std::move(it));
  }
  if (!(std::isfinite(e.distanceM) && e.distanceM > 0)) {
    ++cnt_.pingNoBottom;  // fond non trouvé par l'appareil : ni sonde ni attribut
    return;
  }
  bathycore::sonar::BottomPing bp;
  bathycore::sonar::EchoBottom(e, o_.bottom, bp);
  Pending a;
  a.chan = e.chan;
  a.fKhz = static_cast<uint16_t>(std::lround(e.fKHz));
  if (bp.status == bathycore::sonar::BottomStatus::kOk) {
    ++cnt_.pingAttributes;
    a.bi = bp.biRaw;
    a.e1 = bp.e1Raw;
    a.e2 = bp.e2Raw;
  }
  pingAttr_ = &a;
  onDepth(source, std::string(), 4, mono, e.distanceM, false, 0);
  pingAttr_ = nullptr;
}

void DirectRecipe::onPingSide(int source, int64_t mono, const bathycore::sonar::PingSideScan& p) {
  ++cnt_.pingSide;
  if (!o_.sonarPings) return;
  SonarItem it;
  it.source = source;
  it.p.mono = mono - sounderLatency(source, std::string());
  it.p.recv = mono;
  it.side = std::make_shared<const bathycore::sonar::PingSideScan>(p);
  queueSonar(std::move(it));
}

void DirectRecipe::queueSonar(SonarItem it) {
  sonarQ_.push_back(std::move(it));
  while (sonarQ_.size() > std::max<size_t>(1, o_.sonarQueueMax)) {
    sonarQ_.pop_front();
    ++cnt_.sonarDropped;
  }
}

void DirectRecipe::pollSonar(int64_t now, std::vector<RecipeSonarPing>& out) {
  std::lock_guard<std::mutex> lk(m_);
  while (!sonarQ_.empty()) {
    SonarItem& it = sonarQ_.front();
    Sounding s;
    RecipeSonarPing r;
    bool wait = false, system = false;
    if (resolve(it.p, now, s, wait, system, &r.nav)) {
      r.hasNav = true;
      r.utcNs = r.nav.utcNs;
      r.systemTime = r.nav.systemTime;
    } else if (wait) {
      break;
    } else {  // sans position : rendu sans navigation, à son heure
      int64_t utc = 0;
      if (soundingTime(it.p, now, utc, system) == 0) break;
      r.utcNs = utc;
      r.systemTime = system;
    }
    r.source = it.source;
    r.simulated = o_.sessionSimulated || simSource_[static_cast<size_t>(it.source)] || (r.hasNav && r.nav.simulated);
    r.echo = std::move(it.echo);
    r.side = std::move(it.side);
    out.push_back(std::move(r));
    sonarQ_.pop_front();
  }
}

void DirectRecipe::pollNav(int64_t now, std::vector<RecipeNavPoint>& out) {
  std::lock_guard<std::mutex> lk(m_);
  if (o_.navTrackNs <= 0 || firstRecv_ == kNoTime) return;
  if (navNext_ == kNoTime) {  // premier instant : multiple de la période après la première phrase
    const int64_t q = firstRecv_ / o_.navTrackNs;
    navNext_ = (q + (q * o_.navTrackNs < firstRecv_ ? 1 : 0)) * o_.navTrackNs;
  }
  // demandes jusqu'à la dernière phrase reçue (même résultat en direct et en rejeu)
  while (navNext_ <= lastMono_) {
    Pending p;
    p.mono = p.recv = navNext_;
    navQ_.push_back(p);
    navNext_ += o_.navTrackNs;
  }
  while (!navQ_.empty()) {
    Sounding s;
    RecipeNavPoint np;
    bool wait = false, system = false;
    if (!resolve(navQ_.front(), now, s, wait, system, &np)) {
      if (wait) break;
      navQ_.pop_front();  // sans position : écarté
      continue;
    }
    out.push_back(np);
    navQ_.pop_front();
  }
}

void DirectRecipe::poll(int64_t now, std::vector<Sounding>& out) {
  std::lock_guard<std::mutex> lk(m_);
  for (auto& kv : sounders_) {  // sondeurs sans DPT : DBT après la fenêtre de choix
    Sounder& sd = kv.second;
    if (sd.path != 0 || now - sd.firstMono < o_.pathWindowNs) continue;
    addStream(sd, 2);
    for (auto& w : sd.dbtWait) {
      pending_[sd.stream].push_back(w.second);
      keepDepth(sd, w.second.recv, w.second.below);
    }
    sd.dbtWait.clear();
  }
  for (size_t i = 0; i < streams_.size(); ++i) {
    RecipeStream& rs = streams_[i];
    auto& q = pending_[i];
    while (!q.empty()) {
      Sounding s;
      bool wait = false, system = false;
      if (!resolve(q.front(), now, s, wait, system)) {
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
        if (system) ++cnt_.systemTime;
        recent_[i].push_back(q.front().mono);
      }
      q.pop_front();
    }
    auto& r = recent_[i];
    TrimSamples(r, now);
    rs.rateHz = Rate(r);
  }
  // écart entre chemins : fenêtres qui finissent à première phrase + k × période, mesures reçues jusque-là
  if (o_.pathOffsetEveryNs > 0 && firstRecv_ != kNoTime) {
    const int64_t end = firstRecv_ + (lastMono_ - firstRecv_) / o_.pathOffsetEveryNs * o_.pathOffsetEveryNs;
    if (end > firstRecv_ && (lastOffsetEnd_ == kNoTime || end > lastOffsetEnd_)) {
      lastOffsetEnd_ = end;
      computePathOffsets(end);
    }
  }
  // sources de cap / assiette / pilonnement visibles : status à renvoyer
  std::string sig;
  for (int q = 0; q < kQuantities; ++q) {
    const RecipeNavSource ns = navSource(static_cast<Quantity>(q));
    sig += ns.known ? std::to_string(ns.source) + ns.sentence + ns.variant + ";" : std::string("-;");
  }
  // horloge : GNSS ou PC, source, sauts
  sig += std::to_string(o_.gnssClock && clock_.known()) + ";" + std::to_string(clock_.source()) + clock_.device() +
         ";" + std::to_string(clock_.jumps().size());
  if (sig != lastNavSig_) changed_ = true;
  lastNavSig_ = sig;
  // état GNSS visible (récepteur, fix, estime du récepteur ou de HydroBridge) : status à renvoyer
  const RecipeGnss gs = gnssState();
  const std::string gsig = std::to_string(gs.known) + ";" + std::to_string(gs.source) + gs.talker + ";" +
                           std::to_string(gs.fix) + ";" + std::to_string(gs.drSinceUs >= 0) + ";" +
                           std::to_string(gs.hbDr);
  if (gsig != lastGnssSig_) changed_ = true;
  lastGnssSig_ = gsig;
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
  return gnssState();
}

RecipeGnssSummary DirectRecipe::gnssSummary() const {
  std::lock_guard<std::mutex> lk(m_);
  RecipeGnssSummary r;
  r.fixSeconds = fixSeconds_;
  for (const DrSpan& d : drSpans_)
    r.drPeriods.push_back({d.hb, d.receiver, utcAt(d.start, d.start), utcAt(d.end, d.end)});
  std::stable_sort(r.drPeriods.begin(), r.drPeriods.end(),
                   [](const RecipeDrPeriod& a, const RecipeDrPeriod& b) { return a.startUtcNs < b.startUtcNs; });
  r.jumps = cnt_.gnssJumps;
  r.frozen = cnt_.gnssFrozen;
  r.switches = switches_;
  return r;
}

std::vector<RecipeGnssSwitch> DirectRecipe::gnssSwitches() const {
  std::lock_guard<std::mutex> lk(m_);
  return switches_;
}

RecipeGnss DirectRecipe::gnssState() const {
  RecipeGnss g;
  for (const auto& kv : gnss_)
    if (!kv.second.fixes.empty()) ++g.receivers;
  auto it = gnss_.find(primary_);
  if (it == gnss_.end() || it->second.fixes.empty()) return g;
  const Fix& f = it->second.fixes.back();
  g.known = true;
  g.source = primary_.first;
  g.talker = primary_.second;
  g.receiver = it->second.name;
  g.sentence = it->second.sentence;
  g.drAgeNs = f.drStart >= 0 ? std::max<int64_t>(0, lastMono_ - f.drStart) : -1;
  g.fix = f.fix;
  g.valid = !f.rmcV && f.fix > 0;
  g.satsUsed = f.sats;
  g.hdop = f.hdop;
  g.drSinceUs = f.drStart >= 0 ? utcAt(f.drStart, lastMono_) / 1000 : -1;
  g.simulated = o_.sessionSimulated || simSource_[static_cast<size_t>(primary_.first)] || f.fix == 8;
  const Gnss& r = it->second;
  const bool receiverDr = f.fix == 6 && !r.frozen && lastMono_ - r.lastRecv <= silence(r);
  DrPos d;
  if (!receiverDr && !receiverValid(r, lastMono_) && deadReckon(track_.size(), lastMono_, d)) {
    // récepteur suivi muet, figé ou sans fix (aucun autre valable) : estime de HydroBridge
    g.hbDr = true;
    g.valid = false;
    g.fix = 6;
    g.drSinceUs = utcAt(track_[d.from].mono, lastMono_) / 1000;
    g.drAgeNs = std::max<int64_t>(0, lastMono_ - track_[d.from].mono);
    g.drCogDeg = d.cog;
    g.drSpeedMs = d.speed;
  }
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
    if (!track_.empty()) {
      const Fix& f = track_.back();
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

RecipeClock DirectRecipe::clock() const {
  std::lock_guard<std::mutex> lk(m_);
  RecipeClock c;
  c.source = clock_.source();
  c.device = clock_.device();
  c.sentence = clock_.sentence();
  c.marks = clock_.marks();
  c.rejected = clock_.rejected();
  int64_t d = 0;
  if (o_.gnssClock && clock_.offsetAt(lastMono_, d)) {
    c.gnss = true;
    c.pcMinusGnssNs = utc_(lastMono_) - (lastMono_ - d);
    c.lastMarkAgeNs = lastMono_ - clock_.lastRecv();
  }
  for (const auto& j : clock_.jumps()) c.jumps.push_back({j.gnssNs, j.stepNs, j.sourceChanged});
  return c;
}

std::vector<RecipePathOffset> DirectRecipe::pathOffsets() const {
  std::lock_guard<std::mutex> lk(m_);
  std::vector<RecipePathOffset> v;
  for (const auto& kv : offsets_) v.push_back(kv.second);
  return v;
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
