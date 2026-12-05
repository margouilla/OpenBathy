// OpenBathy - HydroBridge : lecture minimale des phrases NMEA 0183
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

#include "decode/Nmea0183.h"

#include "bathycore/util/Number.h"

#include <cmath>

namespace hb::decode {

namespace {

int Hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool Digits(std::string_view s) {
  if (s.empty()) return false;
  for (const char c : s)
    if (c < '0' || c > '9') return false;
  return true;
}

int Num(std::string_view s) {
  int v = 0;
  for (const char c : s) v = v * 10 + (c - '0');
  return v;
}

// Sans « \r\n » final
std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}


bool ValidDate(int y, int m, int d) {
  if (m < 1 || m > 12 || d < 1) return false;
  static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return d <= kDays[m - 1] + (m == 2 && leap ? 1 : 0);
}

// « hhmmss » ou « hhmmss.fff… » → ns depuis minuit
bool TimeOfDay(std::string_view f, int64_t& ns) {
  if (f.size() < 6 || !Digits(f.substr(0, 6))) return false;
  const int h = Num(f.substr(0, 2)), m = Num(f.substr(2, 2)), s = Num(f.substr(4, 2));
  if (h > 23 || m > 59 || s > 60) return false;  // 60 : seconde intercalaire
  int64_t frac = 0;
  if (f.size() > 6) {
    if (f[6] != '.') return false;
    const std::string_view fr = f.substr(7);
    if (!fr.empty() && !Digits(fr)) return false;
    int64_t scale = 100000000;
    for (const char c : fr) {
      if (scale == 0) break;  // au-delà de la ns : ignoré
      frac += (c - '0') * scale;
      scale /= 10;
    }
  }
  ns = ((static_cast<int64_t>(h) * 60 + m) * 60 + s) * 1000000000LL + frac;
  return true;
}

}  // namespace

bool NmeaChecksumOk(std::string_view data) {
  const std::string_view s = Trim(data);
  if (s.size() < 4 || (s[0] != '$' && s[0] != '!')) return false;
  const size_t star = s.rfind('*');
  if (star == std::string_view::npos || star < 1 || s.size() - star != 3) return false;
  const int hi = Hex(s[star + 1]), lo = Hex(s[star + 2]);
  if (hi < 0 || lo < 0) return false;
  unsigned x = 0;
  for (size_t i = 1; i < star; ++i) x ^= static_cast<unsigned char>(s[i]);
  return x == static_cast<unsigned>(hi * 16 + lo);
}

bool ParseNmea(std::string_view data, NmeaSentence& out) {
  out = NmeaSentence();
  std::string_view s = Trim(data);
  if (s.size() < 2 || (s[0] != '$' && s[0] != '!')) return false;
  const size_t star = s.rfind('*');
  std::string_view body = s.substr(1);
  if (star != std::string_view::npos && s.size() - star == 3) {
    out.hasChecksum = true;
    out.checksumOk = NmeaChecksumOk(s);
    body = s.substr(1, star - 1);
  }
  size_t comma = body.find(',');
  out.address = body.substr(0, comma);
  if (out.address.empty()) return false;
  while (comma != std::string_view::npos) {
    const size_t next = body.find(',', comma + 1);
    out.fields.push_back(body.substr(comma + 1, next == std::string_view::npos ? std::string_view::npos
                                                                               : next - comma - 1));
    comma = next;
  }
  return true;
}

