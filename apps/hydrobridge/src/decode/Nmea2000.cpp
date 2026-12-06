// OpenBathy - HydroBridge : lecture des messages NMEA 2000 reçus par une passerelle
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

#include "decode/Nmea2000.h"

#include <algorithm>
#include <cmath>

namespace hb::decode {

namespace {

constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
constexpr uint8_t kDle = 0x10, kStx = 0x02, kEtx = 0x03;
constexpr uint8_t kNgtReceived = 0x93;  // « N2K message received » (NGT-1 vers le PC)

int Hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

// Nombre hexadécimal de 1 à 8 chiffres
bool HexNumber(std::string_view s, uint32_t& v) {
  if (s.empty() || s.size() > 8) return false;
  v = 0;
  for (char c : s) {
    const int h = Hex(c);
    if (h < 0) return false;
    v = (v << 4) | static_cast<uint32_t>(h);
  }
  return true;
}

std::string_view TrimEol(std::string_view s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

// Mots séparés par des espaces
std::vector<std::string_view> Words(std::string_view s) {
  std::vector<std::string_view> w;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && s[i] == ' ') ++i;
    const size_t b = i;
    while (i < s.size() && s[i] != ' ') ++i;
    if (i > b) w.push_back(s.substr(b, i - b));
  }
  return w;
}

// Heure « hh:mm:ss.sss » (YD RAW) ou « hhmmss.sss » (Actisense) : contrôle de forme seulement (l'heure de la
// passerelle n'est pas utilisée : temps = heure de réception)
bool ClockText(std::string_view s, bool colons) {
  const size_t n = colons ? 8 : 6;
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i) {
    const bool sep = colons && (i == 2 || i == 5);
    if (sep ? s[i] != ':' : (s[i] < '0' || s[i] > '9')) return false;
  }
  if (s.size() == n) return true;
  if (s[n] != '.' || s.size() == n + 1) return false;
  for (size_t i = n + 1; i < s.size(); ++i)
    if (s[i] < '0' || s[i] > '9') return false;
  return true;
}

// Champ de `bits` bits à partir du bit `off` (petit-boutien, comme NMEA 2000) ; false : hors des données
bool Bits(const std::vector<uint8_t>& d, int off, int bits, uint64_t& raw) {
  if (off < 0 || bits <= 0 || bits > 64 || static_cast<size_t>(off + bits) > d.size() * 8) return false;
  raw = 0;
  for (int i = 0; i < bits; ++i) {
    const int p = off + i;
    if ((d[static_cast<size_t>(p / 8)] >> (p % 8)) & 1) raw |= uint64_t(1) << i;
  }
  return true;
}

// Valeur numérique non signée ; false : absente (tous les bits à 1), erreur (valeur suivante) ou hors des données
bool Unsigned(const std::vector<uint8_t>& d, int off, int bits, double res, double& v) {
  uint64_t raw = 0;
  if (!Bits(d, off, bits, raw)) return false;
  const uint64_t max = bits == 64 ? ~uint64_t(0) : (uint64_t(1) << bits) - 1;
  if (raw == max || (bits >= 4 && raw == max - 1)) return false;
  v = double(raw) * res;
  return true;
}

// Valeur numérique signée (complément à deux) ; false : absente (plus grand positif), erreur (valeur précédente)
bool Signed(const std::vector<uint8_t>& d, int off, int bits, double res, double& v) {
  uint64_t raw = 0;
  if (!Bits(d, off, bits, raw)) return false;
  const uint64_t maxPos = (uint64_t(1) << (bits - 1)) - 1;
  if (raw == maxPos || raw == maxPos - 1) return false;
  int64_t s = 0;
  if (bits < 64 && (raw >> (bits - 1)) & 1) s = static_cast<int64_t>(raw | (~uint64_t(0) << bits));
  else s = static_cast<int64_t>(raw);
  v = double(s) * res;
  return true;
}

// Énumération (pas de valeur « erreur ») ; false : hors des données
bool Enum(const std::vector<uint8_t>& d, int off, int bits, int& v) {
  uint64_t raw = 0;
  if (!Bits(d, off, bits, raw)) return false;
  v = static_cast<int>(raw);
  return true;
}

