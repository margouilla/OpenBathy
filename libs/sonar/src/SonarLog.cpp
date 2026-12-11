// OpenBathy - libs/sonar : lecteur unique des journaux sonar (Lowrance / Simrad / B&G .sl2 / .sl3 ; T19f : aiguillage
// vers les lecteurs Humminbird et Garmin), ping par ping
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

#include "bathycore/sonar/SonarLog.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "SonarLogFormats.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bathycore::sonar {

using util::Tr;

namespace {

// Champs d'une trame (positions dans l'entête, voir SonarLog.h)
struct Layout {
  int size, chan, samples, index, lim, freq, date, depth, keel, gpsSpeed, temp, east, waterSpeed, cog, alt, head,
      flags, time, header;
  bool freq32;  // fréquence sur 32 bits (SL3)
};
constexpr Layout kSl2{28, 32, 34, 36, 40, 53, 60, 64, 68, 100, 104, 108, 116, 120, 124, 128, 132, 140, 144, false};
constexpr Layout kSl3{8, 12, 44, 16, 20, 52, 40, 48, -1, 84, 88, 92, 100, 104, 108, 112, 116, 124, 128, true};

// lecture octet par octet, petit-boutien
uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t U32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
int32_t I32(const uint8_t* p) {
  const uint32_t u = U32(p);
  int32_t v;
  std::memcpy(&v, &u, 4);
  return v;
}
float F32(const uint8_t* p) {
  const uint32_t u = U32(p);
  float v;
  std::memcpy(&v, &u, 4);
  return v;
}

constexpr size_t kBuf = detail::kLogBlock;  // lecture par blocs de 8 Mio
const std::vector<uint32_t> kNoFrames;

}  // namespace

uint8_t ChanCode(uint16_t logChannel) { return logChannel <= 5 ? (uint8_t)logChannel : kChanUnknown; }

double FreqKHzOfCode(uint8_t code) {
  // wiki OpenStreetMap « SL2 », sllib, HydroSim : 7 = 130–210, 8 = 90–150, 9 = 40–60, 10 = 25–45 kHz (CHIRP)
  static const double kKHz[] = {200, 50, 83, 455, 800, 38, 28, 170, 120, 50, 35};
  return code < sizeof kKHz / sizeof kKHz[0] ? kKHz[code] : NAN;
}

double PositionLon(uint8_t posCode, int32_t east) {
  switch (posCode) {
    case kPosHumminbird: return east / kHumminbirdRadius * 180.0 / M_PI;
    case kPosSemicircles: return east * (180.0 / 2147483648.0);
    default: return east / kLowranceRadius * 180.0 / M_PI;
  }
}
double PositionLat(uint8_t posCode, int32_t north) {
  switch (posCode) {
    case kPosHumminbird:  // PING-Mapper (MIT) et HydroSim : latitude sphérique corrigée par un facteur
      return std::atan(std::tan(std::atan(std::exp(north / kHumminbirdRadius)) * 2.0 - M_PI / 2) *
                       kHumminbirdLatFactor) * 180.0 / M_PI;
    case kPosSemicircles: return north * (180.0 / 2147483648.0);
    default: return (2.0 * std::atan(std::exp(north / kLowranceRadius)) - M_PI / 2) * 180.0 / M_PI;
  }
}

double SonarFrame::Lon() const { return PositionLon(posCode, east); }
double SonarFrame::Lat() const { return PositionLat(posCode, north); }
double SonarFrame::DepthM() const {
  return std::isfinite(depthFt) && depthFt > 0.f && depthFt < 40000.f ? depthFt * 0.3048 : NAN;
}

SonarLog::SonarLog() = default;
SonarLog::~SonarLog() { Close(); }

const char* SonarLog::Kind() const {
  switch (format_) {
    case kFormatSl3: return "SL3";
    case kFormatHumminbird: return "Humminbird";
    case kFormatRsd: return "RSD";
    default: return "SL2";
  }
}

void SonarLog::Close() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
  hum_.reset();
  rsd_.reset();
  side_.clear();
  variant_.clear();
  endDetail_.clear();
  notes_.clear();
  dataFiles_.clear();
  format_ = version_ = block_ = 0;
  total_ = 0;
  buf_.clear();
  buf_.shrink_to_fit();
  base_ = -1;
  have_ = 0;
  pos_ = 8;
  end_ = LogEnd::kNone;
  startDate_ = 0;
  startSeen_ = false;
  frames_.clear();
  byChannel_.clear();
}

bool SonarLog::Open(const std::string& path, std::string& err) {
  Close();
  if (IsHumminbirdDat(path)) return OpenHumminbird(path, err);
  std::FILE* f = util::OpenUtf8(path, "rb");
  if (!f) {
    err = Tr("Impossible d'ouvrir ") + path;
    return false;
  }
  uint8_t h[6] = {0, 0, 0, 0, 0, 0};
  const size_t got = std::fread(h, 1, sizeof h, f);
  std::fclose(f);
  // Garmin .RSD : structure variable dont le premier champ (n° 0, 4 octets) est la marque 0xD9264B7C
  if (got == sizeof h && h[1] == 0x04 && U32(h + 2) == 0xD9264B7Cu) return OpenRsd(path, err);
  return OpenLowrance(path, err);
}

