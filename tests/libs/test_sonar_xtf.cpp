// OpenBathy - essais de libs/sonar : journaux XTF et EdgeTech JSF (T19g)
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

// Journaux SIMULÉS écrits par l'essai (aucun fichier réel : aucun dans le dépôt) : un même jeu de pings latéraux
// connus est écrit en .sl2 (voie 5), en XTF (échantillons de 1 et de 2 octets, deux paires latérales et un sondeur de
// sédiments, paquets de notes intercalés) et en JSF (deux sous-systèmes latéraux, sondeur de sédiments, messages
// auxiliaires, bords dans les deux ordres, un bord manquant, facteur de poids).
//  - champs de chaque trame comparés aux pings écrits (heure, position, cap, vitesse, hauteur, température, fréquence,
//    portée, voies, échantillons octet par octet) ; niveaux 16 bits : référence fixée (identité) et automatique ;
//  - fichiers coupés, entête abîmé, marque, taille fausse (aucun des deux formats n'a de somme de contrôle) ;
//  - traitements inchangés : mosaïque de la même navigation donnée identique bit pour bit à celle du .sl2 (XTF 8 et
//    16 bits, JSF), navigation du journal comparée, échogramme identique, mosaïque au fil des pings, recalage
//    (pings du journal) ; vitesse de lecture.
// Usage : test_sonar_xtf --dir <dossier de travail> [--garder]
// Aides aux essais en local (vrais fichiers, HS-2 ; rien n'est écrit à côté des journaux) :
//   test_sonar_xtf --decrire <journal> [--csv <fichier>] : ce qu'OpenBathy lit d'un journal (format, voies, remarques,
//     fin de lecture, référence des niveaux, premiers pings) ; --csv : un ping latéral (voie 5) par ligne
//   test_sonar_xtf --comparer <journal A> <journal B> : deux journaux d'un même levé (ex. .sl2 et .xtf de HS-2) :
//     pings latéraux appariés par l'heure (écarts d'heure, de position, de hauteur, de portée) et mosaïques par la
//     navigation de chaque journal sur une grille commune (recouvrement, corrélation des niveaux)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "bathycore/sonar/Echogram.h"
#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/sonar/TimeAlign.h"
#include "bathycore/util/FileOpen.h"
#include "sonar_synth.h"
#include "sonar_xtf_synth.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace {

namespace fs = std::filesystem;
using namespace bathycore::sonar;
using sonar_synth::Append;
using sonar_synth::WriteAll;
using namespace sonar_xtf_synth;

std::string gDir;
std::string Tmp(const std::string& name) { return (fs::u8path(gDir) / fs::u8path(name)).u8string(); }
bool Has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

// ------------------------------------------------------------------ pings connus
constexpr double kRange = 30.0;       // portée par bord (m)
constexpr int kN = 500;               // échantillons par bord (intervalle JSF entier : 80 000 ns à 1 500 m/s)
constexpr int64_t kT0 = 1795687200000LL;  // 2026-11-26 10:00:00 UTC (ms)
constexpr int kPingMs = 200;          // multiple de 10 ms (heure XTF au centième de seconde)

struct SPing {
  int64_t utcMs = 0;
  int32_t east = 0, north = 0;   // Mercator Lowrance (.sl2)
  double lon = 0, lat = 0;       // les mêmes, en degrés (XTF, JSF)
  double headDeg = 0, speedKn = 0, tempC = 0, altM = 0, rangeM = kRange;
  std::vector<uint8_t> port, stbd;  // du près au loin
};

// Allers-retours vers le nord-est puis le sud-ouest, fond texturé (sonar_synth::Field) et une cible brillante ;
// niveaux de 100 à 250 (écriture en 16 bits sans perte : amplitude ≥ 2^6). `band` : 10 derniers échantillons de
// chaque bord à 240, pour que le 99,5e centile des premiers pings vaille 240 (référence automatique = identité)
std::vector<SPing> MakePings(int count, bool band = true) {
  std::vector<SPing> v;
  const double lat0 = 48.38, lon0 = -4.49, kx = sonar_synth::kDegM * std::cos(lat0 * M_PI / 180);
  for (int k = 0; k < count; ++k) {
    SPing p;
    p.utcMs = kT0 + (int64_t)k * kPingMs + (k >= count / 2 ? 30000 : 0);  // demi-tour de 30 s
    const bool back = k >= count / 2;
    const int kk = back ? count - 1 - k : k;
    const double hdg = back ? 225.0 : 45.0, s = kk * 0.3;  // 1,5 m/s
    const double x = s * std::sin(45 * M_PI / 180) + (back ? 25.0 : 0), y = s * std::cos(45 * M_PI / 180) - (back ? 25 : 0);
    const double lat = lat0 + y / sonar_synth::kDegM, lon = lon0 + x / kx;
    p.east = (int32_t)std::lround(lon * M_PI / 180 * sonar_synth::kLowranceR);
    p.north = (int32_t)std::lround(sonar_synth::kLowranceR * std::log(std::tan(M_PI / 4 + lat * M_PI / 360)));
    p.lon = PositionLon(kPosLowrance, p.east);
    p.lat = PositionLat(kPosLowrance, p.north);
    p.headDeg = hdg;
    p.speedKn = 2.9;
    p.tempC = 14.5;
    p.altM = 8.0 + 0.125 * (k % 9);  // exact en float et en mm
    const double hr = hdg * M_PI / 180, sx = std::cos(hr), sy = -std::sin(hr);  // tribord
    for (int side = 0; side < 2; ++side) {
      std::vector<uint8_t>& d = side == 0 ? p.port : p.stbd;
      d.resize(kN);
      for (int j = 0; j < kN; ++j) {
        const double r = (j + 0.5) * kRange / kN;
        int val = 100 + (j * 7 + k * 3) % 5;  // colonne d'eau
        if (r > p.altM) {
          const double g = std::sqrt(r * r - p.altM * p.altM), sg = side == 0 ? -1 : 1;
          val = 100 + (int)std::lround(sonar_synth::Field(x + sg * g * sx, y + sg * g * sy));  // 140 à 220
          if (side == 1 && std::fabs(g - 12) < 0.8 && kk > 40 && kk < 46) val = 250;  // cible
        }
        if (band && j >= kN - 10) val = 240;
        d[j] = (uint8_t)std::min(250, val);
      }
    }
    v.push_back(p);
  }
  return v;
}

