// OpenBathy - essais de libs/sonar (journaux .sl2 / .sl3 : profondeurs, mosaïque de sonar latéral, décalage)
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

// Essais repris de BathyView (tests/bathyview/test_core.cpp, T14a) pour ce qui ne dépend que du sonar, plus :
//   - non-régression du déplacement BathyView -> libs/sonar : empreintes SHA-256 des résultats (mosaïque pixel
//     pour pixel, résumé, décalages, sondes) relevées avec le code de BathyView AVANT le déplacement, sur les
//     plateformes où elles ont été relevées (deux familles d'arrondis, voir kRef) ; ailleurs, empreintes
//     affichées seulement, les contrôles de fond restant obligatoires ;
//   - journaux HydroSim (SIMULÉS, tests/libs/data/sonar) : nombre de pings comparé à `hydrosim sonarlog` ;
//   - messages traduits par util::Tr ;
//   - lecteur unique SonarLog (T14b) : champs de chaque trame, ping par ping et par heure, journaux tronqués,
//     trames de taille ou de position fausse, voie inconnue (-> 255), entête SL3 court (128 octets) ;
//   - recalage de l'heure d'un journal (TimeAlign, T14c), scène synthétique : profondeurs (décalage et dérive sur
//     une heure), route, date inconnue, navire immobile (heure du journal gardée), repli, décalage imposé ;
//   - échogramme (T14g) : journal synthétique (colonnes, pings lus, fonds à leur place, zoom, au-delà du journal,
//     ordonnée hors de l'image, refus, palettes, PNG relu par un décodage indépendant) et journal HydroSim (chaque
//     voie) ; empreintes des images comparées sur les deux familles d'arrondis de kRef.
// Usage : test_sonar [--dir <dossier temporaire>]
//         test_sonar --dump <journal>   (trames en texte, pour tools/sonarlog_check.py)

#include "bathycore/sonar/BottomAttributes.h"
#include "bathycore/geo/WebMerc.h"
#include "bathycore/sonar/Contact.h"
#include "bathycore/sonar/Echogram.h"
#include "bathycore/sonar/LiveSideScan.h"
#include "bathycore/sonar/LogDepths.h"
#include "bathycore/sonar/Navigation.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/sonar/SonarLog.h"
#include "bathycore/sonar/TimeAlign.h"
#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Png.h"
#include "bathycore/util/Zlib.h"
#include "bathycore/util/Sha256.h"
#include "bathycore/util/Text.h"
#include "sonar_synth.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

#ifndef BATHYCORE_TEST_DATA
#define BATHYCORE_TEST_DATA "tests/libs/data"
#endif

namespace fs = std::filesystem;
using namespace bathycore::sonar;

namespace {

// ---- empreintes relevées avec le code de BathyView avant le déplacement (2026-12-07, sonde temporaire) :
// famille 0 : MSVC x86 (VS 2026), GCC 14 et Clang 19 x86_64 (Debian) ; famille 1 : MSVC x64.
// Les autres plateformes (i686 x87, ARM avec FMA, macOS) arrondissent autrement : non comparées.
#if defined(_MSC_VER) && defined(_M_X64)
constexpr int kFamily = 1;
#elif (defined(_MSC_VER) && defined(_M_IX86)) || (defined(__linux__) && defined(__x86_64__))
constexpr int kFamily = 0;
#else
constexpr int kFamily = -1;
#endif

struct Ref {
  const char* what;
  const char* print[2];
};
const Ref kRef[] = {
    {"track.mosaic", {"068b842e3a7a6f8f5b9b11107003414e8742ec9ca714f76b7d41b9c43f68fb7c",
                      "068b842e3a7a6f8f5b9b11107003414e8742ec9ca714f76b7d41b9c43f68fb7c"}},
    {"track.info", {"6116e6b7548c060a11b2df4c1932464df67b89d5eae55149c000304c990bdb10",
                    "20919d6486165d4714e60b129ed2dabd2739bb1265b7fd7d71fc209fd7cdf60c"}},
    {"lines_auto.mosaic", {"4fd553523f70f529cf0388331843c0e623fec7edb61b4cb93740bb71920a3a05",
                           "bf0ab18b6f085120c1bb7e114c91f7bc7113c296e459469c71dd0a6eba90d4be"}},
    {"lines_auto.info", {"fa048d00534f7315e8e6b8d5e38a3e024055f1621cdd14237252491b636e8d57",
                         "1ee98c34d826949537776ef754ebd650401c868df86a8a405581763dc7f4eade"}},
    {"lines_zero.mosaic", {"54099122a435e6c5fcb012c75a0f858dba60764d04084130cc30df0c85ed8150",
                           "57fde754377402eb33c8bfc6d702f250371cf454331f12def8616f69db667f2e"}},
    {"lines_zero.info", {"ef1b3c58739e514604a0e6e2b89679bdaa9424cd094eda348351584c9107fbfb",
                         "d664c7b16763d02d3f4c5016e0f77e39c19618609ed36160089d97808d7b586a"}},
    {"estimate", {"09a29975bd28ee20ea8234f3251079b6e4237a4fe9d63781c635703ecd94c3fb",
                  "232cbd3cfa2dadced941f2798720f3bdc7cc9e3e0ff888bdf9be625a444f28bf"}},
    {"sl2.samples", {"ec3487984c6c20ecf6ccdbccef9d2dd635711def096113c6f6a20100b2a8f774",
                     "ec3487984c6c20ecf6ccdbccef9d2dd635711def096113c6f6a20100b2a8f774"}},
    {"hds.samples", {"39a24bee0260e83beaf342793d07c06e62d14bd5162c88948c74a8a5dcbb0f6b",
                     "071b280a5e707f3d6b585a741be9519896a32b73262178496aa683bac53c16ff"}},
    {"hds.mosaic", {"b52381da48612ad638fcf8208b5d6b99e6f3becbed1f6f11ee3dad97c71c801f",
                    "21c04ff3b794ddd52bd2c6efd73fc180d8bc0674cecd99928f5caa898070936f"}},
    {"hds.info", {"f65280769a0c887e61daf49a892b2fb470ead4017fe5407b88be97a8849a25e5",
                  "06254b6d544f9d1015f4f7be807726d820083cbcff694f36cc0d602a66597ed2"}},
    {"elite.samples", {"5a1757d55fc076a65aa5b7fd38c60d8528a00e0414496207964a88c58bca1966",
                       "878c3775841627665467ceb1b4ee43d5ba4f16524482e923190ec58d06ad6ee6"}},
};

int g_compared = 0;

// false si l'empreinte diffère de celle d'avant le déplacement (plateformes de référence seulement)
bool SamePrint(const char* what, const std::string& print) {
  for (const Ref& r : kRef) {
    if (std::strcmp(r.what, what) != 0) continue;
    if (kFamily < 0) {
      std::printf("  empreinte %s : %s (plateforme sans référence, non comparée)\n", what, print.c_str());
      return true;
    }
    ++g_compared;
    if (print == r.print[kFamily]) return true;
    std::printf("  empreinte %s : %s, attendue %s\n", what, print.c_str(), r.print[kFamily]);
    return false;
  }
  std::printf("  empreinte %s : pas de référence\n", what);
  return false;
}

std::string SamplesPrint(const std::vector<TrackSample>& ts, const TrackInfo& ti) {
  sonar_synth::Print p;
  for (const auto& t : ts) {
    p.f64(t.lon); p.f64(t.lat); p.f32(t.depth); p.u64((uint64_t)t.t); p.u32(t.hasT);
  }
  p.str(ti.kind); p.u64((uint64_t)ti.records); p.u64((uint64_t)ti.noDepth); p.u32((uint32_t)ti.channel);
  p.u64((uint64_t)ti.pings);
  return p.hex();
}

std::string Data(const char* name) { return (fs::u8path(BATHYCORE_TEST_DATA) / "sonar" / name).u8string(); }

// traduction d'essai : préfixe « EN: » pour deux messages de libs/sonar
const char* FakeTr(const char* fr) {
  if (std::strcmp(fr, "Journal sans sonar latéral (canal SideScan / StructureScan absent)") == 0)
    return "EN: no side-scan";
  if (std::strcmp(fr, "Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)") == 0) return "EN: not a sonar log";
  return fr;
}

std::vector<uint8_t> ReadAll(const std::string& path) {
  std::vector<uint8_t> v;
  if (FILE* f = bathycore::util::OpenUtf8(path, "rb")) {
    uint8_t b[65536];
    size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n);
    std::fclose(f);
  }
  return v;
}

void Put16(std::vector<uint8_t>& v, size_t o, uint16_t x) { v[o] = (uint8_t)x; v[o + 1] = (uint8_t)(x >> 8); }
void Put32(std::vector<uint8_t>& v, size_t o, uint32_t x) {
  for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (8 * i));
}
void PutF(std::vector<uint8_t>& v, size_t o, float f) { uint32_t u; std::memcpy(&u, &f, 4); Put32(v, o, u); }

// toutes les trames lues une à une (la dernière peut être coupée)
std::vector<SonarFrame> AllFrames(const std::string& path, LogEnd& end) {
  std::vector<SonarFrame> out;
  SonarLog log;
  std::string err;
  end = LogEnd::kReadError;
  if (!log.Open(path, err)) return out;
  SonarFrame fr;
  while (log.Next(fr)) out.push_back(fr);
  end = log.End();
  return out;
}

const char* EndName(LogEnd e) {
  switch (e) {
    case LogEnd::kNone: return "en cours";
    case LogEnd::kEnd: return "fin";
    case LogEnd::kTruncated: return "tronqué";
    case LogEnd::kBadOffset: return "position";
    case LogEnd::kBadSize: return "taille";
    case LogEnd::kReadError: return "lecture";
    case LogEnd::kCancelled: return "annulé";
    case LogEnd::kBadChecksum: return "crc";
    case LogEnd::kBadRecord: return "enregistrement";
  }
  return "?";
}

// --dump : une ligne par trame, champs bruts (flottants à 9 chiffres : valeur f32 exacte), position calculée,
// empreinte des échantillons ; lu par tools/sonarlog_check.py
int Dump(const std::string& path) {
  SonarLog log;
  std::string err;
  if (!log.Open(path, err)) { std::printf("erreur\t%s\n", err.c_str()); return 1; }
  std::printf("journal\t%d\t%d\t%d\t%lld\t%u\t%s\t%s\n", log.Format(), log.Version(), log.BlockSize(), log.FileSize(),
              log.StartDate(), log.Kind(), log.Variant().empty() ? "-" : log.Variant().c_str());
  for (size_t k = 0; k < log.DataFiles().size(); ++k)
    std::printf("fichier\t%u\t%s\n", (unsigned)k, bathycore::util::U8Path(log.DataFiles()[k]).filename().u8string().c_str());
  SonarFrame f;
  while (log.Next(f)) {
    std::string sha = "-";
    if (const uint8_t* d = log.Samples(f)) {
      bathycore::util::Sha256 h;
      h.update(d, f.samples);
      sha = h.hex();
    }
    std::printf("trame\t%lld\t%u\t%u\t%d\t%u\t%u\t%u\t%.9g\t%.9g\t%u\t%u\t%.9g\t%.9g\t%.9g\t%.9g\t%d\t%d\t%.9g\t%.9g\t"
                "%.9g\t%.9g\t%u\t%d\t%.12f\t%.12f\t%lld\t%lld\t%s\t%u\t%u\t%u\t%d\t%u\t%u\t%.9g\t%.9g\n",
                f.pos, f.size, (unsigned)f.samples, f.truncated ? 1 : 0, (unsigned)f.channel, (unsigned)f.chan, f.index,
                f.upperFt, f.lowerFt, (unsigned)f.freqCode, f.date, f.depthFt, f.keelFt, f.gpsSpeedKn, f.tempC, f.east,
                f.north, f.waterSpeedKn, f.cogRad, f.altitudeFt, f.headingRad, (unsigned)f.flags, f.timeMs, f.Lat(),
                f.Lon(), f.dataPos, log.UtcUs(f), sha.c_str(), (unsigned)f.posCode, f.freqHz, (unsigned)f.file,
                f.split ? 1 : 0, (unsigned)f.sideSamples[0], (unsigned)f.sideSamples[1], f.FreqKHz(), f.DepthM());
  }
  std::printf("fin\t%s\t%s\n", EndName(log.End()), log.EndDetail().c_str());
  for (const auto& n : log.Notes()) std::printf("note\t%s\n", n.c_str());
  std::printf("niveaux\t%d\n", log.LevelOffset());  // T19g : référence des niveaux 8 bits (XTF, JSF)
  return 0;
}

// Attributs de fond ping par ping (outils de mesure, T14f) : une ligne par ping des voies 0 et 2, puis une par voie
int DumpBottom(const std::string& path) {
  SonarLog log;
  std::string err;
  if (!log.Open(path, err) || !log.BuildIndex(err)) { std::printf("erreur\t%s\n", err.c_str()); return 1; }
  BottomResult r;
  if (!ReadBottomAttributes(log, BottomOptions{}, r)) { std::printf("erreur\tvoies 0 et 2 absentes\n"); return 1; }
  std::printf("# ping\tvoie\tindex\tms\tetat\tappareil_m\tfond_lu_m\tbi_brut\te1_brut\te2_brut\tbi\te1\te2\n");
  for (const auto& p : r.pings) {
    const SonarFrame& f = log.Frames()[p.frame];
    std::printf("ping\t%u\t%u\t%d\t%s\t%.4f\t%.4f\t%.4f\t%.6f\t%.6f\t%.4f\t%.6f\t%.6f\n", (unsigned)p.channel,
                f.index, f.timeMs, BottomStatusKey(p.status), p.deviceM, p.pickM, p.biRaw, p.e1Raw, p.e2Raw, p.bi, p.e1,
                p.e2);
  }
  for (const auto& c : r.channels)
    std::printf("voie\t%u\t%.0f\t%llu\t%llu\t%llu\t%llu\t%.3f\tbi %+.3f ± %.3f %d\te1 %+.3f ± %.3f %d\te2 %+.3f ± %.3f %d\n",
                (unsigned)c.channel, c.fKHz, (unsigned long long)c.pings, (unsigned long long)c.ok,
                (unsigned long long)c.noPick, (unsigned long long)c.disagree, c.refDepthM, c.bi.slopeDb, c.bi.sigmaDb,
                c.bi.known ? 1 : 0, c.e1.slopeDb, c.e1.sigmaDb, c.e1.known ? 1 : 0, c.e2.slopeDb, c.e2.sigmaDb,
                c.e2.known ? 1 : 0);
  return 0;
}

// ---- recalage de l'heure d'un journal (TimeAlign, T14c) sur une scène synthétique : navire en allers-retours à
// 3 m/s sur un fond en pente avec des ondulations, navigation de référence à 10 Hz, journal à 5 Hz dont l'heure est
// heure GNSS = heure du journal + d + dérive × (heure du journal − début) ; bruit tiré d'un générateur fixe
struct Rng {
  uint64_t s = 0x9E3779B97F4A7C15ULL;
  double Uniform() {
    s = s * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)((s >> 11) + 1) / 9007199254740993.0;
  }
  double Gauss(double sigma) {
    const double u = Uniform(), v = Uniform();
    return sigma * std::sqrt(-2.0 * std::log(u)) * std::cos(2.0 * 3.14159265358979323846 * v);
  }
};

constexpr double kLat0 = 48.38, kLon0 = -4.49;
constexpr int64_t kT0Us = 1795687200000000LL;  // 2026-11-26T10:00:00Z