// Date (jours depuis 1970) et heure (1e-4 s depuis minuit) → ns UTC
bool DayTime(const std::vector<uint8_t>& d, int dayOff, int timeOff, int64_t& utcNs) {
  double days = 0, secs = 0;
  if (!Unsigned(d, dayOff, 16, 1.0, days) || !Unsigned(d, timeOff, 32, 1.0, secs)) return false;
  if (secs >= 864000000.0 + 10000.0) return false;  // 1e-4 s : 86 400 s + une seconde intercalaire
  utcNs = static_cast<int64_t>(days) * 86400LL * 1000000000LL + static_cast<int64_t>(secs) * 100000LL;
  return true;
}

// Texte de longueur fixe : remplissage 0xFF, 0x00, « @ » et espaces de fin retirés
std::string FixedText(const std::vector<uint8_t>& d, size_t at, size_t n) {
  std::string s;
  for (size_t i = at; i < at + n && i < d.size(); ++i) {
    const uint8_t c = d[i];
    if (c == 0xFF || c == 0x00) break;
    s.push_back(c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?');
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '@')) s.pop_back();
  return s;
}

}  // namespace

const char* N2kEncoding(N2kFormat f) {
  switch (f) {
    case N2kFormat::YdRaw: return "n2k-ydraw";
    case N2kFormat::ActisenseAscii: return "n2k-actisense-ascii";
    case N2kFormat::Ngt1: return "n2k-actisense-ngt1";
    case N2kFormat::SocketCan: break;
  }
  return "n2k-socketcan";
}

bool N2kFormatOfEncoding(std::string_view e, N2kFormat& f) {
  if (e == "n2k-ydraw") f = N2kFormat::YdRaw;
  else if (e == "n2k-actisense-ascii") f = N2kFormat::ActisenseAscii;
  else if (e == "n2k-actisense-ngt1") f = N2kFormat::Ngt1;
  else if (e == "n2k-socketcan") f = N2kFormat::SocketCan;
  else return false;
  return true;
}

void WriteSocketCan(const CanFrame& f, std::string& out) {
  out.clear();
  for (int k = 3; k >= 0; --k) out.push_back(static_cast<char>((f.id >> (8 * k)) & 0xFF));
  const uint8_t n = f.size <= 8 ? f.size : 8;
  out.append(reinterpret_cast<const char*>(f.data), n);
}

bool ParseSocketCan(std::string_view unit, CanFrame& out) {
  if (unit.size() < kSocketCanHeader || unit.size() > kSocketCanHeader + 8) return false;
  uint32_t id = 0;
  for (size_t k = 0; k < kSocketCanHeader; ++k) id = (id << 8) | static_cast<uint8_t>(unit[k]);
  if (id > 0x1FFFFFFFu) return false;
  out.id = id;
  out.size = static_cast<uint8_t>(unit.size() - kSocketCanHeader);
  for (size_t k = 0; k < out.size; ++k) out.data[k] = static_cast<uint8_t>(unit[kSocketCanHeader + k]);
  return true;
}

void CanIdFields(uint32_t id, uint32_t& pgn, uint8_t& priority, uint8_t& source, uint8_t& destination) {
  priority = static_cast<uint8_t>((id >> 26) & 7);
  source = static_cast<uint8_t>(id & 0xFF);
  pgn = (id >> 8) & 0x3FFFF;
  const uint32_t pf = (pgn >> 8) & 0xFF;
  if (pf < 240) {  // PDU1 : octet bas = destination
    destination = static_cast<uint8_t>(pgn & 0xFF);
    pgn &= 0x3FF00;
  } else {
    destination = 255;
  }
}

bool ParseYdRaw(std::string_view line, CanFrame& out) {
  const auto w = Words(TrimEol(line));
  if (w.size() < 3 || w.size() > 11 || !ClockText(w[0], true)) return false;
  if (w[1] != "R" && w[1] != "T") return false;
  uint32_t id = 0;
  if (w[2].size() != 8 || !HexNumber(w[2], id) || id > 0x1FFFFFFF) return false;
  out = CanFrame();
  out.id = id;
  for (size_t i = 3; i < w.size(); ++i) {
    uint32_t b = 0;
    if (w[i].size() != 2 || !HexNumber(w[i], b)) return false;
    out.data[out.size++] = static_cast<uint8_t>(b);
  }
  return true;
}

