// OpenBathy - HydroBridge : recette « direct » sur une capture HydroSim, comparée au calcul indépendant (T08, T09)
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

// test_recipe_capture --capture <hydrosim_nmea0183_t08*.tsv> --expected <hydrosim_c2_attendu_t08*.tsv>
//                     --nav <cap>,<assiette>,<pilonnement> [--gateway yd|ascii|ngt1]
// Corrections navire (consigne T08) sur une capture HydroSim (données SIMULÉES, jamais DATAtest) : les phrases
// passent dans la recette « direct » à leur temps simulé (heure monotone = temps de la capture, sonde relevée
// après chaque phrase : résultat indépendant du rythme de la machine). Réglages : fragment de hydrobridge.json écrit
// par tools/c2_expected.py dans l'entête du fichier attendu (« # reglages »), lu par ConfigFromJson puis
// RecipeFromConfig comme dans le service et le rejeu. Sondes comparées à celles du calcul indépendant : même
// nombre, même temps, z à 0,1 mm, position à 1e-8 ° (≈ 1 mm), même état, même fix ; sources de cap, d'assiette et
// de pilonnement retenues (--nav, « - » : aucune) ; tout le cap trouvé (aucun décalage horizontal non appliqué).
// Recette 0.3 (consigne T09) : capture NMEA 2000 (hydrosim_n2k_t09.tsv) ; --gateway choisit la sortie de HydroSim
// (passerelle) lue par la connexion NMEA 2000 du réglage (format réglé en conséquence), découpée par N2kFramer comme
// par une connexion ; les deux autres passerelles sont ignorées. Fichier attendu à 7 colonnes (sondeur : adresse ou
// émetteur) : sondes comparées par sondeur, dans l'ordre du temps. Mêmes sondes attendues par les trois passerelles.
// Recette 0.4 (consigne T10) : --horloge pc (heure du PC : latences nulles ⇒ sondes de la recette 0.3, fichiers
// attendus de T08 et T09) ou gnss (défaut : modèle d'horloge) ; horloge du PC décalée (--pc-decalage <s>) et dérivant
// (--pc-derive <ppm entiers>) : heure monotone = temps simulé + (temps simulé / 10⁶) × dérive, heure du PC = début +
// décalage + heure monotone. Temps attendus au µs (colonne 1 en secondes, jusqu'à 6 décimales). --compteurs
// <fichier> : écrit les compteurs de la recette et l'horloge (comparés par tools/t10_expected.py --compteurs).
// Recette 0.5 (consigne T10b, A-VALIDER Q38) : capture T10b (assiette à 1 Hz, DST810 à 0,05 s en NMEA 2000 et 0,2 s
// en NMEA 0183) ; --compteurs écrit aussi l'écart mesuré entre les deux chemins (comparé au calcul indépendant).
// Recette 0.6 (consigne T11, A-VALIDER Q39) : capture T11 (second récepteur NMEA 0183, défauts GNSS) ; 8e colonne
// facultative du fichier attendu : estime (0 non, 1 du récepteur, 2 de HydroBridge), comparée au drapeau estime ;
// --compteurs écrit aussi les compteurs GNSS et les changements de récepteur (tools/t11_expected.py --compteurs).
// Recette 0.10 (consigne T12, A-VALIDER Q42), 0.11 (arrêts du serveur redatés, Q44 a) : capture d'un vrai serveur Signal K (hydrosim_signalk_t12.tsv) ; seules
// les lignes « sk » (messages reçus du serveur, temps au µs) sont lues, par la connexion Signal K du réglage ; les
// écritures de HydroSim vers le serveur sont ignorées. Sondeurs : « <$source> » (tools/t12_expected.py).

#include "app/Config.h"
#include "io/N2kFramer.h"
#include "process/DirectRecipe.h"

#include "bathycore/model/Hbj.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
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
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartUtcNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (début des captures)

struct Line {
  int64_t mono = 0;  // ns
  std::string output;
  std::string bytes;
};

struct Expected {
  int64_t us = 0;  // temps (µs depuis le début de la capture)
  double z = 0, lat = 0, lon = 0;
  int q = 0, fix = 0;
  std::string sounder;  // 7e colonne (T09) ; vide sinon
  int dr = -1;          // colonne « estime » (T11) : 0, 1 (récepteur), 2 (HydroBridge) ; -1 absente
  bool hasThu = false;  // colonne « thu_m » (recette 0.7) ; « - » : inconnue (NaN)
  double thu = 0;
  bool hasTvu = false;  // colonne « tvu_m » (recette 0.9) ; « - » : inconnue (NaN)
  double tvu = 0;
};

