// OpenBathy - libs/sonar : lecteur unique des journaux sonar Lowrance / Simrad / B&G (.sl2, .sl3), ping par ping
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

#include "bathycore/util/FileOpen.h"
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

constexpr size_t kBuf = 8u << 20;  // lecture par blocs de 8 Mio
const std::vector<uint32_t> kNoFrames;

}  // namespace

uint8_t ChanCode(uint16_t logChannel) { return logChannel <= 5 ? (uint8_t)logChannel : kChanUnknown; }

double FreqKHzOfCode(uint8_t code) {
  // wiki OpenStreetMap « SL2 », sllib, HydroSim : 7 = 130–210, 8 = 90–150, 9 = 40–60, 10 = 25–45 kHz (CHIRP)
  static const double kKHz[] = {200, 50, 83, 455, 800, 38, 28, 170, 120, 50, 35};
  return code < sizeof kKHz / sizeof kKHz[0] ? kKHz[code] : NAN;
}

double SonarFrame::Lon() const { return east / kLowranceRadius * 180.0 / M_PI; }
double SonarFrame::Lat() const {
  return (2.0 * std::atan(std::exp(north / kLowranceRadius)) - M_PI / 2) * 180.0 / M_PI;
}
double SonarFrame::DepthM() const {
  return std::isfinite(depthFt) && depthFt > 0.f && depthFt < 40000.f ? depthFt * 0.3048 : NAN;
}

SonarLog::SonarLog() = default;
SonarLog::~SonarLog() { Close(); }

void SonarLog::Close() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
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
  f_ = util::OpenUtf8(path, "rb");
  if (!f_) {
    err = Tr("Impossible d'ouvrir ") + path;
    return false;
  }
  total_ = (long long)util::FileSize(path);
  uint8_t fh[8];
  if (std::fread(fh, 1, 8, f_) != 8 || (U16(fh) != 2 && U16(fh) != 3)) {
    Close();
    err = Tr("Journal sonar non reconnu (formats SL2 et SL3)");
    return false;
  }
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
  pos_ = 8;
  end_ = LogEnd::kNone;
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
  return Bytes(fr.dataPos, fr.samples);
}

bool SonarLog::Next(SonarFrame& fr) {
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
  if (!f_) {
    err = Tr("Journal sonar non reconnu (formats SL2 et SL3)");
    return false;
  }
  Rewind();
  SonarFrame fr;
  while (Next(fr)) {
    if (fr.truncated) break;
    byChannel_[fr.channel].push_back((uint32_t)frames_.size());
    frames_.push_back(fr);
    if ((frames_.size() & 4095) == 0) {
      if (progress && total_ > 0) progress((float)pos_ / (float)total_);
      if (cancel && *cancel) {
        end_ = LogEnd::kCancelled;
        err = "Annulé";
        return false;
      }
    }
  }
  if (frames_.empty()) {
    err = Tr("Journal sonar non reconnu (formats SL2 et SL3)");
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

}  // namespace bathycore::sonar