bool ParseActisenseAscii(std::string_view line, N2kMessage& out) {
  const auto w = Words(TrimEol(line));
  if (w.size() < 3 || w.size() > 4 || w[0].size() < 2 || w[0][0] != 'A' || !ClockText(w[0].substr(1), false))
    return false;
  uint32_t head = 0, pgn = 0;
  if (w[1].size() != 5 || !HexNumber(w[1], head) || w[2].size() != 5 || !HexNumber(w[2], pgn) || pgn > 0x1FFFF)
    return false;
  const std::string_view hex = w.size() == 4 ? w[3] : std::string_view();
  if (hex.size() % 2 != 0 || hex.size() > 2 * 1785) return false;
  out = N2kMessage();
  out.source = static_cast<uint8_t>((head >> 12) & 0xFF);
  out.destination = static_cast<uint8_t>((head >> 4) & 0xFF);
  out.priority = static_cast<uint8_t>(head & 0xF);
  out.pgn = pgn;
  out.data.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int a = Hex(hex[i]), b = Hex(hex[i + 1]);
    if (a < 0 || b < 0) return false;
    out.data.push_back(static_cast<uint8_t>(a * 16 + b));
  }
  return true;
}

bool ParseNgt1(std::string_view frame, N2kMessage& out, bool* badChecksum) {
  if (badChecksum) *badChecksum = false;
  const size_t n = frame.size();
  if (n < 4 || uint8_t(frame[0]) != kDle || uint8_t(frame[1]) != kStx || uint8_t(frame[n - 2]) != kDle ||
      uint8_t(frame[n - 1]) != kEtx)
    return false;
  std::vector<uint8_t> b;
  b.reserve(n);
  for (size_t i = 2; i < n - 2; ++i) {
    const uint8_t c = static_cast<uint8_t>(frame[i]);
    if (c == kDle) {
      if (i + 1 >= n - 2 || uint8_t(frame[i + 1]) != kDle) return false;  // DLE seul dans la trame
      ++i;
    }
    b.push_back(c);
  }
  // 93 long prio PGN×3 dest source temps×4 n données somme
  if (b.size() < 14) return false;
  unsigned sum = 0;
  for (uint8_t c : b) sum += c;
  if ((sum & 0xFF) != 0) {
    if (badChecksum) *badChecksum = true;
    return false;
  }
  if (b[0] != kNgtReceived || size_t(b[1]) + 3 != b.size()) return false;
  const size_t len = b[12];
  if (13 + len + 1 != b.size()) return false;
  out = N2kMessage();
  out.priority = b[2];
  out.pgn = uint32_t(b[3]) | uint32_t(b[4]) << 8 | uint32_t(b[5]) << 16;
  out.destination = b[6];
  out.source = b[7];
  out.data.assign(b.begin() + 13, b.begin() + 13 + static_cast<std::ptrdiff_t>(len));
  return out.pgn <= 0x1FFFF;
}

bool IsFastPacketPgn(uint32_t pgn) {
  if (pgn >= 130816 && pgn <= 131071) return true;  // propriétaires, fast-packet
  static const uint32_t kList[] = {
      126208, 126464, 126720, 126983, 126984, 126985, 126986, 126987, 126988, 126996, 126998, 127233, 127237,
      127489, 127490, 127491, 127494, 127495, 127496, 127497, 127498, 127503, 127504, 127506,
      127507, 127509, 127510, 127511, 127512, 127513, 127514, 128275, 128520, 128538, 129029, 129038, 129039,
      129040, 129041, 129044, 129045, 129284, 129285, 129301, 129302, 129538, 129540, 129541, 129542, 129545,
      129547, 129549, 129551, 129556, 129792, 129793, 129794, 129795, 129796, 129797, 129798, 129799, 129800,
      129801, 129802, 129803, 129804, 129805, 129806, 129807, 129808, 129809, 129810, 130052, 130053, 130054,
      130060, 130061, 130064, 130065, 130066, 130067, 130068, 130069, 130070, 130071, 130072, 130073, 130074,
      130320, 130321, 130322, 130323, 130324, 130330, 130561, 130562, 130563, 130564, 130565, 130566, 130567,
      130569, 130570, 130571, 130572, 130573, 130574, 130577, 130578, 130579, 130580, 130581, 130583, 130584,
      130585, 130586};
  return std::binary_search(std::begin(kList), std::end(kList), pgn);
}

