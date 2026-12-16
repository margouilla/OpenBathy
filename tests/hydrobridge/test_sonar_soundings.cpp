// OpenBathy - essais de HydroBridge : sondes d'un journal d'écran avec les attributs de fond (T14f)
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

// test_sonar_soundings --dir <d> --capture <hydrosim_n2k_t14f.tsv> --fond <hydrosim_fond_t14f.tsv>
//                      --log <simule_hds_t14f.sl2> [--fixture <dossier>]
// Données SIMULÉES (HydroSim 0.9.4, set tests/hydrobridge/data/set_t14f.json, copie réduite de essai_fond_sl.json ;
// jamais DATAtest) : une même exécution donne la dorsale NMEA 2000 (HS75 ; profondeur du HDS), le journal .sl2 de
// l'écran (voies primaire 200 kHz et DownScan 455 kHz) et la vérité de la nature du fond sous chaque ping (vase à
// l'ouest, roche à l'est ; dureté vraie `hardness`).
// 1. Brut fabriqué à partir de la capture (comme test_sonar_mosaic), registre : sondeur n2k/2 (immersion, bras de
//    levier du transducteur de l'écran).
// 2. Commande : hydrobridge sonar --sondes : recette 0.4 (objet « soundings »), journal .sondes.hbj relu (entête,
//    flux, masque, ordre) ; refus sans --remplacer ; --remplacer : nouveaux identifiants de flux ; options refusées.
// 3. Sondes comparées à la vérité, ping par ping (voie, heure) : heure, position de l'empreinte, profondeur sous la
//    surface ; attributs comparés à la dureté vraie : corrélation (bi, e1 de la voie primaire ; bi DownScan),
//    séparation des deux classes ; e2 seulement où le double écho est dans l'échelle.
// 4. Service : catalogue du dossier `sonar` (jeu de sondes, flux décrits) ; `hydrobridge rejeu --servir` : le client
//    du direct de libs/c2 reçoit les flux du journal dans status.streams (voie, fréquence) et toutes leurs sondes,
//    attributs compris (arrondis du contrat C2), une fois la session rejouée.
// 5. Export CSV du journal (hydrobridge export) copié avec lui dans --fixture : relu par tools/check_csv.py et
//    tools/hbj.py (calcul indépendant, essais hydrobridge_sondes_csv et hydrobridge_sondes_hbj).
// Les fichiers sont effacés à la fin (gardés en cas d'échec).

#include "app/Lang.h"
#include "cli/Cli.h"
#include "cli/RawSession.h"
#include "cli/Sonar.h"
#include "decode/Nmea2000.h"
#include "io/N2kFramer.h"
#include "io/RawRecorder.h"
#include "service/Service.h"

#include "bathycore/c2/Client.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static bool gSoftFail = false;
// critère vérifié sans arrêter l'essai (le tableau des écarts est écrit en entier)
#define SOFT(c)                                                   \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      gSoftFail = true;                                           \
    }                                                             \
  } while (0)

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c);    \
      std::fflush(stdout);                                        \
      return 1;                                                   \
    }                                                             \
  } while (0)

namespace fs = std::filesystem;
namespace c2 = bathycore::c2;
using bathycore::util::Json;
using namespace hb;

namespace {

constexpr int64_t kStartNs = 1795687200LL * 1000000000LL;  // 2026-11-26T10:00:00Z (t_sim = 0)
constexpr int64_t kBaseMono = 1000000000000LL;
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kDegM = 111194.92664;  // comme libs/sonar (sphère de rayon moyen)

// ---------------------------------------------------------------- capture (comme test_sonar_cmd)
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
    c.push_back(row.substr(p));
    Line l;
    l.t = std::strtod(c[0].c_str(), nullptr);
    l.output = c[1];
    if (!Unescape(c[4], l.bytes)) return false;
    lines.push_back(l);
  }
  return !lines.empty();
}

