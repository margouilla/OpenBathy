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

#include "bathycore/util/Zlib.h"

#include <algorithm>
#include <limits>

#include "miniz.h"

namespace bathycore::util {

namespace {

// Décompression complète en mémoire, tampon de sortie agrandi au besoin (même principe que
// tinfl_decompress_mem_to_heap, avec un std::vector).
// TINFL_FLAG_HAS_MORE_INPUT toujours mis : sans lui, tinfl complète l'entrée épuisée par des zéros, et un flux
// abîmé peut alors produire une sortie sans fin. Ici, un flux qui demande plus d'octets qu'il n'en a est refusé
// (comme l'ancien décodeur de PersonalDepth).
// Plafond de sortie : deflate ne peut pas dépasser 1032 octets par octet d'entrée (258 octets pour 2 bits) ;
// tinfl accepte des tables de Huffman dégénérées (code de longueur nulle) qui produiraient sans fin : un tel
// flux est refusé au plafond, aucun flux valide ne l'atteint.
bool Run(const uint8_t* src, size_t n, int flags, std::vector<uint8_t>& out, size_t expected) {
  flags |= TINFL_FLAG_HAS_MORE_INPUT;
  const size_t big = std::numeric_limits<size_t>::max();
  const size_t limit = n > (big - 1024) / 1032 ? big : n * 1032 + 1024;
  if (expected > limit) expected = limit;
  tinfl_decompressor d;
  tinfl_init(&d);
  out.resize(expected ? expected : std::min(limit, std::max<size_t>(4096, n < big / 4 ? n * 4 : n)));
  size_t inPos = 0, outPos = 0;
  for (;;) {
    size_t inBytes = n - inPos, outBytes = out.size() - outPos;
    const tinfl_status st =
        tinfl_decompress(&d, src + inPos, &inBytes, out.data(), out.data() + outPos, &outBytes,
                         flags | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    inPos += inBytes;
    outPos += outBytes;
    if (st == TINFL_STATUS_DONE) {
      out.resize(outPos);
      return true;
    }
    if (st != TINFL_STATUS_HAS_MORE_OUTPUT) break;
    if (out.size() >= limit) break;
    const size_t grow = std::max<size_t>(out.size(), 4096);
    out.resize(out.size() > limit - grow ? limit : out.size() + grow);
  }
  out.clear();
  return false;
}

}  // namespace

bool ZlibInflate(const uint8_t* src, size_t n, std::vector<uint8_t>& out, size_t expected, bool checkAdler) {
  out.clear();
  if (!src || n < 6) return false;
  const unsigned cmf = src[0], flg = src[1];
  if ((cmf & 0x0f) != 8 || ((cmf << 8) | flg) % 31 || (flg & 0x20)) return false;
  if (checkAdler) return Run(src, n, TINFL_FLAG_PARSE_ZLIB_HEADER, out, expected);
  return Run(src + 2, n - 6, 0, out, expected);  // deflate entre l'en-tête et l'adler32 final
}

bool ZlibUncompress(const uint8_t* src, size_t n, uint8_t* dst, size_t dstLen) {
  const size_t lim = static_cast<size_t>(std::numeric_limits<mz_ulong>::max());
  if (!src || n > lim || dstLen > lim || (!dst && dstLen)) return false;
  mz_ulong len = static_cast<mz_ulong>(dstLen);
  return mz_uncompress(dst, &len, src, static_cast<mz_ulong>(n)) == MZ_OK && len == dstLen;
}

bool ZlibCompress(const uint8_t* src, size_t n, int level, std::vector<uint8_t>& out) {
  out.clear();
  const size_t lim = static_cast<size_t>(std::numeric_limits<mz_ulong>::max());
  if ((!src && n) || n > lim / 2) return false;
  mz_ulong len = mz_compressBound(static_cast<mz_ulong>(n));
  out.resize(len);
  if (mz_compress2(out.data(), &len, src, static_cast<mz_ulong>(n), level) != MZ_OK) {
    out.clear();
    return false;
  }
  out.resize(len);
  return true;
}

bool RawInflate(const uint8_t* src, size_t n, std::vector<uint8_t>& out, size_t expected) {
  out.clear();
  if (!src && n) return false;
  return Run(src, n, 0, out, expected);
}

uint32_t Crc32(uint32_t crc, const void* data, size_t n) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  // mz_crc32 prend une longueur size_t : un seul appel suffit
  return static_cast<uint32_t>(mz_crc32(crc, p, n));
}

}  // namespace bathycore::util
