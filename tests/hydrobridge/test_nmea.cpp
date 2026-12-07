// OpenBathy - HydroBridge : essais des connexions NMEA 0183 directes (T04)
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

// Essais de la consigne T04 :
//  1. découpage (NmeaFramer) : coupures entre lectures, « \n » seul, déchets, phrase interrompue ou trop longue ;
//  2. décodage (ZDA, RMC) : heures, statut V, somme fausse, dates impossibles, année sur deux chiffres ;
//  3. HydroSim rejoué : la capture tests/hydrobridge/data/hydrosim_nmea0183.tsv (données SIMULÉES, faite par
//     tools/make_nmea_capture.py) est rejouée en accéléré vers trois connexions :
//       gnss-udp   (sortie gnss0183, UDP, port tiré par le système),
//       sonde-tcp  (sortie sonde0183, TCP : l'essai est le serveur ; il coupe la connexion à t = 170 s),
//       gnss-serie (sortie gnss0183, paire pty sous Linux / macOS ; sous Windows paire com0com donnée par
//                   HB_TEST_COM=COMa,COMb, l'essai écrit sur COMa ; sinon sautée et signalée) ;
//     contrôles : phrases relues octet pour octet et dans l'ordre, sequence sans trou, repères GNSS (nombre,
//     gnss_utc_ns exacts, cohérence mono_ns / log_time), perte / retour (silence pendant la coupure de la sortie
//     sonde0183 de 60 à 100 s, connexion fermée à 170 s), compteurs, marque « simulé » ;
//  4. pannes : port UDP occupé, port TCP sans serveur, port série absent, réglages refusés ;
//  5. outil `mcap` (doctor, info) s'il est présent (--mcap, variable HB_MCAP_TOOL), sinon sauté et signalé.
// Usage : test_nmea --capture <capture.tsv> [--dir <dossier temporaire>] [--mcap <outil mcap>]
//   HB_TEST_LIGHT=1 : rejeu 4 fois plus vite que le temps simulé (au lieu de 8) : plus tolérant sous qemu.
// Les fichiers temporaires sont effacés à la fin si tout a réussi, gardés sinon.

#include "decode/Nmea0183.h"
#include "io/Acquisition.h"
#include "io/Message.h"
#include "io/NmeaFramer.h"
#include "io/RawReader.h"
#include "io/Transport.h"

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"

#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <mutex>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using bathycore::util::Json;
using namespace hb::io;
using hb::decode::NmeaGnssTime;
using hb::decode::AttitudeSentence;
using hb::decode::NmeaAttitude;
using hb::decode::NmeaAttitudeReading;
using hb::decode::NmeaCourse;
using hb::decode::NmeaPosition;
using hb::decode::NmeaPositionReading;