// .sl2, voie 5 (latéral combiné) : bâbord du loin vers le centre, puis tribord
bool WriteSl2Side(const std::string& path, const std::vector<SPing>& P) {
  std::vector<uint8_t> F(8, 0);
  Put16(F, 0, 2);
  Put16(F, 4, 3200);
  const uint32_t date = (uint32_t)(P.front().utcMs / 1000);
  for (size_t k = 0; k < P.size(); ++k) {
    const SPing& p = P[k];
    std::vector<uint8_t> h(144 + 2 * kN, 0);
    Put32(h, 0, (uint32_t)F.size());
    Put16(h, 28, (uint16_t)h.size());
    Put16(h, 32, 5);
    Put16(h, 34, 2 * kN);
    Put32(h, 36, (uint32_t)k);
    PutF(h, 40, (float)(-kRange / 0.3048));
    PutF(h, 44, (float)(kRange / 0.3048));
    h[53] = 3;  // 455 kHz
    Put32(h, 60, date);
    PutF(h, 64, (float)(p.altM / 0.3048));
    PutF(h, 100, (float)p.speedKn);
    PutF(h, 104, (float)p.tempC);
    Put32(h, 108, (uint32_t)p.east);
    Put32(h, 112, (uint32_t)p.north);
    PutF(h, 128, (float)(p.headDeg * M_PI / 180));
    Put16(h, 132, kFlagPosition | kFlagHeading | kFlagGpsSpeed | kFlagTemperature);
    Put32(h, 140, (uint32_t)(p.utcMs - (int64_t)date * 1000));
    for (int j = 0; j < kN; ++j) {
      h[144 + (kN - 1 - j)] = p.port[j];
      h[144 + kN + j] = p.stbd[j];
    }
    Append(F, h);
  }
  return WriteAll(path, F);
}

// ------------------------------------------------------------------ contrôles
// Trames du latéral d'un journal : champs et échantillons comparés aux pings écrits ; `shift` : niveau ajouté
int CheckSide(const std::string& path, const std::vector<SPing>& P, int levelOffset, int shift, const char* kind,
              double posTolDeg, int missing = -1) {
  SonarLog log;
  std::string err;
  log.SetLevelOffset(levelOffset);
  CHECK(log.Open(path, err));
  CHECK(std::string(log.Kind()) == kind);
  CHECK(log.BuildIndex(err) && log.End() == LogEnd::kEnd);
  CHECK(log.StartDate() == (uint32_t)(kT0 / 1000));
  const auto& side = log.ChannelFrames(5);
  CHECK(side.size() == P.size());
  for (size_t k = 0; k < P.size(); ++k) {
    const SonarFrame& fr = log.Frames()[side[k]];
    const SPing& p = P[k];
    CHECK(fr.chan == kChanSideComposite && fr.index == k);
    CHECK(log.UtcUs(fr) == p.utcMs * 1000);
    CHECK(fr.HasPosition() && std::fabs(fr.Lat() - p.lat) <= posTolDeg && std::fabs(fr.Lon() - p.lon) <= posTolDeg);
    CHECK(std::fabs(fr.headingRad - p.headDeg * M_PI / 180) < 1e-4 && (fr.flags & kFlagHeading));
    CHECK(std::fabs(fr.gpsSpeedKn - p.speedKn) < 0.051 && std::fabs(fr.tempC - p.tempC) < 0.051);
    CHECK(std::fabs(fr.DepthM() - p.altM) < 1e-5);
    CHECK(fr.upperFt == (float)(-kRange / 0.3048) && fr.lowerFt == (float)(kRange / 0.3048));
    CHECK(fr.samples == 2 * kN && std::fabs(fr.FreqKHz() - 455) < 1e-9);
    const uint8_t* d = log.Samples(fr);
    CHECK(d);
    for (int j = 0; j < kN; ++j) {
      const int want0 = std::clamp((int)p.port[(size_t)j] + shift, 1, 255);
      const int want1 = (int)k == missing ? 0 : std::clamp((int)p.stbd[(size_t)j] + shift, 1, 255);
      if (d[kN - 1 - j] != want0 || d[kN + j] != want1) {
        std::printf("%s : ping %zu, échantillon %d : %d %d au lieu de %d %d\n", path.c_str(), k, j, d[kN - 1 - j], d[kN + j], want0, want1);
        return 1;
      }
    }
  }
  return 0;
}

uint64_t Diff(const SideScanMosaic& a, const SideScanMosaic& b, uint64_t& both, double& maxAbs) {
  uint64_t only = 0;
  both = 0;
  maxAbs = 0;
  for (const auto& kv : a.blocks) {
    auto it = b.blocks.find(kv.first);
    for (size_t i = 0; i < kv.second.w.size(); ++i) {
      const bool ia = kv.second.w[i] != 0, ib = it != b.blocks.end() && it->second.w[i] != 0;
      if (ia != ib) ++only;
      if (ia && ib) {
        ++both;
        maxAbs = std::max(maxAbs, (double)std::fabs(kv.second.sum[i] / kv.second.w[i] - it->second.sum[i] / it->second.w[i]));
      }
    }
  }
  for (const auto& kv : b.blocks) {
    auto it = a.blocks.find(kv.first);
    for (size_t i = 0; i < kv.second.w.size(); ++i)
      if (kv.second.w[i] && (it == a.blocks.end() || !it->second.w[i])) ++only;
  }
  return only;
}

