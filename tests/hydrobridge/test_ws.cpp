// OpenBathy - HydroBridge : essais du service du direct (recette « direct », lots de sondes, WebSocket C2)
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

// Usage : test_ws --capture <hydrosim_nmea0183.tsv> --expected <hydrosim_c2_attendu.tsv> [--dir <dossier>]
//         test_ws --serve [--udp <port>] [--ws <port>] [--dir <dossier>] [--replay <capture.tsv>] [--speed <x>]
//                         [--forward <adresse:port> | --no-forward]
// --serve : banc d'essai à la main (pas lancé par ctest) — le service du direct tourne jusqu'à « Entrée » :
//   écoute NMEA 0183 en UDP sur 127.0.0.1:<port> (10110 par défaut : sortie de HydroSim) et WebSocket sur toutes
//   les interfaces (10120 par défaut) ; session marquée simulée ; avec --replay, la capture est rejouée en boucle
//   vers ce port (sans HydroSim). La navigation est renvoyée vers OpenCPN (réglage par défaut : UDP
//   127.0.0.1:10111 ; dans OpenCPN, connexion réseau UDP en entrée seule sur ce port).
// 1. Décodage DPT / DBT / RMC / GGA.
// 2. Recette « direct » sur des phrases fabriquées : chemin DBT puis passage définitif à DPT, immersion inconnue
//    (douteux) ou réglée, attente de la position suivante, aucune position, estime (douteux puis rejeté), statut
//    RMC « V » sans mode, mode simulateur, $PHBSIM.
// 3. Capture HydroSim (données SIMULÉES, jamais DATAtest) rejouée en UDP, accélérée ×4 (×2 avec HB_TEST_LIGHT=1),
//    vers le service : client A du début à la fin, client B coupé puis repris (resume), client brut qui note les
//    status (estime annoncée), client brut final (version refusée, fetch par temps et par seq servis en partie par
//    le .hbj, session inconnue, commande refusée) ; sondes comparées au calcul indépendant de
//    tools/c2_expected.py ; journal .hbj relu.

#include "decode/Nmea0183.h"
#include "io/RawReader.h"
#include "process/DirectRecipe.h"
#include "service/Service.h"

#include "bathycore/c2/Client.h"
#include "bathycore/c2/SessionFetch.h"
#include "bathycore/c2/Messages.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/net/WebSocket.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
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
#include <mmsystem.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      return 1;                                                   \
    }                                                             \
  } while (0)

namespace fs = std::filesystem;
namespace c2 = bathycore::c2;
namespace net = bathycore::net;
using bathycore::model::Sounding;
using bathycore::model::SoundingState;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t S = 1000000000LL;

int64_t MonoNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
void SleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
bool WaitFor(const std::function<bool()>& f, int ms = 10000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    if (f()) return true;
    SleepMs(10);
  }
  return f();
}

// Phrase NMEA avec sa somme de contrôle et « \r\n »
std::string Nmea(const std::string& body) {
  unsigned x = 0;
  for (char c : body) x ^= static_cast<unsigned char>(c);
  char t[8];
  std::snprintf(t, sizeof t, "*%02X\r\n", x);
  return "$" + body + t;
}

// tvu attendue (recette 0.9, A-VALIDER Q41) avec les réglages par défaut : pilonnement `h` (écart-type), bras de
// levier horizontal `lever` non corrigé de l'assiette (0 : assiette appliquée)
double TvuOf(double z, double h, double lever) {
  return 1.96 * std::sqrt(0.01 + 0.005 * 0.005 * z * z + 0.0025 + h * h) + lever * std::sin(5.0 * M_PI / 180.0);
}

