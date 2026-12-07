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
//   - messages traduits par util::Tr.
// Usage : test_sonar [--dir <dossier temporaire>]

#include "bathycore/sonar/LogDepths.h"
#include "bathycore/sonar/SideScan.h"
#include "bathycore/util/Text.h"
#include "sonar_synth.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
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
  if (std::strcmp(fr, "Journal sonar non reconnu (formats SL2 et SL3)") == 0) return "EN: not a sonar log";
  return fr;
}

int Run(const fs::path& dir) {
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
    CHECK(!ReadSonarLogSamples(bad, ts, ti, err) && err == "Journal sonar non reconnu (formats SL2 et SL3)");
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
    if (std::strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
      dir = fs::u8path(argv[++i]);
    } else {
      std::printf("usage : test_sonar [--dir <dossier temporaire>]\n");
      return 2;
    }
  }
  return Run(dir);
}