int Run() {
  std::string err;
  const std::vector<SPing> P = MakePings(400);
  const std::string sl2 = Tmp("essai.sl2"), x8 = Tmp("essai8.xtf"), x16 = Tmp("essai16.xtf"), xold = Tmp("ancien.xtf");
  const std::string j0 = Tmp("essai.jsf"), jw = Tmp("poids.jsf"), jm = Tmp("ordre.jsf");
  CHECK(WriteSl2Side(sl2, P));
  CHECK(WriteAll(x8, XtfBytes(P, XtfOpt{})));
  XtfOpt o16;
  o16.bytes = 2;
  CHECK(WriteAll(x16, XtfBytes(P, o16)));
  XtfOpt oOld;
  oOld.bytes = 2;
  oOld.format = 0;
  oOld.more = false;
  CHECK(WriteAll(xold, XtfBytes(P, oOld)));
  CHECK(WriteAll(j0, JsfBytes(P, JsfOpt{})));
  JsfOpt ow;
  ow.weight = 3;
  ow.more = false;
  CHECK(WriteAll(jw, JsfBytes(P, ow)));
  JsfOpt om;
  om.stbdFirst = true;
  om.missingStbd = 7;
  CHECK(WriteAll(jm, JsfBytes(P, om)));
  for (const auto& f : {x8, x16, j0}) CHECK(IsSonarLogFile(f));

  // ---- champs et échantillons, voies
  // positions rendues en demi-cercles (pas de 180 / 2^31 degré, 9 mm) ; JSF : 1/10 000 de minute
  const double xtfTol = 0.5 * 180.0 / 2147483648.0 + 1e-12, jsfTol = 1.0 / 600000 * 0.5 + 0.5 * 180.0 / 2147483648.0;
  if (CheckSide(x8, P, kLevelAuto, 0, "XTF", xtfTol)) return 1;           // 8 bits : tels quels
  if (CheckSide(x16, P, 0, 0, "XTF", xtfTol)) return 1;                   // 16 bits, référence 0 : identité
  if (CheckSide(xold, P, 0, 0, "XTF", xtfTol)) return 1;                  // format ancien (selon le nombre d'octets)
  if (CheckSide(j0, P, 0, 0, "JSF", jsfTol)) return 1;
  if (CheckSide(jw, P, 48, 0, "JSF", jsfTol)) return 1;                   // poids 3 (× 2^-3) : référence + 48 = identité
  if (CheckSide(jw, P, 0, -48, "JSF", jsfTol)) return 1;                  // référence 0 : niveaux − 48
  if (CheckSide(jm, P, 0, 0, "JSF", jsfTol, 7)) return 1;                 // bords dans les deux ordres, un manquant
  {
    SonarLog log;
    CHECK(log.Open(x8, err) && log.Version() == 123 && log.Notes().empty() && log.BuildIndex(err));
    const std::vector<uint16_t> ch = log.Channels();
    CHECK((ch == std::vector<uint16_t>{5, 104, 500}));  // 455 kHz -> 5 ; 900 kHz -> 500 ; sédiments -> 104
    CHECK(log.ChannelFrames(500).size() == P.size() && log.ChannelFrames(104).size() == P.size());
    const SonarFrame& f500 = log.Frames()[log.ChannelFrames(500)[3]];
    CHECK(f500.chan == kChanUnknown && f500.samples == kN && std::fabs(f500.FreqKHz() - 900) < 1e-9);
    const SonarFrame& fsb = log.Frames()[log.ChannelFrames(104)[3]];
    CHECK(!fsb.split && fsb.samples == 300 && fsb.upperFt == 0.f && std::fabs(fsb.LowerM() - kRange) < 1e-5);
    const uint8_t* d = log.Samples(fsb);
    CHECK(d && d[0] == 120 + 3 % 60 && d[10] == 120 + 13 % 60);
    size_t n = 0;
    const uint8_t* hd = log.Header(log.Frames()[log.ChannelFrames(5)[0]], n, 1);
    CHECK(hd && n == 64 && hd[0] == 3);  // entête de la voie tribord (n° 3)
    // 2e paire, écrite 120 + (i + 3) % 60 à l'indice i de chaque voie : bâbord rangé du loin au centre, donc remis tel
    // quel en tête de la trame combinée ; tribord du centre au loin
    const uint8_t* e = log.Samples(f500);
    CHECK(e && e[0] == 123 && e[kN / 2 - 1] == 120 + (kN / 2 - 1 + 3) % 60 && e[kN / 2] == 123);
  }
  {  // référence automatique : 99,5e centile des 200 premiers enregistrements du latéral au niveau 240
    CHECK(CheckSide(x16, P, kLevelAuto, 0, "XTF", xtfTol) == 0 && CheckSide(j0, P, kLevelAuto, 0, "JSF", jsfTol) == 0);
    CHECK(CheckSide(jw, P, kLevelAuto, 0, "JSF", jsfTol) == 0);
    // pings sans la bande à 240 : décalage non nul
    const std::vector<SPing> Q = MakePings(400, false);
    const std::string q16 = Tmp("auto16.xtf");
    CHECK(WriteAll(q16, XtfBytes(Q, o16)));
    // enregistrements dans l'ordre du fichier : 900 kHz bâbord, tribord, 455 kHz bâbord, tribord (50 pings)
    std::vector<int> all;
    int recs = 0;
    for (size_t k = 0; k < Q.size() && recs < 200; ++k)
      for (int c = 0; c < 4 && recs < 200; ++c, ++recs)
        for (int j = 0; j < (c < 2 ? kN / 2 : kN); ++j)
          all.push_back(c < 2 ? 120 + (j + (int)k) % 60 : (c == 2 ? Q[k].port[(size_t)j] : Q[k].stbd[(size_t)j]));
    std::sort(all.begin(), all.end());
    const int p995 = all[(size_t)((all.size() * 995 + 999) / 1000) - 1];
    SonarLog a;
    CHECK(a.Open(q16, err));
    std::printf("Référence automatique : 99,5e centile %d -> décalage %+d (attendu %+d)\n", p995, a.LevelOffset(),
                240 - p995);
    CHECK(p995 != 240 && a.LevelOffset() == 240 - p995);
    a.Close();
    if (CheckSide(q16, Q, kLevelAuto, 240 - p995, "XTF", xtfTol)) return 1;
  }
  {
    SonarLog log;
    CHECK(log.Open(j0, err) && log.Version() == 0x13 && log.BuildIndex(err) && log.Notes().empty());
    CHECK((log.Channels() == std::vector<uint16_t>{5, 501, 1000}));  // 20 -> 5, 21 -> 501, sédiments 0 -> 1000
    const SonarFrame& f = log.Frames()[log.ChannelFrames(501)[0]];
    CHECK(f.split && f.samples == kN && std::fabs(f.FreqKHz() - 900) < 1e-9);  // fréquence sur 20 bits
    const SonarFrame& s = log.Frames()[log.ChannelFrames(1000)[0]];
    CHECK(!s.split && s.samples == 300 && std::fabs(s.FreqKHz() - 4) < 1e-9);
    size_t n = 0;
    const uint8_t* hd = log.Header(log.Frames()[log.ChannelFrames(5)[0]], n, 1);
    CHECK(hd && n == 256 && hd[7] == 20 && hd[8] == 1);
    SonarLog m;
    CHECK(m.Open(jm, err) && m.BuildIndex(err) && m.Notes().size() == 1 && Has(m.Notes()[0], "1 ping(s) sans"));
    m.Rewind();
    SonarFrame fr;
    while (m.Next(fr)) {}
    CHECK(m.Notes().size() == 1);  // relecture : remarques non doublées
  }
  std::printf("XTF et JSF : champs, voies, échantillons (8 et 16 bits, poids, référence automatique) : OK\n");

  // ---- fichiers abîmés (ni XTF ni JSF n'ont de somme de contrôle : marques et tailles contrôlées)
  {
    const auto good = XtfBytes(P, XtfOpt{});
    const size_t first = 1024, note = 256;
    const size_t pkt = (256 + 2 * (64 + kN / 2) + 2 * (64 + kN) + 64 + 300 + 63) / 64 * 64;
    const size_t ping = note + pkt;
    // coupé au milieu du 4e ping
    std::vector<uint8_t> cut(good.begin(), good.begin() + (long)(first + 3 * ping + note + 100));
    CHECK(WriteAll(Tmp("coupe.xtf"), cut));
    SonarLog a;
    CHECK(a.Open(Tmp("coupe.xtf"), err) && a.BuildIndex(err));
    CHECK(a.End() == LogEnd::kTruncated && a.ChannelFrames(5).size() == 3 && Has(a.EndDetail(), "coupé"));
    // marque abîmée au 6e ping
    std::vector<uint8_t> mk = good;
    mk[first + 5 * ping + note] = 0;
    CHECK(WriteAll(Tmp("marque.xtf"), mk));
    SonarLog b;
    CHECK(b.Open(Tmp("marque.xtf"), err) && b.BuildIndex(err));
    CHECK(b.End() == LogEnd::kBadRecord && b.ChannelFrames(5).size() == 5 && Has(b.EndDetail(), "0xFACE"));
    // taille du paquet trop petite pour ses voies
    std::vector<uint8_t> sz = good;
    Put32(sz, first + 2 * ping + note + 10, 512);
    CHECK(WriteAll(Tmp("taille.xtf"), sz));
    SonarLog c;
    CHECK(c.Open(Tmp("taille.xtf"), err) && c.BuildIndex(err));
    CHECK(c.End() == LogEnd::kBadSize && c.ChannelFrames(5).size() == 2 && Has(c.EndDetail(), "taille du paquet"));
    // nombre d'échantillons d'une voie au-delà du paquet
    std::vector<uint8_t> ns = good;
    Put32(ns, first + 2 * ping + note + 256 + 42, 100000);
    CHECK(WriteAll(Tmp("nombre.xtf"), ns));
    SonarLog c2;
    CHECK(c2.Open(Tmp("nombre.xtf"), err) && c2.BuildIndex(err) && c2.End() == LogEnd::kBadSize);
    // voie inconnue
    std::vector<uint8_t> vc = good;
    Put16(vc, first + 2 * ping + note + 256, 9);
    CHECK(WriteAll(Tmp("voie.xtf"), vc));
    SonarLog c3;
    CHECK(c3.Open(Tmp("voie.xtf"), err) && c3.BuildIndex(err) && c3.End() == LogEnd::kBadSize &&
          Has(c3.EndDetail(), "voie inconnue"));
    // entête abîmé : nombre de voies aberrant ; entête coupé ; format d'échantillons inconnu
    std::vector<uint8_t> hd = good;
    Put16(hd, 166, 300);
    CHECK(WriteAll(Tmp("entete.xtf"), hd));
    SonarLog d;
    CHECK(!d.Open(Tmp("entete.xtf"), err) && Has(err, "Journal XTF illisible") && Has(err, "entête illisible"));
    CHECK(WriteAll(Tmp("court.xtf"), std::vector<uint8_t>(good.begin(), good.begin() + 600)));
    CHECK(!d.Open(Tmp("court.xtf"), err) && Has(err, "entête coupé"));
    std::vector<uint8_t> fm = good;
    fm[256 + 128 * 4 + 74] = 7;  // sédiments : format 7 inconnu
    CHECK(WriteAll(Tmp("format.xtf"), fm));
    SonarLog e;
    CHECK(e.Open(Tmp("format.xtf"), err) && e.BuildIndex(err) && e.End() == LogEnd::kEnd);
    CHECK(e.Notes().size() == 1 && Has(e.Notes()[0], "voie 4") && e.ChannelFrames(104).empty() &&
          e.ChannelFrames(5).size() == P.size());
    // premier paquet introuvable
    std::vector<uint8_t> fp = good;
    fp[first] = 0;
    CHECK(WriteAll(Tmp("premier.xtf"), fp));
    CHECK(!d.Open(Tmp("premier.xtf"), err) && Has(err, "premier paquet"));
    // coordonnées projetées : remarque, pas de position
    XtfOpt op;
    op.navUnits = 0;
    op.more = false;
    CHECK(WriteAll(Tmp("projete.xtf"), XtfBytes(P, op)));
    SonarLog g;
    CHECK(g.Open(Tmp("projete.xtf"), err) && g.Notes().size() == 1 && Has(g.Notes()[0], "projetées") &&
          g.BuildIndex(err) && !g.Frames()[0].HasPosition());
  }
  {
    const auto good = JsfBytes(P, JsfOpt{});
    const size_t aux = 40, msg = 256 + 2 * kN, msg2 = 256 + kN, msgSb = 256 + 600;
    const size_t ping = aux + 2 * msg + 2 * msg2 + msgSb;
    std::vector<uint8_t> cut(good.begin(), good.begin() + (long)(4 * ping + aux + msg + 50));  // tribord coupé
    CHECK(WriteAll(Tmp("coupe.jsf"), cut));
    SonarLog a;
    CHECK(a.Open(Tmp("coupe.jsf"), err) && a.BuildIndex(err));
    // bâbord du 5e ping rendu seul (tribord coupé) ; remarque
    CHECK(a.End() == LogEnd::kTruncated && a.ChannelFrames(5).size() == 5 && Has(a.EndDetail(), "coupé"));
    CHECK(a.Notes().size() == 1 && Has(a.Notes()[0], "1 ping(s)"));
    const uint8_t* d = a.Samples(a.Frames()[a.ChannelFrames(5)[4]]);
    CHECK(d && d[kN - 1] == P[4].port[0] && d[kN] == 0);
    std::vector<uint8_t> mk = good;
    mk[6 * ping + aux + 1] = 0x17;
    CHECK(WriteAll(Tmp("marque.jsf"), mk));
    SonarLog b;
    CHECK(b.Open(Tmp("marque.jsf"), err) && b.BuildIndex(err) && b.End() == LogEnd::kBadRecord &&
          b.ChannelFrames(5).size() == 6 && Has(b.EndDetail(), "0x1601"));
    std::vector<uint8_t> sz = good;  // taille plus petite que les échantillons annoncés
    Put32(sz, 2 * ping + aux + 12, 240 + 100);
    CHECK(WriteAll(Tmp("taille.jsf"), sz));
    SonarLog c;
    CHECK(c.Open(Tmp("taille.jsf"), err) && c.BuildIndex(err) && c.End() == LogEnd::kBadSize &&
          c.ChannelFrames(5).size() == 2 && Has(c.EndDetail(), "taille du message"));
    std::vector<uint8_t> ng = good;  // taille négative
    Put32(ng, 3 * ping + 12, 0xFFFFFFF0u);
    CHECK(WriteAll(Tmp("negatif.jsf"), ng));
    SonarLog c2;
    CHECK(c2.Open(Tmp("negatif.jsf"), err) && c2.BuildIndex(err) && c2.End() == LogEnd::kBadSize);
    std::vector<uint8_t> pr = good;  // format propriétaire : message sauté, compté
    Put16(pr, 2 * ping + aux + 16 + 34, 300);
    CHECK(WriteAll(Tmp("proprietaire.jsf"), pr));
    SonarLog e;
    CHECK(e.Open(Tmp("proprietaire.jsf"), err) && e.BuildIndex(err) && e.End() == LogEnd::kEnd);
    CHECK(e.Notes().size() == 2 && e.ChannelFrames(5).size() == P.size());
    CHECK(WriteAll(Tmp("court.jsf"), std::vector<uint8_t>(good.begin(), good.begin() + 10)));
    CHECK(!e.Open(Tmp("court.jsf"), err));  // trop court pour être reconnu
    std::vector<uint8_t> hd = good;  // premier message abîmé : rien à lire
    Put32(hd, 12, 0x7FFFFFF0u);
    CHECK(WriteAll(Tmp("entete.jsf"), hd));
    SonarLog f;
    CHECK(f.Open(Tmp("entete.jsf"), err) && !f.BuildIndex(err) && f.End() == LogEnd::kTruncated);
  }
  std::printf("XTF et JSF abîmés (coupés, marque, taille, voie, entête, format, coordonnées projetées) : OK\n");

  // ---- traitements : mosaïque d'une même navigation donnée identique bit pour bit au .sl2
  std::vector<TrackPoint> track;
  for (const auto& p : P) {
    TrackPoint t;
    t.tUs = p.utcMs * 1000;
    t.lat = p.lat;
    t.lon = p.lon;
    t.headingDeg = p.headDeg;
    track.push_back(t);
  }
  TimeAlignResult al;
  al.hbNavigation = true;
  const TrackNavigation nav(track, al);
  auto mosaic = [&](const std::string& path, const PingNavigation* n, SideScanMosaic& m, SideScanInfo& info) {
    SideScanOptions o;
    o.nav = n;
    o.autoOffset = false;
    o.pixel = 0.1;
    return BuildSideScanMosaic(path, o, m, info, err);
  };
  SideScanMosaic mRef;
  SideScanInfo iRef;
  CHECK(mosaic(sl2, &nav, mRef, iRef) && iRef.used > 350);
  const std::string refPrint = sonar_synth::MosaicPrint(mRef);
  std::printf("Mosaïque .sl2 (navigation donnée) : %lld pings placés, %lld pixels\n", iRef.used, (long long)iRef.pixels);
  for (const auto& f : {x8, x16, xold, j0, jw, jm}) {
    SideScanMosaic m;
    SideScanInfo info;
    CHECK(mosaic(f, &nav, m, info));
    uint64_t both = 0;
    double maxAbs = 0;
    const uint64_t only = Diff(mRef, m, both, maxAbs);
    std::printf("  %s : %lld pings placés, pixels propres à l'une des deux %llu, communs %llu, écart maximal %.3g\n",
                fs::u8path(f).filename().u8string().c_str(), info.used, (unsigned long long)only,
                (unsigned long long)both, maxAbs);
    if (f == jm) {  // un ping sans tribord : la mosaïque diffère autour de ce ping seulement
      CHECK(only < 2000 && info.used == iRef.used);
      continue;
    }
    CHECK(sonar_synth::MosaicPrint(m) == refPrint && info.used == iRef.used && info.lo == iRef.lo && info.hi == iRef.hi);
  }
  std::printf("Mosaïques XTF (8 et 16 bits, format ancien) et JSF (poids, bords dans les deux ordres) = mosaïque .sl2, "
              "bit pour bit (navigation donnée) : OK\n");

  // ---- navigation du journal : positions du .sl2 en Mercator Lowrance (entiers), XTF en degrés rendus en demi-cercles
  // (9 mm), JSF au 1/10 000 de minute (0,18 m en latitude) : pixels du bord seulement
  {
    SideScanOptions o;
    o.autoOffset = false;
    o.pixel = 0.1;
    SideScanMosaic m0;
    SideScanInfo i0;
    CHECK(BuildSideScanMosaic(sl2, o, m0, i0, err));
    for (const auto& f : {x8, j0}) {
      SideScanMosaic m;
      SideScanInfo info;
      CHECK(BuildSideScanMosaic(f, o, m, info, err));
      uint64_t both = 0;
      double maxAbs = 0;
      const uint64_t only = Diff(m0, m, both, maxAbs);
      std::printf("  navigation du journal, %s : pixels propres à l'une des deux %llu sur %llu (%.2f %%)\n",
                  fs::u8path(f).filename().u8string().c_str(), (unsigned long long)only, (unsigned long long)both,
                  100.0 * double(only) / double(both));
      // XTF : moins de 1 % ; JSF : positions bruitées de ±0,09 m d'un ping à l'autre, moins de 10 %
      CHECK(info.used == i0.used && double(only) < (f == x8 ? 0.01 : 0.10) * double(both));
    }
  }
  std::printf("Mosaïque par la navigation du journal : XTF et JSF proches du .sl2 : OK\n");

  // ---- échogramme, mosaïque au fil des pings, pings du recalage
  {
    SonarLog a, b;
    CHECK(a.Open(sl2, err) && a.BuildIndex(err) && b.Open(j0, err) && b.BuildIndex(err));
    EchogramRequest rq;
    rq.channel = 5;
    rq.t0Us = kT0 * 1000;
    rq.t1Us = P.back().utcMs * 1000;
    rq.width = 400;
    rq.height = 200;
    rq.topM = -kRange;
    rq.bottomM = kRange;
    EchogramImage ia, ib;
    CHECK(RenderEchogram(a, rq, ia, err) && RenderEchogram(b, rq, ib, err));
    size_t npx = 0;
    for (size_t i = 0; i < ia.px.size(); ++i) npx += ia.px[i] != ib.px[i];
    std::printf("  échogramme : %d et %d colonnes, %zu pixels différents\n", ia.columns, ib.columns, npx);
    CHECK(ia.px == ib.px && ia.columns == ib.columns && ia.columns > 250);  // demi-tour de 30 s sans ping
    const auto ca = EchogramChannels(a), cb = EchogramChannels(b);
    CHECK(!cb.empty() && cb[0].channel == 5 && cb[0].pings == ca[0].pings && cb[0].bottomM == ca[0].bottomM);
    LiveSideScanOptions lo;
    lo.pixel = 0.1;
    LiveSideScan la(lo), lb(lo);
    for (int pass = 0; pass < 2; ++pass) {
      SonarLog& log = pass ? b : a;
      LiveSideScan& ls = pass ? lb : la;
      for (uint32_t k : log.ChannelFrames(5)) {
        LivePing lp;
        CHECK(LivePingOf(log, log.Frames()[k], lp));
        NavState ns;
        lp.navOk = nav.At(lp.tUs, ns);
        lp.nav = ns;
        CHECK(ls.Push(lp));
      }
      ls.Finish();
    }
    CHECK(sonar_synth::MosaicPrint(la.Mosaic()) == sonar_synth::MosaicPrint(lb.Mosaic()));
    LogPings pa, pb;
    CHECK(ReadLogPings(a, pa) && ReadLogPings(b, pb) && pa.channel == 5 && pb.channel == 5);
    CHECK(pa.pings.size() == pb.pings.size() && pa.dateKnown && pb.dateKnown);
    for (size_t k = 0; k < pa.pings.size(); ++k)
      CHECK(pa.pings[k].tUs == pb.pings[k].tUs && std::fabs(pa.pings[k].depthM - pb.pings[k].depthM) < 1e-5);
  }
  std::printf("Échogramme, mosaïque au fil des pings et pings du recalage identiques au .sl2 : OK\n");

  // ---- vitesse de lecture (Next + Samples, voie latérale)
  for (const auto& f : {sl2, x8, x16, j0}) {
    SonarLog log;
    CHECK(log.Open(f, err));
    const auto t0 = std::chrono::steady_clock::now();
    long long n = 0;
    for (int rep = 0; rep < 5; ++rep) {
      log.Rewind();
      SonarFrame fr;
      while (log.Next(fr))
        if (fr.channel == 5 && log.Samples(fr)) ++n;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  lecture %s : %.0f pings latéraux/s (%d échantillons par bord)\n",
                fs::u8path(f).filename().u8string().c_str(), double(n) / std::max(s, 1e-9), kN);
  }
  return 0;
}

