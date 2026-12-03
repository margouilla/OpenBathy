// OpenBathy - HydroBridge : essais de NMEA 2000 par passerelle (consigne T09)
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

// Essais de la consigne T09 (données SIMULÉES de HydroSim, jamais DATAtest) :
//  1. lecture : identifiants CAN, lignes YD RAW et Actisense ASCII, trames NGT-1 (octets doublés, somme), champs des
//     PGN de la recette sur des valeurs faites à la main (canboat : résolutions, signes, valeur absente, erreur) ;
//  2. valeurs décodées de la capture tests/hydrobridge/data/hydrosim_n2k_t09.tsv comparées une à une au calcul
//     indépendant (hydrosim_n2k_decode_t09.tsv, tools/n2k_expected.py) ;
//  3. les trois passerelles de la capture (yd, ascii, ngt1) : mêmes messages ;
//  4. défauts : trame perdue au milieu d'un fast-packet, somme NGT-1 fausse, ligne coupée (dans un flux, en fin de
//     datagramme) ;
//  5. découpage (N2kFramer) : lectures de toutes tailles, octets parasites, trame interrompue ;
//  6. connexions : 20 s de la capture envoyées en UDP (YD RAW) et en TCP (Actisense ASCII, NGT-1 ; l'essai est la
//     passerelle) → brut relu octet pour octet (encodage du canal), repères d'horloge (PGN 126992 / 129029),
//     compteurs et appareils vus (adresse, modèle du PGN 126996).
// Usage : test_n2k --capture <hydrosim_n2k_t09.tsv> --decode <hydrosim_n2k_decode_t09.tsv> [--dir <dossier>]

#include "decode/Nmea2000.h"
#include "io/Acquisition.h"
#include "io/N2kFramer.h"
#include "io/RawReader.h"

#include "bathycore/util/FileOpen.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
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
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using namespace hb::decode;
using namespace hb::io;