std::vector<std::string> Split(const std::string& row) {
  std::vector<std::string> c;
  size_t p = 0;
  for (;;) {
    const size_t q = row.find('\t', p);
    c.push_back(row.substr(p, q == std::string::npos ? std::string::npos : q - p));
    if (q == std::string::npos) return c;
    p = q + 1;
  }
}

int64_t Us(const std::string& s) { return std::llround(std::strtod(s.c_str(), nullptr) * 1000000.0); }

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
    const auto c = Split(row);
    if (c.size() < 5) return false;
    Line l;
    l.mono = Us(c[0]) * 1000LL;  // temps au µs (lignes sk), au ms sinon
    l.output = c[1];
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

bool LoadExpected(const std::string& path, std::string& settings, std::vector<Expected>& out, uint64_t& noHeading) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::string row;
  const std::string key = "# reglages\t", keyHeading = "# sans_cap\t";
  noHeading = 0;
  int thuCol = -1, tvuCol = -1, drCol = -1;  // colonnes « thu_m », « tvu_m », « estime » (ligne « # t_s… »)
  while (std::getline(f, row)) {
    if (row.compare(0, 3, "# t") == 0) {
      const auto names = Split(row.substr(2));
      for (size_t i = 0; i < names.size(); ++i)
        if (names[i] == "thu_m") thuCol = static_cast<int>(i);
        else if (names[i] == "tvu_m") tvuCol = static_cast<int>(i);
        else if (names[i] == "estime") drCol = static_cast<int>(i);
    }
    if (row.compare(0, key.size(), key) == 0) settings = row.substr(key.size());
    // sondes sans cap attendues (T10 : la première DPT, mesurée avant le premier cap)
    if (row.compare(0, keyHeading.size(), keyHeading) == 0)
      noHeading = std::strtoull(row.substr(keyHeading.size()).c_str(), nullptr, 10);
    if (row.empty() || row[0] == '#') continue;
    const auto c = Split(row);
    if (c.size() < 6) return false;
    Expected e;
    e.us = Us(c[0]);
    e.z = std::strtod(c[1].c_str(), nullptr);
    e.lat = std::strtod(c[2].c_str(), nullptr);
    e.lon = std::strtod(c[3].c_str(), nullptr);
    e.q = std::atoi(c[4].c_str());
    e.fix = std::atoi(c[5].c_str());
    if (c.size() >= 7) e.sounder = c[6];
    if (drCol >= 0 && static_cast<size_t>(drCol) < c.size()) e.dr = std::atoi(c[static_cast<size_t>(drCol)].c_str());
    if (thuCol >= 0 && static_cast<size_t>(thuCol) < c.size()) {
      e.hasThu = true;
      const std::string& u = c[static_cast<size_t>(thuCol)];
      e.thu = u == "-" ? std::nan("") : std::strtod(u.c_str(), nullptr);
    }
    if (tvuCol >= 0 && static_cast<size_t>(tvuCol) < c.size()) {
      e.hasTvu = true;
      const std::string& u = c[static_cast<size_t>(tvuCol)];
      e.tvu = u == "-" ? std::nan("") : std::strtod(u.c_str(), nullptr);
    }
    out.push_back(e);
  }
  return !settings.empty() && !out.empty();
}

std::string NavText(const process::RecipeNavSource& s) { return s.known ? s.sentence : std::string("-"); }

