// OpenBathy - libs/sonar : protocole Ping de Blue Robotics (sondeur Ping 1D, sonar latéral Cerulean Omniscan 450)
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

// T19c : voir PingProtocol.h. Champs lus octet par octet, en petit-boutien ; flottants IEEE 754 (simple précision)
// recomposés à partir de leurs 4 octets.
#include "bathycore/sonar/PingProtocol.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bathycore::sonar {

namespace {

uint16_t U16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t U32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
float F32(const uint8_t* p) {
  const uint32_t u = U32(p);
  float f = 0;
  std::memcpy(&f, &u, sizeof f);
  return f;
}

constexpr size_t kDistanceSize = 24;
constexpr size_t kProfileHead = 26;
constexpr size_t kParamsSize = 36;
constexpr size_t kMonoHead = 52;

}  // namespace

const char* PingMessageName(uint16_t id) {
  switch (id) {
    case kPingAsciiText: return "ascii_text";
    case kPingDeviceInformation: return "device_information";
    case kPingProtocolVersion: return "protocol_version";
    case kPingDistanceSimple: return "distance_simple";
    case kPingDistance: return "distance";
    case kPingProfile: return "profile";
    case kOsPingParams: return "os_ping_params";
    case kOsMonoProfile: return "os_mono_profile";
    default: return nullptr;
  }
}

uint16_t PingChecksum(const uint8_t* data, size_t size) {
  uint32_t s = 0;
  for (size_t i = 0; i < size; ++i) s += data[i];
  return static_cast<uint16_t>(s & 0xFFFF);
}

std::vector<uint8_t> PingEncodeFrame(uint16_t id, const uint8_t* payload, size_t size, uint8_t src, uint8_t dst) {
  std::vector<uint8_t> f;
  if (size > kPingMaxPayload) return f;
  f.reserve(kPingHeaderSize + size + kPingChecksumSize);
  f.push_back('B');
  f.push_back('R');
  f.push_back(static_cast<uint8_t>(size & 0xFF));
  f.push_back(static_cast<uint8_t>(size >> 8));
  f.push_back(static_cast<uint8_t>(id & 0xFF));
  f.push_back(static_cast<uint8_t>(id >> 8));
  f.push_back(src);
  f.push_back(dst);
  if (size) f.insert(f.end(), payload, payload + size);
  const uint16_t c = PingChecksum(f.data(), f.size());
  f.push_back(static_cast<uint8_t>(c & 0xFF));
  f.push_back(static_cast<uint8_t>(c >> 8));
  return f;
}

bool PingParseFrame(const uint8_t* data, size_t size, PingFrameView& f) {
  f = PingFrameView();
  if (size < kPingHeaderSize + kPingChecksumSize || data[0] != 'B' || data[1] != 'R') return false;
  const size_t len = U16(data + 2);
  if (size != kPingHeaderSize + len + kPingChecksumSize) return false;
  f.data = data;
  f.size = size;
  f.id = U16(data + 4);
  f.src = data[6];
  f.dst = data[7];
  f.payload = data + kPingHeaderSize;
  f.payloadSize = len;
  f.checksumOk = PingChecksum(data, kPingHeaderSize + len) == U16(data + kPingHeaderSize + len);
  return true;
}

// ---- PingFramer ---------------------------------------------------------------------------------------------------

void PingFramer::Reset() {
  st_ = PingFramerStats();
  buf_.clear();
  pos_ = 0;
  lost_.clear();
  absPos_ = 0;
  failedEnd_ = 0;
  inLost_ = false;
}

void PingFramer::Push(const uint8_t* data, size_t size, const Sink& out) {
  if (!size) return;
  st_.bytes += size;
  buf_.insert(buf_.end(), data, data + size);
  Process(out);
}

void PingFramer::Lose(size_t n, const Sink& out) {
  if (!inLost_) {
    inLost_ = true;
    ++st_.resyncs;
  }
  const uint8_t* p = buf_.data() + pos_;
  lost_.insert(lost_.end(), p, p + n);
  pos_ += n;
  absPos_ += n;
  st_.lostBytes += n;
  if (lost_.size() >= kLostChunk) EmitLost(out);
}

void PingFramer::EmitLost(const Sink& out) {
  if (lost_.empty()) return;
  Piece pc;
  pc.data = lost_.data();
  pc.size = lost_.size();
  if (out) out(pc);
  lost_.clear();
}

