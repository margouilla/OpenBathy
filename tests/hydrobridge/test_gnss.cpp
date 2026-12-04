// OpenBathy - HydroBridge : essais de la qualité GNSS et de l'estime (consigne T11, recettes « direct » 0.6 et 0.7)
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

// Recette 0.6 sur des phrases NMEA 0183 fabriquées (A-VALIDER Q39), bateau à 1e-5° de latitude par seconde vers
// le nord, heure du PC (gnssClock = false) :
// 1. estime de HydroBridge quand le GNSS se tait : sondes fix 6, drapeau estime, « douteuses » puis « rejetées »
//    au-delà de dr_max ; état gnss (hbDr) ;
// 2. choix du récepteur : meilleur depuis 5 s, changement immédiat quand le suivi se tait ; changements notés ;
// 3. saut de position écarté et compté ; nouvelle trace après 3 positions concordantes ;
// 4. position figée : écartée dès la 3e répétition, estime de HydroBridge pendant ;
// 5. géométrie faible (HDOP > 5, moins de 4 satellites) : sondes douteuses, comptées ;
// 6. estime par le cap (HDT) et la vitesse surface (VHW) sans route ni vitesse fond ;
// 7. réglages : section « gnss » (dr_max_s, k : bornes, écriture, recette).

#include "app/Config.h"
#include "process/DirectRecipe.h"

#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      return 1;                                                   \
    }                                                             \
  } while (0)

using bathycore::model::Sounding;
using bathycore::model::SoundingState;
using namespace hb;

