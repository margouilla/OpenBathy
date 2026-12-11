// OpenBathy - BathyView : mémoire de pointe du processus, pour les essais (tâche T17)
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

// À part de test_core.cpp : <windows.h> y définirait des macros (small, near…).
#include <algorithm>
#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

// Octets : mémoire privée engagée ou ensemble de travail (le plus grand) sous Windows, résidente ailleurs
uint64_t PeakMemory() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS c{};
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c))
    return (uint64_t)std::max(c.PeakPagefileUsage, c.PeakWorkingSetSize);
  return 0;
#else
  struct rusage u {};
  getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
  return (uint64_t)u.ru_maxrss;
#else
  return (uint64_t)u.ru_maxrss * 1024;
#endif
#endif
}