namespace {

struct Line {
  double t = 0;
  std::string output, bytes;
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

std::vector<std::string> Split(const std::string& row, size_t max = 64) {
  std::vector<std::string> c;
  size_t p = 0;
  while (c.size() + 1 < max) {
    const size_t q = row.find('\t', p);
    if (q == std::string::npos) break;
    c.push_back(row.substr(p, q - p));
    p = q + 1;
  }
  c.push_back(row.substr(p));
  return c;
}

bool LoadCapture(const std::string& path, std::vector<Line>& lines) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  while (std::getline(f, row)) {
    if (row.empty() || row[0] == '#') continue;
    const auto c = Split(row, 5);
    if (c.size() < 5) return false;
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

N2kFormat FormatOf(const std::string& gateway) {
  return gateway == "yd" ? N2kFormat::YdRaw : gateway == "ascii" ? N2kFormat::ActisenseAscii : N2kFormat::Ngt1;
}

// Unités de transport d'une sortie de la capture (découpées par N2kFramer, une écriture de HydroSim = un datagramme)
struct Unit {
  double t = 0;
  std::string bytes;
};
std::vector<Unit> Units(const std::vector<Line>& cap, const std::string& gateway, double tMax = 1e9) {
  std::vector<Unit> u;
  N2kFramer fr(gateway == "ngt1");
  for (const Line& l : cap) {
    if (l.output != gateway || l.t >= tMax) continue;
    const auto sink = [&](const char* d, size_t n) { u.push_back({l.t, std::string(d, n)}); };
    fr.push(l.bytes.data(), l.bytes.size(), sink);
    fr.flush(sink);
  }
  return u;
}

struct Decoded {
  std::vector<std::pair<double, N2kMessage>> msgs;
  uint64_t unreadable = 0, incomplete = 0;
};
Decoded DecodeUnits(const std::vector<Unit>& units, N2kFormat f) {
  Decoded d;
  N2kStream s(f);
  std::vector<N2kMessage> out;
  for (const Unit& u : units) {
    out.clear();
    s.push(u.bytes, out);
    for (auto& m : out) d.msgs.emplace_back(u.t, std::move(m));
  }
  d.unreadable = s.unreadable();
  d.incomplete = s.incomplete();
  return d;
}

bool SameMessage(const N2kMessage& a, const N2kMessage& b) {
  return a.pgn == b.pgn && a.priority == b.priority && a.source == b.source && a.destination == b.destination &&
         a.data == b.data;
}

size_t CountPgn(const Decoded& d, uint32_t pgn) {
  size_t n = 0;
  for (const auto& m : d.msgs) n += m.second.pgn == pgn;
  return n;
}

// Trame NGT-1 « N2K message received » (octets 0x10 doublés, somme nulle)
std::string Ngt1Frame(uint32_t pgn, uint8_t prio, uint8_t src, uint8_t dst, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> b = {0x93, static_cast<uint8_t>(11 + data.size()), prio, static_cast<uint8_t>(pgn & 0xFF),
                            static_cast<uint8_t>((pgn >> 8) & 0xFF), static_cast<uint8_t>(pgn >> 16), dst, src,
                            1, 2, 3, 4, static_cast<uint8_t>(data.size())};
  b.insert(b.end(), data.begin(), data.end());
  unsigned sum = 0;
  for (uint8_t c : b) sum += c;
  b.push_back(static_cast<uint8_t>((256 - (sum & 0xFF)) & 0xFF));
  std::string f = "\x10\x02";
  for (uint8_t c : b) {
    f.push_back(static_cast<char>(c));
    if (c == 0x10) f.push_back(0x10);
  }
  f += "\x10\x03";
  return f;
}

N2kMessage Msg(uint32_t pgn, std::vector<uint8_t> data) {
  N2kMessage m;
  m.pgn = pgn;
  m.data = std::move(data);
  return m;
}

void Put(std::vector<uint8_t>& d, size_t at, int64_t v, int bytes) {
  for (int i = 0; i < bytes; ++i) d[at + static_cast<size_t>(i)] = static_cast<uint8_t>((static_cast<uint64_t>(v) >> (8 * i)) & 0xFF);
}

// ================================================================ 1. lecture
int TestParse() {
  uint32_t pgn = 0;
  uint8_t prio = 0, src = 0, dst = 0;
  CanIdFields(0x09F80123, pgn, prio, src, dst);
  CHECK(pgn == 129025 && prio == 2 && src == 0x23 && dst == 255);
  CanIdFields(0x18EEFF0A, pgn, prio, src, dst);  // PDU1 : 60928 vers 255
  CHECK(pgn == 60928 && prio == 6 && src == 10 && dst == 255);
  CanIdFields(0x18EA2301, pgn, prio, src, dst);  // PDU1 : 59904 (demande) vers 0x23
  CHECK(pgn == 59904 && dst == 0x23 && src == 1);
  CanIdFields(0x19F0140A, pgn, prio, src, dst);
  CHECK(pgn == 126996 && prio == 6);

  CanFrame cf;
  CHECK(ParseYdRaw("10:00:00.015 R 09F8010A 6B 38 D6 1C 56 87 52 FD\r\n", cf) && cf.id == 0x09F8010A && cf.size == 8 &&
        cf.data[0] == 0x6B && cf.data[7] == 0xFD);
  CHECK(ParseYdRaw("17:33:21.107 T 0DF80503 00 2B 2D 9E\n", cf) && cf.size == 4);  // trame courte, émise
  CHECK(!ParseYdRaw("10:00:00.015 X 09F8010A 6B\r\n", cf));
  CHECK(!ParseYdRaw("10:00:00.015 R 109F8010A 6B\r\n", cf));
  CHECK(!ParseYdRaw("10:00:00.015 R 09F8010A 6B 3\r\n", cf));
  CHECK(!ParseYdRaw("10:0:00.015 R 09F8010A 6B\r\n", cf));
  CHECK(!ParseYdRaw("10:00:00.015 R 09F8010A 01 02 03 04 05 06 07 08 09\r\n", cf));

  N2kMessage m;
  CHECK(ParseActisenseAscii("A100000.015 0AFF2 1F801 6B38D61C568752FD\r\n", m) && m.pgn == 129025 && m.source == 10 &&
        m.destination == 255 && m.priority == 2 && m.data.size() == 8 && m.data[2] == 0xD6);
  CHECK(!ParseActisenseAscii("A100000.015 0AFF2 1F801 6B38D61C568752F\r\n", m));  // chiffres impairs
  CHECK(!ParseActisenseAscii("B100000.015 0AFF2 1F801 6B\r\n", m));
  CHECK(!ParseActisenseAscii("A100000.015 0AFF 1F801 6B\r\n", m));

  // NGT-1 : octet 0x10 doublé dans les données, somme
  const std::vector<uint8_t> data = {0x10, 0x20, 0x10, 0x10, 0xFF, 0x00, 0x7F, 0x80};
  const std::string fr = Ngt1Frame(127250, 2, 0x10, 255, data);
  bool bad = true;
  CHECK(ParseNgt1(fr, m, &bad) && !bad && m.pgn == 127250 && m.source == 0x10 && m.priority == 2 && m.data == data);
  std::string broken = fr;
  broken[broken.find('\x20')] = '\x7A';  // donnée 0x20 changée : somme fausse
  CHECK(!ParseNgt1(broken, m, &bad) && bad);
  CHECK(!ParseNgt1(fr.substr(0, fr.size() - 1), m, &bad) && !bad);
  std::string lone = fr;  // DLE seul au milieu
  lone.insert(5, 1, '\x10');
  CHECK(!ParseNgt1(lone, m));

  CHECK(IsFastPacketPgn(129029) && IsFastPacketPgn(126996) && IsFastPacketPgn(130820) && !IsFastPacketPgn(129025) &&
        !IsFastPacketPgn(127250) && !IsFastPacketPgn(128267));
  std::printf("lecture : identifiants CAN, YD RAW, Actisense ASCII, NGT-1 : OK\n");

  // ---- champs (valeurs faites à la main selon canboat)
  double a = 0, b = 0;
  std::vector<uint8_t> d(8, 0xFF);
  Put(d, 0, 483801200, 4);
  Put(d, 4, -44923100, 4);
  CHECK(N2kRapidPosition(Msg(129025, d), a, b) && std::fabs(a - 48.38012) < 1e-12 && std::fabs(b + 4.49231) < 1e-12);
  Put(d, 0, 0x7FFFFFFF, 4);  // latitude absente
  CHECK(!N2kRapidPosition(Msg(129025, d), a, b));

  d.assign(8, 0xFF);  // 127250 vrai : 1,5708 rad ; déviation, déclinaison absentes
  d[0] = 7;
  Put(d, 1, 15708, 2);
  Put(d, 3, 0x7FFF, 2);  // déviation absente (0xFFFF serait −1 : une valeur)
  Put(d, 5, 0x7FFF, 2);  // déclinaison absente
  d[7] = 0xFC;  // référence 0 (bits 56–57), réservé à 1
  CHECK(N2kHeading(Msg(127250, d), a) && std::fabs(a - 1.5708 * 180 / 3.14159265358979323846) < 1e-9);
  d[7] = 0xFD;  // magnétique sans déclinaison : refusé
  CHECK(!N2kHeading(Msg(127250, d), a));
  Put(d, 5, -209, 2);  // déclinaison −0,0209 rad
  CHECK(N2kHeading(Msg(127250, d), a) && std::fabs(a - (1.5708 - 0.0209) * 180 / 3.14159265358979323846) < 1e-9);
  Put(d, 3, 52, 2);  // déviation +0,0052 rad
  CHECK(N2kHeading(Msg(127250, d), a) &&
        std::fabs(a - (1.5708 - 0.0209 + 0.0052) * 180 / 3.14159265358979323846) < 1e-9);
  Put(d, 1, 0xFFFF, 2);
  CHECK(!N2kHeading(Msg(127250, d), a));
  Put(d, 1, 0xFFFE, 2);  // erreur
  CHECK(!N2kHeading(Msg(127250, d), a));

  d.assign(8, 0xFF);  // 127257 : lacet absent, tangage +0,0262 rad, roulis −0,0524 rad
  Put(d, 3, 262, 2);
  Put(d, 5, -524, 2);
  bool hr = false, hp = false;
  CHECK(N2kAttitude(Msg(127257, d), hr, a, hp, b) && hr && hp &&
        std::fabs(a + 0.0524 * 180 / 3.14159265358979323846) < 1e-9 &&
        std::fabs(b - 0.0262 * 180 / 3.14159265358979323846) < 1e-9);
  Put(d, 3, 0x7FFF, 2);
  Put(d, 5, 0x7FFE, 2);  // absent, erreur
  CHECK(!N2kAttitude(Msg(127257, d), hr, a, hp, b));

  d.assign(8, 0xFF);  // 127252 : −0,25 m (positif vers le haut)
  Put(d, 1, -25, 2);
  CHECK(N2kHeave(Msg(127252, d), a) && std::fabs(a + 0.25) < 1e-12);
  Put(d, 1, 0x7FFF, 2);
  CHECK(!N2kHeave(Msg(127252, d), a));

  d.assign(8, 0xFF);  // 128267 : 15,55 m, décalage +0,6 m
  Put(d, 1, 1555, 4);
  Put(d, 5, 600, 2);
  bool ho = false;
  CHECK(N2kDepth(Msg(128267, d), a, ho, b) && std::fabs(a - 15.55) < 1e-12 && ho && std::fabs(b - 0.6) < 1e-12);
  Put(d, 5, 0x7FFF, 2);
  CHECK(N2kDepth(Msg(128267, d), a, ho, b) && !ho);
  Put(d, 1, 0xFFFFFFFE, 4);
  CHECK(!N2kDepth(Msg(128267, d), a, ho, b));

  d.assign(8, 0xFF);  // 129026 : référence vraie, 1,5708 rad, 3,09 m/s ; magnétique : refusé
  d[1] = 0xFC;
  Put(d, 2, 15708, 2);
  Put(d, 4, 309, 2);
  CHECK(N2kCogSog(Msg(129026, d), a, b) && std::fabs(b - 3.09) < 1e-12 &&
        std::fabs(a - 1.5708 * 180 / 3.14159265358979323846) < 1e-9);
  d[1] = 0xFD;
  CHECK(!N2kCogSog(Msg(129026, d), a, b));

  d.assign(8, 0xFF);  // 126992 : source GPS, 2026-11-26 10:00:00 UTC
  d[1] = 0xF0;
  Put(d, 2, 20783, 2);
  Put(d, 4, 360000000, 4);
  int64_t utc = 0;
  CHECK(N2kGnssTime(Msg(126992, d), utc) && utc == 1795687200LL * 1000000000LL);
  d[1] = 0xF5;  // horloge à quartz : pas un repère GNSS
  CHECK(!N2kGnssTime(Msg(126992, d), utc));
  std::printf("champs des PGN (résolutions, signes, référence, absente, erreur) : OK\n");
  return 0;
}

// ================================================================ 2. valeurs décodées / calcul indépendant
bool Near(const std::string& expected, double v, double tol) {
  if (expected == "-") return v < 0 || std::isnan(v);
  return std::fabs(std::strtod(expected.c_str(), nullptr) - v) <= tol;
}

int TestDecodeValues(const std::vector<Line>& cap, const std::string& path) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  CHECK(f);
  std::vector<std::vector<std::string>> rows;
  std::string row;
  while (std::getline(f, row))
    if (!row.empty() && row[0] != '#') rows.push_back(Split(row));
  CHECK(rows.size() > 1000);
  const Decoded dec = DecodeUnits(Units(cap, "yd", 30.0), N2kFormat::YdRaw);
  size_t k = 0;
  int bad = 0;
  const double nan = std::nan("");
  for (const auto& tm : dec.msgs) {
    const N2kMessage& m = tm.second;
    std::vector<std::string> got;  // valeurs comparées à la ligne attendue (après t, pgn, source)
    std::vector<double> num;
    std::vector<double> tol;
    int64_t utc = 0;
    bool known = true;
    switch (m.pgn) {
      case 129029: {
        N2kGnssPosition g;
        if (!N2kGnss(m, g) || !N2kGnssTime(m, utc)) known = false;
        got = {std::to_string(utc)};
        num = {g.hasPosition ? g.lat : nan, g.hasPosition ? g.lon : nan, double(g.method), double(g.satellites), g.hdop};
        tol = {1e-9, 1e-9, 0, 0, 1e-9};
        break;
      }
      case 129025: {
        double la = 0, lo = 0;
        known = N2kRapidPosition(m, la, lo);
        num = {la, lo};
        tol = {1e-9, 1e-9};
        break;
      }
      case 129026: {
        double c = 0, s = 0;
        known = N2kCogSog(m, c, s);
        num = {c, s};
        tol = {1e-8, 1e-9};
        break;
      }
      case 126992:
        known = N2kGnssTime(m, utc);
        got = {std::to_string(utc)};
        break;
      case 128267: {
        double z = 0, o = 0;
        bool ho = false;
        known = N2kDepth(m, z, ho, o);
        num = {z, ho ? o : nan};
        tol = {1e-9, 1e-9};
        break;
      }
      case 127250: {
        double h = 0;
        known = N2kHeading(m, h);
        num = {h};
        tol = {1e-8};
        break;
      }
      case 127257: {
        bool hr = false, hp = false;
        double r = 0, p = 0;
        known = N2kAttitude(m, hr, r, hp, p);
        num = {hr ? r : nan, hp ? p : nan};
        tol = {1e-8, 1e-8};
        break;
      }
      case 127252: {
        double h = 0;
        known = N2kHeave(m, h);
        num = {h};
        tol = {1e-9};
        break;
      }
      case 126996: {
        N2kProduct p;
        known = N2kProductInfo(m, p);
        got = {p.model, N2kProductSimulated(p) ? "1" : "0"};
        break;
      }
      default:
        continue;
    }
    if (!known) continue;
    CHECK(k < rows.size());
    const auto& e = rows[k++];
    bool same = e.size() == 3 + got.size() + num.size() && std::stoul(e[1]) == m.pgn && std::stoul(e[2]) == m.source &&
                std::fabs(std::strtod(e[0].c_str(), nullptr) - tm.first) < 1e-6;
    for (size_t i = 0; same && i < got.size(); ++i) same = e[3 + i] == got[i];
    for (size_t i = 0; same && i < num.size(); ++i) same = Near(e[3 + got.size() + i], num[i], tol[i]);
    if (!same && bad++ < 10) std::printf("valeur %zu : PGN %u source %u t %.3f différente du calcul indépendant\n", k - 1,
                                         m.pgn, unsigned(m.source), tm.first);
  }
  CHECK(bad == 0 && k == rows.size());
  std::printf("valeurs décodées (30 s, %zu messages) identiques au calcul indépendant : OK\n", k);
  return 0;
}

// ================================================================ 3. trois passerelles, 4. défauts
int TestGateways(const std::vector<Line>& cap) {
  std::map<std::string, Decoded> d;
  for (const char* g : {"yd", "ascii", "ngt1"}) {
    d[g] = DecodeUnits(Units(cap, g), FormatOf(g));
    CHECK(d[g].unreadable == 0 && d[g].incomplete == 0);
  }
  const auto& ref = d["yd"].msgs;
  CHECK(ref.size() > 5000);
  for (const char* g : {"ascii", "ngt1"}) {
    const auto& o = d[g].msgs;
    CHECK(o.size() == ref.size());
    for (size_t i = 0; i < ref.size(); ++i) CHECK(o[i].first == ref[i].first && SameMessage(o[i].second, ref[i].second));
  }
  std::map<int, std::string> models;
  for (const auto& m : ref) {
    N2kProduct p;
    if (N2kProductInfo(m.second, p)) {
      models[m.second.source] = p.model;
      CHECK(N2kProductSimulated(p));
    }
  }
  CHECK(models.size() == 2 && models[10] == "HS75" && models[35].compare(0, 6, "DST810") == 0);
  std::printf("trois passerelles : %zu messages identiques (PGN, source, données) ; appareils 10 %s, 35 %s : OK\n",
              ref.size(), models[10].c_str(), models[35].c_str());

  // trame perdue au milieu d'un fast-packet (YD RAW) : le 129029 est écarté et compté, la suite est lue
  std::vector<Unit> yd = Units(cap, "yd");
  size_t at = 0;
  for (size_t i = 0; i < yd.size() && !at; ++i)
    if (yd[i].bytes.find(" 0DF8050A 2") != std::string::npos) at = i;  // 129029, trame de rang 2 ou plus
  CHECK(at > 0);
  yd.erase(yd.begin() + static_cast<std::ptrdiff_t>(at));
  const Decoded lost = DecodeUnits(yd, N2kFormat::YdRaw);
  CHECK(lost.incomplete == 1 && lost.unreadable == 0 && CountPgn(lost, 129029) + 1 == CountPgn(d["yd"], 129029) &&
        lost.msgs.size() + 1 == ref.size());

  // somme NGT-1 fausse : trame illisible, comptée
  std::vector<Unit> ng = Units(cap, "ngt1");
  ng[100].bytes[16] = static_cast<char>(ng[100].bytes[16] ^ (ng[100].bytes[16] == 0x4A ? 0x33 : 0x5A));
  const Decoded sum = DecodeUnits(ng, N2kFormat::Ngt1);
  CHECK(sum.unreadable == 1 && sum.msgs.size() + 1 == ref.size());

  // ligne coupée : dans un flux (TCP), la ligne abîmée se colle à la suivante (les deux illisibles) ; en fin de
  // datagramme, rendue coupée (sans « \n ») et illisible ; jamais prise pour une trame courte
  std::vector<Unit> as = Units(cap, "ascii");
  std::string stream;
  for (size_t i = 0; i < as.size(); ++i) stream += i == 50 ? as[i].bytes.substr(0, as[i].bytes.size() - 8) : as[i].bytes;
  std::vector<Unit> cut;
  N2kFramer fr(false);
  fr.push(stream.data(), stream.size(), [&](const char* p, size_t n) { cut.push_back({0, std::string(p, n)}); });
  const Decoded c1 = DecodeUnits(cut, N2kFormat::ActisenseAscii);
  CHECK(c1.unreadable == 1 && c1.msgs.size() + 2 == ref.size());
  std::vector<Unit> yd2;
  N2kFramer f2(false);
  const auto s2 = [&](const char* p, size_t n) { yd2.push_back({0, std::string(p, n)}); };
  const std::string short1 = "10:00:00.015 R 09F8010A 6B 38\r\n", cut1 = "10:00:00.015 R 09F8010A 6B 38 D6";
  f2.push(short1.data(), short1.size(), s2);
  f2.flush(s2);
  f2.push(cut1.data(), cut1.size(), s2);
  f2.flush(s2);  // fin du datagramme
  CHECK(f2.cutMessages() == 1 && yd2.size() == 2);
  const Decoded c2 = DecodeUnits(yd2, N2kFormat::YdRaw);
  CHECK(c2.unreadable == 1 && c2.msgs.size() == 1 && c2.msgs[0].second.data.size() == 2);
  std::printf("défauts : trame perdue (fast-packet écarté), somme NGT-1 fausse, lignes coupées : OK\n");
  return 0;
}

// ================================================================ 5. découpage
int TestFramer(const std::vector<Line>& cap) {
  for (const char* g : {"yd", "ngt1"}) {
    const bool bst = std::string(g) == "ngt1";
    const std::vector<Unit> ref = Units(cap, g, 20.0);
    std::string stream;
    for (const Unit& u : ref) stream += bst ? "xy\x10\x05" + u.bytes : "\r\n" + u.bytes;  // octets parasites
    std::vector<std::string> got;
    N2kFramer fr(bst);
    const auto sink = [&](const char* p, size_t n) { got.emplace_back(p, n); };
    for (size_t o = 0, k = 1; o < stream.size(); o += k, k = k % 97 + 1)
      fr.push(stream.data() + o, std::min(k, stream.size() - o), sink);
    fr.flush(sink);
    CHECK(got.size() == ref.size() && fr.cutMessages() == 0 && fr.discardedBytes() == ref.size() * (bst ? 4 : 2));
    for (size_t i = 0; i < ref.size(); ++i) CHECK(got[i] == ref[i].bytes);
  }
  // trame BST interrompue par une nouvelle DLE STX, puis DLE suivi d'un octet quelconque
  const std::string a = Ngt1Frame(129025, 2, 10, 255, std::vector<uint8_t>(8, 1));
  const std::string s = a.substr(0, 9) + a + a.substr(0, 6) + "\x10\x07" + a;
  std::vector<std::string> got;
  N2kFramer fr(true);
  fr.push(s.data(), s.size(), [&](const char* p, size_t n) { got.emplace_back(p, n); });
  CHECK(got.size() == 4 && got[0] == a.substr(0, 9) && got[1] == a && got[3] == a && fr.cutMessages() == 2);
  // ligne trop longue
  std::vector<std::string> ln;
  N2kFramer fl(false);
  const std::string longer = std::string(3000, 'A') + "\r\nA100000.015 0AFF2 1F801 6B\r\n";
  fl.push(longer.data(), longer.size(), [&](const char* p, size_t n) { ln.emplace_back(p, n); });
  CHECK(fl.cutMessages() >= 1 && ln.back() == "A100000.015 0AFF2 1F801 6B\r\n");
  std::printf("découpage : lectures de toutes tailles, octets parasites, trames interrompues : OK\n");
  return 0;
}

// ================================================================ 6. connexions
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

Sock Listener(int& port) {
  NetInit();
  Sock s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == kNoSock) return s;
  const sockaddr_in a = Loopback(0);
  if (bind(s, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 || listen(s, 2) != 0) {
    CloseSock(s);
    return kNoSock;
  }
  sockaddr_in b{};
  socklen_t len = sizeof b;
  getsockname(s, reinterpret_cast<sockaddr*>(&b), &len);
  port = ntohs(b.sin_port);
  return s;
}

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

bool SendAll(Sock s, const std::string& d) {
  size_t o = 0;
  while (o < d.size()) {
    const auto n = send(s, d.data() + o, static_cast<int>(d.size() - o), 0);
    if (n <= 0) return false;
    o += static_cast<size_t>(n);
  }
  return true;
}

const ConnectionStatus* Find(const std::vector<ConnectionStatus>& v, const std::string& name) {
  for (const auto& s : v)
    if (s.name == name) return &s;
  return nullptr;
}

int TestConnections(const fs::path& base, const std::vector<Line>& cap) {
  const fs::path dir = base / "connexions";
  fs::create_directories(dir);
  constexpr double kSeconds = 20.0, kSpeed = 10.0;
  int portA = 0, portN = 0;
  Sock la = Listener(portA), ln = Listener(portN);
  CHECK(la != kNoSock && ln != kNoSock);
  std::vector<ConnectionConfig> cfg(3);
  cfg[0].name = "yd";
  cfg[0].kind = ConnectionKind::Udp;
  cfg[0].format = ConnectionFormat::YdRaw;
  cfg[0].address = "127.0.0.1";
  cfg[0].port = 0;
  cfg[1].name = "ascii";
  cfg[1].kind = ConnectionKind::Tcp;
  cfg[1].format = ConnectionFormat::ActisenseAscii;
  cfg[1].address = "127.0.0.1";
  cfg[1].port = portA;
  cfg[2] = cfg[1];
  cfg[2].name = "ngt1";
  cfg[2].format = ConnectionFormat::Ngt1;
  cfg[2].port = portN;
  for (auto& c : cfg) c.retryNs = 300000000;
  RawSessionOptions so;
  so.dir = dir.u8string();
  so.hbVersion = "0.0.0-essai";
  so.simulated = true;
  so.hydrosimSession = "T09";
  so.registryJson = R"({"schema":"hydrosim-set/1","name":"OpenBathy T09 NMEA 2000"})";
  Acquisition acq;
  CHECK(acq.start(so, cfg));
  const std::string sid = acq.recorder().sessionId();
  Sock ta = AcceptWithin(la, 5000), tn = AcceptWithin(ln, 5000);
  CHECK(ta != kNoSock && tn != kNoSock);
  int udpPort = 0;
  for (int i = 0; i < 200 && !udpPort; ++i) {
    udpPort = Find(acq.status(), "yd")->localPort;
    if (!udpPort) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  CHECK(udpPort > 0);
  for (int i = 0; i < 200 && !(Find(acq.status(), "ascii")->open && Find(acq.status(), "ngt1")->open); ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in to = Loopback(udpPort);
  std::map<std::string, std::string> sent;  // octets envoyés par connexion
  const auto t0 = std::chrono::steady_clock::now();
  for (const Line& l : cap) {
    if (l.t >= kSeconds || l.output == "sonde0183") continue;
    std::this_thread::sleep_until(t0 + std::chrono::microseconds(static_cast<int64_t>(l.t * 1e6 / kSpeed)));
    if (l.output == "yd") {
      // une trame par datagramme, comme une passerelle Yacht Devices en UDP
      size_t p = 0;
      while (p < l.bytes.size()) {
        const size_t q = l.bytes.find('\n', p) + 1;
        sendto(udp, l.bytes.data() + p, static_cast<int>(q - p), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
        p = q;
      }
    } else {
      CHECK(SendAll(l.output == "ascii" ? ta : tn, l.bytes));
    }
    sent[l.output] += l.bytes;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  CloseSock(udp);
  CHECK(acq.stop());
  CloseSock(ta);
  CloseSock(tn);
  CloseSock(la);
  CloseSock(ln);

  // compteurs et appareils vus
  const Decoded ref = DecodeUnits(Units(cap, "yd", kSeconds), N2kFormat::YdRaw);
  uint64_t marks = 0;
  for (const auto& m : ref.msgs) {
    int64_t u = 0;
    marks += N2kGnssTime(m.second, u);
  }
  const auto st = acq.status();
  for (const char* g : {"yd", "ascii", "ngt1"}) {
    const ConnectionStatus* s = Find(st, g);
    CHECK(s && s->n2kMessages == ref.msgs.size() && s->n2kUnreadable == 0 && s->n2kIncomplete == 0 &&
          s->cutSentences == 0 && s->discardedBytes == 0 && s->gnssMarks == marks);
    const std::map<std::string, std::string> names = {
        {"yd", "yd_raw"}, {"ascii", "actisense_n2k_ascii"}, {"ngt1", "actisense_ngt1"}};
    CHECK(s->format == names.at(g));
    CHECK(s->devices.size() == 2 && s->devices.at(10).model == "HS75" && s->devices.at(10).simulated &&
          s->devices.at(10).pgns.at(127250) > 100 && s->devices.at(35).pgns.at(128267) > 50);
  }

  // brut relu : encodage du canal, octets reçus dans l'ordre, repères
  RawSessionReader r;
  CHECK(r.open(RawSessionReader::FindFiles(dir.u8string(), sid)));
  std::map<std::string, std::string> enc, got;
  for (const auto& c : r.file(0).channels()) enc[c.topic] = c.encoding;
  CHECK(enc["/raw/yd"] == "n2k-ydraw" && enc["/raw/ascii"] == "n2k-actisense-ascii" &&
        enc["/raw/ngt1"] == "n2k-actisense-ngt1");
  uint64_t clocks = 0, clock126992 = 0;
  CHECK(r.forEach(
      [&](const RawMessage& m) {
        if (m.channel->topic == "/hb/clock") {
          ++clocks;
          clock126992 += m.text().find("PGN126992") != std::string::npos;
        } else if (m.channel->topic.compare(0, 5, "/raw/") == 0) {
          got[m.channel->topic.substr(5)] += m.text();
        }
        return true;
      },
      RawOrder::File));
  for (const char* g : {"yd", "ascii", "ngt1"}) CHECK(got[g] == sent[g]);
  CHECK(clocks >= 3 * marks && clock126992 >= 3 * static_cast<uint64_t>(kSeconds - 1));
  std::printf("connexions UDP (YD RAW) et TCP (Actisense ASCII, NGT-1) : %zu messages chacune, brut octet pour octet, "
              "%llu repères d'horloge par connexion : OK\n",
              ref.msgs.size(), static_cast<unsigned long long>(marks));
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string capturePath, decodePath, dirArg;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--capture") capturePath = args[i + 1];
    else if (args[i] == "--decode") decodePath = args[i + 1];
    else if (args[i] == "--dir") dirArg = args[i + 1];
  }
  if (capturePath.empty() || decodePath.empty()) {
    std::printf("usage : test_n2k --capture <hydrosim_n2k_t09.tsv> --decode <hydrosim_n2k_decode_t09.tsv> [--dir D]\n");
    return 2;
  }
  std::vector<Line> cap;
  CHECK(LoadCapture(capturePath, cap));
  const fs::path base = bathycore::util::U8Path(dirArg.empty() ? std::string("tmp_n2k") : dirArg);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  int fail = TestParse();
  if (!fail) fail = TestDecodeValues(cap, decodePath);
  if (!fail) fail = TestGateways(cap);
  if (!fail) fail = TestFramer(cap);
  if (!fail) fail = TestConnections(base, cap);
  if (!fail) fs::remove_all(base, ec);
  std::printf(fail ? "ÉCHEC\n" : "NMEA 2000 : tous les essais réussis\n");
  return fail;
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