// Position (m, est / nord) à t secondes : lignes de 600 m, demi-tours de 20 s ; immobile si `still`
void Pos(double t, bool still, double& e, double& n) {
  if (still) {
    e = n = 0;
    return;
  }
  const double line = 200.0, turn = 20.0, v = 3.0;
  const double per = line + turn;
  const int k = (int)std::floor(t / per);
  const double u = t - k * per;
  const double dir = (k % 2 == 0) ? 1.0 : -1.0;
  const double x0 = (k % 2 == 0) ? 0.0 : line * v;
  if (u < line) {
    e = x0 + dir * v * u;
    n = 30.0 * k;
  } else {
    e = x0 + dir * v * line;
    n = 30.0 * k + 30.0 * (u - line) / turn;
  }
}

double Seabed(double e, double n) {
  return 12.0 + 0.01 * e + 0.02 * n + 0.6 * std::sin(e / 23.0) + 0.4 * std::cos(n / 17.0 + e / 41.0);
}

void ToLatLon(double e, double n, double& lat, double& lon) {
  lat = kLat0 + n / 111200.0;
  lon = kLon0 + e / (111320.0 * std::cos(kLat0 * 3.14159265358979323846 / 180.0));
}

struct Scene {
  std::vector<RefNavPoint> nav;
  std::vector<RefDepthSeries> depths;
  LogPings log;
};

// durée (s), décalage d (s) et dérive (ppm) de l'heure du journal ; profondeurs de la session ; navire immobile ;
// date du journal inconnue (heures relatives)
Scene MakeScene(double duration, double d, double driftPpm, bool withDepth, bool still, bool dateKnown,
                uint64_t seed) {
  Scene s;
  Rng r;
  r.s ^= seed;
  for (double t = 0; t <= duration + 1e-9; t += 0.1) {
    double e, n, lat, lon;
    Pos(t, still, e, n);
    ToLatLon(e + r.Gauss(0.05), n + r.Gauss(0.05), lat, lon);
    s.nav.push_back({kT0Us + (int64_t)std::llround(t * 1e6), lat, lon});
  }
  if (withDepth) {
    RefDepthSeries ser;
    ser.name = "n2k/2";
    for (double t = 0.07; t <= duration; t += 0.2) {
      double e, n;
      Pos(t, still, e, n);
      ser.points.push_back({kT0Us + (int64_t)std::llround(t * 1e6), Seabed(e, n) + 0.4 + r.Gauss(0.03)});
    }
    s.depths.push_back(ser);
  }
  s.log.channel = 0;
  s.log.dateKnown = dateKnown;
  // heures du journal : L ; heure vraie T = L + d + dérive × (L − L0) ; pings de T = 5 s à T = durée − 5 s
  const double k = driftPpm * 1e-6;
  const double l0 = 5.0 - d;  // heure du journal (s depuis kT0) du premier ping, à peu près
  for (double l = l0;; l += 0.2) {
    const double t = l + d + k * (l - l0);
    if (t > duration - 5.0) break;
    double e, n;
    Pos(t, still, e, n);
    LogPing p;
    const double logS = dateKnown ? l : l - l0 + 3.0;  // date inconnue : heure relative au début de l'enregistrement
    p.tUs = (dateKnown ? kT0Us : 0) + (int64_t)std::llround(logS * 1e6);
    p.depthM = Seabed(e, n) + r.Gauss(0.03);
    p.hasPosition = true;
    ToLatLon(e + r.Gauss(0.3), n + r.Gauss(0.3), p.lat, p.lon);
    s.log.pings.push_back(p);
  }
  return s;
}

// Écart maximal (s) entre l'heure GNSS retrouvée et l'heure vraie des pings
double MaxErr(const Scene& s, const TimeAlignResult& r, double d, double driftPpm) {
  const double k = driftPpm * 1e-6;
  const int64_t l0 = s.log.pings.front().tUs;
  double m = 0;
  for (const auto& p : s.log.pings) {
    const double l = (double)(p.tUs - l0) * 1e-6;
    const double want = (double)(p.tUs - l0) * 1e-6 + d + k * l;  // heure vraie relative à l'heure du 1er ping
    const double got = (double)(r.GnssUs(p.tUs) - l0) * 1e-6;
    m = std::max(m, std::fabs(got - want));
  }
  return m;
}

bool HasNote(const TimeAlignResult& r, AlignNoteCode c) {
  for (const auto& n : r.notes)
    if (n.code == c) return true;
  return false;
}

// Attributs de fond (T14f) : un ping, puis un journal synthétique (zones dure / meuble, profondeur variable, pente
// selon la profondeur) ; `dir` : dossier temporaire
int TestBottom(const fs::path& dir) {
  using sonar_synth::EchoPing;
  sonar_synth::Lcg g;
  const BottomOptions o;
  {  // un ping primaire : fond lu au début de l'écho, attributs plus forts sur fond dur, double écho dans l'échelle
    EchoPing hard, soft;
    hard.depthM = soft.depthM = 2.5;
    hard.level = 0.9; hard.tauM = 0.3;
    soft.level = 0.6; soft.tauM = 1.2;
    hard.n = soft.n = 2048;
    BottomPing ph, ps;
    const auto vh = sonar_synth::EchoSamples(hard, g), vs = sonar_synth::EchoSamples(soft, g);
    const double range = sonar_synth::AutoRangeM(2.5);
    PingBottom(vh.data(), hard.n, 0, range, 2.5, false, o, ph);
    PingBottom(vs.data(), soft.n, 0, range, 2.5, false, o, ps);
    std::printf("attributs d'un ping (2,5 m, échelle %.2f m) : dur bi %.2f dB e1 %.4f e2 %.4f, meuble bi %.2f dB "
                "e1 %.4f e2 %.4f ; fond lu %.3f / %.3f m\n", range, ph.bi, ph.e1, ph.e2, ps.bi, ps.e1, ps.e2,
                ph.pickM, ps.pickM);
    const double dr = range / hard.n;
    CHECK(ph.status == BottomStatus::kOk && ps.status == BottomStatus::kOk);
    CHECK(std::fabs(ph.pickM - 2.5) <= 2 * dr && std::fabs(ps.pickM - 2.5) <= 2 * dr);
    CHECK(ph.bi > ps.bi + 1.5f && ph.e1 > ps.e1 * 1.25f && ph.e2 > ps.e2 * 1.25f);
    CHECK(std::isfinite(ph.e2) && ph.e2 > 0.f && ph.bi == ph.biRaw && ph.e1 == ph.e1Raw);
    // DownScan : bi seulement
    BottomPing pd;
    PingBottom(vh.data(), hard.n, 0, range, 2.5, true, o, pd);
    CHECK(pd.status == BottomStatus::kOk && std::isfinite(pd.bi) && !std::isfinite(pd.e1) && !std::isfinite(pd.e2));
    // double écho hors de l'échelle (10 m d'eau)
    EchoPing deep = hard;
    deep.depthM = 10;
    const auto vd = sonar_synth::EchoSamples(deep, g);
    BottomPing pdeep;
    PingBottom(vd.data(), deep.n, 0, sonar_synth::AutoRangeM(10), 10, false, o, pdeep);
    CHECK(pdeep.status == BottomStatus::kOk && std::isfinite(pdeep.e1) && !std::isfinite(pdeep.e2));
    // profondeur de l'appareil en désaccord, absente ; image sans fond
    BottomPing px;
    PingBottom(vh.data(), hard.n, 0, range, 3.4, false, o, px);
    CHECK(px.status == BottomStatus::kDisagree && !std::isfinite(px.bi) && std::isfinite(px.pickM));
    PingBottom(vh.data(), hard.n, 0, range, std::nan(""), false, o, px);
    CHECK(px.status == BottomStatus::kNoDepth);
    std::vector<uint8_t> flat(2048, 20);
    PingBottom(flat.data(), 2048, 0, range, 2.5, false, o, px);
    CHECK(px.status == BottomStatus::kNoPick);
    PingBottom(nullptr, 2048, 0, range, 2.5, false, o, px);
    CHECK(px.status == BottomStatus::kNoSamples);
    std::printf("Attributs d'un ping (fond lu, dur / meuble, DownScan, double écho, désaccord) : OK\n");
  }
  // journal : 640 pings, zones de 160 pings alternées dure / meuble, profondeur de 5 à 15 m (ondulée) ; un écran
  // dont l'image gagne `slope` dB par décade de profondeur
  for (double slope : {0.0, 20.0}) {
    std::vector<EchoPing> pings;
    std::vector<int> hardOf;
    for (int i = 0; i < 640; ++i) {
      EchoPing p;
      p.depthM = 10 + 5 * std::sin(i / 23.0);
      const bool h = (i / 160) % 2 == 0;
      p.level = h ? 0.85 : 0.55;
      p.tauM = h ? 0.35 : 1.3;
      p.slopeDb = slope;
      pings.push_back(p);
      hardOf.push_back(h);
    }
    const std::string f = (dir / fs::u8path(slope > 0 ? "fond_pente.sl2" : "fond.sl2")).u8string();
    CHECK(sonar_synth::WriteSl2Bottom(f, pings));
    SonarLog log;
    std::string err;
    CHECK(log.Open(f, err) && log.BuildIndex(err));
    BottomResult r;
    CHECK(ReadBottomAttributes(log, o, r));
    CHECK(r.pings.size() == 1280 && r.channels.size() == 2);
    const BottomChannel& c0 = r.channels[0];
    const BottomChannel& c2 = r.channels[1];
    CHECK(c0.channel == 0 && c0.chan == 0 && std::fabs(c0.fKHz - 200) < 1e-9 && c0.pings == 640);
    CHECK(c2.channel == 2 && c2.chan == 2 && std::fabs(c2.fKHz - 455) < 1e-9 && c2.pings == 640);
    CHECK(c0.ok >= 630 && c2.ok >= 630 && c0.e2InRange == 0);
    // séparation des zones (bi et e1 normalisés) : écart des moyennes / écart-type dans les zones
    double sep[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
      double m[2] = {0, 0}, q[2] = {0, 0};
      int n[2] = {0, 0};
      for (const auto& p : r.pings) {
        if (p.channel != 0 || p.status != BottomStatus::kOk) continue;
        const double v = k == 0 ? p.bi : 10 * std::log10(p.e1);
        const int h = hardOf[log.Frames()[p.frame].index];
        m[h] += v; q[h] += v * v; ++n[h];
      }
      for (int h = 0; h < 2; ++h) {
        m[h] /= n[h];
        q[h] = std::sqrt(std::max(0.0, q[h] / n[h] - m[h] * m[h]));
      }
      sep[k] = (m[1] - m[0]) / std::max(q[0], q[1]);
    }
    std::printf("journal synthétique, écran à %+.0f dB par décade : pente bi %+.2f ± %.2f (%s), e1 %+.2f ± %.2f (%s), "
                "référence %.2f m ; séparation dur / meuble bi %.1f, e1 %.1f écarts-types\n", slope,
                c0.bi.slopeDb, c0.bi.sigmaDb, c0.bi.known ? "gardée" : "non mesurée", c0.e1.slopeDb, c0.e1.sigmaDb,
                c0.e1.known ? "gardée" : "non mesurée", c0.refDepthM, sep[0], sep[1]);
    CHECK(c0.bi.sigmaDb > 0 && c0.e1.sigmaDb > 0);
    if (slope > 0) {
      CHECK(c0.bi.known && std::fabs(c0.bi.slopeDb - slope) < 3 && c0.e1.known);
      CHECK(c2.bi.known && std::fabs(c2.bi.slopeDb - slope) < 3);
    } else {
      CHECK(std::fabs(c0.bi.slopeDb) < 3 * c0.bi.sigmaDb + 1.5);
    }
    CHECK(sep[0] > 3 && sep[1] > 3);
    // sans normalisation : valeurs brutes rendues telles quelles, pentes toujours mesurées
    BottomOptions raw = o;
    raw.normalize = false;
    BottomResult rr;
    CHECK(ReadBottomAttributes(log, raw, rr));
    for (size_t i = 0; i < rr.pings.size(); ++i) {
      const auto& p = rr.pings[i];
      CHECK((std::isnan(p.bi) && std::isnan(p.biRaw)) || p.bi == p.biRaw);
      CHECK(p.biRaw == r.pings[i].biRaw || (std::isnan(p.biRaw) && std::isnan(r.pings[i].biRaw)));
    }
    CHECK(rr.channels[0].bi.slopeDb == c0.bi.slopeDb);
  }
  {  // appareil en désaccord avec l'image (profondeur + 2 m) : aucun attribut
    std::vector<EchoPing> pings(60);
    const std::string f = (dir / fs::u8path("fond_desaccord.sl2")).u8string();
    CHECK(sonar_synth::WriteSl2Bottom(f, pings, 2.0));
    SonarLog log;
    std::string err;
    BottomResult r;
    CHECK(log.Open(f, err) && log.BuildIndex(err) && ReadBottomAttributes(log, o, r));
    CHECK(r.channels[0].disagree == 60 && r.channels[0].ok == 0 && !r.channels[0].bi.known);
  }
  std::printf("Attributs de fond d'un journal (zones, pente selon la profondeur, brutes, désaccord) : OK\n");
  return 0;
}

