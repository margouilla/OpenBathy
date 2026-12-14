// OpenBathy - libs/sonar : lecture des journaux EdgeTech JSF, T19g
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

// Écrit d'après la description publique d'EdgeTech, « JSF File and Message Descriptions » (document 0023492,
// révision S du 2026-12-08, centre de documents d'edgetech.com) ; hypothèses notées dans docs/DECISIONS.md.
// Petit-boutien. Le format n'a pas de somme de contrôle : marques et tailles sont contrôlées.
//
// Message : entête de 16 octets (0 marque 0x1601 u16, 2 version du protocole u8, 4 type u16, 7 sous-système u8,
//   8 voie u8, 12 taille de la suite i32), puis la suite. Types autres que 80 sautés par leur taille.
// Message 80 (données sonar d'une voie : 240 octets puis les échantillons) :
//     0 secondes depuis 1970 i32      4 début de la fenêtre (échantillons) u32     8 n° du ping u32
//    16 bits de poids fort u16 (0-3 fréquence de début, 4-7 de fin, 8-11 nombre d'échantillons ; protocole ≥ 0xA)
//    18 bits de poids faible u16 (0-7 fraction de l'intervalle, 8-15 fraction de la route)
//    20 u16 (0-3 centièmes de nœud)   30 validité u16   34 format des données i16 (0 enveloppe, 1 et 9 complexe,
//    2 brut ; > 255 propriétaire)     80 longitude, 84 latitude i32   88 unités i16 (2 : minutes × 10 000)
//   114 échantillons u16             116 intervalle d'échantillonnage (ns) u32
//   126 / 128 fréquences de début / fin (daHz) u16   144 altitude (mm) i32   148 célérité f32   152 mélangeur f32
//   156 année i16   158 jour i16      168 facteur de poids N i16 (échantillon × 2^-N)
//   172 cap (1/100 °) u16            192 route (°) i16   194 vitesse (1/10 nœud) i16
//   200 ms depuis minuit u32         226 température (1/10 °C) i16
// Validité : bit 0 position, 1 route, 2 vitesse, 3 cap, 6 altitude, 8 température, 13 position interpolée
// (position du sonar ; sinon dernière position de navigation reçue), 14 célérité.
// Sous-systèmes 20, 21, 22 : latéral (voie 0 bâbord, 1 tribord) ; autres (0 sédiments, 40… bathymétrie) : voies seules.

#include <algorithm>
#include <cmath>
#include <cstring>

#include "SonarLogFormats.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;
using detail::AsF32;
using detail::AsI16;
using detail::AsI32;
using detail::LeU16;
using detail::LeU32;

