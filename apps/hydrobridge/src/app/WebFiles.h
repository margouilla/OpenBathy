// OpenBathy - HydroBridge : fichiers de la page web, compilés dans l'exécutable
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

// Fichiers de apps/hydrobridge/web/ copiés octet pour octet dans WebFiles.cpp, écrit par CMake à la configuration
// (cmake/EmbedWeb.cmake) : le service ne lit aucun fichier pour servir sa page (règle libs/util, NO_FILES de
// CivetWeb) et une page ne peut pas manquer à côté de l'exécutable.
#pragma once

#include <cstddef>

namespace hb::app {

struct WebFile {
  const char* path;         // « /index.html », « /app.js »…
  const char* contentType;  // « text/html; charset=utf-8 »…
  const unsigned char* data;
  size_t size;
};

extern const WebFile kWebFiles[];
extern const size_t kWebFileCount;

}  // namespace hb::app
