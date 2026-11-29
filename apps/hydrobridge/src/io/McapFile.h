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

// Couche fichier de HydroBridge pour MCAP (règles MCAP de CLAUDE.md, architecture § 3, D5 / D9) :
// les fichiers MCAP sont toujours ouverts par HbFileWriter / HbFileReader, jamais par
// mcap::FileWriter, mcap::FileReader, McapWriter::open(nom) ni McapReader::open(nom).
//  - chemins UTF-8 sous Windows, positions 64 bits partout (bathycore::util, convention D9) ;
//  - MCAP_PUBLIC vide, MCAP_COMPRESSION_NO_LZ4 et MCAP_COMPRESSION_NO_ZSTD : définitions portées
//    par la cible hb_io (CMakeLists.txt), donc identiques dans tous les fichiers qui incluent MCAP.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <mcap/reader.hpp>
#include <mcap/writer.hpp>

namespace hb::io {

// Écriture séquentielle d'un fichier MCAP (à passer à mcap::McapWriter::open(IWritable&, …)).
class HbFileWriter final : public mcap::IWritable {
 public:
  HbFileWriter() = default;
  HbFileWriter(const HbFileWriter&) = delete;
  HbFileWriter& operator=(const HbFileWriter&) = delete;
  ~HbFileWriter() override;

  // Crée (ou écrase) le fichier ; chemin en UTF-8.
  bool open(const std::string& path);
  bool isOpen() const { return f_ != nullptr; }
  // Vrai si une écriture a été incomplète (disque plein…) depuis l'ouverture.
  bool failed() const { return failed_; }

  void handleWrite(const std::byte* data, uint64_t size) override;
  void end() override;
  void flush() override;
  // Vide les tampons puis demande au système d'écrire sur le support (fsync / _commit) : un arrêt brutal ou une
  // coupure d'alimentation ne perd que ce qui suit
  void sync();
  // Descripteur dupliqué du fichier, pour l'écrire sur le support (SyncAndClose) hors du verrou de l'appelant, même
  // si le fichier est fermé entre-temps ; -1 si impossible. Les tampons doivent avoir été vidés (flush).
  int dupForSync();
  // fsync / _commit puis fermeture du descripteur dupliqué ; false si le système refuse
  static bool SyncAndClose(int fd);
  static void CloseDup(int fd);
  uint64_t size() const override { return size_; }

 private:
  std::FILE* f_ = nullptr;
  uint64_t size_ = 0;
  bool failed_ = false;
};

// Lecture à accès direct d'un fichier MCAP (à passer à mcap::McapReader::open(IReadable&)).
class HbFileReader final : public mcap::IReadable {
 public:
  HbFileReader() = default;
  HbFileReader(const HbFileReader&) = delete;
  HbFileReader& operator=(const HbFileReader&) = delete;
  ~HbFileReader() override;

  // Ouvre le fichier en lecture ; chemin en UTF-8.
  bool open(const std::string& path);
  bool isOpen() const { return f_ != nullptr; }
  void close();

  uint64_t size() const override { return size_; }
  uint64_t read(std::byte** output, uint64_t offset, uint64_t size) override;

 private:
  std::FILE* f_ = nullptr;
  uint64_t size_ = 0;
  uint64_t pos_ = 0;
  std::vector<std::byte> buf_;
};

}  // namespace hb::io