// Relevé brut d'un JSF (aide aux essais en local) : messages par type, sous-système et voie ; pour les messages 80,
// drapeaux de validité vus et champs bruts de navigation du premier ping de chaque sous-système (positions
// relevées dans SonarLogJsf.cpp, document EdgeTech 0023492 rév. S). Début des messages d'autres types s'il est
// lisible en texte (sans rien supposer de leur contenu).
void JsfCensus(const std::string& path) {
  FILE* in = bathycore::util::OpenUtf8(path, "rb");
  if (!in) return;
  struct Key {
    int type, sub, chan;
    bool operator<(const Key& o) const {
      return type != o.type ? type < o.type : sub != o.sub ? sub < o.sub : chan < o.chan;
    }
  };
  std::map<Key, long long> count;
  std::map<int, uint16_t> validOr;   // sous-système -> OU des drapeaux de validité
  std::map<int, long long> nonZeroPos;
  std::map<int, std::string> first;  // sous-système -> champs du premier ping
  std::map<int, std::string> text;   // type -> début lisible
  std::vector<uint8_t> body;
  uint8_t h[16];
  long long msgs = 0;
  auto u16 = [](const uint8_t* b) { return (unsigned)b[0] | (unsigned)b[1] << 8; };
  auto i16 = [&](const uint8_t* b) { return (int)(int16_t)u16(b); };
  auto u32 = [](const uint8_t* b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
  };
  auto i32 = [&](const uint8_t* b) { return (long long)(int32_t)u32(b); };
  while (std::fread(h, 1, 16, in) == 16) {
    if (u16(h) != 0x1601) {
      std::printf("relevé JSF : marque absente au message %lld, relevé arrêté\n", msgs);
      break;
    }
    const int type = (int)u16(h + 4), sub = h[7], chan = h[8];
    const long long size = i32(h + 12);
    if (size < 0 || size > (1 << 28)) break;
    ++count[{type, sub, chan}];
    ++msgs;
    body.resize((size_t)size);
    if (size > 0 && std::fread(body.data(), 1, (size_t)size, in) != (size_t)size) break;
    const uint8_t* b = body.data();
    if (type == 80 && size >= 240) {
      const uint16_t v = (uint16_t)u16(b + 30);
      validOr[sub] |= v;
      if (i32(b + 80) != 0 || i32(b + 84) != 0) ++nonZeroPos[sub];
      if (!first.count(sub)) {
        char t[400];
        std::snprintf(t, sizeof t,
                      "validité 0x%04X, unités %d, longitude brute %lld, latitude brute %lld, cap brut %u, "
                      "route brute %d, vitesse brute %d, altitude brute %lld mm, année %d, jour %d",
                      v, i16(b + 88), i32(b + 80), i32(b + 84), u16(b + 172), i16(b + 192), i16(b + 194),
                      i32(b + 144), i16(b + 156), i16(b + 158));
        first[sub] = t;
      }
    } else if (type != 80 && !text.count(type) && size > 0) {
      std::string t;
      size_t printable = 0;
      for (long long k = 0; k < size && t.size() < 80; ++k) {
        const uint8_t c = b[k];
        if (c >= 32 && c < 127) {
          t += (char)c;
          ++printable;
        } else if (c == 0 && !t.empty()) {
          break;
        } else {
          t += '.';
        }
      }
      text[type] = printable * 4 >= t.size() * 3 ? t : std::string();
    }
  }
  std::fclose(in);
  std::printf("relevé JSF : %lld messages\n", msgs);
  for (const auto& [k, n] : count)
    std::printf("  type %d, sous-système %d, voie %d : %lld\n", k.type, k.sub, k.chan, n);
  for (const auto& [sub, v] : validOr)
    std::printf("  messages 80, sous-système %d : drapeaux de validité vus 0x%04X, positions non nulles %lld ; "
                "premier : %s\n", sub, v, nonZeroPos[sub], first[sub].c_str());
  for (const auto& [type, t] : text)
    if (!t.empty()) std::printf("  type %d, début en texte : %s\n", type, t.c_str());
}