void PingFramer::Process(const Sink& out) {
  for (;;) {
    const size_t avail = buf_.size() - pos_;
    if (!avail) break;
    const uint8_t* p = buf_.data() + pos_;
    if (p[0] != 'B') {  // jusqu'au prochain 'B'
      const void* q = avail > 1 ? std::memchr(p + 1, 'B', avail - 1) : nullptr;
      Lose(q ? static_cast<size_t>(static_cast<const uint8_t*>(q) - p) : avail, out);
      continue;
    }
    if (avail < 2) break;
    if (p[1] != 'R') {
      Lose(1, out);
      continue;
    }
    if (avail < kPingHeaderSize) break;
    const size_t len = U16(p + 2);
    if (len > o_.maxPayload) {  // longueur aberrante : rejetée sans attendre la suite
      ++st_.badLength;
      Lose(1, out);
      continue;
    }
    const size_t total = kPingHeaderSize + len + kPingChecksumSize;
    if (avail < total) break;
    const bool ok = PingChecksum(p, kPingHeaderSize + len) == U16(p + kPingHeaderSize + len);
    if (!ok) {
      // une fausse trame commencée à l'intérieur d'une trame déjà à somme fausse n'est pas comptée de nouveau
      if (absPos_ >= failedEnd_) ++st_.badChecksum;
      failedEnd_ = std::max(failedEnd_, absPos_ + total);
      if (o_.verifyChecksum) {
        Lose(1, out);
        continue;
      }
    }
    EmitLost(out);
    inLost_ = false;
    PingFrameView f;
    f.data = p;
    f.size = total;
    f.id = U16(p + 4);
    f.src = p[6];
    f.dst = p[7];
    f.payload = p + kPingHeaderSize;
    f.payloadSize = len;
    f.checksumOk = ok;
    ++st_.frames;
    Piece pc;
    pc.data = p;
    pc.size = total;
    pc.frame = &f;
    if (out) out(pc);
    pos_ += total;
    absPos_ += total;
  }
  if (pos_ == buf_.size()) {
    buf_.clear();
    pos_ = 0;
  } else if (pos_ >= 65536) {
    buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(pos_));
    pos_ = 0;
  }
}

void PingFramer::Flush(const Sink& out) {
  bool first = true;
  for (;;) {
    Process(out);
    const size_t avail = buf_.size() - pos_;
    if (!avail) break;
    // trame commencée et non finie : coupée ; la recherche reprend à l'octet suivant (trame valide à l'intérieur
    // d'une trame à longueur abîmée)
    const uint8_t* p = buf_.data() + pos_;
    if (first && avail >= 2 && p[0] == 'B' && p[1] == 'R') ++st_.cutFrames;
    first = false;
    Lose(1, out);
  }
  EmitLost(out);
  buf_.clear();
  pos_ = 0;
}

// ---- messages -----------------------------------------------------------------------------------------------------

bool ReadPingDistance(const uint8_t* p, size_t n, PingDistanceMsg& m) {
  if (n < kDistanceSize) return false;
  m.distanceMm = U32(p);
  m.confidence = U16(p + 4);
  m.transmitDurationUs = U16(p + 6);
  m.pingNumber = U32(p + 8);
  m.scanStartMm = U32(p + 12);
  m.scanLengthMm = U32(p + 16);
  m.gainSetting = U32(p + 20);
  return n == kDistanceSize;
}

bool ReadPingProfile(const uint8_t* p, size_t n, PingProfileMsg& m) {
  if (n < kProfileHead) return false;
  ReadPingDistance(p, kDistanceSize, m);
  const size_t len = U16(p + 24);
  if (n != kProfileHead + len) return false;
  m.data.assign(p + kProfileHead, p + kProfileHead + len);
  return true;
}

bool ReadPingDistanceSimple(const uint8_t* p, size_t n, PingDistanceSimpleMsg& m) {
  if (n != 5) return false;
  m.distanceMm = U32(p);
  m.confidence = p[4];
  return true;
}

bool ReadOsPingParams(const uint8_t* p, size_t n, OsPingParamsMsg& m) {
  if (n != kParamsSize) return false;
  m.startMm = U32(p);
  m.lengthMm = U32(p + 4);
  m.msecPerPing = U32(p + 8);
  m.reserved1 = F32(p + 12);
  m.reserved2 = F32(p + 16);
  m.pulseLenPercent = F32(p + 20);
  m.filterDurationPercent = F32(p + 24);
  m.gainIndex = static_cast<int16_t>(U16(p + 28));
  m.numResults = U16(p + 30);
  m.enable = p[32];
  return true;
}

