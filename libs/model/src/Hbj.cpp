// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

#include "bathycore/model/Hbj.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <utility>

#include "bathycore/util/FileOpen.h"

namespace bathycore::model {

namespace {

// ---- petit-boutien, octet par octet (indépendant de l'ordre des octets de la machine)
void Put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
void Put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void Put64(uint8_t* p, uint64_t v) {
  for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void PutF32(uint8_t* p, float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);  // représentation IEEE 754 du flottant, pas une copie de structure
  Put32(p, u);
}
void PutF64(uint8_t* p, double v) {
  uint64_t u;
  std::memcpy(&u, &v, 8);
  Put64(p, u);
}
uint16_t Get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Get32(const uint8_t* p) {
  uint32_t v = 0;
  for (int i = 3; i >= 0; --i) v = (v << 8) | p[i];
  return v;
}
uint64_t Get64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
  return v;
}
float GetF32(const uint8_t* p) {
  const uint32_t u = Get32(p);
  float v;
  std::memcpy(&v, &u, 4);
  return v;
}
double GetF64(const uint8_t* p) {
  const uint64_t u = Get64(p);
  double v;
  std::memcpy(&v, &u, 8);
  return v;
}

constexpr uint32_t Align8(uint32_t n) { return (n + 7u) & ~7u; }

// Taille du fichier ouvert ; -1 en cas d'erreur.
int64_t FileSize(std::FILE* f) {
  if (util::Seek64(f, 0, SEEK_END) != 0) return -1;
  return util::Tell64(f);
}

}  // namespace

// ---------------------------------------------------------------- codage d'un enregistrement (§ 6.2)

void EncodeRecord(const Sounding& s, uint32_t m, uint16_t recordSize, uint8_t* rec) {
  std::memset(rec, 0, recordSize);
  Put64(rec + 0, static_cast<uint64_t>(s.t_us));
  PutF64(rec + 8, s.lat);
  PutF64(rec + 16, s.lon);
  PutF32(rec + 24, s.z);
  PutF32(rec + 28, (m & mask::kTvu) ? s.tvu : kNoValue);
  const uint16_t q = static_cast<uint16_t>((static_cast<uint32_t>(s.state) & 3u) | (s.simulated ? 4u : 0u) |
                                           (s.deadReckoning ? 8u : 0u) | (s.replay ? 16u : 0u) |
                                           (s.edited ? 32u : 0u));
  Put16(rec + 32, q);
  const uint32_t fix = (m & mask::kFix) ? s.fix : 0u;
  Put16(rec + 34, static_cast<uint16_t>((s.stream & 0x0FFFu) | ((fix & 0x0Fu) << 12)));
  if (recordSize >= kRecordExtended) {
    PutF32(rec + 36, (m & mask::kBi) ? s.bi : kNoValue);
    PutF32(rec + 40, (m & mask::kE1) ? s.e1 : kNoValue);
    PutF32(rec + 44, (m & mask::kE2) ? s.e2 : kNoValue);
    Put16(rec + 48, static_cast<uint16_t>((m & mask::kFkhz) ? s.f_khz : kFkhzUnknown));
    rec[50] = static_cast<uint8_t>((m & mask::kChan) ? s.chan : kChanUnknown);
    rec[51] = 0;  // réservé
  }
  if (recordSize >= kRecordThu) PutF32(rec + 52, (m & mask::kThu) ? s.thu : kNoValue);
}

