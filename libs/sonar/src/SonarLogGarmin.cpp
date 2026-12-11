// OpenBathy - libs/sonar : lecture des journaux Garmin .RSD, T19f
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

// Écrit d'après la description publique du format (« Garmin Recorded Sonar Data (RSD) File Format », H. Oppmann ;
// PINGVerter de C. Bodine, licence MIT : aucune ligne de code reprise) et l'encodeur RsdLog / le lecteur read_rsd de
// HydroSim. Hypothèses (codage des échantillons, couverture des CRC, champs du corps) notées dans docs/DECISIONS.md.
//
// Structure variable : nombre de champs (entier variable), puis pour chaque champ (n° << 3 | code de longueur) en
// entier variable, longueur (code 1 à 6 ; 7 : longueur en entier variable) et valeur ; nombres petit-boutiens.
// Fichier : entête (structure variable, marque 0xD9264B7C au champ 0, voies au champ 6, date au champ 3 du champ 5)
// suivi de sa CRC (4 octets), dans une zone de 0x5000 octets ; puis par ping : entête d'enregistrement (marque
// 0xB7E9DA86, n° dans la voie, CRC et taille des données, heure en ms) + CRC, données (structure variable : voie,
// profondeur, limites haute et basse en mm, nombre d'échantillons, position en demi-cercles, température, faisceau ;
// puis les échantillons, un octet chacun), bloc de fin (marque 0xF98EACBC, taille de l'enregistrement, CRC).
// CRC-32 réfléchi à reste initial nul (comme zlib.crc32(données, 0xFFFFFFFF)).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "SonarLogFormats.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Text.h"