bool ReadOsMonoProfile(const uint8_t* p, size_t n, int pwrBits, OsMonoProfileMsg& m) {
  if (n < kMonoHead || (pwrBits != 8 && pwrBits != 16)) return false;
  m.pingNumber = U32(p);
  m.startMm = U32(p + 4);
  m.lengthMm = U32(p + 8);
  m.timestampMs = U32(p + 12);
  m.pingHz = U32(p + 16);
  m.gainIndex = U16(p + 20);
  m.numResults = U16(p + 22);
  m.sosDmps = U16(p + 24);
  m.channel = p[26];
  m.reserved = p[27];
  m.pulseDurationS = F32(p + 28);
  m.analogGain = F32(p + 32);
  m.maxPwrDb = F32(p + 36);
  m.minPwrDb = F32(p + 40);
  m.transducerHeadingDeg = F32(p + 44);
  m.vehicleHeadingDeg = F32(p + 48);
  const size_t width = static_cast<size_t>(pwrBits / 8);
  const size_t count = m.numResults;
  if (n - kMonoHead < count * width) return false;
  m.pwr.resize(count);
  const uint8_t* d = p + kMonoHead;
  if (width == 2)
    for (size_t i = 0; i < count; ++i) m.pwr[i] = U16(d + 2 * i);
  else
    for (size_t i = 0; i < count; ++i) m.pwr[i] = d[i];
  return true;
}

bool ReadPingDeviceInfo(const uint8_t* p, size_t n, PingDeviceInfoMsg& m) {
  if (n != 6) return false;
  m.deviceType = p[0];
  m.revision = p[1];
  m.major = p[2];
  m.minor = p[3];
  m.patch = p[4];
  return true;
}

bool ReadPingProtocolVersion(const uint8_t* p, size_t n, PingProtocolVersionMsg& m) {
  if (n != 4) return false;
  m.major = p[0];
  m.minor = p[1];
  m.patch = p[2];
  return true;
}

// ---- pings --------------------------------------------------------------------------------------------------------

LivePing PingSideScan::ToLive(int64_t tUs) const {
  LivePing p;
  p.tUs = tUs;
  p.rangeM = rangeM;
  p.depthM = 0;  // l'Omniscan ne donne pas de profondeur : hauteur lue sur l'image
  p.data = samples.empty() ? nullptr : samples.data();
  p.samples = static_cast<int>(samples.size());
  return p;
}

void PingDecoder::Reset() {
  st_ = PingDecoderStats();
  echoPending_ = false;
  echo_ = PingEcho();
  sidePending_[0] = sidePending_[1] = false;
}

namespace {

void EchoFromDistance(const PingDistanceMsg& m, double fKHz, uint16_t source, PingEcho& e) {
  e = PingEcho();
  e.source = source;
  e.hasPingNumber = true;
  e.pingNumber = m.pingNumber;
  e.distanceM = m.distanceMm ? m.distanceMm / 1000.0 : std::numeric_limits<double>::quiet_NaN();
  e.confidence = m.confidence;
  e.transmitDurationUs = m.transmitDurationUs;
  e.gainSetting = m.gainSetting;
  e.upperM = m.scanStartMm / 1000.0;
  e.lowerM = (static_cast<double>(m.scanStartMm) + m.scanLengthMm) / 1000.0;
  e.fKHz = fKHz;
}

uint8_t Byte8(uint16_t v, int bits) {
  if (bits == 8) return static_cast<uint8_t>(std::min<uint16_t>(v, 255));
  return static_cast<uint8_t>(std::min<unsigned>((static_cast<unsigned>(v) + 128u) >> 8, 255u));
}

}  // namespace

void PingDecoder::EmitEcho(PingEcho& e, const Sinks& out) {
  ++st_.echoPings;
  if (!e.samples.empty()) ++st_.echoProfiles;
  if (std::isnan(e.distanceM)) ++st_.echoNoBottom;
  if (e.distanceMismatch) ++st_.distanceMismatch;
  st_.lastDistanceM = e.distanceM;
  st_.lastConfidence = e.confidence;
  if (out.echo) out.echo(e);
}

void PingDecoder::FlushEcho(const Sinks& out) {
  if (!echoPending_) return;
  echoPending_ = false;
  EmitEcho(echo_, out);
}

