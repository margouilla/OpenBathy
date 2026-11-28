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

// Essai de cohabitation (D13) : « plugin » qui embarque bathycore::util (donc miniz et le SDK LZMA de deps/) et
// bathycore::model. Il n'exporte que bc_plugin_a_check ; aucun symbole de bathycore, de miniz ni du SDK LZMA ne
// doit être visible (essais « plugins » et « exports »).
#include <cstdio>
#include <string>
#include <vector>

#include "bathycore/util/Archive.h"
#include "bathycore/model/Hbj.h"
#include "bathycore/util/Zlib.h"

#if defined(_WIN32)
#define BC_EXPORT extern "C" __declspec(dllexport)
#else
#define BC_EXPORT extern "C" __attribute__((visibility("default")))
#endif

// 0 si la compression et la lecture d'archives marchent ; sinon le numéro de l'étape en échec
BC_EXPORT int bc_plugin_a_check(const char* zip, const char* sevenZip) {
  using namespace bathycore::util;
  std::vector<uint8_t> d(100000), z, back;
  for (size_t i = 0; i < d.size(); ++i) d[i] = static_cast<uint8_t>(i % 251 < 100 ? 'a' + i % 7 : i % 13);
  if (!ZlibCompress(d.data(), d.size(), 6, z)) return 1;
  if (!ZlibInflate(z.data(), z.size(), back, 0, true) || back != d) return 2;
  std::vector<uint8_t> exact(d.size());
  if (!ZlibUncompress(z.data(), z.size(), exact.data(), exact.size()) || exact != d) return 3;
  if (Crc32(0, "123456789", 9) != 0xCBF43926u) return 4;
  for (const char* a : {zip, sevenZip}) {
    std::vector<ArchiveEntry> list;
    std::string err;
    if (!ListArchive(a, list, err) || list.size() < 5) return 5;
  }
  // model : un enregistrement .hbj écrit puis relu
  bathycore::model::Sounding s, r;
  s.t_us = 1764331200000000;
  s.lat = 48.39;
  s.lon = -4.48;
  s.z = 12.5f;
  s.simulated = true;
  uint8_t rec[bathycore::model::kRecordBase] = {};
  bathycore::model::EncodeRecord(s, 0, bathycore::model::kRecordBase, rec);
  bathycore::model::DecodeRecord(rec, 0, bathycore::model::kRecordBase, r);
  if (r.t_us != s.t_us || r.z != s.z || !r.simulated) return 6;
  return 0;
}