int TestTimeAlign() {
  {  // profondeurs, une heure : décalage et dérive (40 ppm) retrouvés
    const double d = 4.5, drift = 40;
    const Scene s = MakeScene(3600, d, drift, true, false, true, 1);
    const TimeAlignResult r = AlignLogTime(s.log, s.nav, s.depths);
    const double e = MaxErr(s, r, d, drift);
    std::printf("TimeAlign profondeurs : %s %s, %+.4f s, %+.1f ppm, u95 %.4f s, %d fenêtres, écart maximal %.4f s\n",
                AlignMethodKey(r.method), r.source.c_str(), r.offsetS, r.driftPpm, r.u95S, r.windows, e);
    CHECK(r.method == AlignMethod::kDepth && r.source == "n2k/2" && r.hbNavigation && r.driftKnown);
    CHECK(e < 0.05 && e < 1.5 * r.u95S && std::fabs(r.driftPpm - drift) < 20 && r.u95S < 0.05);
    CHECK(r.notes.empty());
  }
  {  // route seule (pas de profondeurs de la session), 20 min, dérive −20 ppm
    const double d = -2.0, drift = -20;
    const Scene s = MakeScene(1200, d, drift, false, false, true, 2);
    const TimeAlignResult r = AlignLogTime(s.log, s.nav, s.depths);
    const double e = MaxErr(s, r, d, drift);
    std::printf("TimeAlign route : %+.4f s, %+.1f ppm, u95 %.4f s, écart maximal %.4f s\n", r.offsetS, r.driftPpm,
                r.u95S, e);
    CHECK(r.method == AlignMethod::kTrack && r.hbNavigation && e < 0.02);
  }
  {  // date inconnue : heure cherchée sur toute la session (10 min), par la route
    const double d = 0, drift = 0;
    const Scene s = MakeScene(600, d, drift, false, false, false, 3);
    const TimeAlignResult r = AlignLogTime(s.log, s.nav, s.depths);
    // heure vraie du 1er ping : 5 s après le début de la session
    const double first = (double)(r.GnssUs(s.log.pings.front().tUs) - kT0Us) * 1e-6;
    std::printf("TimeAlign date inconnue : %s, premier ping à %.4f s (vrai 5,0000 s)\n", AlignMethodKey(r.method),
                first);
    CHECK(r.method == AlignMethod::kTrack && std::fabs(first - 5.0) < 0.02);
    CHECK(HasNote(r, AlignNoteCode::kDateUnknown));
  }
  {  // navire immobile : pas de variation ; heure du journal gardée (positions à moins de 10 m), avertissement
    const Scene s = MakeScene(600, 0, 0, true, true, true, 4);
    const TimeAlignResult r = AlignLogTime(s.log, s.nav, s.depths);
    std::printf("TimeAlign navire immobile : %s\n", AlignMethodKey(r.method));
    CHECK(r.method == AlignMethod::kLogTime && r.hbNavigation && r.offsetS == 0);
    CHECK(HasNote(r, AlignNoteCode::kLogTimeUnchecked) && !r.trials.empty() && !r.trials[0].accepted);
  }
  {  // journal deux jours plus tard : repli sur la navigation du journal ; puis décalage imposé
    const Scene s = MakeScene(600, -172800.0, 0, true, false, true, 5);
    const TimeAlignResult r = AlignLogTime(s.log, s.nav, s.depths);
    CHECK(r.method == AlignMethod::kLogNav && !r.hbNavigation && r.u95S < 0);
    CHECK(r.notes.size() == 1 && r.notes[0].code == AlignNoteCode::kFallback &&
          r.notes[0].issue == AlignIssue::kNoOverlap);
    TimeAlignOptions o;
    o.forced = true;
    o.forcedOffsetS = -172800.0;
    const TimeAlignResult f = AlignLogTime(s.log, s.nav, s.depths, o);
    CHECK(f.method == AlignMethod::kForced && f.hbNavigation && f.offsetS == -172800.0 && f.notes.empty());
    CHECK(MaxErr(s, f, -172800.0, 0) < 1e-6);
    std::printf("TimeAlign repli et décalage imposé : OK\n");
  }
  {  // décalage imposé loin du décalage mesuré : avertissement ; pas de navigation : repli
    const Scene s = MakeScene(600, 1.0, 0, true, false, true, 6);
    TimeAlignOptions o;
    o.forced = true;
    o.forcedOffsetS = 3.0;
    const TimeAlignResult f = AlignLogTime(s.log, s.nav, s.depths, o);
    CHECK(f.method == AlignMethod::kForced && HasNote(f, AlignNoteCode::kForcedDiffers));
    const TimeAlignResult n = AlignLogTime(s.log, {}, {});
    CHECK(n.method == AlignMethod::kLogNav && n.notes.size() == 1 && n.notes[0].issue == AlignIssue::kNoData);
    LogPings empty;
    CHECK(AlignLogTime(empty, s.nav, s.depths).method == AlignMethod::kLogNav);
    std::printf("TimeAlign décalage imposé loin du mesuré, sans données : OK\n");
  }
  return 0;
}

// ---- échogramme (T14g) : empreintes des images (indices), relevées le 2026-12-10 avec le code de T14g ; mêmes
// familles d'arrondis que kRef (identiques sur les deux ; les autres plateformes affichent leurs empreintes sans
// les comparer)
const Ref kEchoRef[] = {
    {"echo.synth",
     {"cfb797b2e8c6b4dcb1c9d0c02d00762dcb8fb5fe7218654d36b8d3e1602ae924",
      "cfb797b2e8c6b4dcb1c9d0c02d00762dcb8fb5fe7218654d36b8d3e1602ae924"}},
    {"echo.synth.zoom",
     {"a8bda06975dc9610df6db2a71c33940d44ce89d733463c777b476893fe8e2f31",
      "a8bda06975dc9610df6db2a71c33940d44ce89d733463c777b476893fe8e2f31"}},
    {"echo.hds.0",
     {"616fa2c89f5738086ca3d04d986371f0dd82109397d8db8a4b524c1a2f6b1b5e",
      "616fa2c89f5738086ca3d04d986371f0dd82109397d8db8a4b524c1a2f6b1b5e"}},
    {"echo.hds.1",
     {"fe739113486460a4df591e7ac9ae1205672d6aa565f187c11418073f8e56ba25",
      "fe739113486460a4df591e7ac9ae1205672d6aa565f187c11418073f8e56ba25"}},
    {"echo.hds.2",
     {"04e27634480ea40c7af3be4237c5489d72320bf7eefee876a6c88c96af037f39",
      "04e27634480ea40c7af3be4237c5489d72320bf7eefee876a6c88c96af037f39"}},
    {"echo.hds.5",
     {"e1a65dc5c63ce712ae7ab950d765b52e8803d55a84242b7672e724e258ca9f36",
      "e1a65dc5c63ce712ae7ab950d765b52e8803d55a84242b7672e724e258ca9f36"}},
};
int g_echoCompared = 0;

bool SameEchoPrint(const char* what, const std::string& print) {
  for (const Ref& r : kEchoRef) {
    if (std::strcmp(r.what, what) != 0) continue;
    if (kFamily < 0 || !*r.print[kFamily]) {
      std::printf("  empreinte %s : %s (non comparée)\n", what, print.c_str());
      return true;
    }
    ++g_echoCompared;
    if (print == r.print[kFamily]) return true;
    std::printf("  empreinte %s : %s, attendue %s\n", what, print.c_str(), r.print[kFamily]);
    return false;
  }
  std::printf("  empreinte %s : pas de référence\n", what);
  return false;
}

std::string EchoPrint(const EchogramImage& im) {
  sonar_synth::Print p;
  p.u32((uint32_t)im.width);
  p.u32((uint32_t)im.height);
  p.str(std::string(im.px.begin(), im.px.end()));
  return p.hex();
}

uint32_t Be32(const std::string& s, size_t o) {
  return (uint32_t)(uint8_t)s[o] << 24 | (uint32_t)(uint8_t)s[o + 1] << 16 | (uint32_t)(uint8_t)s[o + 2] << 8 |
         (uint32_t)(uint8_t)s[o + 3];
}

// PNG relu par un décodage indépendant du codeur : blocs et CRC, IHDR, PLTE, IDAT inflaté et lignes « Sub » défaites
bool DecodePng(const std::string& png, int& w, int& h, std::vector<uint8_t>& rgb, std::vector<uint8_t>& px) {
  static const char kSig[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};
  if (png.size() < 8 || std::memcmp(png.data(), kSig, 8) != 0) return false;
  size_t o = 8;
  std::string idat;
  bool end = false;
  while (o + 12 <= png.size() && !end) {
    const uint32_t n = Be32(png, o);
    const std::string type = png.substr(o + 4, 4);
    if (o + 12 + n > png.size()) return false;
    const uint32_t crc = bathycore::util::Crc32(0, png.data() + o + 4, n + 4);
    if (crc != Be32(png, o + 8 + n)) return false;
    const std::string d = png.substr(o + 8, n);
    if (type == "IHDR") {
      if (n != 13 || d[8] != 8 || d[9] != 3 || d[10] || d[11] || d[12]) return false;
      w = (int)Be32(d, 0);
      h = (int)Be32(d, 4);
    } else if (type == "PLTE") {
      rgb.assign(d.begin(), d.end());
    } else if (type == "IDAT") {
      idat += d;
    } else if (type == "IEND") {
      end = true;
    }
    o += 12 + n;
  }
  std::vector<uint8_t> raw;
  if (!end || o != png.size() || w < 1 || h < 1 ||
      !bathycore::util::ZlibInflate((const uint8_t*)idat.data(), idat.size(), raw) ||
      raw.size() != (size_t)(w + 1) * h)
    return false;
  px.assign((size_t)w * h, 0);
  for (int y = 0; y < h; ++y) {
    const uint8_t* r = raw.data() + (size_t)y * (w + 1);
    if (r[0] != 1) return false;
    for (int x = 0; x < w; ++x)
      px[(size_t)y * w + x] = (uint8_t)(r[1 + x] + (x ? px[(size_t)y * w + x - 1] : 0));
  }
  return true;
}