bool SonarLog::OpenLowrance(const std::string& path, std::string& err) {
  f_ = util::OpenUtf8(path, "rb");
  if (!f_) {
    err = Tr("Impossible d'ouvrir ") + path;
    return false;
  }
  total_ = (long long)util::FileSize(path);
  uint8_t fh[8];
  if (std::fread(fh, 1, 8, f_) != 8 || (U16(fh) != 2 && U16(fh) != 3)) {
    Close();
    err = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD)");
    return false;
  }
  dataFiles_.push_back(path);
  format_ = U16(fh);
  version_ = U16(fh + 2);
  block_ = U16(fh + 4);
  buf_.resize(kBuf);
  // date de la première trame
  SonarFrame fr;
  Next(fr);
  Rewind();
  return true;
}

void SonarLog::Rewind() {
  end_ = LogEnd::kNone;
  endDetail_.clear();
  if (format_ == kFormatHumminbird && hum_) {
    for (auto& f : hum_->files) {
      f->next = 0;
      f->count = 0;
      f->done = f->hasPeek = false;
      f->err = LogEnd::kNone;
      f->errDetail.clear();
      f->idxMismatch = 0;
    }
    hum_->counters.clear();
    hum_->pings = hum_->sideUnpaired = 0;
    notes_ = hum_->openNotes;
    return;
  }
  if (format_ == kFormatRsd && rsd_) {
    pos_ = rsd_->first;
    rsd_->counters.clear();
    return;
  }
  pos_ = 8;
}

long long SonarLog::Position() const {
  if (format_ == kFormatHumminbird && hum_) {
    long long s = 0;
    for (const auto& f : hum_->files) s += f->next;
    return s;
  }
  return pos_;
}

void SonarLog::Stop(LogEnd why, const std::string& detail) {
  end_ = why;
  endDetail_ = detail;
}

const uint8_t* SonarLog::Header(const SonarFrame& fr, size_t& n, int side) {
  n = 0;
  if (format_ == kFormatHumminbird) return HeaderHumminbird(fr, n, side);
  if (fr.dataPos < fr.pos || fr.dataPos - fr.pos > (long long)kBuf) return nullptr;
  const uint8_t* p = Bytes(fr.pos, (size_t)(fr.dataPos - fr.pos));
  if (p) n = (size_t)(fr.dataPos - fr.pos);
  return p;
}

const uint8_t* SonarLog::At(long long pos, size_t need) {
  if (!f_) return nullptr;
  if (pos < base_ || pos + (long long)need > base_ + have_) {
    if (util::Seek64(f_, pos, SEEK_SET) != 0) {
      base_ = -1;
      have_ = 0;
      return nullptr;
    }
    base_ = pos;
    have_ = (long long)std::fread(buf_.data(), 1, buf_.size(), f_);
    if (have_ < (long long)need) return nullptr;
  }
  return buf_.data() + (pos - base_);
}

const uint8_t* SonarLog::Bytes(long long pos, size_t n) {
  if (pos < 0 || n > kBuf) return nullptr;
  return At(pos, n);
}

const uint8_t* SonarLog::Samples(const SonarFrame& fr) {
  if (fr.truncated) return nullptr;
  if (format_ == kFormatHumminbird) return SamplesHumminbird(fr);
  return Bytes(fr.dataPos, fr.samples);
}

bool SonarLog::Next(SonarFrame& fr) {
  if (end_ != LogEnd::kNone) return false;
  if (format_ == kFormatHumminbird) return NextHumminbird(fr);
  if (format_ == kFormatRsd) return NextRsd(fr);
  return NextLowrance(fr);
}

