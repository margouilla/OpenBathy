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

#include "bathycore/util/Text.h"

#include <atomic>

namespace bathycore::util {

namespace {
std::atomic<Translator> g_translator{nullptr};
}  // namespace

void SetTranslator(Translator t) { g_translator.store(t); }

const char* Tr(const char* fr) {
  const Translator t = g_translator.load();
  if (!t || !fr) return fr;
  const char* r = t(fr);
  return r ? r : fr;
}

}  // namespace bathycore::util