// Tableau TSV à entête « # col1<TAB>col2… » (dernière ligne « # » avant les données)
using Row = std::map<std::string, std::string>;
bool LoadTable(const std::string& path, std::vector<Row>& rows, std::map<std::string, double>* tags = nullptr) {
  std::ifstream f;
  bathycore::util::OpenIn(f, path, std::ios::in | std::ios::binary);
  if (!f) return false;
  std::vector<std::string> head;
  std::string row;
  auto split = [](const std::string& s) {
    std::vector<std::string> v;
    size_t p = 0;
    while (true) {
      const size_t q = s.find('\t', p);
      v.push_back(s.substr(p, q == std::string::npos ? std::string::npos : q - p));
      if (q == std::string::npos) break;
      p = q + 1;
    }
    return v;
  };
  while (std::getline(f, row)) {
    if (!row.empty() && row.back() == '\r') row.pop_back();
    if (row.empty()) continue;
    if (row[0] == '#') {
      if (tags && row.compare(0, 15, "# premier_ping\t") == 0) {
        const auto v = split(row.substr(2));
        if (v.size() == 3) (*tags)[v[1]] = std::strtod(v[2].c_str(), nullptr);
      } else if (row.size() > 2 && row.find('\t') != std::string::npos) {
        head = split(row.substr(2));
      }
      continue;
    }
    const auto v = split(row);
    if (v.size() != head.size()) return false;
    Row r;
    for (size_t k = 0; k < v.size(); ++k) r[head[k]] = v[k];
    rows.push_back(r);
  }
  return !rows.empty();
}
double Num(const Row& r, const char* k) {
  auto it = r.find(k);
  return it == r.end() ? NAN : std::strtod(it->second.c_str(), nullptr);
}

// ---------------------------------------------------------------- brut fabriqué (comme test_sonar_cmd)
// sondeur n2k/2 : profondeur du HDS sur la dorsale (même transducteur que le journal) ; immersion et bras de levier
// du set (transducteur (−3 ; −0,4 ; 0,9) − antenne du HS75 (0,5 ; 0 ; −2,8) ; flottaison 0,4 m)
const char* const kRegistry =
    R"({"format":"hydrobridge-config/1","connections":[{"name":"n2k","port":1457,"format":"yd_raw","latency_s":0.02}],)"
    R"("sounders":[{"key":"n2k/2","transducer_depth_m":0.5,"offset_m":[-3.5,-0.4,3.7],"latency_s":0.05}]})";

int MakeRaw(const fs::path& dir, const std::vector<Line>& capture, std::vector<std::string>& files) {
  fs::create_directories(dir);
  std::atomic<int64_t> clock{kBaseMono - 1000000000LL};
  io::RawSessionOptions ro;
  ro.dir = dir.u8string();
  ro.hbVersion = "0.0.0-essai";
  ro.simulated = true;
  ro.hydrosimSession = "T14F";
  ro.registryJson = kRegistry;
  ro.monoClockForTests = [&clock] { return clock.load(); };
  ro.systemOffsetNsForTests = kStartNs + 1700000000LL - kBaseMono;  // heure du PC : +1,7 s
  io::RawRecorder rec;
  CHECK(rec.open(ro));
  io::RawConnection rc;
  rc.name = "n2k";
  rc.encoding = "n2k-ydraw";
  rc.transport = "UDP:0.0.0.0:1457";
  rc.simulated = true;
  const int conn = rec.addConnection(rc);
  CHECK(conn >= 0);
  io::N2kFramer framer(false);
  decode::N2kStream stream(decode::N2kFormat::YdRaw);
  bool ok = true;
  size_t marks = 0;
  const io::N2kFramer::Sink sink = [&](const char* d, size_t n) {
    int64_t mono = 0;
    ok = rec.write(conn, d, n, &mono) && ok;
    std::vector<decode::N2kMessage> msgs;
    stream.push(std::string_view(d, n), msgs);
    for (const auto& m : msgs) {
      int64_t utc = 0;
      if (decode::N2kGnssTime(m, utc)) {
        ok = rec.gnssClock(conn, mono, utc, "PGN" + std::to_string(m.pgn), m.source) && ok;
        ++marks;
      }
    }
  };
  for (const Line& l : capture) {
    if (l.output != "ydwg_udp") continue;
    clock = kBaseMono + static_cast<int64_t>(std::llround(l.t * 1e9));
    framer.push(l.bytes.data(), l.bytes.size(), sink);
    framer.flush(sink);
  }
  CHECK(ok && marks > 150);
  clock = clock.load() + 1000000000LL;
  std::vector<io::RawFileInfo> fi;
  CHECK(rec.close(&fi));
  files.clear();
  for (const auto& f : fi) files.push_back(f.path);
  std::printf("Brut fabriqué : %zu fichier(s), %zu repères GNSS\n", files.size(), marks);
  return 0;
}