namespace {

std::string U8(const fs::path& p) { return p.u8string(); }

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Entier d'un champ JSON lu dans le texte (Json de libs/util lit les nombres en double : les ns UTC ≈ 1,8e18
// perdraient leur précision)
int64_t JsonInt(const std::string& text, const std::string& key) {
  const std::string k = "\"" + key + "\":";
  const size_t p = text.find(k);
  if (p == std::string::npos) return INT64_MIN;
  return std::strtoll(text.c_str() + p + k.size(), nullptr, 10);
}

// ================================================================ 1. découpage
int TestFramer() {
  std::vector<std::string> got;
  const NmeaFramer::Sink out = [&](const char* d, size_t n) { got.emplace_back(d, n); };
  NmeaFramer f;
  const std::string a = "$GPZDA,100000.22,26,11,2026,00,00*65\r\n";
  // coupée en trois lectures, déchets avant, « \n » seul ensuite
  f.push("\r\n\x01xx", 5, out);
  f.push(a.data(), 10, out);
  f.push(a.data() + 10, a.size() - 10, out);
  const std::string ais = "!AIVDM,1,1,,A,15M67FC000G?ufbE`FepT@3n00Sa,0*5C\n";
  f.push(ais.data(), ais.size(), out);
  CHECK(got.size() == 2 && got[0] == a && got[1] == ais);
  CHECK(f.discardedBytes() == 5 && f.cutSentences() == 0);
  // phrase interrompue par la suivante : gardée telle quelle, comptée
  got.clear();
  const std::string b = "$SDDPT,15.5$SDDPT,15.59,0.60,200*77\r\n";
  f.push(b.data(), b.size(), out);
  CHECK(got.size() == 2 && got[0] == "$SDDPT,15.5" && got[1] == "$SDDPT,15.59,0.60,200*77\r\n");
  CHECK(f.cutSentences() == 1);
  // phrase trop longue : coupée à kMaxSentence, la suite écartée jusqu'au « $ » suivant
  got.clear();
  std::string longer = "$PXXX," + std::string(2000, 'A') + "\r\n$GPZDA,1*00\r\n";
  f.push(longer.data(), longer.size(), out);
  CHECK(got.size() == 2 && got[0].size() == NmeaFramer::kMaxSentence && got[1] == "$GPZDA,1*00\r\n");
  CHECK(f.cutSentences() == 2 && f.discardedBytes() == 5 + (2006 + 2 - NmeaFramer::kMaxSentence));
  // fin de datagramme ou de transport : la phrase en cours est rendue
  got.clear();
  f.push("$IIMTW,14.0,C", 13, out);
  CHECK(got.empty());
  f.flush(out);
  CHECK(got.size() == 1 && got[0] == "$IIMTW,14.0,C" && f.cutSentences() == 3);
  f.flush(out);
  CHECK(got.size() == 1);
  std::printf("découpage : OK\n");
  return 0;
}

// ================================================================ 2. décodage
// Cap et attitude (T08) : HDT, THS, HDG, XDR, $PASHR (exemples des documentations NovAtel et SBG, spécification
// HydroSim v0.9.2 § 6), VTG et route fond de RMC
int TestAttitudeDecode() {
  auto frame = [](const std::string& body) {
    unsigned x = 0;
    for (const char c : body) x ^= static_cast<unsigned char>(c);
    char b[8];
    std::snprintf(b, sizeof b, "*%02X\r\n", x);
    return "$" + body + b;
  };
  auto approx = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
  NmeaAttitudeReading r;
  CHECK(NmeaAttitude(frame("GPHDT,123.45,T"), r) && r.kind == AttitudeSentence::Hdt && r.hasHeading &&
        approx(r.headingDeg, 123.45) && !r.hasRoll && r.address == "GPHDT");
  CHECK(NmeaAttitude(frame("GPHDT,360.00,T"), r) && approx(r.headingDeg, 0));
  CHECK(!NmeaAttitude(frame("GPHDT,123.45,M"), r));
  CHECK(!NmeaAttitude(frame("GPHDT,,T"), r));
  CHECK(!NmeaAttitude("$GPHDT,123.45,T*00\r\n", r));  // somme fausse
  CHECK(NmeaAttitude(frame("GPTHS,10.5,A"), r) && r.kind == AttitudeSentence::Ths && approx(r.headingDeg, 10.5));
  CHECK(NmeaAttitude(frame("GPTHS,10.5,E"), r));
  CHECK(!NmeaAttitude(frame("GPTHS,10.5,V"), r));  // non valable
  CHECK(!NmeaAttitude(frame("GPTHS,10.5,S"), r));  // simulateur
  // HDG : magnétique + déviation + déclinaison (E positif)
  CHECK(NmeaAttitude(frame("HCHDG,350.0,1.0,E,12.0,E"), r) && r.kind == AttitudeSentence::Hdg &&
        approx(r.headingDeg, 3.0));
  CHECK(NmeaAttitude(frame("HCHDG,10.0,,,3.5,W"), r) && approx(r.headingDeg, 6.5));
  CHECK(!NmeaAttitude(frame("HCHDG,10.0,,,,"), r));  // sans déclinaison : cap vrai inconnu
  // XDR : groupes type, valeur, unité, nom (format de HydroSim, noms PTCH / PITCH / ROLL)
  CHECK(NmeaAttitude(frame("YXXDR,A,1.5,D,PTCH,A,-3.0,D,ROLL"), r) && r.kind == AttitudeSentence::Xdr &&
        r.hasPitch && r.hasRoll && approx(r.pitchDeg, 1.5) && approx(r.rollDeg, -3.0) && !r.hasHeading);
  CHECK(NmeaAttitude(frame("IIXDR,A,2.0,D,PITCH"), r) && r.hasPitch && !r.hasRoll && approx(r.pitchDeg, 2.0));
  CHECK(!NmeaAttitude(frame("IIXDR,C,12.5,C,TEMP,P,1.013,B,BARO"), r));  // ni roulis ni tangage
  CHECK(!NmeaAttitude(frame("IIXDR,A,2.0,R,PTCH"), r));                  // unité autre que le degré
  // $PASHR NovAtel OEM7 (exemple de la documentation)
  CHECK(NmeaAttitude("$PASHR,163029.000,158.09,T,-0.30,+0.31,+0.01,0.029,0.029,0.059,1,1*3B\r\n", r) &&
        r.kind == AttitudeSentence::Pashr && r.address == "PASHR" && r.hasHeading && approx(r.headingDeg, 158.09) &&
        r.hasRoll && approx(r.rollDeg, -0.30) && r.hasPitch && approx(r.pitchDeg, 0.31) && r.hasHeave &&
        approx(r.heaveSentenceM, 0.01));
  // SBG (sbgECom 5.8) : PASHR et sortie WASSP, sommes de la documentation ; pilonnement rendu tel qu'écrit
  CHECK(NmeaAttitude("$PASHR,123816.80,312.95,T,-000.83,-000.42,-000.01,0.234,0.224,0.298,1,0*09\r\n", r) &&
        approx(r.headingDeg, 312.95) && approx(r.rollDeg, -0.83) && approx(r.pitchDeg, -0.42) && approx(r.heaveSentenceM, -0.01));
  CHECK(NmeaAttitude("$PASHR,002258.15,320.99,T,+032.46,-008.15,-012.239,0.454,0.095,1.070,1,0*39\r\n", r) &&
        approx(r.rollDeg, 32.46) && approx(r.pitchDeg, -8.15) && approx(r.heaveSentenceM, -12.239));
  CHECK(NmeaAttitude(frame("PASHR,101112.340,10.00,T,+5.00,+3.00,,0.05,0.05,0.2,2,1"), r) && !r.hasHeave &&
        r.hasRoll);                                                                 // centrale sans pilonnement
  CHECK(NmeaAttitude(frame("PASHR,101112.340,,,+5.00,+3.00,+0.10,,,,,"), r) && !r.hasHeading && r.hasHeave);
  CHECK(!NmeaAttitude(frame("PASHR,101112.340,,,,,"), r));
  CHECK(!NmeaAttitude(frame("PASHR,101112.340,10.00,T"), r));  // trop court
  CHECK(!NmeaAttitude(frame("SDDPT,12.3,0.5"), r));
  // VTG et route fond de RMC
  double cog = 0, sog = 0;
  CHECK(NmeaCourse(frame("GPVTG,90.1,T,91.3,M,6.0,N,11.1,K,A"), cog, sog) && approx(cog, 90.1) &&
        approx(sog, 6.0 * 1852.0 / 3600.0));
  CHECK(NmeaCourse(frame("GPVTG,90.1,T,,M,,N,36.0,K"), cog, sog) && approx(sog, 10.0));
  CHECK(!NmeaCourse(frame("GPVTG,90.1,T,91.3,M,6.0,N,11.1,K,N"), cog, sog));  // mode N : non valable
  CHECK(!NmeaCourse(frame("GPVTG,,T,,M,0.0,N,0.0,K,A"), cog, sog));
  NmeaPositionReading p;
  CHECK(NmeaPosition("$GPRMC,100000.22,A,4822.80716,N,00429.53773,W,6.01,90.09,261126,1.2,W,R*1D\r\n", p) &&
        approx(p.cogDeg, 90.09) && approx(p.sogMs, 6.01 * 1852.0 / 3600.0));
  return 0;
}

int TestDecode() {
  int64_t t = 0;
  std::string kind;
  // valeurs croisées avec tools/make_nmea_capture.py (lecture Python indépendante)
  CHECK(NmeaGnssTime("$GPZDA,100000.22,26,11,2026,00,00*65\r\n", t, &kind) && t == 1795687200220000000LL &&
        kind == "GPZDA");
  CHECK(NmeaGnssTime("$GPRMC,100000.22,A,4822.80716,N,00429.53773,W,6.01,90.09,261126,1.2,W,R*1D\r\n", t, &kind) &&
        t == 1795687200220000000LL && kind == "GPRMC");
  // autre origine, secondes entières ; 1980 et 2079 (année sur deux chiffres) ; fractions jusqu'à la ns
  {
    auto frame = [](const std::string& body) {
      unsigned x = 0;
      for (const char c : body) x ^= static_cast<unsigned char>(c);
      char b[8];
      std::snprintf(b, sizeof b, "*%02X\r\n", x);
      return "$" + body + b;
    };
    CHECK(NmeaGnssTime(frame("GNZDA,235959,31,12,1999,,"), t) && t == 946684799LL * 1000000000LL);
    CHECK(NmeaGnssTime(frame("GPRMC,000000.5,A,,,,,,,010180,,"), t) && t == 315532800LL * 1000000000LL + 500000000);
    CHECK(NmeaGnssTime(frame("GPRMC,000000,A,,,,,,,311279,,"), t) && t == 3471206400LL * 1000000000LL);
    CHECK(NmeaGnssTime(frame("IIRMC,120000.123456789,A,,,,,,,290224,,"), t) &&
          t == 1709208000LL * 1000000000LL + 123456789);                                  // 29 février 2024
    CHECK(!NmeaGnssTime(frame("GPRMC,100000.22,V,,,,,,,261126,,"), t));                  // statut V
    CHECK(!NmeaGnssTime(frame("GPRMC,100000.22,A,,,,,,,290223,,"), t));                  // 29 février 2023
    CHECK(!NmeaGnssTime(frame("GPZDA,250000,26,11,2026,,"), t));                         // 25 h
    CHECK(!NmeaGnssTime(frame("GPZDA,100000,26,11,26,,"), t));                           // année sur 2 chiffres
    CHECK(!NmeaGnssTime(frame("GPZDA,,26,11,2026,,"), t));                               // heure vide
    CHECK(!NmeaGnssTime(frame("GPGGA,100000.22,4822.8,N,00429.5,W,4,15,0.7,2.9,M,51,M,,"), t));
    CHECK(!NmeaGnssTime("$GPZDA,100000.22,26,11,2026,00,00\r\n", t));                    // somme absente
    CHECK(!NmeaGnssTime("$GPZDA,100000.22,26,11,2026,00,00*64\r\n", t));                 // somme fausse
  }
  hb::decode::NmeaSentence s;
  CHECK(hb::decode::ParseNmea("$SDDBT,51.2,f,15.59,M,8.5,F*35\r\n", s) && s.address == "SDDBT" &&
        s.fields.size() == 6 && s.fields[2] == "15.59" && s.hasChecksum && s.checksumOk);
  CHECK(hb::decode::ParseNmea("$PHBSIM,1,,x", s) && s.address == "PHBSIM" && s.fields.size() == 3 &&
        s.fields[1].empty() && !s.hasChecksum && !s.checksumOk);
  CHECK(!hb::decode::ParseNmea("GPZDA,1", s) && !hb::decode::ParseNmea("$,1", s));
  std::printf("décodage ZDA / RMC : OK\n");
  return 0;
}

// ================================================================ capture HydroSim
struct Line {
  double t = 0;
  std::string output;
  bool sumOk = false;
  int64_t gnss = -1;
  std::string bytes;
};

bool Unescape(const std::string& s, std::string& out) {
  out.clear();
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\') {
      out.push_back(s[i]);
      continue;
    }
    if (++i >= s.size()) return false;
    switch (s[i]) {
      case 'r': out.push_back('\r'); break;
      case 'n': out.push_back('\n'); break;
      case 't': out.push_back('\t'); break;
      case '\\': out.push_back('\\'); break;
      case 'x':
        if (i + 2 >= s.size()) return false;
        out.push_back(static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
        i += 2;
        break;
      default: return false;
    }
  }
  return true;
}

