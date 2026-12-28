// OpenBathy - HydroBridge : lecture d'un serveur Signal K et sources ignorées (consigne T12, A-VALIDER Q42)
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

// test_signalk [--dir D]
// - messages Signal K : hello, delta (`$source`, `source.sentence`, `source.pgn`), ancien format de `source`, autre
//   navire, illisible ; qualité `methodQuality` ; dates ISO 8601 ; abonnement ; émetteur d'une phrase NMEA 0183 ;
// - réglages : connexion « signalk » (port 3000, format imposé, hôte obligatoire), « ignore » lu, écrit et passé à
//   la recette, renvoi refusé ;
// - recette : valeurs du cache après le hello écartées, position corrigée par la qualité du même PGN, DPT retenue
//   et DBT écartée, sources ignorées (Signal K, émetteur NMEA 0183, adresse NMEA 2000) ;
// - connexion : serveur WebSocket local (bathycore::net) qui joue un serveur Signal K : abonnement reçu, brut
//   (encodage signalk-delta) octet pour octet, repères d'horloge, sources vues, reconnexion ; refus de la poignée de
//   main : motif « accès refusé ».
// Données fabriquées (pas de DATAtest).

#include "app/Config.h"
#include "decode/Nmea0183.h"
#include "decode/SignalK.h"
#include "io/Acquisition.h"
#include "io/Message.h"
#include "io/NavForwarder.h"
#include "io/RawReader.h"
#include "io/Transport.h"
#include "process/DirectRecipe.h"

#include "bathycore/net/WebSocket.h"
#include "bathycore/util/Json.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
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

namespace fs = std::filesystem;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kS = 1000000000LL;
constexpr int64_t kStartUtcNs = 1795687200LL * kS;  // 2026-11-26T10:00:00Z
const char* const kHello =
    R"({"name":"signalk-server","version":"2.38.0","self":"vessels.urn:mrn:signalk:uuid:essai","roles":["master"]})";

std::string Nmea(const std::string& body) {
  unsigned x = 0;
  for (char ch : body) x ^= static_cast<unsigned char>(ch);
  char t[8];
  std::snprintf(t, sizeof t, "*%02X\r\n", x);
  return "$" + body + t;
}

// Delta d'une valeur (format de signalk-server 2.38) ; `origin` : « pgn:129029 » ou « sentence:DPT »
std::string Delta(const std::string& source, const std::string& origin, const std::string& path,
                  const std::string& value, const std::string& context = "vessels.urn:mrn:signalk:uuid:essai") {
  std::string so;
  if (origin.compare(0, 4, "pgn:") == 0) so = R"({"label":"n2k","type":"NMEA2000","pgn":)" + origin.substr(4) + "}";
  else so = R"({"label":"x","type":"NMEA0183","sentence":")" + origin.substr(9) + "\"}";
  return R"({"context":")" + context + R"(","updates":[{"source":)" + so + R"(,"$source":")" + source +
         R"(","timestamp":"2026-12-05T11:00:54.816Z","values":[{"path":")" + path + R"(","value":)" + value + "}]}]}";
}