bool NmeaGnssTime(std::string_view data, int64_t& utcNs, std::string* kind) {
  // tri rapide avant toute découpe : « $xxZDA, » ou « $xxRMC, »
  const std::string_view s = Trim(data);
  if (s.size() < 8 || s[0] != '$' || s[6] != ',') return false;
  const std::string_view type = s.substr(3, 3);
  if (type != "ZDA" && type != "RMC") return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  int64_t tod = 0;
  int64_t day = 0;
  if (type == "ZDA") {
    // ZDA,hhmmss.ss,jj,mm,aaaa,zh,zm
    if (n.fields.size() < 4 || !TimeOfDay(n.fields[0], tod)) return false;
    if (!Digits(n.fields[1]) || !Digits(n.fields[2]) || n.fields[3].size() != 4 || !Digits(n.fields[3])) return false;
    const int d = Num(n.fields[1]), m = Num(n.fields[2]), y = Num(n.fields[3]);
    if (!ValidDate(y, m, d)) return false;
    day = DaysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
  } else {
    // RMC,hhmmss.ss,A,lat,N,lon,E,sog,cog,jjmmaa,…
    if (n.fields.size() < 9 || n.fields[1] != "A" || !TimeOfDay(n.fields[0], tod)) return false;
    const std::string_view dt = n.fields[8];
    if (dt.size() != 6 || !Digits(dt)) return false;
    const int d = Num(dt.substr(0, 2)), m = Num(dt.substr(2, 2)), yy = Num(dt.substr(4, 2));
    const int y = yy < 80 ? 2000 + yy : 1900 + yy;
    if (!ValidDate(y, m, d)) return false;
    day = DaysFromCivil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
  }
  utcNs = day * 86400LL * 1000000000LL + tod;
  if (kind) kind->assign(n.address.data(), n.address.size());
  return true;
}

namespace {

bool Real(std::string_view f, double& v) {
  if (f.empty()) return false;
  return bathycore::util::ParseNumber(std::string(f), '.', v) && std::isfinite(v);
}

// « ddmm.mmmm » / « dddmm.mmmm » + hémisphère → degrés ; false si absent ou hors limites
bool Angle(std::string_view f, std::string_view hemi, int degDigits, double& out) {
  if (f.size() < static_cast<size_t>(degDigits + 2) || !Digits(f.substr(0, static_cast<size_t>(degDigits))))
    return false;
  double minutes = 0;
  if (!Real(f.substr(static_cast<size_t>(degDigits)), minutes) || minutes < 0 || minutes >= 60) return false;
  const double deg = Num(f.substr(0, static_cast<size_t>(degDigits))) + minutes / 60.0;
  if (hemi == "S" || hemi == "W")
    out = -deg;
  else if (hemi == "N" || hemi == "E")
    out = deg;
  else
    return false;
  return std::fabs(out) <= (degDigits == 2 ? 90.0 : 180.0);
}

// Mode RMC / GLL / VTG / GNS → code § 2 bis ; -1 inconnu
int ModeFix(std::string_view m) {
  if (m.size() != 1) return -1;
  switch (m[0]) {
    case 'N': return 0;
    case 'A': return 1;
    case 'D': return 2;
    case 'P': return 3;
    case 'R': return 4;
    case 'F': return 5;
    case 'E': return 6;
    case 'M': return 7;
    case 'S': return 8;
    default: return -1;
  }
}

// Tri rapide : « $ttXXX, » avec XXX = type
bool IsType(std::string_view s, std::string_view type) {
  return s.size() >= 8 && s[0] == '$' && s[6] == ',' && s.substr(3, 3) == type;
}

}  // namespace

bool NmeaDepth(std::string_view data, NmeaDepthReading& out) {
  const std::string_view s = Trim(data);
  const bool dpt = IsType(s, "DPT"), dbt = IsType(s, "DBT");
  if (!dpt && !dbt) return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  out = NmeaDepthReading();
  out.talker.assign(n.address.data(), 2);
  double d = 0;
  if (dpt) {
    out.kind = DepthSentence::Dpt;
    if (n.fields.empty() || !Real(n.fields[0], d)) return false;
    if (n.fields.size() > 1 && Real(n.fields[1], out.offset)) out.hasOffset = true;
  } else {
    out.kind = DepthSentence::Dbt;
    if (n.fields.size() >= 4 && n.fields[3] == "M" && Real(n.fields[2], d)) {
      // mètres
    } else if (n.fields.size() >= 2 && n.fields[1] == "f" && Real(n.fields[0], d)) {
      d *= 0.3048;
    } else {
      return false;
    }
  }
  if (d < 0) return false;
  out.belowTransducer = d;
  return true;
}