namespace {

constexpr uint16_t kMarker = 0x1601;
constexpr size_t kHead = 16, kSonarHead = 240;
constexpr int kSonarData = 80;
constexpr double kFt = 0.3048;

bool IsSideSub(int sub) { return sub >= 20 && sub <= 22; }

// Champs utiles d'un message 80 (b : début de la suite, après l'entête de 16 octets)
struct Msg80 {
  int version = 0, sub = 0, chan = 0;
  uint32_t ping = 0, start = 0, n = 0;
  int format = 0;
  detail::SampleKind kind = detail::SampleKind::kU16;
  bool readable = false;
  int16_t weight = 0;
  double intervalNs = 0;
  uint16_t valid = 0;
};

bool KindOfFormat(int f, detail::SampleKind& k) {
  switch (f) {
    case 0: k = detail::SampleKind::kU16; return true;
    case 1: case 9: k = detail::SampleKind::kI16Complex; return true;
    case 2: k = detail::SampleKind::kI16Abs; return true;
    default: return false;
  }
}

Msg80 Parse80(const uint8_t* h) {
  const uint8_t* b = h + kHead;
  Msg80 m;
  m.version = h[2];
  m.sub = h[7];
  m.chan = h[8];
  m.start = LeU32(b + 4);
  m.ping = LeU32(b + 8);
  const uint16_t msb = LeU16(b + 16), lsb = LeU16(b + 18);
  m.n = LeU16(b + 114);
  if (m.version >= 0xA) m.n |= (uint32_t)((msb >> 8) & 0xF) << 16;
  m.intervalNs = LeU32(b + 116);
  if (m.version >= 0xB) m.intervalNs += (lsb & 0xFF) / 256.0;
  m.valid = LeU16(b + 30);
  m.format = AsI16(LeU16(b + 34));
  m.readable = KindOfFormat(m.format, m.kind);
  m.weight = AsI16(LeU16(b + 168));
  return m;
}

// Heure UTC du ping (ms) ; -1 si inconnue
long long PingUtcMs(const uint8_t* h) {
  const uint8_t* b = h + kHead;
  const int32_t sec = AsI32(LeU32(b));
  const uint32_t msToday = LeU32(b + 200);
  if (sec > 0) return (long long)sec * 1000 + msToday % 1000;
  const int y = AsI16(LeU16(b + 156)), d = AsI16(LeU16(b + 158));  // protocoles anciens : année, jour
  if (y < 1970 || y > 2200 || d < 1 || d > 366 || msToday >= 86400000u) return -1;
  return (detail::DaysFromCivil(y, 1, 1) + d - 1) * 86400000LL + msToday;
}

// Portée du dernier échantillon (m)
double RangeOf(const uint8_t* h, const Msg80& m) {
  const uint8_t* b = h + kHead;
  const float c0 = AsF32(LeU32(b + 148));
  const double c = (m.valid & (1u << 14)) && c0 >= 1300 && c0 <= 1700 ? c0 : 1500.0;
  return ((double)m.start + m.n) * m.intervalNs * 1e-9 * c / 2;
}

}  // namespace

bool SonarLog::OpenJsf(const std::string& path, std::string& err) {
  if (!OpenFileForBlocks(path, err)) return false;
  auto bad = [&](const char* what) {  // what : déjà traduit
    Close();
    err = util::Format(Tr("Journal JSF illisible : {0}"), {what});
    return false;
  };
  if (total_ < (long long)kHead) return bad(Tr("entête coupé"));
  const uint8_t* h0 = At(0, kHead);
  if (!h0) return bad(Tr("lecture impossible"));
  version_ = h0[2];
  auto st = std::make_unique<JsfState>();
  // premiers messages : sous-systèmes du latéral, date du premier ping, référence des niveaux
  std::map<int32_t, long long> hist;
  int calib = 0;
  bool dated = false;
  std::map<int, bool> subs;
  long long pos = 0;
  for (int count = 0; count < 20000 && pos + (long long)kHead <= total_; ++count) {
    const uint8_t* h = At(pos, kHead);
    if (!h || LeU16(h) != kMarker) break;
    const int32_t size = AsI32(LeU32(h + 12));
    if (size < 0 || pos + (long long)kHead + size > total_) break;
    if (LeU16(h + 4) == kSonarData && size >= (int32_t)kSonarHead) {
      const uint8_t* mh = At(pos, kHead + kSonarHead);
      if (!mh) break;
      const Msg80 m = Parse80(mh);
      if (!dated) {
        const long long t = PingUtcMs(mh);
        if (t >= 0) startDate_ = (uint32_t)std::clamp<long long>(t / 1000, 0, 0xFFFFFFFFLL);
        dated = true;
      }
      const uint64_t bytes = (uint64_t)m.n * detail::SampleBytes(m.kind);
      if (IsSideSub(m.sub) && m.chan <= 1) {
        subs[m.sub] = true;
        if (levelWanted_ == kLevelAuto && m.readable && calib < detail::kCalibRecords &&
            kSonarHead + bytes <= (uint64_t)size && bytes <= detail::kLogBlock) {
          ++calib;
          const uint8_t* d = bytes ? At(pos + (long long)(kHead + kSonarHead), (size_t)bytes) : nullptr;
          const size_t b = detail::SampleBytes(m.kind);
          for (uint32_t i = 0; d && i < m.n; ++i) {
            const int32_t v = detail::RawLevel(d + (size_t)i * b, m.kind);
            if (v != INT32_MIN) ++hist[v - 16 * m.weight];
          }
        }
      }
    }
    pos += (long long)kHead + size;
  }
  st->sideSub = subs.empty() ? -1 : subs.begin()->first;  // fréquence la plus basse : plus petit sous-système
  st->first = 0;
  levelOff_ = levelWanted_ != kLevelAuto ? levelWanted_ : detail::LevelReference(hist);
  startSeen_ = true;
  st->openNotes = notes_;
  format_ = kFormatJsf;
  jsf_ = std::move(st);
  Rewind();
  return true;
}