void DecodeRecord(const uint8_t* rec, uint32_t m, uint16_t recordSize, Sounding& s) {
  s = Sounding{};
  s.t_us = static_cast<int64_t>(Get64(rec + 0));
  s.lat = GetF64(rec + 8);
  s.lon = GetF64(rec + 16);
  s.z = GetF32(rec + 24);
  if (m & mask::kTvu) s.tvu = GetF32(rec + 28);
  const uint16_t q = Get16(rec + 32);  // bits 6 à 15 réservés : ignorés
  s.state = static_cast<SoundingState>(q & 3u);
  s.simulated = (q & 4u) != 0;
  s.deadReckoning = (q & 8u) != 0;
  s.replay = (q & 16u) != 0;
  s.edited = (q & 32u) != 0;
  const uint16_t sw = Get16(rec + 34);
  s.stream = static_cast<uint16_t>(sw & 0x0FFFu);
  if (m & mask::kFix) s.fix = static_cast<uint8_t>(sw >> 12);
  if (recordSize >= kRecordExtended) {
    if (m & mask::kBi) s.bi = GetF32(rec + 36);
    if (m & mask::kE1) s.e1 = GetF32(rec + 40);
    if (m & mask::kE2) s.e2 = GetF32(rec + 44);
    if (m & mask::kFkhz) s.f_khz = Get16(rec + 48);
    if (m & mask::kChan) s.chan = rec[50];
  }
  if (recordSize >= kRecordThu && (m & mask::kThu)) s.thu = GetF32(rec + 52);  // au-delà de 56 : ignorés
}

// ---------------------------------------------------------------- écriture

HbjWriter::~HbjWriter() {
  std::string err;
  close(err);
}

bool HbjWriter::create(const std::string& path, const HbjHeader& header, std::string& err) {
  close(err);
  err.clear();
  if (header.fieldMask & ~mask::kAll) {
    err = "masque des champs : bits réservés (8 à 31) non nuls";
    return false;
  }
  if (header.json.size() > 0x7FFFFFF0u) {
    err = "bloc JSON trop grand";
    return false;
  }
  header_ = header;
  header_.version = kHbjVersion;
  header_.recordSize = (header.fieldMask & mask::kThu)         ? kRecordThu
                       : (header.fieldMask & mask::kExtension) ? kRecordExtended
                                                               : kRecordBase;
  header_.headerSize = Align8(kHeaderFixed + static_cast<uint32_t>(header.json.size()));
  count_ = 0;
  last_.assign(kStreamMax + 1u, kNoTime);

  std::vector<uint8_t> h(header_.headerSize, 0);
  std::memcpy(h.data(), "HBJ1", 4);
  Put16(&h[4], header_.version);
  Put16(&h[6], header_.recordSize);
  Put32(&h[8], header_.headerSize);
  Put32(&h[12], header_.fieldMask);
  Put16(&h[16], static_cast<uint16_t>((header_.simulated ? 1u : 0u) | (header_.zrefDatum ? 2u : 0u)));
  Put16(&h[18], 0);
  std::memcpy(&h[20], header_.session.data(), 16);
  Put32(&h[36], static_cast<uint32_t>(header_.json.size()));
  if (!header_.json.empty()) std::memcpy(&h[kHeaderFixed], header_.json.data(), header_.json.size());

  f_ = util::OpenUtf8(path, "wb");
  if (!f_) {
    err = "impossible de créer le journal " + path;
    return false;
  }
  // entête vidé tout de suite : un lecteur (affichage en direct) peut ouvrir le journal dès sa création
  if (std::fwrite(h.data(), 1, h.size(), f_) != h.size() || std::fflush(f_) != 0) {
    std::fclose(f_);
    f_ = nullptr;
    err = "écriture de l'entête impossible (disque plein ?) : " + path;
    return false;
  }
  return true;
}