bool NmeaPosition(std::string_view data, NmeaPositionReading& out) {
  const std::string_view s = Trim(data);
  const bool rmc = IsType(s, "RMC"), gga = IsType(s, "GGA");
  if (!rmc && !gga) return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  out = NmeaPositionReading();
  out.talker.assign(n.address.data(), 2);
  out.gga = gga;
  int64_t tod = 0;
  if (rmc) {
    // RMC,hhmmss.ss,A,lat,N,lon,E,sog,cog,jjmmaa,var,E,mode[,état]
    if (n.fields.size() < 6 || !Angle(n.fields[2], n.fields[3], 2, out.lat) ||
        !Angle(n.fields[4], n.fields[5], 3, out.lon))
      return false;
    if (TimeOfDay(n.fields[0], tod)) out.todNs = tod;
    out.statusValid = n.fields[1] == "A";
    const int mode = n.fields.size() > 11 ? ModeFix(n.fields[11]) : -1;
    out.fix = mode >= 0 ? mode : (out.statusValid ? 1 : 0);  // récepteurs NMEA < 2.3 : sans mode
    double sog = 0;
    if (n.fields.size() > 6 && Real(n.fields[6], sog) && sog >= 0) out.sogMs = sog * 1852.0 / 3600.0;
    double cog = 0;
    if (n.fields.size() > 7 && Real(n.fields[7], cog) && cog >= 0 && cog <= 360) out.cogDeg = cog >= 360 ? 0 : cog;
  } else {
    // GGA,hhmmss.ss,lat,N,lon,E,qualité,sats,hdop,alt,M,…
    if (n.fields.size() < 6 || !Angle(n.fields[1], n.fields[2], 2, out.lat) ||
        !Angle(n.fields[3], n.fields[4], 3, out.lon))
      return false;
    if (TimeOfDay(n.fields[0], tod)) out.todNs = tod;
    if (n.fields.size() < 6 || n.fields[5].size() != 1 || !Digits(n.fields[5])) return false;
    out.fix = Num(n.fields[5]);
    if (out.fix > 8) return false;
    out.statusValid = out.fix > 0;
    if (n.fields.size() > 6 && Digits(n.fields[6])) out.satsUsed = Num(n.fields[6]);
    double h = 0;
    if (n.fields.size() > 7 && Real(n.fields[7], h) && h >= 0) out.hdop = h;
  }
  return true;
}

bool NmeaCourse(std::string_view data, double& cogDeg, double& sogMs) {
  const std::string_view s = Trim(data);
  if (!IsType(s, "VTG")) return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  // VTG,route vraie,T,route magnétique,M,nœuds,N,km/h,K[,mode]
  if (n.fields.size() > 8 && n.fields[8] == "N") return false;
  double cog = 0, sog = 0;
  if (n.fields.size() < 6 || !Real(n.fields[0], cog) || cog < 0 || cog > 360) return false;
  if (Real(n.fields[4], sog) && sog >= 0) {
    sogMs = sog * 1852.0 / 3600.0;
  } else if (n.fields.size() > 6 && Real(n.fields[6], sog) && sog >= 0) {
    sogMs = sog / 3.6;
  } else {
    return false;
  }
  cogDeg = cog >= 360 ? 0 : cog;
  return true;
}

bool NmeaWaterSpeed(std::string_view data, double& stwMs) {
  const std::string_view s = Trim(data);
  if (!IsType(s, "VHW")) return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  double v = 0;
  if (n.fields.size() > 4 && Real(n.fields[4], v) && v >= 0) {
    stwMs = v * 1852.0 / 3600.0;
    return true;
  }
  if (n.fields.size() > 6 && Real(n.fields[6], v) && v >= 0) {
    stwMs = v / 3.6;
    return true;
  }
  return false;
}

namespace {

bool HeadingField(std::string_view f, double& deg) {
  if (!Real(f, deg) || deg < 0 || deg > 360) return false;
  if (deg >= 360) deg = 0;
  return true;
}

// Ramène dans [0, 360)
double Wrap360(double d) {
  d = std::fmod(d, 360.0);
  if (d < 0) d += 360.0;
  return d >= 360.0 ? 0.0 : d;
}

}  // namespace

