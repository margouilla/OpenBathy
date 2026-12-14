// OpenBathy - libs/sonar : lecture des journaux XTF (eXtended Triton Format), T19g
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

// La spécification de Triton Imaging (aujourd'hui tenue par Exail) n'a pas pu être lue depuis le poste de
// développement (sites refusés, docs/DECISIONS.md, T19g) : positions et tailles des champs relevées dans les
// structures de pyxtf 1.5.0 (Ø. Sture, licence MIT, révision 42 du format ; aucune ligne de code reprise).
// Hypothèses notées dans docs/DECISIONS.md. Petit-boutien.
//
// Entête de fichier (1 024 octets ; plus de 6 voies : voies suivantes à la suite, à partir de l'octet 1 024) :
//     0 FileFormat u8 (123)        164 NavUnits u16 (0 mètres, 3 degrés)     166 voies sonar u16
//   168 voies bathymétrie u16      170 voies « snippet » u8   171 antennes frontales u8
//   172 voies d'intensité u16      174 voies interférométriques u8           256 ChanInfo[6], 128 octets chacune
// ChanInfo : 0 TypeOfChannel u8 (0 sédiments, 1 bâbord, 2 tribord, 3 bathymétrie), 6 BytesPerSample u16,
//   8 nombre d'échantillons des fichiers anciens u32, 32 Frequency f32, 74 SampleFormat u8 (révision 41 : 0 ancien,
//   1 flottant IBM, 2 entier de 4 octets, 3 entier de 2 octets, 5 flottant IEEE, 8 entier d'un octet).
// Paquet : 0 marque 0xFACE u16, 2 HeaderType u8 (0 sonar), 4 NumChansToFollow u16, 10 NumBytesThisRecord u32
//   (taille du paquet, bourrage compris).
// Paquet sonar : entête de ping de 256 octets (14 Year u16, 16 Month, 17 Day, 18 Hour, 19 Minute, 20 Second,
//   21 HSeconds u8 ; 28 PingNumber u32 ; 64 WaterTemperature f32 ; 120 ShipSpeed f32 (nœuds) ; 124 ShipGyro f32 ;
//   128 ShipYcoordinate f64 ; 136 ShipXcoordinate f64 ; 152 SensorSpeed f32 (nœuds) ; 160 SensorYcoordinate f64 ;
//   168 SensorXcoordinate f64 ; 192 SensorDepth f32 ; 196 SensorPrimaryAltitude f32 ; 212 SensorHeading f32), puis
//   par voie un entête de 64 octets (0 ChannelNumber u16, 4 SlantRange f32, 12 TimeDelay f32, 16 TimeDuration f32,
//   26 Frequency u16, 42 NumSamples u32, 58 Weight i16) suivi des échantillons.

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
using detail::AsF64;
using detail::AsI16;
using detail::LeU16;
using detail::LeU32;
using detail::LeU64;