bool SonarLog::NextJsf(SonarFrame& fr) {
  if (!jsf_) return false;
  JsfState& st = *jsf_;
  // trame d'un ping : bords réunis (latéral) ou voie seule ; champs de navigation du premier bord présent
  auto build = [&](const long long msg[2], bool composite) {
    detail::SideRec s[2];
    SonarFrame f;
    bool base = false;
    for (int k = 0; k < 2; ++k) {
      if (msg[k] < 0) continue;
      const uint8_t* h = At(msg[k], kHead + kSonarHead);
      if (!h) continue;
      const Msg80 m = Parse80(h);
      s[k].has = true;
      s[k].hdr = msg[k];
      s[k].data = msg[k] + (long long)(kHead + kSonarHead);
      s[k].n = m.n;
      s[k].pad = m.start;
      s[k].range = RangeOf(h, m);
      f.size += (uint32_t)std::min<long long>(AsI32(LeU32(h + 12)) + (long long)kHead, 0x7FFFFFFF);
      if (base) continue;
      base = true;
      const uint8_t* b = h + kHead;
      f.pos = msg[k];
      f.date = startDate_;
      f.posCode = kPosSemicircles;
      const long long utc = PingUtcMs(h);
      if (utc >= 0 && startDate_ != 0)
        f.timeMs = (int32_t)std::clamp<long long>(utc - (long long)startDate_ * 1000, INT32_MIN, INT32_MAX);
      if (m.valid & 1u) {
        if (AsI16(LeU16(b + 88)) == 2) {
          const double lon = AsI32(LeU32(b + 80)) / 600000.0, lat = AsI32(LeU32(b + 84)) / 600000.0;
          if ((lon != 0 || lat != 0) && std::fabs(lat) <= 90 && std::fabs(lon) <= 180) {
            f.east = detail::Semicircles(lon);
            f.north = detail::Semicircles(lat);
            f.flags |= kFlagPosition;
            // A-VALIDER Q63 b : position du sonar seulement avec le drapeau 13 « Position Interpolated » ; sinon
            // dernière position de navigation reçue par Discover, layback non appliqué (EdgeTech 0023492 rév. S,
            // message 80, octets 80-87)
            f.sensorPos = (m.valid & (1u << 13)) != 0;
          }
        } else {
          ++st.projected;
        }
      }
      if (m.valid & (1u << 3)) {
        f.headingRad = (float)(std::fmod(LeU16(b + 172) / 100.0, 360.0) * M_PI / 180.0);
        f.flags |= kFlagHeading;
      }
      if (m.valid & (1u << 1)) {
        double c = AsI16(LeU16(b + 192));
        if (m.version >= 0xB) c += (LeU16(b + 18) >> 8) / 100.0;
        c = std::fmod(c, 360.0);
        if (c < 0) c += 360.0;
        f.cogRad = (float)(c * M_PI / 180.0);
        f.flags |= kFlagTrack;
      }
      if (m.valid & (1u << 2)) {
        double v = AsI16(LeU16(b + 194)) / 10.0;
        if (m.version >= 0xC) v += (LeU16(b + 20) & 0xF) / 100.0;
        f.gpsSpeedKn = (float)v;
        f.flags |= kFlagGpsSpeed;
      }
      if (m.valid & (1u << 6)) {
        const int32_t mm = AsI32(LeU32(b + 144));
        if (mm > 0) f.depthFt = (float)(mm / 1000.0 / kFt);
      }
      if (m.valid & (1u << 8)) {
        f.tempC = (float)(AsI16(LeU16(b + 226)) / 10.0);
        f.flags |= kFlagTemperature;
      }
      const uint16_t msb = LeU16(b + 16);
      uint32_t fs = LeU16(b + 126), fe = LeU16(b + 128);
      if (m.version >= 0xA) {
        fs |= (uint32_t)(msb & 0xF) << 16;
        fe |= (uint32_t)((msb >> 4) & 0xF) << 16;
      }
      const float mix = AsF32(LeU32(b + 152));
      if (fs > 0 && fe > 0) f.freqHz = (fs + fe) * 5;  // milieu, daHz -> Hz
      else if (mix > 0 && std::isfinite(mix)) f.freqHz = (uint32_t)std::lround(mix);
      uint16_t c;
      if (IsSideSub(m.sub) && m.chan <= 1) c = m.sub == st.sideSub ? kChanSideComposite : (uint16_t)(500 + m.sub - 20);
      else c = (uint16_t)(1000 + 4 * m.sub + std::min(m.chan, 3));
      f.channel = c;
      f.chan = ChanCode(c);
    }
    if (!base) return;
    f.index = st.counters[f.channel]++;
    detail::ComposeSide(f, s, composite);
    st.ready.push_back(f);
  };
  auto flush = [&](JsfPending& p) {
    if (p.pos[0] < 0 || p.pos[1] < 0) ++st.unpaired;
    build(p.pos, true);
  };
  auto flushAll = [&]() {
    for (auto& kv : st.pending) flush(kv.second);
    st.pending.clear();
  };
  auto finalNotes = [&]() {
    if (st.unpaired)
      notes_.push_back(util::Format(Tr("latéral : {0} ping(s) sans l'autre bord (bord complété par des 0)"),
                                    {std::to_string(st.unpaired)}));
    if (st.proprietary)
      notes_.push_back(util::Format(Tr("{0} message(s) aux échantillons de format propriétaire ou inconnu (non lus)"),
                                    {std::to_string(st.proprietary)}));
    if (st.projected) notes_.push_back(Tr("positions en coordonnées projetées (X, Y) : non lues"));
  };
  for (;;) {
    if (!st.ready.empty()) {
      fr = st.ready.front();
      st.ready.pop_front();
      return true;
    }
    if (end_ != LogEnd::kNone) return false;
    const long long start = pos_, remain = total_ - start;
    auto stop = [&](LogEnd why, const char* what) {  // what : déjà traduit ; pings en attente rendus d'abord
      flushAll();
      finalNotes();
      Stop(why, util::Format(Tr("message à l'octet {0} : {1}"), {std::to_string(start), what}));
    };
    if (remain <= 0) {
      flushAll();
      finalNotes();
      Stop(LogEnd::kEnd, std::string());
      continue;
    }
    if (remain < (long long)kHead) { stop(LogEnd::kTruncated, Tr("message coupé par la fin du fichier")); continue; }
    const uint8_t* h = At(start, kHead);
    if (!h) { stop(LogEnd::kReadError, Tr("lecture impossible")); continue; }
    if (LeU16(h) != kMarker) { stop(LogEnd::kBadRecord, Tr("marque de message attendue (0x1601)")); continue; }
    const int32_t size = AsI32(LeU32(h + 12));
    const int type = LeU16(h + 4);
    if (size < 0) { stop(LogEnd::kBadSize, Tr("taille du message invalide")); continue; }
    if (start + (long long)kHead + size > total_) {
      stop(LogEnd::kTruncated, Tr("message coupé par la fin du fichier"));
      continue;
    }
    const long long next = start + (long long)kHead + size;
    if (type != kSonarData) {  // navigation, attitude, état… : sautés
      ++st.skipped[type];
      pos_ = next;
      continue;
    }
    if (size < (int32_t)kSonarHead) { stop(LogEnd::kBadSize, Tr("taille du message invalide")); continue; }
    const uint8_t* mh = At(start, kHead + kSonarHead);
    if (!mh) { stop(LogEnd::kReadError, Tr("lecture impossible")); continue; }
    const Msg80 m = Parse80(mh);
    if (!m.readable) {  // format propriétaire (> 255) ou inconnu : message sauté
      ++st.proprietary;
      pos_ = next;
      continue;
    }
    const uint64_t bytes = (uint64_t)m.n * detail::SampleBytes(m.kind);
    if (kSonarHead + bytes > (uint64_t)size || bytes > detail::kLogBlock) {
      stop(LogEnd::kBadSize, Tr("taille du message invalide"));
      continue;
    }
    pos_ = next;
    if (IsSideSub(m.sub) && m.chan <= 1) {
      auto it = st.pending.find(m.sub);
      if (it != st.pending.end() && it->second.ping == m.ping && it->second.pos[m.chan] < 0) {
        it->second.pos[m.chan] = start;  // l'autre bord du même ping : trame complète
        build(it->second.pos, true);
        st.pending.erase(it);
        continue;
      }
      if (it != st.pending.end()) {  // ping précédent resté sans l'autre bord
        flush(it->second);
        st.pending.erase(it);
      }
      JsfPending p;
      p.ping = m.ping;
      p.pos[m.chan] = start;
      st.pending[m.sub] = p;
      continue;
    }
    const long long one[2] = {start, -1};
    build(one, false);
  }
}