int TestDecode() {
  std::string self;
  std::vector<decode::SignalKValue> v;
  CHECK(decode::ReadSignalK(kHello, self, v) == decode::SignalKKind::Hello && self ==
                                                                                 "vessels.urn:mrn:signalk:uuid:essai");
  CHECK(decode::ReadSignalK(Delta("n2k.c0789100e82c18d6", "pgn:129029", "navigation.position",
                                  R"({"longitude":-4.49,"latitude":48.38})"),
                            self, v) == decode::SignalKKind::Delta);
  CHECK(v.size() == 1 && v[0].source == "n2k.c0789100e82c18d6" && v[0].pgn == 129029 && v[0].sentence.empty() &&
        v[0].path == "navigation.position" && std::fabs(v[0].value["latitude"].num() - 48.38) < 1e-12);
  CHECK(decode::ReadSignalK(Delta("sonde0183.SD", "sentence:DPT", "environment.depth.belowTransducer", "16.5"), self,
                            v) == decode::SignalKKind::Delta);
  CHECK(v.size() == 1 && v[0].sentence == "DPT" && v[0].pgn == -1 && v[0].value.num() == 16.5);
  // autre navire (AIS) : rien ; « vessels.self » : lu
  CHECK(decode::ReadSignalK(Delta("ais.AI", "sentence:VDM", "navigation.position", "{}", "vessels.urn:mrn:imo:1"),
                            self, v) == decode::SignalKKind::Other && v.empty());
  CHECK(decode::ReadSignalK(Delta("a.b", "pgn:127250", "navigation.headingTrue", "1.5", "vessels.self"), self, v) ==
            decode::SignalKKind::Delta &&
        v.size() == 1);
  // ancien format : `source` seule (label et src / talker)
  CHECK(decode::ReadSignalK(
            R"({"updates":[{"source":{"label":"gps","talker":"GP","sentence":"RMC"},"values":[{"path":"navigation.datetime","value":"2026-11-26T10:00:00Z"}]}]})",
            self, v) == decode::SignalKKind::Delta &&
        v.size() == 1 && v[0].source == "gps.GP" && v[0].sentence == "RMC");
  CHECK(decode::ReadSignalK("{\"updates\":[", self, v) == decode::SignalKKind::Unreadable);
  CHECK(decode::ReadSignalK(R"({"requestId":"1","state":"COMPLETED"})", self, v) == decode::SignalKKind::Other);
  // qualité et dates
  CHECK(decode::SignalKMethodQuality("RTK fixed integer") == 4 && decode::SignalKMethodQuality("GNSS Fix") == 1 &&
        decode::SignalKMethodQuality("Estimated (DR) mode") == 6 && decode::SignalKMethodQuality("no GPS") == 0 &&
        decode::SignalKMethodQuality("?") == -1);
  int64_t ns = 0;
  CHECK(decode::SignalKTime("2026-11-26T10:00:00.47490Z", ns) && ns == kStartUtcNs + 474900000LL);
  CHECK(decode::SignalKTime("2026-11-26T10:00:01+00:00", ns) && ns == kStartUtcNs + kS);
  CHECK(decode::SignalKTime("2026-11-26T10:00:00.123456789123Z", ns) && ns == kStartUtcNs + 123456789LL);
  CHECK(!decode::SignalKTime("2026-11-26T10:00:00+01:00", ns) && !decode::SignalKTime("2026-11-26", ns) &&
        !decode::SignalKTime("2026-13-26T10:00:00Z", ns));
  // abonnement : tous les chemins lus, à chaque changement
  Json sub;
  std::string err;
  CHECK(Json::Parse(decode::SignalKSubscription(), sub, err) && sub["context"].str() == "vessels.self" &&
        sub["subscribe"].size() == decode::kSignalKPathCount && sub["subscribe"].items().front()["policy"].str() == "instant");
  // émetteur d'une phrase NMEA 0183 (source ignorable)
  std::string em, se;
  CHECK(decode::NmeaEmitter("$GPGGA,1,2*00", em, se) && em == "GP" && se == "GGA");
  CHECK(decode::NmeaEmitter("$PASHR,1*00", em, se) && em == "PASHR" && se == "PASHR");
  CHECK(decode::NmeaEmitter("!AIVDM,1", em, se) && em == "AI" && se == "VDM");
  CHECK(!decode::NmeaEmitter("$G", em, se) && !decode::NmeaEmitter("GPGGA,1", em, se) &&
        !decode::NmeaEmitter("$GP GGA,1", em, se));
  std::printf("messages Signal K, qualité, dates, abonnement, émetteurs NMEA 0183 : OK\n");
  return 0;
}

// Fragment de hydrobridge.json lu comme par le service (réglages par défaut complétés)
bool Fragment(const std::string& text, app::AppConfig& c, std::vector<std::string>& errs) {
  Json j;
  std::string e;
  if (!Json::Parse(text, j, e)) {
    errs.push_back(e);
    return false;
  }
  return app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), c, errs);
}