// ---------------------------------------------------------------- 1. décodage
int TestDecode() {
  decode::NmeaDepthReading d;
  CHECK(decode::NmeaDepth(Nmea("SDDPT,15.59,0.60,200"), d));
  CHECK(d.kind == decode::DepthSentence::Dpt && d.talker == "SD" && d.hasOffset);
  CHECK(std::fabs(d.belowTransducer - 15.59) < 1e-12 && std::fabs(d.offset - 0.6) < 1e-12);
  CHECK(decode::NmeaDepth(Nmea("IIDPT,4.2,-1.1"), d) && d.hasOffset && d.offset < 0);
  CHECK(decode::NmeaDepth(Nmea("SDDPT,4.2,"), d) && !d.hasOffset);
  CHECK(decode::NmeaDepth(Nmea("SDDBT,51.2,f,15.59,M,8.5,F"), d));
  CHECK(d.kind == decode::DepthSentence::Dbt && std::fabs(d.belowTransducer - 15.59) < 1e-12);
  CHECK(decode::NmeaDepth(Nmea("SDDBT,10.0,f,,M,,F"), d) && std::fabs(d.belowTransducer - 3.048) < 1e-9);
  CHECK(!decode::NmeaDepth("$SDDPT,15.59,0.60,200*00\r\n", d));  // somme fausse
  CHECK(!decode::NmeaDepth("$SDDPT,15.59,0.60,200\r\n", d));     // somme absente
  CHECK(!decode::NmeaDepth(Nmea("SDDPT,,0.6"), d));
  CHECK(!decode::NmeaDepth(Nmea("SDDPT,-1.0,0.6"), d));
  CHECK(!decode::NmeaDepth(Nmea("GPRMC,100000.22,A,4822.80716,N,00429.53773,W,6.01,90.09,261126,1.2,W,R"), d));

  decode::NmeaPositionReading p;
  CHECK(decode::NmeaPosition(Nmea("GPRMC,100000.22,A,4822.80716,N,00429.53773,W,6.01,90.09,261126,1.2,W,R"), p));
  CHECK(!p.gga && p.talker == "GP" && p.fix == 4 && p.statusValid);
  CHECK(std::fabs(p.lat - (48 + 22.80716 / 60)) < 1e-12 && std::fabs(p.lon + (4 + 29.53773 / 60)) < 1e-12);
  CHECK(p.todNs == (10 * 3600) * S + 220000000LL && std::fabs(p.sogMs - 6.01 * 1852 / 3600) < 1e-9);
  CHECK(decode::NmeaPosition(Nmea("GPRMC,100200.22,V,4822.80724,N,00429.23764,W,6.02,89.59,261126,1.2,W,E"), p));
  CHECK(p.fix == 6 && !p.statusValid);
  CHECK(decode::NmeaPosition(Nmea("GPRMC,100200.22,A,3348.1,S,15112.5,E,0,0,261126,,"), p));  // sans mode
  CHECK(p.fix == 1 && p.lat < 0 && p.lon > 0);
  CHECK(decode::NmeaPosition(Nmea("GPRMC,100200.22,V,3348.1,S,15112.5,E,0,0,261126,,"), p) && p.fix == 0);
  CHECK(decode::NmeaPosition(Nmea("GNGGA,100200.22,4822.80724,N,00429.23764,W,6,00,,2.86,M,51.0,M,,"), p));
  CHECK(p.gga && p.fix == 6 && p.satsUsed == 0 && p.hdop < 0 && p.talker == "GN");
  CHECK(decode::NmeaPosition(Nmea("GPGGA,100000.22,4822.80716,N,00429.53773,W,4,15,0.7,2.91,M,51.0,M,,"), p));
  CHECK(p.fix == 4 && p.satsUsed == 15 && std::fabs(p.hdop - 0.7) < 1e-12);
  CHECK(!decode::NmeaPosition(Nmea("GPGGA,100000.22,,,,,0,00,,,M,,M,,"), p));  // sans position
  CHECK(!decode::NmeaPosition(Nmea("GPGGA,100000.22,9122.0,N,00429.5,W,1,05,1.0,0,M,0,M,,"), p));
  std::printf("décodage DPT / DBT / RMC / GGA : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. recette sur des phrases fabriquées
constexpr int64_t kUtc0 = 1795687200LL * S;

process::DirectRecipe MakeRecipe(process::RecipeOptions o = process::RecipeOptions()) {
  return process::DirectRecipe(o, {{"gnss", "UDP:127.0.0.1:1"}, {"sonde", "UDP:127.0.0.1:2"}},
                               [](int64_t mono) { return mono + kUtc0; });
}

// Position GNSS de la seconde i (RMC puis GGA de la même heure)
void Fix(process::DirectRecipe& r, int i, int quality, const char* mode = "A", const char* status = "A") {
  char tod[32], lat[32];
  std::snprintf(tod, sizeof tod, "1000%02d.00", i);
  std::snprintf(lat, sizeof lat, "4800.%04d", i * 6);  // 0,0006' par seconde : 1e-5 °
  r.onSentence(0, i * S, Nmea(std::string("GPRMC,") + tod + "," + status + "," + lat + ",N,00400.0000,W,5.0,90.0,261126,,," + mode));
  char gga[160];
  std::snprintf(gga, sizeof gga, "GPGGA,%s,%s,N,00400.0000,W,%d,10,0.9,1.0,M,50.0,M,,", tod, lat, quality);
  r.onSentence(0, i * S + 1000000, Nmea(gga));
}

int TestRecipe() {
  std::vector<Sounding> out;
  {  // DBT seul, puis DPT : passage définitif
    auto r = MakeRecipe();
    for (int i = 0; i <= 12; ++i) Fix(r, i, 1);
    r.onSentence(1, S / 2, Nmea("SDDBT,39.4,f,12.00,M,6.6,F"));
    r.onSentence(1, 3 * S / 2, Nmea("SDDBT,39.4,f,12.00,M,6.6,F"));
    r.poll(2 * S, out);
    CHECK(out.empty() && r.streams().empty());  // fenêtre de choix (3 s) pas finie
    r.onSentence(1, 5 * S / 2, Nmea("SDDBT,39.4,f,12.00,M,6.6,F"));
    r.poll(3 * S + S / 2 + 1, out);  // 3 s après la première DBT : chemin DBT choisi
    CHECK(out.size() == 3 && r.streams().size() == 1 && r.streams()[0].path == "DBT");
    CHECK(out[0].stream == 1 && out[0].state == SoundingState::Doubtful && std::fabs(out[0].z - 12.0f) < 1e-6);
    CHECK(std::fabs(out[0].lat - (48 + 0.5e-5)) < 1e-9 && out[0].fix == 1 && !out[0].simulated);
    CHECK(out[1].t_us == (kUtc0 + 3 * S / 2) / 1000);
    out.clear();
    r.onSentence(1, 9 * S / 2, Nmea("SDDPT,11.0,0.5"));
    r.onSentence(1, 9 * S / 2 + 1000, Nmea("SDDBT,36.1,f,11.00,M,6.0,F"));
    r.poll(5 * S + S / 2, out);
    CHECK(out.size() == 1 && out[0].stream == 2 && out[0].state == SoundingState::Valid);
    CHECK(std::fabs(out[0].z - 11.5f) < 1e-6);
    auto st = r.streams();
    CHECK(st.size() == 2 && !st[0].active && st[1].active && st[1].path == "DPT");
    CHECK(st[1].sensor == "Sondeur SD (DPT, UDP:127.0.0.1:2)");
    CHECK(r.counters().otherPath == 1);
    out.clear();
    // attente de la position suivante, puis dernière position et « douteux » après 3 s
    r.onSentence(1, 12 * S + S / 2, Nmea("SDDPT,11.0,0.5"));
    r.poll(13 * S, out);
    CHECK(out.empty());
    r.poll(15 * S + S / 2 + 1, out);
    CHECK(out.size() == 1 && out[0].state == SoundingState::Doubtful && std::fabs(out[0].lat - (48 + 12e-5)) < 1e-9);
  }
  {  // aucune position : sonde écartée
    auto r = MakeRecipe();
    r.onSentence(1, S / 2, Nmea("SDDPT,11.0,0.5"));
    out.clear();
    r.poll(S, out);
    CHECK(out.empty() && r.counters().noPosition == 0);
    r.poll(4 * S, out);
    CHECK(out.empty() && r.counters().noPosition == 1);
  }
  {  // estime : douteux pendant 10 s, puis rejeté ; dr_since ; immersion réglée
    process::RecipeOptions o;
    o.transducerDepth["sonde/SD"] = 0.4;
    auto r = MakeRecipe(o);
    for (int i = 0; i <= 16; ++i) Fix(r, i, 6, "E", "V");
    for (int i = 0; i < 15; ++i) r.onSentence(1, i * S + S / 2, Nmea("SDDBT,39.4,f,12.00,M,6.6,F"));
    out.clear();
    r.poll(100 * S, out);
    CHECK(out.size() == 15);
    CHECK(std::fabs(out[0].z - 12.4f) < 1e-6 && out[0].fix == 6 && out[0].deadReckoning);
    CHECK(out[9].state == SoundingState::Doubtful && out[10].state == SoundingState::Rejected);
    CHECK(r.gnss().known && r.gnss().fix == 6 && !r.gnss().valid && r.gnss().drSinceUs == kUtc0 / 1000);
  }
  {  // récepteur ancien sans mode, statut V : fix 0, rejeté ; puis mode simulateur
    auto r = MakeRecipe();
    for (int i = 0; i <= 3; ++i)
      r.onSentence(0, i * S, Nmea("GPRMC,1000" + std::string(i < 10 ? "0" : "") + std::to_string(i) +
                                  ".00,V,4800.0000,N,00400.0000,W,0,0,261126,,"));
    r.onSentence(1, S / 2, Nmea("SDDPT,11.0,0.5"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && out[0].state == SoundingState::Rejected && out[0].fix == 0 && !out[0].simulated);
    CHECK(!r.simulated());
    for (int i = 4; i <= 6; ++i) Fix(r, i, 8, "S");
    r.onSentence(1, 4 * S + S / 2, Nmea("SDDPT,11.0,0.5"));
    r.poll(10 * S, out);
    CHECK(out.size() == 2 && out[1].simulated && out[1].state == SoundingState::Valid && out[1].fix == 8);
    r.onSentence(1, 7 * S, Nmea("PHBSIM,1,s,set,0.0,0"));
    CHECK(r.simulated() && r.sourceSimulated(1) && !r.sourceSimulated(0));
  }
  std::printf("recette « direct » : OK\n");
  return 0;
}

// Corrections navire (recette 0.2, T08) : valeurs calculées à la main ; repère C2 § 1
// Déplacement (m) nord / est entre deux positions, rayons de courbure WGS84 (écrit ici sans relire la recette)
void NorthEast(double lat0, double lon0, double lat1, double lon1, double& n, double& e) {
  const double k = 3.14159265358979323846 / 180.0, a = 6378137.0, e2 = 6.69437999014e-3;
  const double s = std::sin(lat0 * k), w = 1 - e2 * s * s;
  n = (lat1 - lat0) * k * a * (1 - e2) / (w * std::sqrt(w));
  e = (lon1 - lon0) * k * a / std::sqrt(w) * std::cos(lat0 * k);
}

int TestRecipeVessel() {
  std::vector<Sounding> out;
  const double k = 3.14159265358979323846 / 180.0;
  // Positions GNSS (Fix : RMC 5 nœuds route 090, GGA) ; cap, assiette à 10 Hz sur la connexion « gnss »
  const auto feed = [](process::DirectRecipe& r, int seconds, const std::function<std::string(int)>& att) {
    for (int i = 0; i <= seconds; ++i) {
      Fix(r, i, 4, "R");
      for (int j = 0; j < 10 && i < seconds; ++j) {
        const std::string a = att(i * 10 + j);
        if (!a.empty()) r.onSentence(0, i * S + j * S / 10 + 2000000, Nmea(a));
      }
    }
  };
  const auto refLat = [](int64_t mono) { return 48 + 1e-5 * double(mono) / double(S); };  // antenne (Fix)
  process::RecipeOptions o;
  o.transducerDepth["sonde/SD"] = 0.6;
  {  // décalage avant de 2 m, cap 090 par HDT, sans assiette : empreinte 2 m à l'est, z = 12 + 0,6
    o.offset["sonde/SD"] = {{2.0, 0, 0}};
    auto r = MakeRecipe(o);
    feed(r, 4, [](int) { return std::string("GPHDT,90.00,T"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1);
    double n = 0, e = 0;
    NorthEast(refLat(S + S / 2), -4.0, out[0].lat, out[0].lon, n, e);
    CHECK(std::fabs(n) < 1e-3 && std::fabs(e - 2.0) < 1e-3 && std::fabs(out[0].z - 12.6f) < 1e-5);
    CHECK(r.counters().noAttitude == 1 && r.counters().noHeading == 0);
    const auto nav = r.nav();
    CHECK(nav.heading.known && nav.heading.sentence == "HDT" && nav.heading.source == 0 && !nav.attitude.known);
  }
  {  // sans compas : route fond de RMC (090, 2,6 m/s) ; même résultat
    auto r = MakeRecipe(o);
    feed(r, 4, [](int) { return std::string(); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    double n = 0, e = 0;
    CHECK(out.size() == 1);
    NorthEast(refLat(S + S / 2), -4.0, out[0].lat, out[0].lon, n, e);
    CHECK(std::fabs(n) < 1e-3 && std::fabs(e - 2.0) < 1e-3);
    CHECK(r.nav().heading.sentence == "COG");
  }
  {  // cap « ne pas corriger » : décalage horizontal non appliqué, compté
    process::RecipeOptions o2 = o;
    o2.useHeading = false;
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int) { return std::string("GPHDT,90.00,T"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].lon + 4.0) < 1e-12 && r.counters().noHeading == 1);
  }
  {  // roulis 10° tribord vers le bas (XDR), cap 000, transducteur 3,8 m sous l'antenne : la quille part à bâbord
     // (ouest) de 3,8·sin 10°, et remonte de 3,8·(1 − cos 10°)
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{0, 0, 3.8}};
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int i) {  // XDR et HDT à 5 Hz chacune
      return i % 2 ? std::string("GPHDT,0.00,T") : std::string("YXXDR,A,0.0,D,PTCH,A,10.0,D,ROLL");
    });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1);
    double n = 0, e = 0;
    NorthEast(refLat(S + S / 2), -4.0, out[0].lat, out[0].lon, n, e);
    CHECK(std::fabs(n) < 1e-3 && std::fabs(e + 3.8 * std::sin(10 * k)) < 1e-3);
    CHECK(std::fabs(out[0].z - (12.6 + 3.8 * (std::cos(10 * k) - 1))) < 1e-5);
    CHECK(r.nav().attitude.sentence == "XDR" && r.counters().noAttitude == 0);
  }
  {  // étrave levée de 5° (tangage), transducteur 2 m en avant et 1 m dessous : z = 12,6 − 2·sin 5° + (cos 5° − 1)
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{2.0, 0, 1.0}};
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int) { return std::string("YXXDR,A,5.0,D,PTCH,A,0.0,D,ROLL"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1);
    CHECK(std::fabs(out[0].z - (12.6 - 2 * std::sin(5 * k) + (std::cos(5 * k) - 1))) < 1e-5);
    double n = 0, e = 0;  // cap = route fond 090 : avant = est
    NorthEast(refLat(S + S / 2), -4.0, out[0].lat, out[0].lon, n, e);
    CHECK(std::fabs(e - (2 * std::cos(5 * k) + std::sin(5 * k))) < 1e-3 && std::fabs(n) < 1e-3);
  }
  {  // interpolation au temps de la sonde (roulis 0 → 10° entre deux mesures) et attente de la mesure suivante
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{0, 0, 3.8}};
    auto r = MakeRecipe(o2);
    for (int i = 0; i <= 3; ++i) Fix(r, i, 4, "R");
    r.onSentence(0, S, Nmea("YXXDR,A,0.0,D,PTCH,A,0.0,D,ROLL"));
    r.onSentence(1, S + S / 4, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(S + S / 2, out);
    CHECK(out.empty());  // position et roulis suivants attendus
    r.onSentence(0, S + S / 2, Nmea("YXXDR,A,0.0,D,PTCH,A,10.0,D,ROLL"));
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - (12.6 + 3.8 * (std::cos(5 * k) - 1))) < 1e-5);
  }
  {  // assiette muette plus de 1 s : correction non appliquée, état inchangé
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{0, 0, 3.8}};
    auto r = MakeRecipe(o2);
    for (int i = 0; i <= 4; ++i) Fix(r, i, 4, "R");
    r.onSentence(0, 0, Nmea("YXXDR,A,0.0,D,PTCH,A,10.0,D,ROLL"));
    r.onSentence(1, 2 * S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - 12.6f) < 1e-5 && out[0].state == SoundingState::Valid);
    CHECK(r.counters().noAttitude == 1);
  }
  {  // $PASHR SBG : pilonnement positif vers le BAS dans la phrase ; navire soulevé de 0,20 m ⇒ z − 0,20
    process::RecipeOptions o2 = o;
    o2.offset.clear();
    o2.pashrVariant["gnss"] = "sbg";
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int) { return std::string("PASHR,100000.00,090.00,T,+000.00,+000.00,-000.20,0.05,0.05,0.2,2,0"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - 12.4f) < 1e-5);
    const auto nav = r.nav();
    CHECK(nav.heave.known && nav.heave.sentence == "PASHR" && nav.heave.variant == "sbg" && !nav.pashrVariantMissing);
    CHECK(nav.attitude.sentence == "PASHR" && nav.heading.sentence == "PASHR");
    CHECK(std::fabs(nav.heave.rateHz - 10.0) < 0.5);
  }
  {  // variantes NovAtel / WASSP : positif vers le haut
    process::RecipeOptions o2 = o;
    o2.offset.clear();
    o2.pashrVariant["gnss"] = "sbg_wassp";
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int) { return std::string("PASHR,100000.00,090.00,T,+000.00,+000.00,+000.200,0.05,0.05,0.2,2,0"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - 12.4f) < 1e-5);
  }
  {  // sans variante : pilonnement écarté (la phrase reste dans le brut), signalé ; HDT prime sur $PASHR pour le cap
    process::RecipeOptions o2 = o;
    o2.offset.clear();
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int i) {
      return i % 2 ? std::string("GPHDT,91.00,T")
                   : std::string("PASHR,100000.00,090.00,T,+001.00,+000.00,-000.20,0.05,0.05,0.2,2,0");
    });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - 12.6f) < 1e-5);
    const auto nav = r.nav();
    CHECK(!nav.heave.known && nav.pashrVariantMissing && nav.heading.sentence == "HDT");
  }
  {  // pilonnement « ne pas corriger »
    process::RecipeOptions o2 = o;
    o2.offset.clear();
    o2.pashrVariant["gnss"] = "sbg";
    o2.useHeave = false;
    auto r = MakeRecipe(o2);
    feed(r, 4, [](int) { return std::string("PASHR,100000.00,090.00,T,+000.00,+000.00,-000.20,0.05,0.05,0.2,2,0"); });
    r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
    out.clear();
    r.poll(10 * S, out);
    CHECK(out.size() == 1 && std::fabs(out[0].z - 12.6f) < 1e-5 && !r.nav().heave.known && !r.nav().pashrVariantMissing);
    // tvu (recette 0.9, Q41 c) : pilonnement non appliqué, forfait de 0,25 m
    CHECK(std::fabs(double(out[0].tvu) - TvuOf(12.6, 0.25, 0)) < 1e-5);
  }
  {  // tvu (recette 0.9, A-VALIDER Q41) : pilonnement appliqué, assiette non appliquée, réglage du sondeur
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{1.0, 0.3, 3.8}};
    o2.pashrVariant["gnss"] = "sbg";
    int single = 0;  // passages qui donnent une seule sonde
    const auto run = [&](const process::RecipeOptions& oo) -> Sounding {
      auto r = MakeRecipe(oo);
      feed(r, 4, [](int) { return std::string("PASHR,100000.00,090.00,T,+000.00,+000.00,-000.20,0.05,0.05,0.2,2,0"); });
      r.onSentence(1, S + S / 2, Nmea("SDDPT,12.0,"));
      out.clear();
      r.poll(10 * S, out);
      single += out.size() == 1;
      return out.empty() ? Sounding() : out[0];
    };
    const Sounding s1 = run(o2);  // tout appliqué : pas de terme d'assiette
    CHECK(std::fabs(double(s1.tvu) - TvuOf(double(s1.z), 0.05, 0)) < 1e-5 && s1.tvu > 0.26f && s1.tvu < 0.28f);
    process::RecipeOptions o3 = o2;
    o3.useAttitude = false;  // assiette non appliquée (Q41 d) : + bras de levier horizontal × sin 5°
    const Sounding s2 = run(o3);
    CHECK(std::fabs(double(s2.tvu) - TvuOf(double(s2.z), 0.05, std::hypot(1.0, 0.3))) < 1e-5);
    process::RecipeOptions o4 = o2;
    o4.tvu["sonde/SD"] = {0.2, 0.01, 0.1};  // réglage propre au sondeur (Q41 b)
    o4.tvuHeaveM = 0.1;
    const Sounding s3 = run(o4);
    const double z3 = double(s3.z);
    CHECK(std::fabs(double(s3.tvu) - 1.96 * std::sqrt(0.04 + 1e-4 * z3 * z3 + 0.01 + 0.01)) < 1e-5);
    process::RecipeOptions o5 = o2;
    o5.transducerDepth.clear();  // immersion inconnue : profondeur sous le transducteur, tvu inconnue
    CHECK(std::isnan(run(o5).tvu) && single == 4);
  }
  {  // identifiant de la recette : version 0.10 (Q42), réglages du navire et latences dans la description
    process::RecipeOptions o2 = o;
    o2.offset["sonde/SD"] = {{1.0, 0.3, 3.8}};
    o2.pashrVariant["gnss"] = "sbg";
    const std::string js = service::DirectRecipeJson(o2);
    CHECK(js.find("\"version\":\"0.12\"") != std::string::npos);
    // recettes 0.7 (T11b), 0.8 (Q40) : table de précision, termes de cap et de temps de thu décrits
    CHECK(js.find("\"thu\":{\"confidence\":0.95") != std::string::npos &&
          js.find("\"heading_error_deg\":1") != std::string::npos &&
          js.find("\"time_error_s\":0.02") != std::string::npos && js.find("\"RTK fixed\":0.1") != std::string::npos);
    // recette 0.6 (T11) : choix du récepteur, contrôles et estime décrits ; dr_max_s et k changent l'identifiant
    CHECK(js.find("\"gnss\":{\"selection\":[\"RTK fixed\"") != std::string::npos);
    CHECK(js.find("\"dead_reckoning\":{\"velocity\":[\"COG/SOG\",\"heading/STW\"]") != std::string::npos);
    process::RecipeOptions o4 = o2;
    o4.drK = 0.1;
    CHECK(service::DirectRecipeId(o4) != service::DirectRecipeId(o2));
    // recette 0.9 (Q41) : tvu décrite ; ses réglages, par défaut et par sondeur, changent l'identifiant
    CHECK(js.find("\"tvu\":{\"confidence\":0.95") != std::string::npos &&
          js.find("\"default\":{\"a_m\":0.1,\"b\":0.005,\"draft_m\":0.05}") != std::string::npos &&
          js.find("\"heave_missing_m\":0.25") != std::string::npos);
    process::RecipeOptions o5 = o2;
    o5.tvuHeaveMissingM = 0.3;
    CHECK(service::DirectRecipeId(o5) != service::DirectRecipeId(o2));
    process::RecipeOptions o6 = o2;
    o6.tvu["sonde/SD"] = process::TvuParams();
    CHECK(service::DirectRecipeId(o6) != service::DirectRecipeId(o2));
    CHECK(js.find("\"time\":\"measurement\"") != std::string::npos);
    CHECK(js.find("\"clock\":{\"reference\":\"gnss\"") != std::string::npos);
    CHECK(js.find("\"offset_m\":{\"sonde/SD\":[1,0.3,3.8]}") != std::string::npos);
    CHECK(js.find("\"pashr\":{\"gnss\":\"sbg\"}") != std::string::npos);
    CHECK(service::DirectRecipeId(o2).compare(0, 12, "direct-0.12-") == 0);
    process::RecipeOptions o3 = o2;  // latence réglée : autre recette
    o3.sounderLatencyNs["sonde/SD"] = 200000000;
    CHECK(service::DirectRecipeJson(o3).find("\"latency_s\":{\"sounders\":{\"sonde/SD\":0.2}") !=
          std::string::npos);
    CHECK(service::DirectRecipeId(o3) != service::DirectRecipeId(o2));
    CHECK(service::DirectRecipeId(o2) != service::DirectRecipeId(o));
  }
  std::printf("recette « direct » 0.2 (corrections navire) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 3. capture HydroSim rejouée vers le service
struct Line {
  double t = 0;
  std::string output;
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

std::vector<std::string> Split(const std::string& row, size_t n) {
  std::vector<std::string> c;
  size_t p = 0;
  for (size_t k = 0; k + 1 < n; ++k) {
    const size_t q = row.find('\t', p);
    if (q == std::string::npos) return {};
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
    if (c.size() != 5) return false;
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

struct Expected {
  double t = 0, z = 0, lat = 0, lon = 0;
  int q = 0, fix = 0;
  double v = 0;  // vitesse de l'interpolation (degrés par seconde simulée)
};
struct ExpectedFile {
  std::vector<Expected> s;
  uint64_t dbtOk = 0;
  std::vector<double> transitions;  // début / fin de l'estime, limite dr_max : tolérance d'ordre de réception
};

bool LoadExpected(const std::string& path, ExpectedFile& e) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  double drMax = 10;
  std::vector<double> starts;
  while (std::getline(f, row)) {
    if (!row.empty() && row.back() == '\r') row.pop_back();
    if (row.empty()) continue;
    if (row[0] == '#') {
      const auto c = Split(row, 2);
      if (c.size() == 2 && c[0] == "# dbt_ok") e.dbtOk = std::strtoull(c[1].c_str(), nullptr, 10);
      if (c.size() == 2 && c[0] == "# dr_max_s") drMax = std::strtod(c[1].c_str(), nullptr);
      if (c.size() == 2 && c[0] == "# dr_start_s") {
        size_t p = 0;
        while (p < c[1].size()) {
          starts.push_back(std::strtod(c[1].c_str() + p, nullptr));
          const size_t q = c[1].find(',', p);
          if (q == std::string::npos) break;
          p = q + 1;
        }
      }
      continue;
    }
    const auto c = Split(row, 7);
    if (c.size() != 7) return false;
    Expected x;
    x.t = std::strtod(c[0].c_str(), nullptr);
    x.z = std::strtod(c[1].c_str(), nullptr);
    x.lat = std::strtod(c[2].c_str(), nullptr);
    x.lon = std::strtod(c[3].c_str(), nullptr);
    x.q = std::atoi(c[4].c_str());
    x.fix = std::atoi(c[5].c_str());
    x.v = std::strtod(c[6].c_str(), nullptr);
    e.s.push_back(x);
  }
  for (double s0 : starts) e.transitions.push_back(s0 + drMax);
  // première sonde : 9 ms simulées après la première position ; reçue avant elle, elle n'a pas de position
  // précédente et devient « douteux » (règle de la recette) : même tolérance d'ordre de réception
  if (!e.s.empty()) e.transitions.push_back(e.s.front().t);
  // changements de fix (début et fin de l'estime) : relevés dans les sondes attendues
  for (size_t i = 1; i < e.s.size(); ++i)
    if (e.s[i].fix != e.s[i - 1].fix) e.transitions.push_back(e.s[i].t);
  return !e.s.empty();
}

#if defined(_WIN32)
using Sock = SOCKET;
const Sock kNoSock = INVALID_SOCKET;
void CloseSock(Sock s) { closesocket(s); }
#else
using Sock = int;
const Sock kNoSock = -1;
void CloseSock(Sock s) { ::close(s); }
#endif

sockaddr_in Loopback(int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}

// Client WebSocket brut : note les messages texte reçus
struct RawClient {
  std::mutex m;
  std::vector<std::string> rx;
  std::atomic<bool> closed{false};
  net::WsClient ws;  // en dernier, donc détruit en premier : son fil de lecture se sert des membres ci-dessus
  bool connect(int port, std::string& err) {
    net::WsClient::Handlers h;
    h.onMessage = [this](net::WsMessage&& msg) {
      std::lock_guard<std::mutex> lk(m);
      rx.push_back(msg.data);
    };
    h.onClose = [this] { closed = true; };
    return ws.connect("127.0.0.1", port, c2::kPath, 1500, h, err);
  }
  std::vector<std::string> take() {
    std::lock_guard<std::mutex> lk(m);
    return rx;
  }
  // indice du premier message de type `type` à partir de `from` (et dont le texte contient `with`) ; -1 sinon
  int find(const std::string& type, size_t from = 0, const std::string& with = std::string()) {
    std::lock_guard<std::mutex> lk(m);
    for (size_t i = from; i < rx.size(); ++i)
      if (rx[i].find("\"type\":\"" + type + "\"") != std::string::npos &&
          (with.empty() || rx[i].find(with) != std::string::npos))
        return static_cast<int>(i);
    return -1;
  }
};

std::string HelloText(const std::vector<std::string>& subs, const char* proto = "2.0") {
  c2::Hello h;
  h.from = "essai";
  h.version = "0";
  h.client = "eeeeeeee-0000-4000-8000-000000000000";
  h.subscribe = subs;
  std::string t = c2::Encode(h);
  if (std::string(proto) != "2.0") t.replace(t.find("\"2.0\""), 5, std::string("\"") + proto + "\"");
  return t;
}

// Sondes reçues par un client brut en réponse à `req` (rejeu)
size_t CountReplay(RawClient& rc, int64_t req, std::vector<Sounding>* all = nullptr) {
  size_t n = 0;
  for (const auto& t : rc.take()) {
    Json j;
    std::string type, err;
    bool major = false;
    if (!c2::ParseEnvelope(t, j, type, major, err) || type != "soundings") continue;
    c2::Soundings b;
    if (!c2::Decode(j, b, err) || !b.replay || b.req != req) continue;
    n += b.size();
    if (all) {
      std::vector<Sounding> s;
      c2::ToSoundings(b, s);
      all->insert(all->end(), s.begin(), s.end());
    }
  }
  return n;
}

c2::ClientOptions ClientOpts(int port) {
  c2::ClientOptions o;
  o.host = "127.0.0.1";
  o.port = port;
  o.version = "essai";
  o.clientId = "aaaaaaaa-0000-4000-8000-000000000000";
  o.retryMs = 300;
  return o;
}

bool SameTimes(std::vector<c2::LiveSounding> a, std::vector<c2::LiveSounding> b) {
  auto key = [](const c2::LiveSounding& x) { return x.t_us; };
  std::sort(a.begin(), a.end(), [&](const auto& x, const auto& y) { return key(x) < key(y); });
  std::sort(b.begin(), b.end(), [&](const auto& x, const auto& y) { return key(x) < key(y); });
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (a[i].t_us != b[i].t_us || a[i].z != b[i].z || a[i].lat != b[i].lat || a[i].flags != b[i].flags) return false;
  return true;
}

// Fichiers de l'essai croisé (hydrobridge_ws_croise) : phrases reçues relues dans le brut, au format de la capture,
// temps = heure de réception réelle ramenée en secondes simulées (× accélération, origine : première phrase) ; et
// sondes de A avec la même origine. tools/c2_expected.py --capture recu.tsv --compare sondes.tsv recalcule les
// sondes à partir des heures réelles et les compare exactement.
std::string Escape(const std::string& b) {
  std::string o;
  for (unsigned char c : b) {
    if (c == '\r') o += "\\r";
    else if (c == '\n') o += "\\n";
    else if (c == '\t') o += "\\t";
    else if (c == '\\') o += "\\\\";
    else if (c < 32 || c > 126) {
      char h[8];
      std::snprintf(h, sizeof h, "\\x%02x", c);
      o += h;
    } else {
      o.push_back(static_cast<char>(c));
    }
  }
  return o;
}

int WriteCross(const fs::path& cross, const fs::path& rawDir, const std::string& sid, double speed,
               const std::vector<c2::LiveSounding>& sa) {
  std::error_code ec;
  fs::create_directories(cross, ec);
  io::RawSessionReader r;
  CHECK(r.open(io::RawSessionReader::FindFiles(rawDir.u8string(), sid)));
  struct Msg {
    uint64_t t;
    std::string out, bytes;
  };
  std::vector<Msg> msgs;
  for (size_t i = 0; i < r.size(); ++i)
    CHECK(r.file(i).forEach([&](const io::RawMessage& m) {
      const std::string& topic = m.channel->topic;
      if (topic == "/raw/gnss") msgs.push_back({m.logTime, "gnss0183", m.text()});
      if (topic == "/raw/sonde") msgs.push_back({m.logTime, "sonde0183", m.text()});
      return true;
    }));
  CHECK(!msgs.empty());
  std::stable_sort(msgs.begin(), msgs.end(), [](const Msg& a, const Msg& b) { return a.t < b.t; });
  const uint64_t t0 = msgs.front().t;
  const auto sim = [&](double ns) { return (ns - double(t0)) * 1e-9 * speed; };
  {
    std::ofstream f;
    bathycore::util::OpenOut(f, (cross / "recu.tsv").u8string(), std::ios::out | std::ios::binary | std::ios::trunc);
    CHECK(f.good());
    f << "# OpenBathy - phrases reçues par HydroBridge (données SIMULÉES), relues dans le brut de l'essai "
         "hydrobridge_ws\n# temps : réception réelle × " << speed << ", origine : première phrase\n";
    char t[32];
    for (const auto& m : msgs) {
      std::snprintf(t, sizeof t, "%.9f", sim(double(m.t)));
      f << t << '\t' << m.out << "\t1\t-\t" << Escape(m.bytes) << '\n';
    }
    CHECK(f.good());
  }
  {
    std::ofstream f;
    bathycore::util::OpenOut(f, (cross / "sondes.tsv").u8string(), std::ios::out | std::ios::binary | std::ios::trunc);
    CHECK(f.good());
    f << "# sondes reçues par le client A : t_sim_s z_m lat lon q fix thu_m tvu_m (- : inconnue)\n";
    char line[256];
    for (const auto& s : sa) {
      char thu[32] = "-";
      if (!std::isnan(s.thu)) std::snprintf(thu, sizeof thu, "%.3f", double(s.thu));
      char tvu[32] = "-";
      if (!std::isnan(s.tvu)) std::snprintf(tvu, sizeof tvu, "%.3f", double(s.tvu));
      std::snprintf(line, sizeof line, "%.9f\t%.3f\t%.9f\t%.9f\t%d\t%d\t%s\t%s\n", sim(double(s.t_us) * 1000.0),
                    double(s.z), s.lat, s.lon, s.state(), s.fix == 255 ? -1 : s.fix, thu, tvu);
      f << line;
    }
    CHECK(f.good());
  }
  std::printf("essai croisé : %zu phrases reçues et %zu sondes écrites dans %s\n", msgs.size(), sa.size(),
              cross.u8string().c_str());
  return 0;
}

int TestService(const fs::path& base, const std::vector<Line>& capture, const ExpectedFile& ex, double speed,
                const fs::path& cross) {
  const fs::path dir = base / "service";
  fs::create_directories(dir);
  const auto scale = [&](int64_t ns) { return static_cast<int64_t>(double(ns) / speed); };

  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-essai";
  so.raw.simulated = true;
  so.raw.hydrosimSession = "t04ref00";
  so.raw.hostId = "0d1e2f3a-0000-4000-8000-00000000abcd";
  so.raw.registryJson = R"({"schema":"hydrosim-set/1","name":"OpenBathy T04 NMEA 0183 direct"})";
  io::ConnectionConfig g;
  g.name = "gnss";
  g.kind = io::ConnectionKind::Udp;
  g.address = "127.0.0.1";
  g.port = 0;
  g.silenceNs = scale(12 * S);
  g.retryNs = 500000000;
  io::ConnectionConfig sd = g;
  sd.name = "sonde";
  so.connections = {g, sd};
  so.recipe.pathWindowNs = scale(so.recipe.pathWindowNs);
  so.recipe.positionWaitNs = scale(so.recipe.positionWaitNs);
  so.recipe.maxFixGapNs = scale(so.recipe.maxFixGapNs);
  so.recipe.drMaxNs = scale(so.recipe.drMaxNs);
  so.recipe.gnssSilenceNs = scale(so.recipe.gnssSilenceNs);
  so.recipe.drStartMaxAgeNs = scale(so.recipe.drStartMaxAgeNs);  // estime (recette 0.6) : durées en temps simulé ;
  so.recipe.drHoldNs = scale(so.recipe.drHoldNs);                // distance en temps réel (c2_expected.py : rate)
  so.recipe.gnssBetterNs = scale(so.recipe.gnssBetterNs);
  so.recipe.gnssSilenceMinNs = scale(so.recipe.gnssSilenceMinNs);
  // heure du PC (recette 0.4 sans modèle d'horloge = 0.3) : l'essai croisé recalcule les sondes aux heures de
  // réception (tools/c2_expected.py) ; le modèle d'horloge du service est essayé par hydrobridge_cli
  so.recipe.gnssClock = false;
  so.memoryNs = 4 * S;  // au-delà, rejeu relu dans le .hbj
  so.wsAddress = "127.0.0.1";
  so.wsPort = 0;
  so.journalEveryNs = S;
  so.statusMinNs = S;
  so.forward.enabled = false;  // renvoi vers OpenCPN : essai hydrobridge_forward

  service::Service svc;
  CHECK(svc.start(so));
  const int wsPort = svc.wsPort();
  CHECK(wsPort > 0);
  int gPort = 0, sPort = 0;
  CHECK(WaitFor([&] {
    for (const auto& c : svc.connections()) {
      if (c.name == "gnss") gPort = c.localPort;
      if (c.name == "sonde") sPort = c.localPort;
    }
    return gPort > 0 && sPort > 0;
  }));

  // clients : A tout du long ; R note les status ; B coupé puis repris
  c2::Client A, B;
  A.start(ClientOpts(wsPort));
  RawClient R;
  std::string err;
  CHECK(R.connect(wsPort, err));
  CHECK(R.ws.sendText(HelloText({"status"})));
  CHECK(WaitFor([&] { return A.view().state == c2::LinkState::Connected && R.find("status") >= 0; }));

  // rejeu dans l'ordre de la capture, un seul fil (deux sockets UDP)
  Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(udp != kNoSock);
  const sockaddr_in toG = Loopback(gPort), toS = Loopback(sPort);
  // mise en route : un datagramme sans phrase vers chaque port (octets écartés par le découpage, rien dans le
  // brut) ; le premier datagramme peut prendre des dizaines de ms (vu sur macOS dans la CI)
  for (const sockaddr_in* to : {&toG, &toS}) {
    const char warm[] = "\r\n";
    sendto(udp, warm, 2, 0, reinterpret_cast<const sockaddr*>(to), sizeof *to);
  }
  SleepMs(300);
  const int64_t simNs = static_cast<int64_t>(1e9 / speed);
  const int64_t t0 = MonoNs() + 200000000;
  bool bStarted = false, bStopped = false, bRestarted = false;
  for (const Line& l : capture) {
    // au rythme du temps simulé, à la ms près : sommeil jusqu'à 2 ms avant (Windows : résolution de 1 ms demandée
    // par timeBeginPeriod), puis courte attente active ; une attente active plus longue prenait un cœur entier aux
    // fils de réception (CI macOS, 3 cœurs : sondes reçues par paquets)
    const int64_t at = t0 + static_cast<int64_t>(l.t * double(simNs));
    const int64_t wait = at - MonoNs() - 2000000;
    if (wait > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(wait));
    while (MonoNs() < at) std::this_thread::yield();
    const sockaddr_in& to = l.output == "gnss0183" ? toG : toS;
    sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
           sizeof to);
    if (!bStarted && l.t >= 80) {
      B.start(ClientOpts(wsPort));  // arrive en cours de session : rattrapage par fetch depuis le seq 1
      bStarted = true;
    }
    if (!bStopped && l.t >= 130) {
      B.stop();
      bStopped = true;
    }
    if (!bRestarted && l.t >= 180) {
      B.start(ClientOpts(wsPort));  // resume
      bRestarted = true;
    }
  }
  CloseSock(udp);
  SleepMs(static_cast<int>(scale(so.recipe.positionWaitNs) / 1000000) + 1500);  // dernières sondes, derniers lots
  // et toutes les sondes attendues reçues par A avant le fetch complet (CI macOS : la dernière sonde sortie après
  // l'attente fixe, fetch à 378 sur 379)
  CHECK(WaitFor([&] {
    std::vector<c2::LiveSounding> v;
    A.copy(0, 0, v);
    return v.size() >= ex.s.size();
  }));

  // client brut : version refusée
  {
    RawClient C;
    CHECK(C.connect(wsPort, err));
    CHECK(C.ws.sendText(HelloText({"status"}, "3.0")));
    CHECK(WaitFor([&] { return C.find("error", 0, "\"code\":\"proto\"") >= 0 && C.closed.load(); }));
  }
  // client brut : fetch par temps (toute la session), par seq, session inconnue, commande refusée
  RawClient D;
  CHECK(D.connect(wsPort, err));
  CHECK(D.ws.sendText(HelloText({})));
  CHECK(WaitFor([&] { return D.find("status") >= 0; }));
  const std::string session = svc.session();
  c2::Fetch f;
  f.session = session;
  f.req = 7;
  f.hasSoundings = true;
  f.stream = 1;
  f.fromT = 0;
  CHECK(D.ws.sendText(c2::Encode(f)));
  f.req = 8;
  f.fromT = -1;
  f.fromSeq = 3;
  CHECK(D.ws.sendText(c2::Encode(f)));
  c2::Fetch bad = f;
  bad.session = "99999999-0000-4000-8000-000000000000";
  bad.req = 9;
  CHECK(D.ws.sendText(c2::Encode(bad)));
  CHECK(D.ws.sendText(R"({"type":"record_start","proto":"2.0","req":10})"));
  CHECK(WaitFor([&] {
    return D.find("fetch_end", 0, "\"req\":7") >= 0 && D.find("fetch_end", 0, "\"req\":8") >= 0 &&
           D.find("error", 0, "\"code\":\"session\"") >= 0 && D.find("error", 0, "\"code\":\"refused\"") >= 0;
  }));
  std::vector<Sounding> fetched;
  const size_t nAll = CountReplay(D, 7, &fetched);
  const size_t nFrom3 = CountReplay(D, 8);

  // fin de session
  const service::ServiceStats stats = svc.stats();
  const auto streams = svc.streams();
  const auto rc = svc.recipeCounters();
  const c2::ClientView vaLive = A.view();  // status de la session en cours
  CHECK(svc.stopRecording());  // session terminée, encore servie (fetch, resume) jusqu'à la suivante
  CHECK(WaitFor([&] { return A.view().sessionEnded && B.view().sessionEnded; }));
  const c2::ClientView va = A.view(), vb = B.view();
  std::vector<c2::LiveSounding> sa, sb;
  A.copy(0, 0, sa);
  B.copy(0, 0, sb);
  A.stop();
  B.stop();

  // session terminée redemandée en entier (conversion de BathyView, T07b) ; autre session : non servie
  const std::string fetchedHbj = (dir / "session_entiere.hbj").u8string();
  const c2::SessionFetchResult fr = c2::FetchSessionToHbj(ClientOpts(wsPort), session, fetchedHbj);
  CHECK(fr.status == c2::SessionFetchStatus::Ok);
  CHECK(fr.received == sa.size() && fr.expected == fr.received && fr.simulated);
  const std::string otherHbj = (dir / "autre_session.hbj").u8string();
  const c2::SessionFetchResult fo =
      c2::FetchSessionToHbj(ClientOpts(wsPort), "99999999-0000-4000-8000-000000000000", otherHbj);
  CHECK(fo.status == c2::SessionFetchStatus::NotServed && !fs::exists(fs::u8path(otherHbj)));
  const auto files = svc.journalFiles();
  CHECK(svc.stop());

  std::printf("service : %zu sondes reçues par A (attendu %zu), B %zu, fetch complet %zu ; %llu lots, %llu "
              "renvoyés, %llu hello, %llu fetch\n",
              sa.size(), ex.s.size(), sb.size(), nAll, static_cast<unsigned long long>(stats.batches),
              static_cast<unsigned long long>(stats.replayed), static_cast<unsigned long long>(stats.hellos),
              static_cast<unsigned long long>(stats.fetches));
  // un seul flux : DPT du sondeur ; DBT laissé au brut
  CHECK(streams.size() == 1 && streams[0].path == "DPT" && streams[0].active && streams[0].orderRefused == 0);
  CHECK(rc.otherPath == ex.dbtOk && rc.noPosition == 0);
  CHECK(va.lost == 0 && vb.lost == 0 && va.refused == 0 && vb.refused == 0);
  CHECK(vb.connects >= 1);  // B repris : resume de la session (compteurs remis à zéro par start)
  CHECK(vb.lastHello.find("\"resume\":{\"session\":\"" + session + "\"") != std::string::npos);

  // status vu par A
  CHECK(vaLive.hasStatus && vaLive.status.session == session && vaLive.status.host == so.raw.hostId);
  CHECK(vaLive.status.state == "simulation" && vaLive.status.simulated && vaLive.status.streams.size() == 1);
  CHECK(vaLive.status.streams[0].sensor == "Sondeur SD (DPT, UDP:127.0.0.1:0)");
  CHECK(vaLive.status.sources.size() == 2 && vaLive.status.sources[0].simulated);
  CHECK(vaLive.status.gnss.size() == 1 && vaLive.status.gnss[0].fix == 4 && vaLive.status.gnss[0].drSince == -1);
  CHECK(vaLive.status.hasJournal && vaLive.status.journalRecords > 0 && vaLive.status.journalRecords <= sa.size());
  // estime annoncée par status pendant la coupure du RTK, puis levée
  {
    int dr = -1, back = -1;
    const auto all = R.take();
    for (size_t i = 0; i < all.size(); ++i) {
      if (all[i].find("\"type\":\"status\"") == std::string::npos) continue;
      if (dr < 0 && all[i].find("\"fix\":6") != std::string::npos &&
          all[i].find("\"dr_since\":null") == std::string::npos)
        dr = static_cast<int>(i);
      if (dr >= 0 && back < 0 && all[i].find("\"fix\":4") != std::string::npos) back = static_cast<int>(i);
    }
    CHECK(dr >= 0 && back > dr);
  }

  // Sondes de A comparées au calcul indépendant de la capture, aux temps simulés : contrôle de vraisemblance
  // seulement (bornes larges : 2 s simulées, ≈ 4 m), car le rythme réel du rejeu dépend de la machine (CI macOS :
  // fils réveillés avec des dizaines de ms de retard). Le contrôle exact se fait aux heures de réception réelles,
  // relues dans le brut : fichiers écrits pour l'essai hydrobridge_ws_croise (tools/c2_expected.py --compare).
  std::sort(sa.begin(), sa.end(), [](const auto& x, const auto& y) { return x.t_us < y.t_us; });
  CHECK(sa.size() == ex.s.size());
  std::vector<double> offs;
  for (size_t i = 0; i < sa.size(); ++i) offs.push_back(double(sa[i].t_us) * 1e-6 * speed - ex.s[i].t);
  std::nth_element(offs.begin(), offs.begin() + static_cast<std::ptrdiff_t>(offs.size() / 2), offs.end());
  const double off = offs[offs.size() / 2];
  for (size_t i = 0; i < sa.size(); ++i) {
    const auto& s = sa[i];
    const Expected& e = ex.s[i];
    const double tSim = double(s.t_us) * 1e-6 * speed - off;
    const double dp = std::max(std::fabs(s.lat - e.lat), std::fabs(s.lon - e.lon));
    if (std::fabs(tSim - e.t) > 2.0 || dp > 5e-5 + 2.0 * e.v || std::fabs(double(s.z) - e.z) > 1e-4 ||
        !s.simulated() || s.stream != 1 || s.deadReckoning() != (s.fix == 6)) {
      std::printf("sonde %zu : t %.3f / %.3f  z %.3f / %.3f  lat %.7f / %.7f  lon %.7f / %.7f\n", i, tSim, e.t,
                  double(s.z), e.z, s.lat, e.lat, s.lon, e.lon);
      return 1;
    }
  }
  if (!cross.empty()) CHECK(WriteCross(cross, dir, svc.session(), speed, sa) == 0);
  // B (arrivé en cours, coupé, repris) et le fetch complet : exactement les mêmes sondes que A
  CHECK(SameTimes(sa, sb));
  CHECK(nAll == sa.size() && fetched.size() == sa.size());
  CHECK(nFrom3 > 0 && nFrom3 < nAll);
  CHECK(stats.replayed > 0);

  // journal .hbj relu
  CHECK(files.size() == 1);
  bathycore::model::HbjReader rd;
  CHECK(rd.open(files[0], err));
  CHECK(rd.count() == sa.size() && rd.header().simulated && !rd.header().zrefDatum);
  CHECK(rd.header().json.find("\"recipe\":\"direct-0.12-") != std::string::npos);
  // thu dans le journal : bit 7 du masque, enregistrements de 56 octets (contrat C2 v0.13) ; tvu : bit 0 (v0.15)
  CHECK((rd.header().fieldMask & bathycore::model::mask::kThu) && rd.header().recordSize == 56);
  CHECK(rd.header().fieldMask & bathycore::model::mask::kTvu);
  CHECK(rd.header().json.find("\"streams\":[{\"id\":1,\"sensor\":\"Sondeur SD (DPT, UDP:127.0.0.1:0)\"") !=
        std::string::npos);
  std::vector<Sounding> hs;
  CHECK(rd.read(0, static_cast<size_t>(rd.count()), hs, err));
  std::sort(fetched.begin(), fetched.end(), [](const auto& x, const auto& y) { return x.t_us < y.t_us; });
  for (size_t i = 0; i < hs.size(); ++i) {
    CHECK(hs[i].t_us == sa[i].t_us && hs[i].z == sa[i].z && hs[i].fix == sa[i].fix && hs[i].simulated);
    // thu (recette 0.7) : journal au float, message au mm
    CHECK(std::isnan(hs[i].thu) == std::isnan(sa[i].thu));
    CHECK(std::isnan(hs[i].thu) || std::fabs(double(hs[i].thu) - double(sa[i].thu)) <= 5.1e-4);
    CHECK(std::isnan(hs[i].tvu) == std::isnan(sa[i].tvu));  // tvu (recette 0.9) : idem
    CHECK(std::isnan(hs[i].tvu) || std::fabs(double(hs[i].tvu) - double(sa[i].tvu)) <= 5.1e-4);
    CHECK(fetched[i].t_us == sa[i].t_us && fetched[i].replay);
  }
  // session redemandée : mêmes sondes que le journal du service
  {
    bathycore::model::HbjReader fd;
    CHECK(fd.open(fetchedHbj, err));
    CHECK(fd.count() == rd.count() && fd.header().simulated && !fd.header().zrefDatum);
    CHECK(fd.header().session == rd.header().session);
    std::vector<Sounding> fsd;
    CHECK(fd.read(0, static_cast<size_t>(fd.count()), fsd, err));
    std::sort(fsd.begin(), fsd.end(), [](const auto& x, const auto& y) { return x.t_us < y.t_us; });
    // messages C2 : positions au 1e-8 °, profondeur au mm (§ 4.3)
    for (size_t i = 0; i < fsd.size(); ++i)
      CHECK(fsd[i].t_us == hs[i].t_us && std::fabs(fsd[i].z - hs[i].z) <= 5.01e-4f &&
            std::fabs(fsd[i].lat - hs[i].lat) <= 5.01e-9 && std::fabs(fsd[i].lon - hs[i].lon) <= 5.01e-9 &&
            fsd[i].state == hs[i].state && fsd[i].fix == hs[i].fix && fsd[i].simulated);
  }
  std::printf("service du direct : OK\n");
  return 0;
}

// ---------------------------------------------------------------- banc d'essai à la main (--serve)
int Serve(const fs::path& dir, int udpPort, int wsPort, const std::string& replay, double speed,
          const io::ForwardConfig& forward) {
  std::vector<Line> capture;
  if (!replay.empty() && !LoadCapture(replay, capture)) {
    std::printf("capture illisible : %s\n", replay.c_str());
    return 1;
  }
  std::error_code ec;
  fs::create_directories(dir, ec);
  service::ServiceOptions so;
  so.raw.dir = dir.u8string();
  so.raw.hbVersion = "0.0.0-banc";
  so.raw.simulated = true;  // banc d'essai : données de HydroSim, marquées simulées partout
  so.raw.hostId = "banc-essai";
  so.raw.registryJson = R"({"schema":"hydrosim-set/1","name":"banc d'essai test_ws --serve"})";
  io::ConnectionConfig c;
  c.name = "nmea";
  c.kind = io::ConnectionKind::Udp;
  c.address = "127.0.0.1";
  c.port = udpPort;
  so.connections = {c};
  so.forward = forward;
  so.wsPort = wsPort;
  service::Service svc;
  if (!svc.start(so)) {
    std::printf("démarrage impossible : %s\n", svc.error().c_str());
    return 1;
  }
  std::printf("service du direct : NMEA 0183 UDP 127.0.0.1:%d -> WebSocket ws://<cette machine>:%d/v2\n", udpPort,
              svc.wsPort());
  std::printf("brut et journal .hbj : %s\n", dir.u8string().c_str());
  if (forward.enabled)
    std::printf("navigation renvoyée vers OpenCPN : UDP %s\n", svc.forwardStatus().destination.c_str());
  else
    std::printf("navigation non renvoyée vers OpenCPN\n");
  std::printf("Entrée pour arrêter.\n");
  std::atomic<bool> stop{false};
  std::thread player;
  if (!capture.empty()) {
    player = std::thread([&] {
      Sock udp = socket(AF_INET, SOCK_DGRAM, 0);
      const sockaddr_in to = Loopback(udpPort);
      while (!stop) {
        const int64_t t0 = MonoNs();
        for (const Line& l : capture) {
          if (stop) break;
          const int64_t at = t0 + static_cast<int64_t>(l.t * 1e9 / speed);
          while (!stop && MonoNs() < at) SleepMs(5);
          sendto(udp, l.bytes.data(), static_cast<int>(l.bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to),
                 sizeof to);
        }
      }
      CloseSock(udp);
    });
    std::printf("capture rejouée en boucle (×%.1f) : %zu phrases\n", speed, capture.size());
  }
  std::thread ticker([&] {
    while (!stop) {
      for (int i = 0; i < 50 && !stop; ++i) SleepMs(100);
      if (stop) break;
      const auto st = svc.stats();
      const auto rc = svc.recipeCounters();
      const auto fw = svc.forwardStatus();
      std::printf("clients %llu, sondes %llu, lots %llu, lots rejoués %llu ; vers OpenCPN : %llu phrases, %llu "
                  "abandonnées, %llu erreurs%s%s\n",
                  static_cast<unsigned long long>(st.clients), static_cast<unsigned long long>(rc.produced),
                  static_cast<unsigned long long>(st.batches), static_cast<unsigned long long>(st.replayed),
                  static_cast<unsigned long long>(fw.sent), static_cast<unsigned long long>(fw.dropped),
                  static_cast<unsigned long long>(fw.sendErrors), fw.lastError.empty() ? "" : " : ",
                  fw.lastError.c_str());
      std::fflush(stdout);
    }
  });
  std::string line;
  std::getline(std::cin, line);
  stop = true;
  if (player.joinable()) player.join();
  ticker.join();
  const bool ok = svc.stop();
  std::printf("arrêté%s\n", ok ? "" : (" : " + svc.error()).c_str());
  return ok ? 0 : 1;
}

int Run(const std::vector<std::string>& args) {
  for (const auto& a : args)
    if (a == "--serve") {
      fs::path dir = fs::current_path() / "hb_serve";
      int udp = 10110, ws = 10120;
      double speed = 1;
      std::string replay;
      io::ForwardConfig forward;  // réglage par défaut (A-VALIDER Q20)
      for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--serve") continue;
        if (args[i] == "--no-forward") {
          forward.enabled = false;
          continue;
        }
        if (args[i] == "--forward" && i + 1 < args.size()) {
          const std::string v = args[++i];
          const size_t c = v.rfind(':');
          if (c == std::string::npos) {
            std::printf("--forward : <adresse:port> attendu\n");
            return 2;
          }
          forward.address = v.substr(0, c);
          if (forward.address.size() > 2 && forward.address.front() == '[' && forward.address.back() == ']')
            forward.address = forward.address.substr(1, forward.address.size() - 2);
          forward.port = std::atoi(v.c_str() + c + 1);
          forward.enabled = true;
          continue;
        }
        if (args[i] == "--dir" && i + 1 < args.size()) dir = fs::u8path(args[++i]);
        else if (args[i] == "--udp" && i + 1 < args.size()) udp = std::atoi(args[++i].c_str());
        else if (args[i] == "--ws" && i + 1 < args.size()) ws = std::atoi(args[++i].c_str());
        else if (args[i] == "--replay" && i + 1 < args.size()) replay = args[++i];
        else if (args[i] == "--speed" && i + 1 < args.size()) speed = std::max(0.1, std::atof(args[++i].c_str()));
        else {
          std::printf("usage : test_ws --serve [--udp <port>] [--ws <port>] [--dir <dossier>] [--replay <capture.tsv>] "
                      "[--speed <x>] [--forward <adresse:port> | --no-forward]\n");
          return 2;
        }
      }
      return Serve(dir, udp, ws, replay, speed, forward);
    }
  fs::path dir = fs::current_path() / "hb_test_ws";
  std::string capturePath, expectedPath;
  fs::path cross;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = fs::u8path(args[++i]);
    else if (args[i] == "--cross" && i + 1 < args.size()) cross = fs::u8path(args[++i]);
    else if (args[i] == "--capture" && i + 1 < args.size()) capturePath = args[++i];
    else if (args[i] == "--expected" && i + 1 < args.size()) expectedPath = args[++i];
    else {
      std::printf("usage : test_ws --capture <capture.tsv> --expected <attendu.tsv> [--dir <dossier>] "
                  "[--cross <dossier>]\n");
      return 2;
    }
  }
  std::vector<Line> capture;
  ExpectedFile ex;
  if (capturePath.empty() || !LoadCapture(capturePath, capture)) {
    std::printf("capture HydroSim illisible : %s\n", capturePath.c_str());
    return 1;
  }
  if (expectedPath.empty() || !LoadExpected(expectedPath, ex)) {
    std::printf("sondes attendues illisibles : %s\n", expectedPath.c_str());
    return 1;
  }
  std::printf("capture HydroSim (données simulées) : %zu phrases ; %zu sondes attendues\n", capture.size(),
              ex.s.size());
  const char* light = std::getenv("HB_TEST_LIGHT");
  const bool isLight = light && *light && std::strcmp(light, "0") != 0;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  int fail = TestDecode();
  if (!fail) fail = TestRecipe();
  if (!fail) fail = TestRecipeVessel();
  if (!fail) fail = TestService(dir, capture, ex, isLight ? 2.0 : 4.0, cross);  // ×4 : 60 s
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", dir.u8string().c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais du service du direct réussis\n");
  return 0;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  timeBeginPeriod(1);  // sommeil à la ms près pour le rejeu (essai seulement)
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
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
