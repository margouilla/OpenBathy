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

// Essai de cohabitation des plugins (D13), comme OpenCPN qui charge plusieurs plugins :
//  1. charge, si fourni, un plugin C lié à la vraie zlib du système, puis le « plugin » B (faux miniz / zlib /
//     LZMA exportés, RTLD_GLOBAL : ses noms passent avant ceux des plugins chargés ensuite) ;
//  2. charge le plugin A (bathycore::util) et lance son essai : il doit utiliser son propre miniz ;
//  3. vérifie que A n'exporte aucun symbole de miniz ni du SDK LZMA, et que B n'a jamais été appelé.
// Usage : test_plugin_host <plugin_a> <plugin_b> <archive.zip> <archive.7z> [plugin_c]
#include <cstdio>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

#if defined(_WIN32)
using Lib = HMODULE;
std::wstring W(const char* s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
  return w;
}
Lib Load(const char* p, bool) { return LoadLibraryW(W(p).c_str()); }
void* Sym(Lib l, const char* n) { return reinterpret_cast<void*>(GetProcAddress(l, n)); }
std::string Err() { return "erreur Windows " + std::to_string(GetLastError()); }
#else
using Lib = void*;
Lib Load(const char* p, bool global) { return dlopen(p, RTLD_NOW | (global ? RTLD_GLOBAL : RTLD_LOCAL)); }
void* Sym(Lib l, const char* n) { return dlsym(l, n); }
std::string Err() {
  const char* e = dlerror();
  return e ? e : "?";
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("usage : test_plugin_host <plugin_a> <plugin_b> <archive.zip> <archive.7z> [plugin_c]\n");
    return 2;
  }
  if (argc > 5) {
    Lib c = Load(argv[5], true);
    if (!c) {
      std::printf("ÉCHEC : chargement du plugin C (zlib) : %s\n", Err().c_str());
      return 1;
    }
    using CheckC = int (*)();
    CheckC cc = reinterpret_cast<CheckC>(Sym(c, "bc_plugin_c_check"));
    if (!cc || cc() != 0) {
      std::printf("ÉCHEC : le plugin C (zlib du système) ne marche pas\n");
      return 1;
    }
  }
  Lib b = Load(argv[2], true);
  if (!b) {
    std::printf("ÉCHEC : chargement du plugin B : %s\n", Err().c_str());
    return 1;
  }
  Lib a = Load(argv[1], false);
  if (!a) {
    std::printf("ÉCHEC : chargement du plugin A : %s\n", Err().c_str());
    return 1;
  }
  using Check = int (*)(const char*, const char*);
  Check check = reinterpret_cast<Check>(Sym(a, "bc_plugin_a_check"));
  if (!check) {
    std::printf("ÉCHEC : bc_plugin_a_check introuvable\n");
    return 1;
  }
  const int r = check(argv[3], argv[4]);
  if (r != 0) {
    std::printf("ÉCHEC : essai du plugin A, étape %d (collision de symboles ?)\n", r);
    return 1;
  }
  int visible = 0;
  for (const char* n : {"mz_uncompress", "mz_compress2", "mz_crc32", "tinfl_decompress", "tdefl_compress",
                        "uncompress", "crc32", "SzArEx_Open", "SzArEx_Extract", "CrcGenerateTable",
                        "LzmaDec_DecodeToDic", "Lzma2Dec_DecodeToDic"}) {
#if !defined(_WIN32)
    // dlsym cherche aussi dans les dépendances de A ; on ne compte que les symboles définis par A
    void* s = Sym(a, n);
    Dl_info info{};
    if (s && dladdr(s, &info) && info.dli_fname && std::string(info.dli_fname).find(argv[1]) != std::string::npos) {
#else
    if (Sym(a, n)) {
#endif
      std::printf("ÉCHEC : le plugin A exporte %s\n", n);
      ++visible;
    }
  }
  using Calls = int (*)();
  Calls calls = reinterpret_cast<Calls>(Sym(b, "bc_plugin_b_calls"));
  if (!calls || calls() != 0) {
    std::printf("ÉCHEC : les fausses fonctions du plugin B ont été appelées\n");
    return 1;
  }
  if (visible) return 1;
  std::printf("cohabitation des plugins : OK (%s)\n", argc > 5 ? "faux miniz exporté + vraie zlib" : "faux miniz exporté");
  return 0;
}
