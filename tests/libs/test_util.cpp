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

// Essais de bathycore::util :
//  1. chemins UTF-8 (dossier « Données été », nom accentué) : écriture, relecture, taille, absent ;
//  2. nombres (indépendants de la locale), JSON, SHA-256 (vecteurs FIPS 180-4, fichier accentué) ;
//  3. --gros : fichier de 4 Gio + 64 Mio, repères relus au-delà de 2 et de 4 Gio (positions 64 bits,
//     y compris sur les plateformes 32 bits).
// Usage : test_util [--dir <dossier temporaire>] [--gros]
// Fichiers temporaires effacés à la fin si tout a réussi, gardés sinon.

#include "bathycore/util/FileOpen.h"
#include "bathycore/util/Json.h"
#include "bathycore/util/Number.h"
#include "bathycore/util/Sha256.h"

#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#define CHECK(c) do { if (!(c)) { std::printf("ÉCHEC %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

namespace fs = std::filesystem;
using namespace bathycore::util;

namespace {

fs::path P(const std::string& u8) { return fs::u8path(u8); }
std::string U8(const fs::path& p) { return p.u8string(); }

int TestAccents(const fs::path& dir) {
  const fs::path sub = dir / P(u8"Données été");
  std::error_code ec;
  fs::create_directories(sub, ec);
  CHECK(!ec);
  const std::string text = u8"Données été — crème brûlée";
  const std::string f = U8(sub / P(u8"crème brûlée.txt"));
  std::FILE* w = OpenUtf8(f, "wb");
  CHECK(w != nullptr);
  CHECK(std::fwrite(text.data(), 1, text.size(), w) == text.size());
  CHECK(std::fclose(w) == 0);
  CHECK(fs::file_size(sub / P(u8"crème brûlée.txt")) == text.size());

  std::FILE* r = OpenUtf8(f, "rb");
  CHECK(r != nullptr);
  CHECK(Seek64(r, 0, SEEK_END) == 0);
  CHECK(Tell64(r) == static_cast<int64_t>(text.size()));
  CHECK(Seek64(r, 9, SEEK_SET) == 0);  // après « Données » (8 octets en UTF-8) et l'espace
  char buf[64] = {};
  CHECK(std::fread(buf, 1, 3, r) == 3);
  CHECK(std::string(buf, 3) == u8"ét");  // « ét »
  CHECK(Tell64(r) == 12);
  CHECK(std::fclose(r) == 0);

  CHECK(OpenUtf8(U8(sub / P(u8"absent é.txt")), "rb") == nullptr);
  std::printf("chemin accentué (%s) : OK\n", U8(sub.filename()).c_str());
  return 0;
}

int TestNumber() {
  double v = 0;
  CHECK(ParseNumber("12.5", '.', v) && v == 12.5);
  CHECK(ParseNumber("-3e2", '.', v) && v == -300);
  CHECK(ParseNumber("  +0.125 ", '.', v) && v == 0.125);
  CHECK(ParseNumber("1,5", ',', v) && v == 1.5);
  CHECK(ParseNumber("48.3904567", '.', v) && v == 48.3904567);
  CHECK(!ParseNumber("", '.', v) && !ParseNumber("abc", '.', v) && !ParseNumber("1.5x", '.', v));
  CHECK(!ParseNumber("1,5", '.', v));  // « 1 » puis « 5 » : refusé
  CHECK(!ParseNumber("1e999", '.', v));  // non fini
  // locale à virgule décimale (si le système la fournit) : le résultat ne change pas
  const char* loc = std::setlocale(LC_NUMERIC, "fr_FR.UTF-8");
  if (!loc) loc = std::setlocale(LC_NUMERIC, "French_France.1252");
  CHECK(ParseNumber("2.25", '.', v) && v == 2.25);
  std::setlocale(LC_NUMERIC, "C");
  std::printf("nombres : OK%s\n", loc ? " (locale française comprise)" : "");
  return 0;
}

int TestJson() {
  Json j;
  std::string err;
  CHECK(Json::Parse("\xEF\xBB\xBF{\"a\":[1,2.5,-3e2],\"b\":{\"c\":\"\\u00e9\\n\",\"d\":true,\"e\":null},"
                    "\"n\":\"42\",\"s\":\"\\ud83c\\udf0a\"}", j, err));
  CHECK(j.isObject() && j["a"].isArray() && j["a"].size() == 3 && j["a"][1].num() == 2.5);
  CHECK(j["a"][2].integer() == -300 && j["a"][7].isNull());
  CHECK(j["b"]["c"].str() == u8"é\n" && j["b"]["d"].boolean() && j["b"]["e"].isNull());
  CHECK(j["n"].num() == 42 && j["n"].str() == "42" && j["a"][size_t(0)].str() == "1" && j["a"][1].str() == "2.5");
  CHECK(j["s"].str() == "\xF0\x9F\x8C\x8A");  // paire de substitution -> U+1F30A
  CHECK(!j.has("x") && j["x"]["y"].isNull() && j["x"].num(7) == 7 && j.members().size() == 4);
  CHECK(!Json::Parse("{\"a\":}", j, err) && !err.empty());
  CHECK(!Json::Parse("[1,2", j, err) && !Json::Parse("{} x", j, err) && !Json::Parse("\"abc", j, err));
  CHECK(!Json::Parse("[1.2.3]", j, err) && !Json::Parse("\"\\q\"", j, err));
  CHECK(!Json::Parse(std::string(66, '[') + std::string(66, ']'), j, err));  // plus de 65 niveaux
  CHECK(Json::Parse(std::string(65, '[') + std::string(65, ']'), j, err));
  std::printf("JSON : OK\n");
  return 0;
}

int TestSha(const fs::path& dir) {
  CHECK(Sha256::OfString("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Sha256::OfString("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(Sha256::OfString(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
  CHECK(Sha256::OfString("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  // par morceaux de tailles variées = d'un coup (1 000 000 « a », vecteur FIPS)
  Sha256 h;
  const std::string a(1000, 'a');
  for (int i = 0; i < 1000; ++i) h.update(a.data(), a.size());
  CHECK(h.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  const std::string f = U8(dir / P(u8"empreinte é.bin"));
  std::FILE* w = OpenUtf8(f, "wb");
  CHECK(w != nullptr);
  for (int i = 0; i < 1000; ++i) CHECK(std::fwrite(a.data(), 1, a.size(), w) == a.size());
  CHECK(std::fclose(w) == 0);
  CHECK(Sha256::OfFile(f) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(Sha256::OfFile(U8(dir / P(u8"absent é.bin"))).empty());
  std::printf("SHA-256 : OK\n");
  return 0;
}

int TestBig(const fs::path& dir) {
  const auto t0 = std::chrono::steady_clock::now();
  const std::string f = U8(dir / "gros.bin");
  constexpr uint32_t kBlock = 1u << 20;
  constexpr uint32_t kBlocks = 4096 + 64;  // 4 Gio + 64 Mio
  {
    std::FILE* w = OpenUtf8(f, "wb");
    CHECK(w != nullptr);
    std::vector<unsigned char> buf(kBlock, 0x5A);
    for (uint32_t b = 0; b < kBlocks; ++b) {
      std::memcpy(buf.data(), &b, sizeof b);  // numéro du bloc en tête
      CHECK(std::fwrite(buf.data(), 1, buf.size(), w) == buf.size());
    }
    CHECK(Tell64(w) == static_cast<int64_t>(kBlocks) * kBlock);
    CHECK(std::fclose(w) == 0);
  }
  std::FILE* r = OpenUtf8(f, "rb");
  CHECK(r != nullptr);
  CHECK(Seek64(r, 0, SEEK_END) == 0);
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks) * kBlock);
  // repères : juste avant / après 2 Gio et 4 Gio, et le dernier bloc
  for (uint32_t b : {2047u, 2048u, 2049u, 4095u, 4096u, 4097u, kBlocks - 1}) {
    const int64_t off = static_cast<int64_t>(b) * kBlock;
    CHECK(Seek64(r, off, SEEK_SET) == 0);
    CHECK(Tell64(r) == off);
    uint32_t got = 0;
    CHECK(std::fread(&got, 1, sizeof got, r) == sizeof got);
    CHECK(got == b);
  }
  CHECK(Seek64(r, -4, SEEK_END) == 0);  // déplacement relatif à la fin
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks) * kBlock - 4);
  CHECK(Seek64(r, -static_cast<int64_t>(kBlock) * 2048, SEEK_CUR) == 0);  // recul de 2 Gio
  CHECK(Tell64(r) == static_cast<int64_t>(kBlocks - 2048) * kBlock - 4);
  CHECK(std::fclose(r) == 0);
  std::error_code ec;
  fs::remove(P(f), ec);
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("fichier > 4 Gio (%u Mio) : OK (%.0f s)\n", kBlocks, s);
  return 0;
}

int Run(const std::vector<std::string>& args) {
  fs::path dir = fs::current_path() / "bc_test_util";
  bool big = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--gros") big = true;
    else if (args[i] == "--dir" && i + 1 < args.size()) dir = P(args[++i]);
    else {
      std::printf("usage : test_util [--dir <dossier>] [--gros]\n");
      return 2;
    }
  }
  {  // std::mutex avec la msvcp140.dll d'OpenCPN (_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR, D10)
    std::mutex m;
    std::lock_guard<std::mutex> lock(m);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  CHECK(!ec);
  int fail = TestAccents(dir);
  if (!fail) fail = TestNumber();
  if (!fail) fail = TestJson();
  if (!fail) fail = TestSha(dir);
  if (!fail && big) fail = TestBig(dir);
  if (fail) {
    std::printf("ÉCHEC : fichiers gardés dans %s\n", U8(dir).c_str());
    return 1;
  }
  fs::remove_all(dir, ec);
  std::printf("tous les essais util réussis%s\n", big ? " (fichier > 4 Gio compris)" : "");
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
