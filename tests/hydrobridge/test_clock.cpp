// OpenBathy - HydroBridge : essais du modèle d'horloge et des latences (consigne T10, recette « direct » 0.4)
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

// 1. Modèle d'horloge (process::ClockModel) : enveloppe basse et fenêtre glissante, repère isolé écarté, saut de
//    l'horloge GNSS dans les deux sens (3 repères concordants), repères non concordants, source muette remplacée,
//    autre source ignorée, GNSS absent puis revenu, repères irréguliers, état connu à un instant passé.
// 2. Recette 0.4 sur des phrases fabriquées : positions placées à l'heure de leur fix, sonde à réception − latence,
//    heure GNSS des sondes et écart du PC ; mêmes sondes quand toutes les heures de réception sont décalées d'une
//    constante (rejeu = direct) ; sans heure GNSS : attente au début, puis heure du PC (comptée) ; heure de $PASHR ;
//    saut de l'horloge GNSS (mesures datées par leur réception, sondes dont l'heure recule refusées) ; latence d'une
//    connexion pour un cap sans heure.
// 3. Réglages : sounders[].latency_s, connections[].latency_s (bornes, écriture, recette).

#include "app/Config.h"
#include "process/Clock.h"
#include "process/DirectRecipe.h"

#include "bathycore/model/Hbj.h"
#include "bathycore/util/Json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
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
using namespace hb;