int Run(const std::vector<std::string>& args) {
  std::string capturePath, expectedPath, navWanted, gateway, clockMode = "gnss", countersPath;
  double pcOffsetS = 0;
  int64_t pcDriftPpm = 0;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--capture") capturePath = args[i + 1];
    else if (args[i] == "--expected") expectedPath = args[i + 1];
    else if (args[i] == "--nav") navWanted = args[i + 1];
    else if (args[i] == "--gateway") gateway = args[i + 1];
    else if (args[i] == "--horloge") clockMode = args[i + 1];
    else if (args[i] == "--pc-decalage") pcOffsetS = std::strtod(args[i + 1].c_str(), nullptr);
    else if (args[i] == "--pc-derive") pcDriftPpm = std::strtoll(args[i + 1].c_str(), nullptr, 10);
    else if (args[i] == "--compteurs") countersPath = args[i + 1];
  }
  if (capturePath.empty() || expectedPath.empty() || navWanted.empty()) {
    std::printf("usage : test_recipe_capture --capture <capture.tsv> --expected <attendu.tsv> --nav <c>,<a>,<p>\n");
    return 2;
  }
  std::vector<Line> lines;
  std::vector<Expected> expected;
  std::string settings;
  CHECK(LoadCapture(capturePath, lines));
  uint64_t noHeadingWanted = 0;
  CHECK(LoadExpected(expectedPath, settings, expected, noHeadingWanted));

  // réglages : fragment de hydrobridge.json, lu comme par le service
  Json j;
  std::string err;
  CHECK(Json::Parse(settings, j, err));
  app::AppConfig cfg;
  std::vector<std::string> errs;
  const bool read = app::ConfigFromJson(j, app::DefaultConfig("essai", "fr"), cfg, errs);
  for (const auto& e : errs) std::printf("réglages : %s\n", e.c_str());
  CHECK(read);
  process::RecipeOptions opts = app::RecipeFromConfig(cfg);
  CHECK(!opts.offset.empty());
  CHECK(clockMode == "gnss" || clockMode == "pc");
  opts.gnssClock = clockMode == "gnss";
  const int64_t pcOffsetNs = std::llround(pcOffsetS * 1e9);
  // heure monotone de la machine (même formule entière que tools/t10_expected.py)
  const auto mono = [pcDriftPpm](int64_t simNs) { return simNs + simNs / 1000000 * pcDriftPpm; };
  // passerelle lue par la connexion NMEA 2000 du réglage
  const std::map<std::string, io::ConnectionFormat> gateways = {
      {"yd", io::ConnectionFormat::YdRaw}, {"ascii", io::ConnectionFormat::ActisenseAscii},
      {"ngt1", io::ConnectionFormat::Ngt1}};
  std::vector<process::RecipeSource> sources;
  std::map<std::string, int> index;
  int n2kSource = -1;
  bool signalK = false;  // T12 : seule la connexion Signal K lit la capture
  for (auto c : cfg.connections) {
    signalK = signalK || c.format == io::ConnectionFormat::SignalK;
    if (io::IsN2k(c.format)) {
      CHECK(gateways.count(gateway));
      c.format = gateways.at(gateway);
      n2kSource = static_cast<int>(sources.size());
    }
    index[io::IsN2k(c.format) ? gateway : c.name] = static_cast<int>(sources.size());
    sources.push_back({c.name, "UDP:127.0.0.1:" + std::to_string(c.port), io::FormatEncoding(c.format)});
  }
  CHECK(gateway.empty() || n2kSource >= 0);
  io::N2kFramer framer(gateway == "ngt1");

  process::DirectRecipe r(opts, sources, [pcOffsetNs](int64_t m) { return kStartUtcNs + pcOffsetNs + m; });
  std::vector<Sounding> got;
  int64_t last = 0;
  for (const Line& l : lines) {
    if (gateways.count(l.output) && l.output != gateway) continue;  // autre passerelle
    auto it = index.find(l.output);
    if (signalK && it == index.end()) continue;  // écriture de HydroSim vers le serveur Signal K
    CHECK(it != index.end());
    const int64_t m = mono(l.mono);
    if (it->second == n2kSource) {
      framer.push(l.bytes.data(), l.bytes.size(),
                  [&](const char* d, size_t n) { r.onSentence(n2kSource, m, std::string_view(d, n)); });
      framer.flush([](const char*, size_t) {});
    } else {
      r.onSentence(it->second, m, l.bytes);
    }
    r.poll(m, got);
    last = m;
  }
  if (n2kSource >= 0) CHECK(framer.cutMessages() == 0 && framer.discardedBytes() == 0);
  r.poll(last + 3600LL * 1000000000LL, got);

  const process::RecipeCounters n = r.counters();
  const process::RecipeNav nav = r.nav();
  const std::string navGot = NavText(nav.heading) + "," + NavText(nav.attitude) + "," + NavText(nav.heave);
  std::printf("%zu sondes (%zu attendues) ; sources %s (attendues %s) ; sans cap %llu, sans assiette %llu, "
              "sans pilonnement %llu, sans position %llu\n",
              got.size(), expected.size(), navGot.c_str(), navWanted.c_str(),
              static_cast<unsigned long long>(n.noHeading), static_cast<unsigned long long>(n.noAttitude),
              static_cast<unsigned long long>(n.noHeave), static_cast<unsigned long long>(n.noPosition));
  CHECK(navGot == navWanted);
  CHECK(n.noHeading == noHeadingWanted);
  CHECK(got.size() == expected.size());
  if (n2kSource >= 0 || signalK) {  // par sondeur (adresse, émetteur ou source), dans l'ordre du temps
    std::map<int, std::string> talker;
    for (const auto& st : r.streams()) talker[st.id] = st.talker;
    std::stable_sort(got.begin(), got.end(), [&](const Sounding& a, const Sounding& b) {
      return talker[a.stream] != talker[b.stream] ? talker[a.stream] < talker[b.stream] : a.t_us < b.t_us;
    });
    for (size_t i = 0; i < got.size(); ++i) CHECK(talker[got[i].stream] == expected[i].sounder);
  }
  if (signalK)
    std::printf("Signal K : %llu valeurs du cache du serveur écartées, %llu messages illisibles, %llu ignorées ; "
                "%llu arrêts du serveur, %llu valeurs redatées, %llu profondeurs douteuses\n",
                static_cast<unsigned long long>(n.signalKCached), static_cast<unsigned long long>(n.signalKUnreadable),
                static_cast<unsigned long long>(n.ignored), static_cast<unsigned long long>(n.signalKStalls),
                static_cast<unsigned long long>(n.signalKRedated), static_cast<unsigned long long>(n.signalKDoubtful));
  if (n2kSource >= 0) {
    std::printf("NMEA 2000 (%s) : %llu messages, %llu fast-packets incomplets, %llu illisibles\n", gateway.c_str(),
                static_cast<unsigned long long>(n.n2kMessages), static_cast<unsigned long long>(n.n2kIncomplete),
                static_cast<unsigned long long>(n.n2kUnreadable));
    CHECK(n.n2kMessages > 5000 && n.n2kIncomplete == 0 && n.n2kUnreadable == 0);
  }
  int bad = 0;
  size_t thuKnown = 0, thuWanted = 0;  // thu connues (C++), colonne thu_m présente (attendu)
  size_t tvuKnown = 0, tvuWanted = 0;  // idem tvu (recette 0.9)
  for (size_t i = 0; i < got.size(); ++i) {
    const Sounding& s = got[i];
    const Expected& e = expected[i];
    thuKnown += !std::isnan(s.thu);
    thuWanted += e.hasThu;
    tvuKnown += !std::isnan(s.tvu);
    tvuWanted += e.hasTvu;
    const bool tvuSame = std::isnan(e.tvu) ? std::isnan(s.tvu)
                                           : !std::isnan(s.tvu) && std::fabs(double(s.tvu) - e.tvu) < 2e-4;
    const bool thuSame = std::isnan(e.thu) ? std::isnan(s.thu)
                                           : !std::isnan(s.thu) && std::fabs(double(s.thu) - e.thu) < 2e-4;
    const bool same = s.t_us == kStartUtcNs / 1000 + e.us && std::fabs(double(s.z) - e.z) < 1e-4 &&
                      std::fabs(s.lat - e.lat) < 1e-8 && std::fabs(s.lon - e.lon) < 1e-8 &&
                      static_cast<int>(s.state) == e.q && static_cast<int>(s.fix) == e.fix && s.simulated &&
                      (e.dr < 0 || s.deadReckoning == (e.dr != 0)) &&
                      (!e.hasThu || thuSame) && (!e.hasTvu || tvuSame);
    if (!same && bad++ < 20)
      std::printf("sonde %zu : t %lld / %lld µs  z %.4f / %.4f  lat %.9f / %.9f  lon %.9f / %.9f  état %d / %d  "
                  "fix %d / %d  estime %d / %d  thu %.4f / %.4f  tvu %.4f / %.4f  simulée %d\n",
                  i, static_cast<long long>(s.t_us), static_cast<long long>(kStartUtcNs / 1000 + e.us),
                  double(s.z), e.z, s.lat, e.lat, s.lon, e.lon, static_cast<int>(s.state), e.q,
                  static_cast<int>(s.fix), e.fix, s.deadReckoning ? 1 : 0, e.dr, double(s.thu), e.thu,
                  double(s.tvu), e.tvu, s.simulated ? 1 : 0);
  }
  CHECK(bad == 0);
  // recette 0.7 : thu comparée à chaque sonde (colonne thu_m de tous les fichiers attendus)
  std::printf("thu : %zu sondes de thu connue sur %zu, comparées à %zu valeurs attendues\n", thuKnown, got.size(),
              thuWanted);
  CHECK(thuWanted == got.size() && thuKnown > got.size() / 2);
  // recette 0.9 : tvu comparée à chaque sonde (colonne tvu_m de tous les fichiers attendus)
  std::printf("tvu : %zu sondes de tvu connue sur %zu, comparées à %zu valeurs attendues\n", tvuKnown, got.size(),
              tvuWanted);
  CHECK(tvuWanted == got.size() && tvuKnown == got.size());
  const process::RecipeClock ck = r.clock();
  std::printf("horloge : %s, source %d/%s (%s), PC - GNSS %+.6f s, %llu repères, %llu écartés, %zu sauts ; "
              "sondes à l'heure du PC %llu, mesures datées par leur réception %llu, écartées (instant qui recule) "
              "%llu\n",
              ck.gnss ? "GNSS" : "PC", ck.source, ck.device.c_str(), ck.sentence.c_str(),
              double(ck.pcMinusGnssNs) * 1e-9, static_cast<unsigned long long>(ck.marks),
              static_cast<unsigned long long>(ck.rejected), ck.jumps.size(),
              static_cast<unsigned long long>(n.systemTime), static_cast<unsigned long long>(n.clockFallback),
              static_cast<unsigned long long>(n.timeBackwards));
  for (const auto& j : ck.jumps)
    std::printf("  saut %+.6f s à %.6f s (heure GNSS depuis le début)%s\n", double(j.stepNs) * 1e-9,
                double(j.utcNs - kStartUtcNs) * 1e-9, j.sourceChanged ? ", source changée" : "");
  for (const auto& po : r.pathOffsets())
    std::printf("écart entre chemins : %s en avance de %.6f s sur %s (%d points, écart résiduel %.3f m, fond %.3f m)\n",
                po.ahead.c_str(), double(po.offsetNs) * 1e-9, po.behind.c_str(), po.points, po.residualM,
                po.signalM);
  if (!countersPath.empty()) {  // comparé par tools/t10_expected.py --compteurs
    std::ofstream f;
    bathycore::util::OpenOut(f, countersPath, std::ios::out | std::ios::binary | std::ios::trunc);
    CHECK(f.good());
    f << "gnss\t" << (ck.gnss ? 1 : 0) << "\nmarks\t" << ck.marks << "\nrejected\t" << ck.rejected
      << "\npc_minus_gnss_ns\t" << ck.pcMinusGnssNs << "\nsystem_time\t" << n.systemTime << "\nclock_fallback\t"
      << n.clockFallback << "\ntime_backwards\t" << n.timeBackwards << "\njumps\t" << ck.jumps.size() << "\n";
    for (const auto& j : ck.jumps) f << "jump\t" << j.utcNs - kStartUtcNs << "\t" << j.stepNs << "\n";
    f << "gnss_jumps\t" << n.gnssJumps << "\ngnss_new_tracks\t" << n.gnssNewTracks << "\ngnss_frozen\t"
      << n.gnssFrozen << "\ngnss_switches\t" << n.gnssSwitches << "\nhb_dr\t" << n.hbDeadReckoning
      << "\nweak_geometry\t" << n.weakGeometry << "\n";
    if (signalK)  // recette 0.11 (A-VALIDER Q44 a)
      f << "sk_stalls\t" << n.signalKStalls << "\nsk_redated\t" << n.signalKRedated << "\nsk_doubtful\t"
        << n.signalKDoubtful << "\n";
    for (const auto& sw : r.gnssSwitches())
      f << "switch\t" << sw.utcNs - kStartUtcNs << "\t" << sw.from << "\t" << sw.to << "\n";
    // résumé GNSS (recette 0.7 : info, rejeu) : durée par code fix (s), périodes d'estime (1 : HydroBridge)
    const process::RecipeGnssSummary gsum = r.gnssSummary();
    char line[256];
    for (const auto& kv : gsum.fixSeconds) {
      std::snprintf(line, sizeof line, "fix_s\t%d\t%.6f\n", kv.first, kv.second);
      f << line;
    }
    for (const auto& d : gsum.drPeriods)
      f << "dr\t" << (d.hb ? 1 : 0) << "\t" << d.receiver << "\t" << d.startUtcNs - kStartUtcNs << "\t"
        << d.endUtcNs - kStartUtcNs << "\n";
    for (const auto& po : r.pathOffsets())
      f << "path_offset\t" << po.ahead << "\t" << po.behind << "\t" << po.offsetNs << "\t" << po.points << "\t"
        << po.atUtcNs - kStartUtcNs << "\n";
    CHECK(f.good());
  }
  std::printf("GNSS : positions écartées (saut) %llu, nouvelles traces %llu, figées %llu, changements de récepteur "
              "%llu, sondes à l'estime de HydroBridge %llu, géométrie faible %llu\n",
              static_cast<unsigned long long>(n.gnssJumps), static_cast<unsigned long long>(n.gnssNewTracks),
              static_cast<unsigned long long>(n.gnssFrozen), static_cast<unsigned long long>(n.gnssSwitches),
              static_cast<unsigned long long>(n.hbDeadReckoning), static_cast<unsigned long long>(n.weakGeometry));
  std::printf("recette sur la capture : sondes identiques au calcul indépendant\n");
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