namespace {

constexpr uint16_t kMagic = 0xFACE;
constexpr size_t kPingHeader = 256, kChanHeader = 64, kChanInfo = 128;
constexpr double kFt = 0.3048;

// Un enregistrement de voie lu dans un paquet sonar
struct ChanRec {
  uint16_t chan = 0;
  long long hdr = 0, data = 0;
  uint32_t n = 0;
  float slant = 0, delay = 0, duration = 0;
  uint16_t freq = 0;
  int16_t weight = 0;
};

// Lit les entêtes de voie d'un paquet sonar p (taille size) ; false : paquet abîmé (*why : raison traduite)
bool ParseChans(const uint8_t* p, uint32_t size, long long start, const XtfState& st, std::vector<ChanRec>& out,
                const char** why) {
  out.clear();
  const unsigned nch = LeU16(p + 4);
  size_t q = kPingHeader;
  if (size < kPingHeader) {
    *why = Tr("taille du paquet invalide");
    return false;
  }
  for (unsigned c = 0; c < nch; ++c) {
    if (q + kChanHeader > size) {
      *why = Tr("taille du paquet invalide");
      return false;
    }
    const uint8_t* h = p + q;
    ChanRec r;
    r.chan = LeU16(h);
    if (r.chan >= st.chans.size()) {
      *why = Tr("voie inconnue dans un paquet");
      return false;
    }
    const XtfChan& ci = st.chans[r.chan];
    r.n = LeU32(h + 42);
    if (r.n == 0) r.n = ci.legacyN;
    r.slant = AsF32(LeU32(h + 4));
    r.delay = AsF32(LeU32(h + 12));
    r.duration = AsF32(LeU32(h + 16));
    r.freq = LeU16(h + 26);
    r.weight = AsI16(LeU16(h + 58));
    const uint64_t bytes = (uint64_t)r.n * ci.bytes;
    if (q + kChanHeader + bytes > size) {
      *why = Tr("taille du paquet invalide");
      return false;
    }
    r.hdr = start + (long long)q;
    r.data = r.hdr + (long long)kChanHeader;
    out.push_back(r);
    q += kChanHeader + (size_t)bytes;
  }
  return true;
}

// Zéros du début de la fenêtre d'enregistrement (délai entre l'émission et le premier échantillon)
uint64_t PadOf(const ChanRec& r) {
  if (!(r.delay > 0) || !(r.duration > 0) || !std::isfinite(r.delay) || !std::isfinite(r.duration)) return 0;
  const double v = std::round((double)r.n * r.delay / r.duration);
  return v > 0 && v < 1e9 ? (uint64_t)v : 0;
}

// Heure UTC du ping (ms) ; -1 si la date est invalide
long long PingUtcMs(const uint8_t* p) {
  const int y = LeU16(p + 14), mo = p[16], d = p[17], h = p[18], mi = p[19], s = p[20], hs = p[21];
  if (y < 1970 || y > 2200 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60 || hs > 99)
    return -1;
  const long long day = detail::DaysFromCivil(y, (unsigned)mo, (unsigned)d);
  return ((day * 24 + h) * 60 + mi) * 60000LL + s * 1000LL + hs * 10LL;
}

detail::SampleKind KindOf(uint8_t fmt, uint16_t bytes, bool& ok) {
  ok = true;
  switch (fmt) {
    case 1: ok = bytes == 4; return detail::SampleKind::kIbm32;
    case 2: ok = bytes == 4; return detail::SampleKind::kU32;
    case 3: ok = bytes == 2; return detail::SampleKind::kU16;
    case 5: ok = bytes == 4; return detail::SampleKind::kF32;
    case 8: ok = bytes == 1; return detail::SampleKind::kU8;
    case 0:  // ancien : selon le nombre d'octets
      if (bytes == 1) return detail::SampleKind::kU8;
      if (bytes == 2) return detail::SampleKind::kU16;
      if (bytes == 4) return detail::SampleKind::kU32;
      break;
    default: break;
  }
  ok = false;
  return detail::SampleKind::kU16;
}

}  // namespace