bool HbjWriter::append(const Sounding* soundings, size_t count, std::string& err) {
  err.clear();
  if (!f_) {
    err = "journal non ouvert";
    return false;
  }
  const bool withFix = (header_.fieldMask & mask::kFix) != 0;
  for (size_t i = 0; i < count; ++i) {  // tout le lot est contrôlé avant d'écrire
    const Sounding& s = soundings[i];
    if (s.stream > kStreamMax) {
      err = "sonde " + std::to_string(i) + " : flux " + std::to_string(s.stream) + " hors de 0 à 4095";
      return false;
    }
    if (withFix && s.fix > kFixMax) {
      err = "sonde " + std::to_string(i) + " : code fix " + std::to_string(s.fix) + " hors de 0 à 15";
      return false;
    }
    if (static_cast<uint8_t>(s.state) > 3) {
      err = "sonde " + std::to_string(i) + " : état inconnu";
      return false;
    }
  }
  // ordre par flux (G5) : temps du lot retenus à part, last_ n'est mis à jour qu'après l'écriture
  std::vector<std::pair<uint16_t, int64_t>> seen;  // peu de flux par lot : recherche linéaire
  for (size_t i = 0; i < count; ++i) {
    const Sounding& s = soundings[i];
    auto it = seen.begin();
    while (it != seen.end() && it->first != s.stream) ++it;
    const int64_t prev = it != seen.end() ? it->second : last_[s.stream];
    if (prev != kNoTime && s.t_us < prev) {
      err = "flux " + std::to_string(s.stream) + " : sonde " + std::to_string(i) + u8" du lot à t = " +
            std::to_string(s.t_us) + u8" µs, antérieure à la précédente du même flux (t = " +
            std::to_string(prev) + u8" µs)";
      return false;
    }
    if (it != seen.end()) it->second = s.t_us;
    else seen.emplace_back(s.stream, s.t_us);
  }
  const size_t rs = header_.recordSize;
  buf_.resize(count * rs);
  for (size_t i = 0; i < count; ++i) EncodeRecord(soundings[i], header_.fieldMask, header_.recordSize, &buf_[i * rs]);
  if (std::fwrite(buf_.data(), 1, buf_.size(), f_) != buf_.size()) {
    err = "écriture du journal impossible (disque plein ?)";
    return false;
  }
  count_ += count;
  for (const auto& st : seen) last_[st.first] = st.second;
  return true;
}

std::optional<int64_t> HbjWriter::lastTime(uint16_t stream) const {
  if (stream >= last_.size() || last_[stream] == kNoTime) return std::nullopt;
  return last_[stream];
}

bool HbjWriter::flush(std::string& err) {
  err.clear();
  if (f_ && std::fflush(f_) != 0) {
    err = "vidage du journal sur disque impossible";
    return false;
  }
  return true;
}

bool HbjWriter::close(std::string& err) {
  err.clear();
  if (!f_) return true;
  const bool ok = std::fclose(f_) == 0;
  f_ = nullptr;
  if (!ok) err = "fermeture du journal impossible (disque plein ?)";
  return ok;
}

// ---------------------------------------------------------------- lecture

HbjReader::~HbjReader() { close(); }

void HbjReader::close() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
  header_ = HbjHeader{};
  fileSize_ = count_ = 0;
  buf_.clear();
}

bool HbjReader::open(const std::string& path, std::string& err) {
  close();
  err.clear();
  f_ = util::OpenUtf8(path, "rb");
  if (!f_) {
    err = "impossible d'ouvrir " + path;
    return false;
  }
  auto fail = [&](const std::string& why) {
    close();
    err = path + " : " + why;
    return false;
  };
  const int64_t size = FileSize(f_);
  if (size < 0 || util::Seek64(f_, 0, SEEK_SET) != 0) return fail("taille du fichier illisible");
  uint8_t h[kHeaderFixed];
  if (size < static_cast<int64_t>(kHeaderFixed) || std::fread(h, 1, kHeaderFixed, f_) != kHeaderFixed ||
      std::memcmp(h, "HBJ1", 4) != 0)
    return fail("signature HBJ1 absente : ce n'est pas un journal .hbj");
  HbjHeader hd;
  hd.version = Get16(h + 4);
  if (hd.version != kHbjVersion)  // G3 : aucune lecture partielle d'une version inconnue
    return fail("version de format " + std::to_string(hd.version) + " inconnue (seule la version 1 est lue)");
  hd.recordSize = Get16(h + 6);
  if (hd.recordSize < kRecordBase)
    return fail("taille d'enregistrement " + std::to_string(hd.recordSize) + " trop petite (au moins 36)");
  hd.headerSize = Get32(h + 8);
  hd.fieldMask = Get32(h + 12);  // bits réservés conservés ici, ignorés à la lecture des champs
  const uint16_t flags = Get16(h + 16);
  hd.simulated = (flags & 1u) != 0;
  hd.zrefDatum = (flags & 2u) != 0;
  std::memcpy(hd.session.data(), h + 20, 16);
  const uint32_t jsonSize = Get32(h + 36);
  if (hd.headerSize % 8 != 0 || static_cast<uint64_t>(hd.headerSize) < kHeaderFixed + uint64_t{jsonSize} ||
      static_cast<int64_t>(hd.headerSize) > size)
    return fail("taille d'entête " + std::to_string(hd.headerSize) + " incohérente");
  hd.json.resize(jsonSize);
  if (jsonSize && std::fread(&hd.json[0], 1, jsonSize, f_) != jsonSize) return fail("bloc JSON illisible");
  header_ = hd;
  fileSize_ = static_cast<uint64_t>(size);
  count_ = (fileSize_ - header_.headerSize) / header_.recordSize;
  return true;
}