namespace {

constexpr int64_t S = 1000000000LL;
constexpr int64_t MS = 1000000LL;
constexpr int64_t kPc = 1795687200LL * S;  // 2026-11-26T10:00:00Z au temps 0
constexpr double kLat0 = 48.0;
constexpr double kRate = 1e-5;  // ° de latitude par seconde

// Mètres par degré de latitude à 48° (rayon de courbure méridien WGS84)
double MetersPerDegLat() {
  const double a = 6378137.0, e2 = 6.69437999014e-3, phi = kLat0 * 3.14159265358979323846 / 180.0;
  const double w = 1 - e2 * std::sin(phi) * std::sin(phi);
  return a * (1 - e2) / std::pow(w, 1.5) * 3.14159265358979323846 / 180.0;
}

const double kSpeed = kRate * MetersPerDegLat();  // m/s (≈ 1,11)

std::string Nmea(const std::string& body) {
  unsigned x = 0;
  for (char c : body) x ^= static_cast<unsigned char>(c);
  char t[8];
  std::snprintf(t, sizeof t, "*%02X\r\n", x);
  return "$" + body + t;
}

double Truth(int64_t t) { return kLat0 + kRate * double(t) / double(S); }

struct Ev {
  int64_t t;
  int src;
  std::string s;
};

// Position d'un récepteur : RMC (route 0°, vitesse fond, sauf `course` faux) et GGA de la même seconde
struct Pos {
  int src = 0;
  std::string talker = "GP";
  int quality = 4;
  double hdop = 0.8;
  int sats = 12;
  bool rmc = true;
};

void AddPos(std::vector<Ev>& ev, const Pos& p, int64_t t, double lat) {
  const int64_t ms = (t / MS) % 1000, sec = t / S;
  char tod[48], la[64];
  std::snprintf(tod, sizeof tod, "10%02d%02d.%02d", int(sec / 60), int(sec % 60), int(ms / 10));
  const double dm = (lat - 48.0) * 60.0;
  std::snprintf(la, sizeof la, "48%09.6f", dm);
  if (p.rmc) {
    char kn[48];
    std::snprintf(kn, sizeof kn, "%.4f", kSpeed * 3600.0 / 1852.0);
    // indicateur de mode cohérent avec la qualité de GGA (R : RTK fixe, F : flottant, D : DGNSS, A : autonome)
    const char* mode = p.quality == 4 ? "R" : p.quality == 5 ? "F" : p.quality == 2 ? "D" : "A";
    ev.push_back({t, p.src, Nmea(p.talker + "RMC," + tod + ",A," + la + ",N,00400.000000,W," + kn +
                                 ",0.0,261126,,," + mode)});
  }
  char gga[256];
  std::snprintf(gga, sizeof gga, "%sGGA,%s,%s,N,00400.000000,W,%d,%02d,%.1f,1.0,M,50.0,M,,", p.talker.c_str(), tod,
                la, p.quality, p.sats, p.hdop);
  ev.push_back({t, p.src, Nmea(gga)});
}

void AddDepths(std::vector<Ev>& ev, int src, int64_t from, int64_t to) {
  for (int64_t t = from; t <= to; t += 500 * MS) ev.push_back({t, src, Nmea("SDDPT,10.0,0.5")});
}

process::DirectRecipe Make(const std::vector<std::string>& conns) {
  process::RecipeOptions o;
  o.gnssClock = false;
  std::vector<process::RecipeSource> src;
  for (size_t i = 0; i < conns.size(); ++i) src.push_back({conns[i], "UDP:127.0.0.1:" + std::to_string(i + 1)});
  return process::DirectRecipe(o, src, [](int64_t m) { return m + kPc; });
}

std::vector<Sounding> Run(process::DirectRecipe& r, std::vector<Ev> ev, int64_t end) {
  std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
  std::vector<Sounding> out;
  for (const auto& e : ev) {
    r.onSentence(e.src, e.t, e.s);
    r.poll(e.t, out);
  }
  r.poll(end, out);
  return out;
}

int64_t Mono(const Sounding& s) { return int64_t(s.t_us) * 1000 - kPc; }

double ErrM(const Sounding& s) { return (s.lat - Truth(Mono(s))) * MetersPerDegLat(); }

// ---------------------------------------------------------------- 1. estime de HydroBridge
int TestSilence() {
  auto r = Make({"gnss", "sonde"});
  std::vector<Ev> ev;
  for (int i = 0; i <= 9; ++i) AddPos(ev, Pos(), i * S + 100 * MS, Truth(i * S + 100 * MS));
  AddDepths(ev, 1, 250 * MS, 22 * S);
  std::vector<Sounding> c;
  {
    std::vector<Ev> part(ev.begin(), ev.end());
    std::stable_sort(part.begin(), part.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    for (const auto& e : part) {
      r.onSentence(e.src, e.t, e.s);
      r.poll(e.t, c);
    }
  }
  const auto g = r.gnss();
  CHECK(g.hbDr && g.drSinceUs > 0 && std::fabs(g.drSpeedMs - kSpeed) < 1e-3 && g.drCogDeg == 0.0);
  r.poll(60 * S, c);
  CHECK(c.size() == 44);
  int dr = 0, rejected = 0;
  for (const auto& s : c) {
    const int64_t t = Mono(s);
    if (t < 9 * S + 100 * MS) {
      CHECK(!s.deadReckoning && s.fix == 4 && s.state == SoundingState::Valid && std::fabs(ErrM(s)) < 0.01);
      continue;
    }
    ++dr;
    CHECK(s.deadReckoning && s.fix == 6 && std::fabs(ErrM(s)) < 0.01);  // route et vitesse exactes
    const bool late = t - (9 * S + 100 * MS) > 10 * S;  // dr_max 10 s
    CHECK(s.state == (late ? SoundingState::Rejected : SoundingState::Doubtful));
    if (late) ++rejected;
  }
  CHECK(dr == 26 && rejected == 6 && r.counters().hbDeadReckoning == 26);
  std::printf("estime de HydroBridge (GNSS muet) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. choix du récepteur
int TestSwitch() {
  auto r = Make({"gnss", "gnss2", "sonde"});
  std::vector<Ev> ev;
  Pos a;  // autonome
  a.quality = 1;
  Pos b;  // RTK fixe
  b.src = 1;
  b.talker = "GN";
  for (int i = 0; i <= 25; ++i) AddPos(ev, a, i * S + 100 * MS, Truth(i * S + 100 * MS));
  for (int i = 2; i <= 14; ++i) AddPos(ev, b, i * S + 200 * MS, Truth(i * S + 200 * MS));
  AddDepths(ev, 2, 250 * MS, 24 * S);
  const auto c = Run(r, ev, 60 * S);
  const auto sw = r.gnssSwitches();
  CHECK(sw.size() == 3 && r.counters().gnssSwitches == 2);
  CHECK(sw[0].from.empty() && sw[0].to == "gnss/GP" && sw[0].utcNs == kPc + 100 * MS);
  CHECK(sw[1].from == "gnss/GP" && sw[1].to == "gnss2/GN" && sw[1].utcNs == kPc + 7 * S + 200 * MS);  // 5 s
  CHECK(sw[2].from == "gnss2/GN" && sw[2].to == "gnss/GP" && sw[2].utcNs == kPc + 16 * S + 100 * MS);  // > 1,5 s
  for (const auto& s : c) {
    const int64_t t = Mono(s);
    CHECK(!s.deadReckoning && s.state == SoundingState::Valid && std::fabs(ErrM(s)) < 0.01);
    if (t > 7 * S + 200 * MS && t < 14 * S + 200 * MS) CHECK(s.fix == 4);
    if (t < 7 * S || t > 16 * S) CHECK(s.fix == 1);
  }
  std::printf("choix du récepteur : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 3. saut, nouvelle trace
int TestJump() {
  auto r = Make({"gnss", "sonde"});
  const double off = 50.0 / MetersPerDegLat();
  std::vector<Ev> ev;
  for (int i = 0; i <= 20; ++i) {
    const int64_t t = i * S + 100 * MS;
    AddPos(ev, Pos(), t, Truth(t) + (i == 5 || i >= 10 ? off : 0.0));
  }
  AddDepths(ev, 1, 250 * MS, 19 * S);
  const auto c = Run(r, ev, 60 * S);
  const auto n = r.counters();
  CHECK(n.gnssJumps == 1 && n.gnssNewTracks == 1);
  for (const auto& s : c) {
    const int64_t t = Mono(s);
    if (t < 9 * S + 100 * MS) CHECK(std::fabs(ErrM(s)) < 0.01);  // saut de 5 s écarté
    if (t > 10 * S + 100 * MS) CHECK(std::fabs(ErrM(s) - 50.0) < 0.01);  // nouvelle trace acceptée
  }
  std::printf("saut de position, nouvelle trace : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 4. position figée
int TestFreeze() {
  auto r = Make({"gnss", "sonde"});
  std::vector<Ev> ev;
  for (int i = 0; i <= 20; ++i) {
    const int64_t t = i * S + 100 * MS;
    AddPos(ev, Pos(), t, Truth(i >= 5 && i <= 9 ? 5 * S + 100 * MS : t));
  }
  AddDepths(ev, 1, 250 * MS, 19 * S);
  const auto c = Run(r, ev, 60 * S);
  CHECK(r.counters().gnssFrozen == 1);
  int dr = 0;
  for (const auto& s : c) {
    const int64_t t = Mono(s);
    if (t > 6 * S + 100 * MS && t < 10 * S + 100 * MS) {  // 6 s acceptée (2e) ; 7 à 9 s écartées
      CHECK(s.deadReckoning && s.fix == 6 && s.state == SoundingState::Doubtful);
      CHECK(std::fabs(ErrM(s) + 1.0 * kSpeed) < 0.01);  // estime depuis la 2e (en retard d'1 s)
      ++dr;
    } else {
      CHECK(!s.deadReckoning);
    }
    if (t < 5 * S + 100 * MS || t > 10 * S + 100 * MS) CHECK(std::fabs(ErrM(s)) < 0.01);
  }
  CHECK(dr == 8);
  std::printf("position figée : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 5. géométrie faible
int TestWeak() {
  auto r = Make({"gnss", "sonde"});
  std::vector<Ev> ev;
  for (int i = 0; i <= 20; ++i) {
    Pos p;
    if (i >= 5 && i <= 7) p.hdop = 6.0;
    if (i >= 12 && i <= 14) p.sats = 3;
    const int64_t t = i * S + 100 * MS;
    AddPos(ev, p, t, Truth(t));
  }
  AddDepths(ev, 1, 250 * MS, 19 * S);
  const auto c = Run(r, ev, 60 * S);
  int weak = 0;
  for (const auto& s : c) {
    const int64_t t = Mono(s);
    // position faible avant la sonde (RMC puis GGA : la sonde précédente est résolue dès RMC, avant le HDOP)
    const bool w = (t > 5 * S + 100 * MS && t < 8 * S + 100 * MS) || (t > 12 * S + 100 * MS && t < 15 * S + 100 * MS);
    CHECK(s.state == (w ? SoundingState::Doubtful : SoundingState::Valid) && !s.deadReckoning);
    if (w) ++weak;
  }
  CHECK(weak == 12 && r.counters().weakGeometry == 12);
  std::printf("géométrie faible : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 6. estime par cap et vitesse surface
int TestHeadingStw() {
  auto r = Make({"gnss", "sonde"});
  std::vector<Ev> ev;
  Pos p;
  p.rmc = false;  // pas de route ni de vitesse fond
  for (int i = 0; i <= 9; ++i) AddPos(ev, p, i * S + 100 * MS, Truth(i * S + 100 * MS));
  char vhw[128];
  std::snprintf(vhw, sizeof vhw, "VWVHW,,T,,M,%.4f,N,%.4f,K", kSpeed * 3600.0 / 1852.0, kSpeed * 3.6);
  for (int i = 0; i <= 20; ++i) {
    ev.push_back({i * S + 50 * MS, 0, Nmea("HEHDT,0.0,T")});
    ev.push_back({i * S + 60 * MS, 0, Nmea(vhw)});
  }
  AddDepths(ev, 1, 250 * MS, 15 * S);
  const auto c = Run(r, ev, 60 * S);
  int dr = 0;
  for (const auto& s : c)
    if (Mono(s) > 9 * S + 100 * MS) {
      CHECK(s.deadReckoning && s.fix == 6 && std::fabs(ErrM(s)) < 0.01);
      ++dr;
    }
  CHECK(dr == 12);
  // sans vitesse surface : pas d'estime, dernière position gardée 3 s puis sondes écartées
  auto r2 = Make({"gnss", "sonde"});
  std::vector<Ev> ev2;
  for (const auto& e : ev)
    if (e.s.find("VHW") == std::string::npos) ev2.push_back(e);
  const auto c2 = Run(r2, ev2, 60 * S);
  for (const auto& s : c2) CHECK(!s.deadReckoning && Mono(s) <= 12 * S + 100 * MS);
  std::printf("estime par cap et vitesse surface : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 7. réglages
int TestConfig() {
  const auto parse = [](const std::string& text, app::AppConfig& c, std::vector<std::string>& errs) {
    bathycore::util::Json j;
    std::string e;
    if (!bathycore::util::Json::Parse(text, j, e)) return false;
    return app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), c, errs);
  };
  app::AppConfig c;
  std::vector<std::string> errs;
  CHECK(parse("{}", c, errs) && c.drMaxS == 10 && c.drK == 0.05);  // valeurs par défaut (Q39 b)
  CHECK(parse(R"({"gnss":{"dr_max_s":20,"k":0.1}})", c, errs) && errs.empty() && c.drMaxS == 20 && c.drK == 0.1);
  const process::RecipeOptions o = app::RecipeFromConfig(c);
  CHECK(o.drMaxNs == 20 * S && o.drK == 0.1);
  const std::string js = app::ConfigToJson(c, false);
  CHECK(js.find(R"("gnss":{"dr_max_s":20,"k":0.1})") != std::string::npos);
  app::AppConfig c2;
  CHECK(parse(js, c2, errs) && c2.drMaxS == 20 && c2.drK == 0.1);
  for (const char* bad : {R"({"gnss":{"dr_max_s":61}})", R"({"gnss":{"k":-0.1}})", R"({"gnss":{"k":"0.1"}})"}) {
    app::AppConfig x;
    errs.clear();
    CHECK(!parse(bad, x, errs) && !errs.empty());
  }
  std::printf("réglages gnss : OK\n");
  // tvu (recette 0.9, A-VALIDER Q41 b) : section « tvu », réglage facultatif par sondeur (valeurs absentes : celles
  // de la section), réécrits, relus, passés à la recette
  CHECK(parse("{}", c, errs) && c.tvu.aM == 0.10 && c.tvu.b == 0.005 && c.tvu.draftM == 0.05 &&
        c.tvuHeaveM == 0.05 && c.tvuHeaveMissingM == 0.25);
  errs.clear();
  CHECK(parse(R"({"tvu":{"a_m":0.2,"heave_missing_m":0.3},)"
              R"("sounders":[{"key":"nmea/SD","transducer_depth_m":0.6,"tvu":{"b":0.01}},)"
              R"({"key":"nmea/XX","transducer_depth_m":0.6}]})", c, errs) && errs.empty());
  CHECK(c.tvu.aM == 0.2 && c.tvuHeaveMissingM == 0.3 && c.sounders.size() == 2 && c.sounders[0].hasTvu &&
        c.sounders[0].tvu.aM == 0.2 && c.sounders[0].tvu.b == 0.01 && c.sounders[0].tvu.draftM == 0.05 &&
        !c.sounders[1].hasTvu);
  const process::RecipeOptions ot = app::RecipeFromConfig(c);
  CHECK(ot.tvuDefault.aM == 0.2 && ot.tvuHeaveMissingM == 0.3 && ot.tvu.size() == 1 &&
        ot.tvu.at("nmea/SD").b == 0.01);
  const std::string jt = app::ConfigToJson(c, false);
  CHECK(jt.find(R"("tvu":{"a_m":0.2,"b":0.005,"draft_m":0.05,"heave_m":0.05,"heave_missing_m":0.3})") !=
            std::string::npos &&
        jt.find(R"("tvu":{"a_m":0.2,"b":0.01,"draft_m":0.05})") != std::string::npos);
  app::AppConfig c3;
  CHECK(parse(jt, c3, errs) && app::ConfigToJson(c3, false) == jt);
  for (const char* bad : {R"({"tvu":{"a_m":6}})", R"({"tvu":{"b":0.2}})", R"({"tvu":{"heave_m":-1}})",
                          R"({"tvu":{"heave_missing_m":"0.3"}})", R"({"tvu":{"c":1}})",
                          R"({"sounders":[{"key":"nmea/SD","transducer_depth_m":0.6,"tvu":{"draft_m":3}}]})",
                          R"({"sounders":[{"key":"nmea/SD","transducer_depth_m":0.6,"tvu":{"heave_m":0.1}}]})"}) {
    app::AppConfig x;
    errs.clear();
    CHECK(!parse(bad, x, errs) && !errs.empty());
  }
  std::printf("réglages tvu : OK\n");
  return 0;
}

int Main() {
  if (TestSilence() || TestSwitch() || TestJump() || TestFreeze() || TestWeak() || TestHeadingStw() || TestConfig())
    return 1;
  std::printf("qualité GNSS et estime : tout est bon\n");
  return 0;
}

}  // namespace

int main() {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  return Main();
}
