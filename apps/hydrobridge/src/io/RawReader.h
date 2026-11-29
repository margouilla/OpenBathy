// OpenBathy - HydroBridge : lecteur du brut MCAP (C1)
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

// Relecture du brut écrit par RawRecorder (note fichiers v0.2, § 2) :
//  - ouverture par HbFileReader (chemins UTF-8, positions 64 bits) ;
//  - résumé MCAP lu, ou fichier balayé s'il n'a pas de pied (arrêt brutal : le dernier bloc incomplet est perdu)
//    ou si la somme de contrôle du résumé est fausse ;
//  - sommes de contrôle vérifiées par défaut (blocs, pièces jointes, résumé) : la bibliothèque MCAP ne le fait pas ;
//  - RawSessionReader : suite des fichiers d'une même session, dans l'ordre des numéros.
#pragma once

#include "io/McapFile.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hb::io {

struct RawChannelInfo {
  uint16_t id = 0;
  std::string topic;     // /raw/<connexion>, /hb/events, /hb/clock
  std::string encoding;  // message_encoding
  std::map<std::string, std::string> metadata;
};

// Message relu ; `data` n'est valable que pendant l'appel de la fonction de parcours
struct RawMessage {
  const RawChannelInfo* channel = nullptr;
  uint64_t logTime = 0;  // ns UTC
  uint64_t publishTime = 0;
  uint32_t sequence = 0;
  const std::byte* data = nullptr;
  uint64_t size = 0;
  uint32_t fileIndex = 0;
  std::string text() const { return std::string(reinterpret_cast<const char*>(data), static_cast<size_t>(size)); }
};

enum class RawOrder { LogTime, File };

class RawReader {
 public:
  RawReader();
  ~RawReader();
  RawReader(const RawReader&) = delete;
  RawReader& operator=(const RawReader&) = delete;

  // false et error() si le fichier est illisible, n'est pas un brut HydroBridge ou a un bloc abîmé
  bool open(const std::string& path, bool checkCrc = true);
  void close();
  const std::string& error() const { return err_; }
  const std::string& path() const { return path_; }

  // Vrai si le fichier a été fermé normalement (résumé et pied présents, résumé intact)
  bool complete() const { return complete_; }
  const std::string& profile() const { return profile_; }
  const std::string& library() const { return library_; }
  // Métadonnée « session » (session, file_index, hb_version, simulated, hydrosim_session, host_id)
  const std::map<std::string, std::string>& session() const { return session_; }
  std::string sessionId() const;
  uint32_t fileIndex() const;
  bool simulated() const;
  const std::vector<RawChannelInfo>& channels() const { return channels_; }
  const RawChannelInfo* channel(const std::string& topic) const;
  // Contenus des pièces jointes `name` dans l'ordre du fichier (registry.json : à l'ouverture puis à chaque
  // changement de configuration) ; false si une somme de contrôle est fausse
  bool attachments(const std::string& name, std::vector<std::string>& out);

  // Parcourt les messages (tous, ou ceux d'un canal) ; `f` rend false pour arrêter. false si une anomalie est
  // trouvée dans un fichier complet ; dans un fichier sans pied, les anomalies de la fin sont comptées
  // (problems()) et tolérées.
  bool forEach(const std::function<bool(const RawMessage&)>& f, RawOrder order = RawOrder::LogTime,
               const std::string& topic = std::string());
  uint64_t problems() const { return problems_; }

 private:
  bool fail(const std::string& e);
  bool checkSummaryCrc(bool& bad);
  bool checkChunks();

  HbFileReader file_;
  std::unique_ptr<mcap::IReadable> limited_;  // fichier vu sans son résumé abîmé
  mcap::McapReader r_;
  std::string path_, err_, profile_, library_;
  bool open_ = false, complete_ = false;
  std::map<std::string, std::string> session_;
  std::vector<RawChannelInfo> channels_;
  uint64_t problems_ = 0;
};

// Suite des fichiers d'une session (découpage par durée / taille)
class RawSessionReader {
 public:
  // Fichiers `*_<8 premiers caractères de la session>_*.hbr.mcap` d'un dossier, triés par nom
  static std::vector<std::string> FindFiles(const std::string& dir, const std::string& sessionId);

  // Ouvre les fichiers ; refuse un mélange de sessions, un numéro en double ou manquant
  bool open(const std::vector<std::string>& paths, bool checkCrc = true);
  const std::string& error() const { return err_; }
  size_t size() const { return files_.size(); }
  RawReader& file(size_t i) { return *files_[i]; }
  std::string sessionId() const { return files_.empty() ? std::string() : files_[0]->sessionId(); }

  // Parcourt les fichiers dans l'ordre de leurs numéros (chacun dans l'ordre `order`)
  bool forEach(const std::function<bool(const RawMessage&)>& f, RawOrder order = RawOrder::LogTime,
               const std::string& topic = std::string());

 private:
  std::vector<std::unique_ptr<RawReader>> files_;
  std::string err_;
};

}  // namespace hb::io
