// HydroBridge_pi - acquisition et traitement des instruments pour OpenCPN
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

// SEUL fichier du projet qui définit MCAP_IMPLEMENTATION : le code de la bibliothèque MCAP
// (en-têtes seuls) est compilé ici, une fois, dans la bibliothèque statique hb_io.
#if !defined(MCAP_PUBLIC) || !defined(MCAP_COMPRESSION_NO_LZ4) || !defined(MCAP_COMPRESSION_NO_ZSTD)
#error "MCAP_PUBLIC (vide), MCAP_COMPRESSION_NO_LZ4 et MCAP_COMPRESSION_NO_ZSTD doivent venir de la cible hb_io"
#endif
#define MCAP_IMPLEMENTATION
#include "McapFile.h"

#include "bathycore/util/FileOpen.h"

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace hb::io {

// ---- écriture

HbFileWriter::~HbFileWriter() { end(); }

bool HbFileWriter::open(const std::string& path) {
  end();
  size_ = 0;
  failed_ = false;
  f_ = bathycore::util::OpenUtf8(path, "wb");
  return f_ != nullptr;
}

void HbFileWriter::handleWrite(const std::byte* data, uint64_t size) {
  if (!f_) return;
  // size_t est 32 bits sous Windows x86 et armhf : écrire par morceaux bornés
  while (size > 0) {
    const size_t part = static_cast<size_t>(size < (1ull << 30) ? size : (1ull << 30));
    const size_t n = std::fwrite(data, 1, part, f_);
    size_ += n;
    if (n != part) { failed_ = true; return; }
    data += part;
    size -= part;
  }
}

void HbFileWriter::end() {
  if (f_) {
    if (std::fclose(f_) != 0) failed_ = true;
    f_ = nullptr;
  }
}

void HbFileWriter::flush() {
  if (f_ && std::fflush(f_) != 0) failed_ = true;
}

void HbFileWriter::sync() {
  if (!f_) return;
  if (std::fflush(f_) != 0) failed_ = true;
#if defined(_WIN32)
  if (_commit(_fileno(f_)) != 0) failed_ = true;
#else
  if (fsync(fileno(f_)) != 0) failed_ = true;
#endif
}

int HbFileWriter::dupForSync() {
  if (!f_) return -1;
#if defined(_WIN32)
  return _dup(_fileno(f_));
#else
  return dup(fileno(f_));
#endif
}

bool HbFileWriter::SyncAndClose(int fd) {
  if (fd < 0) return true;
#if defined(_WIN32)
  const bool ok = _commit(fd) == 0;
  _close(fd);
#else
  const bool ok = fsync(fd) == 0;
  close(fd);
#endif
  return ok;
}

void HbFileWriter::CloseDup(int fd) {
  if (fd < 0) return;
#if defined(_WIN32)
  _close(fd);
#else
  close(fd);
#endif
}

// ---- lecture

HbFileReader::~HbFileReader() { close(); }

bool HbFileReader::open(const std::string& path) {
  close();
  f_ = bathycore::util::OpenUtf8(path, "rb");
  if (!f_) return false;
  int64_t end = -1;
  if (bathycore::util::Seek64(f_, 0, SEEK_END) == 0) end = bathycore::util::Tell64(f_);
  if (end < 0 || bathycore::util::Seek64(f_, 0, SEEK_SET) != 0) {
    close();
    return false;
  }
  size_ = static_cast<uint64_t>(end);
  pos_ = 0;
  return true;
}

void HbFileReader::close() {
  if (f_) std::fclose(f_);
  f_ = nullptr;
  size_ = pos_ = 0;
  buf_.clear();
  buf_.shrink_to_fit();
}

uint64_t HbFileReader::read(std::byte** output, uint64_t offset, uint64_t size) {
  if (!f_ || offset >= size_) return 0;
  if (size > size_ - offset) size = size_ - offset;
  // un enregistrement MCAP plus grand que l'espace adressable (32 bits) ne peut pas être lu
  if (size > static_cast<uint64_t>(SIZE_MAX / 2)) return 0;
  if (offset != pos_) {
    if (bathycore::util::Seek64(f_, static_cast<int64_t>(offset), SEEK_SET) != 0) return 0;
    pos_ = offset;
  }
  if (buf_.size() < size) buf_.resize(static_cast<size_t>(size));
  const uint64_t n = std::fread(buf_.data(), 1, static_cast<size_t>(size), f_);
  pos_ = offset + n;
  *output = buf_.data();
  return n;
}

}  // namespace hb::io