int TestConfig() {
  app::AppConfig c;
  std::vector<std::string> errs;
  const bool read = Fragment(
      R"({"connections":[{"name":"sk","kind":"signalk","address":"localhost","ignore":["gnss0183.GP"]},
                         {"name":"nmea","port":10110,"ignore":["GP","PASHR"]}]})",
      c, errs);
  for (const auto& e : errs) std::printf("réglages : %s\n", e.c_str());
  CHECK(read && errs.empty() && c.connections.size() == 2);
  const io::ConnectionConfig& sk = c.connections[0];
  CHECK(sk.kind == io::ConnectionKind::SignalK && sk.port == 3000 && sk.format == io::ConnectionFormat::SignalK &&
        std::string(io::FormatEncoding(sk.format)) == "signalk-delta" && !io::IsN2k(sk.format) &&
        !io::IsNmea0183(sk.format) && io::TransportText(sk) == "Signal K:localhost:3000");
  CHECK(c.ignoredSources.at("sk") == std::vector<std::string>{"gnss0183.GP"} &&
        (c.ignoredSources.at("nmea") == std::vector<std::string>{"GP", "PASHR"}));
  // écrits tels quels, relus à l'identique ; passés à la recette
  const std::string js = app::ConfigToJson(c, false);
  CHECK(js.find(R"("kind":"signalk")") != std::string::npos &&
        js.find(R"("ignore":["gnss0183.GP"])") != std::string::npos && js.find(R"("format":"signalk")") ==
                                                                              std::string::npos);
  app::AppConfig c2;
  CHECK(app::ParseConfig(js, c2, errs) && app::ConfigToJson(c2, false) == js);
  const process::RecipeOptions o = app::RecipeFromConfig(c);
  CHECK(o.ignoredSources.at("nmea").count("PASHR") == 1 && o.ignoredSources.at("sk").count("gnss0183.GP") == 1);
  // erreurs : format donné, liste d'ignorées fausse, type inconnu ; hôte obligatoire
  for (const char* bad : {R"({"connections":[{"name":"sk","kind":"signalk","address":"h","format":"yd_raw"}]})",
                          R"({"connections":[{"name":"n","port":1,"ignore":["GP",3]}]})",
                          R"({"connections":[{"name":"n","port":1,"ignore":"GP"}]})",
                          R"({"connections":[{"name":"n","kind":"ws","port":1}]})"}) {
    app::AppConfig x;
    errs.clear();
    CHECK(!Fragment(bad, x, errs) && !errs.empty());
  }
  io::ConnectionConfig noHost = sk;
  noHost.address.clear();
  std::string err;
  CHECK(!io::CheckConnectionConfig(noHost, err) && err.find("Signal K") != std::string::npos);
  CHECK(io::CheckConnectionConfig(sk, err));
  // renvoi : jamais pour une connexion Signal K (A-VALIDER Q42 e)
  io::ForwardConfig f;
  f.filters.push_back({"sk", io::ForwardSelect::Types, {"RMC"}});
  CHECK(!io::CheckForwardConfig(f, c.connections, err) && err.find("Signal K") != std::string::npos);
  std::printf("réglages : connexion Signal K, sources ignorées, renvoi refusé : OK\n");
  return 0;
}

struct RecipeRun {
  std::vector<bathycore::model::Sounding> got;
  std::map<int, std::string> talker;
  process::RecipeCounters cnt;
};

RecipeRun RunRecipe(const std::string& settings,
                    const std::vector<std::pair<int64_t, std::pair<int, std::string>>>& msgs) {
  RecipeRun out;
  Json j;
  std::string err;
  app::AppConfig cfg;
  std::vector<std::string> errs;
  if (!Json::Parse(settings, j, err) || !app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), cfg, errs)) {
    for (const auto& e : errs) std::printf("réglages : %s\n", e.c_str());
    return out;
  }
  process::RecipeOptions o = app::RecipeFromConfig(cfg);
  std::vector<process::RecipeSource> src;
  for (const auto& c : cfg.connections) src.push_back({c.name, io::TransportText(c), io::FormatEncoding(c.format)});
  process::DirectRecipe r(o, src, [](int64_t m) { return kStartUtcNs + m; });
  int64_t last = 0;
  for (const auto& m : msgs) {
    r.onSentence(m.second.first, m.first, m.second.second);
    r.poll(m.first, out.got);
    last = m.first;
  }
  r.poll(last + 3600 * kS, out.got);
  for (const auto& s : r.streams()) out.talker[s.id] = s.talker;
  out.cnt = r.counters();
  return out;
}