namespace bathycore::sonar {

using util::Tr;

namespace detail {

uint32_t RsdCrc(const uint8_t* p, size_t n) {
  static const std::array<uint32_t, 256> table = [] {  // initialisation sûre entre fils (C++11)
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  // zlib.crc32(data, v) part de ~v : ici v = 0xFFFFFFFF, soit un reste initial nul, et rend ~reste
  uint32_t c = 0;
  for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}

}  // namespace detail

namespace {

using detail::LeU32;

constexpr uint32_t kMagicFile = 0xD9264B7Cu, kMagicRecord = 0xB7E9DA86u, kMagicTrailer = 0xF98EACBCu;
constexpr long long kHeaderArea = 0x5000;
constexpr long long kGarminEpoch = 631065600;  // 1989-12-31 00:00 UTC, en secondes Unix
constexpr size_t kMaxRecordHead = 512;
constexpr double kFt = 0.3048;

struct Field {
  uint32_t nr = 0;
  const uint8_t* p = nullptr;
  size_t n = 0;
};

bool VarUint(const uint8_t* b, size_t n, size_t& p, uint64_t& v) {
  v = 0;
  for (int s = 0; s < 64; s += 7) {
    if (p >= n) return false;
    const uint8_t c = b[p++];
    v |= (uint64_t)(c & 0x7F) << s;
    if (!(c & 0x80)) return true;
  }
  return false;
}

// Structure variable à partir de b[p] (au plus n octets) ; p avance à sa fin
bool ParseStruct(const uint8_t* b, size_t n, size_t& p, std::vector<Field>& out) {
  out.clear();
  uint64_t count = 0;
  if (!VarUint(b, n, p, count) || count > 256) return false;
  for (uint64_t i = 0; i < count; ++i) {
    uint64_t key = 0, len = 0;
    if (!VarUint(b, n, p, key)) return false;
    len = key & 7;
    if (len == 7 && !VarUint(b, n, p, len)) return false;
    if (len > n - p) return false;
    Field f;
    f.nr = (uint32_t)(key >> 3);
    f.p = b + p;
    f.n = (size_t)len;
    out.push_back(f);
    p += (size_t)len;
  }
  return true;
}

const Field* Find(const std::vector<Field>& v, uint32_t nr) {
  for (const auto& f : v)
    if (f.nr == nr) return &f;
  return nullptr;
}

// Entier non signé petit-boutien de 1 à 8 octets
bool UInt(const Field* f, uint64_t& v) {
  if (!f || f->n < 1 || f->n > 8) return false;
  v = 0;
  for (size_t i = 0; i < f->n; ++i) v |= (uint64_t)f->p[i] << (8 * i);
  return true;
}
// Entier variable (non signé) occupant la valeur du champ
bool VarU(const Field* f, uint64_t& v) {
  if (!f) return false;
  size_t p = 0;
  return VarUint(f->p, f->n, p, v) && p == f->n;
}
// Entier variable signé (zigzag)
bool VarI(const Field* f, int64_t& v) {
  uint64_t u = 0;
  if (!VarU(f, u)) return false;
  v = (int64_t)(u >> 1) ^ -(int64_t)(u & 1);
  return true;
}

// Tableau : nombre d'éléments, puis chaque structure précédée de sa longueur (choix de HydroSim)
bool ParseArray(const Field* f, std::vector<std::vector<Field>>& items) {
  items.clear();
  if (!f) return false;
  size_t p = 0;
  uint64_t count = 0;
  if (!VarUint(f->p, f->n, p, count) || count > 64) return false;
  for (uint64_t i = 0; i < count; ++i) {
    uint64_t len = 0;
    if (!VarUint(f->p, f->n, p, len) || len > f->n - p) return false;
    size_t q = 0;
    std::vector<Field> s;
    if (!ParseStruct(f->p + p, (size_t)len, q, s) || q != len) return false;
    items.push_back(std::move(s));
    p += (size_t)len;
  }
  return p == f->n;
}

}  // namespace

bool SonarLog::OpenRsd(const std::string& path, std::string& err) {
  f_ = util::OpenUtf8(path, "rb");
  if (!f_) {
    err = Tr("Impossible d'ouvrir ") + path;
    return false;
  }
  total_ = (long long)util::FileSize(path);
  buf_.resize(detail::kLogBlock);
  auto bad = [&](const char* what) {  // what : déjà traduit
    Close();
    err = util::Format(Tr("Journal Garmin illisible : {0}"), {what});
    return false;
  };
  const size_t avail = (size_t)std::min<long long>(total_, kHeaderArea);
  const uint8_t* h = At(0, avail);
  if (!h) return bad(Tr("entête coupé"));
  std::vector<Field> fh;
  size_t p = 0;
  if (!ParseStruct(h, avail, p, fh) || p + 4 > avail) return bad(Tr("entête illisible"));
  if (verify_ && LeU32(h + p) != detail::RsdCrc(h, p)) return bad(Tr("somme de contrôle (CRC) de l'entête fausse"));
  uint64_t magic = 0;
  if (!UInt(Find(fh, 0), magic) || magic != kMagicFile) return bad(Tr("entête illisible"));
  auto st = std::make_unique<RsdState>();
  uint64_t v = 0;
  if (UInt(Find(fh, 1), v)) version_ = (int)v;
  // date du fichier (champ 3 des informations du fichier, secondes depuis le 1989-12-31)
  if (const Field* fi = Find(fh, 5)) {
    std::vector<Field> s;
    size_t q = 0;
    if (ParseStruct(fi->p, fi->n, q, s) && UInt(Find(s, 3), v) && v > 0) startDate_ = (uint32_t)(v + kGarminEpoch);
  }
  // voies : identifiant, position du premier enregistrement, fréquences de l'émission
  long long first = -1;
  std::vector<std::vector<Field>> chans;
  if (ParseArray(Find(fh, 6), chans)) {
    for (const auto& c : chans) {
      std::vector<std::vector<Field>> ids, dps;
      uint64_t id = 0;
      if (!ParseArray(Find(c, 0), ids) || ids.empty() || !VarU(Find(ids[0], 0), id)) continue;
      RsdChannel rc;
      if (ParseArray(Find(c, 2), dps) && !dps.empty())
        if (const Field* tf = Find(dps[0], 1)) {
          std::vector<Field> s;
          size_t q = 0;
          uint64_t f0 = 0, f1 = 0;
          if (ParseStruct(tf->p, tf->n, q, s) && UInt(Find(s, 1), f0) && UInt(Find(s, 2), f1)) {
            rc.f0 = (uint32_t)f0;
            rc.f1 = (uint32_t)f1;
          }
        }
      st->chans[(uint32_t)id] = rc;
      if (UInt(Find(c, 1), v) && (long long)v >= (long long)(p + 4) && (first < 0 || (long long)v < first))
        first = (long long)v;
    }
  } else {
    notes_.push_back(Tr("entête Garmin : voies illisibles (fréquences inconnues)"));
  }
  st->first = first >= 0 ? first : kHeaderArea;
  format_ = kFormatRsd;
  dataFiles_.push_back(path);
  rsd_ = std::move(st);
  Rewind();
  // date de la première trame comme les SL : date du fichier
  startSeen_ = true;
  return true;
}

bool SonarLog::NextRsd(SonarFrame& fr) {
  RsdState& st = *rsd_;
  const long long start = pos_;
  auto stop = [&](LogEnd why, const char* what) {  // what : déjà traduit
    Stop(why, util::Format(Tr("enregistrement à l'octet {0} : {1}"), {std::to_string(start), what}));
    return false;
  };
  const long long remain = total_ - start;
  if (remain <= 0) {
    Stop(LogEnd::kEnd, std::string());
    return false;
  }
  // entête d'enregistrement et sa CRC
  const size_t avail = (size_t)std::min<long long>(remain, (long long)kMaxRecordHead);
  const uint8_t* h = At(start, avail);
  if (!h) return stop(LogEnd::kReadError, Tr("lecture impossible"));
  std::vector<Field> rh;
  size_t hl = 0;
  if (!ParseStruct(h, avail, hl, rh)) {
    return avail == (size_t)remain ? stop(LogEnd::kTruncated, Tr("enregistrement coupé par la fin du fichier"))
                                   : stop(LogEnd::kBadRecord, Tr("entête d'enregistrement illisible"));
  }
  if (hl + 4 > avail) return stop(LogEnd::kTruncated, Tr("enregistrement coupé par la fin du fichier"));
  uint64_t magic = 0, seq = 0, dataCrc = 0, dataLen = 0, timeMs = 0;
  if (!UInt(Find(rh, 0), magic) || magic != kMagicRecord) return stop(LogEnd::kBadRecord, Tr("marque d'enregistrement attendue"));
  if (verify_ && LeU32(h + hl) != detail::RsdCrc(h, hl))
    return stop(LogEnd::kBadChecksum, Tr("somme de contrôle (CRC) de l'entête fausse"));
  if (!UInt(Find(rh, 4), dataLen) || !UInt(Find(rh, 3), dataCrc))
    return stop(LogEnd::kBadRecord, Tr("entête d'enregistrement illisible"));
  UInt(Find(rh, 2), seq);
  UInt(Find(rh, 5), timeMs);
  const long long body = start + (long long)hl + 4;
  const long long recLen = (long long)hl + 4 + (long long)dataLen + 12;
  if (dataLen > detail::kLogBlock / 2) return stop(LogEnd::kBadSize, Tr("taille des données invalide"));
  const bool cut = start + recLen > total_;
  // données : structure variable puis échantillons
  const size_t bodyAvail = (size_t)std::min<long long>((long long)dataLen, total_ - body);
  const uint8_t* b = bodyAvail ? At(body, bodyAvail) : nullptr;
  if (!b) return stop(cut ? LogEnd::kTruncated : LogEnd::kReadError, Tr("enregistrement coupé par la fin du fichier"));
  std::vector<Field> bf;
  size_t q = 0;
  if (!ParseStruct(b, bodyAvail, q, bf))
    return stop(cut ? LogEnd::kTruncated : LogEnd::kBadRecord,
                cut ? Tr("enregistrement coupé par la fin du fichier") : Tr("données illisibles"));
  if (!cut) {  // h n'est plus valable (tampon relu) : CRC de l'entête déjà vérifiée
    if (verify_ && (uint32_t)dataCrc != detail::RsdCrc(b, (size_t)dataLen))
      return stop(LogEnd::kBadChecksum, Tr("somme de contrôle (CRC) des données fausse"));
    const uint8_t* t = At(body + (long long)dataLen, 12);
    if (!t) return stop(LogEnd::kReadError, Tr("lecture impossible"));
    if (LeU32(t) != kMagicTrailer || (long long)LeU32(t + 4) != recLen)
      return stop(LogEnd::kBadRecord, Tr("bloc de fin d'enregistrement faux"));
    if (verify_ && LeU32(t + 8) != detail::RsdCrc(t, 8))
      return stop(LogEnd::kBadChecksum, Tr("somme de contrôle (CRC) du bloc de fin fausse"));
  }
  uint64_t id = 0, count = 0, beam = 0;
  if (!VarU(Find(bf, 0), id) || !UInt(Find(bf, 7), count)) return stop(LogEnd::kBadRecord, Tr("données illisibles"));
  if (count > 65535 || q + count > dataLen) return stop(LogEnd::kBadSize, Tr("nombre d'échantillons invalide"));
  VarU(Find(bf, 12), beam);
  RsdChannel& ch = st.chans[(uint32_t)id];
  if (!ch.mapped) {  // voie : faisceau 3 SideVü, 2 DownVü, 1 2D (200 kHz : primaire ; 50 à 83 kHz : secondaire)
    ch.mapped = true;
    if (beam == 3) {
      ch.channel = kChanSideComposite;
    } else if (beam == 2) {
      ch.channel = kChanDownScan;
    } else if (beam == 1) {
      const uint32_t mid = ch.f0 && ch.f1 ? (ch.f0 + ch.f1) / 2 : 0;
      ch.channel = mid ? (mid >= 120000 ? kChanPrimary : kChanSecondary) : (st.twoD++ == 0 ? kChanPrimary : kChanSecondary);
    } else {
      ch.channel = (uint16_t)(100 + std::min<uint64_t>(id, 900));
    }
  }
  fr = SonarFrame();
  fr.pos = start;
  fr.size = (uint32_t)std::min<long long>(recLen, 0xFFFFFFFFLL);
  fr.dataPos = body + (long long)q;
  fr.samples = (uint16_t)count;
  fr.truncated = cut;
  fr.channel = ch.channel;
  fr.chan = ChanCode(ch.channel);
  fr.index = (uint32_t)seq;
  fr.date = startDate_;
  fr.timeMs = detail::AsI32((uint32_t)timeMs);
  fr.freqCode = 255;
  fr.freqHz = ch.f0 && ch.f1 ? (ch.f0 + ch.f1) / 2 : 0;
  int64_t mm = 0;
  if (VarI(Find(bf, 1), mm) && mm > 0) fr.depthFt = (float)(mm / 1000.0 / kFt);
  int64_t up = 0, lo = 0;
  VarI(Find(bf, 3), up);
  VarI(Find(bf, 4), lo);
  if (fr.channel == kChanSideComposite) {  // limites 0 .. portée d'un bord -> −portée .. +portée (comme le SL2)
    const float r = (float)((lo - up) / 1000.0 / kFt);
    fr.upperFt = -r;
    fr.lowerFt = r;
  } else {
    fr.upperFt = (float)(up / 1000.0 / kFt);
    fr.lowerFt = (float)(lo / 1000.0 / kFt);
  }
  const Field* la = Find(bf, 9);
  const Field* lo2 = Find(bf, 10);
  uint64_t ula = 0, ulo = 0;
  if (la && lo2 && la->n == 4 && lo2->n == 4 && UInt(la, ula) && UInt(lo2, ulo)) {
    fr.posCode = kPosSemicircles;
    fr.north = detail::AsI32((uint32_t)ula);
    fr.east = detail::AsI32((uint32_t)ulo);
    if (fr.east != 0 || fr.north != 0) fr.flags |= kFlagPosition;
  } else {
    fr.posCode = kPosSemicircles;
  }
  uint64_t ut = 0;
  if (const Field* tf = Find(bf, 11); tf && tf->n == 4 && UInt(tf, ut)) {
    fr.tempC = detail::AsF32((uint32_t)ut);
    fr.flags |= kFlagTemperature;
  }
  if (cut) {
    Stop(LogEnd::kTruncated, util::Format(Tr("enregistrement à l'octet {0} : {1}"),
                                    {std::to_string(start), Tr("enregistrement coupé par la fin du fichier")}));
  } else {
    pos_ = start + recLen;
  }
  return true;
}

}  // namespace bathycore::sonar