// ------------------------------------------------------------------ aides aux essais en local
int Describe(const std::string& path, const std::string& csv) {
  SonarLog log;
  std::string err;
  if (!log.Open(path, err)) {
    std::printf("illisible : %s\n", err.c_str());
    return 1;
  }
  const bool full = log.BuildIndex(err);
  std::printf("journal : %s\nformat : %s, version %d ; date du premier ping %u (s depuis 1970)\n", path.c_str(),
              log.Kind(), log.Version(), log.StartDate());
  std::printf("référence des niveaux : %+d ; lecture : %s%s%s\n", log.LevelOffset(),
              full && log.End() == LogEnd::kEnd ? "jusqu'au bout" : "arrêtée", log.EndDetail().empty() ? "" : " : ",
              log.EndDetail().c_str());
  for (const auto& n : log.Notes()) std::printf("remarque : %s\n", n.c_str());
  if (std::strcmp(log.Kind(), "JSF") == 0) JsfCensus(path);
  for (uint16_t c : log.Channels()) {
    const auto& v = log.ChannelFrames(c);
    if (v.empty()) continue;
    const SonarFrame& f = log.Frames()[v.front()];
    const SonarFrame& l = log.Frames()[v.back()];
    std::printf("voie %u : %zu pings, %.1f kHz, %u échantillons, de %.1f à %.1f m, %.1f s\n", (unsigned)c, v.size(),
                f.FreqKHz(), (unsigned)f.samples, f.UpperM(), f.LowerM(), double(log.UtcUs(l) - log.UtcUs(f)) * 1e-6);
  }
  const auto& side = log.ChannelFrames(5);
  FILE* o = csv.empty() ? nullptr : bathycore::util::OpenUtf8(csv, "wb");
  if (!csv.empty() && !o) {
    std::printf("impossible d'écrire %s\n", csv.c_str());
    return 1;
  }
  if (o) std::fprintf(o, "index;utc_us;lat;lon;cap_deg;vitesse_kn;hauteur_m;portee_m;echantillons;niveau_moyen\n");
  for (size_t k = 0; k < side.size(); ++k) {
    const SonarFrame& f = log.Frames()[side[k]];
    const uint8_t* d = log.Samples(f);
    double mean = 0;
    for (int j = 0; d && j < f.samples; ++j) mean += d[j];
    if (f.samples) mean /= f.samples;
    const double hd = (f.flags & kFlagHeading) ? f.headingRad * 180 / M_PI : NAN;
    const double lat = f.HasPosition() ? f.Lat() : NAN, lon = f.HasPosition() ? f.Lon() : NAN;
    if (k < 5)
      std::printf("ping %zu : %lld µs, %.8f %.8f, cap %.2f°, %.2f nœuds, hauteur %.2f m, portée %.2f m, niveau moyen "
                  "%.1f\n", k, (long long)log.UtcUs(f), lat, lon, hd, f.gpsSpeedKn, f.DepthM(), f.LowerM(), mean);
    if (o)
      std::fprintf(o, "%u;%lld;%.9f;%.9f;%.3f;%.3f;%.3f;%.3f;%u;%.2f\n", (unsigned)f.index, (long long)log.UtcUs(f),
                   lat, lon, hd, f.gpsSpeedKn, f.DepthM(), f.LowerM(), (unsigned)f.samples, mean);
  }
  if (o) std::fclose(o);
  // Sens du bord bâbord, sans regarder l'image : la colonne d'eau (avant le premier écho du fond, sur la hauteur
  // au-dessus du fond) est sombre et doit être côté centre sur les deux bords. Niveaux moyens sur cette largeur,
  // côté centre et côté large, bord par bord.
  double pin = 0, pout = 0, sin_ = 0, sout = 0;
  size_t used = 0;
  for (uint32_t k : side) {
    const SonarFrame& f = log.Frames()[k];
    const double alt = f.DepthM(), rng = f.LowerM();
    if (!std::isfinite(alt) || !(rng > 0) || f.samples < 20) continue;
    const double w = std::clamp(alt / rng, 0.02, 0.6);
    const int h = f.samples / 2, m = std::max(1, (int)(w * h));
    const uint8_t* d = log.Samples(f);
    if (!d) continue;
    double a = 0, b = 0, c = 0, e = 0;
    for (int j = 0; j < m; ++j) {
      a += d[h - 1 - j];         // bâbord côté centre
      b += d[j];                 // bâbord côté large
      c += d[h + j];             // tribord côté centre
      e += d[2 * h - 1 - j];     // tribord côté large
    }
    pin += a / m;
    pout += b / m;
    sin_ += c / m;
    sout += e / m;
    ++used;
  }
  if (used) {
    pin /= used, pout /= used, sin_ /= used, sout /= used;
    std::printf("colonne d'eau (%zu pings avec hauteur) : bâbord côté centre %.1f, côté large %.1f ; tribord côté centre "
                "%.1f, côté large %.1f : ", used, pin, pout, sin_, sout);
    if (sin_ + 5 < sout && pin + 5 < pout) std::printf("sombre au centre des deux côtés, bâbord dans le bon sens\n");
    else if (sin_ + 5 < sout && pout + 5 < pin) std::printf("BÂBORD PROBABLEMENT À L'ENVERS (sombre au bord extérieur)\n");
    else std::printf("pas de conclusion (colonne d'eau peu marquée)\n");
  } else {
    std::printf("colonne d'eau : aucun ping avec hauteur au-dessus du fond (contrôle du sens du bâbord sauté)\n");
  }
  return 0;
}