int TestRecipe() {
  // Signal K : un récepteur NMEA 2000 (129029 à 1 Hz : position puis qualité, comme signalk-server ; 129025 à
  // 5 Hz), un sondeur NMEA 0183 qui envoie DPT (10 m) et DBT (20 m) sous la même source
  const std::string base =
      R"({"simulation":true,"connections":[{"name":"sk","kind":"signalk","address":"localhost","latency_s":0.05%s}],
          "sounders":[{"key":"sk/sonde.SD","transducer_depth_m":0.5,"offset_m":[0,0,0]}]})";
  std::vector<std::pair<int64_t, std::pair<int, std::string>>> msgs;
  const auto at = [&](double t, const std::string& m) { msgs.push_back({std::llround(t * 1e9), {0, m}}); };
  at(0.0, kHello);
  at(0.01, Delta("n2k.aa", "pgn:129029", "navigation.gnss.methodQuality", "\"GNSS Fix\""));  // cache du serveur
  at(0.02, Delta("sonde.SD", "sentence:DPT", "environment.depth.belowTransducer", "30"));     // cache du serveur
  for (int k = 0; k < 100; ++k) {  // 1,5 s à 21,3 s
    const double t = 1.5 + 0.2 * k;
    char pos[96];
    std::snprintf(pos, sizeof pos, R"({"longitude":-4.49,"latitude":%.7f})", 48.38 + 1e-6 * k);
    const bool full = k % 5 == 0;
    at(t, Delta("n2k.aa", full ? "pgn:129029" : "pgn:129025", "navigation.position", pos));
    if (full) at(t + 0.0004, Delta("n2k.aa", "pgn:129029", "navigation.gnss.methodQuality", "\"RTK fixed integer\""));
    if (k % 2 == 0)
      at(t + 0.05, Delta("sonde.SD", k % 4 == 0 ? "sentence:DPT" : "sentence:DBT", "environment.depth.belowTransducer",
                         k % 4 == 0 ? "10" : "20"));
  }
  char s0[512], s1[512];
  std::snprintf(s0, sizeof s0, base.c_str(), "");
  std::snprintf(s1, sizeof s1, base.c_str(), R"(,"ignore":["sonde.SD"])");
  RecipeRun a = RunRecipe(s0, msgs);
  std::printf("recette Signal K : %zu sondes, %llu valeurs du cache écartées, %llu DBT écartées\n", a.got.size(),
              static_cast<unsigned long long>(a.cnt.signalKCached), static_cast<unsigned long long>(a.cnt.otherPath));
  CHECK(a.cnt.signalKCached == 2 && a.got.size() > 20);
  for (const auto& s : a.got)  // DPT seulement (10 m + 0,5 m), RTK fixe (qualité du même 129029), simulée
    CHECK(std::fabs(double(s.z) - 10.5) < 1e-4 && static_cast<int>(s.fix) == 4 && s.simulated &&
          a.talker[s.stream] == "sonde.SD");
  CHECK(a.cnt.otherPath > 10);
  RecipeRun b = RunRecipe(s1, msgs);
  CHECK(b.got.empty() && b.cnt.ignored >= 50 && b.cnt.depthSentences == 0);

  // NMEA 0183 : émetteur ignoré (sondeur SD, puis récepteur GP : plus de position)
  const std::string nm =
      R"({"simulation":true,"connections":[{"name":"nmea","port":10110%s}],
          "sounders":[{"key":"nmea/SD","transducer_depth_m":0.5,"offset_m":[0,0,0]}]})";
  std::vector<std::pair<int64_t, std::pair<int, std::string>>> m0;
  for (int k = 0; k < 20; ++k) {
    char g[96];
    std::snprintf(g, sizeof g, "GPGGA,1000%02d.00,4822.8000,N,00429.4000,W,1,10,0.9,1.0,M,50.0,M,,", k);
    m0.push_back({k * kS, {0, Nmea(g)}});
    m0.push_back({k * kS + kS / 2, {0, Nmea("SDDPT,12.0,0.0")}});
  }
  char n0[512], n1[512], n2[512];
  std::snprintf(n0, sizeof n0, nm.c_str(), "");
  std::snprintf(n1, sizeof n1, nm.c_str(), R"(,"ignore":["SD"])");
  std::snprintf(n2, sizeof n2, nm.c_str(), R"(,"ignore":["GP"])");
  RecipeRun c0 = RunRecipe(n0, m0), c1 = RunRecipe(n1, m0), c2 = RunRecipe(n2, m0);
  CHECK(c0.got.size() >= 18 && c0.cnt.ignored == 0);
  CHECK(c1.got.empty() && c1.cnt.ignored == 20 && c1.cnt.depthSentences == 0);
  CHECK(c2.got.empty() && c2.cnt.ignored == 20 && c2.cnt.noPosition >= 18);

  // NMEA 2000 (YD RAW) : 128267 de l'adresse 35 (12,00 m), adresse ignorée ou non
  const std::string yd = R"({"connections":[{"name":"n2k","port":1457,"format":"yd_raw"%s}]})";
  std::vector<std::pair<int64_t, std::pair<int, std::string>>> m1;
  for (int k = 0; k < 10; ++k)
    m1.push_back({k * kS, {0, "10:00:00.000 R 0DF50B23 01 B0 04 00 00 00 00 FF\r\n"}});
  char y0[256], y1[256];
  std::snprintf(y0, sizeof y0, yd.c_str(), "");
  std::snprintf(y1, sizeof y1, yd.c_str(), R"(,"ignore":["35"])");
  RecipeRun d0 = RunRecipe(y0, m1), d1 = RunRecipe(y1, m1);
  CHECK(d0.cnt.depthSentences == 10 && d0.cnt.ignored == 0);
  CHECK(d1.cnt.depthSentences == 0 && d1.cnt.ignored == 10 && d1.cnt.n2kMessages == 10);
  std::printf("recette : cache du serveur, qualité du même PGN, DPT plutôt que DBT, sources ignorées (Signal K, "
              "NMEA 0183, NMEA 2000) : OK\n");
  return 0;
}

