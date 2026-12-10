// OpenBathy - libs/util : écriture d'images PNG (couleurs indexées 8 bits)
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

#include "bathycore/util/Png.h"

#include "bathycore/util/Zlib.h"

#include <vector>

namespace bathycore::util {

namespace {

void PutU32(std::string& s, uint32_t v) {
  s.push_back(static_cast<char>((v >> 24) & 0xff));
  s.push_back(static_cast<char>((v >> 16) & 0xff));
  s.push_back(static_cast<char>((v >> 8) & 0xff));
  s.push_back(static_cast<char>(v & 0xff));
}

// Bloc : longueur, type, données, CRC-32 (type + données)
void Chunk(std::string& out, const char type[4], const uint8_t* data, size_t n) {
  PutU32(out, static_cast<uint32_t>(n));
  const size_t at = out.size();
  out.append(type, 4);
  if (n) out.append(reinterpret_cast<const char*>(data), n);
  PutU32(out, Crc32(0, out.data() + at, n + 4));
}

}  // namespace

bool EncodePngIndexed(int width, int height, const uint8_t* px, const uint8_t* rgb, int colors, std::string& out,
                      int level) {
  out.clear();
  if (width < 1 || height < 1 || width > 65535 || height > 65535 || !px || !rgb || colors < 1 || colors > 256 ||
      level < 0 || level > 9)
    return false;
  const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
  // lignes filtrées « Sub » (type 1) : différence avec le pixel de gauche, utile sur les dégradés et les aplats
  std::vector<uint8_t> raw((w + 1) * h);
  for (size_t y = 0; y < h; ++y) {
    const uint8_t* src = px + y * w;
    uint8_t* dst = raw.data() + y * (w + 1);
    dst[0] = 1;
    for (size_t x = 0; x < w; ++x) {
      if (src[x] >= colors) return false;
      dst[1 + x] = static_cast<uint8_t>(src[x] - (x ? src[x - 1] : 0));
    }
  }
  std::vector<uint8_t> z;
  if (!ZlibCompress(raw.data(), raw.size(), level, z)) return false;
  static const uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
  out.reserve(z.size() + static_cast<size_t>(colors) * 3 + 64);
  out.append(reinterpret_cast<const char*>(kSig), 8);
  std::string ihdr;
  PutU32(ihdr, static_cast<uint32_t>(width));
  PutU32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8);  // bits par pixel
  ihdr.push_back(3);  // couleurs indexées
  ihdr.push_back(0);  // compression deflate
  ihdr.push_back(0);  // filtres de base
  ihdr.push_back(0);  // sans entrelacement
  Chunk(out, "IHDR", reinterpret_cast<const uint8_t*>(ihdr.data()), ihdr.size());
  Chunk(out, "PLTE", rgb, static_cast<size_t>(colors) * 3);
  Chunk(out, "IDAT", z.data(), z.size());
  Chunk(out, "IEND", nullptr, 0);
  return true;
}

}  // namespace bathycore::util