bool SonarLog::OpenXtf(const std::string& path, std::string& err) {
  if (!OpenFileForBlocks(path, err)) return false;
  auto bad = [&](const char* what) {  // what : déjà traduit
    Close();
    err = util::Format(Tr("Journal XTF illisible : {0}"), {what});
    return false;
  };
  if (total_ < 1024) return bad(Tr("entête coupé"));
  const uint8_t* h = At(0, 1024);
  if (!h) return bad(Tr("lecture impossible"));
  auto st = std::make_unique<XtfState>();
  version_ = h[0];
  st->navUnits = LeU16(h + 164);
  const unsigned nSonar = LeU16(h + 166);
  const unsigned nAll = nSonar + LeU16(h + 168) + h[170] + h[171] + LeU16(h + 172) + h[174];
  if (nAll > 64) return bad(Tr("entête illisible"));
  // voies : 6 dans l'entête, les suivantes à partir de l'octet 1 024 (hypothèse) ; premier paquet au premier
  // multiple de 1 024 qui suit l'entête et commence par la marque 0xFACE
  const unsigned nInfo = std::max(nAll, 6u);
  const long long headLen = 1024LL * ((256 + 128LL * nInfo + 1023) / 1024);
  if (total_ < headLen) return bad(Tr("entête coupé"));
  std::vector<uint8_t> head;
  {
    const uint8_t* all = At(0, (size_t)headLen);
    if (!all) return bad(Tr("lecture impossible"));
    head.assign(all, all + headLen);
  }
  std::vector<int> ports, stbds;
  for (unsigned k = 0; k < nAll; ++k) {
    const uint8_t* c = head.data() + (k < 6 ? 256 + kChanInfo * k : 1024 + kChanInfo * (k - 6));
    XtfChan ch;
    ch.type = c[0];
    ch.bytes = LeU16(c + 6);
    ch.legacyN = LeU32(c + 8);
    ch.freqKHz = AsF32(LeU32(c + 32));
    if (!std::isfinite(ch.freqKHz) || ch.freqKHz < 0) ch.freqKHz = 0;
    bool ok = true;
    ch.kind = KindOf(c[74], ch.bytes, ok);
    if (!ok) {
      notes_.push_back(util::Format(Tr("voie {0} : format d'échantillons inconnu, non lue"), {std::to_string(k)}));
      ch.bytes = std::max<uint16_t>(ch.bytes, 1);
      ch.type = 255;  // lue pour avancer, jamais rendue
    }
    if (k < nSonar && ch.type == 1) ports.push_back((int)k);
    if (k < nSonar && ch.type == 2) stbds.push_back((int)k);
    ch.channel = (uint16_t)(100 + k);
    st->chans.push_back(ch);
  }
  // paires latérales (k-ième bâbord avec k-ième tribord) ; voie 5 : la fréquence la plus basse
  const size_t pairs = std::min(ports.size(), stbds.size());
  int best = -1;
  float bestF = 0;
  for (size_t k = 0; k < pairs; ++k) {
    const float f = 0.5f * (st->chans[ports[k]].freqKHz + st->chans[stbds[k]].freqKHz);
    if (best < 0 || (f > 0 && (bestF <= 0 || f < bestF))) {
      best = (int)k;
      bestF = f;
    }
  }
  for (size_t k = 0; k < pairs; ++k) {
    const uint16_t c = (int)k == best ? kChanSideComposite : (uint16_t)(500 + k);
    for (int sd = 0; sd < 2; ++sd) {
      XtfChan& ch = st->chans[sd == 0 ? ports[k] : stbds[k]];
      ch.channel = c;
      ch.pair = (int)k;
      ch.side = sd;
    }
  }
  // premier paquet
  long long first = -1;
  for (long long q = headLen; q <= std::min<long long>(total_ - 2, 16 * 1024); q += 1024) {
    const uint8_t* m = At(q, 2);
    if (m && LeU16(m) == kMagic) {
      first = q;
      break;
    }
  }
  if (first < 0) {
    if (total_ > headLen) return bad(Tr("premier paquet introuvable"));
    first = headLen;
  }
  st->first = first;
  if (st->navUnits != 3) notes_.push_back(Tr("positions en coordonnées projetées (X, Y) : non lues"));
  // date du premier ping et référence des niveaux (200 premiers enregistrements du latéral de plus d'un octet)
  std::map<int32_t, long long> hist;
  int calib = 0;
  bool needCalib = false;
  for (const auto& ch : st->chans)
    if (ch.side >= 0 && ch.kind != detail::SampleKind::kU8) needCalib = true;
  needCalib = needCalib && levelWanted_ == kLevelAuto;
  bool dated = false;
  std::vector<ChanRec> recs;
  for (long long pos = first; pos + 14 <= total_ && (!dated || (needCalib && calib < detail::kCalibRecords));) {
    const uint8_t* p = At(pos, 14);
    if (!p || LeU16(p) != kMagic) break;
    const uint32_t size = LeU32(p + 10);
    if (size < 14 || size > detail::kLogBlock || pos + size > total_) break;
    if (p[2] == 0 && size >= kPingHeader) {
      const uint8_t* pk = At(pos, size);
      const char* why = nullptr;
      if (!pk || !ParseChans(pk, size, pos, *st, recs, &why)) break;
      if (!dated) {
        const long long t = PingUtcMs(pk);
        if (t >= 0) startDate_ = (uint32_t)std::clamp<long long>(t / 1000, 0, 0xFFFFFFFFLL);
        dated = true;
      }
      for (const auto& r : recs) {
        const XtfChan& ch = st->chans[r.chan];
        if (!needCalib || ch.side < 0 || ch.kind == detail::SampleKind::kU8 || calib >= detail::kCalibRecords) continue;
        ++calib;
        const size_t b = detail::SampleBytes(ch.kind);
        for (uint32_t i = 0; i < r.n; ++i) {
          const int32_t v = detail::RawLevel(pk + (r.data - pos) + (size_t)i * b, ch.kind);
          if (v != INT32_MIN) ++hist[v - 16 * r.weight];
        }
      }
    }
    pos += size;
  }
  levelOff_ = levelWanted_ != kLevelAuto ? levelWanted_ : detail::LevelReference(hist);
  startSeen_ = true;
  st->openNotes = notes_;
  format_ = kFormatXtf;
  xtf_ = std::move(st);
  Rewind();
  return true;
}