void N2kStream::frame(const CanFrame& f, std::vector<N2kMessage>& out) {
  N2kMessage m;
  CanIdFields(f.id, m.pgn, m.priority, m.source, m.destination);
  if (!IsFastPacketPgn(m.pgn)) {
    m.data.assign(f.data, f.data + f.size);
    ++messages_;
    out.push_back(std::move(m));
    return;
  }
  if (f.size < 2) return;
  const auto key = std::make_pair(m.source, m.pgn);
  const uint8_t seq = f.data[0] >> 5, idx = f.data[0] & 0x1F;
  auto it = partial_.find(key);
  if (idx == 0) {
    if (it != partial_.end()) {  // message précédent jamais fini
      ++incomplete_;
      partial_.erase(it);
    }
    Partial p;
    p.seq = seq;
    p.size = f.data[1];
    p.msg = m;
    p.msg.data.assign(f.data + 2, f.data + f.size);
    if (p.msg.data.size() >= p.size) {  // message court tenu dans la première trame
      p.msg.data.resize(p.size);
      ++messages_;
      out.push_back(std::move(p.msg));
      return;
    }
    partial_.emplace(key, std::move(p));
    return;
  }
  if (it == partial_.end()) {  // première trame perdue (comptée une fois, à la deuxième) ; ou message déjà écarté
    if (idx == 1) ++incomplete_;
    return;
  }
  Partial& p = it->second;
  if (p.seq != seq || p.next != idx) {  // trame perdue ou désordre : message écarté
    ++incomplete_;
    partial_.erase(it);
    return;
  }
  ++p.next;
  p.msg.data.insert(p.msg.data.end(), f.data + 1, f.data + f.size);
  if (p.msg.data.size() >= p.size) {
    p.msg.data.resize(p.size);
    ++messages_;
    out.push_back(std::move(p.msg));
    partial_.erase(it);
  }
}

bool N2kStream::push(std::string_view unit, std::vector<N2kMessage>& out) {
  ++units_;
  // ligne sans fin de ligne : coupée (fin de datagramme, transport fermé) ; une trame CAN peut avoir moins de 8
  // octets, une ligne YD RAW coupée serait donc lisible et fausse
  const bool line = f_ != N2kFormat::Ngt1 && f_ != N2kFormat::SocketCan;
  if (line && (unit.empty() || unit.back() != '\n')) {
    ++unreadable_;
    return false;
  }
  switch (f_) {
    case N2kFormat::YdRaw: {
      CanFrame f;
      if (!ParseYdRaw(unit, f)) break;
      frame(f, out);
      return true;
    }
    case N2kFormat::ActisenseAscii: {
      N2kMessage m;
      if (!ParseActisenseAscii(unit, m)) break;
      ++messages_;
      out.push_back(std::move(m));
      return true;
    }
    case N2kFormat::Ngt1: {
      N2kMessage m;
      if (!ParseNgt1(unit, m)) break;
      ++messages_;
      out.push_back(std::move(m));
      return true;
    }
    case N2kFormat::SocketCan: {
      CanFrame f;
      if (!ParseSocketCan(unit, f)) break;
      frame(f, out);
      return true;
    }
  }
  ++unreadable_;
  return false;
}

// ---------------------------------------------------------------- PGN

bool N2kGnssTime(const N2kMessage& m, int64_t& utcNs) {
  if (m.pgn == 126992) {
    int src = 0;
    if (!Enum(m.data, 8, 4, src) || src > 1) return false;  // GPS, GLONASS
    return DayTime(m.data, 16, 32, utcNs);
  }
  if (m.pgn == 129029) return DayTime(m.data, 8, 24, utcNs);
  return false;
}