int TestEchogram(const fs::path& dir) {
  // ---- journal synthétique : 200 pings primaires (1024 échantillons) et DownScan (700), fond de 8 à 12 m (pente),
  // fond dur ; un ping de chaque voie toutes les 0,3 s
  std::vector<sonar_synth::EchoPing> pings;
  for (int k = 0; k < 200; ++k) {
    sonar_synth::EchoPing p;
    p.depthM = 8.0 + 4.0 * k / 199.0;
    p.level = 0.7;
    p.tauM = 0.4;
    p.rangeM = 20.0;
    pings.push_back(p);
  }
  const std::string f = (dir / "echogramme.sl2").u8string();
  CHECK(sonar_synth::WriteSl2Bottom(f, pings));
  SonarLog log;
  std::string err;
  CHECK(log.Open(f, err) && log.BuildIndex(err));
  const std::vector<EchoChannelInfo> chs = EchogramChannels(log);
  CHECK(chs.size() == 2 && chs[0].channel == 0 && chs[1].channel == 2 && chs[0].pings == 200 && chs[1].pings == 200);
  CHECK(chs[0].t0Us == 1795687200000000LL && chs[0].t1Us == chs[0].t0Us + 199 * 300000LL);
  CHECK(std::fabs(chs[0].pingS - 0.3) < 1e-9 && chs[0].topM == 0 && std::fabs(chs[0].bottomM - 20.0) < 1e-4);
  CHECK(std::fabs(chs[0].fKHz - 200) < 1e-9 && std::fabs(chs[1].fKHz - 455) < 1e-9 && chs[0].samples == 1024);
  EchogramRequest rq;
  rq.channel = 0;
  rq.t0Us = chs[0].t0Us - 150000;  // une colonne = deux pings
  rq.t1Us = chs[0].t1Us + 150000;
  rq.width = 100;
  rq.height = 200;
  rq.topM = 0;
  rq.bottomM = 20;
  EchogramImage im;
  CHECK(RenderEchogram(log, rq, im, err));
  std::printf("échogramme synthétique : %d colonnes remplies, %llu pings lus, fond de l'écran sur %d colonnes, lu sur "
              "l'image sur %d\n", im.columns, (unsigned long long)im.pingsRead, im.deviceLine, im.pickLine);
  CHECK(im.width == 100 && im.height == 200 && im.px.size() == 20000u && im.columns == 100 && im.pingsRead == 200);
  CHECK(im.deviceLine == 100 && im.pickLine >= 95);
  // fond de l'écran à sa place (ping le plus proche du milieu de chaque colonne), plus clair dessous qu'au-dessus
  int badRow = 0;
  double above = 0, below = 0;
  for (int c = 0; c < 100; ++c) {
    int rd = -1;
    for (int r = 0; r < 200; ++r)
      if (im.px[(size_t)r * 100 + c] == kEchoDeviceLine) rd = r;
    const int k = std::min(199, (int)std::lround((c + 0.5) * 2.0 - 0.5));
    const int expect = (int)std::floor(pings[(size_t)k].depthM / 20.0 * 200);
    if (rd < 0 || std::abs(rd - expect) > 1) ++badRow;
    for (int r = 0; r < 60; ++r) above += im.px[(size_t)r * 100 + c];
    for (int r = rd + 3; r < rd + 8; ++r) below += im.px[(size_t)r * 100 + c];
  }
  above /= 100.0 * 60;
  below /= 100.0 * 5;
  std::printf("  colonne d'eau %.1f, sous le fond %.1f (niveaux 0 à %d)\n", above, below, kEchoLevels - 1);
  CHECK(badRow == 0 && below > above + 60);
  for (uint8_t v : im.px) CHECK(v < kEchoColors);
  CHECK(SameEchoPrint("echo.synth", EchoPrint(im)));
  // zoom : 10 pings sur 200 colonnes, chaque colonne prend le ping le plus proche ; DownScan sans trait du fond hors
  // de son échelle
  EchogramRequest z = rq;
  z.t0Us = chs[0].t0Us + 50 * 300000LL;
  z.t1Us = z.t0Us + 10 * 300000LL;
  z.width = 200;
  z.height = 80;
  z.topM = 5;
  z.bottomM = 15;
  EchogramImage iz;
  CHECK(RenderEchogram(log, z, iz, err) && iz.columns == 200 && iz.deviceLine == 200);
  CHECK(SameEchoPrint("echo.synth.zoom", EchoPrint(iz)));
  // au-delà du journal : colonnes sans donnée ; vue d'ensemble : au plus maxPingsPerColumn pings lus par colonne
  EchogramRequest g = rq;
  g.t1Us = chs[0].t1Us + 60000000LL;
  EchogramImage ig;
  CHECK(RenderEchogram(log, g, ig, err) && ig.columns < 100 && ig.columns > 20);
  CHECK(ig.px[(size_t)50 * 100 + 99] == kEchoNoData);
  EchogramRequest o = rq;
  o.width = 10;
  o.maxPingsPerColumn = 3;
  EchogramImage io;
  CHECK(RenderEchogram(log, o, io, err) && io.columns == 10 && io.pingsRead == 30);
  // ordonnée au-delà de l'image du ping : sans donnée ; sans traits
  EchogramRequest d = rq;
  d.bottomM = 40;
  d.lines = false;
  d.channel = 2;
  EchogramImage id;
  CHECK(RenderEchogram(log, d, id, err) && id.deviceLine == 0 && id.pickLine == 0);
  CHECK(id.px[(size_t)150 * 100 + 50] == kEchoNoData && id.px[(size_t)50 * 100 + 50] != kEchoNoData);
  // demandes refusées
  EchogramImage ib;
  EchogramRequest bad = rq;
  bad.width = 0;
  CHECK(!RenderEchogram(log, bad, ib, err) && !err.empty());
  bad = rq;
  bad.t1Us = bad.t0Us;
  CHECK(!RenderEchogram(log, bad, ib, err));
  bad = rq;
  bad.bottomM = 0;
  CHECK(!RenderEchogram(log, bad, ib, err));
  bad = rq;
  bad.channel = 5;
  CHECK(!RenderEchogram(log, bad, ib, err));
  // ---- échogramme en direct (T19d) : mêmes pings donnés un par un → même image que le journal (une seule fonction
  // de rendu, RenderEchogramPings), mêmes voies ; mémoire bornée (plus anciens oubliés), pings plus anciens refusés
  {
    LiveEchogram le;
    for (uint32_t k : log.ChannelFrames(0)) {
      const SonarFrame& fr = log.Frames()[k];
      LiveEchoPing p;
      p.tUs = EchoTimeUs(log, fr);
      p.chan = fr.chan;
      p.upperM = fr.UpperM();
      p.lowerM = fr.LowerM();
      p.deviceM = fr.DepthM();
      p.fKHz = fr.FreqKHz();
      const uint8_t* sp = log.Samples(fr);
      CHECK(sp);
      p.samples.assign(sp, sp + fr.samples);
      CHECK(le.Push(p));
    }
    const std::vector<EchoChannelInfo> lc = le.Channels();
    CHECK(lc.size() == 1 && lc[0].channel == 0 && lc[0].chan == 0 && lc[0].pings == 200);
    CHECK(lc[0].t0Us == chs[0].t0Us && lc[0].t1Us == chs[0].t1Us && std::fabs(lc[0].pingS - chs[0].pingS) < 1e-9);
    CHECK(lc[0].topM == chs[0].topM && lc[0].bottomM == chs[0].bottomM && lc[0].samples == chs[0].samples);
    CHECK(std::fabs(lc[0].fKHz - chs[0].fKHz) < 1e-9 && le.Pings() == 200 && le.Bytes() == 200u * 1024u);
    EchogramImage li, lz;
    CHECK(le.Render(rq, li, err) && li.px == im.px && li.columns == im.columns && li.pingsRead == im.pingsRead);
    CHECK(li.deviceLine == im.deviceLine && li.pickLine == im.pickLine);
    CHECK(le.Render(z, lz, err) && lz.px == iz.px);
    const LiveEchoPing* np = le.Nearest(0, chs[0].t0Us + 3 * 300000LL + 100000);
    CHECK(np && np->tUs == chs[0].t0Us + 3 * 300000LL && !le.Nearest(2, chs[0].t0Us));
    EchogramRequest b2 = rq;
    b2.channel = 2;
    CHECK(!le.Render(b2, li, err) && !err.empty());
    // ping plus ancien que le dernier, sans échantillon, d'échelle invalide : refusés
    LiveEchoPing old = *le.Nearest(0, chs[0].t0Us);
    CHECK(!le.Push(old) && le.Refused() == 1);
    LiveEchoPing empty;
    empty.tUs = chs[0].t1Us + 1;
    CHECK(!le.Push(empty));
    LiveEchoPing flat = old;
    flat.tUs = chs[0].t1Us + 1;
    flat.lowerM = flat.upperM;
    CHECK(!le.Push(flat) && le.Refused() == 3);
    // mémoire : 50 pings de 1024 échantillons, plus anciens oubliés ; une deuxième voie garde au moins son ping
    LiveEchogram small(50 * 1024);
    for (uint32_t k : log.ChannelFrames(0)) {
      const SonarFrame& fr = log.Frames()[k];
      LiveEchoPing p;
      p.tUs = EchoTimeUs(log, fr);
      p.upperM = fr.UpperM();
      p.lowerM = fr.LowerM();
      p.samples.assign(1024, 100);
      CHECK(small.Push(p));
    }
    CHECK(small.Pings() == 50 && small.Dropped() == 150 && small.Bytes() == 50u * 1024u);
    CHECK(small.Channels()[0].t0Us == chs[0].t1Us - 49 * 300000LL);
    LiveEchoPing big;
    big.tUs = chs[0].t1Us + 1;
    big.chan = 5;
    big.upperM = -40;
    big.lowerM = 40;
    big.samples.assign(60 * 1024, 50);  // plus grand que la mémoire : gardé seul dans sa voie
    CHECK(small.Push(big) && small.Channels().size() == 2 && small.Nearest(5, 0) && small.Nearest(0, 0));
    std::printf("échogramme en direct : image identique au journal, voies, mémoire (%llu pings oubliés) : OK\n",
                (unsigned long long)small.Dropped());
  }
  // ping le plus proche
  CHECK(EchoNearestFrame(log, 0, chs[0].t0Us + 3 * 300000LL + 100000) == (long long)log.ChannelFrames(0)[3]);
  CHECK(EchoNearestFrame(log, 0, chs[0].t0Us - 1000000000LL) == (long long)log.ChannelFrames(0)[0]);
  CHECK(EchoNearestFrame(log, 9, chs[0].t0Us) == -1);
  // point de la route le plus proche (T16 : curseur partagé avec la carte) : à 48° N, 1e-4° = 11,12 m vers le nord
  {
    std::vector<EchoRoutePoint> route(5);
    for (int k = 0; k < 5; ++k) {
      route[static_cast<size_t>(k)].tUs = k * 100000LL;
      route[static_cast<size_t>(k)].lat = 48.0 + 1e-4 * k;
      route[static_cast<size_t>(k)].lon = -4.0;
    }
    route[2].lat = std::numeric_limits<double>::quiet_NaN();  // position inconnue : ignorée
    double d = 0;
    CHECK(EchoNearestPosition(route, 48.0 + 1.9e-4, -4.0, 50, d) == 1);  // le point 2 (le plus près) n'a pas de position
    CHECK(std::fabs(d - 0.9e-4 * 111194.92664) < 1e-6);
    CHECK(EchoNearestPosition(route, 48.0003, -4.0 + 1e-4, 50, d) == 3);  // 7,44 m vers l'est
    CHECK(std::fabs(d - 1e-4 * 111194.92664 * std::cos(48.0003 * M_PI / 180)) < 1e-6);
    CHECK(EchoNearestPosition(route, 48.0003, -4.0 + 1e-4, 7, d) == -1 && !std::isfinite(d));  // hors du rayon
    CHECK(EchoNearestPosition(route, 48.0, -4.0, 0, d) == 0 && d == 0);
    CHECK(EchoNearestPosition(std::vector<EchoRoutePoint>(), 48, -4, 50, d) == -1);
    // antiméridien : 179,9999° E et 179,9999° O sont voisins
    std::vector<EchoRoutePoint> am(1);
    am[0].lat = 0;
    am[0].lon = 179.9999;
    CHECK(EchoNearestPosition(am, 0, -179.9999, 50, d) == 0 && d < 23);
  }
  // fauchée d'un sonar latéral (A-VALIDER Q66 b) : portée de chaque bord, ping qui couvre un point
  {
    double pm = 0, sm = 0;
    CHECK(EchoSwathOf(kChanSideComposite, -30, 30, pm, sm) && pm == 30 && sm == 30);
    CHECK(EchoSwathOf(kChanSideLeft, 0, 25, pm, sm) && pm == 25 && sm == 0);
    CHECK(EchoSwathOf(kChanSideRight, 0, 25, pm, sm) && pm == 0 && sm == 25);
    CHECK(!EchoSwathOf(kChanPrimary, 0, 25, pm, sm) && pm == 0 && sm == 0);
    CHECK(!EchoSwathOf(kChanSideComposite, -0.2, 0.2, pm, sm) && !EchoSwathOf(kChanSideComposite, 0, std::nan(""), pm, sm));
    const double kDeg = 111194.92664, kx = kDeg * std::cos(48.0 * M_PI / 180);
    auto at = [&](double x, double y) {  // mètres est et nord de 48° N, 4° O
      EchoRoutePoint p;
      p.lat = 48.0 + y / kDeg;
      p.lon = -4.0 + x / kx;
      p.portM = p.starboardM = 30;
      return p;
    };
    auto swath = [&](const std::vector<EchoRoutePoint>& r, double x, double y, double& d) {
      const EchoRoutePoint q = at(x, y);
      return EchoSwathPosition(r, q.lat, q.lon, d);
    };
    // ligne droite vers le nord, un ping tous les 0,2 m, cap tiré de la route
    std::vector<EchoRoutePoint> line;
    for (int k = 0; k < 100; ++k) line.push_back(at(0, 0.2 * k));
    double d = 0;
    CHECK(swath(line, 20, 10.01, d) == 50 && std::fabs(d - 20) < 0.01);  // tribord
    CHECK(swath(line, -20, 10.01, d) == 50 && std::fabs(d - 20) < 0.01);  // bâbord
    CHECK(swath(line, 31, 10, d) == -1 && !std::isfinite(d));             // au-delà de la portée
    CHECK(swath(line, 5, 22, d) == -1);                                    // après le dernier ping
    for (auto& p : line) p.headingRad = 0;  // cap donné : même réponse
    CHECK(swath(line, 20, 10.01, d) == 50);
    for (auto& p : line) p.starboardM = 0;  // bâbord seul
    CHECK(swath(line, 20, 10.01, d) == -1 && swath(line, -20, 10.01, d) == 50);
    // virage de 90° (rayon 20 m, un ping par degré) : point à 25 m vers l'extérieur, entre deux pings
    std::vector<EchoRoutePoint> turn;
    for (int k = 0; k <= 90; ++k) {
      const double a = k * M_PI / 180;
      turn.push_back(at(20 - 20 * std::cos(a), 20 * std::sin(a)));  // centre (20, 0), vers le nord puis l'est
    }
    const double a = 45.3 * M_PI / 180;
    CHECK(swath(turn, 20 - 45 * std::cos(a), 45 * std::sin(a), d) == 45 && std::fabs(d - 25) < 0.1);
    CHECK(swath(turn, 20 - 5 * std::cos(a), 5 * std::sin(a), d) >= 0);  // intérieur du virage
    // deux lignes parallèles à 10 m : le point à 3 m de la première est dans les deux fauchées → la plus proche
    std::vector<EchoRoutePoint> two;
    for (int k = 0; k < 100; ++k) two.push_back(at(10, 0.2 * k));
    for (int k = 0; k < 100; ++k) two.push_back(at(0, 0.2 * (99 - k)));
    CHECK(swath(two, 3, 10.01, d) == 149 && std::fabs(d - 3) < 0.01);
    // trou de 20 m dans la route : pas de bande entre les deux pings
    std::vector<EchoRoutePoint> gap = {at(0, 0), at(0, 0.2), at(0, 0.4), at(0, 20.4), at(0, 20.6), at(0, 20.8)};
    for (auto& p : gap) p.headingRad = 0;  // route trop courte de chaque côté pour en tirer le cap
    CHECK(swath(gap, 5, 10, d) == -1 && swath(gap, 5, 0.3, d) >= 0);
    // à l'arrêt, sans cap : aucun ping
    std::vector<EchoRoutePoint> still(20, at(0, 0));
    CHECK(swath(still, 5, 0, d) == -1);
    CHECK(EchoSwathPosition(std::vector<EchoRoutePoint>(), 48, -4, d) == -1);
  }
  // palettes : trois palettes distinctes ; nuit : rouge seul ; « sans donnée » et traits distincts des niveaux
  uint8_t gray[kEchoColors * 3], amber[kEchoColors * 3], night[kEchoColors * 3];
  EchoPaletteRgb(EchoPalette::kGray, gray);
  EchoPaletteRgb(EchoPalette::kAmber, amber);
  EchoPaletteRgb(EchoPalette::kNight, night);
  CHECK(std::memcmp(gray, amber, sizeof gray) != 0 && std::memcmp(gray, night, sizeof gray) != 0);
  for (int i = 0; i < kEchoColors; ++i) CHECK(night[3 * i + 1] == 0 || i == kEchoDeviceLine);
  for (int i = 0; i < kEchoColors; ++i) CHECK(night[3 * i + 2] == 0 || i == kEchoDeviceLine);
  CHECK(gray[0] == 0 && gray[3 * (kEchoLevels - 1)] == 255 && night[0] == 40 && night[3 * kEchoNoData] == 0);
  EchoPalette ep;
  CHECK(ParseEchoPalette("night", ep) && ep == EchoPalette::kNight && !ParseEchoPalette("rouge", ep));
  CHECK(std::string(EchoPaletteKey(EchoPalette::kAmber)) == "amber");
  // PNG indexé : relu par un décodage indépendant, pixels et palette identiques
  {
    std::string png;
    CHECK(bathycore::util::EncodePngIndexed(im.width, im.height, im.px.data(), amber, kEchoColors, png));
    int w = 0, h = 0;
    std::vector<uint8_t> rgb, px;
    CHECK(DecodePng(png, w, h, rgb, px) && w == 100 && h == 200 && px == im.px);
    CHECK(rgb.size() == (size_t)kEchoColors * 3 && std::memcmp(rgb.data(), amber, rgb.size()) == 0);
    std::printf("  PNG : %zu octets pour %d × %d pixels\n", png.size(), w, h);
    std::string x;
    const uint8_t one = 3;
    CHECK(!bathycore::util::EncodePngIndexed(0, 1, &one, amber, kEchoColors, x));
    CHECK(!bathycore::util::EncodePngIndexed(1, 1, &one, amber, 2, x));  // indice hors de la palette
  }
  std::printf("Échogramme synthétique : OK\n");

  // ---- journal HydroSim (simulé) : chaque voie sur tout le journal ; latéral bâbord en haut
  SonarLog hl;
  CHECK(hl.Open(Data("simule_hds_pro.sl2"), err) && hl.BuildIndex(err));
  const std::vector<EchoChannelInfo> hc = EchogramChannels(hl);
  CHECK(hc.size() == 4 && hc[0].chan == 0 && hc[1].chan == 1 && hc[2].chan == 2 && hc[3].chan == 5);
  for (const auto& c : hc) {
    EchogramRequest r;
    r.channel = c.channel;
    r.t0Us = c.t0Us;
    r.t1Us = c.t1Us + 1;
    r.width = 120;
    r.height = 150;
    r.topM = c.chan == 5 ? c.topM : 0;
    r.bottomM = c.bottomM;
    EchogramImage e;
    CHECK(RenderEchogram(hl, r, e, err));
    std::printf("  HydroSim voie %u (code %u, %.0f kHz) : %llu pings, %.1f à %.1f m, %d colonnes, fond %d / %d\n",
                (unsigned)c.channel, (unsigned)c.chan, c.fKHz, (unsigned long long)c.pings, c.topM, c.bottomM,
                e.columns, e.deviceLine, e.pickLine);
    CHECK(e.columns > 100);
    if (c.chan == 5) CHECK(c.topM < 0 && std::fabs(c.topM + c.bottomM) < 0.01 && e.deviceLine == 0);
    else CHECK(e.deviceLine > 100);
    const std::string what = "echo.hds." + std::to_string(c.chan);
    CHECK(SameEchoPrint(what.c_str(), EchoPrint(e)));
  }
  std::printf("Échogramme d'un journal HydroSim : OK (empreintes comparées : %d)\n", g_echoCompared);
  CHECK(kFamily < 0 || g_echoCompared == (int)(sizeof kEchoRef / sizeof kEchoRef[0]));
  return 0;
}

// ------------------------------------------------------------------ T19f : journaux Humminbird et Garmin
// Journaux SIMULÉS écrits par les encodeurs de HydroSim (tools/make_t19f_data.py) : petits journaux de contrôle
// (pings synthétiques de tools/sonarlog_check.py : heure 100 k + 3 ms, position, cap aux pings impairs, profondeur
// absente tous les 13 pings) ; journaux du set aux cibles réduit (g_t19f : mosaïque, recalage) ; copies abîmées.
std::string g_t19f;  // dossier tests/hydrobridge/data (--t19f), facultatif

