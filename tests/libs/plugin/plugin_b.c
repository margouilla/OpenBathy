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

// Essai de cohabitation (D13) : « autre plugin » qui exporte, sans les cacher, les noms de miniz et de zlib
// (mz_*, tinfl_*, tdefl_*, compress, uncompress, crc32…) et quelques noms du SDK LZMA. Ses versions sont
// fausses : elles renvoient une erreur. Si le plugin A les appelait au lieu des siennes (collision de
// symboles), son essai échouerait.
#include <stddef.h>

#if defined(_WIN32)
#define BC_EXPORT __declspec(dllexport)
#else
#define BC_EXPORT __attribute__((visibility("default")))
#endif

static int g_calls = 0;
#define FAKE(name) BC_EXPORT int name(void) { ++g_calls; return -99; }
FAKE(mz_compress)
FAKE(mz_compress2)
FAKE(mz_compressBound)
FAKE(mz_uncompress)
FAKE(mz_uncompress2)
FAKE(mz_crc32)
FAKE(mz_adler32)
FAKE(mz_inflate)
FAKE(mz_deflate)
FAKE(tinfl_decompress)
FAKE(tinfl_decompress_mem_to_heap)
FAKE(tinfl_decompress_mem_to_mem)
FAKE(tdefl_compress)
FAKE(tdefl_init)
FAKE(compress)
FAKE(compress2)
FAKE(compressBound)
FAKE(uncompress)
FAKE(crc32)
FAKE(adler32)
FAKE(inflate)
FAKE(deflate)
FAKE(SzArEx_Open)
FAKE(SzArEx_Extract)
FAKE(SzArEx_Init)
FAKE(CrcGenerateTable)
FAKE(LzmaDec_DecodeToDic)
FAKE(Lzma2Dec_DecodeToDic)

// nombre d'appels reçus par les fausses fonctions (0 attendu)
BC_EXPORT int bc_plugin_b_calls(void) { return g_calls; }
