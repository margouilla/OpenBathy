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

#include "bathycore/util/FileOpen.h"

#include <sys/stat.h>

#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/types.h>
#endif

namespace bathycore::util {

#if defined(_WIN32)
namespace {
std::wstring Widen(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
  return w;
}
}  // namespace
#endif

std::FILE* OpenUtf8(const std::string& path, const char* mode) {
#if defined(_WIN32)
  return _wfopen(Widen(path).c_str(), Widen(mode).c_str());
#else
  return std::fopen(path.c_str(), mode);
#endif
}

void OpenIn(std::ifstream& f, const std::string& path, std::ios::openmode mode) {
  try {
    f.open(U8Path(path), mode);
  } catch (...) {  // chemin qui n'est pas de l'UTF-8 valide : flux laissé fermé
  }
}

void OpenOut(std::ofstream& f, const std::string& path, std::ios::openmode mode) {
  try {
    f.open(U8Path(path), mode);
  } catch (...) {
  }
}

int64_t FileSize(const std::string& path) {
  std::error_code ec;
  try {
    const auto n = std::filesystem::file_size(U8Path(path), ec);
    return ec ? -1 : static_cast<int64_t>(n);
  } catch (...) {
    return -1;
  }
}

int64_t FileMTime(const std::string& path) {
#if defined(_WIN32)
  struct _stat64 st;
  if (_wstat64(Widen(path).c_str(), &st) != 0) return 0;
#else
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return 0;
#endif
  return static_cast<int64_t>(st.st_mtime);
}

void RemoveFile(const std::string& path) {
  std::error_code ec;
  try {
    std::filesystem::remove(U8Path(path), ec);
  } catch (...) {
  }
}

int Seek64(std::FILE* f, int64_t offset, int whence) {
#if defined(_WIN32)
  return _fseeki64(f, static_cast<__int64>(offset), whence);
#else
  static_assert(sizeof(off_t) == 8, "off_t 64 bits requis : compiler avec _FILE_OFFSET_BITS=64");
  return fseeko(f, static_cast<off_t>(offset), whence);
#endif
}

int64_t Tell64(std::FILE* f) {
#if defined(_WIN32)
  return static_cast<int64_t>(_ftelli64(f));
#else
  return static_cast<int64_t>(ftello(f));
#endif
}

}  // namespace bathycore::util