// Recette 0.11 (A-VALIDER Q44 a) : arrêt du serveur. Positions (GGA) et caps à 10 Hz, sondeur régulier à 5 Hz
// (profondeur = son numéro, pour retrouver l'instant vrai), sondeur irrégulier ; reçus 3 ms après leur instant vrai,
// sauf de 20,0 à 20,5 s : retenus par le serveur puis livrés d'un coup à 20,5 s (0,5 ms d'écart). Attendu : les
// sondes du sondeur régulier à leur instant vrai (à 2 ms près) et à leur position vraie, celles du sondeur irrégulier
// reçues dans la rafale douteuses ; sans arrêt (même flux à 3 ms), rien n'est redaté.
int TestStall() {
  const std::string cfg =
      R"({"simulation":true,"connections":[{"name":"sk","kind":"signalk","address":"localhost","latency_s":0}],
          "sounders":[{"key":"sk/reg.SD","transducer_depth_m":0.5,"offset_m":[0,0,0],"latency_s":0},
                      {"key":"sk/irr.SD","transducer_depth_m":0.5,"offset_m":[0,0,0],"latency_s":0}]})";
  struct Msg {
    double t;  // instant vrai (s)
    std::string text;
  };
  std::vector<Msg> v;
  const auto latAt = [](double t) { return 48.38 + 1e-5 * t; };  // vers le nord, 1,1 m/s
  for (int j = 0; j < 400; ++j) {  // 1 s à 41 s
    const double t = 1.0 + 0.1 * j;
    char pos[96];
    std::snprintf(pos, sizeof pos, R"({"longitude":-4.49,"latitude":%.9f})", latAt(t));
    v.push_back({t, Delta("gnss.GP", "sentence:GGA", "navigation.position", pos)});
    v.push_back({t + 0.05, Delta("hdg.HE", "sentence:HDT", "navigation.headingTrue", "0")});
  }
  for (int k = 0; k < 195; ++k) {  // sondeur régulier, 5 Hz ; profondeur 10 m + k cm
    char d[32];
    std::snprintf(d, sizeof d, "%.2f", 10.0 + 0.01 * k);
    v.push_back({1.02 + 0.2 * k, Delta("reg.SD", "sentence:DPT", "environment.depth.belowTransducer", d)});
  }
  double ti = 1.03;
  for (int k = 0; ti < 40.0; ++k) {  // sondeur irrégulier : 0,1 s puis 0,4 s
    v.push_back({ti, Delta("irr.SD", "sentence:DPT", "environment.depth.belowTransducer", "30")});
    ti += k % 2 ? 0.4 : 0.1;
  }
  std::stable_sort(v.begin(), v.end(), [](const Msg& a, const Msg& b) { return a.t < b.t; });
  std::vector<std::pair<int64_t, std::pair<int, std::string>>> stalled, steady;
  stalled.push_back({0, {0, kHello}});
  steady.push_back({0, {0, kHello}});
  int burst = 0;
  double prev = 0;
  for (const Msg& m : v) {  // le serveur livre dans l'ordre : rien ne passe avant la fin de la rafale
    double arr = m.t + 0.003;
    if (m.t >= 20.0 && m.t < 20.5) {
      arr = 20.5;
      ++burst;
    }
    arr = std::max(arr, prev + 0.0005);
    prev = arr;
    stalled.push_back({std::llround(arr * 1e9), {0, m.text}});
    steady.push_back({std::llround((m.t + 0.003) * 1e9), {0, m.text}});
  }
  RecipeRun a = RunRecipe(cfg, stalled), b = RunRecipe(cfg, steady);
  CHECK(burst > 10 && a.cnt.signalKStalls == 1 && a.cnt.signalKRedated > 10 && a.cnt.signalKDoubtful >= 1);
  CHECK(b.cnt.signalKStalls == 0 && b.cnt.signalKRedated == 0 && b.cnt.signalKDoubtful == 0);
  size_t reg = 0, around = 0, irrBurst = 0, irrDoubtful = 0;
  double worstT = 0, worstM = 0;
  for (const auto& s : a.got) {
    const double t = double(s.t_us) * 1e-6 - double(kStartUtcNs) * 1e-9;
    if (a.talker[s.stream] == "irr.SD") {
      if (t >= 20.0 && t < 20.52) {  // reçues dans la rafale, datées à leur réception (source irrégulière)
        ++irrBurst;
        irrDoubtful += s.state == bathycore::model::SoundingState::Doubtful;
      }
      continue;
    }
    ++reg;
    const int k = static_cast<int>(std::lround((double(s.z) - 10.5) / 0.01));
    const double tTrue = 1.02 + 0.2 * k;
    const double dm = std::fabs(s.lat - latAt(tTrue)) * 111195.0;  // m
    if (tTrue >= 19.8 && tTrue < 20.8) {
      ++around;
      worstT = std::max(worstT, std::fabs(t - tTrue));
      worstM = std::max(worstM, dm);
    }
  }
  std::printf("arrêt du serveur : %d messages retenus 0,5 s, %llu valeurs redatées ; %zu sondes autour de l'arrêt, "
              "écart au plus %.1f ms et %.3f m ; sondeur irrégulier : %zu sondes de la rafale, %zu douteuses\n",
              burst, static_cast<unsigned long long>(a.cnt.signalKRedated), around, worstT * 1e3, worstM, irrBurst,
              irrDoubtful);
  CHECK(reg > 150 && around >= 4 && worstT < 0.004 && worstM < 0.01);
  CHECK(irrBurst >= 1 && irrDoubtful >= 1);
  return 0;
}