bool LoadCapture(const std::string& path, std::vector<Line>& lines) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  while (std::getline(f, row)) {
    if (row.empty() || row[0] == '#') continue;
    std::vector<std::string> c;
    size_t p = 0;
    for (int k = 0; k < 4; ++k) {
      const size_t q = row.find('\t', p);
      if (q == std::string::npos) return false;
      c.push_back(row.substr(p, q - p));
      p = q + 1;
    }
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    l.sumOk = c[2] == "1";
    l.gnss = c[3] == "-" ? -1 : std::strtoll(c[3].c_str(), nullptr, 10);
    if (!Unescape(row.substr(p), l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

// ================================================================ côté émetteur (rôle de l'instrument)
#if defined(_WIN32)
using Sock = SOCKET;
constexpr Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
constexpr Sock kNoSock = -1;
void CloseSock(Sock s) { ::close(s); }
#endif

void NetInit() {
#if defined(_WIN32)
  static bool done = false;
  if (!done) {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    done = true;
  }
#endif
}

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

int LocalPort(Sock s) {
  sockaddr_in a{};
  socklen_t len = sizeof a;
  getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
  return ntohs(a.sin_port);
}

// Socket liée sur 127.0.0.1:port (0 : tiré par le système)
Sock Bound(int type, int port) {
  NetInit();
  Sock s = socket(AF_INET, type, 0);
  if (s == kNoSock) return s;
  const sockaddr_in a = Loopback(port);
  if (bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
    CloseSock(s);
    return kNoSock;
  }
  return s;
}

bool SendAll(Sock s, const std::string& d) {
  size_t o = 0;
  while (o < d.size()) {
    const auto n = send(s, d.data() + o, static_cast<int>(d.size() - o), 0);
    if (n <= 0) return false;
    o += static_cast<size_t>(n);
  }
  return true;
}

// Accepte une connexion en au plus `ms`
Sock AcceptWithin(Sock l, int ms) {
#if defined(_WIN32)
  fd_set set;
  FD_ZERO(&set);
  FD_SET(l, &set);
  timeval tv{ms / 1000, (ms % 1000) * 1000};
  if (select(0, &set, nullptr, nullptr, &tv) <= 0) return kNoSock;
#else
  pollfd p{l, POLLIN, 0};
  if (poll(&p, 1, ms) <= 0) return kNoSock;
#endif
  return accept(l, nullptr, nullptr);
}

// Côté instrument d'une liaison série : pty (Linux / macOS) ou com0com (Windows)
class SerialPeer {
 public:
  ~SerialPeer() { close(); }
  // `device` reçoit le port à donner à HydroBridge ; false si l'essai doit être sauté (`why`)
  bool open(std::string& device, std::string& why) {
#if defined(_WIN32)
    const char* e = std::getenv("HB_TEST_COM");
    const std::string v = e ? e : "";
    const size_t comma = v.find(',');
    if (comma == std::string::npos) {
      why = "HB_TEST_COM absent (paire com0com, ex. HB_TEST_COM=COM21,COM22)";
      return false;
    }
    const std::string mine = "\\\\.\\" + v.substr(0, comma);
    device = v.substr(comma + 1);
    h_ = CreateFileA(mine.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h_ == INVALID_HANDLE_VALUE) {
      why = "ouverture impossible de " + v.substr(0, comma);
      return false;
    }
    DCB dcb{};
    dcb.DCBlength = sizeof dcb;
    GetCommState(h_, &dcb);
    dcb.BaudRate = 115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    SetCommState(h_, &dcb);
    return true;
#else
    fd_ = posix_openpt(O_RDWR | O_NOCTTY);
    if (fd_ < 0 || grantpt(fd_) != 0 || unlockpt(fd_) != 0) {
      why = "pty indisponible";
      return false;
    }
    const char* n = ptsname(fd_);
    if (!n) {
      why = "pty sans nom";
      return false;
    }
    device = n;
    return true;
#endif
  }
  bool write(const std::string& d) {
#if defined(_WIN32)
    DWORD n = 0;
    return WriteFile(h_, d.data(), static_cast<DWORD>(d.size()), &n, nullptr) && n == d.size();
#else
    size_t o = 0;
    while (o < d.size()) {
      const ssize_t n = ::write(fd_, d.data() + o, d.size() - o);
      if (n <= 0) return false;
      o += static_cast<size_t>(n);
    }
    return true;
#endif
  }
  void close() {
#if defined(_WIN32)
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    h_ = INVALID_HANDLE_VALUE;
#else
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
#endif
  }

 private:
#if defined(_WIN32)
  HANDLE h_ = INVALID_HANDLE_VALUE;
#else
  int fd_ = -1;
#endif
};

// ================================================================ relecture du brut
struct Readback {
  std::map<std::string, std::vector<std::string>> data;      // par canal, ordre du fichier
  std::map<std::string, std::vector<uint32_t>> seq;
  std::map<std::string, std::vector<uint64_t>> logTime;
  std::vector<std::string> clocks;                             // textes des repères
  std::vector<Json> events;
  std::map<std::string, std::map<std::string, std::string>> meta;
  bool simulated = false;
  std::vector<std::string> files;
};

int ReadSession(const fs::path& dir, const std::string& sid, Readback& rb) {
  rb.files = RawSessionReader::FindFiles(U8(dir), sid);
  RawSessionReader r;
  CHECK(r.open(rb.files));
  rb.simulated = r.file(0).simulated();
  for (const auto& c : r.file(0).channels()) rb.meta[c.topic] = c.metadata;
  std::string err;
  bool ok = true;
  CHECK(r.forEach(
      [&](const RawMessage& m) {
        const std::string& topic = m.channel->topic;
        if (topic == "/hb/clock") {
          rb.clocks.push_back(m.text());
        } else if (topic == "/hb/events") {
          Json j;
          if (!Json::Parse(m.text(), j, err)) ok = false;
          rb.events.push_back(j);
        } else {
          rb.data[topic].push_back(m.text());
          rb.seq[topic].push_back(m.sequence);
          rb.logTime[topic].push_back(m.logTime);
        }
        return true;
      },
      RawOrder::File));
  CHECK(ok);
  return 0;
}

// Événements source_lost / source_back d'une connexion, dans l'ordre : « lost:<motif> », « back »
std::vector<std::string> SourceEvents(const Readback& rb, const std::string& conn) {
  std::vector<std::string> v;
  for (const Json& e : rb.events) {
    if (e["connection"].str() != conn) continue;
    if (e["type"].str() == "source_lost") v.push_back("lost:" + e["reason"].str());
    if (e["type"].str() == "source_back") v.push_back("back");
  }
  return v;
}

std::string Join(const std::vector<std::string>& v) {
  std::string s;
  for (const auto& x : v) s += (s.empty() ? "" : ", ") + x;
  return s;
}

const ConnectionStatus* Find(const std::vector<ConnectionStatus>& v, const std::string& name) {
  for (const auto& s : v)
    if (s.name == name) return &s;
  return nullptr;
}

RawSessionOptions Session(const fs::path& dir) {
  RawSessionOptions o;
  o.dir = U8(dir);
  o.hbVersion = "0.0.0-essai";
  o.simulated = true;
  o.hydrosimSession = "t04ref00";
  o.registryJson = R"({"schema":"hydrosim-set/1","name":"OpenBathy T04 NMEA 0183 direct"})";
  return o;
}

std::vector<std::string> g_toolFiles;  // fichiers complets à passer à `mcap doctor`

// ================================================================ 3. HydroSim rejoué
int TestReplay(const fs::path& base, const std::vector<Line>& capture, double speed) {
  const fs::path dir = base / "rejeu";
  fs::create_directories(dir);
  const int64_t simNs = static_cast<int64_t>(1e9 / speed);  // 1 s simulée en ns réelles
  // délai de silence : 12 s simulées (la coupure de sonde0183 dure 40 s, celle du TCP 10 s ; le GNSS émet chaque
  // seconde)
  const int64_t silence = 12 * simNs;
  const double tcpCut0 = 170.0, tcpCut1 = 180.0;  // connexion TCP coupée par le serveur, silence ensuite

  // serveur TCP (rôle de la passerelle), port UDP libre
  Sock listener = Bound(SOCK_STREAM, 0);
  CHECK(listener != kNoSock && listen(listener, 4) == 0);
  const int tcpPort = LocalPort(listener);
  SerialPeer serial;
  std::string serialDevice, why;
  const bool withSerial = serial.open(serialDevice, why);
  if (!withSerial) std::printf("liaison série SAUTÉE : %s\n", why.c_str());

  std::vector<ConnectionConfig> cfg;
  ConnectionConfig u;
  u.name = "gnss-udp";
  u.kind = ConnectionKind::Udp;
  u.address = "127.0.0.1";
  u.port = 0;
  u.silenceNs = silence;
  u.retryNs = 500000000;
  cfg.push_back(u);
  ConnectionConfig t = u;
  t.name = "sonde-tcp";
  t.kind = ConnectionKind::Tcp;
  t.port = tcpPort;
  cfg.push_back(t);
  if (withSerial) {
    ConnectionConfig s = u;
    s.name = "gnss-serie";
    s.kind = ConnectionKind::Serial;
    s.device = serialDevice;
    s.baud = 115200;
    s.address.clear();
    cfg.push_back(s);
  }

  Acquisition acq;
  CHECK(acq.start(Session(dir), cfg));
  const std::string sid = acq.recorder().sessionId();

  // attend que les transports soient ouverts (port UDP connu, pty ouvert par HydroBridge)
  int udpPort = 0;
  Sock tcp = AcceptWithin(listener, 5000);
  CHECK(tcp != kNoSock);
  for (int i = 0; i < 100 && udpPort == 0; ++i) {
    const auto st = acq.status();
    udpPort = Find(st, "gnss-udp")->localPort;
    if (!udpPort) SleepMs(20);
  }
  CHECK(udpPort > 0);
  for (int i = 0; withSerial && i < 100 && !Find(acq.status(), "gnss-serie")->open; ++i) SleepMs(20);
  CHECK(!withSerial || Find(acq.status(), "gnss-serie")->open);  // port ouvert et réglé par HydroBridge
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in udpTo = Loopback(udpPort);

  // rejeu : un fil par cible, au rythme du temps simulé
  // entrées créées avant les fils : chaque fil n'écrit ensuite que dans son vecteur (deux operator[] concurrents sur
  // la même std::map perdaient une entrée : vu en CI macOS, « 0 phrases émises »)
  std::map<std::string, std::vector<std::string>> sent;
  for (const char* t : {"/raw/gnss-udp", "/raw/sonde-tcp", "/raw/gnss-serie"}) sent[t];
  std::atomic<int> sendErrors{0};
  const int64_t t0 = MonoNs() + 200000000;
  const auto pace = [&](double ts) {
    const int64_t at = t0 + static_cast<int64_t>(ts * static_cast<double>(simNs));
    const int64_t wait = at - MonoNs();
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
  };
  std::vector<std::thread> th;
  th.emplace_back([&] {
    auto& v = sent.at("/raw/gnss-udp");
    for (const Line& l : capture) {
      if (l.output != "gnss0183") continue;
      pace(l.t);
      // un datagramme par écriture de HydroSim (une phrase)
      if (sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&udpTo),
                 sizeof udpTo) != static_cast<int>(l.bytes.size()))
        ++sendErrors;
      v.push_back(l.bytes);
    }
  });
  th.emplace_back([&] {
    auto& v = sent.at("/raw/sonde-tcp");
    bool cut = false;
    for (const Line& l : capture) {
      if (l.output != "sonde0183") continue;
      pace(l.t);
      if (l.t >= tcpCut0 && !cut) {  // le serveur ferme la connexion ; HydroBridge se reconnecte
        CloseSock(tcp);
        tcp = kNoSock;
        cut = true;
      }
      if (l.t < tcpCut1 && cut) continue;  // rien n'est émis pendant la coupure
      if (tcp == kNoSock) {
        tcp = AcceptWithin(listener, 5000);
        if (tcp == kNoSock) {
          ++sendErrors;
          return;
        }
      }
      if (!SendAll(tcp, l.bytes)) ++sendErrors;
      v.push_back(l.bytes);
    }
  });
  if (withSerial)
    th.emplace_back([&] {
      auto& v = sent.at("/raw/gnss-serie");
      for (const Line& l : capture) {
        if (l.output != "gnss0183") continue;
        pace(l.t);
        if (!serial.write(l.bytes)) ++sendErrors;
        v.push_back(l.bytes);
      }
    });
  for (auto& x : th) x.join();
  SleepMs(500);  // dernières phrases lues et écrites
  CHECK(acq.recorder().note("fin du rejeu HydroSim"));
  std::vector<RawFileInfo> files;
  CHECK(acq.stop(&files));
  const std::vector<ConnectionStatus> st = acq.status();
  if (tcp != kNoSock) CloseSock(tcp);
  CloseSock(listener);
  CloseSock(udp);
  serial.close();
  CHECK(sendErrors == 0);

  // ---- relecture
  Readback rb;
  if (ReadSession(dir, sid, rb)) return 1;
  for (const auto& f : rb.files) g_toolFiles.push_back(f);
  CHECK(rb.simulated);
  const char* conns[3] = {"gnss-udp", "sonde-tcp", "gnss-serie"};
  int64_t offset = INT64_MIN;  // log_time ≈ mono_ns + offset (repère système)
  for (const auto& c : rb.clocks)
    if (c.find("system_utc_ns") != std::string::npos) {
      offset = JsonInt(c, "system_utc_ns") - JsonInt(c, "mono_ns");
      break;
    }
  CHECK(offset != INT64_MIN);
  for (int k = 0; k < (withSerial ? 3 : 2); ++k) {
    const std::string name = conns[k];
    const std::string topic = "/raw/" + name;
    const auto& exp = sent[topic];
    const auto& got = rb.data[topic];
    std::printf("%-11s : %zu phrases émises, %zu relues\n", name.c_str(), exp.size(), got.size());
    CHECK(got == exp);  // octet pour octet, dans l'ordre
    for (size_t i = 0; i < got.size(); ++i) CHECK(rb.seq[topic][i] == i + 1);
    CHECK(rb.meta[topic]["simulated"] == "true" && rb.meta[topic]["via"] == "direct");
    // repères GNSS attendus (gnss_utc_ns lus par make_nmea_capture.py) et compteurs
    std::vector<int64_t> expMarks;
    std::vector<size_t> expIdx;  // n° du message qui porte le repère
    size_t bad = 0;
    {
      size_t i = 0;
      for (const Line& l : capture) {
        if (l.output != (k == 1 ? "sonde0183" : "gnss0183")) continue;
        if (k == 1 && l.t >= tcpCut0 && l.t < tcpCut1) continue;
        if (l.gnss >= 0) {
          expMarks.push_back(l.gnss);
          expIdx.push_back(i);
        }
        if (!l.sumOk) ++bad;
        ++i;
      }
    }
    std::vector<int64_t> marks;
    size_t m = 0;
    for (const auto& c : rb.clocks) {
      if (c.find("\"source\":\"" + name + "\"") == std::string::npos) continue;
      marks.push_back(JsonInt(c, "gnss_utc_ns"));
      CHECK(m < expIdx.size());
      // le repère porte l'heure monotone du message dont il est tiré
      const int64_t lt = static_cast<int64_t>(rb.logTime[topic][expIdx[m]]);
      const int64_t d = JsonInt(c, "mono_ns") + offset - lt;
      CHECK(d > -50000000 && d < 50000000);
      const std::string& msg = got[expIdx[m]];
      CHECK(c.find("\"sentence\":\"" + msg.substr(1, 5) + "\"") != std::string::npos);
      ++m;
    }
    CHECK(marks == expMarks);
    const ConnectionStatus* s = Find(st, name);
    CHECK(s && s->sentences == exp.size() && s->badChecksum == bad && s->gnssMarks == expMarks.size());
    CHECK(s->discardedBytes == 0 && s->cutSentences == 0 && !s->recordError);
    std::printf("%-11s : %zu repères GNSS, %zu sommes fausses, événements [%s]\n", name.c_str(), marks.size(), bad,
                Join(SourceEvents(rb, name)).c_str());
  }
  // GNSS : aucune perte ; sondeur : silence pendant la coupure de la sortie, puis connexion fermée par le serveur
  CHECK(SourceEvents(rb, "gnss-udp").empty());
  if (withSerial) CHECK(SourceEvents(rb, "gnss-serie").empty());
  const std::vector<std::string> expTcp = {"lost:silence", "back", "lost:connexion fermée", "back"};
  CHECK(SourceEvents(rb, "sonde-tcp") == expTcp);
  CHECK(Find(st, "sonde-tcp")->losses == 2);
  std::printf("rejeu HydroSim (x%.0f) : OK\n", speed);
  return 0;
}

// ================================================================ 4. pannes et réglages
int TestFailures(const fs::path& base) {
  const fs::path dir = base / "pannes";
  fs::create_directories(dir);
  // port UDP déjà pris, port TCP sans serveur, port série absent
  Sock busy = Bound(SOCK_DGRAM, 0);
  CHECK(busy != kNoSock);
  Sock freeTcp = Bound(SOCK_STREAM, 0);
  CHECK(freeTcp != kNoSock);
  const int closedPort = LocalPort(freeTcp);
  CloseSock(freeTcp);  // personne n'écoute plus ce port

  std::vector<ConnectionConfig> cfg(3);
  cfg[0].name = "udp-pris";
  cfg[0].kind = ConnectionKind::Udp;
  cfg[0].address = "127.0.0.1";
  cfg[0].port = LocalPort(busy);
  cfg[1].name = "tcp-refus";
  cfg[1].kind = ConnectionKind::Tcp;
  cfg[1].address = "127.0.0.1";
  cfg[1].port = closedPort;
  cfg[2].name = "serie-absente";
  cfg[2].kind = ConnectionKind::Serial;
#if defined(_WIN32)
  cfg[2].device = "COM250";
#else
  cfg[2].device = "/dev/hb-port-absent";
#endif
  for (auto& c : cfg) c.retryNs = 300000000;

  // réglages refusés avant toute ouverture
  {
    Acquisition bad;
    auto b = cfg;
    b[2].baud = 4801;
    CHECK(!bad.start(Session(dir), b) && bad.error().find("débit") != std::string::npos);
    b = cfg;
    b[1].address.clear();
    CHECK(!bad.start(Session(dir), b) && bad.error().find("hôte") != std::string::npos);
    b = cfg;
    b[1].name = "udp-pris";
    CHECK(!bad.start(Session(dir), b) && bad.error().find("en double") != std::string::npos);
    b = cfg;
    b[0].name = "nom invalide";  // refusé par l'enregistreur (après ouverture de la session)
    CHECK(!bad.start(Session(dir), b) && bad.error().find("invalide") != std::string::npos);
    CHECK(!bad.running());
  }
  Acquisition acq;
  {
    RawSessionOptions o = Session(dir);
    CHECK(acq.start(o, cfg));
  }
  const std::string sid = acq.recorder().sessionId();
  std::vector<ConnectionStatus> st;
  for (int i = 0; i < 100; ++i) {  // Windows : refus d'une connexion locale ≈ 1 à 2 s
    st = acq.status();
    bool all = true;
    for (const auto& s : st) all = all && s.state == SourceState::Lost;
    if (all) break;
    SleepMs(50);
  }
  SleepMs(1000);  // plusieurs nouveaux essais : un seul événement par perte
  CHECK(acq.stop());
  st = acq.status();
  CloseSock(busy);
  Readback rb;
  if (ReadSession(dir, sid, rb)) return 1;
  for (const auto& f : rb.files) g_toolFiles.push_back(f);
  for (const auto& s : st)
    std::printf("%-13s : %s (%s)\n", s.name.c_str(), s.reason.c_str(), Render(s.detail).c_str());
  CHECK(SourceEvents(rb, "udp-pris") == std::vector<std::string>{"lost:port occupé"});
  CHECK(SourceEvents(rb, "serie-absente") == std::vector<std::string>{"lost:port absent"});
  const auto tcpEv = SourceEvents(rb, "tcp-refus");
  // Windows met ≈ 2 s à refuser une connexion locale : le délai de 3 s doit le laisser voir (motif et détail)
  CHECK(tcpEv == std::vector<std::string>{"lost:connexion refusée"});
  for (const auto& s : st)
    if (s.name == "tcp-refus") CHECK(Render(s.detail) == reason::kNoListener);
  CHECK(rb.meta["/raw/udp-pris"]["transport"] == "UDP:127.0.0.1:" + std::to_string(cfg[0].port));
  CHECK(rb.meta["/raw/serie-absente"]["transport"] == cfg[2].device + " 4800 8N1");
  for (const auto& s : st) CHECK(s.losses == 1 && s.sentences == 0);
  std::printf("pannes et réglages : OK\n");
  return 0;
}

// ================================================================ 5. outil mcap
// Ordre de livraison (échec intermittent de la CI macOS, rejeu ≠ direct) : plusieurs connexions inondées en même
// temps ; la recette (sink) doit recevoir les messages dans l'ordre de leurs heures du brut, comme le rejeu qui relit
// le brut dans cet ordre. Avant la correction, l'heure était prise dans RawRecorder::write et le message livré
// après, hors verrou : une autre connexion pouvait livrer entre les deux un message plus récent.
int TestDeliveryOrder(const fs::path& dir) {
  constexpr int kConns = 4, kEach = 3000;
  std::vector<ConnectionConfig> cfg;
  for (int i = 0; i < kConns; ++i) {
    ConnectionConfig u;
    u.name = "u" + std::to_string(i);
    u.kind = ConnectionKind::Udp;
    u.address = "127.0.0.1";
    u.port = 0;
    cfg.push_back(u);
  }
  fs::create_directories(dir / "ordre");
  std::mutex sm;
  std::vector<std::pair<int, int64_t>> got;  // (connexion, heure du brut) dans l'ordre de livraison
  got.reserve(kConns * kEach);
  Acquisition acq;
  CHECK(acq.start(Session(dir / "ordre"), cfg, [&](int conn, int64_t mono, std::string_view) {
    std::lock_guard<std::mutex> lk(sm);
    got.emplace_back(conn, mono);
  }));
  std::vector<int> ports(kConns, 0);
  for (int k = 0; k < 200; ++k) {
    const auto st = acq.status();
    bool all = true;
    for (int i = 0; i < kConns; ++i) {
      ports[static_cast<size_t>(i)] = Find(st, cfg[static_cast<size_t>(i)].name)->localPort;
      all = all && ports[static_cast<size_t>(i)] > 0;
    }
    if (all) break;
    SleepMs(10);
  }
  for (int p : ports) CHECK(p > 0);
  std::vector<std::thread> th;
  for (int i = 0; i < kConns; ++i)
    th.emplace_back([&, i] {
      Sock u = socket(AF_INET, SOCK_DGRAM, 0);
      const sockaddr_in to = Loopback(ports[static_cast<size_t>(i)]);
      const std::string msg = "$GPZDA,100000.00,26,11,2026,00,00*65\r\n";
      for (int k = 0; k < kEach; ++k) {
        sendto(u, msg.data(), static_cast<int>(msg.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
        if (k % 20 == 19) std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
      CloseSock(u);
    });
  for (auto& t : th) t.join();
  SleepMs(500);
  CHECK(acq.stop());
  size_t backwards = 0;
  for (size_t k = 1; k < got.size(); ++k)
    if (got[k].second < got[k - 1].second) ++backwards;
  std::printf("ordre de livraison : %zu messages de %d connexions, %zu livrés avant un plus ancien\n", got.size(),
              kConns, backwards);
  // datagrammes perdus par le noyau quand sa file de réception déborde (vu sous Linux) : sans effet sur l'ordre
  CHECK(got.size() > static_cast<size_t>(kConns * kEach / 10) && backwards == 0);
  return 0;
}

int RunTool(const std::string& tool, const std::string& verb, const std::string& file) {
#if defined(_WIN32)
  const std::string cmd = "\"\"" + tool + "\" " + verb + " \"" + file + "\"\"";
  const int n = MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, nullptr, 0);
  std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, cmd.c_str(), -1, &w[0], n);
  std::fflush(stdout);
  return _wsystem(w.c_str());
#else
  const std::string c = "\"" + tool + "\" " + verb + " \"" + file + "\"";
  std::fflush(stdout);
  return std::system(c.c_str());
#endif
}

int TestTool(const std::string& tool) {
  if (tool.empty()) {
    std::printf("outil mcap absent (--mcap ou HB_MCAP_TOOL) : essai « mcap doctor » SAUTÉ\n");
    return 0;
  }
  for (const auto& f : g_toolFiles) {
    std::printf("== mcap doctor %s\n", f.c_str());
    CHECK(RunTool(tool, "doctor", f) == 0);
    CHECK(RunTool(tool, "info", f) == 0);
  }
  std::printf("outil mcap : doctor et info sans erreur sur %zu fichiers\n", g_toolFiles.size());
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "hb_test_nmea";
  std::string capturePath;
  const char* e = std::getenv("HB_MCAP_TOOL");
  std::string tool = e ? e : "";
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = fs::u8path(args[++i]);
    else if (args[i] == "--capture" && i + 1 < args.size()) capturePath = args[++i];
    else if (args[i] == "--mcap" && i + 1 < args.size()) tool = args[++i];
    else {
      std::printf("usage : test_nmea --capture <capture.tsv> [--dir <dossier>] [--mcap <outil mcap>]\n");
      return 2;
    }
  }
  if (!tool.empty() && !fs::exists(fs::u8path(tool))) {
    std::printf("outil mcap introuvable : %s\n", tool.c_str());
    return 1;
  }
  std::vector<Line> capture;
  if (capturePath.empty() || !LoadCapture(capturePath, capture)) {
    std::printf("capture HydroSim illisible : %s\n", capturePath.c_str());
    return 1;
  }
  std::printf("capture HydroSim (données simulées) : %zu phrases\n", capture.size());
  const char* light = std::getenv("HB_TEST_LIGHT");
  const bool isLight = light && *light && std::strcmp(light, "0") != 0;

  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  std::printf("dossier temporaire : %s\n", U8(dir).c_str());

  int fail = TestFramer();
  if (!fail) fail = TestDecode();
  if (!fail) fail = TestAttitudeDecode();
  if (!fail) fail = TestReplay(dir, capture, isLight ? 4.0 : 8.0);
  if (!fail) fail = TestFailures(dir);
  if (!fail) fail = TestDeliveryOrder(dir);
  if (!fail) fail = TestTool(tool);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais NMEA 0183 réussis\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &u[0], n, nullptr, nullptr);
    a.push_back(u);
  }
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