namespace {

constexpr int64_t S = 1000000000LL;
constexpr int64_t MS = 1000000LL;
constexpr int64_t kUtc0 = 1795687200LL * S;  // 2026-11-26T10:00:00Z

std::string Nmea(const std::string& body) {
  unsigned x = 0;
  for (char c : body) x ^= static_cast<unsigned char>(c);
  char t[8];
  std::snprintf(t, sizeof t, "*%02X\r\n", x);
  return "$" + body + t;
}

// ---------------------------------------------------------------- 1. modèle d'horloge
int TestModel() {
  {  // enveloppe basse : le plus petit écart de la fenêtre ; la fenêtre glisse
    process::ClockModel m;
    int64_t d = 0;
    CHECK(!m.offsetAt(0, d) && !m.known());
    const int64_t lag[] = {300, 120, 250, 80, 200, 150};
    for (int i = 0; i < 6; ++i) CHECK(m.mark(0, "GP", "GPZDA", i * S + lag[i] * MS, kUtc0 + i * S));
    CHECK(m.offsetAt(10 * S, d) && d == 80 * MS - kUtc0);
    CHECK(m.offsetAt(2 * S + 250 * MS, d) && d == 120 * MS - kUtc0);  // état connu à cet instant
    CHECK(!m.offsetAt(200 * MS, d) && m.offsetAt(300 * MS, d) && d == 300 * MS - kUtc0);  // avant le premier
    for (int i = 6; i < 40; ++i) CHECK(m.mark(0, "GP", "GPZDA", i * S + 200 * MS, kUtc0 + i * S));
    CHECK(m.offsetAt(40 * S, d) && d == 200 * MS - kUtc0);  // repère à 80 ms sorti de la fenêtre de 30 s
    int64_t start = 0;
    CHECK(m.first(start, d) && start == 300 * MS && d == 300 * MS - kUtc0);
    CHECK(m.marks() == 40 && m.rejected() == 0 && m.jumps().empty());
  }
  {  // repère isolé en retard de 3 s : écarté ; repères non concordants : écartés
    process::ClockModel m;
    for (int i = 0; i < 5; ++i) m.mark(0, "GP", "GPRMC", i * S + 100 * MS, kUtc0 + i * S);
    CHECK(!m.mark(0, "GP", "GPRMC", 5 * S + 3100 * MS, kUtc0 + 5 * S));
    CHECK(m.mark(0, "GP", "GPRMC", 6 * S + 100 * MS, kUtc0 + 6 * S) && m.rejected() == 1);
    CHECK(!m.mark(0, "GP", "GPRMC", 7 * S + 100 * MS, kUtc0 + 5 * S));  // −2 s
    CHECK(!m.mark(0, "GP", "GPRMC", 8 * S + 100 * MS, kUtc0 + 3 * S));  // −5 s : pas concordant
    CHECK(!m.mark(0, "GP", "GPRMC", 9 * S + 100 * MS, kUtc0 + 4 * S));
    CHECK(m.mark(0, "GP", "GPRMC", 10 * S + 100 * MS, kUtc0 + 10 * S));
    CHECK(m.rejected() == 4 && m.jumps().empty());
  }
  for (int sign : {-1, 1}) {  // saut de ±2 s : 3 repères concordants ouvrent un nouveau segment
    process::ClockModel m;
    for (int i = 0; i < 10; ++i) m.mark(0, "10", "PGN 126992", i * S + 50 * MS, kUtc0 + i * S);
    for (int i = 10; i < 12; ++i) CHECK(!m.mark(0, "10", "PGN 126992", i * S + 50 * MS, kUtc0 + i * S + sign * 2 * S));
    CHECK(m.mark(0, "10", "PGN 126992", 12 * S + 70 * MS, kUtc0 + 12 * S + sign * 2 * S));
    CHECK(m.jumps().size() == 1 && m.jumps()[0].stepNs == sign * 2 * S && !m.jumps()[0].sourceChanged);
    CHECK(m.jumps()[0].recv == 12 * S + 70 * MS && m.jumps()[0].gnssNs == kUtc0 + 12 * S + sign * 2 * S);
    int64_t d = 0;
    CHECK(m.offsetAt(12 * S, d) && d == 50 * MS - kUtc0);                  // avant la décision : ancien segment
    CHECK(m.offsetAt(12 * S + 70 * MS, d) && d == 50 * MS - kUtc0 - sign * 2 * S);  // enveloppe des 3 repères
    CHECK(m.mark(0, "10", "PGN 126992", 13 * S + 50 * MS, kUtc0 + 13 * S + sign * 2 * S) && m.rejected() == 0);
  }
  {  // source : autre source ignorée ; source muette 3 s remplacée (saut noté si l'écart change)
    process::ClockModel m;
    for (int i = 0; i < 5; ++i) m.mark(0, "GP", "GPZDA", i * S, kUtc0 + i * S);
    CHECK(!m.mark(1, "10", "PGN 126992", 4 * S + 500 * MS, kUtc0 + 4 * S));
    CHECK(m.mark(1, "10", "PGN 126992", 7 * S + 100 * MS, kUtc0 + 7 * S));  // 3,1 s sans la première
    CHECK(m.source() == 1 && m.device() == "10" && m.sentence() == "PGN 126992" && m.jumps().empty());
    CHECK(m.mark(1, "10", "PGN 126992", 8 * S + 100 * MS, kUtc0 + 8 * S));
    CHECK(m.mark(0, "GP", "GPZDA", 20 * S, kUtc0 + 19 * S));  // 1 s d'écart : saut noté avec la source
    CHECK(m.jumps().size() == 1 && m.jumps()[0].sourceChanged && m.jumps()[0].stepNs == -900 * MS);
  }
  {  // GNSS absent 60 s puis revenu (même horloge) ; repères irréguliers
    process::ClockModel m;
    const int64_t at[] = {0, 300, 1200, 1300, 8000, 8100, 9000};
    for (int64_t ms : at) m.mark(0, "GP", "GPRMC", ms * MS + 100 * MS, kUtc0 + ms * MS);
    int64_t d = 0;
    CHECK(m.offsetAt(60 * S, d) && d == 100 * MS - kUtc0);  // dernier modèle gardé
    CHECK(m.mark(0, "GP", "GPRMC", 70 * S + 80 * MS, kUtc0 + 70 * S));
    CHECK(m.offsetAt(71 * S, d) && d == 80 * MS - kUtc0 && m.jumps().empty() && m.rejected() == 0);
  }
  std::printf("modèle d'horloge : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 2. recette 0.4
// GNSS (connexion 0) : RMC et ZDA de la seconde i reçus `lagMs` après le fix (GGA 1 ms plus tard), heure écrite
// décalée de `shiftS` ; sondeur (connexion 1) : DPT reçue à i + 0,5 s, mesurée `latMs` plus tôt. `offset` : heure de
// réception = offset + heure simulée (direct : 0 ; rejeu : heure UTC de la réception).
struct Feed {
  int64_t offset = 0;
  int lagMs = 300;
  int seconds = 12;
  int shiftAt = -1;  // seconde où l'horloge GNSS saute de -2 s
  bool rmc = true;   // faux : GGA seule (aucune heure GNSS datée)
  bool pashr = false;
};

void Run(process::DirectRecipe& r, const Feed& f, std::vector<Sounding>& out) {
  for (int i = 0; i < f.seconds; ++i) {
    const int sec = (f.shiftAt >= 0 && i >= f.shiftAt) ? i - 2 : i;
    char tod[32], lat[32], zda[96];
    std::snprintf(tod, sizeof tod, "1000%02d.00", sec);
    std::snprintf(lat, sizeof lat, "4800.%04d", i * 6);  // 1e-5 ° par seconde de fix
    std::snprintf(zda, sizeof zda, "GPZDA,%s,26,11,2026,00,00", tod);
    const int64_t at = f.offset + i * S + f.lagMs * MS;
    if (f.rmc) {
      r.onSentence(0, at, Nmea(std::string("GPRMC,") + tod + ",A," + lat + ",N,00400.0000,W,5.0,90.0,261126,,,A"));
      r.onSentence(0, at, Nmea(zda));
    }
    r.onSentence(0, at + MS, Nmea(std::string("GPGGA,") + tod + "," + lat + ",N,00400.0000,W,1,10,0.9,1.0,M,50.0,M,,"));
    r.poll(at + MS, out);
    if (f.pashr)  // pilonnement = 0,1 m × seconde de la mesure, reçue 0,4 s après (heure écrite : celle de la mesure)
      for (int k = 0; k < 10; ++k) {
        char p[96];
        std::snprintf(p, sizeof p, "PASHR,1000%02d.%02d,090.00,T,0.00,0.00,%.2f,0.1,0.1,0.1,2,1", sec, k * 10,
                      0.1 * (i + k / 10.0));
        r.onSentence(0, f.offset + i * S + k * 100 * MS + 400 * MS, Nmea(p));
        r.poll(f.offset + i * S + k * 100 * MS + 400 * MS, out);
      }
    r.onSentence(1, f.offset + i * S + 500 * MS, Nmea("SDDPT,10.0,0.5"));
    r.poll(f.offset + i * S + 500 * MS, out);
  }
  r.poll(f.offset + 100 * S, out);
}

process::RecipeOptions Options() {
  process::RecipeOptions o;
  o.transducerDepth["sonde/SD"] = 0.5;
  o.connectionLatencyNs["gnss"] = 300 * MS;
  o.sounderLatencyNs["sonde/SD"] = 200 * MS;
  return o;
}

process::DirectRecipe Make(const process::RecipeOptions& o, int64_t pcMinusSim) {
  return process::DirectRecipe(o, {{"gnss", "UDP:127.0.0.1:1"}, {"sonde", "UDP:127.0.0.1:2"}},
                               [pcMinusSim](int64_t m) { return m + pcMinusSim; });
}

int TestRecipe() {
  const int64_t pc = kUtc0 + 5 * S;  // horloge du PC en avance de 5 s
  std::vector<Sounding> a, b;
  {  // positions à l'heure du fix, sonde à réception − latence, heure GNSS
    auto r = Make(Options(), pc);
    Feed f;
    Run(r, f, a);
    CHECK(a.size() == 12);  // la dernière sonde n'a pas de position après elle : « douteux »
    for (size_t i = 0; i < 11; ++i) {
      CHECK(a[i].t_us == (kUtc0 + int64_t(i) * S + 300 * MS) / 1000);  // mesurée à i + 0,3 s (heure GNSS)
      CHECK(std::fabs(a[i].lat - (48 + 1e-5 * (double(i) + 0.3))) < 1e-9);
      CHECK(a[i].state == bathycore::model::SoundingState::Valid);
    }
    const process::RecipeClock k = r.clock();
    CHECK(k.gnss && k.source == 0 && k.device == "GP" && k.pcMinusGnssNs == 5 * S && k.jumps.empty());
    CHECK(k.marks == 24 && r.counters().systemTime == 0 && r.counters().clockFallback == 0);
  }
  {  // rejeu : heures de réception = heure du PC enregistrée ; mêmes sondes
    auto r = Make(Options(), 0);
    Feed f;
    f.offset = pc;
    Run(r, f, b);
    CHECK(b.size() == a.size());
    for (size_t i = 0; i < a.size(); ++i)
      CHECK(a[i].t_us == b[i].t_us && a[i].lat == b[i].lat && a[i].lon == b[i].lon && a[i].z == b[i].z &&
            a[i].state == b[i].state);
    CHECK(r.clock().pcMinusGnssNs == 5 * S);
  }
  {  // latences nulles et heure du PC : sondes à la réception (recette 0.3)
    process::RecipeOptions o = Options();
    o.gnssClock = false;
    o.connectionLatencyNs.clear();
    o.sounderLatencyNs.clear();
    auto r = Make(o, pc);
    std::vector<Sounding> c;
    Run(r, Feed(), c);
    CHECK(c.size() == 12 && c[0].t_us == (pc + 500 * MS) / 1000);
    CHECK(std::fabs(c[0].lat - (48 + 1e-5 * (0.5 - 0.3))) < 1e-9);  // positions à leur réception (+0,3 s)
    CHECK(!r.clock().gnss && r.counters().systemTime == 12);
  }
  {  // sans heure GNSS datée (GGA seule) : attente du premier repère au début, puis heure du PC
    auto r = Make(Options(), pc);
    Feed f;
    f.rmc = false;
    std::vector<Sounding> c;
    for (int i = 0; i < 3; ++i) {
      r.onSentence(0, i * S + 300 * MS, Nmea("GPGGA,1000" + std::string(i < 10 ? "0" : "") + std::to_string(i) +
                                                 ".00,4800.0000,N,00400.0000,W,1,10,0.9,1.0,M,50.0,M,,"));
      r.onSentence(1, i * S + 500 * MS, Nmea("SDDPT,10.0,0.5"));
      r.poll(i * S + 500 * MS, c);
    }
    CHECK(c.empty());  // première sonde : premier repère attendu 3 s
    r.poll(3 * S + 600 * MS, c);
    CHECK(c.size() == 1 && c[0].t_us == (pc + 300 * MS) / 1000 && r.counters().systemTime == 1);
    CHECK(!r.clock().gnss);
  }
  {  // heure de $PASHR : pilonnement pris à l'instant de la mesure, pas à la réception
    process::RecipeOptions o = Options();
    o.pashrVariant["gnss"] = "novatel";
    auto r = Make(o, pc);
    Feed f;
    f.pashr = true;
    std::vector<Sounding> c;
    Run(r, f, c);
    CHECK(c.size() >= 10);
    for (size_t i = 1; i < 9; ++i)  // z = 10 + 0,5 − pilonnement(i + 0,3 s) = 10,5 − 0,1 × (i + 0,3)
      CHECK(std::fabs(double(c[i].z) - (10.5 - 0.1 * (double(i) + 0.3))) < 1e-5);
  }
  {  // saut de −2 s de l'horloge GNSS à la seconde 8 : mesures datées par leur réception le temps de la confirmation,
     // nouveau segment, sondes dont l'heure recule refusées
    auto r = Make(Options(), pc);
    Feed f;
    f.seconds = 16;
    f.shiftAt = 8;
    std::vector<Sounding> c;
    Run(r, f, c);
    const process::RecipeClock k = r.clock();
    CHECK(k.jumps.size() == 1 && k.jumps[0].stepNs == -2 * S);
    CHECK(r.counters().clockFallback >= 1);
    uint64_t refused = 0;
    for (const auto& st : r.streams()) refused += st.orderRefused;
    CHECK(refused >= 1 && c.size() + refused == 16);
    for (const auto& s : c) CHECK(std::fabs(s.lat - 48) < 1e-3 && s.state != bathycore::model::SoundingState::Rejected);
    CHECK(k.pcMinusGnssNs == 7 * S);
  }
  {  // latence d'une connexion pour un cap sans heure : HDT placé à réception − latence
    process::RecipeOptions o = Options();
    o.offset["sonde/SD"] = {{2.0, 0, 0}};
    auto r = Make(o, pc);
    std::vector<Sounding> c;
    for (int i = 0; i < 6; ++i) {
      char tod[32], lat[32], hdt[32];
      std::snprintf(tod, sizeof tod, "1000%02d.00", i);
      std::snprintf(lat, sizeof lat, "4800.%04d", i * 6);
      r.onSentence(0, i * S + 300 * MS, Nmea(std::string("GPRMC,") + tod + ",A," + lat +
                                             ",N,00400.0000,W,5.0,90.0,261126,,,A"));
      for (int k = 0; k < 10; ++k) {  // cap = 10 × seconde de la mesure (mesuré 0,3 s avant sa réception)
        std::snprintf(hdt, sizeof hdt, "GPHDT,%.2f,T", 10.0 * (i + k / 10.0));
        r.onSentence(0, i * S + k * 100 * MS + 300 * MS, Nmea(hdt));
      }
      r.onSentence(1, i * S + 500 * MS, Nmea("SDDPT,10.0,0.5"));
      r.poll(i * S + 500 * MS, c);
    }
    r.poll(20 * S, c);
    CHECK(c.size() >= 4);
    // sonde de la seconde 2 mesurée à 2,3 s : cap 23° ; décalage de 2 m vers l'avant tourné de 23°
    const double h = 23.0 * 3.14159265358979323846 / 180.0;
    const double north = 2.0 * std::cos(h);
    const double base = 48 + 1e-5 * 2.3;
    CHECK(std::fabs((c[2].lat - base) * 111200.0 - north) < 0.01);
  }
  std::printf("recette 0.4 sur des phrases fabriquées : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 3. réglages
int TestConfig() {
  const auto parse = [](const std::string& text, app::AppConfig& c, std::vector<std::string>& errs) {
    bathycore::util::Json j;
    std::string e;
    if (!bathycore::util::Json::Parse(text, j, e)) return false;
    return app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), c, errs);
  };
  app::AppConfig c;
  std::vector<std::string> errs;
  CHECK(parse(R"({"connections":[{"name":"n2k","port":1457,"format":"yd_raw","latency_s":0.05},)"
              R"({"name":"sonde","port":10112}],"sounders":[{"key":"n2k/35","transducer_depth_m":0.6,"latency_s":0.2}]})",
              c, errs));
  CHECK(errs.empty() && c.connectionLatencyS.at("n2k") == 0.05 && c.sounders[0].latencyS == 0.2);
  const process::RecipeOptions o = app::RecipeFromConfig(c);
  CHECK(o.connectionLatencyNs.at("n2k") == 50 * MS && o.sounderLatencyNs.at("n2k/35") == 200 * MS);
  CHECK(o.connectionLatencyNs.size() == 1 && o.gnssClock);
  const std::string js = app::ConfigToJson(c, false);
  CHECK(js.find(R"("format":"yd_raw","address":"","port":1457,"silence_s":5,"retry_s":2,"latency_s":0.05})") !=
        std::string::npos);
  CHECK(js.find(R"("offset_m":[0,0,0],"latency_s":0.2})") != std::string::npos);
  app::AppConfig c2;
  errs.clear();
  CHECK(parse(js, c2, errs) && c2.connectionLatencyS == c.connectionLatencyS && c2.sounders[0].latencyS == 0.2);
  for (const char* bad : {R"({"sounders":[{"key":"n2k/35","transducer_depth_m":0.6,"latency_s":5.5}]})",
                          R"({"connections":[{"name":"n","port":1,"latency_s":-0.1}]})",
                          R"({"connections":[{"name":"n","port":1,"latency_s":"0.1"}]})"}) {
    app::AppConfig x;
    errs.clear();
    CHECK(!parse(bad, x, errs) && !errs.empty());
  }
  std::printf("réglages de latence : OK\n");
  return 0;
}

int Main() {
  if (TestModel() || TestRecipe() || TestConfig()) return 1;
  std::printf("horloge et latences : tout est bon\n");
  return 0;
}

}  // namespace

int main() {
#if defined(_WIN32)
  SetConsoleOutputCP(CP_UTF8);
#endif
  return Main();
}
