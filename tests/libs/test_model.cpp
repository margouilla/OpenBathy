// bathycore - code partagé de la chaîne libre de bathymétrie OpenCPN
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

// Essais de bathycore::model (journal .hbj, contrat C2 v0.4, § 6).
// Usage :
//   test_model [--dir <dossier temporaire>]      tous les essais (données de référence : BATHYCORE_TEST_DATA)
//   test_model --compare <f.hbj> <attendu.csv>   relit un .hbj et le compare au CSV (lecture croisée)
//   test_model --write <sondes.csv> <f.hbj> [--mask N] [--simulated] [--datum] [--json TEXTE]
// Données SIMULÉES (vérité terrain HydroSim, attributs de fond inventés : tests/data/LISEZMOI.md).

#include "bathycore/model/Hbj.h"
#include "bathycore/util/FileOpen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

#ifndef BATHYCORE_TEST_DATA
#define BATHYCORE_TEST_DATA "tests/data"
#endif

namespace fs = std::filesystem;
using namespace bathycore::model;

namespace {

fs::path P(const std::string& u8) { return fs::u8path(u8); }
std::string U8(const fs::path& p) { return p.u8string(); }
std::string Data(const char* name) { return U8(P(BATHYCORE_TEST_DATA) / name); }

// ---- égalité au bit près (NaN = NaN : valeur absente)
bool SameF(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
  return std::memcmp(&a, &b, sizeof a) == 0;
}
bool SameD(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool Same(const Sounding& a, const Sounding& b) {
  return a.t_us == b.t_us && SameD(a.lat, b.lat) && SameD(a.lon, b.lon) && SameF(a.z, b.z) &&
         SameF(a.tvu, b.tvu) && a.state == b.state && a.simulated == b.simulated &&
         a.deadReckoning == b.deadReckoning && a.replay == b.replay && a.edited == b.edited &&
         a.stream == b.stream && a.fix == b.fix && SameF(a.bi, b.bi) && SameF(a.e1, b.e1) &&
         SameF(a.e2, b.e2) && a.f_khz == b.f_khz && a.chan == b.chan && SameF(a.thu, b.thu);
}
void Print(const char* what, const Sounding& s) {
  std::printf("  %s : t %lld lat %.9f lon %.9f z %.9g tvu %.9g état %d sim %d estime %d rejeu %d édité %d "
              "flux %u fix %u bi %.9g e1 %.9g e2 %.9g f_khz %u voie %u thu %.9g\n",
              what, static_cast<long long>(s.t_us), s.lat, s.lon, s.z, s.tvu, static_cast<int>(s.state),
              s.simulated, s.deadReckoning, s.replay, s.edited, s.stream, s.fix, s.bi, s.e1, s.e2, s.f_khz,
              s.chan, s.thu);
}

// ---- CSV des sondes (format de tools/hbj.py : colonnes fixes, champ vide = absent ; « thu » en 18e colonne depuis
// le contrat C2 v0.13, absente des CSV d'avant)
const char* const kCsvFields[] = {"t_us", "lat", "lon", "z", "tvu", "state", "simulated", "dr", "replay",
                                  "edited", "stream", "fix", "bi", "e1", "e2", "f_khz", "chan", "thu"};
// masque complet d'avant thu (fichiers de référence du contrat v0.12)
constexpr uint32_t kMaskV012 = mask::kAll & ~mask::kThu;

std::vector<std::string> Split(const std::string& line) {
  std::vector<std::string> v;
  std::string cur;
  for (char c : line) {
    if (c == ',') { v.push_back(cur); cur.clear(); }
    else if (c != '\r') cur += c;
  }
  v.push_back(cur);
  return v;
}

bool ReadCsv(const std::string& path, std::vector<Sounding>& out, std::string& err) {
  out.clear();
  std::ifstream in(P(path), std::ios::binary);
  if (!in) { err = "CSV introuvable : " + path; return false; }
  std::string line;
  std::getline(in, line);
  const auto head = Split(line);
  const size_t cols = head.size();
  if (cols != 17 && cols != 18) { err = "entête CSV inattendu : " + path; return false; }
  for (size_t i = 0; i < cols; ++i)
    if (head[i] != kCsvFields[i]) { err = "colonne CSV inattendue : " + head[i]; return false; }
  while (std::getline(in, line)) {
    if (line.empty() || line == "\r") continue;
    const auto f = Split(line);
    if (f.size() != cols) { err = "ligne CSV de " + std::to_string(f.size()) + " champs"; return false; }
    auto F = [&](int i) { return f[i].empty() ? kNoValue : static_cast<float>(std::strtod(f[i].c_str(), nullptr)); };
    auto U = [&](int i, unsigned long absent) {
      return f[i].empty() ? absent : std::strtoul(f[i].c_str(), nullptr, 10);
    };
    Sounding s;
    s.t_us = std::strtoll(f[0].c_str(), nullptr, 10);
    s.lat = std::strtod(f[1].c_str(), nullptr);
    s.lon = std::strtod(f[2].c_str(), nullptr);
    s.z = F(3);
    s.tvu = F(4);
    s.state = static_cast<SoundingState>(U(5, 0) & 3u);
    s.simulated = U(6, 0) != 0;
    s.deadReckoning = U(7, 0) != 0;
    s.replay = U(8, 0) != 0;
    s.edited = U(9, 0) != 0;
    s.stream = static_cast<uint16_t>(U(10, 0));
    s.fix = static_cast<uint8_t>(U(11, kFixUnknown));
    s.bi = F(12);
    s.e1 = F(13);
    s.e2 = F(14);
    s.f_khz = static_cast<uint16_t>(U(15, kFkhzUnknown));
    s.chan = static_cast<uint8_t>(U(16, kChanUnknown));
    if (cols == 18) s.thu = F(17);
    out.push_back(s);
  }
  return true;
}

// Compare un .hbj à un CSV attendu ; 0 si identiques.
int CompareFile(const std::string& hbj, const std::string& csv, bool verbose) {
  std::string err;
  std::vector<Sounding> want, got;
  if (!ReadCsv(csv, want, err)) { std::printf("ÉCHEC %s\n", err.c_str()); return 1; }
  HbjReader r;
  if (!r.open(hbj, err)) { std::printf("ÉCHEC %s\n", err.c_str()); return 1; }
  if (!r.read(0, static_cast<size_t>(r.count()), got, err)) { std::printf("ÉCHEC %s\n", err.c_str()); return 1; }
  if (got.size() != want.size()) {
    std::printf("ÉCHEC %s : %zu sondes lues, %zu attendues\n", hbj.c_str(), got.size(), want.size());
    return 1;
  }
  for (size_t i = 0; i < got.size(); ++i)
    if (!Same(got[i], want[i])) {
      std::printf("ÉCHEC %s : sonde %zu différente\n", hbj.c_str(), i);
      Print("lue    ", got[i]);
      Print("attendue", want[i]);
      return 1;
    }
  if (verbose) std::printf("%s : %zu sondes identiques\n", hbj.c_str(), got.size());
  return 0;
}

bool ReadAll(const std::string& path, std::vector<uint8_t>& out) {
  std::ifstream in(P(path), std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool WriteAll(const std::string& path, const std::vector<uint8_t>& b) {
  std::ofstream o(P(path), std::ios::binary);
  o.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  return static_cast<bool>(o);
}

Sounding Sample(int i) {
  Sounding s;
  s.t_us = 1795780800000000LL + i * 200000LL;
  s.lat = 48.1884 + i * 1e-6;
  s.lon = -4.3689 - i * 1e-6;
  s.z = 12.5f + 0.01f * static_cast<float>(i);
  s.tvu = 0.1f + 0.001f * static_cast<float>(i);
  s.state = static_cast<SoundingState>(i % 4);
  s.simulated = (i & 1) != 0;
  s.deadReckoning = (i & 2) != 0;
  s.replay = (i & 4) != 0;
  s.edited = (i & 8) != 0;
  s.stream = static_cast<uint16_t>((i * 397) % 4096);
  s.fix = static_cast<uint8_t>(i % 16);
  s.bi = -30.0f + static_cast<float>(i);
  s.e1 = 100.0f + static_cast<float>(i);
  s.e2 = 25.0f + 0.5f * static_cast<float>(i);
  s.f_khz = static_cast<uint16_t>(50 + i);
  s.chan = static_cast<uint8_t>(i % 3);
  s.thu = 0.3f + 0.01f * static_cast<float>(i);
  return s;
}

HbjHeader SampleHeader(uint32_t m) {
  HbjHeader h;
  h.fieldMask = m;
  h.simulated = true;
  h.zrefDatum = true;
  for (int i = 0; i < 16; ++i) h.session[i] = static_cast<uint8_t>(0xA0 + i);
  h.json = u8R"({"hb_version":"0.0.1","proto":"1.2","datum":"ZH Brest","note":"été"})";
  return h;
}

// Ce que le lecteur doit rendre pour une sonde écrite avec le masque m (champs hors masque absents).
Sounding Expected(Sounding s, uint32_t m) {
  if (!(m & mask::kTvu)) s.tvu = kNoValue;
  if (!(m & mask::kFix)) s.fix = kFixUnknown;
  if (!(m & mask::kBi)) s.bi = kNoValue;
  if (!(m & mask::kE1)) s.e1 = kNoValue;
  if (!(m & mask::kE2)) s.e2 = kNoValue;
  if (!(m & mask::kFkhz)) s.f_khz = kFkhzUnknown;
  if (!(m & mask::kChan)) s.chan = kChanUnknown;
  if (!(m & mask::kThu)) s.thu = kNoValue;
  return s;
}

// taille d'entête attendue (40 + JSON, arrondi à 8)
uint64_t Align(const HbjHeader& h) { return (kHeaderFixed + h.json.size() + 7) / 8 * 8; }

// ---------------------------------------------------------------- 1. aller-retour
int TestRoundTrip(const fs::path& dir, uint32_t m, uint16_t wantSize, const char* name) {
  const std::string f = U8(dir / name);
  const HbjHeader h = SampleHeader(m);
  std::vector<Sounding> in;
  for (int i = 0; i < 64; ++i) in.push_back(Sample(i));
  std::string err;
  {
    HbjWriter w;
    CHECK(w.create(f, h, err));
    CHECK(w.header().recordSize == wantSize);
    CHECK(w.header().headerSize % 8 == 0 && w.header().headerSize >= kHeaderFixed + h.json.size());
    CHECK(w.append(in.data(), 10, err));  // par lots
    CHECK(w.append(in.data() + 10, in.size() - 10, err));
    CHECK(w.flush(err));
    CHECK(w.count() == in.size());
    CHECK(w.close(err));
  }
  CHECK(fs::file_size(P(f)) == Align(h) + in.size() * wantSize);
  HbjReader r;
  CHECK(r.open(f, err));
  CHECK(r.header().version == 1 && r.header().recordSize == wantSize && r.header().fieldMask == m);
  CHECK(r.header().simulated && r.header().zrefDatum && r.header().session == h.session);
  CHECK(r.header().json == h.json);
  CHECK(r.count() == in.size());
  std::vector<Sounding> got;
  CHECK(r.read(0, 1000, got, err));  // demande plus que le fichier : rend ce qui existe
  CHECK(got.size() == in.size());
  for (size_t i = 0; i < in.size(); ++i) {
    if (!Same(got[i], Expected(in[i], m))) {
      Print("lue    ", got[i]);
      Print("attendue", Expected(in[i], m));
    }
    CHECK(Same(got[i], Expected(in[i], m)));
  }
  Sounding one;
  CHECK(r.read(63, one, err) && Same(one, Expected(in[63], m)));
  CHECK(!r.read(64, one, err) && !err.empty());  // hors du journal
  CHECK(r.read(60, 10, got, err) && got.size() == 4);
  CHECK(r.read(64, 10, got, err) && got.empty());
  std::printf("aller-retour %u octets (masque 0x%02x) : OK\n", wantSize, m);
  return 0;
}

// ---------------------------------------------------------------- 2. octets du format (petit-boutien)
int TestBytes() {
  Sounding s;
  s.t_us = 0x0102030405060708LL;
  s.lat = 1.0;    // 0x3FF0000000000000
  s.lon = -2.0;   // 0xC000000000000000
  s.z = 1.5f;     // 0x3FC00000
  s.tvu = 0.25f;  // 0x3E800000
  s.state = SoundingState::Rejected;
  s.simulated = true;
  s.edited = true;
  s.stream = 0xABC;
  s.fix = 0x9;
  s.bi = -1.0f;   // 0xBF800000
  s.e1 = 2.0f;    // 0x40000000
  s.e2 = kNoValue;
  s.f_khz = 0x1234;
  s.chan = 5;
  uint8_t rec[52];
  EncodeRecord(s, mask::kAll & ~mask::kE2, 52, rec);
  const uint8_t want[52] = {
      0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,  // t
      0, 0, 0, 0, 0, 0, 0xF0, 0x3F,                    // lat
      0, 0, 0, 0, 0, 0, 0x00, 0xC0,                    // lon
      0x00, 0x00, 0xC0, 0x3F,                          // z
      0x00, 0x00, 0x80, 0x3E,                          // tvu
      0x26, 0x00,                                      // qualité : rejeté (2) + simulé (4) + édité (32)
      0xBC, 0x9A,                                      // flux 0xABC, fix 9 dans les 4 bits hauts
      0x00, 0x00, 0x80, 0xBF,                          // bi
      0x00, 0x00, 0x00, 0x40,                          // e1
      0x00, 0x00, 0xC0, 0x7F,                          // e2 hors masque : NaN
      0x34, 0x12,                                      // f_khz
      0x05, 0x00};                                     // voie, réservé
  CHECK(std::memcmp(rec, want, 52) == 0);
  // bits réservés de la qualité et octet réservé ignorés à la lecture
  rec[33] = 0xFF;
  rec[32] |= 0xC0;
  rec[51] = 0x77;
  Sounding back;
  DecodeRecord(rec, mask::kAll, 52, back);
  CHECK(back.state == SoundingState::Rejected && back.simulated && back.edited && !back.replay && !back.deadReckoning);
  CHECK(back.stream == 0xABC && back.fix == 9 && back.chan == 5 && back.f_khz == 0x1234);
  CHECK(std::isnan(back.e2));
  // masque : fix et voie absents même si leurs octets existent
  DecodeRecord(rec, mask::kAll & ~(mask::kFix | mask::kChan), 52, back);
  CHECK(back.fix == kFixUnknown && back.chan == kChanUnknown && back.stream == 0xABC);
  // enregistrement de 36 octets : pas d'extension
  DecodeRecord(rec, mask::kAll, 36, back);
  CHECK(std::isnan(back.bi) && back.f_khz == kFkhzUnknown && back.chan == kChanUnknown && back.fix == 9);
  CHECK(std::isnan(back.thu));
  // thu (contrat C2 v0.13) : octets 52 à 55, enregistrement de 56 octets
  s.thu = 0.25f;  // 0x3E800000
  uint8_t rec56[56];
  EncodeRecord(s, mask::kAll, 56, rec56);
  const uint8_t wantThu[4] = {0x00, 0x00, 0x80, 0x3E};
  CHECK(std::memcmp(rec56 + 52, wantThu, 4) == 0);
  DecodeRecord(rec56, mask::kAll, 56, back);
  CHECK(back.thu == 0.25f);
  DecodeRecord(rec56, kMaskV012, 56, back);  // bit thu à 0 : inconnue malgré les octets
  CHECK(std::isnan(back.thu));
  DecodeRecord(rec56, mask::kAll, 52, back);  // enregistrement de 52 octets : pas de thu
  CHECK(std::isnan(back.thu));
  EncodeRecord(s, kMaskV012, 56, rec56);
  const uint8_t nanThu[4] = {0x00, 0x00, 0xC0, 0x7F};
  CHECK(std::memcmp(rec56 + 52, nanThu, 4) == 0);
  std::printf("octets du format (petit-boutien, bits de qualité, fix dans le flux, thu) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 3. limites et refus
int TestLimits(const fs::path& dir) {
  const std::string f = U8(dir / "limites.hbj");
  std::string err;
  HbjWriter w;
  CHECK(!w.create(f, SampleHeader(0x100), err) && !err.empty());  // bit réservé du masque
  CHECK(w.create(f, SampleHeader(mask::kFix), err));
  CHECK(w.header().recordSize == 36);
  Sounding ok = Sample(1), bad = Sample(2);
  ok.stream = 4095;
  ok.fix = 15;
  CHECK(w.append(&ok, 1, err));
  bad.stream = 4096;
  std::vector<Sounding> lot = {ok, bad, ok};
  CHECK(!w.append(lot, err) && err.find("4096") != std::string::npos);
  bad = ok;
  bad.fix = 16;
  lot = {ok, bad};
  CHECK(!w.append(lot, err) && err.find("16") != std::string::npos);
  bad.fix = kFixUnknown;  // fix absent alors que le masque l'annonce
  lot = {bad};
  CHECK(!w.append(lot, err));
  CHECK(w.count() == 1);  // les lots refusés n'ont rien écrit
  CHECK(w.close(err));
  CHECK(fs::file_size(P(f)) == Align(SampleHeader(mask::kFix)) + 36);
  // sans le bit fix, un code quelconque est accepté et relu absent
  CHECK(w.create(f, SampleHeader(0), err));
  bad.fix = 200;
  CHECK(w.append(&bad, 1, err));
  CHECK(w.close(err));
  HbjReader r;
  Sounding s;
  CHECK(r.open(f, err) && r.read(0, s, err) && s.fix == kFixUnknown && s.stream == 4095);
  r.close();
  // tailles d'entête : toujours un multiple de 8, quelle que soit la longueur du JSON
  for (size_t n = 0; n < 20; ++n) {
    HbjHeader h = SampleHeader(0);
    h.json = std::string(n, 'x');
    CHECK(w.create(f, h, err) && w.header().headerSize == (kHeaderFixed + n + 7) / 8 * 8);
    CHECK(w.close(err) && r.open(f, err) && r.header().json == h.json && r.count() == 0);
    r.close();
  }
  std::printf("limites (flux, fix, lots refusés, masque réservé, entête aligné) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 4. entêtes refusés
int ExpectRefused(const std::string& f, const char* why) {
  HbjReader r;
  std::string err;
  if (r.open(f, err)) { std::printf("ÉCHEC %s accepté\n", f.c_str()); return 1; }
  if (err.find(why) == std::string::npos) {
    std::printf("ÉCHEC message inattendu : %s (attendu : %s)\n", err.c_str(), why);
    return 1;
  }
  if (r.isOpen()) return 1;
  return 0;
}

int TestRefused(const fs::path& dir) {
  const std::string f = U8(dir / "refus.hbj");
  std::vector<uint8_t> b;
  CHECK(ReadAll(Data("ref_36.hbj"), b) && b.size() > 64);
  auto variant = [&](size_t off, std::vector<uint8_t> bytes, size_t cut = 0) {
    std::vector<uint8_t> c = b;
    for (size_t i = 0; i < bytes.size(); ++i) c[off + i] = bytes[i];
    if (cut) c.resize(cut);
    return WriteAll(f, c);
  };
  CHECK(variant(0, {'H', 'B', 'J', '2'}));
  CHECK(ExpectRefused(f, "signature") == 0);
  CHECK(variant(0, {}, 30));  // plus court que l'entête fixe
  CHECK(ExpectRefused(f, "signature") == 0);
  CHECK(variant(4, {0, 0}));  // version 0
  CHECK(ExpectRefused(f, "version de format 0 inconnue") == 0);
  CHECK(variant(4, {0xFF, 0xFF}));
  CHECK(ExpectRefused(f, "version de format 65535 inconnue") == 0);
  CHECK(variant(6, {35, 0}));
  CHECK(ExpectRefused(f, "taille d'enregistrement 35") == 0);
  const uint32_t hs = b[8] | (b[9] << 8);
  CHECK(variant(8, {static_cast<uint8_t>(hs + 4), static_cast<uint8_t>((hs + 4) >> 8)}));  // pas multiple de 8
  CHECK(ExpectRefused(f, "taille d'entête") == 0);
  CHECK(variant(8, {32, 0}));  // plus petit que 40 + JSON
  CHECK(ExpectRefused(f, "taille d'entête") == 0);
  CHECK(variant(8, {0, 0, 0, 1}));  // plus grand que le fichier
  CHECK(ExpectRefused(f, "taille d'entête") == 0);
  // fichiers de référence refusés (fabriqués par tools/make_refdata.py)
  CHECK(ExpectRefused(Data("ref_32.hbj"), "taille d'enregistrement 32 trop petite") == 0);
  CHECK(ExpectRefused(Data("ref_v2.hbj"), "version de format 2 inconnue (seule la version 1 est lue)") == 0);
  HbjReader r;
  std::string err;
  CHECK(!r.open(U8(dir / P(u8"absent é.hbj")), err) && !err.empty());
  std::printf("entêtes refusés (signature, version G3, tailles) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 5. fichiers de référence (tools/hbj.py)
int TestReference(const fs::path& dir) {
  struct Ref { const char* hbj; const char* csv; uint16_t rs; uint32_t m; uint64_t n; };
  const Ref refs[] = {{"ref_36.hbj", "ref_36.csv", 36, 0, 300},
                      {"ref_52.hbj", "ref_52.csv", 52, kMaskV012, 300},
                      {"ref_tronque.hbj", "ref_tronque.csv", 36, 0, 39},
                      {"ref_60.hbj", "ref_60.csv", 60, kMaskV012, 40},
                      {"ref_masque.hbj", "ref_masque.csv", 52, kMaskV012 & ~mask::kTvu, 40},
                      {"ref_56.hbj", "ref_56.csv", 56, mask::kAll, 300}};
  std::string err;
  for (const Ref& x : refs) {
    HbjReader r;
    CHECK(r.open(Data(x.hbj), err));
    CHECK(r.header().recordSize == x.rs && r.header().fieldMask == x.m && r.count() == x.n);
    CHECK(r.header().simulated && !r.header().zrefDatum);
    CHECK(r.header().json.rfind(R"({"hb_version":)", 0) == 0);
    CHECK(r.header().session[0] == 0x3f && r.header().session[15] == 0xb1);
    CHECK(CompareFile(Data(x.hbj), Data(x.csv), false) == 0);
  }
  // le C++ écrit les mêmes octets que tools/hbj.py pour le même contenu
  for (const Ref& x : {refs[0], refs[1], refs[5]}) {
    HbjReader r;
    CHECK(r.open(Data(x.hbj), err));
    std::vector<Sounding> ss;
    CHECK(r.read(0, static_cast<size_t>(r.count()), ss, err));
    const std::string f = U8(dir / (std::string("cpp_") + x.hbj));
    HbjWriter w;
    CHECK(w.create(f, r.header(), err) && w.append(ss, err) && w.close(err));
    std::vector<uint8_t> a, b;
    CHECK(ReadAll(f, a) && ReadAll(Data(x.hbj), b));
    CHECK(a == b);
  }
  // toutes les sondes de la vérité terrain sont marquées simulées ; 5 « douteux » (outlier HydroSim)
  HbjReader r;
  std::vector<Sounding> ss;
  CHECK(r.open(Data("ref_36.hbj"), err) && r.read(0, 300, ss, err));
  int doubtful = 0, simulated = 0;
  for (const auto& s : ss) {
    doubtful += s.state == SoundingState::Doubtful;
    simulated += s.simulated;
  }
  CHECK(simulated == 300 && doubtful == 5);
  std::printf("fichiers de référence Python (36, 52, tronqué, 60 octets, masque partiel, 56 avec thu) : OK ; "
              "octets identiques à l'écriture\n");
  return 0;
}

// ---------------------------------------------------------------- 6. journal en cours d'écriture
int TestLive(const fs::path& dir) {
  const std::string f = U8(dir / "direct.hbj");
  std::string err;
  HbjWriter w;
  CHECK(w.create(f, SampleHeader(mask::kAll), err));
  HbjReader r;
  CHECK(r.open(f, err) && r.count() == 0);
  for (int k = 1; k <= 3; ++k) {
    std::vector<Sounding> lot;
    for (int i = 0; i < 5; ++i) lot.push_back(Sample(k * 10 + i));
    CHECK(w.append(lot, err) && w.flush(err));
    CHECK(r.refresh() == static_cast<uint64_t>(5 * k));
    Sounding last;
    CHECK(r.read(r.count() - 1, last, err) && Same(last, Sample(k * 10 + 4)));
  }
  CHECK(w.close(err));
  // un enregistrement incomplet en fin de fichier (arrêt brutal) n'est pas compté
  {
    std::FILE* a = bathycore::util::OpenUtf8(f, "ab");
    CHECK(a != nullptr);
    const char part[20] = {};
    CHECK(std::fwrite(part, 1, sizeof part, a) == sizeof part);
    CHECK(std::fclose(a) == 0);
  }
  CHECK(r.refresh() == 15);
  std::printf("journal en cours d'écriture (refresh, enregistrement incomplet ignoré) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 7. ordre par flux (G5)
Sounding At(uint16_t stream, int64_t t) {
  Sounding s = Sample(0);
  s.stream = stream;
  s.t_us = t;
  return s;
}

int TestOrder(const fs::path& dir) {
  const std::string f = U8(dir / "ordre.hbj");
  std::string err;
  HbjWriter w;
  CHECK(w.create(f, SampleHeader(0), err));
  CHECK(!w.lastTime(0) && !w.lastTime(4095));
  // égalité acceptée, flux entremêlés acceptés (le flux 2 peut être « en retard » sur le flux 1)
  std::vector<Sounding> lot = {At(1, 100), At(1, 100), At(2, 50), At(1, 120), At(2, 50), At(2, 60)};
  CHECK(w.append(lot, err));
  CHECK(w.lastTime(1) == 120 && w.lastTime(2) == 60 && !w.lastTime(3));
  CHECK(w.flush(err));
  const uint64_t size = fs::file_size(P(f));
  // recul dans un lot : refusé en entier, message détaillé
  lot = {At(3, 10), At(1, 130), At(1, 125)};
  CHECK(!w.append(lot, err));
  CHECK(err == u8"flux 1 : sonde 2 du lot à t = 125 µs, antérieure à la précédente du même flux (t = 130 µs)");
  CHECK(!w.lastTime(3) && w.lastTime(1) == 120);  // rien retenu du lot refusé
  // recul d'un lot au suivant (par rapport à la dernière sonde écrite du flux)
  lot = {At(2, 70), At(1, 119)};
  CHECK(!w.append(lot, err));
  CHECK(err == u8"flux 1 : sonde 1 du lot à t = 119 µs, antérieure à la précédente du même flux (t = 120 µs)");
  CHECK(w.count() == 6);
  CHECK(w.flush(err) && fs::file_size(P(f)) == size);  // fichier inchangé après les refus
  // l'appelant filtre avec lastTime puis écrit le reste
  lot = {At(1, 119), At(1, 121), At(2, 59), At(2, 61)};
  std::vector<Sounding> keep;
  int refused = 0;
  for (const auto& s : lot) {
    const auto lt = w.lastTime(s.stream);
    if (lt && s.t_us < *lt) { ++refused; continue; }
    keep.push_back(s);
  }
  CHECK(refused == 2 && w.append(keep, err) && w.count() == 8 && w.lastTime(1) == 121 && w.lastTime(2) == 61);
  CHECK(w.close(err));
  // un nouveau journal repart de zéro
  CHECK(w.create(f, SampleHeader(0), err) && !w.lastTime(1));
  CHECK(w.append(lot.data(), 1, err) && w.close(err));
  // le lecteur ne contrôle pas l'ordre : un fichier aux sondes en ordre décroissant (écrit hors de
  // HbjWriter, comme les .hbj de v0.1.0 tirés de la vérité terrain non triée) est lu tel quel
  {
    std::FILE* a = bathycore::util::OpenUtf8(f, "ab");
    CHECK(a != nullptr);
    uint8_t rec[36];
    for (int64_t t : {300, 200, 100}) {
      EncodeRecord(At(1, t), 0, 36, rec);
      CHECK(std::fwrite(rec, 1, sizeof rec, a) == sizeof rec);
    }
    CHECK(std::fclose(a) == 0);
  }
  HbjReader r;
  std::vector<Sounding> ss;
  CHECK(r.open(f, err) && r.read(0, 10, ss, err) && ss.size() == 4);
  CHECK(ss[1].t_us == 300 && ss[3].t_us == 100);
  std::printf("ordre par flux (égalité, entremêlés, reculs refusés sans écriture, lastTime) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 8. champ absent (G4)
int TestAbsent(const fs::path& dir) {
  const std::string f = U8(dir / "absent.hbj");
  std::string err;
  HbjWriter w;
  CHECK(w.create(f, SampleHeader(mask::kAll), err));
  Sounding s = Sample(5);
  s.fix = 7;
  s.chan = 3;
  CHECK(w.append(&s, 1, err) && w.close(err));
  std::vector<uint8_t> b;
  CHECK(ReadAll(f, b));
  const uint32_t m = mask::kAll & ~(mask::kFix | mask::kChan);  // bits fix et chan mis à 0, octets gardés
  for (int i = 0; i < 4; ++i) b[12 + i] = static_cast<uint8_t>(m >> (8 * i));
  const uint32_t hs = b[8] | (b[9] << 8) | (b[10] << 16) | (static_cast<uint32_t>(b[11]) << 24);
  CHECK((b[hs + 35] >> 4) == 7 && b[hs + 50] == 3);  // les octets portent bien 7 et 3
  CHECK(WriteAll(f, b));
  HbjReader r;
  Sounding got;
  CHECK(r.open(f, err) && r.read(0, got, err));
  CHECK(got.fix == kFixUnknown && got.fix == 255 && got.chan == kChanUnknown && got.chan == 255);
  CHECK(got.stream == s.stream && SameF(got.bi, s.bi) && got.f_khz == s.f_khz);  // le reste intact
  // tous les bits facultatifs à 0 : NaN, f_khz 0, fix et chan 255
  for (int i = 0; i < 4; ++i) b[12 + i] = 0;
  CHECK(WriteAll(f, b));
  r.close();
  CHECK(r.open(f, err) && r.read(0, got, err));
  CHECK(std::isnan(got.tvu) && std::isnan(got.bi) && std::isnan(got.e1) && std::isnan(got.e2));
  CHECK(std::isnan(got.thu));
  CHECK(got.f_khz == 0 && got.fix == 255 && got.chan == 255);
  std::printf("champ absent (fix et chan à 255 quels que soient les octets) : OK\n");
  return 0;
}

// ---------------------------------------------------------------- 9. chemin accentué
int TestAccents(const fs::path& dir) {
  const fs::path sub = dir / P(u8"Données été");
  std::error_code ec;
  fs::create_directories(sub, ec);
  CHECK(!ec);
  const std::string f = U8(sub / P(u8"journal_été.hbj"));
  std::string err;
  HbjWriter w;
  CHECK(w.create(f, SampleHeader(mask::kAll), err));
  std::vector<Sounding> lot = {Sample(1), Sample(2), Sample(3)};
  CHECK(w.append(lot, err) && w.close(err));
  CHECK(fs::exists(sub / P(u8"journal_été.hbj")));
  HbjReader r;
  Sounding s;
  CHECK(r.open(f, err) && r.count() == 3 && r.read(2, s, err) && Same(s, Sample(3)));
  CHECK(r.header().json.find(u8"été") != std::string::npos);
  std::printf("chemin accentué (%s) : OK\n", U8(sub.filename()).c_str());
  return 0;
}

// ---------------------------------------------------------------- outils de lecture croisée
int WriteFromCsv(const std::vector<std::string>& a) {
  if (a.size() < 4) return 2;
  HbjHeader h;
  size_t lot = 0;  // 0 : un seul lot
  for (size_t i = 4; i < a.size(); ++i) {
    if (a[i] == "--lot" && i + 1 < a.size()) lot = std::strtoul(a[++i].c_str(), nullptr, 10);
    else if (a[i] == "--mask" && i + 1 < a.size()) h.fieldMask = static_cast<uint32_t>(std::strtoul(a[++i].c_str(), nullptr, 0));
    else if (a[i] == "--simulated") h.simulated = true;
    else if (a[i] == "--datum") h.zrefDatum = true;
    else if (a[i] == "--json" && i + 1 < a.size()) h.json = a[++i];
    else return 2;
  }
  std::string err;
  std::vector<Sounding> ss;
  HbjWriter w;
  if (!ReadCsv(a[2], ss, err) || !w.create(a[3], h, err)) {
    std::printf("ÉCHEC %s\n", err.c_str());
    return 1;
  }
  const size_t step = lot ? lot : (ss.empty() ? 1 : ss.size());
  for (size_t k = 0; k < ss.size(); k += step) {
    if (!w.append(ss.data() + k, std::min(step, ss.size() - k), err)) {
      std::printf("ÉCHEC %s\n", err.c_str());
      return 1;
    }
  }
  if (!w.close(err)) {
    std::printf("ÉCHEC %s\n", err.c_str());
    return 1;
  }
  std::printf("%zu sondes écrites dans %s\n", ss.size(), a[3].c_str());
  return 0;
}

int Run(const std::vector<std::string>& args) {
  if (args.size() >= 4 && args[1] == "--compare") return CompareFile(args[2], args[3], true);
  if (args.size() >= 4 && args[1] == "--write") return WriteFromCsv(args);
  fs::path dir = fs::current_path() / "bc_test_model";
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--dir" && i + 1 < args.size()) dir = P(args[++i]);
    else {
      std::printf("usage : test_model [--dir <dossier>] | --compare <f.hbj> <f.csv> | --write <f.csv> <f.hbj> [...]\n");
      return 2;
    }
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  int fail = TestBytes();
  if (!fail) fail = TestRoundTrip(dir, 0, 36, "rt_36.hbj");
  if (!fail) fail = TestRoundTrip(dir, mask::kTvu | mask::kFix, 36, "rt_36_tvu_fix.hbj");
  if (!fail) fail = TestRoundTrip(dir, kMaskV012, 52, "rt_52.hbj");
  if (!fail) fail = TestRoundTrip(dir, mask::kBi | mask::kChan, 52, "rt_52_partiel.hbj");
  if (!fail) fail = TestRoundTrip(dir, mask::kAll, 56, "rt_56.hbj");
  if (!fail) fail = TestRoundTrip(dir, mask::kFix | mask::kThu, 56, "rt_56_thu_fix.hbj");
  if (!fail) fail = TestLimits(dir);
  if (!fail) fail = TestRefused(dir);
  if (!fail) fail = TestReference(dir);
  if (!fail) fail = TestLive(dir);
  if (!fail) fail = TestOrder(dir);
  if (!fail) fail = TestAbsent(dir);
  if (!fail) fail = TestAccents(dir);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais model réussis\n");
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
