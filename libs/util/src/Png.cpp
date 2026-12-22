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

#include <algorithm>
#include <cstdlib>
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

bool DecodePngIndexed(const std::string& png, int maxSide, int& width, int& height, std::vector<uint8_t>& px,
                      std::vector<uint8_t>& rgb, std::string& err) {
  width = height = 0;
  px.clear();
  rgb.clear();
  const auto bad = [&](const char* what) {
    err = std::string("PNG : ") + what;
    width = height = 0;
    px.clear();
    rgb.clear();
    return false;
  };
  const uint8_t* d = reinterpret_cast<const uint8_t*>(png.data());
  const size_t n = png.size();
  static const uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
  if (n < 8 || !std::equal(kSig, kSig + 8, d)) return bad("signature absente");
  const auto u32 = [&](size_t p) {
    return uint32_t(d[p]) << 24 | uint32_t(d[p + 1]) << 16 | uint32_t(d[p + 2]) << 8 | uint32_t(d[p + 3]);
  };
  std::vector<uint8_t> z;
  bool ended = false;
  for (size_t at = 8, k = 0; at < n; ++k) {
    if (ended) return bad("données après la fin");
    if (n - at < 12) return bad("bloc incomplet");
    const size_t len = u32(at);
    if (len > n - at - 12) return bad("bloc incomplet");
    const std::string type(png, at + 4, 4);
    const uint8_t* b = d + at + 8;
    if (Crc32(0, d + at + 4, len + 4) != u32(at + 8 + len)) return bad("somme de contrôle fausse");
    if ((k == 0) != (type == "IHDR")) return bad("IHDR absent ou répété");
    if (type == "IHDR") {
      if (len != 13) return bad("IHDR invalide");
      const uint32_t w = u32(at + 8), h = u32(at + 12);
      if (w < 1 || h < 1 || maxSide < 1 || w > static_cast<uint32_t>(maxSide) || h > static_cast<uint32_t>(maxSide))
        return bad("taille refusée");
      if (b[8] != 8 || b[9] != 3 || b[10] != 0 || b[11] != 0 || b[12] != 0) return bad("genre non pris en charge");
      width = static_cast<int>(w);
      height = static_cast<int>(h);
    } else if (type == "PLTE") {
      if (!rgb.empty() || !z.empty() || len < 3 || len > 768 || len % 3) return bad("palette invalide");
      rgb.assign(b, b + len);
    } else if (type == "IDAT") {
      if (rgb.empty()) return bad("palette absente");
      z.insert(z.end(), b, b + len);
    } else if (type == "IEND") {
      if (len != 0) return bad("IEND invalide");
      ended = true;
    } else if (type[0] >= 'A' && type[0] <= 'Z') {
      return bad("bloc inconnu");
    }
    at += 12 + len;
  }
  if (!ended || z.empty()) return bad("image incomplète");
  const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
  std::vector<uint8_t> raw((w + 1) * h);
  if (!ZlibUncompress(z.data(), z.size(), raw.data(), raw.size())) return bad("données illisibles");
  px.assign(w * h, 0);
  const size_t colors = rgb.size() / 3;
  for (size_t y = 0; y < h; ++y) {
    const uint8_t* src = raw.data() + y * (w + 1);
    uint8_t* dst = px.data() + y * w;
    const uint8_t* up = y ? dst - w : nullptr;
    const int f = src[0];
    if (f > 4) return bad("filtre inconnu");
    for (size_t x = 0; x < w; ++x) {
      const int a = x ? dst[x - 1] : 0, u = up ? up[x] : 0, c = x && up ? up[x - 1] : 0;
      int p = 0;
      if (f == 1) p = a;
      else if (f == 2) p = u;
      else if (f == 3) p = (a + u) / 2;
      else if (f == 4) {
        const int e = a + u - c, da = std::abs(e - a), du = std::abs(e - u), dc = std::abs(e - c);
        p = da <= du && da <= dc ? a : du <= dc ? u : c;
      }
      dst[x] = static_cast<uint8_t>(src[1 + x] + p);
    }
  }
  for (uint8_t v : px)
    if (v >= colors) return bad("indice hors de la palette");
  return true;
}

}  // namespace bathycore::util