struct CliRun {
  int code = -1;
  std::string out, err;
};

CliRun Cli(const std::vector<std::string>& extra) {
  CliRun r;
  std::vector<std::string> args = {"hydrobridge", "sonar", "--langue", "fr"};
  args.insert(args.end(), extra.begin(), extra.end());
  cli::CliContext c;
  c.out = [&](const std::string& l) {
    r.out += l + "\n";
    std::printf("  | %s\n", l.c_str());
  };
  c.err = [&](const std::string& l) {
    r.err += l + "\n";
    std::printf("  ! %s\n", l.c_str());
  };
  c.hbVersion = "0.0.0-essai";
  r.code = cli::RunCli(args, c);
  return r;
}

bool LoadJson(const std::string& path, Json& j) {
  std::string text, err;
  return bathycore::util::ReadWholeFile(path, text) && Json::Parse(text, j, err);
}

std::string Sha(const std::string& p) { return bathycore::util::Sha256::OfFile(p); }

// Coordonnées locales (m) d'un point par rapport à une origine
void Local(double lat0, double lon0, double lat, double lon, double& e, double& n) {
  e = (lon - lon0) * kDegM * std::cos(lat0 * kDeg);
  n = (lat - lat0) * kDegM;
}

// ---------------------------------------------------------------- mesures
double Pearson(const std::vector<double>& x, const std::vector<double>& y) {
  const size_t n = x.size();
  if (n < 3) return NAN;
  double mx = 0, my = 0;
  for (size_t i = 0; i < n; ++i) mx += x[i], my += y[i];
  mx /= double(n);
  my /= double(n);
  double sxy = 0, sxx = 0, syy = 0;
  for (size_t i = 0; i < n; ++i) {
    sxy += (x[i] - mx) * (y[i] - my);
    sxx += (x[i] - mx) * (x[i] - mx);
    syy += (y[i] - my) * (y[i] - my);
  }
  return sxy / std::sqrt(sxx * syy);
}
struct Stat {
  double mean = 0, sd = 0;
  size_t n = 0;
};
Stat StatOf(const std::vector<double>& v) {
  Stat s;
  s.n = v.size();
  if (v.empty()) return s;
  for (double x : v) s.mean += x;
  s.mean /= double(v.size());
  for (double x : v) s.sd += (x - s.mean) * (x - s.mean);
  s.sd = std::sqrt(s.sd / double(std::max<size_t>(1, v.size() - 1)));
  return s;
}
double Quantile(std::vector<double> v, double q) {
  if (v.empty()) return NAN;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, size_t(q * double(v.size() - 1) + 0.5))];
}

// Attribut comparé à la dureté vraie : corrélation de Pearson (attribut en dB : bi tel quel, e1 et e2 en 10·log10),
// moyennes par classe, séparation (écart des moyennes / écart-type moyen), pings mal classés au seuil médian
struct AttrScore {
  double r = NAN, sep = NAN;
  Stat mud, rock;
  size_t wrong = 0, n = 0;
};
AttrScore Score(const std::vector<double>& v, const std::vector<double>& hard, const std::vector<std::string>& cls) {
  AttrScore s;
  s.n = v.size();
  s.r = Pearson(v, hard);
  std::vector<double> a, b;
  for (size_t i = 0; i < v.size(); ++i) (cls[i] == "rock" ? b : a).push_back(v[i]);
  s.mud = StatOf(a);
  s.rock = StatOf(b);
  if (a.size() > 2 && b.size() > 2) {
    s.sep = (s.rock.mean - s.mud.mean) / std::sqrt(0.5 * (s.mud.sd * s.mud.sd + s.rock.sd * s.rock.sd));
    const double th = 0.5 * (s.mud.mean + s.rock.mean);
    for (double x : a) s.wrong += x > th;
    for (double x : b) s.wrong += x < th;
  }
  return s;
}
void PrintScore(const char* what, const AttrScore& s) {
  std::printf("  %-14s n=%4zu  r=%.3f  vase %+.2f ± %.2f dB (%zu)  roche %+.2f ± %.2f dB (%zu)  séparation %.1f  "
              "mal classés %zu\n",
              what, s.n, s.r, s.mud.mean, s.mud.sd, s.mud.n, s.rock.mean, s.rock.sd, s.rock.n, s.sep, s.wrong);
}