const io::ConnectionStatus* Find(const std::vector<io::ConnectionStatus>& v, const std::string& name) {
  for (const auto& s : v)
    if (s.name == name) return &s;
  return nullptr;
}

template <class F>
bool WaitFor(F f, int ms) {
  for (int i = 0; i < ms / 10; ++i) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return f();
}

int TestConnection(const fs::path& dir) {
  // serveur Signal K joué par le serveur WebSocket de bathycore::net : hello à chaque ouverture
  std::mutex m;
  std::vector<bathycore::net::WsServer::ClientId> clients;
  std::vector<std::string> subs;
  bathycore::net::WsServer srv;  // après ce dont se servent ses fils (détruit avant)
  bathycore::net::WsServer::Options so;
  so.address = "127.0.0.1";
  so.port = 0;
  so.path = "/signalk/v1/stream";
  so.threads = 4;
  bathycore::net::WsServer::Handlers h;
  h.onOpen = [&](bathycore::net::WsServer::ClientId c, const bathycore::net::WsPeer&) {
    std::lock_guard<std::mutex> lk(m);
    clients.push_back(c);
    srv.sendText(c, kHello);
  };
  h.onMessage = [&](bathycore::net::WsServer::ClientId, bathycore::net::WsMessage&& msg) {
    std::lock_guard<std::mutex> lk(m);
    subs.push_back(msg.data);
  };
  std::string err;
  CHECK(srv.start(so, h, err));

  std::vector<io::ConnectionConfig> cfg(1);
  cfg[0].name = "sk";
  cfg[0].kind = io::ConnectionKind::SignalK;
  cfg[0].format = io::ConnectionFormat::SignalK;
  cfg[0].address = "127.0.0.1";
  cfg[0].port = srv.port();
  cfg[0].retryNs = 300000000;
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T12";
  io::Acquisition acq;
  const bool started = acq.start(ro, cfg);
  if (!started) std::printf("acquisition : %s\n", acq.error().c_str());
  CHECK(started);
  const std::string sid = acq.recorder().sessionId();
  const auto nClients = [&] {
    std::lock_guard<std::mutex> lk(m);
    return clients.size();
  };
  CHECK(WaitFor([&] { return nClients() == 1 && !subs.empty(); }, 5000));
  {
    std::lock_guard<std::mutex> lk(m);
    CHECK(subs[0] == decode::SignalKSubscription());
  }
  // deux connexions : 30 messages, fermeture par le serveur, reconnexion (nouveau hello), 30 messages
  std::string sent = kHello;
  uint64_t marks = 0;
  for (int round = 0; round < 2; ++round) {
    bathycore::net::WsServer::ClientId c;
    {
      std::lock_guard<std::mutex> lk(m);
      c = clients.back();
    }
    for (int k = 0; k < 30; ++k) {
      std::string d;
      if (k % 3 == 0) {
        char ts[40];
        std::snprintf(ts, sizeof ts, "\"2026-11-26T10:00:%02d.475Z\"", k / 3 + 30 * round);
        d = Delta("n2k.c0789100e82c18d6", "pgn:126992", "navigation.datetime", ts);
        ++marks;
      } else if (k % 3 == 1) {
        d = Delta("n2k.c078880010efade2", "pgn:128267", "environment.depth.belowTransducer", "16.87");
      } else {
        d = Delta("sonde0183.SD", "sentence:DPT", "environment.depth.belowTransducer", "16.9");
      }
      CHECK(srv.sendText(c, d));
      sent += d;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (round == 0) {
      srv.close(c, true);
      CHECK(WaitFor([&] { return nClients() == 2; }, 5000));
      sent += kHello;
    }
  }
  CHECK(WaitFor([&] { return Find(acq.status(), "sk")->sentences == 62; }, 5000));
  const io::ConnectionStatus st = *Find(acq.status(), "sk");
  CHECK(acq.stop());
  srv.stop();
  std::printf("connexion Signal K : %llu messages, %llu repères, %llu pertes, serveur « %s », %zu sources\n",
              static_cast<unsigned long long>(st.sentences), static_cast<unsigned long long>(st.gnssMarks),
              static_cast<unsigned long long>(st.losses), st.skServer.c_str(), st.skSources.size());
  CHECK(st.format == "signalk" && st.skServer == "signalk-server 2.38.0" && st.skUnreadable == 0);
  CHECK(st.gnssMarks == marks && st.losses >= 1 && st.skSources.size() == 3);
  CHECK(st.skSources.at("n2k.c0789100e82c18d6").paths.at("navigation.datetime") == marks &&
        st.skSources.at("n2k.c0789100e82c18d6").origin == "PGN 126992" &&
        st.skSources.at("sonde0183.SD").origin == "DPT" &&
        st.skSources.at("n2k.c078880010efade2").paths.at("environment.depth.belowTransducer") == 20);

  // brut relu : encodage du canal, messages reçus dans l'ordre, repères d'horloge
  io::RawSessionReader r;
  CHECK(r.open(io::RawSessionReader::FindFiles(dir.u8string(), sid)));
  std::string enc, got;
  for (const auto& c : r.file(0).channels())
    if (c.topic == "/raw/sk") enc = c.encoding;
  uint64_t clocks = 0;
  CHECK(r.forEach(
      [&](const io::RawMessage& msg) {
        if (msg.channel->topic == "/hb/clock") ++clocks;
        else if (msg.channel->topic == "/raw/sk") got += msg.text();
        return true;
      },
      io::RawOrder::File));
  std::printf("brut : encodage %s, %zu octets (%zu envoyés), %llu repères\n", enc.c_str(), got.size(), sent.size(),
              static_cast<unsigned long long>(clocks));
  CHECK(enc == "signalk-delta" && got == sent && clocks >= marks);

  // refus de la poignée de main (serveur qui n'offre pas le flux Signal K) : « accès refusé », détail clair
  bathycore::net::WsServer other;
  bathycore::net::WsServer::Options oo = so;
  oo.path = "/autre";
  oo.http = [](const bathycore::net::HttpRequest&, bathycore::net::HttpResponse& resp) { resp.status = 401; };
  CHECK(other.start(oo, bathycore::net::WsServer::Handlers(), err));
  cfg[0].port = other.port();
  io::Acquisition acq2;
  const fs::path dir2 = dir / "refus";
  fs::create_directories(dir2);
  ro.dir = dir2.u8string();
  CHECK(acq2.start(ro, cfg));
  CHECK(WaitFor([&] { return !Find(acq2.status(), "sk")->reason.empty(); }, 5000));
  const io::ConnectionStatus st2 = *Find(acq2.status(), "sk");
  CHECK(acq2.stop());
  other.stop();
  std::printf("refus : motif « %s », détail « %s »\n", st2.reason.c_str(), io::Render(st2.detail).c_str());
  CHECK(st2.reason == io::reason::kDenied && st2.detail.find("Allow Readonly Access") != std::string::npos &&
        !st2.open);
  // serveur arrêté (port fermé) : « connexion refusée », détail clair ; Windows met ≈ 2 s à refuser une connexion
  // locale, le délai de 3 s doit le laisser voir
  {
    auto t = io::MakeSignalK("127.0.0.1", cfg[0].port, 3000);
    std::string reason, detail;
    CHECK(!t->open(reason, detail));
    std::printf("serveur arrêté : motif « %s », détail « %s »\n", reason.c_str(), io::Render(detail).c_str());
    CHECK(reason == io::reason::kRefused && io::Render(detail) == io::reason::kNoListener);
  }
  std::printf("connexion Signal K : abonnement, brut octet pour octet, repères, sources vues, reconnexion, refus, serveur arrêté : "
              "OK\n");
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::temp_directory_path() / "openbathy_test_signalk";
  for (size_t i = 1; i + 1 < args.size(); i += 2)
    if (args[i] == "--dir") dir = fs::u8path(args[i + 1]);
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  int rc = TestDecode();
  if (!rc) rc = TestConfig();
  if (!rc) rc = TestRecipe();
  if (!rc) rc = TestStall();
  if (!rc) rc = TestConnection(dir);
  if (rc) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", dir.u8string().c_str());
    return rc;
  }
  fs::remove_all(dir, ec);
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