void PingDecoder::EmitSide(const Sinks& out) {
  const bool has[2] = {sidePending_[0], sidePending_[1]};
  sidePending_[0] = sidePending_[1] = false;
  if (!has[0] && !has[1]) return;
  PingSideScan s;
  const OsMonoProfileMsg& ref = has[0] ? side_[0] : side_[1];
  s.pingNumber = ref.pingNumber;
  s.timestampMs = ref.timestampMs;
  s.freqHz = ref.pingHz;
  s.soundSpeedMps = ref.sosDmps / 10.0;
  s.vehicleHeadingDeg = ref.vehicleHeadingDeg;
  s.minPwrDb = ref.minPwrDb;
  s.maxPwrDb = ref.maxPwrDb;
  s.port = has[0];
  s.stbd = has[1];
  // grille commune : portée = la plus grande fin d'échelle, pas = le plus fin des deux bords
  double range = 0, step = 0;
  bool same = has[0] && has[1];
  for (int k = 0; k < 2; ++k) {
    if (!has[k]) continue;
    s.transducerHeadingDeg[k] = side_[k].transducerHeadingDeg;
    const size_t n = side_[k].pwr.size();
    const double len = side_[k].lengthMm / 1000.0;
    if (!n || !(len > 0)) continue;
    range = std::max(range, side_[k].startMm / 1000.0 + len);
    const double st = len / static_cast<double>(n);
    step = step > 0 ? std::min(step, st) : st;
  }
  if (same)
    same = side_[0].startMm == 0 && side_[1].startMm == 0 && side_[0].lengthMm == side_[1].lengthMm &&
           side_[0].pwr.size() == side_[1].pwr.size();
  size_t cells = 0;
  if (range > 0 && step > 0) {
    if (same || ((!has[0] || !has[1]) && ref.startMm == 0)) {
      cells = ref.pwr.size();
    } else {
      cells = static_cast<size_t>(std::llround(range / step));
      cells = std::max<size_t>(1, std::min<size_t>(cells, 32767));
      s.resampled = has[0] && has[1];
    }
  }
  s.rangeM = range;
  s.samples.assign(2 * cells, 0);
  for (int k = 0; k < 2 && cells; ++k) {
    if (!has[k]) continue;
    const OsMonoProfileMsg& m = side_[k];
    const size_t n = m.pwr.size();
    const double start = m.startMm / 1000.0, len = m.lengthMm / 1000.0;
    for (size_t i = 0; i < cells; ++i) {
      size_t src = i;
      if (s.resampled || m.startMm != 0 || n != cells) {
        const double d = (static_cast<double>(i) + 0.5) * range / static_cast<double>(cells);
        const double f = (d - start) * static_cast<double>(n) / len;
        if (!(f >= 0) || f >= static_cast<double>(n)) continue;
        src = static_cast<size_t>(f);
      }
      const uint8_t v = Byte8(m.pwr[src], o_.pwrBits);
      if (k == 0) s.samples[cells - 1 - i] = v;  // bâbord : du loin vers le centre
      else s.samples[cells + i] = v;             // tribord : du centre vers le loin
    }
  }
  ++st_.sidePings;
  if (!s.port || !s.stbd) ++st_.sideIncomplete;
  if (s.resampled) ++st_.sideResampled;
  st_.lastRangeM = s.rangeM;
  st_.lastSideSamples = static_cast<int>(cells);
  if (out.side) out.side(s);
}