bool N2kGnss(const N2kMessage& m, N2kGnssPosition& out) {
  if (m.pgn != 129029 || m.data.size() < 43) return false;
  out = N2kGnssPosition();
  double lat = 0, lon = 0;
  out.hasPosition = Signed(m.data, 56, 64, 1e-16, lat) && Signed(m.data, 120, 64, 1e-16, lon) &&
                    std::fabs(lat) <= 90 && std::fabs(lon) <= 180;
  if (out.hasPosition) {
    out.lat = lat;
    out.lon = lon;
  }
  int method = 0;
  Enum(m.data, 252, 4, method);
  out.method = method <= 8 ? method : 0;  // 9–15 : réservé, non disponible
  double v = 0;
  if (Unsigned(m.data, 264, 8, 1.0, v)) out.satellites = static_cast<int>(v);
  if (Signed(m.data, 272, 16, 0.01, v) && v >= 0) out.hdop = v;
  return true;
}

bool N2kRapidPosition(const N2kMessage& m, double& lat, double& lon) {
  if (m.pgn != 129025) return false;
  return Signed(m.data, 0, 32, 1e-7, lat) && Signed(m.data, 32, 32, 1e-7, lon) && std::fabs(lat) <= 90 &&
         std::fabs(lon) <= 180;
}

bool N2kCogSog(const N2kMessage& m, double& cogDeg, double& sogMs) {
  if (m.pgn != 129026) return false;
  int ref = 0;
  double cog = 0;
  if (!Enum(m.data, 8, 2, ref) || ref != 0) return false;  // vraie seulement
  if (!Unsigned(m.data, 16, 16, 1e-4, cog) || !Unsigned(m.data, 32, 16, 0.01, sogMs)) return false;
  cogDeg = std::fmod(cog * kRadToDeg, 360.0);
  return true;
}

bool N2kDepth(const N2kMessage& m, double& below, bool& hasOffset, double& offset) {
  if (m.pgn != 128267 || !Unsigned(m.data, 8, 32, 0.01, below)) return false;
  hasOffset = Signed(m.data, 40, 16, 0.001, offset);
  return std::isfinite(below);
}

bool N2kHeading(const N2kMessage& m, double& trueDeg) {
  if (m.pgn != 127250) return false;
  double h = 0, dev = 0, var = 0;
  int ref = 0;
  if (!Unsigned(m.data, 8, 16, 1e-4, h) || !Enum(m.data, 56, 2, ref)) return false;
  h *= kRadToDeg;
  if (ref == 1) {  // magnétique : déviation facultative, déclinaison obligatoire
    if (!Signed(m.data, 40, 16, 1e-4, var)) return false;
    if (Signed(m.data, 24, 16, 1e-4, dev)) h += dev * kRadToDeg;
    h += var * kRadToDeg;
  } else if (ref != 0) {
    return false;
  }
  h = std::fmod(h, 360.0);
  if (h < 0) h += 360.0;
  trueDeg = h >= 360.0 ? 0.0 : h;
  return true;
}

bool N2kAttitude(const N2kMessage& m, bool& hasRoll, double& rollDeg, bool& hasPitch, double& pitchDeg) {
  if (m.pgn != 127257) return false;
  hasPitch = Signed(m.data, 24, 16, 1e-4, pitchDeg);
  hasRoll = Signed(m.data, 40, 16, 1e-4, rollDeg);
  if (hasPitch) pitchDeg *= kRadToDeg;
  if (hasRoll) rollDeg *= kRadToDeg;
  return hasRoll || hasPitch;
}

bool N2kHeave(const N2kMessage& m, double& heaveUpM) {
  return m.pgn == 127252 && Signed(m.data, 8, 16, 0.01, heaveUpM);
}

bool N2kWaterSpeed(const N2kMessage& m, double& stwMs) {
  return m.pgn == 128259 && Unsigned(m.data, 8, 16, 0.01, stwMs);
}

bool N2kProductInfo(const N2kMessage& m, N2kProduct& out) {
  if (m.pgn != 126996 || m.data.size() < 36) return false;
  out = N2kProduct();
  out.model = FixedText(m.data, 4, 32);
  out.software = FixedText(m.data, 36, 32);
  out.modelVersion = FixedText(m.data, 68, 32);
  out.serial = FixedText(m.data, 100, 32);
  return true;
}

bool N2kProductSimulated(const N2kProduct& p) {
  return p.software.compare(0, 8, "HydroSim") == 0 || p.modelVersion == "SIMULATED";
}

bool N2kAddressClaim(const N2kMessage& m, uint64_t& name) {
  return m.pgn == 60928 && Bits(m.data, 0, 64, name);
}

}  // namespace hb::decode