bool SonarLog::NextLowrance(SonarFrame& fr) {
  if (!f_ || end_ != LogEnd::kNone) return false;
  const Layout& L = format_ == 3 ? kSl3 : kSl2;
  const long long remain = total_ - pos_;
  if (remain <= 0) { end_ = LogEnd::kEnd; return false; }
  if (remain < L.header) { end_ = LogEnd::kTruncated; return false; }
  const uint8_t* h = At(pos_, (size_t)L.header);
  if (!h) { end_ = LogEnd::kReadError; return false; }
  if (U32(h) != (uint32_t)pos_) { end_ = LogEnd::kBadOffset; return false; }
  const uint16_t size = U16(h + L.size);
  if (size < L.header) { end_ = LogEnd::kBadSize; return false; }
  fr = SonarFrame();
  fr.pos = pos_;
  fr.size = size;
  fr.samples = U16(h + L.samples);
  fr.dataPos = pos_ + size - std::min<long long>(fr.samples, size);
  fr.truncated = pos_ + size > total_;
  fr.channel = U16(h + L.chan);
  fr.chan = ChanCode(fr.channel);
  fr.index = U32(h + L.index);
  fr.upperFt = F32(h + L.lim);
  fr.lowerFt = F32(h + L.lim + 4);
  if (L.freq32) {
    const uint32_t c = U32(h + L.freq);
    fr.freqCode = c < 255 ? (uint8_t)c : (uint8_t)255;
  } else {
    fr.freqCode = h[L.freq];
  }
  fr.date = U32(h + L.date);
  fr.depthFt = F32(h + L.depth);
  fr.keelFt = L.keel >= 0 ? F32(h + L.keel) : 0.f;
  fr.gpsSpeedKn = F32(h + L.gpsSpeed);
  fr.tempC = F32(h + L.temp);
  fr.east = I32(h + L.east);
  fr.north = I32(h + L.east + 4);
  fr.waterSpeedKn = F32(h + L.waterSpeed);
  fr.cogRad = F32(h + L.cog);
  fr.altitudeFt = F32(h + L.alt);
  fr.headingRad = F32(h + L.head);
  fr.flags = U16(h + L.flags);
  fr.timeMs = I32(h + L.time);
  if (pos_ == 8 && !startSeen_) {
    startDate_ = fr.date;
    startSeen_ = true;
  }
  if (fr.truncated) {
    end_ = LogEnd::kTruncated;
  } else {
    pos_ += size;
  }
  return true;
}

bool SonarLog::BuildIndex(std::string& err, const ProgressFn& progress, const std::atomic<bool>* cancel) {
  frames_.clear();
  byChannel_.clear();
  if (!IsOpen()) {
    err = Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD)");
    return false;
  }
  Rewind();
  SonarFrame fr;
  while (Next(fr)) {
    if (fr.truncated) break;
    byChannel_[fr.channel].push_back((uint32_t)frames_.size());
    frames_.push_back(fr);
    if ((frames_.size() & 4095) == 0) {
      if (progress && total_ > 0) progress((float)Position() / (float)total_);
      if (cancel && *cancel) {
        end_ = LogEnd::kCancelled;
        err = "Annulé";
        return false;
      }
    }
  }
  if (frames_.empty()) {
    err = !endDetail_.empty() ? endDetail_ : std::string(Tr("Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD)"));
    return false;
  }
  return true;
}

std::vector<uint16_t> SonarLog::Channels() const {
  std::vector<uint16_t> out;
  for (const auto& kv : byChannel_) out.push_back(kv.first);
  return out;
}

const std::vector<uint32_t>& SonarLog::ChannelFrames(uint16_t channel) const {
  auto it = byChannel_.find(channel);
  return it == byChannel_.end() ? kNoFrames : it->second;
}

long long SonarLog::Nearest(uint16_t channel, int32_t timeMs) const {
  const std::vector<uint32_t>& v = ChannelFrames(channel);
  if (v.empty()) return -1;
  auto it = std::lower_bound(v.begin(), v.end(), timeMs,
                             [&](uint32_t k, int32_t t) { return frames_[k].timeMs < t; });
  if (it == v.end()) return v.back();
  if (it == v.begin()) return *it;
  const uint32_t a = *(it - 1), b = *it;
  return (long long)timeMs - frames_[a].timeMs <= (long long)frames_[b].timeMs - timeMs ? a : b;
}

long long SonarLog::UtcUs(const SonarFrame& fr) const {
  if (startDate_ == 0) return -1;
  return (long long)startDate_ * 1000000LL + (long long)fr.timeMs * 1000LL;
}

// ------------------------------------------------------------------ journaux de plusieurs fichiers (T19f)
std::vector<std::string> SonarLogFiles(const std::string& path) {
  std::vector<std::string> out{path};
  if (!IsHumminbirdDat(path)) return out;
  std::error_code ec;
  const std::filesystem::path dat = util::U8Path(path);
  std::filesystem::path dir = dat.parent_path() / dat.stem();
  if (!std::filesystem::is_directory(dir, ec)) return out;
  std::vector<std::string> names;
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    std::string e = it->path().extension().u8string();
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    if (e == ".son" || e == ".idx") names.push_back(it->path().filename().u8string());
  }
  std::sort(names.begin(), names.end());
  for (const auto& n : names) out.push_back((dir / util::U8Path(n)).u8string());
  return out;
}

std::string SonarLogSha256(const std::string& path) {
  const std::vector<std::string> files = SonarLogFiles(path);
  if (files.size() == 1) return util::Sha256::OfFile(path);
  std::string list;
  for (const auto& f : files) {
    const std::string h = util::Sha256::OfFile(f);
    if (h.empty()) return std::string();
    list += util::U8Path(f).filename().u8string() + "\t" + h + "\n";
  }
  return util::Sha256::OfString(list);
}

long long SonarLogSize(const std::string& path) {
  long long s = 0;
  for (const auto& f : SonarLogFiles(path)) {
    const long long n = (long long)util::FileSize(f);
    if (n < 0) return -1;
    s += n;
  }
  return s;
}

}  // namespace bathycore::sonar