void PingDecoder::Frame(const PingFrameView& f, const Sinks& out) {
  ++st_.messages;
  ++st_.byId[f.id];
  const uint8_t* p = f.payload;
  const size_t n = f.payloadSize;
  switch (f.id) {
    case kPingAsciiText: {
      std::string t(reinterpret_cast<const char*>(p), n);
      while (!t.empty() && t.back() == '\0') t.pop_back();
      if (t.find("SIMULATED") != std::string::npos) st_.simulated = true;
      st_.text = t;
      return;
    }
    case kPingDeviceInformation:
      if (ReadPingDeviceInfo(p, n, st_.deviceInfo)) st_.hasDeviceInfo = true;
      else ++st_.unreadable;
      return;
    case kPingProtocolVersion:
      if (ReadPingProtocolVersion(p, n, st_.protocolVersion)) st_.hasProtocolVersion = true;
      else ++st_.unreadable;
      return;
    case kPingDistanceSimple: {
      PingDistanceSimpleMsg m;
      if (!ReadPingDistanceSimple(p, n, m)) {
        ++st_.unreadable;
        return;
      }
      FlushEcho(out);
      PingEcho e;
      e.source = kPingDistanceSimple;
      e.distanceM = m.distanceMm ? m.distanceMm / 1000.0 : std::numeric_limits<double>::quiet_NaN();
      e.confidence = m.confidence;
      e.fKHz = o_.echoFreqKHz;
      EmitEcho(e, out);
      return;
    }
    case kPingDistance: {
      PingDistanceMsg m;
      if (!ReadPingDistance(p, n, m)) {
        ++st_.unreadable;
        return;
      }
      FlushEcho(out);
      EchoFromDistance(m, o_.echoFreqKHz, kPingDistance, echo_);
      echoPending_ = true;
      echoMm_ = m.distanceMm;
      return;
    }
    case kPingProfile: {
      PingProfileMsg m;
      if (!ReadPingProfile(p, n, m)) {
        ++st_.unreadable;
        return;
      }
      bool mismatch = false;
      if (echoPending_ && echo_.pingNumber == m.pingNumber) {
        // millimètres reçus comparés tels quels : en x87 (i686), une distance en double peut différer d'elle-même
        mismatch = echoMm_ != m.distanceMm || echo_.confidence != m.confidence;
        echoPending_ = false;  // remplacé par le profil
      } else {
        FlushEcho(out);
      }
      PingEcho e;
      EchoFromDistance(m, o_.echoFreqKHz, kPingProfile, e);
      e.samples = std::move(m.data);
      e.distanceMismatch = mismatch;
      EmitEcho(e, out);
      return;
    }
    case kOsPingParams:
      if (ReadOsPingParams(p, n, st_.params)) st_.hasParams = true;
      else ++st_.unreadable;
      return;
    case kOsMonoProfile: {
      OsMonoProfileMsg m;
      if (!ReadOsMonoProfile(p, n, o_.pwrBits, m)) {
        ++st_.unreadable;
        return;
      }
      int k = -1;
      if (o_.side == PingSideRule::kChannel) {
        k = m.channel == o_.portChannel ? 0 : 1;
      } else if (m.transducerHeadingDeg < 0) {
        k = 0;
      } else if (m.transducerHeadingDeg > 0) {
        k = 1;
      }
      if (k < 0) {
        ++st_.sideUnknown;
        return;
      }
      const int o = 1 - k;
      // ping suivant, ou même bord reçu deux fois : le ping en attente est rendu tel quel
      if ((sidePending_[o] && side_[o].pingNumber != m.pingNumber) || sidePending_[k])
        EmitSide(out);
      side_[k] = std::move(m);
      sidePending_[k] = true;
      if (sidePending_[0] && sidePending_[1]) EmitSide(out);
      return;
    }
    default:
      ++st_.unknown;  // gardé brut (dans le brut MCAP), non interprété
      return;
  }
}

void PingDecoder::Flush(const Sinks& out) {
  FlushEcho(out);
  EmitSide(out);
}

// ---- PingStream ---------------------------------------------------------------------------------------------------

void PingStream::Push(const uint8_t* data, size_t size, const PingDecoder::Sinks& out, const PingFramer::Sink& piece) {
  framer_.Push(data, size, [&](const PingFramer::Piece& pc) {
    if (piece) piece(pc);
    if (pc.frame) decoder_.Frame(*pc.frame, out);
  });
}

void PingStream::Flush(const PingDecoder::Sinks& out, const PingFramer::Sink& piece) {
  framer_.Flush([&](const PingFramer::Piece& pc) {
    if (piece) piece(pc);
    if (pc.frame) decoder_.Frame(*pc.frame, out);
  });
  decoder_.Flush(out);
}

void EchoBottom(const PingEcho& e, const BottomOptions& o, BottomPing& out) {
  out = BottomPing();
  if (!e.samples.empty()) {
    PingBottom(e.samples.data(), static_cast<int>(e.samples.size()), e.upperM, e.lowerM, e.distanceM, false, o, out);
  } else {
    out.status = std::isfinite(e.distanceM) && e.distanceM > 0 ? BottomStatus::kNoSamples : BottomStatus::kNoDepth;
  }
  out.chan = e.chan;
  out.fKHz = e.fKHz;
  out.deviceM = e.distanceM;
}

}  // namespace bathycore::sonar
