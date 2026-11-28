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

// Essai de cohabitation (D13) : « plugin » lié à la vraie zlib du système (comme OpenCPN et ses plugins).
#include <string.h>
#include <zlib.h>

#if defined(_WIN32)
#define BC_EXPORT __declspec(dllexport)
#else
#define BC_EXPORT __attribute__((visibility("default")))
#endif

BC_EXPORT int bc_plugin_c_check(void) {
  const char text[] = "zlib du systeme, plugin C";
  unsigned char z[128], back[64];
  uLongf zn = sizeof z, bn = sizeof back;
  if (compress(z, &zn, (const unsigned char*)text, sizeof text) != Z_OK) return 1;
  if (uncompress(back, &bn, z, zn) != Z_OK || bn != sizeof text || memcmp(back, text, bn) != 0) return 2;
  return 0;
}