bool CopyTree(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::remove_all(to, ec);
  fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
  return !ec;
}
bool WriteAll(const std::string& path, const std::vector<uint8_t>& v) {
  FILE* f = bathycore::util::OpenUtf8(path, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(v.data(), 1, v.size(), f) == v.size();
  return std::fclose(f) == 0 && ok;
}
bool Has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Champs d'un journal de contrôle comparés aux pings synthétiques (k : n° du ping dans la voie)
int CheckGenFrames(SonarLog& log, bool humminbird, size_t pings) {
  CHECK((log.Channels() == std::vector<uint16_t>{0, 1, 2, 5}));
  const double kKHz[6] = {200, 83, 455, 0, 0, 455};
  for (uint16_t c : log.Channels()) {
    const auto& idx = log.ChannelFrames(c);
    CHECK(idx.size() == pings);
    for (size_t k = 0; k < idx.size(); ++k) {
      const SonarFrame& f = log.Frames()[idx[k]];
      CHECK(f.chan == c && f.index == k && f.timeMs == (int32_t)(100 * k + 3) && f.date == 1795687200u);
      CHECK(log.UtcUs(f) == 1795687200000000LL + (int64_t)(100 * k + 3) * 1000);
      CHECK(f.posCode == (humminbird ? kPosHumminbird : kPosSemicircles) && (f.flags & kFlagPosition));
      const double tol = humminbird ? 1.5e-5 : 1e-7;  // Humminbird : mètre entier ; Garmin : demi-cercles
      CHECK(std::fabs(f.Lat() - (48.3801 + k * 1e-5)) < tol && std::fabs(f.Lon() - (-4.4923 + k * 2e-5)) < 2 * tol);
      const double depth = 12.0 + 2.0 * std::sin(k / 7.0);
      CHECK(k % 13 == 0 ? std::isnan(f.DepthM()) : std::fabs(f.DepthM() - depth) < (humminbird ? 0.051 : 0.0006));
      CHECK(f.freqCode == 255 && std::fabs(f.FreqKHz() - kKHz[c]) < (humminbird ? 1e-9 : 6));
      if (humminbird) {
        CHECK(((f.flags & kFlagHeading) != 0) == (k % 2 == 1));
        CHECK(k % 2 == 0 || std::fabs(f.headingRad - 1.52) < 0.001);
        CHECK((f.flags & kFlagGpsSpeed) && std::fabs(f.gpsSpeedKn - (6.0 + 0.01 * k)) < 0.1);
      } else {
        CHECK((f.flags & kFlagTemperature) && std::fabs(f.tempC - 13.9) < 1e-5);
      }
      const uint8_t* d = log.Samples(f);
      CHECK(d != nullptr);
      if (c == 5) {  // latéral : ±4 m, 2 × 100 cases (Garmin) ou 2 × 200 échantillons de 2 cm (Humminbird)
        CHECK(std::fabs(f.LowerM() - 4.0) < 1e-5 && std::fabs(f.UpperM() + 4.0) < 1e-5);
        CHECK(f.samples == (humminbird ? 400 : 200) && f.split == humminbird);
        if (humminbird) CHECK(f.sideSamples[0] == 200 && f.sideSamples[1] == 200 && f.sideFile[0] != f.sideFile[1]);
      } else {
        CHECK(f.UpperM() == 0 && f.LowerM() > 6 && !f.split);
        if (humminbird) CHECK(std::fabs(f.samples * 0.02 - f.LowerM()) < 1e-4);
        else CHECK(f.samples == 256);
      }
      size_t hn = 0;
      const uint8_t* h = log.Header(f, hn);
      CHECK(h && hn > 8 && hn < 600);
      if (humminbird) {  // entête d'origine gardé, champs inconnus compris (0x95, 0x53, 0x56…)
        CHECK(h[0] == 0xC0 && h[1] == 0xDE && h[2] == 0xAB && h[3] == 0x21 && h[hn - 1] == 0x21 &&
              (int)hn == log.Version());
        CHECK(std::find(h, h + hn, (uint8_t)0x95) != h + hn);
        size_t hn2 = 0;
        CHECK((log.Header(f, hn2, 1) != nullptr) == (c == 5));
      }
    }
  }
  return 0;
}

int TestFormats(const fs::path& dir) {
  std::string err;
  // ---- Humminbird : quatre variantes
  struct Var { const char* name; int head; };
  for (const Var& v : {Var{"9xx", 67}, Var{"helix", 72}, Var{"solix", 152}, Var{"onix", 72}}) {
    const std::string dat = Data(("simule_gen_" + std::string(v.name) + ".DAT").c_str());
    CHECK(IsHumminbirdDat(dat) && IsSonarLogFile(dat));
    SonarLog log;
    CHECK(log.Open(dat, err) && log.Format() == kFormatHumminbird && std::string(log.Kind()) == "Humminbird");
    CHECK(log.Variant() == v.name && log.Version() == v.head && log.StartDate() == 1795687200u);
    CHECK(log.DataFiles().size() == 5 && log.Notes().empty());
    CHECK(log.BuildIndex(err) && log.End() == LogEnd::kEnd && log.Notes().empty() && log.Frames().size() == 4 * 14);
    if (CheckGenFrames(log, true, 14)) return 1;
    // latéral : bâbord retourné puis tribord, chacun lu dans son .SON
    const SonarFrame& f = log.Frames()[log.ChannelFrames(5)[3]];
    const std::vector<uint8_t> port = ReadAll(log.DataFiles()[f.sideFile[0]]);
    const std::vector<uint8_t> stbd = ReadAll(log.DataFiles()[f.sideFile[1]]);
    const uint8_t* d = log.Samples(f);
    CHECK(d);
    for (size_t j = 0; j < 200; ++j)
      CHECK(d[199 - j] == port[(size_t)f.sideData[0] + j] && d[200 + j] == stbd[(size_t)f.sideData[1] + j]);
    // fichiers du journal, empreinte, taille
    const std::vector<std::string> files = SonarLogFiles(dat);
    CHECK(files.size() == 11 && files[0] == dat && Has(files[1], "B000.IDX") && Has(files[10], "B004.SON"));
    long long total = 0;
    for (const auto& x : files) total += (long long)bathycore::util::FileSize(x);
    CHECK(SonarLogSize(dat) == total && SonarLogSha256(dat).size() == 64 &&
          SonarLogSha256(dat) != bathycore::util::Sha256::OfFile(dat));
  }
  std::printf("Humminbird : variantes 9xx, helix, solix, onix (voies, heures, positions, latéral réuni) : OK\n");
  // ---- Garmin .RSD
  {
    const std::string rsd = Data("simule_gen.RSD");
    CHECK(IsSonarLogFile(rsd) && !IsHumminbirdDat(rsd));
    SonarLog log;
    CHECK(log.Open(rsd, err) && log.Format() == kFormatRsd && std::string(log.Kind()) == "RSD" && log.Notes().empty());
    CHECK(log.StartDate() == 1795687200u && log.BuildIndex(err) && log.End() == LogEnd::kEnd);
    CHECK(log.Frames().size() == 160 && SonarLogSha256(rsd) == bathycore::util::Sha256::OfFile(rsd));
    if (CheckGenFrames(log, false, 40)) return 1;
  }
  std::printf("Garmin .RSD : voies, heures, positions, CRC : OK\n");
  // ---- .DAT qui n'est pas un journal Humminbird (texte XYZ) : pas un journal sonar
  {
    const std::string xyz = (dir / "points.dat").u8string();
    CHECK(WriteAll(xyz, std::vector<uint8_t>{'1', ' ', '2', ' ', '3', '\n'}));
    CHECK(!IsHumminbirdDat(xyz) && !IsSonarLogFile(xyz));
  }
  // ---- Humminbird abîmé
  const fs::path src = fs::u8path(Data("simule_gen_9xx"));
  const fs::path cdir = dir / "hum";
  fs::create_directories(cdir);
  const std::string cdat = (cdir / "abime.DAT").u8string();
  const fs::path cson = cdir / "abime";
  auto fresh = [&]() {
    std::error_code ec;
    fs::copy_file(fs::u8path(Data("simule_gen_9xx.DAT")), fs::u8path(cdat), fs::copy_options::overwrite_existing, ec);
    return !ec && CopyTree(src, cson);
  };
  {  // .SON coupé : dernier ping tribord incomplet -> trame marquée coupée, fin « tronqué », message
    CHECK(fresh());
    std::vector<uint8_t> b = ReadAll((cson / "B003.SON").u8string());
    b.resize(b.size() - 30);
    CHECK(WriteAll((cson / "B003.SON").u8string(), b));
    SonarLog log;
    CHECK(log.Open(cdat, err));
    SonarFrame fr;
    size_t n = 0, cut = 0;
    while (log.Next(fr)) {
      ++n;
      cut += fr.truncated;
    }
    CHECK(n == 56 && cut == 1 && log.End() == LogEnd::kTruncated && Has(log.EndDetail(), "B003.SON") &&
          Has(log.EndDetail(), "ping coupé par la fin du fichier"));
    CHECK(log.BuildIndex(err) && log.Frames().size() == 55 && log.ChannelFrames(5).size() == 13);
  }
  {  // en-tête de ping abîmé au milieu de B001.SON : lu jusqu'à l'erreur
    CHECK(fresh());
    std::vector<uint8_t> b = ReadAll((cson / "B001.SON").u8string());
    size_t found = 0, at = 0;
    for (size_t p = 0; p + 4 <= b.size(); ++p)
      if (b[p] == 0xC0 && b[p + 1] == 0xDE && b[p + 2] == 0xAB && b[p + 3] == 0x21 && ++found == 6) {
        at = p;
        break;
      }
    CHECK(at > 0);
    b[at + 1] = 0x00;
    CHECK(WriteAll((cson / "B001.SON").u8string(), b));
    SonarLog log;
    CHECK(log.Open(cdat, err) && log.BuildIndex(err));
    CHECK(log.End() == LogEnd::kBadRecord && Has(log.EndDetail(), "B001.SON : début de ping attendu (octet " +
                                                                      std::to_string(at) + ")"));
    CHECK(log.ChannelFrames(0).size() == 5 && log.Frames().size() < 56);
  }
  {  // .IDX différent : compté, lecture complète
    CHECK(fresh());
    std::vector<uint8_t> b = ReadAll((cson / "B000.IDX").u8string());
    b[8 * 3 + 7] ^= 1;
    CHECK(WriteAll((cson / "B000.IDX").u8string(), b));
    SonarLog log;
    CHECK(log.Open(cdat, err) && log.BuildIndex(err) && log.Frames().size() == 56 && log.End() == LogEnd::kEnd);
    CHECK(log.Notes().size() == 1 && Has(log.Notes()[0], "1 entrée(s) des index (.IDX)"));
  }
  {  // .SON bâbord absent : latéral lu avec un bord vide, remarque
    CHECK(fresh());
    fs::remove(cson / "B002.SON");
    fs::remove(cson / "B002.IDX");
    SonarLog log;
    CHECK(log.Open(cdat, err) && log.DataFiles().size() == 4 && log.Notes().size() == 1 &&
          Has(log.Notes()[0], "bâbord (faisceau 2) absent"));
    CHECK(log.BuildIndex(err) && log.Frames().size() == 56 && log.End() == LogEnd::kEnd);
    const SonarFrame& f = log.Frames()[log.ChannelFrames(5)[0]];
    CHECK(f.split && f.sideFile[0] == 255 && f.sideSamples[0] == 0 && f.samples == 400);
    const uint8_t* d = log.Samples(f);
    CHECK(d && std::all_of(d, d + 200, [](uint8_t x) { return x == 0; }));
    CHECK(log.Notes().size() == 3 && Has(log.Notes()[1], "14 ping(s) sans l'autre bord") &&
          log.Notes()[2] == "le .DAT annonce 70 pings, 56 lus");
  }
  {  // dossier des .SON absent, .SON tous absents : refusé avec un message
    CHECK(fresh());
    for (const char* n : {"B000.SON", "B001.SON", "B002.SON", "B003.SON", "B004.SON"}) fs::remove(cson / n);
    SonarLog log;
    CHECK(!log.Open(cdat, err) && Has(err, "Aucun fichier de pings (.SON)"));
    std::error_code ec;
    fs::remove_all(cson, ec);
    CHECK(!log.Open(cdat, err) && Has(err, "Dossier des pings Humminbird introuvable"));
  }
  std::printf("Humminbird abîmé (.SON coupé, ping abîmé, .IDX différent, .SON absent, dossier absent) : OK\n");
  // ---- Garmin abîmé
  {
    const std::vector<uint8_t> good = ReadAll(Data("simule_gen.RSD"));
    const std::string bad = (dir / "abime.RSD").u8string();
    SonarLog ref;
    CHECK(ref.Open(Data("simule_gen.RSD"), err) && ref.BuildIndex(err));
    const SonarFrame& r10 = ref.Frames()[10];
    {  // échantillon changé : CRC des données fausse -> lu jusqu'à l'erreur ; sans vérification : tout est lu
      std::vector<uint8_t> b = good;
      b[(size_t)r10.dataPos + 5] ^= 0x40;
      CHECK(WriteAll(bad, b));
      SonarLog log;
      CHECK(log.Open(bad, err) && log.BuildIndex(err) && log.Frames().size() == 10);
      CHECK(log.End() == LogEnd::kBadChecksum &&
            log.EndDetail() == "enregistrement à l'octet " + std::to_string(r10.pos) +
                                   " : somme de contrôle (CRC) des données fausse");
      SonarLog nv;
      nv.SetVerifyChecksums(false);
      CHECK(nv.Open(bad, err) && nv.BuildIndex(err) && nv.Frames().size() == 160 && nv.End() == LogEnd::kEnd);
    }
    {  // entête d'enregistrement changé : CRC de l'entête fausse
      std::vector<uint8_t> b = good;
      b[(size_t)r10.pos + 3] ^= 0x01;
      CHECK(WriteAll(bad, b));
      SonarLog log;
      CHECK(log.Open(bad, err) && log.BuildIndex(err) && log.Frames().size() == 10 &&
            (log.End() == LogEnd::kBadChecksum || log.End() == LogEnd::kBadRecord));
    }
    {  // fichier coupé au milieu des échantillons du dernier enregistrement
      std::vector<uint8_t> b = good;
      b.resize(b.size() - 40);
      CHECK(WriteAll(bad, b));
      std::vector<SonarFrame> all;
      LogEnd end;
      all = AllFrames(bad, end);
      CHECK(all.size() == 160 && all.back().truncated && end == LogEnd::kTruncated);
      SonarLog log;
      CHECK(log.Open(bad, err) && log.BuildIndex(err) && log.Frames().size() == 159 &&
            Has(log.EndDetail(), "enregistrement coupé par la fin du fichier"));
    }
    {  // entête du fichier abîmé : refusé (CRC), lisible sans vérification
      std::vector<uint8_t> b = good;
      b[20] ^= 0x01;
      CHECK(WriteAll(bad, b));
      SonarLog log;
      CHECK(!log.Open(bad, err) && Has(err, "Journal Garmin illisible") && Has(err, "CRC"));
      SonarLog nv;
      nv.SetVerifyChecksums(false);
      CHECK(nv.Open(bad, err));
    }
    {  // entête seul (aucun enregistrement) : index refusé avec le message de fin
      std::vector<uint8_t> b(good.begin(), good.begin() + 0x5000);
      CHECK(WriteAll(bad, b));
      SonarLog log;
      CHECK(log.Open(bad, err) && !log.BuildIndex(err) && log.End() == LogEnd::kEnd);
    }
  }
  std::printf("Garmin .RSD abîmé (CRC des données, de l'entête, du fichier ; fichier coupé) : OK\n");
  // ---- traitements inchangés sur ces journaux : profondeurs, attributs de fond, échogramme
  for (const char* name : {"simule_gen_9xx.DAT", "simule_gen.RSD"}) {
    std::vector<TrackSample> ts;
    TrackInfo ti;
    CHECK(ReadSonarLogSamples(Data(name), ts, ti, err) && ti.channel == 0 && ti.pings == (Has(name, "RSD") ? 40 : 14));
    CHECK(!ts.empty() && std::fabs(ts[0].lat - 48.3801) < 2e-5 && ts[0].hasT);
    SonarLog log;
    CHECK(log.Open(Data(name), err) && log.BuildIndex(err));
    BottomResult br;
    CHECK(ReadBottomAttributes(log, BottomOptions{}, br) && br.channels.size() == 2);
    CHECK(br.channels[0].channel == 0 && std::fabs(br.channels[0].fKHz - 200) < 6 && br.channels[0].ok > 0);
    const std::vector<EchoChannelInfo> chs = EchogramChannels(log);
    for (const auto& c : chs)
      std::printf("  %s voie %u : %llu pings, %.1f kHz, %.2f à %.2f m, %u échantillons\n", name, (unsigned)c.channel,
                  (unsigned long long)c.pings, c.fKHz, c.topM, c.bottomM, (unsigned)c.samples);
    CHECK(chs.size() == 4 && std::fabs(chs[1].fKHz - 83) < 6 && std::fabs(chs[3].fKHz - 455) < 11);
    CHECK(std::fabs(chs[3].topM + 4) < 1e-5 && std::fabs(chs[3].bottomM - 4) < 1e-5);
    EchogramRequest rq;
    rq.channel = 0;
    rq.t0Us = chs[0].t0Us;
    rq.t1Us = chs[0].t1Us + 1;
    rq.topM = 0;
    rq.bottomM = 20;
    rq.width = 40;
    rq.height = 100;
    EchogramImage img;
    CHECK(RenderEchogram(log, rq, img, err));
    LogPings lp;
    CHECK(ReadLogPings(log, lp) && lp.channel == 0 && lp.dateKnown);
  }
  std::printf("Humminbird, Garmin : profondeurs, attributs de fond, échogramme, pings du recalage : OK\n");
  // ---- journaux du set aux cibles : mosaïque (navigation du journal), ping au fil de l'eau, temps de lecture
  if (!g_t19f.empty()) {
    for (const char* name : {"simule_hum_t19f.DAT", "simule_rsd_t19f.RSD", "simule_hds_t14d.sl2"}) {
      const std::string path = (fs::u8path(g_t19f) / name).u8string();
      const auto t0 = std::chrono::steady_clock::now();
      SonarLog log;
      CHECK(log.Open(path, err) && log.BuildIndex(err) && log.End() == LogEnd::kEnd);
      size_t bytes = 0;
      for (uint32_t k : log.ChannelFrames(5)) {
        const SonarFrame& f = log.Frames()[k];
        const uint8_t* d = log.Samples(f);
        CHECK(d);
        bytes += f.samples;
      }
      const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      const size_t pings = log.ChannelFrames(5).size();
      std::printf("  %s : %zu pings latéraux, %.1f Mio d'échantillons lus en %.3f s (%.0f pings/s)\n", name, pings,
                  bytes / 1048576.0, s, pings / std::max(s, 1e-6));
      SideScanMosaic m;
      SideScanInfo info;
      CHECK(BuildSideScanMosaic(path, SideScanOptions{}, m, info, err));
      std::printf("    mosaïque (navigation du journal) : %lld pings, portée %.1f m, pas %.2f m, %zu blocs, %.2f km\n",
                  info.pings, info.rangeM, info.pixel, m.blocks.size(), info.lengthKm);
      CHECK(info.pings == (long long)pings && !m.blocks.empty());
      CHECK(std::fabs(info.rangeM - (Has(name, "hum") ? 30.0 : 40.0)) < 0.05);
      LivePing lp;
      CHECK(LivePingOf(log, log.Frames()[log.ChannelFrames(5)[0]], lp) && lp.samples > 0 && lp.rangeM > 29);
    }
  }
  return 0;
}

// Contacts (T19e) : hauteur par l'ombre, position, hauteur du sonar, vignette tirée de tuiles ; PNG indexé relu, PNG
// abîmés refusés
int TestContactMath() {
  const double kNan = std::numeric_limits<double>::quiet_NaN();
  // objet de 2 m à 20 m de distance au sol, sonar à 10 m : l'ombre finit à 25 m au sol ; en oblique, même rapport
  const double top = 20.0, end = 25.0, h = 10.0;
  const double s0 = std::hypot(top, h), s1 = std::hypot(end, h);
  CHECK(std::fabs(ShadowHeight(h, 20, 25) - 2.0) < 1e-12);
  CHECK(std::fabs(ShadowHeight(h, s0, s1) - h * (s1 - s0) / s1) < 1e-9 &&  // x87 (i686) : précision étendue
        std::fabs(ShadowHeight(h, -s0, -s1) - ShadowHeight(h, s0, s1)) < 1e-9);
  CHECK(std::isnan(ShadowHeight(kNan, 20, 25)) && std::isnan(ShadowHeight(0, 20, 25)) && std::isnan(ShadowHeight(h, 25, 20)));
  CHECK(std::isnan(ShadowHeight(h, -20, 25)) && std::isnan(ShadowHeight(h, 0, 25)) && std::isnan(ShadowHeight(h, 20, kNan)));
  // position : cap nord, 30 m obliques à tribord, 18 m d'eau → 24 m à l'est ; bâbord → ouest
  double la = 0, lo = 0, g = 0;
  CHECK(ContactPosition(48, -4, 0, 30, 18, la, lo, g) && std::fabs(g - 24) < 1e-9 && std::fabs(la - 48) < 1e-12);
  CHECK(std::fabs((lo + 4) * 111194.92664 * std::cos(48 * 3.14159265358979323846 / 180) - 24) < 1e-6);
  CHECK(ContactPosition(48, -4, 0, -30, kNan, la, lo, g) && g == 30 && lo < -4);
  CHECK(ContactPosition(48, -4, 0, 10, 18, la, lo, g) && g == 0 && std::fabs(lo + 4) < 1e-12);  // colonne d'eau
  CHECK(!ContactPosition(kNan, -4, 0, 30, 18, la, lo, g) && !ContactPosition(48, -4, kNan, 30, 18, la, lo, g));
  // hauteur du sonar : sans image, profondeur de l'écran ; rien : refusé
  std::vector<SidePing> pings(9);
  for (auto& p : pings) p.depthM = 12;
  double alt = 0;
  bool img = true;
  CHECK(SideAltitude(pings, alt, img) && std::fabs(alt - 12) < 1e-6 && !img);
  CHECK(!SideAltitude(std::vector<SidePing>(3), alt, img) && !SideAltitude({}, alt, img));
  // vignette : une tuile sur deux colonnes, valeur = parité de la tuile ; hors des tuiles : 0
  const int level = 20;
  double gx = 0, gy = 0;
  bathycore::geo::LonLatToPixel(level, -4.49, 48.38, gx, gy);
  const int64_t tx = int64_t(gx) / 256, ty = int64_t(gy) / 256;
  const std::vector<uint8_t> full(256 * 256, 100);
  const ThumbTileFn one = [&](int64_t x, int64_t y) { return x == tx && y == ty ? full.data() : nullptr; };
  MosaicThumb t;
  CHECK(CutMosaicThumb(level, one, 48.38, -4.49, 0.1, 64, 0, 200, t) && t.center && t.px.size() == 64 * 64);
  CHECK(t.px[32 * 64 + 32] >= 126 && t.px[32 * 64 + 32] <= 130 && t.filled > 0);
  CHECK(t.bbox[0] < -4.49 && t.bbox[2] > -4.49 && t.bbox[1] < 48.38 && t.bbox[3] > 48.38);
  CHECK(CutMosaicThumb(level, one, 48.40, -4.49, 0.1, 64, 0, 200, t) && !t.center && t.filled == 0);
  // colonne et rangée vides (TileRaster8, pixel Web Mercator plus fin que celui de la mosaïque) : comblées ; bord gardé
  std::vector<uint8_t> holed(full);
  const int hx = int(int64_t(gx) % 256), hy = int(int64_t(gy) % 256);
  for (int k = 0; k < 256; ++k) holed[size_t(k) * 256 + size_t(hx)] = holed[size_t(hy) * 256 + size_t(k)] = 0;
  for (int k = 0; k < 256; ++k) holed[size_t(k) * 256 + 255] = 0;
  const ThumbTileFn two = [&](int64_t x, int64_t y) { return x == tx && y == ty ? holed.data() : nullptr; };
  CHECK(hx > 0 && hx < 254 && hy > 0 && hy < 255);
  MosaicThumb t2;
  CHECK(CutMosaicThumb(level, two, 48.38, -4.49, 0.1, 64, 0, 200, t2) && t2.center && t2.filled > 0);
  CutMosaicThumb(level, one, 48.38, -4.49, 0.1, 64, 0, 200, t);
  size_t differ = 0;
  for (size_t k = 0; k < t.px.size(); ++k) differ += t.px[k] != t2.px[k];
  CHECK(differ < 64 * 2);  // la colonne 255 (bord de la tuile, sans voisine à droite) reste vide
  CHECK(!CutMosaicThumb(level, nullptr, 48.38, -4.49, 0.1, 64, 0, 200, t) && !CutMosaicThumb(level, one, 48.38, -4.49, 0, 64, 0, 200, t));
  // PNG indexé : aller-retour, puis chaque octet abîmé et chaque longueur tronquée refusés sans débordement
  std::vector<uint8_t> px(40 * 30), rgb(3 * 7), px2, rgb2;
  for (size_t k = 0; k < px.size(); ++k) px[k] = uint8_t((k * k + k / 40) % 7);
  for (size_t k = 0; k < rgb.size(); ++k) rgb[k] = uint8_t(11 * k);
  std::string png, err;
  int w = 0, ht = 0;
  CHECK(bathycore::util::EncodePngIndexed(40, 30, px.data(), rgb.data(), 7, png));
  CHECK(bathycore::util::DecodePngIndexed(png, 64, w, ht, px2, rgb2, err) && w == 40 && ht == 30 && px2 == px && rgb2 == rgb);
  CHECK(!bathycore::util::DecodePngIndexed(png, 32, w, ht, px2, rgb2, err));  // plus grand que permis
  CHECK(!bathycore::util::DecodePngIndexed(png + "x", 64, w, ht, px2, rgb2, err));
  for (size_t k = 0; k < png.size(); ++k) {
    std::string bad = png;
    bad[k] = char(bad[k] ^ 0x5a);
    CHECK(!bathycore::util::DecodePngIndexed(bad, 64, w, ht, px2, rgb2, err));
    CHECK(!bathycore::util::DecodePngIndexed(png.substr(0, k), 64, w, ht, px2, rgb2, err));
  }
  // contour (T19e, suite) : rectangle de 20 × 5 m au cap 60°, sommets dans un sens puis dans l'autre, avec un sommet
  // rentrant ; centre, longueur, largeur, cap retrouvés
  {
    const double c0 = 48.3795804, l0 = -4.49069, hd = 60 * 3.14159265358979323846 / 180;
    const double kx = 111194.92664 * std::cos(c0 * 3.14159265358979323846 / 180), ky = 111194.92664;
    std::vector<std::array<double, 2>> o;
    const double corners[5][2] = {{-10, -2.5}, {10, -2.5}, {10, 2.5}, {0, 1.0}, {-10, 2.5}};  // (le long, en travers)
    for (const auto& q : corners) {
      const double e = q[0] * std::sin(hd) + q[1] * std::cos(hd), nn = q[0] * std::cos(hd) - q[1] * std::sin(hd);
      o.push_back({{c0 + nn / ky, l0 + e / kx}});
    }
    OutlineFootprint f;
    CHECK(FootprintOfOutline(o, f));
    CHECK(std::fabs(f.lengthM - 20) < 0.01 && std::fabs(f.widthM - 5) < 0.01 && std::fabs(f.headingRad - hd) < 1e-3);
    CHECK(f.areaM2 > 80 && f.areaM2 < 100);  // 100 m² moins le triangle rentrant (7,5 m²)
    std::reverse(o.begin(), o.end());
    OutlineFootprint g;
    CHECK(FootprintOfOutline(o, g) && std::fabs(g.lat - f.lat) < 1e-12 && std::fabs(g.lengthM - 20) < 0.01);
    CHECK(std::hypot((f.lat - c0) * ky, (f.lon - l0) * kx) < 1.0);  // centre de la surface, décalé par le sommet rentrant
    CHECK(!FootprintOfOutline({o[0], o[1]}, g));
    CHECK(FootprintOfOutline({o[0], o[0], o[0]}, g) && g.lengthM == 0 && g.areaM2 == 0);
    o[2][0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(!FootprintOfOutline(o, g));
  }
  std::printf("Contacts : ombre, position, hauteur du sonar, vignette, PNG abîmés (%zu essais), contour : OK\n", 2 * png.size());
  return 0;
}

int Run(const fs::path& dir) {
  if (TestContactMath()) return 1;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  auto Tmp = [&](const char* n) { return (dir / fs::u8path(n)).u8string(); };

  {  // Sonar latéral SL3 (canal 5) : mosaïque géoréférencée (repris de BathyView)
    const sonar_synth::SideScanTrack s;
    const std::string f = Tmp("sonar latéral été.sl3");  // chemin accentué : ouverture par libs/util
    CHECK(sonar_synth::WriteSideScanTrack(f, s));
    CHECK(IsSonarLogFile(f) && !IsSonarLogFile(Tmp("x.sl4")) && IsSonarLogFile("A.SL2"));
    SideScanMosaic m;
    SideScanInfo si;
    std::string err;
    CHECK(BuildSideScanMosaic(f, SideScanOptions{}, m, si, err));
    std::printf("sonar latéral : %lld pings, portée %.1f m, pixel %.2f m, route %.3f km, %lld pixels, étirement %.1f – %.1f\n",
                si.used, si.rangeM, si.pixel, si.lengthKm, si.pixels, si.lo, si.hi);
    CHECK(si.kind == "SL3" && si.pings == s.pings && si.used > s.pings - 20 && std::fabs(si.rangeM - s.range) < 0.1);
    CHECK(std::fabs(si.pixel - 0.1) < 1e-9 && std::fabs(si.lengthKm - 0.1999) < 0.002);
    CHECK(si.picked > s.pings - 50);  // hauteur lue sur l'image (premier écho du fond)
    // cible : centre des pixels brillants à 20 m à l'est de la route, 100 m au nord
    const double kx = sonar_synth::kDegM * std::cos(s.lat0 * M_PI / 180);
    double sx = 0, sy = 0, cnt = 0, far = 0, port500 = 0;
    m.forEach([&](double lon, double lat, float v) {
      const double x = (lon - s.lon0) * kx, y = (lat - s.lat0) * sonar_synth::kDegM;
      if (std::fabs(x) > 33) ++far;  // au-delà de la portée utile (bruit coupé)
      if (v > 200) { sx += x; sy += y; ++cnt; }
      if (x < -5 && x > -20 && std::fabs(y - 50) < 0.3 && v > 200) ++port500;
    });
    CHECK(cnt > 50);
    const double tx = sx / std::max(1.0, cnt), ty = sy / std::max(1.0, cnt);
    std::printf("cible : %.0f pixels, x %.2f m, y %.2f m ; hors portée %.0f\n", cnt, tx, ty, far);
    CHECK(std::fabs(tx - 20) < 0.6 && std::fabs(ty - 100) < 0.8 && far == 0 && port500 == 0);
    CHECK(SamePrint("track.mosaic", sonar_synth::MosaicPrint(m)));
    CHECK(SamePrint("track.info", sonar_synth::InfoPrint(si)));
    std::printf("Sonar latéral SL3 (mosaïque, distance au sol, parasites, portée utile) : OK\n");
  }
  {  // Sonar latéral : décalage antenne GPS / sonde estimé sur des lignes en sens opposés (repris de BathyView)
    const sonar_synth::SideScanLines s;
    const std::string f = Tmp("lignes.sl3");
    CHECK(sonar_synth::WriteSideScanLines(f, s));
    const double kx = sonar_synth::kDegM * std::cos(s.lat0 * M_PI / 180), ky = sonar_synth::kDegM;
    SideScanMosaic m;
    SideScanInfo si;
    std::string err;
    SideScanOptions so;
    so.pixel = 0.25;
    CHECK(BuildSideScanMosaic(f, so, m, si, err));
    std::printf("décalage estimé : avant %.2f m, tribord %.2f m (corrélation %.2f, %s)\n", si.offsetFwd, si.offsetStbd,
                si.offsetScore, si.offsetAuto ? "estimé" : "non estimé");
    CHECK(si.offsetAuto && std::fabs(si.offsetFwd - s.offF) < 0.35 && std::fabs(si.offsetStbd - s.offS) < 0.35);
    CHECK(SamePrint("lines_auto.mosaic", sonar_synth::MosaicPrint(m)));
    CHECK(SamePrint("lines_auto.info", sonar_synth::InfoPrint(si)));
    // mosaïque recalée : écart au fond vrai plus faible qu'avec un décalage nul
    auto err2 = [&](const SideScanMosaic& mm) {
      double e = 0, c = 0, mean = 0;
      mm.forEach([&](double, double, float v) { mean += v; ++c; });
      mean /= std::max(1.0, c);
      double fm = 0;
      long long fc = 0;
      mm.forEach([&](double lon, double lat, float) {
        fm += sonar_synth::Field((lon - s.lon0) * kx, (lat - s.lat0) * ky); ++fc; });
      fm /= std::max<long long>(1, fc);
      mm.forEach([&](double lon, double lat, float v) {
        const double x = (lon - s.lon0) * kx, y = (lat - s.lat0) * ky;
        if (y < 10 || y > 140) return;
        e += std::fabs((v - mean) - (sonar_synth::Field(x, y) - fm));
      });
      return e / std::max(1.0, c);
    };
    SideScanMosaic m0;
    SideScanInfo s0;
    so.autoOffset = false;
    CHECK(BuildSideScanMosaic(f, so, m0, s0, err) && s0.offsetFwd == 0 && !s0.offsetAuto);
    CHECK(SamePrint("lines_zero.mosaic", sonar_synth::MosaicPrint(m0)));
    CHECK(SamePrint("lines_zero.info", sonar_synth::InfoPrint(s0)));
    const double e1 = err2(m), e0 = err2(m0);
    std::printf("écart moyen au fond : %.1f recalé, %.1f sans décalage\n", e1, e0);
    CHECK(e1 < 0.7 * e0);
    // décalage seul (import des profondeurs de BathyView)
    double fwd = 0, stbd = 0, score = 0;
    CHECK(EstimateSideScanOffset(f, fwd, stbd, score));
    CHECK(std::fabs(fwd - s.offF) < 0.35 && std::fabs(stbd - s.offS) < 0.35 && score > 0.08);
    sonar_synth::Print p;
    p.f64(fwd); p.f64(stbd); p.f64(score);
    CHECK(SamePrint("estimate", p.hex()));
    std::printf("Sonar latéral : décalage antenne / sonde estimé sur les allers-retours : OK\n");
  }
  {  // T14d : navigation des pings (journal, piste donnée), bras de levier, image 8 bits de la mosaïque
    // bras de levier : R = Rz(cap)·Ry(tangage)·Rx(roulis), roulis positif tribord en bas (convention de HydroSim)
    double n = 0, e = 0;
    const double fwd1[3] = {1, 0, 0}, down2[3] = {0, 0, 2};
    LeverArmNE(fwd1, M_PI / 2, 0, 0, n, e);
    CHECK(std::fabs(n) < 1e-12 && std::fabs(e - 1) < 1e-12);
    LeverArmNE(down2, 0, M_PI / 6, 0, n, e);  // tribord en bas : un point sous le navire passe à bâbord
    CHECK(std::fabs(n) < 1e-12 && std::fabs(e + 1) < 1e-12);
    LeverArmNE(down2, 0, 0, M_PI / 6, n, e);  // nez en haut : il passe vers l'avant
    CHECK(std::fabs(n - 1) < 1e-12 && std::fabs(e) < 1e-12);
    LeverArmNE(down2, 0, NAN, NAN, n, e);  // assiette inconnue : nulle
    CHECK(n == 0 && e == 0);

    // piste donnée : triée, interpolée (cap par le plus court chemin), jamais extrapolée, ni au-dessus d'un trou
    auto pt = [](int64_t t, double lat, double hdg, double roll) {
      TrackPoint p;
      p.tUs = t;
      p.lat = lat;
      p.lon = -4.0;
      p.headingDeg = hdg;
      p.rollDeg = roll;
      p.pitchDeg = 0;
      return p;
    };
    TimeAlignResult al;
    al.hbNavigation = true;
    al.offsetS = 10;  // heure GNSS = heure du journal + 10 s
    const TrackNavigation tn({pt(4000000, 48.3, 10, 0), pt(1000000, 48.0, 359, 1), pt(2000000, 48.1, 1, 3)}, al);
    NavState st;
    CHECK(tn.Size() == 3 && !tn.IsLogNavigation() && std::string(tn.Key()) == "hydrobridge");
    CHECK(tn.At(1500000 - 10000000, st) && std::fabs(st.lat - 48.05) < 1e-12 && std::fabs(st.lon + 4) < 1e-12);
    CHECK(std::fabs(std::remainder(st.headingRad, 2 * M_PI)) < 1e-12 && std::fabs(st.rollRad - 2 * M_PI / 180) < 1e-12);
    CHECK(tn.At(4000000 - 10000000, st) && st.lat == 48.3);  // point exact
    CHECK(!tn.At(3000000 - 10000000, st));                   // trou de 2 s
    CHECK(!tn.At(500000 - 10000000, st) && !tn.At(4500000 - 10000000, st));
    const TrackNavigation tn2({pt(0, 48.0, NAN, NAN), pt(1000000, 48.1, 90, 0)}, TimeAlignResult(), 5000000);
    CHECK(tn2.At(500000, st) && std::isnan(st.headingRad) && std::isnan(st.rollRad) && st.pitchRad == 0);

    // allers-retours : piste exacte de l'antenne (sans l'arrondi au mètre ni le GPS à 1 Hz du journal), cap compas,
    // bras de levier connu : transducteur de chaque ping à sa place, mosaïque plus juste qu'avec la navigation du
    // journal
    const sonar_synth::SideScanLines s;
    const std::string f = Tmp("lignes.sl3");
    const double kx = sonar_synth::kDegM * std::cos(s.lat0 * M_PI / 180), ky = sonar_synth::kDegM;
    SonarLog sl;
    std::string err;
    CHECK(sl.Open(f, err) && sl.BuildIndex(err));
    std::vector<TrackPoint> pts;
    std::vector<std::pair<double, double>> truth;  // transducteur (x est, y nord) de chaque ping
    size_t idx = 0;
    for (uint32_t fi : sl.ChannelFrames(5)) {
      const SonarFrame& fr = sl.Frames()[fi];
      const int line = static_cast<int>(idx / 1500), k = static_cast<int>(idx % 1500);
      ++idx;
      const bool north = line % 2 == 0;
      const double hdg = north ? 0 : M_PI, fx = std::sin(hdg), fy = std::cos(hdg), sx = std::cos(hdg),
                   sy = -std::sin(hdg);
      const double tx = line * 20.0, ty = north ? k * 0.1 : 150 - k * 0.1;
      const double ax = tx - s.offF * fx - s.offS * sx, ay = ty - s.offF * fy - s.offS * sy;
      TrackPoint p;
      p.tUs = sl.StartDate() != 0 ? static_cast<int64_t>(sl.UtcUs(fr)) : static_cast<int64_t>(fr.timeMs) * 1000;
      p.lat = s.lat0 + ay / ky;
      p.lon = s.lon0 + ax / kx;
      p.headingDeg = hdg * 180 / M_PI;
      pts.push_back(p);
      truth.emplace_back(tx, ty);
    }
    CHECK(pts.size() == 6000);
    const TrackNavigation track(pts, TimeAlignResult());
    SideScanOptions so;
    so.pixel = 0.25;
    so.autoOffset = false;
    so.nav = &track;
    so.lever[0] = s.offF;
    so.lever[1] = s.offS;
    so.lever[2] = 0;
    so.keepTrack = true;
    SideScanMosaic mh, ml;
    SideScanInfo ih, il;
    CHECK(BuildSideScanMosaic(f, so, mh, ih, err));
    CHECK(ih.navigation == "hydrobridge" && ih.navMissing == 0 && ih.headingFromTrack == 0 &&
          ih.attitudeMissing == ih.used && ih.track.size() == 6000 && ih.offsetFwd == 0 && !ih.offsetAuto);
    double worst = 0;
    for (size_t i = 0; i < ih.track.size(); ++i) {
      const auto& t = ih.track[i];
      CHECK(t.ok && t.logUs == pts[i].tUs);
      worst = std::max(worst, std::hypot((t.lon - s.lon0) * kx - truth[i].first, (t.lat - s.lat0) * ky - truth[i].second));
    }
    std::printf("piste donnée : transducteur à %.4f m au plus de sa place\n", worst);
    CHECK(worst < 0.01);
    // navigation du journal donnée explicitement : même résultat qu'avant T14d (empreintes)
    LogNavigation ln;
    CHECK(ln.Build(f, true, err) && ln.IsLogNavigation() && ln.Size() > 0);
    SideScanOptions sl0;
    sl0.pixel = 0.25;
    sl0.autoOffset = false;
    sl0.nav = &ln;
    CHECK(BuildSideScanMosaic(f, sl0, ml, il, err) && il.navigation == "log");
    {
      SideScanOptions d0 = sl0;  // sans navigation donnée : chemin d'avant T14d (empreinte lines_zero ci-dessus)
      d0.nav = nullptr;
      SideScanMosaic md;
      SideScanInfo id;
      CHECK(BuildSideScanMosaic(f, d0, md, id, err));
      CHECK(sonar_synth::MosaicPrint(ml) == sonar_synth::MosaicPrint(md) &&
            sonar_synth::InfoPrint(il) == sonar_synth::InfoPrint(id));
    }
    // écart au fond vrai
    auto fieldErr = [&](const SideScanMosaic& mm) {
      double mean = 0, fm = 0, c = 0, sum = 0;
      mm.forEach([&](double lon, double lat, float v) {
        mean += v;
        fm += sonar_synth::Field((lon - s.lon0) * kx, (lat - s.lat0) * ky);
        ++c;
      });
      mean /= std::max(1.0, c);
      fm /= std::max(1.0, c);
      mm.forEach([&](double lon, double lat, float v) {
        const double y = (lat - s.lat0) * ky;
        if (y < 10 || y > 140) return;
        sum += std::fabs((v - mean) - (sonar_synth::Field((lon - s.lon0) * kx, y) - fm));
      });
      return sum / std::max(1.0, c);
    };
    const double eh = fieldErr(mh), el = fieldErr(ml);
    std::printf("écart moyen au fond : %.1f piste donnée et bras de levier, %.1f navigation du journal\n", eh, el);
    CHECK(eh < 0.7 * el);
    // piste qui ne couvre pas tout le journal : pings hors piste écartés ; aucune position : refus
    std::vector<TrackPoint> half(pts.begin(), pts.begin() + 3000);
    const TrackNavigation th(half, TimeAlignResult());
    so.nav = &th;
    so.keepTrack = false;
    SideScanMosaic m2;
    SideScanInfo i2;
    CHECK(BuildSideScanMosaic(f, so, m2, i2, err) && i2.navMissing == 3000 && i2.used <= 3000);
    const TrackNavigation none{std::vector<TrackPoint>(), TimeAlignResult()};
    so.nav = &none;
    CHECK(!BuildSideScanMosaic(f, so, m2, i2, err) && !err.empty());

    // image 8 bits : niveaux 1 à 255 étirés, 0 = vide, emprise des pixels remplis
    bathycore::geo::GeoRaster8 r;
    CHECK(MosaicToRaster(mh, ih, r));
    CHECK(r.width > 0 && r.height > 0 && r.data.size() == size_t(r.width) * size_t(r.height) && r.noData == 0);
    const double kxm = sonar_synth::kDegM * std::cos(mh.lat0 * M_PI / 180);  // grille de la mosaïque
    CHECK(mh.pixel == ih.pixel && std::fabs(r.dLon * kxm - mh.pixel) < 1e-9 && std::fabs(r.dLat * ky - mh.pixel) < 1e-9);
    long long filled = 0, low = 0, high = 0;
    for (uint8_t v : r.data) {
      filled += v != 0;
      low += v == 1;
      high += v == 255;
    }
    long long pixels = 0;
    mh.forEach([&](double, double, float) { ++pixels; });
    CHECK(filled == pixels && low > 0 && high > 0);
    // chaque pixel de la mosaïque retombe dans la bonne case de l'image
    long long misplaced = 0;
    mh.forEach([&](double lon, double lat, float) {
      const long long c = std::llround(std::floor((lon - r.lonWest) / r.dLon));
      const long long w = std::llround(std::floor((r.latNorth - lat) / r.dLat));
      if (c < 0 || w < 0 || c >= r.width || w >= r.height || r.at(int(c), int(w)) == 0) ++misplaced;
    });
    CHECK(misplaced == 0);
    std::printf("image : %d × %d pixels, %lld remplis\n", r.width, r.height, filled);
    SideScanMosaic empty;
    CHECK(!MosaicToRaster(empty, ih, r));
    std::printf("Sonar latéral : navigation donnée, bras de levier, image 8 bits (T14d) : OK\n");
  }
  {  // Profondeurs d'un journal SL2 synthétique (repris de BathyView)
    const std::string sl2 = Tmp("sondes.sl2");
    CHECK(sonar_synth::WriteSl2Depths(sl2));
    std::vector<TrackSample> ts;
    TrackInfo ti;
    std::string err;
    CHECK(ReadSonarLogSamples(sl2, ts, ti, err) && ti.kind == "SL2" && ti.records == 6 && ti.channel == 0 &&
          ti.pings == 5 && ti.noDepth == 1 && ts.size() == 2);
    CHECK(std::fabs(ts[0].depth - 20 * 0.3048f) < 1e-4 && std::fabs(ts[1].depth - 40 * 0.3048f) < 1e-4);
    CHECK(std::fabs(ts[0].lon - 31.7) < 2e-5 && std::fabs(ts[0].lat - 61.37) < 2e-5 && ts[0].t == 1620821817LL &&
          ts[1].t == 1620821819LL);
    CHECK(SamePrint("sl2.samples", SamplesPrint(ts, ti)));
    // sans le canal de profondeur, fichier absent ou d'un autre format
    ts.clear();
    CHECK(!ReadSonarLogSamples(Tmp("lignes.sl3"), ts, ti, err) &&
          err == "Journal sonar sans canal de profondeur (primaire, DownScan, secondaire)" && ti.records == 6000);
    CHECK(!ReadSonarLogSamples(Tmp("absent.sl2"), ts, ti, err) && err.rfind("Impossible d'ouvrir ", 0) == 0);
    const std::string bad = Tmp("autre.sl2");
    CHECK(sonar_synth::WriteAll(bad, std::vector<uint8_t>(64, 7)));
    CHECK(!ReadSonarLogSamples(bad, ts, ti, err) && err == "Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
    std::printf("Profondeurs d'un journal SL2 : OK\n");
  }
  {  // Journaux HydroSim (SIMULÉS) : nombre de pings comme `hydrosim sonarlog`
    // hds_pro.sl2 : voies 0, 1, 2 et 5, 30 trames chacune ; elite.sl2 : voies 0 et 2, 30 trames chacune
    std::vector<TrackSample> ts;
    TrackInfo ti;
    std::string err;
    CHECK(ReadSonarLogSamples(Data("simule_hds_pro.sl2"), ts, ti, err));
    std::printf("HydroSim hds_pro.sl2 : %lld trames, voie %d, %lld pings, %zu sondes, %lld sans fond\n", ti.records,
                ti.channel, ti.pings, ts.size(), ti.noDepth);
    CHECK(ti.kind == "SL2" && ti.records == 120 && ti.channel == 0 && ti.pings == 30 && ts.size() >= 25);
    for (const auto& t : ts) CHECK(t.hasT && t.depth > 10 && t.depth < 20 && std::fabs(t.lat - 48.3801) < 0.001);
    CHECK(SamePrint("hds.samples", SamplesPrint(ts, ti)));
    SideScanMosaic m;
    SideScanInfo si;
    CHECK(BuildSideScanMosaic(Data("simule_hds_pro.sl2"), SideScanOptions{}, m, si, err));
    std::printf("HydroSim hds_pro.sl2 : sonar latéral %lld pings, %lld placés, portée %.1f m, %lld pixels\n", si.pings,
                si.used, si.rangeM, si.pixels);
    CHECK(si.frames == 120 && si.pings == 30 && si.used > 0 && si.pixels > 0);
    CHECK(SamePrint("hds.mosaic", sonar_synth::MosaicPrint(m)));
    CHECK(SamePrint("hds.info", sonar_synth::InfoPrint(si)));
    ts.clear();
    CHECK(ReadSonarLogSamples(Data("simule_elite.sl2"), ts, ti, err));
    CHECK(ti.records == 60 && ti.channel == 0 && ti.pings == 30 && ts.size() >= 25);
    CHECK(SamePrint("elite.samples", SamplesPrint(ts, ti)));
    CHECK(!BuildSideScanMosaic(Data("simule_elite.sl2"), SideScanOptions{}, m, si, err) && si.frames == 60 &&
          si.pings == 0 && err == "Journal sans sonar latéral (canal SideScan / StructureScan absent)");
    std::printf("Journaux HydroSim (pings comme hydrosim sonarlog) : OK\n");
  }
  {  // lecteur unique SonarLog (T14b) : sonar latéral SL3 synthétique, ping par ping et par heure
    const sonar_synth::SideScanTrack s;
    const std::string f = Tmp("sonar latéral été.sl3");
    SonarLog log;
    std::string err;
    CHECK(log.Open(f, err) && log.Format() == 3 && std::string(log.Kind()) == "SL3" && log.Version() == 1 &&
          log.BlockSize() == 3200 && log.StartDate() == 0 && log.UtcUs(SonarFrame()) == -1);
    SonarFrame fr;
    long long k = 0;
    while (log.Next(fr)) {
      CHECK(!fr.truncated && fr.channel == 5 && fr.chan == kChanSideComposite && fr.index == (uint32_t)k);
      CHECK(fr.size == 168 + 2 * (uint32_t)s.n && fr.samples == 2 * s.n && fr.dataPos == fr.pos + 168);
      CHECK(fr.timeMs == k * 100 && std::fabs(fr.LowerM() - s.range) < 1e-4 && std::fabs(fr.UpperM() + s.range) < 1e-4);
      CHECK(std::fabs(fr.DepthM() - s.depth) < 1e-4 && fr.HasPosition());
      CHECK(std::fabs(fr.Lon() - s.lon0) < 2e-6 && std::fabs((fr.Lat() - s.lat0) * sonar_synth::kDegM - (k / 10)) < 0.5);
      const uint8_t* d = log.Samples(fr);
      CHECK(d != nullptr);
      if (k == 1000) {  // cible à tribord, 20 m au sol (100 m après le départ)
        int bright = 0;
        for (int j = 0; j < s.n; ++j) bright += d[s.n + j] == 250;
        CHECK(bright > 0);
      }
      ++k;
    }
    CHECK(k == s.pings && log.End() == LogEnd::kEnd && log.Position() == log.FileSize());
    CHECK(log.BuildIndex(err) && log.Frames().size() == (size_t)s.pings && log.Channels() == std::vector<uint16_t>{5});
    CHECK(log.ChannelFrames(5).size() == (size_t)s.pings && log.ChannelFrames(0).empty());
    CHECK(log.Nearest(5, 10049) == 100 && log.Nearest(5, 10051) == 101 && log.Nearest(5, -500) == 0 &&
          log.Nearest(5, 1 << 30) == s.pings - 1 && log.Nearest(0, 0) == -1);
    // relecture après l'index : mêmes octets
    const SonarFrame& f7 = log.Frames()[7];
    const uint8_t* d7 = log.Samples(f7);
    CHECK(d7 && d7[s.n + 399] == 4 + (399 + 7) % 3);
    std::printf("SonarLog : sonar latéral SL3, %lld pings, index, accès par heure : OK\n", k);
  }
  {  // SonarLog : SL2 (dates, voies, fond non trouvé, fréquence) ; journaux tronqués ou abîmés
    const std::string sl2 = Tmp("sondes.sl2");
    LogEnd end;
    std::vector<SonarFrame> v = AllFrames(sl2, end);
    CHECK(v.size() == 6 && end == LogEnd::kEnd);
    CHECK(v[0].channel == 0 && v[1].channel == 1 && v[1].chan == kChanSecondary && v[1].depthFt == 99.f);
    CHECK(v[0].date == 1620821817u && v[2].index == 0 && v[0].freqCode == 0 && v[0].FreqKHz() == 200);
    CHECK(std::isnan(v[4].DepthM()) && std::fabs(v[5].DepthM() - 40 * 0.3048) < 1e-6 && v[5].timeMs == 1600);
    CHECK(std::fabs(v[0].Lat() - 61.37) < 2e-5 && std::fabs(v[0].Lon() - 31.7) < 2e-5);
    CHECK(v[0].samples == 0 && v[0].dataPos == v[0].pos + 160);
    {
      SonarLog log;
      std::string err;
      CHECK(log.Open(sl2, err) && log.StartDate() == 1620821817u && log.UtcUs(v[5]) == 1620821817000000LL + 1600000LL);
    }
    const std::vector<uint8_t> F = ReadAll(sl2);
    CHECK(F.size() == 8 + 6 * 160);
    // dernière trame coupée dans ses échantillons : rendue marquée, puis fin ; l'index l'écarte
    {
      std::vector<uint8_t> T(F.begin(), F.end() - 10);
      T[8 + 53] = 4;  // fréquence de la 1re trame : 800 kHz
      const std::string t = Tmp("tronque.sl2");
      CHECK(sonar_synth::WriteAll(t, T));
      v = AllFrames(t, end);
      CHECK(v.size() == 6 && v[5].truncated && !v[4].truncated && end == LogEnd::kTruncated);
      CHECK(v[0].freqCode == 4 && v[0].FreqKHz() == 800);
      SonarLog log;
      std::string err;
      CHECK(log.Open(t, err) && log.BuildIndex(err) && log.Frames().size() == 5 && !log.Samples(v[5]));
      std::vector<TrackSample> ts;
      TrackInfo ti;
      CHECK(ReadSonarLogSamples(t, ts, ti, err) && ti.records == 6 && ts.size() == 2);  // comme avant T14b
    }
    // coupée dans l'entête : trames complètes seulement
    {
      std::vector<uint8_t> T(F.begin(), F.begin() + 8 + 2 * 160 + 100);
      const std::string t = Tmp("tronque_entete.sl2");
      CHECK(sonar_synth::WriteAll(t, T));
      v = AllFrames(t, end);
      CHECK(v.size() == 2 && end == LogEnd::kTruncated);
    }
    // taille de trame plus petite que l'entête ; position de trame fausse
    {
      std::vector<uint8_t> T = F;
      Put16(T, 8 + 2 * 160 + 28, 100);
      const std::string t = Tmp("taille.sl2");
      CHECK(sonar_synth::WriteAll(t, T));
      v = AllFrames(t, end);
      CHECK(v.size() == 2 && end == LogEnd::kBadSize);
      T = F;
      Put32(T, 8 + 3 * 160, 12345);
      CHECK(sonar_synth::WriteAll(t, T));
      v = AllFrames(t, end);
      CHECK(v.size() == 3 && end == LogEnd::kBadOffset);
      std::vector<TrackSample> ts;
      TrackInfo ti;
      std::string err;
      CHECK(ReadSonarLogSamples(t, ts, ti, err) && ti.records == 3 && ti.pings == 2);
    }
    // fichiers vide, absent, d'un autre format
    {
      SonarLog log;
      std::string err;
      CHECK(!log.Open(Tmp("absent.sl3"), err) && err.rfind("Impossible d'ouvrir ", 0) == 0 && !log.IsOpen());
      CHECK(!log.Open(Tmp("autre.sl2"), err) && err == "Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
      const std::string e = Tmp("entete_seul.sl2");
      CHECK(sonar_synth::WriteAll(e, std::vector<uint8_t>(F.begin(), F.begin() + 8)));
      CHECK(log.Open(e, err) && !log.BuildIndex(err) && err == "Journal sonar non reconnu (formats SL2, SL3, Humminbird, Garmin RSD, XTF, EdgeTech JSF)");
      SonarFrame fr;
      log.Rewind();
      CHECK(!log.Next(fr) && log.End() == LogEnd::kEnd);
    }
    std::printf("SonarLog : SL2, trames coupées, taille et position fausses : OK\n");
  }
  {  // SonarLog : SL3 version 2, voie inconnue (9 -> 255) à entête court (128 octets), fréquence sur 32 bits
    std::vector<uint8_t> F(8, 0);
    Put16(F, 0, 3); Put16(F, 2, 2); Put16(F, 4, 3200);
    auto frame = [&](uint16_t ch, uint32_t hdr, uint16_t pk, uint32_t freq, int ms) {
      const size_t o = F.size();
      F.resize(o + hdr + pk, 0);
      Put32(F, o, (uint32_t)o); Put16(F, o + 8, (uint16_t)(hdr + pk)); Put16(F, o + 12, ch);
      Put16(F, o + 44, pk); Put32(F, o + 52, freq); PutF(F, o + 48, 33.f); Put32(F, o + 40, 1795687200u);
      Put32(F, o + 124, (uint32_t)ms);
      for (uint16_t j = 0; j < pk; ++j) F[o + hdr + j] = (uint8_t)(j + ch);
    };
    frame(0, 168, 20, 3, 0);
    frame(9, 128, 16, 7, 50);
    frame(2, 168, 10, 1000, 100);
    const std::string t = Tmp("version2.sl3");
    CHECK(sonar_synth::WriteAll(t, F));
    LogEnd end;
    std::vector<SonarFrame> v = AllFrames(t, end);
    CHECK(v.size() == 3 && end == LogEnd::kEnd);
    CHECK(v[0].chan == kChanPrimary && v[0].FreqKHz() == 455 && v[0].dataPos == v[0].pos + 168);
    CHECK(v[1].channel == 9 && v[1].chan == kChanUnknown && v[1].samples == 16 && v[1].dataPos == v[1].pos + 128);
    CHECK(v[1].freqCode == 7 && v[1].FreqKHz() == 170 && v[2].freqCode == 255 && std::isnan(v[2].FreqKHz()));
    CHECK(v[1].keelFt == 0.f && std::fabs(v[1].DepthM() - 33 * 0.3048) < 1e-6);
    SonarLog log;
    std::string err;
    CHECK(log.Open(t, err) && log.BuildIndex(err) && log.Channels() == (std::vector<uint16_t>{0, 2, 9}));
    const uint8_t* d = log.Samples(log.Frames()[1]);
    CHECK(d && d[0] == 9 && d[15] == 24 && log.UtcUs(v[2]) == 1795687200000000LL + 100000LL);
    // le sonar latéral lit les trames qui suivent l'entête court (avant T14b : lecture arrêtée à la voie 9)
    SideScanMosaic m;
    SideScanInfo si;
    CHECK(!BuildSideScanMosaic(t, SideScanOptions{}, m, si, err) && si.frames == 3);
    std::printf("SonarLog : SL3 version 2, voie inconnue, entête court : OK\n");
  }
  {  // SonarLog sur les journaux HydroSim (SIMULÉS) : voies, tailles des échantillons, heures
    struct Exp { const char* name; std::vector<uint16_t> chans; int version; };
    const Exp exps[] = {{"simule_hds_pro.sl2", {0, 1, 2, 5}, 0}, {"simule_elite.sl2", {0, 2}, 1}};
    for (const Exp& e : exps) {
      SonarLog log;
      std::string err;
      CHECK(log.Open(Data(e.name), err) && log.BuildIndex(err) && log.Channels() == e.chans);
      CHECK(log.Version() == e.version && log.StartDate() == 1795687200u && log.End() == LogEnd::kEnd);
      for (uint16_t c : e.chans) {
        const auto& idx = log.ChannelFrames(c);
        CHECK(idx.size() == 30);
        for (size_t i = 0; i < idx.size(); ++i) {
          const SonarFrame& f = log.Frames()[idx[i]];
          CHECK(f.index == i && f.chan == c && f.HasPosition() && (f.flags & kFlagPosition));
          CHECK(f.samples == (e.version == 1 ? 1920 : (c == 2 ? 1400 : c == 5 ? 2800 : 3072)));
          CHECK(i == 0 || f.timeMs > log.Frames()[idx[i - 1]].timeMs);
          CHECK(std::fabs(f.Lat() - 48.3801) < 0.001 && log.UtcUs(f) >= 1795687200000000LL);
        }
      }
    }
    std::printf("SonarLog : journaux HydroSim (voies, échantillons, heures) : OK\n");
  }
  {  // messages traduits par la fonction du module (BathyView : pd::tr)
    bathycore::util::SetTranslator(FakeTr);
    SideScanMosaic m;
    SideScanInfo si;
    std::string err;
    const bool a = BuildSideScanMosaic(Data("simule_elite.sl2"), SideScanOptions{}, m, si, err);
    const std::string e1 = err;
    std::vector<TrackSample> ts;
    TrackInfo ti;
    const bool b = ReadSonarLogSamples(Tmp("autre.sl2"), ts, ti, err);
    bathycore::util::SetTranslator(nullptr);
    CHECK(!a && e1 == "EN: no side-scan" && !b && err == "EN: not a sonar log");
    std::printf("Messages traduits : OK\n");
  }
  if (TestTimeAlign()) return 1;
  if (TestBottom(dir)) return 1;
  if (TestEchogram(dir)) return 1;
  if (TestFormats(dir)) return 1;
  std::printf("Empreintes comparées à celles d'avant le déplacement : %d (famille %d)\n", g_compared, kFamily);
  CHECK(kFamily < 0 || g_compared == (int)(sizeof kRef / sizeof kRef[0]));
  fs::remove_all(dir, ec);
  std::printf("libs/sonar : tous les essais réussis\n");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  fs::path dir = fs::temp_directory_path() / "openbathy_test_sonar";
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--dump") == 0 && i + 1 < argc) {
      return Dump(argv[i + 1]);
    } else if (std::strcmp(argv[i], "--bottom") == 0 && i + 1 < argc) {
      return DumpBottom(argv[i + 1]);
    } else if (std::strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
      dir = fs::u8path(argv[++i]);
    } else if (std::strcmp(argv[i], "--t19f") == 0 && i + 1 < argc) {
      g_t19f = argv[++i];
    } else {
      std::printf("usage : test_sonar [--dir <dossier temporaire>] [--t19f <dossier>] | --dump <journal> | --bottom "
                  "<journal>\n");
      return 2;
    }
  }
  return Run(dir);
}
