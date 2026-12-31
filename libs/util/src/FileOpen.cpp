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

#include <cerrno>
#include <cstring>
#include <system_error>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <sys/types.h>
#include <unistd.h>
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

bool ReadWholeFile(const std::string& path, std::string& out) {
  out.clear();
  std::FILE* f = OpenUtf8(path, "rb");
  if (!f) return false;
  char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  const bool ok = !std::ferror(f);
  std::fclose(f);
  return ok;
}

bool WriteFileReplace(const std::string& path, const std::string& data, std::string& err) {
  const std::string tmp = path + ".tmp";
  std::FILE* f = OpenUtf8(tmp, "wb");
  if (!f) {
    err = std::strerror(errno);
    return false;
  }
  if (!data.empty() && std::fwrite(data.data(), 1, data.size(), f) != data.size()) {
    err = std::strerror(errno);
    std::fclose(f);
    RemoveFile(tmp);
    return false;
  }
  return CommitFile(f, tmp, path, err);
}

bool CommitFile(std::FILE* f, const std::string& tmp, const std::string& path, std::string& err) {
  err.clear();
  bool ok = std::fflush(f) == 0;
#if defined(_WIN32)
  ok = _commit(_fileno(f)) == 0 && ok;
#else
  ok = fsync(fileno(f)) == 0 && ok;
#endif
  if (!ok) err = std::strerror(errno);
  ok = std::fclose(f) == 0 && ok;
  if (!ok) {
    if (err.empty()) err = std::strerror(errno);
    RemoveFile(tmp);
    return false;
  }
#if defined(_WIN32)
  if (!MoveFileExW(Widen(tmp).c_str(), Widen(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    err = "MoveFileEx : erreur " + std::to_string(GetLastError());
    RemoveFile(tmp);
    return false;
  }
#else
  if (std::rename(tmp.c_str(), path.c_str()) != 0) {
    err = std::strerror(errno);
    RemoveFile(tmp);
    return false;
  }
#endif
  return true;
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

std::string SimulationName(const std::string& path) {
  static const std::string kSim = "_SIMULATION";
  const std::filesystem::path p = U8Path(path);
  const std::string stem = p.stem().u8string();
  if (stem.size() >= kSim.size() && stem.compare(stem.size() - kSim.size(), kSim.size(), kSim) == 0) return path;
  std::filesystem::path q = p;
  q.replace_filename(U8Path(stem + kSim + p.extension().u8string()));
  return q.u8string();
}

}  // namespace bathycore::util