int Compare(const std::string& a, const std::string& b) {
  SonarLog la, lb;
  std::string err;
  if (!la.Open(a, err) || !la.BuildIndex(err) || !lb.Open(b, err) || !lb.BuildIndex(err)) {
    std::printf("illisible : %s\n", err.c_str());
    return 1;
  }
  // Pings latéraux appariés par l'heure (au plus 50 ms). Un .sl2 n'a que l'heure de l'écran : quand moins de la
  // moitié des pings s'apparient, le décalage d'heure B − A est estimé (médiane des écarts des pings de même rang
  // quand les deux journaux ont autant de pings, sinon écart des premiers pings), affiché, puis retiré.
  const auto& pa5 = la.ChannelFrames(5);
  const auto& pb5 = lb.ChannelFrames(5);
  std::map<int64_t, uint32_t> tb;
  for (uint32_t k : pb5) tb[lb.UtcUs(lb.Frames()[k])] = k;
  auto pairUp = [&](int64_t shift) {
    std::vector<std::pair<uint32_t, uint32_t>> pr;
    for (uint32_t k : pa5) {
      const int64_t t = la.UtcUs(la.Frames()[k]) + shift;
      auto it = tb.lower_bound(t - 50000);
      if (it != tb.end() && it->first <= t + 50000) pr.emplace_back(k, it->second);
    }
    return pr;
  };
  int64_t shift = 0;
  auto pairs = pairUp(0);
  if (!pa5.empty() && !pb5.empty() && pairs.size() * 2 < std::min(pa5.size(), pb5.size())) {
    std::vector<int64_t> d;
    if (pa5.size() == pb5.size())
      for (size_t k = 0; k < pa5.size(); ++k)
        d.push_back(lb.UtcUs(lb.Frames()[pb5[k]]) - la.UtcUs(la.Frames()[pa5[k]]));
    else
      d.push_back(lb.UtcUs(lb.Frames()[pb5[0]]) - la.UtcUs(la.Frames()[pa5[0]]));
    std::nth_element(d.begin(), d.begin() + (long)(d.size() / 2), d.end());
    shift = d[d.size() / 2];
    pairs = pairUp(shift);
    std::printf("heures : peu de pings à la même heure ; heure de B − heure de A = %.3f s (médiane), retirée pour "
                "l'appariement\n", double(shift) * 1e-6);
  }
  double dt = 0, dpos = 0, dalt = 0, drange = 0;
  // échantillons des pings appariés de même taille : corrélation des niveaux, bord par bord ; bâbord de B aussi
  // retourné (ordre du bord bâbord)
  struct Corr {
    double n = 0, sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    void Add(double x, double y) { n += 1; sa += x; sb += y; saa += x * x; sbb += y * y; sab += x * y; }
    double R() const {
      if (n < 2) return NAN;
      const double c = sab / n - sa / n * sb / n, a = saa / n - sa / n * sa / n, b = sbb / n - sb / n * sb / n;
      return a > 0 && b > 0 ? c / std::sqrt(a * b) : NAN;
    }
  } port, portRev, stbd;
  size_t sameSize = 0;
  std::vector<uint8_t> bufA;
  for (const auto& [ka, kb] : pairs) {
    const SonarFrame& fa = la.Frames()[ka];
    const SonarFrame& fb = lb.Frames()[kb];
    dt = std::max(dt, std::fabs(double(lb.UtcUs(fb) - la.UtcUs(fa) - shift)) * 1e-3);
    if (fa.HasPosition() && fb.HasPosition()) {
      const double e = (fb.Lon() - fa.Lon()) * sonar_synth::kDegM * std::cos(fa.Lat() * M_PI / 180);
      const double n = (fb.Lat() - fa.Lat()) * sonar_synth::kDegM;
      dpos = std::max(dpos, std::hypot(e, n));
    }
    if (std::isfinite(fa.DepthM()) && std::isfinite(fb.DepthM()))
      dalt = std::max(dalt, std::fabs(fa.DepthM() - fb.DepthM()));
    drange = std::max(drange, std::fabs(fa.LowerM() - fb.LowerM()));
    if (fa.samples != fb.samples || fa.samples < 4) continue;
    const uint8_t* da = la.Samples(fa);
    if (!da) continue;
    bufA.assign(da, da + fa.samples);
    const uint8_t* db = lb.Samples(fb);
    if (!db) continue;
    ++sameSize;
    const int h = fa.samples / 2;
    for (int j = 0; j < h; ++j) {
      port.Add(bufA[(size_t)j], db[j]);
      portRev.Add(bufA[(size_t)j], db[h - 1 - j]);
      stbd.Add(bufA[(size_t)(h + j)], db[h + j]);
    }
  }
  std::printf("pings latéraux : A %zu, B %zu, appariés %zu ; écarts maximaux : heure %.3f ms, position %.2f m, "
              "hauteur %.3f m, portée %.3f m\n", pa5.size(), pb5.size(), pairs.size(), dt, dpos, dalt, drange);
  if (sameSize)
    std::printf("échantillons (%zu pings appariés de même taille) : corrélation des niveaux tribord %.3f, bâbord %.3f, "
                "bâbord de B retourné %.3f%s\n", sameSize, stbd.R(), port.R(), portRev.R(),
                portRev.R() > port.R() + 0.2 ? " : LE BORD BÂBORD DE B EST À L'ENVERS PAR RAPPORT À A" : "");
  else
    std::printf("échantillons : aucun ping apparié de même taille (comparaison des échantillons sautée)\n");
  std::printf("(positions : chacune celle de son journal ; antenne et capteur peuvent différer du bras de levier, ce "
              "qui écarte les mosaïques)\n");
  // mosaïques par la navigation de chaque journal, ramenées sur une grille commune (pas de A)
  SideScanOptions o;
  o.autoOffset = false;
  SideScanMosaic ma, mb;
  SideScanInfo ia, ib;
  if (!BuildSideScanMosaic(a, o, ma, ia, err)) {
    std::printf("mosaïque A : %s\n", err.c_str());
    return 1;
  }
  o.pixel = ia.pixel;
  if (!BuildSideScanMosaic(b, o, mb, ib, err)) {
    std::printf("mosaïque B : %s\n", err.c_str());
    return 1;
  }
  const double kx = sonar_synth::kDegM * std::cos(ma.lat0 * M_PI / 180), px = ia.pixel;
  auto key = [&](double lon, double lat) {
    return SideScanMosaic::Key(std::llround(lon * kx / px), std::llround(lat * sonar_synth::kDegM / px));
  };
  std::map<int64_t, float> ga;
  ma.forEach([&](double lon, double lat, float v) { ga[key(lon, lat)] = v; });
  std::map<int64_t, float> gb;
  mb.forEach([&](double lon, double lat, float v) { gb[key(lon, lat)] = v; });
  size_t both = 0;
  double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
  for (const auto& kv : gb) {
    auto it = ga.find(kv.first);
    if (it == ga.end()) continue;
    ++both;
    const double x = it->second, y = kv.second;
    sa += x;
    sb += y;
    saa += x * x;
    sbb += y * y;
    sab += x * y;
  }
  const double n = double(std::max<size_t>(both, 1));
  const double cov = sab / n - sa / n * sb / n, va = saa / n - sa / n * sa / n, vb = sbb / n - sb / n * sb / n;
  const double r = va > 0 && vb > 0 ? cov / std::sqrt(va * vb) : 0;
  std::printf("mosaïques (pas %.2f m) : A %lld pings placés, B %lld ; pixels communs %zu, propres à A %zu, à B %zu ; "
              "corrélation des niveaux %.3f\n", px, ia.used, ib.used, both, ga.size() - both, gb.size() - both, r);
  return 0;
}

}  // namespace