bool SonarLog::NextXtf(SonarFrame& fr) {
  if (!xtf_) return false;
  XtfState& st = *xtf_;
  std::vector<ChanRec> recs;
  for (;;) {
    if (!st.ready.empty()) {
      fr = st.ready.front();
      st.ready.pop_front();
      return true;
    }
    if (end_ != LogEnd::kNone) return false;
    const long long start = pos_, remain = total_ - start;
    auto stop = [&](LogEnd why, const char* what) {  // what : déjà traduit
      Stop(why, util::Format(Tr("paquet à l'octet {0} : {1}"), {std::to_string(start), what}));
      return false;
    };
    if (remain <= 0) {
      Stop(LogEnd::kEnd, std::string());
      return false;
    }
    if (remain < 14) return stop(LogEnd::kTruncated, Tr("paquet coupé par la fin du fichier"));
    const uint8_t* h = At(start, 14);
    if (!h) return stop(LogEnd::kReadError, Tr("lecture impossible"));
    if (LeU16(h) != kMagic) return stop(LogEnd::kBadRecord, Tr("marque de paquet attendue (0xFACE)"));
    const uint32_t size = LeU32(h + 10);
    const int type = h[2];
    if (size < 14 || size > detail::kLogBlock) return stop(LogEnd::kBadSize, Tr("taille du paquet invalide"));
    if (start + (long long)size > total_) return stop(LogEnd::kTruncated, Tr("paquet coupé par la fin du fichier"));
    if (type != 0) {  // autres paquets (notes, attitude, navigation…) : sautés
      ++st.skipped[type];
      pos_ = start + size;
      continue;
    }
    const uint8_t* p = At(start, size);
    if (!p) return stop(LogEnd::kReadError, Tr("lecture impossible"));
    const char* why = nullptr;
    if (!ParseChans(p, size, start, st, recs, &why)) return stop(LogEnd::kBadSize, why);
    // champs communs du ping
    SonarFrame base;
    base.pos = start;
    base.size = size;
    base.date = startDate_;
    base.posCode = kPosSemicircles;
    const long long utc = PingUtcMs(p);
    if (utc >= 0 && startDate_ != 0)
      base.timeMs = (int32_t)std::clamp<long long>(utc - (long long)startDate_ * 1000, INT32_MIN, INT32_MAX);
    const double sx = AsF64(LeU64(p + 168)), sy = AsF64(LeU64(p + 160));
    const double shx = AsF64(LeU64(p + 136)), shy = AsF64(LeU64(p + 128));
    auto okPos = [](double x, double y) {
      return std::isfinite(x) && std::isfinite(y) && (x != 0 || y != 0) && std::fabs(y) <= 90 && std::fabs(x) <= 180;
    };
    if (st.navUnits == 3) {
      const bool sensor = okPos(sx, sy);
      if (sensor || okPos(shx, shy)) {
        base.east = detail::Semicircles(sensor ? sx : shx);
        base.north = detail::Semicircles(sensor ? sy : shy);
        base.flags |= kFlagPosition;
        base.sensorPos = sensor;
      }
      if (sensor && okPos(shx, shy)) {  // position du navire gardée pour le recalage (A-VALIDER Q63 b)
        base.shipEast = detail::Semicircles(shx);
        base.shipNorth = detail::Semicircles(shy);
      }
    }
    float head = AsF32(LeU32(p + 212));
    if (!(head != 0) || !std::isfinite(head)) head = AsF32(LeU32(p + 124));
    if (head != 0 && std::isfinite(head)) {
      double r = std::fmod((double)head, 360.0);
      if (r < 0) r += 360.0;
      base.headingRad = (float)(r * M_PI / 180.0);
      base.flags |= kFlagHeading;
    }
    float speed = AsF32(LeU32(p + 152));
    if (!(speed > 0) || !std::isfinite(speed)) speed = AsF32(LeU32(p + 120));
    if (speed > 0 && std::isfinite(speed)) {
      base.gpsSpeedKn = speed;
      base.flags |= kFlagGpsSpeed;
    }
    const float temp = AsF32(LeU32(p + 64));
    if (temp != 0 && std::isfinite(temp)) {
      base.tempC = temp;
      base.flags |= kFlagTemperature;
    }
    const float alt = AsF32(LeU32(p + 196));
    if (alt > 0 && std::isfinite(alt)) base.depthFt = (float)(alt / kFt);
    // une trame par paire latérale (bords réunis), une par autre voie
    std::map<int, std::pair<const ChanRec*, const ChanRec*>> pairs;
    std::vector<const ChanRec*> singles;
    for (const auto& r : recs) {
      const XtfChan& ch = st.chans[r.chan];
      if (ch.type == 255) continue;
      if (ch.side == 0) pairs[ch.pair].first = &r;
      else if (ch.side == 1) pairs[ch.pair].second = &r;
      else singles.push_back(&r);
    }
    auto emit = [&](const ChanRec* a, const ChanRec* b, bool composite) {
      detail::SideRec s[2];
      const ChanRec* rr[2] = {a, b};
      for (int k = 0; k < 2; ++k) {
        if (!rr[k]) continue;
        s[k].has = true;
        s[k].hdr = rr[k]->hdr;
        s[k].data = rr[k]->data;
        s[k].n = rr[k]->n;
        s[k].pad = PadOf(*rr[k]);
        s[k].range = rr[k]->slant;
      }
      SonarFrame f = base;
      const XtfChan& ch = st.chans[(a ? a : b)->chan];
      f.channel = ch.channel;
      f.chan = ChanCode(ch.channel);
      f.index = st.counters[ch.channel]++;
      float khz = 0;
      for (const ChanRec* r : rr)
        if (r && st.chans[r->chan].freqKHz > 0) khz = std::max(khz, st.chans[r->chan].freqKHz);
      if (khz <= 0)
        for (const ChanRec* r : rr)
          if (r && r->freq > 0) khz = std::max(khz, (float)r->freq);
      f.freqHz = khz > 0 ? (uint32_t)std::lround(khz * 1000.0) : 0;
      detail::ComposeSide(f, s, composite);
      st.ready.push_back(f);
    };
    for (const auto& kv : pairs) emit(kv.second.first, kv.second.second, true);
    for (const ChanRec* r : singles) emit(r, nullptr, false);
    pos_ = start + size;
  }
}