bool ReadAll(const std::string& path, bathycore::model::HbjHeader& h, std::vector<bathycore::model::Sounding>& s) {
  bathycore::model::HbjReader rd;
  std::string err;
  if (!rd.open(path, err)) {
    std::printf("  %s\n", err.c_str());
    return false;
  }
  h = rd.header();
  return rd.read(0, size_t(rd.count()), s, err) && s.size() == rd.count();
}

int Test(const fs::path& base, const std::string& capturePath, const std::string& truthPath,
         const std::string& logPath, const std::string& fixture) {
  std::vector<Line> capture;
  CHECK(LoadCapture(capturePath, capture));
  std::vector<Row> truth;
  CHECK(LoadTable(truthPath, truth) && truth.size() > 1000);

  // ---- brut
  const fs::path sess = base / "session";
  std::vector<std::string> raw;
  if (MakeRaw(sess, capture, raw)) return 1;
  std::map<std::string, std::string> rawSha;
  for (const auto& f : raw) rawSha[f] = Sha(f);
  const fs::path logs = base / "journaux";
  fs::create_directories(logs);
  const std::string log = (logs / "hds.sl2").u8string();
  fs::copy_file(fs::u8path(logPath), fs::u8path(log), fs::copy_options::overwrite_existing);
  const std::string logSha = Sha(log);
  const fs::path out = sess / "sonar";
  const std::string recipe = (out / "hds_SIMULATION.sonar.json").u8string();
  const std::string hbj = (out / "hds_SIMULATION.sondes.hbj").u8string();

  // ---- commande
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes"});
    CHECK(r.code == 0 && r.err.empty());
    CHECK(r.out.find("recalage : profondeur") != std::string::npos);
    CHECK(r.out.find("immersion du transducteur 0.50 m (sondeur n2k/2 du registre)") != std::string::npos);
    CHECK(r.out.find("sondeur n2k/2 du registre") != std::string::npos);
    CHECK(r.out.find("AVERTISSEMENT") == std::string::npos);
  }
  Json j;
  CHECK(LoadJson(recipe, j));
  CHECK(j["version"].str() == "0.4" && !j.has("mosaic") && j["soundings"].isObject());
  const Json& js = j["soundings"];
  CHECK(js["file"].str() == "hds_SIMULATION.sondes.hbj" && js["sha256"].str() == Sha(hbj));
  CHECK(js["navigation"].str() == "hydrobridge" && js["lever_arm_source"].str() == "registry");
  CHECK(js["lever_arm_sounder"].str() == "n2k/2" && std::fabs(js["immersion_m"].num() - 0.5) < 1e-9);
  CHECK(js["normalization"]["step"].str() == "depth_slope" && js["normalization"]["enabled"].boolean());
  CHECK(js["bottom"]["method"].str() == "step_half_height" && js["streams"].size() == 2);

  bathycore::model::HbjHeader h;
  std::vector<bathycore::model::Sounding> S;
  CHECK(ReadAll(hbj, h, S));
  namespace mk = bathycore::model::mask;
  CHECK(h.fieldMask == (mk::kBi | mk::kE1 | mk::kE2 | mk::kFkhz | mk::kChan) && h.recordSize == 52);
  CHECK(h.simulated && !h.zrefDatum);
  Json hj;
  std::string perr;
  CHECK(Json::Parse(h.json, hj, perr));
  std::printf("Entête du journal : %s\n", h.json.c_str());
  CHECK(hj["recipe"].str() == "sonar/0.4" && hj["log_sha256"].str() == logSha && hj["streams"].size() == 2);
  CHECK(hj["hydrosim_session"].str() == "T14F" && hj["created_us"].integer() == S.front().t_us);
  std::map<int, int> chanOf;  // flux → voie
  for (const auto& st : hj["streams"].items()) {
    const int id = int(st["id"].integer());
    CHECK(id >= 3000 && id <= 4095 && st["zref"].str() == "surface");
    chanOf[id] = int(st["chan"].integer());
    CHECK((chanOf[id] == 0 && st["f_khz"].integer() == 200) || (chanOf[id] == 2 && st["f_khz"].integer() == 455));
    CHECK(st["sensor"].str() == "hds.sl2/" + std::to_string(chanOf[id]));
  }
  CHECK(chanOf.size() == 2);
  {
    std::map<int, int64_t> last;
    for (const auto& x : S) {
      CHECK(chanOf.count(x.stream) && chanOf[x.stream] == x.chan && x.simulated);
      CHECK(!last.count(x.stream) || x.t_us >= last[x.stream]);  // ordre G5
      last[x.stream] = x.t_us;
    }
  }

  // ---- comparaison à la vérité, ping par ping
  std::map<int, std::vector<const Row*>> byChan;
  for (const auto& r : truth) byChan[int(Num(r, "channel_id"))].push_back(&r);
  for (auto& kv : byChan)
    std::sort(kv.second.begin(), kv.second.end(), [](const Row* a, const Row* b) { return Num(*a, "t_us") < Num(*b, "t_us"); });
  std::vector<double> dt, dh, dz;
  struct V {
    std::vector<double> v, hard;
    std::vector<std::string> cls;
    void add(double x, const Row& r) {
      v.push_back(x);
      hard.push_back(Num(r, "hardness"));
      cls.push_back(r.at("model_class"));
    }
  } bi0, e10, e20, bi2;
  size_t e2Truth = 0, e2Both = 0, e2Out = 0, matched = 0, attrs = 0;
  std::map<int, size_t> perChan;
  for (const auto& x : S) {
    ++perChan[x.chan];
    const auto& rows = byChan[x.chan];
    auto it = std::lower_bound(rows.begin(), rows.end(), double(x.t_us),
                               [](const Row* r, double t) { return Num(*r, "t_us") < t; });
    const Row* best = nullptr;
    for (auto k = it == rows.begin() ? it : it - 1; k != rows.end() && k <= it; ++k)
      if (!best || std::fabs(Num(**k, "t_us") - double(x.t_us)) < std::fabs(Num(*best, "t_us") - double(x.t_us)))
        best = *k;
    if (!best || std::fabs(Num(*best, "t_us") - double(x.t_us)) > 100000) continue;
    const Row& r = *best;
    ++matched;
    dt.push_back(std::fabs(Num(r, "t_us") - double(x.t_us)) * 1e-3);
    double e = 0, n = 0;
    Local(Num(r, "footprint_lat"), Num(r, "footprint_lon"), x.lat, x.lon, e, n);
    dh.push_back(std::hypot(e, n));
    dz.push_back(double(x.z) - Num(r, "seabed_below_surface_m"));
    if (!std::isfinite(x.bi)) continue;
    ++attrs;
    if (x.chan == 0) {
      bi0.add(x.bi, r);
      e10.add(10 * std::log10(x.e1), r);
      const bool in = r.at("echo2_in_range") == "1";
      e2Truth += in;
      if (std::isfinite(x.e2)) {
        e20.add(10 * std::log10(x.e2), r);
        e2Both += in;
        e2Out += !in;
      }
    } else {
      CHECK(!std::isfinite(x.e1) && !std::isfinite(x.e2));  // DownScan : bi seulement
      bi2.add(x.bi, r);
    }
  }
  std::vector<double> adz;
  for (double v : dz) adz.push_back(std::fabs(v));
  std::printf("Sondes : %zu (voie 0 : %zu, voie 2 : %zu), %zu rapprochées de la vérité, %zu avec attributs\n",
              S.size(), perChan[0], perChan[2], matched, attrs);
  std::printf("  heure          écart médian %.1f ms, max %.1f ms\n", Quantile(dt, 0.5), Quantile(dt, 1.0));
  std::printf("  position       écart à l'empreinte médian %.2f m, 95 %% %.2f m, max %.2f m\n", Quantile(dh, 0.5),
              Quantile(dh, 0.95), Quantile(dh, 1.0));
  std::printf("  profondeur     écart à la vérité (sous la surface) médian %+.3f m, |écart| 95 %% %.3f m\n",
              Quantile(dz, 0.5), Quantile(adz, 0.95));
  const AttrScore sb0 = Score(bi0.v, bi0.hard, bi0.cls), se1 = Score(e10.v, e10.hard, e10.cls);
  const AttrScore sb2 = Score(bi2.v, bi2.hard, bi2.cls), se2 = Score(e20.v, e20.hard, e20.cls);
  std::printf("Attributs comparés à la dureté vraie (vase 0,107 ; roche 0,929) :\n");
  PrintScore("bi primaire", sb0);
  PrintScore("e1 primaire", se1);
  PrintScore("bi DownScan", sb2);
  PrintScore("e2 primaire", se2);
  std::printf("  e2 : double écho dans l'échelle (vérité) %zu pings, e2 mesuré sur %zu d'entre eux, %zu ailleurs\n",
              e2Truth, e2Both, e2Out);
  SOFT(perChan[0] == 615 && perChan[2] == 615 && matched == S.size() && attrs == S.size());
  SOFT(Quantile(dt, 1.0) < 5.0);
  SOFT(Quantile(dh, 0.5) < 1.0 && Quantile(dh, 0.95) < 2.0);
  // profondeur : celle de l'écran est le premier retour du faisceau (20° pour la voie primaire, vérité
  // bottom_range_m), moins profond que la verticale de l'empreinte sur les pentes des hauts-fonds (≈ −0,2 m ici)
  SOFT(std::fabs(Quantile(dz, 0.5)) < 0.25 && Quantile(adz, 0.95) < 0.60);
  // critères T14f : corrélation avec la dureté vraie ≥ 0,85 (voie primaire), ≥ 0,65 (DownScan, 512 échantillons) ;
  // classes séparées de plus de 4 (primaire) et 2 (DownScan) écarts-types ; moins de 1 % et 15 % de pings mal
  // classés (un ping seul ; BathyView moyenne par maille)
  SOFT(sb0.r >= 0.85 && se1.r >= 0.85 && sb2.r >= 0.65);
  SOFT(sb0.sep > 4 && se1.sep > 4 && sb2.sep > 2);
  SOFT(sb0.wrong * 100 < sb0.n && se1.wrong * 100 < se1.n && sb2.wrong * 100 < 15 * sb2.n);
  // e2 : seulement là où le double écho est dans l'échelle (vase peu profonde), et sur la plupart de ces pings
  SOFT(e2Out == 0 && e2Truth > 20 && e2Both * 10 >= 7 * e2Truth && se2.rock.n == 0);
  if (gSoftFail) return 1;

  // ---- refus, remplacement
  CHECK(Cli({sess.u8string(), log, "--sondes"}).code == 1);  // existe déjà
  CHECK(Cli({sess.u8string(), log, "--sondes", "--pixel", "0.5"}).code == 2);
  CHECK(Cli({sess.u8string(), log, "--levier", "1;2"}).code == 2);  // --levier seul accepté (Q63 b), mal écrit refusé
  std::set<int> before;
  for (const auto& kv : chanOf) before.insert(kv.first);
  {
    const CliRun r = Cli({sess.u8string(), log, "--sondes", "--remplacer"});
    CHECK(r.code == 0 && r.err.empty());
    bathycore::model::HbjHeader h2;
    std::vector<bathycore::model::Sounding> S2;
    CHECK(ReadAll(hbj, h2, S2) && S2.size() == S.size());
    for (size_t i = 0; i < S.size(); ++i) {
      CHECK(!before.count(S2[i].stream));  // nouveaux flux : BathyView ne mêle pas deux versions
      CHECK(S2[i].t_us == S[i].t_us && S2[i].lat == S[i].lat && S2[i].z == S[i].z && S2[i].bi == S[i].bi);
    }
  }
  CHECK(fs::exists(fs::u8path(hbj + ".tmp")) == false);
  CHECK(Sha(log) == logSha);  // journal et brut inchangés
  for (const auto& kv : rawSha) CHECK(Sha(kv.first) == kv.second);

  // ---- service : catalogue, rejeu servi
  {
    cli::RawSessionInfo s;
    std::string err;
    std::vector<std::string> files;
    CHECK(cli::FindSessionFiles(sess.u8string(), files, err) && cli::OpenRawSession(files, s, err));
    service::MosaicCatalog cat;
    std::vector<std::string> notes;
    CHECK(cat.scan(out.u8string(), s.sessionId, s.simulated, &notes) && notes.empty());
    CHECK(cat.products().empty() && cat.soundingSets().size() == 1);
    CHECK(!cat.scan(out.u8string(), s.sessionId, s.simulated));  // rien de changé
    const auto set = cat.soundingSets()[0];
    CHECK(set->file == "hds_SIMULATION.sondes.hbj" && set->soundings == S.size() && set->streams.size() == 2);
    std::map<int, const service::SoundingSet::Stream*> setStream;
    for (const auto& st : set->streams) {
      CHECK(st.info.chan == 0 || st.info.chan == 2);
      CHECK(st.info.fkhz == (st.info.chan == 0 ? 200 : 455) && st.info.simulated && st.batches.size() == 1);
      setStream[st.info.id] = &st;
    }

    c2::Client cl;
    cli::CliContext cc;
    cc.servePort = 0;
    cc.onServing = [&](int port) {
      c2::ClientOptions o;
      o.host = "127.0.0.1";
      o.port = port;
      o.version = "essai";
      o.clientId = "cccccccc-0000-4000-8000-0000000014f0";
      o.retryMs = 200;
      o.subscribe = {"status", "soundings", "journal"};
      cl.start(o);
    };
    std::mutex om;
    std::string rout, rerr;
    cc.out = [&](const std::string& l) {
      std::lock_guard<std::mutex> lk(om);
      rout += l + "\n";
      std::printf("  | %s\n", l.c_str());
    };
    cc.err = [&](const std::string& l) {
      std::lock_guard<std::mutex> lk(om);
      rerr += l + "\n";
      std::printf("  ! %s\n", l.c_str());
    };
    cc.hbVersion = "0.0.0-essai";
    const int code =
        cli::RunCli({"hydrobridge", "rejeu", "--langue", "fr", sess.u8string(), "--servir", "--vitesse", "100"}, cc);
    CHECK(code == 0 && rerr.empty());
    CHECK(rout.find("sondes d'un journal d'écran servies après le rejeu : hds_SIMULATION.sondes.hbj, " +
                    std::to_string(S.size()) + " sondes") != std::string::npos);
    std::vector<c2::LiveSounding> got;
    const auto fromSet = [&] {
      got.clear();
      cl.copyReceived(0, got);
      size_t n = 0;
      for (const auto& x : got) n += setStream.count(x.stream);
      return n;
    };
    for (int i = 0; i < 500 && fromSet() < S.size(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const c2::ClientView v = cl.view();
    cl.stop();
    size_t inStatus = 0;
    for (const auto& st : v.status.streams)
      if (setStream.count(st.id)) {
        ++inStatus;
        CHECK(st.chan == setStream[st.id]->info.chan && st.fkhz == setStream[st.id]->info.fkhz && st.simulated);
        CHECK(st.sensor == setStream[st.id]->info.sensor);
      }
    CHECK(inStatus == 2 && v.lost == 0);
    // sondes reçues = sondes du journal (même ordre dans chaque flux), attributs aux arrondis du contrat C2
    bathycore::model::HbjHeader h3;
    std::vector<bathycore::model::Sounding> S3;
    CHECK(ReadAll(hbj, h3, S3));
    std::map<int, std::vector<const c2::LiveSounding*>> rx;
    for (const auto& x : got)
      if (setStream.count(x.stream)) rx[x.stream].push_back(&x);
    std::map<int, size_t> k;
    double dBi = 0, dE = 0;
    for (const auto& x : S3) {
      auto& v2 = rx[x.stream];
      const size_t i = k[x.stream]++;
      CHECK(i < v2.size());
      const c2::LiveSounding& y = *v2[i];
      CHECK(y.t_us == x.t_us && std::fabs(y.lat - x.lat) < 1e-8 && std::fabs(y.lon - x.lon) < 1e-8);
      CHECK(std::fabs(y.z - x.z) < 0.0011 && y.chan == x.chan && y.fkhz == x.f_khz && y.simulated());
      CHECK(std::isfinite(y.bi) == std::isfinite(x.bi) && std::isfinite(y.e2) == std::isfinite(x.e2));
      if (std::isfinite(x.bi)) dBi = std::max(dBi, double(std::fabs(y.bi - x.bi)));
      if (std::isfinite(x.e1)) dE = std::max(dE, double(std::fabs(y.e1 - x.e1)));
      if (std::isfinite(x.e2)) dE = std::max(dE, double(std::fabs(y.e2 - x.e2)));
    }
    std::printf("Rejeu servi : %zu sondes du journal reçues (%zu flux dans status) ; écart des attributs : bi %.4f dB, "
                "e1 / e2 %.6f\n",
                S3.size(), inStatus, dBi, dE);
    CHECK(dBi <= 0.0051 && dE <= 0.000051);
  }

  // ---- export CSV et copie pour les essais croisés (tools/check_csv.py, tools/hbj.py)
  if (!fixture.empty()) {
    const fs::path fx = fs::u8path(fixture);
    std::error_code ec;
    fs::remove_all(fx, ec);
    fs::create_directories(fx);
    const std::string fh = (fx / "sondes.hbj").u8string();
    fs::copy_file(fs::u8path(hbj), fs::u8path(fh));
    std::vector<std::string> args = {"hydrobridge", "export", fh, "--langue", "fr"};
    cli::CliContext c;
    c.out = [](const std::string& l) { std::printf("  | %s\n", l.c_str()); };
    c.err = [](const std::string& l) { std::printf("  ! %s\n", l.c_str()); };
    c.hbVersion = "0.0.0-essai";
    CHECK(cli::RunCli(args, c) == 0 && fs::exists(fx / "sondes_SIMULATION.csv"));
  }
  return 0;
}

int Run(const std::vector<std::string>& args) {
  std::string dir, capture, fond, logPath, fixture;
  for (size_t i = 1; i + 1 < args.size(); i += 2) {
    if (args[i] == "--dir") dir = args[i + 1];
    else if (args[i] == "--capture") capture = args[i + 1];
    else if (args[i] == "--fond") fond = args[i + 1];
    else if (args[i] == "--log") logPath = args[i + 1];
    else if (args[i] == "--fixture") fixture = args[i + 1];
  }
  if (dir.empty() || capture.empty() || fond.empty() || logPath.empty()) {
    std::printf("usage : test_sonar_soundings --dir <d> --capture <c> --fond <f> --log <j> [--fixture <dossier>]\n");
    return 2;
  }
  bathycore::util::SetTranslator(&app::Translate);
  const fs::path base = fs::u8path(dir);
  std::error_code ec;
  fs::remove_all(base, ec);
  fs::create_directories(base);
  const int r = Test(base, capture, fond, logPath, fixture);
  if (r == 0) {
    fs::remove_all(base, ec);
    std::printf("Tous les essais des sondes du journal réussis\n");
  }
  return r;
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> a;
  for (int i = 0; i < argc; ++i) a.push_back(fs::path(argv[i]).u8string());
  return Run(a);
}
#else
int main(int argc, char** argv) { return Run(std::vector<std::string>(argv, argv + argc)); }
#endif