static int Main(int argc, char** argv) {
  bool keep = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--decrire" && i + 1 < argc) {
      std::string csv;
      for (int j = i + 2; j + 1 < argc; ++j)
        if (std::string(argv[j]) == "--csv") csv = argv[j + 1];
      return Describe(argv[i + 1], csv);
    }
    if (a == "--comparer" && i + 2 < argc) return Compare(argv[i + 1], argv[i + 2]);
  }
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--dir" && i + 1 < argc) gDir = argv[++i];
    else if (std::string(argv[i]) == "--garder") keep = true;
  }
  if (gDir.empty()) {
    std::printf("usage : test_sonar_xtf --dir <dossier> [--garder] | --decrire <journal> [--csv <fichier>] | "
                "--comparer <journal A> <journal B>\n");
    return 2;
  }
  std::error_code ec;
  fs::remove_all(fs::u8path(gDir), ec);
  fs::create_directories(fs::u8path(gDir));
  const int r = Run();
  if (r == 0 && !keep) fs::remove_all(fs::u8path(gDir), ec);
  if (r == 0) std::printf("Tous les essais XTF / JSF réussis\n");
  return r;
}

#if defined(_WIN32)
// Arguments en UTF-8 (chemins accentués) et sortie de la console en UTF-8.
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) a.push_back(fs::path(argv[i]).u8string());
  std::vector<char*> p;
  for (auto& x : a) p.push_back(x.data());
  return Main(argc, p.data());
}
#else
int main(int argc, char** argv) { return Main(argc, argv); }
#endif