const uint8_t* SonarLog::SamplesXtf(const SonarFrame& fr) {
  if (!xtf_) return nullptr;
  const XtfState& st = *xtf_;
  // paramètres de chaque bord relus dans son entête de voie
  detail::SideRec s[2];
  ChanRec r[2];
  for (int k = 0; k < 2; ++k) {
    if (fr.sideFile[k] == 255) continue;
    const uint8_t* h = Bytes(fr.sidePos[k], kChanHeader);
    if (!h) return nullptr;
    r[k].chan = LeU16(h);
    if (r[k].chan >= st.chans.size()) return nullptr;
    r[k].n = LeU32(h + 42);
    if (r[k].n == 0) r[k].n = st.chans[r[k].chan].legacyN;
    r[k].delay = AsF32(LeU32(h + 12));
    r[k].duration = AsF32(LeU32(h + 16));
    r[k].weight = AsI16(LeU16(h + 58));
    s[k].has = true;
    s[k].n = r[k].n;
    s[k].pad = PadOf(r[k]);
  }
  const size_t g = detail::SideGroup(s);
  const size_t half = fr.split ? fr.samples / 2 : fr.samples;
  side_.assign(fr.samples, 0);
  std::vector<uint8_t> lv(half);
  for (int k = 0; k < 2; ++k) {
    if (!s[k].has) continue;
    const XtfChan& ch = st.chans[r[k].chan];
    const size_t b = ch.bytes;
    const uint64_t bytes = (uint64_t)r[k].n * b;
    if (bytes > detail::kLogBlock) return nullptr;
    const uint8_t* p = bytes ? Bytes(fr.sideData[k], (size_t)bytes) : nullptr;
    if (bytes && !p) return nullptr;
    // bâbord rangé du loin vers le centre (hypothèse, voir DECISIONS) : retourné pour aller du près au loin
    const size_t m = p ? detail::ToLevels(p, r[k].n, ch.kind, r[k].weight, levelOff_, (size_t)s[k].pad,
                                          fr.split && k == 0, g, lv.data(), half)
                       : 0;
    if (!fr.split) {
      std::memcpy(side_.data(), lv.data(), m);
    } else if (k == 0) {
      for (size_t j = 0; j < m; ++j) side_[half - 1 - j] = lv[j];
    } else {
      std::memcpy(side_.data() + half, lv.data(), m);
    }
  }
  return side_.data();
}

}  // namespace bathycore::sonar