const uint8_t* SonarLog::SamplesJsf(const SonarFrame& fr) {
  if (!jsf_) return nullptr;
  detail::SideRec s[2];
  Msg80 m[2];
  for (int k = 0; k < 2; ++k) {
    if (fr.sideFile[k] == 255) continue;
    const uint8_t* h = Bytes(fr.sidePos[k], kHead + kSonarHead);
    if (!h) return nullptr;
    m[k] = Parse80(h);
    if (!m[k].readable) return nullptr;
    s[k].has = true;
    s[k].n = m[k].n;
    s[k].pad = m[k].start;
  }
  const size_t g = detail::SideGroup(s);
  const size_t half = fr.split ? fr.samples / 2 : fr.samples;
  side_.assign(fr.samples, 0);
  std::vector<uint8_t> lv(half);
  for (int k = 0; k < 2; ++k) {
    if (!s[k].has) continue;
    const uint64_t bytes = (uint64_t)m[k].n * detail::SampleBytes(m[k].kind);
    if (bytes > detail::kLogBlock) return nullptr;
    const uint8_t* p = bytes ? Bytes(fr.sideData[k], (size_t)bytes) : nullptr;
    if (bytes && !p) return nullptr;
    // les deux bords sont rangés du près au loin (ordre du temps)
    const size_t mm = p ? detail::ToLevels(p, m[k].n, m[k].kind, m[k].weight, levelOff_, (size_t)s[k].pad, false,
                                           g, lv.data(), half)
                        : 0;
    if (!fr.split) {
      std::memcpy(side_.data(), lv.data(), mm);
    } else if (k == 0) {
      for (size_t j = 0; j < mm; ++j) side_[half - 1 - j] = lv[j];
    } else {
      std::memcpy(side_.data() + half, lv.data(), mm);
    }
  }
  return side_.data();
}

}  // namespace bathycore::sonar