bool NmeaAttitude(std::string_view data, NmeaAttitudeReading& out) {
  const std::string_view s = Trim(data);
  const bool pashr = s.size() >= 7 && s.compare(0, 7, "$PASHR,") == 0;
  const bool hdt = IsType(s, "HDT"), ths = IsType(s, "THS"), hdg = IsType(s, "HDG"), xdr = IsType(s, "XDR");
  if (!pashr && !hdt && !ths && !hdg && !xdr) return false;
  NmeaSentence n;
  if (!ParseNmea(s, n) || !n.checksumOk || n.address.size() != 5) return false;
  out = NmeaAttitudeReading();
  out.address.assign(n.address.data(), n.address.size());
  const auto& f = n.fields;
  if (hdt || ths) {
    out.kind = hdt ? AttitudeSentence::Hdt : AttitudeSentence::Ths;
    if (f.size() < 2 || !HeadingField(f[0], out.headingDeg)) return false;
    if (hdt && f[1] != "T") return false;
    if (ths && f[1] != "A" && f[1] != "E") return false;  // M manuel, S simulateur, V non valable
    out.hasHeading = true;
    return true;
  }
  if (hdg) {
    // HDG,cap magnétique,déviation,E/W,déclinaison,E/W
    out.kind = AttitudeSentence::Hdg;
    double h = 0, dev = 0, var = 0;
    if (f.size() < 5 || !HeadingField(f[0], h)) return false;
    if (!Real(f[3], var) || (f[4] != "E" && f[4] != "W")) return false;  // sans déclinaison : cap vrai inconnu
    if (f[4] == "W") var = -var;
    if (Real(f[1], dev)) {
      if (f[2] == "W") dev = -dev;
      else if (f[2] != "E") return false;
    } else {
      dev = 0;
    }
    out.headingDeg = Wrap360(h + dev + var);
    out.hasHeading = true;
    return true;
  }
  if (xdr) {
    // groupes de 4 champs : type, valeur, unité, nom
    out.kind = AttitudeSentence::Xdr;
    for (size_t i = 0; i + 3 < f.size(); i += 4) {
      if (f[i] != "A" || f[i + 2] != "D") continue;
      double v = 0;
      if (!Real(f[i + 1], v)) continue;
      const std::string_view name = f[i + 3];
      if ((name == "PTCH" || name == "PITCH") && std::fabs(v) <= 90) {
        out.pitchDeg = v;
        out.hasPitch = true;
      } else if (name == "ROLL" && std::fabs(v) <= 180) {
        out.rollDeg = v;
        out.hasRoll = true;
      }
    }
    return out.hasRoll || out.hasPitch;
  }
  // $PASHR,hhmmss.ss[s],cap,T,±roulis,±tangage,±pilonnement,précisions…,qualité,statut
  out.kind = AttitudeSentence::Pashr;
  if (f.size() < 6) return false;
  int64_t tod = 0;
  if (TimeOfDay(f[0], tod)) out.todNs = tod;  // heure de la mesure (recette 0.4)
  if (f[2] == "T" && HeadingField(f[1], out.headingDeg)) out.hasHeading = true;
  if (Real(f[3], out.rollDeg) && std::fabs(out.rollDeg) <= 180) out.hasRoll = true;
  if (Real(f[4], out.pitchDeg) && std::fabs(out.pitchDeg) <= 90) out.hasPitch = true;
  if (Real(f[5], out.heaveSentenceM) && std::fabs(out.heaveSentenceM) <= 100) out.hasHeave = true;
  return out.hasHeading || out.hasRoll || out.hasPitch;
}

bool NmeaEmitter(std::string_view s, std::string& emitter, std::string& sentence) {
  if (s.size() < 4 || (s[0] != '$' && s[0] != '!')) return false;
  size_t end = 1;
  while (end < s.size() && end < 12 && ((s[end] >= 'A' && s[end] <= 'Z') || (s[end] >= '0' && s[end] <= '9'))) ++end;
  if (end < 4 || (end < s.size() && s[end] != ',' && s[end] != '*')) return false;
  const std::string_view a = s.substr(1, end - 1);
  if (a[0] == 'P') {
    emitter = sentence = std::string(a);
  } else {
    emitter = std::string(a.substr(0, 2));
    sentence = std::string(a.substr(2));
  }
  return true;
}

// Jours depuis 1970-01-01 (calendrier grégorien proleptique, H. Hinnant « days_from_civil »)
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

}  // namespace hb::decode