uint64_t HbjReader::refresh() {
  if (!f_) return 0;
  const int64_t size = FileSize(f_);
  if (size >= static_cast<int64_t>(header_.headerSize)) {
    fileSize_ = static_cast<uint64_t>(size);
    count_ = (fileSize_ - header_.headerSize) / header_.recordSize;
  }
  return count_;
}

bool HbjReader::read(uint64_t index, Sounding& out, std::string& err) {
  std::vector<Sounding> one;
  if (!read(index, 1, one, err)) return false;
  if (one.empty()) {
    err = "sonde " + std::to_string(index) + " hors du journal (" + std::to_string(count_) + " sondes)";
    return false;
  }
  out = one[0];
  return true;
}

bool HbjReader::read(uint64_t first, size_t n, std::vector<Sounding>& out, std::string& err) {
  err.clear();
  out.clear();
  if (!f_) {
    err = "journal non ouvert";
    return false;
  }
  if (first >= count_ || n == 0) return true;
  if (n > count_ - first) n = static_cast<size_t>(count_ - first);
  const size_t rs = header_.recordSize;
  const uint64_t offset = header_.headerSize + first * rs;
  buf_.resize(n * rs);
  if (util::Seek64(f_, static_cast<int64_t>(offset), SEEK_SET) != 0 ||
      std::fread(buf_.data(), 1, buf_.size(), f_) != buf_.size()) {
    err = "lecture du journal impossible";
    return false;
  }
  out.resize(n);
  for (size_t i = 0; i < n; ++i) DecodeRecord(&buf_[i * rs], header_.fieldMask, header_.recordSize, out[i]);
  return true;
}

std::vector<std::string> HbjWithFollowers(const std::string& first) {
  static const std::string kExt = ".hbj";
  std::vector<std::string> v{first};
  if (first.size() < kExt.size() || first.compare(first.size() - kExt.size(), kExt.size(), kExt) != 0) return v;
  const std::string base = first.substr(0, first.size() - kExt.size());
  std::error_code ec;
  for (int n = 2;; ++n) {
    const std::string p = base + "_" + std::to_string(n) + kExt;
    if (!std::filesystem::is_regular_file(util::U8Path(p), ec)) break;
    v.push_back(p);
  }
  return v;
}

bool IsHbjFollower(const std::string& name) {
  static const std::string kExt = ".hbj";
  if (name.size() < kExt.size() || name.compare(name.size() - kExt.size(), kExt.size(), kExt) != 0) return false;
  const std::string b = name.substr(0, name.size() - kExt.size());
  const size_t u = b.rfind('_');
  // numéro 2, 3… : 1 à 6 chiffres sans zéro en tête ; le morceau de session du nom (8 caractères hexadécimaux,
  // parfois tous des chiffres) n'en est pas un
  if (u == std::string::npos || u + 1 >= b.size() || b.size() - u - 1 > 6 || b[u + 1] == '0') return false;
  for (size_t i = u + 1; i < b.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(b[i]))) return false;
  return b.size() - u - 1 > 1 || b[u + 1] >= '2';
}

}  // namespace bathycore::model
